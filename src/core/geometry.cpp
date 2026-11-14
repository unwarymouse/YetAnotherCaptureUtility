// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/geometry.h"
#include <cstdint>

namespace yavcu {

Rect FitRect(int src_w, int src_h, int dst_w, int dst_h, bool keep_aspect)
{
	if (src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0)
		return {};
	if (!keep_aspect)
		return {0, 0, dst_w, dst_h};
	const int64_t lhs = (int64_t)src_w * dst_h;
	const int64_t rhs = (int64_t)dst_w * src_h;
	if (lhs >= rhs) {
		// The picture is at least as wide as the area: full width, bars above and below.
		const int h = (int)(((int64_t)dst_w * src_h + src_w / 2) / src_w);
		return {0, (dst_h - h) / 2, dst_w, h};
	}
	const int w = (int)(((int64_t)dst_h * src_w + src_h / 2) / src_h);
	return {(dst_w - w) / 2, 0, w, dst_h};
}

Size ZoomedSize(int src_w, int src_h, int percent)
{
	return {src_w * percent / 100, src_h * percent / 100};
}

} // namespace yavcu
