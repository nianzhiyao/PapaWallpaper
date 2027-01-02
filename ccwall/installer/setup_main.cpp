// 爬爬壁纸商业画廊风左右分栏单文件安装与卸载程序（760x468）
// 支持：WebView2 优先加载（自动提取内置 WebView2Loader.dll）+ 同款左右分栏 GDI+ 高质感自绘兜底
// 支持：目标进程精准退出 + 文件占用 6 次重试、--upgrade 覆盖升级、--uninstall 规范卸载、--silent-install 静默自测

#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <objbase.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <wrl/event.h>
#include <wrl/client.h>
#include <WebView2.h>
#include <zlib.h>
#include <winver.h>
#include <propsys.h>
#include <propkey.h>
#include <taskschd.h>
#pragma comment(lib, "taskschd.lib")
#pragma comment(lib, "version.lib")

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "json.hpp"
#include "installer_assets.hpp"
#ifndef PAPA_OFFICIAL_BUILD
#include "community_icon.hpp"
#endif
#include "installer_policy.hpp"
#include "payload_layout.hpp"
#include <wintrust.h>
#include <softpub.h>
#pragma comment(lib, "wintrust.lib")
#ifdef PAPA_OFFICIAL_BUILD
#include "crypto.hpp"
#pragma comment(lib, "bcrypt.lib")
#endif

using namespace Gdiplus;
using Microsoft::WRL::Callback;
using cc::Json;

namespace {

#ifndef CCWALL_VER_FULL
#define CCWALL_VER_FULL "0.1.0"
#endif
#define CCWALL_WIDEN2(x) L##x
#define CCWALL_WIDEN(x) CCWALL_WIDEN2(x)

#ifdef PAPA_OFFICIAL_BUILD
constexpr const char* kEditionKey = "public";
constexpr const wchar_t* kBrandLine = L"原生低占 · 让桌面真正活起来";
static const std::string& SetupBrandIcon() { return cc_setup_assets::IconPngBase64(); }
#else
constexpr const char* kEditionKey = "community";
constexpr const wchar_t* kBrandLine = L"社区构建 · 非官方版本";
static const std::string& SetupBrandIcon() { return CommunityIconPng(); }
#endif
#if defined(PAPA_BETA_UPDATES)
constexpr const char* kChannelLabel = " 公测版";
constexpr const wchar_t* kChannelLabelW = L" 公测版";
#elif defined(PAPA_DEV_UPDATES)
constexpr const char* kChannelLabel = " 内测版";
constexpr const wchar_t* kChannelLabelW = L" 内测版";
#elif defined(PAPA_OFFICIAL_BUILD)
constexpr const char* kChannelLabel = " 正式版";
constexpr const wchar_t* kChannelLabelW = L" 正式版";
#else
constexpr const char* kChannelLabel = "";
constexpr const wchar_t* kChannelLabelW = L"";
#endif
constexpr const char* kVersion = CCWALL_VER_FULL;
constexpr const wchar_t* kVersionW = CCWALL_WIDEN(CCWALL_VER_FULL);
#ifdef PAPA_OFFICIAL_BUILD
constexpr const wchar_t* kAppNameW = L"爬爬壁纸";
constexpr const char* kAppNameUtf8 = "爬爬壁纸";
constexpr const wchar_t* kBrandTitleW = L"爬爬壁纸";
constexpr const char* kBrandTitleUtf8 = "爬爬壁纸";
constexpr const wchar_t* kExeNameW = L"爬爬壁纸.exe";
constexpr const wchar_t* kDefaultFolderNameW = L"爬爬壁纸";
constexpr const wchar_t* kDataFolderNameW = L"CrawlWallpaper";
constexpr const wchar_t* kMainClassW = L"CrawlWallpaperPublicMain";
constexpr const wchar_t* kUninstallRegKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CrawlWallpaper";
constexpr const wchar_t* kRunValueName = L"CrawlWallpaper";
constexpr const wchar_t* kAppUserModelId = L"CrawlWallpaper.Public.App.V1";
#else
constexpr const wchar_t* kAppNameW = L"云窗桌面";
constexpr const char* kAppNameUtf8 = "云窗桌面";
constexpr const wchar_t* kBrandTitleW = L"云窗桌面";
constexpr const char* kBrandTitleUtf8 = "云窗桌面";
constexpr const wchar_t* kExeNameW = L"云窗桌面.exe";
constexpr const wchar_t* kDefaultFolderNameW = L"云窗桌面";
constexpr const wchar_t* kDataFolderNameW = L"LocalCanvas";
constexpr const wchar_t* kMainClassW = L"LocalCanvasPublicMain";
constexpr const wchar_t* kUninstallRegKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LocalCanvas";
constexpr const wchar_t* kRunValueName = L"LocalCanvas";
constexpr const wchar_t* kAppUserModelId = L"LocalCanvas.Public.App.V1";
#endif
constexpr const wchar_t* kOppositeExe = L"爬爬壁纸自用版.exe";
constexpr const wchar_t* kOppositeRegKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CrawlWallpaperPersonal";
#ifdef PAPA_OFFICIAL_BUILD
constexpr const wchar_t* kTaskNameW = L"CrawlWallpaperAutostart";
constexpr const wchar_t* kShortcutNameW = L"爬爬壁纸.lnk";
constexpr const wchar_t* kStartMenuGroupW = L"爬爬壁纸";
constexpr const wchar_t* kUninstallShortcutNameW = L"卸载爬爬壁纸.lnk";
constexpr const wchar_t* kSetupWndClassW = L"PapaWallpaperPublicSetupWnd";
#else
constexpr const wchar_t* kTaskNameW = L"LocalCanvasAutostart";
constexpr const wchar_t* kShortcutNameW = L"云窗桌面.lnk";
constexpr const wchar_t* kStartMenuGroupW = L"云窗桌面";
constexpr const wchar_t* kUninstallShortcutNameW = L"卸载云窗桌面.lnk";
constexpr const wchar_t* kSetupWndClassW = L"LocalCanvasSetupWnd";
#endif

constexpr const wchar_t* kRunRegKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

constexpr UINT WM_APP_QUIT_TARGET = WM_APP + 4;
constexpr UINT WM_SETUP_PROGRESS = WM_APP + 101;
constexpr UINT WM_SETUP_DONE = WM_APP + 102;
constexpr UINT WM_SETUP_UNINSTALL_DONE = WM_APP + 103;
constexpr UINT WM_SETUP_WEBVIEW_FALLBACK = WM_APP + 104;

struct ZipEntry {
    std::string nameUtf8;
    uint16_t method = 0;
    uint16_t flags = 0;
    uint32_t crc32 = 0;
    uint32_t compSize = 0;
    uint32_t uncompSize = 0;
    uint32_t localHeaderOffset = 0;
    uint64_t dataOffset = 0;
    bool isDir = false;
};

static std::wstring W(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

static std::string U(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), out.data(), n, nullptr, nullptr);
    return out;
}

#ifdef PAPA_OFFICIAL_BUILD
// Serve the original PNG from this module. Keep it out of NavigateToString's HTML.
static constexpr wchar_t kShafaUrl[] = L"https://setup-art.invalid/shafa.png";
static IStream* OpenShafaImage() {
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC rc = FindResourceW(module, MAKEINTRESOURCEW(211), RT_RCDATA);
    if (!rc) return nullptr;
    HGLOBAL image = LoadResource(module, rc);
    const BYTE* bytes = image ? static_cast<const BYTE*>(LockResource(image)) : nullptr;
    return bytes ? SHCreateMemStream(bytes, SizeofResource(module, rc)) : nullptr;
}
static HRESULT RegisterShafaImage(ICoreWebView2* view, ICoreWebView2Environment* env) {
    using Microsoft::WRL::ComPtr;
    HRESULT hr = view->AddWebResourceRequestedFilter(kShafaUrl, COREWEBVIEW2_WEB_RESOURCE_CONTEXT_IMAGE);
    if (FAILED(hr)) return hr;
    EventRegistrationToken token{};
    return view->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
        [environment = ComPtr<ICoreWebView2Environment>(env)](
            ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
            ComPtr<IStream> data;
            data.Attach(OpenShafaImage());
            ComPtr<ICoreWebView2WebResourceResponse> response;
            HRESULT result = environment->CreateWebResourceResponse(
                data.Get(), data ? 200 : 404, data ? L"OK" : L"Not Found",
                L"Content-Type: image/png\r\nCache-Control: no-store", response.GetAddressOf());
            return FAILED(result) ? result : args->put_Response(response.Get());
        }).Get(), &token);
}
static std::string SetupCover() { return U(kShafaUrl); }
#else
static std::string SetupCover() { return std::string("data:image/jpeg;base64,") + cc_setup_assets::BgJpegBase64(); }
#endif

static std::wstring LowerW(std::wstring s) {
    for (auto& c : s) c = towlower(c);
    return s;
}

static std::wstring SelfExePath() {
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return std::wstring(buf, n);
}

static std::wstring DirOf(const std::wstring& p) {
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"" : p.substr(0, pos);
}

static std::wstring JoinW(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (a.back() == L'\\' || a.back() == L'/') return a + b;
    return a + L"\\" + b;
}

static void EnsureDirsW(const std::wstring& dir) {
    if (dir.empty()) return;
    std::wstring cur;
    for (size_t i = 0; i < dir.size(); ++i) {
        wchar_t c = dir[i];
        cur.push_back(c == L'/' ? L'\\' : c);
        if (cur.back() == L'\\' && cur.size() > 3) {
            CreateDirectoryW(cur.c_str(), nullptr);
        }
    }
    if (cur.size() > 2) CreateDirectoryW(cur.c_str(), nullptr);
}

static uint64_t FreeSpaceBytesForPath(const std::wstring& path) {
    std::wstring root = path;
    if (root.size() >= 2 && root[1] == L':') {
        root = root.substr(0, 2) + L"\\";
    }
    ULARGE_INTEGER avail{}, total{}, freeB{};
    if (GetDiskFreeSpaceExW(root.c_str(), &avail, &total, &freeB)) {
        return avail.QuadPart;
    }
    return 0;
}

static std::string FormatBytesGb(uint64_t bytes) {
    double gb = (double)bytes / (1024.0 * 1024.0 * 1024.0);
    char buf[64];
    if (gb >= 100.0) snprintf(buf, sizeof(buf), "%.0f GB", gb);
    else if (gb >= 1.0) snprintf(buf, sizeof(buf), "%.1f GB", gb);
    else snprintf(buf, sizeof(buf), "%.0f MB", (double)bytes / (1024.0 * 1024.0));
    return buf;
}

static std::vector<uint8_t> DecodeBase64Bytes(const std::string& in) {
    std::vector<uint8_t> out;
    out.reserve((in.size() * 3) / 4);
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (c == '=' || c == '\r' || c == '\n' || c == ' ') continue;
        int d = -1;
        if (c >= 'A' && c <= 'Z') d = c - 'A';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
        else if (c >= '0' && c <= '9') d = c - '0' + 52;
        else if (c == '+') d = 62;
        else if (c == '/') d = 63;
        if (d < 0) continue;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0) {
            out.push_back((uint8_t)((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

static std::unique_ptr<Gdiplus::Image> LoadGdipImageFromBase64(const std::string& b64) {
    auto bytes = DecodeBase64Bytes(b64);
    if (bytes.empty()) return nullptr;
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
    if (!hg) return nullptr;
    void* p = GlobalLock(hg);
    if (!p) { GlobalFree(hg); return nullptr; }
    std::memcpy(p, bytes.data(), bytes.size());
    GlobalUnlock(hg);
    IStream* st = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hg, TRUE, &st)) || !st) {
        GlobalFree(hg);
        return nullptr;
    }
    std::unique_ptr<Gdiplus::Image> img(Gdiplus::Image::FromStream(st));
    st->Release();
    if (!img || img->GetLastStatus() != Ok) return nullptr;
    return img;
}

static std::wstring KnownFolderPath(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
        out = p;
        CoTaskMemFree(p);
    }
    return out;
}

static std::wstring CanonicalPathW(const std::wstring& p) {
    if (p.empty()) return L"";
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetFullPathNameW(p.c_str(), (DWORD)std::size(buf), buf, nullptr);
    if (n == 0 || n >= std::size(buf)) return L"";
    std::wstring out(buf, n);
    std::replace(out.begin(), out.end(), L'/', L'\\');
    while (out.size() > 3 && out.back() == L'\\') out.pop_back();
    return out;
}

static bool IsSafeZipRelPath(const std::string& raw, std::string& normalized) {
    normalized.clear();
    if (raw.empty() || raw.size() > 512) return false;
    if (raw.find(':') != std::string::npos) return false;
    std::string s = raw;
    std::replace(s.begin(), s.end(), '/', '\\');
    while (!s.empty() && s.front() == '\\') return false;
    size_t pos = 0;
    std::vector<std::string> parts;
    while (pos <= s.size()) {
        size_t next = s.find('\\', pos);
        std::string seg = (next == std::string::npos) ? s.substr(pos) : s.substr(pos, next - pos);
        if (seg == "..") return false;
        if (!seg.empty() && seg != ".") parts.push_back(seg);
        if (next == std::string::npos) break;
        pos = next + 1;
    }
    if (parts.empty()) return true;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) normalized.push_back('\\');
        normalized += parts[i];
    }
    return true;
}

static bool RunHiddenCmdW(const std::wstring& cmdLine, DWORD timeoutMs = 8000) {
    std::wstring cmd = cmdLine;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    DWORD w = WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD code = 1;
    if (w == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return w == WAIT_OBJECT_0 && code == 0;
}

static std::wstring ReadRegistryString(const wchar_t* key, const wchar_t* name);
static constexpr auto kLocationKey = L"Software\\PapaWallpaper\\InstallPaths";
static std::wstring KnownInstallLocation() {
    auto reg = ReadRegistryString(kUninstallRegKey,L"InstallLocation");
    if (!reg.empty()) return CanonicalPathW(reg);
    std::vector<std::wstring> locations = {ReadRegistryString(kLocationKey,kDataFolderNameW)};
    const auto run = ReadRegistryString(kRunRegKey,kRunValueName);
    if (run.starts_with(L"\"")) {
        auto end=run.find(L'"',1);
        if (end!=std::wstring::npos) locations.push_back(DirOf(run.substr(1,end-1)));
    }
    const auto local = KnownFolderPath(FOLDERID_LocalAppData);
    if (!local.empty()) locations.push_back(JoinW(JoinW(local,L"Programs"),kDefaultFolderNameW));
    for (wchar_t letter=L'C';letter<=L'Z';++letter) {
        std::wstring root = std::wstring(1,letter)+L":\\";
        if (GetDriveTypeW(root.c_str()) == DRIVE_FIXED) locations.push_back(JoinW(root,kDefaultFolderNameW));
    }
    for (const auto& loc : locations) {
        if (loc.empty()) continue;
        if (GetFileAttributesW(JoinW(loc,L"install_manifest.txt").c_str()) != INVALID_FILE_ATTRIBUTES &&
            (GetFileAttributesW(JoinW(loc,kExeNameW).c_str()) != INVALID_FILE_ATTRIBUTES ||
             GetFileAttributesW(JoinW(loc,L"Uninstall.exe").c_str()) != INVALID_FILE_ATTRIBUTES))
            return CanonicalPathW(loc);
    }
    return {};
}

static std::wstring SmartDefaultInstallDir() {
    const auto existing = KnownInstallLocation();
    if (!existing.empty()) return existing;

    constexpr uint64_t kMinBytes = 300ULL * 1024ULL * 1024ULL;
    auto tryDrive = [&](wchar_t letter) -> bool {
        wchar_t root[4] = { letter, L':', L'\\', L'\0' };
        if (GetDriveTypeW(root) != DRIVE_FIXED) return false;
        return FreeSpaceBytesForPath(root) > kMinBytes;
    };
    if (tryDrive(L'D')) return std::wstring(L"D:\\") + kDefaultFolderNameW;
    for (wchar_t d = L'E'; d <= L'Z'; ++d) {
        if (tryDrive(d)) return std::wstring(1, d) + L":\\" + kDefaultFolderNameW;
    }
    std::wstring localApp = KnownFolderPath(FOLDERID_LocalAppData);
    if (!localApp.empty()) {
        return JoinW(JoinW(localApp, L"Programs"), kDefaultFolderNameW);
    }
    return std::wstring(L"C:\\Users\\Public\\") + kDefaultFolderNameW;
}


static std::wstring ReadRegistryString(const wchar_t* key, const wchar_t* name) {
    wchar_t buf[2048]{};
    DWORD bytes=sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER,key,name,RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,
                     nullptr,buf,&bytes)!=ERROR_SUCCESS) return L"";
    return buf;
}
static std::optional<installer_policy::Version> ReadPEVersion(const std::wstring& exe) {
    DWORD dummy=0, bytes=GetFileVersionInfoSizeW(exe.c_str(),&dummy);
    if (!bytes) return std::nullopt;
    std::vector<uint8_t> buf(bytes);
    if (!GetFileVersionInfoW(exe.c_str(),0,bytes,buf.data())) return std::nullopt;
    VS_FIXEDFILEINFO* v=nullptr; UINT size=0;
    if (!VerQueryValueW(buf.data(),L"\\",(void**)&v,&size) || size<sizeof(*v) ||
        v->dwSignature!=VS_FFI_SIGNATURE) return std::nullopt;
    return installer_policy::Version{HIWORD(v->dwFileVersionMS),LOWORD(v->dwFileVersionMS),
                                     HIWORD(v->dwFileVersionLS),LOWORD(v->dwFileVersionLS)};
}
static bool CheckInstallVersion(const std::wstring& target, std::string& err, bool registerSystem=true,
                                const std::wstring& confirmedFrom={}) {
    using namespace installer_policy;
    auto candidate=ParseVersion(kVersionW);
    if (!candidate) { err="安装包版本号无法识别，已取消安装。"; return false; }
    const auto targetLow=LowerW(CanonicalPathW(target));
    const auto opposite=LowerW(CanonicalPathW(ReadRegistryString(kOppositeRegKey,L"InstallLocation")));
    const bool oppositeTarget=(!opposite.empty() && targetLow==opposite) ||
        GetFileAttributesW(JoinW(target,kOppositeExe).c_str())!=INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(JoinW(target, wcscmp(kAppNameW, L"爬爬壁纸")==0 ?
            L"云窗桌面.exe" : L"爬爬壁纸.exe").c_str())!=INVALID_FILE_ATTRIBUTES;
    const auto registered=registerSystem?KnownInstallLocation():L"";
    const auto registeredLow=LowerW(CanonicalPathW(registered));
    const auto regText=registerSystem?ReadRegistryString(kUninstallRegKey,L"DisplayVersion"):L"";
    const auto regVersion=ParseVersion(regText);
    // A missing entry is normal on first install. A present, malformed version is not.
    std::vector<std::optional<Version>> versions;
    if (!regText.empty() && !regVersion) versions.push_back(std::nullopt);
    for (const auto& dir : {target, registered}) {
        if (dir.empty()) continue;
        auto exe=JoinW(dir,kExeNameW);
        const bool ownMain=GetFileAttributesW(exe.c_str())!=INVALID_FILE_ATTRIBUTES;
        if (ownMain) versions.push_back(ReadPEVersion(exe));
        if (ownMain || (!registeredLow.empty() &&
                        LowerW(CanonicalPathW(dir))==registeredLow)) {
            const auto uninst=JoinW(dir,L"Uninstall.exe");
            if (GetFileAttributesW(uninst.c_str())!=INVALID_FILE_ATTRIBUTES)
                versions.push_back(ReadPEVersion(uninst));
        }
    }
    switch (CheckVersions(*candidate,regVersion,versions,oppositeTarget)) {
        case VersionDecision::opposite:
            err="此目录已有其他版本，请为当前版本指定独立目录。"; return false;
        case VersionDecision::downgrade:
            err="已安装较新版本，旧安装包不能降级覆盖。请使用当前或更新的同版安装包。"; return false;
        case VersionDecision::unknown:
            err="无法识别现有安装的版本信息，请检查安装目录、主程序和卸载程序。"; return false;
        case VersionDecision::allowed: break;
    }
    // Re-check the exact source after acquiring the installation mutex.
    if (!confirmedFrom.empty()) {
        if (registeredLow.empty() || registeredLow != LowerW(CanonicalPathW(confirmedFrom)) ||
            registeredLow.size() <= 3 || registeredLow == targetLow || registeredLow == opposite ||
            registeredLow.starts_with(targetLow+L"\\") || targetLow.starts_with(registeredLow+L"\\") ||
            GetFileAttributesW(JoinW(target,L"install_manifest.txt").c_str()) != INVALID_FILE_ATTRIBUTES ||
            GetFileAttributesW(JoinW(registered,kOppositeExe).c_str()) != INVALID_FILE_ATTRIBUTES ||
            GetFileAttributesW(JoinW(registered,L"install_manifest.txt").c_str()) == INVALID_FILE_ATTRIBUTES ||
            !ReadPEVersion(JoinW(registered,kExeNameW)) || !ReadPEVersion(JoinW(registered,L"Uninstall.exe"))) {
            err="原安装不完整、位置已变化，或两个目录重叠。请先修复原安装，再选独立的新目录。";
            return false;
        }
    } else if (!registeredLow.empty() && registeredLow!=targetLow) {
        err="检测到旧安装，自动更新须沿用原目录。若要迁移，请手动运行安装程序。原目录："+U(registered);
        return false;
    }
    // Do not overwrite an isolated uninstaller belonging to an unknown program or edition.
    auto uninst=JoinW(target,L"Uninstall.exe");
    if (GetFileAttributesW(uninst.c_str())!=INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW(JoinW(target,kExeNameW).c_str())==INVALID_FILE_ATTRIBUTES &&
        (registeredLow.empty() || registeredLow!=targetLow)) {
        err="目标目录含其他卸载程序，请选择本版的独立目录。"; return false;
    }
    return true;
}

// ------------------------------------------------------------ Embedded ZIP Reader

static bool VerifySignedPackage(const std::wstring& path) {
    WINTRUST_FILE_INFO info{};
    info.cbStruct = sizeof(info);
    info.pcwszFilePath = path.c_str();
    WINTRUST_DATA trust{};
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &info;
    trust.dwStateAction = WTD_STATEACTION_VERIFY;
    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG result = WinVerifyTrust(nullptr, &policy, &trust);
    trust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &policy, &trust);
    return result == ERROR_SUCCESS;
}

class EmbeddedZip {
public:
    bool OpenSelf(std::string& err) { return Open(SelfExePath(), err); }

    bool Open(const std::wstring& path, std::string& err) {
        file_.open(path, std::ios::binary);
        if (!file_) { err = "无法读取安装包自身文件"; return false; }
        file_.seekg(0, std::ios::end);
        const std::streamoff length = file_.tellg();
        payload_layout::Image image{};
        payload_layout::Footer ft{};
        if (length <= 0 || !payload_layout::ReadImage(file_, length, image) ||
            !payload_layout::ReadFooter(file_, image, ft)) {
            err = "安装包格式或尾部校验失败，请重新下载完整安装包";
            return false;
        }
        if (image.hasCertificate && !VerifySignedPackage(path)) {
            err = "Windows 无法验证安装包数字签名，已停止安装";
            return false;
        }
        uninstallerSize_ = payload_layout::UninstallerSize(image, length);
        payloadOffset_ = ft.offset;
        payloadSize_ = ft.size;
        return ParseCentralDir(err);
    }

    uint64_t UninstallerSize() const { return uninstallerSize_; }
    const std::vector<ZipEntry>& Entries() const { return entries_; }

    bool ExtractEntryToBuffer(const ZipEntry& e, std::vector<uint8_t>& out, std::string& err) {
        if (e.dataOffset > directoryOffset_ || e.compSize > directoryOffset_ - e.dataOffset) {
            err = "ZIP 压缩数据越界"; return false;
        }
        const auto dataPos = payloadOffset_ + e.dataOffset;
        file_.seekg((std::streamoff)dataPos, std::ios::beg);

        std::vector<uint8_t> comp(e.compSize);
        if (e.compSize > 0) {
            file_.read(reinterpret_cast<char*>(comp.data()), e.compSize);
            if (!file_) { err = "读取压缩数据失败"; return false; }
        }
        out.resize(e.uncompSize);
        if (e.method == 0) {
            if (e.compSize != e.uncompSize) { err = "ZIP Store 大小不匹配"; return false; }
            if (e.uncompSize > 0) std::memcpy(out.data(), comp.data(), e.uncompSize);
        } else if (e.method == 8) {
            z_stream zs{};
            if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) { err = "zlib 初始化失败"; return false; }
            zs.next_in = comp.data();
            zs.avail_in = (uInt)comp.size();
            uint8_t empty{};
            zs.next_out = out.empty() ? &empty : out.data();
            zs.avail_out = out.empty() ? 1u : (uInt)out.size();
            int ret = inflate(&zs, Z_FINISH);
            inflateEnd(&zs);
            if (ret != Z_STREAM_END || zs.total_out != e.uncompSize || zs.total_in != e.compSize) {
                err = "zlib 解压失败: " + e.nameUtf8;
                return false;
            }
        } else {
            err = "不支持的压缩算法";
            return false;
        }
        {
            uLong crc = ::crc32(0L, Z_NULL, 0);
            crc = ::crc32(crc, out.data(), (uInt)out.size());
            if ((uint32_t)crc != e.crc32) {
                err = "文件 CRC32 校验失败: " + e.nameUtf8;
                return false;
            }
        }
        return true;
    }

    bool ExtractSingleNamed(const std::string& targetNameLower, const std::wstring& destPath) {
        for (const auto& e : entries_) {
            std::string low = e.nameUtf8;
            for (char& c : low) { if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c == '\\') c = '/'; }
            bool match = (low == targetNameLower) ||
                         (low.size() > targetNameLower.size() &&
                          low.compare(low.size() - targetNameLower.size(), targetNameLower.size(), targetNameLower) == 0 &&
                          low[low.size() - targetNameLower.size() - 1] == '/');
            if (match) {
                std::vector<uint8_t> buf;
                std::string err;
                if (!ExtractEntryToBuffer(e, buf, err)) return false;
                EnsureDirsW(DirOf(destPath));
                std::ofstream out(destPath, std::ios::binary | std::ios::trunc);
                if (!out) return false;
                if (!buf.empty()) out.write(reinterpret_cast<const char*>(buf.data()), buf.size());
                return out.good();
            }
        }
        return false;
    }

private:
    static uint16_t ReadU16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
    static uint32_t ReadU32(const uint8_t* p) {
        return (uint32_t)(p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
    }

    bool ParseCentralDir(std::string& err) {
        // tools/pack.py emits single-disk ZIP32 with no archive comment.
        uint8_t eocd[22]{};
        if (!payload_layout::Read(file_, payloadOffset_ + payloadSize_ - sizeof(eocd), eocd) ||
            ReadU32(eocd) != 0x06054b50u) { err = "ZIP 目录尾损坏"; return false; }
        uint16_t totalEntries = ReadU16(eocd + 10);
        uint32_t cdSize = ReadU32(eocd + 12);
        uint32_t cdOffset = ReadU32(eocd + 16);
        if (!totalEntries || ReadU16(eocd + 4) || ReadU16(eocd + 6) || ReadU16(eocd + 8) != totalEntries ||
            ReadU16(eocd + 20) || uint64_t(cdOffset) + cdSize != payloadSize_ - sizeof(eocd) ||
            cdSize < 46u * totalEntries) { err = "ZIP 目录偏移或数量错误"; return false; }
        directoryOffset_ = cdOffset;

        std::vector<uint8_t> cd(cdSize);
        file_.seekg((std::streamoff)(payloadOffset_ + cdOffset), std::ios::beg);
        file_.read(reinterpret_cast<char*>(cd.data()), cdSize);
        if (!file_) { err = "读取 ZIP 中央目录失败"; return false; }

        entries_.clear();
        size_t pos = 0;
        uint64_t nextLocal = 0;
        for (uint16_t i = 0; i < totalEntries && cd.size() - pos >= 46; ++i) {
            const uint8_t* p = cd.data() + pos;
            if (ReadU32(p) != 0x02014b50u) break;
            ZipEntry e;
            e.flags = ReadU16(p + 8);
            e.method = ReadU16(p + 10);
            e.crc32 = ReadU32(p + 16);
            e.compSize = ReadU32(p + 20);
            e.uncompSize = ReadU32(p + 24);
            uint16_t nameLen = ReadU16(p + 28);
            uint16_t extraLen = ReadU16(p + 30);
            uint16_t commentLen = ReadU16(p + 32);
            e.localHeaderOffset = ReadU32(p + 42);
            if (!nameLen || 46u + nameLen + extraLen + commentLen > cd.size() - pos ||
                (e.flags & ~0x0800u) || (e.method != 0 && e.method != 8) ||
                e.localHeaderOffset != nextLocal || nextLocal + 30 + nameLen + e.compSize > cdOffset) break;
            e.nameUtf8.assign(reinterpret_cast<const char*>(p + 46), nameLen);
            uint8_t lh[30]{};
            if (!payload_layout::Read(file_, payloadOffset_ + nextLocal, lh) ||
                ReadU32(lh) != 0x04034b50u || ReadU16(lh + 26) != nameLen ||
                ReadU16(lh + 6) != e.flags || ReadU16(lh + 8) != e.method ||
                ReadU32(lh + 14) != e.crc32 || ReadU32(lh + 18) != e.compSize || ReadU32(lh + 22) != e.uncompSize) break;
            std::string localName(nameLen, '\0');
            if (!file_.read(localName.data(), nameLen) || localName != e.nameUtf8) break;
            nextLocal += 30 + nameLen + ReadU16(lh + 28) + e.compSize;
            e.dataOffset = nextLocal - e.compSize;
            if (nextLocal > cdOffset) break;
            e.isDir = !e.nameUtf8.empty() && (e.nameUtf8.back() == '/' || e.nameUtf8.back() == '\\');
            entries_.push_back(std::move(e));
            pos += 46 + nameLen + extraLen + commentLen;
        }
        if (entries_.size() != totalEntries || pos != cd.size() || nextLocal != cdOffset) {
            err = "ZIP 中央目录不完整"; return false;
        }
        return true;
    }

    std::ifstream file_;
    uint64_t uninstallerSize_ = 0;
    uint64_t directoryOffset_ = 0;
    uint64_t payloadOffset_ = 0;
    uint64_t payloadSize_ = 0;
    std::vector<ZipEntry> entries_;
};

// ------------------------------------------------------------ System Integration

static std::wstring QueryProcessImagePathLow(DWORD pid) {
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return L"";
    wchar_t buf[MAX_PATH * 4]{};
    DWORD len = (DWORD)std::size(buf);
    std::wstring out;
    if (QueryFullProcessImageNameW(hp, 0, buf, &len) && len > 0) {
        out.assign(buf, len);
        std::replace(out.begin(), out.end(), L'/', L'\\');
        out = LowerW(out);
    }
    CloseHandle(hp);
    return out;
}

// 精准识别并关闭「目标安装目录对应当前版本」的运行中实例，绝不误杀另一个共存版本！
static void GracefulStopRunningApp(const std::wstring& targetInstallDir) {
    const DWORD selfPid = GetCurrentProcessId();
    std::wstring dirPrefix = targetInstallDir;
    std::replace(dirPrefix.begin(), dirPrefix.end(), L'/', L'\\');
    while (!dirPrefix.empty() && dirPrefix.back() == L'\\') dirPrefix.pop_back();
    if (!dirPrefix.empty()) dirPrefix.push_back(L'\\');
    dirPrefix = LowerW(dirPrefix);

    auto matchesTarget = [&](DWORD pid) {
        const auto path = QueryProcessImagePathLow(pid);
        return !dirPrefix.empty() && path.size() > dirPrefix.size() && path.compare(0, dirPrefix.size(), dirPrefix) == 0 &&
               path.find(L'\\', dirPrefix.size()) == std::wstring::npos;
    };
    auto collectTargetPids = [&]() {
        std::vector<DWORD> pids;
        // 1. 仅按当前版本专属窗口类匹配
        HWND hw = FindWindowW(kMainClassW, nullptr);
        if (hw) {
            DWORD wpid = 0;
            GetWindowThreadProcessId(hw, &wpid);
            if (wpid && wpid != selfPid && matchesTarget(wpid)) pids.push_back(wpid);
        }
        // 2. 先按当前版本可执行文件名过滤，仅对本版本候选进程再校验镜像路径（绝不探测系统/安全软件进程，也不误杀另一共存版本）
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe{};
            pe.dwSize = sizeof(pe);
            if (Process32FirstW(snap, &pe)) {
                do {
                    if (pe.th32ProcessID == selfPid || pe.th32ProcessID == 0) continue;
                    bool isEditionExe = (_wcsicmp(pe.szExeFile, kExeNameW) == 0);
                    bool isGenericCandidate = (_wcsicmp(pe.szExeFile, L"ccwall.exe") == 0) ||
                                              (_wcsicmp(pe.szExeFile, L"CrawlWallpaper.exe") == 0);
                    if (!isEditionExe && !isGenericCandidate) continue;

                    if (matchesTarget(pe.th32ProcessID)) {
                        if (std::find(pids.begin(), pids.end(), pe.th32ProcessID) == pids.end()) {
                            pids.push_back(pe.th32ProcessID);
                        }
                    }
                } while (Process32NextW(snap, &pe));
            }
            CloseHandle(snap);
        }
        return pids;
    };

    // 发送 WM_APP_QUIT（真正退出，避免 CloseToTray 仅隐藏窗口），兼容旧版窗口再发 WM_CLOSE
    HWND hMain = FindWindowW(kMainClassW, nullptr);
    DWORD mainPid = 0;
    if (hMain) GetWindowThreadProcessId(hMain, &mainPid);
    if (mainPid && matchesTarget(mainPid)) {
        PostMessageW(hMain, WM_APP_QUIT_TARGET, 0, 0);
        PostMessageW(hMain, WM_CLOSE, 0, 0);
    }
    // 公开版覆盖旧版本（v19 及以前使用 CrawlWallpaperMain）时，仅当其镜像不是自用版才请求退出
    HWND hLegacy = wcscmp(kAppNameW, L"爬爬壁纸") == 0 ? FindWindowW(L"CrawlWallpaperMain", nullptr) : nullptr;
    if (hLegacy) {
        DWORD lpid = 0;
        GetWindowThreadProcessId(hLegacy, &lpid);
        std::wstring lpath = lpid ? QueryProcessImagePathLow(lpid) : L"";
        if (lpath.find(L"爬爬壁纸自用版") == std::wstring::npos &&
            matchesTarget(lpid)) {
            PostMessageW(hLegacy, WM_APP_QUIT_TARGET, 0, 0);
            PostMessageW(hLegacy, WM_CLOSE, 0, 0);
        }
    }

    // 等待目标进程真正退出（最长 3 秒）
    for (int wait = 0; wait < 12; ++wait) {
        if (collectTargetPids().empty()) return;
        Sleep(250);
    }
    // 仍驻留时仅温和终止目标版本进程
    for (DWORD pid : collectTargetPids()) {
        HANDLE hp = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (hp) {
            TerminateProcess(hp, 0);
            WaitForSingleObject(hp, 1500);
            CloseHandle(hp);
        }
    }
    // 额外等待目标安装目录下的 msedgewebview2.exe 子进程释放文件句柄（最长 3 秒）
    std::wstring dirLow = LowerW(CanonicalPathW(targetInstallDir));
    if (!dirLow.empty() && dirLow.back() != L'\\') dirLow.push_back(L'\\');
    const ULONGLONG waitDeadline = GetTickCount64() + 3000;
    while (!dirLow.empty() && GetTickCount64() < waitDeadline) {
        bool anyChildAlive = false;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe{};
            pe.dwSize = sizeof(pe);
            if (Process32FirstW(snap, &pe)) {
                do {
                    std::wstring exe = LowerW(pe.szExeFile);
                    if (exe != L"msedgewebview2.exe") continue;
                    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                    if (!hp) continue;
                    wchar_t pbuf[MAX_PATH * 2]{};
                    DWORD psz = (DWORD)std::size(pbuf);
                    if (QueryFullProcessImageNameW(hp, 0, pbuf, &psz)) {
                        std::wstring fullLow = LowerW(CanonicalPathW(pbuf));
                        if (fullLow.size() > dirLow.size() && fullLow.compare(0, dirLow.size(), dirLow) == 0) {
                            anyChildAlive = true;
                        }
                    }
                    CloseHandle(hp);
                } while (Process32NextW(snap, &pe));
            }
            CloseHandle(snap);
        }
        if (!anyChildAlive) break;
        Sleep(200);
    }
    Sleep(150);
}

static bool CreateShortcut(const std::wstring& lnkPath, const std::wstring& targetExe,
                           const std::wstring& workDir, const std::wstring& desc, bool appLink=false) {
    EnsureDirsW(DirOf(lnkPath));
    IShellLinkW* psl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&psl)))
        return false;
    bool ok=SUCCEEDED(psl->SetPath(targetExe.c_str())) &&
            SUCCEEDED(psl->SetWorkingDirectory(workDir.c_str())) &&
            SUCCEEDED(psl->SetDescription(desc.c_str())) &&
            SUCCEEDED(psl->SetIconLocation(targetExe.c_str(), 0));
    if (ok && appLink) {
        IPropertyStore* props=nullptr;
        ok=SUCCEEDED(psl->QueryInterface(IID_PPV_ARGS(&props)));
        if (ok) {
            PROPVARIANT id{};
            id.vt=VT_LPWSTR;
            id.pwszVal=const_cast<wchar_t*>(kAppUserModelId);
            ok=SUCCEEDED(props->SetValue(PKEY_AppUserModel_ID,id)) && SUCCEEDED(props->Commit());
            props->Release();
        }
    }
    IPersistFile* save=nullptr;
    if (ok) {
        ok=SUCCEEDED(psl->QueryInterface(IID_IPersistFile,(void**)&save));
        if (ok) {
            ok=SUCCEEDED(save->Save(lnkPath.c_str(),TRUE));
            save->Release();
        }
    }
    psl->Release();
    return ok && GetFileAttributesW(lnkPath.c_str())!=INVALID_FILE_ATTRIBUTES;
}

static bool WriteRegistryString(HKEY hk, const wchar_t* name, const std::wstring& val) {
    return RegSetValueExW(hk,name,0,REG_SZ,(const BYTE*)val.c_str(),
                         (DWORD)((val.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}

static void WriteRegistryDword(HKEY hk, const wchar_t* name, DWORD val) {
    RegSetValueExW(hk, name, 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
}

static bool CopyUninstaller(const std::wstring& source, uint64_t bytes, const std::wstring& destExe) {
    std::ifstream in(source, std::ios::binary);
    if (!in) return false;
    HANDLE hf = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 6; ++attempt) {
        hf = CreateFileW(destExe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) break;
        DWORD gle = GetLastError();
        if (gle != ERROR_SHARING_VIOLATION && gle != ERROR_ACCESS_DENIED) break;
        Sleep(250);
    }
    if (hf == INVALID_HANDLE_VALUE) return false;
    std::vector<char> buf(65536);
    uint64_t rem = bytes;
    bool ok = true;
    while (rem > 0) {
        size_t chunk = (size_t)std::min<uint64_t>(buf.size(), rem);
        in.read(buf.data(), chunk);
        std::streamsize got = in.gcount();
        if (got <= 0) { ok = false; break; }
        DWORD wr = 0;
        if (!WriteFile(hf, buf.data(), (DWORD)got, &wr, nullptr) || wr != (DWORD)got) { ok = false; break; }
        rem -= (uint64_t)got;
    }
    if (!FlushFileBuffers(hf)) ok=false;
    if (!CloseHandle(hf)) ok=false;
    return ok && rem == 0;
}

static void DeleteTreeW(const std::wstring& dir, const std::wstring& skipFileLower = L"") {
    const auto attrs = GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(JoinW(dir, L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            // 安全防护：绝不穿越符号链接或目录联接点
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            std::wstring full = JoinW(dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                DeleteTreeW(full, skipFileLower);
                RemoveDirectoryW(full.c_str());
            } else {
                std::wstring low = LowerW(full);
                if (!skipFileLower.empty() && low == skipFileLower) continue;
                SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}


static std::wstring UserDataDir() {
    auto local=KnownFolderPath(FOLDERID_LocalAppData);
    return local.empty()?L"":JoinW(local,kDataFolderNameW);
}
static std::optional<bool> ReadPendingAutostart(const std::wstring& dir) {
    if (dir.empty()) return std::nullopt;
    std::ifstream f(JoinW(dir,L"installer_autostart.pending"),std::ios::binary);
    std::string v;
    if (f && std::getline(f,v)) {
        if (v=="1") return true;
        if (v=="0") return false;
    }
    return std::nullopt;
}
static Json ReadStartupSettings(const std::wstring& dir) {
    if (dir.empty()) return Json::Obj();
    std::ifstream f(JoinW(dir,L"settings.json"),std::ios::binary);
    if (!f) return Json::Obj();
    std::ostringstream buf;
    buf<<f.rdbuf();
    bool ok=false;
    Json j=Json::Parse(buf.str(),&ok);
    return ok && j.isObj()?j:Json::Obj();
}
constexpr const wchar_t* kStartupApprovedRun=L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
static bool WindowsStartupDisabled() {
    BYTE state[64]{}; DWORD size=sizeof(state);
    if (RegGetValueW(HKEY_CURRENT_USER,kStartupApprovedRun,kRunValueName,RRF_RT_REG_BINARY,
                     nullptr,state,&size)!=ERROR_SUCCESS || size<1) return false;
    return state[0]==3 || state[0]==7;
}
static bool DefaultAutostart() {
    auto dir=UserDataDir();
    auto pref=ReadPendingAutostart(dir);
    if (!pref.has_value()) {
        Json settings=ReadStartupSettings(dir);
        if (const Json* v=settings.Get("autostart"); v && v->type==Json::BOOL) pref=v->b;
    }
    const bool runDisabled=WindowsStartupDisabled() &&
        !ReadRegistryString(kRunRegKey,kRunValueName).empty();
    return installer_policy::DefaultAutostart(pref,runDisabled);
}
static bool SaveStartupChoice(const std::wstring& dir,bool enabled) {
    if (dir.empty()) return false;
    EnsureDirsW(dir);
    const auto path=JoinW(dir,L"installer_autostart.pending");
    const auto tmp=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    {
        std::ofstream f(tmp,std::ios::binary|std::ios::trunc);
        f<<(enabled?"1\n":"0\n");
        f.close();
        if (!f) { DeleteFileW(tmp.c_str()); return false; }
    }
    if (MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(tmp.c_str()); return false;
}
struct WindowsStartupBackend {
    std::wstring data;
    const std::wstring task=std::wstring(L"\"")+kTaskNameW+L"\"";
    const std::wstring query=L"schtasks.exe /Query /TN "+task;
    bool CreateDelayed(const std::wstring& exe) const {
        std::wstring create=L"schtasks.exe /Create /TN "+task+
            L" /TR \"\\\""+exe+L"\\\" --autostart --minimized\" /SC ONLOGON /DELAY 0000:08 /RL LIMITED /F";
        return RunHiddenCmdW(create,12000) && RunHiddenCmdW(query,6000);
    }
    bool RemoveDelayed() const {
        // A failed schtasks /Query could mean access denied, not absence. Use the
        // scheduler API to distinguish these cases before claiming startup is off.
        ITaskService* service=nullptr;
        if (FAILED(CoCreateInstance(CLSID_TaskScheduler,nullptr,CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&service)))) return false;
        VARIANT empty{}; VariantInit(&empty);
        HRESULT hr=service->Connect(empty,empty,empty,empty);
        ITaskFolder* folder=nullptr;
        if (SUCCEEDED(hr)) {
            BSTR path=SysAllocString(L"\\");
            hr=service->GetFolder(path,&folder);
            SysFreeString(path);
        }
        service->Release();
        if (FAILED(hr) || !folder) return false;
        BSTR name=SysAllocString(kTaskNameW);
        auto missing=[](HRESULT r) {
            return r==HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
                   r==HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
        };
        IRegisteredTask* existing=nullptr;
        hr=folder->GetTask(name,&existing);
        if (existing) existing->Release();
        bool ok=missing(hr);
        if (SUCCEEDED(hr) && SUCCEEDED(folder->DeleteTask(name,0))) {
            IRegisteredTask* after=nullptr;
            ok=missing(folder->GetTask(name,&after));
            if (after) after->Release();
        }
        SysFreeString(name);
        folder->Release();
        return ok;
    }
    bool SetRun(const std::wstring& command) const {
        HKEY rk=nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER,kRunRegKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&rk,nullptr)!=ERROR_SUCCESS)
            return false;
        bool ok=false;
        if (!command.empty()) ok=WriteRegistryString(rk,kRunValueName,command);
        else {
            LONG rc=RegDeleteValueW(rk,kRunValueName);
            ok=rc==ERROR_SUCCESS||rc==ERROR_FILE_NOT_FOUND;
        }
        RegCloseKey(rk);
        return ok;
    }
    std::wstring GetRun() const { return ReadRegistryString(kRunRegKey,kRunValueName); }
    bool Disabled() const { return WindowsStartupDisabled(); }
    bool ResetDisabled() const {
        // Only the selected edition's entry; the native/UI default is unchecked
        // when Windows has disabled it. An explicit checked choice re-enables it.
        HKEY approval=nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,kStartupApprovedRun,0,KEY_SET_VALUE,&approval)!=ERROR_SUCCESS)
            return false;
        LONG rc=RegDeleteValueW(approval,kRunValueName);
        RegCloseKey(approval);
        return (rc==ERROR_SUCCESS||rc==ERROR_FILE_NOT_FOUND) && !WindowsStartupDisabled();
    }
    bool SaveChoice(bool enabled) const { return SaveStartupChoice(data,enabled); }
};
static bool ConfigureAutostart(const std::wstring& exe,bool enabled,std::string& err) {
    using namespace installer_policy;
    WindowsStartupBackend backend{UserDataDir()};
    const auto settings=ReadStartupSettings(backend.data);
    // Exactly one startup mechanism, preserving the user's delay setting. A
    // one-time intent reconciles app settings without modifying existing data.
    switch (ApplyStartup(backend,exe,enabled,settings.Bool("autostartDelay",false))) {
        case StartupResult::ok: return true;
        case StartupResult::task: err="无法注册、验证或清理本版延迟开机自启任务，请重试。"; break;
        case StartupResult::run: err="开机自启注册或读取校验失败。"; break;
        case StartupResult::disabled: err="Windows 禁用了本版自启项，请在系统启动应用中重新启用。"; break;
        case StartupResult::marker: err="开机自启已注册，但无法保存应用首次启动同步标记，请重试。"; break;
    }
    return false;
}

static void RemoveOwnedStartMenuLinks(const std::wstring& programs,bool removeRoot) {
    if (programs.empty()) return;
    if (removeRoot) DeleteFileW(JoinW(programs,kShortcutNameW).c_str());
    auto grp=JoinW(programs,kStartMenuGroupW);
    DeleteFileW(JoinW(grp,kShortcutNameW).c_str());
    DeleteFileW(JoinW(grp,kUninstallShortcutNameW).c_str());
    RemoveDirectoryW(grp.c_str()); // remove only if empty; preserve unrelated user files
    SHChangeNotify(SHCNE_UPDATEDIR,SHCNF_PATHW,programs.c_str(),nullptr);
}

struct InstallOptions {
    std::wstring installDir;
    // Only the interactive confirmation can supply this path. Never accept it from a package or command line.
    std::wstring moveFrom;
    bool createDesktopShortcut = true;
    bool createStartMenu = true;
    bool autoStart = true;
    bool registerSystem = true;
};

static bool IsLowIntegrityProcess() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    DWORD len = 0;
    GetTokenInformation(tok, TokenIntegrityLevel, nullptr, 0, &len);
    bool low = false;
    if (len > 0) {
        std::vector<uint8_t> buf(len);
        if (GetTokenInformation(tok, TokenIntegrityLevel, buf.data(), len, &len)) {
            auto* til = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buf.data());
            if (til && til->Label.Sid) {
                DWORD subAuthCount = *GetSidSubAuthorityCount(til->Label.Sid);
                if (subAuthCount > 0) {
                    DWORD rid = *GetSidSubAuthority(til->Label.Sid, subAuthCount - 1);
                    low = (rid < SECURITY_MANDATORY_MEDIUM_RID);
                }
            }
        }
    }
    CloseHandle(tok);
    return low;
}

#ifdef PAPA_OFFICIAL_BUILD
// Releases 0.1.35 through 0.1.39 recorded paths but no digests. Only retire exact,
// unchanged files from those releases, after the new files have been deployed.
static std::vector<std::string> PreviousReleaseFiles(const std::wstring& dir) {
    std::vector<std::string> files;
    const auto version = ReadPEVersion(JoinW(dir,kExeNameW));
    if (version != installer_policy::Version{0,1,35,0} && version != installer_policy::Version{0,1,36,0}
        && version != installer_policy::Version{0,1,37,0} && version != installer_policy::Version{0,1,38,0}
        && version != installer_policy::Version{0,1,39,0}) return files;
    const auto manifest = JoinW(dir,L"install_manifest.txt");
    if ((GetFileAttributesW(dir.c_str()) | GetFileAttributesW(manifest.c_str())) & FILE_ATTRIBUTE_REPARSE_POINT) return files;
    std::ifstream in(manifest, std::ios::binary | std::ios::ate);
    if (!in || in.tellg() > 65536) return files;
    in.seekg(0);
    for (std::string s; std::getline(in,s); ) {
        if (!s.empty() && s.back()=='\r') s.pop_back();
        files.push_back(s);
    }
    if (in.bad() || std::find(files.begin(),files.end(),U(kExeNameW))==files.end()) files.clear();
    return files;
}

static void RetireReleaseFiles(const std::wstring& dir, const std::vector<std::string>& oldFiles,
                           const std::vector<std::string>& deployed) {
    if (oldFiles.empty()) return;
    static constexpr struct { const char* path; DWORD bytes; const char* sha; } old[] = {
        {"web\\assets\\CreatorStudio-BuKeQSSO.css", 14825, "6ebdcac4525f70847c2b38653e8988b9ce29bd4715104952e7cf943e805c2ac2"},
        {"web\\assets\\SourcesModal-DOeXuwP2.css", 1805, "b3408163a6a185018e6487fd5e71e872531d2a4c2f08091367a7f9253d167ac0"},
        {"web\\assets\\ConfigCode-ddvJEjKF.js", 9833, "2111b024f248d508a9515c73ebfe914c519ba0857ebf2cbe6b42a0db173f2995"},
        {"web\\assets\\CreatorStudio-DnGAGGyq.js", 200564, "f78e24feb26947b496575bbfa976b46c541bf7f5216a87fba7f8c1e8cbb6d61c"},
        {"web\\assets\\DevicePreviewStage-CweEohzl.js", 21801, "e7cd6edce990d95549598ca7723e6c42feeb2f19c19034fc092bb5835af73d88"},
        {"web\\assets\\SourcesModal-B7s3Zxaq.js", 41234, "871009a0ac74183b3e0035984532158d7e35fdc6cd0a710ccbcd8d6b47de1f09"},
        {"web\\assets\\ThemeBuilderModal-C7QsAvEy.js", 19014, "48c633db0b5fa486c1dc20a5509f2e9ff072027c222487fbb7a84ada3060b347"},
        {"web\\assets\\index-B4vwMJXI.css", 336036, "2e8515efe44e074d471aa8ebe7655c0dbb2692bfe7fbc15dbe73be6f41a2de58"},
        {"web\\assets\\index-CctDknYW.js", 474121, "1fd984b0abdf71f719598018041635fad8d072e49ebdde2d45c60f85cae4be2c"},
        {"web\\assets\\ConfigCode-C9d3hR6C.js", 9833, "41d31207374041f04a977968354b091e0951c23de21b8510afd63a229ab5df8d"},
        {"web\\assets\\CreatorStudio-C146Ie3Z.js", 200564, "34a321e341d8dedadc9410dacfeff3d026b1073c7de20783aade0e46a631a2cd"},
        {"web\\assets\\DevicePreviewStage-C6MxY2Wo.js", 21801, "88c680a342b0502e6c4228e5130106fcfa5d64f242ffee77e7280051c183c7b4"},
        {"web\\assets\\SourcesModal-BtySqI2k.js", 41234, "9c6d484d4bd18bf9f5f0b7e1b442a7cf2f41abac3879014e1d46836090945537"},
        {"web\\assets\\ThemeBuilderModal-DCNDLazA.js", 19014, "b32bb7dd8c2ccc3094836ff5e560799e7d49f70cc415d720e4be61460f511577"},
        {"web\\assets\\index-C89gYMHI.js", 455279, "cc7c431647f94912a099a97ae411106781488d4659f675668b070da9d3d5e7fa"},
        {"web\\assets\\index-w1Fq5HJo.css", 330700, "da16350c6beb1e5cf027dbcf8a235f3a05a033da50c00625ca5c649bf193fc45"},
        {"web\\assets\\ConfigCode-CJDhDzFk.js", 9833, "18ed070ab8a552cc1a6645640afd866b88fab0d060a2aefa46710ea4625708a3"},
        {"web\\assets\\CreatorStudio-BOcwoM1k.js", 196816, "5dd96ed6025bc4fed94b25c94244b4fa171ef98b51f8f66526da5ea13cc48bb3"},
        {"web\\assets\\DevicePreviewStage-B0xwVJua.js", 21801, "9f84ad6a0fcaed4af216c786acc0fc08c09ff9ac94ef1794c3dfbe4636d3802d"},
        {"web\\assets\\SourcesModal-BOKd4xHB.css", 1805, "0190fdcfb90fd93bf88aa1d94a023035f20b74ce4386b52d7cb6ca952968cbc1"},
        {"web\\assets\\SourcesModal-D88VbOTc.js", 41204, "5e4a1ed601af65adec5c4ad3210b69f5a7a3796df717609b74f7b590576e0be6"},
        {"web\\assets\\ThemeBuilderModal-DhMB0Jgu.js", 18991, "4efa4e3e2b1fe8090bdf06685aaa133237db7d82d0d7ac450264ae69a828e6df"},
        {"web\\assets\\index-CQnLk78G.js", 453325, "842e8ff3365eab3661d18a503db88f8640b591043db73846a58711cbc5f5b062"},
        {"web\\assets\\index-CSP1qS54.css", 330568, "086049c2ed54b484f07f081e1c2ba5fde46ab4559c7ef3fc7cc266ca494352d0"},
        {"web\\assets\\ConfigCode-Bt5AZvAR.js", 9833, "bda986e5e39dbdfddb8d80a04ba371b5e43d41c3dd3c825464aee82db5d618e9"},
        {"web\\assets\\CreatorStudio-2fKfFWXI.js", 197386, "8f31e32e165f11ce4af43a1f3eb77d4355d25139fa5f68c0297fe9c5c7913602"},
        {"web\\assets\\CreatorStudio-s2ZBlIcx.css", 14825, "bcba8323b9ee3b0db56bf2dd64dde0885d555edc4f1b79b05767eeee77216629"},
        {"web\\assets\\DevicePreviewStage-BErH-Lz_.js", 21801, "10960271af374ab325c695b6fedcfa902cd0f70ded69e6a77f9dae4dbfdcf9b1"},
        {"web\\assets\\SourcesModal-BGnJB83t.js", 41204, "f49177f188a2f0f3d16e921e7bf7a0c89900348aa90229261696b27035f8fc77"},
        {"web\\assets\\ThemeBuilderModal-BeMDAXYb.js", 18991, "deddeb5f0471ddac2e354a151b9af5b29fa3c100d0f8790470a86d7e724b5903"},
        {"web\\assets\\index-rTykeNg6.js", 453325, "c91eb81a65d702cd43ddcef19c165dbd85399e98a5945af7a0449ff10e379714"},
        {"licenses\\VOICE-LOCAL.txt", 164, "14eb6d91efcabf807d4fd965cbe6b60ed41e5609cf86e408416560a6dc835ae0"},
        {"web\\assets\\ConfigCode-DGVFmElX.js", 9833, "f8f80a345e2abece31fd293beb5ffa346bd2b00559b9e8ef24d2dc68a9bf2242"},
        {"web\\assets\\CreatorStudio-G1v7bv9v.css", 14825, "2f9b0c3540cf513d08339b6fea623e69fd3fc5982fb21ad98739992b86c63695"},
        {"web\\assets\\CreatorStudio-mvq9PiK3.js", 196816, "47f4543164cfd0f6f200ac70ffd71ee021ad88bad5e652bdd974f5256c22090a"},
        {"web\\assets\\DevicePreviewStage-RFN4sTif.js", 21801, "744c3bd871df7c64e8548e0ac12b8fa442a733c6fa1937fea7828ae525549951"},
        {"web\\assets\\SourcesModal-Da7rOb_K.js", 41204, "e883851ada08d8bcb7cc96074c99cf2fd82d2345f56e5cae06dc0d76031f05cc"},
        {"web\\assets\\SourcesModal-ViCzI_d8.css", 1805, "81049aa4d450a5e5eae12afef229073962b4e77506c8b92505adbb98699d58f7"},
        {"web\\assets\\ThemeBuilderModal-D5FqLLz_.js", 18991, "2dd8183b1e79c600183773023f9378425b8d8b2609cc227d8595bc40162dcb24"},
        {"web\\assets\\index-CavtPr8W.js", 452946, "5031b2d6dc1d773e546a0f9342afcfb1b15a2e3ac738a3dd829b0aa822f93132"},
        {"web\\assets\\index-CitFPOaf.css", 330379, "87d4edd3df7207325d10079d15535aab0d9816f623b564402212bc7e1728cb80"},
    };
    for (const auto& item:old) {
        if (std::find(oldFiles.begin(),oldFiles.end(),item.path)==oldFiles.end() ||
            std::find(deployed.begin(),deployed.end(),item.path)!=deployed.end()) continue;
        const auto path=JoinW(dir,W(item.path));
        bool redirected=false;
        for (auto parent=DirOf(path); parent.size()>dir.size(); parent=DirOf(parent)) {
            if (GetFileAttributesW(parent.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) { redirected=true; break; }
        }
        if (redirected) continue;
        // Check and retire the very same handle. Never follow links or remove edited copies.
        HANDLE h=CreateFileW(path.c_str(),GENERIC_READ|DELETE,0,nullptr,OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (h==INVALID_HANDLE_VALUE) continue;
        BY_HANDLE_FILE_INFORMATION info{};
        if (GetFileInformationByHandle(h,&info) && info.nNumberOfLinks==1 &&
            !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) &&
            !info.nFileSizeHigh && info.nFileSizeLow==item.bytes) {
            std::string data(item.bytes,'\0');
            DWORD got=0;
            if (ReadFile(h,data.data(),item.bytes,&got,nullptr) && got==item.bytes &&
                cc::Sha256Hex(data)==item.sha) {
                FILE_DISPOSITION_INFO disposition{TRUE};
                SetFileInformationByHandle(h,FileDispositionInfo,&disposition,sizeof(disposition));
            }
        }
        CloseHandle(h);
    }
}
#endif

// A staging directory on the target volume keeps every replacement a rename.
// Until Finish(), the reverse log owns the originals, including the old manifest.
struct InstallTransaction {
    struct Change { std::wstring dst, old; bool placed = false; };
    std::wstring root, stage;
    std::vector<Change> changes;
    std::set<std::wstring> owned;
    bool complete = false;
    std::string& err;

    InstallTransaction(const std::wstring& path, std::string& error) : root(path), err(error) {}
    InstallTransaction(const InstallTransaction&) = delete;
    bool Begin() {
        EnsureDirsW(root);
        if (GetFileAttributesW(root.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) {
            err = "安装目录不可用或为链接，请选择独立目录"; return false;
        }
        const auto mf = JoinW(root,L"install_manifest.txt");
        if (GetFileAttributesW(mf.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (GetFileAttributesW(mf.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) {
                err = "安装清单不是普通文件"; return false;
            }
            std::ifstream in(mf, std::ios::binary);
            for (std::string line; std::getline(in,line);) {
                if (!line.empty() && line.back()=='\r') line.pop_back();
                std::string rel;
                if (IsSafeZipRelPath(line,rel) && !rel.empty()) owned.insert(LowerW(W(rel)));
            }
            if (in.bad() || !owned.count(LowerW(kExeNameW)) ||
                (!ReadPEVersion(JoinW(root,kExeNameW)) && !ReadPEVersion(JoinW(root,L"Uninstall.exe")))) {
                err="无法确认旧安装清单，已保留原文件。请选择空目录或先修复原安装"; return false;
            }
            owned.insert(L"install_manifest.txt");
        }
        const auto dir = JoinW(root, L".papa-stage-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        if (!CreateDirectoryW(dir.c_str(),nullptr)) { err="无法创建安装暂存目录，请检查目录权限"; return false; }
        stage = dir;
        return true;
    }
    bool Check(const std::string& rel, std::wstring& dst, bool& exists) {
        std::string safe;
        if (!IsSafeZipRelPath(rel,safe) || safe.empty()) { err="安装文件名无效"; return false; }
        dst=CanonicalPathW(JoinW(root,W(safe)));
        if (!LowerW(dst).starts_with(LowerW(root)+L"\\") || LowerW(dst).starts_with(LowerW(stage)+L"\\")) {
            err="文件不在安装目录内"; return false;
        }
        for (auto part=dst; part.size()>root.size(); part=DirOf(part)) {
            const DWORD attr=GetFileAttributesW(part.c_str());
            if (attr==INVALID_FILE_ATTRIBUTES) {
                const DWORD why=GetLastError();
                if (why!=ERROR_PATH_NOT_FOUND && why!=ERROR_FILE_NOT_FOUND) { err="无法检查文件："+rel; return false; }
                continue;
            }
            if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) || ((part==dst) == bool(attr & FILE_ATTRIBUTE_DIRECTORY))) {
                err="目录中有同名文件、文件夹或链接，已中止："+rel; return false;
            }
        }
        exists=GetFileAttributesW(dst.c_str())!=INVALID_FILE_ATTRIBUTES;
        if (exists && !owned.count(LowerW(W(safe)))) {
            err="已有同名文件不属于旧安装，未覆盖："+rel+"。请选择独立的空文件夹"; return false;
        }
        return true;
    }
    bool Apply(const std::vector<std::string>& files, bool removeOnly = false) {
        // Check ownership of the entire set before changing a single installed file.
        for (const auto& rel : files) {
            std::wstring dst; bool exists;
            if (!Check(rel,dst,exists)) return false;
        }
        changes.reserve(files.size());
        for (const auto& rel : files) {
            std::wstring dst; bool exists;
            if (!Check(rel,dst,exists)) return false;
            if (!exists && removeOnly) continue;
            const auto old = JoinW(stage, L"previous-" + std::to_wstring(changes.size()));
            if (exists) {
                bool moved=false;
                for (int n=0;n<6;++n) {
                    if (MoveFileExW(dst.c_str(),old.c_str(),MOVEFILE_WRITE_THROUGH)) { moved=true; break; }
                    const DWORD why=GetLastError();
                    if (why!=ERROR_SHARING_VIOLATION && why!=ERROR_ACCESS_DENIED) break;
                    Sleep(200);
                }
                if (!moved) { err="文件正被占用或不可移动，请退出程序后重试："+rel; return false; }
            }
            changes.push_back({dst,exists ? old : L"",false});
            if (!removeOnly) {
                EnsureDirsW(DirOf(dst));
                if (!MoveFileExW(JoinW(stage,W(rel)).c_str(),dst.c_str(),MOVEFILE_WRITE_THROUGH)) {
                    err="安装文件替换失败："+rel; return false;
                }
                changes.back().placed=true;
            }
        }
        return true;
    }
    // The destination has already passed ZIP checks, full writes and placement.
    // Only retire files listed in BOTH inventories. Leave extra files alone.
    bool RetireAfterMove(const InstallTransaction& dest, const std::vector<std::string>& deployed) {
        const auto version = installer_policy::ParseVersion(kVersionW);
        if (!version || ReadPEVersion(JoinW(dest.root,kExeNameW)) != version ||
            ReadPEVersion(JoinW(dest.root,L"Uninstall.exe")) != version ||
            !owned.count(L"uninstall.exe") || !dest.owned.empty()) {
            err="新旧安装文件核对失败，迁移已取消"; return false;
        }
        std::vector<std::string> removal;
        for (const auto& file : deployed) {
            const auto attr = GetFileAttributesW(JoinW(dest.root,W(file)).c_str());
            if (attr==INVALID_FILE_ATTRIBUTES || (attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) {
                err="迁移目标缺少文件："+file; return false;
            }
            if (owned.count(LowerW(W(file)))) removal.push_back(file);
        }
        return Apply(removal, true);
    }
    void RemoveEmptyFolders() const {
        if (!complete) return;
        for (const auto& item : changes) {
            auto dir=DirOf(item.dst);
            while (dir.size()>root.size() && RemoveDirectoryW(dir.c_str())) dir=DirOf(dir);
        }
    }
    void Finish() { complete=true; }
    ~InstallTransaction() {
        if (stage.empty()) return;
        bool ok=true;
        if (!complete) {
            for (auto it=changes.rbegin();it!=changes.rend();++it) {
                if (it->placed && !DeleteFileW(it->dst.c_str()) && GetLastError()!=ERROR_FILE_NOT_FOUND) ok=false;
                if (!it->old.empty() && !MoveFileExW(it->old.c_str(),it->dst.c_str(),MOVEFILE_WRITE_THROUGH)) ok=false;
            }
        }
        if (!ok) { err += "。原文件未能全部还原，备份保留在 " + U(stage); return; }
        DeleteTreeW(stage);
        RemoveDirectoryW(stage.c_str());
    }
};

static bool RunInstallJob(const InstallOptions& opt,
                          std::function<void(int, const std::string&)> onProgress,
                          std::string& errOut) {
    if (IsLowIntegrityProcess()) {
        errOut = "当前安装包位于低完整性受限目录，Windows 会拦截写入磁盘与注册表。请先将安装包复制到桌面或下载目录后再双击运行。";
        return false;
    }
    if (opt.installDir.empty()) {
        errOut = "请选择有效的安装目录";
        return false;
    }
    std::wstring installCanon = CanonicalPathW(opt.installDir);
    if (installCanon.size() < 4 || installCanon[1] != L':') {
        errOut = std::string("安装目录路径无效，请选择具体子目录（如 D:\\") + kAppNameUtf8 + "）";
        return false;
    }

    // Serialize same-edition installers so a concurrent newer install cannot
    // pass this check and then get overwritten by a second installer.
    const std::wstring installLockName=std::wstring(L"Local\\PapaWallpaperInstall.")+W(kEditionKey);
    HANDLE lock=CreateMutexW(nullptr,FALSE,installLockName.c_str());
    DWORD acquired=lock?WaitForSingleObject(lock,0):WAIT_FAILED;
    if (acquired!=WAIT_OBJECT_0 && acquired!=WAIT_ABANDONED) {
        if (lock) CloseHandle(lock);
        errOut="本版已有安装操作正在进行，请稍后重试。"; return false;
    }
    struct InstallLockGuard {
        HANDLE h;
        ~InstallLockGuard(){ ReleaseMutex(h); CloseHandle(h); }
    } lockGuard{lock};
    if (!CheckInstallVersion(installCanon, errOut, opt.registerSystem, opt.moveFrom)) return false;

    // Check correct edition payload before any mutation or stopping processes.
    EmbeddedZip zip;
    if (!zip.OpenSelf(errOut)) return false;
    bool mainFound=false;
    for (const auto& e : zip.Entries()) {
        std::string rel;
        if (!IsSafeZipRelPath(e.nameUtf8,rel)) { errOut="安装载荷路径无效"; return false; }
        auto name=LowerW(W(rel));
        if (name==LowerW(kOppositeExe)
            || (name.ends_with(L".exe") && name!=LowerW(kExeNameW))
           ) { errOut="安装载荷包含另一版程序，已取消安装"; return false; }
        if (name==LowerW(kExeNameW) && !e.isDir) mainFound=true;
    }
    if (!mainFound) { errOut="安装载荷缺少本版主程序，已取消安装"; return false; }

    uint64_t needed = opt.registerSystem ? zip.UninstallerSize() : 0;
    for (const auto& e : zip.Entries()) needed += e.uncompSize;
    const auto available = FreeSpaceBytesForPath(installCanon);
    if (available && available < std::max<uint64_t>(300ULL*1024*1024,needed+32ULL*1024*1024)) {
        errOut = "磁盘空间不足，无法安全暂存新版，请释放空间后重试";
        return false;
    }
    InstallTransaction files(installCanon,errOut);
    if (!files.Begin()) return false;
    onProgress(5, "正在为新版准备独立暂存目录…");
#ifdef PAPA_OFFICIAL_BUILD
    const auto& previousRoot = opt.moveFrom.empty() ? installCanon : opt.moveFrom;
    const auto previousFiles=PreviousReleaseFiles(previousRoot);
#endif

    onProgress(12, "正在校验单文件安装载荷…");

    const auto& entries = zip.Entries();
    uint64_t totalBytes = 0;
    for (const auto& e : entries) totalBytes += std::max<uint32_t>(1, e.uncompSize);
    uint64_t doneBytes = 0;
    std::vector<std::string> deployedFiles;
    deployedFiles.reserve(entries.size() + 4);

    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        std::string rel;
        if (!IsSafeZipRelPath(e.nameUtf8, rel)) {
            errOut = "检测到非法的压缩包路径（Zip Slip 拦截）";
            return false;
        }
        if (rel.empty()) continue;
        std::wstring dst = CanonicalPathW(JoinW(files.stage, W(rel)));
        if (!LowerW(dst).starts_with(LowerW(files.stage)+L"\\")) {
            errOut = "安装文件不在暂存目录内"; return false;
        }
        if (e.isDir) {
            EnsureDirsW(dst);
            continue;
        }
        EnsureDirsW(DirOf(dst));
        std::vector<uint8_t> buf;
        if (!zip.ExtractEntryToBuffer(e, buf, errOut)) return false;

        // 遇到 ERROR_SHARING_VIOLATION (32) 或 ERROR_ACCESS_DENIED (5) 自动重试最多 6 次
        HANDLE hf = INVALID_HANDLE_VALUE;
        DWORD lastGle = 0;
        for (int attempt = 0; attempt < 6; ++attempt) {
            hf = CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hf != INVALID_HANDLE_VALUE) break;
            lastGle = GetLastError();
            if (lastGle != ERROR_SHARING_VIOLATION && lastGle != ERROR_ACCESS_DENIED) break;
            Sleep(250);
        }
        if (hf == INVALID_HANDLE_VALUE) {
            if (lastGle == ERROR_SHARING_VIOLATION || lastGle == ERROR_ACCESS_DENIED) {
                errOut = "无法写入文件「" + rel + "」（错误码 " + std::to_string(lastGle) +
                         "），文件正被占用。请先退出正在运行的" + std::string(kAppNameUtf8) + "后重试。";
            } else {
                errOut = "无法写入文件「" + rel + "」（错误码 " + std::to_string(lastGle) + "）";
            }
            return false;
        }

        bool writeOk = true;
        size_t off = 0;
        while (off < buf.size()) {
            DWORD chunk = (DWORD)std::min<size_t>(1024 * 1024, buf.size() - off);
            DWORD wr = 0;
            if (!WriteFile(hf, buf.data() + off, chunk, &wr, nullptr) || wr != chunk) {
                writeOk = false;
                break;
            }
            off += wr;
        }
        if (!FlushFileBuffers(hf)) writeOk=false;
        if (!CloseHandle(hf)) writeOk=false;
        if (!writeOk) {
            errOut = "写入文件数据不完整：" + rel;
            return false;
        }
        deployedFiles.push_back(rel);

        doneBytes += std::max<uint32_t>(1, e.uncompSize);
        int pct = 14 + (int)((double)doneBytes / (double)std::max<uint64_t>(1, totalBytes) * 72.0);
        std::string stage = "正在部署原生引擎与运行组件…";
        if (rel.find("scenes\\") != std::string::npos) stage = "正在部署四大超清互动壁纸…";
        else if (rel.find("web\\") != std::string::npos) stage = "正在部署主界面资源…";
        onProgress(std::min(86, pct), stage);
    }

    std::wstring mainExe = JoinW(installCanon, kExeNameW);
    if (GetFileAttributesW(JoinW(files.stage,kExeNameW).c_str()) == INVALID_FILE_ATTRIBUTES) {
        errOut="本版主程序暂存失败。"; return false;
    }

    const auto uninstExe = JoinW(installCanon, L"Uninstall.exe");
    if (opt.registerSystem) {
        onProgress(90, "正在注册卸载信息与安装清单…");
        if (!CopyUninstaller(SelfExePath(), zip.UninstallerSize(), JoinW(files.stage,L"Uninstall.exe"))) {
            errOut="无法部署本版卸载程序。"; return false;
        }
        deployedFiles.push_back("Uninstall.exe");
    }
    deployedFiles.push_back("install_manifest.txt");
    {
        std::ofstream mf(JoinW(files.stage,L"install_manifest.txt"),std::ios::binary|std::ios::trunc);
        for (const auto& path:deployedFiles) mf << path << "\n";
        mf.close();
        if (!mf) { errOut="无法保存安装文件清单，请检查目录权限和磁盘空间。"; return false; }
    }
    // No application file is touched until all payloads and the uninstall manifest are ready.
    for (const auto& entry : deployedFiles) {
        std::wstring path; bool exists;
        if (!files.Check(entry,path,exists)) return false;
    }
    const bool moving = !opt.moveFrom.empty();
    InstallTransaction previous(opt.moveFrom,errOut);
    if (moving && !previous.Begin()) return false;
    GracefulStopRunningApp(moving ? opt.moveFrom : installCanon);
    if (!files.Apply(deployedFiles)) return false;
    if (moving) {
        onProgress(93, "正在核对新目录并迁移程序…");
        if (!previous.RetireAfterMove(files,deployedFiles)) return false;
    }
    if (opt.registerSystem) {
        HKEY hk = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallRegKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) == ERROR_SUCCESS) {
            const auto priorVersion=ReadRegistryString(kUninstallRegKey,L"DisplayVersion");
            if (!WriteRegistryString(hk,L"DisplayVersion",kVersionW) ||
                !WriteRegistryString(hk,L"InstallLocation",installCanon)) {
                if (priorVersion.empty()) RegDeleteValueW(hk,L"DisplayVersion");
                else WriteRegistryString(hk,L"DisplayVersion",priorVersion);
                RegCloseKey(hk);
                errOut="无法记录安装版本或路径。"; return false;
            }
            WriteRegistryString(hk, L"DisplayName", std::wstring(kAppNameW) + L" v" + kVersionW);
            WriteRegistryString(hk,L"Publisher",kAppNameW);
            WriteRegistryString(hk, L"DisplayIcon", mainExe + L",0");
            WriteRegistryString(hk, L"UninstallString", L"\"" + uninstExe + L"\" --uninstall");
            WriteRegistryDword(hk, L"NoModify", 1);
            WriteRegistryDword(hk, L"NoRepair", 1);
            WriteRegistryDword(hk, L"EstimatedSize", (DWORD)(totalBytes / 1024));
            RegCloseKey(hk);
        } else { errOut="无法注册本版安装信息。"; return false; }
        files.Finish();
        if (moving) {
            previous.Finish();
            previous.RemoveEmptyFolders();
        }
        if (RegCreateKeyExW(HKEY_CURRENT_USER,kLocationKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&hk,nullptr)==ERROR_SUCCESS) {
            WriteRegistryString(hk,kDataFolderNameW,installCanon);
            RegCloseKey(hk);
        }
        onProgress(95, "正在创建快捷方式与启动项…");
        if (opt.createDesktopShortcut) {
            std::wstring desk = KnownFolderPath(FOLDERID_Desktop);
            if (!desk.empty()) {
                if (!CreateShortcut(JoinW(desk,kShortcutNameW),mainExe,installCanon,
                                   std::wstring(kAppNameW)+L" · 4K 动态与互动桌面引擎",true)) {
                    errOut="创建桌面快捷方式失败。"; return false;
                }
            } else { errOut="无法定位桌面文件夹。"; return false; }
        }
        std::wstring programs=KnownFolderPath(FOLDERID_Programs);
        if (opt.createStartMenu) {
            if (programs.empty() ||
                !CreateShortcut(JoinW(programs, kShortcutNameW),mainExe,installCanon,
                                std::wstring(L"启动")+kAppNameW,true)) {
                errOut="创建开始菜单应用快捷方式失败，请重试。"; return false;
            }
            const auto link=JoinW(programs,kShortcutNameW);
            SHChangeNotify(SHCNE_CREATE,SHCNF_PATHW,link.c_str(),nullptr);
            // Migrate the old nested entry only after the replacement succeeds.
            RemoveOwnedStartMenuLinks(programs,false);
        } else {
            RemoveOwnedStartMenuLinks(programs,true);
        }
        if (!ConfigureAutostart(mainExe, opt.autoStart, errOut)) return false;
    } else {
        files.Finish();
    }

#ifdef PAPA_OFFICIAL_BUILD
    RetireReleaseFiles(previousRoot,previousFiles,deployedFiles);
#endif
    onProgress(100, std::string(kAppNameUtf8) + " v" + kVersion + " 已准备就绪");
    return true;
}

static bool RunUninstallJob(bool keepUserData, std::string& errOut) {
    std::wstring self = CanonicalPathW(SelfExePath());
    std::wstring instDir = CanonicalPathW(DirOf(self));
    // An orphaned or copied stub must never remove a different installation.
    const auto installed = KnownInstallLocation();
    const auto other = CanonicalPathW(ReadRegistryString(kOppositeRegKey, L"InstallLocation"));
    const auto manifest = JoinW(instDir, L"install_manifest.txt");
    std::ifstream probe(manifest);
    std::vector<std::string> entries;
    bool ownMain = false;
    for (std::string f; std::getline(probe, f); ) {
        if (!f.empty() && f.back() == '\r') f.pop_back();
        if (LowerW(W(f)) == LowerW(kExeNameW)) ownMain = true;
        entries.push_back(f);
    }
    if (probe.bad()) ownMain = false;
    probe.close();
    if (instDir.size() <= 3 || LowerW(instDir) != LowerW(installed) || LowerW(instDir) == LowerW(other) ||
        LowerW(self) != LowerW(JoinW(instDir,L"Uninstall.exe")) || !ownMain ||
        (GetFileAttributesW(instDir.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) ||
        (GetFileAttributesW(manifest.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) ||
        GetFileAttributesW(JoinW(instDir,kOppositeExe).c_str()) != INVALID_FILE_ATTRIBUTES) {
        errOut = "无法确认本版的安装目录和文件清单，未执行卸载。请从原安装目录启动，或先使用同版本安装包修复。";
        return false;
    }
    const auto mutexName = std::wstring(L"Local\\PapaWallpaperInstall.")+W(kEditionKey);
    HANDLE lock=CreateMutexW(nullptr,FALSE,mutexName.c_str());
    DWORD state=lock?WaitForSingleObject(lock,0):WAIT_FAILED;
    if (state!=WAIT_OBJECT_0 && state!=WAIT_ABANDONED) {
        if (lock) CloseHandle(lock);
        errOut="已有安装或卸载操作正在进行"; return false;
    }
    struct Unlock { HANDLE h; ~Unlock() { ReleaseMutex(h); CloseHandle(h); } } release{lock};
    GracefulStopRunningApp(instDir);
    {
        InstallTransaction files(instDir,errOut);
        if (!files.Begin()) return false;
        std::vector<std::string> removal;
        for (const auto& line : entries) {
            std::string rel;
            if (!IsSafeZipRelPath(line,rel) || rel.empty()) continue;
            auto low=LowerW(W(rel));
            if (low==L"uninstall.exe" || low==L"install_manifest.txt") continue;
            removal.push_back(rel);
        }
        removal.push_back("install_manifest.txt");
        if (!files.Apply(removal,true)) return false;
        files.Finish();
        files.RemoveEmptyFolders();
    }
    std::wstring desk = KnownFolderPath(FOLDERID_Desktop);
    if (!desk.empty()) DeleteFileW(JoinW(desk, kShortcutNameW).c_str());
    std::wstring programs = KnownFolderPath(FOLDERID_Programs);
    RemoveOwnedStartMenuLinks(programs,true);

    // 清理注册表自启项与延迟自启计划任务
    HKEY rk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegKey, 0, KEY_WRITE, &rk) == ERROR_SUCCESS) {
        RegDeleteValueW(rk, kRunValueName);
        RegCloseKey(rk);
    }
    RunHiddenCmdW(L"schtasks.exe /Delete /TN \"" + std::wstring(kTaskNameW) + L"\" /F", 6000);
    HKEY paths=nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,kLocationKey,0,KEY_SET_VALUE,&paths)==ERROR_SUCCESS) {
        RegDeleteValueW(paths,kDataFolderNameW);
        RegCloseKey(paths);
    }
    RegDeleteTreeW(HKEY_CURRENT_USER, kUninstallRegKey);

    if (!keepUserData) {
        std::wstring localApp = KnownFolderPath(FOLDERID_LocalAppData);
        if (!localApp.empty()) {
            std::wstring dataDir = JoinW(localApp, kDataFolderNameW);
            DeleteTreeW(dataDir);
            RemoveDirectoryW(dataDir.c_str());
        }
    }

    // 仅删除自身 Uninstall.exe，并用非递归 rd 尝试移除安装目录（目录不为空时 Windows 自动保留用户文件）
    std::wstring cmd = L"/c ping 127.0.0.1 -n 2 > nul & del /f /q \"" + self + L"\" & rd \"" + instDir + L"\"";
    ShellExecuteW(nullptr, L"open", L"cmd.exe", cmd.c_str(), nullptr, SW_HIDE);
    (void)errOut;
    return true;
}

// ------------------------------------------------------------ Embedded Flagship Split-Pane Gallery HTML UI

static const std::string& GetInstallerHtml() {
    static const std::string html = []() {
        std::string h;
        h.reserve(130000);
        h += R"HTML(<!DOCTYPE html>
<html lang="zh-CN" class=")HTML";
        h += kEditionKey;
        h += R"HTML(" data-theme="light">
<head>
<meta charset="UTF-8" />
<title>安装程序</title>
<style>
  :root {
    --pane-bg: #faf9f6;
    --surface: #f1f0ec;
    --surface-hover: #e8e6e0;
    --border: rgba(20, 22, 26, 0.09);
    --border-strong: rgba(20, 22, 26, 0.18);
    --text: #14161a;
    --sub: #5c616c;
    --dim: #8a8f9a;
    --pill-on-bg: #14161a;
    --pill-on-fg: #ffffff;
    --cta-bg: #14161a;
    --cta-hover: #252830;
    --cta-fg: #ffffff;
    --cta-shadow: 0 10px 24px rgba(20, 22, 26, 0.16);
    --prog-track: rgba(20, 22, 26, 0.08);
    --prog-fill: #14161a;
    --win-hover: rgba(20, 22, 26, 0.07);
    --shell-border: rgba(20, 22, 26, 0.12);
  }
  [data-theme="dark"] {
    --pane-bg: #12141a;
    --surface: #1b1e26;
    --surface-hover: #242834;
    --border: rgba(255, 255, 255, 0.09);
    --border-strong: rgba(255, 255, 255, 0.18);
    --text: #f3f5f8;
    --sub: #9ea5b3;
    --dim: #6f7685;
    --pill-on-bg: #f3f5f8;
    --pill-on-fg: #12141a;
    --cta-bg: #f3f5f8;
    --cta-hover: #ffffff;
    --cta-fg: #12141a;
    --cta-shadow: 0 10px 26px rgba(0, 0, 0, 0.36);
    --prog-track: rgba(255, 255, 255, 0.10);
    --prog-fill: #f3f5f8;
    --win-hover: rgba(255, 255, 255, 0.09);
    --shell-border: rgba(255, 255, 255, 0.11);
  }
  * { box-sizing: border-box; margin: 0; padding: 0; user-select: none; }
  html, body {
    width: 100%; height: 100%; overflow: hidden;
    font-family: "Segoe UI Variable", "Segoe UI", "Microsoft YaHei UI", sans-serif;
    background: var(--pane-bg); color: var(--text);
    -webkit-font-smoothing: antialiased;
  }
  .shell {
    width: 100%; height: 100%;
    display: grid; grid-template-columns: 296px 1fr;
    background: var(--pane-bg);
    border: 1px solid var(--shell-border);
    border-radius: 12px;
    overflow: hidden;
  }

  /* ── Left Editorial Visual Showcase (296px) ── */
  .visual {
    position: relative; width: 296px; height: 100%; overflow: hidden;
    background: #1a1816;
    cursor: move;
  }
  /* The paper colour is shared across the whole window. The portrait floats on the page. */
  html.public {
    --pane-bg:#fffaf1; --surface:#fffdf9; --surface-hover:#ffefd9;
    --border:#8251232b; --border-strong:#b565283f; --shell-border:#92633136;
    --text:#412616; --sub:#79543b; --dim:#87664f; --pill-on-bg:#ba511c;
    --cta-bg:#ad4616; --cta-hover:#94380f; --cta-fg:#fff; --prog-fill:#ba511c;
    --cta-shadow:0 6px 15px #ad461620; --paper-light:#ffe7bf; --frame:#fffcf5; --trim:#e0a562;
  }
  html.public[data-theme="dark"] {
    --pane-bg:#281e19; --surface:#372921; --surface-hover:#473224;
    --border:#ffc79733; --border-strong:#ffbf7e59; --shell-border:#ffc28d4d;
    --text:#fff3e4; --sub:#e4c4a6; --dim:#cfb49f; --pill-on-bg:#ffb478;
    --cta-bg:#ffb478; --cta-hover:#ffcc91; --cta-fg:#351c0c; --prog-fill:#ffb478;
    --cta-shadow:0 6px 15px #10080530; --paper-light:#513324; --frame:#382920; --trim:#de935d;
  }
  html.public .shell {
    background:radial-gradient(ellipse 59% 99% at 11% 25%,var(--paper-light),var(--pane-bg) 88%);
  }
  html.public .pane, html.public .visual {background:transparent;}
  html.public .visual-bg {
    inset:52px auto auto 32px; width:238px; height:238px; border-radius:50%;
    object-position:right center; transform:none; background:var(--surface);
    box-shadow:0 0 0 5px var(--frame),0 9px 26px #9b5f2a22;
  }
  html.public .visual-vignette {
    inset:42px auto auto 22px; width:258px; height:258px;
    border-radius:50%; border:1px dashed var(--trim); background:none; opacity:.77;
  }
  html.public .visual-inner {
    height:auto; margin:0 0 0 6px; top:329px; padding:0; align-items:center;
    justify-content:center; gap:12px; flex-direction:row;
  }
  html.public .app-icon-frame { box-shadow:0 4px 10px #56321a22; }
  html.public .brand-title { color:var(--text); text-shadow:none; }
  html.public .brand-sub { color:var(--sub); text-shadow:none; }
  html.public .ver-badge { color:var(--pill-on-bg); background:var(--surface); border:1px solid var(--border); }
  html.public .opt-pill.on {background:var(--surface-hover);}
  html.public .cta-btn:not(.danger) {letter-spacing:.06em;}
  .visual-bg {
    position: absolute; inset: 0; width: 100%; height: 100%;
    object-fit: cover; object-position: center;
    transform: scale(1.015);
    pointer-events: none;
  }
  .visual-vignette {
    position: absolute; inset: 0; pointer-events: none;
    background:
      linear-gradient(180deg, rgba(14, 13, 12, 0.34) 0%, rgba(14, 13, 12, 0.04) 36%, rgba(14, 13, 12, 0.22) 60%, rgba(14, 13, 12, 0.84) 100%),
      radial-gradient(circle at 80% 18%, rgba(255, 240, 210, 0.10), transparent 55%);
  }
  .visual-inner {
    position: relative; z-index: 2; width: 100%; height: 100%;
    padding: 22px 24px 26px;
    display: flex; flex-direction: column; justify-content: space-between;
  }
  .app-icon-frame {
    width: 40px; height: 40px; border-radius: 11px; overflow: hidden;
    box-shadow: 0 8px 20px rgba(0, 0, 0, 0.35), 0 0 0 1px rgba(255, 255, 255, 0.22);
    background: rgba(20, 22, 26, 0.55);
  }
  .app-icon-frame img { width: 100%; height: 100%; display: block; object-fit: cover; pointer-events: none; }
  .brand-copy { display: flex; flex-direction: column; gap: 7px; color: #ffffff; }
  .brand-row { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
  .brand-title {
    font-size: 22px; font-weight: 700; letter-spacing: 0.02em; line-height: 1.2;
    text-shadow: 0 2px 12px rgba(0, 0, 0, 0.36);
  }
  .ver-badge {
    display: inline-flex; align-items: center;
    padding: 2px 8px; border-radius: 999px;
    font-size: 10.5px; font-weight: 600; letter-spacing: 0.03em;
    color: rgba(255, 255, 255, 0.92);
    background: rgba(255, 255, 255, 0.16);
    border: 1px solid rgba(255, 255, 255, 0.24);
    backdrop-filter: blur(10px);
  }
  .brand-sub {
    font-size: 12.5px; font-weight: 450; letter-spacing: 0.03em;
    color: rgba(255, 255, 255, 0.80);
    text-shadow: 0 1px 8px rgba(0, 0, 0, 0.32);
  }

  /* ── Right Minimal Clean Install Pane (464px) ── */
  .pane {
    display: flex; flex-direction: column; height: 100%; min-width: 0;
    background: var(--pane-bg);
    transition: background 0.2s ease, color 0.2s ease;
  }
  .pane-top {
    height: 46px; padding: 0 14px 0 32px;
    display: flex; align-items: center; justify-content: flex-end; gap: 4px;
    cursor: move;
  }
  .win-btn {
    width: 30px; height: 30px; border-radius: 8px; border: 0;
    background: transparent; color: var(--sub);
    font-size: 13px; cursor: pointer;
    display: grid; place-items: center;
    transition: background 0.14s ease, color 0.14s ease;
  }
  .win-btn:hover { background: var(--win-hover); color: var(--text); }
  .win-btn.close:hover { background: #dc2626; color: #ffffff; }

  .pane-body {
    flex: 1; padding: 10px 34px 28px;
    display: flex; flex-direction: column;
  }
  .head { margin-bottom: 24px; }
  .head h1 {
    font-size: 24px; font-weight: 700; letter-spacing: -0.01em; line-height: 1.25;
    color: var(--text); margin-bottom: 6px;
  }
  .head p { font-size: 12.5px; color: var(--sub); line-height: 1.5; }

  .section-lbl {
    font-size: 11.5px; font-weight: 600; color: var(--sub);
    letter-spacing: 0.02em; margin-bottom: 8px;
  }
  .path-box {
    display: flex; align-items: center; gap: 8px;
    height: 44px; padding: 4px 5px 4px 14px;
    border-radius: 12px;
    background: var(--surface);
    border: 1px solid var(--border);
    transition: border-color 0.16s ease;
  }
  .path-box:focus-within { border-color: var(--border-strong); }
  .path-input {
    flex: 1; min-width: 0; border: 0; outline: 0; background: transparent;
    color: var(--text); font-size: 13px; font-weight: 500;
    font-family: "Segoe UI", "Microsoft YaHei UI", sans-serif;
  }
  .browse-btn {
    height: 34px; padding: 0 14px; border-radius: 9px;
    border: 1px solid var(--border); background: var(--pane-bg);
    color: var(--text); font-size: 12px; font-weight: 600;
    cursor: pointer; flex-shrink: 0;
    transition: background 0.15s ease, border-color 0.15s ease;
  }
  .browse-btn:hover { background: var(--surface-hover); border-color: var(--border-strong); }
  .path-meta {
    margin-top: 8px; font-size: 11.5px; color: var(--dim);
    display: flex; align-items: center; gap: 6px;
  }
)HTML";
        h += R"HTML(
  .opts-wrap { margin-top: 22px; }
  .opt-pills {
    display: flex; flex-wrap: wrap; gap: 8px;
  }
  .opt-pill {
    display: inline-flex; align-items: center; gap: 7px;
    height: 34px; padding: 0 12px; border-radius: 999px;
    border: 1px solid var(--border); background: transparent;
    color: var(--sub); font-size: 12px; font-weight: 550;
    cursor: pointer; transition: all 0.16s ease;
  }
  .opt-pill:hover { border-color: var(--border-strong); color: var(--text); }
  .opt-pill.on {
    background: var(--surface); border-color: var(--border-strong); color: var(--text);
  }
  .opt-dot {
    width: 14px; height: 14px; border-radius: 50%;
    border: 1.5px solid var(--dim);
    display: grid; place-items: center; font-size: 9px; line-height: 1;
    transition: all 0.16s ease;
  }
  .opt-pill.on .opt-dot {
    background: var(--pill-on-bg); border-color: var(--pill-on-bg); color: var(--pill-on-fg);
    font-weight: 800;
  }

  .uninstall-box {
    display: none; flex-direction: column; gap: 14px; margin-top: 4px;
  }

  /* ── Progress & Done States ── */
  .prog-panel {
    display: none; flex-direction: column; gap: 14px;
    margin-top: 18px; padding: 20px 0 8px;
  }
  .prog-top {
    display: flex; justify-content: space-between; align-items: baseline; gap: 12px;
  }
  .prog-stage { font-size: 13px; font-weight: 550; color: var(--text); }
  .prog-pct {
    font-size: 20px; font-weight: 700; color: var(--text);
    font-variant-numeric: tabular-nums; letter-spacing: -0.02em;
  }
  .prog-track {
    height: 5px; border-radius: 999px; background: var(--prog-track); overflow: hidden;
  }
  .prog-fill {
    height: 100%; width: 0%; border-radius: 999px;
    background: var(--prog-fill);
    transition: width 0.24s cubic-bezier(0.22, 1, 0.36, 1);
  }
  .prog-hint { font-size: 11.5px; color: var(--dim); }

  .done-panel {
    display: none; flex-direction: column; align-items: flex-start; gap: 10px;
    margin-top: 14px; padding: 12px 0;
  }
  .done-mark {
    width: 44px; height: 44px; border-radius: 50%;
    background: #10b981; color: #ffffff;
    display: grid; place-items: center; font-size: 21px; font-weight: 700;
    animation: donePop 0.38s cubic-bezier(0.2, 0.9, 0.3, 1.15);
  }
  @keyframes donePop { 0% { transform: scale(0.6); opacity: 0; } 100% { transform: scale(1); opacity: 1; } }
  .done-panel h2 { font-size: 20px; font-weight: 700; color: var(--text); margin-top: 4px; }
  .done-panel p { font-size: 12.5px; color: var(--sub); line-height: 1.55; }

  .err-box {
    display: none; margin-top: 12px; padding: 10px 12px; border-radius: 10px;
    background: rgba(220, 38, 38, 0.09); border: 1px solid rgba(220, 38, 38, 0.26);
    color: #dc2626; font-size: 12px; line-height: 1.45;
  }
  [data-theme="dark"] .err-box { color: #f87171; background: rgba(239, 68, 68, 0.14); }

  .foot { margin-top: auto; display: flex; flex-direction: column; gap: 10px; padding-top: 16px; }
  .cta-btn {
    height: 44px; width: 100%; border-radius: 11px; border: 0;
    background: var(--cta-bg); color: var(--cta-fg);
    font-size: 14px; font-weight: 650; letter-spacing: 0.03em;
    cursor: pointer; box-shadow: var(--cta-shadow);
    transition: transform 0.16s ease, background 0.16s ease, opacity 0.16s ease;
  }
  .cta-btn:hover:not(:disabled) { transform: translateY(-1px); background: var(--cta-hover); }
  .cta-btn:active:not(:disabled) { transform: translateY(0); }
  .cta-btn:disabled { opacity: 0.52; cursor: default; transform: none; }
  .cta-btn.danger { background: #dc2626; color: #ffffff; }
  .cta-btn.danger:hover:not(:disabled) { background: #b91c1c; }
  .foot-note { font-size: 11px; color: var(--dim); text-align: center; }
</style>
</head>
<body>
<div class="shell">
  <aside class="visual" id="dragLeft">
    <img class="visual-bg" src=")HTML";
        h += SetupCover();
        h += R"HTML(" alt="" draggable="false" />
    <div class="visual-vignette"></div>
    <div class="visual-inner">
      <div class="app-icon-frame">
        <img src="data:image/png;base64,)HTML";
        h += SetupBrandIcon();
        h += R"HTML(" alt="" draggable="false" />
      </div>
      <div class="brand-copy">
        <div class="brand-row">
          <span class="brand-title" id="brandTitle">)HTML";
        h += kBrandTitleUtf8;
        h += R"HTML(</span>
          <span class="ver-badge" id="verBadge">v)HTML";
        h += kVersion;
        h += kChannelLabel;
        h += R"HTML(</span>
        </div>
        <div class="brand-sub">)HTML";
        h += U(kBrandLine);
        h += R"HTML(</div>
      </div>
    </div>
  </aside>

  <section class="pane">
    <div class="pane-top" id="dragTop">
      <button class="win-btn" id="btnTheme" title="切换浅色 / 深色">☾</button>
      <button class="win-btn" id="btnMin" title="最小化">─</button>
      <button class="win-btn close" id="btnClose" title="关闭">✕</button>
    </div>

    <div class="pane-body" style="visibility:hidden">
      <div class="head" id="headBox">
        <h1 id="mainTitle">准备就绪</h1>
        <p id="mainSub">选择安装位置后，即可一键完成部署</p>
      </div>

      <div id="installForm">
        <div class="section-lbl">安装位置</div>
        <div class="path-box">
          <input id="dirInput" class="path-input" value="" spellcheck="false" />
          <button class="browse-btn" id="btnBrowse">更改</button>
        </div>
        <div class="path-meta" id="spaceLine">优先安装到非系统盘 · 正在检测可用空间…</div>

        <div class="opts-wrap">
          <div class="section-lbl">快捷方式与启动</div>
          <div class="opt-pills">
            <button type="button" class="opt-pill on" data-k="desktop"><span class="opt-dot">✓</span><span>桌面快捷方式</span></button>
            <button type="button" class="opt-pill on" data-k="startmenu"><span class="opt-dot">✓</span><span>开始菜单</span></button>
            <button type="button" class="opt-pill on" data-k="autostart"><span class="opt-dot">✓</span><span>开机自启</span></button>
          </div>
        </div>
      </div>

      <div id="uninstallForm" class="uninstall-box">
        <div class="section-lbl">卸载选项</div>
        <button type="button" class="opt-pill on" id="keepDataPill" style="align-self:flex-start">
          <span class="opt-dot">✓</span><span>保留个人壁纸库、收藏、主题与壁纸源配置</span>
        </button>
      </div>

      <div id="progPanel" class="prog-panel">
        <div class="prog-top">
          <span class="prog-stage" id="progStage">正在准备…</span>
          <span class="prog-pct" id="progPct">0%</span>
        </div>
        <div class="prog-track"><div class="prog-fill" id="progFill"></div></div>
        <div class="prog-hint" id="progHint">请稍候，安装过程仅需数秒</div>
      </div>

      <div id="donePanel" class="done-panel">
        <div class="done-mark">✓</div>
        <h2 id="doneTitle">安装完成</h2>
        <p id="doneSub">原生低占壁纸引擎与四大旗舰互动壁纸已全部就绪</p>
      </div>

      <div id="errBox" class="err-box"></div>

      <div class="foot">
        <button id="btnMain" class="cta-btn" disabled>立即安装</button>
        <div id="footNote" class="foot-note">覆盖安装将完整保留您的本地收藏、主题与壁纸源</div>
      </div>
    </div>
  </section>
</div>
<script>
(function(){
  const post = (o) => { if (window.chrome && window.chrome.webview) window.chrome.webview.postMessage(JSON.stringify(o)); };
  const opts = { desktop: true, startmenu: true, autostart: true, keepData: true };
  function applyAutoStart(value) {
    if (typeof value !== 'boolean') return;
    opts.autostart = value;
    const pill=document.querySelector('.opt-pill[data-k="autostart"]');
    pill.classList.toggle('on', value);
    pill.querySelector('.opt-dot').textContent=value ? '✓' : '';
  }
  let mode = 'install';
  let phase = 'ready';
  let appName = ')HTML";
        h += kAppNameUtf8;
        h += R"HTML(';
  let verStr = 'v)HTML";
        h += kVersion;
        h += kChannelLabel;
        h += R"HTML(';

  const dirInput = document.getElementById('dirInput');
  const spaceLine = document.getElementById('spaceLine');
  const headBox = document.getElementById('headBox');
  const mainTitle = document.getElementById('mainTitle');
  const mainSub = document.getElementById('mainSub');
  const installForm = document.getElementById('installForm');
  const uninstallForm = document.getElementById('uninstallForm');
  const progPanel = document.getElementById('progPanel');
  const progStage = document.getElementById('progStage');
  const progPct = document.getElementById('progPct');
  const progFill = document.getElementById('progFill');
  const donePanel = document.getElementById('donePanel');
  const doneTitle = document.getElementById('doneTitle');
  const doneSub = document.getElementById('doneSub');
  const errBox = document.getElementById('errBox');
  const btnMain = document.getElementById('btnMain');
  const btnTheme = document.getElementById('btnTheme');
  const footNote = document.getElementById('footNote');

  btnTheme.onclick = () => {
    const next = document.documentElement.dataset.theme === 'dark' ? 'light' : 'dark';
    document.documentElement.dataset.theme = next;
    btnTheme.textContent = next === 'dark' ? '☀' : '☾';
    post({ cmd: 'theme', dark: next === 'dark' });
  };

  ['dragLeft', 'dragTop'].forEach(id => {
    document.getElementById(id).addEventListener('mousedown', (e) => {
      if (e.target.closest('button, input')) return;
      post({ cmd: 'drag' });
    });
  });
  document.getElementById('btnMin').onclick = () => post({ cmd: 'min' });
  document.getElementById('btnClose').onclick = () => post({ cmd: 'close' });
  document.getElementById('btnBrowse').onclick = () => post({ cmd: 'browse', dir: dirInput.value });
  let spaceTimer = null;
  const triggerSpaceCheck = () => {
    clearTimeout(spaceTimer);
    spaceTimer = setTimeout(() => post({ cmd: 'check_space', dir: dirInput.value }), 250);
  };
  dirInput.addEventListener('input', triggerSpaceCheck);
  dirInput.addEventListener('change', () => post({ cmd: 'check_space', dir: dirInput.value }));

  document.querySelectorAll('.opt-pill[data-k]').forEach(el => {
    el.onclick = () => {
      const k = el.dataset.k;
      opts[k] = !opts[k];
      el.classList.toggle('on', opts[k]);
      el.querySelector('.opt-dot').textContent = opts[k] ? '✓' : '';
    };
  });
  const keepPill = document.getElementById('keepDataPill');
  keepPill.onclick = () => {
    opts.keepData = !opts.keepData;
    keepPill.classList.toggle('on', opts.keepData);
    keepPill.querySelector('.opt-dot').textContent = opts.keepData ? '✓' : '';
  };

  btnMain.onclick = () => {
    if (phase === 'working') return;
    errBox.style.display = 'none';
    if (phase === 'done') {
      if (mode === 'uninstall') post({ cmd: 'close' });
      else post({ cmd: 'launch' });
      return;
    }
    phase = 'working';
    btnMain.disabled = true;
    if (mode === 'uninstall') {
      uninstallForm.style.display = 'none';
      progPanel.style.display = 'flex';
      mainTitle.textContent = '正在卸载';
      mainSub.textContent = '正在清理程序文件与快捷方式…';
      progStage.textContent = '正在卸载 ' + appName + '…';
      progPct.textContent = '50%';
      progFill.style.width = '50%';
      btnMain.textContent = '正在卸载…';
      post({ cmd: 'start_uninstall', keepUserData: opts.keepData });
    } else {
      installForm.style.display = 'none';
      progPanel.style.display = 'flex';
      mainTitle.textContent = mode === 'upgrade' ? '正在升级' : '正在安装';
      mainSub.textContent = '正在写入核心引擎与四大互动壁纸资源';
      btnMain.textContent = '安装中…';
      post({
        cmd: 'start_install',
        dir: dirInput.value.trim(),
        desktop: opts.desktop,
        startmenu: opts.startmenu,
        autostart: opts.autostart
      });
    }
  };

  const updateSpaceLine = (freeSpace, freeBytes) => {
    const reqBytes = 300 * 1024 * 1024;
    const low = typeof freeBytes === 'number' && freeBytes > 0 && freeBytes < reqBytes;
    if (low) {
      spaceLine.textContent = '目标盘可用空间仅 ' + freeSpace + ' / 本软件约需 300 MB（空间不足，请更换目录）';
      spaceLine.style.color = '#ef4444';
      if (phase === 'ready' && mode !== 'uninstall') btnMain.disabled = true;
    } else {
      spaceLine.textContent = '目标盘可用 ' + (freeSpace || '检测中') + ' / 本软件约需 300 MB';
      spaceLine.style.color = '';
      if (phase === 'ready' && mode !== 'uninstall') btnMain.disabled = false;
    }
  };

  window.__setupEvent = (ev) => {
    if (!ev || !ev.type) return;
    if (ev.type === 'init') {
      mode = ev.mode || 'install';
      document.querySelector('.pane-body').style.visibility = 'visible';
      applyAutoStart(ev.autostart);
      btnMain.disabled=false;
      if (ev.appName) appName = ev.appName;
      if (ev.version) {
        verStr = 'v' + ev.version;
        document.getElementById('verBadge').textContent = verStr;
      }
      if (ev.brandTitle) document.getElementById('brandTitle').textContent = ev.brandTitle;
      if (ev.dir) dirInput.value = ev.dir;
      if (ev.freeSpace) updateSpaceLine(ev.freeSpace, ev.freeBytes);
      if (mode === 'upgrade') {
        mainTitle.textContent = '覆盖升级';
        mainSub.textContent = '将平滑升级至 ' + appName + ' ' + verStr + '，完整保留个人数据';
        btnMain.textContent = '立即覆盖升级';
      } else if (mode === 'uninstall') {
        mainTitle.textContent = '卸载 ' + appName;
        mainSub.textContent = '将移除本版程序、快捷方式和开机启动项';
        installForm.style.display = 'none';
        uninstallForm.style.display = 'flex';
        btnMain.textContent = '确认卸载';
        btnMain.classList.add('danger');
        footNote.textContent = ev.dir;
        footNote.title = ev.dir;
        Object.assign(footNote.style,{overflow:'hidden',textOverflow:'ellipsis',whiteSpace:'nowrap'});
      }
    } else if (ev.type === 'dir') {
      if (ev.dir) dirInput.value = ev.dir;
      if (ev.freeSpace) updateSpaceLine(ev.freeSpace, ev.freeBytes);
    } else if (ev.type === 'progress') {
      const p = Math.max(0, Math.min(100, Number(ev.pct || 0)));
      progPct.textContent = p + '%';
      progFill.style.width = p + '%';
      if (ev.stage) progStage.textContent = ev.stage;
    } else if (ev.type === 'done') {
      if (ev.ok) {
        phase = 'done';
        progPanel.style.display = 'none';
        headBox.style.display = 'none';
        donePanel.style.display = 'flex';
        btnMain.disabled = false;
        btnMain.classList.remove('danger');
        if (mode === 'uninstall') {
          doneTitle.textContent = appName + ' 已卸载';
          doneSub.textContent = '相关程序文件、快捷方式与注册表项已清理完毕';
          btnMain.textContent = '关闭窗口';
        } else {
          doneTitle.textContent = '安装完成';
          doneSub.textContent = appName + ' ' + verStr + ' 已准备就绪，点击下方按钮立即开启';
          btnMain.textContent = '立即开启';
        }
      } else {
        phase = 'ready';
        btnMain.disabled = false;
        progPanel.style.display = 'none';
        mainTitle.textContent = mode === 'uninstall' ? ('卸载 ' + appName) : (mode === 'upgrade' ? '覆盖升级' : '准备就绪');
        if (mode === 'uninstall') uninstallForm.style.display = 'flex';
        else installForm.style.display = 'flex';
        btnMain.textContent = mode === 'uninstall' ? '重试卸载' : '重试安装';
        errBox.style.display = 'block';
        errBox.textContent = ev.error || '操作失败，请重试';
      }
    }
  };
  post({ cmd: 'ready' });
})();
</script>
</body>
</html>)HTML";
        return h;
    }();
    return html;
}

// ------------------------------------------------------------ Setup Window (WebView2 + Matching Split-Pane GDI+ Fallback)

struct SetupApp {
    HINSTANCE hinst = nullptr;
    HWND hwnd = nullptr;
    bool isUpgrade = false;
    bool isUninstall = false;
    bool useFallbackUi = false;
    bool fbDark = false;
    std::wstring installDir;
    std::wstring tempDir;
    HMODULE wvLoader = nullptr;

    ICoreWebView2Environment* env = nullptr;
    ICoreWebView2Controller* ctrl = nullptr;
    ICoreWebView2* wv = nullptr;

#ifdef PAPA_OFFICIAL_BUILD
    Microsoft::WRL::ComPtr<IStream> shafaStream; // GDI+ retains its stream until image destruction.
#endif
    std::unique_ptr<Gdiplus::Image> fbBgImg;
    std::unique_ptr<Gdiplus::Image> fbIconImg;

    // Matching split-pane GDI+ fallback state
    bool fbOptDesk = true;
    bool fbOptStart = true;
    bool fbOptAuto = true;
    bool fbOptKeepData = true;
    int fbHoverId = 0; // 1=theme, 2=min, 3=close, 4=browse, 5=desk, 6=start, 7=auto, 8=go
    int fbPct = 0;
    std::wstring fbStage = L"准备就绪";
    bool fbDone = false;
    bool fbWorking = false;

    std::mutex mu;
    int curPct = 0;
    std::string curStage;
    std::string lastErr;

    void PostWeb(const Json& ev) {
        if (!wv) return;
        std::wstring js = L"window.__setupEvent && window.__setupEvent(" + W(ev.Dump()) + L");";
        wv->ExecuteScript(js.c_str(), nullptr);
    }

    void SendInit() {
        uint64_t fb = FreeSpaceBytesForPath(installDir);
        Json j = Json::Obj();
        j.SetS("type", "init");
        j.SetS("edition", kEditionKey);
        j.SetS("version", std::string(kVersion) + kChannelLabel);
        j.SetS("appName", kAppNameUtf8);
        j.SetS("brandTitle", kBrandTitleUtf8);
        j.SetS("mode", isUninstall ? "uninstall" : (isUpgrade ? "upgrade" : "install"));
        j.SetB("autostart", fbOptAuto);
        j.SetS("dir", U(installDir));
        j.SetS("freeSpace", FormatBytesGb(fb));
        j.SetN("freeBytes", (double)fb);
        PostWeb(j);
    }

    std::wstring BrowseFolder(const std::wstring& cur) {
        IFileDialog* pfd = nullptr;
        std::wstring result = cur;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd)))) {
            DWORD opts = 0;
            pfd->GetOptions(&opts);
            pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
            std::wstring dlgTitle = std::wstring(L"选择") + kAppNameW + L"安装目录";
            pfd->SetTitle(dlgTitle.c_str());
            if (SUCCEEDED(pfd->Show(hwnd))) {
                IShellItem* psi = nullptr;
                if (SUCCEEDED(pfd->GetResult(&psi))) {
                    PWSTR p = nullptr;
                    if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                        std::wstring picked(p);
                        if (picked.size() <= 3 || picked.find(kDefaultFolderNameW) == std::wstring::npos) {
                            picked = JoinW(picked, kDefaultFolderNameW);
                        }
                        result = picked;
                        CoTaskMemFree(p);
                    }
                    psi->Release();
                }
            }
            pfd->Release();
        }
        return result;
    }

    void StartInstallAsync(InstallOptions opt) {
        if (isUninstall || fbWorking || fbDone) return;
        installDir = opt.installDir;
        fbWorking = true;
        std::thread([this, opt]() mutable {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            const auto current = KnownInstallLocation();
            const auto selected = CanonicalPathW(opt.installDir);
            if (!current.empty() && !selected.empty() && LowerW(current)!=LowerW(selected)) {
                const auto prompt=std::wstring(L"迁移程序到新目录吗？\n\n原目录  ")+current+L"\n新目录  "+selected+
                    L"\n\n新版写入并核对成功后，才会清理旧目录中可确认的程序文件。"
                    L"\n设置、收藏、作品和已下载的壁纸留在原处，新版继续使用。"
                    L"\n\n选择“否”将取消本次安装。";
                if (MessageBoxW(hwnd,prompt.c_str(),L"迁移安装目录",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES) {
                    { std::lock_guard<std::mutex> g(mu); lastErr="已取消迁移，原安装未更改。可选择原目录进行更新。"; }
                    PostMessageW(hwnd,WM_SETUP_DONE,0,0);
                    CoUninitialize();
                    return;
                }
                opt.moveFrom=current;
            }
            std::string err;
            bool ok = RunInstallJob(opt, [this](int pct, const std::string& stage) {
                {
                    std::lock_guard<std::mutex> g(mu);
                    curPct = pct;
                    curStage = stage;
                }
                PostMessageW(hwnd, WM_SETUP_PROGRESS, (WPARAM)pct, 0);
            }, err);
            {
                std::lock_guard<std::mutex> g(mu);
                lastErr = err;
            }
            PostMessageW(hwnd, WM_SETUP_DONE, ok ? 1 : 0, 0);
            CoUninitialize();
        }).detach();
    }

    void StartUninstallAsync(bool keepUserData) {
        if (!isUninstall || fbWorking || fbDone) return;
        fbWorking = true;
        std::thread([this, keepUserData]() {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::string err;
            bool ok = RunUninstallJob(keepUserData, err);
            {
                std::lock_guard<std::mutex> g(mu);
                lastErr = err;
            }
            PostMessageW(hwnd, WM_SETUP_UNINSTALL_DONE, ok ? 1 : 0, 0);
            CoUninitialize();
        }).detach();
    }

    void LaunchInstalledApp() {
        std::wstring exe = JoinW(installDir, kExeNameW);
        if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, installDir.c_str(), SW_SHOWNORMAL);
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }

    static void AddRoundedRectPath(GraphicsPath& path, float x, float y, float w, float h, float r) {
        float d = r * 2.0f;
        if (d > w) d = w;
        if (d > h) d = h;
        path.AddArc(x, y, d, d, 180.0f, 90.0f);
        path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
        path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
        path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
        path.CloseFigure();
    }

    struct FbRects {
        RectF rTheme, rMin, rClose, rPathBox, rBrowse, rChk1, rChk2, rChk3, rGo;
    };

    FbRects ComputeFbRects(float cw, float ch) const {
        FbRects r{};
        float s = cw / 760.0f;
        float leftW = 296.0f * s;
        float rx = leftW + 34.0f * s;
        float rw = cw - rx - 34.0f * s;
        r.rTheme = RectF(cw - 110.0f * s, 9.0f * s, 30.0f * s, 30.0f * s);
        r.rMin   = RectF(cw - 76.0f * s, 9.0f * s, 30.0f * s, 30.0f * s);
        r.rClose = RectF(cw - 42.0f * s, 9.0f * s, 30.0f * s, 30.0f * s);
        r.rPathBox = RectF(rx, 168.0f * s, rw, 44.0f * s);
        r.rBrowse  = RectF(rx + rw - 66.0f * s, 173.0f * s, 60.0f * s, 34.0f * s);
        r.rChk1 = RectF(rx, 268.0f * s, 122.0f * s, 34.0f * s);
        r.rChk2 = RectF(rx + 130.0f * s, 268.0f * s, 102.0f * s, 34.0f * s);
        r.rChk3 = RectF(rx + 240.0f * s, 268.0f * s, 102.0f * s, 34.0f * s);
        r.rGo   = RectF(rx, ch - 84.0f * s, rw, 44.0f * s);
        return r;
    }

    int HitTestFallback(int x, int y) const {
        RECT rc{}; GetClientRect(hwnd, &rc);
        auto r = ComputeFbRects((float)rc.right, (float)rc.bottom);
        PointF pt((float)x, (float)y);
        if (r.rTheme.Contains(pt)) return 1;
        if (r.rMin.Contains(pt)) return 2;
        if (r.rClose.Contains(pt)) return 3;
        if (!fbWorking && !fbDone) {
            if (!isUninstall) {
                if (r.rBrowse.Contains(pt)) return 4;
                if (r.rChk1.Contains(pt)) return 5;
                if (r.rChk2.Contains(pt)) return 6;
                if (r.rChk3.Contains(pt)) return 7;
            } else {
                float s = (float)rc.right / 760.0f;
                RectF rKeep(r.rChk1.X, 178.0f * s, r.rPathBox.Width, 36.0f * s);
                if (rKeep.Contains(pt)) return 5;
            }
        }
        if (r.rGo.Contains(pt)) return 8;
        return 0;
    }

    void CreateFallbackControls() {
        useFallbackUi = true;
#ifdef PAPA_OFFICIAL_BUILD
        if (!fbBgImg) {
            shafaStream.Attach(OpenShafaImage());
            if (shafaStream) fbBgImg.reset(Gdiplus::Image::FromStream(shafaStream.Get()));
            if (fbBgImg && fbBgImg->GetLastStatus() != Gdiplus::Ok) fbBgImg.reset();
        }
#else
        if (!fbBgImg) fbBgImg = LoadGdipImageFromBase64(cc_setup_assets::BgJpegBase64());
#endif
        if (!fbIconImg) fbIconImg = LoadGdipImageFromBase64(SetupBrandIcon());
        InvalidateRect(hwnd, nullptr, TRUE);
    }

    void PaintFallback(HDC hdc) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int cw = std::max(1, (int)rc.right);
        int ch = std::max(1, (int)rc.bottom);
        float s = (float)cw / 760.0f;
        float leftW = 296.0f * s;

        Bitmap bmp(cw, ch, PixelFormat32bppARGB);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

        // Right pane background (warm light default, refined obsidian dark toggle)
        Color cPaneBg  = fbDark ? Color(255, 18, 20, 26)   : Color(255, 250, 249, 246);
        Color cSurface = fbDark ? Color(255, 27, 30, 38)   : Color(255, 241, 240, 236);
        Color cText    = fbDark ? Color(255, 243, 245, 248): Color(255, 20, 22, 26);
        Color cSub     = fbDark ? Color(255, 158, 165, 179): Color(255, 92, 97, 108);
        Color cDim     = fbDark ? Color(255, 111, 118, 133): Color(255, 138, 143, 154);
        Color cBorder  = fbDark ? Color(28, 255, 255, 255) : Color(26, 20, 22, 26);
        Color cCtaBg   = fbDark ? Color(255, 243, 245, 248): Color(255, 20, 22, 26);
        Color cCtaFg   = fbDark ? Color(255, 18, 20, 26)   : Color(255, 255, 255, 255);

#ifdef PAPA_OFFICIAL_BUILD
        cPaneBg  = fbDark ? Color(255,40,30,25) : Color(255,255,250,241);
        cSurface = fbDark ? Color(255,55,41,33) : Color(255,255,253,249);
        cText    = fbDark ? Color(255,255,243,228) : Color(255,65,38,22);
        cSub     = fbDark ? Color(255,228,196,166) : Color(255,121,84,59);
        cDim     = fbDark ? Color(255,207,180,159) : Color(255,135,102,79);
        cCtaBg   = fbDark ? Color(255,255,180,120) : Color(255,173,70,22);
#endif
        SolidBrush bPaneBg(cPaneBg);
        g.FillRectangle(&bPaneBg, 0, 0, cw, ch);
#ifdef PAPA_OFFICIAL_BUILD
        LinearGradientBrush wash(PointF(0, 0), PointF(leftW + 40*s, 0),
            fbDark ? Color(255,81,51,36) : Color(255,255,231,191), cPaneBg);
        g.FillRectangle(&wash, 0.0f, 0.0f, leftW + 40*s, (float)ch);
#endif

        FontFamily ff(L"Microsoft YaHei UI");
        Font fBrand(&ff, 22.0f * s, FontStyleBold, UnitPixel);
        Font fH1(&ff, 24.0f * s, FontStyleBold, UnitPixel);
        Font fBody(&ff, 13.0f * s, FontStyleRegular, UnitPixel);
        Font fLabel(&ff, 11.5f * s, FontStyleBold, UnitPixel);
        Font fPill(&ff, 11.5f * s, FontStyleRegular, UnitPixel);
        Font fBtn(&ff, 14.0f * s, FontStyleBold, UnitPixel);

        SolidBrush bWhite(Color(255, 255, 255, 255));
        SolidBrush bWhiteSub(Color(210, 255, 255, 255));
        SolidBrush bText(cText);
        SolidBrush bSub(cSub);
        SolidBrush bDim(cDim);
        StringFormat sfCenter; sfCenter.SetAlignment(StringAlignmentCenter); sfCenter.SetLineAlignment(StringAlignmentCenter);
        StringFormat sfLeftMid; sfLeftMid.SetAlignment(StringAlignmentNear); sfLeftMid.SetLineAlignment(StringAlignmentCenter);
        sfLeftMid.SetTrimming(StringTrimmingEllipsisPath);

        // 1. Left Editorial Visual Showcase (296px)
        {
            g.SetClip(RectF(0, 0, leftW, (float)ch));
            if (fbBgImg) {
#ifdef PAPA_OFFICIAL_BUILD
                const REAL pixels = (REAL)fbBgImg->GetHeight();
                RectF portrait(32*s, 52*s, 238*s, 238*s);
                SolidBrush paper(cSurface);
                g.FillEllipse(&paper, 27*s, 47*s, 248*s, 248*s);
                GraphicsPath mask;
                mask.AddEllipse(portrait);
                const auto state = g.Save();
                g.SetClip(&mask, CombineModeIntersect);
                g.DrawImage(fbBgImg.get(), portrait, fbBgImg->GetWidth() - pixels, 0.f, pixels, pixels, UnitPixel);
                g.Restore(state);
                Pen trim(Color(168, 220, 149, 80), s);
                trim.SetDashStyle(DashStyleDash);
                g.DrawEllipse(&trim, 22*s, 42*s, 258*s, 258*s);
#else
                g.DrawImage(fbBgImg.get(), RectF(0, 0, leftW, (float)ch));
#endif
            } else {
                LinearGradientBrush fbGrad(PointF(0, 0), PointF(leftW, (float)ch), Color(255, 44, 38, 34), Color(255, 22, 20, 18));
                g.FillRectangle(&fbGrad, 0.0f, 0.0f, leftW, (float)ch);
            }
#ifdef PAPA_OFFICIAL_BUILD
            const REAL iconX = 46 * s, iconY = 335 * s;
#else
            LinearGradientBrush vig(PointF(0, 0), PointF(0, (float)ch), Color(85, 14, 13, 12), Color(216, 14, 13, 12));
            g.FillRectangle(&vig, 0.0f, 0.0f, leftW, (float)ch);
            const REAL iconX = 24 * s, iconY = 22 * s;
#endif

            // Brand mark
            if (fbIconImg) {
                GraphicsPath ip; AddRoundedRectPath(ip, iconX, iconY, 40 * s, 40 * s, 10 * s);
                Region oldClip; g.GetClip(&oldClip);
                g.SetClip(&ip, CombineModeIntersect);
                g.DrawImage(fbIconImg.get(), RectF(iconX, iconY, 40 * s, 40 * s));
                g.SetClip(&oldClip);
                Pen ipen(Color(75, 255, 255, 255), 1.0f);
                g.DrawPath(&ipen, &ip);
            }
            // Bottom-left editorial typography
#ifdef PAPA_OFFICIAL_BUILD
            g.DrawString(kBrandTitleW, -1, &fBrand, PointF(96*s, 329*s), &bText);
            const std::wstring versionCaption = std::wstring(L"v") + kVersionW + kChannelLabelW;
            g.DrawString(versionCaption.c_str(), -1, &fPill, PointF(194*s, 337*s), &bSub);
            g.DrawString(kBrandLine, -1, &fPill, PointF(96*s, 360*s), &bSub);
#else
            g.DrawString(kBrandTitleW, -1, &fBrand, PointF(24 * s, ch - 92 * s), &bWhite);
            std::wstring verTxt = std::wstring(L"v") + kVersionW;
            GraphicsPath vp; AddRoundedRectPath(vp, 24 * s, ch - 58 * s, 104 * s, 20 * s, 10 * s);
            SolidBrush vbg(Color(52, 255, 255, 255)); g.FillPath(&vbg, &vp);
            g.DrawString(verTxt.c_str(), -1, &fPill, RectF(24 * s, ch - 58 * s, 104 * s, 20 * s), &sfCenter, &bWhite);
            g.DrawString(kBrandLine, -1, &fPill, PointF(24 * s, ch - 32 * s), &bWhiteSub);
#endif
            g.ResetClip();
        }

        // 2. Right Minimal Clean Install Pane (464px)
        auto r = ComputeFbRects((float)cw, (float)ch);
        auto drawWinBtn = [&](const RectF& br, const wchar_t* glyph, bool hov, bool isClose) {
            if (hov) {
                GraphicsPath bp; AddRoundedRectPath(bp, br.X, br.Y, br.Width, br.Height, 8 * s);
                SolidBrush bb(isClose ? Color(240, 220, 38, 38) : (fbDark ? Color(28, 255, 255, 255) : Color(20, 20, 22, 26)));
                g.FillPath(&bb, &bp);
            }
            SolidBrush fg(hov && isClose ? Color(255, 255, 255, 255) : cSub);
            g.DrawString(glyph, -1, &fBody, br, &sfCenter, &fg);
        };
        drawWinBtn(r.rTheme, fbDark ? L"☀" : L"☾", fbHoverId == 1, false);
        drawWinBtn(r.rMin, L"─", fbHoverId == 2, false);
        drawWinBtn(r.rClose, L"✕", fbHoverId == 3, true);

        float rx = leftW + 34.0f * s;
        float rw = cw - rx - 34.0f * s;

        if (fbDone) {
            GraphicsPath dm; dm.AddEllipse(rx, 118 * s, 44 * s, 44 * s);
            SolidBrush db(Color(255, 16, 185, 129)); g.FillPath(&db, &dm);
            g.DrawString(L"✓", -1, &fBrand, RectF(rx, 118 * s, 44 * s, 44 * s), &sfCenter, &bWhite);
            g.DrawString(isUninstall ? L"卸载完成" : L"安装完成", -1, &fH1, PointF(rx, 178 * s), &bText);
            std::wstring subDone = isUninstall
                ? L"程序文件、快捷方式与注册表项已清理完毕"
                : (std::wstring(kAppNameW) + L" v" + kVersionW + L" 已准备就绪");
            g.DrawString(subDone.c_str(), -1, &fBody, PointF(rx, 214 * s), &bSub);
        } else if (fbWorking) {
            g.DrawString(isUninstall ? L"正在卸载" : (isUpgrade ? L"正在升级" : L"正在安装"), -1, &fH1, PointF(rx, 62 * s), &bText);
            g.DrawString(fbStage.c_str(), -1, &fBody, PointF(rx, 168 * s), &bText);
            std::wstring pctTxt = std::to_wstring(fbPct) + L"%";
            g.DrawString(pctTxt.c_str(), -1, &fBrand, RectF(rx + rw - 84 * s, 160 * s, 84 * s, 28 * s), &sfCenter, &bText);
            GraphicsPath trk; AddRoundedRectPath(trk, rx, 202 * s, rw, 5 * s, 2.5f * s);
            SolidBrush trkB(cBorder); g.FillPath(&trkB, &trk);
            if (fbPct > 0) {
                float fw = std::max(8.0f * s, rw * (std::min(100, fbPct) / 100.0f));
                GraphicsPath fl; AddRoundedRectPath(fl, rx, 202 * s, fw, 5 * s, 2.5f * s);
                SolidBrush flB(cCtaBg); g.FillPath(&flB, &fl);
            }
        } else {
            const wchar_t* headTxt = isUninstall ? L"卸载程序" : (isUpgrade ? L"覆盖升级" : L"准备就绪");
            std::wstring headSub = isUninstall
                ? (std::wstring(L"将移除 ") + kAppNameW + L" 的程序文件与快捷方式")
                : (std::wstring(L"将安装 ") + kAppNameW + L" v" + kVersionW + kChannelLabelW);
            g.DrawString(headTxt, -1, &fH1, PointF(rx, 58 * s), &bText);
            g.DrawString(headSub.c_str(), -1, &fBody, PointF(rx, 94 * s), &bSub);

            if (!isUninstall) {
                g.DrawString(L"安装位置", -1, &fLabel, PointF(rx, 146 * s), &bSub);
                GraphicsPath pp; AddRoundedRectPath(pp, r.rPathBox.X, r.rPathBox.Y, r.rPathBox.Width, r.rPathBox.Height, 12 * s);
                SolidBrush pb(cSurface); g.FillPath(&pb, &pp);
                Pen ppen(cBorder, 1.0f); g.DrawPath(&ppen, &pp);
                RectF pTxt(r.rPathBox.X + 14 * s, r.rPathBox.Y, r.rPathBox.Width - 88 * s, r.rPathBox.Height);
                g.DrawString(installDir.c_str(), -1, &fBody, pTxt, &sfLeftMid, &bText);

                GraphicsPath brp; AddRoundedRectPath(brp, r.rBrowse.X, r.rBrowse.Y, r.rBrowse.Width, r.rBrowse.Height, 9 * s);
                SolidBrush brb(fbHoverId == 4 ? cSurface : cPaneBg); g.FillPath(&brb, &brp);
                g.DrawPath(&ppen, &brp);
                g.DrawString(L"更改", -1, &fLabel, r.rBrowse, &sfCenter, &bText);

                std::wstring sp = L"优先安装到非系统盘 · 可用空间 " + W(FormatBytesGb(FreeSpaceBytesForPath(installDir)));
                g.DrawString(sp.c_str(), -1, &fPill, PointF(rx, 220 * s), &bDim);

                g.DrawString(L"快捷方式与启动", -1, &fLabel, PointF(rx, 246 * s), &bSub);
                auto drawChk = [&](const RectF& cr, const wchar_t* lbl, bool on) {
                    GraphicsPath kp; AddRoundedRectPath(kp, cr.X, cr.Y, cr.Width, cr.Height, 17 * s);
                    if (on) { SolidBrush kb(cSurface); g.FillPath(&kb, &kp); }
                    Pen kpen(cBorder, 1.0f); g.DrawPath(&kpen, &kp);
                    RectF bx(cr.X + 10 * s, cr.Y + (cr.Height - 14 * s) * 0.5f, 14 * s, 14 * s);
                    if (on) {
                        SolidBrush onb(cCtaBg); g.FillEllipse(&onb, bx);
                        SolidBrush fg(cCtaFg); g.DrawString(L"✓", -1, &fPill, bx, &sfCenter, &fg);
                    } else {
                        Pen offp(cDim, 1.3f); g.DrawEllipse(&offp, bx);
                    }
                    g.DrawString(lbl, -1, &fPill, RectF(cr.X + 29 * s, cr.Y, cr.Width - 34 * s, cr.Height), &sfLeftMid, &bText);
                };
                drawChk(r.rChk1, L"桌面快捷方式", fbOptDesk);
                drawChk(r.rChk2, L"开始菜单", fbOptStart);
                drawChk(r.rChk3, L"开机自启", fbOptAuto);
            } else {
                RectF rKeep(rx, 178 * s, rw, 36 * s);
                GraphicsPath kp; AddRoundedRectPath(kp, rKeep.X, rKeep.Y, rKeep.Width, rKeep.Height, 18 * s);
                SolidBrush kb(cSurface); g.FillPath(&kb, &kp);
                g.DrawString(fbOptKeepData ? L"✓  保留个人壁纸库、收藏、主题与壁纸源配置" : L"○  同时清理个人壁纸库与配置",
                             -1, &fBody, RectF(rKeep.X + 14 * s, rKeep.Y, rKeep.Width - 20 * s, rKeep.Height), &sfLeftMid, &bText);
            }
            if (!lastErr.empty()) {
                RectF errR(rx, 314 * s, rw, 52 * s);
                GraphicsPath ep; AddRoundedRectPath(ep, errR.X, errR.Y, errR.Width, errR.Height, 10 * s);
                SolidBrush eb(fbDark ? Color(40, 239, 68, 68) : Color(26, 220, 38, 38));
                g.FillPath(&eb, &ep);
                Pen epen(Color(90, 220, 38, 38), 1.0f); g.DrawPath(&epen, &ep);
                SolidBrush efg(fbDark ? Color(255, 248, 113, 113) : Color(255, 185, 28, 28));
                StringFormat sfErr; sfErr.SetAlignment(StringAlignmentNear); sfErr.SetLineAlignment(StringAlignmentCenter);
                std::wstring errW = W(lastErr);
                g.DrawString(errW.c_str(), -1, &fPill, RectF(errR.X + 10 * s, errR.Y + 2 * s, errR.Width - 20 * s, errR.Height - 4 * s), &sfErr, &efg);
            }
        }

        // Primary CTA Button (refined obsidian / snow-white, zero rainbow neon)
        {
            GraphicsPath gp; AddRoundedRectPath(gp, r.rGo.X, r.rGo.Y, r.rGo.Width, r.rGo.Height, 11 * s);
            Color btnCol = (isUninstall && !fbDone) ? Color(255, 220, 38, 38) : cCtaBg;
            Color btnTxtCol = (isUninstall && !fbDone) ? Color(255, 255, 255, 255) : cCtaFg;
            SolidBrush gb(btnCol); g.FillPath(&gb, &gp);
            SolidBrush tfg(btnTxtCol);
            const wchar_t* btnTxt = fbWorking ? (isUninstall ? L"卸载中…" : L"安装中…")
                                              : (fbDone ? (isUninstall ? L"关闭窗口" : L"立即开启")
                                                        : (isUninstall ? L"确认卸载" : (isUpgrade ? L"立即覆盖升级" : L"立即安装")));
            g.DrawString(btnTxt, -1, &fBtn, r.rGo, &sfCenter, &tfg);
            g.DrawString(isUninstall ? L"确认后将移除本版程序和快捷方式" : L"覆盖安装将完整保留您的本地收藏、主题与壁纸源", -1, &fPill,
                         RectF(rx, ch - 30 * s, rw, 18 * s), &sfCenter, &bDim);
        }

        Pen winBorder(cBorder, 1.0f);
        g.DrawRectangle(&winBorder, 0.5f, 0.5f, cw - 1.0f, ch - 1.0f);

        Graphics gScreen(hdc);
        gScreen.DrawImage(&bmp, 0, 0);
    }

    bool TryInitWebView2() {
        wchar_t tmp[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmp);
        tempDir = JoinW(tmp, L"PapaSetup_" + std::to_wstring(GetCurrentProcessId()));
        EnsureDirsW(tempDir);
        std::wstring dllPath = JoinW(tempDir, L"WebView2Loader.dll");

        if (!isUninstall) {
            EmbeddedZip zip;
            std::string err;
            if (zip.OpenSelf(err)) zip.ExtractSingleNamed("webview2loader.dll", dllPath);
        }
        if (GetFileAttributesW(dllPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            std::wstring localDll = JoinW(DirOf(SelfExePath()), L"WebView2Loader.dll");
            if (GetFileAttributesW(localDll.c_str()) != INVALID_FILE_ATTRIBUTES) {
                CopyFileW(localDll.c_str(), dllPath.c_str(), FALSE);
            }
        }
        if (GetFileAttributesW(dllPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            wvLoader = LoadLibraryW(dllPath.c_str());
        }
        if (!wvLoader) wvLoader = LoadLibraryW(L"WebView2Loader.dll");
        if (!wvLoader) return false;

        using FnCreateEnv = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                                     ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
        auto fn = reinterpret_cast<FnCreateEnv>(GetProcAddress(wvLoader, "CreateCoreWebView2EnvironmentWithOptions"));
        if (!fn) return false;

        std::wstring userData = JoinW(tempDir, L"wv2");
        EnsureDirsW(userData);
        HRESULT hr = fn(nullptr, userData.c_str(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [this](HRESULT hrEnv, ICoreWebView2Environment* envPtr) -> HRESULT {
                    if (FAILED(hrEnv) || !envPtr) {
                        PostMessageW(hwnd, WM_SETUP_WEBVIEW_FALLBACK, 0, 0);
                        return S_OK;
                    }
                    env = envPtr;
                    env->AddRef();
                    env->CreateCoreWebView2Controller(hwnd,
                        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                            [this](HRESULT hrCtrl, ICoreWebView2Controller* c) -> HRESULT {
                                if (FAILED(hrCtrl) || !c) {
                                    PostMessageW(hwnd, WM_SETUP_WEBVIEW_FALLBACK, 0, 0);
                                    return S_OK;
                                }
                                ctrl = c;
                                ctrl->AddRef();
                                ctrl->get_CoreWebView2(&wv);
                                RECT rc{}; GetClientRect(hwnd, &rc);
                                ctrl->put_Bounds(rc);
                                ctrl->put_IsVisible(TRUE);

                                ICoreWebView2Settings* st = nullptr;
                                if (wv && SUCCEEDED(wv->get_Settings(&st)) && st) {
                                    st->put_AreDefaultContextMenusEnabled(FALSE);
                                    st->put_AreDevToolsEnabled(FALSE);
                                    st->put_IsStatusBarEnabled(FALSE);
                                    st->Release();
                                }
                                EventRegistrationToken tok{};
                                wv->add_WebMessageReceived(
                                    Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                        [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                            LPWSTR raw = nullptr;
                                            if (SUCCEEDED(args->TryGetWebMessageAsString(&raw)) && raw) {
                                                OnWebMessage(U(raw));
                                                CoTaskMemFree(raw);
                                            }
                                            return S_OK;
                                        }).Get(), &tok);
#ifdef PAPA_OFFICIAL_BUILD
                                if (FAILED(RegisterShafaImage(wv, env))) {
                                    ctrl->put_IsVisible(FALSE);
                                    PostMessageW(hwnd, WM_SETUP_WEBVIEW_FALLBACK, 0, 0);
                                    return S_OK;
                                }
#endif
                                wv->NavigateToString(W(GetInstallerHtml()).c_str());
                                return S_OK;
                            }).Get());
                    return S_OK;
                }).Get());
        return SUCCEEDED(hr);
    }

    void OnWebMessage(const std::string& raw) {
        bool ok = false;
        Json msg = Json::Parse(raw, &ok);
        if (!ok || !msg.isObj()) return;
        std::string cmd = msg.Str("cmd", "");
        if (cmd == "ready") {
            SendInit();
        } else if (cmd == "theme") {
            BOOL dark = msg.Bool("dark", false) ? TRUE : FALSE;
            DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
        } else if (cmd == "drag") {
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        } else if (cmd == "min") {
            ShowWindow(hwnd, SW_MINIMIZE);
        } else if (cmd == "close") {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        } else if (cmd == "browse") {
            std::wstring cur = W(msg.Str("dir", U(installDir)));
            installDir = BrowseFolder(cur);
            uint64_t fb = FreeSpaceBytesForPath(installDir);
            Json j = Json::Obj();
            j.SetS("type", "dir");
            j.SetS("dir", U(installDir));
            j.SetS("freeSpace", FormatBytesGb(fb));
            j.SetN("freeBytes", (double)fb);
            PostWeb(j);
        } else if (cmd == "check_space") {
            std::wstring cur = W(msg.Str("dir", U(installDir)));
            if (!cur.empty()) installDir = cur;
            uint64_t fb = FreeSpaceBytesForPath(installDir);
            Json j = Json::Obj();
            j.SetS("type", "dir");
            j.SetS("dir", U(installDir));
            j.SetS("freeSpace", FormatBytesGb(fb));
            j.SetN("freeBytes", (double)fb);
            PostWeb(j);
        } else if (cmd == "start_install") {
            InstallOptions opt;
            opt.installDir = W(msg.Str("dir", U(installDir)));
            if (opt.installDir.empty()) opt.installDir = SmartDefaultInstallDir();
            opt.createDesktopShortcut = msg.Bool("desktop", true);
            opt.createStartMenu = msg.Bool("startmenu", true);
            opt.autoStart = msg.Bool("autostart", fbOptAuto);
            StartInstallAsync(opt);
        } else if (cmd == "start_uninstall") {
            StartUninstallAsync(msg.Bool("keepUserData", true));
        } else if (cmd == "launch") {
            LaunchInstalledApp();
        }
    }

    static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
        SetupApp* self = reinterpret_cast<SetupApp*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (m == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = reinterpret_cast<SetupApp*>(cs->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return DefWindowProcW(h, m, wp, lp);
        }
        if (!self) return DefWindowProcW(h, m, wp, lp);

        switch (m) {
            case WM_SIZE:
                if (self->ctrl) {
                    RECT rc{}; GetClientRect(h, &rc);
                    self->ctrl->put_Bounds(rc);
                }
                return 0;
            case WM_NCHITTEST:
                if (self->useFallbackUi) {
                    POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                    ScreenToClient(h, &pt);
                    RECT rc{}; GetClientRect(h, &rc);
                    float s = rc.right / 760.0f;
                    if ((pt.x < (int)(296 * s) || pt.y < (int)(48 * s)) && self->HitTestFallback(pt.x, pt.y) == 0) {
                        return HTCAPTION;
                    }
                }
                break;
            case WM_MOUSEMOVE:
                if (self->useFallbackUi) {
                    int hid = self->HitTestFallback(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                    if (hid != self->fbHoverId) {
                        self->fbHoverId = hid;
                        InvalidateRect(h, nullptr, FALSE);
                    }
                    return 0;
                }
                break;
            case WM_SETCURSOR:
                if (self->useFallbackUi && LOWORD(lp) == HTCLIENT) {
                    SetCursor(LoadCursorW(nullptr, self->fbHoverId != 0 ? IDC_HAND : IDC_ARROW));
                    return TRUE;
                }
                break;
            case WM_LBUTTONDOWN:
                if (self->useFallbackUi) {
                    int hid = self->HitTestFallback(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                    if (hid == 1) { self->fbDark = !self->fbDark; BOOL dk = self->fbDark ? TRUE : FALSE; DwmSetWindowAttribute(h, 20, &dk, sizeof(dk)); InvalidateRect(h, nullptr, FALSE); return 0; }
                    if (hid == 2) { ShowWindow(h, SW_MINIMIZE); return 0; }
                    if (hid == 3) { PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
                    if (hid == 4) { self->installDir = self->BrowseFolder(self->installDir); InvalidateRect(h, nullptr, FALSE); return 0; }
                    if (hid == 5) { if (self->isUninstall) self->fbOptKeepData = !self->fbOptKeepData; else self->fbOptDesk = !self->fbOptDesk; InvalidateRect(h, nullptr, FALSE); return 0; }
                    if (hid == 6) { self->fbOptStart = !self->fbOptStart; InvalidateRect(h, nullptr, FALSE); return 0; }
                    if (hid == 7) { self->fbOptAuto = !self->fbOptAuto; InvalidateRect(h, nullptr, FALSE); return 0; }
                    if (hid == 8 && !self->fbWorking) {
                        if (self->fbDone) {
                            if (self->isUninstall) PostMessageW(h, WM_CLOSE, 0, 0);
                            else self->LaunchInstalledApp();
                            return 0;
                        }
                        if (self->isUninstall) {
                            self->StartUninstallAsync(self->fbOptKeepData);
                        } else {
                            InstallOptions opt;
                            opt.installDir = self->installDir.empty() ? SmartDefaultInstallDir() : self->installDir;
                            opt.createDesktopShortcut = self->fbOptDesk;
                            opt.createStartMenu = self->fbOptStart;
                            opt.autoStart = self->fbOptAuto;
                            self->StartInstallAsync(opt);
                        }
                        InvalidateRect(h, nullptr, FALSE);
                        return 0;
                    }
                }
                break;
            case WM_ERASEBKGND:
                if (self->useFallbackUi) return 1;
                break;
            case WM_PAINT:
                if (self->useFallbackUi) {
                    PAINTSTRUCT ps{};
                    HDC hdc = BeginPaint(h, &ps);
                    self->PaintFallback(hdc);
                    EndPaint(h, &ps);
                    return 0;
                }
                break;
            case WM_SETUP_WEBVIEW_FALLBACK:
                if (!self->useFallbackUi) self->CreateFallbackControls();
                return 0;
            case WM_SETUP_PROGRESS: {
                std::string stage;
                {
                    std::lock_guard<std::mutex> g(self->mu);
                    stage = self->curStage;
                }
                if (self->wv) {
                    Json j = Json::Obj();
                    j.SetS("type", "progress");
                    j.SetN("pct", (int)wp);
                    j.SetS("stage", stage);
                    self->PostWeb(j);
                } else {
                    self->fbPct = (int)wp;
                    self->fbStage = W(stage);
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            case WM_SETUP_DONE:
            case WM_SETUP_UNINSTALL_DONE: {
                bool ok = wp != 0;
                std::string err;
                {
                    std::lock_guard<std::mutex> g(self->mu);
                    err = self->lastErr;
                }
                self->fbWorking = false;
                if (self->wv) {
                    Json j = Json::Obj();
                    j.SetS("type", "done");
                    j.SetB("ok", ok);
                    j.SetS("error", err);
                    self->PostWeb(j);
                } else {
                    self->fbDone = ok;
                    self->fbPct = ok ? 100 : 0;
                    self->fbStage = ok ? (m == WM_SETUP_UNINSTALL_DONE ? L"卸载已完成" : (std::wstring(kAppNameW) + L" v" + kVersionW + L" 安装完成")) : W("失败：" + err);
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            case WM_DESTROY:
                if (self->ctrl) { self->ctrl->Close(); self->ctrl->Release(); self->ctrl = nullptr; }
                if (self->wv) { self->wv->Release(); self->wv = nullptr; }
                if (self->env) { self->env->Release(); self->env = nullptr; }
                if (self->wvLoader) { FreeLibrary(self->wvLoader); self->wvLoader = nullptr; }
                if (!self->tempDir.empty()) { DeleteTreeW(self->tempDir); RemoveDirectoryW(self->tempDir.c_str()); }
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(h, m, wp, lp);
    }
};

} // namespace

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, LPWSTR cmdLine, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    GdiplusStartupInput gsi{};
    ULONG_PTR gdipToken = 0;
    GdiplusStartup(&gdipToken, &gsi, nullptr);

    std::wstring args = cmdLine ? cmdLine : L"";
    // Keep the whole signed installer as Uninstall.exe. Explorer passes no arguments.
    const std::wstring self = SelfExePath();
    const auto slash = self.find_last_of(L"\\/");
    const bool namedUninstaller = LowerW(self.substr(slash + 1)) == L"uninstall.exe";
    bool explicitUninstall = false;
    int argc = 0;
    if (auto argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; ++i) {
            if (_wcsicmp(argv[i],L"--dir") == 0) { ++i; continue; }
            if (_wcsicmp(argv[i],L"--uninstall") == 0) explicitUninstall = true;
        }
        LocalFree(argv);
    }
    bool uninstall = explicitUninstall;
    if (namedUninstaller && !uninstall) {
        const auto installed = KnownInstallLocation();
        uninstall = !installed.empty() &&
            LowerW(CanonicalPathW(self)) == LowerW(JoinW(installed, L"Uninstall.exe"));
    }
    // 支持静默自测安装：--silent-install=<dir> [--no-register]
    size_t silPos = args.find(L"--silent-install=");
    if (!uninstall && silPos != std::wstring::npos) {
        std::wstring rest = args.substr(silPos + 17);
        std::wstring target;
        if (!rest.empty() && rest.front() == L'"') {
            size_t endQ = rest.find(L'"', 1);
            target = endQ != std::wstring::npos ? rest.substr(1, endQ - 1) : rest.substr(1);
        } else {
            size_t sp = rest.find(L' ');
            target = sp != std::wstring::npos ? rest.substr(0, sp) : rest;
        }
        InstallOptions opt;
        opt.installDir = target.empty() ? SmartDefaultInstallDir() : target;
        opt.registerSystem = (args.find(L"--no-register") == std::wstring::npos);
        opt.createDesktopShortcut = opt.registerSystem;
        opt.createStartMenu = opt.registerSystem;
        opt.autoStart = opt.registerSystem && DefaultAutostart() && args.find(L"--no-autostart")==std::wstring::npos;
        std::string err;
        bool ok = RunInstallJob(opt, [](int, const std::string&) {}, err);
        if (!ok) {
            std::string msg = "DIR=" + U(opt.installDir) + " ERR=" + err + "\r\n";
            HANDLE hOut = GetStdHandle(STD_ERROR_HANDLE);
            if (hOut && hOut != INVALID_HANDLE_VALUE) {
                DWORD wr = 0;
                WriteFile(hOut, msg.data(), (DWORD)msg.size(), &wr, nullptr);
            }

        }
        GdiplusShutdown(gdipToken);
        CoUninitialize();
        return ok ? 0 : 2;
    }

    SetupApp app;
    app.hinst = hinst;
    app.isUpgrade = !uninstall && (args.find(L"--upgrade") != std::wstring::npos);
    app.isUninstall = uninstall;
    app.installDir = uninstall ? DirOf(self) : SmartDefaultInstallDir();
    app.fbOptAuto = !app.isUninstall && DefaultAutostart();
    // 支持升级透传 --dir "<目标目录>"，优先于注册表或默认目录
    size_t dirPos = args.find(L"--dir");
    if (!uninstall && dirPos != std::wstring::npos) {
        size_t p = dirPos + 5;
        while (p < args.size() && (args[p] == L' ' || args[p] == L'=')) ++p;
        std::wstring passedDir;
        if (p < args.size() && args[p] == L'"') {
            size_t eq = args.find(L'"', p + 1);
            passedDir = (eq != std::wstring::npos) ? args.substr(p + 1, eq - p - 1) : args.substr(p + 1);
        } else if (p < args.size()) {
            size_t sp = args.find(L' ', p);
            passedDir = (sp != std::wstring::npos) ? args.substr(p, sp - p) : args.substr(p);
        }
        std::wstring canonPassed = CanonicalPathW(passedDir);
        if (canonPassed.size() >= 4 && canonPassed[1] == L':') {
            app.installDir = canonPassed;
        }
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SetupApp::WndProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    wc.lpszClassName = kSetupWndClassW;
    RegisterClassExW(&wc);

    UINT dpi = GetDpiForSystem();
    if (dpi < 96) dpi = 96;
    int winW = MulDiv(760, (int)dpi, 96);
    int winH = MulDiv(468, (int)dpi, 96);
    int sx = GetSystemMetrics(SM_CXSCREEN), sy = GetSystemMetrics(SM_CYSCREEN);
    std::wstring wndTitle = app.isUninstall
        ? (std::wstring(L"卸载 ") + kAppNameW)
        : (std::wstring(kAppNameW) + L" v" + kVersionW + kChannelLabelW + L" 安装程序");
    app.hwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        wc.lpszClassName,
        wndTitle.c_str(),
        WS_POPUP | WS_VISIBLE | WS_MINIMIZEBOX,
        (sx - winW) / 2, (sy - winH) / 2, winW, winH,
        nullptr, nullptr, hinst, &app);

    DWORD corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(app.hwnd, 33, &corner, sizeof(corner));
    BOOL dark = FALSE; // Default refined warm-white theme
    DwmSetWindowAttribute(app.hwnd, 20, &dark, sizeof(dark));

    if (!app.TryInitWebView2()) {
        app.CreateFallbackControls();
    }

    ShowWindow(app.hwnd, SW_SHOW);
    UpdateWindow(app.hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(gdipToken);
    CoUninitialize();
    return 0;
}
