// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QRect>
#include <QString>
#include "core/settings.h"

class QApplication;

struct ViewerOptions {
	QString data_folder;        // settings.json, yavcu.log, plugin_config live here
	bool force_muted = false;   // checks only: start muted whatever the settings say
	bool no_activate = false;   // checks only: show without taking the keyboard focus
	int close_after_ms = 0;     // checks only: close the window by itself after this time
};

// What a check needs to know about one run of the viewer. Filling it changes nothing the window does;
// a run that fills it shows no message box (their cause is in the report instead).
struct ViewerReport {
	bool settings_existed = false; // settings.json was there before the run
	yavcu::LoadResult load = yavcu::LoadResult::Missing;
	QString engine_error;          // not empty when the engine did not start (no window was shown)
	QString device_name;           // the capture device the window chose or restored
	QRect frame_geometry;          // the window's frame, with its decorations, when it closed
	QRect screen_available;        // the available geometry of the window's screen then
	quint64 frames_presented = 0;  // frames the window presented in the whole run
	yavcu::Settings settings_at_close; // the window's settings after it closed (what it saved)
};

// Loads the settings, starts the engine, shows the window, runs until it is closed, stops the
// engine. Returns the process exit code. *window_report, when not null, receives what a check
// needs to know (see ViewerReport).
int RunViewer(QApplication &app, const ViewerOptions &options, ViewerReport *window_report);
