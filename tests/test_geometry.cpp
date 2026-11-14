// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/geometry.h"

using yavcu::FitRect;
using yavcu::Rect;
using yavcu::Size;
using yavcu::ZoomedSize;

TEST(fit_same_size_fills)
{
	CHECK(FitRect(1920, 1080, 1920, 1080, true) == (Rect{0, 0, 1920, 1080}));
}

TEST(fit_wide_picture_in_taller_window_adds_top_and_bottom_bars)
{
	// 16:9 picture on the 1680x1260 monitor: 1680 wide, 945 high, centred.
	CHECK(FitRect(1920, 1080, 1680, 1260, true) == (Rect{0, 157, 1680, 945}));
}

TEST(fit_narrow_picture_in_wide_window_adds_side_bars)
{
	CHECK(FitRect(640, 480, 1920, 1080, true) == (Rect{240, 0, 1440, 1080}));
}

TEST(fit_without_aspect_stretches)
{
	CHECK(FitRect(640, 480, 1920, 1080, false) == (Rect{0, 0, 1920, 1080}));
}

TEST(fit_with_a_zero_size_is_empty)
{
	CHECK(FitRect(0, 1080, 1920, 1080, true) == (Rect{0, 0, 0, 0}));
	CHECK(FitRect(1920, 1080, 0, 0, true) == (Rect{0, 0, 0, 0}));
}

TEST(zoom_scales_by_percent)
{
	CHECK(ZoomedSize(1920, 1080, 50) == (Size{960, 540}));
	CHECK(ZoomedSize(1920, 1080, 100) == (Size{1920, 1080}));
	CHECK(ZoomedSize(1920, 1080, 200) == (Size{3840, 2160}));
}
