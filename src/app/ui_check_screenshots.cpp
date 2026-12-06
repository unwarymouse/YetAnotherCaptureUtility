// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGroupBox>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QShortcutEvent>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QtMath>
#include <QTime>
#include <functional>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/crop.h"
#include "core/scaling.h"
#include "core/screenshot.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "ui/key_capture_dialog.h"
#include "ui/main_window.h"
#include "ui/settings_dialog.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {

QAction *Find(MainWindow &window, const char *object_name)
{
	return window.findChild<QAction *>(QString::fromLatin1(object_name));
}

QMenu *TopMenu(MainWindow &window, const QString &plain_title)
{
	for (QAction *a : window.menuBar()->actions())
		if (a->text().remove(QLatin1Char('&')) == plain_title)
			return a->menu();
	return nullptr;
}

// A day of the check's own: the clock is replaced by it, so the names are known.
QDateTime At(int second)
{
	return QDateTime(QDate(2026, 11, 15), QTime(14, 30, second));
}

QStringList FilesIn(const QString &folder)
{
	return QDir(folder).entryList({QStringLiteral("*")}, QDir::Files, QDir::Name);
}

// The size of the picture area in pixels, which is the size of what the output presents.
QSize PictureAreaPixels(MainWindow &window)
{
	const QWidget *picture = window.findChild<QWidget *>(QStringLiteral("capturePicture"));
	if (!picture)
		return QSize();
	const qreal ratio = picture->devicePixelRatioF();
	return QSize(qRound(picture->width() * ratio), qRound(picture->height() * ratio));
}

// What a file is as a JPEG: its size, and whether it starts as a JPEG file does and Qt reads it as one.
struct JpegFile {
	bool is_jpeg = false;
	QSize size;
	bool has_picture = false; // the picture is not one colour
};
JpegFile ReadJpeg(const QString &path)
{
	JpegFile result;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return result;
	const QByteArray start = file.read(3);
	file.close();
	QImageReader reader(path);
	result.is_jpeg = start == QByteArray("\xFF\xD8\xFF", 3) && reader.format() == "jpeg";
	const QImage image = reader.read();
	result.size = image.size();
	int low = 255, high = 0;
	for (int y = 0; y < image.height(); y += 4)
		for (int x = 0; x < image.width(); x += 4) {
			const int gray = qGray(image.pixel(x, y));
			low = qMin(low, gray);
			high = qMax(high, gray);
		}
	result.has_picture = high - low > 30;
	return result;
}

// The x of the first bright pixel in a row of the test pattern's lower half (its white bar), -1 when there is none.
int BarX(const QImage &image, int y)
{
	for (int x = 0; x < image.width(); ++x)
		if (qGray(image.pixel(x, y)) > 197)
			return x;
	return -1;
}

// One key press, then its release, sent to a box that is not shown (nothing takes the keyboard focus).
void PressInBox(KeyCaptureDialog &box, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	QKeyEvent press(QEvent::KeyPress, key, modifiers);
	QCoreApplication::sendEvent(&box, &press);
	QKeyEvent release(QEvent::KeyRelease, key, modifiers);
	QCoreApplication::sendEvent(&box, &release);
}

// What the Change... box did when the given keys were pressed in it, one after the other.
struct BoxRun {
	bool accepted = false;
	bool closed = false;
	QString key;
	QStringList shown_after; // the box's text after each key
};
using KeyPressSpec = std::pair<Qt::Key, Qt::KeyboardModifiers>;

// Clicks a row's Change... button; the box that opens is driven with `keys` instead of being run.
BoxRun ChangeKey(SettingsDialog &dialog, const char *button_name, const std::vector<KeyPressSpec> &keys)
{
	BoxRun run;
	dialog.setCaptureRunnerForCheck([&run, &keys](KeyCaptureDialog &box) {
		bool closed = false;
		QObject::connect(&box, &QDialog::finished, [&closed](int) { closed = true; });
		for (const KeyPressSpec &spec : keys) {
			if (closed)
				break;
			PressInBox(box, spec.first, spec.second);
			run.shown_after << box.shownText();
		}
		run.closed = closed;
		run.accepted = closed && box.result() == QDialog::Accepted;
		run.key = box.keyText();
		return run.accepted;
	});
	QPushButton *button = dialog.findChild<QPushButton *>(QString::fromLatin1(button_name));
	if (button)
		button->click();
	return run;
}

// The widgets in the order Tab visits them, among `visual` and starting at `first`.
bool TabOrderIs(QWidget *first, const QList<QWidget *> &visual)
{
	QList<QWidget *> chain;
	QWidget *w = first;
	for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
		if (visual.contains(w) && !chain.contains(w))
			chain << w;
	return chain == visual;
}

// How a key arrives from the keyboard when no shortcut takes it: the override query, the press, the release.
void DeliverKey(MainWindow &window, Qt::Key key)
{
	QWidget *target = window.focusWidget() ? window.focusWidget() : &window;
	QKeyEvent override_event(QEvent::ShortcutOverride, key, Qt::NoModifier);
	QCoreApplication::sendEvent(target, &override_event);
	QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
	QCoreApplication::sendEvent(target, &press);
	QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
	QCoreApplication::sendEvent(target, &release);
}

// The shortcut map's answer to a key that is an action's shortcut: the action gets the shortcut event. (The window of a
// check is never the active window, so the map itself would not match; this is what it does when it does.)
void ShortcutTo(QAction *action, const QKeySequence &key)
{
	QShortcutEvent event(key, 0);
	QCoreApplication::sendEvent(action, &event);
}

QStringList ObjectNamesWithShortcut(MainWindow &window, const QKeySequence &key)
{
	QStringList names;
	for (const QAction *action : window.findChildren<QAction *>())
		if (action->shortcuts().contains(key))
			names << (action->objectName().isEmpty() ? action->text() : action->objectName());
	return names;
}

} // namespace

void CheckScreenshots(Engine &engine, MainWindow &window)
{
	const Settings start_settings = window.settings();
	QAction *raw = Find(window, "screenshotRaw");
	QAction *processed = Find(window, "screenshotProcessed");
	QAction *both = Find(window, "screenshotBoth");
	QAction *settings_entry = Find(window, "settings");
	QAction *fullscreen = Find(window, "fullscreen");
	QMenu *view = TopMenu(window, QStringLiteral("View"));
	QMenu *file_menu = TopMenu(window, QStringLiteral("File"));
	Check(raw && processed && both && settings_entry && fullscreen && view && file_menu,
	      "View has Take Screenshot (Raw), (Processed) and (Both) (screenshotRaw, screenshotProcessed, screenshotBoth), "
	      "File has Settings... (settings)");
	if (!raw || !processed || !both || !settings_entry || !fullscreen || !view || !file_menu)
		return;

	// Which JPEG writer the built program has.
	const bool qt_jpeg = QImageWriter::supportedImageFormats().contains("jpg");
	QStringList formats;
	for (const QByteArray &f : QImageWriter::supportedImageFormats())
		formats << QString::fromLatin1(f);
	Line(QStringLiteral("JPEG: %1 (the formats Qt can write: %2)")
		     .arg(qt_jpeg ? QStringLiteral("Qt's own writer is used") : QStringLiteral("Qt has no JPEG writer"),
			  formats.join(QStringLiteral(", "))));
	Check(qt_jpeg, "the built program's Qt can write JPEG (QImageWriter::supportedImageFormats() has jpg)");

	// ---- the entries: place, texts, default keys, access keys -------------------------------------------------------
	const QList<QAction *> view_actions = view->actions();
	const int n = view_actions.size();
	Check(n >= 4 && view_actions[n - 4]->isSeparator() && view_actions[n - 3] == raw && view_actions[n - 2] == processed &&
		      view_actions[n - 1] == both,
	      "View ends with a separator and then Take Screenshot (Raw), (Processed) and (Both), in this order");
	Check(raw->text() == QStringLiteral("Take Screenshot (&Raw)") && processed->text() == QStringLiteral("Take Screenshot (&Processed)") &&
		      both->text() == QStringLiteral("Take Screenshot (&Both)"),
	      "the three entries are titled \"Take Screenshot (&Raw)\", \"Take Screenshot (&Processed)\" and \"Take Screenshot (&Both)\"");
	Check(raw->shortcut() == QKeySequence(Qt::Key_F11) && processed->shortcut() == QKeySequence(Qt::Key_F12) &&
		      both->shortcut() == QKeySequence(Qt::Key_F10) && raw->shortcuts().size() == 1 && processed->shortcuts().size() == 1 &&
		      both->shortcuts().size() == 1,
	      "the default keys are F11 for Raw, F12 for Processed and F10 for Both");
	Check(window.actions().contains(raw) && window.actions().contains(processed) && window.actions().contains(both) &&
		      !raw->autoRepeat() && !processed->autoRepeat() && !both->autoRepeat(),
	      "the three entries work in fullscreen (they belong to the window too) and holding their key does not repeat them");
	{
		QStringList keys_of_view;
		bool unique = true;
		for (const QAction *a : view_actions) {
			if (a->isSeparator())
				continue;
			const QString key = AccessKey(a->text());
			if (key.isEmpty())
				continue;
			unique = unique && !keys_of_view.contains(key);
			keys_of_view << key;
		}
		Line(QStringLiteral("View access keys: %1; the screenshot entries: %2, %3, %4")
			     .arg(keys_of_view.join(QStringLiteral(", ")), AccessKey(raw->text()).toUpper(),
				  AccessKey(processed->text()).toUpper(), AccessKey(both->text()).toUpper()));
		Check(unique && !AccessKey(raw->text()).isEmpty() && !AccessKey(processed->text()).isEmpty() &&
			      !AccessKey(both->text()).isEmpty(),
		      "the three screenshot entries have an access key each and no two entries of View share one");
	}
	const QList<QAction *> file_actions = file_menu->actions();
	Check(file_actions.size() == 7 && file_actions[0]->objectName() == QStringLiteral("captureSource") &&
		      file_actions[1]->objectName() == QStringLiteral("record") &&
		      file_actions[2]->objectName() == QStringLiteral("recordSettings") && file_actions[3] == settings_entry &&
		      file_actions[4]->menu() && file_actions[4]->menu()->objectName() == QStringLiteral("profileMenu") &&
		      file_actions[5]->isSeparator() && file_actions[6]->text() == QStringLiteral("E&xit"),
	      "File holds Capture Source..., Start Recording, Recording Settings... (plan 27), Settings..., Profile, a separator and Exit");
	QStringList file_keys;
	Check(settings_entry->text() == QStringLiteral("Se&ttings...") && UniqueKeys(EntryTexts(*file_menu), &file_keys),
	      "File > Settings... is titled \"Se&ttings...\" and every File entry has its own access key");
	Line(QStringLiteral("File access keys: %1").arg(file_keys.join(QStringLiteral(", "))));
	Check(ObjectNamesWithShortcut(window, QKeySequence(Qt::Key_F11)) == QStringList({QStringLiteral("screenshotRaw")}) &&
		      fullscreen->shortcuts() == QList<QKeySequence>({QKeySequence(Qt::ALT | Qt::Key_Return)}),
	      "F11 belongs to Take Screenshot (Raw) and to no other action; View > Fullscreen keeps Alt+Enter only");

	// ---- the Settings dialog: built as the window builds it and inspected without exec() or activation ---------------
	{
		SettingsDialog dialog(window.screenshotKeys(), window.shortcutUses(), &window);
		// Plan 10 added the Sync Test row, the filter toggles (2026-11-20) the two filter rows, plan 27 the recording row: the
		// dialog has seven rows now.
		constexpr int key_rows = 7;
		const char *field_names[key_rows] = {"keyRaw",         "keyProcessed",    "keyBoth",         "keySyncTest",
						     "keyVideoFilters", "keyAudioFilters", "keyRecord"};
		const char *button_names[key_rows] = {"changeKeyRaw",         "changeKeyProcessed",    "changeKeyBoth",   "changeKeySyncTest",
						      "changeKeyVideoFilters", "changeKeyAudioFilters", "changeKeyRecord"};
		const QString actions[key_rows] = {QStringLiteral("Take Screenshot (Raw)"), QStringLiteral("Take Screenshot (Processed)"),
						   QStringLiteral("Take Screenshot (Both)"), QStringLiteral("Sync Test"),
						   QStringLiteral("Video filters on/off"),   QStringLiteral("Audio filters on/off"),
						   QStringLiteral("Start or stop recording")};
		const QString defaults[key_rows] = {QStringLiteral("F11"), QStringLiteral("F12"), QStringLiteral("F10"), QStringLiteral("F9"),
						    QStringLiteral("F7"),  QStringLiteral("F8"),  QStringLiteral("Ctrl+R")};
		const ScreenshotKeys default_keys = {defaults[0], defaults[1], defaults[2], defaults[3],
						     defaults[4], defaults[5], defaults[6]};
		QLineEdit *fields[key_rows] = {};
		QPushButton *buttons[key_rows] = {};
		bool found = true;
		for (int i = 0; i < key_rows; ++i) {
			fields[i] = dialog.findChild<QLineEdit *>(QString::fromLatin1(field_names[i]));
			buttons[i] = dialog.findChild<QPushButton *>(QString::fromLatin1(button_names[i]));
			found = found && fields[i] && buttons[i];
		}
		QPushButton *reset = dialog.findChild<QPushButton *>(QStringLiteral("resetKeys"));
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		QGroupBox *group = dialog.findChild<QGroupBox *>(QStringLiteral("screenshotKeys"));
		Check(found && reset && ok && cancel && group && dialog.windowTitle() == QStringLiteral("Settings") &&
			      group->title() == QStringLiteral("Keys"),
		      "the Settings dialog has its title, the group \"Keys\" (plan 10 retitled it and added the Sync Test row), seven key "
		      "fields with Change... buttons (the filter toggles' two rows and the recording row included), Reset to Defaults, OK and Cancel");
		if (!found || !reset || !ok || !cancel || !group)
			return;
		bool names_ok = true, read_only = true, shows_keys = true;
		QStringList label_texts;
		bool buddies_ok = true;
		for (int i = 0; i < key_rows; ++i) {
			names_ok = names_ok && fields[i]->accessibleName() == QStringLiteral("Key for %1").arg(actions[i]) &&
				   buttons[i]->accessibleName() == QStringLiteral("Change the key for %1").arg(actions[i]) &&
				   buttons[i]->text() == QStringLiteral("Change...");
			read_only = read_only && fields[i]->isReadOnly();
			shows_keys = shows_keys && fields[i]->text() == defaults[i];
			QLabel *label = nullptr;
			for (QLabel *l : dialog.findChildren<QLabel *>())
				if (l->buddy() == fields[i])
					label = l;
			buddies_ok = buddies_ok && label && !AccessKey(label->text()).isEmpty() &&
				     label->text().remove(QLatin1Char('&')) == actions[i] + QStringLiteral(":");
			if (label)
				label_texts << label->text();
		}
		Check(names_ok, "each field has the accessible name \"Key for <action>\" and each button \"Change the key for <action>\"; "
				"the buttons read \"Change...\"");
		Check(read_only && shows_keys,
		      "the seven key fields are read-only and show F11, F12, F10, F9 (Sync Test, F8 until 2026-11-20), F7 and F8 (the filter "
		      "toggles) and Ctrl+R (Start or stop recording)");
		Check(buddies_ok, "each field has a label with an access key, naming the action, as its buddy");
		Line(QStringLiteral("Settings dialog labels: %1").arg(label_texts.join(QStringLiteral(" | "))));
		Check(label_texts.size() == key_rows && label_texts[4] == QStringLiteral("&Video filters on/off:") &&
			      label_texts[5] == QStringLiteral("&Audio filters on/off:") &&
			      label_texts[6] == QStringLiteral("Start or stop re&cording:"),
		      "the filter toggles' rows are \"&Video filters on/off:\" and \"&Audio filters on/off:\" (keyVideoFilters, "
		      "keyAudioFilters), after Sync Test, and the last row is \"Start or stop re&cording:\" (keyRecord, plan 27)");
		QStringList dialog_keys;
		label_texts << reset->text();
		Check(reset->text() == QStringLiteral("&Reset to Defaults") && UniqueKeys(label_texts, &dialog_keys),
		      "Reset to Defaults has the access key R and the access keys of the dialog are all different");
		Check(reset->accessibleName().isEmpty() || reset->accessibleName().contains(QStringLiteral("Reset to Defaults")),
		      "Reset to Defaults's accessible name contains its visible label");
		Line(QStringLiteral("Settings dialog access keys: %1").arg(dialog_keys.join(QStringLiteral(", "))));
		Check(TabOrderIs(fields[0], {fields[0], buttons[0], fields[1], buttons[1], fields[2], buttons[2], fields[3], buttons[3], fields[4],
				       buttons[4], fields[5], buttons[5], fields[6], buttons[6], reset, ok, cancel}),
		      "the Settings dialog's tab order is each row's field and Change... button, Reset to Defaults, OK, Cancel");
		Check(ok->isDefault() && dialog.focusWidget() == fields[0],
		      "OK is the Settings dialog's default button and the first row's field has the focus");
		Check(dialog.keys() == default_keys, "the dialog starts with the window's keys");

		// A key not accepted is ignored; the box goes on waiting until a key is.
		{
			const BoxRun run = ChangeKey(dialog, "changeKeyRaw",
						     {{Qt::Key_Tab, Qt::NoModifier},
						      {Qt::Key_Return, Qt::NoModifier},
						      {Qt::Key_Enter, Qt::NoModifier},
						      {Qt::Key_Space, Qt::NoModifier},
						      {Qt::Key_Shift, Qt::ShiftModifier},
						      {Qt::Key_Control, Qt::ControlModifier},
						      {Qt::Key_Alt, Qt::AltModifier},
						      {Qt::Key_F6, Qt::NoModifier}});
			Check(run.accepted && run.key == QStringLiteral("F6") && dialog.keys().raw == QStringLiteral("F6") &&
				      fields[0]->text() == QStringLiteral("F6"),
			      "Tab, Enter, Space and the modifier keys alone are ignored by the Change... box; the next key (F6) becomes the key");
		}
		// The keys Windows uses for windows are never taken as the key: the box ignores them and goes on waiting.
		{
			const BoxRun run = ChangeKey(dialog, "changeKeyRaw",
						     {{Qt::Key_Space, Qt::AltModifier},
						      {Qt::Key_Tab, Qt::AltModifier},
						      {Qt::Key_Escape, Qt::AltModifier},
						      {Qt::Key_F5, Qt::MetaModifier},
						      {Qt::Key_D, Qt::MetaModifier | Qt::ControlModifier},
						      {Qt::Key_F6, Qt::NoModifier}});
			Check(run.accepted && run.key == QStringLiteral("F6") && run.shown_after.size() == 6,
			      "Alt+Space, Alt+Tab, Alt+Esc and keys with the Windows key held are not taken as the key: the box ignores them and "
			      "waits for the next one");
		}
		// The keys that move through the window or open its context menu, and the keys Windows takes first, are never taken.
		{
			const BoxRun run = ChangeKey(dialog, "changeKeyRaw",
						     {{Qt::Key_A, Qt::NoModifier},
						      {Qt::Key_F, Qt::ShiftModifier},
						      {Qt::Key_5, Qt::NoModifier},
						      {Qt::Key_Exclam, Qt::ShiftModifier},
						      {Qt::Key_Right, Qt::NoModifier},
						      {Qt::Key_Down, Qt::ShiftModifier},
						      {Qt::Key_Home, Qt::NoModifier},
						      {Qt::Key_PageUp, Qt::NoModifier},
						      {Qt::Key_Delete, Qt::NoModifier},
						      {Qt::Key_Backspace, Qt::NoModifier},
						      {Qt::Key(0x0416), Qt::NoModifier}, // a Cyrillic capital letter ZHE
						      {Qt::Key_Backtab, Qt::ShiftModifier}, // Shift+Tab
						      {Qt::Key_Menu, Qt::NoModifier},
						      {Qt::Key_F10, Qt::ShiftModifier},
						      {Qt::Key_Escape, Qt::ControlModifier},
						      {Qt::Key_Escape, Qt::ControlModifier | Qt::ShiftModifier},
						      {Qt::Key_F6, Qt::NoModifier}});
			Check(run.accepted && run.key == QStringLiteral("F6") && run.shown_after.size() == 17,
			      "a letter (also of another alphabet), a digit, an arrow key, Home, Page Up, Delete, Backspace (without Ctrl or Alt), Shift+Tab, the Applications key, Shift+F10, "
			      "Ctrl+Esc and Ctrl+Shift+Esc are not taken as the key: the box ignores them and waits for the next one");
		}
		// With Ctrl or Alt those keys are fine (the next lines put F6 back).
		{
			const BoxRun run = ChangeKey(dialog, "changeKeyRaw", {{Qt::Key_Left, Qt::ControlModifier}});
			Check(run.accepted && run.key == QStringLiteral("Ctrl+Left") && dialog.keys().raw == QStringLiteral("Ctrl+Left"),
			      "Ctrl+Left is taken as the key (an arrow key with Ctrl)");
			ChangeKey(dialog, "changeKeyRaw", {{Qt::Key_F6, Qt::NoModifier}});
		}
		// Alt+F4 closes the box, as Esc does, and is not taken as the key.
		{
			const BoxRun run = ChangeKey(dialog, "changeKeyRaw", {{Qt::Key_F4, Qt::AltModifier}, {Qt::Key_F7, Qt::NoModifier}});
			Check(run.closed && !run.accepted && run.key.isEmpty() && dialog.keys().raw == QStringLiteral("F6") &&
				      fields[0]->text() == QStringLiteral("F6"),
			      "Alt+F4 sent to the Change... box closes it without taking a key, and the key is unchanged");
		}
		// Esc closes the box and changes nothing.
		{
			const BoxRun run = ChangeKey(dialog, "changeKeyRaw", {{Qt::Key_Escape, Qt::NoModifier}, {Qt::Key_F7, Qt::NoModifier}});
			Check(!run.accepted && run.key.isEmpty() && dialog.keys().raw == QStringLiteral("F6"),
			      "Esc closes the Change... box and the key stays as it was");
		}
		// A key with a modifier is taken with it.
		{
			const BoxRun run = ChangeKey(dialog, "changeKeyProcessed", {{Qt::Key_F5, Qt::ControlModifier | Qt::ShiftModifier}});
			Check(run.accepted && dialog.keys().processed == QStringLiteral("Ctrl+Shift+F5") &&
				      fields[1]->text() == QStringLiteral("Ctrl+Shift+F5"),
			      "Ctrl+Shift+F5 pressed in the box becomes the key, with its modifiers");
		}
		// A key that another entry has is refused with that entry's name, and the box stays open.
		{
			struct Case {
				Qt::Key key;
				Qt::KeyboardModifiers modifiers;
				const char *expected;
			};
			const Case cases[] = {
				{Qt::Key_D, Qt::ControlModifier, "Ctrl+D is already used by Capture Source."},
				{Qt::Key_Return, Qt::AltModifier, "Alt+Return is already used by Fullscreen."},
				{Qt::Key_F, Qt::AltModifier, "Alt+F is already used by File."},
				{Qt::Key_1, Qt::AltModifier, "Alt+1 is already used by Zoom 50 %."},
				{Qt::Key_F10, Qt::NoModifier, "F10 is already used by Take Screenshot (Both)."},
				{Qt::Key_5, Qt::ControlModifier | Qt::ShiftModifier,
				 "Ctrl+Shift+5 is already used by Take Screenshot (Processed)."},
				// Plan 10: the Sync Test row's key is refused in the screenshot rows (F9 since 2026-11-20, F8 before).
				{Qt::Key_F9, Qt::NoModifier, "F9 is already used by Sync Test."},
				// The filter toggles' rows (2026-11-20).
				{Qt::Key_F7, Qt::NoModifier, "F7 is already used by Video filters on/off."},
				{Qt::Key_F8, Qt::NoModifier, "F8 is already used by Audio filters on/off."}};
			bool refused = true;
			QStringList seen;
			for (const Case &c : cases) {
				// The processed row keeps Ctrl+Shift+F5 here; the last case needs its key, so it is a key pressed in another row.
				const bool last = &c == &cases[5];
				if (last) {
					const BoxRun set = ChangeKey(dialog, "changeKeyProcessed", {{Qt::Key_5, Qt::ControlModifier | Qt::ShiftModifier}});
					if (!set.accepted)
						refused = false;
				}
				const BoxRun run = ChangeKey(dialog, last ? "changeKeyBoth" : "changeKeyRaw",
							     {{c.key, c.modifiers}, {Qt::Key_Escape, Qt::NoModifier}});
				const QString shown = run.shown_after.isEmpty() ? QString() : run.shown_after.first();
				seen << shown.left(shown.indexOf(QStringLiteral(". ")) + 1);
				refused = refused && !run.accepted && run.key.isEmpty() && shown.startsWith(QString::fromLatin1(c.expected)) &&
					  shown.contains(QStringLiteral("Esc cancels."));
			}
			Line(QStringLiteral("refusals: %1").arg(seen.join(QStringLiteral(" | "))));
			Check(refused, "a key another entry has (a shortcut, a menu's Alt+letter, another row) is refused with \"<key> is already "
				       "used by <entry>.\" and the box stays open until Esc");
			Check(dialog.keys() == ScreenshotKeys({QStringLiteral("F6"), QStringLiteral("Ctrl+Shift+5"), QStringLiteral("F10"),
							      QStringLiteral("F9"), QStringLiteral("F7"), QStringLiteral("F8"), QStringLiteral("Ctrl+R")}),
			      "a refused key changes none of the rows");
		}
		// The rule covers all seven rows: in the filter toggles' rows and Sync Test's, another row's key and another entry's
		// shortcut are refused as well.
		{
			struct Case {
				const char *button;
				Qt::Key key;
				const char *expected;
			};
			const Case cases[] = {{"changeKeySyncTest", Qt::Key_F7, "F7 is already used by Video filters on/off."},
					      {"changeKeyVideoFilters", Qt::Key_F8, "F8 is already used by Audio filters on/off."},
					      {"changeKeyVideoFilters", Qt::Key_F10, "F10 is already used by Take Screenshot (Both)."},
					      // F2 renames a filter in the Filters windows.
					      {"changeKeyVideoFilters", Qt::Key_F2, "F2 is already used by Rename in the Filters windows."},
					      {"changeKeyAudioFilters", Qt::Key_F7, "F7 is already used by Video filters on/off."},
					      {"changeKeyAudioFilters", Qt::Key_F9, "F9 is already used by Sync Test."}};
			bool refused = true;
			QStringList seen;
			for (const Case &c : cases) {
				const BoxRun run = ChangeKey(dialog, c.button, {{c.key, Qt::NoModifier}, {Qt::Key_Escape, Qt::NoModifier}});
				const QString shown = run.shown_after.isEmpty() ? QString() : run.shown_after.first();
				seen << shown.left(shown.indexOf(QStringLiteral(". ")) + 1);
				refused = refused && !run.accepted && run.key.isEmpty() && shown.startsWith(QString::fromLatin1(c.expected));
			}
			const BoxRun alt = ChangeKey(dialog, "changeKeyAudioFilters",
						     {{Qt::Key_D, Qt::ControlModifier}, {Qt::Key_Escape, Qt::NoModifier}});
			const QString alt_shown = alt.shown_after.isEmpty() ? QString() : alt.shown_after.first();
			seen << alt_shown.left(alt_shown.indexOf(QStringLiteral(". ")) + 1);
			refused = refused && !alt.accepted && alt_shown.startsWith(QStringLiteral("Ctrl+D is already used by Capture Source."));
			Line(QStringLiteral("refusals in the Sync Test and filter rows: %1").arg(seen.join(QStringLiteral(" | "))));
			Check(refused && dialog.keys() == ScreenshotKeys({QStringLiteral("F6"), QStringLiteral("Ctrl+Shift+5"), QStringLiteral("F10"),
									  QStringLiteral("F9"), QStringLiteral("F7"), QStringLiteral("F8"), QStringLiteral("Ctrl+R")}),
			      "in the Sync Test and filter toggle rows another row's key (F7, F8, F9, F10) and a shortcut (Ctrl+D) are refused, "
			      "and no row changes");
		}
		// A row's own key can be pressed again.
		{
			const BoxRun run = ChangeKey(dialog, "changeKeyRaw", {{Qt::Key_F6, Qt::NoModifier}});
			Check(run.accepted && dialog.keys().raw == QStringLiteral("F6"), "a row's own key is not refused when pressed again");
			// Plan 10: the same for the Sync Test row (the window's own list must not hold the action's key).
			const BoxRun sync_run = ChangeKey(dialog, "changeKeySyncTest", {{Qt::Key_F9, Qt::NoModifier}});
			Check(sync_run.accepted && dialog.keys().sync_test == QStringLiteral("F9"),
			      "the Sync Test row's own key F9 is not refused when pressed again");
			// And for the filter toggles' rows.
			const BoxRun video_run = ChangeKey(dialog, "changeKeyVideoFilters", {{Qt::Key_F7, Qt::NoModifier}});
			const BoxRun audio_run = ChangeKey(dialog, "changeKeyAudioFilters", {{Qt::Key_F8, Qt::NoModifier}});
			Check(video_run.accepted && audio_run.accepted && dialog.keys().video_filters == QStringLiteral("F7") &&
				      dialog.keys().audio_filters == QStringLiteral("F8"),
			      "the filter rows' own keys F7 and F8 are not refused when pressed again");
		}
		// Reset to Defaults: a changed filter row first, so the reset is seen to set it.
		ChangeKey(dialog, "changeKeyVideoFilters", {{Qt::Key_F5, Qt::ShiftModifier}});
		const bool video_changed = dialog.keys().video_filters == QStringLiteral("Shift+F5");
		reset->click();
		bool fields_default = true;
		for (int i = 0; i < key_rows; ++i)
			fields_default = fields_default && fields[i]->text() == defaults[i];
		Check(video_changed && dialog.keys() == default_keys && fields_default,
		      "Reset to Defaults sets the seven keys and their fields to F11, F12, F10, F9, F7, F8 and Ctrl+R (plan 10 added the Sync "
		      "Test row, the filter toggles their two, plan 27 the recording row)");

		// OK applies: the actions' shortcuts, the settings and a message for each changed key; and a save restores them.
		const BoxRun run = ChangeKey(dialog, "changeKeyRaw", {{Qt::Key_F5, Qt::NoModifier}});
		Check(run.accepted, "F5 can be taken for Take Screenshot (Raw)");
		const ScreenshotKeys chosen = dialog.keys();
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(chosen);
		Line(QStringLiteral("messages after OK: %1").arg(window.messagesForCheck().join(QStringLiteral(" | "))));
		Check(raw->shortcut() == QKeySequence(Qt::Key_F5) && window.settings().key_screenshot_raw == QStringLiteral("F5") &&
			      processed->shortcut() == QKeySequence(Qt::Key_F12) && both->shortcut() == QKeySequence(Qt::Key_F10) &&
			      window.messagesForCheck() == QStringList({QStringLiteral("Key for Take Screenshot (Raw): F5")}),
		      "OK makes F5 the key of Take Screenshot (Raw), in the action and the settings, and says \"Key for Take Screenshot "
		      "(Raw): F5\"");
		Check(ObjectNamesWithShortcut(window, QKeySequence(Qt::Key_F5)) == QStringList({QStringLiteral("screenshotRaw")}) &&
			      ObjectNamesWithShortcut(window, QKeySequence(Qt::Key_F11)).isEmpty(),
		      "after the change F11 is no action's key and F5 is Take Screenshot (Raw)'s");
		{
			QTemporaryDir dir;
			const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
			Settings loaded;
			const bool saved = dir.isValid() && SaveSettings(path, window.settings());
			const bool read = saved && LoadSettings(path, &loaded) == LoadResult::Loaded;
			Check(read && loaded.key_screenshot_raw == QStringLiteral("F5") && loaded.key_screenshot_processed == QStringLiteral("F12") &&
				      loaded.key_screenshot_both == QStringLiteral("F10") && loaded.key_sync_test == QStringLiteral("F9") &&
				      loaded.key_video_filters == QStringLiteral("F7") && loaded.key_audio_filters == QStringLiteral("F8") &&
				      loaded == window.settings(),
			      "the changed key is written by a save and read back by a load, with the others");
		}
		// The keys with the filter toggles' and the recording key's defaults (F7, F8, Ctrl+R), for the lines below that change the
		// other four.
		auto keys = [](const QString &raw_key, const QString &processed_key, const QString &both_key, const QString &sync_key) {
			return ScreenshotKeys{raw_key,    processed_key,        both_key,
					      sync_key,   QStringLiteral("F7"), QStringLiteral("F8"),
					      QStringLiteral("Ctrl+R")};
		};
		// A key taken away and an empty key: no key.
		window.applyScreenshotKeysForCheck(keys(QString(), QStringLiteral("F12"), QStringLiteral("F10"), QStringLiteral("F9")));
		Check(raw->shortcut().isEmpty() && window.settings().key_screenshot_raw.isEmpty() &&
			      window.screenshotKeys().raw.isEmpty(),
		      "an empty key means the action has no key");
		SettingsDialog without(window.screenshotKeys(), window.shortcutUses(), &window);
		QLineEdit *none = without.findChild<QLineEdit *>(QStringLiteral("keyRaw"));
		Check(none && none->text() == QStringLiteral("None"), "a row without a key shows \"None\"");
		// Several keys changed at once (OK, or Reset to Defaults) give one message that names all three.
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(keys(QStringLiteral("F5"), QStringLiteral("F6"), QStringLiteral("F3"), QStringLiteral("F9")));
		const QStringList several = window.messagesForCheck();
		// Back to the defaults for what follows.
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(keys(QStringLiteral("F11"), QStringLiteral("F12"), QStringLiteral("F10"), QStringLiteral("F9")));
		Line(QStringLiteral("messages after three keys changed: %1 | %2")
			     .arg(several.join(QStringLiteral(" || ")), window.messagesForCheck().join(QStringLiteral(" || "))));
		Check(several == QStringList({QStringLiteral("Screenshot keys: Raw F5, Processed F6, Both F3")}) &&
			      window.messagesForCheck() == QStringList({QStringLiteral("Screenshot keys: Raw F11, Processed F12, Both F10")}),
		      "when OK or Reset to Defaults changes several screenshot keys, one message names all three");
		Check(raw->shortcut() == QKeySequence(Qt::Key_F11) && window.settings().key_screenshot_raw == QStringLiteral("F11"),
		      "the keys are back at F11, F12 and F10");
		// Plan 10: the Sync Test key changes like the others, can be no key, and is back at F9 (F8 until 2026-11-20) after.
		QAction *sync = window.findChild<QAction *>(QStringLiteral("syncTest"));
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(
			keys(QStringLiteral("F11"), QStringLiteral("F12"), QStringLiteral("F10"), QStringLiteral("Ctrl+F9")));
		const QStringList sync_changed = window.messagesForCheck();
		const bool sync_set = sync && sync->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_F9) &&
				      window.settings().key_sync_test == QStringLiteral("Ctrl+F9") &&
				      ObjectNamesWithShortcut(window, QKeySequence(Qt::Key_F9)).isEmpty();
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(keys(QStringLiteral("F11"), QStringLiteral("F12"), QStringLiteral("F10"), QString()));
		const QStringList sync_none = window.messagesForCheck();
		const bool sync_empty = sync && sync->shortcut().isEmpty() && window.settings().key_sync_test.isEmpty();
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(keys(QStringLiteral("F11"), QStringLiteral("F12"), QStringLiteral("F10"), QStringLiteral("F9")));
		Line(QStringLiteral("messages after the Sync Test key changed: %1 | %2")
			     .arg(sync_changed.join(QStringLiteral(" || ")), sync_none.join(QStringLiteral(" || "))));
		Check(sync_set && sync_changed == QStringList({QStringLiteral("Key for Sync Test: Ctrl+F9")}) && sync_empty &&
			      sync_none == QStringList({QStringLiteral("Key for Sync Test: None")}) &&
			      sync->shortcut() == QKeySequence(Qt::Key_F9) && window.settings().key_sync_test == QStringLiteral("F9"),
		      "OK changes Audio > Sync Test's key in the action and the settings (\"Key for Sync Test: Ctrl+F9\"), an empty key "
		      "means no key (\"Key for Sync Test: None\"), and F9 comes back");
		// The filter toggles' keys (2026-11-20) change the same way; with a screenshot key changed too, one message names both.
		QAction *video_toggle = window.findChild<QAction *>(QStringLiteral("videoFiltersEnabled"));
		QAction *audio_toggle = window.findChild<QAction *>(QStringLiteral("audioFiltersEnabled"));
		const ScreenshotKeys defaults_now = keys(QStringLiteral("F11"), QStringLiteral("F12"), QStringLiteral("F10"), QStringLiteral("F9"));
		ScreenshotKeys toggles = defaults_now;
		toggles.video_filters = QStringLiteral("Ctrl+F7");
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(toggles);
		const QStringList video_changed_messages = window.messagesForCheck();
		const bool video_set = video_toggle && video_toggle->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_F7) &&
				       window.settings().key_video_filters == QStringLiteral("Ctrl+F7") &&
				       ObjectNamesWithShortcut(window, QKeySequence(Qt::Key_F7)).isEmpty();
		toggles.audio_filters = QString();
		toggles.raw = QStringLiteral("F5");
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(toggles);
		const QStringList two_changed = window.messagesForCheck();
		const bool audio_empty = audio_toggle && audio_toggle->shortcut().isEmpty() && window.settings().key_audio_filters.isEmpty();
		window.clearMessagesForCheck();
		window.applyScreenshotKeysForCheck(defaults_now);
		Line(QStringLiteral("messages after the filter toggles' keys changed: %1 | %2")
			     .arg(video_changed_messages.join(QStringLiteral(" || ")), two_changed.join(QStringLiteral(" || "))));
		Check(video_set && video_changed_messages == QStringList({QStringLiteral("Key for Video filters on/off: Ctrl+F7")}) &&
			      audio_empty &&
			      two_changed == QStringList({QStringLiteral("Screenshot keys: Raw F5, Processed F12, Both F10, Audio filters on/off None")}) &&
			      video_toggle->shortcut() == QKeySequence(Qt::Key_F7) && audio_toggle->shortcut() == QKeySequence(Qt::Key_F8) &&
			      window.screenshotKeys() == defaults_now,
		      "OK changes the filter toggles' keys in the actions and the settings (\"Key for Video filters on/off: Ctrl+F7\"; with a "
		      "screenshot key, one message that names the changed toggle, \"None\" for no key), and F7 and F8 come back");
	}

	// ---- the screenshots: into a temporary folder -------------------------------------------------------------------------
	const QStringList notices_at_start = window.noticesForCheck();
	const QString program_folder = QCoreApplication::applicationDirPath() + QStringLiteral("/screenshots");
	const bool program_folder_existed = QFileInfo(program_folder).isDir();
	const QStringList program_folder_files = FilesIn(program_folder);
	QTemporaryDir scratch;
	Check(scratch.isValid(), "a temporary folder for the screenshots was made");
	if (!scratch.isValid())
		return;
	const QString shots = scratch.filePath(QStringLiteral("screenshots")); // does not exist yet: made on first use
	window.setScreenshotFolderForCheck(shots);
	RunFor(300);
	const QSize source = window.sourceSize();
	const QSize area = PictureAreaPixels(window);
	Line(QStringLiteral("capture %1x%2, picture area %3x%4").arg(source.width()).arg(source.height()).arg(area.width()).arg(area.height()));

	window.setScreenshotTimeForCheck(At(5));
	window.clearMessagesForCheck();
	raw->trigger();
	Line(QStringLiteral("after Raw: files %1, messages %2")
		     .arg(FilesIn(shots).join(QStringLiteral(", ")), window.messagesForCheck().join(QStringLiteral(" | "))));
	{
		const JpegFile file = ReadJpeg(shots + QStringLiteral("/2026-11-15_14-30-05_raw.jpg"));
		Check(FilesIn(shots) == QStringList({QStringLiteral("2026-11-15_14-30-05_raw.jpg")}) && file.is_jpeg,
		      "Take Screenshot (Raw) makes the folder and one JPEG file, 2026-11-15_14-30-05_raw.jpg");
		Check(file.size == source && file.has_picture,
		      "the raw file has the size of the capture and shows a picture (not one colour)");
		Check(window.messagesForCheck() == QStringList({QStringLiteral("Screenshot saved: 2026-11-15_14-30-05_raw.jpg")}),
		      "the status bar says \"Screenshot saved: <file name>\"");
	}
	window.clearMessagesForCheck();
	processed->trigger();
	{
		const JpegFile file = ReadJpeg(shots + QStringLiteral("/2026-11-15_14-30-05_processed.jpg"));
		Check(FilesIn(shots).size() == 2 && file.is_jpeg && file.size == area && file.has_picture,
		      "Take Screenshot (Processed) makes one JPEG file with the size of the picture area");
		Check(window.messagesForCheck() == QStringList({QStringLiteral("Screenshot saved: 2026-11-15_14-30-05_processed.jpg")}),
		      "the status bar says \"Screenshot saved: <file name>\" for it too");
	}
	// The same second again: _2, _3, and the processed one has its own count.
	raw->trigger();
	raw->trigger();
	Check(FilesIn(shots).contains(QStringLiteral("2026-11-15_14-30-05_raw_2.jpg")) &&
		      FilesIn(shots).contains(QStringLiteral("2026-11-15_14-30-05_raw_3.jpg")) &&
		      !FilesIn(shots).contains(QStringLiteral("2026-11-15_14-30-05_processed_2.jpg")) && FilesIn(shots).size() == 4,
	      "a second and a third Raw in the same second are named ..._raw_2.jpg and ..._raw_3.jpg; nothing is overwritten");
	// Both: two files, one date and time, one source frame.
	window.setScreenshotTimeForCheck(At(6));
	window.clearMessagesForCheck();
	both->trigger();
	{
		const JpegFile r = ReadJpeg(shots + QStringLiteral("/2026-11-15_14-30-06_raw.jpg"));
		const JpegFile p = ReadJpeg(shots + QStringLiteral("/2026-11-15_14-30-06_processed.jpg"));
		Check(FilesIn(shots).size() == 6 && r.is_jpeg && p.is_jpeg && r.size == source && p.size == area,
		      "Take Screenshot (Both) makes two JPEG files with the same date and time in their names, the raw one of the "
		      "capture's size and the processed one of the picture area's");
		Check(window.messagesForCheck() ==
			      QStringList({QStringLiteral("Screenshots saved: 2026-11-15_14-30-06_raw.jpg and 2026-11-15_14-30-06_processed.jpg")}),
		      "the status bar says \"Screenshots saved: <raw name> and <processed name>\"");
	}
	// The raw picture is the capture as delivered, before the crop; the processed one is the picture area.
	{
		Crop crop;
		crop.top = 20;
		crop.bottom = 20;
		crop.left = 40;
		crop.right = 40;
		window.applyCropForCheck(crop);
		RunFor(300);
		window.setScreenshotTimeForCheck(At(7));
		both->trigger();
		const JpegFile r = ReadJpeg(shots + QStringLiteral("/2026-11-15_14-30-07_raw.jpg"));
		const JpegFile p = ReadJpeg(shots + QStringLiteral("/2026-11-15_14-30-07_processed.jpg"));
		Check(r.size == source && p.size == area,
		      "with a crop the raw file still has the capture's full size and the processed one the picture area's");
		window.applyCropForCheck(Crop());
		RunFor(200);
	}
	// The colours are the picture's (the test pattern's background is red 192, green 128, blue 64), and the two files of Both
	// show the same source frame: at 100 % with Nearest the raw picture sits unscaled in the middle of the processed one, and the
	// pattern's white bar moves 8 pixels with every frame.
	{
		const QImage raw_image(shots + QStringLiteral("/2026-11-15_14-30-06_raw.jpg"));
		const QColor corner = raw_image.isNull() ? QColor() : raw_image.pixelColor(5, 5);
		Check(!raw_image.isNull() && qAbs(corner.red() - 192) <= 6 && qAbs(corner.green() - 128) <= 6 && qAbs(corner.blue() - 64) <= 6,
		      "the raw file's colours are the picture's: the background is red 192, green 128, blue 64 (not swapped, not tinted)");
		QAction *nearest = window.findChild<QAction *>(QStringLiteral("scaling%1").arg((int)ScalingFilter::Nearest));
		QAction *bilinear = window.findChild<QAction *>(QStringLiteral("scaling%1").arg((int)ScalingFilter::Bilinear));
		// The comparison needs a picture area at least as large as the capture: the window is made larger for it when it is not
		// (and put back after), and the check fails with a line when it cannot run.
		const QSize window_before = window.size();
		QSize room = area;
		if (nearest && bilinear && (room.width() < source.width() || room.height() < source.height())) {
			const qreal ratio = window.devicePixelRatioF();
			window.resize(window_before + QSize(qCeil(qMax(0, source.width() - room.width()) / ratio) + 2,
							    qCeil(qMax(0, source.height() - room.height()) / ratio) + 2));
			RunFor(500);
			room = PictureAreaPixels(window);
			Line(QStringLiteral("the picture area was %1x%2, smaller than the capture; the window was made larger: now %3x%4")
				     .arg(area.width())
				     .arg(area.height())
				     .arg(room.width())
				     .arg(room.height()));
		}
		if (!nearest || !bilinear || room.width() < source.width() || room.height() < source.height()) {
			Line(QStringLiteral("the same-frame comparison could not run: the picture area is %1x%2 and the capture %3x%4")
				     .arg(room.width())
				     .arg(room.height())
				     .arg(source.width())
				     .arg(source.height()));
			Check(false, "the raw and the processed file of Both show the same source frame (the comparison could not run)");
		} else {
			window.applyScaleFactorForCheck(ScaleMode::Custom, 100);
			nearest->trigger();
			RunFor(400);
			int worst = 0;
			QStringList seen;
			bool all = true;
			for (int i = 0; i < 5; ++i) {
				window.setScreenshotTimeForCheck(At(20 + i));
				both->trigger();
				const QImage r(shots + QStringLiteral("/2026-11-15_14-30-%1_raw.jpg").arg(20 + i));
				const QImage p(shots + QStringLiteral("/2026-11-15_14-30-%1_processed.jpg").arg(20 + i));
				const int left = (room.width() - source.width()) / 2;
				const int top = (room.height() - source.height()) / 2;
				const int raw_bar = r.isNull() ? -1 : BarX(r, source.height() * 3 / 4);
				const int shown_bar = p.isNull() ? -1 : BarX(p, top + source.height() * 3 / 4);
				const int off = raw_bar < 0 || shown_bar < 0 ? 999 : qAbs(shown_bar - left - raw_bar);
				worst = qMax(worst, off);
				all = all && raw_bar >= 0 && shown_bar >= 0;
				seen << QStringLiteral("%1/%2").arg(raw_bar).arg(shown_bar - left);
				RunFor(37 * (i + 1)); // another source frame each time
			}
			Line(QStringLiteral("white bar in the raw and the processed file (x, the processed one without the black at the left): %1")
				     .arg(seen.join(QStringLiteral(", "))));
			Check(all && worst <= 3, "the raw and the processed file of Both show the same source frame (the moving bar is where it "
						 "should be in both, within 3 pixels)");
			bilinear->trigger();
			window.applyScaleFactorForCheck(ScaleMode::Fit, 100);
			RunFor(300);
		}
		if (window.size() != window_before) {
			window.resize(window_before);
			RunFor(500);
		}
	}
	// Both uses one serial for its two files: after a Raw in the same second, Both gives _raw_2 and _processed_2.
	{
		window.setScreenshotTimeForCheck(At(30));
		raw->trigger();
		both->trigger();
		QStringList got = FilesIn(shots).filter(QStringLiteral("14-30-30"));
		got.sort();
		Line(QStringLiteral("a Raw and then Both in one second: %1").arg(got.join(QStringLiteral(", "))));
		QStringList want = {QStringLiteral("2026-11-15_14-30-30_processed_2.jpg"), QStringLiteral("2026-11-15_14-30-30_raw.jpg"),
				    QStringLiteral("2026-11-15_14-30-30_raw_2.jpg")};
		want.sort();
		Check(got == want,
		      "a Raw followed by Both in the same second gives _raw.jpg, then _raw_2.jpg with _processed_2.jpg: the pair has one suffix");
	}
	// Fullscreen: the keys are the window's, the menu bar is hidden.
	{
		fullscreen->trigger();
		RunFor(300);
		const bool was_fullscreen = window.isFullScreen();
		window.setScreenshotTimeForCheck(At(8));
		processed->trigger();
		const JpegFile file = ReadJpeg(shots + QStringLiteral("/2026-11-15_14-30-08_processed.jpg"));
		const QSize full_area = PictureAreaPixels(window);
		fullscreen->trigger();
		RunFor(300);
		Check(was_fullscreen && file.is_jpeg && file.size == full_area && !window.isFullScreen(),
		      "a screenshot taken in fullscreen is saved, with the picture area's size, and the window leaves fullscreen after");
	}

	// ---- a failure is said, every time, and nothing is written beside the program ------------------------------------------
	{
		QFile blocker(scratch.filePath(QStringLiteral("blocker")));
		const bool made = blocker.open(QIODevice::WriteOnly) && blocker.write("x") == 1;
		blocker.close();
		window.setScreenshotFolderForCheck(scratch.filePath(QStringLiteral("blocker/screenshots"))); // its parent is a file
		window.setScreenshotTimeForCheck(At(9));
		const int before = (int)window.noticesForCheck().size();
		window.clearMessagesForCheck();
		raw->trigger();
		raw->trigger();
		both->trigger();
		const QStringList notices = window.noticesForCheck();
		const QStringList added = notices.mid(before);
		Line(QStringLiteral("a folder that cannot be made: %1 notices: %2; status bar messages: %3")
			     .arg(added.size())
			     .arg(added.join(QStringLiteral(" | ")), window.messagesForCheck().join(QStringLiteral(" | "))));
		const QString prefix = QStringLiteral("The screenshot 2026-11-15_14-30-09_raw.jpg could not be saved: the folder ");
		Check(made && added.size() == 3 && added[0].startsWith(prefix) && added[1] == added[0] && added[2].startsWith(prefix) &&
			      added[0].contains(QStringLiteral("could not be made")),
		      "a folder that cannot be made records \"The screenshot <file name> could not be saved: the folder ... could not be "
		      "made\" every time (once for Both)");
		Check(!QFileInfo(scratch.filePath(QStringLiteral("blocker/screenshots"))).exists() && window.messagesForCheck().isEmpty(),
		      "nothing was written there and no \"saved\" message was shown");

		// A check's window with no folder refuses to save.
		window.setScreenshotFolderForCheck(QString());
		const int before_none = (int)window.noticesForCheck().size();
		processed->trigger();
		const QStringList none_added = window.noticesForCheck().mid(before_none);
		Line(QStringLiteral("a check's window with no folder: %1").arg(none_added.join(QStringLiteral(" | "))));
		Check(none_added.size() == 1 &&
			      none_added[0].startsWith(QStringLiteral("The screenshot 2026-11-15_14-30-09_processed.jpg could not be saved: ")) &&
			      FilesIn(program_folder) == program_folder_files && QFileInfo(program_folder).isDir() == program_folder_existed,
		      "a check's window without a folder records a failure and writes nothing beside the program");
	}

	// ---- no picture ------------------------------------------------------------------------------------------------------
	{
		window.setScreenshotFolderForCheck(shots);
		const int files_before = (int)FilesIn(shots).size();
		window.restartCaptureForCheck();
		RunFor(100);
		engine.clearCapture();
		RunFor(3500); // the "No picture from ..." message is shown
		QStackedWidget *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
		const bool message_page = stack && stack->currentWidget() && stack->currentWidget()->objectName() == QStringLiteral("captureMessage");
		window.clearMessagesForCheck();
		const int notices_before = (int)window.noticesForCheck().size();
		both->trigger();
		Line(QStringLiteral("with no picture: message page %1, messages: %2")
			     .arg(check::YesNo(message_page), window.messagesForCheck().join(QStringLiteral(" | "))));
		Check(message_page && window.messagesForCheck() == QStringList({QStringLiteral("There is no picture to take a screenshot of.")}) &&
			      FilesIn(shots).size() == files_before && window.noticesForCheck().size() == notices_before,
		      "with no picture the status bar says \"There is no picture to take a screenshot of.\" and no file is made");
		window.restartCaptureForCheck();
		RunFor(2500);
		QWidget *current = stack ? stack->currentWidget() : nullptr;
		Check(current && current->objectName() == QStringLiteral("capturePicture"),
		      "the picture is shown again after the capture was restarted");
	}

	// ---- F10 ---------------------------------------------------------------------------------------------------------------
	{
		window.setScreenshotFolderForCheck(shots);
		window.setScreenshotTimeForCheck(At(10));
		int triggered = 0;
		const QMetaObject::Connection counter = QObject::connect(both, &QAction::triggered, [&triggered] { ++triggered; });
		const int files_before = (int)FilesIn(shots).size();
		// What the shortcut map does with F10: the action gets it, and the key press is not delivered further.
		ShortcutTo(both, QKeySequence(Qt::Key_F10));
		QKeyEvent release(QEvent::KeyRelease, Qt::Key_F10, Qt::NoModifier);
		QCoreApplication::sendEvent(window.focusWidget() ? window.focusWidget() : &window, &release);
		RunFor(100);
		const bool menu_quiet = !window.menuBar()->activeAction() && !QApplication::activePopupWidget() &&
					window.focusWidget() != window.menuBar();
		Line(QStringLiteral("F10 taken by the shortcut: Both triggered %1 time(s), files %2 more, menu bar active action %3, popup %4")
			     .arg(triggered)
			     .arg((int)FilesIn(shots).size() - files_before)
			     .arg(window.menuBar()->activeAction() ? window.menuBar()->activeAction()->text() : QStringLiteral("(none)"),
				  QApplication::activePopupWidget() ? QStringLiteral("open") : QStringLiteral("none")));
		Check(triggered == 1 && (int)FilesIn(shots).size() == files_before + 2 && menu_quiet,
		      "F10 triggers Take Screenshot (Both) once (two files) and leaves no menu active");
		// And if the key were delivered to the window as an ordinary key (no shortcut took it): the menu bar ignores it.
		DeliverKey(window, Qt::Key_F10);
		RunFor(100);
		const bool still_quiet = !window.menuBar()->activeAction() && !QApplication::activePopupWidget() &&
					 window.focusWidget() != window.menuBar();
		Line(QStringLiteral("F10 delivered as a plain key: menu bar active action %1, popup %2, Both triggered %3 time(s)")
			     .arg(window.menuBar()->activeAction() ? window.menuBar()->activeAction()->text() : QStringLiteral("(none)"),
				  QApplication::activePopupWidget() ? QStringLiteral("open") : QStringLiteral("none"))
			     .arg(triggered));
		Check(still_quiet && triggered == 1,
		      "F10 pressed as a plain key activates no menu and triggers nothing by itself");
		Line(QStringLiteral("F10 is delivered through Qt's events here; what Windows itself does with the key cannot be seen from a "
				    "window that is never the active one"));
		QObject::disconnect(counter);
	}

	// ---- Fullscreen: Alt+Enter ---------------------------------------------------------------------------------------------
	{
		const bool before = window.isFullScreen();
		ShortcutTo(fullscreen, QKeySequence(Qt::ALT | Qt::Key_Return));
		RunFor(300);
		const bool entered = window.isFullScreen();
		ShortcutTo(fullscreen, QKeySequence(Qt::ALT | Qt::Key_Return));
		RunFor(300);
		const bool left = !window.isFullScreen();
		Check(!before && entered && left && fullscreen->shortcuts() == QList<QKeySequence>({QKeySequence(Qt::ALT | Qt::Key_Return)}),
		      "View > Fullscreen answers Alt+Enter (in and out) and has no other key");
	}

	// ---- leaves the window as it found it ----------------------------------------------------------------------------------
	window.setScreenshotFolderForCheck(QString());
	window.setScreenshotTimeForCheck(QDateTime());
	window.clearMessagesForCheck();
	const QString scratch_path = scratch.path();
	scratch.remove();
	Check(window.settings() == start_settings && window.crop().none() && !window.isFullScreen() &&
		      raw->shortcut() == QKeySequence(Qt::Key_F11) && processed->shortcut() == QKeySequence(Qt::Key_F12) &&
		      both->shortcut() == QKeySequence(Qt::Key_F10),
	      "the section leaves the window as it found it: the settings and the keys are what they were, no crop, no fullscreen");
	Check(FilesIn(program_folder) == program_folder_files && QFileInfo(program_folder).isDir() == program_folder_existed,
	      "no screenshot was written beside the program during the check");
	Check(!QFileInfo::exists(scratch_path), "the temporary folder and every file in it are removed again");
	Line(QStringLiteral("notices recorded by this section: %1").arg(window.noticesForCheck().size() - notices_at_start.size()));
}

void CheckScreenshotKeysRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	// A key in a hand-edited file that is not one key reads as the default; the log says so.
	Settings odd = settings;
	odd.window_geometry.clear();
	odd.key_screenshot_raw = QStringLiteral("Ctrl+Banana");
	odd.key_screenshot_processed = QStringLiteral("Esc");
	odd.key_screenshot_both = QStringLiteral("shift+f9");
	MainWindow other(engine, odd, QString(), folder, true, true);
	other.show();
	RunFor(300);
	QAction *raw = other.findChild<QAction *>(QStringLiteral("screenshotRaw"));
	QAction *processed = other.findChild<QAction *>(QStringLiteral("screenshotProcessed"));
	QAction *both = other.findChild<QAction *>(QStringLiteral("screenshotBoth"));
	Line(QStringLiteral("a window started with the keys \"Ctrl+Banana\", \"Esc\" and \"shift+f9\" has: %1, %2, %3; log: %4")
		     .arg(other.settings().key_screenshot_raw, other.settings().key_screenshot_processed,
			  other.settings().key_screenshot_both, other.logForCheck().join(QStringLiteral(" | "))));
	Check(other.logForCheck().size() == 2 && other.logForCheck()[0].contains(QStringLiteral("\"Ctrl+Banana\" for screenshot_raw")) &&
		      other.logForCheck()[1].contains(QStringLiteral("\"Esc\" for screenshot_processed")),
	      "each key that is not usable gets a log warning that names the key and the setting");
	Check(raw && processed && both && other.settings().key_screenshot_raw == QStringLiteral("F11") &&
		      other.settings().key_screenshot_processed == QStringLiteral("F12") &&
		      other.settings().key_screenshot_both == QStringLiteral("Shift+F9") && raw->shortcut() == QKeySequence(Qt::Key_F11) &&
		      processed->shortcut() == QKeySequence(Qt::Key_F12) && both->shortcut() == QKeySequence(Qt::SHIFT | Qt::Key_F9),
	      "a saved key that is not one key, or not one that may be a key (Esc alone), reads as its default; a key in other case is "
	      "read as it means");
	other.close();

	// The keys that are never accepted (a letter or arrow key without Ctrl or Alt, Shift+F10, Ctrl+Esc) read as the defaults too.
	Settings never = settings;
	never.window_geometry.clear();
	never.key_screenshot_raw = QStringLiteral("Right");
	never.key_screenshot_processed = QStringLiteral("Shift+F10");
	never.key_screenshot_both = QStringLiteral("Ctrl+Esc");
	MainWindow never_window(engine, never, QString(), folder, true, true);
	never_window.show();
	RunFor(300);
	Line(QStringLiteral("a window started with the keys \"Right\", \"Shift+F10\" and \"Ctrl+Esc\" has: %1, %2, %3; log: %4")
		     .arg(never_window.settings().key_screenshot_raw, never_window.settings().key_screenshot_processed,
			  never_window.settings().key_screenshot_both, never_window.logForCheck().join(QStringLiteral(" | "))));
	Check(never_window.logForCheck().size() == 3 && never_window.settings().key_screenshot_raw == QStringLiteral("F11") &&
		      never_window.settings().key_screenshot_processed == QStringLiteral("F12") &&
		      never_window.settings().key_screenshot_both == QStringLiteral("F10"),
	      "saved keys that are never accepted (Right alone, Shift+F10, Ctrl+Esc) read as their defaults, each with a log warning");
	never_window.close();

	// A key that another screenshot action or another shortcut of the window has reads as the default, with a log warning that
	// names the key and what has it; when the default is taken too, as no key.
	Settings clash = settings;
	clash.window_geometry.clear();
	clash.key_screenshot_raw = QStringLiteral("Ctrl+D");       // Capture Source's
	// F6 (F7 until 2026-11-20, when F7 became Video > Filters Enabled's default).
	clash.key_screenshot_processed = QStringLiteral("F6");
	clash.key_screenshot_both = QStringLiteral("F6");          // the same as Processed's
	MainWindow second(engine, clash, QString(), folder, true, true);
	second.show();
	RunFor(300);
	QAction *raw2 = second.findChild<QAction *>(QStringLiteral("screenshotRaw"));
	QAction *processed2 = second.findChild<QAction *>(QStringLiteral("screenshotProcessed"));
	QAction *both2 = second.findChild<QAction *>(QStringLiteral("screenshotBoth"));
	Line(QStringLiteral("a window started with Ctrl+D, F6 and F6 has: %1, %2, %3; log: %4")
		     .arg(second.settings().key_screenshot_raw, second.settings().key_screenshot_processed,
			  second.settings().key_screenshot_both, second.logForCheck().join(QStringLiteral(" | "))));
	Check(raw2 && processed2 && both2 && second.settings().key_screenshot_raw == QStringLiteral("F11") &&
		      second.settings().key_screenshot_processed == QStringLiteral("F6") && second.settings().key_screenshot_both == QStringLiteral("F10") &&
		      raw2->shortcut() == QKeySequence(Qt::Key_F11) && processed2->shortcut() == QKeySequence(Qt::Key_F6) &&
		      both2->shortcut() == QKeySequence(Qt::Key_F10),
	      "a screenshot key equal to another shortcut of the window (Ctrl+D) or to an earlier screenshot key (F6 twice) reads as its default");
	Check(second.logForCheck().size() == 2 &&
		      second.logForCheck()[0].contains(QStringLiteral("\"Ctrl+D\" for screenshot_raw")) &&
		      second.logForCheck()[0].contains(QStringLiteral("already used by Capture Source")) &&
		      second.logForCheck()[1].contains(QStringLiteral("\"F6\" for screenshot_both")) &&
		      second.logForCheck()[1].contains(QStringLiteral("already used by Take Screenshot (Processed)")),
	      "each such key gets a log warning that names the key and the entry that has it");
	second.close();

	Settings both_taken = settings;
	both_taken.window_geometry.clear();
	both_taken.key_screenshot_raw = QStringLiteral("F12");     // Processed's default
	both_taken.key_screenshot_processed = QStringLiteral("F12"); // the same as Raw's, and its own default is Raw's key too
	MainWindow third(engine, both_taken, QString(), folder, true, true);
	third.show();
	RunFor(300);
	QAction *raw3 = third.findChild<QAction *>(QStringLiteral("screenshotRaw"));
	QAction *processed3 = third.findChild<QAction *>(QStringLiteral("screenshotProcessed"));
	Line(QStringLiteral("a window started with F12 and F12 has: %1, \"%2\"; log: %3")
		     .arg(third.settings().key_screenshot_raw, third.settings().key_screenshot_processed, third.logForCheck().join(QStringLiteral(" | "))));
	Check(raw3 && processed3 && third.settings().key_screenshot_raw == QStringLiteral("F12") && third.settings().key_screenshot_processed.isEmpty() &&
		      raw3->shortcut() == QKeySequence(Qt::Key_F12) && processed3->shortcut().isEmpty() && third.logForCheck().size() == 1 &&
		      third.logForCheck()[0].contains(QStringLiteral("\"F12\" for screenshot_processed")) &&
		      third.logForCheck()[0].contains(QStringLiteral("no key")),
	      "when the default key is taken too, the action has no key, and the log says so");
	third.close();

	// Plan 10: the Sync Test key is judged like the screenshot keys, after them: F11 is Take Screenshot (Raw)'s, so Sync Test
	// reads as its default F9 (F8 until 2026-11-20) and the log says so; an unreadable key reads as the default too; an empty key
	// is no key.
	Settings sync_clash = settings;
	sync_clash.window_geometry.clear();
	sync_clash.key_sync_test = QStringLiteral("F11");
	MainWindow fourth(engine, sync_clash, QString(), folder, true, true);
	fourth.show();
	RunFor(300);
	QAction *sync4 = fourth.findChild<QAction *>(QStringLiteral("syncTest"));
	Line(QStringLiteral("a window started with the Sync Test key F11 has: %1; log: %2")
		     .arg(fourth.settings().key_sync_test, fourth.logForCheck().join(QStringLiteral(" | "))));
	Check(sync4 && fourth.settings().key_sync_test == QStringLiteral("F9") && sync4->shortcut() == QKeySequence(Qt::Key_F9) &&
		      fourth.settings().key_screenshot_raw == QStringLiteral("F11") && fourth.logForCheck().size() == 1 &&
		      fourth.logForCheck()[0].contains(QStringLiteral("\"F11\" for sync_test")) &&
		      fourth.logForCheck()[0].contains(QStringLiteral("already used by Take Screenshot (Raw)")),
	      "a Sync Test key that a screenshot action has reads as F9, with a log warning that names the key and the action");
	fourth.close();

	Settings sync_odd = settings;
	sync_odd.window_geometry.clear();
	sync_odd.key_sync_test = QStringLiteral("Ctrl+Banana");
	MainWindow fifth(engine, sync_odd, QString(), folder, true, true);
	fifth.show();
	RunFor(300);
	QAction *sync5 = fifth.findChild<QAction *>(QStringLiteral("syncTest"));
	Check(sync5 && fifth.settings().key_sync_test == QStringLiteral("F9") && sync5->shortcut() == QKeySequence(Qt::Key_F9) &&
		      fifth.logForCheck().size() == 1 && fifth.logForCheck()[0].contains(QStringLiteral("\"Ctrl+Banana\" for sync_test")),
	      "a Sync Test key that is not a key reads as F9, with a log warning that names the key and the setting");
	fifth.close();

	Settings sync_none = settings;
	sync_none.window_geometry.clear();
	sync_none.key_sync_test = QString();
	MainWindow sixth(engine, sync_none, QString(), folder, true, true);
	sixth.show();
	RunFor(300);
	QAction *sync6 = sixth.findChild<QAction *>(QStringLiteral("syncTest"));
	Check(sync6 && sixth.settings().key_sync_test.isEmpty() && sync6->shortcut().isEmpty() && sixth.logForCheck().isEmpty(),
	      "an empty Sync Test key is no key, and the log says nothing");
	sixth.close();

	// The filter toggles' keys (2026-11-20) are judged the same way, after Sync Test: a key that is not one, or never accepted,
	// reads as the default; one another entry has reads as the default; an empty key is no key.
	Settings toggles_odd = settings;
	toggles_odd.window_geometry.clear();
	toggles_odd.key_video_filters = QStringLiteral("Ctrl+Banana");
	toggles_odd.key_audio_filters = QStringLiteral("Right");
	MainWindow seventh(engine, toggles_odd, QString(), folder, true, true);
	seventh.show();
	RunFor(300);
	QAction *video7 = seventh.findChild<QAction *>(QStringLiteral("videoFiltersEnabled"));
	QAction *audio7 = seventh.findChild<QAction *>(QStringLiteral("audioFiltersEnabled"));
	Line(QStringLiteral("a window started with the filter keys \"Ctrl+Banana\" and \"Right\" has: %1, %2; log: %3")
		     .arg(seventh.settings().key_video_filters, seventh.settings().key_audio_filters,
			  seventh.logForCheck().join(QStringLiteral(" | "))));
	Check(video7 && audio7 && seventh.settings().key_video_filters == QStringLiteral("F7") &&
		      seventh.settings().key_audio_filters == QStringLiteral("F8") && video7->shortcut() == QKeySequence(Qt::Key_F7) &&
		      audio7->shortcut() == QKeySequence(Qt::Key_F8) && seventh.logForCheck().size() == 2 &&
		      seventh.logForCheck()[0].contains(QStringLiteral("\"Ctrl+Banana\" for video_filters")) &&
		      seventh.logForCheck()[1].contains(QStringLiteral("\"Right\" for audio_filters")),
	      "filter toggle keys that are not keys (Ctrl+Banana) or never accepted (Right) read as F7 and F8, each with a log warning");
	seventh.close();

	Settings toggles_clash = settings;
	toggles_clash.window_geometry.clear();
	toggles_clash.key_video_filters = QStringLiteral("F9");  // Sync Test's
	toggles_clash.key_audio_filters = QString();             // no key
	MainWindow eighth(engine, toggles_clash, QString(), folder, true, true);
	eighth.show();
	RunFor(300);
	QAction *video8 = eighth.findChild<QAction *>(QStringLiteral("videoFiltersEnabled"));
	QAction *audio8 = eighth.findChild<QAction *>(QStringLiteral("audioFiltersEnabled"));
	Line(QStringLiteral("a window started with the filter keys F9 and none has: %1, \"%2\"; log: %3")
		     .arg(eighth.settings().key_video_filters, eighth.settings().key_audio_filters,
			  eighth.logForCheck().join(QStringLiteral(" | "))));
	Check(video8 && audio8 && eighth.settings().key_video_filters == QStringLiteral("F7") && video8->shortcut() == QKeySequence(Qt::Key_F7) &&
		      eighth.settings().key_audio_filters.isEmpty() && audio8->shortcut().isEmpty() && eighth.logForCheck().size() == 1 &&
		      eighth.logForCheck()[0].contains(QStringLiteral("\"F9\" for video_filters")) &&
		      eighth.logForCheck()[0].contains(QStringLiteral("already used by Sync Test")),
	      "a filter toggle key that Sync Test has reads as F7 with a log warning naming Sync Test; an empty one is no key, without a word");
	eighth.close();
}

} // namespace uicheck
