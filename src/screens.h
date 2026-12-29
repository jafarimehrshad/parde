#pragma once

#include "common.h"

#include <vector>

// One connected screen. Screens that mirror each other count as one.
struct Screen {
    std::wstring id;    // the same again after it was unplugged
    std::wstring name;  // as in Windows' own settings; can be empty
    RECT area{};        // its place on the desktop, in real pixels
    LUID adapter{};     // the GPU it is wired to
    bool main = false;

    UINT Width() const { return static_cast<UINT>(area.right - area.left); }
    UINT Height() const { return static_cast<UINT>(area.bottom - area.top); }
};

namespace screens {

// The main screen first, then the others from left to right.
std::vector<Screen> List();

}  // namespace screens
