#pragma once

#include "common.h"

#include <vector>

namespace visibility {

// The places of all windows that hide what is behind them. Windows that are
// see-through do not count.
std::vector<RECT> OpaqueWindows();

// Whether these windows hide a screen's wallpaper so completely that playing it
// would be wasted work.
bool IsCovered(const RECT& screen, const std::vector<RECT>& windows);

}  // namespace visibility
