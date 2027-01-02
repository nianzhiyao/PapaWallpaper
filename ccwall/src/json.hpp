// 极简 JSON（解析 + 序列化），UTF-8 直通
#pragma once
#include <string>
#include <vector>
#include <utility>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cerrno>

namespace cc {

struct Json {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ } type = NUL;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;

    Json() {}
    static Json S(const std::string& v) { Json j; j.type = STR; j.s = v; return j; }
    static Json N(double v) { Json j; j.type = NUM; j.n = v; return j; }
    static Json B(bool v) { Json j; j.type = BOOL; j.b = v; return j; }
    static Json Arr() { Json j; j.type = ARR; return j; }
    static Json Obj() { Json j; j.type = OBJ; return j; }

    bool isNull() const { return type == NUL; }
    bool isObj() const { return type == OBJ; }
    bool isArr() const { return type == ARR; }
    bool isStr() const { return type == STR; }

    const Json* Get(const std::string& k) const {
        if (type != OBJ) return nullptr;
        for (auto& kv : o) if (kv.first == k) return &kv.second;
        return nullptr;
    }
    std::string Str(const std::string& k, const std::string& def = "") const {
        auto p = Get(k); return (p && p->type == STR) ? p->s : def;
    }
    double Num(const std::string& k, double def = 0) const {
        auto p = Get(k); return (p && p->type == NUM) ? p->n : def;
    }
    bool Bool(const std::string& k, bool def = false) const {
        auto p = Get(k); if (!p) return def;
        if (p->type == BOOL) return p->b;
        if (p->type == NUM) return p->n != 0;
        return def;
    }
    std::string AsStr() const { return type == STR ? s : (type == NUM ? NumToStr(n) : (type == BOOL ? (b ? "true" : "false") : "")); }
    double AsNum() const { return type == NUM ? n : (type == BOOL ? (b ? 1 : 0) : 0); }
    bool AsBool() const { return type == BOOL ? b : (type == NUM ? n != 0 : false); }

    void Set(const std::string& k, Json v) {
        if (type != OBJ) { type = OBJ; }
        for (auto& kv : o) if (kv.first == k) { kv.second = std::move(v); return; }
        o.emplace_back(k, std::move(v));
    }
    void SetS(const std::string& k, const std::string& v) { Set(k, Json::S(v)); }
    void SetN(const std::string& k, double v) { Set(k, Json::N(v)); }
    void SetB(const std::string& k, bool v) { Set(k, Json::B(v)); }
    void Erase(const std::string& k) {
        if (type != OBJ) return;
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (it->first == k) { o.erase(it); return; }
        }
    }
    void Push(Json v) { if (type != ARR) type = ARR; a.push_back(std::move(v)); }

    static std::string NumToStr(double v) {
        if (std::isnan(v) || std::isinf(v)) return "0";
        if (v == (long long)v && std::fabs(v) < 1e15) {
            char buf[32]; snprintf(buf, sizeof buf, "%lld", (long long)v); return buf;
        }
        char buf[40]; snprintf(buf, sizeof buf, "%.10g", v); return buf;
    }

    static void Escape(const std::string& in, std::string& out) {
        out.push_back('"');
        for (size_t i = 0; i < in.size(); ++i) {
            unsigned char c = (unsigned char)in[i];
            if (c == 0xE2 && i + 2 < in.size() && (unsigned char)in[i + 1] == 0x80) {
                unsigned char c2 = (unsigned char)in[i + 2];
                if (c2 == 0xA8) { out += "\\u2028"; i += 2; continue; }
                if (c2 == 0xA9) { out += "\\u2029"; i += 2; continue; }
            }
            switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); out += b; }
                else out.push_back((char)c);
            }
        }
        out.push_back('"');
    }

    void DumpTo(std::string& out) const {
        switch (type) {
        case NUL: out += "null"; break;
        case BOOL: out += b ? "true" : "false"; break;
        case NUM: out += NumToStr(n); break;
        case STR: Escape(s, out); break;
        case ARR: {
            out.push_back('[');
            for (size_t i = 0; i < a.size(); ++i) { if (i) out.push_back(','); a[i].DumpTo(out); }
            out.push_back(']');
            break;
        }
        case OBJ: {
            out.push_back('{');
            for (size_t i = 0; i < o.size(); ++i) {
                if (i) out.push_back(',');
                Escape(o[i].first, out);
                out.push_back(':');
                o[i].second.DumpTo(out);
            }
            out.push_back('}');
            break;
        }
        }
    }
    std::string Dump() const { std::string out; DumpTo(out); return out; }

    // ---------------- 解析 ----------------
    struct P {
        const char* p; const char* end; bool ok = true;
        void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }
        bool lit(const char* w) {
            size_t n = strlen(w);
            if ((size_t)(end - p) < n) return false;
            if (strncmp(p, w, n) != 0) return false;
            p += n; return true;
        }
    };

    static void AppendUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out.push_back((char)cp);
        else if (cp < 0x800) { out.push_back((char)(0xC0 | (cp >> 6))); out.push_back((char)(0x80 | (cp & 0x3F))); }
        else if (cp < 0x10000) {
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

    static unsigned Hex4(const char*& p, const char* end) {
        unsigned v = 0;
        for (int i = 0; i < 4 && p < end; ++i, ++p) {
            char c = *p; v <<= 4;
            if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
            else return v;
        }
        return v;
    }

    static bool ParseString(P& st, std::string& out) {
        if (st.p >= st.end || *st.p != '"') return false;
        ++st.p;
        while (st.p < st.end) {
            char c = *st.p++;
            if (c == '"') return true;
            if (c != '\\') { out.push_back(c); continue; }
            if (st.p >= st.end) return false;
            char e = *st.p++;
            switch (e) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                unsigned cp = Hex4(st.p, st.end);
                if (cp >= 0xD800 && cp <= 0xDBFF && st.end - st.p >= 6 && st.p[0] == '\\' && st.p[1] == 'u') {
                    const char* q = st.p + 2;
                    unsigned lo = Hex4(q, st.end);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        st.p = q;
                    }
                }
                AppendUtf8(out, cp);
                break;
            }
            default: out.push_back(e);
            }
        }
        return false;
    }

    static Json ParseValue(P& st, int depth = 0) {
        Json j;
        if (depth > 64) { st.ok = false; return j; }
        st.ws();
        if (st.p >= st.end) { st.ok = false; return j; }
        char c = *st.p;
        if (c == '{') {
            ++st.p; j.type = OBJ; st.ws();
            if (st.p < st.end && *st.p == '}') { ++st.p; return j; }
            while (st.p < st.end) {
                st.ws();
                std::string key;
                if (!ParseString(st, key)) { st.ok = false; return j; }
                st.ws();
                if (st.p >= st.end || *st.p != ':') { st.ok = false; return j; }
                ++st.p;
                Json v = ParseValue(st, depth + 1);
                if (!st.ok) return j;
                j.Set(key, std::move(v));
                st.ws();
                if (st.p < st.end && *st.p == ',') { ++st.p; continue; }
                if (st.p < st.end && *st.p == '}') { ++st.p; return j; }
                st.ok = false; return j;
            }
            st.ok = false; return j;
        }
        if (c == '[') {
            ++st.p; j.type = ARR; st.ws();
            if (st.p < st.end && *st.p == ']') { ++st.p; return j; }
            while (st.p < st.end) {
                Json v = ParseValue(st, depth + 1);
                if (!st.ok) return j;
                j.a.push_back(std::move(v));
                st.ws();
                if (st.p < st.end && *st.p == ',') { ++st.p; continue; }
                if (st.p < st.end && *st.p == ']') { ++st.p; return j; }
                st.ok = false; return j;
            }
            st.ok = false; return j;
        }
        if (c == '"') { j.type = STR; if (!ParseString(st, j.s)) st.ok = false; return j; }
        if (st.lit("true")) { j.type = BOOL; j.b = true; return j; }
        if (st.lit("false")) { j.type = BOOL; j.b = false; return j; }
        if (st.lit("null")) { j.type = NUL; return j; }
        // 严格 RFC 8259 数字语法校验
        const char* s0 = st.p;
        if (st.p < st.end && *st.p == '-') ++st.p;
        if (st.p >= st.end || *st.p < '0' || *st.p > '9') { st.ok = false; return j; }
        if (*st.p == '0') {
            ++st.p;
            if (st.p < st.end && *st.p >= '0' && *st.p <= '9') { st.ok = false; return j; }
        } else {
            while (st.p < st.end && *st.p >= '0' && *st.p <= '9') ++st.p;
        }
        bool isFloat = false;
        if (st.p < st.end && *st.p == '.') {
            isFloat = true;
            ++st.p;
            if (st.p >= st.end || *st.p < '0' || *st.p > '9') { st.ok = false; return j; }
            while (st.p < st.end && *st.p >= '0' && *st.p <= '9') ++st.p;
        }
        if (st.p < st.end && (*st.p == 'e' || *st.p == 'E')) {
            isFloat = true;
            ++st.p;
            if (st.p < st.end && (*st.p == '+' || *st.p == '-')) ++st.p;
            if (st.p >= st.end || *st.p < '0' || *st.p > '9') { st.ok = false; return j; }
            while (st.p < st.end && *st.p >= '0' && *st.p <= '9') ++st.p;
        }
        std::string tok(s0, st.p);
        char* endd = nullptr;
        errno = 0;
        double dv = strtod(tok.c_str(), &endd);
        if (!endd || *endd != '\0' || std::isnan(dv) || std::isinf(dv)) { st.ok = false; return j; }
        j.type = NUM;
        j.n = dv;
        // 超过 2^53 的整数保留原文，避免 uid / wtId 精度丢失
        if (!isFloat) {
            errno = 0; char* endp = nullptr;
            long long v = strtoll(tok.c_str(), &endp, 10);
            if (errno == ERANGE || v > 9007199254740991LL || v < -9007199254740991LL) {
                j.type = STR; j.s = tok; j.n = 0;
            }
        }
        return j;
    }

    static Json Parse(const std::string& text, bool* okOut = nullptr) {
        const char* b = text.data();
        const char* e = text.data() + text.size();
        // 自动剥离 UTF-8 BOM
        if ((size_t)(e - b) >= 3 && (unsigned char)b[0] == 0xEF &&
            (unsigned char)b[1] == 0xBB && (unsigned char)b[2] == 0xBF) {
            b += 3;
        }
        auto isWs = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r'; };
        while (b < e && isWs(*b)) ++b;
        while (e > b && isWs(e[-1])) --e;

        auto tryParseRange = [](const char* p0, const char* p1, bool& ok) -> Json {
            P st; st.p = p0; st.end = p1;
            Json j = ParseValue(st);
            if (st.ok) {
                st.ws();
                if (st.p != st.end) st.ok = false;
            }
            ok = st.ok;
            return j;
        };

        bool ok = false;
        Json j = tryParseRange(b, e, ok);
        if (!ok && b < e && *b != '{' && *b != '[') {
            // 自动识别并剥离 JSONP 外壳：callback(...) / window.cb({...}); / /**/cb([...])
            const char* p = b;
            while (p + 3 < e && p[0] == '/' && p[1] == '*') {
                const char* cend = p + 2;
                while (cend + 1 < e && !(cend[0] == '*' && cend[1] == '/')) ++cend;
                if (cend + 1 >= e) break;
                p = cend + 2;
                while (p < e && isWs(*p)) ++p;
            }
            const char* idStart = p;
            while (p < e) {
                unsigned char ch = (unsigned char)*p;
                if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                    (ch >= '0' && ch <= '9') || ch == '_' || ch == '$' || ch == '.') {
                    ++p;
                } else break;
            }
            while (p < e && isWs(*p)) ++p;
            if (p > idStart && p < e && *p == '(') {
                const char* innerStart = p + 1;
                const char* innerEnd = e;
                while (innerEnd > innerStart && (isWs(innerEnd[-1]) || innerEnd[-1] == ';')) --innerEnd;
                if (innerEnd > innerStart && innerEnd[-1] == ')') {
                    --innerEnd;
                    while (innerStart < innerEnd && isWs(*innerStart)) ++innerStart;
                    while (innerEnd > innerStart && isWs(innerEnd[-1])) --innerEnd;
                    if (innerStart < innerEnd && (*innerStart == '{' || *innerStart == '[')) {
                        j = tryParseRange(innerStart, innerEnd, ok);
                    }
                }
            }
        }
        if (okOut) *okOut = ok;
        return j;
    }
};

} // namespace cc
