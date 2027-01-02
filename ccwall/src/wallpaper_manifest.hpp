#pragma once
// Included after declarative_source.hpp. A manifest is data, never an executable
// source definition. Only the user's URL and the local field mapping are saved.
#include <memory>
#include <set>

namespace cc::manifest {

constexpr size_t configLimit = 2 * 1024 * 1024;
constexpr size_t indexLimit = 32 * 1024 * 1024;
constexpr ULONGLONG ttlMs = 5 * 60 * 1000;

struct Catalog { const char* key; const char* title; };
inline const Catalog* Known(const std::string& url) {
    static constexpr Catalog catalogs[] = {
        {"official", "官方动态"}, {"static", "静态图库"}, {"featured", "精选图集"}
    };
    for (auto& c : catalogs) {
        if (url == std::string("https://static.lumedesktop.com/lume/wallpapers/") + c.key + "/manifest.json") return &c;
    }
    return nullptr;
}

inline std::string Origin(const std::string& url) {
    if (!StartsWith(url, "https://") || url.size() > 4096 ||
        std::any_of(url.begin(), url.end(), [](unsigned char c){ return c <= 32 || c == 127 || c == '\\'; })) return {};
    auto slash = url.find('/', 8);
    if (slash == std::string::npos || slash == 8 || url.find_first_of("@?#%", 8) < slash) return {};
    UrlParts p;
    if (!CrackUrl(url, p) || !p.secure || p.host.empty()) return {};
    return Lower(url.substr(0, slash));
}

// Some rows still use legacy HTTP spellings. Upgrade only this provider,
// keeping the application's normal HTTPS checks in force for everything.
inline std::string MediaURL(const std::string& value) {
    return LumeMediaUrl(value);
}
inline Json MediaField(const char* field, bool upgrade) {
    if (!upgrade) return Json::S(field);
    Json op = Json::Obj(), pipe = Json::Arr(), spec = Json::Obj();
    op.SetS("op", "replace"); op.SetS("from", "http://static.lumedesktop.com/");
    op.SetS("to", "https://static.lumedesktop.com/"); pipe.Push(std::move(op));
    spec.SetS("from", field); spec.Set("pipe", std::move(pipe));
    return spec;
}

inline Json Source(const std::string& url) {
    if (Origin(url).empty()) return Json::Obj();
    Json s = Json::Obj();
    const Catalog* c = Known(url);
    s.SetS("schema", "ccwall-source/v1");
    s.SetS("id", c ? std::string("lume-") + c->key : "manifest-" + Fnv1a64Hex(url));
    s.SetS("name", c ? std::string("Lume · ") + c->title : "壁纸清单 · " + Origin(url).substr(8) + " · " + Fnv1a64Hex(url).substr(0,6));
    s.SetS("type", "json_feed"); s.SetB("enabled", true);
    s.SetS("endpoint", url); s.SetS("method", "GET"); s.SetN("timeoutMs", 60000);
    Json headers = Json::Obj(); headers.SetS("Accept", "application/json"); s.Set("headers", headers);
    s.SetS("listPath", "wallpapers");
    Json search = Json::Obj(); search.SetS("placeholder", "搜索清单内的壁纸标题…"); s.Set("search", search);
    Json pg = Json::Obj(); pg.SetS("mode", "local"); pg.SetN("size", 24); s.Set("pagination", pg);
    // Keep an ordinary json_feed mapping for export to older clients.
    Json map = Json::Obj();
    map.SetS("id", "id"); map.SetS("title", "title"); map.Set("thumb", MediaField("thumbnailUrl", c != nullptr));
    map.Set("preview", MediaField("downloadUrl", c != nullptr)); map.SetS("width", "width"); map.SetS("height", "height");
    map.SetS("fileMb", "sizeBytes"); map.SetS("labels", "tags"); map.SetS("pageUrl", "sourcePageUrl");
    s.Set("map", map);
    return s;
}

// Use the fast path only for our unmodified mapping. User-defined requests,
// credentials and other JSON feeds keep the normal declarative engine.
inline bool Matches(const Json& src) {
    if (src.Str("type") != "json_feed" || src.Str("listPath") != "wallpapers") return false;
    const std::string url = src.Str("endpoint");
    if (Origin(url).empty()) return false;
    Json expected = Source(url);
    for (const auto& [key,value] : src.o) {
        if (key == "name" || key == "description" || key == "enabled" || key == "hasAuthSaved") continue;
        auto p = expected.Get(key);
        if (!p || p->Dump() != value.Dump()) return false;
    }
    return src.Get("id") && src.Get("map") && src.Get("pagination");
}

struct Item {
    std::string id, title, thumb, original, clip;
    std::vector<std::string> tags;
    double bytes, width, height;
    bool video;
};
using Index = std::vector<Item>;
using Snapshot = std::shared_ptr<const Index>;

inline bool ImageURL(const std::string& url) {
    const auto path = Lower(StripUrlQueryFrag(url));
    return EndsWith(path, ".jpg") || EndsWith(path, ".jpeg") || EndsWith(path, ".png") ||
           EndsWith(path, ".webp") || EndsWith(path, ".avif");
}
inline Snapshot Parse(const Json& root, const std::string& url, std::string& err) {
    const std::string origin = Origin(url);
    const Json* rows = root.Get("wallpapers");
    if (origin.empty() || root.Num("schemaVersion") != 1 || !rows || !rows->isArr() ||
        rows->a.empty() || rows->a.size() > 25000 ||
        (root.Get("count") && root.Num("count", -1) != (double)rows->a.size())) {
        err = "壁纸清单版本、数量或 wallpapers 列表无效"; return {};
    }
    auto result = std::make_shared<Index>();
    result->reserve(rows->a.size());
    std::set<std::string> ids;
    for (const auto& row : rows->a) {
        Item it{};
        it.id = row.Str("id"); it.title = Trim(row.Str("title"));
        it.original = MediaURL(row.Str("downloadUrl")); it.thumb = MediaURL(row.Str("thumbnailUrl"));
        it.video = row.Str("type") == "video";
        if (it.id.empty() || it.id.size() > 256 || it.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_") != std::string::npos ||
            it.title.empty() || it.title.size() > 2048 || (!it.video && row.Str("type") != "image") ||
            Origin(it.original) != origin || Origin(it.thumb) != origin || !ImageURL(it.thumb) ||
            !(it.video ? UrlLooksLikeVideo(it.original) : ImageURL(it.original)) ||
            !ids.insert(it.id).second) {
            err = "壁纸清单第 " + std::to_string(result->size()+1) + " 项的编号、类型或同站媒体地址无效"; return {};
        }
        const auto clip = MediaURL(row.Str("previewUrl"));
        if (it.video && Origin(clip) == origin && UrlLooksLikeVideo(clip)) it.clip = clip;
        it.bytes = std::max(0., row.Num("sizeBytes"));
        it.width = std::clamp(row.Num("width"), 0., 65536.);
        it.height = std::clamp(row.Num("height"), 0., 65536.);
        if (const Json* tags = row.Get("tags"); tags && tags->isArr()) {
            for (auto& tag : tags->a) {
                if (it.tags.size() == 48) break;
                if (tag.isStr() && !tag.s.empty() && tag.s.size() <= 256) it.tags.push_back(tag.s);
            }
        }
        result->push_back(std::move(it));
    }
    return result;
}

inline HttpResult DownloadIndex(const std::string& url) {
    return HttpGet(url, {{"User-Agent", kSourceUA}, {"Accept", "application/json,text/plain,*/*"}},
                   EndsWith(StripUrlQueryFrag(url), "/manifest.json") ? 60000 : 15000, "", Known(url) ? indexLimit : configLimit);
}

// Only retain compact records, never the raw response or the full JSON tree.
// No disk cache and no background refresh while the source is idle.
struct Entry { ULONGLONG stamp; Snapshot rows; };
inline std::mutex cacheMutex;
inline std::map<std::string, Entry> cache;
inline void Forget(const std::string& url) {
    std::lock_guard lock(cacheMutex);
    cache.erase(url);
}
inline void Remember(const std::string& url, Snapshot rows) {
    std::lock_guard lock(cacheMutex);
    if (cache.size() >= 3 && !cache.count(url)) {
        cache.erase(std::min_element(cache.begin(), cache.end(), [](const auto& a, const auto& b){
            return a.second.stamp < b.second.stamp;
        }));
    }
    cache[url] = {GetTickCount64(), std::move(rows)};
}
inline Snapshot Load(const std::string& url, std::string& err) {
    // Share an in-flight cold load when filters change before the first page arrives.
    // Different catalogs do not have to wait for the large static list.
    static std::mutex loading[4];
    const auto known = Known(url);
    const size_t slot = !known ? 3 : std::string(known->key) == "official" ? 0 :
                        std::string(known->key) == "static" ? 1 : 2;
    std::lock_guard fetching(loading[slot]);
    {
        std::lock_guard lock(cacheMutex);
        auto it = cache.find(url);
        if (it != cache.end() && GetTickCount64() - it->second.stamp < ttlMs) return it->second.rows;
    }
    auto r = DownloadIndex(url);
    if (!r.ok || r.status < 200 || r.status >= 300 || (!r.finalUrl.empty() && Origin(r.finalUrl) != Origin(url))) {
        err = r.err.empty() ? "清单请求失败或跳转到其他站点" : r.err; return {};
    }
    bool ok = false;
    auto root = Json::Parse(r.body, &ok);
    if (!ok) { err = "壁纸清单 JSON 格式无效"; return {}; }
    auto rows = Parse(root, url, err);
    if (rows) Remember(url, rows);
    return rows;
}

inline bool Page(const Json& src, int page, const std::string& q, const std::string& filter, Json& out,
                 int& pages, int& total, bool& more, std::string& err) {
    auto index = Load(src.Str("endpoint"), err);
    if (!index) return false;
    const std::string id = src.Str("id"), name = src.Str("name");
    const size_t count = (size_t)src.Get("pagination")->Num("size", 24);
    const size_t first = (size_t)(std::max(page, 1)-1) * count;
    for (const auto& it : *index) {
        if ((filter == "image" && it.video) || (filter == "video" && !it.video)) continue;
        if (!q.empty() && Lower(it.title).find(q) == std::string::npos &&
            std::none_of(it.tags.begin(), it.tags.end(), [&](const auto& t){return Lower(t).find(q) != std::string::npos;})) continue;
        const auto position = (size_t)total++;
        if (position < first || out.a.size() == count) continue;
        Json row = Json::Obj();
        row.SetS("id", "src:" + id + ":" + it.id); row.SetS("provider", id); row.SetS("kind", "home");
        row.SetS("typeName", name); row.SetS("title", it.title); row.SetB("isVideo", it.video);
        row.SetS("thumb", it.thumb); row.SetS("preview", it.video ? it.thumb : it.original);
        row.SetS("video", it.video ? it.original : "");
        if (!it.clip.empty()) row.SetS("videoPreview", it.clip);
        row.SetN("rw", it.width); row.SetN("rh", it.height);
        if (it.bytes > 0) { row.SetN("fileBytes", it.bytes); row.SetS("fileMb", FmtBytesText(it.bytes)); }
        Json labels = Json::Arr();
        for (auto& tag : it.tags) labels.Push(Json::S(tag));
        if (labels.a.empty()) labels.Push(Json::S(name));
        row.Set("labels", std::move(labels)); out.Push(std::move(row));
    }
    pages = std::max(1, (total + (int)count - 1) / (int)count);
    more = page < pages;
    return true;
}
} // namespace cc::manifest
