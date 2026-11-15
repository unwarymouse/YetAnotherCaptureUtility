// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/display_choice.h"
#include <algorithm>

namespace yavcu {

int PreferredDisplayIndex(int preferred, int screen_count, int primary_index)
{
	if (screen_count <= 0 || primary_index < 0 || primary_index >= screen_count)
		return -1;
	if (preferred == 1)
		return primary_index;
	if (preferred == 2) {
		for (int i = 0; i < screen_count; ++i)
			if (i != primary_index)
				return i;
		return primary_index;
	}
	return -1;
}

static long long Overlap(const Rect &a, const Rect &b)
{
	const int left = std::max(a.x, b.x);
	const int top = std::max(a.y, b.y);
	const int right = std::min(a.x + a.w, b.x + b.w);
	const int bottom = std::min(a.y + a.h, b.y + b.h);
	if (right <= left || bottom <= top)
		return 0;
	return (long long)(right - left) * (bottom - top);
}

int ScreenHolding(const Rect &frame, const std::vector<Rect> &screens)
{
	int best = -1;
	long long best_area = 0;
	for (int i = 0; i < (int)screens.size(); ++i) {
		const long long area = Overlap(frame, screens[i]);
		if (area > best_area) {
			best_area = area;
			best = i;
		}
	}
	return best;
}

Rect PlaceOnDisplay(const Rect &frame, const Rect &from, const Rect &target)
{
	Rect placed = frame;
	placed.w = std::min(placed.w, target.w);
	placed.h = std::min(placed.h, target.h);
	if (from.w <= 0 || from.h <= 0) {
		placed.x = target.x + (target.w - placed.w) / 2;
		placed.y = target.y + (target.h - placed.h) / 2;
		return placed;
	}
	placed.x = std::clamp(target.x + (frame.x - from.x), target.x, target.x + target.w - placed.w);
	placed.y = std::clamp(target.y + (frame.y - from.y), target.y, target.y + target.h - placed.h);
	return placed;
}

} // namespace yavcu
