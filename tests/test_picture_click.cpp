// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/picture_click.h"
#include <string>

using yavcu::PictureClick;
using yavcu::PictureClickSituation;

namespace {

PictureClickSituation Situation(bool on_top, bool other_focused, bool on_picture, bool focused_below)
{
	PictureClickSituation s;
	s.always_on_top = on_top;
	s.other_program_focused = other_focused;
	s.pointer_on_picture = on_picture;
	s.focused_window_below = focused_below;
	return s;
}

} // namespace

TEST(picture_click_normal_without_always_on_top)
{
	// Without Always on Top the window is under the focused program's when that one is used: a click on it is the owner's.
	for (int bits = 0; bits < 8; ++bits)
		CHECK(yavcu::DecidePictureClick(Situation(false, bits & 1, bits & 2, bits & 4)) == PictureClick::Normal);
}

TEST(picture_click_normal_while_this_program_has_the_focus)
{
	for (int bits = 0; bits < 4; ++bits)
		CHECK(yavcu::DecidePictureClick(Situation(true, false, bits & 1, bits & 2)) == PictureClick::Normal);
}

TEST(picture_click_normal_off_the_picture)
{
	// The title bar, the menus and the status bar take clicks: the way back to the window.
	CHECK(yavcu::DecidePictureClick(Situation(true, true, false, true)) == PictureClick::Normal);
	CHECK(yavcu::DecidePictureClick(Situation(true, true, false, false)) == PictureClick::Normal);
}

TEST(picture_click_passes_to_the_focused_program_under_it)
{
	CHECK(yavcu::DecidePictureClick(Situation(true, true, true, true)) == PictureClick::PassThrough);
}

TEST(picture_click_ignored_when_the_focused_program_is_not_under_it)
{
	CHECK(yavcu::DecidePictureClick(Situation(true, true, true, false)) == PictureClick::Ignore);
}

TEST(picture_click_names)
{
	CHECK_EQ(std::string(yavcu::PictureClickName(PictureClick::Normal)), std::string("normal"));
	CHECK_EQ(std::string(yavcu::PictureClickName(PictureClick::PassThrough)), std::string("pass through"));
	CHECK_EQ(std::string(yavcu::PictureClickName(PictureClick::Ignore)), std::string("ignore"));
}

TEST(picture_click_notice)
{
	CHECK_EQ(std::string(yavcu::OnTopClickNoticeTitle()), std::string("Always on Top"));
	const std::string text = yavcu::OnTopClickNoticeText();
	CHECK(text.find("another program has the focus") != std::string::npos);
	CHECK(text.find("title bar") != std::string::npos && text.find("Alt+Tab") != std::string::npos);
	CHECK(text.size() > 27 && text.compare(text.size() - 27, 27, "This message is shown once.") == 0);
}
