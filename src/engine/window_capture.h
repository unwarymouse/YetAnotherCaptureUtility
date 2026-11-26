// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// The source id of the program's window and display capture (plan 21). Settings: "kind" ("window" or "display"), "hwnd" (the
// window's HWND as a number; 0 for none), "monitor" (1-based, in the order of engine/window_list.h's ListDisplays), "cursor".
inline constexpr const char *kWindowCaptureId = "yavcu_window_capture";

// Registers the source type; after obs_startup.
void RegisterWindowCapture();
// True when libobs-winrt.dll has every function the source uses and Windows has Windows Graphics Capture (Windows 10 1903 or
// later).
bool WindowCaptureAvailable();
// Plan 23: drops the program's reference to libobs-winrt.dll; after obs_shutdown (no window capture and no graphics thread
// left), so a later start of the engine in the same process loads it fresh. The next use loads it again.
void ReleaseWindowCapture();

} // namespace yavcu
