// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the Video menu's frame generation, audio delay, crop and scaling
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <QApplication>
#include <QLabel>
#include <QMessageBox>
#include <QTimer>
#include <algorithm>
#include <cstdlib>
#include "core/adaptive.h"
#include "core/crop.h"
#include "core/frame_limit.h"
#include "core/gpu_choice.h"
#include "core/status_text.h"
#include "output/monitor.h"
#include "engine/adapters.h"
#include "engine/engine.h"
#include "output/output_stage.h"
#include "ui/preview_window.h"
#include "ui/video_widget.h"

using namespace yavcu;

// Video > Preferred GPU (plan 23, plan decision 7): another entry is saved and the question follows; the ticked one does nothing.
void MainWindow::applyPreferredGpu(int number)
{
	if (number < 0 || number > (int)gpu_names_.size())
		return;
	if (number == gpu_ticked_) {
		// Automatic is ticked only because the saved name is missing: choosing it clears the name. The engine already runs on
		// the first GPU, so nothing is asked.
		if (number == 0 && !settings_.gpu.isEmpty()) {
			settings_.gpu.clear();
			scheduleSave();
			feedback(QString::fromStdString(GpuAutomaticSetMessage()));
		}
		return;
	}
	gpu_ticked_ = number;
	const std::string name = number == 0 ? std::string() : gpu_names_[(size_t)number - 1];
	settings_.gpu = QString::fromStdString(name);
	scheduleSave();
	const QString title = QString::fromStdString(GpuQuestionTitle());
	const QString text = QString::fromStdString(GpuRestartQuestion(name));
	auto answer = [this](bool yes) {
		if (yes)
			requestRestart();
		else if (saveGpuChoiceNow())
			feedback(QString::fromStdString(GpuNextStartMessage()));
		else
			showGpuCannotKeep(); // "used at the next start" would be untrue
	};
	if (checks_only_) {
		gpu_questions_for_check_ << QStringLiteral("%1: %2").arg(title, text);
		answer(gpu_answer_yes_for_check_);
		return;
	}
	// Posted: a menu action's slot must not start the box's event loop.
	QTimer::singleShot(0, this, [this, title, text, answer] {
		if (closing_)
			return;
		answer(QMessageBox::question(this, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) ==
		       QMessageBox::Yes);
	});
}

void MainWindow::requestRestart()
{
	if (profile_loaded_)
		return; // plan 25: a loaded profile's restart is on its way, and the files are the profile's now
	// A restart only when the choice was written: otherwise the new start would read the old GPU.
	if (!saveGpuChoiceNow()) {
		showGpuCannotKeep();
		return;
	}
	stopRecordingForRestart(); // plan 27: a recording ends with its message before the program starts again
	if (checks_only_) {
		++restart_requests_for_check_; // a check never restarts or closes anything
		return;
	}
	restart_requested_ = true;
	close(); // closeEvent saves again with the preview's and the filter windows' state; main starts the program again
}

// Whether the preferred GPU's choice is in the settings file now. A check's window never writes in test-pattern mode, so there
// its settings path stands for it: an empty one is saving turned off, as in the program's own no-saving run.
bool MainWindow::saveGpuChoiceNow()
{
	if (checks_only_)
		return !settings_path_.isEmpty();
	return saveNow();
}

// The settings cannot be saved in this run: neither the restart nor "used at the next start" would be true. The save-failure
// notice may also appear.
void MainWindow::showGpuCannotKeep()
{
	const QString text = QString::fromStdString(GpuCannotKeepText());
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	QMessageBox::warning(this, QString::fromStdString(GpuQuestionTitle()), text);
}

// Video > Renderer (plan 16): a choice takes effect at once in both windows. The ticked entry chosen again builds the outputs again
// only while the renderer in use in the main window or the open preview is not the one ticked (after a fallback).
void MainWindow::applyRenderer(Renderer renderer)
{
	if (settings_.renderer == renderer && stage_->rendererInUse() == renderer &&
	    (!preview_ || preview_->rendererInUse() == renderer))
		return;
	if (settings_.renderer != renderer) {
		settings_.renderer = renderer;
		scheduleSave();
	}
	// The build count before the choice: a build that ends before the count is read must still bring the message.
	renderer_message_due_ = true;
	renderer_builds_at_choice_ = stage_->buildCount();
	renderer_builds_seen_ = renderer_builds_at_choice_;
	renderer_builds_clock_.start();
	stage_->setRenderer(renderer);
	if (preview_)
		preview_->followRenderer(renderer);
}

// Plan decision 6: the message names the renderer in use once the main window's output was built after the choice and no build
// has followed for a second (a fallback at the capture's frames builds once more right after the first).
void MainWindow::updateRendererMessage()
{
	if (!renderer_message_due_)
		return;
	const uint64_t builds = stage_->buildCount();
	if (builds != renderer_builds_seen_) {
		renderer_builds_seen_ = builds;
		renderer_builds_clock_.start();
		return;
	}
	if (builds > renderer_builds_at_choice_ && renderer_builds_clock_.elapsed() >= 1000) {
		renderer_message_due_ = false;
		feedback(tr("Renderer: %1").arg(QString::fromLatin1(stage_->apiName())));
	}
}

void MainWindow::failRendererForCheck(RendererFailPoint point)
{
	stage_->failRendererForCheck(point);
	if (preview_)
		preview_->failRendererForCheck(point);
}

bool MainWindow::frameGenerationActive() const
{
	return stage_ && stage_->frameGenerationActive();
}

QString MainWindow::frameGenerationError() const
{
	return stage_ ? QString::fromStdString(stage_->frameGenerationError()) : QString();
}

// The text of the status bar's frame generation field.
QString MainWindow::frameGenerationText() const
{
	if (frame_gen_failed_)
		return QStringLiteral("Frame gen: failed");
	if (settings_.framegen_mode == FrameGenMode::Driver && settings_.frame_rate_limit == 0)
		return QString::fromStdString(stage_ && stage_->rendererInUse() == Renderer::D3D10 ? DriverNotOnD3D10FieldText()
												   : DriverFieldText(isFullScreen()));
	if (frame_gen_wanted_) {
		if (!stage_ || !stage_->frameGenerationActive())
			return QStringLiteral("Frame gen: starting");
		if (requested_.kind != GenerationKind::Adaptive)
			return QStringLiteral("Frame gen: x2");
		return requested_.multiplier ? QStringLiteral("Frame gen: x%1").arg(requested_.multiplier)
					     : QStringLiteral("Frame gen: adaptive");
	}
	if (settings_.frame_rate_limit > 0)
		return QString::fromStdString(FrameLimitFieldText(settings_.frame_rate_limit));
	return settings_.framegen_mode == FrameGenMode::Auto ? QStringLiteral("Frame gen: auto (idle)")
							     : QStringLiteral("Frame gen: off");
}

double MainWindow::monitorHz() const
{
	if (!monitor_hz_clock_.isValid() || monitor_hz_clock_.elapsed() >= 1000) {
		monitor_hz_ = monitorHzForCheck();
		monitor_hz_clock_.start();
	}
	return monitor_hz_;
}

double MainWindow::monitorHzForCheck() const
{
	return video_ ? MonitorRefreshHz(reinterpret_cast<void *>(video_->winId())) : 0.0;
}

// Called at every poll and when the mode or the target changes: asks the output stage for frame generation when the mode
// and the two rates say so (the capture rate from the capture timestamps, the monitor rate of the screen the window is on):
// AMD's x2 for Auto and Always x2, the program's own generator for Adaptive (with its target) and for x3 and x4 (with their
// multiplier). Tells the owner once when it could not start, and keeps the field and the audio delay in step.
void MainWindow::updateFrameGeneration()
{
	if (!stage_ || !stage_ok_)
		return;
	// A generator that could not start or stopped is said once; no new attempt until the mode is changed (UpdateGeneration).
	const QString error = UpdateGeneration(*stage_, settings_.framegen_mode, settings_.framegen_target_fps, monitorHz(),
					       &requested_, &frame_gen_wanted_, &frame_gen_failed_);
	if (!error.isEmpty())
		feedback(tr("Frame generation could not run: %1").arg(error));
	framegen_label_->setText(frameGenerationText());
	applyAudioDelay(false);
	updateDriverPresent();
}

void MainWindow::updateDriverPresent()
{
	if (!stage_)
		return;
	// Driver does not work on Direct3D 10 (plan 19): no driver presents, and the entry's status tip says why.
	const bool on_d3d10 = stage_->rendererInUse() == Renderer::D3D10;
	stage_->setDriverPresent(settings_.framegen_mode == FrameGenMode::Driver && isFullScreen() && !on_d3d10);
	UpdateDriverTip(this, on_d3d10);
}

void MainWindow::applyFrameGenMode(FrameGenMode mode)
{
	// The limit and frame generation are exclusive (plan 12): a frame generation entry turns the limit off.
	const bool limit_turned_off = ChooseFrameGenMode(&settings_, mode);
	if (limit_turned_off) {
		if (stage_)
			stage_->setFrameRateLimit(0);
		TickFrameLimit(this, settings_.frame_rate_limit);
	}
	frame_gen_failed_ = false; // a changed mode is a new attempt
	updateFrameGeneration();
	feedback(QString::fromStdString(FrameGenModeMessage(mode, settings_.framegen_target_fps, monitorHz())) +
			 (limit_turned_off ? QString::fromStdString(FrameLimitOffSuffix()) : QString()),
		 false, limit_turned_off ? kTurnedOffMessageMs : 3000);
	scheduleSave();
	showFrameGenModeNotices(mode, limit_turned_off);
}

void MainWindow::applyFlowScale(int percent)
{
	if (!ValidFlowScale(percent))
		return;
	settings_.framegen_quality.flow_scale = percent;
	if (stage_)
		stage_->setGeneratorQuality(settings_.framegen_quality);
	feedback(QString::fromStdString(FlowScaleMessage(percent)));
	scheduleSave();
}

void MainWindow::applyPerformanceMode(bool on)
{
	settings_.framegen_quality.performance = on;
	if (stage_)
		stage_->setGeneratorQuality(settings_.framegen_quality);
	feedback(QString::fromStdString(PerformanceModeMessage(on)));
	scheduleSave();
}

void MainWindow::showFrameGenModeNotices(FrameGenMode mode, bool limit_turned_off)
{
	if (limit_turned_off)
		showFrameGenTurnedLimitOffNoticeOnce();
	if (mode != FrameGenMode::Off && mode != FrameGenMode::Driver)
		showFrameGenVsyncNoticeOnce();
	if (mode == FrameGenMode::Driver)
		showDriverNoticeOnce();
	// x3 and x4 have Adaptive's caveat (about one game frame of delay): its notice, once across the three.
	if (UsesOwnGenerator(mode))
		showAdaptiveNoticeOnce();
}

void MainWindow::applyFrameRateLimit(int fps)
{
	const bool gen_turned_off = ChooseFrameRateLimit(&settings_, fps);
	fps = settings_.frame_rate_limit; // an invalid value reads as 0
	if (gen_turned_off) {
		frame_gen_failed_ = false;
		TickFrameGen(this, settings_.framegen_mode);
	}
	if (stage_)
		stage_->setFrameRateLimit(fps);
	TickFrameLimit(this, settings_.frame_rate_limit);
	updateFrameGeneration(); // also the field's text
	feedback(QString::fromStdString(FrameLimitMessage(fps, gen_turned_off)), false, gen_turned_off ? kTurnedOffMessageMs : 3000);
	scheduleSave();
	if (gen_turned_off)
		showLimitTurnedFrameGenOffNoticeOnce();
}

void MainWindow::applyTargetFps(int target_fps)
{
	settings_.framegen_target_fps = ValidTargetFps(target_fps) ? target_fps : 0;
	updateFrameGeneration();
	// x3 and x4 follow the game's rate: the value is kept for Adaptive, and the message says so.
	feedback(FrameGenMultiplier(settings_.framegen_mode)
			 ? QString::fromStdString(TargetFrameRateUnusedMessage())
			 : QString::fromStdString(TargetFrameRateMessage(settings_.framegen_target_fps, monitorHz())));
	scheduleSave();
}

// The sound's delay: while generating, one monitor refresh plus 3 ms (AutomaticAudioDelayMs), plus the owner's
// Sync Offset. With Adaptive the automatic part is D plus half a refresh (AdaptiveAudioDelayMs), and it follows D in the
// same steps of at least 3 ms. Measured on 2026-11-15 at 1080p30 on a 60 Hz monitor: a real frame reaches the screen 46.3 ms
// after its pickup with generation and 26.2 ms without, 20.1 ms more (the capture card with the console off,
// its "No Signal" picture, one monitor, no other GPU load). For other monitors the one refresh
// follows from how the pair is presented (the in-between frame takes a refresh before the real frame) and the
// 3 ms is the remainder measured at 60 Hz. The figure still moves by up to one refresh with the phase between
// the capture and the monitor, so no fixed value is exact. The Present()-based added_delay_ms does not describe
// the screen and is not used. Without a known monitor rate: the 20 ms of a 60 Hz monitor. Changed in steps of
// at least 3 ms, so the sound is not touched for jitter; `force` applies any change (a mode or offset change).
void MainWindow::applyAudioDelay(bool force)
{
	// A recording's sound follows the owner's own offset, without frame generation's automatic part (plan 27).
	engine_.setRecordAudioOffsetMs(settings_.audio_sync_offset_ms);
	const bool generating = frame_gen_wanted_ && stage_ && stage_->frameGenerationActive();
	int automatic = 0;
	if (generating) {
		// x2: one monitor refresh plus 3 ms. Adaptive (plan 8): its delay D plus half a refresh, following D as it changes
		// (core/adaptive.h; a starting rule that the controller's live measurement replaces).
		const double hz = monitorHz();
		automatic = requested_.kind == GenerationKind::Adaptive ? AdaptiveAudioDelayMs(adaptive_delay_ms_, hz)
									: AutomaticAudioDelayMs(hz);
	}
	const int total = std::clamp(automatic + settings_.audio_sync_offset_ms, -1000, 1000);
	// Apply when generation just started or stopped, when forced (a changed Sync Offset), or when the
	// value moved by 3 ms or more.
	const bool changed_state = generating != audio_delay_has_auto_;
	if (total == applied_audio_delay_ms_ && !changed_state)
		return;
	if (!force && !changed_state && std::abs(total - applied_audio_delay_ms_) < 3)
		return;
	audio_delay_has_auto_ = generating;
	applied_audio_delay_ms_ = total;
	engine_.setAudioDelayMs(total);
}

Crop MainWindow::crop() const
{
	Crop crop; // by member name: the settings list top, bottom, left, right
	crop.top = settings_.crop_top;
	crop.bottom = settings_.crop_bottom;
	crop.left = settings_.crop_left;
	crop.right = settings_.crop_right;
	return crop;
}

void MainWindow::applyCrop(const Crop &crop)
{
	settings_.crop_top = crop.top;
	settings_.crop_bottom = crop.bottom;
	settings_.crop_left = crop.left;
	settings_.crop_right = crop.right;
	stage_->setCrop(crop);
	if (preview_)
		preview_->followCrop(crop);
	feedback(crop.none() ? tr("Crop off")
			     : tr("Crop top %1, bottom %2, left %3, right %4")
				       .arg(crop.top)
				       .arg(crop.bottom)
				       .arg(crop.left)
				       .arg(crop.right));
	scheduleSave();
}

void MainWindow::applyScalingFilter(ScalingFilter filter)
{
	settings_.scaling = filter;
	stage_->setScaling(ScalingChoiceOf(settings_));
	updateSharpnessAction();
	feedback(QString::fromStdString(ScalingMessage(filter)));
	scheduleSave();
}

void MainWindow::applySharpness(int sharpness)
{
	if (!FilterInfo(settings_.scaling).has_sharpness)
		return;
	SetSharpness(&settings_, settings_.scaling, sharpness);
	stage_->setScaling(ScalingChoiceOf(settings_));
	feedback(QString::fromStdString(SharpnessMessage(SharpnessOf(settings_, settings_.scaling), settings_.scaling)));
	scheduleSave();
}

void MainWindow::applyScaleFactor(ScaleMode mode, int percent)
{
	settings_.scale_mode = mode;
	if (mode == ScaleMode::Custom) // the percentage is kept while the mode is fit
		settings_.scale_percent = std::clamp(percent, kScalePercentMin, kScalePercentMax);
	stage_->setScaling(ScalingChoiceOf(settings_));
	feedback(QString::fromStdString(ScaleFactorMessage(mode, settings_.scale_percent)));
	scheduleSave();
}

void MainWindow::updateSharpnessAction()
{
	UpdateSharpnessAction(sharpness_action_, settings_.scaling);
}

// What the Video menu's shared entries do in the main window: the apply functions, with the dialogs in front of them.
VideoMenuActions MainWindow::mainVideoActions()
{
	VideoMenuActions actions;
	actions.frame_gen = [this](FrameGenMode mode) { applyFrameGenMode(mode); };
	actions.target_fps = [this] {
		int chosen = 0;
		if (AskTargetFps(this, settings_.framegen_target_fps, &chosen))
			applyTargetFps(chosen);
	};
	actions.flow_scale = [this](int percent) { applyFlowScale(percent); };
	actions.performance = [this](bool on) { applyPerformanceMode(on); };
	actions.frame_limit = [this](int fps) { applyFrameRateLimit(fps); };
	actions.frame_limit_custom = [this] {
		int chosen = 0;
		if (AskFrameLimit(this, settings_.frame_rate_limit, &chosen))
			applyFrameRateLimit(chosen);
		else
			TickFrameLimit(this, settings_.frame_rate_limit); // the group ticked Custom... on the click: put the tick back
	};
	actions.vsync = [this](bool on) {
		settings_.vsync = on;
		stage_->setVsync(on);
		feedback(on ? tr("VSync on") : tr("VSync off"));
		scheduleSave();
		if (!on && settings_.framegen_mode != FrameGenMode::Off && settings_.framegen_mode != FrameGenMode::Driver)
			showFrameGenVsyncNoticeOnce();
	};
	actions.scaling = [this](ScalingFilter filter) { applyScalingFilter(filter); };
	actions.sharpness = [this] {
		int chosen = 0;
		if (AskSharpness(this, settings_, &chosen))
			applySharpness(chosen);
	};
	actions.scale_factor = [this] {
		ScaleMode mode = ScaleMode::Fit;
		int percent = 0;
		if (AskScaleFactor(this, settings_, &mode, &percent))
			applyScaleFactor(mode, percent);
	};
	return actions;
}

void MainWindow::failScalingFilterForCheck(int filter)
{
	if (stage_)
		stage_->failScalingFilterForCheck(filter);
}

bool MainWindow::scalingNoticeDue(const StatsSnapshot &s) const
{
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const uint32_t bit = ScalingBit(FilterAt(i));
		if ((s.scaling_failed & bit) && !(scaling_failures_shown_ & bit))
			return true;
	}
	return s.scaling_fell_back && !settings_.scaling_fallback_notice_shown;
}

void MainWindow::showDueScalingNotices(const StatsSnapshot &s)
{
	// One box at a time: the next one comes with a later poll.
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const uint32_t bit = ScalingBit(FilterAt(i));
		if ((s.scaling_failed & bit) && !(scaling_failures_shown_ & bit) && showScalingFailureNotice(FilterAt(i)) &&
		    !checks_only_)
			return;
	}
	if (s.scaling_fell_back)
		showScalingFallbackNoticeOnce();
}

// A box of the program is open (a dialog, another notice) or the menu is in use: a box that took the activation
// would close the menu under the user. The notice waits and the next poll tries again.
bool MainWindow::noticeMustWait() const
{
	return !checks_only_ && (QApplication::activeModalWidget() || menuInUse());
}

QWidget *MainWindow::noticeParent()
{
	QWidget *active = QApplication::activeWindow();
	return active && active->isVisible() ? active : this;
}

bool MainWindow::showScalingFallbackNoticeOnce()
{
	if (settings_.scaling_fallback_notice_shown || noticeMustWait())
		return false;
	settings_.scaling_fallback_notice_shown = true;
	scheduleSave();
	const QString title = tr("Scaling filter");
	const QString text = tr("This filter only enlarges the picture. While the picture is drawn smaller than the capture, "
				"Lanczos is used instead.\n\nThis message is shown once.");
	if (checks_only_)
		notices_for_check_ << text;
	else
		QMessageBox::information(noticeParent(), title, text);
	return true;
}

bool MainWindow::showScalingFailureNotice(ScalingFilter filter)
{
	if (noticeMustWait())
		return false;
	scaling_failures_shown_ |= ScalingBit(filter);
	const QString title = tr("Scaling filter not available");
	const QString text = tr("The scaling filter %1 could not be started, so the picture is drawn with Bilinear instead. "
				"The log has the details. The setting is kept.\n\nThis message is shown once while the program runs.")
				     .arg(QString::fromLatin1(FilterInfo(filter).name));
	if (checks_only_)
		notices_for_check_ << text;
	else
		QMessageBox::warning(noticeParent(), title, text);
	return true;
}
