#pragma once
#include <windows.h>
#include <ole2.h>
#include <exdisp.h>
#include <shlobj.h>
#include <shlguid.h>
#include <wrl/client.h>
#include <optional>

namespace cc {
// Query the real shell view, even if another program changed the desktop.
// A missing view (e.g. restarting Explorer) must not be interpreted as hidden.
inline std::optional<bool> DesktopIcons(std::optional<bool> requested = std::nullopt) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellWindows> windows;
    ComPtr<IDispatch> desktop;
    ComPtr<IServiceProvider> provider;
    ComPtr<IShellBrowser> browser;
    ComPtr<IShellView> view;
    ComPtr<IFolderView2> folder;
    VARIANT loc{}, root{};
    loc.vt = VT_I4;
    loc.lVal = CSIDL_DESKTOP;
    long hwnd = 0;
    DWORD flags = 0;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows))) ||
        windows->FindWindowSW(&loc, &root, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &desktop) != S_OK || !desktop ||
        FAILED(desktop.As(&provider)) ||
        FAILED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
        FAILED(browser->QueryActiveShellView(&view)) || !view || FAILED(view.As(&folder)) ||
        FAILED(folder->GetCurrentFolderFlags(&flags))) return std::nullopt;
    if (requested && *requested != !(flags & FWF_NOICONS)) {
        if (FAILED(folder->SetCurrentFolderFlags(FWF_NOICONS, *requested ? 0 : FWF_NOICONS)) ||
            FAILED(folder->GetCurrentFolderFlags(&flags))) return std::nullopt;
    }
    return !(flags & FWF_NOICONS);
}
}
