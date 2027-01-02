#pragma once
#include "util.hpp"
#include <propkey.h>
#include <propsys.h>
#include <wrl/client.h>

namespace cc {

// Caller has already initialized COM. Use a different name from the installer
// so neither installing nor uninstalling the regular build removes this link.
inline bool CreatePortableLink(const std::wstring& desktop, const std::wstring& exe,
                               const std::wstring& name, const wchar_t* appId,
                               const std::wstring& stateDir) {
    using Microsoft::WRL::ComPtr;
    const auto title = name + L"（免安装版）";
    const auto link = desktop + L"\\" + title + L".lnk";
    const auto dir = exe.substr(0, exe.find_last_of(L"\\/") + 1);
    if (dir.empty() || desktop.empty() || stateDir.empty()) return false;
    if (GetFileAttributesW(link.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;

    ComPtr<IShellLinkW> shell;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&shell))) ||
        FAILED(shell->SetPath(exe.c_str())) ||
        FAILED(shell->SetWorkingDirectory(dir.c_str())) ||
        FAILED(shell->SetDescription(title.c_str())) ||
        FAILED(shell->SetIconLocation(exe.c_str(), 0))) return false;

    ComPtr<IPropertyStore> props;
    PROPVARIANT id{};
    id.vt = VT_LPWSTR;
    id.pwszVal = const_cast<wchar_t*>(appId);
    if (FAILED(shell.As(&props)) || FAILED(props->SetValue(PKEY_AppUserModel_ID, id)) ||
        FAILED(props->Commit())) return false;

    // Save away from the desktop, then copy with fail-if-exists. IPersistFile
    // itself would overwrite a link created concurrently by the user.
    ComPtr<IPersistFile> file;
    if (FAILED(shell.As(&file))) return false;
    const auto temp = stateDir + L"\\shortcut-" + W(RandomHex(12)) + L".lnk";
    const bool saved = SUCCEEDED(file->Save(temp.c_str(), FALSE));
    const bool copied = saved && CopyFileW(temp.c_str(), link.c_str(), TRUE);
    DeleteFileW(temp.c_str());
    return copied;
}

inline std::wstring PortableDesktop() {
    PWSTR path = nullptr;
    const auto hr = SHGetKnownFolderPath(FOLDERID_Desktop, KF_FLAG_DONT_VERIFY, nullptr, &path);
    std::wstring result = SUCCEEDED(hr) && path ? path : L"";
    CoTaskMemFree(path);
    return result;
}

inline bool EnsurePortableDesktopShortcut(const wchar_t* name, const wchar_t* appId,
                                         const std::wstring& stateDir,
                                         const std::wstring& exe,
                                         const std::wstring& desktop) {
    // Keep this per user, not per version. A manually deleted shortcut stays gone.
    const auto marker = stateDir + L"\\portable-desktop-shortcut.done";
    if (GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;

    if (!CreatePortableLink(desktop, exe, name, appId, stateDir)) return false;
    HANDLE h = CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_EXISTS;
    CloseHandle(h);
    return true;
}

} // namespace cc

