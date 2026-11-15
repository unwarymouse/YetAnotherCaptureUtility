// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
#include "core/framegen.h"

namespace yavcu {
class Engine;
}

struct UiCheckOptions {
	QString report_path;
	bool live = false;   // false: test pattern; true: a real capture device
	int seconds = 4;     // measuring time after a 2 second warm-up
	QString device_text; // live only: part of the device name; empty = first device
	// Live only: the rate to capture at, 1 to 240 fps: the enabled rate of the chosen resolution
	// closest to it. 0 = the first-start choice's rate.
	int fps = 0;
	// Live only: the frame generation mode of the window (the checks use no saved settings).
	yavcu::FrameGenMode framegen = yavcu::FrameGenMode::Off;
};

// Opens the real main window, lets it run, and checks what it shows. Uses a
// temporary settings folder and keeps the sound muted. Needs a running
// QApplication and a started Engine. Returns 0 when every check passed.
int RunUiCheck(yavcu::Engine &engine, const UiCheckOptions &options);
