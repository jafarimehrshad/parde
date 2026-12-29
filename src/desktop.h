#pragma once

#include "common.h"

// Everything that depends on how Windows builds the desktop is in this file.
//
// There is no official way to put a window between the wallpaper and the icons.
// This relies on Explorer's window layout, which has changed before and can
// change again.
namespace desktop {

// Creates a window that fills a screen, given by its place on the desktop,
// behind the desktop icons. Returns null when Explorer's desktop is not there yet.
HWND CreateWallpaperWindow(HINSTANCE instance, const wchar_t* className, const RECT& screen);

// Puts the window back in its place after the screen changed. Returns false when
// the desktop was rebuilt and a new window is needed.
bool Reposition(HWND window, const RECT& screen);

// Whether the window still fills the screen and is between the wallpaper and the
// icons. Explorer can move, reorder or rebuild its layers at any time.
bool InPlace(HWND window, const RECT& screen);

}  // namespace desktop
