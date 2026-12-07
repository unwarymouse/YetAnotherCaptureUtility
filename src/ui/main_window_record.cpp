// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: File > Start Recording and File > Recording Settings... (plan 27): starting and stopping a recording, the REC field,
// the one-time notice and the boxes of a refusal or a failure. The engine stops a recording itself for a source change, a size
// change and its own stop (decision 4); this window stops it for its own Stop, a restart and Exit.
#include "ui/main_window.h"
#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>
#include "core/record_presets.h"
#include "engine/engine.h"
#include "output/output_stage.h"
#include "ui/record_dialog.h"
// libobs's headers, at OBS's own warning level (the program's /W4 is for its own code).
#pragma warning(push, 3)
#include <obs.h>
#include <util/bmem.h>
#include <util/platform.h>
#pragma warning(pop)

using namespace yavcu;

namespace {

// The folder can be written to: it exists and a file can be made in it and removed again.
bool FolderWritable(const QString &folder)
{
	if (folder.isEmpty() || !QFileInfo(folder).isDir())
		return false;
	QFile probe(QDir(folder).filePath(QStringLiteral("yavcu-write-test.tmp")));
	if (!probe.open(QIODevice::WriteOnly))
		return false;
	probe.close();
	return probe.remove();
}

} // namespace

// The source's rate for the recording canvas (decision 5): a card's or the test pattern's from the capture timestamps (snapped to
// the usual rates), else from the chosen frame interval; a window, a display and a game are drawn at 60.
FrameRate MainWindow::recordSourceRate() const
{
	const bool card_or_pattern = pattern_source_ || settings_.capture_kind == CaptureKind::Card;
	if (!card_or_pattern)
		return {60, 1};
	const uint64_t interval = stage_ ? stage_->captureIntervalNs() : 0;
	if (interval)
		return SnapFrameRate(1e9 / (double)interval);
	return FrameRateFromInterval(settings_.frame_interval);
}

void MainWindow::updateRecordUi()
{
	const bool on = engine_.recording();
	record_action_->setText(tr(on ? RecordStopText() : RecordStartText()));
	record_settings_action_->setEnabled(!on);
	record_label_->setVisible(on);
	if (on) {
		const int64_t seconds = (int64_t)((os_gettime_ns() - engine_.recordingStartNs()) / 1000000000ull);
		record_label_->setText(QString::fromStdString(RecordFieldText(seconds)));
		if (!record_timer_.isActive())
			record_timer_.start();
	} else {
		record_timer_.stop();
	}
}

QString MainWindow::recordFieldTextForCheck() const
{
	return record_label_->isHidden() ? QString() : record_label_->text();
}

bool MainWindow::recordingForCheck() const
{
	return engine_.recording();
}

RecordDialog *MainWindow::openRecordDialogForCheck()
{
	if (engine_.recording())
		return nullptr;
	delete record_check_dialog_;
	record_check_dialog_ = new RecordDialog(settings_, engine_, this);
	record_check_dialog_->setAttribute(Qt::WA_ShowWithoutActivating);
	// As the menu entry takes its dialog's OK.
	connect(record_check_dialog_, &QDialog::accepted, this, [this] {
		if (!record_check_dialog_)
			return;
		record_check_dialog_->apply(&settings_);
		scheduleSave();
	});
	record_check_dialog_->show();
	return record_check_dialog_;
}

void MainWindow::noteRecordBox(const QString &text)
{
	if (checks_only_ || divert_record_boxes_for_check_) {
		notices_for_check_ << text;
		return;
	}
	// Posted like the other notices: the key's slot must not start a box's event loop, and a menu or another box in use holds it.
	record_boxes_pending_ << text;
	queueOlderNotices();
}

void MainWindow::showRecordNoticeOnce()
{
	if (settings_.record_notice_shown || record_notice_pending_)
		return;
	if (checks_only_) {
		settings_.record_notice_shown = true;
		scheduleSave();
		notices_for_check_ << QString::fromLatin1(RecordNoticeText());
		return;
	}
	// Posted like the Always on Top notice (queueOlderNotices); the flag is set when the box opens.
	record_notice_pending_ = true;
	queueOlderNotices();
}

void MainWindow::toggleRecording()
{
	if (closing_)
		return;
	if (engine_.recording()) {
		finishRecording();
		// A stop that left the file unfinished (the disk filled, the encoder failed, no stop within 10 s) says so in place of
		// "saved": the engine queues that failure, taken here at once rather than at the next poll.
		if (!takeRecordingEnds())
			feedback(QString::fromStdString(RecordSavedMessage(last_record_file_.toStdString())));
		return;
	}

	// The folder: the chosen one, else the user's Videos folder; it must exist and take a file. A check's window never records
	// into the Videos folder: its check gives it a folder.
	QString folder = settings_.record_folder.trimmed();
	if (folder.isEmpty() && !checks_only_)
		folder = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
	if (!FolderWritable(folder)) {
		noteRecordBox(QString::fromStdString(RecordFolderError(QDir::toNativeSeparators(folder).toStdString())));
		return;
	}

	// The encoder: one the PC lacks gives way to x264 for this recording; the setting stays.
	RecordEncoder encoder = settings_.record_encoder;
	if (encoder != RecordEncoder::X264 && !engine_.recordEncoderAvailable(encoder)) {
		feedback(QString::fromStdString(RecordFallbackMessage(encoder)));
		encoder = RecordEncoder::X264;
	}

	// The name: OBS's default format, in the folder. A name that exists (a second recording within the same second) gets a number,
	// so a file is never written over.
	char *generated = os_generate_formatted_filename(RecordExtension(settings_.record_format, settings_.record_quality), true,
							 kRecordFileNameFormat);
	QString name = QString::fromUtf8(generated);
	bfree(generated);
	const QDir dir(folder);
	if (dir.exists(name)) {
		const QFileInfo taken(name);
		for (int serial = 2; dir.exists(name) && serial < 1000; ++serial)
			name = QStringLiteral("%1 (%2).%3").arg(taken.completeBaseName()).arg(serial).arg(taken.suffix());
	}

	RecordJob job;
	job.path = QDir::toNativeSeparators(dir.filePath(name)).toStdString();
	job.format = settings_.record_format;
	job.encoder = encoder;
	job.quality = settings_.record_quality;
	job.advanced_json =
		settings_.record_advanced.value(QString::fromLatin1(RecordEncoderIniValue(encoder))).toStdString();
	job.source_rate = recordSourceRate();
	job.audio_offset_ms = settings_.audio_sync_offset_ms;
	const std::string reason = engine_.startRecording(job);
	if (!reason.empty()) {
		noteRecordBox(QString::fromStdString(reason));
		return;
	}
	showRecordNoticeOnce();
	updateRecordUi();
}

// Stops the recording that runs: the file is finished and the menu, the field and the timer go back. last_record_file_ is its name.
void MainWindow::finishRecording()
{
	if (!engine_.recording())
		return;
	last_record_file_ = QFileInfo(QString::fromStdString(engine_.recordingPath())).fileName();
	engine_.stopRecording();
	updateRecordUi();
}

// The engine's own ends (a source or size change, libobs's error) arrive here, at every poll. True when one of them failed.
bool MainWindow::takeRecordingEnds()
{
	RecordEnd end;
	bool any = false;
	bool any_failed = false;
	while (engine_.takeRecordingEnd(&end)) {
		any = true;
		const QString text = QString::fromStdString(RecordStoppedMessage(end.reason));
		feedback(text);
		last_record_file_ = QFileInfo(QString::fromStdString(end.path)).fileName();
		if (end.failed) {
			noteRecordBox(text);
			any_failed = true;
		}
	}
	if (any)
		updateRecordUi();
	return any_failed;
}

void MainWindow::stopRecordingForRestart()
{
	if (!engine_.recording())
		return;
	finishRecording();
	feedback(QString::fromStdString(RecordStoppedMessage(kRecordReasonRestart)));
}
