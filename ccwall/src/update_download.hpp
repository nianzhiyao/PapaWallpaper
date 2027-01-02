#pragma once
#include "net.hpp"
#include "update_route.hpp"
#include <atomic>
#include <charconv>
#include <thread>

namespace cc::updates {

using Bytes = long long;
using Progress = std::function<void(Bytes, Bytes, int)>;
constexpr Bytes MaxBytes = 300LL * 1024 * 1024;
constexpr Bytes Chunk = 2LL * 1024 * 1024;
constexpr int MaxLanes = 8;

inline std::string Header(HINTERNET req, DWORD id) {
    wchar_t value[1024]{};
    DWORD n = sizeof(value);
    if (WinHttpQueryHeaders(req, id, nullptr, value, &n, nullptr)) return Trim(U(value));
    return GetLastError() == ERROR_WINHTTP_HEADER_NOT_FOUND ? "" : "<invalid>";
}

inline Bytes Number(std::string_view s) {
    if (s.empty() || s.front() < '0' || s.front() > '9') return -1;
    Bytes value = 0;
    auto [p, ec] = std::from_chars(s.data(), s.data()+s.size(), value);
    return ec == std::errc{} && p == s.data()+s.size() ? value : -1;
}

inline std::string Interval(Bytes start, Bytes end) {
    return std::to_string(start) + "-" + std::to_string(end);
}

// The caller has already approved the exact URL, version and digest of the offer.
// Keep the update transport independent of wallpaper downloads and their proxy pool.
inline bool Download(const std::string& url, const std::wstring& dest, const std::string& ua,
                     const std::atomic<bool>& cancel, const Progress& progress, std::string& err) {
    UrlParts up;
    if (!CrackUrl(url,up) || !up.secure) { err="无效的更新地址"; return false; }
    const Headers base{{"User-Agent",ua},{"Accept-Encoding","identity"}};
    const auto allowed = [&](HINTERNET req) {
        const auto encoding = Lower(Header(req,WINHTTP_QUERY_CONTENT_ENCODING));
        return QueryFinalUrl(req)==url && (encoding.empty() || encoding=="identity");
    };
    struct Output {
        std::wstring path;
        HANDLE h = INVALID_HANDLE_VALUE;
        bool owned = false;
        ~Output() {
            if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
            if (owned) DeleteFileW(path.c_str());
        }
    } out{dest+L".part"};
    if (cancel.load()) return false;
    out.h=CreateFileW(out.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out.h==INVALID_HANDLE_VALUE) { err="无法创建临时安装包，请检查磁盘空间"; return false; }
    out.owned=true;

    Bytes done=0, total=0;
    int lanes=1;
    std::mutex io;
    std::atomic<bool> stop{false};
    const auto stopped=[&] { return cancel.load() || stop.load(); };
    const auto fail=[&](const char* text) {
        std::lock_guard lock(io);
        if (!stop.exchange(true)) err=text;
    };
    const auto write=[&](Bytes offset, const void* data, DWORD n) {
        std::lock_guard lock(io);
        if (stopped()) return false;
        LARGE_INTEGER pos{}; pos.QuadPart=offset;
        DWORD written=0;
        if (offset<0 || offset+n>MaxBytes || (total && offset+n>total) ||
            !SetFilePointerEx(out.h,pos,nullptr,FILE_BEGIN) ||
            !::WriteFile(out.h,data,n,&written,nullptr) || written!=n) {
            err="写入安装包失败，请检查可用空间";
            stop.store(true);
            return false;
        }
        done+=n;
        progress(done,total,lanes);
        return true;
    };
    // A server ignoring Range may return the whole file to the probe. Reuse that
    // response, never queue multiple whole-file transfers or proxy via the site.
    const auto single=[&](HINTERNET req) {
        const auto size=Header(req,WINHTTP_QUERY_CONTENT_LENGTH);
        const Bytes length=size.empty()?0:Number(size);
        if (!allowed(req) || !Header(req,WINHTTP_QUERY_CONTENT_RANGE).empty() ||
            (!size.empty() && length<=0) || length>MaxBytes ||
            (total && length && total!=length)) {
            err="更新文件地址、编码或大小异常"; return false;
        }
        if (length) total=length;
        lanes=1;
        progress(0,total,1);
        std::vector<char> buf(64*1024);
        while (!stopped()) {
            DWORD n=0;
            if (!WinHttpReadData(req,buf.data(),DWORD(buf.size()),&n)) break;
            if (!n) {
                if (done>0 && (!total || done==total)) { total=done; return true; }
                break;
            }
            if (!write(done,buf.data(),n)) return false;
        }
        err="下载中断，请重试或前往官网下载";
        return false;
    };
    HGuard session{OpenSession(10000)};
    if (!session.h) { err="无法连接更新服务"; return false; }
    std::string etag;
    if (IsDirectUpdateUrl(url)) {
        ReqGuard probe;
        Headers h=base;
        h.emplace_back("Range","bytes=0-0");
        if (!stopped() && OpenRequest(session.h,up,L"GET",h,"",probe,false,false)) {
            HttpResult info; QueryInfo(probe.req,info);
            if (!allowed(probe.req) || (info.status>=300 && info.status<400)) {
                err="更新安装包地址或编码异常"; return false;
            }
            if (info.status==200) {
                if (!single(probe.req)) return false;
            } else if (info.status==206) {
                const auto value=Lower(Header(probe.req,WINHTTP_QUERY_CONTENT_RANGE));
                constexpr std::string_view prefix="bytes 0-0/";
                total=value.starts_with(prefix)?Number(std::string_view(value).substr(prefix.size())):-1;
                if (total<=0 || total>MaxBytes) { err="分段响应大小异常，已停止下载"; return false; }
                etag=Header(probe.req,WINHTTP_QUERY_ETAG);
                // Weak or missing validators cannot pin all pieces to one revision.
                if (etag.size()<2 || etag.front()!='"' || etag.back()!='"' ||
                    etag.find_first_of("\r\n")!=std::string::npos) etag.clear();
            }
        }
    }
    if (stopped()) return false;
    if (!done && (etag.empty() || total<4*1024*1024)) {
        ReqGuard request;
        if (!OpenRequest(session.h,up,L"GET",base,"",request,false,false)) {
            err="连接更新服务失败，请重试或前往官网下载"; return false;
        }
        HttpResult info; QueryInfo(request.req,info);
        if (info.status!=200) { err="更新服务未返回完整安装包"; return false; }
        if (!single(request.req)) return false;
    } else if (!done) {
        lanes=std::min(MaxLanes,int((total+Chunk-1)/Chunk));
        progress(0,total,lanes);
        std::atomic<Bytes> next{0};
        // One session per worker keeps the connections independent. A fast worker
        // can take another piece. Retry ONLY the missing suffix of a short read.
        const auto worker=[&] {
            try {
                HGuard lane{OpenSession(10000)};
                if (!lane.h) { fail("无法建立分段连接"); return; }
                std::vector<char> buf(64*1024);
                while (!stopped()) {
                    Bytes pos=next.fetch_add(Chunk);
                    if (pos>=total) return;
                    const Bytes end=std::min(pos+Chunk,total)-1;
                    for (int attempt=0; attempt<3 && pos<=end && !stopped(); ++attempt) {
                        if (attempt) Sleep(150*attempt);
                        if (stopped()) return;
                        const auto range=Interval(pos,end);
                        Headers h=base;
                        h.emplace_back("Range","bytes="+range);
                        h.emplace_back("If-Range",etag);
                        ReqGuard part;
                        if (!OpenRequest(lane.h,up,L"GET",h,"",part,false,false)) continue;
                        HttpResult info; QueryInfo(part.req,info);
                        if (info.status>=500 || info.status==408 || info.status==429) continue;
                        const auto len=Header(part.req,WINHTTP_QUERY_CONTENT_LENGTH);
                        if (info.status!=206 || !allowed(part.req) ||
                            Header(part.req,WINHTTP_QUERY_ETAG)!=etag ||
                            Lower(Header(part.req,WINHTTP_QUERY_CONTENT_RANGE))!="bytes "+range+"/"+std::to_string(total) ||
                            (!len.empty() && Number(len)!=end-pos+1)) {
                            fail("安装包版本或分段响应已变化，请重新检查更新"); return;
                        }
                        while (pos<=end && !stopped()) {
                            DWORD n=0;
                            const DWORD want=DWORD(std::min<Bytes>(end-pos+1,buf.size()));
                            if (!WinHttpReadData(part.req,buf.data(),want,&n) || !n) break;
                            if (!write(pos,buf.data(),n)) return;
                            pos+=n;
                        }
                    }
                    if (pos<=end && !stopped()) { fail("分段重试后仍未下完，请重试或前往官网下载"); return; }
                }
            } catch (...) { fail("分段下载异常，请重试或前往官网下载"); }
        };
        std::vector<std::jthread> workers;
        try {
            for (int i=0; i<lanes && !stopped(); ++i) workers.emplace_back(worker);
        } catch (...) { fail("无法启动分段下载"); }
        // jthread joins here, before inspecting done, closing the file or hashing.
    }
    if (stopped()) return false;
    LARGE_INTEGER actual{};
    if (done<=0 || done!=total || !GetFileSizeEx(out.h,&actual) || actual.QuadPart!=total) {
        err="安装包大小不匹配，已停止更新"; return false;
    }
    CloseHandle(out.h); out.h=INVALID_HANDLE_VALUE;
    if (cancel.load() || !MoveFileExW(out.path.c_str(),dest.c_str(),MOVEFILE_WRITE_THROUGH)) {
        err="无法保存安装包，请重试"; return false;
    }
    out.owned=false;
    return true;
}
} // namespace cc::updates

