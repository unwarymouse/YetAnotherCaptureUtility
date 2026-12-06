// SPDX-License-Identifier: GPL-2.0-or-later
// UI check: File > Start Recording and File > Recording Settings... (plan 27). The window runs on the test pattern (640x360, 30 fps,
// no sound) and records into a folder of the check's own (never the Videos folder), which is removed at the end. The sound,
// the frame counts and the encoders are the record check's (tests/record_check.cpp); this section judges what the window does:
// the menu, the key, the REC field, the notice, the messages and boxes, the stops, and the Recording Settings dialog's keyboard.
#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QRegularExpression>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/record_presets.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "ui/main_window.h"
#include "ui/record_dialog.h"
#include "ui/settings_dialog.h"

using check::Check;
using check::Line;
using check::RunFor;
using namespace yavcu;

namespace {

// The seconds of a field "REC h:mm:ss"; -1 for a text that is not one.
int FieldSeconds(const QString &text)
{
	static const QRegularExpression pattern(QStringLiteral("^REC (\\d+):(\\d\\d):(\\d\\d)$"));
	const QRegularExpressionMatch m = pattern.match(text);
	if (!m.hasMatch())
		return -1;
	return m.captured(1).toInt() * 3600 + m.captured(2).toInt() * 60 + m.captured(3).toInt();
}

// Waits up to timeout_ms for the window to stop recording.
bool WaitNotRecording(const MainWindow &window, int timeout_ms)
{
	QElapsedTimer clock;
	clock.start();
	while (window.recordingForCheck() && clock.elapsed() < timeout_ms)
		RunFor(50);
	return !window.recordingForCheck();
}

// The test pattern is the source and its frames flow (the capture field names it).
bool WaitPatternFlowing(MainWindow &window, int timeout_ms)
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < timeout_ms) {
		if (window.statusTexts().value(0) == QStringLiteral("YAVCU test pattern, 360p 30") &&
		    window.sourceSize() == QSize(640, 360))
			return true;
		RunFor(50);
	}
	return false;
}

// The widgets of the dialog in the order Tab visits them, from `first`: those a Tab stop can land on now (shown, enabled, taking Tab).
QList<QWidget *> TabStops(QWidget *dialog, QWidget *first)
{
	QList<QWidget *> stops;
	QWidget *w = first;
	for (int i = 0; i < 200; ++i) {
		if (w->isVisibleTo(dialog) && w->isEnabled() && (w->focusPolicy() & Qt::TabFocus))
			stops << w;
		w = w->nextInFocusChain();
		if (w == first)
			break;
	}
	return stops;
}

QString NamesOf(const QList<QWidget *> &widgets)
{
	QStringList names;
	for (const QWidget *w : widgets)
		names << (w->objectName().isEmpty() ? QString::fromLatin1(w->metaObject()->className()) : w->objectName());
	return names.join(QStringLiteral(", "));
}

} // namespace

namespace uicheck {

void CheckRecording(Engine &engine, MainWindow &window, const QString &temp_folder)
{
	const QString record_root = QDir(temp_folder).filePath(QStringLiteral("record"));
	QDir().mkpath(record_root);
	const Settings start_settings = window.settings();
	window.setRecordFolderForCheck(record_root);
	window.setRecordNoticeShownForCheck(false);
	const QStringList notices_before = window.noticesForCheck();

	QMenu *file_menu = nullptr;
	for (QMenu *menu : window.findChildren<QMenu *>())
		if (menu->title() == QStringLiteral("&File"))
			file_menu = menu;
	QAction *record = window.findChild<QAction *>(QStringLiteral("record"));
	QAction *record_settings = window.findChild<QAction *>(QStringLiteral("recordSettings"));
	Check(file_menu && record && record_settings, "File has Start Recording (record) and Recording Settings... (recordSettings)");
	if (!file_menu || !record || !record_settings)
		return;

	// The window is on the test pattern, frames flowing.
	if (!WaitPatternFlowing(window, 100)) {
		window.useTestPatternForCheck();
		WaitPatternFlowing(window, 6000);
	}
	Check(window.statusTexts().value(0) == QStringLiteral("YAVCU test pattern, 360p 30") && window.sourceSize() == QSize(640, 360),
	      "the recording section starts on the test pattern, 640x360 at 30 fps");

	// ---- the menu ------------------------------------------------------------------------------------------------------
	const QStringList entries = EntryTexts(*file_menu);
	QStringList file_keys;
	const bool all_keyed = UniqueKeys(entries, &file_keys);
	Line(QStringLiteral("File entries: %1; access keys: %2").arg(entries.join(QStringLiteral(" | ")), file_keys.join(QStringLiteral(", "))));
	Check(entries == QStringList({QStringLiteral("Capture &Source..."), QStringLiteral("Start &Recording"),
				      QStringLiteral("Recordin&g Settings..."), QStringLiteral("Se&ttings..."), QStringLiteral("&Profile"),
				      QStringLiteral("E&xit")}),
	      "File's entries in order are Capture Source..., Start Recording, Recording Settings..., Settings..., Profile, Exit");
	Check(all_keyed, "every File entry has an access key and no two share one (S, R, G, T, P, X)");
	Check(window.actions().contains(record) && !record->autoRepeat() && record->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_R) &&
		      record->shortcuts().size() == 1,
	      "Start Recording has the key Ctrl+R (one key), works in fullscreen and does not repeat when the key is held");
	Check(record_settings->isEnabled() && record_settings->shortcut().isEmpty(), "Recording Settings... is enabled and has no key");
	Check(window.recordFieldTextForCheck().isEmpty() && window.statusTexts().size() == 6 && !window.recordingForCheck(),
	      "no recording runs and the REC field is not among the six status fields");

	// ---- the key's row in the Settings dialog -----------------------------------------------------------------------------
	{
		SettingsDialog dialog(window.screenshotKeys(), window.shortcutUses(), &window);
		QLineEdit *field = dialog.findChild<QLineEdit *>(QStringLiteral("keyRecord"));
		QPushButton *button = dialog.findChild<QPushButton *>(QStringLiteral("changeKeyRecord"));
		Check(field && button && field->text() == QStringLiteral("Ctrl+R") &&
			      field->accessibleName() == QStringLiteral("Key for Start or stop recording") &&
			      button->accessibleName() == QStringLiteral("Change the key for Start or stop recording") &&
			      SettingsDialog::ActionName(6) == QStringLiteral("Start or stop recording"),
		      "the Settings dialog has the row \"Start or stop recording\" holding Ctrl+R");
		// Ctrl+R is the action's alone: the window's other entries do not list it.
		bool taken_elsewhere = false;
		for (const yavcu::KeyUse &use : window.shortcutUses())
			taken_elsewhere = taken_elsewhere || use.key == "Ctrl+R";
		Check(!taken_elsewhere, "no other entry of the window has Ctrl+R");
	}

	// ---- start: the state, the field and the notice ----------------------------------------------------------------------
	window.clearMessagesForCheck();
	QElapsedTimer since_start;
	window.toggleRecording();
	since_start.start();
	Check(window.recordingForCheck() && record->text() == QStringLiteral("Stop &Recording") && !record_settings->isEnabled(),
	      "Start Recording starts a recording: the entry reads \"Stop &Recording\" and Recording Settings... is greyed");
	QString first_field;
	while (since_start.elapsed() < 1500 && (first_field = window.recordFieldTextForCheck()).isEmpty())
		RunFor(50);
	const int first_seconds = FieldSeconds(first_field);
	Line(QStringLiteral("the field %1 ms after the start: \"%2\"").arg(since_start.elapsed()).arg(first_field));
	Check(first_seconds >= 0 && first_seconds <= 1 && first_field.startsWith(QStringLiteral("REC 0:00:0")),
	      "the field reads REC 0:00:0x within 1.5 s of the start");
	const QStringList texts = window.statusTexts();
	Check(texts.size() == 7 && FieldSeconds(texts.value(1)) >= 0 && texts.value(0).startsWith(QStringLiteral("YAVCU")),
	      "while recording the REC field is the second of the status fields, before the output rate");
	QLabel *field_widget = window.findChild<QLabel *>(QStringLiteral("recordField"));
	Check(field_widget && !field_widget->isHidden() && field_widget->accessibleDescription() == QStringLiteral("Recording"),
	      "the field is the label recordField, described \"Recording\"");
	Check(window.noticesForCheck().size() == notices_before.size() + 1 &&
		      window.noticesForCheck().last() == QString::fromLatin1(RecordNoticeText()) && window.settings().record_notice_shown &&
		      QString::fromLatin1(RecordNoticeText()).endsWith(QStringLiteral("This message is shown once.")),
	      "the first start gave the notice once (its text recorded, [view] record_notice_shown set)");
	// The dialog does not open while recording, and the entry does nothing.
	Check(window.openRecordDialogForCheck() == nullptr, "Recording Settings... cannot be opened while recording");
	// The notice's box is the only one: the field and the clock go on.
	while (since_start.elapsed() < 2600)
		RunFor(50);
	const QString later_field = window.recordFieldTextForCheck();
	Line(QStringLiteral("the field %1 ms after the start: \"%2\"").arg(since_start.elapsed()).arg(later_field));
	Check(FieldSeconds(later_field) >= 2, "the field reads REC 0:00:02 or more after 2.5 s");

	// ---- stop: the message and the file ------------------------------------------------------------------------------------
	window.clearMessagesForCheck();
	window.toggleRecording();
	const QString file_name = window.lastRecordFileForCheck();
	const QString file_path = QDir(record_root).filePath(file_name);
	Line(QStringLiteral("stopped: %1, %2 bytes; messages: %3")
		     .arg(file_name)
		     .arg(QFileInfo(file_path).size())
		     .arg(window.messagesForCheck().join(QStringLiteral(" | "))));
	Check(!window.recordingForCheck() && window.messagesForCheck() == QStringList({QStringLiteral("Recording saved: %1").arg(file_name)}),
	      "Stop Recording stops it and says \"Recording saved: <file name>\"");
	static const QRegularExpression name_pattern(QStringLiteral("^\\d{4}-\\d{2}-\\d{2} \\d{2}-\\d{2}-\\d{2}\\.mkv$"));
	Check(name_pattern.match(file_name).hasMatch() && QFileInfo(file_path).isFile() && QFileInfo(file_path).size() > 10 * 1024,
	      "the file is in the check's folder, named YYYY-MM-DD hh-mm-ss.mkv, and holds more than 10 kB");
	Check(record->text() == QStringLiteral("Start &Recording") && record_settings->isEnabled() &&
		      window.recordFieldTextForCheck().isEmpty() && window.statusTexts().size() == 6,
	      "after the stop the entry reads \"Start &Recording\" again, Recording Settings... is enabled and the REC field is gone");

	// ---- a second start: no second notice; then a source change stops it --------------------------------------------------------
	window.clearMessagesForCheck();
	const int notices_after_first = (int)window.noticesForCheck().size();
	window.toggleRecording();
	RunFor(700);
	Check(window.recordingForCheck() && (int)window.noticesForCheck().size() == notices_after_first,
	      "a second start in the same check gives no second notice");
	window.clearMessagesForCheck();
	window.useTestPatternForCheck(); // the capture-source section's way of making a new source
	const bool stopped = WaitNotRecording(window, 4000);
	RunFor(300);
	Line(QStringLiteral("after a new capture source: recording %1; messages: %2")
		     .arg(window.recordingForCheck() ? QStringLiteral("on") : QStringLiteral("off"),
			  window.messagesForCheck().join(QStringLiteral(" | "))));
	Check(stopped && window.messagesForCheck().contains(QStringLiteral("Recording stopped: the capture source changed")),
	      "a new capture source stops the recording with \"Recording stopped: the capture source changed\"");
	Check(record->text() == QStringLiteral("Start &Recording") && record_settings->isEnabled() &&
		      window.recordFieldTextForCheck().isEmpty() && window.statusTexts().size() == 6,
	      "after the engine's stop the entry, Recording Settings... and the field are as without a recording");
	const QString stopped_file = window.lastRecordFileForCheck();
	Check(name_pattern.match(stopped_file).hasMatch() && stopped_file != file_name &&
		      QFileInfo(QDir(record_root).filePath(stopped_file)).isFile() &&
		      QFileInfo(QDir(record_root).filePath(stopped_file)).size() > 0,
	      "the file of the stopped recording exists in the folder");
	WaitPatternFlowing(window, 6000);

	// ---- an encoder the PC lacks: x264 for this recording, the setting stays --------------------------------------------------
	{
		bool have_missing = false;
		RecordEncoder missing = RecordEncoder::X264;
		for (RecordEncoder encoder : AllRecordEncoders())
			if (!have_missing && !engine.recordEncoderAvailable(encoder)) {
				have_missing = true;
				missing = encoder;
			}
		if (have_missing) {
			window.setRecordEncoderForCheck(missing);
			window.clearMessagesForCheck();
			window.toggleRecording();
			RunFor(700);
			const bool running = window.recordingForCheck();
			const QStringList messages = window.messagesForCheck();
			window.toggleRecording();
			Line(QStringLiteral("a missing encoder (%1): recording %2; messages: %3")
				     .arg(QString::fromLatin1(RecordEncoderText(missing)), running ? QStringLiteral("on") : QStringLiteral("off"),
					  messages.join(QStringLiteral(" | "))));
			Check(running && messages.contains(QString::fromStdString(RecordFallbackMessage(missing))) &&
				      window.settings().record_encoder == missing,
			      "an encoder the PC does not have gives \"The encoder <name> is not available; Software (x264) is used.\", "
			      "x264 records, and the setting is not changed");
			window.setRecordEncoderForCheck(start_settings.record_encoder);
		} else {
			Line(QStringLiteral("every encoder is available on this PC: the fallback to x264 is not judged"));
		}
	}

	// ---- a folder that cannot be written to ----------------------------------------------------------------------------------
	{
		const QString missing_folder = QDir(temp_folder).filePath(QStringLiteral("missing/deeper"));
		window.setRecordFolderForCheck(missing_folder);
		const int notices_now = (int)window.noticesForCheck().size();
		window.toggleRecording();
		const QString expected = QString::fromStdString(RecordFolderError(QDir::toNativeSeparators(missing_folder).toStdString()));
		Line(QStringLiteral("a missing folder: recording %1; notice: %2")
			     .arg(window.recordingForCheck() ? QStringLiteral("on") : QStringLiteral("off"),
				  window.noticesForCheck().value(notices_now)));
		Check(!window.recordingForCheck() && (int)window.noticesForCheck().size() == notices_now + 1 &&
			      window.noticesForCheck().last() == expected && !QFileInfo::exists(missing_folder),
		      "a missing folder starts nothing, makes no folder and gives \"The folder <folder> cannot be written to. Choose another "
		      "in File > Recording Settings....\"");
		// A path that is a file is no folder either.
		window.setRecordFolderForCheck(file_path);
		window.toggleRecording();
		Check(!window.recordingForCheck() && (int)window.noticesForCheck().size() == notices_now + 2 &&
			      window.noticesForCheck().last() ==
				      QString::fromStdString(RecordFolderError(QDir::toNativeSeparators(file_path).toStdString())),
		      "a file where the folder should be starts nothing and gives the same refusal");
		window.setRecordFolderForCheck(QString());
		window.toggleRecording();
		Check(!window.recordingForCheck() && (int)window.noticesForCheck().size() == notices_now + 3,
		      "a check's window with no folder of its own never records into the Videos folder (it refuses like a missing folder)");
		window.setRecordFolderForCheck(record_root);
	}

	// ---- the Recording Settings dialog's keyboard --------------------------------------------------------------------------------
	{
		RecordDialog *dialog = window.openRecordDialogForCheck();
		Check(dialog != nullptr && dialog->windowTitle() == QString::fromLatin1(RecordSettingsTitle()),
		      "Recording Settings opens (not while recording) with the title \"Recording Settings - Yet Another Video Capture Utility\"");
		if (!dialog)
			goto cleanup;
		QLineEdit *folder = dialog->findChild<QLineEdit *>(QStringLiteral("recordFolder"));
		QPushButton *browse = dialog->findChild<QPushButton *>(QStringLiteral("recordBrowse"));
		QComboBox *format = dialog->findChild<QComboBox *>(QStringLiteral("recordFormat"));
		QComboBox *encoder = dialog->findChild<QComboBox *>(QStringLiteral("recordEncoder"));
		QComboBox *quality = dialog->findChild<QComboBox *>(QStringLiteral("recordQuality"));
		QLabel *note = dialog->findChild<QLabel *>(QStringLiteral("recordLosslessNote"));
		QPushButton *defaults = dialog->findChild<QPushButton *>(QStringLiteral("recordDefaults"));
		QDialogButtonBox *box = dialog->findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		Check(folder && browse && format && encoder && quality && note && defaults && ok && cancel,
		      "the dialog has Folder, Browse, Format, Encoder, Quality, the Lossless note, Defaults, OK and Cancel");
		if (!folder || !browse || !format || !encoder || !quality || !note || !defaults || !ok || !cancel) {
			dialog->close();
			goto cleanup;
		}
		auto stops = [&] { return TabStops(dialog, folder); };
		Check(folder->text() == record_root,
		      "the folder field holds the folder of the settings (the check's own)");
		QList<QWidget *> order = stops();
		Line(QStringLiteral("tab order, Advanced off: %1").arg(NamesOf(order)));
		Check(order == QList<QWidget *>({folder, browse, format, encoder, quality, ok, cancel}),
		      "Tab visits Folder, Browse, Format, Encoder, Quality, then OK and Cancel (Advanced off)");

		// Lossless: Format is disabled and the note is the next tab stop after Quality.
		quality->setCurrentIndex(quality->findData((int)RecordQuality::Lossless));
		RunFor(50);
		order = stops();
		const qsizetype quality_at = order.indexOf(quality);
		Line(QStringLiteral("tab order, Lossless: %1").arg(NamesOf(order)));
		Check(!format->isEnabled() && !note->isHidden() && note->text() == QString::fromLatin1(RecordLosslessNote()) &&
			      quality_at >= 0 && order.value(quality_at + 1) == note && order.value(quality_at + 2) == ok &&
			      !order.contains(format),
		      "with Quality Lossless Format is disabled and the note is the next tab stop after Quality");

		// Advanced: the panel, its first control after Quality, Defaults after the panel.
		quality->setCurrentIndex(quality->findData((int)RecordQuality::Advanced));
		RunFor(400);
		QWidget *panel = dialog->findChild<QWidget *>(QStringLiteral("recordAdvanced"));
		order = stops();
		const qsizetype advanced_quality_at = order.indexOf(quality);
		const qsizetype defaults_at = order.indexOf(defaults);
		bool panel_between = advanced_quality_at >= 0 && defaults_at > advanced_quality_at + 1;
		for (qsizetype i = advanced_quality_at + 1; panel_between && i < defaults_at; ++i)
			panel_between = panel && panel->isAncestorOf(order[i]);
		Line(QStringLiteral("tab order, Advanced: %1").arg(NamesOf(order)));
		Check(panel && panel->isVisibleTo(dialog) && panel == dialog->propertiesViewForCheck() && panel_between &&
			      order.value(defaults_at + 1) == ok && order.value(defaults_at + 2) == cancel && order.last() == cancel,
		      "with Quality Advanced the panel recordAdvanced appears, its first control is reached by Tab after Quality, and Defaults "
		      "comes after the panel's controls, before OK and Cancel");

		// Every label has an access key and no two share one (Advanced on, so Defaults counts).
		QStringList label_texts;
		for (const QLabel *label : dialog->findChildren<QLabel *>())
			if (label->buddy() && !label->text().isEmpty())
				label_texts << label->text();
		label_texts << browse->text() << defaults->text();
		QStringList dialog_keys;
		const bool keyed = UniqueKeys(label_texts, &dialog_keys);
		Line(QStringLiteral("dialog access keys: %1").arg(dialog_keys.join(QStringLiteral(", "))));
		Check(keyed && label_texts.size() == 6, "every label of the dialog has an access key and no two share one (F, B, O, E, Q, D)");

		// Cancel changes nothing; OK applies.
		folder->setText(QStringLiteral("somewhere else"));
		format->setCurrentIndex(format->findData((int)RecordFormat::Mp4));
		quality->setCurrentIndex(quality->findData((int)RecordQuality::Indistinguishable));
		const Settings before_cancel = window.settings();
		cancel->click();
		RunFor(100);
		Check(window.settings() == before_cancel && !dialog->isVisible(), "Cancel closes the dialog and changes nothing in the settings");
		dialog = window.openRecordDialogForCheck();
		folder = dialog ? dialog->findChild<QLineEdit *>(QStringLiteral("recordFolder")) : nullptr;
		format = dialog ? dialog->findChild<QComboBox *>(QStringLiteral("recordFormat")) : nullptr;
		box = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
		if (dialog && folder && format && box) {
			Check(folder->text() == record_root && format->currentData().toInt() == (int)RecordFormat::Mkv,
			      "a dialog opened again shows the settings as they were");
			format->setCurrentIndex(format->findData((int)RecordFormat::Mp4));
			box->button(QDialogButtonBox::Ok)->click();
			RunFor(100);
			Check(window.settings().record_format == RecordFormat::Mp4 && window.settings().record_folder == record_root &&
				      window.settings().record_quality == start_settings.record_quality,
			      "OK stores the dialog's choices in the settings");
			dialog = window.openRecordDialogForCheck();
			format = dialog ? dialog->findChild<QComboBox *>(QStringLiteral("recordFormat")) : nullptr;
			box = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
			if (dialog && format && box) {
				format->setCurrentIndex(format->findData((int)start_settings.record_format));
				box->button(QDialogButtonBox::Ok)->click();
				RunFor(100);
			}
		} else {
			Check(false, "the dialog opens again");
		}
	}

cleanup:
	// The section leaves the settings as it found them, and its folder is removed.
	window.setRecordFolderForCheck(start_settings.record_folder);
	window.setRecordNoticeShownForCheck(start_settings.record_notice_shown);
	window.setRecordEncoderForCheck(start_settings.record_encoder);
	Check(!window.recordingForCheck() && window.settings().record_format == start_settings.record_format &&
		      window.settings().record_quality == start_settings.record_quality &&
		      window.settings().record_encoder == start_settings.record_encoder,
	      "the section ends with no recording and the recording settings as it found them");
	const bool removed = QDir(record_root).removeRecursively();
	Check(removed && !QFileInfo::exists(record_root), "the section's recording folder and its files are removed again");
}

} // namespace uicheck
