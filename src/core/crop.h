// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/geometry.h"

namespace yavcu {

// Pixels trimmed from each edge of the captured picture before it is shown.
struct Crop {
	int left = 0, top = 0, right = 0, bottom = 0;
	bool operator==(const Crop &) const = default;
	bool none() const { return !left && !top && !right && !bottom; }
};

constexpr int kCropMax = 8192;      // the largest value a setting may hold
constexpr int kCropMinPicture = 16; // what a crop always leaves, in each direction

// The crop as it applies to a src_w x src_h picture: negative values become 0, each value is at most
// (size - kCropMinPicture), and when two opposite values together leave less than kCropMinPicture, the
// second one (right, bottom) is reduced. A picture smaller than kCropMinPicture in a direction is not
// cropped in that direction.
Crop ClampCrop(const Crop &crop, int src_w, int src_h);

// The size left by ClampCrop(crop, src_w, src_h).
Size CroppedSize(const Crop &crop, int src_w, int src_h);

// The cropped area in texture coordinates: scale and offset for a coordinate that runs 0..1 over the
// whole picture (u' = u * scale_u + offset_u). No crop gives 1, 1, 0, 0.
struct UvTransform {
	float scale_u = 1.0f, scale_v = 1.0f, offset_u = 0.0f, offset_v = 0.0f;
};
UvTransform CropUv(const Crop &crop, int src_w, int src_h);

// The texture coordinates the sampler may use for a cropped picture: the crop's area shrunk by half a
// texel on each side, so that bilinear filtering never mixes in a row or column that was cut away. No crop
// gives half a texel inside the texture's edge; a size of 0 gives 0, 0, 1, 1.
struct UvBounds {
	float min_u = 0.0f, min_v = 0.0f, max_u = 1.0f, max_v = 1.0f;
};
UvBounds CropUvBounds(const Crop &crop, int src_w, int src_h);

} // namespace yavcu
