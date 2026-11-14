// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/capture_defaults.h"
#include <cstdio>
#include <cstdlib>

namespace yavcu {

bool ParseResolution(const std::string &text, int *w, int *h)
{
	int pw = 0, ph = 0;
	char extra = 0;
	if (sscanf_s(text.c_str(), "%dx%d%c", &pw, &ph, &extra, 1u) != 2)
		return false;
	if (pw <= 0 || ph <= 0)
		return false;
	*w = pw;
	*h = ph;
	return true;
}

std::string PickDefaultResolution(const std::vector<std::string> &resolutions)
{
	std::string best;
	long long best_pixels = 0;
	for (const std::string &r : resolutions) {
		int w = 0, h = 0;
		if (!ParseResolution(r, &w, &h))
			continue;
		if (w == 1920 && h == 1080)
			return r;
		const long long pixels = (long long)w * h;
		if (pixels > best_pixels) {
			best_pixels = pixels;
			best = r;
		}
	}
	return best;
}

int64_t PickDefaultInterval(const std::vector<int64_t> &intervals)
{
	const int64_t target = 333333;
	int64_t best = target;
	int64_t best_distance = -1;
	for (int64_t interval : intervals) {
		if (interval <= 0)
			continue;
		const int64_t distance = std::llabs(interval - target);
		if (best_distance < 0 || distance < best_distance) {
			best_distance = distance;
			best = interval;
		}
	}
	return best;
}

} // namespace yavcu
