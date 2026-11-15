// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/crop.h"
#include "core/geometry.h"

using yavcu::Crop;
using yavcu::CroppedSize;
using yavcu::CropUv;
using yavcu::ClampCrop;
using yavcu::CropUvBounds;
using yavcu::Size;
using yavcu::UvBounds;
using yavcu::UvTransform;

TEST(crop_none_leaves_the_picture)
{
	const Crop none;
	CHECK(ClampCrop(none, 1920, 1080) == Crop{});
	CHECK(CroppedSize(none, 1920, 1080) == (Size{1920, 1080}));
	const UvTransform uv = CropUv(none, 1920, 1080);
	CHECK_NEAR(uv.scale_u, 1.0f, 1e-6f);
	CHECK_NEAR(uv.scale_v, 1.0f, 1e-6f);
	CHECK_NEAR(uv.offset_u, 0.0f, 1e-6f);
	CHECK_NEAR(uv.offset_v, 0.0f, 1e-6f);
	CHECK(none.none());
}

TEST(crop_trims_each_edge)
{
	const Crop crop{10, 20, 30, 40};
	CHECK(ClampCrop(crop, 1920, 1080) == crop);
	CHECK(!crop.none());
	CHECK(CroppedSize(crop, 1920, 1080) == (Size{1880, 1020}));
	const UvTransform uv = CropUv(crop, 1920, 1080);
	CHECK_NEAR(uv.scale_u, 1880.0f / 1920.0f, 1e-6f);
	CHECK_NEAR(uv.scale_v, 1020.0f / 1080.0f, 1e-6f);
	CHECK_NEAR(uv.offset_u, 10.0f / 1920.0f, 1e-6f);
	CHECK_NEAR(uv.offset_v, 20.0f / 1080.0f, 1e-6f);
}

TEST(crop_negative_values_are_zero)
{
	CHECK(ClampCrop(Crop{-5, -1, -100, -2}, 1920, 1080) == Crop{});
}

TEST(crop_one_value_is_limited_to_the_size_minus_sixteen)
{
	const Crop c = ClampCrop(Crop{5000, 0, 0, 0}, 1920, 1080);
	CHECK_EQ(c.left, 1904);
	CHECK_EQ(c.right, 0);
	CHECK_EQ(CroppedSize(Crop{5000, 0, 0, 0}, 1920, 1080).w, 16);
	CHECK_EQ(CroppedSize(Crop{5000, 0, 0, 0}, 1920, 1080).h, 1080);
}

TEST(crop_opposite_values_reduce_the_second_one)
{
	const Crop c = ClampCrop(Crop{1000, 600, 1000, 600}, 1920, 1080);
	CHECK_EQ(c.left, 1000);
	CHECK_EQ(c.right, 904);
	CHECK_EQ(c.top, 600);
	CHECK_EQ(c.bottom, 464);
	CHECK(CroppedSize(Crop{1000, 600, 1000, 600}, 1920, 1080) == (Size{16, 16}));
}

TEST(crop_a_picture_smaller_than_the_minimum_is_not_cropped)
{
	CHECK(ClampCrop(Crop{4, 4, 4, 4}, 12, 12) == Crop{});
	CHECK(CroppedSize(Crop{4, 4, 4, 4}, 12, 12) == (Size{12, 12}));
}

TEST(crop_zero_size_gives_no_crop_and_identity_uv)
{
	CHECK(ClampCrop(Crop{4, 4, 4, 4}, 0, 0) == Crop{});
	CHECK(CroppedSize(Crop{4, 4, 4, 4}, 0, 0) == (Size{0, 0}));
	const UvTransform uv = CropUv(Crop{4, 4, 4, 4}, 0, 0);
	CHECK_NEAR(uv.scale_u, 1.0f, 1e-6f);
	CHECK_NEAR(uv.scale_v, 1.0f, 1e-6f);
	CHECK_NEAR(uv.offset_u, 0.0f, 1e-6f);
	CHECK_NEAR(uv.offset_v, 0.0f, 1e-6f);
}

TEST(crop_bounds_keep_half_a_texel_inside_the_crop)
{
	const UvBounds none = CropUvBounds(Crop{}, 1920, 1080);
	CHECK_NEAR(none.min_u, 0.5f / 1920.0f, 1e-6f);
	CHECK_NEAR(none.min_v, 0.5f / 1080.0f, 1e-6f);
	CHECK_NEAR(none.max_u, 1919.5f / 1920.0f, 1e-6f);
	CHECK_NEAR(none.max_v, 1079.5f / 1080.0f, 1e-6f);
	const UvBounds b = CropUvBounds(Crop{10, 20, 30, 40}, 1920, 1080);
	CHECK_NEAR(b.min_u, 10.5f / 1920.0f, 1e-6f);
	CHECK_NEAR(b.min_v, 20.5f / 1080.0f, 1e-6f);
	CHECK_NEAR(b.max_u, 1889.5f / 1920.0f, 1e-6f);
	CHECK_NEAR(b.max_v, 1039.5f / 1080.0f, 1e-6f);
}

TEST(crop_bounds_of_a_zero_size_are_the_whole_texture)
{
	const UvBounds b = CropUvBounds(Crop{4, 4, 4, 4}, 0, 0);
	CHECK_NEAR(b.min_u, 0.0f, 1e-6f);
	CHECK_NEAR(b.min_v, 0.0f, 1e-6f);
	CHECK_NEAR(b.max_u, 1.0f, 1e-6f);
	CHECK_NEAR(b.max_v, 1.0f, 1e-6f);
}
