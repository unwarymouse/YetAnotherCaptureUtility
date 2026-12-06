// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
#include "core/framegen.h"
#include "core/record_presets.h"
#include "core/renderer.h"
#include "core/scaling.h"

namespace yavcu {
class Engine;
}

struct UiCheckOptions {
	QString report_path;
	bool live = false;   // false: test pattern; true: a real capture device
	int seconds = 4;     // measuring time after a 2 second warm-up
	QString device_text; // live only: part of the device name; empty = first device
	// Live only (plan 21): part of a window's title; when it is not empty the first window whose title contains it (without
	// regard to case) is captured with its sound, in the place of a device.
	QString window_text;
	// Live only (plan 22): a game in the place of a device (exclusive with window_text). game_text empty: any fullscreen game; else
	// the first window whose title contains the text (console windows skipped), captured by game capture with the game's sound.
	bool game = false;
	QString game_text;
	// Live only: the rate to capture at, 1 to 240 fps: the enabled rate of the chosen resolution
	// closest to it. 0 = the first-start choice's rate.
	int fps = 0;
	// Live only: the frame generation mode of the window (the checks use no saved settings).
	yavcu::FrameGenMode framegen = yavcu::FrameGenMode::Off;
	// Live only: the window's preferred display (Settings::preferred_display): 0 automatic (Windows
	// chooses the screen, which differs from run to run), 1 the primary, 2 the next one.
	int display = 0;
	// Live only: the window's scaling filter (Settings::scaling); Bilinear, the default, when not given.
	yavcu::ScalingFilter scaling = yavcu::ScalingFilter::Bilinear;
	// Live only: the window's Adaptive target (Settings::framegen_target_fps): 0, the monitor's refresh rate (the default), or
	// 30 to 240.
	int target_fps = 0;
	// Live only: the window's frame rate limit (Settings::frame_rate_limit), 0 = none (plan 12); exclusive with frame generation.
	int frame_rate_limit = 0;
	// Live only: the window's renderer (Settings::renderer, plan 16); Direct3D 11, the default, when not given.
	yavcu::Renderer renderer = yavcu::Renderer::D3D11;
	// Live only: Video > Preferred GPU (Settings::gpu, plan 23); the engine was started on it by main. gpu_name is the adapter's
	// written name (empty: Automatic), gpu_asked the --gpu text for the report, gpu_number the menu's number (0 Automatic).
	QString gpu_name;
	QString gpu_asked = QStringLiteral("automatic");
	int gpu_number = 0;
	// Live only: the window is fullscreen (the View > Fullscreen action) during the warm-up and the measuring period and leaves
	// it before the checks that read the status bar (plan 18).
	bool fullscreen = false;
	// Live only: the window's Flow Scale and Performance Mode (Settings::framegen_quality, plan 20).
	int flow_scale = 100;
	bool performance = false;
	// Live only: the preview window is open during the warm-up and the measuring period (plan 13); its figures are printed and
	// judged beside the main window's, which stay as they are.
	bool preview = false;
	// Live only: 5 sync tests after the measuring period (plan 10).
	bool sync_test = false;
	// Live only: the measuring period is recorded with this encoder (High, MKV, plan 27); with sync_test the recording runs through
	// the sync tests too. The file's frames are judged and the file is deleted.
	bool record = false;
	yavcu::RecordEncoder record_encoder = yavcu::RecordEncoder::X264;
	bool test_plugins = false; // the test plugins are loaded (plan 14; yavcu-test-crash listed as crashed)
	// The check's game (yavcu_game_target.exe, plan 22) for the Game page's capture; ctest passes it (--game-target). The section's
	// "game found" line fails without it.
	QString game_target_path;
};

// Opens the real main window, lets it run, and checks what it shows. Uses a
// temporary settings folder and keeps the sound muted. Needs a running
// QApplication and a started Engine. Returns 0 when every check passed.
int RunUiCheck(yavcu::Engine &engine, const UiCheckOptions &options);
