// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/crop.h"
#include <algorithm>

namespace yavcu {

// One direction: the first value is limited to what leaves the minimum picture, then the second to what
// the first leaves. A size below the minimum is not cropped.
static void ClampPair(int *first, int *second, int size)
{
	if (size < kCropMinPicture) {
		*first = 0;
		*second = 0;
		return;
	}
	*first = std::clamp(*first, 0, size - kCropMinPicture);
	*second = std::clamp(*second, 0, size - kCropMinPicture - *first);
}

Crop ClampCrop(const Crop &crop, int src_w, int src_h)
{
	Crop c = crop;
	ClampPair(&c.left, &c.right, src_w);
	ClampPair(&c.top, &c.bottom, src_h);
	return c;
}

Size CroppedSize(const Crop &crop, int src_w, int src_h)
{
	const Crop c = ClampCrop(crop, src_w, src_h);
	return Size{src_w - c.left - c.right, src_h - c.top - c.bottom};
}

UvTransform CropUv(const Crop &crop, int src_w, int src_h)
{
	UvTransform uv;
	if (src_w <= 0 || src_h <= 0)
		return uv;
	const Crop c = ClampCrop(crop, src_w, src_h);
	uv.scale_u = float(src_w - c.left - c.right) / float(src_w);
	uv.scale_v = float(src_h - c.top - c.bottom) / float(src_h);
	uv.offset_u = float(c.left) / float(src_w);
	uv.offset_v = float(c.top) / float(src_h);
	return uv;
}

UvBounds CropUvBounds(const Crop &crop, int src_w, int src_h)
{
	UvBounds b;
	if (src_w <= 0 || src_h <= 0)
		return b;
	const Crop c = ClampCrop(crop, src_w, src_h);
	b.min_u = (float(c.left) + 0.5f) / float(src_w);
	b.min_v = (float(c.top) + 0.5f) / float(src_h);
	b.max_u = (float(src_w - c.right) - 0.5f) / float(src_w);
	b.max_v = (float(src_h - c.bottom) - 0.5f) / float(src_h);
	return b;
}

} // namespace yavcu
