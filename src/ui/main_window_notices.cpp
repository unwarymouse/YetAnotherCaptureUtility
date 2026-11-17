// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the one-time notices (frame generation, Adaptive, settings not saved)
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <QMessageBox>
#include "core/status_text.h"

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

void MainWindow::queueOlderNotices()
{
	if (older_notice_queued_ || (!framegen_notice_pending_ && !save_failure_pending_ && !adaptive_notice_pending_))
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
	QMessageBox::warning(this, tr("Settings not saved"), saveFailureNoticeText());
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
		QMessageBox::information(this, tr("Frame generation and VSync"), frameGenVsyncNoticeText());
	} else if (adaptive_notice_pending_) {
		adaptive_notice_pending_ = false;
		settings_.framegen_adaptive_notice_shown = true;
		scheduleSave();
		QMessageBox::information(this, tr("Adaptive frame generation"), adaptiveNoticeText());
	}
	queueOlderNotices(); // the other one, if it waits, in a box of its own
}
