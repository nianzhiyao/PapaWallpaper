#pragma once
#include <string>
#include <string_view>

namespace cc {
inline bool IsValidSha256Hex(std::string_view s) {
    return s.size()==64 && s.find_first_not_of("0123456789abcdefABCDEF")==s.npos;
}

// Same canonical path format as the console. Never accept a port, userinfo,
// query credentials, fragment, escaped path separator, or extra authority.
inline bool IsDirectUpdateUrl(std::string_view url) {
    constexpr std::string_view origin="https://bz-img.yuwenjian.cc/";
    if (!url.starts_with(origin) || url.size()>2048) return false;
    url.remove_prefix(origin.size());
    if (url.size()<5) return false;
    const auto ext=url.substr(url.size()-4);
    if (ext[0]!='.' || (ext[1]!='e' && ext[1]!='E') || (ext[2]!='x' && ext[2]!='X') ||
        (ext[3]!='e' && ext[3]!='E')) return false;
    const auto hex=[](char c){return c>='0' && c<='9' ? c-'0' :
        c>='a' && c<='f' ? c-'a'+10 : c>='A' && c<='F' ? c-'A'+10 : -1;};
    bool start=true;
    for (size_t i=0;i<url.size();++i) {
        const char c=url[i];
        if (c=='/') {
            if (start || url[i-1]=='.') return false;
            start=true;
            continue;
        }
        if (c=='%') {
            if (i+2>=url.size()) return false;
            int a=hex(url[i+1]),b=hex(url[i+2]);
            if (a<0 || b<0) return false;
            const int byte=a*16+b;
            if (byte<128 && byte!='(' && byte!=')' && byte!='+' && byte!='@' && (byte!=' ' || start)) return false;
            i+=2;
        } else if (!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
                     c=='-' || c=='_' || (!start && c=='.'))) return false;
        start=false;
    }
    return !start;
}
inline bool LegacyPackageUrl(const std::string& url,const std::string& sha) {
    return url=="https://" PAPA_UPDATE_HOST "/papa/files/"+sha+".exe";
}
inline bool AppPackageUrl(const std::string& url,const std::string& sha) {
    return IsValidSha256Hex(sha) && (IsDirectUpdateUrl(url) || LegacyPackageUrl(url,sha));
}
inline std::string SelectPackageUrl(const std::string& primary,const std::string& web,
                                    const std::string& sha,std::string_view channel) {
    if (!IsValidSha256Hex(sha)) return {};
    if (channel=="dev") return LegacyPackageUrl(primary,sha) ? primary : std::string{};
    if (channel!="stable" && channel!="beta") return {};
    if (IsDirectUpdateUrl(primary)) return web.empty() || web==primary ? primary : std::string{};
    // During the console rollout, old manifests put the direct link in webDownloadUrl.
    // Stable and beta downloads never silently fall back to proxying the installer through the site.
    if (LegacyPackageUrl(primary,sha) && IsDirectUpdateUrl(web)) return web;
    return {};
}
}
