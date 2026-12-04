// SPDX-License-Identifier: GPL-2.0-or-later
// What a click on the main window's picture does (2026-12-03, the owner's report: with Always on Top on over a game, a click
// meant for the game took the focus). No Windows here: the window reads the situation (ui/picture_click_win.h) and applies the
// answer.
#pragma once

namespace yavcu {

enum class PictureClick {
	Normal,      // the window takes the click, as any window does
	PassThrough, // the window lets it through to the window under it (WS_EX_LAYERED | WS_EX_TRANSPARENT)
	Ignore,      // the window drops it without taking the focus (MA_NOACTIVATEANDEAT)
};

struct PictureClickSituation {
	bool always_on_top = false;
	bool other_program_focused = false; // the foreground window is another program's
	bool pointer_on_picture = false;    // the mouse pointer is over the picture (not the title bar, menus or status bar)
	bool focused_window_below = false;  // the window a click there would reach, were this one not there, is the focused program's
};

// Normal without Always on Top, while this program has the focus, and off the picture (the title bar, the menus and the status
// bar are the way back to the window). On the picture while another program has the focus: PassThrough where that program's
// window is under it, else Ignore; either way that program keeps the focus.
PictureClick DecidePictureClick(const PictureClickSituation &s);
const char *PictureClickName(PictureClick click); // "normal", "pass through", "ignore"

// The one-time notice when Always on Top is turned on.
const char *OnTopClickNoticeTitle(); // "Always on Top"
const char *OnTopClickNoticeText();  // ends with "This message is shown once."

} // namespace yavcu
