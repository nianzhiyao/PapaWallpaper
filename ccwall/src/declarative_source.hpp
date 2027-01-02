#pragma once
// 爬爬壁纸 · 声明式通用壁纸源引擎（零任意 JS、高容错、可扩展）
// 支持：type="html" | "json_api" | "json_feed" | "feed" (RSS/Atom)
// 支持：GET/POST + bodyTemplate、4 种分页（page/offset/cursor/nextLink）、三组请求头、
//       中文编码自动转码（GB18030/GBK/Big5/Shift_JIS -> UTF-8）、轻量 CSS 选择器 DOM、
//       内嵌 JSON 提取、详情二跳并发 LRU 缓存、声明式 pipe（含 CNG MD5/SHA1/SHA256/AES-CBC）。

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <regex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "crypto.hpp"
#include "json.hpp"
#include "net.hpp"
#include "util.hpp"

namespace cc {

// ------------------------------------------------------------------ Charset Transcoding (Win32 NLS)

inline UINT ResolveCodePage(const std::string& rawName) {
    std::string c = Lower(Trim(rawName));
    if (c.empty() || c == "auto" || c == "utf-8" || c == "utf8") return CP_UTF8;
    if (c == "gb18030") return 54936;
    if (c == "gbk" || c == "gb2312" || c == "gb_2312" || c == "cp936" || c == "x-gbk") return 936;
    if (c == "big5" || c == "cp950") return 950;
    if (c == "shift_jis" || c == "shift-jis" || c == "sjis" || c == "cp932" || c == "windows-31j") return 932;
    if (c == "euc-kr" || c == "ks_c_5601" || c == "cp949") return 949;
    if (c == "iso-8859-1" || c == "latin1" || c == "windows-1252" || c == "cp1252") return 1252;
    return CP_UTF8;
}

inline std::string ExtractCharsetFromHeader(const std::string& ct) {
    std::string low = Lower(ct);
    size_t p = low.find("charset=");
    if (p == std::string::npos) return "";
    p += 8;
    while (p < low.size() && (low[p] == ' ' || low[p] == '"' || low[p] == '\'')) ++p;
    size_t e = p;
    while (e < low.size() && low[e] != ';' && low[e] != '"' && low[e] != '\'' && !isspace((unsigned char)low[e])) ++e;
    return low.substr(p, e - p);
}

inline std::string ExtractCharsetFromHtml(const std::string& raw) {
    size_t scanLen = std::min<size_t>(raw.size(), 4096);
    std::string head = Lower(raw.substr(0, scanLen));
    size_t p = head.find("charset=");
    if (p != std::string::npos) {
        p += 8;
        while (p < head.size() && (head[p] == ' ' || head[p] == '"' || head[p] == '\'')) ++p;
        size_t e = p;
        while (e < head.size() && head[e] != '"' && head[e] != '\'' && head[e] != ';' &&
               head[e] != '>' && head[e] != '/' && !isspace((unsigned char)head[e])) ++e;
        return head.substr(p, e - p);
    }
    return "";
}

inline bool IsValidUtf8(const std::string& s) {
    const unsigned char* p = (const unsigned char*)s.data();
    size_t n = s.size(), i = 0;
    while (i < n) {
        unsigned char c = p[i];
        if (c < 0x80) { ++i; continue; }
        size_t need = 0;
        if ((c & 0xE0) == 0xC0 && c >= 0xC2) need = 1;
        else if ((c & 0xF0) == 0xE0) need = 2;
        else if ((c & 0xF8) == 0xF0 && c <= 0xF4) need = 3;
        else return false;
        if (i + need >= n) return false;
        for (size_t k = 1; k <= need; ++k) if ((p[i + k] & 0xC0) != 0x80) return false;
        i += need + 1;
    }
    return true;
}

inline std::string TranscodeToUtf8(const std::string& raw, const std::string& declaredCharset,
                                   const std::string& contentTypeHeader) {
    if (raw.empty()) return raw;
    std::string cs = Trim(declaredCharset);
    if (cs.empty() || Lower(cs) == "auto") cs = ExtractCharsetFromHeader(contentTypeHeader);
    if (cs.empty()) cs = ExtractCharsetFromHtml(raw);
    UINT cp = ResolveCodePage(cs);
    if (cp == CP_UTF8) {
        // 如果声明为空且字节流不是合法 UTF-8，回退按 GB18030 解码防止中文站乱码
        if (cs.empty() && !IsValidUtf8(raw)) cp = 54936;
        else return raw;
    }
    int wlen = MultiByteToWideChar(cp, 0, raw.data(), (int)raw.size(), nullptr, 0);
    if (wlen <= 0) return raw;
    std::wstring wbuf((size_t)wlen, 0);
    MultiByteToWideChar(cp, 0, raw.data(), (int)raw.size(), &wbuf[0], wlen);
    int ulen = WideCharToMultiByte(CP_UTF8, 0, wbuf.data(), wlen, nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) return raw;
    std::string ubuf((size_t)ulen, 0);
    WideCharToMultiByte(CP_UTF8, 0, wbuf.data(), wlen, &ubuf[0], ulen, nullptr, nullptr);
    return ubuf;
}

// ------------------------------------------------------------------ URL & Rate-Limit Utilities

inline std::string StripUrlQueryFrag(const std::string& u) {
    size_t p = u.find_first_of("?#");
    return p == std::string::npos ? u : u.substr(0, p);
}

inline bool UrlLooksLikeVideo(const std::string& u) {
    std::string clean = Lower(StripUrlQueryFrag(Trim(u)));
    return EndsWith(clean, ".mp4") || EndsWith(clean, ".webm") || EndsWith(clean, ".m3u8") ||
           EndsWith(clean, ".mov") || EndsWith(clean, ".mkv") || EndsWith(clean, ".m4v");
}

// Lume's legacy rows still advertise HTTP. Upgrade only this exact media host,
// before user field expressions (including HTTPS-only video filters) run.
inline std::string LumeMediaUrl(const std::string& url) {
    return StartsWith(url,"http://static.lumedesktop.com/") ? "https:" + url.substr(5) : url;
}
inline void UpgradeLumeItem(Json& item) {
    for (auto& [key,field] : item.o) {
        if (field.isStr() && (key=="thumb" || key=="video" || key=="preview" || key=="videoPreview"))
            field.s = LumeMediaUrl(field.s);
    }
    const auto clip = item.Str("preview");
    if (item.Bool("isVideo") && StartsWith(clip,"https://static.lumedesktop.com/") && UrlLooksLikeVideo(clip)) {
        if (item.Str("videoPreview").empty()) item.SetS("videoPreview",clip);
        item.SetS("preview",item.Str("thumb"));
    }
}

inline std::string JoinRelativeUrl(const std::string& baseUrl, const std::string& relIn) {
    std::string rel = Trim(relIn);
    if (rel.empty()) return "";
    if (StartsWith(Lower(rel), "https://") || StartsWith(Lower(rel), "http://") || StartsWith(Lower(rel), "data:")) {
        return rel;
    }
    size_t schemePos = baseUrl.find("://");
    std::string scheme = (schemePos != std::string::npos) ? baseUrl.substr(0, schemePos) : "https";
    if (StartsWith(rel, "//")) return scheme + ":" + rel;
    std::string origin = baseUrl;
    if (schemePos != std::string::npos) {
        size_t pathPos = baseUrl.find('/', schemePos + 3);
        origin = (pathPos == std::string::npos) ? baseUrl : baseUrl.substr(0, pathPos);
    }
    if (!rel.empty() && rel[0] == '/') return origin + rel;
    std::string baseClean = StripUrlQueryFrag(baseUrl);
    size_t lastSlash = baseClean.find_last_of('/');
    if (lastSlash != std::string::npos && (schemePos == std::string::npos || lastSlash > schemePos + 2)) {
        return baseClean.substr(0, lastSlash + 1) + rel;
    }
    return origin + "/" + rel;
}

inline void SourceRateLimitWait(const std::string& sourceId, double rateLimit) {
    if (rateLimit <= 0.0 || sourceId.empty()) return;
    double clamped = std::clamp(rateLimit, 0.2, 60.0);
    ULONGLONG minIntervalMs = (ULONGLONG)std::llround(1000.0 / clamped);
    static std::mutex mu;
    static std::map<std::string, ULONGLONG> lastReq;
    ULONGLONG waitMs = 0;
    {
        std::lock_guard<std::mutex> lk(mu);
        ULONGLONG now = GetTickCount64();
        auto it = lastReq.find(sourceId);
        if (it != lastReq.end() && now < it->second + minIntervalMs) {
            waitMs = (it->second + minIntervalMs) - now;
            it->second = it->second + minIntervalMs;
        } else {
            lastReq[sourceId] = now;
        }
    }
    if (waitMs > 0 && waitMs <= 10000) Sleep((DWORD)waitMs);
}

inline HttpResult SourceHttpRequestWithRetry(const Json& src, const std::string& method, const std::string& url,
                                             const Headers& hdrs, const std::string& body,
                                             size_t maxBytes = 16ULL * 1024ULL * 1024ULL) {
    const std::string sid = src.Str("id", "custom");
    int timeoutMs = (int)src.Num("timeoutMs", 15000);
    timeoutMs = std::clamp(timeoutMs, 2000, 60000);
    int retry = std::clamp((int)src.Num("retry", 0), 0, 3);
    double rateLimit = src.Num("rateLimit", 0.0);

    HttpResult r;
    for (int attempt = 0; attempt <= retry; ++attempt) {
        SourceRateLimitWait(sid, rateLimit);
        r = HttpRequest(method, url, hdrs, body, timeoutMs, "", maxBytes);
        if (r.ok && r.status > 0 && r.status < 500 && r.status != 429) return r;
        if (attempt < retry) {
            Sleep((DWORD)(300 * (1 << attempt)));
        }
    }
    return r;
}

// ------------------------------------------------------------------ Placeholder Expansion & Header Groups

inline std::string ExpandTemplateVars(const std::string& tpl, const std::map<std::string, std::string>& vars,
                                      bool urlEncodeVals, bool stripUnknown) {
    std::string out;
    out.reserve(tpl.size() + 32);
    for (size_t i = 0; i < tpl.size(); ) {
        if (tpl[i] == '{') {
            size_t close = tpl.find('}', i + 1);
            if (close != std::string::npos && close > i + 1 && close - i <= 48) {
                std::string key = tpl.substr(i + 1, close - i - 1);
                bool validIdent = true;
                for (unsigned char ch : key) {
                    if (!(isalnum(ch) || ch == '_' || ch == '-' || ch == '.')) { validIdent = false; break; }
                }
                if (validIdent) {
                    auto it = vars.find(key);
                    if (it != vars.end()) {
                        out += urlEncodeVals ? UrlEncode(it->second) : it->second;
                        i = close + 1;
                        continue;
                    }
                    if (stripUnknown) {
                        i = close + 1;
                        continue;
                    }
                }
            }
        }
        out.push_back(tpl[i++]);
    }
    return out;
}

inline void MergeHeadersObj(const Json* hobj, const std::map<std::string, std::string>& vars,
                            Headers& hdrs, std::string& cookieAccum) {
    if (!hobj || !hobj->isObj()) return;
    for (const auto& kv : hobj->o) {
        if (IsForbiddenHeaderName(kv.first)) continue;
        std::string val = ExpandTemplateVars(kv.second.AsStr(), vars, false, false);
        std::string lk = Lower(kv.first);
        if (lk == "cookie") {
            if (!cookieAccum.empty()) cookieAccum += "; ";
            cookieAccum += val;
            continue;
        }
        bool replaced = false;
        for (auto& existing : hdrs) {
            if (Lower(existing.first) == lk) {
                existing.second = val;
                replaced = true;
                break;
            }
        }
        if (!replaced) hdrs.emplace_back(kv.first, val);
    }
}

// ------------------------------------------------------------------ Lightweight HTML DOM + CSS Selector Engine

struct HtmlNode {
    int id = 0;
    int parent = -1;
    int nthOfParent = 1; // 1-based element index among element siblings
    std::string tag;     // lowercase
    std::map<std::string, std::string> attrs; // lowercase key -> decoded value
    std::vector<int> children;
    size_t innerStart = 0;
    size_t innerEnd = 0;
    size_t outerStart = 0;
    size_t outerEnd = 0;
};

struct HtmlDom {
    std::string src;
    std::vector<HtmlNode> nodes;

    static bool IsVoidTag(const std::string& t) {
        return t == "img" || t == "br" || t == "hr" || t == "meta" || t == "link" || t == "input" ||
               t == "source" || t == "area" || t == "base" || t == "col" || t == "embed" ||
               t == "param" || t == "track" || t == "wbr";
    }

    static HtmlDom Parse(const std::string& html) {
        HtmlDom dom;
        dom.src = html;
        HtmlNode root;
        root.id = 0;
        root.parent = -1;
        root.tag = "#document";
        root.innerStart = 0;
        root.innerEnd = html.size();
        root.outerStart = 0;
        root.outerEnd = html.size();
        dom.nodes.push_back(std::move(root));

        std::vector<int> stack = {0};
        const size_t n = html.size();
        size_t i = 0;

        while (i < n && dom.nodes.size() < 40000) {
            size_t lt = html.find('<', i);
            if (lt == std::string::npos) break;
            i = lt;
            if (i + 3 < n && html.compare(i, 4, "<!--") == 0) {
                size_t ce = html.find("-->", i + 4);
                i = (ce == std::string::npos) ? n : ce + 3;
                continue;
            }
            if (i + 1 < n && (html[i + 1] == '!' || html[i + 1] == '?')) {
                size_t gt = html.find('>', i + 2);
                i = (gt == std::string::npos) ? n : gt + 1;
                continue;
            }
            if (i + 1 < n && html[i + 1] == '/') {
                size_t p = i + 2;
                while (p < n && isspace((unsigned char)html[p])) ++p;
                size_t ts = p;
                while (p < n && !isspace((unsigned char)html[p]) && html[p] != '>') ++p;
                std::string closeTag = Lower(html.substr(ts, p - ts));
                size_t gt = html.find('>', p);
                size_t after = (gt == std::string::npos) ? n : gt + 1;
                // Find nearest matching open tag on stack
                for (int sIdx = (int)stack.size() - 1; sIdx >= 1; --sIdx) {
                    if (dom.nodes[stack[sIdx]].tag == closeTag) {
                        for (int k = (int)stack.size() - 1; k >= sIdx; --k) {
                            int nid = stack[k];
                            dom.nodes[nid].innerEnd = i;
                            dom.nodes[nid].outerEnd = (k == sIdx) ? after : i;
                        }
                        stack.resize((size_t)sIdx);
                        break;
                    }
                }
                i = after;
                continue;
            }

            // Opening tag
            size_t p = i + 1;
            if (p >= n || !(isalpha((unsigned char)html[p]))) { ++i; continue; }
            size_t ts = p;
            while (p < n && (isalnum((unsigned char)html[p]) || html[p] == '-' || html[p] == ':' || html[p] == '_')) ++p;
            std::string tag = Lower(html.substr(ts, p - ts));

            HtmlNode node;
            node.id = (int)dom.nodes.size();
            node.parent = stack.back();
            node.nthOfParent = (int)dom.nodes[node.parent].children.size() + 1;
            node.tag = tag;
            node.outerStart = i;

            bool selfClose = false;
            while (p < n) {
                while (p < n && isspace((unsigned char)html[p])) ++p;
                if (p >= n) break;
                if (html[p] == '>') { ++p; break; }
                if (html[p] == '/' && p + 1 < n && html[p + 1] == '>') { selfClose = true; p += 2; break; }
                if (html[p] == '/') { ++p; continue; }
                size_t as = p;
                while (p < n && !isspace((unsigned char)html[p]) && html[p] != '=' && html[p] != '>' && html[p] != '/') ++p;
                std::string aname = Lower(html.substr(as, p - as));
                while (p < n && isspace((unsigned char)html[p])) ++p;
                std::string aval;
                if (p < n && html[p] == '=') {
                    ++p;
                    while (p < n && isspace((unsigned char)html[p])) ++p;
                    if (p < n && (html[p] == '"' || html[p] == '\'')) {
                        char q = html[p++];
                        size_t vs = p;
                        while (p < n && html[p] != q) ++p;
                        aval = HtmlDecode(html.substr(vs, p - vs));
                        if (p < n && html[p] == q) ++p;
                    } else {
                        size_t vs = p;
                        while (p < n && !isspace((unsigned char)html[p]) && html[p] != '>') ++p;
                        aval = HtmlDecode(html.substr(vs, p - vs));
                    }
                }
                if (!aname.empty()) node.attrs[aname] = std::move(aval);
            }

            node.innerStart = p;
            node.innerEnd = p;
            node.outerEnd = p;

            // Raw text elements: <script> / <style>
            if (!selfClose && (tag == "script" || tag == "style")) {
                std::string closeNeedle = "</" + tag;
                size_t search = p;
                size_t found = std::string::npos;
                while (search < n) {
                    size_t cand = html.find('<', search);
                    if (cand == std::string::npos) break;
                    if (cand + closeNeedle.size() <= n &&
                        _strnicmp(html.c_str() + cand, closeNeedle.c_str(), closeNeedle.size()) == 0) {
                        found = cand;
                        break;
                    }
                    search = cand + 1;
                }
                if (found != std::string::npos) {
                    node.innerEnd = found;
                    size_t gt = html.find('>', found + closeNeedle.size());
                    p = (gt == std::string::npos) ? n : gt + 1;
                    node.outerEnd = p;
                } else {
                    node.innerEnd = n;
                    node.outerEnd = n;
                    p = n;
                }
                int nid = node.id;
                dom.nodes[node.parent].children.push_back(nid);
                dom.nodes.push_back(std::move(node));
                i = p;
                continue;
            }

            int nid = node.id;
            dom.nodes[node.parent].children.push_back(nid);
            dom.nodes.push_back(std::move(node));
            if (!selfClose && !IsVoidTag(tag)) {
                stack.push_back(nid);
            }
            i = p;
        }
        for (size_t k = 1; k < stack.size(); ++k) {
            dom.nodes[stack[k]].innerEnd = n;
            dom.nodes[stack[k]].outerEnd = n;
        }
        return dom;
    }

    std::string InnerHtml(int nid) const {
        if (nid < 0 || nid >= (int)nodes.size()) return "";
        const auto& nd = nodes[nid];
        if (nd.innerEnd <= nd.innerStart || nd.innerEnd > src.size()) return "";
        return src.substr(nd.innerStart, nd.innerEnd - nd.innerStart);
    }

    std::string TextContent(int nid) const {
        return Trim(HtmlStripTags(InnerHtml(nid)));
    }

    std::string Attr(int nid, const std::string& name) const {
        if (nid < 0 || nid >= (int)nodes.size()) return "";
        auto it = nodes[nid].attrs.find(Lower(name));
        return it == nodes[nid].attrs.end() ? "" : it->second;
    }

    struct AttrCond {
        std::string name;
        std::string op; // "", "=", "*=", "^=", "$="
        std::string val;
    };
    struct SimpleSel {
        std::string tag;
        std::string id;
        std::vector<std::string> classes;
        std::vector<AttrCond> attrs;
        int nthChild = 0; // 0 = any
    };
    struct SelectorStep {
        SimpleSel sel;
        bool directChild = false; // '>' from previous step
    };

    static SimpleSel ParseSimpleSelector(const std::string& raw) {
        SimpleSel s;
        size_t i = 0, n = raw.size();
        while (i < n) {
            char c = raw[i];
            if (c == '.') {
                ++i; size_t st = i;
                while (i < n && raw[i] != '.' && raw[i] != '#' && raw[i] != '[' && raw[i] != ':') ++i;
                if (i > st) s.classes.push_back(Lower(raw.substr(st, i - st)));
            } else if (c == '#') {
                ++i; size_t st = i;
                while (i < n && raw[i] != '.' && raw[i] != '#' && raw[i] != '[' && raw[i] != ':') ++i;
                if (i > st) s.id = raw.substr(st, i - st);
            } else if (c == '[') {
                ++i;
                size_t close = raw.find(']', i);
                std::string body = (close == std::string::npos) ? raw.substr(i) : raw.substr(i, close - i);
                i = (close == std::string::npos) ? n : close + 1;
                AttrCond ac;
                size_t eq = body.find('=');
                if (eq == std::string::npos) {
                    ac.name = Lower(Trim(body));
                } else {
                    std::string lhs = body.substr(0, eq);
                    std::string rhs = Trim(body.substr(eq + 1));
                    if (!lhs.empty() && (lhs.back() == '*' || lhs.back() == '^' || lhs.back() == '$')) {
                        ac.op = std::string(1, lhs.back()) + "=";
                        lhs.pop_back();
                    } else {
                        ac.op = "=";
                    }
                    ac.name = Lower(Trim(lhs));
                    if (rhs.size() >= 2 && ((rhs.front() == '"' && rhs.back() == '"') || (rhs.front() == '\'' && rhs.back() == '\''))) {
                        rhs = rhs.substr(1, rhs.size() - 2);
                    }
                    ac.val = rhs;
                }
                if (!ac.name.empty()) s.attrs.push_back(std::move(ac));
            } else if (c == ':') {
                ++i; size_t st = i;
                while (i < n && raw[i] != '.' && raw[i] != '#' && raw[i] != '[' && raw[i] != ':') {
                    if (raw[i] == '(') {
                        size_t rp = raw.find(')', i + 1);
                        i = (rp == std::string::npos) ? n : rp + 1;
                    } else ++i;
                }
                std::string pseudo = Lower(raw.substr(st, i - st));
                if (StartsWith(pseudo, "nth-child(") && pseudo.back() == ')') {
                    s.nthChild = atoi(pseudo.substr(10, pseudo.size() - 11).c_str());
                } else if (pseudo == "first-child") {
                    s.nthChild = 1;
                }
            } else {
                size_t st = i;
                while (i < n && raw[i] != '.' && raw[i] != '#' && raw[i] != '[' && raw[i] != ':') ++i;
                std::string t = Lower(raw.substr(st, i - st));
                if (!t.empty() && t != "*") s.tag = t;
            }
        }
        return s;
    }

    static std::vector<std::vector<SelectorStep>> ParseSelectorList(const std::string& raw) {
        std::vector<std::vector<SelectorStep>> groups;
        // Split by top-level comma (respecting [...] quotes)
        std::vector<std::string> parts;
        int bracket = 0; char inQ = 0; size_t start = 0;
        for (size_t i = 0; i < raw.size(); ++i) {
            char c = raw[i];
            if (inQ) { if (c == inQ) inQ = 0; continue; }
            if (c == '"' || c == '\'') inQ = c;
            else if (c == '[') bracket++;
            else if (c == ']' && bracket > 0) bracket--;
            else if (c == ',' && bracket == 0) {
                parts.push_back(Trim(raw.substr(start, i - start)));
                start = i + 1;
            }
        }
        parts.push_back(Trim(raw.substr(start)));

        for (const auto& part : parts) {
            if (part.empty()) continue;
            std::vector<SelectorStep> chain;
            bool nextDirect = false;
            size_t i = 0, n = part.size();
            while (i < n) {
                while (i < n && isspace((unsigned char)part[i])) ++i;
                if (i >= n) break;
                if (part[i] == '>') { nextDirect = true; ++i; continue; }
                size_t st = i;
                int br = 0; char q = 0;
                while (i < n) {
                    char c = part[i];
                    if (q) { if (c == q) q = 0; ++i; continue; }
                    if (c == '"' || c == '\'') { q = c; ++i; continue; }
                    if (c == '[') { br++; ++i; continue; }
                    if (c == ']' && br > 0) { br--; ++i; continue; }
                    if (br == 0 && (isspace((unsigned char)c) || c == '>')) break;
                    ++i;
                }
                if (i > st) {
                    SelectorStep step;
                    step.sel = ParseSimpleSelector(part.substr(st, i - st));
                    step.directChild = nextDirect;
                    nextDirect = false;
                    chain.push_back(std::move(step));
                }
            }
            if (!chain.empty()) groups.push_back(std::move(chain));
        }
        return groups;
    }

    bool MatchesSimple(int nid, const SimpleSel& s) const {
        if (nid <= 0 || nid >= (int)nodes.size()) return false;
        const auto& nd = nodes[nid];
        if (!s.tag.empty() && nd.tag != s.tag) return false;
        if (!s.id.empty()) {
            auto it = nd.attrs.find("id");
            if (it == nd.attrs.end() || it->second != s.id) return false;
        }
        if (s.nthChild > 0 && nd.nthOfParent != s.nthChild) return false;
        if (!s.classes.empty()) {
            auto it = nd.attrs.find("class");
            if (it == nd.attrs.end()) return false;
            std::string cls = " " + Lower(it->second) + " ";
            for (const auto& c : s.classes) {
                bool found = false;
                size_t pos = 0;
                while ((pos = cls.find(c, pos)) != std::string::npos) {
                    char prev = cls[pos - 1];
                    char next = (pos + c.size() < cls.size()) ? cls[pos + c.size()] : ' ';
                    if (isspace((unsigned char)prev) && isspace((unsigned char)next)) { found = true; break; }
                    pos += c.size();
                }
                if (!found) return false;
            }
        }
        for (const auto& ac : s.attrs) {
            auto it = nd.attrs.find(ac.name);
            if (it == nd.attrs.end()) return false;
            if (ac.op.empty()) continue;
            const std::string& v = it->second;
            if (ac.op == "=" && v != ac.val) return false;
            if (ac.op == "*=" && v.find(ac.val) == std::string::npos) return false;
            if (ac.op == "^=" && !StartsWith(v, ac.val)) return false;
            if (ac.op == "$=" && !EndsWith(v, ac.val)) return false;
        }
        return true;
    }

    bool MatchesChain(int nid, const std::vector<SelectorStep>& chain, int rootScope) const {
        if (chain.empty()) return false;
        int stepIdx = (int)chain.size() - 1;
        if (!MatchesSimple(nid, chain[stepIdx].sel)) return false;
        int cur = nid;
        while (stepIdx > 0) {
            bool direct = chain[stepIdx].directChild;
            --stepIdx;
            if (direct) {
                int p = nodes[cur].parent;
                if (p < rootScope || !MatchesSimple(p, chain[stepIdx].sel)) return false;
                cur = p;
            } else {
                int p = nodes[cur].parent;
                bool ok = false;
                while (p > 0 && p >= rootScope) {
                    if (MatchesSimple(p, chain[stepIdx].sel)) { cur = p; ok = true; break; }
                    if (p == rootScope) break;
                    p = nodes[p].parent;
                }
                if (!ok) return false;
            }
        }
        return true;
    }

    void CollectSubtree(int nid, std::vector<int>& out) const {
        for (int ch : nodes[nid].children) {
            out.push_back(ch);
            CollectSubtree(ch, out);
        }
    }

    std::vector<int> QueryAll(const std::string& selector, int scopeNode = 0) const {
        std::vector<int> res;
        auto groups = ParseSelectorList(selector);
        if (groups.empty() || scopeNode < 0 || scopeNode >= (int)nodes.size()) return res;
        std::vector<int> cand;
        if (scopeNode > 0) cand.push_back(scopeNode);
        CollectSubtree(scopeNode, cand);
        for (int nid : cand) {
            for (const auto& chain : groups) {
                if (MatchesChain(nid, chain, scopeNode)) {
                    res.push_back(nid);
                    break;
                }
            }
        }
        return res;
    }

    int QueryOne(const std::string& selector, int scopeNode = 0) const {
        auto all = QueryAll(selector, scopeNode);
        return all.empty() ? -1 : all.front();
    }
};

// 解析 srcset 并挑出最高分辨率 / 最高像素密度的 URL
inline std::string PickBestSrcset(const std::string& srcset) {
    std::string bestUrl;
    double bestScore = -1.0;
    for (const auto& entryRaw : Split(srcset, ',')) {
        std::string entry = Trim(entryRaw);
        if (entry.empty()) continue;
        size_t sp = 0;
        while (sp < entry.size() && !isspace((unsigned char)entry[sp])) ++sp;
        std::string url = entry.substr(0, sp);
        std::string desc = Trim(sp < entry.size() ? entry.substr(sp) : "");
        double score = 1.0;
        if (!desc.empty()) {
            double v = strtod(desc.c_str(), nullptr);
            if (desc.back() == 'w' || desc.back() == 'W') score = v;
            else if (desc.back() == 'x' || desc.back() == 'X') score = v * 1000.0;
            else if (v > 0) score = v;
        }
        if (score > bestScore && !url.empty()) {
            bestScore = score;
            bestUrl = url;
        }
    }
    return bestUrl;
}

inline std::string ExtractDomValue(const HtmlDom& dom, int scopeNode, const std::string& selector,
                                   const std::vector<std::string>& attrs, const std::string& baseUrl) {
    int target = scopeNode;
    if (!selector.empty() && selector != "." && selector != ":scope") {
        target = dom.QueryOne(selector, scopeNode);
    }
    if (target < 0) return "";
    if (attrs.empty()) return dom.TextContent(target);
    for (const auto& aRaw : attrs) {
        std::string a = Trim(aRaw);
        std::string la = Lower(a);
        std::string v;
        if (la == "text") v = dom.TextContent(target);
        else if (la == "html") v = dom.InnerHtml(target);
        else {
            std::string attrName = StartsWith(la, "attr:") ? a.substr(5) : a;
            v = dom.Attr(target, attrName);
            if (Lower(attrName) == "srcset" && !v.empty()) v = PickBestSrcset(v);
        }
        v = Trim(v);
        if (!v.empty()) {
            std::string la2 = Lower(StartsWith(la, "attr:") ? a.substr(5) : a);
            if ((la2 == "src" || la2 == "href" || la2 == "data-src" || la2 == "data-original" ||
                 la2 == "data-lazy-src" || la2 == "srcset" || la2 == "poster") && !baseUrl.empty()) {
                return JoinRelativeUrl(baseUrl, v);
            }
            return v;
        }
    }
    return "";
}

// ------------------------------------------------------------------ Declarative Pure-Function Pipe Engine

inline std::string ParseNumberFromText(const std::string& s) {
    std::string out;
    bool seenDot = false;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c >= '0' && c <= '9') out.push_back(c);
        else if (c == '.' && !seenDot && !out.empty()) { out.push_back(c); seenDot = true; }
        else if (!out.empty()) break;
    }
    return out;
}

inline std::string NormalizeFileSizeText(const std::string& s) {
    std::string t = Trim(s);
    if (t.empty()) return "";
    std::string low = Lower(t);
    double v = strtod(ParseNumberFromText(t).c_str(), nullptr);
    if (v <= 0) return t;
    char buf[64];
    if (low.find("gb") != std::string::npos) { snprintf(buf, sizeof buf, "%.2f GB", v); return buf; }
    if (low.find("mb") != std::string::npos) { snprintf(buf, sizeof buf, v >= 10 ? "%.1f MB" : "%.2f MB", v); return buf; }
    if (low.find("kb") != std::string::npos) {
        if (v >= 1024.0) snprintf(buf, sizeof buf, "%.2f MB", v / 1024.0);
        else snprintf(buf, sizeof buf, "%.0f KB", v);
        return buf;
    }
    // 纯数字按字节格式化
    if (v >= 1073741824.0) snprintf(buf, sizeof buf, "%.2f GB", v / 1073741824.0);
    else if (v >= 1048576.0) snprintf(buf, sizeof buf, "%.1f MB", v / 1048576.0);
    else if (v >= 1024.0) snprintf(buf, sizeof buf, "%.0f KB", v / 1024.0);
    else snprintf(buf, sizeof buf, "%.0f B", v);
    return buf;
}

inline std::string PipeSlice(const std::string& s, int start, bool hasEnd, int endIdx) {
    int len = (int)s.size();
    if (start < 0) start = std::max(0, len + start);
    if (start > len) return "";
    int e = hasEnd ? endIdx : len;
    if (e < 0) e = std::max(0, len + e);
    e = std::clamp(e, start, len);
    return s.substr((size_t)start, (size_t)(e - start));
}

inline std::string PipeRepeatToLen(const std::string& s, int count) {
    if (s.empty() || count <= 0) return "";
    count = std::min(count, 256);
    std::string out;
    out.reserve(std::min<size_t>(4096, s.size() * (size_t)count));
    for (int i = 0; i < count && out.size() + s.size() <= 4096; ++i) out += s;
    return out;
}

inline std::vector<std::string> SplitFuncArgs(const std::string& argStr) {
    std::vector<std::string> args;
    int depth = 0; char q = 0; size_t st = 0;
    for (size_t i = 0; i < argStr.size(); ++i) {
        char c = argStr[i];
        if (q) { if (c == q) q = 0; continue; }
        if (c == '"' || c == '\'') q = c;
        else if (c == '(') depth++;
        else if (c == ')' && depth > 0) depth--;
        else if (c == ',' && depth == 0) {
            args.push_back(Trim(argStr.substr(st, i - st)));
            st = i + 1;
        }
    }
    std::string tail = Trim(argStr.substr(st));
    if (!tail.empty() || !args.empty()) args.push_back(tail);
    for (auto& a : args) {
        if (a.size() >= 2 && ((a.front() == '"' && a.back() == '"') || (a.front() == '\'' && a.back() == '\''))) {
            a = a.substr(1, a.size() - 2);
        }
    }
    return args;
}

inline std::string EvalMiniExpr(const std::string& expr, const std::string& curVal,
                                const std::map<std::string, std::string>& rowVars);

inline std::string RunSinglePipeOp(const std::string& opRaw, const std::string& val,
                                   const std::map<std::string, std::string>& rowVars,
                                   const std::string& baseUrl, int* pendingGroup = nullptr) {
    std::string op = Trim(opRaw);
    if (op.empty()) return val;
    std::string lop = Lower(op);

    if (lop == "trim") return Trim(val);
    if (lop == "striphtml") return Trim(HtmlStripTags(val));
    if (lop == "htmldecode") return HtmlDecode(val);
    if (lop == "num" || lop == "numberfromtext") return ParseNumberFromText(val);
    if (lop == "filesize") return NormalizeFileSizeText(val);
    if (lop == "md5") return Md5Hex(val);
    if (lop == "sha1") return Sha1Hex(val);
    if (lop == "sha256") return Sha256Hex(val);
    if (lop == "base64encode") return Base64(val);
    if (lop == "base64decode") return Base64Decode(val);
    if (lop == "bytes2hex") return BytesToHex(val);
    if (lop == "hex2bytes") { std::string b; return HexToBytes(val, b) ? b : val; }
    if (lop == "urljoin") return JoinRelativeUrl(baseUrl, val);

    // Colon syntax: prefix:..., suffix:..., default:..., urlJoin:..., split:sep:idx, replace:a:b, regex:pat, group:n
    if (StartsWith(lop, "prefix:")) return ExpandTemplateVars(op.substr(7), rowVars, false, false) + val;
    if (StartsWith(lop, "suffix:")) return val + ExpandTemplateVars(op.substr(7), rowVars, false, false);
    if (StartsWith(lop, "default:")) return val.empty() ? ExpandTemplateVars(op.substr(8), rowVars, false, false) : val;
    if (StartsWith(lop, "urljoin:")) return JoinRelativeUrl(op.substr(8), val);
    if (StartsWith(lop, "split:")) {
        std::string rest = op.substr(6);
        size_t colon = rest.rfind(':');
        if (colon != std::string::npos) {
            std::string sep = rest.substr(0, colon);
            int idx = atoi(rest.substr(colon + 1).c_str());
            if (!sep.empty()) {
                auto parts = Split(val, sep[0]);
                if (idx < 0) idx = (int)parts.size() + idx;
                if (idx >= 0 && idx < (int)parts.size()) return parts[(size_t)idx];
                return "";
            }
        }
        return val;
    }
    if (StartsWith(lop, "replace:")) {
        std::string rest = op.substr(8);
        size_t colon = rest.find(':');
        if (colon != std::string::npos) {
            return ReplaceAll(val, rest.substr(0, colon), rest.substr(colon + 1));
        }
        return val;
    }
    if (StartsWith(lop, "repeat:")) {
        return PipeRepeatToLen(val, atoi(op.substr(7).c_str()));
    }
    if (StartsWith(lop, "slice:")) {
        std::string rest = op.substr(6);
        size_t colon = rest.find(':');
        if (colon != std::string::npos) {
            int s = atoi(rest.substr(0, colon).c_str());
            std::string eStr = Trim(rest.substr(colon + 1));
            return PipeSlice(val, s, !eStr.empty(), !eStr.empty() ? atoi(eStr.c_str()) : 0);
        }
        return PipeSlice(val, atoi(rest.c_str()), false, 0);
    }
    if (StartsWith(lop, "regex:")) {
        std::string pat = op.substr(6);
        int grp = pendingGroup ? *pendingGroup : 1;
        try {
            std::regex re(pat, std::regex_constants::ECMAScript);
            std::smatch m;
            if (std::regex_search(val, m, re)) {
                if (grp >= 0 && (size_t)grp < m.size()) return m[(size_t)grp].str();
                return m[0].str();
            }
        } catch (...) {}
        return "";
    }

    // Function-call syntax: slice(a,b), repeat(n), replace(a,b), concat(...), aesCbcDecrypt(keyExpr, ivExpr)
    size_t lp = op.find('(');
    if (lp != std::string::npos && op.back() == ')') {
        std::string fn = Lower(Trim(op.substr(0, lp)));
        std::string inside = op.substr(lp + 1, op.size() - lp - 2);
        auto args = SplitFuncArgs(inside);
        if (fn == "slice") {
            int s = args.size() >= 1 ? atoi(args[0].c_str()) : 0;
            bool hasE = args.size() >= 2 && !args[1].empty();
            int e = hasE ? atoi(args[1].c_str()) : 0;
            return PipeSlice(val, s, hasE, e);
        }
        if (fn == "repeat") {
            int target = args.size() >= 1 ? atoi(args[0].c_str()) : 16;
            return PipeRepeatToLen(val, target);
        }
        if (fn == "replace" && args.size() >= 2) {
            return ReplaceAll(val, args[0], args[1]);
        }
        if (fn == "concat") {
            std::string out;
            for (const auto& a : args) {
                if (a == "$") out += val;
                else out += EvalMiniExpr(a, val, rowVars);
            }
            return out;
        }
        if (fn == "aescbcdecrypt" && args.size() >= 2) {
            std::string key = EvalMiniExpr(args[0], val, rowVars);
            std::string iv = EvalMiniExpr(args[1], val, rowVars);
            std::string ct = val;
            if (ct.size() % 16 != 0) {
                std::string raw;
                if (HexToBytes(ct, raw) && raw.size() % 16 == 0) ct = raw;
                else {
                    raw = Base64Decode(ct);
                    if (!raw.empty() && raw.size() % 16 == 0) ct = raw;
                }
            }
            std::string pt;
            if (AesCbcDecrypt(key, iv, ct, pt)) return pt;
            return val;
        }
        if (fn == "md5" && args.size() == 1) return Md5Hex(EvalMiniExpr(args[0], val, rowVars));
        if (fn == "sha1" && args.size() == 1) return Sha1Hex(EvalMiniExpr(args[0], val, rowVars));
        if (fn == "sha256" && args.size() == 1) return Sha256Hex(EvalMiniExpr(args[0], val, rowVars));
        if (fn == "urljoin" && args.size() == 1) return JoinRelativeUrl(args[0], val);
    }
    return val;
}

// Mini expression evaluator for keyExpr / ivExpr inside aesCbcDecrypt(...)
// Supports chained '|' pipes, e.g. "repeat({rawprovider}, 16) | slice(-16)" or "md5({rawprovider}) | slice(8, 24)"
inline std::string EvalMiniExpr(const std::string& exprRaw, const std::string& curVal,
                                const std::map<std::string, std::string>& rowVars) {
    std::string expr = Trim(exprRaw);
    if (expr.empty()) return "";
    // Split by top-level '|'
    std::vector<std::string> stages;
    int depth = 0; char q = 0; size_t st = 0;
    for (size_t i = 0; i < expr.size(); ++i) {
        char c = expr[i];
        if (q) { if (c == q) q = 0; continue; }
        if (c == '"' || c == '\'') q = c;
        else if (c == '(') depth++;
        else if (c == ')' && depth > 0) depth--;
        else if (c == '|' && depth == 0) {
            stages.push_back(Trim(expr.substr(st, i - st)));
            st = i + 1;
        }
    }
    stages.push_back(Trim(expr.substr(st)));

    std::string acc = curVal;
    for (size_t idx = 0; idx < stages.size(); ++idx) {
        std::string s = stages[idx];
        if (idx == 0) {
            size_t lp = s.find('(');
            if (lp != std::string::npos && s.back() == ')') {
                std::string fn = Lower(Trim(s.substr(0, lp)));
                auto args = SplitFuncArgs(s.substr(lp + 1, s.size() - lp - 2));
                if (fn == "repeat" && args.size() >= 2) {
                    acc = PipeRepeatToLen(EvalMiniExpr(args[0], curVal, rowVars), atoi(args[1].c_str()));
                    continue;
                }
                if (fn == "md5" && args.size() == 1) { acc = Md5Hex(EvalMiniExpr(args[0], curVal, rowVars)); continue; }
                if (fn == "sha1" && args.size() == 1) { acc = Sha1Hex(EvalMiniExpr(args[0], curVal, rowVars)); continue; }
                if (fn == "sha256" && args.size() == 1) { acc = Sha256Hex(EvalMiniExpr(args[0], curVal, rowVars)); continue; }
                if (fn == "slice" && args.size() >= 2) {
                    std::string v = EvalMiniExpr(args[0], curVal, rowVars);
                    acc = PipeSlice(v, atoi(args[1].c_str()), args.size() >= 3, args.size() >= 3 ? atoi(args[2].c_str()) : 0);
                    continue;
                }
                if (fn == "hex2bytes" && args.size() == 1) {
                    std::string raw;
                    if (HexToBytes(EvalMiniExpr(args[0], curVal, rowVars), raw)) acc = raw;
                    continue;
                }
                if (fn == "base64decode" && args.size() == 1) {
                    acc = Base64Decode(EvalMiniExpr(args[0], curVal, rowVars));
                    continue;
                }
            }
            if (s == "$") acc = curVal;
            else if (auto itv = rowVars.find(s); itv != rowVars.end()) acc = itv->second;
            else acc = ExpandTemplateVars(s, rowVars, false, false);
        } else {
            acc = RunSinglePipeOp(s, acc, rowVars, "");
        }
    }
    return acc;
}

inline std::string RunPipeArray(const Json* pipeArr, std::string val,
                                const std::map<std::string, std::string>& rowVars,
                                const std::string& baseUrl) {
    if (!pipeArr || !pipeArr->isArr()) return val;
    for (size_t i = 0; i < pipeArr->a.size(); ++i) {
        const Json& step = pipeArr->a[i];
        if (step.isStr()) {
            std::string op = step.s;
            std::string lop = Lower(Trim(op));
            if (StartsWith(lop, "group:")) continue; // consumed by preceding regex:
            int grp = 1;
            if (StartsWith(lop, "regex:") && i + 1 < pipeArr->a.size() && pipeArr->a[i + 1].isStr()) {
                std::string nxt = Lower(Trim(pipeArr->a[i + 1].s));
                if (StartsWith(nxt, "group:")) grp = atoi(nxt.substr(6).c_str());
            }
            val = RunSinglePipeOp(op, val, rowVars, baseUrl, &grp);
        } else if (step.isObj()) {
            std::string cond = step.Str("whenRegex", "");
            if (!cond.empty()) {
                try {
                    std::regex cre(cond, std::regex_constants::ECMAScript);
                    if (!std::regex_search(val, cre)) continue;
                } catch (...) { continue; }
            }
            std::string op = Lower(Trim(step.Str("op", "")));
            if (op == "regex") {
                int grp = (int)step.Num("group", 1);
                val = RunSinglePipeOp("regex:" + step.Str("pattern", ""), val, rowVars, baseUrl, &grp);
            } else if (op == "replace") {
                val = ReplaceAll(val, step.Str("from", ""), step.Str("to", ""));
            } else if (op == "aescbcdecrypt") {
                std::string kSpec = step.Str("key", step.Str("keyExpr", step.Str("keyFrom", "")));
                std::string iSpec = step.Str("iv", step.Str("ivExpr", step.Str("ivFrom", "")));
                std::string key = EvalMiniExpr(kSpec, val, rowVars);
                std::string iv = EvalMiniExpr(iSpec, val, rowVars);
                std::string ct = val;
                if (ct.size() % 16 != 0) {
                    std::string raw;
                    if (HexToBytes(ct, raw) && raw.size() % 16 == 0) ct = raw;
                    else { raw = Base64Decode(ct); if (!raw.empty() && raw.size() % 16 == 0) ct = raw; }
                }
                std::string pt;
                if (AesCbcDecrypt(key, iv, ct, pt)) val = pt;
            } else if (op == "slice") {
                bool hasE = step.Get("end") != nullptr;
                val = PipeSlice(val, (int)step.Num("start", 0), hasE, (int)step.Num("end", 0));
            } else if (op == "repeat") {
                val = PipeRepeatToLen(val, (int)step.Num("len", step.Num("targetLen", 16)));
            } else if (op == "prefix") {
                val = ExpandTemplateVars(step.Str("value", ""), rowVars, false, false) + val;
            } else if (op == "suffix") {
                val = val + ExpandTemplateVars(step.Str("value", ""), rowVars, false, false);
            } else if (op == "default") {
                if (val.empty()) val = ExpandTemplateVars(step.Str("value", ""), rowVars, false, false);
            } else if (op == "urljoin") {
                val = JoinRelativeUrl(step.Str("base", baseUrl), val);
            } else if (op == "split") {
                std::string sep = step.Str("sep", " ");
                int idx = (int)step.Num("index", 0);
                if (!sep.empty()) {
                    auto parts = Split(val, sep[0]);
                    if (idx < 0) idx = (int)parts.size() + idx;
                    val = (idx >= 0 && idx < (int)parts.size()) ? parts[(size_t)idx] : "";
                }
            } else if (!op.empty()) {
                val = RunSinglePipeOp(op, val, rowVars, baseUrl);
            }
        }
    }
    return val;
}

// Flatten top-level scalar fields of a JSON row into rowVars for pipe/detail interpolation
inline void PopulateRowVarsFromJson(const Json& row, std::map<std::string, std::string>& vars) {
    if (!row.isObj()) return;
    for (const auto& kv : row.o) {
        if (kv.second.isStr() || kv.second.type == Json::NUM || kv.second.type == Json::BOOL) {
            vars[kv.first] = kv.second.AsStr();
        }
    }
}

inline std::string EvalJsonFieldSpec(const Json& row, const Json* spec, const std::string& defPath,
                                     const std::map<std::string, std::string>& rowVars,
                                     const std::string& baseUrl) {
    auto readPath = [&](const std::string& p) -> std::string {
        if (p.empty()) return "";
        const Json* v = JsonAtPath(row, p);
        return v ? v->AsStr() : "";
    };
    if (!spec) return readPath(defPath);
    if (spec->isStr()) return readPath(spec->s);
    if (spec->isArr()) {
        for (const auto& sub : spec->a) {
            std::string got = EvalJsonFieldSpec(row, &sub, "", rowVars, baseUrl);
            if (!got.empty()) return got;
        }
        return "";
    }
    if (spec->isObj()) {
        std::string val;
        if (const Json* fr = spec->Get("from") ? spec->Get("from") : spec->Get("path")) {
            if (fr->isStr()) val = readPath(fr->s);
            else if (fr->isArr()) {
                for (const auto& f : fr->a) {
                    val = readPath(f.AsStr());
                    if (!val.empty()) break;
                }
            }
        } else if (!defPath.empty()) {
            val = readPath(defPath);
        }
        if (val.empty()) {
            if (const Json* fb = spec->Get("fallback")) {
                val = EvalJsonFieldSpec(row, fb, "", rowVars, baseUrl);
            }
        }
        std::string whenRe = spec->Str("whenRegex", "");
        bool runPipe = true;
        if (!whenRe.empty()) {
            try {
                std::regex re(whenRe, std::regex_constants::ECMAScript);
                runPipe = std::regex_search(val, re);
            } catch (...) { runPipe = false; }
        }
        if (runPipe) val = RunPipeArray(spec->Get("pipe"), val, rowVars, baseUrl);
        return val;
    }
    return "";
}

inline std::string EvalDomFieldSpec(const HtmlDom& dom, int scopeNode, const Json* spec,
                                    const std::map<std::string, std::string>& rowVars,
                                    const std::string& baseUrl) {
    if (!spec) return "";
    if (spec->isStr()) {
        std::string s = Trim(spec->s);
        size_t at = s.rfind('@');
        std::string sel = s;
        std::vector<std::string> attrs;
        if (at != std::string::npos) {
            sel = Trim(s.substr(0, at));
            attrs.push_back(Trim(s.substr(at + 1)));
        }
        return ExtractDomValue(dom, scopeNode, sel, attrs, baseUrl);
    }
    if (spec->isArr()) {
        for (const auto& sub : spec->a) {
            std::string got = EvalDomFieldSpec(dom, scopeNode, &sub, rowVars, baseUrl);
            if (!got.empty()) return got;
        }
        return "";
    }
    if (spec->isObj()) {
        std::string sel = spec->Str("selector", spec->Str("from", ""));
        std::vector<std::string> attrs;
        if (const Json* a = spec->Get("attr")) {
            if (a->isStr()) attrs.push_back(a->s);
            else if (a->isArr()) for (const auto& x : a->a) attrs.push_back(x.AsStr());
        } else if (const Json* a2 = spec->Get("attrs")) {
            if (a2->isArr()) for (const auto& x : a2->a) attrs.push_back(x.AsStr());
        }
        std::string val = ExtractDomValue(dom, scopeNode, sel, attrs, baseUrl);
        if (val.empty()) {
            if (const Json* fb = spec->Get("fallback")) {
                val = EvalDomFieldSpec(dom, scopeNode, fb, rowVars, baseUrl);
            }
        }
        std::string whenRe = spec->Str("whenRegex", "");
        bool runPipe = true;
        if (!whenRe.empty()) {
            try {
                std::regex re(whenRe, std::regex_constants::ECMAScript);
                runPipe = std::regex_search(val, re);
            } catch (...) { runPipe = false; }
        }
        if (runPipe) val = RunPipeArray(spec->Get("pipe"), val, rowVars, baseUrl);
        return val;
    }
    return "";
}

// ------------------------------------------------------------------ Cursor / NextLink Cache & Detail 2nd-Hop LRU

struct PageCursorStore {
    std::mutex mu;
    std::map<std::string, std::map<int, std::string>> data;
    std::deque<std::string> order;

    std::string Get(const std::string& key, int page) {
        std::lock_guard<std::mutex> lk(mu);
        auto it = data.find(key);
        if (it == data.end()) return "";
        auto pit = it->second.find(page);
        return pit == it->second.end() ? "" : pit->second;
    }
    void Set(const std::string& key, int page, const std::string& val) {
        if (val.empty()) return;
        std::lock_guard<std::mutex> lk(mu);
        if (data.find(key) == data.end()) {
            order.push_back(key);
            while (order.size() > 32) {
                data.erase(order.front());
                order.pop_front();
            }
        }
        data[key][page] = val;
    }
};

inline PageCursorStore& SharedPaginationCache() {
    static PageCursorStore st;
    return st;
}

struct DetailCacheEntry {
    Json fields;
    ULONGLONG at = 0;
};

struct DetailLruCache {
    std::mutex mu;
    std::map<std::string, DetailCacheEntry> map;
    std::deque<std::string> lru;
    static constexpr size_t kMaxEntries = 512;
    static constexpr ULONGLONG kTtlMs = 30ULL * 60ULL * 1000ULL;

    bool Get(const std::string& url, Json& out) {
        std::lock_guard<std::mutex> lk(mu);
        auto it = map.find(url);
        if (it == map.end()) return false;
        if (GetTickCount64() - it->second.at > kTtlMs) {
            map.erase(it);
            return false;
        }
        out = it->second.fields;
        return true;
    }
    void Put(const std::string& url, const Json& fields) {
        std::lock_guard<std::mutex> lk(mu);
        if (map.find(url) == map.end()) {
            lru.push_back(url);
            while (lru.size() > kMaxEntries) {
                map.erase(lru.front());
                lru.pop_front();
            }
        }
        map[url] = {fields, GetTickCount64()};
    }
};

inline DetailLruCache& SharedDetailCache() {
    static DetailLruCache c;
    return c;
}

inline void ApplyDetailSecondHop(const Json& src, const std::map<std::string, std::string>& baseVars,
                                 std::vector<Json>& items) {
    const Json* det = src.Get("detail");
    if (!det || !det->isObj() || items.empty()) return;
    const std::string tpl = Trim(det->Str("template", ""));
    if (tpl.empty()) return;
    const bool whenMissing = det->Bool("whenMissing", true);
    const std::string detType = Lower(det->Str("type", "html"));
    const Json* dmap = det->Get("map");
    if (!dmap || !dmap->isObj()) return;
    int concurrency = std::clamp((int)det->Num("concurrency", 4), 1, 6);

    std::vector<size_t> todo;
    for (size_t i = 0; i < items.size(); ++i) {
        const Json& it = items[i];
        if (whenMissing) {
            bool missPreview = it.Str("preview", "").empty() || it.Str("preview", "") == it.Str("thumb", "");
            bool missRes = it.Num("rw", 0) <= 0;
            if (!missPreview && !missRes) continue;
        }
        todo.push_back(i);
    }
    if (todo.empty()) return;

    std::atomic<size_t> nextIdx{0};
    std::mutex itemsMu;
    int workers = std::min<int>(concurrency, (int)todo.size());
    std::vector<std::thread> pool;
    for (int w = 0; w < workers; ++w) {
        pool.emplace_back([&]() {
            for (;;) {
                size_t slot = nextIdx.fetch_add(1);
                if (slot >= todo.size()) break;
                size_t itemIdx = todo[slot];
                std::map<std::string, std::string> vars = baseVars;
                std::string rawId;
                {
                    std::lock_guard<std::mutex> lk(itemsMu);
                    const Json& it = items[itemIdx];
                    rawId = it.Str("_rawId", it.Str("id", ""));
                    vars["id"] = rawId;
                    vars["pageUrl"] = it.Str("pageUrl", "");
                    vars["thumb"] = it.Str("thumb", "");
                    vars["preview"] = it.Str("preview", "");
                    vars["title"] = it.Str("title", "");
                }
                std::string detUrl = ExpandTemplateVars(tpl, vars, false, true);
                if (!IsHttpsUrl(detUrl)) continue;

                Json patch = Json::Obj();
                const bool device = HasDeviceLogin(src);
                if (device || !SharedDetailCache().Get(detUrl, patch)) {
                    Headers dh;
                    std::string cookieAccum;
                    MergeHeadersObj(src.Get("headers"), vars, dh, cookieAccum);
                    MergeHeadersObj(src.Get("detailHeaders"), vars, dh, cookieAccum);
                    MergeHeadersObj(det->Get("headers"), vars, dh, cookieAccum);
                    if (!cookieAccum.empty()) dh.emplace_back("Cookie", cookieAccum);
                    bool hasUA = false;
                    for (const auto& h : dh) if (Lower(h.first) == "user-agent") { hasUA = true; break; }
                    if (!hasUA) dh.emplace_back("User-Agent", kSourceUA);

                    if (!FinishDeviceHeaders(src,detUrl,dh)) continue;
                    HttpResult r = SourceHttpRequestWithRetry(src, "GET", detUrl, dh, "", 8ULL * 1024ULL * 1024ULL);
                    if (!r.ok || r.status >= 400 || (device && (r.status<200 || r.status>=300))) continue;
                    std::string body = TranscodeToUtf8(r.body, src.Str("charset", "auto"), r.contentType);
                    std::string finalU = r.finalUrl.empty() ? detUrl : r.finalUrl;

                    if (detType == "json") {
                        bool ok = false;
                        Json j = Json::Parse(body, &ok);
                        if (ok) {
                            const Json* root = &j;
                            if (!det->Str("dataPath", "").empty()) {
                                const Json* sub = JsonAtPath(j, det->Str("dataPath", ""));
                                if (sub) root = sub;
                            }
                            if (root->isObj()) PopulateRowVarsFromJson(*root, vars);
                            for (const auto& kv : dmap->o) {
                                std::string v = EvalJsonFieldSpec(*root, &kv.second, "", vars, finalU);
                                if (!v.empty()) patch.SetS(kv.first, v);
                            }
                        }
                    } else {
                        HtmlDom dom = HtmlDom::Parse(body);
                        for (const auto& kv : dmap->o) {
                            std::string v = EvalDomFieldSpec(dom, 0, &kv.second, vars, finalU);
                            if (!v.empty()) patch.SetS(kv.first, v);
                        }
                    }
                    if (!device && !patch.o.empty()) SharedDetailCache().Put(detUrl, patch);
                }

                if (!patch.o.empty()) {
                    std::lock_guard<std::mutex> lk(itemsMu);
                    Json& it = items[itemIdx];
                    if (!patch.Str("preview", "").empty()) {
                        std::string pu = patch.Str("preview", "");
                        it.SetS("preview", pu);
                        if (it.Str("thumb", "").empty()) it.SetS("thumb", pu);
                        if (UrlLooksLikeVideo(pu)) { it.SetB("isVideo", true); it.SetS("video", pu); }
                    }
                    if (!patch.Str("video", "").empty()) {
                        it.SetS("video", patch.Str("video", ""));
                        it.SetB("isVideo", true);
                    }
                    if (!patch.Str("title", "").empty()) it.SetS("title", patch.Str("title", ""));
                    if (!patch.Str("fileMb", "").empty()) it.SetS("fileMb", patch.Str("fileMb", ""));
                    int rw = atoi(ParseNumberFromText(patch.Str("width", "")).c_str());
                    int rh = atoi(ParseNumberFromText(patch.Str("height", "")).c_str());
                    if (rw > 0) it.SetN("rw", rw);
                    if (rh > 0) it.SetN("rh", rh);
                    if (rw == 0 && rh == 0 && !patch.Str("resolution", "").empty()) {
                        int frw = 0, frh = 0;
                        if (HtmlFindRes(patch.Str("resolution", ""), frw, frh)) {
                            it.SetN("rw", frw); it.SetN("rh", frh);
                        }
                    }
                }
            }
        });
    }
    for (auto& t : pool) if (t.joinable()) t.join();
}

// ------------------------------------------------------------------ RSS 2.0 / Atom Feed Extractor

inline std::string ExtractXmlTagInner(const std::string& xml, const std::string& tagName) {
    std::string openA = "<" + tagName + ">";
    std::string openB = "<" + tagName + " ";
    std::string closeT = "</" + tagName + ">";
    std::string low = Lower(xml);
    size_t p = low.find(Lower(openA));
    if (p == std::string::npos) p = low.find(Lower(openB));
    if (p == std::string::npos) return "";
    size_t gt = xml.find('>', p);
    if (gt == std::string::npos) return "";
    size_t end = low.find(Lower(closeT), gt + 1);
    if (end == std::string::npos) return "";
    std::string inner = xml.substr(gt + 1, end - gt - 1);
    // Strip <![CDATA[ ... ]]>
    std::string t = Trim(inner);
    if (StartsWith(t, "<![CDATA[") && EndsWith(t, "]]>")) {
        t = t.substr(9, t.size() - 12);
    }
    return HtmlDecode(Trim(t));
}

inline std::string ExtractXmlTagAttr(const std::string& xml, const std::string& tagName, const std::string& attrName) {
    std::string needle = "<" + Lower(tagName);
    std::string low = Lower(xml);
    size_t pos = 0;
    while ((pos = low.find(needle, pos)) != std::string::npos) {
        size_t after = pos + needle.size();
        if (after < low.size() && (isspace((unsigned char)low[after]) || low[after] == '>' || low[after] == '/')) {
            size_t gt = xml.find('>', after);
            if (gt == std::string::npos) break;
            std::string tag = xml.substr(pos, gt - pos + 1);
            std::string v = HtmlAttr(tag, attrName);
            if (!v.empty()) return v;
            pos = gt + 1;
        } else {
            pos = after;
        }
    }
    return "";
}

inline std::vector<std::string> SplitXmlBlocks(const std::string& xml, const std::string& tagName) {
    std::vector<std::string> out;
    std::string openNeedle = "<" + Lower(tagName);
    std::string closeNeedle = "</" + Lower(tagName) + ">";
    std::string low = Lower(xml);
    size_t pos = 0;
    while ((pos = low.find(openNeedle, pos)) != std::string::npos) {
        size_t after = pos + openNeedle.size();
        if (after < low.size() && (isspace((unsigned char)low[after]) || low[after] == '>')) {
            size_t end = low.find(closeNeedle, after);
            if (end == std::string::npos) break;
            out.push_back(xml.substr(pos, end + closeNeedle.size() - pos));
            pos = end + closeNeedle.size();
        } else {
            pos = after;
        }
    }
    return out;
}

// ------------------------------------------------------------------ Unified Declarative Fetch Entry

inline bool FetchDeclarativeSourcePage(const Json& src, int page, const std::string& q, const std::string& filter,
                                       Json& outItems, int& pages, int& total, bool& hasMore, std::string& err,
                                       const Json* catParams = nullptr, const Json* filterVals = nullptr,
                                       bool* authFailedOut = nullptr, Json* accountOut = nullptr) {
    outItems = Json::Arr();
    pages = 1; total = 0; hasMore = false;
    if (authFailedOut) *authFailedOut = false;
    if (accountOut) *accountOut = Json::Obj();

    const std::string id = src.Str("id", "custom");
    const std::string name = src.Str("name", id);
    const std::string type = Lower(src.Str("type", "json_api"));
    const std::string tq = Trim(q);
    const std::string lq = Lower(tq);

    const auto publicList = src.Str("publicList");
    if (!publicList.empty() && !tq.empty() &&
        (publicList=="konachan" || publicList=="yandere" || publicList=="safebooru") &&
        lq.find("rating:")!=std::string::npos) {
        err = "此接口固定使用安全分级，请直接搜索标签";
        return false;
    }
    // Pagination config
    std::string pgMode = "page";
    int pgSize = 24;
    int startPage = 1;
    std::string cursorPath;
    std::string nextLinkSelector;
    std::string nextLinkAttr = "href";
    if (const Json* pg = src.Get("pagination"); pg && pg->isObj()) {
        pgMode = Lower(pg->Str("mode", "page"));
        pgSize = std::clamp((int)pg->Num("size", 24), 1, 200);
        startPage = (int)pg->Num("startPage", 1);
        cursorPath = pg->Str("cursorPath", "");
        nextLinkSelector = pg->Str("nextLinkSelector", "");
        nextLinkAttr = pg->Str("nextLinkAttr", "href");
    }

    int effectivePage = std::max(1, page) + (startPage - 1);
    int offset = std::max(0, (page - 1) * pgSize);

    // Pagination cache key for cursor / nextLink
    std::string pgCacheKey = id + "|" + lq + "|";
    if (catParams && catParams->isObj()) pgCacheKey += catParams->Dump();
    pgCacheKey += "|";
    if (filterVals && filterVals->isObj()) pgCacheKey += filterVals->Dump();

    std::string curCursor = (pgMode == "cursor" && page > 1) ? SharedPaginationCache().Get(pgCacheKey, page) : "";
    std::string curNextLink = (pgMode == "nextlink" && page > 1) ? SharedPaginationCache().Get(pgCacheKey, page) : "";

    std::map<std::string, std::string> vars;
    vars["page"] = std::to_string(effectivePage);
    vars["q"] = tq;
    vars["offset"] = std::to_string(offset);
    vars["size"] = std::to_string(pgSize);
    vars["cursor"] = curCursor;
    if (catParams && catParams->isObj()) {
        for (const auto& kv : catParams->o) vars[kv.first] = kv.second.AsStr();
    }
    if (filterVals && filterVals->isObj()) {
        for (const auto& kv : filterVals->o) vars[kv.first] = kv.second.AsStr();
    }

    std::string endpoint = !curNextLink.empty() ? curNextLink : Trim(src.Str("endpoint", ""));
    // Support separate search endpoint if configured
    if (!tq.empty() && src.Get("search") && src.Get("search")->isObj()) {
        std::string sep = Trim(src.Get("search")->Str("endpoint", ""));
        if (!sep.empty() && curNextLink.empty()) endpoint = sep;
    }

    // Track which params were already substituted as {key}
    std::string rawEp = endpoint;
    endpoint = ExpandTemplateVars(endpoint, vars, true, true);

    // Append search query param if not templated
    if (!tq.empty() && rawEp.find("{q}") == std::string::npos && src.Get("search") && src.Get("search")->isObj()) {
        std::string sp = Trim(src.Get("search")->Str("param", ""));
        if (!sp.empty()) AppendQueryParam(endpoint, sp, tq);
    }
    // Append untemplated catParams / filterVals (only for GET without bodyTemplate)
    const std::string method = Lower(src.Str("method", "GET")) == "post" ? "POST" : "GET";
    const std::string bodyTpl = src.Str("bodyTemplate", "");
    if (method == "GET" || bodyTpl.empty()) {
        auto appendMissing = [&](const Json* pmap) {
            if (!pmap || !pmap->isObj()) return;
            for (const auto& kv : pmap->o) {
                std::string val = kv.second.AsStr();
                if (val.empty()) continue;
                if (rawEp.find("{" + kv.first + "}") == std::string::npos) {
                    AppendQueryParam(endpoint, kv.first, val);
                }
            }
        };
        appendMissing(catParams);
        appendMissing(filterVals);
    }
    // Clean empty query params left by stripped placeholders
    {
        size_t qpos = endpoint.find('?');
        if (qpos != std::string::npos) {
            std::string base = endpoint.substr(0, qpos);
            std::string qs = endpoint.substr(qpos + 1);
            std::string newQs;
            for (const auto& part : Split(qs, '&')) {
                if (part.empty()) continue;
                size_t eq = part.find('=');
                if (eq != std::string::npos && eq + 1 == part.size()) continue;
                if (!newQs.empty()) newQs.push_back('&');
                newQs += part;
            }
            endpoint = newQs.empty() ? base : (base + "?" + newQs);
        }
    }

    if (!IsHttpsUrl(endpoint)) {
        err = "壁纸源 endpoint 必须以 https:// 开头";
        return false;
    }

    // Prepare headers: base headers -> listHeaders -> auth -> contentType
    Headers hdrs;
    ApplySourceAuthAndHeaders(src, endpoint, hdrs);
    {
        std::string cookieAccum;
        MergeHeadersObj(src.Get("listHeaders"), vars, hdrs, cookieAccum);
        if (!cookieAccum.empty()) {
            bool merged = false;
            for (auto& h : hdrs) {
                if (Lower(h.first) == "cookie") { h.second += "; " + cookieAccum; merged = true; break; }
            }
            if (!merged) hdrs.emplace_back("Cookie", cookieAccum);
        }
    }
    std::string reqBody;
    if (method == "POST" && !bodyTpl.empty()) {
        std::string ct = Trim(src.Str("contentType", ""));
        bool isForm = Lower(ct).find("x-www-form-urlencoded") != std::string::npos ||
                      (ct.empty() && !StartsWith(Trim(bodyTpl), "{") && !StartsWith(Trim(bodyTpl), "["));
        reqBody = ExpandTemplateVars(bodyTpl, vars, isForm, false);
        if (ct.empty()) ct = isForm ? "application/x-www-form-urlencoded; charset=utf-8" : "application/json; charset=utf-8";
        bool hasCT = false;
        for (const auto& h : hdrs) if (Lower(h.first) == "content-type") { hasCT = true; break; }
        if (!hasCT) hdrs.emplace_back("Content-Type", ct);
    }
    bool hasAccept = false;
    for (const auto& h : hdrs) if (Lower(h.first) == "accept") { hasAccept = true; break; }
    if (!hasAccept) {
        if (type == "html") hdrs.emplace_back("Accept", "text/html,application/xhtml+xml,*/*;q=0.8");
        else if (type == "feed") hdrs.emplace_back("Accept", "application/rss+xml,application/atom+xml,application/xml,text/xml,*/*");
        else hdrs.emplace_back("Accept", "application/json,text/plain,*/*");
    }

    if (!FinishDeviceHeaders(src,endpoint,hdrs)) {
        err = "设备授权源请求头冲突或格式无效";
        return false;
    }
    HttpResult r = SourceHttpRequestWithRetry(src, method, endpoint, hdrs, reqBody);
    if (!publicList.empty() && (r.status==401 || r.status==403)) {
        err = "网站拒绝访问公开列表（HTTP "+std::to_string(r.status)+"）";
        return false;
    }
    if (r.status == 401 || r.status == 403) {
        if (authFailedOut) *authFailedOut = true;
        err = "鉴权失效（HTTP " + std::to_string(r.status) + "），请重新配置有效凭证";
        return false;
    }
    if (!r.ok || r.status >= 400 || (HasDeviceLogin(src) && (r.status<200 || r.status>=300))) {
        err = r.status ? ("HTTP " + std::to_string(r.status)) : (r.err.empty() ? "自定义源请求失败" : r.err);
        return false;
    }

    const std::string finalUrl = r.finalUrl.empty() ? endpoint : r.finalUrl;
    const std::string bodyUtf8 = TranscodeToUtf8(r.body, src.Str("charset", "auto"), r.contentType);
    const Json* mapObj = src.Get("map");
    if (!mapObj || !mapObj->isObj()) mapObj = src.Get("fields");

    std::vector<Json> builtItems;

    // ── Helper: build item array from parsed JSON root ──
    auto parseJsonRoot = [&](const Json& root) -> bool {
        const Json* list = nullptr;
        std::string listPath = src.Str("listPath", src.Str("itemsPath", type == "json_feed" ? "items" : "data"));
        if (root.isArr() && (listPath.empty() || listPath == ".")) list = &root;
        else if (type == "json_feed" && root.isArr()) list = &root;
        else list = JsonAtPath(root, listPath);
        if (!list || !list->isArr()) {
            err = "未找到列表字段（请检查 listPath）";
            return false;
        }
        std::string urlPrefix = (mapObj && mapObj->isObj()) ? mapObj->Str("urlPrefix", "") : "";
        int idx = 0;
        for (const auto& row : list->a) {
            ++idx;
            if (!row.isObj()) continue;
            if (!publicList.empty()) {
                const auto rating = Lower(row.Str("rating"));
                if ((publicList=="konachan" || publicList=="yandere") && rating!="s" && rating!="safe") continue;
                if (publicList=="safebooru" && rating!="s" && rating!="safe" && rating!="g" && rating!="general") continue;
                if (publicList=="wallhaven" && row.Str("purity")!="sfw") continue;
                if (row.Str("status")=="deleted") continue;
            }
            std::map<std::string, std::string> rowVars = vars;
            PopulateRowVarsFromJson(row, rowVars);

            auto getField = [&](const std::string& mk, const std::string& def) -> std::string {
                const Json* sp = (mapObj && mapObj->isObj()) ? mapObj->Get(mk) : nullptr;
                return EvalJsonFieldSpec(row, sp, def, rowVars, finalUrl);
            };

            std::string rawId = getField("id", "id");
            std::string title = getField("title", "title");
            std::string preview = getField("preview", "preview");
            if (publicList.empty() && preview.empty()) preview = getField("url", "url");
            std::string thumb = getField("thumb", "thumb");
            std::string video = getField("video", "video");
            std::string pageUrl = getField("pageUrl", "pageUrl");

            if (!publicList.empty()) {
                if (rawId.empty() || rawId.size()>128 || !IsHttpsUrl(preview) || !IsHttpsUrl(thumb) ||
                    !video.empty() || row.Bool("isVideo") || UrlLooksLikeVideo(preview)) continue;
                if (!IsHttpsUrl(pageUrl)) pageUrl.clear();
            }
            if (!urlPrefix.empty()) {
                if (!preview.empty() && !StartsWith(Lower(preview), "http")) preview = urlPrefix + preview;
                if (!thumb.empty() && !StartsWith(Lower(thumb), "http")) thumb = urlPrefix + thumb;
                if (!video.empty() && !StartsWith(Lower(video), "http")) video = urlPrefix + video;
            }
            if (!preview.empty()) preview = JoinRelativeUrl(finalUrl, preview);
            if (!thumb.empty()) thumb = JoinRelativeUrl(finalUrl, thumb);
            if (!video.empty()) video = JoinRelativeUrl(finalUrl, video);
            if (!pageUrl.empty()) pageUrl = JoinRelativeUrl(finalUrl, pageUrl);

            if (preview.empty() && !thumb.empty()) preview = thumb;
            if (thumb.empty() && !preview.empty()) thumb = preview;
            if (preview.empty() && video.empty()) continue;

            bool isVideo = row.Bool("isVideo", false) || !video.empty() || UrlLooksLikeVideo(preview);
            if (isVideo && video.empty() && UrlLooksLikeVideo(preview)) video = preview;
            if (filter == "video" && !isVideo) continue;
            if (filter == "image" && isVideo) continue;

            if (title.empty()) title = name + " #" + std::to_string(idx);
            if (type == "json_feed" && !lq.empty() && Lower(title).find(lq) == std::string::npos) continue;
            std::string wid = rawId.empty() ? (std::to_string(page) + "_" + std::to_string(idx)) : rawId;

            std::string wStr = getField("width", "rw");
            std::string hStr = getField("height", "rh");
            int rw = atoi(ParseNumberFromText(wStr).c_str());
            int rh = atoi(ParseNumberFromText(hStr).c_str());
            if (!publicList.empty() && src.Bool("require4K") && (rw<3840 || rh<2160)) continue;
            std::string sizeStr = getField("fileMb", "fileMb");
            if (!sizeStr.empty()) sizeStr = NormalizeFileSizeText(sizeStr);

            Json it = Json::Obj();
            it.SetS("id", "src:" + id + ":" + wid);
            it.SetS("_rawId", wid);
            it.SetS("provider", id);
            it.SetS("kind", "home");
            it.SetS("typeName", name);
            it.SetS("title", title);
            it.SetB("isVideo", isVideo);
            it.SetS("thumb", thumb);
            it.SetS("preview", preview);
            it.SetS("video", video);
            it.SetN("rw", rw);
            it.SetN("rh", rh);
            if (!sizeStr.empty()) it.SetS("fileMb", sizeStr);
            if (!pageUrl.empty()) it.SetS("pageUrl", pageUrl);
            if (src.Bool("allowHttpMedia", false)) it.SetB("allowHttpMedia", true);

            Json labels = Json::Arr();
            const Json* pLabels = (mapObj && mapObj->isObj() && mapObj->Get("labels") && mapObj->Get("labels")->isStr())
                                      ? JsonAtPath(row, mapObj->Str("labels", "labels"))
                                      : row.Get("labels");
            if (pLabels && pLabels->isArr()) {
                for (const auto& l : pLabels->a) {
                    std::string ls = Trim(l.AsStr());
                    if (!ls.empty()) labels.Push(Json::S(ls));
                }
            }
            if (labels.a.empty()) labels.Push(Json::S(name));
            it.Set("labels", labels);
            builtItems.push_back(std::move(it));
        }

        // Static JSON indices with opt-in local pagination filter and slice the
        // already parsed list. The legacy page/cursor/nextlink behavior is unchanged.
        if (type == "json_feed" && pgMode == "local") {
            total = (int)builtItems.size();
            pages = std::max(1, (total + pgSize - 1) / pgSize);
            const size_t first = (size_t)(std::max(1, page) - 1) * (size_t)pgSize;
            const size_t begin = std::min(first, builtItems.size());
            const size_t end = std::min(begin + (size_t)pgSize, builtItems.size());
            std::vector<Json> slice;
            slice.reserve(end - begin);
            for (size_t i = begin; i < end; ++i) slice.push_back(std::move(builtItems[i]));
            builtItems.swap(slice);
            hasMore = page < pages;
            return true;
        }

        // Pagination metadata
        std::string tpPath = src.Str("totalPagesPath", src.Str("pagesPath", ""));
        if (!tpPath.empty()) {
            if (const Json* tp = JsonAtPath(root, tpPath)) pages = std::max(1, (int)tp->AsNum());
        }
        std::string totPath = src.Str("totalPath", "");
        if (!totPath.empty()) {
            if (const Json* tt = JsonAtPath(root, totPath)) total = std::max(0, (int)tt->AsNum());
        }
        if (pgMode == "cursor" && !cursorPath.empty()) {
            if (const Json* nc = JsonAtPath(root, cursorPath)) {
                std::string nextC = Trim(nc->AsStr());
                if (!nextC.empty()) {
                    SharedPaginationCache().Set(pgCacheKey, page + 1, nextC);
                    pages = std::max(pages, page + 1);
                    hasMore = true;
                }
            }
        } else if (pgMode == "nextlink" && !cursorPath.empty()) {
            if (const Json* nl = JsonAtPath(root, cursorPath)) {
                std::string nextU = JoinRelativeUrl(finalUrl, nl->AsStr());
                if (IsHttpsUrl(nextU)) {
                    SharedPaginationCache().Set(pgCacheKey, page + 1, nextU);
                    pages = std::max(pages, page + 1);
                    hasMore = true;
                }
            }
        }
        if (!publicList.empty() && pgMode=="page" && tpPath.empty()) {
            // No total count in these APIs. Base the next page on raw rows,
            // not on the number that passed the local quality/rating filters.
            hasMore = list->a.size() >= (size_t)pgSize;
            pages = page + (hasMore ? 1 : 0);
            total = (int)builtItems.size();
            return true;
        }
        if (pages <= 1 && !builtItems.empty() && (int)builtItems.size() >= std::min(12, pgSize)) {
            pages = page + 1;
        }
        if (total <= 0) total = (int)builtItems.size();
        if (!hasMore) hasMore = page < pages;
        return true;
    };

    if (type == "html") {
        HtmlDom dom = HtmlDom::Parse(bodyUtf8);

        // 1) Embedded JSON extraction mode?
        if (const Json* ej = src.Get("extractJson"); ej && ej->isObj()) {
            std::string text;
            std::string sel = Trim(ej->Str("selector", ""));
            if (!sel.empty()) {
                int nd = dom.QueryOne(sel, 0);
                if (nd >= 0) text = dom.InnerHtml(nd);
            } else {
                text = bodyUtf8;
            }
            std::string reStr = ej->Str("regex", "");
            if (!reStr.empty() && !text.empty()) {
                int grp = (int)ej->Num("group", 1);
                try {
                    std::regex re(reStr, std::regex_constants::ECMAScript);
                    std::smatch m;
                    if (std::regex_search(text, m, re)) {
                        if (grp >= 0 && (size_t)grp < m.size()) text = m[(size_t)grp].str();
                        else text = m[0].str();
                    } else {
                        text.clear();
                    }
                } catch (...) { text.clear(); }
            }
            bool ok = false;
            Json root = Json::Parse(text, &ok);
            if (!ok) { err = "内嵌 JSON 提取或解析失败"; return false; }
            if (!parseJsonRoot(root)) return false;
        } else {
            // 2) Declarative CSS selector list mode
            std::string itemSel = Trim(src.Str("itemSelector", src.Str("listSelector", "")));
            if (itemSel.empty()) { err = "html 源缺少 itemSelector 或 extractJson"; return false; }
            auto nodes = dom.QueryAll(itemSel, 0);
            int idx = 0;
            for (int nid : nodes) {
                ++idx;
                std::map<std::string, std::string> rowVars = vars;
                auto getF = [&](const std::string& mk) -> std::string {
                    const Json* sp = (mapObj && mapObj->isObj()) ? mapObj->Get(mk) : nullptr;
                    return EvalDomFieldSpec(dom, nid, sp, rowVars, finalUrl);
                };
                std::string rawId = getF("id");
                std::string title = getF("title");
                std::string thumb = getF("thumb");
                std::string preview = getF("preview");
                std::string video = getF("video");
                std::string pageUrl = getF("pageUrl");
                if (preview.empty() && !thumb.empty()) preview = thumb;
                if (thumb.empty() && !preview.empty()) thumb = preview;
                if (preview.empty() && video.empty()) continue;

                bool isVideo = !video.empty() || UrlLooksLikeVideo(preview);
                if (isVideo && video.empty() && UrlLooksLikeVideo(preview)) video = preview;
                if (filter == "video" && !isVideo) continue;
                if (filter == "image" && isVideo) continue;
                if (title.empty()) title = name + " #" + std::to_string(idx);
                std::string wid = rawId.empty() ? (std::to_string(page) + "_" + std::to_string(idx)) : rawId;

                int rw = atoi(ParseNumberFromText(getF("width")).c_str());
                int rh = atoi(ParseNumberFromText(getF("height")).c_str());
                if (rw == 0 && rh == 0) {
                    std::string resStr = getF("resolution");
                    if (!resStr.empty()) HtmlFindRes(resStr, rw, rh);
                }
                std::string fileMb = NormalizeFileSizeText(getF("fileMb"));

                Json it = Json::Obj();
                it.SetS("id", "src:" + id + ":" + wid);
                it.SetS("_rawId", wid);
                it.SetS("provider", id);
                it.SetS("kind", "home");
                it.SetS("typeName", name);
                it.SetS("title", title);
                it.SetB("isVideo", isVideo);
                it.SetS("thumb", thumb);
                it.SetS("preview", preview);
                it.SetS("video", video);
                it.SetN("rw", rw);
                it.SetN("rh", rh);
                if (!fileMb.empty()) it.SetS("fileMb", fileMb);
                if (!pageUrl.empty()) it.SetS("pageUrl", pageUrl);
                if (src.Bool("allowHttpMedia", false)) it.SetB("allowHttpMedia", true);
                Json labels = Json::Arr();
                labels.Push(Json::S(name));
                it.Set("labels", labels);
                builtItems.push_back(std::move(it));
            }
            if (pgMode == "nextlink" && !nextLinkSelector.empty()) {
                std::string nextU = ExtractDomValue(dom, 0, nextLinkSelector, {nextLinkAttr}, finalUrl);
                if (IsHttpsUrl(nextU)) {
                    SharedPaginationCache().Set(pgCacheKey, page + 1, nextU);
                    pages = page + 1;
                    hasMore = true;
                }
            } else if (!builtItems.empty()) {
                pages = page + 1;
                hasMore = true;
            }
            total = (int)builtItems.size();
        }
    } else if (type == "feed") {
        auto blocks = SplitXmlBlocks(bodyUtf8, "item");
        if (blocks.empty()) blocks = SplitXmlBlocks(bodyUtf8, "entry");
        int idx = 0;
        for (const auto& blk : blocks) {
            ++idx;
            std::string title = ExtractXmlTagInner(blk, "title");
            std::string link = ExtractXmlTagInner(blk, "link");
            if (link.empty()) link = ExtractXmlTagAttr(blk, "link", "href");
            std::string guid = ExtractXmlTagInner(blk, "guid");
            if (guid.empty()) guid = ExtractXmlTagInner(blk, "id");
            std::string media = ExtractXmlTagAttr(blk, "enclosure", "url");
            if (media.empty()) media = ExtractXmlTagAttr(blk, "media:content", "url");
            std::string thumb = ExtractXmlTagAttr(blk, "media:thumbnail", "url");
            std::string desc = ExtractXmlTagInner(blk, "content:encoded");
            if (desc.empty()) desc = ExtractXmlTagInner(blk, "description");
            if (desc.empty()) desc = ExtractXmlTagInner(blk, "summary");
            if (media.empty() && !desc.empty()) {
                HtmlDom ddom = HtmlDom::Parse(desc);
                media = ExtractDomValue(ddom, 0, "img", {"data-original", "data-src", "srcset", "src"}, finalUrl);
            }
            if (!media.empty()) media = JoinRelativeUrl(finalUrl, media);
            if (!thumb.empty()) thumb = JoinRelativeUrl(finalUrl, thumb);
            if (thumb.empty()) thumb = media;
            if (media.empty()) continue;

            // Optional pipe override via map
            std::map<std::string, std::string> rowVars = vars;
            rowVars["title"] = title; rowVars["preview"] = media; rowVars["thumb"] = thumb; rowVars["link"] = link;
            Json fakeRow = Json::Obj();
            fakeRow.SetS("id", guid); fakeRow.SetS("title", title); fakeRow.SetS("preview", media);
            fakeRow.SetS("thumb", thumb); fakeRow.SetS("link", link); fakeRow.SetS("pageUrl", link);
            if (mapObj && mapObj->isObj()) {
                if (mapObj->Get("preview")) media = EvalJsonFieldSpec(fakeRow, mapObj->Get("preview"), "preview", rowVars, finalUrl);
                if (mapObj->Get("thumb")) thumb = EvalJsonFieldSpec(fakeRow, mapObj->Get("thumb"), "thumb", rowVars, finalUrl);
                if (mapObj->Get("title")) title = EvalJsonFieldSpec(fakeRow, mapObj->Get("title"), "title", rowVars, finalUrl);
            }
            bool isVideo = UrlLooksLikeVideo(media);
            if (filter == "video" && !isVideo) continue;
            if (filter == "image" && isVideo) continue;
            if (!lq.empty() && Lower(title).find(lq) == std::string::npos) continue;
            if (title.empty()) title = name + " #" + std::to_string(idx);
            std::string wid = guid.empty() ? std::to_string(idx) : Md5Hex(guid).substr(0, 12);

            Json it = Json::Obj();
            it.SetS("id", "src:" + id + ":" + wid);
            it.SetS("_rawId", wid);
            it.SetS("provider", id);
            it.SetS("kind", "home");
            it.SetS("typeName", name);
            it.SetS("title", title);
            it.SetB("isVideo", isVideo);
            it.SetS("thumb", thumb.empty() ? media : thumb);
            it.SetS("preview", media);
            it.SetS("video", isVideo ? media : "");
            if (!link.empty()) it.SetS("pageUrl", JoinRelativeUrl(finalUrl, link));
            if (src.Bool("allowHttpMedia", false)) it.SetB("allowHttpMedia", true);
            Json labels = Json::Arr();
            labels.Push(Json::S(name));
            it.Set("labels", labels);
            builtItems.push_back(std::move(it));
        }
        pages = 1;
        total = (int)builtItems.size();
        hasMore = false;
    } else {
        // json_api / json_feed
        bool ok = false;
        Json root = Json::Parse(bodyUtf8, &ok);
        if (!ok) { err = "自定义源返回内容不是有效 JSON"; return false; }
        const bool lumeFeed = type=="json_feed" &&
            StartsWith(src.Str("endpoint"),"https://static.lumedesktop.com/lume/wallpapers/") &&
            StartsWith(finalUrl,"https://static.lumedesktop.com/lume/wallpapers/");
        if (lumeFeed) {
            for (auto& [key,list] : root.o) if (key=="wallpapers" && list.isArr())
                for (auto& row : list.a) for (auto& [name,field] : row.o)
                    if (field.isStr() && (name=="thumbnailUrl" || name=="previewUrl" || name=="downloadUrl"))
                        field.s = LumeMediaUrl(field.s);
        }
        if (!parseJsonRoot(root)) return false;
        if (lumeFeed) for (auto& item : builtItems) UpgradeLumeItem(item);
        if (accountOut && r.status >= 200 && r.status < 300)
            *accountOut = ReadSourceAccount(src, root, endpoint, r.finalUrl);
    }

    // Optional Detail 2nd-Hop enrichment
    ApplyDetailSecondHop(src, vars, builtItems);

    for (auto& it : builtItems) {
        it.Erase("_rawId");
        outItems.Push(std::move(it));
    }
    return true;
}

} // namespace cc
