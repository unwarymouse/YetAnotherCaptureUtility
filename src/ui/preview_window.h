// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QElapsedTimer>
#include <QMainWindow>
#include <QString>
#include <QTimer>
#include <cstdint>
#include <memory>
#include <vector>
#include "core/crop.h"
#include "core/frame_stats.h"
#include "core/framegen.h"
#include "core/renderer.h"
#include "core/scaling.h"
#include "core/settings.h"
#include "ui/video_menu.h"
#include "ui/window_shared.h"

class MainWindow;
class QAction;
class QLabel;
class QStackedWidget;
class VideoWidget;

namespace yavcu {
class Engine;
class OutputStage;
} // namespace yavcu

// View > Preview Window (plan 13): a second window with the same live capture and video settings of its own (frame
// generation, the frame rate limit, VSync, scaling). Crop and Keep Aspect Ratio follow the main window. It has no status bar:
// its messages go to the main window's, prefixed "Preview: ", and its one-time notices are the main window's.
class PreviewWindow : public QMainWindow {
	Q_OBJECT
public:
	// Made and owned by the main window; draws the preview source into its picture widget with an output stage of its own.
	// show_without_activating (a check's window): shown without taking the keyboard focus.
	PreviewWindow(MainWindow &owner, yavcu::Engine &engine, bool show_without_activating);
	~PreviewWindow() override;
	// The main window's crop or Keep Aspect Ratio changed: applied to the preview's output at once.
	void followCrop(const yavcu::Crop &crop);
	void followKeepAspect(bool keep);
	// The main window's capture restarted: the old source's rate is forgotten (OutputStage::clearCaptureIntervals), so Auto frame
	// generation follows the new one.
	void followCaptureRestart();
	// Plan 16: the main window's renderer; checks: Direct3D 12 made to fail; the renderer in use ("Direct3D 11", "Direct3D 12").
	void followRenderer(yavcu::Renderer renderer);
	void failRendererForCheck(yavcu::RendererFailPoint point);
	QString rendererForCheck() const;
	yavcu::Renderer rendererInUse() const; // the renderer of the preview's output now built (OutputStage::rendererInUse)
	uint64_t buildCountForCheck() const;   // checks: the preview's output builds (OutputStage::buildCount)
	yavcu::GeneratorQuality generatorQualityForCheck() const; // checks: the flow scale and Performance Mode the preview's stage was given
	// Copy Settings from Main Window: the preview's video settings become the main window's.
	void copyFromMain();
	yavcu::StatsSnapshot stats() const; // the preview stage's (checks)
	// Checks: a copy of the next new frame as the preview presents it (OutputStage::captureFrame).
	bool captureFrameForCheck(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height, uint32_t timeout_ms);
	bool frameGenerationActive() const; // the preview stage's
	// Checks: the scaling filter (an int value of yavcu::ScalingFilter; -1 none) fails whenever the preview's output builds it
	// (OutputStage::failScalingFilterForCheck), as MainWindow::failScalingFilterForCheck does for the main window's.
	void failScalingFilterForCheck(int filter);
	// The main window closes: stop without changing Settings::preview.open (its geometry and fullscreen are stored).
	void shutDown();
	// The session ends (logoff or shutdown): the window's geometry and fullscreen into the settings; nothing is stopped.
	void storeWindowForSession();
	// A popup of its menu bar is open, or the bar is in its keyboard mode: a notice of the main window must wait.
	bool menuInUse() const;

signals:
	void closedByUser(); // its close button or View > Close Preview

protected:
	void closeEvent(QCloseEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;

private:
	void buildMenus();
	VideoMenuActions videoActions();
	void poll();
	void showPage(QWidget *page);
	void toggleFullscreen();
	// The video settings' changes, as the main window's apply functions with the shared rules.
	void applyFrameGenMode(yavcu::FrameGenMode mode);
	void applyFrameRateLimit(int fps);
	void applyTargetFps(int target_fps);
	void applyFlowScale(int percent);
	void applyPerformanceMode(bool on);
	void applyVsync(bool on);
	void applyScalingFilter(yavcu::ScalingFilter filter);
	void applySharpness(int sharpness);
	void applyScaleFactor(yavcu::ScaleMode mode, int percent);
	// Every entry's tick from the settings (after Copy Settings from Main Window).
	void updateTicks();
	void updateFrameGeneration();
	void updateDriverPresent(); // plan 18: driver presents while Driver is chosen and the window is fullscreen
	double monitorHz() const; // the monitor the picture is on, read again at most once a second
	// A message on the main window's status bar, prefixed "Preview: ".
	void say(const QString &text, int timeout_ms = 3000);
	// The view's video fields into Settings::preview, and a save.
	void store();
	// The window's geometry and fullscreen into Settings::preview.
	void storeWindow();
	// The poll and the output stage stop, then the preview source is turned off.
	void stopOutput();

	MainWindow &owner_;
	yavcu::Engine &engine_;
	yavcu::Settings view_; // PreviewView of the main window's settings: what the preview's menus and output work with

	std::unique_ptr<yavcu::OutputStage> stage_;
	bool stage_ok_ = false;
	bool frames_on_ = false; // the preview source is on
	bool closed_ = false;    // closed or shut down: the output has stopped
	bool scaling_notice_queued_ = false; // a scaling notice is queued on the main window

	QStackedWidget *stack_ = nullptr;
	QLabel *message_ = nullptr;
	VideoWidget *video_ = nullptr;
	QAction *fullscreen_action_ = nullptr;
	QAction *vsync_action_ = nullptr;
	QAction *sharpness_action_ = nullptr;

	QTimer poll_timer_;
	QElapsedTimer open_clock_; // since the output started: "No picture" only after its first second
	OutputFlow output_flow_;
	FullscreenState fullscreen_state_;
	mutable double monitor_hz_ = 0.0;
	mutable QElapsedTimer monitor_hz_clock_;
	yavcu::GenerationRequest requested_; // what the output stage was last asked for
	bool gen_wanted_ = false;            // the output stage was last asked for frame generation
	bool gen_failed_ = false;            // the generator could not run: no new attempt until the mode is changed
};
