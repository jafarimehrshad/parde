#include "screens.h"

namespace {

bool ComesBefore(const Screen& a, const Screen& b) {
    if (a.main != b.main) return a.main;
    return a.area.left != b.area.left ? a.area.left < b.area.left : a.area.top < b.area.top;
}

std::vector<DISPLAYCONFIG_PATH_INFO> ActivePaths() {
    // The screens can change between the two calls, so try again when they do.
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) break;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const LONG result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount,
                                               modes.data(), nullptr);
        if (result == ERROR_INSUFFICIENT_BUFFER) continue;
        if (result != ERROR_SUCCESS) break;
        paths.resize(pathCount);
        return paths;
    }
    return {};
}

bool IsBuiltIn(DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY connector) {
    return connector == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL || connector == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS ||
           connector == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED ||
           connector == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED;
}

// Adds what only the display configuration knows. A remote session has none, and
// then the short name that Windows gives every screen has to do.
void Describe(Screen& screen, const std::vector<DISPLAYCONFIG_PATH_INFO>& paths) {
    for (const DISPLAYCONFIG_PATH_INFO& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), path.sourceInfo.adapterId,
                         path.sourceInfo.id};
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS) continue;
        if (screen.id != source.viewGdiDeviceName) continue;
        screen.adapter = path.sourceInfo.adapterId;

        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target), path.targetInfo.adapterId,
                         path.targetInfo.id};
        if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) return;
        if (target.monitorDevicePath[0]) screen.id = target.monitorDevicePath;
        screen.name = IsBuiltIn(target.outputTechnology) ? L"Built-in" : target.monitorFriendlyDeviceName;
        return;
    }
}

}  // namespace

std::vector<Screen> screens::List() {
    std::vector<Screen> list;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, RECT*, LPARAM found) -> BOOL {
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(monitor, &info)) return TRUE;
            Screen screen;
            screen.id = info.szDevice;
            screen.area = info.rcMonitor;
            screen.main = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
            auto& sorted = *reinterpret_cast<std::vector<Screen>*>(found);
            auto place = sorted.begin();
            while (place != sorted.end() && ComesBefore(*place, screen)) ++place;
            sorted.insert(place, std::move(screen));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&list));

    const std::vector<DISPLAYCONFIG_PATH_INFO> paths = ActivePaths();
    for (Screen& screen : list) Describe(screen, paths);
    return list;
}
