// SPDX-License-Identifier: GPL-2.0-or-later
// The windows and displays a capture can take (plan 21).
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "core/window_match.h"

namespace yavcu {

// The visible, uncloaked top-level windows with a title that are neither owned nor tool windows, in z-order (the first is the
// topmost), with their class and the file name of their program. This process's own windows are left out unless include_own
// (the checks capture windows they make themselves); with own_class set, only the own windows of that class are listed (the UI
// check's process has other windows of the same program, which a match by program alone would otherwise find).
std::vector<WindowInfo> ListWindows(bool include_own = false, const std::string &own_class = std::string());
// The window's title as UTF-8 (GetWindowTextW); empty when it has none or is not a window.
std::string WindowTitle(HWND window);
// "Display N (WxH)" for each display in the program's display order (core/display_choice): the primary display first, then the
// others in the order Windows enumerates them.
std::vector<std::string> ListDisplays();
// The display `index` (1-based, in ListDisplays's order); null when there is no such display.
HMONITOR DisplayMonitor(int index);

} // namespace yavcu
