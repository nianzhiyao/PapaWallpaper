#pragma once
#include <windows.h>
#include <oleacc.h>
#include <array>
#include <cstdlib>

#pragma comment(lib, "oleacc.lib")

namespace cc::desktop_hit {

enum class Surface { none, desktop, icons, wallpaper };

// A folder window and the desktop can have identical view and list classes.
// Check the root's owner first, then accept only the actual desktop hierarchy.
struct Win {
    static HWND Root(HWND w) { return GetAncestor(w, GA_ROOT); }
    static HWND Parent(HWND w) { return GetAncestor(w, GA_PARENT); }
    static HWND Shell() { return GetShellWindow(); }
    static DWORD Owner(HWND w) {
        DWORD pid = 0;
        if (w) GetWindowThreadProcessId(w, &pid);
        return pid;
    }
    static bool Is(HWND w, const wchar_t* type) {
        wchar_t name[64]{};
        return w && GetClassNameW(w, name, 64) && !lstrcmpW(name, type);
    }
};

template<class Api = Win>
Surface Identify(HWND hit, HWND worker) {
    if (!hit) return Surface::none;
    const HWND root = Api::Root(hit);
    const HWND shell = Api::Shell();
    const DWORD pid = Api::Owner(shell);
    if (!root || !pid || Api::Owner(root) != pid) return Surface::none;
    const bool progman = root == shell && Api::Is(root, L"Progman");
    if (!progman && !Api::Is(root, L"WorkerW")) return Surface::none;
    auto desktopParent = [&](HWND w) {
        return w == root || (w && w == worker && Api::Parent(w) == root &&
               Api::Owner(w) == pid && Api::Is(w, L"WorkerW"));
    };
    if (desktopParent(hit))
        return (progman || root == worker) ? Surface::desktop : Surface::none;
    if (Api::Owner(hit) == pid) {
        HWND view = Api::Is(hit, L"SysListView32") ? Api::Parent(hit) : hit;
        if (Api::Owner(view) == pid && Api::Is(view, L"SHELLDLL_DefView") &&
            desktopParent(Api::Parent(view))) return Surface::icons;
    }
    HWND surface = hit;
    for (int i = 0; i < 4 && surface && surface != root; ++i) {
        if (Api::Owner(surface) == GetCurrentProcessId() &&
            (Api::Is(surface, L"CrawlWallpaperSurface") ||
             Api::Is(surface, L"CrawlWallpaperPublicSurface") ||
             Api::Is(surface, L"CrawlWallpaperPersonalSurface")) &&
            desktopParent(Api::Parent(surface))) return Surface::wallpaper;
        if (!Api::Is(surface, L"Chrome_WidgetWin_0") &&
            !Api::Is(surface, L"Chrome_RenderWidgetHostHWND")) break;
        surface = Api::Parent(surface);
    }
    return Surface::none;
}

inline bool IsBackgroundRole(long role) {
    return role == ROLE_SYSTEM_LIST || role == ROLE_SYSTEM_PANE ||
           role == ROLE_SYSTEM_CLIENT || role == ROLE_SYSTEM_WINDOW;
}

// Read only role and child identity. Do not read names, selection, or item data.
// Keep COM completely off the low-level hook and hover path.
inline bool BlankAt(POINT pt, HWND hit) {
    IAccessible* object = nullptr;
    VARIANT child{}, role{};
    bool blank = false;
    if (SUCCEEDED(AccessibleObjectFromPoint(pt, &object, &child)) && object &&
        child.vt == VT_I4 && child.lVal == CHILDID_SELF &&
        SUCCEEDED(object->get_accRole(child, &role)) && role.vt == VT_I4 &&
        IsBackgroundRole(role.lVal)) {
        HWND window = nullptr;
        blank = SUCCEEDED(WindowFromAccessibleObject(object, &window)) &&
                window && (window == hit || GetAncestor(hit, GA_PARENT) == window);
    }
    VariantClear(&role);
    VariantClear(&child);
    if (object) object->Release();
    return blank;
}

inline bool Near(POINT a, POINT b) {
    return std::abs(static_cast<long long>(a.x) - b.x) <= 6 &&
           std::abs(static_cast<long long>(a.y) - b.y) <= 6;
}

struct Event {
    WPARAM type = 0;
    POINT pt{};
    DWORD time = 0;
    HWND hit = nullptr;
    bool dragged = false;
};

// A single Explorer desktop view can span independent wallpaper scenes.
template<class MonitorAt>
bool LeftMonitor(const Event& down, const Event& next, MonitorAt monitorAt) {
    if (!down.hit || next.type == WM_LBUTTONDOWN) return false;
    const auto original = monitorAt(down.pt);
    return !original || original != monitorAt(next.pt);
}

// Both the callback and the receiver run on the installing thread. A bounded
// mailbox keeps full signed screen coordinates, the original HWND and input
// timestamp together. An expired or already consumed ticket cannot be replayed.
class Mailbox {
    struct Slot { WPARAM ticket = 0; Event event; };
    std::array<Slot, 64> slots{};
    WPARAM serial = 0;
    POINT origin{};
    bool held = false, dragged = false;
public:
    void Move(POINT pt) { if (held && !Near(pt, origin)) dragged = true; }
    WPARAM Record(WPARAM type, POINT pt, DWORD time, HWND hit) {
        if (type == WM_LBUTTONDOWN) {
            origin = pt;
            held = true;
            dragged = false;
        }
        if (type == WM_LBUTTONUP) held = false;
        if (!++serial) ++serial;
        slots[serial % slots.size()] = {serial, {type, pt, time, hit, dragged}};
        return serial;
    }
    Event Take(WPARAM ticket) {
        auto& slot = slots[ticket % slots.size()];
        if (!ticket || slot.ticket != ticket) return {};
        auto event = slot.event;
        slot = {};
        return event;
    }
    void Clear() { slots = {}; held = dragged = false; origin = {}; }
};

inline bool Click(const Event& down, const Event& up) {
    return down.type == WM_LBUTTONDOWN && up.type == WM_LBUTTONUP &&
           down.hit && down.hit == up.hit && !up.dragged &&
           DWORD(up.time - down.time) < 450 && Near(down.pt, up.pt);
}
} // namespace cc::desktop_hit
