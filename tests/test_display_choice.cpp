// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/display_choice.h"
#include <vector>

using yavcu::PlaceOnDisplay;
using yavcu::PreferredDisplayIndex;
using yavcu::Rect;
using yavcu::ScreenHolding;

TEST(display_auto_chooses_nothing)
{
	CHECK_EQ(PreferredDisplayIndex(0, 2, 0), -1);
}

TEST(display_1_is_the_primary_wherever_it_is_in_the_list)
{
	CHECK_EQ(PreferredDisplayIndex(1, 2, 0), 0);
	CHECK_EQ(PreferredDisplayIndex(1, 2, 1), 1);
	CHECK_EQ(PreferredDisplayIndex(1, 1, 0), 0);
}

TEST(display_2_is_the_first_screen_that_is_not_the_primary)
{
	CHECK_EQ(PreferredDisplayIndex(2, 2, 0), 1);
	CHECK_EQ(PreferredDisplayIndex(2, 2, 1), 0);
	CHECK_EQ(PreferredDisplayIndex(2, 3, 0), 1);
	CHECK_EQ(PreferredDisplayIndex(2, 3, 1), 0);
}

TEST(display_2_missing_falls_back_to_the_primary)
{
	CHECK_EQ(PreferredDisplayIndex(2, 1, 0), 0);
}

TEST(display_unknown_preference_or_no_screens_chooses_nothing)
{
	CHECK_EQ(PreferredDisplayIndex(3, 2, 0), -1);
	CHECK_EQ(PreferredDisplayIndex(-1, 2, 0), -1);
	CHECK_EQ(PreferredDisplayIndex(1, 0, -1), -1);
}

TEST(display_screen_holding_picks_the_largest_overlap)
{
	const std::vector<Rect> screens = {{0, 0, 1920, 1080}, {1920, 0, 1920, 1080}};
	CHECK_EQ(ScreenHolding({100, 100, 800, 600}, screens), 0);
	CHECK_EQ(ScreenHolding({2000, 100, 800, 600}, screens), 1);
	CHECK_EQ(ScreenHolding({1500, 100, 800, 600}, screens), 0); // 420 wide on the first, 380 on the second
	CHECK_EQ(ScreenHolding({5000, 5000, 800, 600}, screens), -1);
}

TEST(display_place_keeps_the_offset_on_the_target)
{
	const Rect from{0, 0, 1920, 1080};
	const Rect target{1920, 0, 1920, 1040};
	const Rect placed = PlaceOnDisplay({100, 50, 800, 600}, from, target);
	CHECK(placed == (Rect{2020, 50, 800, 600}));
}

TEST(display_place_clamps_onto_the_target)
{
	const Rect from{0, 0, 3840, 2160};
	const Rect target{3840, 0, 1920, 1040};
	const Rect placed = PlaceOnDisplay({3000, 1500, 800, 600}, from, target); // offset 3000,1500 does not fit
	CHECK(placed == (Rect{3840 + 1920 - 800, 1040 - 600, 800, 600}));
}

TEST(display_place_shrinks_a_frame_larger_than_the_target)
{
	const Rect from{0, 0, 3840, 2160};
	const Rect target{0, 0, 1280, 720};
	const Rect placed = PlaceOnDisplay({100, 100, 2000, 1500}, from, target);
	CHECK(placed == (Rect{0, 0, 1280, 720}));
}

TEST(display_place_with_no_known_display_centres)
{
	const Rect target{1920, 0, 1920, 1040};
	const Rect placed = PlaceOnDisplay({-5000, -5000, 800, 600}, Rect{}, target);
	CHECK(placed == (Rect{1920 + (1920 - 800) / 2, (1040 - 600) / 2, 800, 600}));
}
