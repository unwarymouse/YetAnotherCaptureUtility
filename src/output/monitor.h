// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// Refresh rate of the monitor the window is mostly on; 0 when unknown.
double MonitorRefreshHz(void *hwnd);

// The same monitor's exact rate from its display path (QueryDisplayConfig: 59.94 for a 59.94 Hz mode, which MonitorRefreshHz
// gives as the whole number 59); 0 when unknown.
double MonitorExactRefreshHz(void *hwnd);

// The rate at which the desktop is composed (DWM's refresh period, DwmGetCompositionTimingInfo for the whole desktop); 0
// when unknown. It is the rate a windowed present is paced at, and it can differ from MonitorRefreshHz: DWM composes at one
// rate (here the primary monitor's 60 Hz) while a slower panel (a 42 Hz mode on another monitor) scans out at its own, so
// that about 18 of every 60 composed frames never reach that panel. MonitorRefreshHz is what the owner's screen shows;
// this is the rate the output thread is woken at.
double CompositionRefreshHz();

} // namespace yavcu
