#include "visibility.h"

#include <dwmapi.h>

#include <vector>

namespace {

// A sliver of wallpaper beside a maximised window is not worth playing for.
constexpr int64_t kVisibleShare = 50;  // one part in fifty

bool IsSeeThrough(HWND window) {
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (style & WS_EX_TRANSPARENT) return true;  // clicks go through it: an overlay
    if (!(style & WS_EX_LAYERED)) return false;
    COLORREF key = 0;
    BYTE alpha = 0;
    DWORD flags = 0;
    if (!GetLayeredWindowAttributes(window, &key, &alpha, &flags)) return true;  // has its own transparency
    return (flags & LWA_COLORKEY) || ((flags & LWA_ALPHA) && alpha < 255);
}

bool IsDesktopItself(HWND window) {
    wchar_t name[32] = L"";
    GetClassNameW(window, name, ARRAYSIZE(name));
    return wcscmp(name, L"Progman") == 0 || wcscmp(name, L"WorkerW") == 0;
}

BOOL CALLBACK Collect(HWND window, LPARAM list) {
    if (!IsWindowVisible(window) || IsIconic(window)) return TRUE;
    DWORD cloaked = 0;  // on another virtual desktop, or a suspended app
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    if (IsSeeThrough(window) || IsDesktopItself(window)) return TRUE;
    RECT bounds{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) &&
        !GetWindowRect(window, &bounds)) {
        return TRUE;
    }
    if (!IsRectEmpty(&bounds)) reinterpret_cast<std::vector<RECT>*>(list)->push_back(bounds);
    return TRUE;
}

int64_t AreaOf(HRGN region) {
    const DWORD bytes = GetRegionData(region, 0, nullptr);
    if (bytes == 0) return 0;
    std::vector<BYTE> storage(bytes);
    auto* data = reinterpret_cast<RGNDATA*>(storage.data());
    if (!GetRegionData(region, bytes, data)) return 0;
    const auto* rects = reinterpret_cast<const RECT*>(data->Buffer);
    int64_t area = 0;
    for (DWORD i = 0; i < data->rdh.nCount; ++i) {
        area += int64_t(rects[i].right - rects[i].left) * (rects[i].bottom - rects[i].top);
    }
    return area;
}

}  // namespace

bool visibility::DesktopIsCovered() {
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &info)) return false;
    std::vector<RECT> windows;
    windows.reserve(16);
    EnumWindows(Collect, reinterpret_cast<LPARAM>(&windows));

    const HRGN left = CreateRectRgnIndirect(&info.rcMonitor);
    const HRGN piece = CreateRectRgn(0, 0, 0, 0);
    for (const RECT& window : windows) {
        SetRectRgn(piece, window.left, window.top, window.right, window.bottom);
        CombineRgn(left, left, piece, RGN_DIFF);
    }
    const int64_t visible = AreaOf(left);
    DeleteObject(piece);
    DeleteObject(left);

    const RECT& screen = info.rcMonitor;
    const int64_t whole = int64_t(screen.right - screen.left) * (screen.bottom - screen.top);
    return visible * kVisibleShare < whole;
}
