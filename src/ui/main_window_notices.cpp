// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the one-time notices (frame generation, Adaptive, settings not saved)
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <QMessageBox>
#include "core/gpu_choice.h"
#include "core/profiles.h"
#include "core/record_presets.h"
#include "core/renderer.h"
#include "core/status_text.h"
#include "engine/engine.h"

using namespace yavcu;

QString MainWindow::frameGenVsyncNoticeText()
{
	return tr("Frame generation always presents with VSync, so that its frames are evenly spaced. "
		  "While frame generation is on, turning VSync off in the Video menu does not change the picture.\n\n"
		  "This message is shown once.");
}

QString MainWindow::saveFailureNoticeText()
{
	return tr("The settings could not be saved. Check that the folder with yavcu.ini can be written to.\n\n"
		  "This message is shown once.");
}

void MainWindow::showFrameGenVsyncNoticeOnce()
{
	if (settings_.framegen_vsync_notice_shown || framegen_notice_pending_)
		return;
	if (checks_only_) {
		settings_.framegen_vsync_notice_shown = true;
		scheduleSave();
		notices_for_check_ << frameGenVsyncNoticeText();
		return;
	}
	// Posted: the box runs its own event loop, which a menu action's slot must not start. The setting is set when the
	// box opens.
	framegen_notice_pending_ = true;
	queueOlderNotices();
}

QString MainWindow::adaptiveNoticeText()
{
	return tr("%1\n\nThis message is shown once.").arg(QString::fromStdString(AdaptiveNoticeText()));
}

void MainWindow::showAdaptiveNoticeOnce()
{
	if (settings_.framegen_adaptive_notice_shown || adaptive_notice_pending_)
		return;
	if (checks_only_) {
		settings_.framegen_adaptive_notice_shown = true;
		scheduleSave();
		notices_for_check_ << adaptiveNoticeText();
		return;
	}
	// Posted: the box runs its own event loop, which a menu action's slot must not start. The setting is set when the box
	// opens; it waits while a menu or another box is open, behind the frame generation and VSync notice when both wait.
	adaptive_notice_pending_ = true;
	queueOlderNotices();
}

QString MainWindow::windowSoundNoticeText()
{
	return tr("The captured program also plays its own sound, so on the same output device it is heard twice. To hear it once, "
		  "choose another output device for that program in Windows' App volume and device preferences, or untick "
		  "\"Include the window's sound\" in File > Capture Source.\n\n"
		  "This message is shown once.");
}

void MainWindow::showWindowSoundNoticeOnce()
{
	if (settings_.window_sound_notice_shown || window_sound_notice_pending_)
		return;
	if (checks_only_) {
		settings_.window_sound_notice_shown = true;
		scheduleSave();
		notices_for_check_ << windowSoundNoticeText();
		return;
	}
	// Posted like the Adaptive notice: the choice's slot must not start the box's event loop.
	window_sound_notice_pending_ = true;
	queueOlderNotices();
}

QString MainWindow::driverNoticeText()
{
	return QString::fromStdString(DriverNoticeText()); // ends with "This message is shown once."
}

void MainWindow::showDriverNoticeOnce()
{
	if (settings_.framegen_driver_notice_shown || driver_notice_pending_)
		return;
	if (checks_only_) {
		settings_.framegen_driver_notice_shown = true;
		scheduleSave();
		notices_for_check_ << driverNoticeText();
		return;
	}
	// Posted like the Adaptive notice: a menu action's slot must not start the box's event loop.
	driver_notice_pending_ = true;
	queueOlderNotices();
}

QString MainWindow::limitTurnedFrameGenOffNoticeText()
{
	return tr("Frame generation was turned off, because the frame rate limit and frame generation cannot be used together. "
		  "Choosing a frame generation mode in the Video menu turns the limit off again.\n\n"
		  "This message is shown once.");
}

QString MainWindow::frameGenTurnedLimitOffNoticeText()
{
	return tr("The frame rate limit was turned off, because frame generation and the frame rate limit cannot be used together. "
		  "Choosing a limit in Video > Frame Rate Limit turns frame generation off again.\n\n"
		  "This message is shown once.");
}

void MainWindow::showLimitTurnedFrameGenOffNoticeOnce()
{
	if (settings_.limit_framegen_off_notice_shown || limit_off_gen_notice_pending_)
		return;
	if (checks_only_) {
		settings_.limit_framegen_off_notice_shown = true;
		scheduleSave();
		notices_for_check_ << limitTurnedFrameGenOffNoticeText();
		return;
	}
	// Posted like the other notices: a menu action's slot must not start the box's event loop.
	limit_off_gen_notice_pending_ = true;
	queueOlderNotices();
}

void MainWindow::showFrameGenTurnedLimitOffNoticeOnce()
{
	if (settings_.framegen_limit_off_notice_shown || gen_off_limit_notice_pending_)
		return;
	if (checks_only_) {
		settings_.framegen_limit_off_notice_shown = true;
		scheduleSave();
		notices_for_check_ << frameGenTurnedLimitOffNoticeText();
		return;
	}
	gen_off_limit_notice_pending_ = true;
	queueOlderNotices();
}

QString MainWindow::pluginCrashNoticeText(const QString &name)
{
	return tr("The plugin %1 closed the program while it was loading, so it is not loaded any more. "
		  "Help > Plugins... can try it again.")
		.arg(name);
}

void MainWindow::notePluginCrash(const QString &name)
{
	if (name.isEmpty())
		return;
	if (checks_only_) {
		notices_for_check_ << pluginCrashNoticeText(name);
		return;
	}
	// Posted like the other notices: RunViewer calls this before the event loop runs.
	plugin_crash_pending_ = name;
	queueOlderNotices();
}

void MainWindow::noteGpuNotice(const QString &text)
{
	// Plan 23: once per start, as a pop-up; not saved (a missing or failing GPU is told at every start).
	if (text.isEmpty() || gpu_notice_noted_)
		return;
	gpu_notice_noted_ = true;
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	// Posted like the other notices: RunViewer calls this before the event loop runs.
	gpu_notice_pending_ = text;
	queueOlderNotices();
}

void MainWindow::noteFilterCrash(const FilterMarker &marker, const QString &type_name)
{
	const QString text = QString::fromStdString(FilterCrashNoticeText(marker, type_name.toStdString()));
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	// Posted like the other notices: RunViewer calls this before the event loop runs.
	filter_notices_pending_.append({QString::fromStdString(FilterCrashNoticeTitle(marker.step)), text});
	queueOlderNotices();
}

void MainWindow::noteFilterFileUnreadable(bool kept)
{
	const QString text = QString::fromStdString(FilterFileNoticeText(kept));
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	filter_notices_pending_.append({QString::fromStdString(FilterFileNoticeTitle()), text});
	queueOlderNotices();
}

void MainWindow::noteRendererFallback(Renderer failed, const QString &reason)
{
	// Once per run for both windows (plan 16); a later fallback is only logged, by the output stage.
	if (renderer_fallback_noted_)
		return;
	renderer_fallback_noted_ = true;
	renderer_fallback_failed_ = failed;
	const QString text = QString::fromStdString(RendererFallbackNoticeText(failed, reason.toStdString()));
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	renderer_fallback_pending_ = text;
	queueOlderNotices();
}

void MainWindow::queueOlderNotices()
{
	if (older_notice_queued_ || (!framegen_notice_pending_ && !save_failure_pending_ && !adaptive_notice_pending_ &&
				     !driver_notice_pending_ && !window_sound_notice_pending_ && !deinterlace_notice_pending_ && !on_top_click_notice_pending_ && !record_notice_pending_ && record_boxes_pending_.isEmpty() && !limit_off_gen_notice_pending_ && !gen_off_limit_notice_pending_ &&
				     plugin_crash_pending_.isEmpty() && renderer_fallback_pending_.isEmpty() && gpu_notice_pending_.isEmpty() &&
				     filter_notices_pending_.isEmpty() && profile_notices_pending_.isEmpty()))
		return;
	older_notice_queued_ = true;
	QTimer::singleShot(0, this, [this] {
		older_notice_queued_ = false;
		showOlderNotice();
	});
}

void MainWindow::openSaveFailureBox()
{
	// The one place that opens the box and sets its flags: it is shown once per run.
	save_failure_pending_ = false;
	save_failure_shown_ = true;
	QMessageBox::warning(noticeParent(), tr("Settings not saved"), saveFailureNoticeText());
}

void MainWindow::showOlderNotice()
{
	// Another box or dialog is open, or the menu is in use: the notice waits and the next poll queues this again. A closing
	// window opens none (the one for a failed save has been handled by closeEvent's own save).
	if (closing_ || noticeMustWait())
		return;
	if (save_failure_pending_) {
		openSaveFailureBox();
	} else if (framegen_notice_pending_) {
		framegen_notice_pending_ = false;
		settings_.framegen_vsync_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), tr("Frame generation and VSync"), frameGenVsyncNoticeText());
	} else if (adaptive_notice_pending_) {
		adaptive_notice_pending_ = false;
		settings_.framegen_adaptive_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), tr("Adaptive frame generation"), adaptiveNoticeText());
	} else if (driver_notice_pending_) {
		driver_notice_pending_ = false;
		settings_.framegen_driver_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), QString::fromLatin1(DriverNoticeTitle()), driverNoticeText());
	} else if (window_sound_notice_pending_) {
		window_sound_notice_pending_ = false;
		settings_.window_sound_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), tr("Window sound"), windowSoundNoticeText());
	} else if (deinterlace_notice_pending_) {
		deinterlace_notice_pending_ = false;
		settings_.deinterlace_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), QString::fromLatin1(DeinterlaceNoticeTitle()),
					 QString::fromLatin1(DeinterlaceNoticeText()));
	} else if (on_top_click_notice_pending_) {
		on_top_click_notice_pending_ = false;
		settings_.on_top_click_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), QString::fromLatin1(OnTopClickNoticeTitle()),
					 QString::fromLatin1(OnTopClickNoticeText()));
	} else if (record_notice_pending_) {
		record_notice_pending_ = false;
		settings_.record_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), QString::fromLatin1(RecordBoxTitle()), QString::fromLatin1(RecordNoticeText()));
	} else if (!record_boxes_pending_.isEmpty()) {
		QMessageBox::warning(noticeParent(), QString::fromLatin1(RecordBoxTitle()), record_boxes_pending_.takeFirst());
	} else if (limit_off_gen_notice_pending_) {
		limit_off_gen_notice_pending_ = false;
		settings_.limit_framegen_off_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), tr("Frame rate limit"), limitTurnedFrameGenOffNoticeText());
	} else if (gen_off_limit_notice_pending_) {
		gen_off_limit_notice_pending_ = false;
		settings_.framegen_limit_off_notice_shown = true;
		scheduleSave();
		QMessageBox::information(noticeParent(), tr("Frame rate limit"), frameGenTurnedLimitOffNoticeText());
	} else if (!plugin_crash_pending_.isEmpty()) {
		const QString name = plugin_crash_pending_;
		plugin_crash_pending_.clear();
		QMessageBox::information(noticeParent(), tr("Plugin not loaded"), pluginCrashNoticeText(name));
	} else if (!renderer_fallback_pending_.isEmpty()) {
		const QString text = renderer_fallback_pending_;
		renderer_fallback_pending_.clear();
		QMessageBox::warning(noticeParent(), QString::fromLatin1(RendererFallbackNoticeTitle(renderer_fallback_failed_)), text);
	} else if (!gpu_notice_pending_.isEmpty()) {
		const QString text = gpu_notice_pending_;
		gpu_notice_pending_.clear();
		QMessageBox::warning(noticeParent(), QString::fromStdString(GpuQuestionTitle()), text);
	} else if (!filter_notices_pending_.isEmpty()) {
		const QPair<QString, QString> notice = filter_notices_pending_.takeFirst();
		QMessageBox::information(noticeParent(), notice.first, notice.second);
	} else if (!profile_notices_pending_.isEmpty()) {
		QMessageBox::warning(noticeParent(), ProfileQuestionTitle(), profile_notices_pending_.takeFirst());
	}
	queueOlderNotices(); // the other one, if it waits, in a box of its own
}
