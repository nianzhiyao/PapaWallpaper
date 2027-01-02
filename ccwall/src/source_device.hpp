// OAuth 2.0 Device Authorization Grant (RFC 8628). Call only from a worker thread.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cmath>
#include <functional>
#include "json.hpp"
#include "net.hpp"

namespace cc {
namespace source_device {
using Cancel = std::function<bool()>;
using Prompt = std::function<void(const std::string&, const std::string&, int)>;

inline bool Printable(const std::string& s, size_t limit, int low=33) {
    if (s.empty() || s.size()>limit) return false;
    for (unsigned char c:s) if (c<low || c>126) return false;
    return true;
}
// Dotted DNS names only. Reject userinfo, encoded hostnames, numeric IP aliases
// and discrepancies between the WinHTTP and browser interpretations of a URL.
inline bool Origin(const std::string& url, UrlParts& parts) {
    if (!Printable(url,4096) || !url.starts_with("https://") ||
        url.find_first_of("\\#\"<>")!=std::string::npos || !CrackUrl(url,parts) || !parts.secure) return false;
    auto host=Lower(U(parts.host));
    auto authority=Lower(url.substr(8,url.find_first_of("/?",8)-8));
    if (!parts.port || !(authority==host+":"+std::to_string(parts.port) ||
                        (parts.port==443 && authority==host))) return false;
    if (host.size()>253 || host.find('.')==std::string::npos ||
        host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-")!=std::string::npos) return false;
    for (size_t i=0;;) {
        auto end=host.find('.',i);
        auto label=host.substr(i,end-i);
        if (label.empty() || label.size()>63 || label.front()=='-' || label.back()=='-' ||
            label=="localhost") return false;
        if (end==std::string::npos) return label.size()>1 && label.front()>='a' &&
            label!="local" && label!="internal" && label!="lan" && label!="home" &&
            label!="localdomain" && label!="arpa" && label!="onion";
        i=end+1;
    }
}
inline bool Same(const UrlParts& origin, const std::string& url) {
    UrlParts p;
    return Origin(url,p) && p.port==origin.port && _wcsicmp(origin.host.c_str(),p.host.c_str())==0;
}
inline const Json* Config(const Json& src,UrlParts& origin) {
    const Json* a=src.Get("account");
    const Json* d=a?a->Get("device"):nullptr;
    const auto type=Lower(src.Str("type"));
    if (!d || !d->isObj() || (type!="json_api" && type!="json_feed") || !Origin(src.Str("endpoint"),origin)
        || !Same(origin,d->Str("deviceUrl")) || !Same(origin,d->Str("tokenUrl"))
        || !Printable(d->Str("clientId"),256) || d->Get("clientSecret")) return nullptr;
    auto scope=d->Str("scope");
    if (d->Get("scope") && (!Printable(scope,512,32) || scope.find_first_of("\"\\")!=std::string::npos)) return nullptr;
    return d;
}
inline bool PublicAddress(const sockaddr* sa) {
    if (sa->sa_family==AF_INET) {
        auto p=reinterpret_cast<const unsigned char*>(&reinterpret_cast<const sockaddr_in*>(sa)->sin_addr);
        unsigned a=p[0], b=p[1], c=p[2];
        return a && a!=10 && a!=127 && a<224 && !(a==100 && b>=64 && b<=127) &&
               !(a==169 && b==254) && !(a==172 && b>=16 && b<=31) &&
               !(a==192 && (b==0 || b==168 || (b==88 && c==99))) &&
               !(a==198 && (b==18 || b==19 || (b==51 && c==100))) &&
               !(a==203 && b==0 && c==113);
    }
    if (sa->sa_family!=AF_INET6) return false;
    auto p=reinterpret_cast<const sockaddr_in6*>(sa)->sin6_addr.s6_addr;
    return (p[0]&0xe0)==0x20 && !(p[0]==0x20 && (p[1]==2 ||
        (p[1]==1 && (p[2]<2 || (p[2]==13 && p[3]==184))))) &&
        !(p[0]==0x3f && p[1]==0xff && p[2]<0x10);
}
inline std::wstring Destination(const std::wstring& host) {
    WSADATA w{};
    if (WSAStartup(MAKEWORD(2,2),&w)) return {};
    ADDRINFOEXW hints{},*list=nullptr;
    hints.ai_socktype=SOCK_STREAM; hints.ai_protocol=IPPROTO_TCP;
    timeval timeout{4,0};
    std::wstring ip;
    if (!GetAddrInfoExW(host.c_str(),nullptr,NS_DNS,nullptr,&hints,&list,&timeout,nullptr,nullptr,nullptr)) {
        for (auto h=list;h;h=h->ai_next) {
            auto sa=h->ai_addr;
            if (!sa || !PublicAddress(sa)) { ip.clear(); break; }
            if (!ip.empty() && sa->sa_family==AF_INET6) continue;
            wchar_t buf[INET6_ADDRSTRLEN]{};
            const void* addr=sa->sa_family==AF_INET ?
                (const void*)&reinterpret_cast<sockaddr_in*>(sa)->sin_addr :
                (const void*)&reinterpret_cast<sockaddr_in6*>(sa)->sin6_addr;
            if (InetNtopW(sa->sa_family,addr,buf,INET6_ADDRSTRLEN)) ip=buf;
        }
        if (list) FreeAddrInfoExW(list);
    }
    WSACleanup();
    return ip;
}

inline bool Access(const std::string& v);

// Each request has its own direct session. Pin only the resolution target,
// preserving the original TLS SNI, certificate verification and Host header.
inline HttpResult SecureRequest(const std::string& url,const std::string* form,
                                const std::string& bearer, const Cancel& cancelled) {
    HttpResult result;
    const auto stopped=[&]{ return cancelled && cancelled(); };
    UrlParts p;
    if (stopped() || !Origin(url,p) || (!bearer.empty() && (form || !Access(bearer)))) return {};
    auto ip=Destination(p.host);
    if (ip.empty() || stopped()) return {};
    HGuard s{WinHttpOpen(L"CCWall/1.0",WINHTTP_ACCESS_TYPE_NO_PROXY,nullptr,nullptr,0)};
    if (!s.h || !WinHttpSetTimeouts(s.h,4000,4000,4000,4000)) return {};
    ReqGuard g;
    g.conn=WinHttpConnect(s.h,p.host.c_str(),p.port,0);
    if (!g.conn) return {};
    g.req=WinHttpOpenRequest(g.conn,form?L"POST":L"GET",p.path.c_str(),nullptr,WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH);
    DWORD off=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_AUTHENTICATION;
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!g.req || !WinHttpSetOption(g.req,WINHTTP_OPTION_DISABLE_FEATURE,&off,sizeof off) ||
        !WinHttpSetOption(g.req,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof policy) ||
        !WinHttpSetOption(g.req,WINHTTP_OPTION_RESOLUTION_HOSTNAME,ip.data(),DWORD(ip.size()*sizeof(wchar_t)))) return {};
    // No caller-supplied request headers or credentials in the URL.
    std::wstring headers=L"Accept: application/json\r\n";
    if (form) headers+=L"Content-Type: application/x-www-form-urlencoded\r\n";
    if (!bearer.empty()) headers+=L"Authorization: Bearer "+W(bearer)+L"\r\n";
    const DWORD len=form?DWORD(form->size()):0;
    if (stopped()) return {};
    if (!WinHttpSendRequest(g.req,headers.c_str(),DWORD(-1L),form?(LPVOID)form->data():nullptr,len,len,0)
        || !WinHttpReceiveResponse(g.req,nullptr)) {
        if (GetLastError()==ERROR_WINHTTP_TIMEOUT) result.status=-1;
        return result;
    }
    QueryInfo(g.req,result);
    if (result.status!=200 && !(form && result.status==400)) return result;
    if (!form) result.finalUrl=QueryFinalUrl(g.req);
    if (Lower(Trim(result.contentType.substr(0,result.contentType.find(';'))))!="application/json") return {};
    auto deadline=GetTickCount64()+8000;
    for (;;) {
        char buf[4096]; DWORD count=0;
        if (stopped() || GetTickCount64()>=deadline || !WinHttpReadData(g.req,buf,sizeof buf,&count)
            || result.body.size()+count>65536) return {};
        if (!count) { result.ok=result.status==200; return result; }
        result.body.append(buf,count);
    }
}

inline HttpResult Post(const std::string& url,const std::string& body,const Cancel& cancelled) {
    return SecureRequest(url,&body,{},cancelled);
}

inline int Seconds(const Json& obj,const char* key,int fallback=0) {
    if (!obj.Get(key)) return fallback;
    double n=obj.Num(key,0);
    return n>=1 && n<=86400 && std::floor(n)==n ? int(n) : 0;
}
inline bool Access(const std::string& v) {
    const auto last=v.find_last_not_of('=');
    return last!=std::string::npos && v.size()<=16384 &&
        v.substr(0,last+1).find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~+/")==std::string::npos;
}
inline bool Response(const HttpResult& r,Json& obj) {
    auto pos=r.body.find_first_not_of(" \t\r\n");
    if (pos==std::string::npos || r.body[pos]!='{' || r.body.size()>65536) return false;
    bool ok=false;
    obj=Json::Parse(r.body,&ok);
    return ok && obj.isObj();
}

// Separate clock and transport so all paths can be exercised without a login.
template<class Transport,class Clock,class SleepFor>
bool Run(const Json& source,Cancel cancelled,Prompt prompt,std::string& token,std::string& error,
         Transport post,Clock now,SleepFor sleepFor) {
    token.clear(); error.clear();
    auto fail=[&](const char* s) {error=s;return false;};
    if (!cancelled) cancelled=[](){return false;};
    UrlParts origin;
    auto d=Config(source,origin);
    if (!d || !prompt) return fail("此壁纸源不支持设备授权");
    if (cancelled()) return fail("已取消授权");
    auto client="client_id="+UrlEncode(d->Str("clientId"));
    auto form=client;
    if (d->Get("scope")) form+="&scope="+UrlEncode(d->Str("scope"));
    auto start=post(d->Str("deviceUrl"),form,cancelled);
    if (cancelled()) return fail("已取消授权");
    Json challenge;
    if (start.status!=200 || !Response(start,challenge) || challenge.Get("error"))
        return fail("无法取得授权码，请检查网络和壁纸源配置");
    auto secret=challenge.Str("device_code"),code=challenge.Str("user_code");
    auto page=challenge.Str("verification_uri"),verify=challenge.Str("verification_uri_complete",page);
    int life=Seconds(challenge,"expires_in"),interval=Seconds(challenge,"interval",5);
    if (!life || !interval || !Same(origin,page) || !Same(origin,verify) ||
        !Printable(secret,4096) || !Printable(code,32,32) ||
        code.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789- ")!=std::string::npos ||
        Trim(code).empty() || code.find(secret)!=std::string::npos || verify.find(secret)!=std::string::npos ||
        verify.find(UrlEncode(secret))!=std::string::npos || challenge.Get("access_token"))
        return fail("授权地址或验证码无效");
    // Only the public verification link and user-facing code leave this thread.
    life=std::min(life,1800);
    auto end=now()+life*1000ULL;
    prompt(verify,code,life);
    auto poll=client+"&grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code&device_code="+UrlEncode(secret);
    while (!cancelled() && now()<end) {
        auto due=now()+interval*1000ULL;
        while (!cancelled() && now()<due && now()<end) sleepFor(100);
        if (cancelled() || now()>=end) break;
        auto reply=post(d->Str("tokenUrl"),poll,cancelled);
        if (cancelled() || now()>=end) break;
        if (reply.status==-1) { interval*=2; continue; }
        Json answer;
        if ((reply.status!=200 && reply.status!=400) || !Response(reply,answer))
            return fail("授权服务未响应，请稍后重试");
        if (reply.status==200 && !answer.Get("error")) {
            auto value=answer.Str("access_token");
            if (Lower(answer.Str("token_type"))!="bearer" || !Access(value))
                return fail("壁纸源未返回有效的授权凭证");
            token=std::move(value);
            return true;
        }
        if (answer.Get("access_token")) return fail("授权响应无效");
        auto reason=answer.Str("error");
        if (reason=="authorization_pending") continue;
        if (reason=="slow_down") {interval+=5;continue;}
        if (reason=="access_denied") return fail("你已拒绝授权");
        if (reason=="expired_token") break;
        return fail("授权失败，请重新登录");
    }
    return fail(cancelled()?"已取消授权":"授权码已过期，请重新登录");
}
} // namespace source_device

inline bool ValidDeviceSource(const Json& source) {
    UrlParts origin;
    return source_device::Config(source,origin)!=nullptr;
}
inline bool DeviceSignIn(const Json& source,std::function<bool()> cancelled,
                         std::function<void(const std::string&,const std::string&,int)> prompt,
                         std::string& token,std::string& error) {
    return source_device::Run(source,std::move(cancelled),std::move(prompt),token,error,source_device::Post,
                             []{return GetTickCount64();},[](DWORD ms){Sleep(ms);});
}
} // namespace cc
