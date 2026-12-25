#include "desktop.h"

namespace {

struct Layer {
    HWND parent = nullptr;
    HWND above = nullptr;  // the window that must stay in front of ours
};

// Asks Explorer to split the wallpaper from the icons. Undocumented, but every
// version since Windows 8 understands it.
void AskForWallpaperLayer(HWND progman) {
    DWORD_PTR result = 0;
    SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL, 1000, &result);
}

Layer FindLayer() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return {};

    // Windows 11 24H2 and later: the icons and the wallpaper are both children
    // of Progman, and ours goes between them.
    if (GetWindowLongPtrW(progman, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) {
        if (!FindWindowExW(progman, nullptr, L"WorkerW", nullptr)) AskForWallpaperLayer(progman);
        HWND icons = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
        if (icons) return {progman, icons};
    }

    // Older versions: the wallpaper gets a top-level WorkerW of its own, right
    // behind the window that holds the icons.
    AskForWallpaperLayer(progman);
    HWND worker = nullptr;
    EnumWindows(
        [](HWND window, LPARAM found) -> BOOL {
            if (!FindWindowExW(window, nullptr, L"SHELLDLL_DefView", nullptr)) return TRUE;
            HWND next = FindWindowExW(nullptr, window, L"WorkerW", nullptr);
            if (!next) return TRUE;
            *reinterpret_cast<HWND*>(found) = next;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&worker));
    if (worker) return {worker, HWND_TOP};
    return {};
}

RECT PrimaryScreenIn(HWND parent) {
    const POINT origin{0, 0};
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &info);
    RECT area = info.rcMonitor;
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&area), 2);
    return area;
}

}  // namespace

HWND desktop::CreateWallpaperWindow(HINSTANCE instance, const wchar_t* className) {
    const Layer layer = FindLayer();
    if (!layer.parent) return nullptr;

    const RECT area = PrimaryScreenIn(layer.parent);
    // The window has no surface of its own: the compositor shows the video in it.
    HWND window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, className,
                                  L"Parde", WS_CHILD | WS_CLIPSIBLINGS | WS_DISABLED, area.left, area.top,
                                  area.right - area.left, area.bottom - area.top, layer.parent, nullptr, instance,
                                  nullptr);
    if (!window) {
        Log(L"Creating the wallpaper window failed: %lu", GetLastError());
        return nullptr;
    }
    Reposition(window);
    return window;
}

bool desktop::Reposition(HWND window) {
    const Layer layer = FindLayer();
    if (!layer.parent || GetAncestor(window, GA_PARENT) != layer.parent) return false;
    const RECT area = PrimaryScreenIn(layer.parent);
    SetWindowPos(window, layer.above, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    return true;
}

bool desktop::InPlace(HWND window) {
    if (!IsWindow(window)) return false;
    HWND parent = GetAncestor(window, GA_PARENT);
    HWND icons = FindWindowExW(parent, nullptr, L"SHELLDLL_DefView", nullptr);
    return !icons || GetWindow(window, GW_HWNDPREV) == icons;
}

SIZE desktop::ScreenSize() {
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &info);
    return {info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top};
}
