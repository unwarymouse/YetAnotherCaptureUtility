// SPDX-License-Identifier: GPL-2.0-or-later
// What the main window and the preview window (plan 13) share besides the Video menu: the saved geometry's rules, the switch
// into and out of fullscreen, whether frames reach the output, and the frame generation request.
#pragma once
#include <QByteArray>
#include <QRect>
#include <QString>
#include <QtGlobal>
#include <cstdint>
#include "core/frame_stats.h"
#include "core/framegen.h"

class QScreen;
class QWidget;

namespace yavcu {
class OutputStage;
struct Settings;
}

// Restores a saved geometry (QWidget::saveGeometry) on a window whose native window does not exist yet, as Qt expects. One
// that lies mostly outside every screen is not used, before and after restoreGeometry (which itself moves a window that would
// be lost onto a screen, keeping its size). True when it was applied; *saved_frame gets the frame rectangle the blob holds.
bool RestoreGeometryOnScreen(QWidget &window, const QByteArray &geometry, QRect *saved_frame);

// The checks that build.bat runs (not the live and first-run checks, not the viewer): the display a window that goes fullscreen
// is moved to first, so that a check's fullscreen window does not cover the owner's screen. Null (the default): fullscreen
// stays on the window's own display. The window goes back where it was when it leaves fullscreen.
void SetCheckFullscreenScreen(QScreen *screen);
QScreen *CheckFullscreenScreen();

// Fullscreen and back without show(), which may activate the window (a check's window must not take the keyboard focus); the
// window is visible already, or is shown later in this state. Keeps what was there before: maximized or not, and the geometry
// that closing in fullscreen saves.
class FullscreenState {
public:
	// What fullscreen leaves behind: maximized or not, and the geometry. Taken before anything of the window is hidden.
	void remember(const QWidget &window);
	void enter(QWidget &window); // after remember()
	void leave(QWidget &window);
	// What the window's geometry setting gets: in fullscreen, the geometry it had when fullscreen was entered.
	QByteArray geometryToSave(const QWidget &window) const;

private:
	bool was_maximized_ = false;
	QByteArray normal_geometry_;
	bool moved_ = false; // moved to CheckFullscreenScreen() for fullscreen; home_geometry_ is where it goes back
	QRect home_geometry_;
};

// Whether frames are flowing to a window's output (plan 12): one was presented in the last second or, with a frame rate limit,
// frames reached the output (presented or held back) since the last call or within the last second. At 1 fps the limit
// presents once a second, so the presents alone would show a stream that runs as lost. Called at every poll.
class OutputFlow {
public:
	bool presentedRecently(const yavcu::StatsSnapshot &s, uint64_t now_ns);

private:
	quint64 reached_count_ = 0;
	uint64_t reached_grown_ns_ = 0;
};

// Asks the output stage for frame generation when the mode and the two rates say so (DecideGeneration; the capture rate from
// the stage's capture timestamps) and the request differs from *requested. A generator that could not start or stopped while
// generation is wanted: *failed becomes true (no new attempt until the mode is changed), the stage is asked for Off, and the
// error is returned to be said once. Empty otherwise. min_capture_fps: the lowest capture rate to judge by (0: none), see
// TwoFieldPictureRate.
QString UpdateGeneration(yavcu::OutputStage &stage, yavcu::FrameGenMode mode, int target_fps, double monitor_hz,
			 yavcu::GenerationRequest *requested, bool *wanted, bool *failed, double min_capture_fps = 0.0);

// Plan 26: with a two-field deinterlacing mode on a capture device (or the test pattern), the pictures' rate is twice the device's
// chosen rate, but the stage measures the device's own rate while the picture is still (equal fields send no second picture). That
// rate, for UpdateGeneration's min_capture_fps, so Auto does not turn x2 on and off as the picture stops and moves; 0 otherwise
// (no two-field mode, another capture, or the device's default rate, which is not known here).
double TwoFieldPictureRate(const yavcu::Settings &s);
