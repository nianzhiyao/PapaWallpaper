#pragma once
// 轻量纯标准 ZIP 打包与安全解压工具（复用 third_party/zlib，专用于 .ccwall-scene.zip 互动场景包导入导出）
#include <windows.h>
#include <zlib.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "util.hpp"

namespace cc {

inline bool IsSafeSceneZipRel(const std::string& raw, std::string& outNorm) {
    outNorm.clear();
    if (raw.empty() || raw.size() > 260) return false;
    if (raw.find(':') != std::string::npos) return false;
    std::string s = raw;
    std::replace(s.begin(), s.end(), '\\', '/');
    while (!s.empty() && s.front() == '/') return false;
    std::vector<std::string> parts;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t nxt = s.find('/', pos);
        std::string seg = (nxt == std::string::npos) ? s.substr(pos) : s.substr(pos, nxt - pos);
        if (seg == "..") return false;
        if (!seg.empty() && seg != ".") parts.push_back(seg);
        if (nxt == std::string::npos) break;
        pos = nxt + 1;
    }
    if (parts.empty()) return true;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) outNorm.push_back('/');
        outNorm += parts[i];
    }
    return true;
}

inline void ZipPut16(std::string& b, uint16_t v) {
    b.push_back((char)(v & 0xFF));
    b.push_back((char)((v >> 8) & 0xFF));
}
inline void ZipPut32(std::string& b, uint32_t v) {
    b.push_back((char)(v & 0xFF));
    b.push_back((char)((v >> 8) & 0xFF));
    b.push_back((char)((v >> 16) & 0xFF));
    b.push_back((char)((v >> 24) & 0xFF));
}
inline uint16_t ZipGet16(const uint8_t* p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
inline uint32_t ZipGet32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Note: third_party/zlib ships inflate-only; PackSceneDirToZip uses standard ZIP Method 0 (Stored)
// with full CRC-32 (media assets like JPG/PNG/MP4 are already compressed), while ExtractSceneZipToDir
// supports both Method 0 (Stored) and Method 8 (Deflated) ZIP archives.

inline bool ZipInflateRaw(const uint8_t* src, size_t srcLen, size_t expectedLen, size_t maxBytes, std::string& out) {
    out.clear();
    if (expectedLen > maxBytes) return false;
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;
    zs.next_in = (Bytef*)src;
    zs.avail_in = (uInt)srcLen;
    char buf[32768];
    int rc = Z_OK;
    while (rc == Z_OK) {
        zs.next_out = (Bytef*)buf;
        zs.avail_out = sizeof(buf);
        rc = inflate(&zs, Z_NO_FLUSH);
        size_t got = sizeof(buf) - zs.avail_out;
        if (got > 0) {
            if (out.size() + got > maxBytes) { inflateEnd(&zs); out.clear(); return false; }
            out.append(buf, got);
        }
        if (rc == Z_STREAM_END) break;
    }
    inflateEnd(&zs);
    return rc == Z_STREAM_END;
}

inline constexpr size_t kSceneZipLimit = 64ULL * 1024ULL * 1024ULL;
inline constexpr size_t kSceneZipCount = 200;

// Do not replace a usable backup unless every asset can be restored.
inline bool BuildSceneZip(const std::string& dirPath, std::string& zipBuf, std::string& errOut) {
    errOut.clear();
    zipBuf.clear();
    struct Entry { std::string rel; std::string data; };
    std::vector<Entry> files;
    size_t totalRaw = 0;

    auto scan = [&](auto&& self, const std::string& curDir, const std::string& prefix, int depth) -> bool {
        if (depth > 10) { errOut = "目录层级过深：" + prefix; return false; }
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(W(JoinPath(curDir, "*")).c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) { errOut = "无法读取目录：" + curDir; return false; }
        struct Finder { HANDLE h; ~Finder() { FindClose(h); } } finder{h};
        do {
            const auto name = U(fd.cFileName);
            if (name == "." || name == "..") continue;
            const auto full = JoinPath(curDir, name);
            const auto rel = prefix.empty() ? name : prefix + "/" + name;
            std::string norm;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || !IsSafeSceneZipRel(rel, norm) || norm != rel) {
                errOut = "无法完整导出此路径：" + rel; return false;
            }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!self(self, full, rel, depth + 1)) return false;
                continue;
            }
            if (files.size() >= kSceneZipCount) { errOut = "文件数超过 200 个，未导出"; return false; }
            if (fd.nFileSizeHigh || fd.nFileSizeLow > kSceneZipLimit - totalRaw) {
                errOut = "总大小超过 64 MiB，未导出：" + rel; return false;
            }
            std::string data;
            if (!ReadFile(full, data) || data.size() != fd.nFileSizeLow) {
                errOut = "文件被占用或已更改，请重试：" + rel; return false;
            }
            totalRaw += data.size();
            files.push_back({rel, std::move(data)});
        } while (FindNextFileW(h, &fd));
        if (GetLastError() != ERROR_NO_MORE_FILES) { errOut = "无法列出全部文件：" + curDir; return false; }
        return true;
    };
    if (!scan(scan, dirPath, "", 0)) return false;
    if (files.empty()) { errOut = "场景目录为空"; return false; }
    std::string cdBuf;
    uint16_t count = 0;
    for (const auto& f : files) {
        uint32_t crc = (uint32_t)crc32(0L, Z_NULL, 0);
        if (!f.data.empty()) crc = (uint32_t)crc32(crc, (const Bytef*)f.data.data(), (uInt)f.data.size());
        const std::string& comp = f.data;
        const uint16_t method = 0;
        uint32_t localOff = (uint32_t)zipBuf.size();
        // Local File Header
        ZipPut32(zipBuf, 0x04034b50u);
        ZipPut16(zipBuf, 20); // version
        ZipPut16(zipBuf, 0x0800); // UTF-8 flag
        ZipPut16(zipBuf, method);
        ZipPut16(zipBuf, 0); ZipPut16(zipBuf, 0);
        ZipPut32(zipBuf, crc);
        ZipPut32(zipBuf, (uint32_t)comp.size());
        ZipPut32(zipBuf, (uint32_t)f.data.size());
        ZipPut16(zipBuf, (uint16_t)f.rel.size());
        ZipPut16(zipBuf, 0);
        zipBuf += f.rel;
        zipBuf += comp;

        // Central Directory Header
        ZipPut32(cdBuf, 0x02014b50u);
        ZipPut16(cdBuf, 20); ZipPut16(cdBuf, 20);
        ZipPut16(cdBuf, 0x0800);
        ZipPut16(cdBuf, method);
        ZipPut16(cdBuf, 0); ZipPut16(cdBuf, 0);
        ZipPut32(cdBuf, crc);
        ZipPut32(cdBuf, (uint32_t)comp.size());
        ZipPut32(cdBuf, (uint32_t)f.data.size());
        ZipPut16(cdBuf, (uint16_t)f.rel.size());
        ZipPut16(cdBuf, 0); ZipPut16(cdBuf, 0);
        ZipPut16(cdBuf, 0); ZipPut16(cdBuf, 0);
        ZipPut32(cdBuf, 0);
        ZipPut32(cdBuf, localOff);
        cdBuf += f.rel;
        count++;
    }
    uint32_t cdOff = (uint32_t)zipBuf.size();
    zipBuf += cdBuf;
    // EOCD
    ZipPut32(zipBuf, 0x06054b50u);
    ZipPut16(zipBuf, 0); ZipPut16(zipBuf, 0);
    ZipPut16(zipBuf, count); ZipPut16(zipBuf, count);
    ZipPut32(zipBuf, (uint32_t)cdBuf.size());
    ZipPut32(zipBuf, cdOff);
    ZipPut16(zipBuf, 0);

    return true;
}

// 导入和导出使用相同的文件数和解压体积上限。
inline bool ExtractSceneZipToDir(const std::string& zipPath, const std::string& destDir, std::string& errOut) {
    std::string raw;
    if (!ReadFile(zipPath, raw) || raw.size() < 22) { errOut = "无法读取 ZIP 文件或文件损坏"; return false; }
    const uint8_t* data = (const uint8_t*)raw.data();
    const size_t len = raw.size();
    // Locate EOCD
    size_t eocd = std::string::npos;
    size_t minSearch = len > 65558 ? (len - 65558) : 0;
    for (size_t i = len - 22; ; --i) {
        if (ZipGet32(data + i) == 0x06054b50u) { eocd = i; break; }
        if (i == minSearch) break;
    }
    if (eocd == std::string::npos) { errOut = "不是有效的 ZIP 压缩包"; return false; }
    uint16_t totalEntries = ZipGet16(data + eocd + 10);
    uint32_t cdSize = ZipGet32(data + eocd + 12);
    uint32_t cdOff = ZipGet32(data + eocd + 16);
    if ((size_t)cdOff + (size_t)cdSize > len || totalEntries == 0 || totalEntries > kSceneZipCount) {
        errOut = "ZIP 目录表无效或文件数量超限";
        return false;
    }

    EnsureDir(destDir);
    size_t pos = cdOff;
    size_t totalExtracted = 0;
    constexpr size_t kMaxTotal = kSceneZipLimit;
    for (uint16_t idx = 0; idx < totalEntries; ++idx) {
        if (pos + 46 > len || ZipGet32(data + pos) != 0x02014b50u) { errOut = "ZIP 条目损坏"; return false; }
        uint16_t method = ZipGet16(data + pos + 10);
        uint32_t expectedCrc = ZipGet32(data + pos + 16);
        uint32_t compSz = ZipGet32(data + pos + 20);
        uint32_t uncompSz = ZipGet32(data + pos + 24);
        uint16_t nameLen = ZipGet16(data + pos + 28);
        uint16_t extraLen = ZipGet16(data + pos + 30);
        uint16_t commLen = ZipGet16(data + pos + 32);
        uint32_t locOff = ZipGet32(data + pos + 42);
        if (pos + 46 + nameLen + extraLen + commLen > len) { errOut = "ZIP 条目越界"; return false; }
        std::string rawName((const char*)(data + pos + 46), nameLen);
        pos += 46 + nameLen + extraLen + commLen;

        bool isDir = !rawName.empty() && (rawName.back() == '/' || rawName.back() == '\\');
        std::string norm;
        if (!IsSafeSceneZipRel(rawName, norm)) { errOut = "检测到非法压缩路径（Zip Slip 拦截）"; return false; }
        if (norm.empty()) continue;
        std::string dstPath = JoinPath(destDir, ReplaceAll(norm, "/", "\\"));
        if (isDir) { EnsureDir(dstPath); continue; }

        if ((size_t)locOff + 30 > len || ZipGet32(data + locOff) != 0x04034b50u) { errOut = "ZIP 本地头损坏"; return false; }
        uint16_t locNameLen = ZipGet16(data + locOff + 26);
        uint16_t locExtraLen = ZipGet16(data + locOff + 28);
        size_t dataOff = (size_t)locOff + 30 + locNameLen + locExtraLen;
        if (dataOff + compSz > len) { errOut = "ZIP 数据段截断"; return false; }
        if (totalExtracted + uncompSz > kMaxTotal) { errOut = "场景包解压体积超过 64 MiB 安全上限"; return false; }

        std::string content;
        if (method == 0) {
            if (compSz != uncompSz) { errOut = "ZIP 文件长度不符：" + norm; return false; }
            content.assign((const char*)(data + dataOff), compSz);
        } else if (method == 8) {
            if (!ZipInflateRaw(data + dataOff, compSz, uncompSz, kMaxTotal - totalExtracted, content)) {
                errOut = "ZIP 解压失败";
                return false;
            }
        } else {
            errOut = "不支持的 ZIP 压缩方式";
            return false;
        }
        if (content.size() != uncompSz || crc32(0, (const Bytef*)content.data(), (uInt)content.size()) != expectedCrc) {
            errOut = "ZIP 文件损坏，请重新获取：" + norm; return false;
        }
        totalExtracted += content.size();
        size_t slash = dstPath.find_last_of("\\/");
        if (slash != std::string::npos) EnsureDir(dstPath.substr(0, slash));
        if (!WriteFile(dstPath, content)) { errOut = "写入解压文件失败"; return false; }
    }
    return true;
}

} // namespace cc
