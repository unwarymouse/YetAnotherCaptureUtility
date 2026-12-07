// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/preview_window.h"
#include <QAction>
#include <QCloseEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <algorithm>
#include <string>
#include "core/adaptive.h"
#include "core/clock.h"
#include "core/frame_limit.h"
#include "core/status_text.h"
#include "engine/engine.h"
#include "output/d3d11_presenter.h"
#include "output/monitor.h"
#include "output/output_stage.h"
#include "ui/main_window.h"
#include "ui/video_widget.h"

using namespace yavcu;

PreviewWindow::PreviewWindow(MainWindow &owner, Engine &engine, bool show_without_activating)
	: owner_(owner), engine_(engine)
{
	setWindowTitle(tr("Preview - Yet Another Video Capture Utility"));
	// Qt reads this when it creates the native window, which happens below (the output stage needs the picture's handle).
	if (show_without_activating)
		setAttribute(Qt::WA_ShowWithoutActivating);
	Settings &main = owner_.settings_;
	// The first open copies the main window's video settings; after that the preview keeps its own.
	if (!main.preview.initialized)
		CopyMainVideoToPreview(&main);
	view_ = PreviewView(main);

	// The picture and, while nothing reaches the output, the "No picture" page. The stack is the central widget before the
	// picture's native window is created for the output stage, so no native window is reparented later.
	stack_ = new QStackedWidget(this);
	stack_->setObjectName(QStringLiteral("previewStack"));
	video_ = new VideoWidget(stack_);
	video_->setObjectName(QStringLiteral("previewPicture"));
	video_->setFocusPolicy(Qt::ClickFocus);
	message_ = new QLabel(tr("No picture"), stack_);
	message_->setObjectName(QStringLiteral("previewMessage"));
	message_->setAlignment(Qt::AlignCenter);
	message_->setWordWrap(true);
	// The accessible name stays the label's text, so a screen reader reads the message itself.
	message_->setAccessibleDescription(tr("Preview status"));
	message_->setFocusPolicy(Qt::TabFocus);
	stack_->addWidget(video_);
	stack_->addWidget(message_);
	setCentralWidget(stack_);
	buildMenus();

	// The saved geometry is restored before the native window exists, by the main window's rules (one that lies mostly
	// outside every screen is not used).
	QRect saved_frame;
	const bool restored = RestoreGeometryOnScreen(*this, main.preview.window_geometry, &saved_frame);

	engine_.setPreviewFrames(true);
	frames_on_ = true;
	stage_ = std::make_unique<OutputStage>(engine_.previewFrames(), std::make_unique<D3D11Presenter>(engine_.adapterIndex()));
	stage_->setLog([this](const std::string &text) { engine_.log("preview: " + text); });
	std::string error;
	stage_->setRenderer(main.renderer); // the preview follows the main window (plan 16)
	stage_ok_ = stage_->start(reinterpret_cast<void *>(video_->winId()), &error);
	if (!stage_ok_) {
		engine_.log("preview: the output could not start: " + error);
		message_->setText(tr("The %1 output could not start.\n%2")
					  .arg(QString::fromLatin1(stage_->apiName()), QString::fromStdString(error)));
		stack_->setCurrentWidget(message_);
	}
	stage_->setKeepAspect(view_.keep_aspect);
	stage_->setVsync(view_.vsync);
	stage_->setFrameRateLimit(view_.frame_rate_limit);
	stage_->setCrop(owner_.crop());
	stage_->setScaling(ScalingChoiceOf(view_));
	stage_->setGeneratorQuality(view_.framegen_quality);
	connect(video_, &VideoWidget::pixelSizeChanged, this, [this](int w, int h) { stage_->resize((uint32_t)w, (uint32_t)h); });
	connect(video_, &VideoWidget::repaintNeeded, this, [this] { stage_->requestRedraw(); });
	connect(video_, &VideoWidget::doubleClicked, this, &PreviewWindow::toggleFullscreen);

	// Without a usable saved geometry: a 640x360 picture area, 40 pixels right of and below the main window's top-left corner
	// (a window's position is that of its frame).
	if (!restored) {
		resize(640, 360 + menuBar()->sizeHint().height());
		move(owner_.pos() + QPoint(40, 40));
	}
	// Fullscreen as it was when the preview last closed; the geometry above is what leaving it gives back.
	if (main.preview.fullscreen) {
		fullscreen_state_.remember(*this);
		menuBar()->hide();
		fullscreen_state_.enter(*this);
		fullscreen_action_->setChecked(true);
	}

	open_clock_.start();
	poll_timer_.setInterval(250); // frame generation and the "No picture" page, as the main window's poll
	connect(&poll_timer_, &QTimer::timeout, this, &PreviewWindow::poll);
	poll_timer_.start();
	updateFrameGeneration();
}

PreviewWindow::~PreviewWindow()
{
	stopOutput();
}

void PreviewWindow::buildMenus()
{
	QMenu *video = menuBar()->addMenu(tr("Vi&deo"));
	video->setObjectName(QStringLiteral("videoMenu"));
	const VideoMenuActions actions = videoActions();
	AddFrameGenMenu(video, view_, actions);
	AddFrameLimitMenu(video, view_, actions);
	vsync_action_ = AddVsyncAction(video, view_, actions);
	AddScalingMenu(video, view_, actions, &sharpness_action_);
	UpdateSharpnessAction(sharpness_action_, view_.scaling);
	video->addSeparator();
	QAction *copy = video->addAction(tr("Copy Settings from &Main Window"));
	copy->setObjectName(QStringLiteral("copyFromMain"));
	connect(copy, &QAction::triggered, this, &PreviewWindow::copyFromMain);

	QMenu *view = menuBar()->addMenu(tr("&View"));
	view->setObjectName(QStringLiteral("viewMenu"));
	fullscreen_action_ = view->addAction(tr("&Fullscreen"));
	fullscreen_action_->setObjectName(QStringLiteral("fullscreen"));
	fullscreen_action_->setCheckable(true);
	fullscreen_action_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Return)); // F11 stays Take Screenshot (Raw) in the main window
	fullscreen_action_->setAutoRepeat(false); // holding the key must not flip it back and forth
	connect(fullscreen_action_, &QAction::triggered, this, &PreviewWindow::toggleFullscreen);
	QAction *close_action = view->addAction(tr("&Close Preview"));
	close_action->setObjectName(QStringLiteral("closePreview"));
	connect(close_action, &QAction::triggered, this, &QWidget::close);

	// The menu bar is hidden in fullscreen; adding the actions to the window keeps their shortcuts alive.
	addActions(video->actions());
	addActions(view->actions());
}

// What the Video menu's shared entries do in the preview: its apply functions, with the dialogs in front of them.
VideoMenuActions PreviewWindow::videoActions()
{
	VideoMenuActions actions;
	actions.frame_gen = [this](FrameGenMode mode) { applyFrameGenMode(mode); };
	actions.target_fps = [this] {
		int chosen = 0;
		if (AskTargetFps(this, view_.framegen_target_fps, &chosen))
			applyTargetFps(chosen);
	};
	actions.flow_scale = [this](int percent) { applyFlowScale(percent); };
	actions.performance = [this](bool on) { applyPerformanceMode(on); };
	actions.frame_limit = [this](int fps) { applyFrameRateLimit(fps); };
	actions.frame_limit_custom = [this] {
		int chosen = 0;
		if (AskFrameLimit(this, view_.frame_rate_limit, &chosen))
			applyFrameRateLimit(chosen);
		else
			TickFrameLimit(this, view_.frame_rate_limit); // the group ticked Custom... on the click: put the tick back
	};
	actions.vsync = [this](bool on) { applyVsync(on); };
	actions.scaling = [this](ScalingFilter filter) { applyScalingFilter(filter); };
	actions.sharpness = [this] {
		int chosen = 0;
		if (AskSharpness(this, view_, &chosen))
			applySharpness(chosen);
	};
	actions.scale_factor = [this] {
		ScaleMode mode = ScaleMode::Fit;
		int percent = 0;
		if (AskScaleFactor(this, view_, &mode, &percent))
			applyScaleFactor(mode, percent);
	};
	return actions;
}

void PreviewWindow::say(const QString &text, int timeout_ms)
{
	owner_.feedback(QStringLiteral("Preview: ") + text, false, timeout_ms);
}

void PreviewWindow::store()
{
	StorePreviewVideo(&owner_.settings_, view_);
	owner_.scheduleSave();
}

void PreviewWindow::storeWindow()
{
	owner_.settings_.preview.window_geometry = fullscreen_state_.geometryToSave(*this);
	owner_.settings_.preview.fullscreen = isFullScreen();
}

void PreviewWindow::applyFrameGenMode(FrameGenMode mode)
{
	// The limit and frame generation are exclusive here too (plan 12): a frame generation entry turns the limit off.
	const bool limit_turned_off = ChooseFrameGenMode(&view_, mode);
	if (limit_turned_off) {
		stage_->setFrameRateLimit(0);
		TickFrameLimit(this, view_.frame_rate_limit);
	}
	gen_failed_ = false; // a changed mode is a new attempt
	store();
	updateFrameGeneration();
	say(QString::fromStdString(FrameGenModeMessage(mode, view_.framegen_target_fps, monitorHz())) +
		    (limit_turned_off ? QString::fromStdString(FrameLimitOffSuffix()) : QString()),
	    limit_turned_off ? MainWindow::kTurnedOffMessageMs : 3000);
	owner_.showFrameGenModeNotices(mode, limit_turned_off);
}

void PreviewWindow::applyFrameRateLimit(int fps)
{
	const bool gen_turned_off = ChooseFrameRateLimit(&view_, fps);
	fps = view_.frame_rate_limit; // an invalid value reads as 0
	if (gen_turned_off) {
		gen_failed_ = false;
		TickFrameGen(this, view_.framegen_mode);
	}
	stage_->setFrameRateLimit(fps);
	TickFrameLimit(this, fps);
	store();
	updateFrameGeneration();
	say(QString::fromStdString(FrameLimitMessage(fps, gen_turned_off)), gen_turned_off ? MainWindow::kTurnedOffMessageMs : 3000);
	if (gen_turned_off)
		owner_.showLimitTurnedFrameGenOffNoticeOnce();
}

void PreviewWindow::applyTargetFps(int target_fps)
{
	view_.framegen_target_fps = ValidTargetFps(target_fps) ? target_fps : 0;
	store();
	updateFrameGeneration();
	// x3 and x4 follow the game's rate: the value is kept for Adaptive, and the message says so.
	say(FrameGenMultiplier(view_.framegen_mode)
		    ? QString::fromStdString(TargetFrameRateUnusedMessage())
		    : QString::fromStdString(TargetFrameRateMessage(view_.framegen_target_fps, monitorHz())));
}

void PreviewWindow::applyFlowScale(int percent)
{
	if (!ValidFlowScale(percent))
		return;
	view_.framegen_quality.flow_scale = percent;
	stage_->setGeneratorQuality(view_.framegen_quality);
	say(QString::fromStdString(FlowScaleMessage(percent)));
	store();
}

void PreviewWindow::applyPerformanceMode(bool on)
{
	view_.framegen_quality.performance = on;
	stage_->setGeneratorQuality(view_.framegen_quality);
	say(QString::fromStdString(PerformanceModeMessage(on)));
	store();
}

void PreviewWindow::applyVsync(bool on)
{
	view_.vsync = on;
	stage_->setVsync(on);
	say(on ? tr("VSync on") : tr("VSync off"));
	store();
	if (!on && view_.framegen_mode != FrameGenMode::Off && view_.framegen_mode != FrameGenMode::Driver)
		owner_.showFrameGenVsyncNoticeOnce();
}

void PreviewWindow::applyScalingFilter(ScalingFilter filter)
{
	view_.scaling = filter;
	stage_->setScaling(ScalingChoiceOf(view_));
	UpdateSharpnessAction(sharpness_action_, view_.scaling);
	say(QString::fromStdString(ScalingMessage(filter)));
	store();
}

void PreviewWindow::applySharpness(int sharpness)
{
	if (!FilterInfo(view_.scaling).has_sharpness)
		return;
	SetSharpness(&view_, view_.scaling, sharpness);
	stage_->setScaling(ScalingChoiceOf(view_));
	say(QString::fromStdString(SharpnessMessage(SharpnessOf(view_, view_.scaling), view_.scaling)));
	store();
}

void PreviewWindow::applyScaleFactor(ScaleMode mode, int percent)
{
	view_.scale_mode = mode;
	if (mode == ScaleMode::Custom) // the percentage is kept while the mode is fit
		view_.scale_percent = std::clamp(percent, kScalePercentMin, kScalePercentMax);
	stage_->setScaling(ScalingChoiceOf(view_));
	say(QString::fromStdString(ScaleFactorMessage(mode, view_.scale_percent)));
	store();
}

void PreviewWindow::copyFromMain()
{
	CopyMainVideoToPreview(&owner_.settings_);
	view_ = PreviewView(owner_.settings_);
	stage_->setVsync(view_.vsync);
	stage_->setFrameRateLimit(view_.frame_rate_limit);
	stage_->setScaling(ScalingChoiceOf(view_));
	stage_->setGeneratorQuality(view_.framegen_quality);
	updateTicks();
	gen_failed_ = false; // the mode may have changed: a new attempt
	updateFrameGeneration();
	say(tr("settings copied from the main window"));
	owner_.scheduleSave();
}

void PreviewWindow::updateTicks()
{
	TickFrameGen(this, view_.framegen_mode);
	TickFrameLimit(this, view_.frame_rate_limit);
	TickGeneratorQuality(this, view_.framegen_quality);
	{
		const QSignalBlocker quiet(vsync_action_); // its toggled signal is the menu choice
		vsync_action_->setChecked(view_.vsync);
	}
	for (int i = 0; i < kScalingFilterCount; ++i)
		if (FilterAt(i) == view_.scaling)
			if (QAction *choice = findChild<QAction *>(QStringLiteral("scaling%1").arg(i)))
				choice->setChecked(true);
	UpdateSharpnessAction(sharpness_action_, view_.scaling);
}

void PreviewWindow::followCrop(const Crop &crop)
{
	view_.crop_top = crop.top;
	view_.crop_bottom = crop.bottom;
	view_.crop_left = crop.left;
	view_.crop_right = crop.right;
	stage_->setCrop(crop);
}

void PreviewWindow::followKeepAspect(bool keep)
{
	view_.keep_aspect = keep;
	stage_->setKeepAspect(keep);
}

void PreviewWindow::followCaptureRestart()
{
	if (stage_)
		stage_->clearCaptureIntervals();
}

void PreviewWindow::followRenderer(Renderer renderer)
{
	stage_->setRenderer(renderer);
}

void PreviewWindow::failRendererForCheck(RendererFailPoint point)
{
	stage_->failRendererForCheck(point);
}

QString PreviewWindow::rendererForCheck() const
{
	return QString::fromLatin1(stage_->apiName());
}

Renderer PreviewWindow::rendererInUse() const
{
	return stage_->rendererInUse();
}

GeneratorQuality PreviewWindow::generatorQualityForCheck() const
{
	return stage_ ? stage_->generatorQuality() : GeneratorQuality{};
}

uint64_t PreviewWindow::buildCountForCheck() const
{
	return stage_->buildCount();
}

double PreviewWindow::monitorHz() const
{
	if (!monitor_hz_clock_.isValid() || monitor_hz_clock_.elapsed() >= 1000) {
		monitor_hz_ = MonitorRefreshHz(reinterpret_cast<void *>(video_->winId()));
		monitor_hz_clock_.start();
	}
	return monitor_hz_;
}

// Called at every poll and when the mode or the target changes, by the main window's rule; the sound's delay is the main
// window's alone (the preview's frame generation does not change it).
void PreviewWindow::updateFrameGeneration()
{
	if (!stage_ok_ || closed_)
		return;
	const QString error =
		UpdateGeneration(*stage_, view_.framegen_mode, view_.framegen_target_fps, monitorHz(), &requested_, &gen_wanted_, &gen_failed_);
	if (!error.isEmpty())
		say(tr("Frame generation could not run: %1").arg(error));
	updateDriverPresent();
}

// Driver (plan 18): the preview's output stage presents with VSync off while Driver is chosen and the window is fullscreen.
void PreviewWindow::updateDriverPresent()
{
	if (!stage_)
		return;
	// Not on Direct3D 10 (plan 19): no driver presents, and the entry's status tip says why.
	const bool on_d3d10 = stage_->rendererInUse() == Renderer::D3D10;
	stage_->setDriverPresent(view_.framegen_mode == FrameGenMode::Driver && isFullScreen() && !on_d3d10);
	UpdateDriverTip(this, on_d3d10);
}

void PreviewWindow::poll()
{
	if (closed_)
		return;
	// A fallback of the preview's output: the main window shows the box, once per run for both windows (plan 16).
	std::string fallback;
	Renderer fallback_failed = Renderer::D3D12;
	while (stage_->takeRendererFallback(&fallback, &fallback_failed))
		owner_.noteRendererFallback(fallback_failed, QString::fromStdString(fallback));
	if (stage_ok_) {
		const StatsSnapshot s = stage_->stats();
		// A scaling filter that failed in the preview, or its first fallback to Lanczos: told once through the main window's
		// notices, with their shared flags. As in the main window's poll, a box never opens inside the poll: outside a check
		// it is queued (on the main window, so the call never runs on a deleted preview), and a check's window records it at once.
		if (owner_.scalingNoticeDue(s)) {
			if (owner_.checks_only_) {
				owner_.showDueScalingNotices(s);
			} else if (!scaling_notice_queued_) {
				scaling_notice_queued_ = true;
				QTimer::singleShot(0, &owner_, [owner = &owner_, preview = QPointer<PreviewWindow>(this)] {
					if (!preview)
						return;
					preview->scaling_notice_queued_ = false;
					if (!preview->closed_)
						owner->showDueScalingNotices(preview->stats());
				});
			}
		}
		// "No picture" while nothing reached the output in the last second (the main window's rule, with the frames the
		// limit held back), not before the output's first second.
		if (output_flow_.presentedRecently(s, NowNs()))
			showPage(video_);
		else if (open_clock_.elapsed() >= 1000)
			showPage(message_);
	}
	updateFrameGeneration();
}

void PreviewWindow::showPage(QWidget *page)
{
	if (stack_->currentWidget() == page)
		return;
	// The keyboard focus follows the page when it was on the page (not when the menu bar has it).
	QWidget *focus = focusWidget();
	const bool follow = !focus || stack_->isAncestorOf(focus);
	stack_->setCurrentWidget(page);
	if (follow)
		page->setFocus();
}

void PreviewWindow::toggleFullscreen()
{
	if (isFullScreen()) {
		fullscreen_state_.leave(*this); // without a show(), which may activate the window
		menuBar()->show();
		say(tr("Fullscreen off."));
	} else {
		fullscreen_state_.remember(*this);
		menuBar()->hide();
		fullscreen_state_.enter(*this);
		say(tr("Fullscreen on. Escape leaves fullscreen."));
	}
	fullscreen_action_->setChecked(isFullScreen());
	updateDriverPresent();
	owner_.settings_.preview.fullscreen = isFullScreen();
	owner_.scheduleSave();
}

void PreviewWindow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && isFullScreen()) {
		toggleFullscreen();
		return;
	}
	QMainWindow::keyPressEvent(event);
}

StatsSnapshot PreviewWindow::stats() const
{
	return stage_ ? stage_->stats() : StatsSnapshot{};
}

bool PreviewWindow::captureFrameForCheck(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height, uint32_t timeout_ms)
{
	return stage_ok_ && !closed_ && stage_->captureFrame(bgra, width, height, timeout_ms);
}

void PreviewWindow::failScalingFilterForCheck(int filter)
{
	if (stage_)
		stage_->failScalingFilterForCheck(filter);
}

bool PreviewWindow::frameGenerationActive() const
{
	return stage_ && stage_->frameGenerationActive();
}

void PreviewWindow::stopOutput()
{
	poll_timer_.stop();
	// The output stage stops before its source is turned off.
	if (stage_)
		stage_->stop();
	if (frames_on_) {
		engine_.setPreviewFrames(false);
		frames_on_ = false;
	}
}

void PreviewWindow::shutDown()
{
	if (closed_)
		return;
	closed_ = true;
	storeWindow(); // Settings::preview.open stays: the preview reopens at the next start
	stopOutput();
}

void PreviewWindow::storeWindowForSession()
{
	if (!closed_)
		storeWindow();
}

bool PreviewWindow::menuInUse() const
{
	// As the main window's: a popup of the menu bar is open, or the bar is in its keyboard mode (it has the focus and a
	// highlighted entry). The bar is hidden in fullscreen, and then no menu is in use.
	QMenuBar *bar = menuBar();
	if (!bar->isVisible())
		return false;
	for (const QAction *action : bar->actions()) {
		const QMenu *menu = action->menu();
		if (menu && menu->isVisible())
			return true;
	}
	return focusWidget() == bar && bar->activeAction() != nullptr;
}

void PreviewWindow::closeEvent(QCloseEvent *event)
{
	if (!closed_) {
		closed_ = true;
		storeWindow();
		stopOutput();
		// Qt closes the windows after a logoff or shutdown has begun: that is not a close by the user, so preview.open stays and
		// the main window is not told (it keeps this object; it ends with the process, or the logoff was cancelled).
		if (!owner_.session_ending_) {
			owner_.settings_.preview.open = false;
			emit closedByUser(); // the main window deletes this window after this event has returned
		}
	}
	event->accept();
}
