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

RECT PlaceIn(HWND parent, RECT screen) {
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&screen), 2);
    return screen;
}

bool IsOurs(HWND window) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    return process == GetCurrentProcessId();
}

}  // namespace

HWND desktop::CreateWallpaperWindow(HINSTANCE instance, const wchar_t* className, const RECT& screen) {
    const Layer layer = FindLayer();
    if (!layer.parent) return nullptr;

    const RECT area = PlaceIn(layer.parent, screen);
    // The window has no surface of its own: the compositor shows the video in it.
    HWND window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, className,
                                  L"Parde", WS_CHILD | WS_CLIPSIBLINGS | WS_DISABLED, area.left, area.top,
                                  area.right - area.left, area.bottom - area.top, layer.parent, nullptr, instance,
                                  nullptr);
    if (!window) {
        Log(L"Creating the wallpaper window failed: %lu", GetLastError());
        return nullptr;
    }
    Reposition(window, screen);
    return window;
}

bool desktop::Reposition(HWND window, const RECT& screen) {
    const Layer layer = FindLayer();
    if (!layer.parent || GetAncestor(window, GA_PARENT) != layer.parent) return false;
    const RECT area = PlaceIn(layer.parent, screen);
    SetWindowPos(window, layer.above, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    return true;
}

bool desktop::InPlace(HWND window, const RECT& screen) {
    RECT area{};
    if (!IsWindow(window) || !GetWindowRect(window, &area) || !EqualRect(&area, &screen)) return false;
    HWND parent = GetAncestor(window, GA_PARENT);
    HWND icons = FindWindowExW(parent, nullptr, L"SHELLDLL_DefView", nullptr);
    if (!icons) return true;
    // Only the windows of other screens may come between this one and the icons.
    HWND above = GetWindow(window, GW_HWNDPREV);
    while (above && above != icons && IsOurs(above)) above = GetWindow(above, GW_HWNDPREV);
    return above == icons;
}
