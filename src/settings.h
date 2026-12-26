#pragma once

#include "common.h"
#include "importer.h"

// What the user chose, kept in %LOCALAPPDATA%\Parde\settings.ini.
struct Settings {
    std::wstring video;  // the file the user picked
    std::wstring copy;   // the converted copy that was last played
    UINT fps = 20;
    importer::Layout layout = importer::Layout::Fill;
    bool decodeOnGpu = true;
    bool pauseWhenCovered = true;  // stop while other windows hide the desktop
    bool paused = false;

    void Load();
    void Save() const;
};

// Whether Windows starts Parde when the user signs in.
bool StartsWithWindows();
void SetStartsWithWindows(bool on);
