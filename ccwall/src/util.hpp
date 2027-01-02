// 通用工具：编码、文件、路径、随机数、gzip
#pragma once
#include <windows.h>
#include <shlobj.h>
#include <psapi.h>
#include <bcrypt.h>
#include <string>
#include <vector>
#include <mutex>
#include <random>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cctype>
#include <cstdlib>
#include <algorithm>
#include <zlib.h>

namespace cc {

inline std::wstring W(const std::string& u) {
    if (u.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, u.data(), (int)u.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, u.data(), (int)u.size(), &w[0], n);
    return w;
}
inline std::string U(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string u(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &u[0], n, nullptr, nullptr);
    return u;
}

static const char* kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
inline std::string Base64(const std::string& in) {
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    int val = 0, valb = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c; valb += 8;
        while (valb >= 0) { out.push_back(kB64[(val >> valb) & 0x3F]); valb -= 6; }
    }
    if (valb > -6) out.push_back(kB64[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}
inline std::string Base64Url(const std::string& in) {
    std::string s = Base64(in);
    for (auto& c : s) { if (c == '+') c = '-'; else if (c == '/') c = '_'; }
    while (!s.empty() && s.back() == '=') s.pop_back();
    return s;
}
inline std::string Base64Decode(const std::string& in) {
    std::string out;
    std::vector<int> T(256, -1);
    for (int i = 0; i < 64; i++) T[(unsigned char)kB64[i]] = i;
    T[(unsigned char)'-'] = 62; T[(unsigned char)'_'] = 63;
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (T[c] == -1) continue;
        val = (val << 6) + T[c]; valb += 6;
        if (valb >= 0) { out.push_back((char)((val >> valb) & 0xFF)); valb -= 8; }
    }
    return out;
}
inline std::string UrlEncode(const std::string& in) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : in) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out.push_back((char)c);
        else { out.push_back('%'); out.push_back(hex[c >> 4]); out.push_back(hex[c & 15]); }
    }
    return out;
}

inline std::string UrlDecodeUtf8(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            int hi = hex(in[i + 1]), lo = hex(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back((char)((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        // RFC 3986 UrlEncode 空格为 %20，绝不把本地文件名里的 '+' 误解码为空格
        out.push_back(in[i]);
    }
    return out;
}

inline bool ReadFile(const std::string& path, std::string& out) {
    FILE* f = _wfopen(W(path).c_str(), L"rb");
    if (!f) return false;
    bool ok = fseek(f, 0, SEEK_END) == 0;
    const long n = ok ? ftell(f) : -1;
    ok = n >= 0 && fseek(f, 0, SEEK_SET) == 0;
    if (ok) {
        out.resize((size_t)n);
        if (n) ok = fread(out.data(), 1, (size_t)n, f) == (size_t)n && !ferror(f);
    }
    if (fclose(f) != 0) ok = false;
    if (!ok) out.clear();
    return ok;
}
inline bool WriteFile(const std::string& path, const std::string& data) {
    FILE* f = _wfopen(W(path).c_str(), L"wb");
    if (!f) return false;
    bool ok = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
    if (fflush(f) != 0 || ferror(f)) ok = false;
    if (fclose(f) != 0) ok = false;
    return ok;
}
inline bool FileExists(const std::string& p) {
    DWORD a = GetFileAttributesW(W(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
inline bool DirExists(const std::string& p) {
    DWORD a = GetFileAttributesW(W(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}
inline unsigned long long FileSizeBytes(const std::string& p) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(W(p).c_str(), GetFileExInfoStandard, &fad)) return 0;
    return ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
}
inline std::string Fnv1a64Hex(const std::string& s) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= (uint64_t)c;
        h *= 1099511628211ULL;
    }
    char buf[24];
    snprintf(buf, sizeof(buf), "%016llx", (unsigned long long)h);
    return buf;
}
inline void TrimProcessMemory() {
    HANDLE hp = GetCurrentProcess();
    SetProcessWorkingSetSize(hp, (SIZE_T)-1, (SIZE_T)-1);
    K32EmptyWorkingSet(hp);
}
inline void EnsureDir(const std::string& path) {
    std::wstring w = W(path);
    for (size_t i = 1; i <= w.size(); ++i) {
        if (i == w.size() || w[i] == L'\\' || w[i] == L'/') {
            std::wstring sub = w.substr(0, i);
            CreateDirectoryW(sub.c_str(), nullptr);
        }
    }
}
inline std::string JoinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (!a.empty() && (a.back() == '\\' || a.back() == '/')) return a + b;
    return a + "\\" + b;
}
inline bool CopyDirRecursive(const std::string& src, const std::string& dst, int depth = 0) {
    if (depth > 10 || !DirExists(src) || (GetFileAttributesW(W(src).c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    EnsureDir(dst);
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(src, "*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    do {
        std::string name = U(fd.cFileName);
        if (name == "." || name == "..") continue;
        std::string sPath = JoinPath(src, name);
        std::string dPath = JoinPath(dst, name);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { ok = false; break; }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            ok = CopyDirRecursive(sPath, dPath, depth + 1) && ok;
        } else {
            ok = (CopyFileW(W(sPath).c_str(), W(dPath).c_str(), FALSE) != FALSE) && ok;
        }
    } while (FindNextFileW(h, &fd));
    ok = ok && GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
    return ok;
}
inline void DeleteDirRecursive(const std::string& dir, int depth = 0) {
    if (depth > 10 || !DirExists(dir)) return;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(dir, "*")).c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::string name = U(fd.cFileName);
            if (name == "." || name == "..") continue;
            std::string full = JoinPath(dir, name);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                    DeleteDirRecursive(full, depth + 1);
            } else {
                DeleteFileW(W(full).c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(W(dir).c_str());
}
inline std::string ExeDir() {
    wchar_t buf[MAX_PATH * 2]; GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    std::wstring w(buf); size_t p = w.find_last_of(L"\\/");
    return U(w.substr(0, p));
}
inline std::string ExePath() {
    wchar_t buf[MAX_PATH * 2]; GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return U(buf);
}
inline std::string LocalAppData() {
    wchar_t buf[MAX_PATH * 2]; DWORD n = MAX_PATH * 2;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) return U(buf);
    return ExeDir();
}
inline std::string AppDataDir() {
    char ov[1024];
    DWORD n = GetEnvironmentVariableA("CCWALL_APPDATA_DIR", ov, sizeof(ov));
    if (n > 0 && n < sizeof(ov)) return std::string(ov, n);
#ifdef PAPA_STORE
    // Keep Store settings separate from any unpackaged installation.
    return JoinPath(LocalAppData(), "CrawlWallpaperStore");
#elif defined(PAPA_OFFICIAL_BUILD)
    return JoinPath(LocalAppData(), "CrawlWallpaper");
#else
    return JoinPath(LocalAppData(), "LocalCanvas");
#endif
}

inline uint64_t RandomU64() {
    static thread_local std::mt19937_64 rng([]() {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), (unsigned)GetTickCount(), (unsigned)GetCurrentProcessId()};
        return std::mt19937_64(seq);
    }());
    return rng();
}

inline std::string RandomHex(int bytes) {
    if (bytes <= 0) return "";
    std::vector<unsigned char> raw((size_t)bytes, 0);
    if (BCryptGenRandom(nullptr, raw.data(), (ULONG)raw.size(), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        for (size_t i = 0; i < raw.size(); ++i) raw[i] = (unsigned char)(RandomU64() & 0xFF);
    }
    static const char* h = "0123456789abcdef";
    std::string out;
    out.reserve((size_t)bytes * 2);
    for (unsigned char c : raw) { out.push_back(h[c >> 4]); out.push_back(h[c & 15]); }
    return out;
}

inline void WriteNativeLog(const std::string& msg) {
    static std::mutex logMu;
    std::lock_guard<std::mutex> lk(logMu);
    std::string dir = JoinPath(AppDataDir(), "logs");
    EnsureDir(dir);
    std::string path = JoinPath(dir, "native.log");
    constexpr unsigned long long kMaxLogBytes = 2ULL * 1024ULL * 1024ULL;
    if (FileSizeBytes(path) >= kMaxLogBytes) {
        std::string bak = JoinPath(dir, "native.log.1");
        MoveFileExW(W(path).c_str(), W(bak).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    FILE* f = _wfopen(W(path).c_str(), L"ab");
    if (f) {
        fprintf(f, "[%llu] %s\n", (unsigned long long)GetTickCount64(), msg.c_str());
        fclose(f);
    }
}
inline std::string NewUuid() {
    GUID g; CoCreateGuid(&g);
    char b[64];
    snprintf(b, sizeof b, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             (unsigned long)g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2],
             g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return b;
}
inline long long NowMs() {
    return (long long)GetTickCount64();
}
inline void SleepMs(int ms) { Sleep(ms); }

inline std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
inline bool StartsWith(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }
inline bool EndsWith(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
inline bool Contains(const std::string& s, const std::string& p) { return s.find(p) != std::string::npos; }
inline std::string Lower(const std::string& s) {
    std::string o = s;
    for (auto& c : o) c = (char)tolower((unsigned char)c);
    return o;
}
inline std::string ReplaceAll(std::string s, const std::string& a, const std::string& b) {
    if (a.empty()) return s;
    size_t p = 0;
    while ((p = s.find(a, p)) != std::string::npos) { s.replace(p, a.size(), b); p += b.size(); }
    return s;
}
inline std::vector<std::string> Split(const std::string& s, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur.push_back(c); }
    out.push_back(cur);
    return out;
}
inline std::string PathName(const std::string& p) {
    size_t i = p.find_last_of("\\/");
    return i == std::string::npos ? p : p.substr(i + 1);
}

// gzip 解压（带安全解压体积上限，防止压缩炸弹）
inline bool Gunzip(const std::string& in, std::string& out, size_t maxOutBytes = 32ULL * 1024ULL * 1024ULL) {
    z_stream zs; memset(&zs, 0, sizeof zs);
    if (inflateInit2(&zs, 15 + 16) != Z_OK) return false;
    zs.next_in = (Bytef*)in.data();
    zs.avail_in = (uInt)in.size();
    out.clear();
    char buf[65536];
    int ret = Z_OK;
    bool overflow = false;
    do {
        zs.next_out = (Bytef*)buf; zs.avail_out = sizeof buf;
        ret = inflate(&zs, 0);
        size_t have = sizeof buf - zs.avail_out;
        if (have) {
            if (out.size() + have > maxOutBytes) {
                overflow = true;
                break;
            }
            out.append(buf, have);
        }
        if (ret == Z_STREAM_END) break;
        if (ret != Z_OK && ret != Z_BUF_ERROR) break;
        if (zs.avail_in == 0 && have == 0) break;
    } while (true);
    inflateEnd(&zs);
    if (overflow) { out.clear(); return false; }
    return ret == Z_STREAM_END || !out.empty();
}

} // namespace cc
