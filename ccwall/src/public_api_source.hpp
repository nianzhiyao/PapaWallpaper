#pragma once
#include <map>
#include "json.hpp"
#include "util.hpp"

// These are recognition rules, not installed sources. The response can provide
// wallpaper records only. URLs, authentication and field mappings are local.
namespace cc::public_api {
using Params = std::map<std::string,std::string>;

inline bool ReadParams(std::string query, Params& out) {
    query = ReplaceAll(ReplaceAll(query, "\\&", "&"), "&amp;", "&");
    while (!query.empty()) {
        const size_t pos = query.find('&');
        std::string pair = query.substr(0, pos);
        const size_t eq = pair.find('=');
        if (!eq || eq == std::string::npos) return false;
        auto key = UrlDecodeUtf8(pair.substr(0,eq));
        auto value = UrlDecodeUtf8(ReplaceAll(pair.substr(eq+1), "+", " "));
        if (!out.emplace(key,value).second) return false;
        if (pos == std::string::npos) break;
        query.erase(0,pos+1);
    }
    return true;
}

inline bool Take(Params& p,const std::string& key,const std::string& expected) {
    auto it = p.find(key);
    if (it == p.end() || it->second != expected) return false;
    p.erase(it);
    return true;
}

// Returns false only when this isn't a supported public API route. An invalid
// variant of a known route must not fall back to the source-config importer.
inline bool Resolve(const std::string& input, Json& source, std::string& error) {
    source = Json(); error.clear();
    size_t q = input.find('?');
    std::string path = input.substr(0,q);
    const auto slash = path.find('/',8);
    if (slash == std::string::npos) return false;
    path = Lower(path.substr(0,slash))+path.substr(slash);
    const bool kon = path == "https://konachan.net/post.json";
    const bool yan = path == "https://yande.re/post.json";
    const bool safe = path == "https://safebooru.org/index.php";
    const bool pic = path == "https://picsum.photos/v2/list";
    const bool pea = path == "https://peapix.com/bing/feed";
    const bool wall = path == "https://wallhaven.cc/api/v1/search";
    if (!kon && !yan && !safe && !pic && !pea && !wall) return false;

    Params p;
    error = "此接口参数不匹配，请粘贴公开列表链接，或用源文件指定规则";
    if (input.size()>4096 || input.find('#')!=std::string::npos ||
        (q!=std::string::npos && !ReadParams(input.substr(q+1),p))) return true;
    if (!pea) {
        const char* pageKey = safe ? "pid" : "page";
        if (!Take(p,pageKey,"{page}") && !Take(p,pageKey,safe?"0":"1")) {
            error = safe ? "请用 pid={page} 或首屏 pid=0" : "请用 page={page} 或首屏 page=1";
            return true;
        }
    }
    int size = 24;
    if (!pea && !wall) {
        auto it = p.find("limit");
        if (it == p.end() || it->second.empty() || it->second.size()>3 ||
            it->second.find_first_not_of("0123456789")!=std::string::npos) return true;
        size = atoi(it->second.c_str());
        if (size < 1 || size > 100) return true;
        p.erase(it);
    }
    const std::string limit = std::to_string(size);
    std::string id, name, endpoint = path, search, hint, family;
    Json fields;
    bool high = false;
    if (kon || yan || safe) {
        family = kon ? "konachan" : yan ? "yandere" : "safebooru";
        name = kon ? "Konachan" : yan ? "Yande.re" : "Safebooru";
        if (safe && (!Take(p,"page","dapi") || !Take(p,"s","post") ||
                     !Take(p,"q","index") || !Take(p,"json","1"))) return true;
        const std::string base = safe ? "" : "rating:safe";
        const auto tags = p.find("tags");
        std::string value = tags == p.end() ? "" : tags->second;
        if (tags != p.end()) p.erase(tags);
        high = value == (safe ? "" : base+" ")+"width:>=3840 height:>=2160";
        if (!high && value!=base) {
            if (!safe) error = "仅支持带 rating:safe 的公开列表及其 4K 筛选";
            return true;
        }
        id = family + (high ? "-4k" : safe ? "" : "-safe");
        name += high ? " · 4K 动漫" : " · 动漫插画";
        endpoint += safe ? "?page=dapi&s=post&q=index&json=1&limit="+limit+"&pid={page}" :
                           "?limit="+limit+"&page={page}";
        if (!value.empty()) endpoint += "&tags="+(high ? UrlEncode(value) : value);
        search = endpoint + (value.empty() ? "&tags={q}" : "%20{q}");
        hint = "搜索英文标签…";
        fields = Json::Parse(R"({"id":"id","title":"tags","thumb":"preview_url","preview":"file_url","width":"width","height":"height","fileMb":{"from":"file_size","pipe":["filesize"]}})");
    } else if (pic) {
        id="picsum-gallery"; name="Picsum · 摄影"; family="picsum";
        endpoint+="?page={page}&limit="+limit;
        fields=Json::Parse(R"({"id":"id","title":"author","thumb":{"from":"id","pipe":["prefix:https://picsum.photos/id/","suffix:/600/400"]},"preview":"download_url","width":"width","height":"height","pageUrl":"url"})");
    } else if (pea) {
        id="peapix-bing"; name="Peapix · 必应每日风景"; family="peapix";
        hint="搜索当前列表的标题…";
        fields=Json::Parse(R"({"id":{"from":"pageUrl","pipe":["split:/:-1"]},"title":"title","thumb":"thumbUrl","preview":["imageUrl","fullUrl"],"pageUrl":"pageUrl"})");
    } else {
        if (!Take(p,"purity","100") || !Take(p,"sorting","toplist") || !Take(p,"atleast","3840x2160")) return true;
        struct Category {const char *code,*key,*label;};
        for (auto c : {Category{"111","all","综合"},Category{"010","anime","动漫"},
                       Category{"100","general","综合分类"},Category{"001","people","人物"}}) {
            if (!Take(p,"categories",c.code)) continue;
            family = "wallhaven"; high = true;
            id = std::string("wallhaven-4k-")+c.key;
            name = std::string("Wallhaven · 4K ")+c.label+"热门";
            endpoint += std::string("?page={page}&categories=")+c.code+"&purity=100&sorting=toplist&atleast=3840x2160";
            break;
        }
        if (id.empty()) return true;
        search=endpoint+"&q={q}"; hint="搜索 Wallhaven 英文标签…";
        fields=Json::Parse(R"({"id":"id","title":{"from":"id","pipe":["prefix:Wallhaven "]},"thumb":["thumbs.original","thumbs.large"],"preview":"path","width":"dimension_x","height":"dimension_y","fileMb":{"from":"file_size","pipe":["filesize"]},"pageUrl":"url"})");
    }
    if (!p.empty() || !fields.isObj()) return true;
    if (size!=24) id += "-n"+limit;
    Json s=Json::Obj();
    s.SetS("id",id); s.SetS("name",name); s.SetS("schema","ccwall-source/v1");
    s.SetS("type",pea?"json_feed":"json_api"); s.SetB("enabled",true);
    s.SetS("description",pea?"按标题筛选当前每日风景列表":"公开列表 · 每页最多 "+limit+" 张");
    s.SetS("publicList",family); s.SetB("require4K",high);
    s.SetS("method","GET"); s.SetS("endpoint",endpoint); s.SetS("listPath",wall?"data":".");
    s.Set("headers",Json::Parse(R"({"Accept":"application/json"})"));
    if (wall) { s.SetS("totalPath","meta.total"); s.SetS("pagesPath","meta.last_page"); }
    Json pg=Json::Obj(); pg.SetS("mode",pea?"local":"page"); pg.SetN("size",size);
    if (safe) pg.SetN("startPage",0);
    s.Set("pagination",pg); s.Set("map",fields);
    if (!hint.empty()) {
        Json finder=Json::Obj(); finder.SetS("placeholder",hint);
        if (!search.empty()) finder.SetS("endpoint",search);
        s.Set("search",finder);
    }
    source=std::move(s); error.clear();
    return true;
}
} // namespace cc::public_api

