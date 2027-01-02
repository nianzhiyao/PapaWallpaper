#pragma once
// HTML 站点解析壁纸源（ccwall-source/v1 type="html_site"）
// 支持站点：motionbgs / wallpaperscraft / netbian / zzzmh（极简壁纸）
// 说明：这三个站没有公开 JSON 列表接口，这里按页面结构直接解析 HTML。
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <thread>
#include <vector>

namespace cc {

// ---------------- HTML 小工具 ----------------
inline void HtmlAppendUtf8(std::string& out, unsigned int cp) {
    if (cp < 0x80) {
        out.push_back((char)cp);
    } else if (cp < 0x800) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

inline std::string HtmlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { out.push_back(s[i]); continue; }
        size_t semi = s.find(';', i + 1);
        if (semi == std::string::npos || semi - i > 12) { out.push_back(s[i]); continue; }
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent.empty()) { out.push_back(s[i]); continue; }
        bool handled = true;
        if (ent[0] == '#') {
            unsigned int cp = 0;
            if (ent.size() > 2 && (ent[1] == 'x' || ent[1] == 'X')) {
                for (size_t k = 2; k < ent.size(); ++k) {
                    char c = ent[k];
                    cp <<= 4;
                    if (c >= '0' && c <= '9') cp += (unsigned int)(c - '0');
                    else if (c >= 'a' && c <= 'f') cp += (unsigned int)(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') cp += (unsigned int)(c - 'A' + 10);
                    else { handled = false; break; }
                }
            } else {
                for (size_t k = 1; k < ent.size(); ++k) {
                    if (ent[k] < '0' || ent[k] > '9') { handled = false; break; }
                    cp = cp * 10 + (unsigned int)(ent[k] - '0');
                }
            }
            if (handled && cp > 0 && cp <= 0x10FFFF) { HtmlAppendUtf8(out, cp); i = semi; continue; }
            out.push_back(s[i]);
            continue;
        }
        std::string low;
        for (char c : ent) low.push_back((char)tolower((unsigned char)c));
        std::string rep;
        if (low == "amp") rep = "&";
        else if (low == "lt") rep = "<";
        else if (low == "gt") rep = ">";
        else if (low == "quot") rep = "\"";
        else if (low == "apos") rep = "'";
        else if (low == "nbsp") rep = " ";
        else if (low == "middot") rep = "\xC2\xB7";
        else if (low == "mdash") rep = "\xE2\x80\x94";
        else if (low == "ndash") rep = "\xE2\x80\x93";
        else if (low == "hellip") rep = "\xE2\x80\xA6";
        else if (low == "ldquo") rep = "\xE2\x80\x9C";
        else if (low == "rdquo") rep = "\xE2\x80\x9D";
        else if (low == "lsquo") rep = "\xE2\x80\x98";
        else if (low == "rsquo") rep = "\xE2\x80\x99";
        else if (low == "times") rep = "\xC3\x97";
        else if (low == "copy") rep = "\xC2\xA9";
        else handled = false;
        if (handled) { out += rep; i = semi; }
        else out.push_back(s[i]);
    }
    return out;
}

inline std::string HtmlStripTags(const std::string& s) {
    std::string out;
    out.reserve(s.size() / 2);
    bool inTag = false;
    for (char c : s) {
        if (c == '<') { inTag = true; continue; }
        if (c == '>') { if (inTag) { inTag = false; out.push_back(' '); } else out.push_back(c); continue; }
        if (!inTag) out.push_back(c);
    }
    return HtmlDecode(out);
}

// 词法状态机提取标签内属性值（不区分属性名大小写，严格跳过引号内部干扰文本）
inline std::string HtmlAttr(const std::string& tag, const std::string& name) {
    std::string want = Lower(name);
    if (want.empty()) return "";
    size_t i = 0;
    const size_t n = tag.size();
    // 跳过起始 <tagName
    while (i < n && (tag[i] == '<' || isspace((unsigned char)tag[i]))) ++i;
    while (i < n && !isspace((unsigned char)tag[i]) && tag[i] != '>' && tag[i] != '/') ++i;
    while (i < n) {
        while (i < n && (isspace((unsigned char)tag[i]) || tag[i] == '/')) ++i;
        if (i >= n || tag[i] == '>') break;
        size_t nameStart = i;
        while (i < n && !isspace((unsigned char)tag[i]) && tag[i] != '=' && tag[i] != '>' && tag[i] != '/') ++i;
        std::string curName = Lower(tag.substr(nameStart, i - nameStart));
        while (i < n && isspace((unsigned char)tag[i])) ++i;
        std::string val;
        bool hasEq = false;
        if (i < n && tag[i] == '=') {
            hasEq = true;
            ++i;
            while (i < n && isspace((unsigned char)tag[i])) ++i;
            if (i < n && (tag[i] == '"' || tag[i] == '\'')) {
                char q = tag[i++];
                size_t vStart = i;
                while (i < n && tag[i] != q) ++i;
                val = tag.substr(vStart, i - vStart);
                if (i < n && tag[i] == q) ++i;
            } else {
                size_t vStart = i;
                while (i < n && !isspace((unsigned char)tag[i]) && tag[i] != '>') ++i;
                val = tag.substr(vStart, i - vStart);
            }
        }
        if (curName == want) return hasEq ? HtmlDecode(val) : "";
    }
    return "";
}

inline std::string HtmlJoinUrl(const std::string& base, const std::string& rel) {
    if (rel.empty()) return rel;
    if (rel.compare(0, 8, "https://") == 0 || rel.compare(0, 7, "http://") == 0) return rel;
    if (rel.compare(0, 2, "//") == 0) return "https:" + rel;
    size_t scheme = base.find("://");
    size_t hostEnd = (scheme == std::string::npos) ? std::string::npos : base.find('/', scheme + 3);
    std::string origin = (hostEnd == std::string::npos) ? base : base.substr(0, hostEnd);
    if (rel[0] == '/') return origin + rel;
    return base + rel;
}

inline bool HtmlAllDigits(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s) if (c < '0' || c > '9') return false;
    return true;
}

// 在纯文本里找第一个 "1920x1080" 形式的分辨率
inline bool HtmlFindRes(const std::string& text, int& rw, int& rh) {
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] >= '0' && text[i] <= '9') {
            size_t j = i;
            while (j < text.size() && text[j] >= '0' && text[j] <= '9') j++;
            size_t len = j - i;
            if ((len == 3 || len == 4) && j < text.size() && (text[j] == 'x' || text[j] == 'X')) {
                size_t k = j + 1;
                size_t m = k;
                while (m < text.size() && text[m] >= '0' && text[m] <= '9') m++;
                size_t len2 = m - k;
                if (len2 == 3 || len2 == 4) {
                    bool prevOk = (i == 0) || !(isalnum((unsigned char)text[i - 1]));
                    bool nextOk = (m >= text.size()) || !(isalnum((unsigned char)text[m]));
                    if (prevOk && nextOk) {
                        int w = atoi(text.substr(i, len).c_str());
                        int h = atoi(text.substr(k, len2).c_str());
                        if (w >= 320 && h >= 240 && w <= 12288 && h <= 12288) { rw = w; rh = h; return true; }
                    }
                }
            }
            i = j;
        } else {
            i++;
        }
    }
    return false;
}

inline Headers HtmlHeaders(const Json& src, const std::string& referer, bool jsonAccept = false) {
    Headers h;
    h.emplace_back("User-Agent", kUA);
    h.emplace_back("Accept", jsonAccept ? "application/json,text/plain,*/*" : "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    h.emplace_back("Accept-Language", "zh-CN,zh;q=0.9,en;q=0.8");
    if (!referer.empty()) h.emplace_back("Referer", referer);
    if (const Json* hs = src.Get("headers"); hs && hs->isObj()) {
        for (const auto& kv : hs->o) h.emplace_back(kv.first, kv.second.AsStr());
    }
    return h;
}

inline Json HtmlItem(const std::string& sid, const std::string& name, const std::string& wid,
                     const std::string& title, const std::string& thumb, const std::string& preview,
                     const std::string& video, bool isVideo, int rw, int rh,
                     const std::string& fileMb, const std::vector<std::string>& labels) {
    Json it = Json::Obj();
    it.SetS("id", "src:" + sid + ":" + wid);
    it.SetS("provider", sid);
    it.SetS("kind", "home");
    it.SetS("typeName", name);
    it.SetS("title", title.empty() ? name : title);
    it.SetB("isVideo", isVideo);
    it.SetS("thumb", thumb);
    it.SetS("preview", preview);
    it.SetS("video", video);
    it.SetN("rw", rw);
    it.SetN("rh", rh);
    it.SetS("fileMb", fileMb);
    it.SetS("pageUrl", "");
    Json lb = Json::Arr();
    for (const auto& l : labels) if (!l.empty()) lb.Push(Json::S(l));
    it.Set("labels", lb);
    return it;
}

// ---------------- motionbgs.com（动态壁纸视频） ----------------
inline bool FetchMotionBgsPage(const Json& src, const std::string& sid, const std::string& name, int page,
                               const std::string& tq, const Json* catParams,
                               Json& outItems, int& pages, bool& hasMore, std::string& err) {
    std::string cat = (catParams && catParams->isObj()) ? Trim(catParams->Str("cat", "")) : "";
    while (!cat.empty() && cat.front() == '/') cat.erase(cat.begin());
    while (!cat.empty() && cat.back() == '/') cat.pop_back();
    std::string url = "https://motionbgs.com/";
    if (!tq.empty()) {
        if (page > 1) url = "https://motionbgs.com/tag:" + UrlEncode(tq) + "/" + std::to_string(page) + "/";
        else url = "https://motionbgs.com/search?q=" + UrlEncode(tq);
    } else {
        if (cat.empty()) {
            if (page > 1) url = "https://motionbgs.com/" + std::to_string(page) + "/";
        } else {
            url = "https://motionbgs.com/" + cat + "/";
            if (page > 1) url += std::to_string(page) + "/";
        }
    }
    HttpResult r = HttpGet(url, HtmlHeaders(src, "https://motionbgs.com/"), 20000);
    if (!r.ok || r.status != 200) {
        err = "motionbgs 页面请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    const std::string& html = r.body;
    std::set<std::string> seen;
    size_t pos = 0;
    while ((pos = html.find("<figure", pos)) != std::string::npos) {
        size_t figEnd = html.find("</figure>", pos);
        if (figEnd == std::string::npos) break;
        std::string blk = html.substr(pos, figEnd - pos);
        pos = figEnd + 9;
        size_t fig = blk.find("<img");
        if (fig == std::string::npos) continue;
        size_t imgEnd = blk.find('>', fig);
        if (imgEnd == std::string::npos) continue;
        std::string imgTag = blk.substr(fig, imgEnd - fig + 1);
        std::string title = HtmlAttr(imgTag, "alt");
        std::string srcAttr = HtmlAttr(imgTag, "src");
        if (title.empty() || srcAttr.empty()) continue;
        // 优先取 <source type=image/jpeg srcset=...> 里的原图（页面标签可能是无引号属性）
        std::string poster;
        size_t sp = 0;
        while ((sp = blk.find("<source", sp)) != std::string::npos) {
            size_t se = blk.find('>', sp);
            if (se == std::string::npos) break;
            std::string stag = blk.substr(sp, se - sp + 1);
            std::string ss = HtmlAttr(stag, "srcset");
            sp = se + 1;
            if (ss.size() > 4 && ss.compare(ss.size() - 4, 4, ".jpg") == 0) { poster = ss; break; }
        }
        if (poster.empty()) poster = srcAttr;
        if (poster.empty()) continue;
        size_t comma = poster.find(',');
        if (comma != std::string::npos) poster = Trim(poster.substr(0, comma));
        if (poster.empty()) continue;
        std::string thumb = HtmlJoinUrl("https://motionbgs.com/", srcAttr);
        // poster 形如 /i/c/364x205/media/10540/slug.3840x2160.jpg -> 取 /media/ 之后拼原图
        size_t med = poster.find("/media/");
        if (med == std::string::npos) continue;
        std::string mediaPath = poster.substr(med); // /media/10540/slug.3840x2160.jpg
        std::string fullPoster = "https://motionbgs.com" + mediaPath;
        size_t idStart = 7; // skip "/media/"
        size_t j = idStart;
        while (j < mediaPath.size() && mediaPath[j] >= '0' && mediaPath[j] <= '9') j++;
        std::string id = mediaPath.substr(idStart, j - idStart);
        if (id.empty() || j >= mediaPath.size() || mediaPath[j] != '/' || seen.count(id)) continue;
        seen.insert(id);
        int rw = 3840, rh = 2160;
        size_t dot = mediaPath.rfind('.');
        size_t us = (dot == std::string::npos) ? std::string::npos : mediaPath.rfind('_', dot);
        if (us != std::string::npos) {
            int w = 0, h = 0;
            if (HtmlFindRes(mediaPath.substr(us), w, h)) { rw = w; rh = h; }
        }
        // 只有真正带视频 ID 的 /dl/ 链接才算，避免抓到推荐位/非壁纸条目
        if (fullPoster.find(".jpg") == std::string::npos && fullPoster.find(".webp") == std::string::npos) continue;
        std::string t2 = title;
        const std::string suf = " live wallpaper";
        if (t2.size() > suf.size() && Lower(t2.substr(t2.size() - suf.size())) == suf)
            t2 = t2.substr(0, t2.size() - suf.size());
        std::string video = "https://motionbgs.com/dl/4k/" + id;
        std::vector<std::string> labels = {"动态壁纸"};
        if (!cat.empty()) labels.push_back(cat);
        if (rw >= 3840) labels.push_back("4K");
        outItems.Push(HtmlItem(sid, name, "m" + id, t2, thumb, fullPoster, video, true, rw, rh, "", labels));
    }
    if (outItems.a.empty()) {
        err = "motionbgs 未解析到壁纸条目（页面结构可能已变化）";
        return false;
    }
    hasMore = outItems.a.size() >= 6;
    pages = hasMore ? page + 1 : page;
    return true;
}

// ---------------- wallpaperscraft.com ----------------
inline bool FetchWallpapersCraftPage(const Json& src, const std::string& sid, const std::string& name, int page,
                                     const std::string& tq, const Json* catParams,
                                     Json& outItems, int& pages, bool& hasMore, std::string& err) {
    std::string cat = (catParams && catParams->isObj()) ? Trim(catParams->Str("cat", "")) : "";
    if (cat.empty()) cat = "nature";
    std::string url;
    if (!tq.empty()) {
        url = "https://wallpaperscraft.com/search/?query=" + UrlEncode(tq) + "&page=" + std::to_string(std::max(1, page));
    } else {
        url = "https://wallpaperscraft.com/catalog/" + UrlEncode(cat);
        if (page > 1) url += "/page" + std::to_string(page);
    }
    HttpResult r = HttpGet(url, HtmlHeaders(src, "https://wallpaperscraft.com/"), 20000);
    if (!r.ok || r.status != 200) {
        err = "wallpaperscraft 页面请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    const std::string& html = r.body;
    std::set<std::string> seen;
    size_t pos = 0;
    while ((pos = html.find("class=\"wallpapers__item\"", pos)) != std::string::npos) {
        size_t end = html.find("</li>", pos);
        if (end == std::string::npos) break;
        std::string blk = html.substr(pos, end - pos);
        pos = end + 5;
        size_t hp = blk.find("href=\"/wallpaper/");
        if (hp == std::string::npos) continue;
        size_t hs = hp + 16;
        size_t he = blk.find('"', hs);
        if (he == std::string::npos) continue;
        std::string slug = blk.substr(hs, he - hs);
        if (slug.empty() || seen.count(slug)) continue;
        seen.insert(slug);
        size_t ip = blk.find("<img");
        if (ip == std::string::npos) continue;
        size_t ie = blk.find('>', ip);
        if (ie == std::string::npos) continue;
        std::string imgTag = blk.substr(ip, ie - ip + 1);
        std::string thumb = HtmlAttr(imgTag, "src");
        if (thumb.empty()) thumb = HtmlAttr(imgTag, "data-src");
        std::string alt = HtmlAttr(imgTag, "alt");
        int rw = 1920, rh = 1080;
        HtmlFindRes(HtmlStripTags(blk), rw, rh);
        // 用列表里标注的分辨率重拼原图地址
        std::string preview = thumb;
        size_t dot = thumb.rfind('.');
        size_t us = (dot == std::string::npos) ? std::string::npos : thumb.rfind('_', dot);
        if (us != std::string::npos && _stricmp(thumb.c_str() + us, "_300x168.jpg") == 0) {
            preview = thumb.substr(0, us) + "_" + std::to_string(rw) + "x" + std::to_string(rh) + thumb.substr(dot);
        }
        std::string title = alt;
        const std::string pre = "Preview wallpaper ";
        if (title.compare(0, pre.size(), pre) == 0) title = title.substr(pre.size());
        // 把逗号分隔改成中点分隔，标题更短
        std::string nicer;
        for (size_t k = 0; k < title.size(); ++k) {
            if (title[k] == ',' && k + 1 < title.size() && title[k + 1] == ' ') {
                nicer += " · ";
                ++k;
            } else {
                nicer.push_back(title[k]);
            }
        }
        std::vector<std::string> labels = {"WallpapersCraft", cat, std::to_string(rw) + "x" + std::to_string(rh)};
        outItems.Push(HtmlItem(sid, name, slug, nicer, thumb, preview, "", false, rw, rh, "", labels));
    }
    if (outItems.a.empty()) {
        err = "wallpaperscraft 未解析到壁纸条目（页面结构可能已变化）";
        return false;
    }
    hasMore = outItems.a.size() >= 12;
    pages = hasMore ? page + 1 : page;
    return true;
}

// ---------------- pic.netbian.com（彼岸图网） ----------------
inline bool FetchNetbianPage(const Json& src, const std::string& sid, const std::string& name, int page,
                             const std::string& tq, const Json* catParams,
                             Json& outItems, int& pages, bool& hasMore, std::string& err) {
    std::string cat = (catParams && catParams->isObj()) ? Trim(catParams->Str("cat", "")) : "";
    while (!cat.empty() && cat.front() == '/') cat.erase(cat.begin());
    while (!cat.empty() && cat.back() == '/') cat.pop_back();
    if (cat.empty()) cat = "4kfengjing";
    const std::string home = "https://pic.netbian.com/";
    HttpResult r;
    if (!tq.empty()) {
        if (page > 1) { pages = 1; hasMore = false; return true; } // 搜索结果只有第一页
        Headers h = HtmlHeaders(src, home, false);
        h.emplace_back("Content-Type", "application/x-www-form-urlencoded");
        std::string body = "keyboard=" + UrlEncode(tq) + "&submit=&tempid=1&tbname=photo&show=title";
        r = HttpRequest("POST", "https://pic.netbian.com/e/search/index.php", h, body, 20000);
    } else {
        std::string url = home + cat + "/";
        if (page > 1) url += "index_" + std::to_string(page) + ".html";
        r = HttpGet(url, HtmlHeaders(src, home), 20000);
    }
    if (!r.ok || r.status != 200) {
        err = "彼岸图网页面请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    struct Pending { std::string id, thumb, alt; };
    std::vector<Pending> pend;
    std::set<std::string> seen;
    const std::string& html = r.body;
    size_t pos = 0;
    while ((pos = html.find("href=\"/tupian/", pos)) != std::string::npos) {
        size_t hs = pos + 14;
        size_t he = html.find(".html", hs);
        if (he == std::string::npos) break;
        std::string id = html.substr(hs, he - hs);
        pos = he;
        if (!HtmlAllDigits(id) || seen.count(id)) continue;
        size_t ip = html.find("<img", he);
        if (ip == std::string::npos || ip - he > 1200) continue;
        size_t ie = html.find('>', ip);
        if (ie == std::string::npos) break;
        std::string imgTag = html.substr(ip, ie - ip + 1);
        std::string srcAttr = HtmlAttr(imgTag, "src");
        std::string alt = HtmlAttr(imgTag, "alt");
        if (srcAttr.empty()) continue;
        seen.insert(id);
        pend.push_back({id, HtmlJoinUrl(home, srcAttr), alt});
        pos = ie;
    }
    if (pend.empty()) {
        err = tq.empty() ? "彼岸图网未解析到壁纸条目（页面结构可能已变化）" : "彼岸图网没有找到相关壁纸";
        if (!tq.empty()) { pages = 1; hasMore = false; return true; }
        return false;
    }
    struct Detail { bool ok = false; std::string preview, title, fileMb; int rw = 0, rh = 0; };
    std::vector<Detail> details(pend.size());
    std::atomic<int> nextIdx{0};
    auto worker = [&]() {
        for (;;) {
            int i = nextIdx.fetch_add(1);
            if (i >= (int)pend.size()) break;
            const std::string u = "https://pic.netbian.com/tupian/" + pend[i].id + ".html";
            HttpResult dr = HttpGet(u, HtmlHeaders(src, "https://pic.netbian.com/"), 15000);
            if (!dr.ok || dr.status != 200) continue;
            size_t pp = dr.body.find("class=\"photo-pic\"");
            if (pp == std::string::npos) continue;
            size_t ip = dr.body.find("<img", pp);
            if (ip == std::string::npos) continue;
            size_t ie = dr.body.find('>', ip);
            if (ie == std::string::npos) continue;
            std::string tag = dr.body.substr(ip, ie - ip + 1);
            std::string orig = HtmlAttr(tag, "src");
            std::string title = HtmlAttr(tag, "title");
            if (title.empty()) title = HtmlAttr(tag, "alt");
            Detail& d = details[i];
            if (orig.empty()) continue;
            d.preview = HtmlJoinUrl("https://pic.netbian.com/", orig);
            d.title = title;
            std::string text = HtmlStripTags(dr.body);
            size_t rp = text.find("原始分辨率为");
            if (rp != std::string::npos) {
                int w = 0, h = 0;
                if (HtmlFindRes(text.substr(rp, 80), w, h)) { d.rw = w; d.rh = h; }
            }
            size_t fp = text.find("文件体积");
            if (fp != std::string::npos) {
                std::string seg = text.substr(fp + 12, 24);
                size_t k = 0;
                while (k < seg.size() && ((seg[k] >= '0' && seg[k] <= '9') || seg[k] == '.')) k++;
                if (k > 0) d.fileMb = seg.substr(0, k) + " MB";
            }
            d.ok = true;
        }
    };
    std::vector<std::thread> ths;
    int nth = std::min(4, (int)pend.size());
    for (int t = 0; t < nth; ++t) ths.emplace_back(worker);
    for (auto& t : ths) t.join();
    for (size_t i = 0; i < pend.size(); ++i) {
        const Pending& p = pend[i];
        const Detail& d = details[i];
        std::string title = d.title.empty() ? p.alt : d.title;
        std::string preview = d.ok ? d.preview : p.thumb;
        int rw = d.rw, rh = d.rh;
        std::vector<std::string> labels = {"彼岸图网", cat};
        if (rw >= 3840) labels.push_back("4K");
        outItems.Push(HtmlItem(sid, name, p.id, title, p.thumb, preview, "", false, rw, rh, d.fileMb, labels));
    }
    hasMore = tq.empty() && pend.size() >= 12;
    pages = hasMore ? page + 1 : page;
    return true;
}

// ---------------- bz.zzzmh.cn（极简壁纸） ----------------
inline bool FetchZzzmhPage(const Json& src, const std::string& sid, const std::string& name, int page,
                           const std::string& tq, const Json* catParams, const Json* filterVals,
                           Json& outItems, int& pages, int& total, bool& hasMore, std::string& err) {
    const int pageSize = 24;
    std::string url = "https://bz.zzzmh.cn/api/cards?offset=" + std::to_string((std::max(1, page) - 1) * pageSize);
    if (!tq.empty()) url += "&q=" + UrlEncode(tq) + "&from=search";
    if (catParams && catParams->isObj()) {
        std::string type = Trim(catParams->Str("type", ""));
        if (!type.empty()) url += "&type=" + UrlEncode(type);
    }
    if (filterVals && filterVals->isObj()) {
        std::string sort = Trim(filterVals->Str("sort", ""));
        if (!sort.empty()) url += "&sort=" + UrlEncode(sort);
    }
    HttpResult r = HttpGet(url, HtmlHeaders(src, "https://bz.zzzmh.cn/", true), 20000);
    if (!r.ok || r.status != 200) {
        err = "极简壁纸接口请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    bool jok = false;
    Json j = Json::Parse(r.body, &jok);
    if (!jok || !j.isObj()) { err = "极简壁纸接口返回不是有效 JSON"; return false; }
    total = (int)j.Num("total", 0);
    int next = (int)j.Num("next", 0);
    std::string cards = j.Str("cards", "");
    pages = total > 0 ? (total + pageSize - 1) / pageSize : (next > 0 ? page + 1 : 1);
    if (pages < page) pages = page;
    hasMore = page < pages;
    struct Pending { std::string pid, thumb, alt, tag; };
    std::vector<Pending> pend;
    std::set<std::string> seen;
    size_t pos = 0;
    while ((pos = cards.find("class=\"card\"", pos)) != std::string::npos) {
        size_t aEnd = cards.find("</a>", pos);
        if (aEnd == std::string::npos) break;
        std::string blk = cards.substr(pos, aEnd - pos + 4);
        pos = aEnd + 4;
        size_t hp = blk.find("href=\"/wallpaper/");
        if (hp == std::string::npos) continue;
        size_t hs = hp + 16;
        size_t he = blk.find('"', hs);
        if (he == std::string::npos) continue;
        std::string pid = blk.substr(hs, he - hs);
        if (pid.empty() || seen.count(pid)) continue;
        size_t ip = blk.find("<img");
        if (ip == std::string::npos) continue;
        size_t ie = blk.find('>', ip);
        if (ie == std::string::npos) continue;
        std::string imgTag = blk.substr(ip, ie - ip + 1);
        std::string thumb = HtmlAttr(imgTag, "src");
        std::string alt = HtmlAttr(imgTag, "alt");
        std::string tag;
        size_t tp = blk.find("class=\"tag\"");
        if (tp != std::string::npos) {
            size_t ts = blk.find('>', tp);
            size_t te = blk.find('<', ts == std::string::npos ? tp : ts);
            if (ts != std::string::npos && te != std::string::npos) tag = Trim(HtmlDecode(blk.substr(ts + 1, te - ts - 1)));
        }
        seen.insert(pid);
        pend.push_back({pid, thumb, alt, tag});
    }
    if (pend.empty()) {
        if (!tq.empty()) { pages = 1; hasMore = false; return true; }
        err = "极简壁纸未解析到壁纸条目（接口返回结构可能已变化）";
        return false;
    }
    struct Detail { bool ok = false; std::string preview, title; int rw = 0, rh = 0; };
    std::vector<Detail> details(pend.size());
    std::atomic<int> nextIdx{0};
    auto worker = [&]() {
        for (;;) {
            int i = nextIdx.fetch_add(1);
            if (i >= (int)pend.size()) break;
            const std::string u = "https://bz.zzzmh.cn/api/wallpaper/" + pend[i].pid;
            HttpResult dr = HttpGet(u, HtmlHeaders(src, "https://bz.zzzmh.cn/", false), 15000);
            if (!dr.ok || dr.status != 200) continue;
            Detail& d = details[i];
            size_t dp = dr.body.find("data-title=\"");
            if (dp != std::string::npos) {
                size_t de = dr.body.find('"', dp + 12);
                if (de != std::string::npos) {
                    std::string t = HtmlDecode(dr.body.substr(dp + 12, de - dp - 12));
                    const std::string suf = " · 极简壁纸";
                    if (t.size() > suf.size() && t.compare(t.size() - suf.size(), suf.size(), suf) == 0)
                        t = t.substr(0, t.size() - suf.size());
                    d.title = t;
                }
            }
            size_t fp = dr.body.find("class=\"frame\"");
            if (fp != std::string::npos) {
                size_t ip = dr.body.find("<img", fp);
                if (ip != std::string::npos) {
                    size_t ie = dr.body.find('>', ip);
                    if (ie != std::string::npos) {
                        std::string tag = dr.body.substr(ip, ie - ip + 1);
                        std::string srcAttr = HtmlAttr(tag, "src");
                        if (!srcAttr.empty()) {
                            d.preview = HtmlJoinUrl("https://bz.zzzmh.cn/", srcAttr);
                            d.rw = atoi(HtmlAttr(tag, "width").c_str());
                            d.rh = atoi(HtmlAttr(tag, "height").c_str());
                            d.ok = true;
                        }
                    }
                }
            }
        }
    };
    std::vector<std::thread> ths;
    int nth = std::min(4, (int)pend.size());
    for (int t = 0; t < nth; ++t) ths.emplace_back(worker);
    for (auto& t : ths) t.join();
    for (size_t i = 0; i < pend.size(); ++i) {
        const Pending& p = pend[i];
        const Detail& d = details[i];
        std::string title = d.title.empty() ? (p.alt.empty() ? name : p.alt) : d.title;
        std::string preview = d.ok ? d.preview : p.thumb;
        std::vector<std::string> labels = {"极简壁纸"};
        if (!p.tag.empty()) labels.push_back(p.tag);
        if (d.rw >= 1920) labels.push_back("1080P+");
        outItems.Push(HtmlItem(sid, name, p.pid, title, p.thumb, preview, "", false, d.rw, d.rh, "", labels));
    }
    return true;
}

// ---------------- 通用小工具 ----------------
inline std::string HtmlOneLine(const std::string& in) {
    std::string t = Trim(in);
    std::string out;
    out.reserve(t.size());
    bool lastSpace = false;
    for (char c : t) {
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c == ' ') {
            if (lastSpace) continue;
            lastSpace = true;
        } else {
            lastSpace = false;
        }
        out.push_back(c);
    }
    return Trim(out);
}

inline std::string HtmlCommaNice(const std::string& in) {
    std::string out;
    for (size_t k = 0; k < in.size(); ++k) {
        if (in[k] == ',') {
            out += " \xC2\xB7 ";
            if (k + 1 < in.size() && in[k + 1] == ' ') ++k;
        } else {
            out.push_back(in[k]);
        }
    }
    return out;
}

inline std::string HtmlStripBom(const std::string& s) {
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        return s.substr(3);
    return s;
}

inline std::vector<std::string> HtmlSplitComma(const std::string& s, size_t maxN) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size() && out.size() < maxN) {
        size_t c = s.find(',', start);
        std::string part = Trim(s.substr(start, c == std::string::npos ? std::string::npos : c - start));
        if (!part.empty()) out.push_back(part);
        if (c == std::string::npos) break;
        start = c + 1;
    }
    return out;
}

// ---------------- wallspic.com（JSON-LD 相册列表） ----------------
inline bool FetchWallspicPage(const Json& src, const std::string& sid, const std::string& name, int page,
                              const std::string& tq, const Json* catParams,
                              Json& outItems, int& pages, bool& hasMore, std::string& err) {
    if (!tq.empty()) { err = "Wallspic 不支持关键词搜索，请用相册分类浏览"; return false; }
    std::string album = (catParams && catParams->isObj()) ? Trim(catParams->Str("album", "")) : "";
    if (album.empty()) album = "for_desktop";
    int p = page < 1 ? 1 : page;
    std::string url = "https://wallspic.com/cn/album/" + UrlEncode(album);
    if (p > 1) url += "?page=" + std::to_string(p);
    HttpResult r = HttpGet(url, HtmlHeaders(src, "https://wallspic.com/cn/"), 20000);
    if (!r.ok || r.status != 200) {
        err = "Wallspic 页面请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    const std::string& html = r.body;
    std::set<std::string> seen;
    size_t lp = 0;
    while ((lp = html.find("application/ld+json", lp)) != std::string::npos) {
        size_t gt = html.find('>', lp);
        if (gt == std::string::npos) break;
        size_t close = html.find("</script>", gt);
        if (close == std::string::npos) break;
        std::string block = html.substr(gt + 1, close - gt - 1);
        lp = close + 9;
        bool jok = false;
        Json j = Json::Parse(block, &jok);
        if (!jok) continue;
        std::vector<const Json*> objs;
        if (j.isArr()) {
            for (const auto& el : j.a) if (el.isObj()) objs.push_back(&el);
        } else if (j.isObj()) {
            objs.push_back(&j);
        }
        for (const Json* o : objs) {
            if (o->Str("@type", "") != "ImageObject") continue;
            std::string cu = o->Str("contentUrl", "");
            if (cu.empty()) continue;
            std::string wid;
            size_t sl = cu.rfind('/');
            if (sl != std::string::npos && sl > 0) {
                size_t ps = cu.rfind('/', sl - 1);
                if (ps != std::string::npos) wid = cu.substr(ps + 1, sl - ps - 1);
            }
            if (wid.empty() || !HtmlAllDigits(wid) || seen.count(wid)) continue;
            seen.insert(wid);
            std::string thumb;
            if (const Json* tn = o->Get("thumbnail"); tn && tn->isObj()) thumb = tn->Str("contentUrl", "");
            if (thumb.empty()) thumb = cu;
            std::string desc = HtmlOneLine(o->Str("description", ""));
            std::string tags = desc;
            size_t wd = desc.find(" 壁纸");
            if (wd != std::string::npos && wd >= 2) tags = Trim(desc.substr(0, wd));
            std::string title = tags;
            size_t cm = title.find(',');
            if (cm != std::string::npos) title = Trim(title.substr(0, cm));
            int rw = 0, rh = 0;
            HtmlFindRes(cu, rw, rh);
            std::vector<std::string> labels = {"Wallspic"};
            for (const auto& t : HtmlSplitComma(tags, 8)) labels.push_back(t);
            if (rw >= 3840) labels.push_back("4K");
            outItems.Push(HtmlItem(sid, name, wid, title, thumb, cu, "", false, rw, rh, "", labels));
        }
    }
    if (outItems.a.empty()) {
        err = "Wallspic 未解析到壁纸条目（相册不存在或页面结构已变化）";
        return false;
    }
    hasMore = outItems.a.size() >= 20;
    pages = hasMore ? p + 1 : p;
    return true;
}

// ---------------- pic.cosine.ren（Cosine Gallery） ----------------
inline bool FetchCosinePage(const Json& src, const std::string& sid, const std::string& name, int page,
                            const std::string& tq, Json& outItems, int& pages, int& total, bool& hasMore,
                            std::string& err) {
    if (!tq.empty()) { err = "Cosine Gallery 不支持关键词搜索"; return false; }
    const int lim = 30;
    int p = page < 1 ? 1 : page;
    std::string url = "https://pic.cosine.ren/api/gallery?page=" + std::to_string(p) + "&limit=" + std::to_string(lim);
    HttpResult r = HttpGet(url, HtmlHeaders(src, "https://pic.cosine.ren/", true), 20000);
    if (!r.ok || r.status != 200) {
        if (r.winError == ERROR_WINHTTP_SECURE_FAILURE || r.winError == ERROR_WINHTTP_SECURE_CERT_DATE_INVALID ||
            r.winError == ERROR_WINHTTP_SECURE_INVALID_CA || r.winError == ERROR_WINHTTP_SECURE_CERT_CN_INVALID)
            err = "Cosine Gallery 安全连接失败，网站证书可能已过期或无效。若电脑时间正确，请等待网站修复后重试。";
        else if (r.status == 0)
            err = "暂时无法连接 Cosine Gallery，请稍后重试（系统错误 " + std::to_string(r.winError) + "）";
        else err = "Cosine Gallery 接口请求失败（HTTP " + std::to_string(r.status) + "）";
        return false;
    }
    bool jok = false;
    Json j = Json::Parse(HtmlStripBom(r.body), &jok);
    if (!jok || !j.isObj()) { err = "Cosine Gallery 接口返回不是有效 JSON"; return false; }
    const Json* arts = j.Get("artworks");
    if (!arts || !arts->isArr()) { err = "Cosine Gallery 未解析到壁纸条目"; return false; }
    total = (int)j.Num("total", 0);
    bool hasNext = j.Bool("hasNextPage", false);
    pages = total > 0 ? (total + lim - 1) / lim : (hasNext ? p + 1 : p);
    if (pages < p) pages = p;
    hasMore = hasNext || p < pages;
    for (const auto& a : arts->a) {
        if (!a.isObj()) continue;
        std::string wid = a.Str("uuid", "");
        if (wid.empty()) wid = a.Str("id", "");
        if (wid.empty()) continue;
        std::string img = a.Str("imageUrl", "");
        if (!img.empty()) img = HtmlJoinUrl("https://pic.cosine.ren/", img);
        std::string thumb = a.Str("thumbnailUrl", "");
        if (thumb.empty()) thumb = a.Str("fallbackImageUrl", "");
        if (!thumb.empty()) thumb = HtmlJoinUrl("https://pic.cosine.ren/",thumb);
        if (thumb.empty()) thumb = img;
        if (thumb.empty()) continue;
        std::string title = HtmlOneLine(a.Str("title", ""));
        int rw = (int)a.Num("width", 0), rh = (int)a.Num("height", 0);
        std::vector<std::string> labels = {"Cosine Gallery"};
        if (const Json* tg = a.Get("tags"); tg && tg->isArr()) {
            for (const auto& t : tg->a) {
                if (t.isStr() && !t.s.empty()) labels.push_back(t.s);
                if (labels.size() >= 8) break;
            }
        }
        outItems.Push(HtmlItem(sid, name, wid, title, thumb, img, "", false, rw, rh, "", labels));
    }
    if (outItems.a.empty()) { err = "Cosine Gallery 未解析到壁纸条目"; return false; }
    return true;
}

// ---------------- www.peoo.cn（每页 6 条，start 偏移分页） ----------------
inline bool FetchPeooPage(const Json& src, const std::string& sid, const std::string& name, int page,
                          const std::string& tq, const Json* catParams,
                          Json& outItems, int& pages, int& total, bool& hasMore, std::string& err) {
    if (!tq.empty()) { err = "Peoo 不支持关键词搜索"; return false; }
    std::string cid = (catParams && catParams->isObj()) ? Trim(catParams->Str("cid", "")) : "";
    if (cid.empty()) cid = "36";
    const int per = 6;
    int p = page < 1 ? 1 : page;
    int start = (p - 1) * per;
    std::string url = "https://www.peoo.cn/?cid=" + UrlEncode(cid) + "&start=" + std::to_string(start);
    HttpResult r = HttpGet(url, HtmlHeaders(src, "https://www.peoo.cn/", true), 20000);
    if (!r.ok || r.status != 200) {
        err = "Peoo 接口请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    bool jok = false;
    Json j = Json::Parse(HtmlStripBom(r.body), &jok);
    if (!jok || !j.isObj()) { err = "Peoo 接口返回不是有效 JSON"; return false; }
    const Json* data = j.Get("data");
    if (!data || !data->isArr()) { err = "Peoo 未解析到壁纸条目"; return false; }
    total = (int)j.Num("total", 0);
    for (const auto& it : data->a) {
        if (!it.isObj()) continue;
        std::string id = it.Str("id", "");
        if (id.empty()) id = Json::NumToStr(it.Num("id", 0));
        std::string preview = it.Str("url", "");
        if (preview.empty()) continue;
        std::string thumb = it.Str("thumbnail", "");
        if (thumb.empty()) thumb = preview;
        std::string title = HtmlOneLine(it.Str("title", ""));
        std::vector<std::string> labels = {"Peoo", "分类 " + cid};
        outItems.Push(HtmlItem(sid, name, id, title, thumb, preview, "", false, 0, 0, "", labels));
    }
    hasMore = total > 0 ? (p * per < total) : (data->a.size() >= (size_t)per);
    pages = total > 0 ? (total + per - 1) / per : (hasMore ? p + 1 : p);
    if (outItems.a.empty()) { err = "Peoo 未解析到壁纸条目"; return false; }
    return true;
}

// ---------------- 小鸟壁纸（wp.shanhutech.cn 一组 JSON 接口） ----------------
// Only normalize the image host used by this provider's public static list.
// Keep the untouched full-size path for detail/download. Never enable HTTP globally.
inline bool BirdImages(std::string& original, std::string& thumb) {
    const std::string root = "cdn-hsyq-static.shanhutech.cn/bizhi/staticwp/";
    if (StartsWith(original,"http://"+root)) original="https:"+original.substr(5);
    if (!IsHttpsUrl(original)) return false;
    thumb=original;
    if (StartsWith(original,"https://"+root) && original.find_first_of("?#")==std::string::npos)
        thumb+="?x-oss-process=image/resize,m_fill,h_163,w_302/format,webp";
    return true;
}

inline bool FetchShanhutechPage(const Json& src, const std::string& sid, const std::string& name, int page,
                                const std::string& tq, const Json* catParams,
                                Json& outItems, int& pages, int& total, bool& hasMore, std::string& err) {
    std::string cid = "", tag = "";
    if (catParams && catParams->isObj()) {
        cid = Trim(catParams->Str("cid", ""));
        tag = Trim(catParams->Str("tag", ""));
    }
    const int cnt = 20;
    int p = page < 1 ? 1 : page;
    std::string url;
    if (!tq.empty()) {
        url = "https://wp.shanhutech.cn/intf/search?content=" + UrlEncode(tq) + "&pageno=" + std::to_string(p) +
              "&count=" + std::to_string(cnt) + "&type=search";
    } else if (!tag.empty()) {
        url = "https://wp.shanhutech.cn/intf/GetListByHotTag?tag=" + UrlEncode(tag) + "&pageno=" + std::to_string(p) +
              "&count=" + std::to_string(cnt);
    } else if (!cid.empty()) {
        url = "https://wp.shanhutech.cn/intf/GetListByCategory?cids=" + UrlEncode(cid) + "&pageno=" + std::to_string(p) +
              "&count=" + std::to_string(cnt);
    } else {
        url = "https://shcdn-wp.shanhutech.cn/intf/newestList?pageno=" + std::to_string(p) + "&count=" + std::to_string(cnt);
    }
    HttpResult r = HttpGet(url, HtmlHeaders(src, "https://wp-front.shanhutech.cn/", true), 20000);
    if (!r.ok || r.status != 200) {
        err = "小鸟壁纸接口请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    bool jok = false;
    Json j = Json::Parse(HtmlStripBom(r.body), &jok);
    if (!jok || !j.isObj()) { err = "小鸟壁纸接口返回不是有效 JSON"; return false; }
    const Json* data = j.Get("data");
    if (!data || !data->isObj()) {
        err = "小鸟壁纸接口返回异常（errno=" + Json::NumToStr(j.Num("errno", -1)) + "）";
        return false;
    }
    total = (int)data->Num("total_count", 0);
    int tp = (int)data->Num("total_page", 0);
    const Json* list = data->Get("list");
    if (!list || !list->isArr()) { err = "小鸟壁纸未解析到壁纸条目"; return false; }
    for (const auto& it : list->a) {
        if (!it.isObj()) continue;
        std::string id = it.Str("id", "");
        if (id.empty()) id = Json::NumToStr(it.Num("id", 0));
        std::string purl = it.Str("url", ""), thumb;
        if (!BirdImages(purl,thumb)) continue;
        std::string category = HtmlOneLine(it.Str("category", ""));
        std::string tagStr = HtmlOneLine(it.Str("tag", ""));
        std::string title = HtmlCommaNice(tagStr.empty() ? category : tagStr);
        std::vector<std::string> labels = {"小鸟壁纸"};
        if (!category.empty()) labels.push_back(category);
        for (const auto& t : HtmlSplitComma(tagStr, 6)) labels.push_back(t);
        outItems.Push(HtmlItem(sid, name, id, title, thumb, purl, "", false, 0, 0, "", labels));
    }
    if (outItems.a.empty()) { err = "小鸟壁纸未解析到壁纸条目"; return false; }
    pages = tp > 0 ? tp : (list->a.size() >= (size_t)cnt ? p + 1 : p);
    if (pages < p) pages = p;
    hasMore = p < pages;
    return true;
}

// ---------------- wall.izuiyou.com（最右壁纸，POST JSON 接口） ----------------
inline bool FetchIzuiyouPage(const Json& src, const std::string& sid, const std::string& name, int page,
                             const std::string& tq, const Json* catParams,
                             Json& outItems, int& pages, int& total, bool& hasMore, std::string& err) {
    if (!tq.empty()) { err = "最右壁纸不支持关键词搜索"; return false; }
    std::string cid = (catParams && catParams->isObj()) ? Trim(catParams->Str("cid", "")) : "";
    if (cid.empty()) cid = "1";
    const int per = 20;
    int p = page < 1 ? 1 : page;
    int offset = (p - 1) * per;
    std::string body = "{\"id\":" + cid + ",\"offset\":" + std::to_string(offset) + ",\"limit\":" + std::to_string(per) + "}";
    Headers h = HtmlHeaders(src, "https://wall.izuiyou.com/", true);
    h.emplace_back("Content-Type", "application/json");
    h.emplace_back("Origin", "https://wall.izuiyou.com");
    HttpResult r = HttpRequest("POST", "https://api.izuiyou.com/misc/get_post_img_list_by_cid1", h, body, 20000);
    if (!r.ok || r.status != 200) {
        err = "最右壁纸接口请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    bool jok = false;
    Json j = Json::Parse(HtmlStripBom(r.body), &jok);
    if (!jok || !j.isObj() || (int)j.Num("ret", 0) != 1) {
        err = "最右壁纸接口返回异常（ret=" + Json::NumToStr(j.Num("ret", -1)) + "）";
        return false;
    }
    const Json* data = j.Get("data");
    if (!data || !data->isObj()) { err = "最右壁纸接口缺少 data"; return false; }
    total = (int)data->Num("total", 0);
    const Json* list = data->Get("list");
    if (!list || !list->isArr()) { err = "最右壁纸未解析到壁纸条目"; return false; }
    for (const auto& post : list->a) {
        if (!post.isObj()) continue;
        std::string pid = post.Str("pid", "");
        if (pid.empty()) pid = Json::NumToStr(post.Num("pid", 0));
        std::string title = HtmlOneLine(post.Str("content", ""));
        if (title.empty()) {
            if (const Json* mem = post.Get("member"); mem && mem->isObj()) title = HtmlOneLine(mem->Str("name", ""));
        }
        const Json* imgs = post.Get("imgs");
        if (!imgs || !imgs->isArr()) continue;
        for (const auto& im : imgs->a) {
            if (!im.isObj()) continue;
            std::string iid = im.Str("id", "");
            if (iid.empty()) iid = Json::NumToStr(im.Num("id", 0));
            std::string u = im.Str("url", "");
            if (u.empty()) continue;
            if (u.compare(0, 7, "http://") == 0) u = "https://" + u.substr(7);
            std::string thumb = u;
            std::string preview = u;
            size_t sp = preview.find("/sz/");
            if (sp != std::string::npos) preview = preview.substr(0, sp) + "/sz/1080";
            int rw = (int)im.Num("w", 0), rh = (int)im.Num("h", 0);
            std::vector<std::string> labels = {"最右壁纸", "分类 " + cid};
            outItems.Push(HtmlItem(sid, name, pid + "_" + iid, title, thumb, preview, "", false, rw, rh, "", labels));
        }
    }
    hasMore = total > 0 ? (p * per < total) : (list->a.size() >= (size_t)per);
    pages = total > 0 ? (total + per - 1) / per : (hasMore ? p + 1 : p);
    if (pages < p) pages = p;
    if (outItems.a.empty()) { err = "最右壁纸该分类暂无内容"; return false; }
    return true;
}

// ---------------- www.luvbree.com（恋风壁纸，POST JSON 接口） ----------------
inline bool FetchLuvbreePage(const Json& src, const std::string& sid, const std::string& name, int page,
                             const std::string& tq, const Json* catParams,
                             Json& outItems, int& pages, int& total, bool& hasMore, std::string& err) {
    if (!tq.empty()) { err = "恋风壁纸不支持关键词搜索（站点搜索需要登录）"; return false; }
    std::string cat = (catParams && catParams->isObj()) ? Trim(catParams->Str("cat", "")) : "";
    bool mobile = (cat == "mobile");
    const int per = mobile ? 32 : 30;
    int p = page < 1 ? 1 : page;
    Json b = Json::Obj();
    b.SetN("current", p);
    b.SetN("pageSize", per);
    b.SetN("auditStatus", 1);
    b.SetN("processingStatus", 2);
    b.SetS("orderField", "createdAt");
    b.SetS("orderType", "desc");
    b.SetB("isLandscape", !mobile);
    Headers h = HtmlHeaders(src, "https://www.luvbree.com/", true);
    h.emplace_back("Content-Type", "application/json");
    h.emplace_back("Origin", "https://www.luvbree.com");
    HttpResult r = HttpRequest("POST", "https://www.luvbree.com/api/image/open-search", h, b.Dump(), 20000);
    if (!r.ok || r.status != 200) {
        err = "恋风壁纸接口请求失败（HTTP " + std::to_string(r.status) + (r.err.empty() ? "" : "，" + r.err) + "）";
        return false;
    }
    bool jok = false;
    Json j = Json::Parse(HtmlStripBom(r.body), &jok);
    if (!jok || !j.isObj()) { err = "恋风壁纸接口返回不是有效 JSON"; return false; }
    if ((int)j.Num("code", 0) != 200) {
        err = "恋风壁纸接口返回异常（code=" + Json::NumToStr(j.Num("code", 0)) + "，" + j.Str("message", "") + "）";
        return false;
    }
    const Json* data = j.Get("data");
    if (!data || !data->isObj()) { err = "恋风壁纸接口缺少 data"; return false; }
    total = (int)data->Num("total", 0);
    int tp = (int)data->Num("pages", 0);
    const Json* recs = data->Get("records");
    if (!recs || !recs->isArr()) { err = "恋风壁纸未解析到壁纸条目"; return false; }
    for (const auto& rec : recs->a) {
        if (!rec.isObj()) continue;
        std::string wid = rec.Str("id", "");
        if (wid.empty()) wid = Json::NumToStr(rec.Num("id", 0));
        std::string thumb = rec.Str("url", "");
        std::string ck = rec.Str("compressedKey", "");
        std::string preview = ck.empty() ? thumb : ("https://s3.623123.xyz/image" + ck);
        if (preview.empty()) continue;
        std::string orig = HtmlOneLine(rec.Str("originalName", ""));
        std::string title, catName, tagName;
        std::vector<std::string> labels = {"恋风壁纸"};
        if (const Json* cs = rec.Get("categories"); cs && cs->isArr()) {
            for (const auto& c : cs->a) {
                if (!c.isObj()) continue;
                std::string n = HtmlOneLine(c.Str("name", ""));
                if (n.empty()) continue;
                if (catName.empty()) catName = n;
                if (labels.size() < 8) labels.push_back(n);
            }
        }
        if (const Json* ts = rec.Get("tags"); ts && ts->isArr()) {
            for (const auto& t : ts->a) {
                if (!t.isObj()) continue;
                std::string n = HtmlOneLine(t.Str("name", ""));
                if (n.empty()) continue;
                if (tagName.empty()) tagName = n;
                if (labels.size() < 8) labels.push_back(n);
            }
        }
        title = catName;
        if (!tagName.empty()) title = title.empty() ? tagName : (title + " \xC2\xB7 " + tagName);
        if (title.empty()) title = orig;
        int rw = (int)rec.Num("width", 0), rh = (int)rec.Num("height", 0);
        std::string fileMb;
        double fs = rec.Num("fileSize", 0);
        if (fs > 0) {
            char buf[32];
            snprintf(buf, sizeof(buf), "%.1f MB", fs / (1024.0 * 1024.0));
            fileMb = buf;
        }
        outItems.Push(HtmlItem(sid, name, wid, title, thumb, preview, "", false, rw, rh, fileMb, labels));
    }
    if (outItems.a.empty()) { err = "恋风壁纸未解析到壁纸条目"; return false; }
    pages = tp > 0 ? tp : (recs->a.size() >= (size_t)per ? p + 1 : p);
    if (pages < p) pages = p;
    hasMore = p < pages;
    return true;
}

inline bool FetchHtmlSitePage(const Json& src, const std::string& sid, const std::string& name,
                              int page, const std::string& tq,
                              const Json* catParams, const Json* filterVals,
                              Json& outItems, int& pages, int& total, bool& hasMore, std::string& err) {
    const std::string site = Lower(Trim(src.Str("site", "")));
    if (site == "motionbgs") {
        return FetchMotionBgsPage(src, sid, name, page, tq, catParams, outItems, pages, hasMore, err);
    }
    if (site == "wallpaperscraft") {
        return FetchWallpapersCraftPage(src, sid, name, page, tq, catParams, outItems, pages, hasMore, err);
    }
    if (site == "netbian") {
        return FetchNetbianPage(src, sid, name, page, tq, catParams, outItems, pages, hasMore, err);
    }
    if (site == "zzzmh") {
        return FetchZzzmhPage(src, sid, name, page, tq, catParams, filterVals, outItems, pages, total, hasMore, err);
    }
    if (site == "wallspic") {
        return FetchWallspicPage(src, sid, name, page, tq, catParams, outItems, pages, hasMore, err);
    }
    if (site == "cosine") {
        return FetchCosinePage(src, sid, name, page, tq, outItems, pages, total, hasMore, err);
    }
    if (site == "peoo") {
        return FetchPeooPage(src, sid, name, page, tq, catParams, outItems, pages, total, hasMore, err);
    }
    if (site == "shanhutech") {
        return FetchShanhutechPage(src, sid, name, page, tq, catParams, outItems, pages, total, hasMore, err);
    }
    if (site == "izuiyou") {
        return FetchIzuiyouPage(src, sid, name, page, tq, catParams, outItems, pages, total, hasMore, err);
    }
    if (site == "luvbree") {
        return FetchLuvbreePage(src, sid, name, page, tq, catParams, outItems, pages, total, hasMore, err);
    }
    err = "未知的 html_site 站点类型：" + site + "（支持 motionbgs / wallpaperscraft / netbian / zzzmh / wallspic / cosine / peoo / shanhutech / izuiyou / luvbree）";
    return false;
}

} // namespace cc
