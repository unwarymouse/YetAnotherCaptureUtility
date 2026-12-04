// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/picture_click.h"

namespace yavcu {

PictureClick DecidePictureClick(const PictureClickSituation &s)
{
	if (!s.always_on_top || !s.other_program_focused || !s.pointer_on_picture)
		return PictureClick::Normal;
	return s.focused_window_below ? PictureClick::PassThrough : PictureClick::Ignore;
}

const char *PictureClickName(PictureClick click)
{
	switch (click) {
	case PictureClick::PassThrough:
		return "pass through";
	case PictureClick::Ignore:
		return "ignore";
	case PictureClick::Normal:
	default:
		return "normal";
	}
}

const char *OnTopClickNoticeTitle()
{
	return "Always on Top";
}

const char *OnTopClickNoticeText()
{
	return "While another program has the focus, a click on the picture goes to that program's window under it, and that "
	       "program keeps the focus, so a game under this window can be played. Where that program's window is not under the "
	       "picture, the click does nothing. To use this window again, click its title bar, menus or status bar, or switch to "
	       "it with Alt+Tab (in fullscreen, Alt+Tab or the taskbar).\n\nThis message is shown once.";
}

} // namespace yavcu
