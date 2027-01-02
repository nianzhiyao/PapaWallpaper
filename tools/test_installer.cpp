// Console test only. Do not run the installer, its UI, or any system integration.
#include "../ccwall/installer/setup_main.cpp"
#include <iostream>

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) return 10;
    const std::wstring mode = argv[1];
    const std::wstring source = argv[2];
    const std::wstring dest = argv[3];
    if (mode == L"loader") {
        // Use an unmodified SDK file. Only inspect the certificate table and copy bytes.
        std::ifstream f(source, std::ios::binary | std::ios::ate);
        std::streamoff length = f.tellg();
        payload_layout::Image image{};
        if (length <= 0 || !payload_layout::ReadImage(f, length, image) ||
            !image.hasCertificate || image.dataEnd != image.stubEnd) return 11;
        if (!CopyUninstaller(source, payload_layout::UninstallerSize(image, length), dest)) return 12;
        if (payload_layout::ReadImage(f, length - 1, image)) return 13;
        if (payload_layout::ReadImage(f, length + 1, image)) return 14;
        return 0;
    }
    if (mode == L"padding") {
        // Footer-only strings are not PE files and contain no certificate.
        for (unsigned pad=0; pad<8; ++pad) {
            const uint64_t end = 128;
            const payload_layout::Image image{32, end, true};
            payload_layout::Footer ft{32, end - pad - sizeof(ft) - 32, "CCWALL_ZIP_V1"};
            std::string bytes(static_cast<size_t>(end), '\0');
            std::memcpy(bytes.data() + end - pad - sizeof(ft), &ft, sizeof(ft));
            const auto parsed = [&](bool withTable) {
                std::istringstream in(bytes, std::ios::binary);
                payload_layout::Footer out{};
                auto layout = image;
                layout.hasCertificate = withTable;
                return payload_layout::ReadFooter(in, layout, out) && out.size == ft.size;
            };
            if (!parsed(true) || parsed(false) != (pad == 0)) return 15;
            if (pad) {
                bytes.back() = 'x';
                if (parsed(true)) return 16;
            }
        }
        return 0;
    }
    if (mode != L"package") return 17;
    EmbeddedZip zip;
    std::string err;
    if (!zip.Open(source, err)) { std::cerr << err; return 1; }
    uint64_t total = 0;
    for (const auto& entry : zip.Entries()) {
        std::vector<uint8_t> data;
        std::string normalized;
        if (!IsSafeZipRelPath(entry.nameUtf8, normalized) ||
            !zip.ExtractEntryToBuffer(entry, data, err)) { std::cerr << err; return 2; }
        total += data.size();
    }
    if (!CopyUninstaller(source, zip.UninstallerSize(), dest)) return 18;
    std::cout << zip.Entries().size() << ' ' << total << '\n';
    return 0;
}
