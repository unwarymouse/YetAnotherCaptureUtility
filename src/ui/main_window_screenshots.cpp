// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the screenshot keys and taking a screenshot
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageWriter>
#include <QMenu>
#include <QMessageBox>
#include <QStackedWidget>
#include <vector>
#include "core/screenshot.h"
#include "core/status_text.h"
#include "output/output_stage.h"
#include "ui/filters_window.h"
#include "ui/key_capture_dialog.h"
#include "ui/settings_dialog.h"
#include "ui/video_widget.h"

using namespace yavcu;

// The keys the settings gave the screenshot actions, Audio > Sync Test and the two filter toggles, judged as the Change... box
// judges a key: one that another entry of the window has, or that an earlier one of these actions has, is not used. The action
// falls back to its default key, and when that is taken too, to no key; the log names the key and what has it. The actions were
// built with the keys as read. They are judged in the Settings dialog's order: Sync Test after the screenshot actions, the filter
// toggles after it and Start Recording last.
void MainWindow::checkScreenshotKeys()
{
	constexpr int n = SettingsDialog::kRowCount;
	QString *texts[n] = {&settings_.key_screenshot_raw, &settings_.key_screenshot_processed, &settings_.key_screenshot_both,
			     &settings_.key_sync_test,      &settings_.key_video_filters,        &settings_.key_audio_filters,
			     &settings_.key_record};
	const char *names[n] = {"screenshot_raw", "screenshot_processed", "screenshot_both", "sync_test",
				"video_filters",  "audio_filters",        "record"};
	const char *defaults[n] = {yavcu::kDefaultKeyRaw,         yavcu::kDefaultKeyProcessed,    yavcu::kDefaultKeyBoth,
				   yavcu::kDefaultKeySyncTest,    yavcu::kDefaultKeyVideoFilters, yavcu::kDefaultKeyAudioFilters,
				   yavcu::kDefaultKeyRecord};
	QAction *const actions[n] = {screenshot_actions_[0], screenshot_actions_[1],   screenshot_actions_[2], sync_action_,
				     video_filters_on_action_, audio_filters_on_action_, record_action_};
	std::vector<yavcu::KeyUse> uses = shortcutUses();
	for (int i = 0; i < n; ++i) {
		const QString user = QString::fromStdString(yavcu::KeyConflict(texts[i]->toStdString(), uses));
		if (!user.isEmpty()) {
			const QString taken = *texts[i];
			QString chosen = QString::fromLatin1(defaults[i]);
			const bool default_taken = !yavcu::KeyConflict(chosen.toStdString(), uses).empty();
			if (default_taken)
				chosen.clear();
			logWarning(QStringLiteral("The key \"%1\" for %2 in the settings is already used by %3; %4.")
					   .arg(taken, QString::fromLatin1(names[i]), user,
						default_taken ? QStringLiteral("the default %1 is used by another entry too, so the action has no key")
								      .arg(QString::fromLatin1(defaults[i]))
							      : QStringLiteral("the default %1 is used").arg(chosen)));
			*texts[i] = chosen;
			actions[i]->setShortcut(chosen.isEmpty() ? QKeySequence()
								 : QKeySequence::fromString(chosen, QKeySequence::PortableText));
		}
		uses.push_back({texts[i]->toStdString(), SettingsDialog::ActionName(i).toStdString()});
	}
}

ScreenshotKeys MainWindow::screenshotKeys() const
{
	return {settings_.key_screenshot_raw, settings_.key_screenshot_processed, settings_.key_screenshot_both,
		settings_.key_sync_test,      settings_.key_video_filters,        settings_.key_audio_filters,
		settings_.key_record};
}

void MainWindow::applyScreenshotKeys(const ScreenshotKeys &keys)
{
	const ScreenshotKeys before = screenshotKeys();
	if (keys == before)
		return;
	settings_.key_screenshot_raw = keys.raw;
	settings_.key_screenshot_processed = keys.processed;
	settings_.key_screenshot_both = keys.both;
	settings_.key_sync_test = keys.sync_test;
	settings_.key_video_filters = keys.video_filters;
	settings_.key_audio_filters = keys.audio_filters;
	settings_.key_record = keys.record;
	constexpr int n = SettingsDialog::kRowCount;
	const QString now[n] = {keys.raw,        keys.processed,    keys.both,         keys.sync_test,
				keys.video_filters, keys.audio_filters, keys.record};
	const QString was[n] = {before.raw,        before.processed,    before.both,         before.sync_test,
				before.video_filters, before.audio_filters, before.record};
	QAction *const actions[n] = {screenshot_actions_[0], screenshot_actions_[1],   screenshot_actions_[2], sync_action_,
				     video_filters_on_action_, audio_filters_on_action_, record_action_};
	int changed = 0, last_changed = 0;
	for (int i = 0; i < n; ++i) {
		actions[i]->setShortcut(now[i].isEmpty() ? QKeySequence()
							 : QKeySequence::fromString(now[i], QKeySequence::PortableText));
		if (now[i] != was[i]) {
			++changed;
			last_changed = i;
		}
	}
	// One message: a later one would replace an earlier one on the status bar, so with several changed keys it names all three
	// screenshot keys, and each of Sync Test's and the filter toggles' that changed.
	auto readable = [&now](int i) { return KeyCaptureDialog::ReadableKey(now[i]).toStdString(); };
	if (changed > 1) {
		QString text = QString::fromStdString(yavcu::KeysChangedText(readable(0), readable(1), readable(2)));
		for (int i = 3; i < n; ++i)
			if (now[i] != was[i])
				text += QStringLiteral(", %1 %2").arg(SettingsDialog::ActionName(i),
								     now[i].isEmpty() ? tr("None") : QString::fromStdString(readable(i)));
		feedback(text);
	} else if (changed == 1)
		feedback(QString::fromStdString(
			yavcu::KeyChangedText(SettingsDialog::ActionName(last_changed).toStdString(), readable(last_changed))));
	// The filter windows' lines name the toggles' keys.
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
		if (FiltersWindow *window = filtersWindow(kind))
			window->updateOffNote();
	// OK saves at once, not with the delay of the other settings.
	save_timer_.stop();
	saveNow();
}

std::vector<yavcu::KeyUse> MainWindow::shortcutUses() const
{
	std::vector<yavcu::KeyUse> uses;
	for (const QAction *action : findChildren<QAction *>()) {
		if (action->isSeparator() || action == screenshot_actions_[0] || action == screenshot_actions_[1] ||
		    action == screenshot_actions_[2] || action == sync_action_ || action == video_filters_on_action_ ||
		    action == audio_filters_on_action_ || action == record_action_)
			continue;
		const std::string title = yavcu::PlainEntryTitle(action->text().toStdString());
		for (const QKeySequence &shortcut : action->shortcuts())
			uses.push_back({shortcut.toString(QKeySequence::PortableText).toStdString(), title});
	}
	// A menu opens with Alt and the letter of its title.
	for (const QMenu *menu : menus_) {
		const QString text = menu->title();
		const qsizetype at = text.indexOf(QLatin1Char('&'));
		if (at >= 0 && at + 1 < text.size() && text.at(at + 1) != QLatin1Char('&'))
			uses.push_back({(QStringLiteral("Alt+") + text.at(at + 1).toUpper()).toStdString(),
					yavcu::PlainEntryTitle(text.toStdString())});
	}
	// F2 renames a filter in the two Filters windows, whose own list takes it before a window-wide key of the same name.
	uses.push_back({"F2", "Rename in the Filters windows"});
	// The toggles' keys work in the Filters windows too, where Alt and a letter press a button (Alt+R removes a filter): such a
	// key would do two things there. After the menus, so a letter a menu has too is named by its menu.
	for (const QString &text : FiltersWindow::AccessKeyTexts()) {
		const qsizetype at = text.indexOf(QLatin1Char('&'));
		if (at < 0 || at + 1 >= text.size() || text.at(at + 1) == QLatin1Char('&'))
			continue;
		std::string plain = yavcu::PlainEntryTitle(text.toStdString());
		if (!plain.empty() && plain.back() == ':')
			plain.pop_back(); // "Filters:", the list's label
		uses.push_back({(QStringLiteral("Alt+") + text.at(at + 1).toUpper()).toStdString(), plain + " in the Filters windows"});
	}
	return uses;
}

// What a screenshot is as a file: the picture's bytes (B, G, R, A) as a JPEG, quality 95. Empty text when it was written,
// else the reason it was not. The file is made new: one that exists is never opened, and *taken says that was why.
static QString WriteJpeg(const std::vector<uint8_t> &bgra, uint32_t width, uint32_t height, const QString &path, bool *taken)
{
	*taken = false;
	// Qt's JPEG writer is a plugin that sits beside the program; the program says so when it is missing.
	if (!QImageWriter::supportedImageFormats().contains("jpg"))
		return QObject::tr("this installation of the program cannot write JPEG files");
	// RGB32 ignores the alpha byte: the file is opaque whatever the source's alpha.
	const QImage image(bgra.data(), (int)width, (int)height, (qsizetype)width * 4, QImage::Format_RGB32);
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
		*taken = QFileInfo::exists(path);
		return file.errorString();
	}
	QImageWriter writer(&file, "jpg");
	writer.setQuality(95);
	const bool written = writer.write(image);
	const QString reason = writer.errorString();
	file.close();
	if (written && file.error() == QFileDevice::NoError)
		return QString();
	QFile::remove(path); // no half file stays behind (this call made it)
	return reason.isEmpty() ? QObject::tr("the file could not be written") : reason;
}

void MainWindow::takeScreenshot(bool raw, bool processed)
{
	const QDateTime when = screenshot_time_for_check_.isValid() ? screenshot_time_for_check_ : QDateTime::currentDateTime();
	// With no picture yet (the message page is shown) there is nothing to take; a source that delivers no new frame within
	// 2 seconds counts as no picture too.
	OutputStage::FrameCapture capture;
	capture.want_raw = raw;
	capture.want_processed = processed;
	if (!stage_ok_ || stack_->currentWidget() != video_ || !stage_->captureFrames(&capture, 2000)) {
		feedback(QString::fromStdString(yavcu::NoScreenshotPictureText()));
		return;
	}

	struct Shot {
		yavcu::ScreenshotKind kind;
		const std::vector<uint8_t> *bgra;
		uint32_t width, height;
	};
	std::vector<Shot> shots;
	if (raw)
		shots.push_back({yavcu::ScreenshotKind::Raw, &capture.raw, capture.raw_width, capture.raw_height});
	if (processed)
		shots.push_back({yavcu::ScreenshotKind::Processed, &capture.processed, capture.processed_width, capture.processed_height});
	auto name_of = [&when](yavcu::ScreenshotKind kind, int serial) {
		const QDate day = when.date();
		const QTime time = when.time();
		return QString::fromStdString(yavcu::ScreenshotFileName(day.year(), day.month(), day.day(), time.hour(), time.minute(),
									time.second(), kind, serial));
	};
	auto failed = [this](const QString &name, const QString &reason) {
		reportScreenshotFailure(QString::fromStdString(yavcu::ScreenshotFailureText(name.toStdString(), reason.toStdString())));
	};

	// A check's window saves only into the folder its check gave it.
	QString folder = screenshot_folder_;
	// Beside the settings: the program's folder, or the user's data folder when the program's folder cannot be written (Program
	// Files).
	if (folder.isEmpty() && !checks_only_)
		folder = (settings_folder_.isEmpty() ? QCoreApplication::applicationDirPath() : settings_folder_) +
			 QStringLiteral("/screenshots");
	if (folder.isEmpty()) {
		failed(name_of(shots[0].kind, 1), tr("this check's window was given no folder to save into"));
		return;
	}
	if (!QDir().mkpath(folder)) {
		failed(name_of(shots[0].kind, 1), tr("the folder %1 could not be made").arg(QDir::toNativeSeparators(folder)));
		return;
	}
	const QDir dir(folder);
	QStringList saved;
	// The first serial for which no file of this screenshot exists (_2, _3, ... when names are taken in one second): the two
	// files of Both carry the same one.
	int first_serial = 1;
	for (; first_serial < 9999; ++first_serial) {
		bool free = true;
		for (const Shot &shot : shots)
			free = free && !dir.exists(name_of(shot.kind, first_serial));
		if (free)
			break;
	}
	for (const Shot &shot : shots) {
		// A name taken between the look and the write (the file is made new) raises the serial and tries again.
		for (int serial = first_serial;; ++serial) {
			const QString name = name_of(shot.kind, serial);
			bool taken = false;
			const QString reason = WriteJpeg(*shot.bgra, shot.width, shot.height, dir.filePath(name), &taken);
			if (reason.isEmpty()) {
				saved << name;
				break;
			}
			if (taken && serial < 9999)
				continue;
			failed(name, taken ? tr("there is no free file name") : reason);
			break;
		}
	}
	if (saved.size() == 2)
		feedback(QString::fromStdString(yavcu::ScreenshotsSavedText(saved[0].toStdString(), saved[1].toStdString())));
	else if (saved.size() == 1)
		feedback(QString::fromStdString(yavcu::ScreenshotSavedText(saved[0].toStdString())));
}

void MainWindow::reportScreenshotFailure(const QString &text)
{
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	screenshot_failures_ << text;
	queueScreenshotFailures();
}

void MainWindow::queueScreenshotFailures()
{
	if (screenshot_failure_queued_ || screenshot_failures_.isEmpty())
		return;
	screenshot_failure_queued_ = true;
	QTimer::singleShot(0, this, [this] {
		screenshot_failure_queued_ = false;
		showScreenshotFailure();
	});
}

void MainWindow::showScreenshotFailure()
{
	// Another box or dialog is open, or the menu is in use: the text waits and the next poll queues this again.
	if (screenshot_failures_.isEmpty() || noticeMustWait())
		return;
	const QString text = screenshot_failures_.takeFirst();
	QMessageBox::warning(noticeParent(), tr("Screenshot"), text); // a screenshot of the preview: its window keeps the focus
	queueScreenshotFailures(); // the next text, if any, in a box of its own
}
