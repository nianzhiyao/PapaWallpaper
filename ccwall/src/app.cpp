#include "app.hpp"
#include "desktop_icons.hpp"
#include <iterator>
#include "library_index.hpp"
#include "engine.hpp"
#include "net.hpp"
#include "scene_zip.hpp"
#include "sources.hpp"
#include "public_api_source.hpp"
#include "util.hpp"
#include "crypto.hpp"
#include "generated_release_info.hpp"
#include "update_route.hpp"
#include "update_download.hpp"

#include <WebView2.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <propsys.h>
#include <propkey.h>
#include <wincodec.h>
#include <dwmapi.h>
#include <commdlg.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <shellapi.h>
#include <wtsapi32.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <bcrypt.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <thread>

namespace cc {

#ifndef PAPA_UPDATE_HOST
#define PAPA_UPDATE_HOST "bz.yuwenjian.cc"
#endif
#if defined(PAPA_STABLE_UPDATES)
static constexpr char kReleaseChannel[] = "stable";
#elif defined(PAPA_BETA_UPDATES)
static constexpr char kReleaseChannel[] = "beta";
#elif defined(PAPA_DEV_UPDATES)
static constexpr char kReleaseChannel[] = "dev";
#else
static constexpr char kReleaseChannel[] = "";
#endif

static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
#ifndef CCWALL_VER_FULL
#define CCWALL_VER_FULL "0.1.0"
#endif
#ifndef CCWALL_VER_MAJOR
#define CCWALL_VER_MAJOR 0
#endif

#ifdef PAPA_OFFICIAL_BUILD
static const wchar_t* kRunName = L"CrawlWallpaper";
static const wchar_t* kTaskName = L"CrawlWallpaperAutostart";
static const char* kAppVersion = CCWALL_VER_FULL;
static const wchar_t* kAppDisplayNameW = L"爬爬壁纸";
static const char* kAppDisplayNameUtf8 = "爬爬壁纸";
static const char* kDefaultDownloadFolder = "CrawlWallpaper";
#else
static const wchar_t* kRunName = L"LocalCanvas";
static const wchar_t* kTaskName = L"LocalCanvasAutostart";
static const char* kAppVersion = CCWALL_VER_FULL;
static const wchar_t* kAppDisplayNameW = L"云窗桌面";
static const char* kAppDisplayNameUtf8 = "云窗桌面";
static const char* kDefaultDownloadFolder = "LocalCanvas";
#endif

static bool SystemBusyForFullscreen() {
    // Item 06/07: ONLY pause globally for genuine D3D exclusive fullscreen or presentation mode!
    // QUNS_BUSY fires spuriously on Win11 desktop idle / UWP overlays and caused false auto-pauses.
    QUERY_USER_NOTIFICATION_STATE q = QUNS_ACCEPTS_NOTIFICATIONS;
    if (FAILED(SHQueryUserNotificationState(&q))) return false;
    return q == QUNS_RUNNING_D3D_FULL_SCREEN || q == QUNS_PRESENTATION_MODE;
}

static bool ResolveThemeDarkSetting(const Json& settings) {
    const std::string theme = settings.Str("theme", "dark");
    if (theme == "light") return false;
    if (theme == "dark") return true;
    if (theme == "auto_sun") {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        const int mins = st.wHour * 60 + st.wMinute;
        return !(mins >= 6 * 60 + 30 && mins < 18 * 60 + 30);
    }
    if (theme == "system") {
        HKEY key = nullptr;
        DWORD appsUseLight = 1, size = sizeof(appsUseLight), type = 0;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                0, KEY_READ, &key) == ERROR_SUCCESS) {
            bool dark = true;
            if (RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type,
                    reinterpret_cast<LPBYTE>(&appsUseLight), &size) == ERROR_SUCCESS) {
                dark = appsUseLight == 0;
            }
            RegCloseKey(key);
            return dark;
        }
    }
    return true;
}

static std::string SafeCacheId(const std::string& id) {
    std::string out;
    out.reserve(id.size());
    for (unsigned char c : id) {
        if (isalnum(c) || c == '-' || c == '_') out.push_back((char)c);
        else out.push_back('_');
    }
    if (out.size() > 96) out.resize(96);
    return out.empty() ? "wall" : out;
}

static unsigned long long FileBytesOnDisk(const std::string& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (path.empty() || !GetFileAttributesExW(W(path).c_str(), GetFileExInfoStandard, &fad)) return 0;
    return ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
}

static bool HasOriginalCacheMarker(const std::string& path) {
    return FileExists(path + ".orig");
}

static bool IsPidInSelfTree(DWORD pid, DWORD selfPid) {
    if (pid == 0) return false;
    if (pid == selfPid) return true;
    std::map<DWORD, DWORD> parentMap;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof pe;
        if (Process32FirstW(snap, &pe)) {
            do { parentMap[pe.th32ProcessID] = pe.th32ParentProcessID; } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    DWORD cur = pid;
    for (int hop = 0; hop < 8 && cur != 0; ++hop) {
        if (cur == selfPid) return true;
        auto it = parentMap.find(cur);
        if (it == parentMap.end() || it->second == cur) break;
        cur = it->second;
    }
    return false;
}

static bool OtherAudioActiveWithEnumerator(IMMDeviceEnumerator* enumerator) {
    if (!enumerator) return false;
    const DWORD selfPid = GetCurrentProcessId();
    const ERole roles[] = { eConsole, eMultimedia };
    for (ERole role : roles) {
        IMMDevice* dev = nullptr;
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, role, &dev)) || !dev) continue;
        bool active = false;
        IAudioSessionManager2* mgr = nullptr;
        if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) && mgr) {
            IAudioSessionEnumerator* sessions = nullptr;
            if (SUCCEEDED(mgr->GetSessionEnumerator(&sessions)) && sessions) {
                int count = 0;
                sessions->GetCount(&count);
                for (int i = 0; i < count && !active; ++i) {
                    IAudioSessionControl* ctl = nullptr;
                    if (FAILED(sessions->GetSession(i, &ctl)) || !ctl) continue;
                    IAudioSessionControl2* ctl2 = nullptr;
                    if (SUCCEEDED(ctl->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&ctl2)) && ctl2) {
                        AudioSessionState state = AudioSessionStateInactive;
                        DWORD pid = 0;
                        if (SUCCEEDED(ctl2->GetState(&state)) && state == AudioSessionStateActive &&
                            SUCCEEDED(ctl2->GetProcessId(&pid)) && pid != 0 && pid != selfPid) {
                            BOOL muted = FALSE;
                            float vol = 1.0f;
                            ISimpleAudioVolume* sav = nullptr;
                            if (SUCCEEDED(ctl->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&sav)) && sav) {
                                sav->GetMute(&muted);
                                sav->GetMasterVolume(&vol);
                                sav->Release();
                            }
                            float peak = 0.0f;
                            IAudioMeterInformation* meter = nullptr;
                            if (SUCCEEDED(ctl->QueryInterface(__uuidof(IAudioMeterInformation), (void**)&meter)) && meter) {
                                meter->GetPeakValue(&peak);
                                meter->Release();
                            }
                            // 仅在真正检测到活跃音频峰值时才查父进程链，避免每 1.8 秒全量枚举系统进程
                            if (!muted && vol > 0.01f && peak > 0.015f && !IsPidInSelfTree(pid, selfPid)) {
                                active = true;
                            }
                        }
                        ctl2->Release();
                    }
                    ctl->Release();
                }
                sessions->Release();
            }
            mgr->Release();
        }
        dev->Release();
        if (active) return true;
    }
    return false;
}

#ifdef PAPA_STORE
int StoreStartup(int wanted) noexcept;
#else
static bool RunHiddenProcess(const std::wstring& commandLine, DWORD* exitCode = nullptr, DWORD timeoutMs = 8000) {
    std::wstring cmd = commandLine;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    DWORD flags = CREATE_NO_WINDOW;
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr, &si, &pi))
        return false;
    DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD code = (DWORD)-1;
    if (wait == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (exitCode) *exitCode = code;
    return wait == WAIT_OBJECT_0 && code == 0;
}

static bool ReadRunAutostart(std::wstring& value) {
    value.clear();
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    wchar_t buf[2048] = {0};
    DWORD sz = sizeof(buf), type = 0;
    const LONG rc = RegQueryValueExW(k, kRunName, nullptr, &type, (LPBYTE)buf, &sz);
    RegCloseKey(k);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || sz <= sizeof(wchar_t))
        return false;
    value.assign(buf);
    return true;
}

static bool WriteRunAutostart(const std::wstring& exe, bool on) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    bool ok = false;
    if (on) {
        const std::wstring runValue = L"\"" + exe + L"\" --autostart --minimized";
        ok = RegSetValueExW(k, kRunName, 0, REG_SZ, (const BYTE*)runValue.c_str(),
                            (DWORD)((runValue.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    } else {
        const LONG rc = RegDeleteValueW(k, kRunName);
        ok = rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
    }
    RegCloseKey(k);
    return ok;
}

#endif
static void ApplyMenuTheme(bool dark) {
    static HMODULE uxtheme = LoadLibraryW(L"uxtheme.dll");
    if (!uxtheme) return;
    using SetPreferredAppModeFn = int(WINAPI*)(int);
    using FlushMenuThemesFn = void(WINAPI*)();
    auto setMode = (SetPreferredAppModeFn)GetProcAddress(uxtheme, MAKEINTRESOURCEA(135));
    auto flush = (FlushMenuThemesFn)GetProcAddress(uxtheme, MAKEINTRESOURCEA(136));
    if (setMode) setMode(dark ? 2 : 3);
    if (flush) flush();
}

static bool VerboseLog() {
    static int cached = -1;
    if (cached < 0) {
        char v[16] = {0};
        const DWORD n = GetEnvironmentVariableA("CCWALL_VERBOSE_LOG", v, (DWORD)sizeof(v));
        cached = (n == 1 && v[0] == '1') ? 1 : 0;
    }
    return cached != 0;
}

static bool IsErrorLog(const std::string& s) {
    std::string low = s;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char ch) { return (char)tolower(ch); });
    if (low.find("error") != std::string::npos || low.find("failed") != std::string::npos ||
        low.find("fail") != std::string::npos || low.find("异常") != std::string::npos)
        return true;
    size_t pos = 0;
    while ((pos = low.find("err=", pos)) != std::string::npos) {
        size_t i = pos + 4;
        while (i < low.size() && low[i] == ' ') ++i;
        if (i < low.size() && low[i] != '0') return true;
        pos += 4;
    }
    return false;
}

static void WriteLogLine(const std::string& s) {
    WriteNativeLog(s);
}

static void LogExe(const std::string& s) {
    if (!VerboseLog() && !IsErrorLog(s)) return;
    WriteLogLine(s);
}

static void LogSummary(const std::string& s) {
    WriteLogLine(s);
}

static void LogNative(const std::string& s) {
    LogExe(s);
}

// ------------------------------------------------------------------ COM handlers
template <class Iface>
struct ComBase : Iface {
    LONG ref_ = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(Iface)) {
            *ppv = static_cast<Iface*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = (ULONG)InterlockedDecrement(&ref_);
        if (n == 0) delete this;
        return n;
    }
};

struct EnvHandler : ComBase<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        LogNative("EnvHandler invoke hr=" + std::to_string((long long)hr));
        if (SUCCEEDED(hr) && env) App::I().OnEnvReady(env);
        return S_OK;
    }
};

struct ControllerHandler : ComBase<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Controller* c) override {
        LogNative("ControllerHandler invoke hr=" + std::to_string((long long)hr));
        if (SUCCEEDED(hr) && c) App::I().OnControllerReady(c);
        return S_OK;
    }
};

struct WebMessageHandler : ComBase<ICoreWebView2WebMessageReceivedEventHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (!args) return S_OK;
        std::vector<std::string> droppedPaths;
        ICoreWebView2WebMessageReceivedEventArgs2* args2 = nullptr;
        if (SUCCEEDED(args->QueryInterface(__uuidof(ICoreWebView2WebMessageReceivedEventArgs2), (void**)&args2)) && args2) {
            ICoreWebView2ObjectCollectionView* objs = nullptr;
            if (SUCCEEDED(args2->get_AdditionalObjects(&objs)) && objs) {
                UINT32 count = 0;
                objs->get_Count(&count);
                for (UINT32 i = 0; i < count; ++i) {
                    IUnknown* unk = nullptr;
                    if (SUCCEEDED(objs->GetValueAtIndex(i, &unk)) && unk) {
                        ICoreWebView2File* file = nullptr;
                        if (SUCCEEDED(unk->QueryInterface(__uuidof(ICoreWebView2File), (void**)&file)) && file) {
                            LPWSTR wpath = nullptr;
                            if (SUCCEEDED(file->get_Path(&wpath)) && wpath) {
                                std::string p = U(wpath);
                                if (!p.empty()) droppedPaths.push_back(std::move(p));
                                CoTaskMemFree(wpath);
                            }
                            file->Release();
                        }
                        unk->Release();
                    }
                }
                objs->Release();
            }
            args2->Release();
        }
        LPWSTR text = nullptr;
        if (SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text) {
            std::string s = U(text);
            CoTaskMemFree(text);
            LPWSTR origin = nullptr;
            bool trustedHardware = false;
            if (SUCCEEDED(args->get_Source(&origin)) && origin) {
                trustedHardware = U(origin) == "https://app.ccwall.local/index.html";
                CoTaskMemFree(origin);
                // Require the top-level committed origin as well as the message's source.
                LPWSTR mainSource = nullptr;
                if (!sender || FAILED(sender->get_Source(&mainSource)) || !mainSource) trustedHardware = false;
                else { trustedHardware = trustedHardware && U(mainSource) == "https://app.ccwall.local/index.html"; CoTaskMemFree(mainSource); }
            }
            App::I().OnWebMessage(s, droppedPaths, trustedHardware);
        }
        return S_OK;
    }
};

struct NavHandler : ComBase<ICoreWebView2NavigationCompletedEventHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) override {
        App::I().OnNavigationDone();
        return S_OK;
    }
};

struct MainNavStartingHandler : ComBase<ICoreWebView2NavigationStartingEventHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) override {
        if (!args) return S_OK;
        LPWSTR uri = nullptr;
        if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
            std::string u = Lower(U(uri));
            CoTaskMemFree(uri);
            const bool allowed =
                StartsWith(u, "https://app.ccwall.local/") ||
                StartsWith(u, "https://scenes.ccwall.local/") ||
                StartsWith(u, "https://userscenes.ccwall.local/") ||
                StartsWith(u, "https://thumbs.ccwall.local/") ||
                StartsWith(u, "https://mascots.ccwall.local/") ||
                StartsWith(u, "https://localfile.ccwall.local/") ||
                u == "about:blank" || u == "about:srcdoc";
            if (!allowed) {
                args->put_Cancel(TRUE);
                LogNative("Main navigation blocked url=" + u);
            } else App::I().OnHardwareNavigation();
        }
        return S_OK;
    }
};

struct MainNewWindowHandler : ComBase<ICoreWebView2NewWindowRequestedEventHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) override {
        if (args) args->put_Handled(TRUE);
        return S_OK;
    }
};

// Reserve our own staging name. Never reuse a stray .tmp or .part file.
static std::string ReserveTempFile(const std::string& dir, const std::string& suffix) {
    const std::string tmp = JoinPath(dir, "papa-" + RandomHex(12) + suffix);
    HANDLE f = CreateFileW(W(tmp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    CloseHandle(f);
    return tmp;
}

static bool AtomicWriteFile(const std::string& path, const std::string& data, bool replace = true) {
    const size_t slash = path.find_last_of("\\/");
    const std::string dir = slash == std::string::npos ? "." : path.substr(0, slash);
    EnsureDir(dir);
    const std::string tmp = ReserveTempFile(dir, ".tmp");
    if (tmp.empty()) return false;
    std::string check;
    if (WriteFile(tmp, data) && ReadFile(tmp, check) && check == data &&
        MoveFileExW(W(tmp).c_str(), W(path).c_str(), MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0)))
        return true;
    const DWORD error = GetLastError();
    DeleteFileW(W(tmp).c_str());
    SetLastError(error);
    return false;
}

static std::string MediaMimeForExt(const std::string& path) {
    std::string lp = Lower(path);
    if (EndsWith(lp, ".jpg") || EndsWith(lp, ".jpeg")) return "image/jpeg";
    if (EndsWith(lp, ".png")) return "image/png";
    if (EndsWith(lp, ".webp")) return "image/webp";
    if (EndsWith(lp, ".gif")) return "image/gif";
    if (EndsWith(lp, ".bmp")) return "image/bmp";
    // 明确禁止通过 localfile.ccwall.local 返回 .svg（防止脚本注入）
    if (EndsWith(lp, ".mp4") || EndsWith(lp, ".m4v")) return "video/mp4";
    if (EndsWith(lp, ".webm")) return "video/webm";
    if (EndsWith(lp, ".mov")) return "video/quicktime";
    if (EndsWith(lp, ".mkv")) return "video/x-matroska";
    if (EndsWith(lp, ".avi")) return "video/x-msvideo";
    return "";
}

static std::string CanonicalPathLow(const std::string& path) {
    if (path.empty()) return "";
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetFullPathNameW(W(path).c_str(), (DWORD)std::size(buf), buf, nullptr);
    if (n == 0 || n >= std::size(buf)) return "";
    std::string u = Lower(ReplaceAll(U(std::wstring(buf, n)), "/", "\\"));
    while (u.size() > 3 && u.back() == '\\') u.pop_back();
    return u;
}

// Built-in artwork is a library view item. It consumes no saved slot or rotation entry.
// Bundled originals are gallery entries. Their IDs survive updates and install-directory changes.
static constexpr char kOriginalSource[] = "builtin:original";
struct Original {
    std::string key, title, tags;
    std::string id = "builtin:" + key;
    std::string path = JoinPath(ExeDir(), "web\\wallpapers\\" + key + ".png");
    std::string canonical = CanonicalPathLow(path);
};
static const std::vector<Original>& Originals() {
    static const std::vector<Original> all{
        {"shafa-summer", "沙发 · 夏日木廊", "橘猫 橘白 乡间 猫咪 田园 阳光"},
        {"shafa-chair", "沙发 · 给你留了座", "橘猫 橘白 猫咪 办公椅 椅子 窗边 阳光 工位 室内"},
        {"sea-breeze-summer", "海风拂过草帽", "女孩 少女 海边 夏天 蓝天 大海"},
        {"mountain-train", "湖畔小火车", "火车 列车 蓝天 雪山 湖泊 风景"},
        {"autumn-puppy", "银杏巷的小狗", "金毛 小狗 秋天 落叶 银杏"},
        {"shafa-sunlight", "沙发 · 午后光斑", "橘猫 橘白 猫咪 阳光 室内"},
        {"shafa-rain", "沙发 · 雨窗贴贴", "橘猫 橘白 猫咪 雨天 台灯"},
        {"sunset-butterfly", "落日与蝴蝶", "小猫 橘白 猫咪 蝴蝶 海边 日落 夕阳"},
        {"book-nap", "书页上的午睡", "黑白猫 奶牛猫 猫咪 书房 纸鹤"},
        {"corgi-surf", "踏浪小柯基", "狗狗 小狗 海边 沙滩 海浪"},
        {"cherry-rain", "樱花雨巷", "少女 女孩 樱花 雨伞 黄昏"},
        {"sea-breeze-white-cat", "海风与白猫", "白猫 猫咪 小猫 海边 蓝天 草地 大海"},
    };
    return all;
}
static const Original* FindOriginal(const std::string& id, const std::string& path = {}) {
    const std::string canonical = path.empty() ? "" : CanonicalPathLow(path);
    for (const auto& art : Originals())
        if (id == art.id || (!canonical.empty() && canonical == art.canonical)) return &art;
    return nullptr;
}
static void RefreshOriginal(Json& item) {
    const auto id = item.Str("id");
    if (id.rfind("builtin:",0) != 0) return;
    if (const auto* art = FindOriginal(id)) {
        item.SetS("provider",kOriginalSource);
        item.SetS("typeName","爬爬原创");
        item.SetS("localPath",art->path);
        item.SetS("thumbLocal",art->path);
        item.SetB("builtinWallpaper",true);
        item.SetB("missing",!FileExists(art->path));
    }
}

static bool IsPathUnderDir(const std::string& fileCanon, const std::string& dirCanon) {
    if (fileCanon.empty() || dirCanon.empty()) return false;
    if (fileCanon == dirCanon) return true;
    std::string pref = dirCanon;
    if (pref.back() != '\\') pref.push_back('\\');
    return fileCanon.size() > pref.size() && fileCanon.compare(0, pref.size(), pref) == 0;
}

static std::string DefaultCacheFolder() { return JoinPath(AppDataDir(), "wallpapers"); }

static bool PlainDirectory(const std::string& dir) {
    const auto attr = GetFileAttributesW(W(dir).c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) && !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

static bool CustomCacheFolder(const std::string& path) {
    const auto p = CanonicalPathLow(path);
    return p.size() > 3 && p[1] == ':' && p[2] == '\\' && EndsWith(p, "\\papawallpapercache") &&
           p == Lower(path) && path.find('\0') == std::string::npos;
}

static bool ValidCacheFolder(const std::string& folder) {
    if (!PlainDirectory(folder)) return false;
    if (CanonicalPathLow(folder) == CanonicalPathLow(DefaultCacheFolder())) return true;
    if (!CustomCacheFolder(folder)) return false;
    const auto marker = JoinPath(folder, ".papa-cache");
    std::string text;
    return FileBytesOnDisk(marker) == 20 && ReadFile(marker, text) && text == "PapaWallpaperCache/1";
}

// Only the native picker registers cache roots. Downloads already in progress keep
// their original destination, and earlier libraries remain usable after a switch.
void App::RefreshCacheFolders() {
    std::vector<std::string> dirs;
    auto add = [&](const std::string& path) {
        if (path != DefaultCacheFolder() && !CustomCacheFolder(path)) return;
        for (const auto& dir : dirs) if (Lower(dir) == Lower(path)) return;
        dirs.push_back(path);
    };
    add(settings_.Str("wallpaperCacheDir"));
    add(DefaultCacheFolder());
    if (const auto* past = settings_.Get("previousCacheDirs"); past && past->isArr())
        for (const auto& dir : past->a) add(dir.AsStr());
    std::lock_guard<std::mutex> guard(cacheMu_);
    cacheFolders_ = std::move(dirs);
}

std::vector<std::string> App::CacheFolders() const {
    std::lock_guard<std::mutex> guard(cacheMu_);
    if (cacheFolders_.empty()) return { DefaultCacheFolder() };
    return cacheFolders_;
}

bool App::IsAppCacheFile(const std::string& path) const {
    const auto p = CanonicalPathLow(path);
    for (const auto& dir : CacheFolders()) if (IsPathUnderDir(p, CanonicalPathLow(dir))) return true;
    return false;
}

struct ProxyReady {
    ICoreWebView2Environment* env = nullptr;
    ICoreWebView2WebResourceRequestedEventArgs* args = nullptr;
    ICoreWebView2Deferral* deferral = nullptr;
    int status = 502;
    std::string mime = "image/jpeg";
    std::string body;

    ~ProxyReady() {
        if (deferral) {
            deferral->Complete();
            deferral->Release();
            deferral = nullptr;
        }
        if (args) { args->Release(); args = nullptr; }
        if (env) { env->Release(); env = nullptr; }
    }
};

static std::string ExtractQueryParam(const std::string& url, const std::string& key) {
    size_t q = url.find('?');
    if (q == std::string::npos) return "";
    std::string qs = url.substr(q + 1);
    std::string needle = key + "=";
    size_t pos = 0;
    while (pos < qs.size()) {
        size_t amp = qs.find('&', pos);
        std::string part = (amp == std::string::npos) ? qs.substr(pos) : qs.substr(pos, amp - pos);
        if (StartsWith(part, needle)) return UrlDecodeUtf8(part.substr(needle.size()));
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return "";
}

static void BuildProxyRequestForSource(const std::string& srcId, std::string& targetUrl, Headers& hdrs,
                                       bool* allowHttpMediaOut = nullptr) {
    if (allowHttpMediaOut) *allowHttpMediaOut = false;
    if (srcId == "wallhaven") {
        hdrs.emplace_back("User-Agent", kSourceUA);
        hdrs.emplace_back("Referer", "https://wallhaven.cc/");
        return;
    }
    if (!srcId.empty()) {
        std::string raw;
        if (ReadFile(JoinPath(JoinPath(AppDataDir(), "sources"), SafeSlug(srcId, "custom") + ".json"), raw)) {
            bool ok = false;
            Json j = Json::Parse(raw, &ok);
            if (ok && j.isObj()) {
                if (allowHttpMediaOut) *allowHttpMediaOut = j.Bool("allowHttpMedia", false);
                ApplySourceDownloadHeaders(j, targetUrl, hdrs);
                return;
            }
        }
    }
    hdrs.emplace_back("User-Agent", kSourceUA);
}

static bool SourceAllowsHttpMedia(const std::string& srcId) {
    if (srcId.empty()) return false;
    std::string raw;
    if (!ReadFile(JoinPath(JoinPath(AppDataDir(), "sources"), SafeSlug(srcId, "custom") + ".json"), raw)) return false;
    bool ok = false;
    Json j = Json::Parse(raw, &ok);
    return ok && j.isObj() && j.Bool("allowHttpMedia", false);
}

struct MainResourceHandler : ComBase<ICoreWebView2WebResourceRequestedEventHandler> {
    ICoreWebView2Environment* env_ = nullptr;
    explicit MainResourceHandler(ICoreWebView2Environment* e) : env_(e) { if (env_) env_->AddRef(); }
    ~MainResourceHandler() { if (env_) env_->Release(); }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) override {
        if (!args || !env_) return S_OK;
        ICoreWebView2WebResourceRequest* req = nullptr;
        if (FAILED(args->get_Request(&req)) || !req) return S_OK;
        LPWSTR uri = nullptr;
        if (SUCCEEDED(req->get_Uri(&uri)) && uri) {
            std::string u = U(uri);
            CoTaskMemFree(uri);
            if (StartsWith(Lower(u), "https://imgproxy.ccwall.local/")) {
                std::string srcId = ExtractQueryParam(u, "src");
                std::string targetUrl = ExtractQueryParam(u, "url");
                const bool httpAllowed = !IsHttpsUrl(targetUrl) && IsSafeHttpUrl(targetUrl) && SourceAllowsHttpMedia(srcId);
                if (!IsHttpsUrl(targetUrl) && !httpAllowed) {
                    ICoreWebView2WebResourceResponse* resp = nullptr;
                    if (SUCCEEDED(env_->CreateWebResourceResponse(nullptr, 403, L"Forbidden", L"Content-Type: text/plain", &resp)) && resp) {
                        args->put_Response(resp);
                        resp->Release();
                    }
                } else {
                    ICoreWebView2Deferral* def = nullptr;
                    if (SUCCEEDED(args->GetDeferral(&def)) && def) {
                        auto* job = new ProxyReady();
                        job->env = env_; job->env->AddRef();
                        job->args = args; job->args->AddRef();
                        job->deferral = def;
                        App::I().EnqueueProxyTask([job, srcId, targetUrl]() mutable {
                            Headers hdrs;
                            BuildProxyRequestForSource(srcId, targetUrl, hdrs);
                            HttpResult r = HttpRequest("GET", targetUrl, hdrs, "", 15000, "", 16 * 1024 * 1024);
                            if (r.ok && r.status >= 200 && r.status < 300 && !r.body.empty()) {
                                job->status = 200;
                                job->mime = SniffImageMime(r.body, targetUrl);
                                job->body = std::move(r.body);
                            } else {
                                job->status = r.status > 0 ? r.status : 502;
                            }
                            HWND hw = App::I().Hwnd();
                            if (hw && IsWindow(hw)) {
                                if (!PostMessageW(hw, WM_APP_PROXY_READY, 0, (LPARAM)job)) {
                                    delete job;
                                }
                            } else {
                                delete job;
                            }
                        });
                    }
                }
            } else {
                size_t qp = u.find("?p=");
                if (qp != std::string::npos) {
                    size_t amp = u.find('&', qp + 3);
                    std::string rawP = (amp == std::string::npos) ? u.substr(qp + 3) : u.substr(qp + 3, amp - (qp + 3));
                    std::string path = UrlDecodeUtf8(rawP);
                    std::string mime = MediaMimeForExt(path);
                    if (!mime.empty() && FileExists(path) && App::I().IsAllowedLocalMediaPath(path)) {
                        IStream* st = nullptr;
                        if (SUCCEEDED(SHCreateStreamOnFileEx(W(path).c_str(), STGM_READ | STGM_SHARE_DENY_NONE,
                                                             FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &st)) && st) {
                            std::string hdrs = "Content-Type: " + mime + "\r\nAccess-Control-Allow-Origin: https://app.ccwall.local\r\nCache-Control: max-age=60\r\n";
                            ICoreWebView2WebResourceResponse* resp = nullptr;
                            if (SUCCEEDED(env_->CreateWebResourceResponse(st, 200, L"OK", W(hdrs).c_str(), &resp)) && resp) {
                                args->put_Response(resp);
                                resp->Release();
                            }
                            st->Release();
                        }
                    } else {
                        ICoreWebView2WebResourceResponse* resp = nullptr;
                        if (SUCCEEDED(env_->CreateWebResourceResponse(nullptr, 403, L"Forbidden", L"Content-Type: text/plain", &resp)) && resp) {
                            args->put_Response(resp);
                            resp->Release();
                        }
                    }
                }
            }
        }
        req->Release();
        return S_OK;
    }
};

void App::AuthorizeLocalPreviewPath(const std::string& path) {
    std::string c = CanonicalPathLow(path);
    if (c.empty()) return;
    std::lock_guard<std::mutex> g(allowedPreviewMu_);
    if (allowedPreviewPaths_.size() > 64) allowedPreviewPaths_.clear();
    allowedPreviewPaths_.insert(std::move(c));
}

bool App::IsAllowedLocalMediaPath(const std::string& path) {
    std::string canon = CanonicalPathLow(path);
    if (canon.empty()) return false;
    if (IsPathUnderDir(canon, CanonicalPathLow(AppDataDir()))) return true;
    if (FindOriginal({},path)) return true;
    const auto name = canon.substr(canon.find_last_of('\\') + 1);
    if (name.starts_with("media-") && name.find('.') == 70) {
        for (const auto& dir : CacheFolders())
            if (canon == JoinPath(CanonicalPathLow(dir), name) && ValidCacheFolder(dir)) return true;
    }
    {
        std::lock_guard<std::mutex> g(allowedPreviewMu_);
        if (allowedPreviewPaths_.count(canon)) return true;
    }
    std::string dlDir;
    {
        std::lock_guard<std::mutex> g(mu_);
        dlDir = settings_.Str("downloadDir", "");
        if (const Json* cur = settings_.Get("current"); cur && cur->isObj()) {
            for (const auto& kv : cur->o) {
                if (CanonicalPathLow(kv.second.Str("localPath", "")) == canon) return true;
            }
        }
        if (const Json* favs = settings_.Get("favorites"); favs && favs->isArr()) {
            for (const auto& f : favs->a) {
                if (CanonicalPathLow(f.Str("localPath", "")) == canon) return true;
            }
        }
        for (const auto& e : library_.a) {
            if (CanonicalPathLow(e.Str("localPath", "")) == canon) return true;
        }
    }
    if (!dlDir.empty() && IsPathUnderDir(canon, CanonicalPathLow(dlDir))) return true;
    Json sources = LoadCustomSourcesJson();
    for (const auto& s : sources.a) {
        if (!s.Bool("enabled", true)) continue;
        if (Lower(s.Str("type", "")) == "local_folder") {
            std::string fld = s.Str("folder", "");
            if (!fld.empty() && IsPathUnderDir(canon, CanonicalPathLow(fld))) return true;
        }
    }
    return false;
}

void App::EnqueueProxyTask(std::function<void()> fn) {
    if (shuttingDown_.load() || proxyPoolStop_.load()) return;
    {
        std::lock_guard<std::mutex> g(proxyPoolMu_);
        if (proxyWorkers_.empty()) {
            const int kWorkers = 6;
            for (int i = 0; i < kWorkers; ++i) {
                proxyWorkers_.emplace_back([this]() {
                    for (;;) {
                        std::function<void()> task;
                        {
                            std::unique_lock<std::mutex> lk(proxyPoolMu_);
                            proxyPoolCv_.wait(lk, [this]() { return proxyPoolStop_.load() || !proxyQueue_.empty(); });
                            if (proxyPoolStop_.load() && proxyQueue_.empty()) return;
                            task = std::move(proxyQueue_.front());
                            proxyQueue_.pop_front();
                        }
                        if (task) task();
                    }
                });
            }
        }
        proxyQueue_.push_back(std::move(fn));
    }
    proxyPoolCv_.notify_one();
}

void App::OnProxyReady(void* raw) {
    std::unique_ptr<ProxyReady> job(static_cast<ProxyReady*>(raw));
    if (!job) return;
    if (job->args && job->env && !shuttingDown_.load()) {
        if (job->status == 200 && !job->body.empty()) {
            IStream* st = SHCreateMemStream(reinterpret_cast<const BYTE*>(job->body.data()), (UINT)job->body.size());
            if (st) {
                std::string hdrs = "Content-Type: " + job->mime + "\r\nAccess-Control-Allow-Origin: https://app.ccwall.local\r\nCache-Control: max-age=3600\r\n";
                ICoreWebView2WebResourceResponse* resp = nullptr;
                if (SUCCEEDED(job->env->CreateWebResourceResponse(st, 200, L"OK", W(hdrs).c_str(), &resp)) && resp) {
                    job->args->put_Response(resp);
                    resp->Release();
                }
                st->Release();
            }
        } else {
            ICoreWebView2WebResourceResponse* resp = nullptr;
            int code = (job->status >= 400 && job->status < 600) ? job->status : 502;
            if (SUCCEEDED(job->env->CreateWebResourceResponse(nullptr, code, L"Error", L"Content-Type: text/plain", &resp)) && resp) {
                job->args->put_Response(resp);
                resp->Release();
            }
        }
    }
    // ~ProxyReady() reliably completes deferral and releases all COM pointers
}

// ------------------------------------------------------------------ helpers

static std::string FileUrl(const std::string& path) {
    std::string p = ReplaceAll(path, "\\", "/");
    if (!p.empty() && p[0] != '/') p = "/" + p;
    return "file://" + p;
}

static std::string BaseNameNoExt(const std::string& path) {
    std::string n = PathName(path);
    size_t dot = n.find_last_of('.');
    return dot == std::string::npos ? n : n.substr(0, dot);
}

static bool HasExt(const std::string& path, std::initializer_list<const char*> exts) {
    std::string lp = Lower(path);
    for (auto e : exts) if (EndsWith(lp, e)) return true;
    return false;
}

static bool IsVideoFile(const std::string& path) {
    return HasExt(path, {".mp4", ".webm", ".mkv", ".mov", ".avi", ".m4v"});
}

static std::wstring KnownPictures() {
    wchar_t buf[MAX_PATH] = {0};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES, nullptr, 0, buf))) return L"C:\\Pictures";
    return buf;
}

static std::string NowStamp() {
    SYSTEMTIME st{}; GetLocalTime(&st);
    char b[64];
    snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return b;
}

static std::string FmtSize(double bytes) {
    char b[64];
    if (bytes >= 1073741824.0) snprintf(b, sizeof b, "%.2f GB", bytes / 1073741824.0);
    else if (bytes >= 1048576.0) snprintf(b, sizeof b, "%.1f MB", bytes / 1048576.0);
    else if (bytes >= 1024.0) snprintf(b, sizeof b, "%.0f KB", bytes / 1024.0);
    else snprintf(b, sizeof b, "%.0f B", bytes);
    return b;
}

static Json OriginalGallery(const std::string& filter = "all", const std::string& q = "") {
    Json rows = Json::Arr();
    if (filter == "video") return rows;
    for (const auto& art : Originals()) {
        if (!q.empty() && Lower(art.title+" "+art.tags+" "+art.key+" 1672x941 爬爬原创").find(q) == std::string::npos) continue;
        if (!FileExists(art.path)) continue;
        Json item = Json::Obj();
        item.SetS("id",art.id);
        item.SetS("title",art.title);
        item.SetS("kind","home");
        RefreshOriginal(item);
        item.SetB("isVideo",false);
        item.SetN("rw",1672);
        item.SetN("rh",941);
        const double bytes = (double)FileSizeBytes(art.path);
        item.SetN("fileBytes",bytes);
        item.SetS("fileMb",FmtSize(bytes));
        rows.a.push_back(std::move(item));
    }
    return rows;
}

static std::string JoinString(const std::vector<std::string>& items, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) out += sep;
        out += items[i];
    }
    return out;
}

// ------------------------------------------------------------------ App basics

App& App::I() {
    static App app;
    return app;
}

// The older "yes-v1" prompt explicitly covered stable builds only.
// Retain refusals for every channel. Never expand an old opt-in to new channels.
static bool UsageAccepted(const Json& settings, const std::string& choice) {
    const Json* saved = settings.Get("usageOptIn");
    return kReleaseChannel[0] && saved && saved->type == Json::BOOL && saved->b &&
        (choice == "yes-official-v2" || (choice == "yes-v1" && std::string(kReleaseChannel) == "stable"));
}

static bool UsageChoiceNeeded(const Json& settings) {
    if (!kReleaseChannel[0]) return false;
    std::string choice;
    ReadFile(JoinPath(AppDataDir(), "usage-consent.txt"), choice);
    return choice != "no" && !UsageAccepted(settings, choice);
}

bool App::Init(HINSTANCE hinst, HWND hwnd, bool startHidden, bool safeMode) {
    const ULONGLONG initStart = GetTickCount64();
    startupTick_ = initStart;
    deferredInitDone_ = false;
    hinst_ = hinst;
    hwnd_ = hwnd;
    startHidden_ = startHidden;
    safeMode_ = safeMode;
    EnsureDir(AppDataDir());
    // Only a missing file means a new install. Do not start services under
    // default preferences when we couldn't read an existing user's choices.
    while (!LoadSettings()) {
        if (MessageBoxW(hwnd_, L"无法读取 settings.json，原设置、收藏和播放列表已保留。请解除文件占用或恢复有效的设置文件，再重试。取消将退出本次启动。",
                        L"爬爬壁纸 · 读取设置失败", MB_RETRYCANCEL | MB_ICONWARNING) != IDRETRY) return false;
    }
    // Fetch in parallel with the library and WebView, including tray-only logins.
    if (kReleaseChannel[0] && settings_.Bool("autoCheckUpdate", true)) HandleCheckUpdate(false);
    // Only an explicit choice can create the second record. Never infer consent
    // from a legacy value, an imported settings snapshot, or an unreadable file.
    std::string usageChoice;
    ReadFile(JoinPath(AppDataDir(), "usage-consent.txt"), usageChoice);
    const bool optedIn = UsageAccepted(settings_, usageChoice);
    usageEnabled_.store(optedIn);
    settings_.SetB("usageOptIn",optedIn);
    nextUsageTick_=startupTick_+12000;
    LoadLibraryData();
    while (!libraryLoaded_ && MessageBoxW(hwnd_,
            L"暂时无法读取 library.json。请解除文件占用后重试，或取消并以只读方式打开本地库。原文件会保留。",
            L"爬爬壁纸 · 读取本地库失败", MB_RETRYCANCEL | MB_ICONWARNING) == IDRETRY)
        LoadLibraryData();
    RestoreWindowBounds();
    themeDark_ = ResolveThemeDarkSetting(settings_);
    ApplyWindowTheme(themeDark_);
    // Synchronously flush WM_APP_THEME before ShowWindow so Light theme NEVER flashes black on frame 0!
    if (hwnd_) SendMessageW(hwnd_, WM_APP_THEME, themeDark_ ? 1 : 0, 0);
    // Overlap WebView2 async startup with engine init & tray setup for fast T1/T2 cold boot!
    if (!startHidden_) {
        uiShownOnce_ = true;
        mainWinState_ = MainWinState::Foreground;
        ShowWindow(hwnd_, SW_SHOW);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
        CreateWebView();
    } else {
        mainWinState_ = MainWinState::TrayHidden;
    }
    ApplyEngineSettings();
    CreateDefaults();
    SetPriority(settings_.Str("priority", "normal"));
#ifdef PAPA_STORE
    confirmedStartup_ = settings_.Bool("autostart", false);
    taskPresent_.store(confirmedStartup_);
#else
    const bool autostartWanted = settings_.Bool("autostart", false);
    const bool delayWanted = settings_.Bool("autostartDelay", false);
    taskPresent_.store(autostartWanted && delayWanted);
    const std::wstring exe = W(ExePath());
    const std::wstring expected = L"\"" + exe + L"\" --autostart --minimized";
    std::wstring runValue;
    const bool hasRunKey = ReadRunAutostart(runValue);
    const bool runMatches = hasRunKey && runValue == expected;
    // Item 08: skip schtasks / registry writes when current autostart state already matches config!
    if ((autostartWanted && !delayWanted && !runMatches) || (!autostartWanted && hasRunKey)) {
        RegAutostartSet(autostartWanted);
    }
#endif
    settings_.SetB("autostart", RegAutostartGet());
    if (startHidden_) hiddenSince_ = GetTickCount64();
    StartThumbWorker();
    eng_.SetPondSettingsCallback([this](const std::string& value, int monitor, int rate) {
        if ((rate == 30 || rate == 60) && rate != settings_.Num("sceneFps",30)) {
            settings_.SetN("sceneFps", rate);
            eng_.SetSceneTargetFps(rate);
            SaveSettings();
            EmitSettings();
            EmitEngine();
        }
        Json msg = Json::Obj(), props = Json::Obj();
        props.SetS("pondSettings", value);
        msg.SetS("sceneId", "koi-pond");
        msg.SetN("monitor", eng_.MonitorCount()>1 ? monitor : -1);
        msg.Set("props", props);
        HandleSceneUpdateProps(msg);
        if (webview_) HandleSceneList();
    });
    eng_.SetSceneErrorCallback([this](const std::string& reason) {
        UpdateMouseHook();
        EmitEngine();
        SendToast(reason, "error");
    });
    eng_.SetAttachAlertCallback([this](const std::string& reason) {
        SendToast(reason, "error");
    });
    eng_.SetReattachedCallback([this]() {
        RestoreCurrent();
        EmitEngine();
    });
    if (!safeMode_) eng_.Init(hinst_);
    ApplyEngineSettings();
    const ULONGLONG restoreStart = GetTickCount64();
    if (!safeMode_) RestoreCurrent();
    UpdateMouseHook();
    const ULONGLONG now = GetTickCount64();
    LogSummary("startup init_to_restore_ms=" + std::to_string(now - initStart) +
               " restore_dispatch_ms=" + std::to_string(now - restoreStart) +
               " monitors=" + std::to_string(eng_.MonitorCount()) +
               " hidden=" + (startHidden_ ? "1" : "0"));
#ifdef PAPA_STORE
    SyncStoreStartup(-1);
#else
    // 异步校验计划任务真实存在性，不阻塞首屏挂载，同时同步自启真实状态
    if (startupRequest_.load() == 0) {
        activeBgTasks_.fetch_add(1);
        std::thread([this]() {
            struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
            if (shuttingDown_.load() || startupRequest_.load()) return;
            DWORD rc = DWORD(-1);
            const bool present = RunHiddenProcess(L"schtasks.exe /Query /TN \"" + std::wstring(kTaskName) + L"\"", &rc, 6000);
            // A timeout or process failure does not establish that the task is absent.
            if ((present || rc == 1) && !shuttingDown_.load())
                PostMessageW(hwnd_, WM_APP_AUTOSTART, 0, present ? 1 : 0);
        }).detach();
    }
#endif
    StartTray();
    if (startHidden_) {
        char v[16] = {0};
        DWORD n = GetEnvironmentVariableA("CCWALL_HIDDEN_WEBVIEW", v, (DWORD)sizeof(v));
        if (n > 0 && std::atoi(v) != 0) CreateWebView();
    }
    autoMuteEnabled_.store(settings_.Bool("autoMuteOther", true));
    audioThread_ = std::thread([this]() {
        HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IMMDeviceEnumerator* enumerator = nullptr;
        CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                         __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
        ULONGLONG lastCheck = 0;
        while (!shuttingDown_.load()) {
            const bool en = autoMuteEnabled_.load();
            const ULONGLONG tick = GetTickCount64();
            if (!en) {
                otherAudioDetected_.store(false);
                lastCheck = 0;
            } else if (lastCheck == 0 || tick - lastCheck >= 1800) {
                lastCheck = tick;
                if (!enumerator) {
                    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                     __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
                }
                otherAudioDetected_.store(OtherAudioActiveWithEnumerator(enumerator));
            }
            for (int i = 0; i < 6 && !shuttingDown_.load(); ++i) Sleep(50);
        }
        if (enumerator) enumerator->Release();
        if (SUCCEEDED(hrCom)) CoUninitialize();
    });
    return true;
}

void App::Shutdown() {
    if (shuttingDown_.exchange(true)) return;
    CancelUpdate(false);
    hardwareAccess_.clear();
    hardwareSampler_.SetActive(false);
    audioAccess_.clear();
    audioSpectrumSampler_.setActive(false);
    SetAudioTimerActive(false);
    RemoveMouseHook();
    StopThumbWorker();
    proxyPoolStop_.store(true);
    proxyPoolCv_.notify_all();
    for (auto& t : proxyWorkers_) {
        if (t.joinable()) t.join();
    }
    proxyWorkers_.clear();
    if (audioThread_.joinable()) audioThread_.join();
    for (int w = 0; w < 30 && activeBgTasks_.load() > 0; ++w) Sleep(50);
    {
        std::lock_guard<std::mutex> lock(pendingImportMu_);
        for (const auto& pair : pendingSceneImports_) DeleteDirRecursive(pair.second.stagedDir);
        pendingSceneImports_.clear();
    }
    SaveWindowBounds();
    SaveSettings();
    SaveLibrary();
    if (trayAdded_) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof nid;
        nid.hWnd = hwnd_;
        nid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        trayAdded_ = false;
    }
    if (controller_) {
        auto* c = static_cast<ICoreWebView2Controller*>(controller_);
        c->Close();
        c->Release();
        controller_ = nullptr;
    }
    if (webview_) {
        static_cast<ICoreWebView2*>(webview_)->Release();
        webview_ = nullptr;
    }
    if (env_) {
        static_cast<ICoreWebView2Environment*>(env_)->Release();
        env_ = nullptr;
    }
    eng_.Shutdown();
    if (webviewLoader_) { FreeLibrary(webviewLoader_); webviewLoader_ = nullptr; }
}

Json App::DefaultSettings() const {
    Json s = Json::Obj();
    s.SetS("theme", "dark");
    s.SetS("accent", "#8f96a3");
    s.SetS("skin", "obsidian");
    s.SetB("staticBackground", false);
    s.SetB("staticBackgroundV12Migrated", true);
    s.SetB("v18Migrated", true);
    s.SetB("accentAuto", false);
    s.SetS("activeSource", kOriginalSource);
    s.Set("disabledSources", Json::Arr());
    s.Set("themeOverrides", Json::Obj());
    s.SetN("volume", 0);
    s.SetB("muted", true);
    s.SetB("energySave", true);
    s.SetB("autoMuteOther", true);
    s.SetB("maximizedPause", false);
    s.SetB("smartCover", true);
    s.SetB("batteryPause", true);
    s.SetS("fit", "cover");
    s.SetN("speed", 1.0);
    s.SetN("brightness", 0);
    s.SetN("contrast", 0);
    s.SetN("saturation", 0);
    s.SetN("hue", 0);
    s.SetB("autostart", false);
    s.SetB("autostartDelay", false);
    s.SetB("webviewSleep", true);
    s.SetN("webviewSleepDelay", 10);
    s.SetB("sceneInteractive", true);
    s.SetN("sceneFps", 30);
    s.SetB("autoCheckUpdate", true);
    s.SetS("skippedVersion", "");
    s.SetS("priority", "normal");
    s.SetB("closeToTray", true);
    s.SetS("downloadDir", JoinPath(U(KnownPictures()), kDefaultDownloadFolder));
    s.SetS("previewAuto", "hover");
    s.SetS("fx", "full");
    s.SetN("fxIntensity", 70);
    s.SetN("columns", 4);
    s.SetN("interval", 30);
    s.SetS("playlistId", "");
    s.Set("rules", Json::Arr());
    s.Set("playlists", Json::Arr());
    s.Set("favorites", Json::Arr());
    s.Set("current", Json::Obj());
    s.SetB("userPaused", false);
    return s;
}

void App::CreateDefaults() {
    if (!settings_.isObj()) settings_ = DefaultSettings();
    Json d = DefaultSettings();
    for (auto& kv : d.o) {
        if (!settings_.Get(kv.first)) settings_.Set(kv.first, kv.second);
    }
}

// Distinguish a genuinely absent file from an unreadable, empty or damaged one.
static bool ReadUserJson(const std::string& path, bool array, Json& target) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (attempt) Sleep(75 * attempt);
        const DWORD attr = GetFileAttributesW(W(path).c_str());
        if (attr == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) {
            if (attempt) return false;
            target = array ? Json::Arr() : Json::Obj();
            return true;
        }
        std::string raw;
        if (!ReadFile(path, raw)) continue;
        bool ok = false;
        Json j = Json::Parse(raw, &ok);
        if (!ok || !(array ? j.isArr() : j.isObj())) return false;
        target = std::move(j);
        return true;
    }
    return false;
}

bool App::LoadSettings() {
    settingsLoaded_ = ReadUserJson(JoinPath(AppDataDir(), "settings.json"), false, settings_);
    if (!settingsLoaded_) return false;
    // Set this before filling defaults or consuming the installer's startup intent.
    // An unattended tray launch can save settings before the first visible window.
    // Older releases saved user settings but never offered the tour. Only an
    // explicit completion of the desktop preferences should suppress it.
    const auto* welcome = settings_.Get("welcomePending");
    if (!welcome || welcome->type != Json::BOOL) settings_.SetB("welcomePending", true);
    // Repair already-saved media in memory without changing source IDs or source files.
    for (auto& [key,list] : settings_.o) {
        if (key=="favorites" && list.isArr()) for (auto& item : list.a) { UpgradeLumeItem(item); RefreshOriginal(item); }
        if (key=="current" && list.isObj()) for (auto& pair : list.o) { UpgradeLumeItem(pair.second); RefreshOriginal(pair.second); }
    }
    bool needMigrateStaticBg = settings_.isObj() && !settings_.Get("staticBackgroundV12Migrated");
    bool needMigrateV18 = settings_.isObj() && !settings_.Get("v18Migrated");
    CreateDefaults();
    bool dirty = false;
    if (needMigrateStaticBg) {
        settings_.SetB("staticBackground", false);
        settings_.SetB("staticBackgroundV12Migrated", true);
        dirty = true;
    }
    if (needMigrateV18) {
        if (settings_.Str("priority", "normal") == "above") settings_.SetS("priority", "normal");
        if ((int)settings_.Num("webviewSleepDelay", 10) == 20) settings_.SetN("webviewSleepDelay", 10);
        settings_.SetB("v18Migrated", true);
        dirty = true;
    }
    // Retired built-ins fall back without removing custom source files or favorites.
    const auto oldProvider = settings_.Str("activeSource", kOriginalSource);
    if (oldProvider == "hao" || oldProvider == "bing") {
        settings_.SetS("activeSource", kOriginalSource);
        dirty = true;
    }
#ifdef PAPA_STORE
    if (dirty) SaveSettings();
#else
    // The installer registers the chosen startup mechanism immediately, without
    // editing existing settings.json. Consume its edition-specific one-time intent
    // before startup reconciliation can undo that registry/task change.
    const std::string startupIntent=JoinPath(AppDataDir(),"installer_autostart.pending");
    std::string intent;
    const bool hasIntent=ReadFile(startupIntent,intent) &&
        (Trim(intent)=="1" || Trim(intent)=="0");
    if (hasIntent) {
        settings_.SetB("autostart",Trim(intent)=="1");
        dirty=true;
    }
    if (dirty) SaveSettings();
    if (hasIntent) {
        // Keep the marker for a retry if an atomic settings write failed.
        std::string saved;
        bool ok=false;
        if (ReadFile(JoinPath(AppDataDir(),"settings.json"),saved)) {
            Json verified=Json::Parse(saved,&ok);
            const auto* choice=verified.Get("autostart");
            if (ok && choice && choice->type==Json::BOOL && choice->b==(Trim(intent)=="1"))
                DeleteFileW(W(startupIntent).c_str());
        }
    }
#endif
    const auto cacheFolder = settings_.Str("wallpaperCacheDir");
    if (!CustomCacheFolder(cacheFolder)) settings_.SetS("wallpaperCacheDir", DefaultCacheFolder());
    RefreshCacheFolders();
    // Keep the playlist current when a saved item points to a deleted file.
    if (settings_.Str("downloadDir", "").empty()) settings_.SetS("downloadDir", JoinPath(U(KnownPictures()), kDefaultDownloadFolder));
    return true;
}

bool App::SaveSettings() {
    if (!settingsLoaded_) return false;
    std::lock_guard<std::mutex> g(mu_);
    return AtomicWriteFile(JoinPath(AppDataDir(), "settings.json"), settings_.Dump());
}

void App::LoadLibraryData() {
    if (libraryLoaded_) return;
    if (!ReadUserJson(JoinPath(AppDataDir(), "library.json"), true, library_)) {
        if (!library_.isArr()) library_ = Json::Arr();
        return; // Deferred boot can retry. Never write defaults over unreadable data.
    }
    libraryLoaded_ = true;
    if (NormalizeLibrary(library_, [](const std::string& path){return FileExists(path);}))
        SaveLibrary();
}

bool App::SaveLibrary() {
    if (!libraryLoaded_) return false;
    std::lock_guard<std::mutex> g(mu_);
    const std::string path = JoinPath(AppDataDir(), "library.json");
    const std::string data = library_.Dump();
    std::string previous;
    if (FileExists(path)) {
        if (!ReadFile(path, previous)) return false;
        if (previous == data) return true;
        if (previous.size() > data.size()) {
            bool valid = false;
            if (!Json::Parse(previous, &valid).isArr() || !valid ||
                !AtomicWriteFile(path + ".bak", previous)) return false;
        }
    }
    return AtomicWriteFile(path, data);
}

void App::ApplyEngineSettings() {
    eng_.SetFit(settings_.Str("fit", "cover"));
    eng_.SetSpeed(settings_.Num("speed", 1.0));
    eng_.SetColor(settings_.Num("brightness", 0), settings_.Num("contrast", 0),
                  settings_.Num("saturation", 0), settings_.Num("hue", 0));
    userPaused_ = settings_.Bool("userPaused", false);
    eng_.SetSceneTargetFps((int)settings_.Num("sceneFps", 30));
    eng_.SetSceneDeepSleep(settings_.Bool("sceneDeepSleep", true), (int)settings_.Num("sceneDeepSleepDelay", 30));
    EvaluatePause();
}

// ------------------------------------------------------------------ WebView2

void App::CreateWebView() {
    if (shuttingDown_.load() || webview_ || controller_ || env_ || webViewInitializing_) return;
    webViewInitializing_ = true;
    // Security & memory hardening: lean renderer + virtual HTTPS hosts.
    std::wstring wvArgs = L"--autoplay-policy=no-user-gesture-required "
                          L"--js-flags=--max-old-space-size=128 --renderer-process-limit=1 "
                          L"--disable-background-networking --disable-extensions "
                          L"--disable-features=Translate,BackForwardCache,MediaRouter,OptimizationHints";
    if (const wchar_t* dbgPort = _wgetenv(L"CCWALL_DEBUG_PORT")) {
        if (*dbgPort) wvArgs += std::wstring(L" --remote-debugging-port=") + dbgPort;
    }
    SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", wvArgs.c_str());
    std::wstring dll = W(JoinPath(ExeDir(), "WebView2Loader.dll"));
    webviewLoader_ = LoadLibraryW(dll.c_str());
    if (!webviewLoader_) webviewLoader_ = LoadLibraryW(L"WebView2Loader.dll");
    if (!webviewLoader_) {
        webViewInitializing_ = false;
        PostEvent(Json::Obj());
        return;
    }
    using Fn = HRESULT (STDAPICALLTYPE *)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                          ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
    auto create = (Fn)GetProcAddress(webviewLoader_, "CreateCoreWebView2EnvironmentWithOptions");
    if (!create) { webViewInitializing_ = false; LogNative("CreateCoreWebView2EnvironmentWithOptions not found"); return; }
    std::string dataUtf8 = JoinPath(AppDataDir(), "WebView2");
    EnsureDir(dataUtf8);
    std::wstring data = W(dataUtf8);
    auto* h = new EnvHandler();
    HRESULT hr = create(nullptr, data.c_str(), nullptr, h);
    h->Release();
    LogNative("create env hr=" + std::to_string((long long)hr) + " data=" + dataUtf8);
    if (FAILED(hr)) {
        webViewInitializing_ = false;
        SendToast("WebView2 初始化失败，请确认系统已安装 WebView2 Runtime", "error");
    }
}

void App::DestroyWebView() {
    updateUiReady_ = false;
    updateDialogOpen_ = false;
    webReady_ = false;
    lastWindowState_ = -1;
    hardwareAccess_.clearPreview();
    audioAccess_.clearPreview();
    TickHardware(GetTickCount64());
    TickAudio(GetTickCount64());
    webViewInitializing_ = false;
    {
        std::lock_guard<std::mutex> g(qmu_);
        queue_.clear();
    }
    if (controller_) {
        auto* c = static_cast<ICoreWebView2Controller*>(controller_);
        c->Close();
        c->Release();
        controller_ = nullptr;
    }
    if (webview_) {
        static_cast<ICoreWebView2*>(webview_)->Release();
        webview_ = nullptr;
    }
    if (env_) {
        static_cast<ICoreWebView2Environment*>(env_)->Release();
        env_ = nullptr;
    }
    {
        std::lock_guard<std::mutex> bg(browseMu_);
        browse_.clear();
        browseOrder_.clear();
    }
    TrimProcessMemory();
}

void App::OnEnvReady(void* envPtr) {
    LogNative("OnEnvReady");
    if (shuttingDown_.load() || !webViewInitializing_) return;
    if (!hwnd_ || !IsWindow(hwnd_)) {
        webViewInitializing_ = false;
        LogNative("OnEnvReady aborted: hwnd invalid");
        return;
    }
    auto* env = static_cast<ICoreWebView2Environment*>(envPtr);
    env_ = env;
    env->AddRef();
    auto* h = new ControllerHandler();
    HRESULT hr = env->CreateCoreWebView2Controller(hwnd_, h);
    h->Release();
    LogNative("CreateCoreWebView2Controller hr=" + std::to_string((long long)hr) + " hwnd=" + std::to_string((long long)(uintptr_t)hwnd_));
    if (FAILED(hr)) {
        webViewInitializing_ = false;
        if (env_) { static_cast<ICoreWebView2Environment*>(env_)->Release(); env_ = nullptr; }
    }
}

static const wchar_t* kPreviewConsentBridge = LR"CCPREVIEW((function(){
  'use strict';
  // This is only a document-bound, receive-only preview capability relay.
  // No native IPC, host calls, audio collection, storage or network access.
  if (window===window.top || window.parent!==window.top) return;
  if (location.origin!=='https://scenes.ccwall.local' &&
      location.origin!=='https://userscenes.ccwall.local') return;
  const appOrigin='https://app.ccwall.local';
  let documentId;
  try {
    const bytes=new Uint8Array(24);
    crypto.getRandomValues(bytes);
    documentId=Array.from(bytes,x=>x.toString(16).padStart(2,'0')).join('');
  } catch (_) { return; }
  let boundPort=null;
  let boundNonce='';
  let lastAudio=0;
  let hardwareActive=false, previewPaused=false, frameCount=0, frameStart=0;
  const resetReport=()=>{frameCount=0;frameStart=0;};
  // Optional, scene-explicit drawing telemetry on the existing document port.
  // No inferred rAF FPS, hardware reads, or native API. Non-consented,
  // paused/hidden or stale documents cannot report an active preview.
  window.__ccwallPreviewReportFrame=function(){
    if(!boundPort||!hardwareActive||previewPaused||document.hidden){resetReport();return;}
    const now=performance.now();
    if(!frameStart)frameStart=now;
    frameCount++;
    const elapsedMs=now-frameStart;
    if(!Number.isFinite(elapsedMs)||elapsedMs>5000){resetReport();return;}
    if(elapsedMs>=850){
      try{boundPort.postMessage({frameReport:1,documentId,nonce:boundNonce,frames:frameCount,elapsedMs});}catch(_){}
      resetReport();
    }
  };
  const forwarded=new WeakSet();
  const finite=(n,lo,hi)=>typeof n==='number'&&Number.isFinite(n)&&n>=lo&&n<=hi;
  const cleanAudio=v=>{
    if(!v||!Array.isArray(v.bins)||v.bins.length!==128)return null;
    const bins=Array.from(v.bins);
    if(!bins.every(n=>finite(n,0,1))||!['low','mid','high','rms'].every(k=>finite(v[k],0,1)))return null;
    return {bins,low:v.low,mid:v.mid,high:v.high,rms:v.rms};
  };
  const ranges={cpuPercent:[0,100],gpuPercent:[0,100],cpuTemperatureC:[-50,200],gpuTemperatureC:[-50,200],
    thermalZoneC:[-50,200],memoryUsedMiB:[0,67108864],memoryTotalMiB:[0,67108864],
    processTreePrivateMiB:[0,67108864],processTreeWorkingSetMiB:[0,67108864],sampleAgeMs:[0,300000]};
  function cleanMetrics(v) {
    if(!v||typeof v!=='object'||Array.isArray(v))return null;
    const out={};
    for(const [k,[lo,hi]] of Object.entries(ranges))out[k]=finite(v[k],lo,hi)?v[k]:null;
    for(const k of ['available','processTreePartial','gpuPartial'])if(typeof v[k]==='boolean')out[k]=v[k];
    if(v.gpuMethod==='busiest-physical-engine')out.gpuMethod=v.gpuMethod;
    if(v.thermalZoneMethod==='ACPI-thermal-zone'||v.thermalZoneMethod==='unavailable')out.thermalZoneMethod=v.thermalZoneMethod;
    return out;
  }
  function receive(v) {
    if(!v||v.__ccwallScene!==true||v.scope!=='preview')return;
    let data;
    if(v.type==='audioSpectrum'){
      if(!['active','paused','revoked','unavailable','starting'].includes(v.status)||
         !Number.isSafeInteger(v.__audioSequence)||v.__audioSequence<lastAudio||
         (v.__audioSequence===lastAudio&&v.status==='active'))return;
      let status=v.status;
      if(status==='active'&&document.hidden)status='paused';
      const spectrum=status==='active'?cleanAudio(v.spectrum):null;
      if(status==='active'&&spectrum===null)status='unavailable';
      lastAudio=v.__audioSequence;
      data={__ccwallScene:true,type:'audioSpectrum',scope:'preview',status,monitor:null,
        spectrum,__audioSequence:v.__audioSequence};
    }else if(v.type==='hardware'){
      if(!['active','paused','revoked','unavailable'].includes(v.status))return;
      const status=v.status==='active'&&document.hidden?'paused':v.status;
      const active=status==='active';
      if(hardwareActive!==active){hardwareActive=active;resetReport();}
      if(!active)resetReport();
      data={__ccwallScene:true,type:'hardware',scope:'preview',status,monitor:null,
        targetFps:active&&finite(v.targetFps,1,240)?v.targetFps:null,
        drawFps:active&&finite(v.drawFps,0,240)?v.drawFps:null,
        metrics:active?cleanMetrics(v.metrics):null};
    }else return;
    // Keep the documented SDK/legacy scene event contract, but deliver only
    // through an upstream port that belongs to this specific document.
    const event=new MessageEvent('message',{data,source:window.parent,origin:appOrigin});
    forwarded.add(event);
    window.dispatchEvent(event);
  }
  window.addEventListener('message',e=>{
    const m=e.data;
    // Capability values must not use the bare WindowProxy message path.
    // Suppress accidentally forwarded packets even before scene listeners.
    if (!forwarded.has(e) && m && m.__ccwallScene===true &&
        (m.type==='hardware'||m.type==='audioSpectrum')) {
      e.stopImmediatePropagation();
      return;
    }
    if(e.source!==window.parent||e.origin!==appOrigin||!m||m.__ccwallScene!==true)return;
    if(m.type==='state'&&typeof m.paused==='boolean'){
      if(previewPaused!==m.paused){previewPaused=m.paused;resetReport();}
      return;
    }
    if(m.type!=='previewHello'||typeof m.nonce!=='string'||!/^[0-9a-f]{48}$/.test(m.nonce)||
       typeof m.url!=='string'||m.url!==location.href||document.readyState!=='complete'||boundPort)return;
    try{
      const channel=new MessageChannel();
      boundPort=channel.port1;
      boundNonce=m.nonce;
      hardwareActive=false;resetReport();
      boundPort.onmessage=e=>receive(e.data);
      boundPort.start();
      // The child creates the channel. A later navigation cannot acquire an
      // old port from an in-flight parent->WindowProxy transfer.
      window.parent.postMessage({__ccwallPreviewReady:m.nonce,documentId,url:location.href},
                                appOrigin,[channel.port2]);
    }catch(_){if(boundPort)boundPort.close();boundPort=null;boundNonce='';}
  },true);
  function localClear(status){
    if(!boundPort)return;
    receive({__ccwallScene:true,type:'hardware',scope:'preview',status});
    receive({__ccwallScene:true,type:'audioSpectrum',scope:'preview',status,__audioSequence:lastAudio});
  }
  document.addEventListener('visibilitychange',()=>{resetReport();if(document.hidden)localClear('paused');});
  window.addEventListener('pagehide',()=>{
    if(boundPort){
      localClear('revoked');
      try{boundPort.postMessage({documentEnded:boundNonce,documentId});}catch(_){}
      boundPort.close();
    }
    boundPort=null;boundNonce='';lastAudio=0;hardwareActive=false;previewPaused=true;resetReport();
  });
})();)CCPREVIEW";

void App::OnControllerReady(void* ctrlPtr) {
    LogNative("OnControllerReady");
    if (shuttingDown_.load() || !webViewInitializing_ || !ctrlPtr) {
        return;
    }
    webViewInitializing_ = false;
    auto* c = static_cast<ICoreWebView2Controller*>(ctrlPtr);
    controller_ = c;
    c->AddRef();
    ICoreWebView2* wv = nullptr;
    if (FAILED(c->get_CoreWebView2(&wv)) || !wv) return;
    webview_ = wv;
    ApplyWindowTheme(themeDark_);
    ICoreWebView2Settings* st = nullptr;
    if (SUCCEEDED(wv->get_Settings(&st)) && st) {
        st->put_IsStatusBarEnabled(FALSE);
        st->put_AreDefaultContextMenusEnabled(FALSE);
        st->put_IsZoomControlEnabled(FALSE);
        st->put_AreDevToolsEnabled(FALSE);
        st->put_IsBuiltInErrorPageEnabled(FALSE);
        st->Release();
    }
    auto* mh = new WebMessageHandler();
    EventRegistrationToken tok{};
    wv->add_WebMessageReceived(mh, &tok);
    mh->Release();
    auto* nsh = new MainNavStartingHandler();
    wv->add_NavigationStarting(nsh, &tok);
    nsh->Release();
    auto* nwh = new MainNewWindowHandler();
    wv->add_NewWindowRequested(nwh, &tok);
    nwh->Release();
    auto* nh = new NavHandler();
    wv->add_NavigationCompleted(nh, &tok);
    nh->Release();

    // Virtual host mappings for main UI, scenes, thumbnails & controlled local media previews
    std::string webDir = JoinPath(ExeDir(), "web");
    std::string builtinScenesDir = JoinPath(ExeDir(), "scenes");
    std::string userScenesDir = JoinPath(AppDataDir(), "scenes");
    std::string thumbsDir = JoinPath(AppDataDir(), "thumbs");
    std::string mascotsDir = JoinPath(AppDataDir(), "mascots");
    EnsureDir(userScenesDir);
    EnsureDir(thumbsDir);
    EnsureDir(mascotsDir);
    ICoreWebView2_3* wv3 = nullptr;
    if (SUCCEEDED(wv->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&wv3)) && wv3) {
        wv3->SetVirtualHostNameToFolderMapping(L"app.ccwall.local", W(webDir).c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        wv3->SetVirtualHostNameToFolderMapping(L"scenes.ccwall.local", W(builtinScenesDir).c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        wv3->SetVirtualHostNameToFolderMapping(L"userscenes.ccwall.local", W(userScenesDir).c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        wv3->SetVirtualHostNameToFolderMapping(L"thumbs.ccwall.local", W(thumbsDir).c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        wv3->SetVirtualHostNameToFolderMapping(L"mascots.ccwall.local", W(mascotsDir).c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        wv3->Release();
    }
    if (env_) {
        wv->AddWebResourceRequestedFilter(L"https://localfile.ccwall.local/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        wv->AddWebResourceRequestedFilter(L"https://imgproxy.ccwall.local/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        auto* rh = new MainResourceHandler(static_cast<ICoreWebView2Environment*>(env_));
        wv->add_WebResourceRequested(rh, &tok);
        rh->Release();
    }

    // Enable WebView2 external file drag-and-drop so JS can pass ICoreWebView2File via postMessageWithAdditionalObjects.
    ICoreWebView2Controller4* c4 = nullptr;
    if (SUCCEEDED(c->QueryInterface(__uuidof(ICoreWebView2Controller4), (void**)&c4)) && c4) {
        c4->put_AllowExternalDrop(TRUE);
        c4->Release();
    }
    themeDark_ = ResolveThemeDarkSetting(settings_);
    ApplyWindowTheme(themeDark_);
    // Item 04/20: inject exact theme on document creation BEFORE Navigate so Light mode has ZERO dark flash!
    {
        const std::wstring themeInitJs = themeDark_
            ? L"try{window.__ccInitTheme='dark';document.documentElement.dataset.theme='dark';document.documentElement.style.background='#090a0e';}catch(e){}"
            : L"try{window.__ccInitTheme='light';document.documentElement.dataset.theme='light';document.documentElement.style.background='#f2f3f7';}catch(e){}";
        wv->AddScriptToExecuteOnDocumentCreated(themeInitJs.c_str(), nullptr);
        // No native authority in child docs. Registration failure is fail-closed.
        wv->AddScriptToExecuteOnDocumentCreated(kPreviewConsentBridge, nullptr);
    }
    ResizeWebView();
    c->put_IsVisible(TRUE);
    std::string url = "https://app.ccwall.local/index.html";
    wv->Navigate(W(url).c_str());
    LogNative("Navigate " + url);
}

void App::ResizeWebView() {
    if (!controller_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    static_cast<ICoreWebView2Controller*>(controller_)->put_Bounds(rc);
}

void App::OnResize(WPARAM sizeType) {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    if (sizeType == SIZE_MINIMIZED) {
        // Item 03: normal minimize keeps main WebView2 alive (soft suspend + stop previews), NEVER 10s hard-destroy!
        if (mainWinState_ != MainWinState::Minimized && mainWinState_ != MainWinState::WebViewSleeping) {
            mainWinState_ = MainWinState::Minimized;
            TickHardware(GetTickCount64());
            TickAudio(GetTickCount64());
            hiddenSince_ = 0;
            if (webReady_ && webview_) {
                ExecuteScript("{\"type\":\"window_hidden\"}");
            }
            if (controller_) {
                static_cast<ICoreWebView2Controller*>(controller_)->put_IsVisible(FALSE);
            }
            if (webview_) {
                ICoreWebView2_3* wv3 = nullptr;
                if (SUCCEEDED(static_cast<ICoreWebView2*>(webview_)->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&wv3)) && wv3) {
                    lastSuspendStatus_ = "最小化挂起中";
                    struct MinSuspendHandler : ComBase<ICoreWebView2TrySuspendCompletedHandler> {
                        HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, BOOL ok) override {
                            App::I().OnMainSuspendCompleted(hr, ok);
                            return S_OK;
                        }
                    };
                    auto* sh = new MinSuspendHandler();
                    wv3->TrySuspend(sh);
                    sh->Release();
                    wv3->Release();
                }
            }
            TrimProcessMemory();
            LogNative("window minimized -> soft suspend (WebView2 kept alive for instant restore)");
        }
        return;
    }

    if ((sizeType == SIZE_RESTORED || sizeType == SIZE_MAXIMIZED) &&
        IsWindowVisible(hwnd_) && uiShownOnce_ &&
        (mainWinState_ == MainWinState::Minimized || mainWinState_ == MainWinState::WebViewSleeping || !controller_)) {
        wakeStartTick_ = GetTickCount64();
        hiddenSince_ = 0;
        uiShownOnce_ = true;
        if (!controller_ && !webViewInitializing_ && !shuttingDown_.load()) {
            mainWinState_ = MainWinState::Restoring;
            InvalidateRect(hwnd_, nullptr, TRUE);
            CreateWebView();
        } else if (controller_ && webview_) {
            mainWinState_ = MainWinState::Foreground;
            ICoreWebView2_3* wv3 = nullptr;
            if (SUCCEEDED(static_cast<ICoreWebView2*>(webview_)->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&wv3)) && wv3) {
                wv3->Resume();
                wv3->Release();
            }
            static_cast<ICoreWebView2Controller*>(controller_)->put_IsVisible(TRUE);
            lastSuspendStatus_ = "前台恢复";
            if (webReady_) {
                Json ev = Json::Obj();
                ev.SetS("type", "window_visible");
                PostEvent(ev);
            }
        }
    }

    ResizeWebView();
    const int zoomed = IsZoomed(hwnd_) != FALSE;
    if (webReady_ && hwnd_ && lastWindowState_ != zoomed) {
        lastWindowState_ = zoomed;
        Json ev = Json::Obj();
        ev.SetS("type", "window_state");
        ev.SetB("maximized", zoomed != 0);
        ev.SetB("minimized", IsIconic(hwnd_) != FALSE);
        PostEvent(ev);
    }
}

void App::SaveWindowBounds() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(hwnd_, &wp)) return;
    const RECT& r = wp.rcNormalPosition;
    const int w = r.right - r.left, h = r.bottom - r.top;
    if (w < 920 || h < 620) return;
    settings_.SetN("winX", r.left);
    settings_.SetN("winY", r.top);
    settings_.SetN("winW", w);
    settings_.SetN("winH", h);
}

void App::RestoreWindowBounds() {
    if (!hwnd_ || !settings_.Get("winW") || !settings_.Get("winH")) return;
    int x = (int)settings_.Num("winX", 0), y = (int)settings_.Num("winY", 0);
    int w = (int)settings_.Num("winW", 1420), h = (int)settings_.Num("winH", 900);
    if (w < 920) w = 920;
    if (h < 620) h = 620;
    RECT wr{x, y, x + w, y + h};
    HMONITOR mon = MonitorFromRect(&wr, MONITOR_DEFAULTTONULL);
    if (!mon) {
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        x = work.left + 20;
        y = work.top + 20;
        w = std::min(w, (int)(work.right - work.left - 40));
        h = std::min(h, (int)(work.bottom - work.top - 40));
    }
    SetWindowPos(hwnd_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

void App::SetDesktopWallpaperAsync(const std::string& path) {
    if (path.empty() || !settings_.Bool("staticBackground", false)) return;
    if (path == lastDesktopWallPath_) return;
    lastDesktopWallPath_ = path;
    std::thread([this, path]() {
        if (shuttingDown_.load() || !FileExists(path)) return;
        SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)W(path).c_str(),
                              SPIF_UPDATEINIFILE | SPIF_SENDWININICHANGE);
    }).detach();
}

void App::ApplyWindowTheme(bool dark) {
    themeDark_ = dark;
    ApplyMenuTheme(dark);
    if (hwnd_) {
        BOOL flag = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd_, 20, &flag, sizeof flag);
        DWORD border = 0xFFFFFFFE; // DWMWA_COLOR_NONE: no residual dark frame line
        DwmSetWindowAttribute(hwnd_, 34, &border, sizeof border);
        DWORD pref = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd_, 33, &pref, sizeof pref);
        PostMessageW(hwnd_, WM_APP_THEME, dark ? 1 : 0, 0);
    }
    if (controller_) {
        ICoreWebView2Controller2* c2 = nullptr;
        auto* c = static_cast<ICoreWebView2Controller*>(controller_);
        if (c && SUCCEEDED(c->QueryInterface(IID_PPV_ARGS(&c2))) && c2) {
            COREWEBVIEW2_COLOR bg{};
            bg.A = 255;
            if (dark) { bg.R = 9; bg.G = 10; bg.B = 14; }
            else { bg.R = 242; bg.G = 243; bg.B = 247; }
            c2->put_DefaultBackgroundColor(bg);
            c2->Release();
        }
    }
}

void App::OnNavigationDone() {
    hardwareNavigationPending_ = false;
    LogNative("OnNavigationDone");
    webReady_ = true;
    mainWinState_ = (hwnd_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) ? MainWinState::Foreground : mainWinState_;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    ExecutePending();
}

void App::ExecuteScript(const std::string& json) {
    if (!webview_) return;
    std::wstring script = L"location.href==='https://app.ccwall.local/index.html' && window.__ccEvent && window.__ccEvent(" + W(json) + L");";
    static_cast<ICoreWebView2*>(webview_)->ExecuteScript(script.c_str(), nullptr);
}

void App::PostEvent(const Json& ev) {
    if (shuttingDown_.load()) return;
    std::string s = ev.Dump();
    {
        std::lock_guard<std::mutex> g(qmu_);
        queue_.push_back(std::move(s));
    }
    if (hwnd_) PostMessageW(hwnd_, WM_APP_EVENT, 0, 0);
}

void App::ExecutePending() {
    if (!webview_ || !webReady_) return;
    std::vector<std::string> items;
    {
        std::lock_guard<std::mutex> g(qmu_);
        items.swap(queue_);
    }
    for (auto& s : items) ExecuteScript(s);
}

void App::OnEventPump() { PumpUpdateCheck(); ExecutePending(); }

Json App::EngineJson() const {
    Json st = eng_.State();
    st.SetB("userPaused", userPaused_);
    Json covered = Json::Arr();
    for (int id: coveredMonitors_) covered.Push(Json::N(id));
    st.Set("coveredMonitors",covered);
    st.SetB("energyPaused", energyPaused_);
    st.SetB("maximizedPaused", maxPaused_);
    st.SetB("batteryPaused", batteryPaused_);
    st.SetB("rulePaused", rulePaused_);
    st.SetB("ruleMuted", ruleMute_);
    st.SetB("autoMuted", autoMuteActive_);
    st.SetS("ruleExe", ruleExe_);
    st.SetS("pauseReasonCode", pauseReasonCode_);
    st.SetS("pauseExe", pauseExe_);
    st.SetN("pauseMonitor", pauseMonitor_);
    if (energyPaused_ && sessionLocked_) st.SetS("pauseReason", "会话已锁定 · 已自动暂停");
    else if (energyPaused_ && SystemBusyForFullscreen()) st.SetS("pauseReason", "全屏独占 / 演示模式 · 已自动暂停");
    else if (energyPaused_) st.SetS("pauseReason", "全屏应用" + (pauseExe_.empty() ? "" : (" " + pauseExe_)) + " · 已自动暂停");
    else if (maxPaused_) st.SetS("pauseReason", "前台窗口最大化" + (pauseExe_.empty() ? "" : (" " + pauseExe_)) + " · 已自动暂停");
    else if (batteryPaused_) st.SetS("pauseReason", "使用电池 · 已自动暂停");
    else if (rulePaused_) st.SetS("pauseReason", "应用规则 " + ruleExe_ + " · 已暂停");
    else if (userPaused_) st.SetS("pauseReason", "已手动暂停");
    else if (!coveredMonitors_.empty()) st.SetS("pauseReason", "桌面被遮挡 · 露出桌面后恢复");
    else st.SetS("pauseReason", "");
    return st;
}

void App::EmitEngine() {
    Json ev = Json::Obj();
    ev.SetS("type", "engine");
    ev.Set("state", EngineJson());
    PostEvent(ev);
}

void App::EmitSettings() {
    Json ev = Json::Obj();
    ev.SetS("type", "settings");
    ev.Set("settings", settings_);
    PostEvent(ev);
}

void App::SendToast(const std::string& msg, const std::string& level) {
    Json ev = Json::Obj();
    ev.SetS("type", "toast");
    ev.SetS("msg", msg);
    ev.SetS("level", level);
    PostEvent(ev);
}

// ------------------------------------------------------------------ tray / system

void App::StartTray() {
    std::wstring ico = W(JoinPath(ExeDir(), "app.ico"));
    trayIcon_ = (HICON)LoadImageW(hinst_, MAKEINTRESOURCEW(101), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    if (!trayIcon_) trayIcon_ = (HICON)LoadImageW(nullptr, ico.c_str(), IMAGE_ICON, 32, 32, LR_LOADFROMFILE);
    if (!trayIcon_) trayIcon_ = LoadIconW(nullptr, IDI_APPLICATION);
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof nid;
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = trayIcon_;
    std::wstring initTip = std::wstring(kAppDisplayNameW) + L" · 桌面动态壁纸";
    wcscpy_s(nid.szTip, initTip.c_str());
    Shell_NotifyIconW(NIM_ADD, &nid);
    trayAdded_ = true;
    UpdateTrayTip();
}

void App::TrayModify() {
    if (!trayAdded_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof nid;
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_TIP;
    std::wstring tip = std::wstring(kAppDisplayNameW) + L" · ";
    if (userPaused_) tip += L"已手动暂停";
    else if (lastPaused_ || energyPaused_ || maxPaused_ || batteryPaused_ || rulePaused_) tip += L"节能暂停中";
    else {
        std::string title;
        if (const Json* cur = settings_.Get("current"); cur && cur->isObj()) {
            for (const auto& kv : cur->o) {
                title = kv.second.Str("title", "");
                if (!title.empty()) break;
            }
        }
        if (!title.empty()) tip += W(title);
        else tip += (eng_.HasActiveScene() ? L"互动壁纸运行中" : L"运行中");
    }
    if (!eng_.State().Bool("ready", false)) tip = kAppDisplayNameW;
    if (tip.size() >= 120) tip.resize(120);
    wcscpy_s(nid.szTip, tip.c_str());
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void App::UpdateTrayTip() { TrayModify(); }

void App::ShowTrayMenu() {
    HMENU m = CreatePopupMenu();
    std::wstring openTxt = std::wstring(L"打开 ") + kAppDisplayNameW;
    AppendMenuW(m, MF_STRING, 101, openTxt.c_str());
    AppendMenuW(m, MF_STRING, 123, L"设置");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (userPaused_ ? MF_CHECKED : 0), 102, userPaused_ ? L"继续播放壁纸" : L"暂停壁纸");
    AppendMenuW(m, MF_STRING, 121, L"上一张壁纸");
    AppendMenuW(m, MF_STRING, 103, L"下一张壁纸");
    AppendMenuW(m, MF_STRING, 122, L"随机换一张");
    AppendMenuW(m, MF_STRING, 104, L"停止壁纸");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (settings_.Bool("muted", true) ? MF_CHECKED : 0), 105, L"静音");
    AppendMenuW(m, MF_STRING | (settings_.Bool("autoMuteOther", true) ? MF_CHECKED : 0), 115, L"其他音频自动静音");
    AppendMenuW(m, MF_STRING | (settings_.Bool("energySave", true) ? MF_CHECKED : 0), 106, L"节能模式（全屏 / 游戏自动暂停）");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    HMENU prio = CreatePopupMenu();
    struct { const wchar_t* label; const char* value; } ps[] = {
        {L"低", "idle"}, {L"低于正常", "below"}, {L"正常", "normal"}, {L"高于正常", "above"}, {L"高", "high"}
    };
    const std::string cur = settings_.Str("priority", "normal");
    for (int i = 0; i < 5; ++i) {
        UINT flags = MF_STRING | (cur == ps[i].value ? MF_CHECKED : 0);
        AppendMenuW(prio, flags, 110 + i, ps[i].label);
    }
    AppendMenuW(m, MF_POPUP, (UINT_PTR)prio, L"进程优先级");
    AppendMenuW(m, MF_STRING | (RegAutostartGet() ? MF_CHECKED : 0), 107, L"开机自启动");
    AppendMenuW(m, MF_STRING, 108, L"导入本地壁纸…");
    AppendMenuW(m, MF_STRING, 109, L"打开下载文件夹");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    std::wstring exitTxt = std::wstring(L"退出") + kAppDisplayNameW;
    AppendMenuW(m, MF_STRING, 120, exitTxt.c_str());

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd) TrayAction(cmd);
}

void App::TrayAction(int id) {
    if (id == 101) { ShowMain(); return; }
    if (id == 123) {
        ShowMain();
        Json ev = Json::Obj();
        ev.SetS("type", "open_settings");
        PostEvent(ev);
        return;
    }
    if (id == 102) {
        userPaused_ = !userPaused_;
        settings_.SetB("userPaused", userPaused_);
        SaveSettings();
        EvaluatePause();
        EmitEngine(); EmitSettings(); UpdateTrayTip();
        return;
    }
    if (id == 103) { HandleNext(); return; }
    if (id == 121) { HandlePrev(); return; }
    if (id == 122) { HandleRandom(); return; }
    if (id == 104) { applyOrder_.begin(-1); RevokeAudioMonitor(-1); eng_.StopAll(); UpdateMouseHook(); userPaused_ = false; settings_.SetB("userPaused", false); settings_.Set("current", Json::Obj()); if (!SaveSettings()) SendToast("壁纸已停止，未能保存状态", "error"); EmitSettings(); EmitEngine(); UpdateTrayTip(); return; }
    if (id == 105) {
        settings_.SetB("muted", !settings_.Bool("muted", true));
        UpdateMixer();
        return;
    }
    if (id == 106) {
        settings_.SetB("energySave", !settings_.Bool("energySave", true));
        SaveSettings(); EvaluatePause(); EmitSettings(); EmitEngine();
        return;
    }
    if (id == 115) {
        bool nv = !settings_.Bool("autoMuteOther", true);
        settings_.SetB("autoMuteOther", nv);
        SaveSettings(); EvaluatePause(); EmitSettings(); EmitEngine();
        SendToast(nv ? "已开启其他音频自动静音" : "已关闭其他音频自动静音", "ok");
        return;
    }
    if (id == 107) {
        bool on = !RegAutostartGet();
        RegAutostartSet(on);
        settings_.SetB("autostart", RegAutostartGet());
        SaveSettings(); EmitSettings(); UpdateTrayTip();
#ifdef PAPA_STORE
        // Wait for Windows to confirm the requested state.
#else
        SendToast(settings_.Bool("autostart", false) ? "已开启开机自启动" : "已关闭开机自启动", "ok");
#endif
        return;
    }
    if (id == 108) { HandleLocalImport(); return; }
    if (id == 109) { ShellExecuteW(nullptr, L"open", W(settings_.Str("downloadDir", "")).c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
    if (id >= 110 && id <= 114) {
        const char* names[] = {"idle", "below", "normal", "above", "high"};
        const char* labels[] = {"低", "低于正常", "正常", "高于正常", "高"};
        std::string n = names[id - 110];
        settings_.SetS("priority", n);
        SetPriority(n);
        SaveSettings(); EmitSettings();
        SendToast(std::string("进程优先级已设为：") + labels[id - 110], "ok");
        return;
    }
    if (id == 120) {
        SaveSettings(); SaveLibrary();
        PostMessageW(hwnd_, WM_APP_QUIT, 0, 0);
        return;
    }
}

bool App::CloseToTray() const {
    return settings_.Bool("closeToTray", true) && hwnd_;
}

struct MainSuspendHandler : ComBase<ICoreWebView2TrySuspendCompletedHandler> {
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, BOOL ok) override {
        App::I().OnMainSuspendCompleted(hr, ok);
        return S_OK;
    }
};

void App::OnMainSuspendCompleted(HRESULT hr, BOOL isSuccessful) {
    if (mainWinState_ == MainWinState::WebViewSleeping) return;
    if (SUCCEEDED(hr) && isSuccessful) {
        lastSuspendStatus_ = "已挂起";
        LogNative("Main WebView2 TrySuspend succeeded");
    } else {
        lastSuspendStatus_ = "挂起未生效";
        LogNative("Main WebView2 TrySuspend failed hr=" + std::to_string((long long)hr) + " ok=" + std::to_string(isSuccessful ? 1 : 0));
    }
}

void App::ShowMain(bool spotlight) {
    if (!hwnd_) return;
    hiddenSince_ = 0;
    uiShownOnce_ = true;
    wakeStartTick_ = GetTickCount64();
    // Item 04/20: sync native window brush & DWM theme BEFORE showing so Light theme never flashes dark!
    themeDark_ = ResolveThemeDarkSetting(settings_);
    ApplyWindowTheme(themeDark_);
    SendMessageW(hwnd_, WM_APP_THEME, themeDark_ ? 1 : 0, 0);
    if (!controller_ && !webViewInitializing_ && !shuttingDown_.load()) {
        mainWinState_ = MainWinState::Restoring;
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        else ShowWindow(hwnd_, SW_SHOWNORMAL);
        ShowWindow(hwnd_, SW_SHOW);
        InvalidateRect(hwnd_, nullptr, TRUE);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
        CreateWebView();
    } else if (webViewInitializing_) {
        // Item 17: concurrent restore while WebView2 is already initializing — just bring window forward once!
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        else ShowWindow(hwnd_, SW_SHOWNORMAL);
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    } else {
        mainWinState_ = MainWinState::Foreground;
        if (controller_ && webview_) {
            ICoreWebView2_3* wv3 = nullptr;
            if (SUCCEEDED(static_cast<ICoreWebView2*>(webview_)->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&wv3)) && wv3) {
                wv3->Resume();
                wv3->Release();
            }
            static_cast<ICoreWebView2Controller*>(controller_)->put_IsVisible(TRUE);
            lastSuspendStatus_ = "前台恢复";
        }
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        else ShowWindow(hwnd_, SW_SHOWNORMAL);
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
    if (webReady_) {
        Json ev = Json::Obj();
        ev.SetS("type", "window_visible");
        PostEvent(ev);
    }
    TickHardware(GetTickCount64(),true);
    TickAudio(GetTickCount64(),true);
    if (spotlight) {
        Json ev = Json::Obj(); ev.SetS("type", "spotlight");
        PostEvent(ev);
    }
}

void App::HideMain() {
    if (!hwnd_) return;
    mainWinState_ = MainWinState::TrayHidden;
    sleepReady_ = false;
    if (webReady_ && webview_) {
        // 立刻通知前端保存会话状态并释放所有卡片/Hero <video> 解码器
        ExecuteScript("{\"type\":\"window_hidden\"}");
    }
    ShowWindow(hwnd_, SW_HIDE);
    TickHardware(GetTickCount64());
    TickAudio(GetTickCount64());
    if (controller_) {
        static_cast<ICoreWebView2Controller*>(controller_)->put_IsVisible(FALSE);
    }
    if (webview_) {
        ICoreWebView2_3* wv3 = nullptr;
        if (SUCCEEDED(static_cast<ICoreWebView2*>(webview_)->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&wv3)) && wv3) {
            lastSuspendStatus_ = "挂起中";
            auto* sh = new MainSuspendHandler();
            wv3->TrySuspend(sh);
            sh->Release();
            wv3->Release();
        }
    }
    hiddenSince_ = GetTickCount64();
    {
        std::lock_guard<std::mutex> bg(browseMu_);
        browse_.clear();
        browseOrder_.clear();
    }
    TrimProcessMemory();
}

#ifdef PAPA_STORE
bool App::RegAutostartGet() const { return taskPresent_.load(); }

void App::RegAutostartSet(bool on) {
    if (safeMode_ && _wgetenv(L"CCWALL_APPDATA_DIR")) return;
    SyncStoreStartup(on ? 1 : 0);
}

void App::SyncStoreStartup(int wanted) {
    const unsigned request = ++startupRequest_;
    activeBgTasks_.fetch_add(1);
    try {
        std::thread([this, wanted, request] {
            struct Guard { std::atomic<int>& n; ~Guard() { n.fetch_sub(1); } } guard{activeBgTasks_};
            std::lock_guard lock(startupTaskMu_);
            if (shuttingDown_.load() || request != startupRequest_.load()) return;
            const int result = StoreStartup(wanted);
            if (!shuttingDown_.load())
                PostMessageW(hwnd_, WM_APP_AUTOSTART, request, result);
        }).detach();
    } catch (...) {
        activeBgTasks_.fetch_sub(1);
        if (wanted >= 0) SendToast("未能更改启动项，请在 Windows 启动应用里查看", "error");
        return;
    }
    if (wanted >= 0) taskPresent_.store(wanted != 0);
}

void App::OnAutostartResult(unsigned request, LPARAM result) {
    if (request != startupRequest_.load() || shuttingDown_.load()) return;
    if (result == -1) {
        if (request == 1) return;
        // Do not claim that a failed request changed the system setting.
        SendToast("无法确认开机启动状态，请在 Windows 的「启动应用」中查看", "error");
        taskPresent_.store(confirmedStartup_);
    } else {
        confirmedStartup_ = result == 1;
        taskPresent_.store(confirmedStartup_);
        if (result == -2)
            SendToast("Windows 已禁用此启动项，请在「设置 → 应用 → 启动」中查看", "info");
        else if (request > 1 && confirmedStartup_ != settings_.Bool("autostart", false))
            SendToast("系统没有更改启动项，请在 Windows 启动应用里查看", "info");
    }
    const bool on = RegAutostartGet();
    if (on == settings_.Bool("autostart", false)) return;
    settings_.SetB("autostart", on);
    SaveSettings();
    EmitSettings();
}

#else
bool App::RegAutostartGet() const {
    std::wstring run;
    return ReadRunAutostart(run) || taskPresent_.load();
}

void App::RegAutostartSet(bool on) {
    // An isolated diagnostic profile must not change the regular user's startup entries.
    if (safeMode_ && _wgetenv(L"CCWALL_APPDATA_DIR")) return;
    const std::wstring exe = W(ExePath());
    const bool delayed = on && settings_.Bool("autostartDelay", false);
    const auto request = ++startupRequest_;
    const bool hadTask = taskPresent_.exchange(delayed);
    WriteRunAutostart(exe, on && !delayed);
    if (!delayed && !hadTask && request == 1 && on) return;
    activeBgTasks_.fetch_add(1);
    std::thread([this, delayed, exe, request]() {
        struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
        // Serialise scheduler mutations only. A late Create must never win over a newer Delete.
        std::lock_guard<std::mutex> serial(startupTaskMu_);
        if (shuttingDown_.load() || request != startupRequest_.load()) return;
        LPARAM result = 0;
        if (delayed) {
            const std::wstring cmd =
                L"schtasks.exe /Create /TN \"" + std::wstring(kTaskName) +
                L"\" /TR \"\\\"" + exe +
                L"\\\" --autostart --minimized\" /SC ONLOGON /DELAY 0000:08 /RL LIMITED /F";
            result = RunHiddenProcess(cmd, nullptr, 12000) ? 1 : -1;
        } else if (!RunHiddenProcess(L"schtasks.exe /Delete /TN \"" + std::wstring(kTaskName) + L"\" /F", nullptr, 8000)) {
            if (request != startupRequest_.load() || shuttingDown_.load()) return;
            if (RunHiddenProcess(L"schtasks.exe /Query /TN \"" + std::wstring(kTaskName) + L"\"", nullptr, 6000))
                result = 2;
        }
        if (!shuttingDown_.load()) PostMessageW(hwnd_, WM_APP_AUTOSTART, request, result);
    }).detach();
}

// Only the window thread may change the settings object or apply the fallback.
void App::OnAutostartResult(unsigned request, LPARAM result) {
    if (request != startupRequest_.load() || shuttingDown_.load()) return;
    if (result == -1 && (!request || !settings_.Bool("autostart", false) || !settings_.Bool("autostartDelay", false))) return;
    taskPresent_.store(result > 0);
    if (result == -1) {
        bool fallback = WriteRunAutostart(W(ExePath()), true);
        settings_.SetB("autostartDelay", false);
        SendToast(fallback ? "延迟启动不可用，已改为登录时启动" : "无法启用开机自启动", "error");
    } else if (result == 2) {
        SendToast("未能移除延迟启动任务，请检查系统计划任务", "error");
    }
    const bool on = RegAutostartGet();
    if (settings_.Bool("autostart", false) == on && result >= 0) return;
    settings_.SetB("autostart", on);
    SaveSettings();
    EmitSettings();
}

#endif
void App::SetPriority(const std::string& name) {
    DWORD cls = NORMAL_PRIORITY_CLASS;
    if (name == "idle") cls = IDLE_PRIORITY_CLASS;
    else if (name == "below") cls = BELOW_NORMAL_PRIORITY_CLASS;
    else if (name == "above") cls = ABOVE_NORMAL_PRIORITY_CLASS;
    else if (name == "high") cls = HIGH_PRIORITY_CLASS;
    SetPriorityClass(GetCurrentProcess(), cls);
}

bool App::OnBattery() const {
    SYSTEM_POWER_STATUS ps{};
    if (!GetSystemPowerStatus(&ps)) return false;
    return ps.ACLineStatus == 0;
}

// ------------------------------------------------------------------ page / downloads / backend

static std::string CacheKey(const std::string& provider, const std::string& id) {
    // A sanitized display name isn't an identity: a.b, a_b and long IDs collide.
    const auto hash = Sha256Hex(std::to_string(provider.size()) + ":" + provider + id);
    return hash.size() == 64 ? "media-" + hash : std::string();
}

std::string App::FindCached(const std::string& id, const std::string& provider) const {
    if (id.empty()) return "";
    const auto safe = CacheKey(provider, id);
    if (safe.empty()) return "";
    for (const auto& dir : CacheFolders()) {
        if (!ValidCacheFolder(dir)) continue;
        std::wstring pat = W(JoinPath(dir, safe + ".*"));
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(pat.c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        std::string found;
        unsigned long long bestSize = 0;
        bool bestOriginal = false;
        do {
            std::string name = U(fd.cFileName);
            std::string low = Lower(name);
            if ((fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || Lower(BaseNameNoExt(name)) != safe ||
                !(IsVideoFile(low) || HasExt(low, {".jpg", ".jpeg", ".png", ".gif", ".bmp", ".webp"}))) continue;
            std::string candidate = JoinPath(dir, name);
            unsigned long long size = FileBytesOnDisk(candidate);
            if (!size) continue;
            bool original = HasOriginalCacheMarker(candidate);
            if (found.empty() || (original && !bestOriginal) || (original == bestOriginal && size > bestSize)) {
                found = candidate;
                bestSize = size;
                bestOriginal = original;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (!found.empty()) return found;
    }
    return {};
}


void App::HandleBoot() {
    updateUiReady_ = false;
    updateDialogOpen_ = false;
    uiShownOnce_ = true;
    webReady_ = true;
    if (hwnd_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) {
        mainWinState_ = MainWinState::Foreground;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    // Phase 1 (Split Boot - Item 01): send ONLY lean critical payload for instant nav + cached first page!
    Json ev = Json::Obj();
    ev.SetS("type", "boot");
    lastWindowState_ = IsZoomed(hwnd_) != FALSE;
    ev.SetB("maximized", lastWindowState_ != 0);
    ev.SetS("edition", "public");
    settings_.SetB("autostart", RegAutostartGet());
    ev.Set("settings", settings_);
    ev.Set("monitors", eng_.MonitorsJson());
    ev.Set("engine", EngineJson());
    {
        std::string cached;
        if (settings_.Str("activeSource", kOriginalSource) == kOriginalSource) {
            ev.Set("homeCache",OriginalGallery());
        } else if (ReadFile(JoinPath(AppDataDir(), "home_cache.json"), cached)) {
            bool ok = false;
            Json snap = Json::Parse(cached, &ok);
            std::string activeSrc = settings_.Str("activeSource", kOriginalSource);
            if (ok && snap.isObj() && snap.Get("items") && snap.Str("provider", "") == activeSrc) {
                for (auto& [key,items] : snap.o) if (key=="items" && items.isArr())
                    for (auto& item : items.a) {
                        UpgradeLumeItem(item);
                        if (IsAppCacheFile(item.Str("localPath")))
                            item.SetS("localPath", FindCached(item.Str("id"), item.Str("provider")));
                    }
                ev.Set("homeCache", *snap.Get("items"));
            }
        }
    }
    if (uiSession_.isObj() && !uiSession_.o.empty()) {
        ev.Set("uiSession", uiSession_);
    }
    ev.SetS("appDir", AppDataDir());
    ev.SetS("downloadDir", settings_.Str("downloadDir", ""));
    ev.SetS("version", kAppVersion);
    ev.SetS("releaseChannel", kReleaseChannel);
    ev.SetB("welcomePending", settings_.Bool("welcomePending", false));
    ev.SetB("usageChoiceNeeded", UsageChoiceNeeded(settings_));
    if (kReleaseChannel[0]) ev.SetS("officialOrigin", "https://" PAPA_UPDATE_HOST);
    ev.SetS("buildCommit", kCcwallGitCommit);
    ev.SetS("buildTime", kCcwallBuildTime);
    {
        bool rnOk = false;
        Json rn = Json::Parse(kCcwallReleaseNotesJson, &rnOk);
        if (rnOk && rn.isObj()) ev.Set("releaseInfo", rn);
    }
    ev.SetS("appName", kAppDisplayNameUtf8);
    ev.SetS("server", kAppDisplayNameUtf8);
#ifdef PAPA_OFFICIAL_BUILD
    ev.SetB("officialBuild", true);
#ifdef PAPA_STORE
    ev.SetB("storeBuild", true);
#endif
#else
    ev.SetB("officialBuild", false);
#endif
    ev.SetN("threads", 0);
    // Deliver Phase 1 boot immediately (do not wait for OnNavigationDone / subresources!)
    ExecuteScript(ev.Dump());
    ExecutePending();
}

void App::EmitDeferredBootData() {
    if (!deferredInitDone_) {
        deferredInitDone_ = true;
        LoadLibraryData();
        if (CacheFolders().front() == DefaultCacheFolder()) EnsureDir(DefaultCacheFolder());
        const std::string dd = settings_.Str("downloadDir", "");
        if (!dd.empty()) EnsureDir(dd);
        EnqueueMissingLibraryThumbs();
    }
    if (shuttingDown_.load()) return;
    Json ev = Json::Obj();
    ev.SetS("type", "boot_extras");
    {
        std::lock_guard<std::mutex> g(mu_);
        ev.Set("library", library_);
    }
    ev.Set("customMascots", LoadCustomMascotsJson());
    ev.Set("customThemes", LoadCustomThemesJson());
    ev.Set("customSources", LoadCustomSourcesJson());
    ev.Set("scenes", LoadAllScenesJson());
    PostEvent(ev);
    bootExtrasQueued_ = false;
    EmitPerfTick();
}

void App::HandlePage(const Json& msg) {
    std::string provider = msg.Str("provider", kOriginalSource);
    std::string kind = msg.Str("kind", "home");
    int page = (int)msg.Num("page", 1);
    std::string filter = msg.Str("filter", "all");
    std::string qRaw = Trim(msg.Str("q", ""));
    std::string q = Lower(qRaw);
    std::string reqId = msg.Get("reqId") ? msg.Get("reqId")->AsStr() : "";
    Json catParams = (msg.Get("catParams") && msg.Get("catParams")->isObj()) ? *msg.Get("catParams") : Json::Obj();
    Json filterValues = (msg.Get("filterValues") && msg.Get("filterValues")->isObj()) ? *msg.Get("filterValues") : Json::Obj();
    if (page < 1) page = 1;
    const long long myPageSeq = ++pageSeq_;
    activeBgTasks_.fetch_add(1);
    std::thread([this, provider, kind, page, filter, qRaw, q, reqId, catParams, filterValues, myPageSeq]() {
        struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
        if (shuttingDown_.load()) return;
        bool stale = false;
        Json ev = Json::Obj();
        ev.SetS("type", "page");
        ev.SetS("reqId", reqId);
        ev.SetS("provider", provider);
        ev.SetS("kind", kind);
        ev.SetS("filter", filter);
        ev.SetN("page", page);
        Json arr = Json::Arr();
        bool ok = false;
        bool authFailed = false;
        std::string err;
        int pages = 1, total = 0;
        bool hasMore = false;
        bool scanLimited = false;
        int scannedPages = 0;

        if (provider == kOriginalSource) {
            arr = OriginalGallery(filter,q);
            total = (int)arr.a.size();
            ev.SetN("page",1);
            ok = true;
        } else if (provider == "wallhaven") {
            ok = FetchWallhavenPage(page, qRaw, filter, arr, pages, total, hasMore, err);
            for (auto& it : arr.a) {
                std::string cached = FindCached(it.Str("id", ""), it.Str("provider"));
                if (!cached.empty()) it.SetS("localPath", cached);
            }
        } else {
            Json customSrc, first;
            {
                std::lock_guard lock(catalogMutex_);
                if (catalogPreview_.isObj() && catalogPreview_.Str("id") == provider) {
                    customSrc = catalogPreview_;
                    if (page == 1 && q.empty() && filter == "all")
                        first = std::move(catalogFirstPage_);
                    catalogFirstPage_ = Json();
                }
            }
            if (first.isObj()) {
                arr = *first.Get("items");
                pages = (int)first.Num("pages",1);
                total = (int)first.Num("total");
                hasMore = first.Bool("hasMore");
                ok = true;
            } else if (customSrc.isObj() || FindCustomSourceById(provider, customSrc)) {
                Json account;
                ok = FetchCustomSourcePage(customSrc, page, qRaw, filter, arr, pages, total, hasMore, err,
                                           &catParams, &filterValues, &authFailed, &account);
                if (ok && !account.o.empty() && customSrc.Get("account") && !customSrc.Get("account")->Get("statusUrl")) {
                    ev.Set("sourceAccount", account);
                    ev.SetS("accountSourceId", provider);
                }
                for (auto& it : arr.a) {
                    if (it.Str("localPath", "").empty()) {
                        std::string cached = FindCached(it.Str("id", ""), it.Str("provider"));
                        if (!cached.empty()) it.SetS("localPath", cached);
                    }
                }
            } else {
                err = "未知壁纸源";
            }
        }
        if (stale || shuttingDown_.load() || pageSeq_.load() != myPageSeq) return;
        ev.SetN("pages", pages);
        ev.SetN("total", total);
        ev.SetB("hasMore", hasMore);
        ev.SetB("scanLimited", scanLimited);
        ev.SetN("scannedPages", scannedPages);
        ev.SetB("ok", ok);
        ev.SetB("authFailed", authFailed);
        if (authFailed) ev.SetS("authSourceId", provider);
        ev.SetS("error", ok ? "" : (err.empty() ? "加载失败" : err));
        ev.Set("items", arr);
        if (ok && provider == "wallhaven" && kind == "home" && page == 1 && filter == "all" && q.empty()) {
            Json snap = Json::Obj();
            snap.SetS("provider", provider);
            snap.Set("items", arr);
            AtomicWriteFile(JoinPath(AppDataDir(), "home_cache.json"), snap.Dump());
        }
        LogNative("page " + provider + "/" + kind + " p" + std::to_string(page) + " ok=" + (ok ? "1" : "0") +
                  " items=" + std::to_string(arr.a.size()) + " lim=" + (scanLimited ? "1" : "0") + " err=" + err);
        if (!shuttingDown_.load()) PostEvent(ev);
    }).detach();
}

void App::HandleApply(const Json& msg) {
    const Json* item = msg.Get("item");
    if (!item || !item->isObj()) return;
    int monitor = (int)msg.Num("monitor", -1);
    ApplyItemAsync(*item, monitor, true, false, msg.Str("reqId"));
}

void App::HandleDownload(const Json& msg) {
    const Json* item = msg.Get("item");
    if (!item || !item->isObj()) return;
    if (const auto* art = FindOriginal(item->Str("id"))) {
        // Only an explicit save creates a separate user-owned file.
        auto dir = settings_.Str("downloadDir","");
        if (dir.empty()) dir = JoinPath(U(KnownPictures()), kDefaultDownloadFolder);
        EnsureDir(dir);
        const std::string dest = JoinPath(dir, art->title + ".png");
        if (!CopyFileW(W(art->path).c_str(),W(dest).c_str(),TRUE)) {
            SendToast(GetLastError()==ERROR_FILE_EXISTS ? "已有同名文件，未覆盖" : "原图保存失败，请检查下载目录","info");
            return;
        }
        Json saved = *item;
        saved.SetS("id","local:" + dest);
        saved.SetS("provider","local");
        saved.SetS("typeName","本地图片");
        saved.SetS("localPath",dest);
        saved.SetS("thumbLocal",dest);
        saved.SetB("builtinWallpaper",false);
        DownloadItemAsync(saved,false,-1,false,false,0);
        return;
    }
    DownloadItemAsync(*item, false, -1, false, false, 0);
}

void App::HandleApplyLocal(const Json& msg) {
    std::string path = msg.Str("path", "");
    if (path.empty() || !FileExists(path)) { SendToast("文件不存在", "error"); return; }
    bool isVideo = msg.Str("kind", "") == "video" || IsVideoFile(path);
    Json item = Json::Obj();
    item.SetS("id", "local:" + path);
    item.SetS("provider", "local");
    item.SetS("title", BaseNameNoExt(path));
    item.SetS("typeName", isVideo ? "本地视频" : "本地图片");
    item.SetB("isVideo", isVideo);
    item.SetS("localPath", path);
    item.SetS("thumb", "");
    item.SetS("preview", "");
    item.SetS("video", "");
    ApplyItemAsync(item, (int)msg.Num("monitor", -1), true, false);
}

void App::ApplyItemAsync(const Json& item, int monitor, bool updateCurrent, bool addLibraryWhenDone, std::string requestId) {
    const uint64_t seq = applyOrder_.begin(monitor);
    Json localItem = item;
    std::string id = localItem.Str("id", "");
    if (id.empty()) id = localItem.Str("wtId", "");
    std::string local = localItem.Str("localPath", "");
    const auto provider = localItem.Str("provider");
    if (local.empty() || !FileExists(local)) local = FindCached(id, provider);
    if (local.empty() || !FileExists(local)) {
        if (const Json* cur = settings_.Get("current"); cur && cur->isObj()) {
            for (auto& kv : cur->o) {
                const std::string p = kv.second.Str("localPath", "");
                if (!id.empty() && kv.second.Str("provider") == provider &&
                    (kv.second.Str("id") == id || kv.second.Str("wtId") == id)) {
                    if (!p.empty() && FileExists(p)) { local = p; break; }
                }
            }
        }
    }
    if (local.empty() || !FileExists(local)) {
        for (const auto& e : library_.a) {
            if (!id.empty() && e.Str("provider") == provider &&
                (e.Str("id") == id || e.Str("wtId") == id)) {
                const std::string p = e.Str("localPath", "");
                if (!p.empty() && FileExists(p)) { local = p; break; }
            }
        }
    }
    if (!local.empty() && FileExists(local)) {
        const bool isVid = localItem.Bool("isVideo", IsVideoFile(local));
        const bool isGif = EndsWith(Lower(local), ".gif");
        localItem.SetS("localPath", local);
        localItem.SetB("isVideo", isVid);
        if (!isVid && !isGif) {
            // Offload 4K/8K WIC decoding & scaling off UI thread so frantic clicks never stall Win32 message loop.
            int dstW = 1920, dstH = 1080;
            eng_.GetSlotSize(monitor, dstW, dstH);
            const std::string fit = eng_.Fit();
            const double br = eng_.Brightness(), ct = eng_.Contrast(), sa = eng_.Saturation(), hu = eng_.Hue();
            activeBgTasks_.fetch_add(1);
            std::thread([this, local, localItem, monitor, updateCurrent, seq, requestId, dstW, dstH, fit, br, ct, sa, hu]() mutable {
                struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
                if (shuttingDown_.load() || !applyOrder_.current(monitor, seq)) return;
                auto dec = std::make_shared<DecodedStaticImage>();
                const bool decOk = Engine::DecodeStaticImageToBuffer(local, dstW, dstH, fit, br, ct, sa, *dec, hu);
                if (shuttingDown_.load() || !applyOrder_.current(monitor, seq)) return;
                auto* req = new ApplyReady();
                req->path = local;
                req->monitor = monitor;
                req->item = localItem;
                req->isVideo = false;
                req->updateCurrent = updateCurrent;
                req->fast = true;
                req->seq = seq;
                req->requestId = requestId;
                if (decOk) req->decodedStatic = std::move(dec);
                if (!PostMessageW(hwnd_, WM_APP_APPLY, 0, (LPARAM)req)) delete req;
            }).detach();
            return;
        }
        // Local video fast-path: mpv receives the file asynchronously with zero blocking.
        auto* req = new ApplyReady();
        req->path = local;
        req->monitor = monitor;
        req->item = localItem;
        req->isVideo = isVid;
        req->updateCurrent = updateCurrent;
        req->fast = true;
        req->seq = seq;
        req->requestId = requestId;
        if (!PostMessageW(hwnd_, WM_APP_APPLY, 0, (LPARAM)req)) delete req;
        return;
    }
    DownloadItemAsync(item, true, monitor, true, updateCurrent, seq, requestId);
    (void)addLibraryWhenDone;
}

void App::SetCurrentForMonitor(int monitor, const Json& item, bool save) {
    auto mons = eng_.Monitors();
    std::set<std::string> validKeys;
    std::string key;
    for (auto& m : mons) {
        std::string dk = U(m.device);
        validKeys.insert(dk);
        if (m.index == monitor) key = dk;
    }
    if (key.empty()) key = std::to_string(monitor);
    Json cur = Json::Obj();
    if (const Json* old = settings_.Get("current"); old && old->isObj()) {
        for (const auto& kv : old->o) {
            if (validKeys.count(kv.first)) cur.Set(kv.first, kv.second);
        }
    }
    cur.Set(key, item);
    settings_.Set("current", cur);
    if (save) SaveSettings();
}

// Try the move itself, not an existence check followed by a destructive move.
static bool CommitDownload(const std::string& part, const std::string& base, const std::string& ext,
                           bool cache, std::string& saved) {
    for (int n = 1; n <= 10000; ++n) {
        const auto candidate = base + (n == 1 ? "" : " (" + std::to_string(n) + ")") + ext;
        if (MoveFileExW(W(part).c_str(), W(candidate).c_str(),
                        MOVEFILE_WRITE_THROUGH | (cache ? MOVEFILE_REPLACE_EXISTING : 0))) {
            saved = candidate;
            return true;
        }
        const auto error = GetLastError();
        if (cache || (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS)) break;
    }
    DeleteFileW(W(part).c_str());
    return false;
}

bool App::DownloadResolved(const std::string& wt, const std::string& url, bool forCache, Json item,
                           std::string& outPath, std::string& err, uint64_t expectedSeq, int monitor, const std::string& dir, const std::string& requestId) {
    if (!forCache || dir == DefaultCacheFolder()) EnsureDir(dir);
    if (forCache && !ValidCacheFolder(dir)) { err = "壁纸缓存目录不可用，请在存储与系统中重新选择"; return false; }
    if (!forCache && IsAppCacheFile(dir)) { err = "请选择缓存文件夹以外的下载目录"; return false; }
    const auto fileId = forCache ? CacheKey(item.Str("provider"), wt) : SafeCacheId(wt);
    if (fileId.empty()) { err = "无法确定壁纸标识"; return false; }
    const std::string base = JoinPath(dir, fileId);
    const auto part = ReserveTempFile(dir, ".part");
    if (part.empty()) { err = "无法创建临时下载文件，请检查目录权限"; return false; }
    std::string dlUrl = url;
    Headers h;
    std::string prov = item.Str("provider", "wallhaven");
    BuildProxyRequestForSource(prov, dlUrl, h);
    std::string ct;
    long long lastProgress = 0;
    std::string title = item.Str("title", "壁纸");
    auto progress = [this, wt, title, monitor, forCache, &requestId, &lastProgress](long long done, long long total) {
        long long now = NowMs();
        if (done == total || now - lastProgress > 180) {
            lastProgress = now;
            Json ev = Json::Obj();
            ev.SetS("type", "progress");
            ev.SetS("purpose", forCache ? "apply" : "download");
            ev.SetS("reqId", requestId);
            ev.SetN("monitor", monitor);
            ev.SetS("id", wt);
            ev.SetS("title", title);
            ev.SetN("done", (double)done);
            ev.SetN("total", (double)total);
            PostEvent(ev);
        }
    };
    auto abort = [this, expectedSeq, monitor]() {
        return shuttingDown_.load() || !applyOrder_.current(monitor, expectedSeq);
    };
    bool ok = HttpDownload(dlUrl, part, h, progress, err, &ct, std::string(),
                           4LL * 1024LL * 1024LL * 1024LL, nullptr, abort);
    if (!ok) {
        DeleteFileW(W(part).c_str());
        if (err.empty()) err = "下载失败";
        return false;
    }
    std::string ext = GuessMediaExt(dlUrl, ct);
    if (abort()) { DeleteFileW(W(part).c_str()); err = "下载已取消"; return false; }
    if (CommitDownload(part, base, ext, forCache, outPath)) return true;
    err = "保存文件失败，目录中已有的文件已保留";
    return false;
}

bool App::SaveCachedCopy(const std::string& cached, const std::string& id, const std::string& dir,
                           std::string& path, std::string& err) const {
    const auto dot = cached.find_last_of('.');
    const auto size = FileBytesOnDisk(cached);
    const auto base = JoinPath(dir, SafeCacheId(id));
    if (IsAppCacheFile(base) || dot == std::string::npos || !size) {
        err = "请检查缓存文件，并选择缓存以外的下载目录";
        return false;
    }
    EnsureDir(dir);
    const auto tmp = ReserveTempFile(dir, ".part");
    if (!tmp.empty()) {
        if (CopyFileW(W(cached).c_str(), W(tmp).c_str(), FALSE) && FileBytesOnDisk(tmp) == size &&
            CommitDownload(tmp, base, cached.substr(dot), false, path)) return true;
        DeleteFileW(W(tmp).c_str());
    }
    err = "复制壁纸失败，请检查下载目录和磁盘空间";
    return false;
}

void App::DownloadItemAsync(const Json& itemIn, bool forCache, int monitor, bool applyAfter, bool updateCurrent, uint64_t seq, std::string requestId) {
    Json item = itemIn;
    UpgradeLumeItem(item);
    int dstW = 1920, dstH = 1080;
    eng_.GetSlotSize(monitor, dstW, dstH);
    const std::string fit = eng_.Fit();
    const double br = eng_.Brightness(), ct = eng_.Contrast(), sa = eng_.Saturation(), hu = eng_.Hue();
    // Snapshot settings on the UI thread before starting a background transfer.
    auto dir = forCache ? CacheFolders().front() : settings_.Str("downloadDir");
    if (dir.empty()) dir = JoinPath(U(KnownPictures()), kDefaultDownloadFolder);
    activeBgTasks_.fetch_add(1);
    std::thread([this, dir, item, forCache, monitor, applyAfter, updateCurrent, seq, requestId, dstW, dstH, fit, br, ct, sa, hu]() mutable {
        struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
        auto isStale = [&]() -> bool {
            return shuttingDown_.load() || (applyAfter && seq != 0 && !applyOrder_.current(monitor, seq));
        };
        if (isStale()) return;
        std::string id = item.Str("id", "");
        if (id.empty()) id = item.Str("wtId", "");
        if (id.empty()) id = "dl_" + RandomHex(6);
        bool isVideo = item.Bool("isVideo", false);
        std::string local = item.Str("localPath", "");
        std::string note, err;
        if (!forCache && (local.empty() || !FileExists(local))) local = FindCached(id, item.Str("provider"));
        bool have = !local.empty() && FileExists(local);
        if (have && !forCache && IsAppCacheFile(local)) {
            std::string saved;
            have = SaveCachedCopy(local, id, dir, saved, err);
            if (have) {
                if (item.Str("thumbLocal") == local) item.SetS("thumbLocal", saved);
                local = std::move(saved);
            }
        } else if (!have) {
            std::string remote = isVideo ? item.Str("video", "") : item.Str("preview", "");
                if (remote.empty()) remote = item.Str("thumb", "");
                if (!remote.empty() && DownloadResolved(id, remote, forCache, item, local, err, applyAfter ? seq : 0, monitor, dir, requestId)) have = true;
                else if (err.empty()) err = "没有可下载的地址";
        }
        if (isStale()) return;
        if (!have) {
            if (applyAfter) applyOrder_.markFailure(seq);
            Json ev = Json::Obj();
            ev.SetS("type", applyAfter ? "apply_done" : "download_done");
            ev.SetS("reqId", requestId);
            ev.SetN("monitor", monitor);
            ev.SetS("id", id);
            ev.SetB("ok", false);
            ev.SetS("error", err.empty() ? "下载失败" : err);
            PostEvent(ev);
            // The UI owns download_done and interactive apply errors. Background
            // applications (tray / playlist) have no foreground progress panel.
            if (applyAfter && requestId.empty())
                SendToast("下载失败：" + (err.empty() ? "请稍后重试" : err), "error");
            return;
        }
        // Redirects and response MIME types may correct an extensionless URL.
        if (item.Str("provider") == "url") {
            isVideo = IsVideoFile(local);
            item.SetB("isVideo", isVideo);
            item.SetS("typeName", isVideo ? "直链视频" : "直链图片");
            const auto remote = item.Str("video").empty() ? item.Str("preview") : item.Str("video");
            item.SetS("video", isVideo ? remote : "");
            item.SetS("preview", isVideo ? "" : remote);
            item.SetS("thumb", isVideo ? "" : remote);
        }
        std::shared_ptr<DecodedStaticImage> predecoded;
        if (applyAfter && !isVideo && !EndsWith(Lower(local), ".gif")) {
            auto dec = std::make_shared<DecodedStaticImage>();
            if (Engine::DecodeStaticImageToBuffer(local, dstW, dstH, fit, br, ct, sa, *dec, hu)) {
                predecoded = std::move(dec);
            }
        }
        if (isStale()) return;
        item.SetS("localPath", local);
        auto* req = new ApplyReady();
        req->path = local;
        req->monitor = monitor;
        req->item = item;
        req->isVideo = isVideo;
        req->updateCurrent = updateCurrent;
        req->libraryOnly = !applyAfter;
        req->seq = seq;
        req->requestId = requestId;
        req->decodedStatic = std::move(predecoded);
        if (!note.empty()) req->item.SetS("note", note);
        if (shuttingDown_.load()) {
            delete req;
            return;
        }
        if (!PostMessageW(hwnd_, WM_APP_APPLY, 0, (LPARAM)req)) delete req;
    }).detach();
}

void App::OnApplyReady(ApplyReady* raw) {
    if (!raw) return;
    std::unique_ptr<ApplyReady> req(raw);
    if (!req->libraryOnly && !applyOrder_.current(req->monitor, req->seq)) {
        // Stale click superseded by a newer apply request; drop silently!
        return;
    }
    Json item = req->item;
    item.SetS("localPath", req->path);
    auto upsertLibrary = [&](Json entry, const std::string& localPath) -> bool {
        if (!libraryLoaded_ || FindOriginal({},localPath)) return false;
        if (localPath.empty() || !FileExists(localPath)) return false;
        entry.SetS("localPath", localPath);
        entry.SetB("missing", false);
        unsigned long long actualBytes = FileBytesOnDisk(localPath);
        if (actualBytes > 0) {
            entry.SetN("fileBytes", (double)actualBytes);
            entry.SetS("fileMb", FmtSize((double)actualBytes));
        }
        std::string thumbCand = JoinPath(JoinPath(AppDataDir(), "thumbs"), Fnv1a64Hex(Lower(localPath)) + ".jpg");
        if (FileExists(thumbCand)) entry.SetS("thumbLocal", thumbCand);
        else EnqueueThumb(localPath);

        const std::string lowPath = Lower(localPath);
        const std::string entryId = entry.Str("id", "");
        // Applying a cached preview later must not replace an explicit saved copy.
        if (IsAppCacheFile(localPath) && !entryId.empty()) {
            for (const auto& prior : library_.a) {
                const auto existing = prior.Str("localPath");
                if (prior.Str("id") == entryId && !IsAppCacheFile(existing) && FileExists(existing)) return true;
            }
        }
        Json out = Json::Arr();
        out.a.push_back(entry);
        for (auto& e : library_.a) {
            if ((!entryId.empty() && e.Str("id", "") == entryId) || Lower(e.Str("localPath", "")) == lowPath) continue;
            out.a.push_back(e);
        }
        auto previous = std::move(library_);
        library_ = std::move(out);
        if (!SaveLibrary()) {
            library_ = std::move(previous);
            return false;
        }
        Json lev = Json::Obj();
        lev.SetS("type", "library");
        lev.Set("library", library_);
        PostEvent(lev);
        return true;
    };

    if (req->libraryOnly) {
        const bool indexed = upsertLibrary(item, req->path);
        Json ev = Json::Obj();
        ev.SetS("type", "download_done");
        ev.SetS("id", item.Str("id", ""));
        ev.SetB("ok", indexed);
        if (!indexed) ev.SetS("error", "文件已保存，但本地库写入失败，请检查权限或磁盘空间");
        ev.SetS("path", req->path);
        ev.Set("item", item);
        PostEvent(ev);
        return;
    }
    RevokeAudioMonitor(req->monitor);
    std::string err;
    bool ok = req->monitor >= 0
                  ? eng_.ApplyLocal(req->path, req->isVideo, req->monitor, err, req->decodedStatic.get())
                  : eng_.ApplyLocal(req->path, req->isVideo, -1, err, req->decodedStatic.get());
    if (!ok) applyOrder_.markFailure(req->seq);
    if (ok) {
        // Startup restore must not put a wallpaper removed from the library back into it.
        if (req->updateCurrent) upsertLibrary(item, req->path);
        UpdateMouseHook();
        if (!req->isVideo && settings_.Bool("staticBackground", false)) SetDesktopWallpaperAsync(req->path);
        if (req->updateCurrent) {
            if (req->monitor >= 0) {
                SetCurrentForMonitor(req->monitor, item, true);
            } else {
                settings_.Set("current", Json::Obj());
                for (auto& m : eng_.Monitors()) SetCurrentForMonitor(m.index, item, false);
                SaveSettings();
            }
            EmitSettings();
        }
    }
    Json ev = Json::Obj();
    ev.SetS("type", "apply_done");
    ev.SetS("id", item.Str("id", ""));
    ev.SetB("ok", ok);
    ev.SetS("path", req->path);
    ev.SetS("reqId", req->requestId);
    ev.SetS("error", ok ? "" : err);
    ev.SetN("monitor", req->monitor);
    ev.SetB("fast", req->fast);
    ev.Set("item", item);
    PostEvent(ev);
    EmitEngine();
    if (ok) SendToast("已设为桌面壁纸", "ok");
    else if (req->requestId.empty()) SendToast("应用壁纸失败：" + err, "error");
}

// ------------------------------------------------------------------ commands

void App::OnMixerSaveTimer() {
    KillTimer(hwnd_, 3);
    SaveSettings();
}

void App::UpdateMixer() {
    const bool muted = settings_.Bool("muted", true);
    const bool effective = muted || ruleMute_ || autoMuteActive_;
    const double volume = settings_.Num("volume", 0);
    eng_.SetAudio(volume, effective);
    // The tray, hotkey and slider share this path. Keep the reply independent
    // of the library and any embedded recording in the current scene.
    Json ev = Json::Obj();
    ev.SetS("type", "mixer");
    ev.SetB("muted", muted);
    ev.SetB("effective", effective);
    ev.SetN("volume", volume);
    PostEvent(ev);
    // A new input restarts this one-shot. Shutdown also saves synchronously.
    if (!hwnd_ || !SetTimer(hwnd_, 3, 240, nullptr)) SaveSettings();
}

void App::HandleCtl(const Json& msg) {
    std::string op = msg.Str("op", "");
    double val = msg.Num("val", 0);
    bool settingsChanged = true, engineChanged = true;
    if (op == "volume") {
        settings_.SetN("volume", std::clamp(val, 0.0, 100.0));
        if (val > 0 && msg.Bool("unmute", false)) settings_.SetB("muted", false);
        UpdateMixer();
        return;
    } else if (op == "muted") {
        settings_.SetB("muted", msg.Bool("val", false));
        UpdateMixer();
        return;
    } else if (op == "toggle") {
        userPaused_ = !userPaused_;
        settings_.SetB("userPaused", userPaused_);
        EvaluatePause();
    } else if (op == "pause") {
        userPaused_ = true; settings_.SetB("userPaused", true); EvaluatePause();
    } else if (op == "resume") {
        userPaused_ = false; settings_.SetB("userPaused", false); EvaluatePause();
    } else if (op == "stop") {
        applyOrder_.begin(-1);
        RevokeAudioMonitor(-1);
        eng_.StopAll();
        UpdateMouseHook();
        lastDesktopWallPath_.clear();
        userPaused_ = false;
        settings_.SetB("userPaused", false);
        settings_.Set("current", Json::Obj());
        engineChanged = true;
    } else if (op == "fit") {
        settings_.SetS("fit", msg.Str("val", "cover"));
        eng_.SetFit(msg.Str("val", "cover"));
    } else if (op == "speed") {
        settings_.SetN("speed", val);
        eng_.SetSpeed(val);
    } else if (op == "brightness" || op == "contrast" || op == "saturation" || op == "hue") {
        settings_.SetN(op, val);
        eng_.SetColor(settings_.Num("brightness", 0), settings_.Num("contrast", 0),
                      settings_.Num("saturation", 0), settings_.Num("hue", 0));
    } else if (op == "energy") {
        settings_.SetB("energySave", msg.Bool("val", true));
        EvaluatePause();
    } else if (op == "smartcover") {
        settings_.SetB("smartCover", msg.Bool("val", false));
        EvaluatePause();
    } else if (op == "maxpause") {
        settings_.SetB("maximizedPause", msg.Bool("val", false));
        EvaluatePause();
    } else if (op == "battery") {
        settings_.SetB("batteryPause", msg.Bool("val", true));
        EvaluatePause();
    } else if (op == "automute") {
        settings_.SetB("autoMuteOther", msg.Bool("val", true));
        EvaluatePause();
    } else {
        settingsChanged = engineChanged = false;
    }
    if (settingsChanged) SaveSettings();
    if (settingsChanged) EmitSettings();
    if (engineChanged) EmitEngine();
    UpdateTrayTip();
}

void App::HandleSaveSettings(const Json& msg) {
    const Json* s = msg.Get("settings");
    if (!s || !s->isObj()) return;
    const bool oldAutostart = RegAutostartGet();
    const bool oldAutostartDelay = settings_.Bool("autostartDelay", false);
    const bool oldAutoCheck = settings_.Bool("autoCheckUpdate", true);
    const std::string oldActiveSource = settings_.Str("activeSource", "");
    // smartCover is only changed by ctl("smartcover"). A queued broad UI save
    // may carry a stale snapshot from before that asynchronous control reply.
    const char* keys[] = {"theme", "accent", "accentAuto", "skin", "themeOverrides", "staticBackground", "staticBackgroundV12Migrated", "activeSource", "disabledSources", "fx", "fxIntensity", "volume", "muted", "energySave", "autoMuteOther", "maximizedPause",
                          "batteryPause", "fit", "speed", "brightness", "contrast", "saturation", "hue",
                          "autostart", "autostartDelay", "webviewSleep", "webviewSleepDelay", "sceneDeepSleep", "sceneDeepSleepDelay", "sceneInteractive", "sceneFps", "cardPreview",
                          "autoCheckUpdate", "skippedVersion", "lastSeenVersion",
                          "priority", "closeToTray", "downloadDir", "previewAuto", "columns",
                          "interval", "playlistId", "rules", "playlists"};
    for (auto k : keys) {
        if (const Json* v = s->Get(k)) settings_.Set(k, *v);
    }
    const bool autoCheck = settings_.Bool("autoCheckUpdate", true);
    if (kReleaseChannel[0] && oldAutoCheck != autoCheck) {
        updateRetriesLeft_ = 2;
        nextUpdateAt_ = 0;
        if (autoCheck) nextUpdateAt_ = GetTickCount64();
        else PumpUpdateCheck();
    }
    if (s->Get("theme")) {
        themeDark_ = ResolveThemeDarkSetting(settings_);
        ApplyWindowTheme(themeDark_);
    }
    if (settings_.Str("activeSource", "") != oldActiveSource) {
        std::lock_guard<std::mutex> bg(browseMu_);
        browse_.clear();
        browseOrder_.clear();
    }
    if (s->Get("autostart") || s->Get("autostartDelay")) {
        bool on = settings_.Bool("autostart", false);
        bool delay = settings_.Bool("autostartDelay", false);
        if (on != oldAutostart || (on && delay != oldAutostartDelay)) RegAutostartSet(on);
        settings_.SetB("autostart", RegAutostartGet());
    }
    SetPriority(settings_.Str("priority", "normal"));
    std::string dd = settings_.Str("downloadDir", "");
    if (!dd.empty()) EnsureDir(dd);
    ApplyEngineSettings();
    UpdateMouseHook();
    SaveSettings();
    EmitSettings();
    EmitEngine();
    UpdateTrayTip();
}

void App::HandleFav(const Json& msg) {
    const Json* item = msg.Get("item");
    if (!item) return;
    std::string id = item->Str("id", "");
    Json favs = settings_.Get("favorites") && settings_.Get("favorites")->isArr() ? *settings_.Get("favorites") : Json::Arr();
    bool removed = false;
    for (size_t i = 0; i < favs.a.size(); ++i) {
        if (favs.a[i].Str("id", "") == id) {
            favs.a.erase(favs.a.begin() + i);
            removed = true;
            break;
        }
    }
    if (!removed) favs.a.insert(favs.a.begin(), *item);
    const auto previous = settings_.Get("favorites") ? *settings_.Get("favorites") : Json::Arr();
    settings_.Set("favorites", favs);
    if (!SaveSettings()) {
        settings_.Set("favorites", previous);
        SendToast("未能保存收藏，请检查文件占用或磁盘空间后重试", "error");
        return;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "favs");
    ev.Set("favorites", favs);
    PostEvent(ev);
    SendToast(removed ? "已取消收藏" : "已加入收藏", "ok");
}

std::set<std::string> App::ActiveWallpaperPaths() {
    std::set<std::string> paths;
    const auto engine = eng_.State();
    if (const auto* slots = engine.Get("slots"))
        for (const auto& slot : slots->a) paths.insert(CanonicalPathLow(slot.Str("path")));
    if (const auto* current = settings_.Get("current"))
        for (const auto& pair : current->o) paths.insert(CanonicalPathLow(pair.second.Str("localPath")));
    paths.erase("");
    return paths;
}

static bool IsSupportedMediaPath(const std::string& path);

static bool RecyclableMediaFile(const std::string& path) {
    if (path.size() < 4 || path[1] != ':' || path[2] != '\\' || path.find('\0') != std::string::npos ||
        path.find_first_of(":*?", 2) != std::string::npos || !IsSupportedMediaPath(path) ||
        GetDriveTypeW(W(path.substr(0, 3)).c_str()) != DRIVE_FIXED) return false;
    const auto attr = GetFileAttributesW(W(path).c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
}

// Queue a single Explorer recycle operation. Do not fall back to permanent deletion.
static std::set<std::string> RecycleMedia(HWND owner, const std::set<std::string>& files) {
    std::set<std::string> queued, moved;
    IFileOperation* op = nullptr;
    if (files.empty() || FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER,
                                                IID_PPV_ARGS(&op)))) return moved;
    if (owner) op->SetOwnerWindow(owner);
    if (SUCCEEDED(op->SetOperationFlags(FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO | FOF_NOCONFIRMATION |
                                        FOF_SILENT | FOF_NOERRORUI))) {
        for (const auto& path : files) {
            IShellItem* file = nullptr;
            if (FAILED(SHCreateItemFromParsingName(W(path).c_str(), nullptr, IID_PPV_ARGS(&file)))) continue;
            if (SUCCEEDED(op->DeleteItem(file, nullptr))) queued.insert(path);
            file->Release();
        }
        if (!queued.empty()) op->PerformOperations();
    }
    op->Release();
    for (const auto& path : queued)
        if (GetFileAttributesW(W(path).c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND)
            moved.insert(path);
    return moved;
}

void App::HandleLibraryRemove(const Json& msg) {
    if (!libraryLoaded_) { SendToast("本地库暂时只读，请检查文件后重新打开软件", "error"); return; }
    const bool trash = msg.Bool("moveToTrash", false);
    // Match the exact record the user confirmed, including the original path.
    using Key = std::pair<std::string, std::string>;
    std::set<Key> requested, chosen;
    auto request = [&](const Json& entry) {
        const auto id = entry.Str("id"), path = entry.Str("path");
        if (!id.empty() || !path.empty()) requested.emplace(id, path);
    };
    if (const auto* entries = msg.Get("items")) {
        if (!entries->isArr()) return;
        for (const auto& entry : entries->a) request(entry);
    } else request(msg);
    auto key = [](const Json& row) -> Key { return {row.Str("id"), row.Str("localPath")}; };
    const auto active = ActiveWallpaperPaths();
    std::set<std::string> paths;
    bool needsStop = false;
    for (const auto& row : library_.a) {
        const auto pair = key(row);
        const auto& [id,path] = pair;
        if (!requested.count(pair) || row.Bool("builtinWallpaper") || FindOriginal(id, path)) continue;
        if (trash) {
            if (!RecyclableMediaFile(path)) continue;
            if (active.count(CanonicalPathLow(path))) {
                if (!msg.Bool("stopActive", false)) continue;
                needsStop = true;
            }
            paths.insert(path);
        }
        chosen.insert(pair);
    }
    if (needsStop) {
        Json stop = Json::Obj();
        stop.SetS("op", "stop");
        HandleCtl(stop);
    }
    const auto moved = RecycleMedia(hwnd_, paths);
    Json next = Json::Arr();
    size_t count = 0;
    for (const auto& row : library_.a) {
        if (chosen.count(key(row)) && (!trash || moved.count(row.Str("localPath")))) ++count;
        else next.Push(row);
    }
    if (!count) {
        SendToast(trash ? "未能移入回收站，记录已保留。请检查占用、路径或改选仅从本地库移除" :
                          "未找到相符的本地库记录，请刷新后重试", "info");
        return;
    }
    auto previous = std::move(library_);
    library_ = std::move(next);
    if (!SaveLibrary()) {
        library_ = std::move(previous);
        SendToast(trash ? "文件已移走，但本地库写入失败，请稍后清理失效记录" :
                          "本地库写入失败，记录已保留", "error");
        return;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "library");
    ev.Set("library", library_);
    if (!moved.empty()) {
        Json removed = Json::Arr();
        for (const auto& path : moved) removed.Push(Json::S(path));
        ev.Set("removedPaths", removed);
        std::lock_guard<std::mutex> guard(browseMu_);
        browse_.clear();
        browseOrder_.clear();
    }
    PostEvent(ev);
    auto result = std::string(trash ? "已移入回收站 " : "已从本地库移除 ") + std::to_string(count) + " 张";
    if (count < requested.size()) result += "，另有 " + std::to_string(requested.size() - count) + " 张未处理，请检查占用或文件路径";
    SendToast(result, count < requested.size() ? "info" : "ok");
}

static bool IsSupportedMediaPath(const std::string& path) {
    return IsVideoFile(path) || HasExt(path, {".jpg", ".jpeg", ".png", ".webp", ".bmp", ".gif"});
}

static void CollectMediaPathsRecursive(const std::string& root, std::vector<std::string>& out, int depth = 0) {
    if (depth > 12 || root.empty()) return;
    DWORD attr = GetFileAttributesW(W(root).c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        if (IsSupportedMediaPath(root)) out.push_back(root);
        return;
    }
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(root, "*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string name = U(fd.cFileName);
        if (name == "." || name == "..") continue;
        std::string full = JoinPath(root, name);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                CollectMediaPathsRecursive(full, out, depth + 1);
        } else if (IsSupportedMediaPath(full)) {
            out.push_back(std::move(full));
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static bool ProbeImageDimensions(const std::string& path, int& outW, int& outH) {
    outW = 0; outH = 0;
    FILE* f = _wfopen(W(path).c_str(), L"rb");
    if (!f) return false;
    unsigned char buf[65536];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    if (n < 16) return false;
    // PNG
    if (n >= 24 && buf[0] == 0x89 && buf[1] == 'P' && buf[2] == 'N' && buf[3] == 'G') {
        outW = (buf[16] << 24) | (buf[17] << 16) | (buf[18] << 8) | buf[19];
        outH = (buf[20] << 24) | (buf[21] << 16) | (buf[22] << 8) | buf[23];
        return outW > 0 && outH > 0;
    }
    // GIF
    if (n >= 10 && buf[0] == 'G' && buf[1] == 'I' && buf[2] == 'F') {
        outW = buf[6] | (buf[7] << 8);
        outH = buf[8] | (buf[9] << 8);
        return outW > 0 && outH > 0;
    }
    // BMP
    if (n >= 26 && buf[0] == 'B' && buf[1] == 'M') {
        int bw = (int)(buf[18] | (buf[19] << 8) | (buf[20] << 16) | (buf[21] << 24));
        int bh = (int)(buf[22] | (buf[23] << 8) | (buf[24] << 16) | (buf[25] << 24));
        outW = std::abs(bw); outH = std::abs(bh);
        return outW > 0 && outH > 0;
    }
    // WebP
    if (n >= 30 && std::memcmp(buf, "RIFF", 4) == 0 && std::memcmp(buf + 8, "WEBP", 4) == 0) {
        if (std::memcmp(buf + 12, "VP8X", 4) == 0) {
            outW = 1 + (buf[24] | (buf[25] << 8) | (buf[26] << 16));
            outH = 1 + (buf[27] | (buf[28] << 8) | (buf[29] << 16));
            return outW > 0 && outH > 0;
        }
        if (std::memcmp(buf + 12, "VP8L", 4) == 0 && n >= 25) {
            unsigned int bits = buf[21] | (buf[22] << 8) | (buf[23] << 16) | (buf[24] << 24);
            outW = 1 + (int)(bits & 0x3FFF);
            outH = 1 + (int)((bits >> 14) & 0x3FFF);
            return outW > 0 && outH > 0;
        }
        if (std::memcmp(buf + 12, "VP8 ", 4) == 0 && n >= 30) {
            outW = (buf[26] | (buf[27] << 8)) & 0x3FFF;
            outH = (buf[28] | (buf[29] << 8)) & 0x3FFF;
            return outW > 0 && outH > 0;
        }
    }
    // JPEG
    if (buf[0] == 0xFF && buf[1] == 0xD8) {
        size_t i = 2;
        while (i + 9 < n) {
            if (buf[i] != 0xFF) { i++; continue; }
            while (i < n && buf[i] == 0xFF) i++;
            if (i >= n) break;
            unsigned char marker = buf[i++];
            if (marker == 0xD9 || marker == 0xDA) break;
            if (i + 1 >= n) break;
            size_t len = (buf[i] << 8) | buf[i + 1];
            if (len < 2 || i + len > n) break;
            if ((marker >= 0xC0 && marker <= 0xC3) || (marker >= 0xC5 && marker <= 0xC7) ||
                (marker >= 0xC9 && marker <= 0xCB) || (marker >= 0xCD && marker <= 0xCF)) {
                if (i + 7 < n) {
                    outH = (buf[i + 3] << 8) | buf[i + 4];
                    outW = (buf[i + 5] << 8) | buf[i + 6];
                    return outW > 0 && outH > 0;
                }
            }
            i += len;
        }
    }
    return false;
}

static bool ProbeVideoDimensions(const std::string& path, int& outW, int& outH) {
    outW = 0; outH = 0;
    IPropertyStore* ps = nullptr;
    if (FAILED(SHGetPropertyStoreFromParsingName(W(path).c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&ps))) || !ps)
        return false;
    PROPVARIANT vw{}, vh{};
    PropVariantInit(&vw);
    PropVariantInit(&vh);
    if (SUCCEEDED(ps->GetValue(PKEY_Video_FrameWidth, &vw)) && (vw.vt == VT_UI4 || vw.vt == VT_I4))
        outW = (int)vw.ulVal;
    if (SUCCEEDED(ps->GetValue(PKEY_Video_FrameHeight, &vh)) && (vh.vt == VT_UI4 || vh.vt == VT_I4))
        outH = (int)vh.ulVal;
    PropVariantClear(&vw);
    PropVariantClear(&vh);
    ps->Release();
    return outW > 0 && outH > 0;
}

void App::AddLocalFiles(const std::vector<std::string>& paths) {
    if (!libraryLoaded_) { SendToast("本地库暂时只读，请检查文件后重新打开软件", "error"); return; }
    std::vector<std::string> expanded;
    expanded.reserve(paths.size());
    for (const auto& p : paths) {
        CollectMediaPathsRecursive(p, expanded, 0);
    }
    std::set<std::string> seen;
    for (const auto& row : library_.a) seen.insert(Lower(row.Str("localPath")));
    std::vector<Json> batch;
    int skippedExisting = 0;
    for (const auto& path : expanded) {
        if (!FileExists(path) || !IsSupportedMediaPath(path)) continue;
        if (FindOriginal({},path)) { ++skippedExisting; continue; }
        std::string id = "local:" + path;
        if (!seen.insert(Lower(path)).second) { ++skippedExisting; continue; }
        bool isVideo = IsVideoFile(path);
        int rw = 0, rh = 0;
        if (isVideo) ProbeVideoDimensions(path, rw, rh);
        else ProbeImageDimensions(path, rw, rh);
        std::string fileMb;
        double fileBytes = 0;
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(W(path).c_str(), GetFileExInfoStandard, &fad)) {
            fileBytes = (double)(((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow);
            fileMb = FmtSize(fileBytes);
        }
        std::string thumbCand = JoinPath(JoinPath(AppDataDir(), "thumbs"), Fnv1a64Hex(Lower(path)) + ".jpg");
        Json item = Json::Obj();
        item.SetS("id", id);
        item.SetS("provider", "local");
        item.SetS("typeName", isVideo ? "本地视频" : "本地图片");
        item.SetS("title", BaseNameNoExt(path));
        item.SetB("isVideo", isVideo);
        item.SetS("localPath", path);
        if (FileExists(thumbCand)) item.SetS("thumbLocal", thumbCand);
        item.SetS("thumb", "");
        item.SetS("preview", "");
        item.SetS("video", "");
        item.SetN("rw", rw);
        item.SetN("rh", rh);
        if (fileBytes > 0) item.SetN("fileBytes", fileBytes);
        if (!fileMb.empty()) item.SetS("fileMb", fileMb);
        item.SetB("missing", false);
        batch.push_back(std::move(item));
    }
    const auto added = batch.size();
    if (added) {
        // Merge once instead of shifting and scanning the library once per file.
        std::reverse(batch.begin(), batch.end());
        library_.a.insert(library_.a.begin(), std::make_move_iterator(batch.begin()),
                          std::make_move_iterator(batch.end()));
        if (!SaveLibrary()) {
            library_.a.erase(library_.a.begin(), library_.a.begin() + added);
            SendToast("本地库写入失败，请检查目录权限或磁盘空间后再导入", "error");
            return;
        }
        for (size_t i = 0; i < added; ++i)
            if (!library_.a[i].Get("thumbLocal")) EnqueueThumb(library_.a[i].Str("localPath"));
        Json ev = Json::Obj();
        ev.SetS("type", "library");
        ev.Set("library", library_);
        PostEvent(ev);
        SendToast("已导入 " + std::to_string(added) + " 个本地壁纸，可在「本地壁纸库」查看", "ok");
    } else if (skippedExisting > 0) {
        SendToast("这些文件已经在本地壁纸库中了", "info");
    } else {
        SendToast("未找到支持的图片或视频文件", "info");
    }
}

void App::HandleLocalImport() {
    std::vector<wchar_t> buf(65536, 0);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"媒体文件\0*.mp4;*.webm;*.mkv;*.mov;*.avi;*.m4v;*.jpg;*.jpeg;*.png;*.webp;*.bmp;*.gif\0所有文件\0*.*\0";
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"选择要导入的本地壁纸";
    if (!GetOpenFileNameW(&ofn)) return;
    std::vector<std::string> paths;
    wchar_t* p = buf.data();
    std::wstring first = p;
    p += first.size() + 1;
    if (*p == 0) {
        paths.push_back(U(first));
    } else {
        while (*p) {
            std::wstring name = p;
            paths.push_back(U(first + L"\\" + name));
            p += name.size() + 1;
        }
    }
    AddLocalFiles(paths);
}

void App::OnDropFiles(HDROP drop) {
    if (!drop) return;
    UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    std::vector<std::string> paths;
    for (UINT i = 0; i < n; ++i) {
        UINT len = DragQueryFileW(drop, i, nullptr, 0);
        if (!len) continue;
        std::wstring w(len + 1, 0);
        DragQueryFileW(drop, i, &w[0], len + 1);
        w.resize(len);
        paths.push_back(U(w));
    }
    DragFinish(drop);
    std::vector<std::string> mediaPaths;
    int importedScenes = 0;
    for (const auto& p : paths) {
        if (HasExt(p, {".html", ".htm", ".zip"}) ||
            (DirExists(p) && (FileExists(JoinPath(p, "scene.json")) || FileExists(JoinPath(p, "index.html"))))) {
            std::string sid, sname, conflict;
            if (ImportScenePath(p, sid, sname, false, &conflict)) {
                if (conflict.empty()) ++importedScenes;
                continue;
            }
        }
        mediaPaths.push_back(p);
    }
    if (importedScenes > 0) {
        HandleSceneList();
        SendToast("已导入 " + std::to_string(importedScenes) + " 个互动壁纸，可在「创造模式」查看", "ok");
    }
    if (!mediaPaths.empty()) AddLocalFiles(mediaPaths);
}

void App::HandleListProcesses() {
    std::set<std::string> names;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof pe;
        if (Process32FirstW(snap, &pe)) {
            do {
                if (pe.szExeFile[0]) names.insert(U(pe.szExeFile));
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    Json arr = Json::Arr();
    for (auto& n : names) arr.Push(Json::S(n));
    Json ev = Json::Obj();
    ev.SetS("type", "processes");
    ev.Set("items", arr);
    PostEvent(ev);
}

void App::HandleDiagnostics() {
    Json ev = Json::Obj();
    ev.SetS("type", "diagnostics");
    ev.Set("data", eng_.Diagnostics());
    DWORD pc = GetPriorityClass(GetCurrentProcess());
    const char* pcName = "normal";
    if (pc == IDLE_PRIORITY_CLASS) pcName = "idle";
    else if (pc == BELOW_NORMAL_PRIORITY_CLASS) pcName = "below";
    else if (pc == ABOVE_NORMAL_PRIORITY_CLASS) pcName = "above";
    else if (pc == HIGH_PRIORITY_CLASS) pcName = "high";
    ev.SetS("priority", settings_.Str("priority", "normal"));
    ev.SetS("priorityActual", pcName);
    ev.SetB("webviewSleep", settings_.Bool("webviewSleep", true));
    ev.SetN("webviewSleepDelay", std::clamp((int)settings_.Num("webviewSleepDelay", 10), 5, 600));
    ev.SetB("autostart", RegAutostartGet());
    ev.SetB("autostartDelay", settings_.Bool("autostartDelay", false));
    ev.SetS("exe", ExePath());
    ev.SetS("appDir", AppDataDir());
    ev.SetS("time", NowStamp());
    // v24: real-time process memory (main process + full descendant WebView2 process tree)
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    Json mem = Json::Obj();
    double selfWsMb = 0.0, selfPrivMb = 0.0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
        selfWsMb = (double)pmc.WorkingSetSize / 1048576.0;
        selfPrivMb = (double)pmc.PrivateUsage / 1048576.0;
    }
    double treeWsMb = selfWsMb, treePrivMb = selfPrivMb;
    int childCount = 0;
    {
        const DWORD selfPid = GetCurrentProcessId();
        std::vector<std::pair<DWORD, DWORD>> procEdges;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe{};
            pe.dwSize = sizeof(pe);
            if (Process32FirstW(snap, &pe)) {
                do {
                    if (pe.th32ProcessID != 0 && pe.th32ProcessID != selfPid) {
                        procEdges.emplace_back(pe.th32ProcessID, pe.th32ParentProcessID);
                    }
                } while (Process32NextW(snap, &pe));
            }
            CloseHandle(snap);
        }
        std::set<DWORD> treePids;
        treePids.insert(selfPid);
        bool expanded = true;
        while (expanded) {
            expanded = false;
            for (const auto& edge : procEdges) {
                if (treePids.count(edge.second) && !treePids.count(edge.first)) {
                    treePids.insert(edge.first);
                    expanded = true;
                }
            }
        }
        for (DWORD pid : treePids) {
            if (pid == selfPid) continue;
            HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
            if (!hp) hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (hp) {
                PROCESS_MEMORY_COUNTERS_EX cpmc{};
                cpmc.cb = sizeof(cpmc);
                if (GetProcessMemoryInfo(hp, (PROCESS_MEMORY_COUNTERS*)&cpmc, sizeof(cpmc))) {
                    treeWsMb += (double)cpmc.WorkingSetSize / 1048576.0;
                    treePrivMb += (double)cpmc.PrivateUsage / 1048576.0;
                    childCount++;
                }
                CloseHandle(hp);
            }
        }
    }
    mem.SetN("workingSetMb", selfWsMb);
    mem.SetN("privateMb", selfPrivMb);
    mem.SetN("mainPrivateMb", selfPrivMb);
    mem.SetN("treeWorkingSetMb", treeWsMb);
    mem.SetN("treePrivateMb", treePrivMb);
    mem.SetN("childProcessCount", childCount);
    const char* winStateTxt = "运行中";
    if (!controller_) winStateTxt = "托盘休眠已释放";
    else if (mainWinState_ == MainWinState::Minimized) winStateTxt = "最小化常驻低占";
    else if (mainWinState_ == MainWinState::TrayHidden) winStateTxt = "已收进托盘";
    else if (mainWinState_ == MainWinState::Restoring) winStateTxt = "恢复中";
    mem.SetS("mainWebViewStatus", winStateTxt);
    mem.SetS("suspendStatus", lastSuspendStatus_);
    mem.SetS("sceneEngineStatus", eng_.SceneEngineStatus());
    mem.SetB("sceneDeepSleep", settings_.Bool("sceneDeepSleep", true));
    mem.SetN("sceneDeepSleepDelay", std::clamp((int)settings_.Num("sceneDeepSleepDelay", 30), 10, 600));
    mem.SetB("mouseHookActive", mouseHook_ != nullptr);
    ev.SetS("suspendStatus", lastSuspendStatus_);
    ev.SetB("sceneDeepSleep", settings_.Bool("sceneDeepSleep", true));
    ev.SetN("sceneDeepSleepDelay", std::clamp((int)settings_.Num("sceneDeepSleepDelay", 30), 10, 600));
    ev.SetS("pauseReason", lastPauseReason_);
    ev.SetS("pauseReasonCode", pauseReasonCode_);
    ev.SetS("pauseExe", pauseExe_);
    ev.SetN("pauseMonitor", pauseMonitor_);
    ev.Set("memory", mem);
    PostEvent(ev);
}

void App::SetWallpaperCacheFolder(const std::string& parent) {
    const auto dirs = CacheFolders();
    const auto def = DefaultCacheFolder();
    const bool reset = CanonicalPathLow(parent) == CanonicalPathLow(def);
    auto dest = reset ? def : (CustomCacheFolder(parent) ? parent : JoinPath(parent, "PapaWallpaperCache"));
    const auto canon = CanonicalPathLow(dest);
    if ((!reset && !CustomCacheFolder(dest)) || W(dest).size() > MAX_PATH - 92 ||
        IsPathUnderDir(CanonicalPathLow(settings_.Str("downloadDir")), canon)) {
        SendToast("请选择较短的本地路径，缓存文件夹不能包含下载目录", "info"); return;
    }
    for (const auto& dir : dirs) {
        if (CanonicalPathLow(dir) != canon && (IsPathUnderDir(canon, CanonicalPathLow(dir)) ||
            IsPathUnderDir(CanonicalPathLow(dir), canon))) {
            SendToast("请勿将两个缓存文件夹放在彼此内部", "info"); return;
        }
    }
    // Do not adopt or scan an unrelated folder, even when its name matches.
    if (!reset && !ValidCacheFolder(dest)) {
        if (CreateDirectoryW(W(dest).c_str(), nullptr) == 0 || !PlainDirectory(dest) ||
            !AtomicWriteFile(JoinPath(dest, ".papa-cache"), "PapaWallpaperCache/1", false)) {
            SendToast("无法创建专用缓存文件夹。请换一个可写、没有同名文件夹的位置", "error"); return;
        }
    }
    if (reset) EnsureDir(dest);
    const auto probe = ValidCacheFolder(dest) ? ReserveTempFile(dest, ".tmp") : std::string();
    if (probe.empty() || !DeleteFileW(W(probe).c_str())) {
        SendToast("所选位置不可写，已保留原缓存位置", "error"); return;
    }
    Json past = Json::Arr();
    for (const auto& dir : dirs)
        if (dir != def && CanonicalPathLow(dir) != canon) past.Push(Json::S(dir));
    {
        std::lock_guard<std::mutex> guard(mu_);
        Json next = settings_;
        next.SetS("wallpaperCacheDir", dest);
        next.Set("previousCacheDirs", past);
        if (!settingsLoaded_ || !AtomicWriteFile(JoinPath(AppDataDir(), "settings.json"), next.Dump())) {
            SendToast("保存失败，仍使用原缓存位置", "error"); return;
        }
        settings_ = std::move(next);
    }
    RefreshCacheFolders();
    EmitSettings();
    SendToast("新壁纸将缓存到所选位置，已有文件保留在原处", "ok");
}

void App::HandleFolderPick(const Json& msg) {
    const bool cache = msg.Str("cmd") == "pick_cache_folder";
    BROWSEINFOW bi{};
    bi.hwndOwner = hwnd_;
    bi.lpszTitle = cache ? L"选择新壁纸的缓存位置，将创建 PapaWallpaperCache 子文件夹，已有文件保留在原处" : L"选择壁纸下载目录";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t path[MAX_PATH] = {0};
    if (SHGetPathFromIDListW(pidl, path)) {
        std::string dir = U(path);
        if (cache) {
            CoTaskMemFree(pidl);
            SetWallpaperCacheFolder(dir);
            return;
        }
        if (IsAppCacheFile(dir)) {
            CoTaskMemFree(pidl);
            SendToast("请选择缓存文件夹以外的下载目录", "info");
            return;
        }
        settings_.SetS("downloadDir", dir);
        EnsureDir(dir);
        SaveSettings();
        EmitSettings();
        Json ev = Json::Obj();
        ev.SetS("type", "folder");
        ev.SetS("path", dir);
        PostEvent(ev);
    }
    CoTaskMemFree(pidl);
}

void App::HandleWindow(const Json& msg) {
    std::string op = msg.Str("op", "");
    if (op == "min") ShowWindow(hwnd_, SW_MINIMIZE);
    else if (op == "max") ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
    else if (op == "close") PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    else if (op == "quit") PostMessageW(hwnd_, WM_APP_QUIT, 0, 0);
    else if (op == "show") ShowMain();
    else if (op == "hide") HideMain();
    else if (op == "drag") {
        POINT cursor{};
        if (GetCursorPos(&cursor) && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
            ReleaseCapture();
            // Return from the WebView message callback before entering the native move loop.
            PostMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(cursor.x, cursor.y));
        }
    } else if (op == "resize") {
        std::string edge = msg.Str("edge", "");
        int ht = 0;
        if (edge == "top") ht = HTTOP;
        else if (edge == "bottom") ht = HTBOTTOM;
        else if (edge == "left") ht = HTLEFT;
        else if (edge == "right") ht = HTRIGHT;
        else if (edge == "tl") ht = HTTOPLEFT;
        else if (edge == "tr") ht = HTTOPRIGHT;
        else if (edge == "bl") ht = HTBOTTOMLEFT;
        else if (edge == "br") ht = HTBOTTOMRIGHT;
        POINT cursor{};
        if (ht && !IsZoomed(hwnd_) && GetCursorPos(&cursor) && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
            ReleaseCapture();
            PostMessageW(hwnd_, WM_NCLBUTTONDOWN, ht, MAKELPARAM(cursor.x, cursor.y));
        }
    }
}

static bool IsHexName(const std::string& s, size_t size) {
    return s.size() == size && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

struct StorageFile {
    std::string path, key;
    uint64_t bytes, modified;
    bool wallpaper = false;
};

// Scan only immediate regular files. Never recurse into a user-selected path.
static void ScanStorage(const std::string& dir, const std::function<void(StorageFile)>& visit) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(dir,"*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        const auto full = JoinPath(dir, U(fd.cFileName));
        visit({full, CanonicalPathLow(full), ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow,
               ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime});
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

void App::HandleClearCache(const Json& msg) {
    if (!libraryLoaded_) { SendToast("本地库尚未就绪，请稍后再试", "info"); return; }
    const bool preview = msg.Str("cmd") == "cache_preview";
    const auto scope = msg.Str("scope", "cache");
    if (scope != "cache" && scope != "wallpapers" && scope != "all") return;
    const auto thumbs = JoinPath(AppDataDir(), "thumbs");
    const auto active = ActiveWallpaperPaths();
    std::set<std::string> pinned = active, keepThumbs, libraryThumbs, imports, legacy;
    auto protectThumb = [&](const Json& row, std::set<std::string>& out) {
        const auto path = row.Str("localPath");
        if (!row.Str("thumbLocal").empty()) out.insert(CanonicalPathLow(row.Str("thumbLocal")));
        if (!path.empty()) out.insert(CanonicalPathLow(JoinPath(thumbs, Fnv1a64Hex(Lower(path)) + ".jpg")));
    };
    auto pin = [&](const Json& row) {
        if (!row.Str("localPath").empty()) pinned.insert(CanonicalPathLow(row.Str("localPath")));
        protectThumb(row, keepThumbs);
    };
    if (const auto* cur = settings_.Get("current")) for (const auto& pair : cur->o) pin(pair.second);
    if (const auto* fav = settings_.Get("favorites")) for (const auto& row : fav->a) pin(row);
    if (const auto* lists = settings_.Get("playlists"))
        for (const auto& list : lists->a) if (const auto* rows = list.Get("items")) for (const auto& row : rows->a) pin(row);
    for (const auto& row : library_.a) {
        const auto p = CanonicalPathLow(row.Str("localPath"));
        if (p.empty()) continue;
        const auto provider = row.Str("provider"), id = row.Str("id");
        if (provider == "local" || provider.empty() || provider == kOriginalSource || id.starts_with("local:") ||
            row.Bool("builtinWallpaper")) imports.insert(p);
        else if (!id.empty() && (IsHttpsUrl(row.Str("preview")) || IsHttpsUrl(row.Str("video"))) &&
                 Lower(BaseNameNoExt(p)) == Lower(SafeCacheId(id))) legacy.insert(p);
        protectThumb(row, libraryThumbs);
    }
    // An older client also allowed importing files from inside the cache directory.
    // Protect unrelated names, local imports, explicitly saved copies and playback references.
    std::vector<StorageFile> media, idleThumbs, linkedThumbs;
    std::set<std::string> eligible;
    int retained = 0, inUse = 0, temporary = 0, totalThumbs = 0, offline = 0;
    const auto dirs = CacheFolders();
    for (const auto& dir : dirs) {
        if (!ValidCacheFolder(dir)) {
            if (dir != DefaultCacheFolder()) ++offline;
            continue;
        }
        ScanStorage(dir, [&](StorageFile f) {
            if (EndsWith(f.key, ".part") || EndsWith(f.key, ".tmp")) { ++temporary; return; }
            if (!IsSupportedMediaPath(f.key)) return;
            const auto stem = Lower(BaseNameNoExt(f.key));
            const bool hashed = stem.starts_with("media-") && IsHexName(stem.substr(6), 64);
            if (imports.count(f.key) || pinned.count(f.key) ||
                !(hashed || (dir == DefaultCacheFolder() && legacy.count(f.key)))) {
                ++retained;
                if (active.count(f.key)) ++inUse;
                return;
            }
            f.wallpaper = true;
            eligible.insert(f.key);
            media.push_back(std::move(f));
        });
    }
    for (const auto& row : library_.a)
        if (!eligible.count(CanonicalPathLow(row.Str("localPath")))) protectThumb(row, keepThumbs);
    if (PlainDirectory(thumbs)) ScanStorage(thumbs, [&](StorageFile f) {
        if (EndsWith(f.key, ".part") || EndsWith(f.key, ".tmp")) { ++temporary; return; }
        if (!EndsWith(f.key, ".jpg") || !IsHexName(Lower(BaseNameNoExt(f.key)),16)) return;
        ++totalThumbs;
        if (keepThumbs.count(f.key) || imports.count(f.key) || pinned.count(f.key)) return;
        if (libraryThumbs.count(f.key)) linkedThumbs.push_back(std::move(f));
        else idleThumbs.push_back(std::move(f));
    });
    auto size = [](const std::vector<StorageFile>& files) {
        uint64_t sum = 0;
        for (const auto& f : files) sum += f.bytes;
        return sum;
    };
    // Bind a confirmation to the exact set of candidates, not just their count.
    std::string fingerprint;
    for (const auto* group : {&media, &idleThumbs, &linkedThumbs}) {
        fingerprint += "|";
        for (const auto& f : *group)
            fingerprint += f.key + ":" + std::to_string(f.bytes) + ":" + std::to_string(f.modified) + "\n";
    }
    const auto token = Sha256Hex(fingerprint);
    if (preview || token.empty() || msg.Str("token") != token) {
        Json ev = Json::Obj();
        ev.SetS("type", "cache_preview");
        ev.SetS("token", token);
        ev.SetB("changed", !preview);
        ev.SetN("wallpapers", static_cast<double>(media.size()));
        ev.SetN("retained", retained);
        ev.SetN("active", inUse);
        ev.SetN("thumbs", totalThumbs);
        ev.SetN("idle", static_cast<double>(idleThumbs.size()));
        ev.SetN("linked", static_cast<double>(linkedThumbs.size()));
        ev.SetN("temporary", temporary);
        ev.SetN("offline", offline);
        ev.SetN("folders", static_cast<double>(dirs.size()));
        ev.SetS("cacheSize", FmtSize((double)size(idleThumbs)));
        ev.SetS("wallpaperSize", FmtSize((double)size(media)));
        ev.SetS("allSize", FmtSize((double)(size(media) + size(idleThumbs) + size(linkedThumbs))));
        PostEvent(ev);
        return;
    }
    std::set<std::string> removed;
    Json deletedPaths = Json::Arr();
    uint64_t freed = 0;
    int failed = 0, deletedThumbs = 0;
    auto erase = [&](const StorageFile& file) {
        const auto name = W(file.path);
        WIN32_FILE_ATTRIBUTE_DATA attr{};
        if (!GetFileAttributesExW(name.c_str(), GetFileExInfoStandard, &attr) ||
            (attr.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            file.bytes != (((uint64_t)attr.nFileSizeHigh << 32) | attr.nFileSizeLow) ||
            file.modified != (((uint64_t)attr.ftLastWriteTime.dwHighDateTime << 32) | attr.ftLastWriteTime.dwLowDateTime) ||
            !DeleteFileW(name.c_str())) {
            ++failed;
            return;
        }
        freed += file.bytes;
        if (file.wallpaper) {
            removed.insert(file.key);
            deletedPaths.Push(Json::S(file.path));
        } else ++deletedThumbs;
    };
    if (scope != "cache") for (const auto& file : media) erase(file);
    bool saved = true;
    if (!removed.empty()) {
        Json next = Json::Arr();
        for (const auto& row : library_.a) if (!removed.count(CanonicalPathLow(row.Str("localPath")))) next.Push(row);
        if (next.a.size() != library_.a.size()) {
            Json previous = std::move(library_);
            library_ = std::move(next);
            if (!(saved = SaveLibrary())) {
                library_ = std::move(previous);
                for (auto& row : library_.a) if (removed.count(CanonicalPathLow(row.Str("localPath")))) row.SetB("missing", true);
            }
        }
        Json ev = Json::Obj();
        ev.SetS("type", "library");
        ev.Set("library", library_);
        ev.Set("removedPaths", deletedPaths);
        PostEvent(ev);
    }
    if (scope != "wallpapers") {
        for (const auto& file : idleThumbs) erase(file);
        if (scope == "all" && removed.size() == media.size() && saved)
            for (const auto& file : linkedThumbs) erase(file);
    }
    {
        std::lock_guard<std::mutex> guard(browseMu_);
        browse_.clear();
        browseOrder_.clear();
    }
    TrimProcessMemory();
    Json ev = Json::Obj();
    ev.SetS("type", "cache");
    ev.SetS("freed", FmtSize((double)freed));
    ev.SetN("freedBytes", (double)freed);
    ev.SetN("deletedWallpapers", static_cast<double>(removed.size()));
    ev.SetN("deletedThumbs", deletedThumbs);
    ev.SetN("keptWallpapers", static_cast<double>(retained + media.size() - removed.size()));
    ev.SetN("keptThumbs", totalThumbs - deletedThumbs);
    ev.SetN("active", inUse);
    ev.SetN("temporary", temporary);
    ev.SetN("failed", failed);
    ev.SetN("offline", offline);
    ev.SetB("saved", saved);
    PostEvent(ev);
}

void App::HandleRevealFile(const Json& msg) {
    std::string p = msg.Str("path", "");
    if (p.empty() || !FileExists(p)) {
        SendToast("文件不存在或已被移动", "error");
        return;
    }
    std::wstring param = L"/select,\"" + W(p) + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
}

void App::HandleNext() {
    // If an interactive wallpaper scene is currently active, rotate smoothly across installed scenes!
    if (eng_.HasActiveScene()) {
        Json all = LoadAllScenesJson();
        if (all.isArr() && all.a.size() >= 2) {
            std::string curId;
            Json st = eng_.State();
            if (const Json* slots = st.Get("slots"); slots && slots->isArr()) {
                for (const auto& sl : slots->a) {
                    if (sl.Str("mode", "") == "scene" && !sl.Str("sceneId", "").empty()) {
                        curId = sl.Str("sceneId", "");
                        break;
                    }
                }
            }
            size_t nextIdx = 0;
            for (size_t i = 0; i < all.a.size(); ++i) {
                if (all.a[i].Str("id", "") == curId) { nextIdx = (i + 1) % all.a.size(); break; }
            }
            const Json& nextSc = all.a[nextIdx];
            Json req = Json::Obj();
            req.SetS("sceneId", nextSc.Str("id", ""));
            if (const Json* sp = nextSc.Get("savedProps")) req.Set("props", *sp);
            req.SetN("monitor", -1);
            HandleSceneApply(req);
            return;
        }
    }
    std::vector<Json> cand;
    if (const auto* list = ActivePlaylist(); list && StepPlaylist(*list, 1)) return;
    for (auto& e : library_.a) if (FileExists(e.Str("localPath", ""))) cand.push_back(e);
    if (cand.empty()) {
        const Json* favs = settings_.Get("favorites");
        if (favs && favs->isArr()) for (auto& e : favs->a) if (FileExists(e.Str("localPath", ""))) cand.push_back(e);
    }
    if (cand.empty()) {
        const Json* favs = settings_.Get("favorites");
        if (favs && favs->isArr()) for (auto& e : favs->a) cand.push_back(e);
    }
    if (cand.empty()) { SendToast("本地库和收藏还是空的，先挑一张壁纸吧", "info"); return; }
    StepCandidates(std::move(cand), 1);
}

void App::HandlePrev() {
    if (eng_.HasActiveScene()) {
        Json all = LoadAllScenesJson();
        if (all.isArr() && all.a.size() >= 2) {
            std::string curId;
            Json st = eng_.State();
            if (const Json* slots = st.Get("slots"); slots && slots->isArr()) {
                for (const auto& sl : slots->a) {
                    if (sl.Str("mode", "") == "scene" && !sl.Str("sceneId", "").empty()) {
                        curId = sl.Str("sceneId", "");
                        break;
                    }
                }
            }
            size_t prevIdx = all.a.size() - 1;
            for (size_t i = 0; i < all.a.size(); ++i) {
                if (all.a[i].Str("id", "") == curId) {
                    prevIdx = (i + all.a.size() - 1) % all.a.size();
                    break;
                }
            }
            const Json& prevSc = all.a[prevIdx];
            Json req = Json::Obj();
            req.SetS("sceneId", prevSc.Str("id", ""));
            if (const Json* sp = prevSc.Get("savedProps")) req.Set("props", *sp);
            req.SetN("monitor", -1);
            HandleSceneApply(req);
            return;
        }
    }
    if (const auto* list = ActivePlaylist(); list && StepPlaylist(*list, -1)) return;
    std::vector<Json> cand;
    for (auto& e : library_.a) if (FileExists(e.Str("localPath", ""))) cand.push_back(e);
    if (cand.empty()) {
        const Json* favs = settings_.Get("favorites");
        if (favs && favs->isArr()) for (auto& e : favs->a) cand.push_back(e);
    }
    if (cand.empty()) { SendToast("本地库和收藏还是空的，先挑一张壁纸吧", "info"); return; }
    StepCandidates(std::move(cand), -1);
}

void App::HandleRandom() {
    std::vector<Json> cand;
    for (auto& e : library_.a) if (FileExists(e.Str("localPath", ""))) cand.push_back(e);
    const Json* favs = settings_.Get("favorites");
    if (favs && favs->isArr()) {
        for (auto& e : favs->a) cand.push_back(e);
    }
    if (cand.empty()) { SendToast("本地库和收藏还是空的，先挑一张壁纸吧", "info"); return; }
    StepCandidates(std::move(cand), 1, true);
}

// Desktop icons belong to Explorer, not to our saved preferences. Read back the
// actual state and touch only the visibility flag when the user asks to change it.
void App::HandleDesktopIcons(const Json& msg) {
    const auto* value = msg.Get("visible");
    std::optional<bool> wanted;
    if (value && value->type == Json::BOOL && !safeMode_) wanted = value->b;
    const auto actual = DesktopIcons(wanted);
    Json ev = Json::Obj();
    ev.SetS("type", "desktop_icons");
    if (actual) ev.SetB("visible", *actual);
    PostEvent(ev);
    if (value && (!wanted || !actual || *actual != *wanted))
        SendToast("无法切换桌面图标，可右键桌面，在「查看」中更改", "info");
}

void App::HandleWelcome(const Json& msg) {
    const bool oldPending = settings_.Bool("welcomePending", false);
    const bool oldStartup = settings_.Bool("autostart", false);
    const bool oldBackground = settings_.Bool("staticBackground", false);
    const auto* startup = msg.Get("autostart");
    const auto* background = msg.Get("staticBackground");
    if (startup && startup->type == Json::BOOL && startup->b != oldStartup) {
        RegAutostartSet(startup->b);
        settings_.SetB("autostart", RegAutostartGet());
        if (settings_.Bool("autostart") != startup->b) SendToast("自启动未更改，请在设置里重试", "info");
    }
    if (background && background->type == Json::BOOL) settings_.SetB("staticBackground", background->b);
    settings_.SetB("welcomePending", false);
    if (!SaveSettings()) {
        settings_.SetB("welcomePending", oldPending);
        settings_.SetB("staticBackground", oldBackground);
        if (settings_.Bool("autostart") != oldStartup) {
            RegAutostartSet(oldStartup);
            settings_.SetB("autostart", RegAutostartGet());
        }
        SendToast("预设置保存失败，请检查数据目录权限后重试", "error");
    } else if (msg.Get("visible")) HandleDesktopIcons(msg);
    EmitSettings();
}

void App::HandleCommand(const Json& msg) {
    std::string cmd = msg.Str("cmd", "");
    if (cmd == "boot") HandleBoot();
    else if (cmd == "page") HandlePage(msg);
    else if (cmd == "apply") HandleApply(msg);
    else if (cmd == "apply_local") HandleApplyLocal(msg);
    else if (cmd == "download") HandleDownload(msg);
    else if (cmd == "ctl") HandleCtl(msg);
    else if (cmd == "theme_sync") ApplyWindowTheme(msg.Bool("dark", true));
    else if (cmd == "save_settings") HandleSaveSettings(msg);
    else if (cmd == "desktop_icons") HandleDesktopIcons(msg);
    else if (cmd == "finish_welcome") HandleWelcome(msg);
    else if (cmd == "usage_consent" && kReleaseChannel[0]) {
        const auto* flag=msg.Get("enabled");
        if (flag && flag->type==Json::BOOL) {
            usageEnabled_.store(false);
            const auto marker=JoinPath(AppDataDir(),"usage-consent.txt");
            const bool marked=AtomicWriteFile(marker,flag->b ? "yes-official-v2" : "no");
            settings_.SetB("usageOptIn",flag->b && marked);
            const bool saved=SaveSettings();
            if (flag->b && (!marked || !saved)) {
                settings_.SetB("usageOptIn",false);
                if (marked) AtomicWriteFile(marker,"no");
                SendToast("无法保存设置，使用统计保持关闭","error");
            } else if (!flag->b && !marked && !saved) {
                SendToast("本次运行已停用统计，设置未能保存，请检查写入权限并在重启前重试","error");
            } else {
                usageEnabled_.store(flag->b);
            }
            nextUsageTick_=GetTickCount64()+2000;
            EmitSettings();
        }
    }
    else if (cmd == "fav") HandleFav(msg);
    else if (cmd == "library_remove") HandleLibraryRemove(msg);
    else if (cmd == "library_clean_missing") HandleLibraryCleanMissing(msg);
    else if (cmd == "local_import") HandleLocalImport();
    else if (cmd == "download_url") HandleDownloadUrl(msg);
    else if (cmd == "mascot_pick") HandleMascotPick(msg);
    else if (cmd == "mascot_set_data") HandleMascotSetData(msg);
    else if (cmd == "mascot_clear") HandleMascotClear(msg);
    else if (cmd == "theme_list") HandleThemeList();
    else if (cmd == "theme_save") HandleThemeSave(msg);
    else if (cmd == "theme_import") HandleThemeImport();
    else if (cmd == "theme_import_url") HandleThemeImportUrl(msg);
    else if (cmd == "theme_export") HandleThemeExport(msg);
    else if (cmd == "theme_delete") HandleThemeDelete(msg);
    else if (cmd == "theme_open_dir") HandleThemeOpenDir();
    else if (cmd == "theme_pick_mascot") HandleThemePickMascot(msg);
    else if (cmd == "source_list") HandleSourceList();
    else if (cmd == "source_save") HandleSourceSave(msg);
    else if (cmd == "source_import") HandleSourceImport();
    else if (cmd == "source_import_url") HandleSourceImportUrl(msg);
    else if (cmd == "manifest_close") {
        std::lock_guard lock(catalogMutex_);
        ++catalogEpoch_;
        catalogPreview_ = catalogFirstPage_ = Json();
    }
    else if (cmd == "source_export") HandleSourceExport(msg);
    else if (cmd == "source_test") HandleSourceTest(msg);
    else if (cmd == "source_delete") HandleSourceDelete(msg);
    else if (cmd == "source_open_dir") HandleSourceOpenDir();
    else if (cmd == "source_pick_folder") HandleSourcePickFolder();
    else if (cmd == "source_creds_save") HandleSourceCredsSave(msg);
    else if (cmd == "source_creds_clear") HandleSourceCredsClear(msg);
    else if (cmd == "list_processes") HandleListProcesses();
    else if (cmd == "diagnostics") HandleDiagnostics();
    else if (cmd == "remount") {
        eng_.Reattach();
        RestoreCurrent();
        EmitEngine();
        const Json diag = eng_.Diagnostics();
        const double slots = diag.Num("slotCount", 0);
        if (slots > 0) SendToast("已重新挂载桌面层", "ok");
        else SendToast("没有可用的桌面表面（" + std::to_string((int)diag.Num("monitorCount", 0)) +
                       " 屏 · 0 个表面）。引擎初始化失败，请查看引擎诊断。", "error");
        HandleDiagnostics();
    } else if (cmd == "pick_folder" || cmd == "pick_cache_folder") HandleFolderPick(msg);
    else if (cmd == "reset_cache_folder") SetWallpaperCacheFolder(DefaultCacheFolder());
    else if (cmd == "open_folder") {
        std::string p = msg.Str("path", settings_.Str("downloadDir", ""));
        if (!p.empty() && DirExists(p)) ShellExecuteW(nullptr, L"open", W(p).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (cmd == "open_url") {
        std::string u = Trim(msg.Str("url", ""));
        if (IsSafeHttpUrl(u)) ShellExecuteW(nullptr, L"open", W(u).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (cmd == "reveal_file") HandleRevealFile(msg);
    else if (cmd == "window") HandleWindow(msg);
    else if (cmd == "clear_cache" || cmd == "cache_preview") HandleClearCache(msg);
    else if (cmd == "prev") HandlePrev();
    else if (cmd == "random") HandleRandom();
    else if (cmd == "trim_memory") HandleTrimMemory();
    else if (cmd == "scene_list") HandleSceneList();
    else if (cmd == "scene_apply") HandleSceneApply(msg);
    else if (cmd == "scene_update_props") HandleSceneUpdateProps(msg);
    else if (cmd == "scene_read_code") HandleSceneReadCode(msg);
    else if (cmd == "scene_save") HandleSceneSave(msg);
    else if (cmd == "scene_import") HandleSceneImport(msg.Bool("editAfter", false));
    else if (cmd == "scene_import_url") HandleSceneImportUrl(msg);
    else if (cmd == "scene_import_resolve") HandleSceneImportResolve(msg);
    else if (cmd == "scene_export") HandleSceneExport(msg);
    else if (cmd == "scene_delete") HandleSceneDelete(msg);
    else if (cmd == "scene_open_dir") HandleSceneOpenDir(msg);
    else if (cmd == "scene_pick_media") HandleScenePickMedia(msg);
    else if (cmd == "scene_preview_media") HandleScenePreviewMedia(msg);
    else if (cmd == "scene_env_sim") HandleSceneEnvSim(msg);
#ifdef PAPA_STORE
    else if (cmd == "check_update" && msg.Bool("manual",true)) {
        if ((INT_PTR)ShellExecuteW(hwnd_, L"open", L"ms-windows-store://downloadsandupdates",
                                    nullptr, nullptr, SW_SHOWNORMAL) <= 32)
            SendToast("请在 Microsoft Store 的下载页面检查更新", "info");
    }
#else
    else if (cmd == "check_update") HandleCheckUpdate(msg.Bool("manual", true));
    else if (cmd == "update_dialog") HandleUpdateDialog(msg);
#endif
    else if (cmd == "sync_portal") {
        const bool explicitRefresh = msg.Bool("manual", false);
        if (explicitRefresh || settings_.Bool("autoCheckUpdate", true)) {
            // Opening About already requests the manifest. Use that response for
            // updates too. The announcement refresh button only updates content.
            HandleCheckUpdate(false, explicitRefresh || updateDialogOpen_);
        } else {
            Json ev = Json::Obj();
            ev.SetS("type","portal_skipped");
            PostEvent(ev);
        }
    }
#ifdef PAPA_STORE
    // Microsoft Store installs updates for this package.
#else
    else if (cmd == "download_update") HandleDownloadUpdate(msg);
    else if (cmd == "cancel_update") CancelUpdate(true);
    else if (cmd == "install_update") InstallVerifiedUpdate();
    else if (cmd == "skip_update_version") HandleSkipUpdateVersion(msg);
#endif
    else if (cmd == "next") HandleNext();
    else if (cmd == "save_ui_session") {
        if (const Json* sess = msg.Get("session"); sess && sess->isObj()) {
            uiSession_ = *sess;
            sleepReady_ = !sess->Bool("keepEditor");
        }
    } else if (cmd == "ui_interactive") {
        updateUiReady_ = true;
        PumpUpdateCheck();
        const ULONGLONG now = GetTickCount64();
        const bool isRestore = wakeStartTick_ > 0 && startupTick_ > 0 && (wakeStartTick_ - startupTick_ > 500);
        const ULONGLONG baseTick = isRestore ? wakeStartTick_ : startupTick_;
        LogSummary("startup ui_interactive_ms=" + std::to_string(baseTick ? (now - baseTick) : 0) +
                   " mode=" + (isRestore ? "restore" : "cold"));
        wakeStartTick_ = 0;
        // Phase 2: hydrate heavy disk manifests (library/themes/sources/scenes/mascots) strictly AFTER first interactive frame!
        if (!bootExtrasQueued_) {
            bootExtrasQueued_ = true;
            activeBgTasks_.fetch_add(1);
            std::thread([this]() {
                struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
                if (shuttingDown_.load()) return;
                EmitDeferredBootData();
            }).detach();
        }
    } else if (cmd == "playlists" || cmd == "rules") {
        // The UI saves both through save_settings; accepting these keeps older bridge calls harmless.
        if (const Json* v = msg.Get(cmd == "playlists" ? "playlists" : "rules")) {
            settings_.Set(cmd == "playlists" ? "playlists" : "rules", *v);
            SaveSettings();
            EmitSettings();
        }
    }
}

void App::OnWebMessage(const std::string& raw, const std::vector<std::string>& droppedPaths, bool trustedHardware) {
    bool ok = false;
    Json msg = Json::Parse(raw, &ok);
    if (!ok || !msg.isObj()) {
        LogNative("OnWebMessage invalid json");
        return;
    }
    std::string cmd = msg.Str("cmd", "");
    // No payload/log/permission handling from a scene iframe or a different main origin.
    if (cmd == "hardware_access") {
        if (trustedHardware) HandleHardwareAccess(msg);
        return;
    }
    if (cmd == "audio_access") {
        if (trustedHardware) HandleAudioAccess(msg);
        return;
    }
    if (cmd == "source_status") {
        if (trustedHardware) HandleSourceStatus(msg);
        return;
    }
    if (cmd == "source_device") {
        if (trustedHardware) HandleSourceDevice(msg);
        return;
    }
    if ((cmd == "source_creds_save" || cmd == "source_creds_clear") && !trustedHardware) return;
    if (cmd == "source_creds_save" || cmd == "mascot_set_data" || cmd == "scene_save" || cmd == "theme_save") {
        LogNative("OnWebMessage cmd=" + cmd + " (redacted)");
    } else {
        LogNative("OnWebMessage " + raw.substr(0, 160));
    }
    if (cmd == "drop_files") {
        if (droppedPaths.empty()) {
            SendToast("未识别到可导入的本地文件路径", "info");
            return;
        }
        std::vector<std::string> mediaPaths;
        int importedScenes = 0;
        for (const auto& p : droppedPaths) {
            if (HasExt(p, {".html", ".htm", ".zip"}) ||
                (DirExists(p) && (FileExists(JoinPath(p, "scene.json")) || FileExists(JoinPath(p, "index.html"))))) {
            std::string sid, sname, conflict;
            if (ImportScenePath(p, sid, sname, false, &conflict)) {
                if (conflict.empty()) ++importedScenes;
                continue;
            }
            }
            if (HasExt(p, {".json"})) {
                std::string rawJson;
                if (ReadFile(p, rawJson)) {
                    bool jOk = false;
                    Json j = Json::Parse(rawJson, &jOk);
                    if (jOk && j.isObj()) {
                        std::string sc = j.Str("schema", "");
                        if (sc == "ccwall-theme/v1" || EndsWith(Lower(p), ".ccwall-theme.json")) {
                            Json wrap = Json::Obj();
                            wrap.Set("theme", j);
                            HandleThemeSave(wrap);
                            continue;
                        }
                        if (sc == "ccwall-source/v1" || sc == "ccwall-source-bundle/v1" ||
                            EndsWith(Lower(p), ".ccwall-source.json")) {
                            ImportSourcePayloadJson(j, false);
                            continue;
                        }
                    }
                }
            }
            mediaPaths.push_back(p);
        }
        if (importedScenes > 0) {
            HandleSceneList();
            SendToast("已导入 " + std::to_string(importedScenes) + " 个互动壁纸，可在「创造模式」查看", "ok");
        }
        if (!mediaPaths.empty()) AddLocalFiles(mediaPaths);
        return;
    }
    if (cmd == "drop_mascot") {
        HandleMascotDrop(msg, droppedPaths);
        return;
    }
    HandleCommand(msg);
}

// ------------------------------------------------------------------ pause / timer / restore

bool App::IsFullscreenForeground(std::string* exeOut, bool* maximizedOut, int* monitorOut) const {
    if (maximizedOut) *maximizedOut = false;
    if (monitorOut) *monitorOut = -1;
    HWND fg = GetForegroundWindow();
    if (!fg || fg == hwnd_) return false;
    wchar_t cls[64] = {0};
    GetClassNameW(fg, cls, 63);
    std::wstring c = cls;
    if (c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd" || c == L"Shell_SecondaryTrayWnd" ||
        c == L"DV2ControlHost" || c == L"Windows.UI.Core.CoreWindow" || c == L"XamlExplorerHostIslandWindow" ||
        c == L"TopLevelWindowForOverflowXamlIsland" || c == L"MultitaskingViewFrame" ||
        c == L"CrawlWallpaperSurface" || c == L"CrawlWallpaperPublicSurface" || c == L"CrawlWallpaperPersonalSurface")
        return false;
    if (IsIconic(fg) || !IsWindowVisible(fg)) return false;
    // Screenshot fix: ignore transparent click-through or semi-transparent layered overlays,
    // while keeping opaque layered windows (e.g. borderless fullscreen games) detectable!
    LONG_PTR exStyle = GetWindowLongPtrW(fg, GWL_EXSTYLE);
    if (exStyle & WS_EX_TRANSPARENT) return false;
    if (exStyle & WS_EX_LAYERED) {
        BYTE alpha = 255;
        DWORD lflags = 0;
        if (GetLayeredWindowAttributes(fg, nullptr, &alpha, &lflags) && (lflags & LWA_ALPHA) && alpha < 250) {
            return false;
        }
    }
    if (maximizedOut && IsZoomed(fg)) *maximizedOut = true;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    std::string exe;
    if (pid) {
        HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (hp) {
            wchar_t path[MAX_PATH * 2] = {0};
            DWORD sz = MAX_PATH * 2;
            if (QueryFullProcessImageNameW(hp, 0, path, &sz)) exe = Lower(PathName(U(path)));
            CloseHandle(hp);
        }
    }
    if (exeOut) *exeOut = exe;
    if (!exe.empty()) {
        if (exe == Lower(PathName(ExePath()))) return false;
        static const char* kCaptureExes[] = {
            "screenclippinghost.exe", "snippingtool.exe", "snipaste.exe", "pixpin.exe",
            "sharex.exe", "wechatocr.exe", "fscapture.exe", "qqscreencapture.exe",
            "lightshot.exe", "greenshot.exe", "flameshot.exe", "screenclip.exe",
            "searchhost.exe", "startmenuexperiencehost.exe", "shellexperiencehost.exe",
            "textinputhost.exe", "lockapp.exe", "gamebar.exe", "explorer.exe"
        };
        for (const char* cap : kCaptureExes) {
            if (exe == cap) return false;
        }
    }
    RECT wr{};
    if (!GetWindowRect(fg, &wr)) return false;
    HMONITOR hm = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    int monitorIndex = -1;
    for (auto& m : eng_.Monitors()) {
        if (m.hmon == hm) { monitorIndex = m.index; break; }
    }
    if (monitorOut) *monitorOut = monitorIndex;
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(hm, &mi)) return false;
    RECT mr = mi.rcMonitor;
    return wr.left <= mr.left + 2 && wr.top <= mr.top + 2 && wr.right >= mr.right - 2 && wr.bottom >= mr.bottom - 2;
}

void App::OnSessionChange(WPARAM wparam, LPARAM lparam) {
    if (lparam == WTS_CURRENT_SESSION) {
        if (wparam == WTS_SESSION_LOCK || wparam == WTS_SESSION_LOGOFF) sessionLocked_ = true;
        else if (wparam == WTS_SESSION_UNLOCK) {
            sessionLocked_ = false;
            eng_.Tick();
        }
        EvaluatePause();
        TickHardware(GetTickCount64());
        TickAudio(GetTickCount64());
    }
}

void App::OnDisplayOrPowerResume(bool force) {
    if (force) hardwareSuspended_ = false;
    if (safeMode_ || hardwareSuspended_) return;
    if (!force && eng_.ReuseDisplaySurfaces()) {
        EvaluatePause();
        return;
    }
    LogNative("WM_DISPLAYCHANGE / WM_POWERBROADCAST -> refresh desktop surfaces");
    eng_.RefreshMonitors();
    coverGates_.clear();
    Json topology=Json::Obj();
    topology.SetS("type","topology");
    topology.Set("monitors",eng_.MonitorsJson());
    PostEvent(topology);
    if (webReady_) HandleSceneList();
    UpdateMouseHook();
    EmitEngine();
    EmitSettings();
    TickHardware(GetTickCount64());
    TickAudio(GetTickCount64());
}

// Estimate visible desktop using opaque application bounds. Skip overlays,
// shell surfaces, cloaked virtual desktops, and wallpaper surfaces.
static BOOL CALLBACK CollectCoverWindows(HWND w, LPARAM param) {
    if (!IsWindowVisible(w) || IsIconic(w) || w == GetShellWindow()) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (!pid) return TRUE;
    LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT)) return TRUE;
    if (ex & WS_EX_LAYERED) {
        // Only count layered windows with explicit, fully opaque uniform alpha.
        // Unknown per-pixel alpha, color key, and translucent overlays cannot
        // reliably be represented by their outer rectangle.
        BYTE alpha = 0;
        DWORD flags = 0;
        if (!GetLayeredWindowAttributes(w, nullptr, &alpha, &flags) ||
            !(flags & LWA_ALPHA) || (flags & LWA_COLORKEY) || alpha != 255)
            return TRUE;
    }
    wchar_t cls[128]{};
    GetClassNameW(w, cls, 128);
    for (auto name : {L"WorkerW", L"Progman", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"#32768", L"Windows.UI.Core.CoreWindow",
                      L"CrawlWallpaperSurface", L"CrawlWallpaperPublicSurface", L"CrawlWallpaperPersonalSurface"})
        if (wcscmp(name,cls)==0) return TRUE;
    DWORD hidden = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &hidden, sizeof hidden)) && hidden) return TRUE;
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(w,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof r)) && !GetWindowRect(w,&r)) return TRUE;
    if (r.right>r.left && r.bottom>r.top)
        reinterpret_cast<std::vector<visibility::Rect>*>(param)->push_back({r.left,r.top,r.right,r.bottom});
    return TRUE;
}

// While paused for a fullscreen application, notice a foreground/rect change
// promptly. The existing rule evaluator remains the sole pause/resume authority.
void App::CheckFullscreenExit() {
    if (!fullscreenProbe_ || sessionLocked_ || hardwareSuspended_) return;
    HWND fg = GetForegroundWindow();
    RECT r{};
    if (fg && (fg != fullscreenProbe_ ||
        (GetWindowRect(fg, &r) && !EqualRect(&r, &fullscreenRect_)) ||
        (pauseReasonCode_ == "d3d_fullscreen" && !SystemBusyForFullscreen())))
        EvaluatePause();
}

void App::EvaluatePause() {
    std::string exe;
    bool maximized = false;
    int fgMonitor = -1;
    bool full = IsFullscreenForeground(&exe, &maximized, &fgMonitor);
    const bool energyCfg = settings_.Bool("energySave", true);
    const bool systemBusy = SystemBusyForFullscreen();
    const bool energyGlobal = energyCfg && (sessionLocked_ || systemBusy);
    const bool energyPerMonitor = energyCfg && full && !energyGlobal;
    const bool energy = energyGlobal || energyPerMonitor;
    bool maxp = settings_.Bool("maximizedPause", false) && maximized && fgMonitor >= 0;
    bool batt = settings_.Bool("batteryPause", true) && OnBattery();
    bool rp = false, rm = false;
    const Json* rules = settings_.Get("rules");
    if (rules && rules->isArr() && !exe.empty()) {
        for (auto& r : rules->a) {
            std::string re = Lower(r.Str("exe", ""));
            if (!re.empty() && re == exe) {
                std::string act = r.Str("action", "pause");
                if (act == "pause") rp = true;
                else if (act == "mute") rm = true;
                break;
            }
        }
    }
    bool shouldPause = userPaused_ || energyGlobal || batt || rp;
    const auto monitors = eng_.Monitors();
    std::set<int> nextCovered;
    if (!shouldPause && !monitors.empty() && settings_.Bool("smartCover", true)) {
        std::vector<visibility::Rect> windows;
        const auto tick = GetTickCount64();
        std::map<std::wstring,visibility::Gate> gates;
        if (EnumWindows(CollectCoverWindows, reinterpret_cast<LPARAM>(&windows))) {
            for (const auto& m : monitors) {
                const RECT& r = m.workRect;
                auto& gate = gates[m.device] = coverGates_[m.device];
                if (gate.Update(visibility::Cover({r.left,r.top,r.right,r.bottom},windows),tick))
                    nextCovered.insert(m.index);
            }
            coverGates_.swap(gates);
        } else {
            // Preserve the last decision across a transient enumeration failure.
            nextCovered = coveredMonitors_;
        }
    } else coverGates_.clear();
    const bool coverageChanged = nextCovered != coveredMonitors_;
    coveredMonitors_.swap(nextCovered);
    const bool anyMonitorPause = ((energyPerMonitor || maxp) && fgMonitor >= 0) || !coveredMonitors_.empty();
    std::string nextReasonCode = "none";
    if (userPaused_) nextReasonCode = "manual";
    else if (energyGlobal && sessionLocked_) nextReasonCode = "lock";
    else if (energyGlobal && systemBusy) nextReasonCode = "d3d_fullscreen";
    else if (batt) nextReasonCode = "battery";
    else if (rp) nextReasonCode = "rule";
    else if (energyPerMonitor && fgMonitor >= 0) nextReasonCode = "fullscreen";
    else if (maxp) nextReasonCode = "maximized";
    else if (!coveredMonitors_.empty()) nextReasonCode = "covered";

    bool changed = coverageChanged || shouldPause != lastPaused_ || energy != energyPaused_ || maxp != maxPaused_ ||
                   batt != batteryPaused_ || rp != rulePaused_ || rm != ruleMute_ || exe != ruleExe_ ||
                   nextReasonCode != pauseReasonCode_;
    const int affected = (nextReasonCode=="fullscreen" || nextReasonCode=="maximized") ? fgMonitor :
        (nextReasonCode=="covered" ? *coveredMonitors_.begin() : -1);
    changed = changed || affected!=pauseMonitor_;
    if (nextReasonCode != pauseReasonCode_ || affected!=pauseMonitor_ ||
        ((nextReasonCode=="fullscreen" || nextReasonCode=="maximized" || nextReasonCode=="rule") && exe!=pauseExe_)) {
        pauseReasonCode_ = nextReasonCode;
        pauseExe_ = (nextReasonCode == "fullscreen" || nextReasonCode == "maximized" || nextReasonCode == "rule") ? exe : "";
        pauseMonitor_ = (nextReasonCode == "fullscreen" || nextReasonCode == "maximized") ? fgMonitor : -1;
        if (nextReasonCode == "covered") pauseMonitor_ = *coveredMonitors_.begin();
        pauseSince_ = (nextReasonCode == "none") ? 0 : GetTickCount64();
        LogSummary("pause_state_change paused=" + std::to_string((shouldPause || anyMonitorPause) ? 1 : 0) +
                   " reason=" + pauseReasonCode_ +
                   " exe=" + (pauseExe_.empty() ? "-" : pauseExe_) +
                   " monitor=" + std::to_string(pauseMonitor_));
    }
    if (hwnd_ && (nextReasonCode == "fullscreen" || nextReasonCode == "d3d_fullscreen" || nextReasonCode == "maximized")) {
        const HWND fg = GetForegroundWindow();
        if (fg && GetWindowRect(fg, &fullscreenRect_)) {
            if (!fullscreenProbe_) SetTimer(hwnd_, 4, 160, nullptr);
            fullscreenProbe_ = fg;
        }
    } else if (fullscreenProbe_) {
        KillTimer(hwnd_, 4);
        fullscreenProbe_ = nullptr;
    }
    energyPaused_ = energy;
    maxPaused_ = maxp;
    batteryPaused_ = batt;
    rulePaused_ = rp;
    ruleMute_ = rm;
    ruleExe_ = exe;
    if (shouldPause != lastPaused_) {
        eng_.SetPaused(shouldPause);
        lastPaused_ = shouldPause;
        UpdateMouseHook();
    }
    // Screenshot fix: ONLY suspend/hide WebView2 on genuine Windows lock screen (sessionLocked_)!
    // Fullscreen windows/games/screenshots only pause via state.paused = true so the wallpaper stays visible.
    eng_.SetGlobalOccluded(sessionLocked_);
    for (const auto& m : monitors) {
        bool monitorPause = coveredMonitors_.count(m.index) || (fgMonitor == m.index && (energyPerMonitor || maxp));
        eng_.SetMonitorPaused(m.index, monitorPause);
        eng_.SetMonitorOccluded(m.index, false);
    }
    const bool autoMuteCfg = settings_.Bool("autoMuteOther", true);
    autoMuteEnabled_.store(autoMuteCfg);
    const bool otherAudio = autoMuteCfg && otherAudioDetected_.load();
    const ULONGLONG now = GetTickCount64();
    if (otherAudio) otherAudioUntil_ = now + 1500;
    if (!autoMuteCfg) otherAudioUntil_ = 0;
    const bool autoMute = autoMuteCfg && otherAudioUntil_ > now;
    const bool autoChanged = autoMute != autoMuteActive_;
    autoMuteActive_ = autoMute;
    eng_.SetAudio(settings_.Num("volume", 0), settings_.Bool("muted", true) || rm || autoMute);
    if (changed || autoChanged) { EmitEngine(); UpdateTrayTip(); }
    TickAudio(GetTickCount64());
}

void App::RestoreCurrent() {
    const Json* cur = settings_.Get("current");
    if (!cur || !cur->isObj()) return;
    std::string err;
    // Static decodes for one restore batch must not cancel sibling screens.
    const uint64_t restoreSeq = applyOrder_.begin(-1);
    auto applySaved = [&](const Json& item, int monIdx) -> bool {
        RevokeAudioMonitor(monIdx);
        if (item.Str("kind", "") == "scene" || !item.Str("sceneId", "").empty()) {
            std::string sid = item.Str("sceneId", "");
            std::string sdir = item.Str("sceneDir", "");
            std::string entry = item.Str("sceneEntry", "index.html");
            if (sdir.empty() || !FileExists(JoinPath(sdir, entry))) {
                Json found;
                if (FindSceneById(sid, found)) {
                    sdir = found.Str("dir", "");
                    entry = found.Str("entry", "index.html");
                }
            }
            if (!sdir.empty() && FileExists(JoinPath(sdir, entry))) {
                Json props = item.Get("sceneProps") && item.Get("sceneProps")->isObj() ? *item.Get("sceneProps") : Json::Obj();
                return eng_.ApplyScene(sid, sdir, entry, props, monIdx, err);
            }
            return false;
        }
        std::string path = item.Str("localPath", "");
        if (!path.empty() && FileExists(path)) {
            const bool isVid = item.Bool("isVideo", IsVideoFile(path));
            const bool isGif = EndsWith(Lower(path), ".gif");
            // Item 02: offload heavy static WIC image decode off the startup UI critical path!
            if (!isVid && !isGif) {
                int dstW = 1920, dstH = 1080;
                eng_.GetSlotSize(monIdx, dstW, dstH);
                const std::string fit = eng_.Fit();
                const double br = eng_.Brightness(), ct = eng_.Contrast(), sat = eng_.Saturation(), hu = eng_.Hue();
                const uint64_t seq = restoreSeq;
                activeBgTasks_.fetch_add(1);
                std::thread([this, path, monIdx, item, dstW, dstH, fit, br, ct, sat, hu, seq]() {
                    struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
                    if (shuttingDown_.load() || !applyOrder_.current(monIdx, seq)) return;
                    auto dec = std::make_shared<DecodedStaticImage>();
                    bool okDec = Engine::DecodeStaticImageToBuffer(path, dstW, dstH, fit, br, ct, sat, *dec, hu);
                    if (shuttingDown_.load() || !applyOrder_.current(monIdx, seq)) return;
                    auto* r = new ApplyReady();
                    r->path = path;
                    r->monitor = monIdx;
                    r->item = item;
                    r->isVideo = false;
                    r->updateCurrent = false;
                    r->libraryOnly = false;
                    r->fast = true;
                    r->seq = seq;
                    if (okDec) r->decodedStatic = std::move(dec);
                    if (!PostMessageW(hwnd_, WM_APP_APPLY, 0, (LPARAM)r)) delete r;
                }).detach();
                return true;
            }
            return eng_.ApplyLocal(path, isVid, monIdx, err);
        }
        return false;
    };
    std::vector<const Json*> savedList;
    for (auto& kv : cur->o) {
        if (kv.second.isObj()) savedList.push_back(&kv.second);
    }
    size_t monOrd = 0;
    for (auto& m : eng_.Monitors()) {
        const Json* item = cur->Get(U(m.device));
        if (item && item->isObj() && applySaved(*item, m.index)) { monOrd++; continue; }
        if (!savedList.empty()) {
            const Json* fallback = monOrd < savedList.size() ? savedList[monOrd] : savedList[0];
            if (!applySaved(*fallback, m.index)) {
                for (const Json* cand : savedList) {
                    if (cand != fallback && applySaved(*cand, m.index)) break;
                }
            }
        }
        monOrd++;
    }
    UpdateMouseHook();
    BroadcastEnvToScenes(true);
}

const Json* App::ActivePlaylist() const {
    const auto* lists = settings_.Get("playlists");
    if (!lists || !lists->isArr()) return nullptr;
    const auto selected = settings_.Str("playlistId");
    const Json* fallback = nullptr;
    for (const auto& list : lists->a) {
        if (list.Bool("active")) return &list;
        if (!selected.empty() && list.Str("id") == selected) fallback = &list;
    }
    return fallback;
}

void App::StepCandidates(std::vector<Json> rows, int direction, bool shuffle) {
    auto items = Json::Arr();
    items.a = std::move(rows);
    auto queue = Json::Obj();
    queue.Set("items", std::move(items));
    queue.SetB("shuffle", shuffle);
    StepPlaylist(queue, direction);
}

bool App::StepPlaylist(const Json& list, int direction) {
    const auto* items = list.Get("items");
    if (!items || !items->isArr()) return false;
    std::vector<const Json*> rows;
    for (const auto& row : items->a) if (row.isObj()) rows.push_back(&row);
    const int count = (int)rows.size();
    if (!count) return false;

    // Successful applications update current. A cancelled/failed download,
    // reordered playlist or previous list must not advance an unrelated cursor.
    int current = -1;
    if (const auto* slots = settings_.Get("current"); slots && slots->isObj()) {
        for (const auto& slot : slots->o) {
            const auto id = slot.second.Str("id"), path = slot.second.Str("localPath");
            for (int i = 0; i < count; ++i) {
                if ((!id.empty() && rows[i]->Str("id") == id) ||
                    (!path.empty() && rows[i]->Str("localPath") == path)) {
                    current = i;
                    break;
                }
            }
            if (current >= 0) break;
        }
    }
    // A failed asynchronous attempt leaves current unchanged. Advance past it
    // only while the exact same playlist and request are still current.
    const auto signature = Fnv1a64Hex(list.Dump());
    const bool skipFailed = signature == attemptedList_ && applyOrder_.failed(playlistAttempt_);
    const int from = skipFailed ? attemptedRow_ : current;
    int next = (from < 0 ? (direction < 0 ? count - 1 : 0) : (from + direction + count) % count);
    if (direction > 0 && list.Bool("shuffle") && count > 1) {
        next = (int)(RandomU64() % (uint64_t)count);
        if (next == from) next = (next + 1) % count;
    }
    if (skipFailed && count > 2 && next == current) next = (next + direction + count) % count;
    lastRotate_ = GetTickCount64();
    ApplyItemAsync(*rows[next], -1, true, false);
    playlistAttempt_ = applyOrder_.latest();
    attemptedRow_ = next;
    attemptedList_ = signature;
    return true;
}

void App::OnPlaylistTick() {
    if (userPaused_ || energyPaused_ || maxPaused_ || batteryPaused_ || rulePaused_) return;
    const auto* active = ActivePlaylist();
    if (!active || !active->Bool("enabled", true)) return;
    const auto interval = std::clamp((int)active->Num("interval", settings_.Num("interval", 30)), 5, 86400);
    const auto now = GetTickCount64();
    if (!lastRotate_) { lastRotate_ = now; return; }
    if (now - lastRotate_ >= (ULONGLONG)interval * 1000ULL) StepPlaylist(*active, 1);
}

// The worker produces files only. Merge the completed batch on the UI thread
// so an import/removal cannot invalidate a worker's library iterator.
void App::FlushReadyThumbs() {
    std::map<std::string, std::string> ready;
    {
        std::lock_guard<std::mutex> lk(thumbMu_);
        ready.swap(readyThumbs_);
    }
    if (ready.empty()) return;
    bool changed = false;
    for (auto& row : library_.a) {
        auto hit = ready.find(Lower(row.Str("localPath")));
        if (hit != ready.end() && hit->second != row.Str("thumbLocal")) {
            row.SetS("thumbLocal", hit->second);
            changed = true;
        }
    }
    if (!changed) return;
    SaveLibrary();
    Json ev = Json::Obj();
    ev.SetS("type", "library");
    ev.Set("library", library_);
    PostEvent(ev);
}

void App::OnTimer() {
    FlushReadyThumbs();
    eng_.Tick();
    EvaluatePause();
    OnPlaylistTick();
    const ULONGLONG nowTick = GetTickCount64();
    TickHardware(nowTick);
    TickAudio(nowTick);
    TickUsage(nowTick);
    const bool uiActive = hwnd_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_);

    // Item 03: silent autostart skips foreground-only library/thumb I/O until UI opens
    if (!deferredInitDone_ && uiShownOnce_ && startupTick_ && nowTick - startupTick_ >= 1500) {
        deferredInitDone_ = true;
        LoadLibraryData();
        if (CacheFolders().front() == DefaultCacheFolder()) EnsureDir(DefaultCacheFolder());
        const std::string dd = settings_.Str("downloadDir", "");
        if (!dd.empty()) EnsureDir(dd);
        if (!shuttingDown_.load() && webReady_) {
            Json ev = Json::Obj();
            ev.SetS("type", "library");
            ev.Set("library", library_);
            PostEvent(ev);
        }
        EnqueueMissingLibraryThumbs();
    }
    if (eng_.HasActiveScene() && (lastEnvBroadcast_ == 0 || nowTick - lastEnvBroadcast_ >= 15000ULL)) {
        BroadcastEnvToScenes(false);
    }
    // The message pump handles fast replies. The timer also covers missed wakeups.
    PumpUpdateCheck();
    if (nextUpdateAt_ && nowTick >= nextUpdateAt_ && !updateDialogOpen_ && !updateCheck_ && !updateDownloading_.load()
        && kReleaseChannel[0] && settings_.Bool("autoCheckUpdate", true)) {
        HandleCheckUpdate(false);
    }

    // Item 03 & 18: ONLY tray-hidden (!IsWindowVisible && !IsIconic) enters optional WebView2 deep sleep!
    // Normal minimize (IsIconic) keeps WebView2 alive in soft suspend for instant <100ms restore without reload.
    if (uiActive) {
        hiddenSince_ = 0;
        if (mainWinState_ != MainWinState::Restoring) mainWinState_ = MainWinState::Foreground;
        if (webReady_ && (lastPerfTick_ == 0 || nowTick - lastPerfTick_ >= 3000ULL)) {
            lastPerfTick_ = nowTick;
            EmitPerfTick();
        }
    } else if (mainWinState_ == MainWinState::TrayHidden && hwnd_ && !IsWindowVisible(hwnd_) && !IsIconic(hwnd_) &&
               settings_.Bool("webviewSleep", true) && sleepReady_ && !updateDownloading_.load() && controller_) {
        {
            std::lock_guard<std::mutex> lock(pendingImportMu_);
            if (!pendingSceneImports_.empty()) return;
        }
        if (!hiddenSince_) hiddenSince_ = nowTick;
        const ULONGLONG sleepMs = (ULONGLONG)std::clamp((int)settings_.Num("webviewSleepDelay", 10), 5, 600) * 1000ULL;
        if (nowTick - hiddenSince_ >= sleepMs) {
            LogNative("tray webview sleep triggered -> destroying WebView2");
            DestroyWebView();
            mainWinState_ = MainWinState::WebViewSleeping;
            lastSuspendStatus_ = "托盘深睡已释放";
            hiddenSince_ = 0;
        }
    } else if (hwnd_ && IsIconic(hwnd_)) {
        hiddenSince_ = 0;
    }
}

void App::EmitPerfTick() {
    if (!webReady_ || shuttingDown_.load()) return;
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    double privMb = 0.0, wsMb = 0.0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
        wsMb = (double)pmc.WorkingSetSize / 1048576.0;
        privMb = (double)pmc.PrivateUsage / 1048576.0;
    }
    std::string mode = "idle";
    Json st = eng_.State();
    if (eng_.HasActiveScene()) {
        mode = "scene";
    } else if (const Json* slots = st.Get("slots"); slots && slots->isArr()) {
        for (const auto& sl : slots->a) {
            std::string sm = sl.Str("mode", "");
            if ((sm == "media" && sl.Bool("isVideo", false)) || sm == "video") { mode = "video"; break; }
            if (sm == "static" || sm == "image" || sm == "media") mode = "static";
            if (sm == "scene") { mode = "scene"; break; }
        }
    }
    Json ev = Json::Obj();
    ev.SetS("type", "perf_tick");
    ev.SetN("privateMb", privMb);
    ev.SetN("workingSetMb", wsMb);
    ev.SetS("mode", mode);
    ev.SetB("paused", lastPaused_);
    ev.SetN("sceneFps", (int)settings_.Num("sceneFps", 30));
    PostEvent(ev);
}

void App::OnTaskbarCreated() {
    if (safeMode_) return;
    eng_.Reattach();
    RestoreCurrent();
    EmitEngine();
    const Json diag = eng_.Diagnostics();
    if (diag.Num("slotCount", 0) > 0) SendToast("桌面图层已重新挂载", "ok");
    else SendToast("桌面图层重新挂载失败：0 个表面（" +
                   std::to_string((int)diag.Num("monitorCount", 0)) + " 屏）", "error");
}

void App::OnHotkey(int id) {
    if (id == 1) {
        ShowMain(true);
    } else if (id == 2) {
        // Alt + P: toggle wallpaper pause/resume
        userPaused_ = !userPaused_;
        settings_.SetB("userPaused", userPaused_);
        SaveSettings();
        EvaluatePause();
        EmitEngine(); EmitSettings(); UpdateTrayTip();
        SendToast(userPaused_ ? "壁纸已暂停（Alt + P 恢复）" : "壁纸已继续播放", "info");
    } else if (id == 3) {
        // Alt + M: toggle wallpaper mute
        bool nm = !settings_.Bool("muted", true);
        settings_.SetB("muted", nm);
        UpdateMixer();
        SendToast(nm ? "壁纸已静音（Alt + M 恢复）" : "已恢复壁纸声音", "info");
    }
}

// ------------------------------------------------------------------ v12: dead-link cleanup, mascots, open themes & sources

void App::HandleLibraryCleanMissing(const Json& msg) {
    if (!libraryLoaded_) { SendToast("本地库暂时只读，请检查文件后重新打开软件", "error"); return; }
    const auto* selected = msg.Get("paths");
    if (!selected || !selected->isArr()) { SendToast("请先刷新失效列表", "info"); return; }
    std::set<std::string> paths;
    for (const auto& path : selected->a) if (path.isStr()) paths.insert(path.s);
    Json out = Json::Arr();
    int removed = 0;
    for (auto e : library_.a) {
        const auto p = e.Str("localPath");
        if (!p.empty()) {
            const bool missing = !FileExists(p);
            if (missing && paths.count(p)) { ++removed; continue; }
            e.SetB("missing", missing);
        }
        out.Push(e);
    }
    auto previous = std::move(library_);
    library_ = std::move(out);
    if (!SaveLibrary()) {
        library_ = std::move(previous);
        SendToast("本地库写入失败，未移除失效记录", "error");
        return;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "library");
    ev.Set("library", library_);
    PostEvent(ev);
    SendToast(removed ? ("已清理 " + std::to_string(removed) + " 条失效壁纸记录") : "没有失效记录", "ok");
}

void App::HandleDownloadUrl(const Json& msg) {
    std::string url = Trim(msg.Str("url", ""));
    if (!IsSafeHttpUrl(url)) {
        SendToast("请输入有效的 http:// 或 https:// 直链地址", "error");
        return;
    }
    const auto pathOnly = url.substr(0, url.find_first_of("?#"));
    std::string title = Trim(msg.Str("title", ""));
    if (title.empty()) title = BaseNameNoExt(pathOnly);
    if (title.empty()) title = "直链壁纸";
    const bool isVid = IsVideoFile(pathOnly);
    Json item = Json::Obj();
    item.SetS("id", "url_" + RandomHex(6));
    item.SetS("provider", "url");
    item.SetS("title", title);
    item.SetS("typeName", isVid ? "直链视频" : "直链图片");
    item.SetB("isVideo", isVid);
    item.SetS("thumb", isVid ? "" : url);
    item.SetS("preview", isVid ? "" : url);
    item.SetS("video", isVid ? url : "");
    DownloadItemAsync(item, false, -1, false, false);
}

static int MascotExtPriority(const std::string& name) {
    std::string ln = Lower(name);
    if (EndsWith(ln, ".png")) return 5;
    if (EndsWith(ln, ".webp")) return 4;
    if (EndsWith(ln, ".gif")) return 3;
    if (EndsWith(ln, ".jpg")) return 2;
    if (EndsWith(ln, ".jpeg")) return 1;
    return 0;
}

Json App::LoadCustomMascotsJson() const {
    Json out = Json::Obj();
    std::map<std::string, int> bestPrio;
    std::string dir = JoinPath(AppDataDir(), "mascots");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(dir, "*")).c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string name = U(fd.cFileName);
            int prio = MascotExtPriority(name);
            if (prio == 0) continue;
            std::string stem = BaseNameNoExt(name);
            auto it = bestPrio.find(stem);
            if (it != bestPrio.end() && it->second >= prio) continue;
            bestPrio[stem] = prio;
            unsigned long long stamp = ((unsigned long long)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
            out.SetS(stem, "https://mascots.ccwall.local/" + UrlEncode(name) + "?v=" + std::to_string(stamp));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return out;
}

static std::string MascotKey(const Json& msg) {
    const auto key = msg.Str("skin");
    if (StartsWith(key, "custom_")) {
        const auto id = SafeSlug(key.substr(7), "");
        return id.empty() ? "" : "custom_" + id;
    }
    return SafeSlug(key, "");
}

static bool RemoveOldMascotFiles(const std::string& dir, const std::string& skinSlug, const std::string& keep = {}) {
    bool ok = true;
    for (const auto* suffix : {".png", ".gif", ".webp", ".jpg", ".jpeg"}) {
        if (keep == suffix) continue;
        const auto path = JoinPath(dir, skinSlug + suffix);
        if (!DeleteFileW(W(path).c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) ok = false;
    }
    return ok;
}

static bool StoreMascot(const std::string& dir, const std::string& skin, const std::string& ext,
                        const std::string& src, const std::string& bytes = {}) {
    EnsureDir(dir);
    const auto tmp = ReserveTempFile(dir, ".tmp");
    if (tmp.empty()) return false;
    const auto expected = src.empty() ? bytes.size() : FileBytesOnDisk(src);
    const bool copied = src.empty() ? WriteFile(tmp, bytes) :
        CopyFileW(W(src).c_str(), W(tmp).c_str(), FALSE) != FALSE;
    int width = 0, height = 0;
    const auto dst = JoinPath(dir, skin + ext);
    if (!copied || !expected || FileBytesOnDisk(tmp) != expected || !ProbeImageDimensions(tmp, width, height) ||
        !MoveFileExW(W(tmp).c_str(), W(dst).c_str(), MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING)) {
        SetFileAttributesW(W(tmp).c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(W(tmp).c_str());
        return false;
    }
    SetFileAttributesW(W(dst).c_str(), FILE_ATTRIBUTE_NORMAL);
    return RemoveOldMascotFiles(dir, skin, ext);
}

void App::HandleMascotPick(const Json& msg) {
    const auto skin = MascotKey(msg);
    if (skin.empty()) { SendToast("主题编号无效", "error"); return; }
    wchar_t buf[MAX_PATH * 2] = {0};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"角色图片/动图\0*.png;*.gif;*.webp;*.jpg;*.jpeg\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"选择左下角自定义动漫角色图（支持透明 PNG / GIF / WebP）";
    if (!GetOpenFileNameW(&ofn)) return;
    std::string src = U(buf);
    std::string ext = ".png";
    size_t dot = src.find_last_of('.');
    if (dot != std::string::npos) ext = Lower(src.substr(dot));
    if (ext != ".png" && ext != ".gif" && ext != ".webp" && ext != ".jpg" && ext != ".jpeg") ext = ".png";
    std::string dir = JoinPath(AppDataDir(), "mascots");
    if (!StoreMascot(dir, skin, ext, src)) {
        SendToast("更换角色图失败，请检查图片格式、文件占用和目录权限", "error");
        return;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "mascots");
    ev.Set("customMascots", LoadCustomMascotsJson());
    PostEvent(ev);
    SendToast("已更换左下角自定义角色图", "ok");
}

void App::HandleMascotDrop(const Json& msg, const std::vector<std::string>& droppedPaths) {
    if (droppedPaths.empty()) { SendToast("未读取到拖入的图片路径", "info"); return; }
    std::string src = droppedPaths[0];
    if (!FileExists(src) || !HasExt(src, {".png", ".gif", ".webp", ".jpg", ".jpeg"})) {
        SendToast("角色图仅支持 PNG / GIF / WebP / JPG 格式", "info");
        return;
    }
    const auto skin = MascotKey(msg);
    if (skin.empty()) { SendToast("主题编号无效", "error"); return; }
    std::string ext = ".png";
    size_t dot = src.find_last_of('.');
    if (dot != std::string::npos) ext = Lower(src.substr(dot));
    std::string dir = JoinPath(AppDataDir(), "mascots");
    if (!StoreMascot(dir, skin, ext, src)) {
        SendToast("更换角色图失败，请检查图片格式、文件占用和目录权限", "error");
        return;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "mascots");
    ev.Set("customMascots", LoadCustomMascotsJson());
    PostEvent(ev);
    SendToast("已通过拖放更换角色图", "ok");
}

void App::HandleThemePickMascot(const Json& msg) {
    std::string themeId = SafeSlug(msg.Str("themeId", "custom"), "custom");
    std::string key = "custom_" + themeId;
    wchar_t buf[MAX_PATH * 2] = {0};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"角色图片/动图\0*.png;*.gif;*.webp;*.jpg;*.jpeg\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"为自定义主题选择角色立绘（PNG / GIF / WebP）";
    if (!GetOpenFileNameW(&ofn)) return;
    std::string src = U(buf);
    std::string ext = ".png";
    size_t dot = src.find_last_of('.');
    if (dot != std::string::npos) ext = Lower(src.substr(dot));
    if (ext != ".png" && ext != ".gif" && ext != ".webp" && ext != ".jpg" && ext != ".jpeg") ext = ".png";
    std::string dir = JoinPath(AppDataDir(), "mascots");
    if (!StoreMascot(dir, key, ext, src)) {
        SendToast("更换角色图失败，请检查图片格式、文件占用和目录权限", "error");
        return;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "theme_mascot_picked");
    ev.SetS("image", "https://mascots.ccwall.local/" + UrlEncode(key + ext) + "?v=" + std::to_string(GetTickCount64()));
    PostEvent(ev);
    Json mev = Json::Obj();
    mev.SetS("type", "mascots");
    mev.Set("customMascots", LoadCustomMascotsJson());
    PostEvent(mev);
    SendToast("已选择主题角色立绘", "ok");
}

void App::HandleMascotSetData(const Json& msg) {
    const auto skin = MascotKey(msg);
    if (skin.empty()) { SendToast("主题编号无效", "error"); return; }
    std::string ext = Lower(msg.Str("ext", ".png"));
    if (ext != ".png" && ext != ".gif" && ext != ".webp" && ext != ".jpg" && ext != ".jpeg") ext = ".png";
    std::string b64 = msg.Str("base64", "");
    if (b64.empty() || b64.size() > 16 * 1024 * 1024) {
        SendToast("角色图数据无效或过大（最大 12MB）", "error");
        return;
    }
    std::string raw = Base64Decode(b64);
    if (raw.empty()) { SendToast("角色图解码失败", "error"); return; }
    std::string dir = JoinPath(AppDataDir(), "mascots");
    if (!StoreMascot(dir, skin, ext, {}, raw)) {
        SendToast("更换角色图失败，请检查图片格式、文件占用和目录权限", "error");
        return;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "mascots");
    ev.Set("customMascots", LoadCustomMascotsJson());
    PostEvent(ev);
    SendToast("已通过拖放更换角色图", "ok");
}

void App::HandleMascotClear(const Json& msg) {
    const auto skin = MascotKey(msg);
    if (skin.empty()) { SendToast("主题编号无效", "error"); return; }
    std::string dir = JoinPath(AppDataDir(), "mascots");
    if (!RemoveOldMascotFiles(dir, skin)) { SendToast("角色图被占用，未能重置", "error"); return; }
    Json ev = Json::Obj();
    ev.SetS("type", "mascots");
    ev.Set("customMascots", LoadCustomMascotsJson());
    PostEvent(ev);
    SendToast("已恢复内置矢量小角色", "ok");
}

Json App::LoadCustomThemesJson() const {
    Json arr = Json::Arr();
    std::string dir = JoinPath(AppDataDir(), "themes");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(dir, "*.json")).c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string raw;
            if (!ReadFile(JoinPath(dir, U(fd.cFileName)), raw)) continue;
            bool ok = false;
            Json j = Json::Parse(raw, &ok);
            if (!ok || !j.isObj()) continue;
            if (j.Str("schema", "") != "ccwall-theme/v1") continue;
            std::string id = SafeSlug(j.Str("id", BaseNameNoExt(U(fd.cFileName))), "custom");
            j.SetS("id", id);
            if (j.Str("name", "").empty()) j.SetS("name", id);
            arr.Push(std::move(j));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return arr;
}

void App::HandleThemeList() {
    Json ev = Json::Obj();
    ev.SetS("type", "themes");
    ev.Set("customThemes", LoadCustomThemesJson());
    PostEvent(ev);
}

bool App::ValidateCustomTheme(const Json& j, std::string& errOut) {
    if (!j.isObj()) { errOut = "主题文件必须为 JSON 对象"; return false; }
    if (j.Str("schema", "") != "ccwall-theme/v1") {
        errOut = "缺少合法的 schema（需要 ccwall-theme/v1）";
        return false;
    }
    if (j.Str("name", "").size() > 80) {
        errOut = "主题名称过长（最多 80 字符）";
        return false;
    }
    if (const Json* vars = j.Get("vars"); vars && !vars->isObj()) {
        errOut = "vars 必须为键值对对象";
        return false;
    }
    if (const Json* colors = j.Get("colors"); colors && !colors->isObj()) {
        errOut = "colors 必须为键值对对象";
        return false;
    }
    if (const Json* bg = j.Get("bg"); bg && bg->isObj()) {
        std::string img = Trim(bg->Str("image", ""));
        if (!img.empty() && !IsHttpsUrl(img) && !StartsWith(Lower(img), "data:image/")) {
            errOut = "主题背景图片仅支持 HTTPS 链接或 data:image/ 数据";
            return false;
        }
        if (img.size() > 2 * 1024 * 1024) {
            errOut = "主题背景图片数据过大（上限 2 MB）";
            return false;
        }
    }
    if (j.Str("customCss", "").size() > 32768) {
        errOut = "自定义 CSS 体积过大（上限 32 KB）";
        return false;
    }
    return true;
}

// Only the editor opened on this exact ID can replace an existing file.
// Imports and new works are published without replacement, even across threads.
static bool StoreDefinition(const std::string& dir, std::string& id, Json& obj, bool editing = false) {
    const auto base = id;
    const auto name = obj.Str("name", base);
    for (int i = 1; i <= 10000; ++i) {
        const auto suffix = i == 1 ? std::string() : "-" + std::to_string(i);
        const auto candidate = SafeSlug(base.substr(0, 48 - suffix.size())) + suffix;
        const auto path = JoinPath(dir, candidate + ".json");
        if (!editing && FileExists(path)) continue;
        obj.SetS("id", candidate);
        if (i > 1) obj.SetS("name", name + " (" + std::to_string(i) + ")");
        if (AtomicWriteFile(path, obj.Dump(), editing)) {
            id = candidate;
            return true;
        }
        if (editing || !FileExists(path)) return false;
    }
    return false;
}

void App::HandleThemeSave(const Json& msg) {
    const Json* t = msg.Get("theme");
    if (!t || !t->isObj()) { SendToast("主题配置无效", "error"); return; }
    Json obj = *t;
    std::string id = SafeSlug(obj.Str("id", obj.Str("name", "custom-theme")), "custom-theme");
    obj.SetS("schema", "ccwall-theme/v1");
    obj.SetS("id", id);
    if (obj.Str("name", "").empty()) obj.SetS("name", id);
    std::string valErr;
    if (!ValidateCustomTheme(obj, valErr)) {
        SendToast("主题校验失败：" + valErr, "error");
        return;
    }
    std::string dir = JoinPath(AppDataDir(), "themes");
    EnsureDir(dir);
    const bool editing = msg.Str("editingId") == id && t->Str("id") == id;
    if (!StoreDefinition(dir, id, obj, editing)) { SendToast("保存主题文件失败", "error"); return; }
    HandleThemeList();
    Json ev = Json::Obj();
    ev.SetS("type", "theme_saved");
    ev.SetS("id", id);
    PostEvent(ev);
    SendToast("自定义主题「" + obj.Str("name", id) + "」已保存", "ok");
}

void App::HandleThemeImport() {
    wchar_t buf[MAX_PATH * 2] = {0};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"爬爬壁纸主题文件\0*.ccwall-theme.json;*.json\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"导入自定义主题文件（.ccwall-theme.json）";
    if (!GetOpenFileNameW(&ofn)) return;
    std::string raw;
    if (!ReadFile(U(buf), raw)) { SendToast("无法读取主题文件", "error"); return; }
    bool ok = false;
    Json j = Json::Parse(raw, &ok);
    std::string valErr;
    if (!ok || !ValidateCustomTheme(j, valErr)) {
        SendToast("主题文件格式无效：" + (valErr.empty() ? "JSON 语法错误" : valErr), "error");
        return;
    }
    std::string id = SafeSlug(j.Str("id", BaseNameNoExt(U(buf))), "imported-theme");
    j.SetS("id", id);
    if (j.Str("name", "").empty()) j.SetS("name", id);
    std::string dir = JoinPath(AppDataDir(), "themes");
    EnsureDir(dir);
    if (!StoreDefinition(dir, id, j)) { SendToast("写入主题目录失败", "error"); return; }
    HandleThemeList();
    Json ev = Json::Obj();
    ev.SetS("type", "theme_saved");
    ev.SetS("id", id);
    PostEvent(ev);
    SendToast("已导入自定义主题「" + j.Str("name", id) + "」", "ok");
}

void App::HandleThemeImportUrl(const Json& msg) {
    std::string url = Trim(msg.Str("url", ""));
    if (!IsHttpsUrl(url)) {
        SendToast("链接导入仅支持 HTTPS 地址", "error");
        return;
    }
    SendToast("正在从链接获取主题配置…", "info");
    activeBgTasks_.fetch_add(1);
    std::thread([this, url]() {
        struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
        if (shuttingDown_.load()) return;
        HttpResult r = HttpGet(url, {{"User-Agent", kSourceUA}, {"Accept", "application/json,text/plain,*/*"}}, 15000, "", 512 * 1024);
        if (shuttingDown_.load()) return;
        if (!r.ok || r.status < 200 || r.status >= 300 || r.body.empty()) {
            SendToast("链接读取失败：" + (r.err.empty() ? ("HTTP " + std::to_string(r.status)) : r.err), "error");
            return;
        }
        bool ok = false;
        Json j = Json::Parse(r.body, &ok);
        std::string valErr;
        if (!ok || !ValidateCustomTheme(j, valErr)) {
            SendToast("远程主题校验失败：" + (valErr.empty() ? "JSON 语法无效" : valErr), "error");
            return;
        }
        std::string id = SafeSlug(j.Str("id", BaseNameNoExt(url)), "imported-theme");
        j.SetS("id", id);
        if (j.Str("name", "").empty()) j.SetS("name", id);
        std::string dir = JoinPath(AppDataDir(), "themes");
        EnsureDir(dir);
        if (!StoreDefinition(dir, id, j)) {
            SendToast("写入主题目录失败", "error");
            return;
        }
        HandleThemeList();
        Json ev = Json::Obj();
        ev.SetS("type", "theme_saved");
        ev.SetS("id", id);
        PostEvent(ev);
        SendToast("已从链接导入自定义主题「" + j.Str("name", id) + "」", "ok");
    }).detach();
}

void App::HandleThemeExport(const Json& msg) {
    std::string content = msg.Str("content", "");
    std::string suggested = SafeSlug(msg.Str("filename", "my-custom-theme"), "my-custom-theme") + ".ccwall-theme.json";
    if (content.empty()) {
        if (const Json* t = msg.Get("theme"); t && t->isObj()) content = t->Dump();
    }
    if (content.empty()) { SendToast("没有可导出的主题内容", "error"); return; }
    wchar_t buf[MAX_PATH * 2] = {0};
    wcsncpy_s(buf, W(suggested).c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"爬爬壁纸主题文件\0*.ccwall-theme.json;*.json\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"导出主题文件（.ccwall-theme.json）";
    if (!GetSaveFileNameW(&ofn)) return;
    if (!AtomicWriteFile(U(buf), content)) { SendToast("导出主题文件失败", "error"); return; }
    SendToast("主题文件已导出", "ok");
}

static bool CollectSceneFiles(const std::string& dir, std::vector<std::string>& files,
                              std::vector<std::string>& dirs, int depth = 0) {
    if (depth > 10 || (GetFileAttributesW(W(dir).c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(dir,"*")).c_str(),&fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    struct Guard { HANDLE h; ~Guard(){ FindClose(h); } } guard{h};
    do {
        const auto name = U(fd.cFileName);
        if (name=="." || name=="..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return false;
        const auto path = JoinPath(dir,name);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!CollectSceneFiles(path,files,dirs,depth+1)) return false;
        } else files.push_back(path);
    } while (FindNextFileW(h,&fd));
    if (GetLastError()!=ERROR_NO_MORE_FILES) return false;
    dirs.push_back(dir);
    return true;
}

static bool RemoveUserFiles(const std::vector<std::string>& files) {
    std::vector<HANDLE> handles;
    struct Guard { std::vector<HANDLE>& handles; ~Guard(){ for (auto h : handles) CloseHandle(h); } } guard{handles};
    for (const auto& file : files) {
        const auto name=W(file);
        auto attr=GetFileAttributesW(name.c_str());
        if (attr==INVALID_FILE_ATTRIBUTES) {
            const auto why=GetLastError();
            if (why==ERROR_FILE_NOT_FOUND || why==ERROR_PATH_NOT_FOUND) continue;
            return false;
        }
        if (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY)) return false;
        HANDLE h=CreateFileW(name.c_str(),DELETE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (h==INVALID_HANDLE_VALUE) return false;
        handles.push_back(h);
    }
    FILE_DISPOSITION_INFO flag{TRUE};
    for (size_t i=0;i<handles.size();++i) {
        if (SetFileInformationByHandle(handles[i],FileDispositionInfo,&flag,sizeof(flag))) continue;
        flag.DeleteFile=FALSE;
        for (size_t j=0;j<i;++j) SetFileInformationByHandle(handles[j],FileDispositionInfo,&flag,sizeof(flag));
        return false;
    }
    return true;
}

void App::HandleThemeDelete(const Json& msg) {
    std::string id = SafeSlug(msg.Str("id", ""), "");
    if (id.empty()) return;
    std::string path = JoinPath(JoinPath(AppDataDir(), "themes"), id + ".json");
    std::vector<std::string> files{path};
    for (auto ext : {".png",".gif",".webp",".jpg",".jpeg"})
        files.push_back(JoinPath(JoinPath(AppDataDir(),"mascots"),"custom_"+id+ext));
    if (!RemoveUserFiles(files)) {
        SendToast("主题或角色图被占用，删除未完成，请稍后重试","error"); return;
    }
    std::string curSkin = settings_.Str("skin", "obsidian");
    if (curSkin == "custom:" + id || curSkin == id) {
        settings_.SetS("skin", "obsidian");
        SaveSettings();
        EmitSettings();
    }
    Json mev = Json::Obj();
    mev.SetS("type", "mascots");
    mev.Set("customMascots", LoadCustomMascotsJson());
    PostEvent(mev);
    HandleThemeList();
    SendToast("已删除自定义主题", "ok");
}

void App::HandleThemeOpenDir() {
    std::string dir = JoinPath(AppDataDir(), "themes");
    EnsureDir(dir);
    ShellExecuteW(nullptr, L"open", W(dir).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

Json App::LoadCustomSourcesJson() const {
    Json arr = Json::Arr();
    std::string dir = JoinPath(AppDataDir(), "sources");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(dir, "*.json")).c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string raw;
            if (!ReadFile(JoinPath(dir, U(fd.cFileName)), raw)) continue;
            bool ok = false;
            Json j = Json::Parse(raw, &ok);
            if (!ok || !j.isObj()) continue;
            if (j.Str("schema", "") != "ccwall-source/v1") continue;
            std::string id = SafeSlug(j.Str("id", BaseNameNoExt(U(fd.cFileName))), "custom-src");
            std::string type = Lower(j.Str("type", "json_api"));
            if (type != "local_folder" && type != "json_api" && type != "json_feed" &&
                type != "feed" && type != "html_site" && type != "html") continue;
            if (id == "hao" || id == "wallhaven" || id == "bing" || id == "local") id = "custom-" + id;
            j.SetS("id", id);
            if (j.Str("name", "").empty()) j.SetS("name", id);
            if (!j.Get("enabled")) j.SetB("enabled", true);
            j.SetB("hasAuthSaved", HasDeviceLogin(j) ?
                !DeviceAccessFor(j,j.Str("endpoint")).empty() : HasSourceCreds(id));
            arr.Push(std::move(j));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return arr;
}

bool App::FindCustomSourceById(const std::string& id, Json& out) const {
    Json all = LoadCustomSourcesJson();
    for (const auto& s : all.a) {
        if (s.Str("id", "") == id) { out = s; return true; }
    }
    return false;
}

void App::HandleSourceList() {
    Json ev = Json::Obj();
    ev.SetS("type", "sources");
    ev.Set("customSources", LoadCustomSourcesJson());
    PostEvent(ev);
}

void App::HandleSourceSave(const Json& msg) {
    const Json* s = msg.Get("source");
    if (!s || !s->isObj()) { SendToast("壁纸源配置无效", "error"); return; }
    Json obj = *s;
    obj.Erase("hasAuthSaved");
    std::string id = SafeSlug(obj.Str("id", obj.Str("name", "custom-source")), "custom-source");
    std::string type = Lower(obj.Str("type", "json_api"));
    if (id == "hao" || id == "wallhaven" || id == "bing" || id == "local") id = "custom-" + id;
    obj.SetS("schema", "ccwall-source/v1");
    obj.SetS("id", id);
    obj.SetS("type", type);
    if (obj.Str("name", "").empty()) obj.SetS("name", id);
    if (!obj.Get("enabled")) obj.SetB("enabled", true);

    std::string valErr;
    if (!ValidateCustomSource(obj, valErr)) {
        SendToast("壁纸源校验失败：" + valErr, "error");
        Json ev = Json::Obj();
        ev.SetS("type", "source_error");
        ev.SetS("error", valErr);
        PostEvent(ev);
        return;
    }
    std::string dir = JoinPath(AppDataDir(), "sources");
    EnsureDir(dir);
    const bool editing = msg.Str("editingId") == id && s->Str("id") == id;
    if (!StoreDefinition(dir, id, obj, editing)) { SendToast("保存壁纸源失败", "error"); return; }
    HandleSourceList();
    Json savedEv = Json::Obj();
    savedEv.SetS("type", "source_saved");
    savedEv.SetS("id", id);
    bool needsAuth = obj.Get("auth") && obj.Get("auth")->isObj() && Lower(obj.Get("auth")->Str("type", "none")) != "none";
    savedEv.SetB("needsAuth", needsAuth && !HasSourceCreds(id));
    PostEvent(savedEv);
    SendToast("壁纸源「" + obj.Str("name", id) + "」已保存", "ok");
}

bool App::ImportSourcePayloadJson(const Json& j, bool fromUrl) {
    if (!j.isObj()) {
        SendToast("壁纸源 JSON 语法无效，请检查格式", "error");
        return false;
    }
    auto normalizeAndSaveOne = [&](const Json& entry, std::string& savedIdOut, bool& needsAuthOut, std::string& errOut) -> bool {
        if (!entry.isObj()) { errOut = "条目不是对象"; return false; }
        Json clean = entry;
        clean.Erase("hasAuthSaved");
        std::string type = Lower(clean.Str("type", "json_api"));
        std::string id = SafeSlug(clean.Str("id", clean.Str("name", "src_" + RandomHex(4))), "src_" + RandomHex(4));
        if (id == "hao" || id == "wallhaven" || id == "bing" || id == "local") {
            id = "custom-" + id;
        }
        clean.SetS("schema", "ccwall-source/v1");
        clean.SetS("id", id);
        clean.SetS("type", type);
        if (clean.Str("name", "").empty()) clean.SetS("name", id);
        if (!clean.Get("enabled")) clean.SetB("enabled", true);
        if (!ValidateCustomSource(clean, errOut)) return false;
        std::string dir = JoinPath(AppDataDir(), "sources");
        EnsureDir(dir);
        if (!StoreDefinition(dir, id, clean)) {
            errOut = "写入壁纸源文件失败";
            return false;
        }
        savedIdOut = id;
        needsAuthOut = clean.Get("auth") && clean.Get("auth")->isObj() &&
                       Lower(clean.Get("auth")->Str("type", "none")) != "none" && !HasSourceCreds(id);
        return true;
    };

    if (j.Str("schema", "") == "ccwall-source-bundle/v1" && j.Get("sources") && j.Get("sources")->isArr()) {
        int imported = 0, skipped = 0;
        std::string firstErr, lastId;
        bool anyNeedsAuth = false;
        for (const auto& entry : j.Get("sources")->a) {
            std::string sid, err;
            bool needAuth = false;
            if (normalizeAndSaveOne(entry, sid, needAuth, err)) {
                imported++;
                lastId = sid;
                if (needAuth) anyNeedsAuth = true;
            } else {
                skipped++;
                if (firstErr.empty()) firstErr = err;
            }
        }
        HandleSourceList();
        if (imported > 0) {
            Json savedEv = Json::Obj();
            savedEv.SetS("type", "source_saved");
            savedEv.SetS("id", lastId);
            savedEv.SetB("needsAuth", anyNeedsAuth);
            PostEvent(savedEv);
            std::string msg = "已导入 " + std::to_string(imported) + " 个壁纸源";
            if (skipped > 0) msg += "，跳过 " + std::to_string(skipped) + " 个（首个原因：" + firstErr + "）";
            SendToast(msg, "ok");
            return true;
        }
        SendToast("合集导入失败：0 个有效，跳过 " + std::to_string(skipped) + " 个（首个原因：" + (firstErr.empty() ? "格式不符" : firstErr) + "）", "error");
        return false;
    }

    std::string sid, valErr;
    bool needAuth = false;
    if (!normalizeAndSaveOne(j, sid, needAuth, valErr)) {
        SendToast("导入校验失败：" + valErr, "error");
        return false;
    }
    HandleSourceList();
    Json savedEv = Json::Obj();
    savedEv.SetS("type", "source_saved");
    savedEv.SetS("id", sid);
    savedEv.SetB("needsAuth", needAuth);
    PostEvent(savedEv);
    SendToast(std::string(fromUrl ? "已从链接导入壁纸源「" : "已导入壁纸源「") + j.Str("name", sid) + "」", "ok");
    return true;
}

void App::HandleSourceImport() {
    wchar_t buf[MAX_PATH * 2] = {0};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"爬爬壁纸源配置\0*.ccwall-source.json;*.json\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"导入自定义壁纸源（.ccwall-source.json）";
    if (!GetOpenFileNameW(&ofn)) return;
    std::string raw;
    if (!ReadFile(U(buf), raw)) { SendToast("无法读取壁纸源文件", "error"); return; }
    bool ok = false;
    Json j = Json::Parse(raw, &ok);
    if (!ok || !j.isObj()) {
        SendToast("壁纸源 JSON 语法无效，请检查文件格式", "error");
        return;
    }
    if (j.Get("wallpapers") && !j.Get("endpoint") && !j.Get("sources")) {
        SendToast("这是壁纸清单，请在「链接导入」粘贴原始 manifest.json 地址", "info");
        return;
    }
    ImportSourcePayloadJson(j, false);
}

void App::HandleSourceImportUrl(const Json& msg) {
    std::string url = Trim(msg.Str("url", ""));
    if (!IsHttpsUrl(url)) {
        SendToast("链接导入仅支持 HTTPS 地址", "error");
        return;
    }
    const bool preview = msg.Bool("previewOnly");
    const auto epoch = ++catalogEpoch_;
    if (preview && manifest::Origin(url).empty()) {
        SendToast("请粘贴有效的 HTTPS 壁纸清单地址", "error"); return;
    }
    SendToast(preview ? "正在打开列表，不添加到壁纸源…" : "正在读取壁纸源或图片列表…", "info");
    activeBgTasks_.fetch_add(1);
    std::thread([this, url, preview, epoch]() {
        struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
        if (shuttingDown_.load()) return;
        Json api;
        std::string reason;
        if (public_api::Resolve(url, api, reason)) {
            if (!reason.empty() || !ValidateCustomSource(api, reason)) {
                SendToast(reason,"error"); return;
            }
            if (preview) api.SetS("id","preview-"+RandomHex(10));
            const auto id = api.Str("id");
            const auto path = JoinPath(JoinPath(AppDataDir(),"sources"),id+".json");
            auto existing = [&]() {
                if (!FileExists(path)) return false;
                Json saved;
                std::string tip = "同编号壁纸源已存在，保留原有设置";
                if (FindCustomSourceById(id,saved))
                    tip = "「"+saved.Str("name",id)+"」已存在，保留原有设置"+
                          (saved.Bool("enabled",true) ? "" : "，可在列表中启用");
                SendToast(tip,"info");
                return true;
            };
            if (!preview && existing()) return;
            // Validate a real first page using the same GET + field mapping as later pages.
            // No config, request headers or credentials are accepted from the response.
            Json items;
            int pages=1, total=0;
            bool more=false;
            bool ok=FetchCustomSourcePage(api,1,"","all",items,pages,total,more,reason);
            if (shuttingDown_.load() || epoch != catalogEpoch_.load()) return;
            if (!ok || items.a.empty()) {
                SendToast(api.Str("name")+" · "+(ok ? "未找到符合条件的图片" : reason),"error");
                return;
            }
            if (!preview) {
                static std::mutex saveLock;
                std::lock_guard hold(saveLock);
                if (!existing()) ImportSourcePayloadJson(api,true);
                return;
            }
            Json ev=Json::Obj(), first=Json::Obj();
            ev.SetS("type","manifest_preview"); ev.SetS("id",id); ev.SetS("name",api.Str("name"));
            ev.SetN("count",static_cast<double>(items.a.size())); ev.Set("catalog",api);
            first.Set("items",std::move(items)); first.SetN("total",total);
            first.SetN("pages",pages); first.SetB("hasMore",more);
            std::lock_guard lock(catalogMutex_);
            if (epoch!=catalogEpoch_.load()) return;
            catalogPreview_=std::move(api);
            catalogFirstPage_=std::move(first);
            PostEvent(ev);
            return;
        }
        if (url.find("{page}")!=std::string::npos || Lower(url).find("%7bpage%7d")!=std::string::npos) {
            SendToast("尚未适配这个分页接口，请用源文件指定页码和图片字段","error");
            return;
        }
        HttpResult r = manifest::DownloadIndex(url);
        if (shuttingDown_.load() || (preview && epoch != catalogEpoch_.load())) return;
        if (!r.ok || r.status < 200 || r.status >= 300 || r.body.empty()) {
            SendToast("链接读取失败：" + (r.err.empty() ? ("HTTP " + std::to_string(r.status)) : r.err), "error");
            return;
        }
        bool ok = false;
        Json j = Json::Parse(r.body, &ok);
        if (ok && (j.isArr() || (j.isObj() && !j.Get("schema") && !j.Get("endpoint") &&
                                  !j.Get("wallpapers") && !j.Get("sources")))) {
            SendToast("尚未识别该列表，请用壁纸源文件指定图片字段或分页方式","error");
            return;
        }
        if (!ok || !j.isObj()) {
            SendToast("链接内容不是有效的 JSON 壁纸源配置", "error");
            return;
        }
        // A remote catalog supplies data only. Never take its ID, headers,
        // credentials or additional source definitions from a manifest.
        // Preview-only requests must never fall through to importing a configuration,
        // even when a server sends a valid single source or a bundle.
        if (preview || manifest::Known(url) || (j.Get("wallpapers") && !j.Get("endpoint") && !j.Get("sources"))) {
            if (!r.finalUrl.empty() && manifest::Origin(url) != manifest::Origin(r.finalUrl)) {
                SendToast("壁纸清单跳转到了其他站点，已取消导入", "error"); return;
            }
            std::string err;
            auto rows = manifest::Parse(j, url, err);
            if (!rows) { SendToast(err, "error"); return; }
            if (shuttingDown_.load()) return;
            auto source = manifest::Source(url);
            if (preview) {
                // Keep a separate identity so the temporary view cannot use stored
                // credentials, override a disabled source or replace a user's edits.
                source.SetS("id", "preview-" + RandomHex(10));
                Json ev = Json::Obj();
                ev.SetS("type", "manifest_preview");
                ev.SetS("id", source.Str("id"));
                ev.SetS("name", source.Str("name"));
                ev.SetN("count", (double)rows->size());
                std::lock_guard lock(catalogMutex_);
                if (epoch != catalogEpoch_.load()) return;
                manifest::Remember(url, rows);
                catalogFirstPage_ = Json();
                catalogPreview_ = std::move(source);
                PostEvent(ev);
                return;
            }
            const auto id = source.Str("id");
            // Reimport refreshes the catalog, preserving local names and edits.
            static std::mutex importLock;
            std::lock_guard lock(importLock);
            if (FileExists(JoinPath(JoinPath(AppDataDir(), "sources"), id + ".json"))) {
                Json saved;
                if (!FindCustomSourceById(id, saved) || saved.Str("endpoint") != url || !manifest::Matches(saved)) {
                    SendToast("已有同编号或自定义过的壁纸源，已保留原设置", "info"); return;
                }
                manifest::Remember(url, rows);
                HandleSourceList();
                SendToast("已刷新「" + saved.Str("name") + "」清单，保留原有设置", "ok");
                return;
            }
            manifest::Remember(url, rows);
            ImportSourcePayloadJson(source, true);
            return;
        }
        if (r.body.size() > manifest::configLimit) {
            SendToast("普通壁纸源配置不能超过 2 MB", "error"); return;
        }
        ImportSourcePayloadJson(j, true);
    }).detach();
}

void App::HandleSourceExport(const Json& msg) {
    std::string content = msg.Str("content", "");
    std::string suggested = SafeSlug(msg.Str("filename", "my-source"), "my-source") + ".ccwall-source.json";
    if (content.empty()) {
        if (const Json* s = msg.Get("source"); s && s->isObj()) {
            Json clean = *s;
            clean.Erase("hasAuthSaved");
            content = clean.Dump();
        }
    } else {
        bool ok = false;
        Json parsed = Json::Parse(content, &ok);
        if (ok && parsed.isObj()) {
            parsed.Erase("hasAuthSaved");
            content = parsed.Dump();
        }
    }
    if (content.empty()) { SendToast("没有可导出的壁纸源内容", "error"); return; }
    wchar_t buf[MAX_PATH * 2] = {0};
    wcsncpy_s(buf, W(suggested).c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"爬爬壁纸源配置\0*.ccwall-source.json;*.json\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"导出壁纸源配置（不含任何个人凭证）";
    if (!GetSaveFileNameW(&ofn)) return;
    if (!AtomicWriteFile(U(buf), content)) { SendToast("导出壁纸源失败", "error"); return; }
    SendToast("纯净壁纸源配置已导出（不含任何个人凭证）", "ok");
}

void App::HandleSourceTest(const Json& msg) {
    const Json* srcPtr = msg.Get("source");
    if (!srcPtr || !srcPtr->isObj()) return;
    Json src = *srcPtr;
    activeBgTasks_.fetch_add(1);
    std::thread([this, src]() {
        struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
        if (shuttingDown_.load()) return;
        const ULONGLONG t0 = GetTickCount64();
        Json items = Json::Arr();
        int pages = 1, total = 0;
        bool hasMore = false;
        bool authFailed = false;
        std::string err;
        std::string id = src.Str("id", "");
        bool ok = false;
        if (id == "wallhaven") ok = FetchWallhavenPage(1, "", "all", items, pages, total, hasMore, err);
        else {
            std::string valErr;
            if (!ValidateCustomSource(src, valErr)) {
                ok = false;
                err = valErr;
            } else {
                // A user-requested connection test must check the network, even on a warm catalog.
                if (manifest::Matches(src)) manifest::Forget(src.Str("endpoint"));
                ok = FetchCustomSourcePage(src, 1, "", "all", items, pages, total, hasMore, err, nullptr, nullptr, &authFailed);
            }
        }
        const ULONGLONG elapsedMs = GetTickCount64() - t0;
        Json samples = Json::Arr();
        for (size_t i = 0; i < items.a.size() && i < 3; ++i) {
            samples.Push(Json::S(items.a[i].Str("title", "壁纸")));
        }
        Json ev = Json::Obj();
        ev.SetS("type", "source_test");
        ev.SetS("id", id);
        ev.SetB("ok", ok);
        ev.SetB("authFailed", authFailed);
        ev.SetN("count", (double)items.a.size());
        ev.SetN("elapsedMs", (double)elapsedMs);
        ev.Set("samples", samples);
        ev.SetS("error", ok ? "" : (err.empty() ? "测试连接失败" : err));
        if (!shuttingDown_.load()) PostEvent(ev);
    }).detach();
}

void App::HandleSourceDelete(const Json& msg) {
    // Only delete the exact, currently registered custom-source files. A client
    // cannot use a path, a reserved ID or a stale selection to erase credentials.
    std::set<std::string> wanted, removed;
    if (const auto* ids = msg.Get("ids"); ids && ids->isArr()) {
        for (const auto& v : ids->a) if (v.isStr()) wanted.insert(v.s);
    } else if (!msg.Str("id").empty()) wanted.insert(msg.Str("id"));
    if (wanted.empty()) return;
    const std::string dir = JoinPath(AppDataDir(), "sources");
    for (const auto& id : wanted) {
        if (id.empty() || id!=SafeSlug(id,"") || id=="wallhaven" || id=="bing" || id=="local" || id=="hao") continue;
        auto path = JoinPath(dir,id+".json");
        auto attr = GetFileAttributesW(W(path).c_str());
        if (attr==INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) continue;
        std::string raw;
        if (!ReadFile(path,raw)) continue;
        bool ok=false;
        Json j=Json::Parse(raw,&ok);
        if (!ok || j.Str("schema")!="ccwall-source/v1" || SafeSlug(j.Str("id",id),"")!=id) continue;
        if (DeleteFileW(W(path).c_str())) removed.insert(id);
    }
    bool credsOk=true;
    if (!removed.empty()) {
        std::lock_guard<std::mutex> guard(deviceMutex_);
        if (removed.count(deviceId_)) { ++deviceEpoch_; deviceVerify_.clear(); deviceTicket_.clear(); }
        std::lock_guard<std::mutex> keyLock(SourceCredsMutex());
        Json store;
        credsOk = ReadSourceStore(store);
        auto before=store.o.size();
        for (const auto& id : removed) {
            store.Erase(DeviceKey(id)); store.Erase(id);
        }
        if (credsOk && store.o.size()!=before) credsOk=SaveSourceCredsStoreLocked(store);
    }
    Json ev=Json::Obj(),deleted=Json::Arr(),remaining=LoadCustomSourcesJson();
    const bool activeRemoved=removed.count(settings_.Str("activeSource",""))>0;
    if (activeRemoved) {
        std::set<std::string> disabled;
        if (const auto* ids=settings_.Get("disabledSources"); ids && ids->isArr())
            for (const auto& item:ids->a) disabled.insert(item.AsStr());
        std::string next;
        if (!disabled.count(kOriginalSource)) next=kOriginalSource;
        if (next.empty() && !disabled.count("wallhaven")) next="wallhaven";
        if (next.empty()) {
            for (const auto& s:remaining.a)
                if (s.Bool("enabled",true)) { next=s.Str("id"); break; }
        }
        if (next.empty()) next=kOriginalSource; // Same empty-list fallback as the picker.
        settings_.SetS("activeSource",next);
        ev.SetS("nextSource",next);
        SaveSettings();
    }
    ev.SetS("type","sources");
    ev.Set("customSources",std::move(remaining));
    for (const auto& id:removed) deleted.Push(Json::S(id));
    ev.Set("removedIds",std::move(deleted));
    PostEvent(ev);
    if (activeRemoved) EmitSettings();
    std::string result="已删除 "+std::to_string(removed.size())+" 个自定义壁纸源";
    if (removed.size()!=wanted.size()) result+="，"+std::to_string(wanted.size()-removed.size())+" 个未删除，请检查文件或刷新列表";
    if (!credsOk) result+="，部分本机凭证未能清除";
    SendToast(result,(credsOk && removed.size()==wanted.size())?"ok":"error");
}

// Requests carry only the source ID. Never use a URL or credentials supplied by the UI.
void App::HandleSourceStatus(const Json& msg) {
    const auto id=msg.Str("id"), ticket=msg.Str("reqId");
    if (id.empty() || SafeSlug(id,"")!=id || ticket.empty() || ticket.size()>80) return;
    const auto seq=++sourceStatusSeq_;
    const auto auth=deviceEpoch_.load();
    activeBgTasks_.fetch_add(1);
    std::thread([this,id,ticket,seq,auth]() {
        struct Guard { std::atomic<int>& c; ~Guard(){c.fetch_sub(1);} } guard{activeBgTasks_};
        const auto stopped=[&]{return shuttingDown_.load() || seq!=sourceStatusSeq_.load() || auth!=deviceEpoch_.load();};
        Json cfg,info,ev=Json::Obj();
        bool expired=false;
        std::string error;
        if (stopped()) return;
        bool ok=FindCustomSourceById(id,cfg) && cfg.Bool("enabled",true)
            && ValidateCustomSource(cfg,error) && FetchSourceStatus(cfg,stopped,info,expired);
        if (stopped()) return;
        // A field mapping or an account can change while a GET is in flight.
        if (ok || expired) {
            Json current;
            if (!FindCustomSourceById(id,current) || current.Dump()!=cfg.Dump()) { ok=false; expired=false; }
        }
        if (stopped()) return;
        ev.SetS("type","source_status"); ev.SetS("id",id); ev.SetS("reqId",ticket);
        ev.SetB("ok",ok); ev.SetB("authFailed",expired);
        if (ok) ev.Set("sourceAccount",info);
        PostEvent(ev);
    }).detach();
}

// Only a user gesture in the trusted main UI can start device authorization.
// Keep the public verification address in native memory for ShellExecute (never log it).
void App::HandleSourceDevice(const Json& msg) {
    const auto id = SafeSlug(msg.Str("id"),"");
    const auto op = msg.Str("op");
    const auto ticket=msg.Str("ticket");
    if (id.empty() || ticket.empty() || ticket.size()>80) return;
    if (op=="open" || op=="cancel") {
        std::string target;
        {
            std::lock_guard<std::mutex> guard(deviceMutex_);
            if (ticket!=deviceTicket_ || id!=deviceId_) return;
            if (op=="cancel") { ++deviceEpoch_; deviceTicket_.clear(); deviceVerify_.clear(); }
            else target=deviceVerify_;
        }
        if (!target.empty()) ShellExecuteW(nullptr,L"open",W(target).c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        return;
    }
    if (op!="start") return;
    Json cfg, ev=Json::Obj();
    ev.SetS("type","source_device"); ev.SetS("id",id); ev.SetS("ticket",ticket);
    std::string validation;
    if (!FindCustomSourceById(id,cfg) || !cfg.Bool("enabled",true) ||
        !ValidDeviceSource(cfg) || !ValidateCustomSource(cfg,validation)) {
        ev.SetS("status","error"); ev.SetS("error","此源没有有效的设备授权配置"); PostEvent(ev); return;
    }
    uint64_t epoch;
    {
        std::lock_guard<std::mutex> guard(deviceMutex_);
        epoch=++deviceEpoch_; deviceTicket_=ticket; deviceId_=id; deviceVerify_.clear();
    }
    activeBgTasks_.fetch_add(1);
    std::thread([this,id,epoch,cfg,ev]() mutable {
        struct Guard { std::atomic<int>& c; ~Guard(){c.fetch_sub(1);} } guard{activeBgTasks_};
        const auto cancelled=[&]{return shuttingDown_.load() || epoch!=deviceEpoch_.load();};
        auto show=[&](const std::string& link,const std::string& code,int expires){
            std::lock_guard<std::mutex> lock(deviceMutex_);
            if (cancelled()) return;
            deviceVerify_=link;
            auto challenge=ev;
            challenge.SetS("status","prompt"); challenge.SetS("url",link);
            challenge.SetS("code",code); challenge.SetN("expires",expires);
            PostEvent(challenge);
        };
        std::string token, error;
        bool ok=DeviceSignIn(cfg,cancelled,show,token,error);
        {
            std::lock_guard<std::mutex> lock(deviceMutex_);
            if (cancelled()) return;
            deviceTicket_.clear(); deviceVerify_.clear();
            if (ok) {
                Json current;
                ok=FindCustomSourceById(id,current) && current.Bool("enabled",true) &&
                   DeviceBinding(current)==DeviceBinding(cfg) &&
                   SaveSourceCredsMap(DeviceKey(id),{{"binding",DeviceBinding(cfg)},{"bearer",token}});
                if (!ok) error="源已更改或无法保存授权，请重新登录";
            }
        }
        if (cancelled()) return;
        if (ok) HandleSourceList();
        ev.SetS("status",ok?"ok":"error");
        if (!ok) ev.SetS("error",error);
        PostEvent(ev);
    }).detach();
}


void App::HandleSourceCredsSave(const Json& msg) {
    std::string id = SafeSlug(msg.Str("id", ""), "");
    const Json* flds = msg.Get("fields");
    if (id.empty() || !flds || !flds->isObj()) {
        SendToast("凭证参数无效", "error");
        return;
    }
    std::map<std::string, std::string> m;
    for (const auto& kv : flds->o) {
        std::string v = Trim(kv.second.AsStr());
        if (!v.empty()) m[kv.first] = v;
    }
    if (m.empty()) {
        SendToast("请先粘贴至少一项有效凭证", "info");
        return;
    }
    if (!SaveSourceCredsMap(id, m)) {
        SendToast("本机 DPAPI 加密保存凭证失败", "error");
        return;
    }
    HandleSourceList();
    Json sev = Json::Obj();
    sev.SetS("type", "source_creds_saved");
    sev.SetS("id", id);
    PostEvent(sev);
    SendToast("凭证已通过 Windows DPAPI 加密保存在本机", "ok");
}

void App::HandleSourceCredsClear(const Json& msg) {
    std::string id = SafeSlug(msg.Str("id", ""), "");
    if (id.empty()) return;
    {
        std::lock_guard<std::mutex> guard(deviceMutex_);
        if (id==deviceId_) { ++deviceEpoch_; deviceVerify_.clear(); deviceTicket_.clear(); }
        if (!ClearSourceCreds(id, DeviceKey(id))) {
            SendToast("未能清除本机凭证，请重试","error"); return;
        }
    }
    HandleSourceList();
    SendToast("已清除该壁纸源的本机加密凭证", "ok");
}

void App::HandleSourceOpenDir() {
    std::string dir = JoinPath(AppDataDir(), "sources");
    EnsureDir(dir);
    ShellExecuteW(nullptr, L"open", W(dir).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void App::HandleSourcePickFolder() {
    BROWSEINFOW bi{};
    bi.hwndOwner = hwnd_;
    bi.lpszTitle = L"选择本地壁纸源目录";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t path[MAX_PATH] = {0};
    if (SHGetPathFromIDListW(pidl, path)) {
        Json ev = Json::Obj();
        ev.SetS("type", "source_folder");
        ev.SetS("path", U(path));
        PostEvent(ev);
    }
    CoTaskMemFree(pidl);
}

// ------------------------------------------------------------------ v16: Native Thumbnail Generator (IShellItemImageFactory + WIC)

static bool SaveWicSourceAsJpeg(IWICImagingFactory* wic, IWICBitmapSource* src, const std::wstring& outPath, int maxSide = 480) {
    if (!wic || !src) return false;
    UINT w = 0, h = 0;
    if (FAILED(src->GetSize(&w, &h)) || w == 0 || h == 0) return false;

    IWICBitmapSource* encodedSrc = src;
    IWICBitmapScaler* scaler = nullptr;
    if ((int)w > maxSide || (int)h > maxSide) {
        double scale = std::min((double)maxSide / (double)w, (double)maxSide / (double)h);
        UINT nw = std::max<UINT>(1, (UINT)(w * scale + 0.5));
        UINT nh = std::max<UINT>(1, (UINT)(h * scale + 0.5));
        if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && scaler) {
            if (SUCCEEDED(scaler->Initialize(src, nw, nh, WICBitmapInterpolationModeFant))) {
                encodedSrc = scaler;
            }
        }
    }

    IWICFormatConverter* conv = nullptr;
    if (SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv) {
        if (SUCCEEDED(conv->Initialize(encodedSrc, GUID_WICPixelFormat24bppBGR,
                                       WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
            encodedSrc = conv;
        }
    }

    bool ok = false;
    std::wstring tmpPath = outPath + L".tmp";
    IWICStream* stream = nullptr;
    if (SUCCEEDED(wic->CreateStream(&stream)) && stream) {
        if (SUCCEEDED(stream->InitializeFromFilename(tmpPath.c_str(), GENERIC_WRITE))) {
            IWICBitmapEncoder* enc = nullptr;
            if (SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &enc)) && enc) {
                if (SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache))) {
                    IWICBitmapFrameEncode* frame = nullptr;
                    IPropertyBag2* props = nullptr;
                    if (SUCCEEDED(enc->CreateNewFrame(&frame, &props)) && frame) {
                        if (props) {
                            PROPBAG2 opt{};
                            opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
                            VARIANT var{};
                            VariantInit(&var);
                            var.vt = VT_R4;
                            var.fltVal = 0.82f;
                            props->Write(1, &opt, &var);
                        }
                        if (SUCCEEDED(frame->Initialize(props)) &&
                            SUCCEEDED(frame->WriteSource(encodedSrc, nullptr)) &&
                            SUCCEEDED(frame->Commit()) &&
                            SUCCEEDED(enc->Commit())) {
                            ok = true;
                        }
                        if (props) props->Release();
                        frame->Release();
                    }
                }
                enc->Release();
            }
        }
        stream->Release();
    }
    if (conv) conv->Release();
    if (scaler) scaler->Release();
    if (ok) {
        ok = MoveFileExW(tmpPath.c_str(), outPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    }
    if (!ok) DeleteFileW(tmpPath.c_str());
    return ok;
}

static bool GenerateNativeThumb(const std::string& mediaPath, const std::string& thumbOut) {
    if (!FileExists(mediaPath)) return false;
    if (FileExists(thumbOut)) return true;

    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic))) || !wic) {
        return false;
    }
    bool ok = false;
    // 1. Primary path: Windows Shell IShellItemImageFactory (handles multi-GB MP4/MKV/WEBM/MOV/AVI + images in ms)
    IShellItemImageFactory* factory = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(W(mediaPath).c_str(), nullptr, IID_PPV_ARGS(&factory))) && factory) {
        HBITMAP hbmp = nullptr;
        SIZE sz{480, 270};
        HRESULT hr = factory->GetImage(sz, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &hbmp);
        if (FAILED(hr) && !IsVideoFile(mediaPath)) {
            hr = factory->GetImage(sz, SIIGBF_RESIZETOFIT | SIIGBF_BIGGERSIZEOK, &hbmp);
        }
        if (SUCCEEDED(hr) && hbmp) {
            IWICBitmap* wicBmp = nullptr;
            if (SUCCEEDED(wic->CreateBitmapFromHBITMAP(hbmp, nullptr, WICBitmapIgnoreAlpha, &wicBmp)) && wicBmp) {
                ok = SaveWicSourceAsJpeg(wic, wicBmp, W(thumbOut), 480);
                wicBmp->Release();
            }
            DeleteObject(hbmp);
        }
        factory->Release();
    }
    // 2. Fallback for images: direct WIC decode + Fant downscale
    if (!ok && !IsVideoFile(mediaPath)) {
        IWICBitmapDecoder* dec = nullptr;
        if (SUCCEEDED(wic->CreateDecoderFromFilename(W(mediaPath).c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnDemand, &dec)) && dec) {
            IWICBitmapFrameDecode* frame = nullptr;
            if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
                ok = SaveWicSourceAsJpeg(wic, frame, W(thumbOut), 480);
                frame->Release();
            }
            dec->Release();
        }
    }
    wic->Release();
    return ok;
}

void App::StartThumbWorker() {
    if (thumbThread_.joinable()) return;
    thumbStop_.store(false);
    thumbThread_ = std::thread([this]() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::string thumbDir = JoinPath(AppDataDir(), "thumbs");
        EnsureDir(thumbDir);
        while (!thumbStop_.load() && !shuttingDown_.load()) {
            std::string mediaPath;
            {
                std::unique_lock<std::mutex> lk(thumbMu_);
                thumbCv_.wait(lk, [&]() { return thumbStop_.load() || shuttingDown_.load() || !thumbQueue_.empty(); });
                if (thumbStop_.load() || shuttingDown_.load()) break;
                mediaPath = std::move(thumbQueue_.front());
                thumbQueue_.pop_front();
            }
            std::string thumbPath = JoinPath(thumbDir, Fnv1a64Hex(Lower(mediaPath)) + ".jpg");
            const bool ok = GenerateNativeThumb(mediaPath, thumbPath);
            std::lock_guard<std::mutex> lk(thumbMu_);
            const auto key = Lower(mediaPath);
            thumbPending_.erase(key);
            if (ok) readyThumbs_[key] = thumbPath;
        }
        CoUninitialize();
    });
}

void App::StopThumbWorker() {
    thumbStop_.store(true);
    thumbCv_.notify_all();
    if (thumbThread_.joinable()) thumbThread_.join();
}

void App::EnqueueThumb(const std::string& path) {
    if (path.empty() || shuttingDown_.load()) return;
    {
        std::lock_guard<std::mutex> lk(thumbMu_);
        if (!thumbPending_.insert(Lower(path)).second) return;
        thumbQueue_.push_back(path);
    }
    thumbCv_.notify_one();
}

void App::EnqueueMissingLibraryThumbs() {
    std::vector<std::string> missing;
    std::string thumbDir = JoinPath(AppDataDir(), "thumbs");
    bool patched = false;
    {
        std::lock_guard<std::mutex> g(mu_);
        for (auto& e : library_.a) {
            std::string lp = e.Str("localPath", "");
            if (lp.empty() || !FileExists(lp)) continue;
            if (!e.Get("fileBytes")) {
                unsigned long long bytes = FileSizeBytes(lp);
                if (bytes > 0) {
                    e.SetN("fileBytes", (double)bytes);
                    e.SetS("fileMb", FmtSize((double)bytes));
                    patched = true;
                }
            }
            std::string tl = e.Str("thumbLocal", "");
            if (!tl.empty() && FileExists(tl)) continue;
            std::string cand = JoinPath(thumbDir, Fnv1a64Hex(Lower(lp)) + ".jpg");
            if (FileExists(cand)) {
                e.SetS("thumbLocal", cand);
                patched = true;
            } else {
                missing.push_back(lp);
            }
        }
    }
    if (patched) {
        SaveLibrary();
        Json lev = Json::Obj();
        lev.SetS("type", "library");
        lev.Set("library", library_);
        PostEvent(lev);
    }
    for (const auto& p : missing) EnqueueThumb(p);
}

void App::HandleTrimMemory() {
    // 仅清理未被引用的孤立缩略图，绝不误删用户的壁纸缓存文件
    std::set<std::string> keepThumbs;
    {
        std::lock_guard<std::mutex> g(mu_);
        if (const Json* cur = settings_.Get("current"); cur && cur->isObj()) {
            for (const auto& kv : cur->o) {
                const std::string tp = Lower(kv.second.Str("thumbLocal", ""));
                if (!tp.empty()) keepThumbs.insert(tp);
                const std::string lp = Lower(kv.second.Str("localPath", ""));
                if (!lp.empty()) keepThumbs.insert(Lower(JoinPath(JoinPath(AppDataDir(), "thumbs"), Fnv1a64Hex(lp) + ".jpg")));
            }
        }
        for (const auto& e : library_.a) {
            const std::string tp = Lower(e.Str("thumbLocal", ""));
            if (!tp.empty()) keepThumbs.insert(tp);
            const std::string lp = Lower(e.Str("localPath", ""));
            if (!lp.empty()) keepThumbs.insert(Lower(JoinPath(JoinPath(AppDataDir(), "thumbs"), Fnv1a64Hex(lp) + ".jpg")));
        }
    }
    std::string thumbDir = JoinPath(AppDataDir(), "thumbs");
    WIN32_FIND_DATAW fd{};
    HANDLE th = FindFirstFileW(W(JoinPath(thumbDir, "*")).c_str(), &fd);
    if (th != INVALID_HANDLE_VALUE) {
        do {
            std::string name = U(fd.cFileName);
            if (name == "." || name == "..") continue;
            std::string full = JoinPath(thumbDir, name);
            if (keepThumbs.count(Lower(full))) continue;
            DeleteFileW(W(full).c_str());
        } while (FindNextFileW(th, &fd));
        FindClose(th);
    }
    {
        std::lock_guard<std::mutex> bg(browseMu_);
        browse_.clear();
        browseOrder_.clear();
    }
    TrimProcessMemory();
    EmitPerfTick();
    HandleDiagnostics();
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    int mb = 0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
        mb = (int)std::lround((double)pmc.WorkingSetSize / 1048576.0);
    }
    SendToast("已整理空闲内存，现在仅占 " + std::to_string(std::max(1, mb)) + " MB", "ok");
}

// ------------------------------------------------------------------ v16: Desktop Low-Level Mouse Hook

static HWND g_mouseHookHwnd = nullptr;
static ULONGLONG g_lastMouseMovePost = 0;
static desktop_hit::Mailbox g_desktopMouse;

static LRESULT CALLBACK LowLevelMouseProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_mouseHookHwnd && lp) {
        const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
        bool post = wp == WM_LBUTTONDOWN || wp == WM_LBUTTONUP;
        if (wp == WM_MOUSEMOVE) {
            g_desktopMouse.Move(ms->pt);
            ULONGLONG now = GetTickCount64();
            if (now - g_lastMouseMovePost >= 30) {
                g_lastMouseMovePost = now;
                post = true;
            }
        }
        if (post) {
            const auto ticket = g_desktopMouse.Record(wp, ms->pt, ms->time, WindowFromPoint(ms->pt));
            if (!PostMessageW(g_mouseHookHwnd, WM_APP_DESKTOP_MOUSE, ticket, 0))
                g_desktopMouse.Clear();
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

static bool DesktopTarget(const desktop_hit::Event& event, HWND worker) {
    using namespace desktop_hit;
    if (!event.hit || WindowFromPoint(event.pt) != event.hit) return false;
    const auto surface = Identify(event.hit, worker);
    if (surface == Surface::none) return false;
    if (event.type == WM_MOUSEMOVE) return true;
    GUITHREADINFO info{sizeof(info)};
    if (GetGUIThreadInfo(0, &info)) {
        if (info.flags & (GUI_INMENUMODE | GUI_SYSTEMMENUMODE | GUI_POPUPMENUMODE | GUI_INMOVESIZE)) return false;
        if (info.hwndCapture && Identify(info.hwndCapture, worker) == Surface::none) return false;
    }
    return surface != Surface::icons || (BlankAt(event.pt, event.hit) && WindowFromPoint(event.pt) == event.hit);
}

void App::UpdateMouseHook() {
    const bool want = eng_.HasActiveScene() && !lastPaused_ && settings_.Bool("sceneInteractive", true) && !shuttingDown_.load();
    if (want && !mouseHook_) {
        g_mouseHookHwnd = hwnd_;
        mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, hinst_, 0);
        if (!mouseHook_) g_mouseHookHwnd = nullptr;
        LogNative("desktop mouse hook installed=" + std::to_string(mouseHook_ != nullptr ? 1 : 0));
    } else if (!want && mouseHook_) {
        RemoveMouseHook();
    }
}

void App::CancelDesktopPress() {
    const auto down = desktopPress_;
    desktopPress_ = {};
    if (down.hit) eng_.DispatchDesktopMouse(down.pt, "cancel");
}

void App::RemoveMouseHook() {
    g_mouseHookHwnd = nullptr;
    g_lastMouseMovePost = 0;
    g_desktopMouse.Clear();
    CancelDesktopPress();
    if (mouseHook_) {
        UnhookWindowsHookEx(mouseHook_);
        mouseHook_ = nullptr;
        LogNative("desktop mouse hook removed");
    }
}

void App::OnDesktopMouse(WPARAM ticket, POINT) {
    const auto event = g_desktopMouse.Take(ticket);
    if (!mouseHook_ || !eng_.HasActiveScene() || lastPaused_ || shuttingDown_.load() ||
        !settings_.Bool("sceneInteractive", true) || !DesktopTarget(event, eng_.WorkerW()) ||
        desktop_hit::LeftMonitor(desktopPress_, event, [](POINT pt) { return MonitorFromPoint(pt, MONITOR_DEFAULTTONULL); })) {
        CancelDesktopPress();
        return;
    }
    if (event.type == WM_MOUSEMOVE) {
        if (desktopPress_.hit && desktopPress_.hit != event.hit) CancelDesktopPress();
        eng_.DispatchDesktopMouse(event.pt, "move");
    } else if (event.type == WM_LBUTTONDOWN) {
        CancelDesktopPress();
        if (eng_.DispatchDesktopMouse(event.pt, "down")) desktopPress_ = event;
    } else if (event.type == WM_LBUTTONUP) {
        const auto down = desktopPress_;
        if (!down.hit || down.hit != event.hit ||
            ((down.pt.x != event.pt.x || down.pt.y != event.pt.y) && !DesktopTarget(down, eng_.WorkerW()))) {
            CancelDesktopPress();
            return;
        }
        desktopPress_ = {};
        eng_.DispatchDesktopMouse(event.pt, "up");
        if (desktop_hit::Click(down, event)) eng_.DispatchDesktopMouse(event.pt, "click");
    }
}

Json App::BuildTimeJson() const {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    Json t = Json::Obj();
    t.SetN("year", st.wYear);
    t.SetN("month", st.wMonth);
    t.SetN("day", st.wDay);
    t.SetN("hour", st.wHour);
    t.SetN("minute", st.wMinute);
    t.SetN("second", st.wSecond);
    t.SetN("hourFloat", (double)st.wHour + (double)st.wMinute / 60.0 + (double)st.wSecond / 3600.0);
    char tb[16], db[32];
    snprintf(tb, sizeof(tb), "%02d:%02d", st.wHour, st.wMinute);
    snprintf(db, sizeof(db), "%02d月%02d日", st.wMonth, st.wDay);
    t.SetS("timeText", tb);
    t.SetS("dateText", db);
    t.SetB("simulated", false);
    return t;
}

Json App::BuildEnvEvent() const {
    std::lock_guard<std::mutex> g(const_cast<std::mutex&>(envMu_));
    if (envSimActive_ && envSimData_.isObj()) {
        Json ev = envSimData_;
        ev.SetS("type", "env");
        if (!ev.Get("weather")) ev.Set("weather", Json());
        return ev;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "env");
    ev.Set("time", BuildTimeJson());
    // No real weather provider: clear stale simulated weather instead of inventing temperature.
    ev.Set("weather", Json());
    return ev;
}

void App::BroadcastEnvToScenes(bool force) {
    if (!force && !eng_.HasActiveScene()) return;
    lastEnvBroadcast_ = GetTickCount64();
    eng_.SetLastEnv(BuildEnvEvent());
}

void App::HandleSceneEnvSim(const Json& msg) {
    bool enable = msg.Bool("enabled", false);
    {
        std::lock_guard<std::mutex> g(envMu_);
        envSimActive_ = enable;
        if (enable && msg.Get("env") && msg.Get("env")->isObj()) envSimData_ = *msg.Get("env");
        else envSimData_ = Json::Obj();
    }
    BroadcastEnvToScenes(true);
}

// ------------------------------------------------------------------ v16: Open Scene Package Manager (ccwall-scene/v1)

static Json DefaultPropsFromSchema(const Json& scene) {
    Json out = Json::Obj();
    const Json* props = scene.Get("properties");
    if (props && props->isArr()) {
        for (const auto& p : props->a) {
            std::string key = p.Str("key", "");
            const Json* def = p.Get("default");
            if (!key.empty() && def) out.Set(key, *def);
        }
    }
    return out;
}

static bool IsSafeSceneEntry(const std::string& entry) {
    if (entry.empty() || entry.size() > 128) return false;
    if (entry[0] == '/' || entry[0] == '\\') return false;
    if (entry.find(':') != std::string::npos || entry.find("..") != std::string::npos) return false;
    if (entry.find('\\') != std::string::npos) return false;
    std::string low = Lower(entry);
    return EndsWith(low, ".html") || EndsWith(low, ".htm");
}

static bool LoadSceneManifestDir(const std::string& dir, bool builtin, Json& out) {
    std::string manifest = JoinPath(dir, "scene.json");
    std::string entry = "index.html";
    Json j = Json::Obj();
    bool hasManifest = false;
    if (FileExists(manifest)) {
        std::string raw;
        if (ReadFile(manifest, raw)) {
            bool ok = false;
            Json parsed = Json::Parse(raw, &ok);
            if (ok && parsed.isObj()) {
                j = std::move(parsed);
                hasManifest = true;
            }
        }
    }
    if (hasManifest) entry = j.Str("entry", "index.html");
    if (!IsSafeSceneEntry(entry)) return false;
    if (!FileExists(JoinPath(dir, entry))) return false;

    std::string folderName = PathName(dir);
    std::string id = SafeSlug(j.Str("id", folderName), folderName);
    j.SetS("schema", "ccwall-scene/v1");
    j.SetS("id", id);
    if (j.Str("name", "").empty()) j.SetS("name", id);
    if (j.Str("author", "").empty()) j.SetS("author", builtin ? "爬爬壁纸官方" : "本地创作");
    if (j.Str("version", "").empty()) j.SetS("version", "1.0.0");
    j.SetS("entry", entry);
    j.SetS("dir", dir);
    j.SetB("builtin", builtin);
    const std::string hostBase = builtin ? ("https://scenes.ccwall.local/" + UrlEncode(folderName) + "/")
                                         : ("https://userscenes.ccwall.local/" + UrlEncode(folderName) + "/");
    j.SetS("previewUrl", hostBase + entry);
    std::string thumbName;
    if (FileExists(JoinPath(dir, "thumb.jpg"))) thumbName = "thumb.jpg";
    else if (FileExists(JoinPath(dir, "thumb.png"))) thumbName = "thumb.png";
    else if (FileExists(JoinPath(dir, "thumb.svg"))) thumbName = "thumb.svg";
    if (!thumbName.empty()) j.SetS("thumbUrl", hostBase + thumbName);
    if (!j.Get("features") || !j.Get("features")->isArr()) j.Set("features", Json::Arr());
    if (!j.Get("tags") || !j.Get("tags")->isArr()) j.Set("tags", Json::Arr());
    if (!j.Get("properties") || !j.Get("properties")->isArr()) j.Set("properties", Json::Arr());

    // Load user-saved property overrides if present
    Json defaults = DefaultPropsFromSchema(j);
    std::string propsPath = JoinPath(JoinPath(AppDataDir(), "scene_props"), id + ".json");
    std::string savedRaw;
    if (ReadFile(propsPath, savedRaw)) {
        bool ok = false;
        Json sp = Json::Parse(savedRaw, &ok);
        if (ok && sp.isObj()) {
            for (const auto& kv : sp.o) defaults.Set(kv.first, kv.second);
        }
    }
    j.Set("savedProps", defaults);
    out = std::move(j);
    return true;
}

static std::string ScreenPropsFile(const std::string& id) {
    return JoinPath(JoinPath(AppDataDir(), "scene_props"), SafeSlug(id,"scene") + ".screens.json");
}

static bool ReadScreenProps(const std::string& id, Json& data) {
    const auto path = ScreenPropsFile(id);
    data = Json::Obj();
    if (GetFileAttributesW(W(path).c_str()) == INVALID_FILE_ATTRIBUTES) {
        auto reason = GetLastError();
        return reason == ERROR_FILE_NOT_FOUND || reason == ERROR_PATH_NOT_FOUND;
    }
    std::string raw;
    if (!ReadFile(path,raw)) return false;
    bool ok = false;
    data = Json::Parse(raw,&ok);
    return ok && data.isObj();
}

static void AttachScreenProps(Json& s, const Json* cur, const std::vector<Monitor>& monitors) {
    Json screens = Json::Obj(), saved;
    const bool loaded = ReadScreenProps(s.Str("id"),saved);
    for (const auto& m : monitors) {
        const auto device = U(m.device);
        const auto* entry = cur && cur->isObj() ? cur->Get(device) : nullptr;
        const Json* props = entry && entry->Str("sceneId") == s.Str("id") ? entry->Get("sceneProps") : nullptr;
        if (!props && loaded) props = saved.Get(device);
        if (props && props->isObj()) screens.Set(std::to_string(m.index), *props);
    }
    s.Set("screenProps",screens);
}

Json App::LoadAllScenesJson() const {
    std::vector<Json> list;
    std::map<std::string, size_t> indexById;
    auto scanRoot = [&](const std::string& root, bool builtin) {
        if (!DirExists(root)) return;
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(W(JoinPath(root, "*")).c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            std::string name = U(fd.cFileName);
            if (name == "." || name == ".." || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            if (!builtin && (StartsWith(name, "_stage_") || StartsWith(name, "_import_stage_"))) continue;
            Json sc;
            if (!LoadSceneManifestDir(JoinPath(root, name), builtin, sc)) continue;
            std::string id = sc.Str("id", name);
            // Older versions sometimes left id_bak_xxxx or a truncated copy in the live tree.
            if (!builtin && Lower(name) != Lower(id) &&
                (StartsWith(Lower(name), Lower(id) + "_bak_") || DirExists(JoinPath(root,id)))) continue;
            auto it = indexById.find(id);
            if (it != indexById.end()) {
                if (!list[it->second].Bool("builtin", false)) list[it->second] = std::move(sc);
            } else {
                indexById[id] = list.size();
                list.push_back(std::move(sc));
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    };
    scanRoot(JoinPath(ExeDir(), "scenes"), true);
    scanRoot(JoinPath(AppDataDir(), "scenes"), false);
    // Keep 4 flagship original scenes on top, followed by starter templates and user scenes
    std::stable_sort(list.begin(), list.end(), [](const Json& a, const Json& b) {
        auto rank = [](const Json& s) {
            std::string id = s.Str("id", "");
            if (id == "koi-pond") return 0;
            if (id == "attic-white-cat") return 1;
            if (id == "zen-pavilion") return 2;
            if (id == "bakery-orange-cat") return 3;
            if (id == "aurora-clock") return 4;
            if (id == "canvas-fx") return 5;
            return s.Bool("builtin", false) ? 6 : 7;
        };
        return rank(a) < rank(b);
    });
    Json arr = Json::Arr();
    const auto monitors = eng_.Monitors();
    const Json* cur = settings_.Get("current");
    for (auto& s : list) {
        AttachScreenProps(s, cur, monitors);
        arr.Push(std::move(s));
    }
    return arr;
}

bool App::FindSceneById(const std::string& id, Json& out) const {
    // Only fixed first-party directory names are eligible. Keep the original
    // scan for user packages and for manifests with non-matching folder IDs.
    if (id == "koi-pond" || id == "attic-white-cat" || id == "bakery-orange-cat" ||
        id == "zen-pavilion" || id == "aurora-clock" || id == "canvas-fx") {
        Json builtin;
        if (LoadSceneManifestDir(JoinPath(JoinPath(ExeDir(), "scenes"), id), true, builtin)
            && builtin.Str("id", "") == id) {
            AttachScreenProps(builtin, settings_.Get("current"), eng_.Monitors());
            out = std::move(builtin);
            return true;
        }
    }
    Json all = LoadAllScenesJson();
    for (const auto& s : all.a) {
        if (s.Str("id", "") == id) { out = s; return true; }
    }
    return false;
}

void App::HandleSceneList() {
    Json ev = Json::Obj();
    ev.SetS("type", "scenes");
    ev.Set("scenes", LoadAllScenesJson());
    PostEvent(ev);
}

bool App::HardwareUiActive() const {
    if (safeMode_ || hardwareSuspended_ || sessionLocked_ || hardwareNavigationPending_ || !webReady_ || !webview_ || !hwnd_ ||
        !IsWindowVisible(hwnd_) || IsIconic(hwnd_) || mainWinState_ == MainWinState::Minimized || mainWinState_ == MainWinState::TrayHidden) return false;
    LPWSTR src = nullptr;
    bool ok = false;
    if (SUCCEEDED(static_cast<ICoreWebView2*>(webview_)->get_Source(&src)) && src) {
        ok = U(src) == "https://app.ccwall.local/index.html";
        CoTaskMemFree(src);
    }
    return ok;
}

void App::SendHardwareUiEvent(const Json& ev) {
    // No general event queue, and recheck the origin when the asynchronous script executes.
    if (!HardwareUiActive()) return;
    const std::wstring script = L"if(location.href==='https://app.ccwall.local/index.html' && typeof window.__ccEvent==='function')window.__ccEvent(" + W(ev.Dump()) + L");";
    static_cast<ICoreWebView2*>(webview_)->ExecuteScript(script.c_str(), nullptr);
}

void App::OnHardwareNavigation() {
    { std::lock_guard<std::mutex> guard(deviceMutex_); ++deviceEpoch_; deviceVerify_.clear(); deviceTicket_.clear(); }
    hardwareNavigationPending_ = true;
    hardwareAccess_.clearPreview();
    audioAccess_.clearPreview();
    TickHardware(GetTickCount64());
    TickAudio(GetTickCount64());
}

void App::OnHardwareSuspend() {
    hardwareSuspended_ = true;
    TickHardware(GetTickCount64());
    TickAudio(GetTickCount64());
}

bool App::SceneDeclaresHardware(const std::string& id) const {
    Json scene;
    if (!FindSceneById(id, scene)) return false;
    const Json* features = scene.Get("features");
    if (!features || !features->isArr()) return false;
    for (const auto& f : features->a) if (f.isStr() && f.s == "hardware") return true;
    return false;
}

static std::vector<hardware013::Slot> HardwarePolicySlots(const std::vector<HardwareSlotInfo>& slots, bool suspended) {
    std::vector<hardware013::Slot> out;
    for (const auto& s : slots) out.push_back({s.monitor, s.device, s.sceneId, s.active && !suspended});
    return out;
}

static Json HardwareDesktopEvent(const HardwareSlotInfo& s, const std::string& status, const Json& metrics) {
    Json ev = Json::Obj();
    ev.SetS("type", "hardware");
    ev.SetS("scope", "desktop");
    ev.SetS("status", status);
    ev.SetN("monitor", s.monitor);
    ev.SetN("targetFps", s.targetFps);
    ev.Set("drawFps", status == "active" && s.drawFps ? Json::N(*s.drawFps) : Json());
    ev.Set("metrics", status == "active" ? metrics : Json());
    return ev;
}

void App::TickHardware(ULONGLONG now, bool force, const Json& previewOverride, const std::string& notice) {
    if (shuttingDown_.load() || safeMode_) {
        hardwareSampler_.SetActive(false);
        hardwareAccess_.clear();
        hardwareSamplerActive_ = false;
        lastHardwareTargets_.clear();
        return;
    }
    // Default, or after the final revoke: no slot enumeration, counters or UI timer work.
    if (!force && !hardwareAccess_.hasAnyGrant() && !hardwareSamplerActive_ && lastHardwareTargets_.empty()) return;
    const bool ui = HardwareUiActive();
    const bool suspended = hardwareSuspended_ || sessionLocked_;
    const auto slots = eng_.HardwareSlots();
    hardwareAccess_.syncSlots(HardwarePolicySlots(slots, suspended));
    // Native revocation is authoritative even when JS is suspended before
    // receiving window_hidden. Do not automatically reactivate old consent.
    if (!ui || suspended) hardwareAccess_.clearPreview();
    auto pg = hardwareAccess_.previewGrant();
    if (pg) hardwareAccess_.setPreviewActive(pg->sceneId, pg->token, ui && !suspended);
    const bool sampling = !suspended && hardwareAccess_.needsSampling();
    hardwareSampler_.SetActive(sampling);
    hardwareSamplerActive_ = sampling;
    // Re-evaluate on lifecycle transitions even between the normal 1Hz samples.
    std::string fingerprint;
    if (pg) fingerprint = "p:" + pg->token + ":" + (ui && !suspended ? "1" : "0");
    for (const auto& s : slots) {
        if (!hardwareAccess_.desktopAllowed(s.monitor,s.device,s.sceneId)) continue;
        fingerprint += "|d:" + s.device + ":" + s.sceneId + ":" + std::to_string(s.generation) + ":" + (s.active && !suspended ? "1" : "0");
    }
    const bool changed = fingerprint != lastHardwareTargets_;
    if (!force && !changed && (!sampling || (lastHardwareTick_ && now-lastHardwareTick_ < 850))) return;
    lastHardwareTargets_ = std::move(fingerprint);
    lastHardwareTick_ = now;
    Json sample = sampling ? hardwareSampler_.Latest() : Json();
    const auto* age = sample.Get("sampleAgeMs");
    const bool fresh = sample.Bool("available",false) && age && age->type == Json::NUM && age->n >= 0 && age->n <= 3500;
    auto statusFor = [&](bool active)->std::string { return active ? (fresh ? "active" : "unavailable") : "paused"; };
    Json ev = Json::Obj(); ev.SetS("type", "hardware_access"); ev.SetB("samplerActive", sampling);
    ev.SetN("sequence",static_cast<double>(++hardwareUiSequence_));
    Json preview;
    if (previewOverride.isObj()) preview = previewOverride;
    else if (pg) {
        const bool eligible = hardwareAccess_.previewSubscribed(pg->sceneId, pg->token);
        preview = Json::Obj(); preview.SetS("sceneId",pg->sceneId);preview.SetS("token",pg->token);preview.SetB("granted",true);
        preview.SetS("status", statusFor(eligible)); preview.SetN("targetFps", settings_.Num("sceneFps",30)>30?60:30);
        preview.Set("drawFps",Json());preview.Set("metrics",eligible && fresh ? sample : Json());
    }
    ev.Set("preview",std::move(preview));
    Json desk=Json::Arr();
    for (const auto& s:slots) {
        if (!hardwareAccess_.desktopAllowed(s.monitor,s.device,s.sceneId)) continue;
        const bool eligible = !suspended && hardwareAccess_.desktopSubscribed(s.monitor,s.sceneId);
        const std::string status = statusFor(eligible);
        Json payload = HardwareDesktopEvent(s,status,eligible && fresh ? sample : Json());
        eng_.PublishHardware(s,payload,status != "active");
        payload.Erase("type"); payload.Erase("scope");payload.SetS("sceneId",s.sceneId);payload.SetB("granted",true);
        // Diagnostic panel may display a known target during pause; actual drawing stays null.
        desk.Push(std::move(payload));
    }
    ev.Set("desktop",std::move(desk));
    if (!notice.empty()) ev.SetS("reason",notice);
    if (ui) SendHardwareUiEvent(ev);
}

void App::HandleHardwareAccess(const Json& msg) {
    const std::string action=msg.Str("action",""), scope=msg.Str("scope","");
    const auto now=GetTickCount64();
    if (action=="query") { TickHardware(now,true);return; }
    if (action=="revoke_all") { RevokeAllHardwareAccess();return; }
    if (action!="grant" && action!="revoke") return;
    const std::string id=msg.Str("sceneId","");
    if (scope=="preview") {
        const std::string token=msg.Str("token","");
        if (action=="revoke") {
            hardwareAccess_.revokePreview(id,token);
            TickHardware(now,true);
            return;
        }
        const auto* decl=msg.Get("declared"),* draft=msg.Get("draft");
        const bool declared = decl && decl->type == Json::BOOL && decl->b;
        const bool isDraft = draft && draft->type == Json::BOOL && draft->b;
        const bool eligible = HardwareUiActive();
        // A validated draft is a trusted UI's current, isolated manifest, never a scene's message.
        bool allowed = eligible && declared && (isDraft || SceneDeclaresHardware(id));
        if (allowed) allowed=hardwareAccess_.setPreviewSession(id,token,true) && hardwareAccess_.grantPreview(id,token,true);
        if (!allowed) {
            hardwareAccess_.revokePreview(id,token);
            Json denied=Json::Obj();denied.SetS("sceneId",id.substr(0,128));denied.SetS("token",token.substr(0,128));denied.SetB("granted",false);
            denied.SetS("status","revoked");denied.SetS("reason",!eligible ? "试玩未在活动窗口中" : "作品未声明硬件能力或试玩会话已失效");denied.Set("metrics",Json());denied.Set("drawFps",Json());
            denied.SetN("targetFps",settings_.Num("sceneFps",30)>30?60:30);
            // A refused/stale request must not replace a valid newer preview's response.
            TickHardware(now,true,hardwareAccess_.previewGrant()?Json():denied,denied.Str("reason",""));
            return;
        }
        TickHardware(now,true);
        return;
    }
    if (scope!="desktop") return;
    const auto slots=eng_.HardwareSlots();
    const bool suspended=hardwareSuspended_ || sessionLocked_;
    hardwareAccess_.syncSlots(HardwarePolicySlots(slots,suspended));
    const auto* mn=msg.Get("monitor");
    if (!mn || mn->type!=Json::NUM || mn->n!=std::floor(mn->n) || mn->n < -1 || mn->n > 128) { TickHardware(now,true,Json(),"显示器选择已失效");return; }
    int selected=(int)mn->n;
    std::vector<std::pair<int,std::string>> targets;
    if (selected>=0) targets.emplace_back(selected,msg.Str("device",""));
    else if (const auto* ts=msg.Get("targets");ts&&ts->isArr()&&ts->a.size()<=128) {
        for (const auto& t:ts->a) {
            auto* n=t.Get("monitor");
            if (!n||n->type!=Json::NUM||n->n<0||n->n>128||n->n!=std::floor(n->n)) continue;
            targets.emplace_back((int)n->n,t.Str("device",""));
        }
    }
    const bool allowed = action=="revoke" || (HardwareUiActive() && SceneDeclaresHardware(id));
    bool matched=false;
    for (const auto& [monitor,device]:targets) {
        if (device.empty()||device.size()>512) continue;
        if (action=="grant") {
            if (!allowed) for (const auto& slot:slots) if (slot.monitor==monitor&&slot.device==device&&slot.sceneId==id&&hardwareAccess_.desktopAllowed(monitor,device,id))
                eng_.PublishHardware(slot,HardwareDesktopEvent(slot,"revoked",Json()),true);
            matched=hardwareAccess_.grantDesktop(monitor,device,id,allowed)||matched;
        }
        else {
            for (const auto& s:slots) if (s.monitor==monitor&&s.device==device&&s.sceneId==id&&hardwareAccess_.desktopAllowed(monitor,device,id))
                eng_.PublishHardware(s,HardwareDesktopEvent(s,"revoked",Json()),true);
            matched=hardwareAccess_.revokeDesktop(monitor,device,id)||matched;
        }
    }
    TickHardware(now,true,Json(),matched ? "" : !allowed ? "作品未声明硬件能力或窗口未活动" : "所选显示器未应用该作品或显示器已变化");
}

void App::RevokeHardwareMonitor(int monitor) {
    if (!hardwareAccess_.hasAnyGrant()) return;
    const auto slots=eng_.HardwareSlots();
    for (const auto& s:slots) if (monitor<0||monitor==s.monitor) {
        if(hardwareAccess_.desktopAllowed(s.monitor,s.device,s.sceneId)) eng_.PublishHardware(s,HardwareDesktopEvent(s,"revoked",Json()),true);
        hardwareAccess_.revokeDevice(s.device);
    }
    if (monitor<0) hardwareAccess_.clearDesktop();
    TickHardware(GetTickCount64(),true);
}

void App::RevokeHardwareScene(const std::string& id) {
    if (!hardwareAccess_.hasAnyGrant()) return;
    for (const auto& s:eng_.HardwareSlots()) if (s.sceneId==id&&hardwareAccess_.desktopAllowed(s.monitor,s.device,s.sceneId))
        eng_.PublishHardware(s,HardwareDesktopEvent(s,"revoked",Json()),true);
    hardwareAccess_.revokeScene(id);
    TickHardware(GetTickCount64(),true);
}

void App::RevokeAllHardwareAccess() {
    for (const auto& s:eng_.HardwareSlots()) if (hardwareAccess_.desktopAllowed(s.monitor,s.device,s.sceneId))
        eng_.PublishHardware(s,HardwareDesktopEvent(s,"revoked",Json()),true);
    hardwareAccess_.clear();
    TickHardware(GetTickCount64(),true);
}


// Audio capability is separate from hardware telemetry and scene-owned audio.
// Reuse only the host's identity/readiness snapshot and trusted UI origin path.
bool App::SceneDeclaresAudioSpectrum(const std::string& id) const {
    Json scene;
    if (!FindSceneById(id, scene)) return false;
    const Json* features = scene.Get("features");
    if (!features || !features->isArr()) return false;
    for (const auto& f : features->a) if (f.isStr() && f.s == "audioSpectrum") return true;
    return false;
}

static Json AudioSpectrumJson(const audio014::Spectrum& value) {
    auto valid=[](float x){ return std::isfinite(x) && x >= 0.0f && x <= 1.0f; };
    if (!valid(value.low) || !valid(value.mid) || !valid(value.high) || !valid(value.rms)) return Json();
    Json bins=Json::Arr();
    for (float x:value.bins) {
        if (!valid(x)) return Json();
        bins.Push(Json::N(x));
    }
    Json sample=Json::Obj();
    sample.Set("bins",std::move(bins));
    sample.SetN("low",value.low);sample.SetN("mid",value.mid);
    sample.SetN("high",value.high);sample.SetN("rms",value.rms);
    return sample;
}

static std::string AudioFailureCode(audio014::FailureReason reason) {
    switch (reason) {
    case audio014::FailureReason::StartFailed: return "start_failed";
    case audio014::FailureReason::CaptureFailed: return "capture_failed";
    case audio014::FailureReason::EndpointChanged: return "endpoint_changed";
    default: return "sample_unavailable";
    }
}

static Json AudioDesktopEvent(const HardwareSlotInfo& s, const std::string& status, const Json& spectrum) {
    Json ev=Json::Obj();
    ev.SetS("type","audioSpectrum");ev.SetS("scope","desktop");ev.SetS("status",status);
    ev.SetN("monitor",s.monitor);
    ev.Set("spectrum",status=="active"?spectrum:Json());
    return ev;
}

void App::SetAudioTimerActive(bool active) {
    if (audioTimerActive_ == active) return;
    if (!active) {
        if (hwnd_) KillTimer(hwnd_,2);
        audioTimerActive_=false;
    } else if (hwnd_) audioTimerActive_=SetTimer(hwnd_,2,100,nullptr)!=0;
}

void App::OnAudioTimer() {
    // Windows may deliver an already-posted timer message after KillTimer.
    // TickAudio checks live authorization again; no late output or restart.
    if (audioTimerActive_) TickAudio(GetTickCount64());
}

void App::TickAudio(ULONGLONG now, bool force, const Json& previewOverride, const std::string& notice) {
    if (shuttingDown_.load() || safeMode_) {
        audioSpectrumSampler_.setActive(false);
        audioAccess_.clear();
        SetAudioTimerActive(false);
        audioSamplerActive_=false;
        lastAudioTargets_.clear();
        return;
    }
    if (!force && !audioAccess_.hasAnyGrant() && !audioSamplerActive_ && lastAudioTargets_.empty()) return;
    const bool ui=HardwareUiActive();
    const bool suspended=hardwareSuspended_ || sessionLocked_;
    const auto slots=eng_.HardwareSlots();
    audioAccess_.syncSlots(HardwarePolicySlots(slots,suspended));
    if (!ui || suspended) audioAccess_.clearPreview();
    auto pg=audioAccess_.previewGrant();
    if (pg) audioAccess_.setPreviewActive(pg->sceneId,pg->token,ui&&!suspended);
    bool sampling=!suspended&&audioAccess_.needsSampling()&&!audioSampleFault_;
    if (!sampling) { audioAwaitSince_=0; audioHadFresh_=false; }
    audioSpectrumSampler_.setActive(sampling);
    auto state=audioSpectrumSampler_.status();
    Json sample;
    if (sampling&&state==audio014::Status::Running) {
        if (!audioAwaitSince_) audioAwaitSince_=now;
        audio014::Spectrum spectrum;
        if (audioSpectrumSampler_.tryGet(spectrum)) sample=AudioSpectrumJson(spectrum);
        if (sample.isObj()) audioHadFresh_=true;
        else if (audioHadFresh_||(now>=audioAwaitSince_&&now-audioAwaitSince_>=1200)) {
            // A newly opened endpoint needs an initial FFT/zero-silence frame.
            // Once data has existed, a >1s expired result (tryGet false), or
            // a failed initial warmup, stops this session until new consent.
            audioSampleFault_=true;
            audioSpectrumSampler_.setActive(false);
            sampling=false;
            state=audio014::Status::Failed;
        }
    }
    const auto failedReason=audioSpectrumSampler_.failureReason();
    const bool terminal=audioAccess_.hasAnyGrant()&&
        (audioSampleFault_||state==audio014::Status::Failed||failedReason!=audio014::FailureReason::None);
    const std::string terminalReason=failedReason!=audio014::FailureReason::None?AudioFailureCode(failedReason):"sample_unavailable";
    if (terminal) {
        audioSpectrumSampler_.setActive(false);
        sampling=false;sample=Json();state=audio014::Status::Failed;
    }
    const bool ticking=sampling&&state!=audio014::Status::Failed;
    SetAudioTimerActive(ticking);
    audioSamplerActive_=ticking;

    std::string fingerprint=std::to_string(static_cast<int>(state))+(audioSampleFault_?":sample-fault":"");
    if (pg) fingerprint += "|p:"+pg->token+":"+(ui&&!suspended?"1":"0");
    for (const auto& s:slots) if (audioAccess_.desktopAllowed(s.monitor,s.device,s.sceneId))
        fingerprint += "|d:"+s.device+":"+s.sceneId+":"+std::to_string(s.generation)+":"+(s.active&&!suspended?"1":"0");
    // Empty fingerprint after the last grant makes the ordinary timer idle.
    if (!audioAccess_.hasAnyGrant() && !ticking) fingerprint.clear();
    const bool changed=fingerprint!=lastAudioTargets_;
    if (!force && !terminal && !changed && (!ticking || (lastAudioTick_ && now-lastAudioTick_<90))) return;
    lastAudioTargets_=std::move(fingerprint);
    lastAudioTick_=now;
    const bool fresh=sample.isObj();
    auto statusFor=[&](bool active)->std::string {
        if (terminal) return "unavailable"; // includes paused scopes on the failed endpoint
        if (!active) return "paused";
        if (audioSampleFault_||state==audio014::Status::Failed) return "unavailable";
        if (fresh) return "active";
        return state==audio014::Status::Starting||state==audio014::Status::Running?"starting":"unavailable";
    };
    auto reasonFor=[&](const std::string& status)->std::string {
        if (status!="unavailable") return "";
        if (terminal) return terminalReason;
        if (audioSampleFault_) return "sample_unavailable";
        return state==audio014::Status::Failed?AudioFailureCode(audioSpectrumSampler_.failureReason()):"sample_unavailable";
    };
    Json ev=Json::Obj();
    ev.SetS("type","audio_access");ev.SetB("samplerActive",ticking);
    ev.SetN("sequence",static_cast<double>(++audioUiSequence_));
    Json preview;
    if (previewOverride.isObj()) preview=previewOverride;
    else if (pg) {
        const bool eligible=audioAccess_.previewSubscribed(pg->sceneId,pg->token);
        const auto status=statusFor(eligible);
        preview=Json::Obj();preview.SetS("sceneId",pg->sceneId);preview.SetS("token",pg->token);
        preview.SetB("granted",!terminal);preview.SetS("status",status);
        preview.Set("spectrum",status=="active"?sample:Json());
        const auto reason=reasonFor(status);
        if (!reason.empty()) preview.SetS("reason",reason);
    }
    ev.Set("preview",std::move(preview));
    Json desk=Json::Arr();
    for (const auto& s:slots) {
        if (!audioAccess_.desktopAllowed(s.monitor,s.device,s.sceneId)) continue;
        const bool eligible=!suspended&&audioAccess_.desktopSubscribed(s.monitor,s.device,s.sceneId);
        const auto status=statusFor(eligible);
        Json payload=AudioDesktopEvent(s,status,status=="active"?sample:Json());
        eng_.PublishAudioSpectrum(s,payload,status!="active");
        payload.Erase("type");payload.Erase("scope");
        payload.SetS("sceneId",s.sceneId);payload.SetS("device",s.device);payload.SetB("granted",!terminal);
        const auto reason=reasonFor(status);
        if (!reason.empty()) payload.SetS("reason",reason);
        desk.Push(std::move(payload));
    }
    ev.Set("desktop",std::move(desk));
    if (terminal) ev.SetS("reason",terminalReason);
    else if (!notice.empty()) ev.SetS("reason",notice);
    else if (force && !audioAccess_.hasAnyGrant() &&
             (audioSampleFault_||failedReason!=audio014::FailureReason::None))
        ev.SetS("reason",terminalReason);
    if (ui) SendHardwareUiEvent(ev); // direct execute; no queued payload
    if (terminal) {
        // Endpoint/sample failure invalidates ALL existing scope consents.
        // Any later explicit re-grant may restart the shared sampler, but
        // never resurrect other prior recipients on the replacement endpoint.
        audioAccess_.clear();
        lastAudioTargets_.clear();
        audioAwaitSince_=0;audioHadFresh_=false;
    }
}

void App::HandleAudioAccess(const Json& msg) {
    const std::string action=msg.Str("action",""), scope=msg.Str("scope","");
    const auto now=GetTickCount64();
    if (action=="query") { TickAudio(now,true);return; }
    if (action=="revoke_all") { RevokeAllAudioAccess();return; }
    if (action!="grant"&&action!="revoke") return;
    // Observe a just-failed device before a newly consenting scope can reset
    // its latch. If an old scope exists, NEVER reset the sampler on a new
    // sibling grant (failure racing this call must invalidate both).
    if (action=="grant") TickAudio(now);
    const bool hadAnyGrant=audioAccess_.hasAnyGrant();
    const auto id=msg.Str("sceneId","");
    if (scope=="preview") {
        const auto token=msg.Str("token","");
        if (action=="revoke") {
            audioAccess_.revokePreview(id,token);
            TickAudio(now,true);return;
        }
        const auto* decl=msg.Get("declared"),* draft=msg.Get("draft");
        const bool declared=decl&&decl->type==Json::BOOL&&decl->b;
        const bool isDraft=draft&&draft->type==Json::BOOL&&draft->b;
        const bool eligible=HardwareUiActive();
        const auto existing=audioAccess_.previewGrant();
        const bool sameGrant=existing&&existing->sceneId==id&&existing->token==token;
        // Only the trusted main UI may attest its isolated, current draft.
        // Installed scenes are independently checked against their manifest.
        bool allowed=eligible&&declared&&(isDraft||SceneDeclaresAudioSpectrum(id));
        if (allowed) allowed=audioAccess_.setPreviewSession(id,token,true)&&audioAccess_.grantPreview(id,token,true);
        if (!allowed) {
            audioAccess_.revokePreview(id,token);
            Json denied=Json::Obj();denied.SetS("sceneId",id.substr(0,128));denied.SetS("token",token.substr(0,128));
            denied.SetB("granted",false);denied.SetS("status","revoked");denied.Set("spectrum",Json());
            denied.SetS("reason",!eligible?"preview_inactive":"declaration_missing");
            TickAudio(now,true,audioAccess_.previewGrant()?Json():denied,denied.Str("reason",""));return;
        }
        if (!sameGrant && !hadAnyGrant) { audioSampleFault_=false; audioAwaitSince_=0; audioHadFresh_=false; audioSpectrumSampler_.resetFailureAfterConsent(); }
        TickAudio(now,true);return;
    }
    if (scope!="desktop") return;
    const auto slots=eng_.HardwareSlots();
    const bool suspended=hardwareSuspended_||sessionLocked_;
    audioAccess_.syncSlots(HardwarePolicySlots(slots,suspended));
    const auto* mn=msg.Get("monitor");
    if (!mn||mn->type!=Json::NUM||!std::isfinite(mn->n)||mn->n!=std::floor(mn->n)||mn->n < -1||mn->n>128) {
        TickAudio(now,true,Json(),"invalid_target");return;
    }
    const int selected=static_cast<int>(mn->n);
    std::vector<std::pair<int,std::string>> targets;
    if (selected>=0) targets.emplace_back(selected,msg.Str("device",""));
    else if (const auto* ts=msg.Get("targets");ts&&ts->isArr()&&ts->a.size()<=128) {
        for (const auto& t:ts->a) {
            const auto* n=t.Get("monitor");
            if (!n||n->type!=Json::NUM||!std::isfinite(n->n)||n->n<0||n->n>128||n->n!=std::floor(n->n)) continue;
            targets.emplace_back(static_cast<int>(n->n),t.Str("device",""));
        }
    }
    const bool allowed=action=="revoke"||(HardwareUiActive()&&SceneDeclaresAudioSpectrum(id));
    bool matched=false,newGrant=false;
    for (const auto& [monitor,device]:targets) {
        if (device.empty()||device.size()>512) continue;
        const bool wasGranted=audioAccess_.desktopAllowed(monitor,device,id);
        if (action=="grant") {
            if (!allowed&&wasGranted) for (const auto& s:slots) if (s.monitor==monitor&&s.device==device&&s.sceneId==id)
                eng_.PublishAudioSpectrum(s,AudioDesktopEvent(s,"revoked",Json()),true);
            const bool ok=audioAccess_.grantDesktop(monitor,device,id,allowed);
            matched=ok||matched;
            newGrant=newGrant||(ok&&!wasGranted);
        } else {
            if (wasGranted) for (const auto& s:slots) if (s.monitor==monitor&&s.device==device&&s.sceneId==id)
                eng_.PublishAudioSpectrum(s,AudioDesktopEvent(s,"revoked",Json()),true);
            matched=audioAccess_.revokeDesktop(monitor,device,id)||matched;
        }
    }
    if (newGrant && !hadAnyGrant) { audioSampleFault_=false; audioAwaitSince_=0; audioHadFresh_=false; audioSpectrumSampler_.resetFailureAfterConsent(); }
    TickAudio(now,true,Json(),matched?"":!allowed?"declaration_missing":"invalid_target");
}

void App::RevokeAudioMonitor(int monitor) {
    if (!audioAccess_.hasAnyGrant()) return;
    const auto slots=eng_.HardwareSlots();
    for (const auto& s:slots) if (monitor<0||monitor==s.monitor) {
        if (audioAccess_.desktopAllowed(s.monitor,s.device,s.sceneId)) eng_.PublishAudioSpectrum(s,AudioDesktopEvent(s,"revoked",Json()),true);
        audioAccess_.revokeDevice(s.device);
    }
    if (monitor<0) audioAccess_.clearDesktop();
    TickAudio(GetTickCount64(),true);
}

void App::RevokeAudioScene(const std::string& id) {
    if (!audioAccess_.hasAnyGrant()) { audioAccess_.revokeScene(id); return; }
    for (const auto& s:eng_.HardwareSlots()) if (s.sceneId==id&&audioAccess_.desktopAllowed(s.monitor,s.device,s.sceneId))
        eng_.PublishAudioSpectrum(s,AudioDesktopEvent(s,"revoked",Json()),true);
    audioAccess_.revokeScene(id);
    TickAudio(GetTickCount64(),true);
}

void App::RevokeAllAudioAccess() {
    if (audioAccess_.hasAnyGrant()) for (const auto& s:eng_.HardwareSlots()) if (audioAccess_.desktopAllowed(s.monitor,s.device,s.sceneId))
        eng_.PublishAudioSpectrum(s,AudioDesktopEvent(s,"revoked",Json()),true);
    audioAccess_.clear();
    TickAudio(GetTickCount64(),true);
}


void App::HandleSceneApply(const Json& msg) {
    std::string id = msg.Str("sceneId", "");
    int monitor = (int)msg.Num("monitor", -1);
    applyOrder_.begin(monitor);
    Json sc;
    if (!FindSceneById(id, sc)) {
        SendToast("未找到指定的互动壁纸", "error");
        return;
    }
    const Json* msgProps = msg.Get("props");
    const bool hasNonEmptyProps = msgProps && msgProps->isObj() && !msgProps->o.empty();
    const auto* defaults = sc.Get("savedProps");
    if (const auto* screens = sc.Get("screenProps"); monitor >= 0 && screens && screens->Get(std::to_string(monitor)))
        defaults = screens->Get(std::to_string(monitor));
    Json props = hasNonEmptyProps ? *msgProps : (defaults ? *defaults : Json::Obj());
    // Only overwrite persisted scene_props/<id>.json when caller actually passed non-empty props!
    if (hasNonEmptyProps && monitor < 0) {
        std::string propsDir = JoinPath(AppDataDir(), "scene_props");
        EnsureDir(propsDir);
        AtomicWriteFile(JoinPath(propsDir, SafeSlug(id, "scene") + ".json"), props.Dump());
    }

    RevokeHardwareMonitor(monitor);
    RevokeAudioMonitor(monitor);
    std::string err;
    bool ok = eng_.ApplyScene(id, sc.Str("dir", ""), sc.Str("entry", "index.html"), props, monitor, err);
    if (!ok) {
        SendToast("启动互动壁纸失败：" + err, "error");
        return;
    }
    Json item = Json::Obj();
    item.SetS("id", "scene:" + id);
    item.SetS("kind", "scene");
    item.SetS("provider", "scene");
    item.SetS("sceneId", id);
    item.SetS("sceneDir", sc.Str("dir", ""));
    item.SetS("sceneEntry", sc.Str("entry", "index.html"));
    item.Set("sceneProps", props);
    item.SetS("title", sc.Str("name", id));
    item.SetS("typeName", "互动壁纸");
    item.SetB("isVideo", false);
    if (!sc.Str("thumbUrl", "").empty()) item.SetS("thumb", sc.Str("thumbUrl", ""));

    if (monitor >= 0) SetCurrentForMonitor(monitor, item, true);
    else {
        settings_.Set("current", Json::Obj());
        for (auto& m : eng_.Monitors()) SetCurrentForMonitor(m.index, item, false);
        SaveSettings();
    }
    UpdateMouseHook();
    BroadcastEnvToScenes(true);

    Json ev = Json::Obj();
    ev.SetS("type", "apply_done");
    ev.SetS("id", item.Str("id", ""));
    ev.SetB("ok", true);
    ev.SetN("monitor", monitor);
    ev.SetB("fast", true);
    ev.Set("item", item);
    PostEvent(ev);
    EmitEngine();
    EmitSettings();
    SendToast("已将互动壁纸「" + sc.Str("name", id) + "」设为桌面壁纸", "ok");
}

void App::HandleSceneUpdateProps(const Json& msg) {
    std::string id = msg.Str("sceneId", "");
    int monitor = (int)msg.Num("monitor", -1);
    const Json* p = msg.Get("props");
    if (!p || !p->isObj()) return;
    if (!id.empty()) {
        std::string propsDir = JoinPath(AppDataDir(), "scene_props");
        EnsureDir(propsDir);
        std::string device;
        if (monitor >= 0) {
            for (const auto& m: eng_.Monitors()) if (m.index==monitor) device=U(m.device);
            if (device.empty()) return;
            Json saved;
            if (!ReadScreenProps(id,saved)) {
                SendToast("无法读取分屏参数，请稍后重试","error"); HandleSceneList(); return;
            }
            saved.Set(device,*p);
            if (!AtomicWriteFile(ScreenPropsFile(id),saved.Dump())) {
                SendToast("未能保存分屏参数","error"); HandleSceneList(); return;
            }
        } else {
            if (!AtomicWriteFile(JoinPath(propsDir, SafeSlug(id, "scene") + ".json"), p->Dump()) ||
                (FileExists(ScreenPropsFile(id)) && !AtomicWriteFile(ScreenPropsFile(id),"{}"))) {
                SendToast("参数未完整保存，请重试","error"); HandleSceneList(); return;
            }
        }
        // Update saved current entry props if this scene is currently applied
        if (const Json* curPtr = settings_.Get("current"); curPtr && curPtr->isObj()) {
            Json cur = *curPtr;
            bool touched = false;
            for (auto& kv : cur.o) {
                if ((monitor < 0 || kv.first == device) && kv.second.Str("sceneId", "") == id) {
                    kv.second.Set("sceneProps", *p);
                    touched = true;
                }
            }
            if (touched) {
                settings_.Set("current", cur);
                SaveSettings();
            }
        }
    }
    eng_.UpdateSceneProps(*p, monitor, id);
}

static bool IsOfficialSceneId(const std::string& id) {
    return !id.empty() && DirExists(JoinPath(JoinPath(ExeDir(), "scenes"), SafeSlug(id, "unknown")));
}

void App::HandleSceneReadCode(const Json& msg) {
    const auto id = msg.Str("sceneId");
    Json ev = Json::Obj();
    ev.SetS("type", "scene_code"); ev.SetS("sceneId", id); ev.SetS("reqId", msg.Str("reqId"));
    auto fail = [&](const char* reason) {
        ev.SetS("error", reason); PostEvent(ev);
    };
    Json sc;
    if (IsOfficialSceneId(id) || !FindSceneById(id, sc) || sc.Bool("builtin", false))
        return fail("作品不存在或不可编辑，请刷新作品列表");
    const auto dir = sc.Str("dir");
    const auto manifestPath = JoinPath(dir, "scene.json");
    std::string html, manifest;
    if (!ReadFile(JoinPath(dir, sc.Str("entry", "index.html")), html) || html.empty())
        return fail("无法读取作品入口，请检查文件是否存在或被占用");
    if (FileExists(manifestPath) && (!ReadFile(manifestPath, manifest) || manifest.empty()))
        return fail("无法读取作品清单，已阻止覆盖");
    ev.SetS("html", html);
    ev.SetS("manifest", manifest);
    PostEvent(ev);
}

static bool CopyAuxiliarySceneFiles(const std::string& srcDir, const std::string& dstDir,
                                    const std::string& skipEntry, bool skipBg) {
    if (!DirExists(srcDir)) return false;
    EnsureDir(dstDir);
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(srcDir, "*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool allOk = true;
    do {
        std::string nm = U(fd.cFileName);
        if (nm == "." || nm == "..") continue;
        std::string lnm = Lower(nm);
        if (lnm == "scene.json" || lnm == Lower(skipEntry)) continue;
        if (skipBg && lnm.rfind("bg.", 0) == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { allOk = false; break; }
        std::string s = JoinPath(srcDir, nm);
        std::string d = JoinPath(dstDir, nm);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!CopyDirRecursive(s, d)) allOk = false;
        } else {
            if (!CopyFileW(W(s).c_str(), W(d).c_str(), FALSE)) allOk = false;
        }
    } while (FindNextFileW(h, &fd));
    allOk = allOk && GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
    return allOk;
}

static std::string FreeSceneCopyId(const std::string& root, const std::string& id) {
    std::string copy;
    do {
        copy = id.substr(0, 39) + "-" + RandomHex(4);
    } while (DirExists(JoinPath(root, copy)) || IsOfficialSceneId(copy));
    return copy;
}

static bool CommitStagedSceneDir(const std::string& stageDir, const std::string& targetDir, std::string& outErr, bool replace = false) {
    // Never turn a racing create into an overwrite. All stages are on the same volume.
    static std::mutex commitMutex;
    std::lock_guard<std::mutex> guard(commitMutex);
    if (!replace || !DirExists(targetDir)) {
        if (MoveFileExW(W(stageDir).c_str(), W(targetDir).c_str(), MOVEFILE_WRITE_THROUGH)) return true;
        outErr = DirExists(targetDir) ? "目录 ID 已被占用，请换一个" : "无法写入目标场景目录";
        return false;
    }
    const auto bakDir = JoinPath(AppDataDir(), "_scene_backup_" + RandomHex(10));
    if (!MoveFileExW(W(targetDir).c_str(), W(bakDir).c_str(), MOVEFILE_WRITE_THROUGH)) {
        outErr = "目标场景目录正被占用，请稍后重试";
        return false;
    }
    if (!MoveFileExW(W(stageDir).c_str(), W(targetDir).c_str(), MOVEFILE_WRITE_THROUGH)) {
        if (!MoveFileExW(W(bakDir).c_str(), W(targetDir).c_str(), MOVEFILE_WRITE_THROUGH))
            outErr = "替换失败，原作品保留在 " + bakDir;
        else outErr = "替换场景目录失败，已保留原作品";
        return false;
    }
    DeleteDirRecursive(bakDir);
    return true;
}

void App::HandleSceneSave(const Json& msg) {
    std::string reqId = msg.Str("reqId", "");
    auto emitSaveFail = [this, &reqId](const std::string& id, const std::string& reason) {
        Json ev = Json::Obj();
        ev.SetS("type", "scene_saved");
        ev.SetB("ok", false);
        if (!reqId.empty()) ev.SetS("reqId", reqId);
        ev.SetS("sceneId", id);
        ev.SetS("error", reason);
        PostEvent(ev);
        SendToast("保存失败：" + reason, "error");
    };

    const Json* scIn = msg.Get("scene");
    if (!scIn || !scIn->isObj()) { emitSaveFail("", "互动壁纸配置无效"); return; }
    Json meta = *scIn;
    std::string id = SafeSlug(meta.Str("id", meta.Str("name", "my-scene")), "my-scene");
    if (IsOfficialSceneId(id) || IsOfficialSceneId(msg.Str("sourceSceneId", ""))) {
        emitSaveFail(id, "内置作品不能改版，请使用自己的作品和目录 ID"); return;
    }
    meta.SetS("schema", "ccwall-scene/v1");
    meta.SetS("id", id);
    if (meta.Str("name", "").empty()) meta.SetS("name", id);
    if (meta.Str("author", "").empty()) meta.SetS("author", "我的创作");
    if (meta.Str("version", "").empty()) meta.SetS("version", "1.0.0");
    std::string entry = meta.Str("entry", "index.html");
    if (!IsSafeSceneEntry(entry)) { emitSaveFail(id, "入口文件名不合法，仅允许相对路径 HTML"); return; }
    meta.SetS("entry", entry);

    std::string html = msg.Str("html", "");
    if (Trim(html).empty()) { emitSaveFail(id, "场景 HTML 内容为空"); return; }
    RevokeHardwareScene(id);
    RevokeAudioScene(id);

    std::string scenesRoot = JoinPath(AppDataDir(), "scenes");
    EnsureDir(scenesRoot);
    std::string targetDir = JoinPath(scenesRoot, id);

    // Strip runtime-only fields before writing scene.json
    Json cleanMeta = Json::Obj();
    for (const auto& kv : meta.o) {
        if (kv.first == "dir" || kv.first == "builtin" || kv.first == "previewUrl" ||
            kv.first == "thumbUrl" || kv.first == "savedProps" || kv.first == "screenProps") continue;
        cleanMeta.Set(kv.first, kv.second);
    }

    std::string bgLocal = msg.Str("bgLocalPath", "");
    if (!bgLocal.empty() && !FileExists(bgLocal)) {
        emitSaveFail(id, "所选本地背景素材不存在或已移动，已保留原作品");
        return;
    }
    std::string bgFile;
    bool hasBgLocal = !bgLocal.empty();
    if (hasBgLocal) {
        std::string ext = ".jpg";
        size_t dot = bgLocal.find_last_of('.');
        if (dot != std::string::npos) ext = Lower(bgLocal.substr(dot));
        if (ext != ".jpg" && ext != ".jpeg" && ext != ".png" && ext != ".webp" && ext != ".bmp" &&
            ext != ".gif" && ext != ".mp4" && ext != ".webm" && ext != ".mkv" && ext != ".mov") {
            ext = ".jpg";
        }
        bgFile = "bg" + ext;
        html = ReplaceAll(html, "__CCWALL_BG_SRC__", "./" + bgFile);
    }

    // Locate optional source scene directory so remixes & edits preserve local auxiliary assets
    std::string auxSrcDir;
    std::string sourceSceneId = msg.Str("sourceSceneId", "");
    if (!sourceSceneId.empty()) {
        Json srcSc;
        if (!FindSceneById(sourceSceneId, srcSc) || srcSc.Bool("builtin", false)) {
            emitSaveFail(id, "请选择自己的作品"); return;
        }
        auxSrcDir = srcSc.Str("dir", "");
    }
    const bool replace = !sourceSceneId.empty() && sourceSceneId == id;
    if (!replace && DirExists(targetDir)) {
        emitSaveFail(id, "此目录 ID 已被占用，请换一个"); return;
    }

    Json savedProps = Json::Obj();
    bool hasProps = false;
    // An HTML-only save has no property edits. Legacy clients sent {} for it.
    if (const Json* p = msg.Get("props"); p && p->isObj() && !p->o.empty()) {
        savedProps = *p;
        hasProps = true;
    }

    std::string stageDir = JoinPath(scenesRoot, "_stage_" + id + "_" + RandomHex(5));
    EnsureDir(stageDir);
    if (!auxSrcDir.empty()) {
        if (!CopyAuxiliarySceneFiles(auxSrcDir, stageDir, entry, hasBgLocal)) {
            DeleteDirRecursive(stageDir);
            emitSaveFail(id, "复制作品依赖资源失败，已保留原作品");
            return;
        }
    }
    if (!WriteFile(JoinPath(stageDir, "scene.json"), cleanMeta.Dump())) {
        DeleteDirRecursive(stageDir);
        emitSaveFail(id, "写入 scene.json 失败，已保留原作品");
        return;
    }
    if (!WriteFile(JoinPath(stageDir, entry), html)) {
        DeleteDirRecursive(stageDir);
        emitSaveFail(id, "写入场景 HTML 失败，已保留原作品");
        return;
    }

    std::string sceneName = meta.Str("name", id);
    auto finalizeCommit = [this, stageDir, targetDir, id, reqId, sceneName, hasProps, savedProps, replace]() {
        std::string commitErr;
        if (!CommitStagedSceneDir(stageDir, targetDir, commitErr, replace)) {
            DeleteDirRecursive(stageDir);
            Json ev = Json::Obj();
            ev.SetS("type", "scene_saved");
            ev.SetB("ok", false);
            if (!reqId.empty()) ev.SetS("reqId", reqId);
            ev.SetS("sceneId", id);
            ev.SetS("error", commitErr);
            PostEvent(ev);
            SendToast("保存失败：" + commitErr, "error");
            return;
        }
        if (hasProps) {
            std::string propsDir = JoinPath(AppDataDir(), "scene_props");
            EnsureDir(propsDir);
            if (!AtomicWriteFile(JoinPath(propsDir, id + ".json"), savedProps.Dump())) {
                Json ev = Json::Obj();
                ev.SetS("type", "scene_saved");
                ev.SetB("ok", false);
                ev.SetS("reqId", reqId);
                ev.SetS("sceneId", id);
                ev.SetS("error", "作品文件已保存，但参数未能写入，旧参数已保留");
                PostEvent(ev);
                SendToast(ev.Str("error"), "error");
                HandleSceneList();
                return;
            }
        }
        HandleSceneList();
        Json ev = Json::Obj();
        ev.SetS("type", "scene_saved");
        ev.SetB("ok", true);
        if (!reqId.empty()) ev.SetS("reqId", reqId);
        ev.SetS("sceneId", id);
        PostEvent(ev);
        SendToast("互动壁纸「" + sceneName + "」已保存", "ok");
    };

    if (hasBgLocal) {
        unsigned long long szBytes = FileSizeBytes(bgLocal);
        constexpr unsigned long long kAsyncCopyThreshold = 30ULL * 1024ULL * 1024ULL;
        std::string bgDst = JoinPath(stageDir, bgFile);
        if (szBytes > kAsyncCopyThreshold) {
            SendToast("正在后台拷贝背景大文件，请稍候…", "info");
            activeBgTasks_.fetch_add(1);
            std::thread([this, stageDir, bgLocal, bgDst, id, reqId, finalizeCommit]() {
                struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
                if (shuttingDown_.load()) { DeleteDirRecursive(stageDir); return; }
                bool copied = CopyFileW(W(bgLocal).c_str(), W(bgDst).c_str(), FALSE) != FALSE;
                if (!copied) {
                    DeleteDirRecursive(stageDir);
                    if (!shuttingDown_.load()) {
                        Json ev = Json::Obj();
                        ev.SetS("type", "scene_saved");
                        ev.SetB("ok", false);
                        if (!reqId.empty()) ev.SetS("reqId", reqId);
                        ev.SetS("sceneId", id);
                        ev.SetS("error", "拷贝背景大文件失败，已保留原作品");
                        PostEvent(ev);
                        SendToast("保存失败：拷贝背景大文件失败，已保留原作品", "error");
                    }
                    return;
                }
                DeleteFileW(W(JoinPath(stageDir, "thumb.jpg")).c_str());
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                GenerateNativeThumb(bgDst, JoinPath(stageDir, "thumb.jpg"));
                CoUninitialize();
                if (shuttingDown_.load()) { DeleteDirRecursive(stageDir); return; }
                finalizeCommit();
            }).detach();
            return;
        }
        if (!CopyFileW(W(bgLocal).c_str(), W(bgDst).c_str(), FALSE)) {
            DeleteDirRecursive(stageDir);
            emitSaveFail(id, "拷贝背景素材失败，已保留原作品");
            return;
        }
        DeleteFileW(W(JoinPath(stageDir, "thumb.jpg")).c_str());
        GenerateNativeThumb(bgDst, JoinPath(stageDir, "thumb.jpg"));
    }

    finalizeCommit();
}

bool App::ImportScenePath(const std::string& path, std::string& outId, std::string& outName,
                          bool editAfter, std::string* outConflictId, const std::string& linkTitle) {
    if (outConflictId) outConflictId->clear();
    std::string scenesRoot = JoinPath(AppDataDir(), "scenes");
    EnsureDir(scenesRoot);
    auto stageAndCommitOrPrompt = [&](const std::string& srcFolder, const std::string& id, const std::string& name) -> bool {
        if (IsOfficialSceneId(id)) return false;
        std::string dst = JoinPath(scenesRoot, id);
        if (DirExists(dst)) {
            std::string token = RandomHex(6);
            std::string pendingDir = JoinPath(AppDataDir(), "_scene_conflict_" + token);
            if (!CopyDirRecursive(srcFolder, pendingDir)) { DeleteDirRecursive(pendingDir); return false; }
            std::string suggestedId = FreeSceneCopyId(scenesRoot, id);
            {
                std::lock_guard<std::mutex> lk(pendingImportMu_);
                pendingSceneImports_[token] = { pendingDir, id, name, suggestedId, editAfter };
            }
            Json ev = Json::Obj();
            ev.SetS("type", "scene_import_conflict");
            ev.SetS("token", token);
            ev.SetS("sceneId", id);
            ev.SetS("name", name);
            ev.SetS("suggestedId", suggestedId);
            PostEvent(ev);
            if (outConflictId) *outConflictId = token;
            outId = id;
            outName = name;
            return true;
        }
        std::string stageDir = JoinPath(scenesRoot, "_import_stage_" + RandomHex(5));
        if (!CopyDirRecursive(srcFolder, stageDir)) { DeleteDirRecursive(stageDir); return false; }
        std::string err;
        if (!CommitStagedSceneDir(stageDir, dst, err)) { DeleteDirRecursive(stageDir); return false; }
        outId = id;
        outName = name;
        return true;
    };

    if (DirExists(path)) {
        if (!FileExists(JoinPath(path, "scene.json")) && !FileExists(JoinPath(path, "index.html"))) return false;
        std::string baseName = PathName(path);
        std::string id = SafeSlug(baseName, "scene-" + RandomHex(3));
        std::string name = baseName;
        std::string entry = "index.html";
        bool hasManifest = FileExists(JoinPath(path, "scene.json"));
        if (hasManifest) {
            std::string raw;
            if (!ReadFile(JoinPath(path, "scene.json"), raw)) return false;
            bool ok = false;
            Json j = Json::Parse(raw, &ok);
            if (!ok || !j.isObj()) return false;
            id = SafeSlug(j.Str("id", id), id);
            if (!j.Str("name", "").empty()) name = j.Str("name", name);
            entry = j.Str("entry", "index.html");
            if (!IsSafeSceneEntry(entry) || !FileExists(JoinPath(path, entry))) return false;
        }
        // Prepare normalized temp copy if scene.json is missing
        if (!hasManifest) {
            std::string normDir = JoinPath(AppDataDir(), "_scene_norm_" + RandomHex(5));
            if (!CopyDirRecursive(path, normDir)) { DeleteDirRecursive(normDir); return false; }
            Json m = Json::Obj();
            m.SetS("schema", "ccwall-scene/v1");
            m.SetS("id", id);
            m.SetS("name", name);
            m.SetS("author", "导入互动壁纸");
            m.SetS("version", "1.0.0");
            m.SetS("description", "从本地目录导入的 HTML5 互动壁纸");
            m.SetS("entry", "index.html");
            Json feats = Json::Arr(); feats.Push(Json::S("pointer"));
            m.Set("features", feats); m.Set("tags", Json::Arr()); m.Set("properties", Json::Arr());
            if (!WriteFile(JoinPath(normDir, "scene.json"), m.Dump())) { DeleteDirRecursive(normDir); return false; }
            bool res = stageAndCommitOrPrompt(normDir, id, name);
            DeleteDirRecursive(normDir);
            return res;
        }
        return stageAndCommitOrPrompt(path, id, name);
    }
    if (FileExists(path) && HasExt(path, {".html", ".htm"})) {
        std::string stem = linkTitle.empty() ? BaseNameNoExt(path) : linkTitle;
        std::string id = SafeSlug(stem, "html-" + RandomHex(3));
        std::string name = stem.empty() ? id : stem;
        std::string normDir = JoinPath(AppDataDir(), "_scene_html_" + RandomHex(5));
        EnsureDir(normDir);
        if (!CopyFileW(W(path).c_str(), W(JoinPath(normDir, "index.html")).c_str(), FALSE)) {
            DeleteDirRecursive(normDir);
            return false;
        }
        Json m = Json::Obj();
        m.SetS("schema", "ccwall-scene/v1");
        m.SetS("id", id);
        m.SetS("name", name);
        m.SetS("author", "单文件导入");
        m.SetS("version", "1.0.0");
        m.SetS("description", "由单个 HTML 文件自动封装为 ccwall-scene/v1 互动壁纸");
        m.SetS("entry", "index.html");
        Json feats = Json::Arr(); feats.Push(Json::S("pointer"));
        m.Set("features", feats); m.Set("tags", Json::Arr()); m.Set("properties", Json::Arr());
        if (!WriteFile(JoinPath(normDir, "scene.json"), m.Dump())) { DeleteDirRecursive(normDir); return false; }
        bool res = stageAndCommitOrPrompt(normDir, id, name);
        DeleteDirRecursive(normDir);
        return res;
    }
    if (FileExists(path) && HasExt(path, {".zip"})) {
        std::string tmpDir = JoinPath(AppDataDir(), "_scene_unzip_" + RandomHex(6));
        EnsureDir(tmpDir);
        std::string zErr;
        bool okZip = ExtractSceneZipToDir(path, tmpDir, zErr);
        if (!okZip) {
            DeleteDirRecursive(tmpDir);
            SendToast("解压场景包失败：" + zErr, "error");
            return false;
        }
        std::string rootDir = tmpDir;
        if (!FileExists(JoinPath(tmpDir, "scene.json")) && !FileExists(JoinPath(tmpDir, "index.html"))) {
            std::vector<std::string> subDirs;
            WIN32_FIND_DATAW fd{};
            HANDLE h = FindFirstFileW(W(JoinPath(tmpDir, "*")).c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    std::string nm = U(fd.cFileName);
                    if (nm == "." || nm == "..") continue;
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) subDirs.push_back(JoinPath(tmpDir, nm));
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
            if (subDirs.size() == 1 &&
                (FileExists(JoinPath(subDirs[0], "scene.json")) || FileExists(JoinPath(subDirs[0], "index.html")))) {
                rootDir = subDirs[0];
            }
        }
        bool imported = ImportScenePath(rootDir, outId, outName, editAfter, outConflictId);
        DeleteDirRecursive(tmpDir);
        return imported;
    }
    return false;
}

void App::HandleSceneImportResolve(const Json& msg) {
    std::string token = msg.Str("token", "");
    std::string action = msg.Str("action", "cancel"); // save_as | overwrite | cancel
    PendingSceneImport item;
    {
        std::lock_guard<std::mutex> lk(pendingImportMu_);
        auto it = pendingSceneImports_.find(token);
        if (it == pendingSceneImports_.end()) {
            SendToast("导入会话已失效，请重新导入", "info");
            return;
        }
        item = it->second;
        pendingSceneImports_.erase(it);
    }
    if (action == "cancel") {
        DeleteDirRecursive(item.stagedDir);
        SendToast("已取消导入，保留原有作品", "info");
        return;
    }
    const bool replace = action == "overwrite";
    auto fail = [&](const std::string& why) {
        DeleteDirRecursive(item.stagedDir);
        SendToast(why, "error");
    };
    if (!replace && action != "save_as") return fail("请选择导入方式");
    std::string scenesRoot = JoinPath(AppDataDir(), "scenes");
    EnsureDir(scenesRoot);
    std::string finalId = replace ? item.sceneId : SafeSlug(msg.Str("newId"), item.suggestedId);
    if (IsOfficialSceneId(finalId)) return fail("目录 ID 由内置作品使用，请更改后再导入");
    if (!replace) {
        if (DirExists(JoinPath(scenesRoot, finalId)) || finalId == item.sceneId)
            finalId = FreeSceneCopyId(scenesRoot, finalId);
        const auto path = JoinPath(item.stagedDir, "scene.json");
        std::string raw;
        bool ok = false;
        if (!ReadFile(path, raw)) return fail("无法读取副本信息，已保留原作品");
        Json j = Json::Parse(raw, &ok);
        if (!ok || !j.isObj()) return fail("副本信息无效，已保留原作品");
        j.SetS("id", finalId);
        j.SetS("name", item.name + "（副本）");
        // Only clear the read-only bit on our own staging copy.
        SetFileAttributesW(W(path).c_str(), FILE_ATTRIBUTE_NORMAL);
        Json check;
        if (!AtomicWriteFile(path, j.Dump()) || !LoadSceneManifestDir(item.stagedDir, false, check) ||
            check.Str("id") != finalId) return fail("无法写入副本信息，已保留原作品");
    }
    std::string err;
    std::string dst = JoinPath(scenesRoot, finalId);
    if (action == "overwrite") { RevokeHardwareScene(finalId); RevokeAudioScene(finalId); }
    if (!CommitStagedSceneDir(item.stagedDir, dst, err, replace)) {
        DeleteDirRecursive(item.stagedDir);
        SendToast("导入提交失败：" + err, "error");
        return;
    }
    HandleSceneList();
    if (item.editAfter || replace) {
        Json ev = Json::Obj();
        ev.SetS("type", item.editAfter ? "edit_imported_scene" : "scene_replaced");
        ev.SetS("sceneId", finalId);
        PostEvent(ev);
    }
    SendToast(action == "overwrite" ? ("已覆盖导入「" + item.name + "」") : ("已另存为新作品「" + finalId + "」"), "ok");
}

void App::HandleSceneImport(bool editAfter) {
    wchar_t buf[MAX_PATH * 2] = {0};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"互动壁纸文件\0*.ccwall-scene.zip;*.zip;*.html;*.htm;scene.json\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"导入互动壁纸（支持 .ccwall-scene.zip / .zip / .html / scene.json）";
    if (!GetOpenFileNameW(&ofn)) return;
    std::string chosen = U(buf);
    std::string target = chosen;
    if (Lower(PathName(chosen)) == "scene.json") {
        size_t sep = chosen.find_last_of("\\/");
        if (sep != std::string::npos) target = chosen.substr(0, sep);
    }
    std::string id, name, conflictId;
    if (ImportScenePath(target, id, name, editAfter, &conflictId)) {
        if (conflictId.empty()) {
            HandleSceneList();
            if (editAfter) {
                Json ev = Json::Obj(); ev.SetS("type", "edit_imported_scene"); ev.SetS("sceneId", id); PostEvent(ev);
            }
            SendToast("已导入互动壁纸「" + name + "」", "ok");
        }
    } else {
        SendToast("导入失败：请避开内置作品 ID，选择有效的 .zip / .html 或包含有效 scene.json / index.html 的目录", "error");
    }
}

static std::string SceneLinkTitle(const std::string& url) {
    const auto qpos = url.find_first_of("?#");
    const auto namePart = url.substr(0, qpos);
    std::string title = namePart.find('/', 8) == std::string::npos ? "" : Trim(UrlDecodeUtf8(PathName(namePart)));
    if (HasExt(title, {".html", ".htm"})) title = BaseNameNoExt(title);
    if (title.empty() || title.find_first_of("\r\n/\\") != std::string::npos) title = "链接导入的互动壁纸";
    return title;
}

void App::HandleSceneImportUrl(const Json& msg) {
    std::string url = Trim(msg.Str("url", ""));
    if (!IsHttpsUrl(url)) {
        SendToast("链接导入仅支持 HTTPS 地址", "error");
        return;
    }
    SendToast("正在下载远程互动壁纸包…", "info");
    activeBgTasks_.fetch_add(1);
    std::thread([this, url]() {
        struct BgGuard { std::atomic<int>& c; ~BgGuard() { c.fetch_sub(1); } } guard{activeBgTasks_};
        if (shuttingDown_.load()) return;
        std::string lu = Lower(url);
        size_t qpos = lu.find_first_of("?#");
        std::string pathPart = (qpos == std::string::npos) ? lu : lu.substr(0, qpos);
        bool looksHtml = EndsWith(pathPart, ".html") || EndsWith(pathPart, ".htm");
        std::string ext = looksHtml ? ".html" : ".zip";
        std::string tmpPath = JoinPath(AppDataDir(), "_scene_dl_" + RandomHex(6) + ext);
        std::string ct, err;
        bool ok = HttpDownload(url, tmpPath, {{"User-Agent", kSourceUA}}, nullptr, err, &ct, "", 50LL * 1024LL * 1024LL);
        if (shuttingDown_.load()) { DeleteFileW(W(tmpPath).c_str()); return; }
        if (!ok) {
            DeleteFileW(W(tmpPath).c_str());
            SendToast("下载互动壁纸失败：" + (err.empty() ? "请检查链接" : err), "error");
            return;
        }
        if (!looksHtml && Lower(ct).find("text/html") != std::string::npos) {
            std::string htmlPath = tmpPath + ".html";
            MoveFileExW(W(tmpPath).c_str(), W(htmlPath).c_str(), MOVEFILE_REPLACE_EXISTING);
            tmpPath = htmlPath;
        }
        std::string id, name, conflictId;
        const auto title = SceneLinkTitle(url);
        bool imported = ImportScenePath(tmpPath, id, name, false, &conflictId, title);
        DeleteFileW(W(tmpPath).c_str());
        if (imported) {
            if (conflictId.empty()) {
                HandleSceneList();
                SendToast("已从链接导入互动壁纸「" + name + "」", "ok");
            }
        } else {
            SendToast("远程互动壁纸格式无效：需为标准 .ccwall-scene.zip 或单文件 .html", "error");
        }
    }).detach();
}

static bool PackSceneDirToZip(const std::string& dir, const std::string& dest, std::string& err) {
    std::string bytes;
    if (!BuildSceneZip(dir, bytes, err)) return false;
    if (AtomicWriteFile(dest, bytes)) return true;
    err = "未能保存完整 ZIP，已保留原文件";
    return false;
}

void App::HandleSceneExport(const Json& msg) {
    std::string id = msg.Str("sceneId", "");
    Json sc;
    if (!FindSceneById(id, sc)) { SendToast("未找到可导出的互动壁纸", "error"); return; }
    if (sc.Bool("builtin", false)) { SendToast("内置作品不支持导出", "info"); return; }
    std::string scDir = sc.Str("dir", "");
    std::string srcHtml = JoinPath(scDir, sc.Str("entry", "index.html"));
    wchar_t buf[MAX_PATH * 2] = {0};
    std::string suggested = SafeSlug(id, "scene") + ".ccwall-scene.zip";
    wcsncpy_s(buf, W(suggested).c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"完整互动壁纸包 (.ccwall-scene.zip)\0*.ccwall-scene.zip;*.zip\0单文件 HTML5 互动壁纸 (*.html)\0*.html\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.lpstrDefExt = L"zip";
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"导出互动壁纸（完整 ZIP 包或单文件 HTML）";
    if (!GetSaveFileNameW(&ofn)) return;
    std::string outPath = U(buf);
    if (HasExt(outPath, {".html", ".htm"})) {
        std::string content;
        if (!ReadFile(srcHtml, content) || !AtomicWriteFile(outPath, content)) {
            SendToast("导出 HTML 失败", "error");
            return;
        }
        SendToast("互动壁纸 HTML 已导出", "ok");
        return;
    }
    std::string zErr;
    if (!PackSceneDirToZip(scDir, outPath, zErr)) {
        SendToast("打包导出失败：" + zErr, "error");
        return;
    }
    SendToast("完整互动壁纸包 (.ccwall-scene.zip) 已导出", "ok");
}

void App::HandleSceneDelete(const Json& msg) {
    std::string id = SafeSlug(msg.Str("sceneId", ""), "");
    if (id.empty()) return;
    std::string userDir = JoinPath(JoinPath(AppDataDir(), "scenes"), id);
    if (!DirExists(userDir)) {
        SendToast("内置示范互动壁纸不可删除", "info");
        return;
    }
    std::vector<std::string> files, dirs;
    files.push_back(JoinPath(JoinPath(AppDataDir(), "scene_props"), id + ".json"));
    files.push_back(ScreenPropsFile(id));
    if (!CollectSceneFiles(userDir,files,dirs) || !RemoveUserFiles(files)) {
        SendToast("作品文件被占用或无法删除，请关闭占用后重试","error"); return;
    }
    bool cleaned = true;
    for (const auto& dir : dirs) if (!RemoveDirectoryW(W(dir).c_str())) cleaned=false;
    RevokeHardwareScene(id);
    RevokeAudioScene(id);
    bool wasRunning = false;
    const auto engineState = eng_.State();
    if (const Json* slots = engineState.Get("slots"); slots && slots->isArr()) {
        for (const auto& sl : slots->a) {
            if (sl.Str("mode", "") == "scene" && sl.Str("sceneId", "") == id) {
                wasRunning = true;
                break;
            }
        }
    }
    bool currentChanged = false;
    if (const Json* curPtr = settings_.Get("current"); curPtr && curPtr->isObj()) {
        Json cur = *curPtr;
        std::vector<std::string> rmKeys;
        for (const auto& kv : cur.o) {
            if (kv.second.Str("sceneId", "") == id || kv.second.Str("id", "") == "scene:" + id) {
                rmKeys.push_back(kv.first);
            }
        }
        for (const auto& k : rmKeys) {
            cur.Erase(k);
            currentChanged = true;
        }
        if (currentChanged) settings_.Set("current", cur);
    }
    if (wasRunning) {
        RevokeAudioMonitor(-1);
        eng_.StopAll();
        UpdateMouseHook();
        EmitEngine();
    }
    if (currentChanged) {
        if (!SaveSettings()) cleaned = false;
        EmitSettings();
    }
    HandleSceneList();
    if (cleaned) SendToast("已删除互动壁纸", "ok");
    else SendToast("作品目录或记录未清理完整，请检查文件占用","error");
}

void App::HandleSceneOpenDir(const Json& msg) {
    std::string id = msg.Str("sceneId", "");
    std::string dir = JoinPath(AppDataDir(), "scenes");
    Json sc;
    if (!id.empty() && FindSceneById(id, sc)) { if (sc.Bool("builtin", false)) return; dir = sc.Str("dir", dir); }
    EnsureDir(dir);
    ShellExecuteW(nullptr, L"open", W(dir).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static std::string BuildWicPreviewDataUrl(const std::string& imgPath, int maxSide = 1280) {
    if (!FileExists(imgPath)) return "";
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic)
        return "";
    std::string bin;
    IWICBitmapDecoder* dec = nullptr;
    if (SUCCEEDED(wic->CreateDecoderFromFilename(W(imgPath).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) && dec) {
        IWICBitmapFrameDecode* frame = nullptr;
        if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
            UINT w = 0, h = 0;
            if (SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0) {
                IWICBitmapSource* encodedSrc = frame;
                IWICBitmapScaler* scaler = nullptr;
                if ((int)w > maxSide || (int)h > maxSide) {
                    double scale = std::min((double)maxSide / (double)w, (double)maxSide / (double)h);
                    UINT nw = std::max<UINT>(1, (UINT)(w * scale + 0.5));
                    UINT nh = std::max<UINT>(1, (UINT)(h * scale + 0.5));
                    if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && scaler) {
                        if (SUCCEEDED(scaler->Initialize(frame, nw, nh, WICBitmapInterpolationModeFant))) {
                            encodedSrc = scaler;
                        }
                    }
                }
                IWICFormatConverter* conv = nullptr;
                if (SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv) {
                    if (SUCCEEDED(conv->Initialize(encodedSrc, GUID_WICPixelFormat24bppBGR,
                                                   WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                        encodedSrc = conv;
                    }
                }
                IStream* mem = SHCreateMemStream(nullptr, 0);
                if (mem) {
                    IWICStream* wstream = nullptr;
                    if (SUCCEEDED(wic->CreateStream(&wstream)) && wstream) {
                        if (SUCCEEDED(wstream->InitializeFromIStream(mem))) {
                            IWICBitmapEncoder* enc = nullptr;
                            if (SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &enc)) && enc) {
                                if (SUCCEEDED(enc->Initialize(wstream, WICBitmapEncoderNoCache))) {
                                    IWICBitmapFrameEncode* fenc = nullptr;
                                    IPropertyBag2* props = nullptr;
                                    if (SUCCEEDED(enc->CreateNewFrame(&fenc, &props)) && fenc) {
                                        if (props) {
                                            PROPBAG2 opt{};
                                            opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
                                            VARIANT var{};
                                            VariantInit(&var);
                                            var.vt = VT_R4;
                                            var.fltVal = 0.84f;
                                            props->Write(1, &opt, &var);
                                        }
                                        if (SUCCEEDED(fenc->Initialize(props)) &&
                                            SUCCEEDED(fenc->WriteSource(encodedSrc, nullptr)) &&
                                            SUCCEEDED(fenc->Commit()) &&
                                            SUCCEEDED(enc->Commit())) {
                                            STATSTG st{};
                                            if (SUCCEEDED(mem->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart > 0 && st.cbSize.QuadPart < 16 * 1024 * 1024) {
                                                LARGE_INTEGER zero{};
                                                mem->Seek(zero, STREAM_SEEK_SET, nullptr);
                                                bin.resize((size_t)st.cbSize.QuadPart);
                                                ULONG got = 0;
                                                if (FAILED(mem->Read(bin.data(), (ULONG)bin.size(), &got)) || got == 0) bin.clear();
                                                else bin.resize(got);
                                            }
                                        }
                                        if (props) props->Release();
                                        fenc->Release();
                                    }
                                }
                                enc->Release();
                            }
                        }
                        wstream->Release();
                    }
                    mem->Release();
                }
                if (conv) conv->Release();
                if (scaler) scaler->Release();
            }
            frame->Release();
        }
        dec->Release();
    }
    wic->Release();
    if (bin.empty()) return "";
    return "data:image/jpeg;base64," + Base64(bin);
}

void App::HandleScenePreviewMedia(const Json& msg) {
    std::string chosen = msg.Str("path", "");
    if (chosen.empty() || !FileExists(chosen)) return;
    const bool isVid = IsVideoFile(chosen);
    AuthorizeLocalPreviewPath(chosen);
    std::string previewUrl;
    if (!isVid) {
        previewUrl = BuildWicPreviewDataUrl(chosen, 1280);
    }
    if (previewUrl.empty()) previewUrl = "https://localfile.ccwall.local/file?p=" + UrlEncode(chosen);
    Json ev = Json::Obj();
    ev.SetS("type", "scene_media_picked");
    ev.SetS("path", chosen);
    ev.SetS("url", previewUrl);
    ev.SetB("isVideo", isVid);
    PostEvent(ev);
}

void App::HandleScenePickMedia(const Json&) {
    wchar_t buf[MAX_PATH * 2] = {0};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"底图/视频文件\0*.jpg;*.jpeg;*.png;*.webp;*.bmp;*.gif;*.mp4;*.webm\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"选择互动特效底图或背景视频";
    if (GetOpenFileNameW(&ofn)) {
        Json m = Json::Obj();
        m.SetS("path", U(buf));
        HandleScenePreviewMedia(m);
    }
}

// ------------------------------------------------------------------ v1.0.0: Online Non-Forced Update Checker & Downloader

// Public manifests carry three numeric release components.
// Opt-in installation counts. The random number stays out of settings, exports and URLs.
static unsigned UsageDay() {
    FILETIME time{};
    GetSystemTimeAsFileTime(&time);
    ULARGE_INTEGER ticks{};
    ticks.LowPart = time.dwLowDateTime;
    ticks.HighPart = time.dwHighDateTime;
    constexpr unsigned long long hour = 3600ULL * 10000000ULL;
    return unsigned((ticks.QuadPart + 8 * hour) / (24 * hour)); // Asia/Shanghai
}

static bool SendUsage(unsigned day, const std::atomic<bool>& enabled, const std::atomic<bool>& exiting) {
    const std::string path = JoinPath(AppDataDir(), "usage.json");
    std::string raw;
    bool parsed = false;
    Json file = ReadFile(path,raw) ? Json::Parse(raw,&parsed) : Json::Obj();
    if (!parsed || !file.isObj()) file = Json::Obj();
    std::string id = file.Str("id","");
    if (id.size()!=32 || id.find_first_not_of("0123456789abcdef")!=std::string::npos) {
        id = RandomHex(16);
        file = Json::Obj();
        file.SetS("id",id);
        if (!AtomicWriteFile(path,file.Dump())) return false;
    }
    if (file.Num("day",0)==day && file.Str("version","")==kAppVersion) return true;
    if (!enabled.load() || exiting.load()) return false;
    Json body = Json::Obj();
    body.SetS("id",id);
    body.SetS("version",kAppVersion);
    const std::string url = "https://" PAPA_UPDATE_HOST "/papa/portal.json";
    HttpResult res = HttpRequest("POST",url,{{"X-Papa","usage-v1"},{"Content-Type","application/json"}},
                                body.Dump(),4000,"",512,false);
    if (!res.ok || res.status!=200 || (!res.finalUrl.empty() && res.finalUrl!=url)) return false;
    Json ack = Json::Parse(res.body,&parsed);
    const Json* counted = parsed ? ack.Get("counted") : nullptr;
    if (!counted || counted->type!=Json::BOOL || !counted->b) return false;
    file.SetN("day",day);
    file.SetS("version",kAppVersion);
    return AtomicWriteFile(path,file.Dump());
}

void App::TickUsage(ULONGLONG tick) {
    if (!kReleaseChannel[0] || safeMode_ || !usageEnabled_.load() || tick<nextUsageTick_ || shuttingDown_.load()) return;
    nextUsageTick_=tick+60000;
    const unsigned day=UsageDay();
    if (usageDay_.load()==day || usagePending_.exchange(true)) return;
    nextUsageTick_=tick+15ULL*60000;
    activeBgTasks_.fetch_add(1);
    std::thread([this,day](){
        struct Guard { App* app; ~Guard() { app->usagePending_.store(false); app->activeBgTasks_.fetch_sub(1); } } guard{this};
        if (SendUsage(day,usageEnabled_,shuttingDown_)) usageDay_.store(day);
    }).detach();
}


static bool ParseUpdateVersion(const std::string& input, uint64_t& version) {
    const std::string s = Trim(input);
    size_t i = !s.empty() && (s[0] == 'v' || s[0] == 'V') ? 1 : 0;
    version = 0;
    for (int part = 0; part < 3; ++part) {
        if (part && (i == s.size() || s[i++] != '.')) return false;
        const size_t start = i;
        unsigned value = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
            value = value * 10 + (s[i++] - '0');
            if (value > 65535) return false;
        }
        if (start == i) return false;
        version = (version << 16) | value;
    }
    return i == s.size();
}

static std::string ComputeFileSha256Hex(const std::string& path) {
    FILE* f = _wfopen(W(path).c_str(), L"rb");
    if (!f) return "";
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    std::string hexOut;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        DWORD objLen = 0, got = 0;
        if (BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &got, 0) == 0) {
            std::vector<UCHAR> obj(objLen);
            if (BCryptCreateHash(hAlg, &hHash, obj.data(), objLen, nullptr, 0, 0) == 0) {
                UCHAR buf[65536];
                size_t n = 0;
                while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
                    if (BCryptHashData(hHash, buf, (ULONG)n, 0) != 0) break;
                }
                UCHAR digest[32] = {0};
                if (feof(f) && !ferror(f) && n==0 && BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0) {
                    static const char* kHex = "0123456789abcdef";
                    hexOut.reserve(64);
                    for (int i = 0; i < 32; ++i) {
                        hexOut.push_back(kHex[digest[i] >> 4]);
                        hexOut.push_back(kHex[digest[i] & 0xF]);
                    }
                }
                BCryptDestroyHash(hHash);
            }
        }
        BCryptCloseAlgorithmProvider(hAlg, 0);
    }
    fclose(f);
    return hexOut;
}

// A worker owns only its response, never App or WebView. A quick exit while
// DNS is still in progress must not keep the app open or access a destroyed UI.
struct UpdateCheck {
    bool manual = false, portalOnly = false;
    std::string url;
    HttpResult response;
    std::atomic<bool> ready{false};
    bool automatic() const { return !manual && !portalOnly; }
};

void App::HandleCheckUpdate(bool manual, bool portalOnly) {
    if (shuttingDown_.load()) return;
    if (!kReleaseChannel[0] || updateDownloading_.load() ||
        (!manual && !portalOnly && !settings_.Bool("autoCheckUpdate", true))) {
        Json ev = Json::Obj();
        ev.SetS("type", manual ? "update_status" : "portal_skipped");
        ev.SetS("status","error");
        ev.SetB("manual",manual);
        ev.SetS("message", !kReleaseChannel[0] ? "此构建没有启用官方更新" : "正在处理另一项更新请求，请稍后再试");
        PostEvent(ev);
        return;
    }
    if (!portalOnly) {
        nextUpdateAt_ = 0;
        if (manual) deferredCheck_.reset();
    }
    // All three actions request the same manifest. A manual click can use an
    // in-flight startup/portal request and must still override "skip version".
    if (updateCheck_) {
        if (!portalOnly) updateCheck_->portalOnly = false;
        if (manual) updateCheck_->manual = true;
        return;
    }
    auto check = std::make_shared<UpdateCheck>();
    check->manual = manual;
    check->portalOnly = portalOnly;
    check->url = "https://" PAPA_UPDATE_HOST "/papa/latest";
    check->url += std::string(kReleaseChannel) == "dev" ? "-dev.json" :
                  std::string(kReleaseChannel) == "beta" ? "-beta.json" : ".json";
    updateCheck_ = check;
    try {
        std::thread([check, hwnd = hwnd_]() {
            try {
                check->response = HttpRequest("GET", check->url, {{"Cache-Control","no-cache"},{"Accept","application/json"}},
                                              "", 8000, "", 256 * 1024, false);
            } catch (...) { /* A transport exception follows the ordinary offline path. */ }
            check->ready.store(true);
            PostMessageW(hwnd, WM_APP_EVENT, 0, 0);
        }).detach();
    } catch (...) {
        check->ready.store(true);
        PumpUpdateCheck();
    }
}

void App::PumpUpdateCheck() {
    if ((!updateCheck_ && !deferredCheck_) || shuttingDown_.load()) return;
    const bool enabled = settings_.Bool("autoCheckUpdate", true);
    if (!enabled) {
        if (deferredCheck_ && deferredCheck_->automatic()) deferredCheck_.reset();
        if (updateCheck_ && updateCheck_->automatic()) {
            updateCheck_.reset();
            Json ev = Json::Obj();
            ev.SetS("type","portal_skipped");
            PostEvent(ev);
        }
    }
    if (updateCheck_ && updateCheck_->ready.load()) {
        auto check = std::move(updateCheck_);
        const auto& res = check->response;
        const bool received = res.ok && res.status == 200 && !res.body.empty();
        const bool transient = res.status == 0 || (res.status == 200 && !received) ||
                               res.status == 408 || (res.status >= 500 && res.status <= 599);
        // Two short retries per outage, including outages after a healthy startup.
        // Keep the regular interval during persistent failures.
        if (enabled && !check->portalOnly) {
            constexpr ULONGLONG interval = 5ULL * 60 * 1000;
            ULONGLONG delay = interval;
            if (check->automatic() && transient && updateRetriesLeft_) {
                delay = updateRetriesLeft_ == 2 ? 5000 : 30000;
                --updateRetriesLeft_;
            } else if (received) {
                updateRetriesLeft_ = 2;
            }
            nextUpdateAt_ = GetTickCount64() + delay;
        }
        if (!received) {
            LogSummary(std::string("update_check_failed type=") +
                       (check->manual ? "manual" : check->portalOnly ? "portal" : "auto") +
                       " http=" + std::to_string(res.status) +
                       " winhttp=" + std::to_string(res.winError) +
                       " empty=" + std::to_string(res.body.empty()));
        }
        // Keep a good tray result across a temporary outage. A fresh successful
        // manifest (including a withdrawal) supersedes the previous one.
        if (!deferredCheck_ || (!check->portalOnly && !transient) ||
            (deferredCheck_->response.status != 200 && !check->portalOnly))
            deferredCheck_ = std::move(check);
    }
    // A fast reply can beat boot, and a tray-only launch has no WebView at all.
    // Preserve one result outside the ordinary queue until the first usable frame.
    if (deferredCheck_ && updateUiReady_ && webReady_ && webview_ && hwnd_
        && IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) {
        auto check = std::move(deferredCheck_);
        ApplyUpdateCheck(*check);
    }
}

void App::ApplyUpdateCheck(const UpdateCheck& check) {
    const bool manual = check.manual, portalOnly = check.portalOnly;
    const auto& res = check.response;
    const auto& manifestUrl = check.url;
    const std::string kExpectedEdition = "public";
    const std::string skipped = settings_.Str("skippedVersion", "");
    if (!portalOnly) {
        offeredUrl_.clear(); offeredVersion_.clear(); offeredSha_.clear();
    }
    const auto checkFailed = [this, manual, portalOnly](const std::string& reason) {
        Json ev = Json::Obj();
        ev.SetS("type", portalOnly ? "portal_error" : "update_status");
        ev.SetS("status", "error");
        ev.SetB("manual", manual);
        ev.SetB("ok", false);
        ev.SetB("hasUpdate", false);
        ev.SetS("currentVersion", kAppVersion);
        ev.SetS("message", reason);
        PostEvent(ev);
    };
    if (!res.ok || res.status != 200 || res.body.empty()) {
        std::string reason;
        if (res.status != 0 && res.status != 200)
            reason = "更新服务返回 HTTP " + std::to_string(res.status);
        else if (res.winError)
            reason = "连接更新服务失败（WinHTTP " + std::to_string(res.winError) + "）";
        else if (res.ok && res.status == 200)
            reason = "更新服务返回了空内容";
        else
            reason = "未能读取更新信息，请检查网络后重试";
        checkFailed(reason);
        return;
    }
    if (!res.finalUrl.empty() && res.finalUrl != manifestUrl) {
        checkFailed("更新清单被重定向至非官方域名，已拦截");
        return;
    }
    bool ok = false;
    Json j = Json::Parse(res.body, &ok);
    if (!ok || !j.isObj()) {
        checkFailed("更新清单解析失败");
        return;
    }
    std::string manifestEdition = Lower(Trim(j.Str("edition", "")));
    if (manifestEdition != kExpectedEdition || j.Str("channel", "") != kReleaseChannel) {
        checkFailed("更新清单版本通道不匹配，已取消");
        return;
    }
    std::string remoteVer = Trim(j.Str("version", ""));
    uint64_t remoteVersion = 0, localVersion = 0;
    if (!ParseUpdateVersion(remoteVer, remoteVersion) || !ParseUpdateVersion(kAppVersion, localVersion)) {
        checkFailed("无法识别更新版本号，请稍后重试");
        return;
    }
    const auto* availability = j.Get("available");
    if (!availability || availability->type != Json::BOOL) {
        checkFailed("官网未返回明确的发布状态，请稍后再试");
        return;
    }
    const auto* portal = j.Get("portal");
    if (portal && portal->isObj() && portal->Num("schema",0)==1) {
        Json content = Json::Obj();
        content.SetS("type","official_content");
        content.Set("portal",*portal);
        if (remoteVersion == localVersion && j.Get("notes") && j.Get("notes")->isArr()) {
            content.SetS("title",j.Str("title",""));
            content.Set("notes",*j.Get("notes"));
        }
        PostEvent(content);
    } else {
        Json ev = Json::Obj();
        ev.SetS("type","portal_error");
        ev.SetS("message","官网未返回可用的公告与入口配置");
        PostEvent(ev);
    }
    if (portalOnly) return;
    auto status = [&](const std::string& state, const std::string& text) {
        Json ev = Json::Obj();
        ev.SetS("type","update_status");
        ev.SetS("status",state);
        ev.SetB("manual",manual);
        ev.SetB("hasUpdate",false);
        ev.SetB("ok",true);
        ev.SetS("currentVersion",kAppVersion);
        if (availability->b) ev.SetS("remoteVersion",remoteVer);
        ev.SetS("message",text);
        PostEvent(ev);
    };
#ifdef PAPA_STORE
    // Only sync announcements. Never offer website EXEs in a packaged install.
    if (portal && portal->isObj() && portal->Num("schema",0)==1)
        status("store", "公告已同步，应用更新由 Microsoft Store 管理");
    else
        checkFailed("公告同步失败，请稍后重试");
#else
    if (!availability->b) {
        status("unpublished","已连接官网，当前通道暂无已发布安装包");
        return;
    }
    if (remoteVersion <= localVersion) {
        status("latest",remoteVersion == localVersion ? "当前已是最新版本 v" + std::string(kAppVersion)
                                                   : "本机版本高于官网 v" + remoteVer + "，无需更新");
        return;
    }
    // Legacy manifests carry only the x64 installer. Never offer it to x86.
#if defined(_M_IX86)
    const auto* x86Package = j.Get("x86");
    if (!x86Package || !x86Package->isObj()) {
        status("unpublished","官网尚未发布该版本的 32 位安装包");
        return;
    }
    const auto& package = *x86Package;
#else
    const auto& package = j;
#endif
    std::string sha = Lower(Trim(package.Str("sha256", "")));
    const auto dlUrl = SelectPackageUrl(package.Str("downloadUrl",""),package.Str("webDownloadUrl",""),sha,kReleaseChannel);
    if (!AppPackageUrl(dlUrl,sha)) {
        checkFailed("更新链接不可用，请检查官方加速地址与安装包校验值");
        return;
    }
    uint64_t skippedNumber = 0, notifiedNumber = 0;
    if (!manual && ParseUpdateVersion(skipped, skippedNumber) && skippedNumber == remoteVersion) {
        status("skipped","已跳过 v" + remoteVer + "，可手动重新检查");
        return;
    }
    const auto notified = settings_.Str(std::string("updateNotified_") + kReleaseChannel, "");
    if (!manual && ParseUpdateVersion(notified, notifiedNumber) && remoteVersion <= notifiedNumber) {
        status("notified","可更新至 v" + remoteVer + "，点击「立即检查更新」查看");
        return;
    }
    Json ev = Json::Obj();
    ev.SetS("type", "update_available");
    ev.SetB("manual", manual);
    ev.SetS("currentVersion", kAppVersion);
    ev.SetS("version", remoteVer);
    ev.SetS("releaseDate", j.Str("releaseDate", ""));
    ev.SetS("title", j.Str("title", "发现新版本 v" + remoteVer));
    ev.Set("notes", j.Get("notes") && j.Get("notes")->isArr() ? *j.Get("notes") : Json::Arr());
    offeredUrl_ = dlUrl; offeredVersion_ = remoteVer; offeredSha_ = sha;
    ev.SetS("downloadUrl", dlUrl);
    ev.SetS("fileSize", package.Str("fileSize", ""));
    ev.SetS("sha256", sha);
    PostEvent(ev);
#endif
}

// Only a mounted dialog counts as a reminder. A background fetch in the
// tray and a destroyed WebView must not consume a version's first prompt.
void App::HandleUpdateDialog(const Json& msg) {
    if (offeredVersion_.empty() || msg.Str("version", "") != offeredVersion_) return;
    updateDialogOpen_ = msg.Bool("open", false);
    if (!updateDialogOpen_) return;
    const auto key = std::string("updateNotified_") + kReleaseChannel;
    uint64_t shown = 0, previous = 0;
    if (!ParseUpdateVersion(offeredVersion_, shown)) return;
    if (ParseUpdateVersion(settings_.Str(key, ""), previous) && previous >= shown) return;
    settings_.SetS(key, offeredVersion_);
    if (!SaveSettings()) LogSummary("update reminder not saved");
}

// Only the UI thread replaces the job. A cancelled worker can still be waiting
// in WinHTTP, but cannot send events, launch an installer or touch a closed App.
struct PendingUpdate {
    std::mutex gate;
    std::atomic<bool> cancelled{false};
    std::wstring file;
    HANDLE seal=INVALID_HANDLE_VALUE;
    bool verified=false;
    bool launched=false;
    ~PendingUpdate() {
        if (seal!=INVALID_HANDLE_VALUE) CloseHandle(seal);
        if (!launched && !file.empty()) DeleteFileW(file.c_str());
    }
};

void App::CancelUpdate(bool notify) {
    auto job=std::move(pendingUpdate_);
    if (job) {
        std::lock_guard lock(job->gate);
        job->cancelled.store(true);
        updateDownloading_.store(false);
    }
    if (notify) {
        Json ev=Json::Obj();
        ev.SetS("type","update_cancelled");
        PostEvent(ev);
    }
}

#ifndef PAPA_STORE
void App::InstallVerifiedUpdate() {
    auto job=pendingUpdate_;
    if (!job || shuttingDown_.load()) return;
    std::lock_guard lock(job->gate);
    if (!job->verified || job->cancelled.load() || job->launched || job->seal==INVALID_HANDLE_VALUE) return;
    std::wstring upgradeArgs = L"--upgrade --dir \"" + W(ExeDir()) + L"\"";
    const auto launch = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", job->file.c_str(), upgradeArgs.c_str(), nullptr, SW_SHOWNORMAL));
    Json ev=Json::Obj();
    if (launch<=32) {
        ev.SetS("type","update_error");
        ev.SetS("error","无法启动安装程序，请重试或前往官网下载（错误码 "+std::to_string(launch)+"）");
    } else {
        job->launched=true;
        ev.SetS("type","update_ready");
    }
    pendingUpdate_.reset();
    updateDownloading_.store(false);
    PostEvent(ev);
}


void App::HandleDownloadUpdate(const Json& msg) {
    if (updateDownloading_.exchange(true)) {
        SendToast("更新安装包正在下载中…", "info");
        return;
    }
    std::string url = Trim(msg.Str("downloadUrl", ""));
    std::string ver = SafeSlug(msg.Str("version", "latest"), "latest");
    std::string expectedSha = Lower(Trim(msg.Str("sha256", "")));
    const bool approved = kReleaseChannel[0] && !offeredUrl_.empty() && url == offeredUrl_
        && expectedSha == offeredSha_ && msg.Str("version", "") == offeredVersion_;
    if (!approved || updateCheck_ || !AppPackageUrl(url,expectedSha)) {
        updateDownloading_.store(false);
        Json ev = Json::Obj();
        ev.SetS("type", "update_error");
        ev.SetS("error", "更新信息已过期或不匹配，请重新检查更新");
        PostEvent(ev);
        SendToast("下载信息不匹配，请重新检查更新", "error");
        return;
    }
    if (!IsValidSha256Hex(expectedSha)) {
        updateDownloading_.store(false);
        Json ev = Json::Obj();
        ev.SetS("type", "update_error");
        ev.SetS("error", "更新清单缺少合法的 64 位 SHA-256 校验值，已拒绝安装");
        PostEvent(ev);
        SendToast("缺少合法 SHA-256 校验值，已拒绝下载", "error");
        return;
    }
    auto job=std::make_shared<PendingUpdate>();
    pendingUpdate_=job;
    try {
        std::thread([this, job, url, ver, expectedSha]() {
            const auto error=[&](const std::string& message) {
                std::lock_guard lock(job->gate);
                if (job->cancelled.load()) return;
                Json ev=Json::Obj();
                ev.SetS("type","update_error");
                ev.SetS("error",message.empty()?"下载失败，请重试或前往官网下载":message);
                updateDownloading_.store(false);
                PostEvent(ev);
            };
            try {
                wchar_t tmpDir[MAX_PATH*2]{};
                const auto n=GetTempPathW(MAX_PATH*2,tmpDir);
                if (!n || n>=MAX_PATH*2) { error("无法打开临时目录"); return; }
                const std::string dest=JoinPath(U(tmpDir),"PapaWallpaper-Setup-"+ver+"-"+
                    std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64())+".exe");
                auto path=W(dest);
                ULONGLONG lastEmit=0, sampleAt=GetTickCount64();
                long long sampleBytes=0;
                double speed=0;
                const auto progress=[&](long long done, long long total, int lanes) {
                    const auto tick=GetTickCount64();
                    if (done && done!=total && tick-lastEmit<180) return;
                    lastEmit=tick;
                    if (tick-sampleAt>=850) {
                        speed=(done-sampleBytes)*1000.0/(tick-sampleAt);
                        sampleAt=tick;
                        sampleBytes=done;
                    }
                    Json ev=Json::Obj();
                    ev.SetS("type","update_progress");
                    ev.SetN("lanes",lanes);
                    ev.SetN("bytesPerSecond",speed);
                    ev.SetS("version",ver);
                    ev.SetN("done",double(done));
                    ev.SetN("total",double(total));
                    std::lock_guard lock(job->gate);
                    if (!job->cancelled.load()) PostEvent(ev);
                };
                std::string err;
                if (!updates::Download(url,path,kSourceUA,job->cancelled,progress,err)) {
                    error(err); return;
                }
                job->file=std::move(path);
                if (job->cancelled.load()) return;
                // Keep the verified file read-only and pinned through the explicit
                // install action. No file path is ever accepted from the WebView.
                job->seal=CreateFileW(job->file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
                                      OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
                if (job->seal==INVALID_HANDLE_VALUE || Lower(ComputeFileSha256Hex(dest))!=expectedSha) {
                    if (job->seal!=INVALID_HANDLE_VALUE) {
                        CloseHandle(job->seal);
                        job->seal=INVALID_HANDLE_VALUE;
                    }
                    if (DeleteFileW(job->file.c_str())) job->file.clear();
                    error("安装包校验失败，已停止安装。请重新检查更新或前往官网下载。");
                    return;
                }
                std::lock_guard lock(job->gate);
                if (job->cancelled.load()) return;
                job->verified=true;
                Json ev=Json::Obj();
                ev.SetS("type","update_verified");
                PostEvent(ev);
            } catch (...) { error("下载更新失败，请重试或前往官网下载"); }
        }).detach();
    } catch (...) {
        pendingUpdate_.reset();
        updateDownloading_.store(false);
        Json ev=Json::Obj();
        ev.SetS("type","update_error");
        ev.SetS("error","无法启动下载，请前往官网下载");
        PostEvent(ev);
    }
}



#endif
void App::HandleSkipUpdateVersion(const Json& msg) {
    std::string ver = Trim(msg.Str("version", ""));
    if (ver.empty()) return;
    {
        std::lock_guard<std::mutex> g(mu_);
        settings_.SetS("skippedVersion", ver);
    }
    SaveSettings();
    EmitSettings();
    SendToast("已跳过版本 v" + ver + " 的自动提醒", "info");
}

} // namespace cc
