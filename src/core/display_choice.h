// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <vector>
#include "core/geometry.h"

namespace yavcu {

// Which screen a preference names, as an index into the program's list of screens (the primary one is
// primary_index). preferred 1 is the primary screen; 2 is the first screen that is not the primary one,
// or the primary one when there is no other. Any other preference (0 = automatic, or a value that is not
// 0 to 2) and an empty list give -1: the caller keeps its own placement.
int PreferredDisplayIndex(int preferred, int screen_count, int primary_index);

// Index of the screen that holds the largest part of frame, or -1 when it overlaps none.
int ScreenHolding(const Rect &frame, const std::vector<Rect> &screens);

// frame moved onto the target area: the offset it had inside the screen `from` is kept and clamped so the
// frame lies inside target; a frame larger than the target is shrunk to it. A `from` with no size (the frame
// was on no screen) centres the frame on the target instead.
Rect PlaceOnDisplay(const Rect &frame, const Rect &from, const Rect &target);

} // namespace yavcu
