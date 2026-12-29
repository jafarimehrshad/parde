#pragma once

#include "common.h"
#include "importer.h"
#include "screens.h"

#include <map>
#include <vector>

// What one screen shows.
struct Wallpaper {
    std::wstring video;  // the file the user picked, or empty for none
    std::wstring copy;   // the converted copy that was last played
    UINT fps = 20;
    importer::Layout layout = importer::Layout::Fill;
};

// What the user chose, kept in %LOCALAPPDATA%\Parde\settings.ini.
struct Settings {
    // Belongs to the main screen, whichever one that is.
    Wallpaper main;

    // Screens with a choice of their own, by Screen::id. It stays theirs while they
    // are unplugged and when another screen becomes the main one. This is empty
    // until the user treats two screens differently.
    std::map<std::wstring, Wallpaper> own;

    bool decodeOnGpu = true;
    bool pauseWhenCovered = true;  // stop while other windows hide a screen
    bool paused = false;

    void Load();
    void Save() const;

    // Where the choice for a screen is kept, or null when there is none.
    Wallpaper* Find(const Screen& screen);

    // Remembers the user's choice for one of the connected screens.
    void Choose(const Screen& screen, const Wallpaper& wallpaper, const std::vector<Screen>& connected);

    // The copies that all of this refers to.
    std::vector<std::wstring> Copies() const;
};

// Whether Windows starts Parde when the user signs in.
bool StartsWithWindows();
void SetStartsWithWindows(bool on);
