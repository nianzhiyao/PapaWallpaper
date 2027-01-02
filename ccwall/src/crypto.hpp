// CNG(BCrypt) 封装：AES-CBC / AES-GCM / SHA-256 / HMAC / HKDF
#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <string>
#include <vector>
#include "util.hpp"

namespace cc {

struct AlgGuard {
    BCRYPT_ALG_HANDLE h = nullptr;
    ~AlgGuard() { if (h) BCryptCloseAlgorithmProvider(h, 0); }
};
struct KeyGuard {
    BCRYPT_KEY_HANDLE h = nullptr;
    ~KeyGuard() { if (h) BCryptDestroyKey(h); }
};

inline bool AesCbcDecrypt(const std::string& key, const std::string& iv, const std::string& ct, std::string& pt) {
    if (ct.empty() || ct.size() % 16 != 0) return false;
    AlgGuard alg;
    if (BCryptOpenAlgorithmProvider(&alg.h, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
    if (BCryptSetProperty(alg.h, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC,
                          (ULONG)sizeof(BCRYPT_CHAIN_MODE_CBC), 0) != 0) return false;
    KeyGuard k;
    if (BCryptGenerateSymmetricKey(alg.h, &k.h, nullptr, 0, (PUCHAR)key.data(), (ULONG)key.size(), 0) != 0) return false;
    std::vector<BYTE> ivbuf(iv.begin(), iv.end());
    std::vector<BYTE> out(ct.size() + 32);
    ULONG res = 0;
    if (BCryptDecrypt(k.h, (PUCHAR)ct.data(), (ULONG)ct.size(), nullptr, ivbuf.data(), (ULONG)ivbuf.size(),
                      out.data(), (ULONG)out.size(), &res, 0) != 0) return false;
    pt.assign((char*)out.data(), res);
    if (pt.empty()) return false;
    size_t pad = (unsigned char)pt.back();
    if (pad == 0 || pad > 16 || pad > pt.size()) {
        pt.clear();
        return false;
    }
    for (size_t i = pt.size() - pad; i < pt.size(); ++i) {
        if ((unsigned char)pt[i] != pad) {
            pt.clear();
            return false;
        }
    }
    pt.resize(pt.size() - pad);
    return true;
}

inline bool AesCbcEncrypt(const std::string& key, const std::string& iv, const std::string& pt, std::string& ct) {
    AlgGuard alg;
    if (BCryptOpenAlgorithmProvider(&alg.h, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
    if (BCryptSetProperty(alg.h, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC,
                          (ULONG)sizeof(BCRYPT_CHAIN_MODE_CBC), 0) != 0) return false;
    KeyGuard k;
    if (BCryptGenerateSymmetricKey(alg.h, &k.h, nullptr, 0, (PUCHAR)key.data(), (ULONG)key.size(), 0) != 0) return false;
    std::string padded = pt;
    size_t pad = 16 - (padded.size() % 16);
    padded.append(pad, (char)pad);
    std::vector<BYTE> ivbuf(iv.begin(), iv.end());
    std::vector<BYTE> out(padded.size() + 32);
    ULONG res = 0;
    if (BCryptEncrypt(k.h, (PUCHAR)padded.data(), (ULONG)padded.size(), nullptr, ivbuf.data(), (ULONG)ivbuf.size(),
                      out.data(), (ULONG)out.size(), &res, 0) != 0) return false;
    ct.assign((char*)out.data(), res);
    return true;
}

// ct 末尾 16 字节为 tag
inline bool AesGcmDecrypt(const std::string& key, const std::string& iv, const std::string& ctWithTag,
                          const std::string& aad, std::string& pt) {
    if (ctWithTag.size() < 16) return false;
    size_t bodyLen = ctWithTag.size() - 16;
    AlgGuard alg;
    if (BCryptOpenAlgorithmProvider(&alg.h, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
    if (BCryptSetProperty(alg.h, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM,
                          (ULONG)sizeof(BCRYPT_CHAIN_MODE_GCM), 0) != 0) return false;
    KeyGuard k;
    if (BCryptGenerateSymmetricKey(alg.h, &k.h, nullptr, 0, (PUCHAR)key.data(), (ULONG)key.size(), 0) != 0) return false;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = (PUCHAR)iv.data();
    info.cbNonce = (ULONG)iv.size();
    info.pbTag = (PUCHAR)(ctWithTag.data() + bodyLen);
    info.cbTag = 16;
    if (!aad.empty()) { info.pbAuthData = (PUCHAR)aad.data(); info.cbAuthData = (ULONG)aad.size(); }
    std::vector<BYTE> out(bodyLen + 32);
    ULONG res = 0;
    if (BCryptDecrypt(k.h, (PUCHAR)ctWithTag.data(), (ULONG)bodyLen, &info, nullptr, 0,
                      out.data(), (ULONG)out.size(), &res, 0) != 0) return false;
    pt.assign((char*)out.data(), res);
    return true;
}

inline std::string HashWithAlg(LPCWSTR algId, size_t digestLen, const std::string& data) {
    AlgGuard alg;
    std::string out(digestLen, 0);
    if (BCryptOpenAlgorithmProvider(&alg.h, algId, nullptr, 0) != 0) return out;
    BCRYPT_HASH_HANDLE hh = nullptr;
    if (BCryptCreateHash(alg.h, &hh, nullptr, 0, nullptr, 0, 0) != 0) return out;
    BCryptHashData(hh, (PUCHAR)data.data(), (ULONG)data.size(), 0);
    BCryptFinishHash(hh, (PUCHAR)&out[0], (ULONG)digestLen, 0);
    BCryptDestroyHash(hh);
    return out;
}

inline std::string BytesToHex(const std::string& raw) {
    static const char* h = "0123456789abcdef";
    std::string out;
    out.reserve(raw.size() * 2);
    for (unsigned char c : raw) { out.push_back(h[c >> 4]); out.push_back(h[c & 15]); }
    return out;
}

inline bool HexToBytes(const std::string& hex, std::string& out) {
    out.clear();
    std::string clean;
    clean.reserve(hex.size());
    for (unsigned char c : hex) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ':' || c == '-') continue;
        clean.push_back((char)c);
    }
    if (clean.size() % 2 != 0) return false;
    out.reserve(clean.size() / 2);
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < clean.size(); i += 2) {
        int hi = nib(clean[i]), lo = nib(clean[i + 1]);
        if (hi < 0 || lo < 0) { out.clear(); return false; }
        out.push_back((char)((hi << 4) | lo));
    }
    return true;
}

inline std::string Md5(const std::string& data) { return HashWithAlg(BCRYPT_MD5_ALGORITHM, 16, data); }
inline std::string Md5Hex(const std::string& data) { return BytesToHex(Md5(data)); }
inline std::string Sha1(const std::string& data) { return HashWithAlg(BCRYPT_SHA1_ALGORITHM, 20, data); }
inline std::string Sha1Hex(const std::string& data) { return BytesToHex(Sha1(data)); }
inline std::string Sha256(const std::string& data) { return HashWithAlg(BCRYPT_SHA256_ALGORITHM, 32, data); }
inline std::string Sha256Hex(const std::string& data) { return BytesToHex(Sha256(data)); }
inline std::string HmacSha256(const std::string& key, const std::string& msg) {
    std::string k = key;
    if (k.size() > 64) k = Sha256(k);
    k.resize(64, 0);
    std::string ipad(64, 0), opad(64, 0);
    for (size_t i = 0; i < 64; ++i) { ipad[i] = (char)(k[i] ^ 0x36); opad[i] = (char)(k[i] ^ 0x5c); }
    std::string inner = Sha256(ipad + msg);
    return Sha256(opad + inner);
}
inline std::string HkdfSha256(const std::string& ikm, const std::string& salt, const std::string& info, size_t len) {
    std::string prk = HmacSha256(salt, ikm);
    std::string out, t;
    unsigned char counter = 1;
    while (out.size() < len) {
        t = HmacSha256(prk, t + info + std::string(1, (char)counter));
        out += t;
        ++counter;
    }
    out.resize(len);
    return out;
}

} // namespace cc
