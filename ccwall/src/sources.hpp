#pragma once
#include <windows.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "json.hpp"
#include "net.hpp"
#include "source_device.hpp"
#include "util.hpp"

namespace cc {

inline std::string SafeSlug(const std::string& raw, const std::string& fallback = "custom") {
    std::string out;
    for (unsigned char c : raw) {
        if (isalnum(c) || c == '-' || c == '_') out.push_back((char)tolower(c));
        else if (c == ' ') out.push_back('-');
    }
    while (!out.empty() && (out.front() == '-' || out.front() == '_')) out.erase(out.begin());
    while (!out.empty() && (out.back() == '-' || out.back() == '_')) out.pop_back();
    if (out.size() > 48) out.resize(48);
    return out.empty() ? fallback : out;
}

inline bool IsHttpsUrl(const std::string& u) {
    std::string lu = Lower(Trim(u));
    return StartsWith(lu, "https://") && lu.size() > 8;
}

inline bool IsSafeHttpUrl(const std::string& u) {
    std::string lu = Lower(Trim(u));
    return StartsWith(lu, "https://") || StartsWith(lu, "http://");
}

inline bool IsForbiddenHeaderName(const std::string& name) {
    std::string ln = Lower(Trim(name));
    return ln == "host" || ln == "content-length" || ln == "transfer-encoding";
}

inline bool IsSafeLocalSourceFolder(const std::string& dir) {
    std::string d = Trim(dir);
    if (d.size() < 3) return false;
    if (d.find("..") != std::string::npos) return false;
    std::string ld = Lower(ReplaceAll(d, "/", "\\"));
    while (ld.size() > 3 && ld.back() == '\\') ld.pop_back();
    if (ld.size() == 2 && ld[1] == ':') return false;
    if (ld.size() == 3 && ld[1] == ':' && ld[2] == '\\') return false;
    const char* blocked[] = {
        ":\\windows", ":\\program files", ":\\program files (x86)",
        ":\\programdata", ":\\$recycle.bin", ":\\system volume information"
    };
    for (auto b : blocked) {
        if (ld.find(b) != std::string::npos) return false;
    }
    DWORD attr = GetFileAttributesW(W(d).c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

inline std::string GuessMediaExt(const std::string& url, const std::string& ct) {
    std::string lct = Lower(ct);
    if (lct.find("video/mp4") != std::string::npos) return ".mp4";
    if (lct.find("video/webm") != std::string::npos) return ".webm";
    if (lct.find("video/quicktime") != std::string::npos) return ".mov";
    if (lct.find("video/x-matroska") != std::string::npos) return ".mkv";
    if (lct.find("video/x-msvideo") != std::string::npos) return ".avi";
    if (lct.find("video/x-m4v") != std::string::npos) return ".m4v";
    if (lct.find("image/png") != std::string::npos) return ".png";
    if (lct.find("image/webp") != std::string::npos) return ".webp";
    if (lct.find("image/gif") != std::string::npos) return ".gif";
    if (lct.find("image/bmp") != std::string::npos) return ".bmp";
    if (lct.find("image/jpeg") != std::string::npos || lct.find("image/jpg") != std::string::npos) return ".jpg";
    const auto lu = Lower(url.substr(0, url.find_first_of("?#")));
    for (const char* ext : {".mp4", ".webm", ".mkv", ".mov", ".avi", ".m4v", ".png", ".webp", ".gif", ".bmp", ".jpeg", ".jpg"}) {
        if (EndsWith(lu, ext)) return ext;
    }
    return ".jpg";
}

inline std::string SniffImageMime(const std::string& bytes, const std::string& url) {
    if (bytes.size() >= 4) {
        const unsigned char* b = (const unsigned char*)bytes.data();
        if (b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) return "image/jpeg";
        if (b[0] == 0x89 && b[1] == 0x50 && b[2] == 0x4E && b[3] == 0x47) return "image/png";
        if (b[0] == 0x47 && b[1] == 0x49 && b[2] == 0x46 && b[3] == 0x38) return "image/gif";
        if (bytes.size() >= 12 && memcmp(b, "RIFF", 4) == 0 && memcmp(b + 8, "WEBP", 4) == 0) return "image/webp";
        if (b[0] == 0x42 && b[1] == 0x4D) return "image/bmp";
    }
    std::string lu = Lower(url);
    size_t q = lu.find('?');
    if (q != std::string::npos) lu.resize(q);
    if (EndsWith(lu, ".png")) return "image/png";
    if (EndsWith(lu, ".webp")) return "image/webp";
    if (EndsWith(lu, ".gif")) return "image/gif";
    if (EndsWith(lu, ".svg")) return "image/svg+xml";
    if (EndsWith(lu, ".bmp")) return "image/bmp";
    return "image/jpeg";
}

// ------------------------------------------------------------------ DPAPI Source Credentials Vault
// Stored strictly in %LOCALAPPDATA%\CrawlWallpaper\source_creds.json, isolated from sources\<id>.json.
// Never logged, never exported, never sent to WebView frontend.

inline std::mutex& SourceCredsMutex() {
    static std::mutex m;
    return m;
}

inline std::string SourceBase64Encode(const unsigned char* data, size_t len) {
    static const char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        unsigned v = (unsigned)data[i] << 16;
        if (i + 1 < len) v |= (unsigned)data[i + 1] << 8;
        if (i + 2 < len) v |= (unsigned)data[i + 2];
        out.push_back(kTbl[(v >> 18) & 63]);
        out.push_back(kTbl[(v >> 12) & 63]);
        out.push_back(i + 1 < len ? kTbl[(v >> 6) & 63] : '=');
        out.push_back(i + 2 < len ? kTbl[v & 63] : '=');
    }
    return out;
}

inline bool SourceBase64Decode(const std::string& in, std::vector<unsigned char>& out) {
    out.clear();
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (isspace(c)) continue;
        if (c == '=') break;
        int d = -1;
        if (c >= 'A' && c <= 'Z') d = c - 'A';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
        else if (c >= '0' && c <= '9') d = c - '0' + 52;
        else if (c == '+') d = 62;
        else if (c == '/') d = 63;
        else return false;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0) {
            out.push_back((unsigned char)((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return true;
}

inline std::string DpapiEncryptField(const std::string& plain) {
    if (plain.empty()) return "";
    DATA_BLOB in{};
    in.pbData = (BYTE*)plain.data();
    in.cbData = (DWORD)plain.size();
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"ccwall-source-cred", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return "";
    }
    std::string b64 = SourceBase64Encode(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return b64;
}

inline std::string DpapiDecryptField(const std::string& b64) {
    if (b64.empty()) return "";
    std::vector<unsigned char> raw;
    if (!SourceBase64Decode(b64, raw) || raw.empty()) return "";
    DATA_BLOB in{};
    in.pbData = raw.data();
    in.cbData = (DWORD)raw.size();
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return "";
    }
    std::string plain((const char*)out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return plain;
}

inline std::string SourceCredsFilePath() {
    return JoinPath(AppDataDir(), "source_creds.json");
}

inline bool ReadSourceStore(Json& store) {
    store = Json::Obj();
    const auto path = W(SourceCredsFilePath());
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
    }
    std::string raw;
    if (!ReadFile(SourceCredsFilePath(), raw)) return false;
    bool ok = false;
    auto parsed = Json::Parse(raw, &ok);
    if (!ok || !parsed.isObj()) return false;
    store = std::move(parsed);
    return true;
}

inline bool SaveSourceCredsStoreLocked(const Json& store) {
    EnsureDir(AppDataDir());
    std::string p = SourceCredsFilePath();
    std::string tmp = p + ".tmp";
    if (!WriteFile(tmp, store.Dump())) return false;
    return MoveFileExW(W(tmp).c_str(), W(p).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

inline bool HasSourceCreds(const std::string& sourceId) {
    std::lock_guard<std::mutex> g(SourceCredsMutex());
    Json st;
    if (!ReadSourceStore(st)) return {};
    const Json* entry = st.Get(sourceId);
    if (!entry || !entry->isObj() || entry->o.empty()) return false;
    for (const auto& kv : entry->o) {
        if (!kv.second.AsStr().empty()) return true;
    }
    return false;
}

inline std::map<std::string, std::string> LoadSourceCredsMap(const std::string& sourceId) {
    std::map<std::string, std::string> out;
    std::lock_guard<std::mutex> g(SourceCredsMutex());
    Json st;
    if (!ReadSourceStore(st)) return {};
    const Json* entry = st.Get(sourceId);
    if (!entry || !entry->isObj()) return out;
    for (const auto& kv : entry->o) {
        std::string plain = DpapiDecryptField(kv.second.AsStr());
        if (!plain.empty()) out[kv.first] = plain;
    }
    return out;
}

inline bool SaveSourceCredsMap(const std::string& sourceId, const std::map<std::string, std::string>& fields) {
    std::lock_guard<std::mutex> g(SourceCredsMutex());
    Json st;
    if (!ReadSourceStore(st)) return {};
    Json entry = Json::Obj();
    for (const auto& kv : fields) {
        std::string v = Trim(kv.second);
        if (v.empty()) continue;
        std::string enc = DpapiEncryptField(v);
        if (enc.empty()) return false;
        entry.SetS(kv.first, enc);
    }
    if (entry.o.empty()) st.Erase(sourceId);
    else st.Set(sourceId, entry);
    return SaveSourceCredsStoreLocked(st);
}

inline bool ClearSourceCreds(const std::string& sourceId, const std::string& device = {}) {
    std::lock_guard<std::mutex> g(SourceCredsMutex());
    Json st;
    if (!ReadSourceStore(st)) return {};
    if (!device.empty()) st.Erase(device);
    st.Erase(sourceId);
    return SaveSourceCredsStoreLocked(st);
}

// ------------------------------------------------------------------ Strict ccwall-source/v1 Validator

// Device credentials have a namespace that cannot be a user-authored source slug.
// They are never available to the arbitrary header or URL template expansion below.
inline bool HasDeviceLogin(const Json& src) {
    const auto* account = src.Get("account");
    return account && account->Get("device");
}
inline std::string DeviceKey(const std::string& id) { return "@device:" + id; }
inline std::string DeviceBinding(const Json& src) {
    if (!ValidDeviceSource(src)) return {};
    return src.Str("endpoint") + "\n" + src.Get("account")->Get("device")->Dump();
}
inline std::string DeviceAccessFor(const Json& src, const std::string& url) {
    UrlParts origin;
    if (!source_device::Config(src,origin) || !source_device::Same(origin,url)) return {};
    auto fields=LoadSourceCredsMap(DeviceKey(src.Str("id")));
    if (fields["binding"] != DeviceBinding(src) || !source_device::Access(fields["bearer"])) return {};
    return fields["bearer"];
}

// Only the native credential store may set authentication for device sources.
// Repeat the check after template expansion, including item-specific detail fields.
inline bool ValidDeviceHeader(const std::string& key, const std::string& value) {
    const std::string name = Lower(key);
    if (name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_~|`")!=std::string::npos ||
        IsForbiddenHeaderName(key) || name=="authorization" || name=="proxy-authorization" || name=="cookie") return false;
    return std::none_of(value.begin(),value.end(),[](unsigned char c){return c<32 || c==127;});
}
inline bool ValidDeviceHeaders(const Json* group) {
    if (!group) return true;
    if (!group->isObj()) return false;
    for (const auto& kv:group->o) if (!ValidDeviceHeader(kv.first,kv.second.AsStr())) return false;
    return true;
}
inline bool FinishDeviceHeaders(const Json& src, const std::string& url, Headers& headers) {
    if (!HasDeviceLogin(src)) return true;
    for (const auto& h:headers) if (!ValidDeviceHeader(h.first,h.second)) return false;
    const auto token=DeviceAccessFor(src,url);
    if (!token.empty()) headers.emplace_back("Authorization","Bearer "+token);
    return true;
}

inline bool IsSourceAccountPath(const Json& path) {
    const auto& s = path.s;
    return path.isStr() && !s.empty() && s.size() <= 128 && s.front() != '.' && s.back() != '.' &&
           s.find("..") == std::string::npos &&
           std::none_of(s.begin(), s.end(), [](unsigned char c){ return c <= 32 || c == 127; });
}

inline bool ValidateCustomSource(const Json& obj, std::string& errOut) {
    if (!obj.isObj()) {
        errOut = "壁纸源配置必须是 JSON 对象";
        return false;
    }
    if (obj.Str("schema", "") != "ccwall-source/v1") {
        errOut = "schema 必须为 ccwall-source/v1";
        return false;
    }
    std::string type = Lower(obj.Str("type", "json_api"));
    if (type != "json_api" && type != "json_feed" && type != "local_folder" &&
        type != "html_site" && type != "html" && type != "feed") {
        errOut = "type 必须是 json_api、json_feed、html、feed、local_folder 或 html_site";
        return false;
    }
    if (type == "html_site") {
        std::string site = Lower(Trim(obj.Str("site", "")));
        if (site != "motionbgs" && site != "wallpaperscraft" && site != "netbian" && site != "zzzmh" &&
            site != "wallspic" && site != "cosine" && site != "peoo" && site != "shanhutech" &&
            site != "izuiyou" && site != "luvbree") {
            errOut = "html_site 的 site 必须是 motionbgs、wallpaperscraft、netbian、zzzmh、wallspic、cosine、peoo、shanhutech、izuiyou 或 luvbree";
            return false;
        }
    } else if (type == "local_folder") {
        if (!IsSafeLocalSourceFolder(obj.Str("folder", ""))) {
            errOut = "folder 目录无效、不存在或位于受保护系统路径";
            return false;
        }
    } else {
        std::string ep = Trim(obj.Str("endpoint", ""));
        if (!IsHttpsUrl(ep)) {
            errOut = "endpoint 必须以 https:// 开头";
            return false;
        }
    }

    const char* headerGroups[] = {"headers", "listHeaders", "detailHeaders", "downloadHeaders"};
    for (const char* hg : headerGroups) {
        if (const Json* hdrs = obj.Get(hg)) {
            if (!hdrs->isObj()) {
                errOut = std::string(hg) + " 必须是对象";
                return false;
            }
            if (HasDeviceLogin(obj) && !ValidDeviceHeaders(hdrs)) {
                errOut = std::string(hg) + " 含无效请求头，设备授权源不能手动指定身份凭证";
                return false;
            }
            for (const auto& kv : hdrs->o) {
                if (IsForbiddenHeaderName(kv.first)) {
                    errOut = std::string(hg) + " 不允许覆盖 " + kv.first;
                    return false;
                }
            }
        }
    }
    if (const Json* det = obj.Get("detail")) {
        if (!det->isObj()) {
            errOut = "detail 必须是对象";
            return false;
        }
        if (HasDeviceLogin(obj) && !ValidDeviceHeaders(det->Get("headers"))) {
            errOut = "设备授权源的 detail.headers 不能包含手动身份凭证或无效请求头";
            return false;
        }
        std::string dtpl = Trim(det->Str("template", ""));
        if (!dtpl.empty() && !IsHttpsUrl(dtpl)) {
            errOut = "detail.template 必须以 https:// 开头";
            return false;
        }
    }

    if (const Json* account = obj.Get("account")) {
        if (!account->isObj()) {
            errOut = "account 必须是对象";
            return false;
        }
        if (account->Get("device") && (!ValidDeviceSource(obj) ||
                (obj.Get("auth") && Lower(obj.Get("auth")->Str("type","none"))!="none"))) {
            errOut = "设备授权仅支持同源 HTTPS 的 JSON 源，不能与手动凭证混用";
            return false;
        }
        if (account->Get("device") && !ValidDeviceHeader("content-type",obj.Str("contentType"))) {
            errOut = "设备授权源的 contentType 含无效字符";
            return false;
        }
        if (auto* req = account->Get("loginRequired"); req && req->type != Json::BOOL) {
            errOut = "account.loginRequired 必须为布尔值"; return false;
        }
        if (account->Get("statusUrl")) {
            const auto url=account->Str("statusUrl");
            const auto lower=Lower(url);
            UrlParts origin;
            if (!source_device::Config(obj,origin) || !source_device::Same(origin,url) ||
                url.find_first_of("{}")!=std::string::npos || lower.find("%7b")!=std::string::npos ||
                lower.find("%7d")!=std::string::npos || account->Get("headers") ||
                account->Get("statusHeaders") || obj.Get("statusHeaders") ||
                (!account->Get("memberPath") && !account->Get("remainingPath"))) {
                errOut = "account.statusUrl 需要同源 HTTPS 固定地址、设备授权和会员或剩余次数字段，不能自定义查询头";
                return false;
            }
        }
        for (const char* path : {"remainingPath", "limitPath", "memberPath"}) {
            const Json* value = account->Get(path);
            if (!value) continue;
            if ((type != "json_api" && type != "json_feed") || !IsSourceAccountPath(*value)) {
                errOut = std::string("account.") + path + " 只支持 JSON 列表源，须为 1–128 字节的点分路径";
                return false;
            }
        }
    }

    if (const Json* auth = obj.Get("auth")) {
        if (!auth->isObj()) {
            errOut = "auth 必须是对象";
            return false;
        }
        std::string at = Lower(auth->Str("type", "none"));
        if (at != "none" && at != "cookie" && at != "token" && at != "header") {
            errOut = "auth.type 必须是 none、cookie、token 或 header";
            return false;
        }
        if (at != "none") {
            const Json* fields = auth->Get("fields");
            if (!fields || !fields->isArr() || fields->a.empty()) {
                errOut = "auth.fields 不能为空数组";
                return false;
            }
            for (size_t i = 0; i < fields->a.size(); ++i) {
                const Json& f = fields->a[i];
                if (!f.isObj() || Trim(f.Str("key", "")).empty()) {
                    errOut = "auth.fields[" + std::to_string(i) + "] 缺少 key";
                    return false;
                }
                if (Trim(f.Str("label", "")).empty()) {
                    errOut = "auth.fields[" + std::to_string(i) + "] 缺少 label";
                    return false;
                }
                std::string hu = Trim(f.Str("help_url", ""));
                if (!hu.empty() && !IsHttpsUrl(hu)) {
                    errOut = "auth.fields[" + std::to_string(i) + "].help_url 必须以 https:// 开头";
                    return false;
                }
            }
            const Json* inj = auth->Get("inject");
            if (!inj || !inj->isObj()) {
                errOut = "auth.inject 不能为空";
                return false;
            }
            std::string where = Lower(inj->Str("where", ""));
            if (where != "header" && where != "query" && where != "cookie") {
                errOut = "auth.inject.where 必须是 header、query 或 cookie";
                return false;
            }
            std::string iname = Trim(inj->Str("name", ""));
            if (where != "cookie" && iname.empty()) {
                errOut = "auth.inject.name 不能为空";
                return false;
            }
            if (where == "header" && IsForbiddenHeaderName(iname)) {
                errOut = "auth.inject.name 不允许覆盖 " + iname;
                return false;
            }
        }
    }

    if (const Json* cats = obj.Get("categories")) {
        if (!cats->isArr()) {
            errOut = "categories 必须是数组";
            return false;
        }
        for (size_t i = 0; i < cats->a.size(); ++i) {
            const Json& c = cats->a[i];
            if (!c.isObj() || Trim(c.Str("id", "")).empty()) {
                errOut = "categories[" + std::to_string(i) + "] 缺少 id";
                return false;
            }
            if (Trim(c.Str("label", "")).empty()) {
                errOut = "categories[" + std::to_string(i) + "] 缺少 label";
                return false;
            }
            if (const Json* p = c.Get("params"); p && !p->isObj()) {
                errOut = "categories[" + std::to_string(i) + "].params 必须是对象";
                return false;
            }
        }
    }

    if (const Json* flts = obj.Get("filters")) {
        if (!flts->isArr()) {
            errOut = "filters 必须是数组";
            return false;
        }
        for (size_t i = 0; i < flts->a.size(); ++i) {
            const Json& f = flts->a[i];
            if (!f.isObj() || Trim(f.Str("key", "")).empty()) {
                errOut = "filters[" + std::to_string(i) + "] 缺少 key";
                return false;
            }
            if (Trim(f.Str("label", "")).empty()) {
                errOut = "filters[" + std::to_string(i) + "] 缺少 label";
                return false;
            }
            std::string ft = Lower(f.Str("type", "select"));
            if (ft != "select" && ft != "toggle") {
                errOut = "filters[" + std::to_string(i) + "].type 必须是 select 或 toggle";
                return false;
            }
            if (ft == "select") {
                const Json* opts = f.Get("options");
                if (!opts || !opts->isArr() || opts->a.empty()) {
                    errOut = "filters[" + std::to_string(i) + "].options 不能为空";
                    return false;
                }
            }
        }
    }

    if (const Json* srch = obj.Get("search")) {
        if (!srch->isObj()) {
            errOut = "search 必须是对象";
            return false;
        }
    }

    return true;
}

inline const Json* JsonAtPath(const Json& root, const std::string& path) {
    std::string p = Trim(path);
    if (p.empty() || p == ".") return &root;
    const Json* cur = &root;
    for (const auto& seg : Split(p, '.')) {
        if (seg.empty()) continue;
        if (!cur) return nullptr;
        if (cur->isObj()) {
            cur = cur->Get(seg);
        } else if (cur->isArr()) {
            bool allDig = !seg.empty();
            for (unsigned char c : seg) if (!isdigit(c)) { allDig = false; break; }
            if (!allDig) return nullptr;
            size_t idx = (size_t)strtoull(seg.c_str(), nullptr, 10);
            if (idx >= cur->a.size()) return nullptr;
            cur = &cur->a[idx];
        } else {
            return nullptr;
        }
    }
    return cur;
}

// Extract only explicit, typed fields from a same-origin HTTPS response.
inline Json ReadSourceAccount(const Json& src, const Json& root,
                              const std::string& requested, const std::string& resolved) {
    Json result = Json::Obj();
    const Json* account = src.Get("account");
    if (!account || !account->isObj()) return result;
    const auto type = Lower(src.Str("type", "json_api"));
    if (type != "json_api" && type != "json_feed") return result;
    UrlParts origin;
    if (!CrackUrl(Trim(src.Str("endpoint")), origin) || !origin.secure || origin.host.empty()) return result;
    for (auto url : {&requested, &resolved}) {
        UrlParts actual;
        if (!CrackUrl(*url, actual) || !actual.secure || actual.port != origin.port ||
            _wcsicmp(origin.host.c_str(), actual.host.c_str()) != 0) return result;
    }
    auto field = [&](const char* key) -> const Json* {
        const Json* path = account->Get(key);
        return path && IsSourceAccountPath(*path) ? JsonAtPath(root, path->s) : nullptr;
    };
    for (const char* key : {"remaining", "limit"}) {
        const auto path = std::string(key) + "Path";
        const Json* v = field(path.c_str());
        if (v && v->type == Json::NUM && v->n >= 0 && v->n <= 2147483647 && v->n == std::floor(v->n))
            result.SetN(key, v->n);
    }
    if (const Json* v = field("memberPath"); v && v->type == Json::BOOL) result.SetB("member", v->b);
    return result;
}

namespace source_device {
// Keep the raw response native and restrict the status channel to declared fields.
template<class Get>
bool ReadStatus(const Json& src,const Cancel& cancelled,Json& info,bool& authFailed,Get get) {
    info=Json::Obj();
    authFailed=false;
    const auto stopped=[&]{return cancelled && cancelled();};
    const auto* account=src.Get("account");
    std::string error;
    if (stopped() || !account || !account->Get("statusUrl") || !src.Bool("enabled",true) ||
        !ValidateCustomSource(src,error)) return false;
    const auto url=account->Str("statusUrl");
    const auto bearer=DeviceAccessFor(src,url);
    if (stopped()) return false;
    if (bearer.empty() && account->Bool("loginRequired")) {
        authFailed=true;
        return false;
    }
    auto r=get(url,bearer,cancelled);
    if (stopped()) return false;
    authFailed=(r.status==401 || r.status==403);
    Json root;
    if (!r.ok || r.status!=200 || !Response(r,root) || root.Get("error")) return false;
    auto fields=ReadSourceAccount(src,root,url,r.finalUrl);
    if ((!fields.Get("member") && !fields.Get("remaining")) || stopped()) return false;
    info=std::move(fields);
    return true;
}
} // namespace source_device

inline bool FetchSourceStatus(const Json& src,const source_device::Cancel& cancelled,
                              Json& info,bool& authFailed) {
    return source_device::ReadStatus(src,cancelled,info,authFailed,
        [](const std::string& url,const std::string& bearer,const source_device::Cancel& stop) {
            return source_device::SecureRequest(url,nullptr,bearer,stop);
        });
}

inline std::string FmtBytesText(double bytes) {
    if (bytes <= 0) return "";
    char b[64];
    if (bytes >= 1073741824.0) snprintf(b, sizeof b, "%.2f GB", bytes / 1073741824.0);
    else if (bytes >= 1048576.0) snprintf(b, sizeof b, "%.1f MB", bytes / 1048576.0);
    else if (bytes >= 1024.0) snprintf(b, sizeof b, "%.0f KB", bytes / 1024.0);
    else snprintf(b, sizeof b, "%.0f B", bytes);
    return b;
}

inline constexpr const char* kSourceUA =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";

inline void AppendQueryParam(std::string& url, const std::string& key, const std::string& val) {
    if (key.empty()) return;
    url += (url.find('?') == std::string::npos) ? "?" : "&";
    url += UrlEncode(key) + "=" + UrlEncode(val);
}

inline void ApplySourceAuthAndHeaders(const Json& src, std::string& url, Headers& hdrs) {
    bool hasUA = false;
    std::string cookieAccum;
    if (const Json* hobj = src.Get("headers"); hobj && hobj->isObj()) {
        for (const auto& kv : hobj->o) {
            if (IsForbiddenHeaderName(kv.first)) continue;
            std::string lk = Lower(kv.first);
            if (lk == "user-agent") hasUA = true;
            if (lk == "cookie") {
                if (!cookieAccum.empty()) cookieAccum += "; ";
                cookieAccum += kv.second.AsStr();
            } else {
                hdrs.emplace_back(kv.first, kv.second.AsStr());
            }
        }
    }
    if (!hasUA) hdrs.emplace_back("User-Agent", kSourceUA);

    if (const Json* auth = src.Get("auth"); !HasDeviceLogin(src) && auth && auth->isObj() && Lower(auth->Str("type", "none")) != "none") {
        std::string sid = src.Str("id", "");
        auto creds = LoadSourceCredsMap(sid);
        const Json* inj = auth->Get("inject");
        if (!creds.empty() && inj && inj->isObj()) {
            std::string where = Lower(inj->Str("where", ""));
            std::string name = Trim(inj->Str("name", ""));
            std::string tpl = inj->Str("template", "");
            if (tpl.empty()) {
                if (const Json* flds = auth->Get("fields"); flds && flds->isArr() && !flds->a.empty()) {
                    tpl = "{" + flds->a[0].Str("key", "") + "}";
                }
            }
            bool anySubstituted = false;
            std::string rendered = tpl;
            for (const auto& kv : creds) {
                std::string ph = "{" + kv.first + "}";
                if (rendered.find(ph) != std::string::npos) {
                    rendered = ReplaceAll(rendered, ph, kv.second);
                    anySubstituted = true;
                }
            }
            if (anySubstituted && !rendered.empty()) {
                if (where == "header" && !name.empty() && !IsForbiddenHeaderName(name)) {
                    if (Lower(name) == "cookie") {
                        if (!cookieAccum.empty()) cookieAccum += "; ";
                        cookieAccum += rendered;
                    } else {
                        hdrs.emplace_back(name, rendered);
                    }
                } else if (where == "query" && !name.empty()) {
                    AppendQueryParam(url, name, rendered);
                } else if (where == "cookie") {
                    if (!cookieAccum.empty()) cookieAccum += "; ";
                    if (!name.empty() && Lower(name) != "cookie" && rendered.find('=') == std::string::npos) {
                        cookieAccum += name + "=" + rendered;
                    } else {
                        cookieAccum += rendered;
                    }
                }
            }
        }
    }
    if (!cookieAccum.empty()) {
        hdrs.emplace_back("Cookie", cookieAccum);
    }
}

inline std::string MapWallhavenChineseQuery(const std::string& raw) {
    std::string q = Trim(raw);
    if (q.empty()) return q;
    static const struct { const char* zh; const char* en; } kMap[] = {
        {"赛博朋克", "cyberpunk"}, {"赛博", "cyberpunk"}, {"樱花", "sakura"},
        {"星空", "starry sky"}, {"二次元", "anime"}, {"动漫", "anime"},
        {"风景", "landscape"}, {"自然", "nature"}, {"极简", "minimalist"},
        {"跑车", "supercar"}, {"汽车", "car"}, {"猫咪", "cat"}, {"猫", "cat"},
        {"小狗", "dog"}, {"暗黑", "dark"}, {"森林", "forest"}, {"霓虹", "neon"},
        {"日落", "sunset"}, {"夕阳", "sunset"}, {"雪山", "snow mountain"},
        {"海洋", "ocean"}, {"大海", "ocean"}, {"科幻", "sci-fi"}, {"宇宙", "space"},
        {"银河", "galaxy"}, {"夜景", "city night"}, {"城市", "city"},
        {"治愈", "cozy"}, {"游戏", "game"}, {"建筑", "architecture"},
        {"复古", "retro"}, {"国风", "chinese ink"}, {"水墨", "ink"},
        {"锦鲤", "koi"}, {"雨夜", "rain night"}, {"秋天", "autumn"}, {"冬天", "winter"}
    };
    for (const auto& kv : kMap) {
        if (q.find(kv.zh) != std::string::npos) {
            q = ReplaceAll(q, kv.zh, std::string(" ") + kv.en + " ");
        }
    }
    return Trim(q);
}

inline bool FetchWallhavenPage(int page, const std::string& q, const std::string& filter,
                               Json& outItems, int& pages, int& total, bool& hasMore, std::string& err) {
    outItems = Json::Arr();
    pages = 1; total = 0; hasMore = false;
    if (filter == "video") {
        return true;
    }
    std::string url = "https://wallhaven.cc/api/v1/search?page=" + std::to_string(std::max(1, page)) + "&purity=100";
    std::string tq = MapWallhavenChineseQuery(q);
    if (!tq.empty()) url += "&q=" + UrlEncode(tq);
    Headers h = {{"Accept", "application/json"}, {"User-Agent", kSourceUA}};
    HttpResult r = HttpGet(url, h, 15000);
    if (!r.ok || r.status >= 400) {
        err = r.status ? ("Wallhaven HTTP " + std::to_string(r.status)) : (r.err.empty() ? "Wallhaven 请求失败" : r.err);
        return false;
    }
    bool ok = false;
    Json j = Json::Parse(r.body, &ok);
    if (!ok || !j.isObj()) { err = "Wallhaven 数据解析失败"; return false; }
    const Json* data = j.Get("data");
    if (data && data->isArr()) {
        for (const auto& e : data->a) {
            if (!e.isObj()) continue;
            std::string wid = e.Str("id", "");
            std::string full = e.Str("path", "");
            if (wid.empty() || full.empty()) continue;
            const Json* thumbs = e.Get("thumbs");
            std::string thumb = thumbs ? thumbs->Str("large", thumbs->Str("original", thumbs->Str("small", full))) : full;
            double rw = e.Num("dimension_x", 0);
            double rh = e.Num("dimension_y", 0);
            double fs = e.Num("file_size", 0);
            std::string cat = Lower(Trim(e.Str("category", "")));
            std::vector<std::string> cleanTags;
            if (const Json* tagsNode = e.Get("tags"); tagsNode && tagsNode->isArr()) {
                for (const auto& tn : tagsNode->a) {
                    std::string tname = tn.isObj() ? Trim(tn.Str("name", "")) : Trim(tn.AsStr());
                    if (!tname.empty() && Lower(tname) != "general" && Lower(tname) != "wallhaven") {
                        cleanTags.push_back(tname);
                        if (cleanTags.size() >= 2) break;
                    }
                }
            }
            std::string catZh;
            if (cat == "anime") catZh = "动漫插画";
            else if (cat == "people") catZh = "人像摄影";
            std::string title;
            if (cleanTags.size() >= 2) {
                title = cleanTags[0] + " · " + cleanTags[1];
            } else if (cleanTags.size() == 1) {
                title = cleanTags[0];
            } else if (!catZh.empty()) {
                title = (rw >= 3840 ? "4K " : "精选") + catZh;
            } else {
                title = rw >= 3840 ? "4K 精选壁纸" : "超清精选壁纸";
            }
            Json it = Json::Obj();
            it.SetS("id", "wh:" + wid);
            it.SetS("provider", "wallhaven");
            it.SetS("kind", "home");
            it.SetS("typeName", catZh.empty() ? "4K 精选" : catZh);
            it.SetS("title", title);
            it.SetB("isVideo", false);
            it.SetS("thumb", thumb);
            it.SetS("preview", full);
            it.SetS("video", "");
            it.SetN("rw", rw);
            it.SetN("rh", rh);
            it.SetS("fileMb", FmtBytesText(fs));
            it.SetS("pageUrl", e.Str("url", ""));
            Json labels = Json::Arr();
            for (const auto& t : cleanTags) labels.Push(Json::S(t));
            if (labels.a.empty()) {
                if (!catZh.empty()) labels.Push(Json::S(catZh));
                if (rw >= 3840) labels.Push(Json::S("4K 超清"));
            }
            std::string res = e.Str("resolution", "");
            if (!res.empty()) labels.Push(Json::S(res));
            it.Set("labels", labels);
            outItems.Push(std::move(it));
        }
    }
    const Json* meta = j.Get("meta");
    if (meta && meta->isObj()) {
        pages = std::max(1, (int)meta->Num("last_page", 1));
        total = std::max((int)outItems.a.size(), (int)meta->Num("total", (double)outItems.a.size()));
    } else {
        pages = outItems.a.size() >= 24 ? page + 1 : page;
        total = (int)outItems.a.size();
    }
    hasMore = page < pages;
    return true;
}

inline void ScanLocalSourceRecursive(const std::string& dir, const std::string& id, const std::string& name,
                                     const std::string& filter, const std::string& lq,
                                     std::vector<Json>& all, int depth = 0) {
    if (depth > 12 || all.size() >= 500) return;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(W(JoinPath(dir, "*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (all.size() >= 500) break;
        std::string fname = U(fd.cFileName);
        if (fname == "." || fname == "..") continue;
        std::string full = JoinPath(dir, fname);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                ScanLocalSourceRecursive(full, id, name, filter, lq, all, depth + 1);
            continue;
        }
        std::string lf = Lower(fname);
        bool isVid = EndsWith(lf, ".mp4") || EndsWith(lf, ".webm") || EndsWith(lf, ".mkv") || EndsWith(lf, ".mov") || EndsWith(lf, ".avi") || EndsWith(lf, ".m4v");
        bool isImg = EndsWith(lf, ".jpg") || EndsWith(lf, ".jpeg") || EndsWith(lf, ".png") || EndsWith(lf, ".webp") || EndsWith(lf, ".bmp") || EndsWith(lf, ".gif");
        if (!isVid && !isImg) continue;
        if (filter == "video" && !isVid) continue;
        if (filter == "image" && isVid) continue;
        if (!lq.empty() && Lower(full).find(lq) == std::string::npos) continue;
        std::string base = fname;
        size_t dot = base.find_last_of('.');
        if (dot != std::string::npos) base = base.substr(0, dot);
        double fsz = (double)(((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow);
        Json it = Json::Obj();
        it.SetS("id", "src:" + id + ":" + full);
        it.SetS("provider", id);
        it.SetS("kind", "home");
        it.SetS("typeName", name);
        it.SetS("title", base);
        it.SetB("isVideo", isVid);
        it.SetS("localPath", full);
        it.SetS("thumb", "");
        it.SetS("preview", "");
        it.SetS("video", "");
        it.SetS("fileMb", FmtBytesText(fsz));
        Json labels = Json::Arr();
        labels.Push(Json::S(name));
        labels.Push(Json::S(isVid ? "本地视频" : "本地图片"));
        it.Set("labels", labels);
        all.push_back(std::move(it));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

} // namespace cc
#include "htmlsite.hpp"
#include "declarative_source.hpp"
#include "wallpaper_manifest.hpp"
namespace cc {

inline bool FetchCustomSourcePage(const Json& src, int page, const std::string& q, const std::string& filter,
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

    if (type == "local_folder") {
        std::string folder = src.Str("folder", "");
        if (!IsSafeLocalSourceFolder(folder)) {
            err = "本地壁纸源目录无效或受系统保护";
            return false;
        }
        std::vector<Json> all;
        ScanLocalSourceRecursive(folder, id, name, filter, lq, all, 0);
        const int pageSize = 24;
        total = (int)all.size();
        pages = std::max(1, (total + pageSize - 1) / pageSize);
        int start = std::max(0, (page - 1) * pageSize);
        for (int i = start; i < start + pageSize && i < total; ++i) outItems.Push(all[i]);
        hasMore = page < pages;
        return true;
    }

    if (type == "html_site") {
        return FetchHtmlSitePage(src, id, name, page, tq, catParams, filterVals, outItems, pages, total,
                                 hasMore, err);
    }

    if (manifest::Matches(src))
        return manifest::Page(src, page, lq, filter, outItems, pages, total, hasMore, err);

    return FetchDeclarativeSourcePage(src, page, q, filter, outItems, pages, total, hasMore, err,
                                      catParams, filterVals, authFailedOut, accountOut);
}

inline void ApplySourceDownloadHeaders(const Json& src, std::string& url, Headers& hdrs) {
    ApplySourceAuthAndHeaders(src, url, hdrs);
    std::string cookieAccum;
    std::map<std::string, std::string> emptyVars;
    MergeHeadersObj(src.Get("downloadHeaders"), emptyVars, hdrs, cookieAccum);
    if (!cookieAccum.empty()) {
        bool merged = false;
        for (auto& h : hdrs) {
            if (Lower(h.first) == "cookie") { h.second += "; " + cookieAccum; merged = true; break; }
        }
        if (!merged) hdrs.emplace_back("Cookie", cookieAccum);
    }
    if (src.Str("type")=="html_site" && src.Str("site")=="shanhutech" &&
        StartsWith(url,"https://cdn-hsyq-static.shanhutech.cn/bizhi/staticwp/")) {
        bool ref=false;
        for (const auto& h:hdrs) if (Lower(h.first)=="referer") ref=true;
        if (!ref) hdrs.emplace_back("Referer","https://wp-front.shanhutech.cn/");
    }
    if (!FinishDeviceHeaders(src,url,hdrs)) { hdrs.clear(); url.clear(); }
}

} // namespace cc
