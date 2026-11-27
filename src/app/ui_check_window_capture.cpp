// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's part for plan 21: File > Capture Source with a window and a display. The window that is captured is made by the
// check itself (Win32, shown without activation, filled with one colour).
#include "app/ui_check_sections.h"
#include <windows.h>
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <algorithm>
#include <cstdlib>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_capture_helpers.h"
#include "core/settings.h"
#include "core/window_match.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "ui/capture_source_dialog.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace {

constexpr wchar_t kWindowClass[] = L"YavcuUiCheckCapture";
constexpr wchar_t kWindowTitle[] = L"YAVCU capture check";

LRESULT CALLBACK TestWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (message == WM_ERASEBKGND)
		return 1;
	if (message == WM_PAINT) {
		PAINTSTRUCT paint;
		HDC dc = BeginPaint(hwnd, &paint);
		HBRUSH brush = CreateSolidBrush(RGB(0, 160, 255));
		FillRect(dc, &paint.rcPaint, brush);
		DeleteObject(brush);
		EndPaint(hwnd, &paint);
		return 0;
	}
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

// A top-level window with a 320x200 client area, shown without activation (SW_SHOWNOACTIVATE, SWP_NOACTIVATE), painted
// RGB(0, 160, 255). Its messages are run by the check's event loop (RunFor). It does not have the WS_EX_NOACTIVATE style: Windows
// Graphics Capture delivered no frame of a window with it (measured 2026-11-22). It is disabled (WS_DISABLED) instead, so a click
// does not activate it and Windows does not pick it when the foreground window closes or is minimized.
HWND MakeTestWindow()
{
	static bool registered = false;
	if (!registered) {
		WNDCLASSEXW wc = {};
		wc.cbSize = sizeof(wc);
		wc.lpfnWndProc = TestWindowProc;
		wc.hInstance = GetModuleHandleW(nullptr);
		wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
		wc.lpszClassName = kWindowClass;
		registered = RegisterClassExW(&wc) != 0;
	}
	HWND hwnd = CreateWindowExW(0, kWindowClass, kWindowTitle, WS_OVERLAPPEDWINDOW | WS_DISABLED, 100, 100, 400, 300, nullptr,
				    nullptr, GetModuleHandleW(nullptr), nullptr);
	if (!hwnd)
		return nullptr;
	RECT window_rect = {}, client_rect = {};
	GetWindowRect(hwnd, &window_rect);
	GetClientRect(hwnd, &client_rect);
	const int frame_w = (window_rect.right - window_rect.left) - client_rect.right;
	const int frame_h = (window_rect.bottom - window_rect.top) - client_rect.bottom;
	SetWindowPos(hwnd, nullptr, 0, 0, 320 + frame_w, 200 + frame_h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	UpdateWindow(hwnd);
	return hwnd;
}

const QString kTestRow = QStringLiteral("YAVCU capture check ") + QChar(0x2013) + QStringLiteral(" yavcu.exe");

// Waits up to timeout_ms for the presented picture's centre to have the test window's colour (B 255, G 160, R 0, each within 8).
// *pixel gets the last centre pixel read (B, G, R).
bool WaitForTestColour(MainWindow &window, int timeout_ms, int pixel[3])
{
	QElapsedTimer clock;
	clock.start();
	pixel[0] = pixel[1] = pixel[2] = -1;
	while (clock.elapsed() < timeout_ms) {
		std::vector<uint8_t> bgra;
		uint32_t w = 0, h = 0;
		if (window.captureFrameForCheck(&bgra, &w, &h, 300) && w && h) {
			const uint8_t *p = bgra.data() + ((size_t)(h / 2) * w + w / 2) * 4;
			pixel[0] = p[0];
			pixel[1] = p[1];
			pixel[2] = p[2];
			if (std::abs(pixel[0] - 255) <= 8 && std::abs(pixel[1] - 160) <= 8 && std::abs(pixel[2] - 0) <= 8)
				return true;
		}
		RunFor(20);
	}
	return false;
}

// The frame tap's counts, read before and after the section, so the UI check's final "skipped no frame" line can be put down to
// this section or not (plan 21's final review).
struct TapCounts {
	uint64_t taken = 0;
	uint64_t skipped = 0;
	uint64_t late = 0;
	uint64_t unchanged = 0;
	uint64_t compare_dropped = 0;
	FrameTap::SkipReasons reasons;
};

TapCounts ReadTapCounts(const FrameTap &tap)
{
	TapCounts c;
	c.taken = tap.takenForCheck();
	c.skipped = tap.skipped();
	c.late = tap.late();
	c.unchanged = tap.unchangedForCheck();
	c.compare_dropped = tap.compareDroppedForCheck();
	c.reasons = tap.skipReasonsForCheck();
	return c;
}

QString TapCountsText(const TapCounts &c)
{
	return QStringLiteral("taken %1, skipped %2, late %3, unchanged %4, compared and dropped %5")
		.arg(c.taken)
		.arg(c.skipped)
		.arg(c.late)
		.arg(c.unchanged)
		.arg(c.compare_dropped);
}

} // namespace

namespace uicheck {

int RowOf(const QListWidget *list, const QString &text)
{
	for (int i = 0; list && i < list->count(); ++i)
		if (list->item(i)->text() == text)
			return i;
	return -1;
}

QString CurrentPage(const MainWindow &window)
{
	const auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
	return stack && stack->currentWidget() ? stack->currentWidget()->objectName() : QString();
}

bool WaitForPage(const MainWindow &window, const QString &page, int timeout_ms)
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < timeout_ms) {
		if (CurrentPage(window) == page)
			return true;
		RunFor(50);
	}
	return CurrentPage(window) == page;
}

// The widgets of `list`, in the order the focus chain visits them from the first one, among the ones named.
QList<QWidget *> ChainFrom(QWidget *first, const QList<QWidget *> &among)
{
	QList<QWidget *> chain;
	QWidget *w = first;
	for (int i = 0; i < 128 && chain.size() < among.size(); ++i, w = w->nextInFocusChain())
		if (among.contains(w) && !chain.contains(w))
			chain << w;
	return chain;
}

// The access key letters (lower case) of the widgets shown now in the dialog: the texts of buttons and labels with an '&'.
QStringList AccessKeys(const QWidget &dialog)
{
	QStringList keys;
	for (const QWidget *w : dialog.findChildren<QWidget *>()) {
		if (!w->isVisibleTo(&dialog))
			continue;
		QString text;
		if (const auto *button = qobject_cast<const QAbstractButton *>(w))
			text = button->text();
		else if (const auto *label = qobject_cast<const QLabel *>(w))
			text = label->text();
		const int at = text.indexOf(QLatin1Char('&'));
		if (at >= 0 && at + 1 < text.size() && !text.contains(QStringLiteral("&&")))
			keys << text.mid(at + 1, 1).toLower();
	}
	return keys;
}

bool AllDifferent(const QStringList &keys)
{
	QStringList sorted = keys;
	sorted.sort();
	return std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end();
}

void PressKey(QWidget *target, int key)
{
	QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, key == Qt::Key_Space ? QStringLiteral(" ") : QString());
	QApplication::sendEvent(target, &press);
	QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, key == Qt::Key_Space ? QStringLiteral(" ") : QString());
	QApplication::sendEvent(target, &release);
}

void CheckWindowCaptureSource(Engine &engine, MainWindow &window)
{
	Line(QStringLiteral("window capture source (plan 21)"));
	const TapCounts tap_before = ReadTapCounts(engine.tap());
	const bool available = engine.windowCaptureAvailable();
	Check(available, "window capture is available on this PC (Windows Graphics Capture)");
	if (!available)
		return;
	// The window list leaves this process's windows out; the check captures its own window, and only that one is listed (the main
	// window and the dialogs are of the same program, which a match by program alone would take when the check's window is gone).
	engine.setOwnWindowsForCheck(true, "YavcuUiCheckCapture");

	// --- The dialog and its pages
	CaptureSourceDialog *dialog = window.captureSourceDialogForCheck();
	dialog->show();
	RunFor(200);
	auto *card_choice = dialog->findChild<QRadioButton *>(QStringLiteral("cardChoice"));
	auto *window_choice = dialog->findChild<QRadioButton *>(QStringLiteral("windowChoice"));
	auto *display_choice = dialog->findChild<QRadioButton *>(QStringLiteral("displayChoice"));
	auto *window_list = dialog->findChild<QListWidget *>(QStringLiteral("windowList"));
	auto *refresh = dialog->findChild<QPushButton *>(QStringLiteral("refresh"));
	auto *window_cursor = dialog->findChild<QCheckBox *>(QStringLiteral("windowCursor"));
	auto *window_sound = dialog->findChild<QCheckBox *>(QStringLiteral("windowSound"));
	auto *display_list = dialog->findChild<QListWidget *>(QStringLiteral("displayList"));
	auto *display_cursor = dialog->findChild<QCheckBox *>(QStringLiteral("displayCursor"));
	auto *display_sound = dialog->findChild<QComboBox *>(QStringLiteral("displaySound"));
	auto *device = dialog->findChild<QComboBox *>(QStringLiteral("device"));
	auto *buttons = dialog->findChild<QDialogButtonBox *>();
	QPushButton *ok = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
	QPushButton *cancel = buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
	const bool found = card_choice && window_choice && display_choice && window_list && refresh && window_cursor && window_sound &&
			   display_list && display_cursor && display_sound && device && ok && cancel;
	Check(found, "the Capture Source dialog has the three choices and the window and display pages' controls");
	if (!found) {
		engine.setOwnWindowsForCheck(false);
		delete dialog;
		return;
	}

	Check(dialog->windowTitle() == QStringLiteral("Capture Source") &&
		      card_choice->text() == QStringLiteral("&Capture card") && window_choice->text() == QStringLiteral("&Window") &&
		      display_choice->text() == QStringLiteral("&Display") && card_choice->isChecked() &&
		      dialog->kind() == CaptureKind::Card,
	      "the dialog is titled \"Capture Source\", with the choices \"&Capture card\", \"&Window\" and \"&Display\", and the card is "
	      "chosen at first (as the settings say)");
	auto *unavailable = dialog->findChild<QLabel *>(QStringLiteral("unavailableMessage"));
	Check(window_choice->isEnabled() && display_choice->isEnabled() && (!unavailable || !unavailable->isVisible()),
	      "with Windows Graphics Capture available the Window and Display choices are enabled and the \"need Windows 10 version 1903\" "
	      "line is not shown");

	// Names: every control has an accessible name, and the lists have the names the spec gives.
	bool named = true;
	for (QWidget *w : QList<QWidget *>{card_choice, window_choice, display_choice, window_list, refresh, window_cursor, window_sound,
					   display_list, display_cursor, display_sound})
		named = named && !w->accessibleName().isEmpty();
	Check(named && window_list->accessibleName() == QStringLiteral("Windows") &&
		      display_list->accessibleName() == QStringLiteral("Displays"),
	      "every control of the window and display pages has an accessible name; the lists are named \"Windows\" and \"Displays\"");

	// The card page: its device list has the focus, and its access keys are not the other choices' (D is the Display choice's).
	QStringList card_keys = AccessKeys(*dialog);
	Line(QStringLiteral("access keys with the card page: %1").arg(card_keys.join(QStringLiteral(", "))));
	Check(AllDifferent(card_keys) && card_keys.contains(QStringLiteral("c")) && card_keys.contains(QStringLiteral("w")) &&
		      card_keys.contains(QStringLiteral("d")) && card_keys.contains(QStringLiteral("e")),
	      "no two shown entries of the dialog share an access key with the card page shown (Device is E, Display is D)");
	Check(ChainFrom(card_choice, {card_choice, window_choice, display_choice, device}) ==
		      QList<QWidget *>({card_choice, window_choice, display_choice, device}),
	      "the tab order is the three choices, then the controls of the page");

	// --- The window page
	window_choice->setChecked(true);
	RunFor(100);
	Check(dialog->kind() == CaptureKind::Window && window_list->isVisibleTo(dialog) && !display_list->isVisibleTo(dialog) &&
		      !device->isVisibleTo(dialog),
	      "choosing Window shows the window page (and only it)");
	Check(refresh->text() == QStringLiteral("&Refresh") &&
		      window_cursor->text() == QStringLiteral("Capture the mouse &pointer") &&
		      window_sound->text() == QStringLiteral("Include the window's &sound") && window_cursor->isChecked() &&
		      window_sound->isChecked(),
	      "the window page has \"&Refresh\", \"Capture the mouse &pointer\" and \"Include the window's &sound\", both ticks on by default");
	const QStringList window_keys = AccessKeys(*dialog);
	Line(QStringLiteral("access keys with the window page: %1").arg(window_keys.join(QStringLiteral(", "))));
	Check(AllDifferent(window_keys), "no two shown entries of the dialog share an access key with the window page shown");
	Check(ChainFrom(window_list, {window_list, refresh, window_cursor, window_sound, ok, cancel}) ==
		      QList<QWidget *>({window_list, refresh, window_cursor, window_sound, ok, cancel}),
	      "the window page's tab order is the list, Refresh, the two ticks, OK and Cancel");

	// The list is the engine's, and the check's own window (made now) is listed after Refresh.
	const int rows_before = window_list->count();
	HWND test_window = MakeTestWindow();
	RunFor(300);
	const bool listed_before_refresh = RowOf(window_list, kTestRow) >= 0;
	refresh->click();
	RunFor(100);
	const int test_row = RowOf(window_list, kTestRow);
	const std::vector<WindowInfo> open_windows = engine.windows();
	Line(QStringLiteral("window list: %1 rows before the check's window, %2 after Refresh (the engine lists %3); the check's row is %4")
		     .arg(rows_before)
		     .arg(window_list->count())
		     .arg(open_windows.size())
		     .arg(test_row));
	Check(test_window && !listed_before_refresh && test_row >= 0 && window_list->count() == (int)open_windows.size(),
	      QStringLiteral("after Refresh the window list holds the open windows, the check's own window \"%1\" among them (not before)")
		      .arg(kTestRow));
	Check(ok->isEnabled() && window_list->currentRow() >= 0, "with a window listed OK is enabled and a row is chosen");

	// By the keyboard: the arrow keys move in the list, Space toggles a tick.
	window_list->setFocus();
	const int row_before_keys = window_list->currentRow();
	PressKey(window_list, Qt::Key_Down);
	PressKey(window_list, Qt::Key_Up);
	window_cursor->setFocus();
	PressKey(window_cursor, Qt::Key_Space);
	const bool unticked = !window_cursor->isChecked();
	PressKey(window_cursor, Qt::Key_Space);
	Check(window_list->currentRow() == row_before_keys && unticked && window_cursor->isChecked(),
	      "the arrow keys move in the window list and Space toggles a tick");

	// --- The display page
	display_choice->setChecked(true);
	RunFor(100);
	const std::vector<std::string> displays = engine.displays();
	QStringList display_rows;
	for (int i = 0; i < display_list->count(); ++i)
		display_rows << display_list->item(i)->text();
	Line(QStringLiteral("displays in the dialog: %1").arg(display_rows.join(QStringLiteral(" | "))));
	bool same_displays = display_list->count() == (int)displays.size() && !displays.empty();
	for (int i = 0; same_displays && i < display_list->count(); ++i)
		same_displays = display_list->item(i)->text() == QString::fromStdString(displays[(size_t)i]);
	const QRegularExpression display_row_form(QStringLiteral("^Display 1 \\(\\d+x\\d+\\)$"));
	Check(dialog->kind() == CaptureKind::Display && display_list->isVisibleTo(dialog) && !window_list->isVisibleTo(dialog) &&
		      same_displays && display_row_form.match(display_list->item(0)->text()).hasMatch() &&
		      display_list->currentRow() == 0,
	      "the display page lists the engine's displays, \"Display 1 (WxH)\" first and chosen");
	QLabel *sound_label = nullptr;
	for (QLabel *label : dialog->findChildren<QLabel *>())
		if (label->buddy() == display_sound)
			sound_label = label;
	Check(display_cursor->text() == QStringLiteral("Capture the mouse &pointer") && display_cursor->isChecked() &&
		      sound_label && sound_label->text() == QStringLiteral("Sound &from a program:") && display_sound->count() >= 1 &&
		      display_sound->itemText(0) == QStringLiteral("(none)") && display_sound->currentIndex() == 0,
	      "the display page has \"Capture the mouse &pointer\" ticked and \"Sound &from a program:\" with \"(none)\" first and chosen");
	Line(QStringLiteral("programs in the display's sound list: %1").arg(display_sound->count() - 1));
	const QStringList display_keys = AccessKeys(*dialog);
	Line(QStringLiteral("access keys with the display page: %1").arg(display_keys.join(QStringLiteral(", "))));
	Check(AllDifferent(display_keys), "no two shown entries of the dialog share an access key with the display page shown");
	Check(ChainFrom(display_list, {display_list, display_cursor, display_sound, ok, cancel}) ==
		      QList<QWidget *>({display_list, display_cursor, display_sound, ok, cancel}),
	      "the display page's tab order is the list, the tick, the sound list, OK and Cancel");

	// A real Tab walk from the window list skips the controls of the pages that are not shown.
	window_choice->setChecked(true);
	RunFor(100);
	window_list->setFocus();
	QList<QWidget *> walked;
	for (int i = 0; i < 4; ++i) {
		PressKey(dialog->focusWidget() ? dialog->focusWidget() : dialog, Qt::Key_Tab); // the real Tab: the next control that is shown
		walked << dialog->focusWidget();
	}
	Line(QStringLiteral("Tab from the window list on the window page reached: %1")
		     .arg(walked.value(0) ? walked.value(0)->objectName() : QStringLiteral("(none)")));
	Check(walked == QList<QWidget *>({refresh, window_cursor, window_sound, ok}),
	      "Tab on the window page goes Refresh, the pointer tick, the sound tick, then OK (the display page's controls are skipped)");

	// Cancel discards the choice.
	{
		CaptureSourceDialog *discard = window.captureSourceDialogForCheck(); // replaces `dialog`
		auto *choice = discard->findChild<QRadioButton *>(QStringLiteral("windowChoice"));
		discard->show();
		RunFor(100);
		if (choice)
			choice->setChecked(true);
		discard->reject();
		RunFor(100);
		Check(window.settings().capture_kind == CaptureKind::Card && window.settings().window_title.isEmpty(),
		      "Cancel discards the choice (the settings still say capture card and no window)");
	}

	// The window sound notice's text as the spec gives it, and how many times it was recorded.
	QString notice_text = QStringLiteral(
		"The captured program also plays its own sound, so on the same output device it is heard twice. To hear it once, choose another "
		"output device for that program in Windows' App volume and device preferences, or untick \"Include the window's sound\" in "
		"File > Capture Source.\n\nThis message is shown once.");
	auto notices_of_sound = [&window, &notice_text] {
		int n = 0;
		for (const QString &notice : window.noticesForCheck())
			n += notice == notice_text ? 1 : 0;
		return n;
	};
	// --- Choosing a display: the settings, the capture field
	{
		CaptureSourceDialog *chosen = window.captureSourceDialogForCheck();
		chosen->show();
		RunFor(100);
		chosen->findChild<QRadioButton *>(QStringLiteral("displayChoice"))->setChecked(true);
		chosen->findChild<QCheckBox *>(QStringLiteral("displayCursor"))->setChecked(false);
		window.clearMessagesForCheck();
		chosen->accept();
		QElapsedTimer clock;
		clock.start();
		QString field;
		while (clock.elapsed() < 5000) {
			RunFor(100);
			field = window.statusTexts().value(0);
			if (field.startsWith(QStringLiteral("Display 1, ")))
				break;
		}
		Line(QStringLiteral("after choosing Display 1: capture field \"%1\", settings kind %2, display %3, pointer %4, sound source \"%5\"")
			     .arg(field)
			     .arg(QString::fromLatin1(CaptureKindIniValue(window.settings().capture_kind)))
			     .arg(window.settings().capture_display)
			     .arg(check::YesNo(window.settings().capture_cursor))
			     .arg(QString::fromStdString(engine.soundSourceIdForCheck())));
		Check(window.settings().capture_kind == CaptureKind::Display && window.settings().capture_display == 1 &&
			      !window.settings().capture_cursor && window.settings().display_sound_window.isEmpty() &&
			      engine.soundSourceIdForCheck().empty(),
		      "choosing Display 1 with no sound program saves the kind, the display and the pointer tick, and the engine has no sound "
		      "source");
		Check(field.startsWith(QStringLiteral("Display 1, ")),
		      "the capture field names the display, \"Display 1\", within 5 s");
		Check(notices_of_sound() == 0 && !window.settings().window_sound_notice_shown, "a display choice gives no window sound notice");
	}

	// --- Choosing the check's own window with its sound
	{
		CaptureSourceDialog *chosen = window.captureSourceDialogForCheck();
		chosen->show();
		RunFor(100);
		chosen->findChild<QRadioButton *>(QStringLiteral("windowChoice"))->setChecked(true);
		// The pointer tick is one setting for both pages: unticked for the display above, so the window page starts unticked too.
		auto *pointer = chosen->findChild<QCheckBox *>(QStringLiteral("windowCursor"));
		Check(pointer && !pointer->isChecked(), "the window page's pointer tick shows the saved setting (unticked by the display choice)");
		if (pointer)
			pointer->setChecked(true);
		auto *list = chosen->findChild<QListWidget *>(QStringLiteral("windowList"));
		chosen->findChild<QPushButton *>(QStringLiteral("refresh"))->click();
		RunFor(100);
		const int row = RowOf(list, kTestRow);
		Check(row >= 0, "the check's window is in the window list of the new dialog");
		if (row >= 0)
			list->setCurrentRow(row);
		window.clearMessagesForCheck();
		chosen->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
	}
	int pixel[3] = {};
	const bool coloured = WaitForTestColour(window, 3000, pixel);
	// The window's poll (every 250 ms) says the change on the status bar once the first frames have flowed, and writes the field.
	{
		QElapsedTimer clock;
		clock.start();
		auto said = [&window] {
			for (const QString &message : window.messagesForCheck())
				if (message.startsWith(QStringLiteral("Capture source changed to YAVCU capture check, ")))
					return true;
			return false;
		};
		while (clock.elapsed() < 3000 && !(said() && window.statusTexts().value(0).startsWith(QStringLiteral("YAVCU capture check, 200p"))))
			RunFor(50);
	}
	const QString field = window.statusTexts().value(0);
	uint32_t source_w = 0, source_h = 0;
	const bool has_size = engine.sourceSize(&source_w, &source_h);
	Line(QStringLiteral("the check's window captured: source size %1x%2 (known: %3), centre B=%4 G=%5 R=%6, capture field \"%7\", messages: %8")
		     .arg(source_w)
		     .arg(source_h)
		     .arg(check::YesNo(has_size))
		     .arg(pixel[0])
		     .arg(pixel[1])
		     .arg(pixel[2])
		     .arg(field, window.messagesForCheck().join(QStringLiteral(" | "))));
	Check(coloured, "within 3 s the window's picture is the check window's colour (the centre pixel within 8 of RGB(0, 160, 255))");
	Check(field == QStringLiteral("YAVCU capture check, 200p"),
	      "the capture field reads \"YAVCU capture check, 200p\" (the window's name and its picture's height, no frame rate)");
	const Settings &saved = window.settings();
	Check(saved.capture_kind == CaptureKind::Window && saved.window_title == QStringLiteral("YAVCU capture check") &&
		      saved.window_class == QStringLiteral("YavcuUiCheckCapture") && saved.window_exe == QStringLiteral("yavcu.exe") &&
		      saved.window_sound && saved.capture_cursor,
	      "the settings hold kind window and the window's title, class and program, with the sound and the pointer ticked");
	Check(engine.soundSourceIdForCheck() == "wasapi_process_output_capture" && engine.captureName() == "YAVCU capture check",
	      "the engine captures the window with the program's sound source");
	bool changed_shown = false;
	for (const QString &message : window.messagesForCheck())
		changed_shown = changed_shown || message.startsWith(QStringLiteral("Capture source changed to YAVCU capture check, "));
	Check(changed_shown, "the status bar said \"Capture source changed to YAVCU capture check, ...\"");
	Check(notices_of_sound() == 1 && window.settings().window_sound_notice_shown,
	      "the window sound notice (title Window sound) was recorded once, and its flag is set");

	// Choosing it again records no second notice.
	{
		CaptureSourceDialog *again = window.captureSourceDialogForCheck();
		again->show();
		RunFor(100);
		Check(again->kind() == CaptureKind::Window && again->findChild<QListWidget *>(QStringLiteral("windowList"))->currentRow() >= 0 &&
			      again->findChild<QListWidget *>(QStringLiteral("windowList"))->currentItem()->text() == kTestRow,
		      "a new dialog opens on the window page with the saved window chosen");
		again->accept();
		RunFor(300);
		Check(notices_of_sound() == 1, "choosing the window again records no second window sound notice");
	}
	WaitForTestColour(window, 3000, pixel);

	// --- The window closes, and opens again
	DestroyWindow(test_window);
	test_window = nullptr;
	const bool waiting = WaitForPage(window, QStringLiteral("captureMessage"), 3000);
	const QLabel *message = window.findChild<QLabel *>(QStringLiteral("captureMessage"));
	const QString waiting_text = message ? message->text() : QString();
	Line(QStringLiteral("the window destroyed: page %1, message \"%2\"").arg(CurrentPage(window), waiting_text));
	Check(waiting && waiting_text == QStringLiteral("The window YAVCU capture check is not open; waiting for it."),
	      "with the window destroyed the message page says \"The window YAVCU capture check is not open; waiting for it.\" within 3 s");

	test_window = MakeTestWindow();
	const bool back = WaitForPage(window, QStringLiteral("capturePicture"), 5000);
	const bool coloured_again = WaitForTestColour(window, 5000, pixel);
	Line(QStringLiteral("a new window: page %1, centre B=%2 G=%3 R=%4").arg(CurrentPage(window)).arg(pixel[0]).arg(pixel[1]).arg(pixel[2]));
	Check(back && coloured_again, "with a new window of the same title the picture comes back (within 5 s) and shows its colour");

	// --- Back to the test pattern
	window.useTestPatternForCheck();
	bool pattern = false;
	{
		QElapsedTimer clock;
		clock.start();
		while (clock.elapsed() < 5000 && !pattern) {
			RunFor(100);
			pattern = window.statusTexts().value(0) == QStringLiteral("YAVCU test pattern, 360p 30");
		}
	}
	Check(pattern && window.settings().capture_kind == CaptureKind::Card && engine.captureName() == "YAVCU test pattern",
	      "back on the test pattern: the capture field reads \"YAVCU test pattern, 360p 30\" and the kind is capture card again");
	if (test_window)
		DestroyWindow(test_window);
	RunFor(100);
	const TapCounts tap_after = ReadTapCounts(engine.tap());
	Line(QStringLiteral("frame tap before the window capture section: %1; after it: %2; skipped in the section: %3 because the queue "
			    "had no room, %4 displaced by a newer frame, %5 because the GPU copy failed, %6 because the GPU copy never "
			    "completed")
		     .arg(TapCountsText(tap_before), TapCountsText(tap_after))
		     .arg(tap_after.reasons.queue_full - tap_before.reasons.queue_full)
		     .arg(tap_after.reasons.displaced - tap_before.reasons.displaced)
		     .arg(tap_after.reasons.copy_failed - tap_before.reasons.copy_failed)
		     .arg(tap_after.reasons.never_completed - tap_before.reasons.never_completed));
	engine.setOwnWindowsForCheck(false);
	delete window.captureSourceDialogForCheck(); // makes a new dialog and deletes the one before; this one goes too
	window.clearMessagesForCheck();
}

} // namespace uicheck
