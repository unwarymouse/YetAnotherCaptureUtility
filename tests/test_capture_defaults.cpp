// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/capture_defaults.h"

using yavcu::ParseResolution;
using yavcu::PickDefaultInterval;
using yavcu::PickDefaultResolution;

TEST(resolution_text_parses)
{
	int w = 0, h = 0;
	CHECK(ParseResolution("1920x1080", &w, &h));
	CHECK_EQ(w, 1920);
	CHECK_EQ(h, 1080);
	CHECK(!ParseResolution("abc", &w, &h));
	CHECK(!ParseResolution("1920x", &w, &h));
	CHECK(!ParseResolution("0x1080", &w, &h));
}

TEST(default_resolution_prefers_1080p)
{
	CHECK_EQ(PickDefaultResolution({"640x480", "3840x2160", "1920x1080", "1280x720"}), std::string("1920x1080"));
}

TEST(default_resolution_is_the_largest_without_1080p)
{
	CHECK_EQ(PickDefaultResolution({"640x480", "1280x720", "720x480"}), std::string("1280x720"));
}

TEST(default_resolution_is_empty_without_usable_entries)
{
	CHECK_EQ(PickDefaultResolution({}), std::string(""));
	CHECK_EQ(PickDefaultResolution({"abc"}), std::string(""));
}

TEST(default_interval_prefers_30_fps)
{
	CHECK_EQ(PickDefaultInterval({166666, 333333, 400000}), 333333ll);
}

TEST(default_interval_is_the_closest_to_30_fps)
{
	CHECK_EQ(PickDefaultInterval({166666, 200000}), 200000ll);
}

TEST(default_interval_is_30_fps_for_an_empty_list)
{
	CHECK_EQ(PickDefaultInterval({}), 333333ll);
}
