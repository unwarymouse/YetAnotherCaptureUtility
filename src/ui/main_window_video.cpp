// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the Video menu's frame generation, audio delay, crop and scaling
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <QApplication>
#include <QLabel>
#include <QMessageBox>
#include <algorithm>
#include <cstdlib>
#include "core/adaptive.h"
#include "core/crop.h"
#include "core/frame_limit.h"
#include "core/status_text.h"
#include "output/monitor.h"
#include "engine/engine.h"
#include "output/output_stage.h"
#include "ui/video_widget.h"

using namespace yavcu;

// A message that says one setting turned another off stays longer than the usual 3 seconds (the owner's wish, 2026-11-19).
static constexpr int kTurnedOffMessageMs = 10000;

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
	if (frame_gen_wanted_) {
		if (!stage_ || !stage_->frameGenerationActive())
			return QStringLiteral("Frame gen: starting");
		if (requested_kind_ != GenerationKind::Adaptive)
			return QStringLiteral("Frame gen: x2");
		return requested_multiplier_ ? QStringLiteral("Frame gen: x%1").arg(requested_multiplier_)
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
	const uint64_t interval_ns = stage_->captureIntervalNs();
	const double capture_fps = interval_ns ? 1e9 / (double)interval_ns : 0.0;
	const bool want = !frame_gen_failed_ && FrameGenActive(settings_.framegen_mode, capture_fps, monitorHz());
	const int multiplier = FrameGenMultiplier(settings_.framegen_mode);
	const GenerationKind kind = !want ? GenerationKind::Off
				    : UsesOwnGenerator(settings_.framegen_mode) ? GenerationKind::Adaptive
										: GenerationKind::AmdX2;
	const int target = kind == GenerationKind::Adaptive && !multiplier ? settings_.framegen_target_fps : 0;
	const int applied_multiplier = kind == GenerationKind::Adaptive ? multiplier : 0;
	if (kind != requested_kind_ || target != requested_target_ || applied_multiplier != requested_multiplier_) {
		requested_kind_ = kind;
		requested_target_ = target;
		requested_multiplier_ = applied_multiplier;
		frame_gen_wanted_ = kind != GenerationKind::Off;
		stage_->setGeneration(kind, target, applied_multiplier);
	}
	// A generator that could not start (no AMD driver, a shader that does not compile) or stopped: say it once and stop
	// trying until the mode is changed; the picture keeps showing without it, and the saved setting stays.
	const QString error = QString::fromStdString(stage_->frameGenerationError());
	if (frame_gen_wanted_ && !error.isEmpty()) {
		frame_gen_failed_ = true;
		frame_gen_wanted_ = false;
		requested_kind_ = GenerationKind::Off;
		requested_target_ = 0;
		requested_multiplier_ = 0;
		stage_->setGeneration(GenerationKind::Off, 0);
		feedback(tr("Frame generation could not run: %1").arg(error));
	}
	framegen_label_->setText(frameGenerationText());
	applyAudioDelay(false);
}

void MainWindow::applyFrameGenMode(FrameGenMode mode)
{
	// The limit and frame generation are exclusive (plan 12): a frame generation entry turns the limit off.
	const bool limit_turned_off = mode != FrameGenMode::Off && settings_.frame_rate_limit > 0;
	if (limit_turned_off) {
		settings_.frame_rate_limit = 0;
		if (stage_)
			stage_->setFrameRateLimit(0);
		syncFrameLimitActions();
	}
	settings_.framegen_mode = mode;
	frame_gen_failed_ = false; // a changed mode is a new attempt
	updateFrameGeneration();
	feedback((mode == FrameGenMode::Off      ? tr("Frame generation off")
		  : mode == FrameGenMode::Auto   ? tr("Frame generation automatic")
		  : mode == FrameGenMode::Always ? tr("Frame generation always x2")
		  : FrameGenMultiplier(mode)     ? QString::fromStdString(MultiplierMessage(FrameGenMultiplier(mode)))
						 : QString::fromStdString(AdaptiveMessage(settings_.framegen_target_fps, monitorHz()))) +
		 (limit_turned_off ? QString::fromStdString(FrameLimitOffSuffix()) : QString()),
		 false, limit_turned_off ? kTurnedOffMessageMs : 3000);
	scheduleSave();
	if (limit_turned_off)
		showFrameGenTurnedLimitOffNoticeOnce();
	if (mode != FrameGenMode::Off)
		showFrameGenVsyncNoticeOnce();
	// x3 and x4 have Adaptive's caveat (about one game frame of delay): its notice, once across the three.
	if (UsesOwnGenerator(mode))
		showAdaptiveNoticeOnce();
}

void MainWindow::syncFrameLimitActions()
{
	const int fps = settings_.frame_rate_limit;
	const QString name = fps <= 0              ? QStringLiteral("frameLimit0")
			     : IsFrameLimitPreset(fps) ? QStringLiteral("frameLimit%1").arg(fps)
						       : QStringLiteral("frameLimitCustom");
	if (QAction *action = findChild<QAction *>(name))
		action->setChecked(true);
}

void MainWindow::syncFrameGenActions()
{
	static const char *const names[6] = {"frameGen0", "frameGen1", "frameGen2", "frameGen3", "frameGen4", "frameGen5"};
	// The object names follow FrameGenMode's values: Off 0, Auto 1, Always 2, Adaptive 3, X3 4, X4 5.
	if (QAction *action = findChild<QAction *>(QString::fromLatin1(names[(int)settings_.framegen_mode])))
		action->setChecked(true);
}

void MainWindow::applyFrameRateLimit(int fps)
{
	fps = ValidFrameRateLimit(fps) ? fps : 0;
	const bool gen_turned_off = fps > 0 && settings_.framegen_mode != FrameGenMode::Off;
	settings_.frame_rate_limit = fps;
	if (gen_turned_off) {
		settings_.framegen_mode = FrameGenMode::Off;
		frame_gen_failed_ = false;
		syncFrameGenActions();
	}
	if (stage_)
		stage_->setFrameRateLimit(fps);
	syncFrameLimitActions();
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
	const bool generating = frame_gen_wanted_ && stage_ && stage_->frameGenerationActive();
	int automatic = 0;
	if (generating) {
		// x2: one monitor refresh plus 3 ms. Adaptive (plan 8): its delay D plus half a refresh, following D as it changes
		// (core/adaptive.h; a starting rule that the controller's live measurement replaces).
		const double hz = monitorHz();
		automatic = requested_kind_ == GenerationKind::Adaptive ? AdaptiveAudioDelayMs(adaptive_delay_ms_, hz)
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
	const bool has = FilterInfo(settings_.scaling).has_sharpness;
	sharpness_action_->setEnabled(has);
	sharpness_action_->setStatusTip(has ? tr("Set the sharpness of the chosen filter.")
					    : tr("The chosen filter has no sharpness setting."));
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
		QMessageBox::information(this, title, text);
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
		QMessageBox::warning(this, title, text);
	return true;
}
