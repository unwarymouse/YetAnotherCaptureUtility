// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QRect>
#include <QString>
#include <QStringList>
#include <functional>
#include <string>
#include "core/frame_message.h"
#include "core/settings.h"

class MainWindow;
class QApplication;

struct ViewerOptions {
	QString data_folder;        // yavcu.log, yavcu.previous.log and plugin_config live here
	QString settings_folder;    // yavcu.ini lives here; empty: the data folder (the checks)
	QString legacy_settings_path; // a settings.json of the older versions to migrate when there is no
				      // yavcu.ini; empty: no migration (the checks)
	bool force_muted = false;   // checks only: start muted whatever the settings say
	bool no_activate = false;   // checks only: show without taking the keyboard focus
	int close_after_ms = 0;     // checks only: close the window by itself after this time
	// Checks only: runs just before the window closes itself (with close_after_ms): 500 ms before
	// that time, and the close follows 500 ms after it returns, so what it changes has settled when
	// the window saves its settings.
	std::function<void(MainWindow &)> before_close;
	bool system_plugins = false;  // the normal start: third-party plugins of %ProgramData% and the installed OBS (plan 14)
	QString check_plugin_folder;  // checks only: a plugin folder searched instead (empty: none)
};

// What a check needs to know about one run of the viewer. Filling it changes nothing the window does;
// a run that fills it shows no message box (their cause is in the report instead).
struct ViewerReport {
	bool settings_existed = false; // yavcu.ini was there before the run
	yavcu::LoadResult load = yavcu::LoadResult::Missing;
	bool migrated = false;         // the settings came from the legacy settings.json
	bool save_failure_shown = false; // the window said "The settings could not be saved."
	QStringList notices;           // the texts of the notices the window would have shown in a message box
	QString engine_error;          // not empty when the engine did not start (no window was shown)
	QString device_name;           // the capture device the window chose or restored
	QRect frame_geometry;          // the window's frame, with its decorations, when it closed
	QRect screen_available;        // the available geometry of the window's screen then
	quint64 frames_presented = 0;  // frames the window presented in the whole run
	yavcu::Settings settings_at_close; // the window's settings after it closed (what it saved)
	bool first_start_choice = false; // the first-start device choice ran
	bool geometry_restored = false;  // the saved window geometry was applied (else the default size)
	// Loss over the whole run: frames the frame tap handed off, the output stage's dropped frames,
	// and the frame tap's own counters.
	quint64 handed_off = 0;
	quint64 output_dropped = 0;
	yavcu::IFrameSource::SourceLoss loss;
	// For the frame-count rule: the time from the start of the capture to the first presented frame
	// (-1: none), that frame's NowNs() (0: none), NowNs() when the window closed and stopped its
	// output, the source's frame interval from the capture timestamps (0: unknown), and the monitor the
	// window was on with its refresh rate.
	qint64 first_picture_ms = -1;
	quint64 first_present_ns = 0;
	quint64 closed_ns = 0;
	quint64 capture_interval_ns = 0;
	std::string monitor;
	double refresh_hz = 0.0;
	QString gpu_notice; // the GPU notice given to the window (plan 23); empty: none
};

// Loads the settings, starts the engine, shows the window, runs until it is closed, stops the
// engine. Returns the process exit code. *window_report, when not null, receives what a check
// needs to know (see ViewerReport). *restart, when not null, is set to whether the owner asked to restart the program (plan 23:
// Video > Preferred GPU's Yes; plan 25: a profile loaded). *restart_failure_text, when not null, gets the box's text main shows
// when the restart fails (plan 25; empty: Preferred GPU's).
int RunViewer(QApplication &app, const ViewerOptions &options, ViewerReport *window_report, bool *restart = nullptr,
	      QString *restart_failure_text = nullptr);
