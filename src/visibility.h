#pragma once

#include "common.h"

namespace visibility {

// Whether other windows hide the wallpaper so completely that playing it would
// be wasted work. Windows that are see-through do not count.
bool DesktopIsCovered();

}  // namespace visibility
