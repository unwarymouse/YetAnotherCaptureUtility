// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

struct Rect {
	int x = 0, y = 0, w = 0, h = 0;
	bool operator==(const Rect &) const = default;
};

struct Size {
	int w = 0, h = 0;
	bool operator==(const Size &) const = default;
};

// Where a src_w x src_h picture goes inside a dst_w x dst_h area. With
// keep_aspect the picture is as large as fits and centred; without it the
// picture fills the area. Any size of zero or less gives an empty Rect.
Rect FitRect(int src_w, int src_h, int dst_w, int dst_h, bool keep_aspect);

// The picture size at a zoom of 50, 100 or 200 percent.
Size ZoomedSize(int src_w, int src_h, int percent);

} // namespace yavcu
