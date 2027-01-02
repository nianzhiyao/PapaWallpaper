#include "app.hpp"
#include "util.hpp"
#ifdef PAPA_PORTABLE
#include "portable_shortcut.hpp"
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl_core.h>
#include <objbase.h>
#include <wtsapi32.h>
#include <string>

using namespace cc;

#ifndef CCWALL_VER_FULL
#define CCWALL_VER_FULL "0.1.0"
#endif
#define CCWALL_WIDEN2(x) L##x
#define CCWALL_WIDEN(x) CCWALL_WIDEN2(x)

#ifdef PAPA_OFFICIAL_BUILD
static const wchar_t* kMainClass = L"CrawlWallpaperPublicMain";
static const wchar_t* kSingleInstanceMutex = L"Global\\CrawlWallpaperPublic_SingleInstance";
static const wchar_t* kAppUserModelId = L"CrawlWallpaper.Public.App.V1";
static const wchar_t* kWindowTitle = L"爬爬壁纸";
#else
static const wchar_t* kMainClass = L"LocalCanvasPublicMain";
static const wchar_t* kSingleInstanceMutex = L"Global\\LocalCanvasPublic_SingleInstance";
static const wchar_t* kAppUserModelId = L"LocalCanvas.Public.App.V1";
static const wchar_t* kWindowTitle = L"云窗桌面";
#endif
static UINT g_taskbarCreated = 0;
static const UINT WM_APP_INIT_WEBVIEW = WM_APP + 5;
static const int kAppIconId = 101;
static HBRUSH g_themeBrush = nullptr;
static bool g_darkTheme = true;

static COLORREF ThemeColor(bool dark) {
    return dark ? RGB(9, 10, 14) : RGB(242, 243, 247);
}

static void SetWindowBrush(HWND hwnd, bool dark) {
    g_darkTheme = dark;
    HBRUSH next = CreateSolidBrush(ThemeColor(dark));
    if (!next) return;
    HBRUSH old = g_themeBrush;
    g_themeBrush = next;
    if (hwnd) {
        SetClassLongPtrW(hwnd, GCLP_HBRBACKGROUND, (LONG_PTR)next);
        InvalidateRect(hwnd, nullptr, TRUE);
    }
    if (old) DeleteObject(old);
}

static LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App& app = App::I();
    switch (msg) {
    case WM_SIZE:
        app.OnResize(wp);
        return 0;
    case WM_TIMER:
        if (wp == 1) app.OnTimer();
        else if (wp == 2) app.OnAudioTimer();
        else if (wp == 3) app.OnMixerSaveTimer();
        else if (wp == 4) app.CheckFullscreenExit();
        else if (wp == 5) { KillTimer(hwnd, 5); app.OnDisplayOrPowerResume(false); }
        return 0;
    case WM_NCCALCSIZE:
        if (wp) {
            if (IsZoomed(hwnd)) {
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
                    auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                    params->rgrc[0] = mi.rcWork;
                }
            }
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        if (IsZoomed(hwnd)) return HTCLIENT;
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        RECT rc{};
        GetWindowRect(hwnd, &rc);
        const UINT dpi = GetDpiForWindow(hwnd);
        const int b = MulDiv(7, dpi ? dpi : 96, 96);
        const int corner = MulDiv(12, dpi ? dpi : 96, 96);
        if (!PtInRect(&rc, pt)) return HTCLIENT;
        const int x = pt.x - rc.left, y = pt.y - rc.top;
        const int farX = rc.right - pt.x, farY = rc.bottom - pt.y;
        if (y < corner && x < corner) return HTTOPLEFT;
        if (y < corner && farX <= corner) return HTTOPRIGHT;
        if (farY <= corner && x < corner) return HTBOTTOMLEFT;
        if (farY <= corner && farX <= corner) return HTBOTTOMRIGHT;
        if (x < b) return HTLEFT;
        if (farX <= b) return HTRIGHT;
        if (y < b) return HTTOP;
        if (farY <= b) return HTBOTTOM;
        return HTCLIENT;
    }
    case WM_NCACTIVATE:
        // Item 02: prevent Windows from painting a thick classic grey WS_THICKFRAME border on restore/focus!
        if (!IsIconic(hwnd)) return TRUE;
        break;
    case WM_NCPAINT:
        return 0;
    case WM_APP_THEME:
        SetWindowBrush(hwnd, wp != 0);
        return 0;
    case WM_ERASEBKGND: {
        HDC dc = (HDC)wp;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, g_themeBrush);
        return 1;
    }
    case WM_PAINT: {
        // Item 01: zero native wake splash text; cleanly paint themed solid background until WebView2 presents!
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, g_themeBrush);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* mmi = (MINMAXINFO*)lp;
        mmi->ptMinTrackSize.x = 920;
        mmi->ptMinTrackSize.y = 620;
        return 0;
    }
    case WM_DROPFILES:
        app.OnDropFiles((HDROP)wp);
        return 0;
    case WM_HOTKEY:
        app.OnHotkey((int)wp);
        return 0;
    case WM_APP_AUTOSTART:
        app.OnAutostartResult(static_cast<unsigned>(wp), lp);
        return 0;
    case WM_APP_EVENT:
        app.OnEventPump();
        return 0;
    case WM_APP_APPLY:
        app.OnApplyReady((ApplyReady*)lp);
        return 0;
    case WM_APP_PROXY_READY:
        app.OnProxyReady((void*)lp);
        return 0;
    case WM_APP_TRAY: {
        UINT ev = LOWORD(lp);
        if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) app.ShowMain();
        else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) app.ShowTrayMenu();
        return 0;
    }
    case WM_APP_QUIT:
        DestroyWindow(hwnd);
        return 0;
    case WM_APP_INIT_WEBVIEW:
        app.CreateWebView();
        return 0;
    case WM_APP_SHOW_MAIN:
        app.ShowMain();
        return 0;
    case WM_APP_DESKTOP_MOUSE: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        app.OnDesktopMouse(wp, pt);
        return 0;
    }
    case WM_WTSSESSION_CHANGE:
        app.OnSessionChange(wp, lp);
        return 0;
    case WM_SETTINGCHANGE:
        if (wp != SPI_SETWORKAREA) break;
        [[fallthrough]];
    case WM_DISPLAYCHANGE:
        // Mode switches can issue a burst of notifications (including the old size).
        if (!SetTimer(hwnd, 5, 120, nullptr)) app.OnDisplayOrPowerResume(false);
        return 0;
    case WM_DPICHANGED: {
        if (lp) {
            const RECT* nr = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, nullptr, nr->left, nr->top, nr->right - nr->left, nr->bottom - nr->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        // A controller crossing a DPI boundary does not invalidate desktop surfaces.
        app.OnResize(IsZoomed(hwnd) ? SIZE_MAXIMIZED : SIZE_RESTORED);
        if (!SetTimer(hwnd, 5, 120, nullptr)) app.OnDisplayOrPowerResume(false);
        return 0;
    }
    case WM_POWERBROADCAST:
        if (wp == PBT_APMSUSPEND) app.OnHardwareSuspend();
        if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
            app.OnDisplayOrPowerResume();
        }
        return TRUE;
    case WM_CLOSE:
        if (app.CloseToTray()) app.HideMain();
        else DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        KillTimer(hwnd, 2);
        KillTimer(hwnd, 3);
        KillTimer(hwnd, 4);
        KillTimer(hwnd, 5);
        UnregisterHotKey(hwnd, 1);
        UnregisterHotKey(hwnd, 2);
        UnregisterHotKey(hwnd, 3);
        WTSUnRegisterSessionNotification(hwnd);
        app.Shutdown();
        PostQuitMessage(0);
        return 0;
    default:
        if (g_taskbarCreated && msg == g_taskbarCreated) {
            app.OnTaskbarCreated();
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int APIENTRY wWinMain(HINSTANCE hinst, HINSTANCE, LPWSTR, int) {
    // Per-monitor DPI V2, when the OS supports it.
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    // Give the process one stable identity so Explorer/taskbar do not fall back
    // to a generic white Python-style icon for our unpackaged Win32 app.
#ifndef PAPA_STORE
    SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);
#endif
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool startHidden = false;
    bool safeMode = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--autostart" || a == L"--minimized" || a == L"--tray") startHidden = true;
        if (a == L"--safe") safeMode = true;
    }
    if (argv) LocalFree(argv);

#ifdef PAPA_STORE
    if (startHidden && !safeMode) {
        std::string raw;
        bool ok = false;
        if (cc::ReadFile(JoinPath(AppDataDir(), "settings.json"), raw)) {
            const auto settings = Json::Parse(raw, &ok);
            if (ok && settings.Bool("autostartDelay", false)) Sleep(8000);
        }
    }
#endif
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kSingleInstanceMutex);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND old = FindWindowW(kMainClass, nullptr);
#ifdef PAPA_STORE
        if (startHidden) old = nullptr;
#endif
        if (old) {
            AllowSetForegroundWindow(ASFW_ANY);
            PostMessageW(old, WM_APP_SHOW_MAIN, 0, 0);
        }
        CloseHandle(mutex);
        return 0;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    g_themeBrush = CreateSolidBrush(ThemeColor(g_darkTheme));
    wc.hbrBackground = g_themeBrush;
    wc.lpszClassName = kMainClass;
    std::wstring ico = W(JoinPath(ExeDir(), "app.ico"));
    wc.hIcon = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(kAppIconId), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(kAppIconId), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = (HICON)LoadImageW(nullptr, ico.c_str(), IMAGE_ICON, 48, 48, LR_LOADFROMFILE);
    if (!wc.hIconSm) wc.hIconSm = (HICON)LoadImageW(nullptr, ico.c_str(), IMAGE_ICON, 16, 16, LR_LOADFROMFILE);
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    if (!wc.hIconSm) wc.hIconSm = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    RECT work{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
        work.left = 0; work.top = 0;
        work.right = GetSystemMetrics(SM_CXSCREEN);
        work.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    int workW = std::max(640, (int)(work.right - work.left));
    int workH = std::max(480, (int)(work.bottom - work.top));
    int w = std::min(1420, std::max(920, workW - 48));
    int h = std::min(900, std::max(620, workH - 48));
    if (w > workW) w = workW;
    if (h > workH) h = workH;
    int x = work.left + (workW - w) / 2;
    int y = work.top + (workH - h) / 2;
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kMainClass, kWindowTitle,
                                WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU,
                                x, y, w, h, nullptr, nullptr, hinst, nullptr);
    if (!hwnd) return 0;
    WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION);
    if (wc.hIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)wc.hIcon);
    if (wc.hIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)wc.hIconSm);

    // Windows 11 rounded corners + immersive dark frame.
    DWORD pref = 2;
    DwmSetWindowAttribute(hwnd, 33, &pref, sizeof pref);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);
    DWORD border = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof border);
    DragAcceptFiles(hwnd, TRUE);

    if (!App::I().Init(hinst, hwnd, startHidden, safeMode)) return 0;
    ShowWindow(hwnd, startHidden ? SW_HIDE : SW_SHOW);
    // --autostart / --minimized should only install the tray icon and start
    // the native wallpaper engine.  WebView2 is created lazily on ShowMain().
    if (!startHidden) PostMessageW(hwnd, WM_APP_INIT_WEBVIEW, 0, 0);
    if (!startHidden) {
        UpdateWindow(hwnd);
        SetForegroundWindow(hwnd);
    }
#ifdef PAPA_PORTABLE
    if (!startHidden && !safeMode &&
        !EnsurePortableDesktopShortcut(kWindowTitle, kAppUserModelId, W(AppDataDir()),
                                       W(ExePath()), PortableDesktop())) {
        WriteNativeLog("Portable desktop shortcut unavailable. Will retry on next interactive launch.");
    }
#endif
    RegisterHotKey(hwnd, 1, MOD_ALT | MOD_NOREPEAT, 'W');
    RegisterHotKey(hwnd, 2, MOD_ALT | MOD_NOREPEAT, 'P');
    RegisterHotKey(hwnd, 3, MOD_ALT | MOD_NOREPEAT, 'M');
    SetTimer(hwnd, 1, 900, nullptr);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (mutex) CloseHandle(mutex);
    CoUninitialize();
    return 0;
}
