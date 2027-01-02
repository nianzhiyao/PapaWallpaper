// WinHTTP 封装：GET/POST 与带进度的下载
#pragma once
#include <windows.h>
#include <winhttp.h>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include <functional>
#include "util.hpp"

namespace cc {

using Headers = std::vector<std::pair<std::string, std::string>>;

struct HttpResult {
    bool ok = false;
    int status = 0;
    std::string body;
    std::string err;
    std::string contentType;
    std::string finalUrl;
    std::vector<std::string> setCookies;
    DWORD winError = 0;
};

static const char* kUA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";

struct UrlParts {
    std::wstring host, path;
    INTERNET_PORT port = 80;
    bool secure = false;
};

inline bool CrackUrl(const std::string& url, UrlParts& out) {
    std::wstring wurl = W(url);
    URL_COMPONENTS uc; ZeroMemory(&uc, sizeof uc);
    uc.dwStructSize = sizeof uc;
    wchar_t hostBuf[512] = {0}, pathBuf[8192] = {0}, extraBuf[4096] = {0}, schemeBuf[32] = {0};
    uc.lpszHostName = hostBuf; uc.dwHostNameLength = 511;
    uc.lpszUrlPath = pathBuf; uc.dwUrlPathLength = 8191;
    uc.lpszExtraInfo = extraBuf; uc.dwExtraInfoLength = 4095;
    uc.lpszScheme = schemeBuf; uc.dwSchemeLength = 31;
    if (!WinHttpCrackUrl(wurl.c_str(), (DWORD)wurl.size(), 0, &uc)) return false;
    out.host = hostBuf;
    out.path = std::wstring(pathBuf) + std::wstring(extraBuf);
    out.port = uc.nPort;
    out.secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    return true;
}

struct HGuard {
    HINTERNET h = nullptr;
    ~HGuard() { if (h) WinHttpCloseHandle(h); }
};

inline HINTERNET OpenSession(int timeoutMs, const std::string& proxy = "") {
    HINTERNET s = nullptr;
    if (!proxy.empty()) {
        s = WinHttpOpen(W(kUA).c_str(), WINHTTP_ACCESS_TYPE_NAMED_PROXY,
                        W(proxy).c_str(), nullptr, 0);
    } else {
        s = WinHttpOpen(W(kUA).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (s) WinHttpSetTimeouts(s, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    return s;
}

// 线程安全 WinHTTP 会话池：按 (proxy, timeoutTier) 复用连接池与 TLS 会话恢复
inline HINTERNET GetSharedSession(int timeoutMs, const std::string& proxy = "") {
    int tier = 15000;
    if (timeoutMs > 60000) tier = 180000;
    else if (timeoutMs > 30000) tier = 60000;
    else if (timeoutMs > 15000) tier = 30000;
    struct Pool {
        std::mutex mu;
        std::map<std::pair<std::string, int>, HINTERNET> sessions;
        ~Pool() {
            for (auto& kv : sessions) if (kv.second) WinHttpCloseHandle(kv.second);
        }
    };
    static Pool pool;
    std::lock_guard<std::mutex> lk(pool.mu);
    auto key = std::make_pair(proxy, tier);
    auto it = pool.sessions.find(key);
    if (it != pool.sessions.end() && it->second) return it->second;
    HINTERNET s = OpenSession(tier, proxy);
    if (s) pool.sessions[key] = s;
    return s;
}

struct ReqGuard {
    HINTERNET req = nullptr;
    HINTERNET conn = nullptr;
    ~ReqGuard() {
        if (req) WinHttpCloseHandle(req);
        if (conn) WinHttpCloseHandle(conn);
    }
};

inline std::string QueryFinalUrl(HINTERNET req) {
    DWORD len = 0;
    WinHttpQueryOption(req, WINHTTP_OPTION_URL, nullptr, &len);
    if (len == 0) return "";
    std::vector<wchar_t> buf(len / sizeof(wchar_t) + 2, 0);
    DWORD got = (DWORD)(buf.size() * sizeof(wchar_t));
    if (!WinHttpQueryOption(req, WINHTTP_OPTION_URL, buf.data(), &got)) return "";
    return U(std::wstring(buf.data()));
}

inline bool OpenRequest(HINTERNET session, const UrlParts& up, const std::wstring& method,
                        const Headers& headers, const std::string& body, ReqGuard& g, bool follow = true, bool decompress = true) {
    g.conn = WinHttpConnect(session, up.host.c_str(), up.port, 0);
    if (!g.conn) return false;
    g.req = WinHttpOpenRequest(g.conn, method.c_str(), up.path.c_str(), nullptr, WINHTTP_NO_REFERER,
                               WINHTTP_DEFAULT_ACCEPT_TYPES, up.secure ? WINHTTP_FLAG_SECURE : 0);
    if (!g.req) return false;
    // 禁止 HTTPS 自动重定向降级到明文 HTTP，并开启透明 gzip/deflate 解压
    DWORD redirPolicy = follow ? WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    // Never forward Authorization on a redirect, including redirects between HTTPS hosts.
    for (const auto& h: headers) if (Lower(Trim(h.first)) == "authorization") {
        redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER; break;
    }
    if (!WinHttpSetOption(g.req, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy))) return false;
    if (decompress) {
        DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(g.req, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
    }
    std::wstring hline;
    for (auto& h : headers) hline += W(h.first) + L": " + W(h.second) + L"\r\n";
    if (!hline.empty() &&
        !WinHttpAddRequestHeaders(g.req, hline.c_str(), (DWORD)hline.size(), WINHTTP_ADDREQ_FLAG_ADD) &&
        redirPolicy == WINHTTP_OPTION_REDIRECT_POLICY_NEVER) return false;
    const void* data = body.empty() ? WINHTTP_NO_REQUEST_DATA : body.data();
    if (!WinHttpSendRequest(g.req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, (LPVOID)data, (DWORD)body.size(),
                            (DWORD)body.size(), 0))
        return false;
    if (!WinHttpReceiveResponse(g.req, nullptr)) return false;
    return true;
}

inline void QueryInfo(HINTERNET req, HttpResult& r) {
    DWORD status = 0, sz = sizeof status;
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX))
        r.status = (int)status;
    wchar_t ct[256] = {0}; DWORD ctsz = 255;
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX, ct, &ctsz,
                            WINHTTP_NO_HEADER_INDEX))
        r.contentType = U(ct);
}

inline void QuerySetCookies(HINTERNET req, HttpResult& r) {
    DWORD len = 0;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                        WINHTTP_NO_OUTPUT_BUFFER, &len, WINHTTP_NO_HEADER_INDEX);
    if (len == 0) return;
    std::vector<wchar_t> buf(len / sizeof(wchar_t) + 2, 0);
    DWORD got = (DWORD)(buf.size() * sizeof(wchar_t));
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                             buf.data(), &got, WINHTTP_NO_HEADER_INDEX))
        return;
    std::string raw = U(std::wstring(buf.data()));
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t eol = raw.find('\n', pos);
        std::string line = raw.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() > 11 && _strnicmp(line.c_str(), "set-cookie:", 11) == 0)
            r.setCookies.push_back(Trim(line.substr(11)));
        if (eol == std::string::npos) break;
        pos = eol + 1;
    }
}

inline HttpResult HttpRequest(const std::string& method, const std::string& url, const Headers& headers,
                              const std::string& body = "", int timeoutMs = 30000,
                              const std::string& proxy = "",
                              size_t maxBytes = 16ULL * 1024ULL * 1024ULL, bool follow = true) {
    HttpResult r;
    UrlParts up;
    if (!CrackUrl(url, up)) { r.err = "URL 解析失败"; return r; }
    HINTERNET session = GetSharedSession(timeoutMs, proxy);
    if (!session) { r.winError = GetLastError(); r.err = "网络初始化失败"; return r; }
    ReqGuard g;
    if (!OpenRequest(session, up, W(method), headers, body, g, follow)) {
        r.winError = GetLastError();
        r.err = "请求失败";
        return r;
    }
    WinHttpSetTimeouts(g.req, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    QueryInfo(g.req, r);
    r.finalUrl = QueryFinalUrl(g.req);
    QuerySetCookies(g.req, r);
    std::string out;
    char buf[65536];
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(g.req, &avail)) {
            r.winError = GetLastError();
            r.err = "网络连接中断";
            return r;
        }
        if (avail == 0) break;
        DWORD got = 0;
        DWORD want = avail > sizeof buf ? (DWORD)sizeof buf : avail;
        if (!WinHttpReadData(g.req, buf, want, &got)) {
            r.winError = GetLastError();
            r.err = "读取响应数据失败";
            return r;
        }
        if (got == 0) break;
        if (out.size() + got > maxBytes) {
            r.err = "响应体积超过安全上限";
            return r;
        }
        out.append(buf, got);
    }
    r.body = std::move(out);
    r.ok = true;
    return r;
}

inline HttpResult HttpGet(const std::string& url, const Headers& headers = {}, int timeoutMs = 30000,
                          const std::string& proxy = "", size_t maxBytes = 16ULL * 1024ULL * 1024ULL) {
    return HttpRequest("GET", url, headers, "", timeoutMs, proxy, maxBytes);
}
inline HttpResult HttpPost(const std::string& url, const Headers& headers, const std::string& body,
                           int timeoutMs = 30000, const std::string& proxy = "",
                           size_t maxBytes = 16ULL * 1024ULL * 1024ULL) {
    return HttpRequest("POST", url, headers, body, timeoutMs, proxy, maxBytes);
}

// 下载到文件；progress(done,total)；严格校验完整性、大小上限，并支持最多 2 次断点续传重试
inline bool HttpDownload(const std::string& url, const std::string& destPath, const Headers& headers,
                         std::function<void(long long, long long)> progress, std::string& err,
                         std::string* outContentType = nullptr, const std::string& proxy = "",
                         long long maxBytes = 4LL * 1024LL * 1024LL * 1024LL,
                         std::string* outFinalUrl = nullptr,
                         std::function<bool()> abort = nullptr, bool follow = true) {
    UrlParts up;
    if (!CrackUrl(url, up)) { err = "URL 解析失败"; return false; }
    HINTERNET session = GetSharedSession(180000, proxy);
    if (!session) { err = "网络初始化失败"; return false; }

    const bool alreadyPart = EndsWith(Lower(destPath), ".part");
    const std::string writePath = alreadyPart ? destPath : (destPath + ".part");
    long long done = 0;
    long long expectedTotal = 0;
    bool supportsRanges = false;

    for (int attempt = 0; attempt < 3; ++attempt) {
        if (abort && abort()) {
            err = "已取消";
            DeleteFileW(W(writePath).c_str());
            return false;
        }
        Headers reqHdrs = headers;
        const bool wantResume = (attempt > 0 && done > 0 && supportsRanges);
        if (wantResume) {
            reqHdrs.emplace_back("Range", "bytes=" + std::to_string(done) + "-");
        } else if (attempt > 0) {
            done = 0;
            expectedTotal = 0;
        }

        ReqGuard g;
        if (!OpenRequest(session, up, L"GET", reqHdrs, "", g, follow)) {
            err = "下载请求失败";
            if (attempt < 2) { Sleep((DWORD)(400 * (attempt + 1))); continue; }
            DeleteFileW(W(writePath).c_str());
            return false;
        }
        HttpResult meta; QueryInfo(g.req, meta);
        if (outFinalUrl) *outFinalUrl = QueryFinalUrl(g.req);
        if (meta.status != 200 && meta.status != 206) {
            err = "HTTP " + std::to_string(meta.status);
            DeleteFileW(W(writePath).c_str());
            return false;
        }
        if (outContentType && outContentType->empty()) *outContentType = meta.contentType;

        wchar_t arBuf[64] = {0}; DWORD arSz = (DWORD)sizeof(arBuf);
        if (WinHttpQueryHeaders(g.req, WINHTTP_QUERY_ACCEPT_RANGES, WINHTTP_HEADER_NAME_BY_INDEX,
                                arBuf, &arSz, WINHTTP_NO_HEADER_INDEX)) {
            if (Lower(U(arBuf)).find("bytes") != std::string::npos) supportsRanges = true;
        }
        if (meta.status == 206) supportsRanges = true;

        long long respLen = 0;
        {
            wchar_t len[64] = {0}; DWORD lsz = (DWORD)sizeof(len);
            if (WinHttpQueryHeaders(g.req, WINHTTP_QUERY_CONTENT_LENGTH,
                                    WINHTTP_HEADER_NAME_BY_INDEX, len, &lsz, WINHTTP_NO_HEADER_INDEX))
                respLen = _wtoi64(len);
        }

        bool appendMode = (wantResume && meta.status == 206);
        if (!appendMode) {
            done = 0;
            expectedTotal = respLen;
        } else if (expectedTotal <= 0 && respLen > 0) {
            expectedTotal = done + respLen;
        }
        if (expectedTotal > 0 && expectedTotal > maxBytes) {
            err = "目标文件体积超过安全上限";
            DeleteFileW(W(writePath).c_str());
            return false;
        }

        FILE* f = _wfopen(W(writePath).c_str(), appendMode ? L"ab" : L"wb");
        if (!f) { err = "无法写入文件"; return false; }

        char buf[65536];
        bool ok = true;
        bool netDropped = false;
        for (;;) {
            if (abort && abort()) {
                err = "已取消";
                ok = false;
                break;
            }
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(g.req, &avail)) {
                err = "下载途中网络连接中断";
                ok = false;
                netDropped = true;
                break;
            }
            if (avail == 0) break;
            DWORD got = 0;
            DWORD want = avail > sizeof buf ? (DWORD)sizeof buf : avail;
            if (!WinHttpReadData(g.req, buf, want, &got)) {
                err = "读取下载流失败";
                ok = false;
                netDropped = true;
                break;
            }
            if (got == 0) break;
            if (done + (long long)got > maxBytes) {
                err = "下载体积超过安全上限";
                ok = false;
                break;
            }
            if (fwrite(buf, 1, got, f) != got) {
                err = "写入磁盘失败";
                ok = false;
                break;
            }
            done += got;
            if (progress) progress(done, expectedTotal);
        }
        const bool flushed = fflush(f) == 0 && !ferror(f);
        if (fclose(f) != 0 || !flushed) {
            err = "写入磁盘失败";
            ok = false;
            netDropped = false;
        }

        if (ok && expectedTotal > 0 && done != expectedTotal) {
            err = "下载文件不完整（预期 " + std::to_string(expectedTotal) + " 字节，实际 " + std::to_string(done) + " 字节）";
            ok = false;
            netDropped = true;
        }
        if (ok && done > 0) {
            if (!alreadyPart) {
                if (!MoveFileExW(W(writePath).c_str(), W(destPath).c_str(),
                                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                    DeleteFileW(W(writePath).c_str());
                    err = "保存文件失败";
                    return false;
                }
            }
            return true;
        }
        if (netDropped && attempt < 2 && !(abort && abort())) {
            Sleep((DWORD)(450 * (attempt + 1)));
            continue;
        }
        DeleteFileW(W(writePath).c_str());
        if (err.empty()) err = "下载内容为空";
        return false;
    }
    DeleteFileW(W(writePath).c_str());
    return false;
}

} // namespace cc
