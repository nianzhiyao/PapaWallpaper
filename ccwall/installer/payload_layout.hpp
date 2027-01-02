#pragma once
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <istream>

// Format checks only. They do not confer publisher trust.
namespace payload_layout {
struct Image {
    uint64_t stubEnd = 0;
    uint64_t dataEnd = 0;
    bool hasCertificate = false;
};
struct Footer {
    uint64_t offset;
    uint64_t size;
    char magic[16];
};
static_assert(sizeof(Footer) == 32);

template<class T>
inline bool Read(std::istream& file, uint64_t pos, T& dest) {
    file.seekg(static_cast<std::streamoff>(pos), std::ios::beg);
    return bool(file.read(reinterpret_cast<char*>(&dest), sizeof(dest)));
}
inline bool Zeros(std::istream& file, uint64_t pos, uint64_t count) {
    if (count > 7) return false;
    if (!count) return true;
    char bytes[7]{};
    file.seekg(static_cast<std::streamoff>(pos), std::ios::beg);
    return file.read(bytes, static_cast<std::streamsize>(count)) &&
        std::all_of(bytes, bytes + count, [](char b){ return b == 0; });
}
template<class Header>
inline bool Fields(std::istream& file, uint64_t start, WORD length,
                   DWORD& headers, IMAGE_DATA_DIRECTORY& cert) {
    Header opt{};
    if (length != sizeof(opt) || !Read(file, start, opt) ||
        opt.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_SECURITY ||
        opt.NumberOfRvaAndSizes > IMAGE_NUMBEROF_DIRECTORY_ENTRIES) return false;
    headers = opt.SizeOfHeaders;
    cert = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_SECURITY];
    return true;
}
inline bool ReadImage(std::istream& file, uint64_t length, Image& result) {
    IMAGE_DOS_HEADER dos{};
    if (!Read(file, 0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew < static_cast<LONG>(sizeof(dos))) return false;
    const uint64_t pe = dos.e_lfanew;
    DWORD signature{};
    IMAGE_FILE_HEADER coff{};
    WORD magic{};
    const auto start = pe + 4 + sizeof(coff);
    if (!Read(file, pe, signature) || signature != IMAGE_NT_SIGNATURE ||
        !Read(file, pe + 4, coff) || !coff.NumberOfSections || coff.NumberOfSections > 96 ||
        !Read(file, start, magic)) return false;
    DWORD headers{};
    IMAGE_DATA_DIRECTORY cert{};
    if (coff.Machine == IMAGE_FILE_MACHINE_I386 && magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        if (!Fields<IMAGE_OPTIONAL_HEADER32>(file, start, coff.SizeOfOptionalHeader, headers, cert)) return false;
    } else if (coff.Machine == IMAGE_FILE_MACHINE_AMD64 && magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        if (!Fields<IMAGE_OPTIONAL_HEADER64>(file, start, coff.SizeOfOptionalHeader, headers, cert)) return false;
    } else return false;
    const uint64_t sections = start + coff.SizeOfOptionalHeader;
    if (sections + coff.NumberOfSections * sizeof(IMAGE_SECTION_HEADER) > headers || headers > length) return false;
    uint64_t end = headers;
    for (unsigned i=0; i<coff.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER section{};
        if (!Read(file, sections + i * sizeof(section), section)) return false;
        if (!section.SizeOfRawData) continue;
        const uint64_t next = uint64_t(section.PointerToRawData) + section.SizeOfRawData;
        if (section.PointerToRawData < headers || next > length) return false;
        end = std::max(end, next);
    }
    if (!cert.VirtualAddress && !cert.Size) {
        result = {end, length, false};
        return true;
    }
    // PE's security directory uses a file offset, not an RVA. No data after it.
    const uint64_t table = cert.VirtualAddress;
    if (table < end || !cert.Size || (table & 7) || (cert.Size & 7) || table + cert.Size != length)
        return false;
    struct Record { DWORD size; WORD revision, type; };
    static_assert(sizeof(Record) == 8);
    for (uint64_t pos = table; pos < length;) {
        Record record{};
        if (!Read(file, pos, record) || record.size <= sizeof(record) ||
            record.revision != 0x0200 || record.type != 0x0002) return false;
        const uint64_t aligned = (uint64_t(record.size) + 7) & ~uint64_t(7);
        if (aligned > length - pos || !Zeros(file, pos + record.size, aligned - record.size)) return false;
        pos += aligned;
    }
    result = {end, table, true};
    return true;
}
inline bool ReadFooter(std::istream& file, const Image& image, Footer& result) {
    constexpr char magic[16] = "CCWALL_ZIP_V1\0\0";
    if (image.dataEnd < sizeof(Footer) + 22 || !image.stubEnd) return false;
    // Signing may add at most seven zero bytes before the aligned certificate table.
    for (unsigned pad=0; pad <= (image.hasCertificate ? 7u : 0u); ++pad) {
        const uint64_t pos = image.dataEnd - sizeof(Footer) - pad;
        Footer ft{};
        if (!Read(file, pos, ft)) return false;
        if (!std::memcmp(ft.magic, magic, sizeof(magic)) && ft.offset == image.stubEnd &&
            ft.offset <= pos && ft.size >= 22 && ft.size == pos - ft.offset &&
            Zeros(file, pos + sizeof(ft), pad)) {
            result = ft;
            return true;
        }
    }
    return false;
}
inline uint64_t UninstallerSize(const Image& image, uint64_t length) {
    // A truncated signed PE has a dangling certificate directory and invalid signature.
    return image.hasCertificate ? length : image.stubEnd;
}
} // namespace payload_layout
