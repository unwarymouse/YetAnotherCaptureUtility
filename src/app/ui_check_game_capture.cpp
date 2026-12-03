// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's part for plan 22: File > Capture Source > Game. The game that is captured is the check's own program
// (tests/game_capture_target.cpp, yavcu_game_target.exe: a Direct3D 11 window cleared to RGB(255, 128, 0)), started without
// activation and ended by the check; game capture is only ever used in window mode here, so no other program is hooked.
#include "app/ui_check_sections.h"
#include <windows.h>
#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <cstdlib>
#include <optional>
#include <utility>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_capture_helpers.h"
#include "core/settings.h"
#include "core/window_match.h"
#include "engine/engine.h"
#include "ui/capture_source_dialog.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace {

constexpr wchar_t kGameClass[] = L"YavcuGameTarget";
constexpr wchar_t kGameTitle[] = L"YAVCU game target";

const QString kGameRow = QStringLiteral("YAVCU game target ") + QChar(0x2013) + QStringLiteral(" yavcu_game_target.exe");

// The check's game, shown without activation; --seconds bounds its life should the check stop before it ends it.
bool StartGame(const QString &path, PROCESS_INFORMATION *process)
{
	*process = {};
	const std::wstring exe = QDir::toNativeSeparators(path).toStdWString();
	std::wstring command = L"\"" + exe + L"\" --seconds 120";
	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESHOWWINDOW;
	startup.wShowWindow = SW_SHOWNOACTIVATE;
	return CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, process) != 0;
}

// Closes the game's window (WM_CLOSE); the process is ended if it has not ended within 3 s. The check's own event loop does not
// run meanwhile, which is short.
void EndGame(PROCESS_INFORMATION *process)
{
	if (!process->hProcess)
		return;
	EnumWindows(
		[](HWND hwnd, LPARAM param) -> BOOL {
			DWORD pid = 0;
			GetWindowThreadProcessId(hwnd, &pid);
			if (pid == (DWORD)param)
				PostMessageW(hwnd, WM_CLOSE, 0, 0);
			return TRUE;
		},
		(LPARAM)process->dwProcessId);
	if (WaitForSingleObject(process->hProcess, 3000) != WAIT_OBJECT_0) {
		TerminateProcess(process->hProcess, 1);
		WaitForSingleObject(process->hProcess, 3000);
	}
	CloseHandle(process->hThread);
	CloseHandle(process->hProcess);
	*process = {};
}

// Waits up to timeout_ms for the game's window (its process) to be shown.
bool WaitForGameWindow(const PROCESS_INFORMATION &process, int timeout_ms)
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < timeout_ms) {
		HWND hwnd = FindWindowW(kGameClass, kGameTitle);
		DWORD pid = 0;
		if (hwnd)
			GetWindowThreadProcessId(hwnd, &pid);
		if (hwnd && pid == process.dwProcessId && IsWindowVisible(hwnd))
			return true;
		RunFor(50);
	}
	return false;
}

// Waits up to timeout_ms for the presented picture's centre to be the game's colour (RGB(255, 128, 0), each within 8).
// *pixel gets the last centre pixel read (B, G, R).
bool WaitForGameColour(MainWindow &window, int timeout_ms, int pixel[3])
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
			if (std::abs(pixel[0] - 0) <= 8 && std::abs(pixel[1] - 128) <= 8 && std::abs(pixel[2] - 255) <= 8)
				return true;
		}
		RunFor(20);
	}
	return false;
}

QString MessageText(const MainWindow &window)
{
	const QLabel *message = window.findChild<QLabel *>(QStringLiteral("captureMessage"));
	return message ? message->text() : QString();
}

// Waits up to timeout_ms for the message page to say `text`.
bool WaitForMessage(const MainWindow &window, const QString &text, int timeout_ms)
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < timeout_ms) {
		if (uicheck::CurrentPage(window) == QStringLiteral("captureMessage") && MessageText(window) == text)
			return true;
		RunFor(50);
	}
	return uicheck::CurrentPage(window) == QStringLiteral("captureMessage") && MessageText(window) == text;
}

// The keyboard as the active window gets it. A check's dialog is shown without activation, so Qt gives it no key events and its
// focus widget is not the application's: Qt's handling of access keys (its shortcut map, which matches only in the active window)
// and of the arrow keys between radio buttons (which follow the application's focus widget) would not run. For the keyboard part
// the application is told that the dialog is its active window (QApplication::setActiveWindow: Qt's own state only; Windows is not
// asked to activate anything, which the check's foreground watch confirms at the end), and the keys are sent to the focus widget as
// a key press that is not the system's, which QApplication passes through the shortcut map first.
class KeysToDialog {
public:
	explicit KeysToDialog(QWidget *dialog) : before_(QApplication::activeWindow()) { SetActive(dialog); }
	~KeysToDialog() { SetActive(before_); }
	KeysToDialog(const KeysToDialog &) = delete;
	KeysToDialog &operator=(const KeysToDialog &) = delete;

private:
	static void SetActive(QWidget *window)
	{
		// Deprecated for programs (they should ask Windows with activateWindow), which is the point here.
		QT_WARNING_PUSH
		QT_WARNING_DISABLE_DEPRECATED
		QApplication::setActiveWindow(window);
		QT_WARNING_POP
	}
	QPointer<QWidget> before_;
};

// A key press and release sent to the application's focus widget, then 200 ms of the event loop (an access key clicks its button
// after 100 ms). A letter key carries its letter as the text.
void Key(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	QWidget *target = QApplication::focusWidget();
	if (target) {
		const QString text = key >= Qt::Key_A && key <= Qt::Key_Z ? QString(QChar(u'a' + (key - Qt::Key_A))) : QString();
		QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
		QCoreApplication::sendEvent(target, &press);
		QKeyEvent release(QEvent::KeyRelease, key, modifiers, text);
		QCoreApplication::sendEvent(target, &release);
	}
	RunFor(200);
}

QString AppFocusName()
{
	const QWidget *focus = QApplication::focusWidget();
	return focus ? focus->objectName() : QStringLiteral("(none)");
}

} // namespace

namespace uicheck {

void CheckGameCaptureSource(Engine &engine, MainWindow &window, const QString &game_target_path)
{
	Line(QStringLiteral("game capture source (plan 22)"));
	const bool available = engine.gameCaptureAvailable();
	Line(QStringLiteral("game capture: available %1, error \"%2\", OBS Studio's hook installed: %3")
		     .arg(check::YesNo(available), QString::fromStdString(engine.gameCaptureError()),
			  check::YesNo(engine.installedHookPresent())));
	Check(available, "game capture is available (yavcu-game-capture.dll loaded)");
	if (!available)
		return;

	// --- The dialog and its Game page
	CaptureSourceDialog *dialog = window.captureSourceDialogForCheck();
	dialog->show();
	RunFor(200);
	auto *card_choice = dialog->findChild<QRadioButton *>(QStringLiteral("cardChoice"));
	auto *window_choice = dialog->findChild<QRadioButton *>(QStringLiteral("windowChoice"));
	auto *display_choice = dialog->findChild<QRadioButton *>(QStringLiteral("displayChoice"));
	auto *game_choice = dialog->findChild<QRadioButton *>(QStringLiteral("gameChoice"));
	auto *game_any = dialog->findChild<QRadioButton *>(QStringLiteral("gameAny"));
	auto *game_window = dialog->findChild<QRadioButton *>(QStringLiteral("gameWindow"));
	auto *game_list = dialog->findChild<QListWidget *>(QStringLiteral("gameWindowList"));
	auto *game_refresh = dialog->findChild<QPushButton *>(QStringLiteral("gameRefresh"));
	auto *game_cursor = dialog->findChild<QCheckBox *>(QStringLiteral("gameCursor"));
	auto *game_anticheat = dialog->findChild<QCheckBox *>(QStringLiteral("gameAnticheat"));
	auto *game_sound = dialog->findChild<QCheckBox *>(QStringLiteral("gameSound"));
	auto *hook_line = dialog->findChild<QLabel *>(QStringLiteral("hookLine"));
	auto *window_list = dialog->findChild<QListWidget *>(QStringLiteral("windowList"));
	auto *display_list = dialog->findChild<QListWidget *>(QStringLiteral("displayList"));
	auto *device = dialog->findChild<QComboBox *>(QStringLiteral("device"));
	auto *buttons = dialog->findChild<QDialogButtonBox *>();
	QPushButton *ok = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
	QPushButton *cancel = buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
	const bool found = card_choice && window_choice && display_choice && game_choice && game_any && game_window && game_list &&
			   game_refresh && game_cursor && game_anticheat && game_sound && hook_line && window_list && display_list &&
			   device && ok && cancel;
	Check(found, "the Capture Source dialog has the Game choice and the Game page's controls");
	if (!found) {
		delete window.captureSourceDialogForCheck();
		return;
	}

	Check(game_choice->text() == QStringLiteral("&Game") && game_choice->isEnabled() && game_choice->accessibleName() == QStringLiteral("Game") &&
		      dialog->kind() == CaptureKind::Card,
	      "the dialog has the fourth choice \"&Game\", enabled (the game capture plugin is loaded), and the card is still chosen at first");
	auto *game_unavailable = dialog->findChild<QLabel *>(QStringLiteral("gameUnavailableMessage"));
	Check(!game_unavailable || !game_unavailable->isVisible(), "with game capture available no \"unavailable\" line is shown for the Game choice");

	// --- The Game page by keyboard: the access keys, Tab and Shift+Tab, the arrow keys between the two modes (KeysToDialog says how
	// the keys reach the dialog).
	std::optional<KeysToDialog> keyboard;
	keyboard.emplace(dialog);
	Line(QStringLiteral("keyboard: the application's active window is the dialog %1, the focus at first %2")
		     .arg(check::YesNo(QApplication::activeWindow() == dialog), AppFocusName()));
	Key(Qt::Key_G, Qt::AltModifier);
	Line(QStringLiteral("Alt+G: kind %1, focus %2").arg(dialog->kind() == CaptureKind::Game ? QStringLiteral("game") : QStringLiteral("not game"),
								  AppFocusName()));
	Check(game_choice->isChecked() && dialog->kind() == CaptureKind::Game && QApplication::focusWidget() == game_choice,
	      "Alt+G chooses Game and the keyboard focus is on the Game choice");
	Check(dialog->kind() == CaptureKind::Game && game_list->isVisibleTo(dialog) && game_any->isVisibleTo(dialog) &&
		      !window_list->isVisibleTo(dialog) && !display_list->isVisibleTo(dialog) && !device->isVisibleTo(dialog),
	      "choosing Game shows the game page (and only it)");
	Check(game_any->text() == QStringLiteral("Any &fullscreen game") && game_window->text() == QStringLiteral("A specific w&indow:") &&
		      game_any->isChecked() && !game_window->isChecked(),
	      "the game page has the modes \"Any &fullscreen game\" (chosen by default) and \"A specific w&indow:\" (its key is I: W is the "
	      "Window choice's)");
	Check(!game_list->isEnabled() && game_list->accessibleName() == QStringLiteral("Game windows") &&
		      !game_list->accessibleDescription().isEmpty(),
	      "with Any fullscreen game chosen the window list (gameWindowList, \"Game windows\") is disabled and says why");
	Check(game_refresh->text() == QStringLiteral("&Refresh") && game_cursor->text() == QStringLiteral("Capture the mouse &pointer") &&
		      game_anticheat->text() == QStringLiteral("Use the &anti-cheat compatibility hook") &&
		      game_sound->text() == QStringLiteral("Include the game's &sound") && game_cursor->isChecked() &&
		      game_anticheat->isChecked() && game_sound->isChecked(),
	      "the game page has \"&Refresh\" and the three ticks (pointer, anti-cheat hook, the game's sound), all ticked by default");
	bool named = true;
	for (QWidget *w : QList<QWidget *>{game_choice, game_any, game_window, game_list, game_refresh, game_cursor, game_anticheat, game_sound})
		named = named && !w->accessibleName().isEmpty();
	Check(named, "every control of the game page has an accessible name");
	const QString expected_hook = QString::fromStdString(HookLineText(engine.installedHookPresent()));
	Line(QStringLiteral("hook line: \"%1\"").arg(hook_line->text()));
	Check(hook_line->isVisibleTo(dialog) && hook_line->text() == expected_hook,
	      "the hook line (hookLine) reads the installed hook's text when OBS Studio's hook files exist on this PC, else the program's own");

	// The two modes are one exclusive group: choosing one unchooses the other.
	{
		QButtonGroup *group = game_any->group();
		const bool one_group = group && group == game_window->group() && group->exclusive() && group->buttons().size() == 2;
		game_window->setChecked(true);
		const bool any_off = !game_any->isChecked();
		game_any->setChecked(true);
		Check(one_group && any_off && !game_window->isChecked(),
		      "the two modes are one exclusive button group of their own: choosing one unchooses the other");
	}

	const QStringList game_keys = AccessKeys(*dialog);
	Line(QStringLiteral("access keys with the game page: %1").arg(game_keys.join(QStringLiteral(", "))));
	Check(AllDifferent(game_keys) && game_keys.contains(QStringLiteral("g")) && game_keys.contains(QStringLiteral("f")) &&
		      game_keys.contains(QStringLiteral("i")) && game_keys.contains(QStringLiteral("a")),
	      "no two shown entries of the dialog share an access key with the game page shown (the four choices C, W, D, G; F, I, R, P, A, S)");
	// The other pages by their choices' access keys, with the four choices shown.
	const std::pair<QRadioButton *, int> other_choices[] = {{card_choice, Qt::Key_C}, {window_choice, Qt::Key_W}, {display_choice, Qt::Key_D}};
	for (const auto &[choice, letter] : other_choices) {
		Key(letter, Qt::AltModifier);
		const QString name = choice->objectName().left(choice->objectName().size() - 6);
		Check(choice->isChecked() && QApplication::focusWidget() == choice,
		      QStringLiteral("Alt+%1 chooses the %2 page and the focus is on its choice").arg(QString(QChar(letter)), name));
		const QStringList keys = AccessKeys(*dialog);
		Check(AllDifferent(keys) && keys.contains(QStringLiteral("g")),
		      QStringLiteral("access keys are different on the %1 page too, with G among them").arg(name));
	}
	Key(Qt::Key_G, Qt::AltModifier);
	Check(game_choice->isChecked() && game_any->isChecked() && QApplication::focusWidget() == game_choice,
	      "Alt+G goes back to the game page, Any fullscreen game still chosen");

	// Tab order: the four choices, then the page's controls.
	Check(ChainFrom(card_choice, {card_choice, window_choice, display_choice, game_choice, device}) ==
		      QList<QWidget *>({card_choice, window_choice, display_choice, game_choice, device}),
	      "the tab order is the four choices, then the controls of the page");
	Check(ChainFrom(game_any, {game_any, game_window, game_list, game_refresh, game_cursor, game_anticheat, game_sound, ok, cancel}) ==
		      QList<QWidget *>({game_any, game_window, game_list, game_refresh, game_cursor, game_anticheat, game_sound, ok, cancel}),
	      "the game page's tab order is the two modes, the list, Refresh, the three ticks, OK and Cancel");
	// The real Tab from the Game choice: Qt's radio group rule enters the modes at the chosen one (the other mode is skipped), the
	// disabled list is skipped; Shift+Tab goes back the same way.
	const auto walk = [](int key, Qt::KeyboardModifiers modifiers, int count) {
		QList<QWidget *> reached;
		for (int i = 0; i < count; ++i) {
			Key(key, modifiers);
			reached << QApplication::focusWidget();
		}
		return reached;
	};
	const auto names = [](const QList<QWidget *> &widgets) {
		QStringList list;
		for (QWidget *w : widgets)
			list << (w ? w->objectName() : QStringLiteral("(none)"));
		return list.join(QStringLiteral(", "));
	};
	QList<QWidget *> walked = walk(Qt::Key_Tab, Qt::NoModifier, 6);
	Line(QStringLiteral("Tab from the Game choice with Any fullscreen game chosen reached: %1").arg(names(walked)));
	Check(walked == QList<QWidget *>({game_any, game_refresh, game_cursor, game_anticheat, game_sound, ok}),
	      "Tab from the Game choice with Any chosen goes Any fullscreen game, Refresh, the pointer tick, the anti-cheat tick, the sound "
	      "tick, then OK (the other mode and the disabled list are skipped)");
	walked = walk(Qt::Key_Backtab, Qt::ShiftModifier, 6);
	Line(QStringLiteral("Shift+Tab from OK reached: %1").arg(names(walked)));
	Check(walked == QList<QWidget *>({game_sound, game_anticheat, game_cursor, game_refresh, game_any, game_choice}),
	      "Shift+Tab from OK goes back the same way to Any fullscreen game, then to the Game choice");

	// The arrow keys between the two modes choose the mode they move to.
	Key(Qt::Key_Tab);
	Check(QApplication::focusWidget() == game_any, "Tab from the Game choice is on Any fullscreen game again");
	Key(Qt::Key_Down);
	Line(QStringLiteral("Down from Any fullscreen game: focus %1, Any %2, specific window %3, list enabled %4")
		     .arg(AppFocusName(), check::YesNo(game_any->isChecked()), check::YesNo(game_window->isChecked()),
			  check::YesNo(game_list->isEnabled())));
	Check(QApplication::focusWidget() == game_window && game_window->isChecked() && !game_any->isChecked() && game_list->isEnabled(),
	      "Down from Any fullscreen game moves to \"A specific window\" and chooses it, and the window list is enabled");
	Check(game_list->accessibleDescription().isEmpty() == !engine.windows().empty(),
	      "the enabled window list has no description unless no window is open");
	Check(ok->isEnabled() == (game_list->currentRow() >= 0), "with a specific window OK is enabled when a row is chosen");
	walked = walk(Qt::Key_Tab, Qt::NoModifier, 3);
	Line(QStringLiteral("Tab from \"A specific window\" reached: %1").arg(names(walked)));
	Check(walked == QList<QWidget *>({game_list, game_refresh, game_cursor}),
	      "Tab with \"A specific window\" chosen goes the window list, Refresh, the pointer tick");
	walked = walk(Qt::Key_Backtab, Qt::ShiftModifier, 4);
	Line(QStringLiteral("Shift+Tab from the pointer tick reached: %1").arg(names(walked)));
	Check(walked == QList<QWidget *>({game_refresh, game_list, game_window, game_choice}),
	      "Shift+Tab goes back Refresh, the window list, \"A specific window\" (the chosen mode; Any is skipped), the Game choice");
	Key(Qt::Key_Tab);
	Key(Qt::Key_Up);
	Check(QApplication::focusWidget() == game_any && game_any->isChecked() && !game_window->isChecked() && !game_list->isEnabled() &&
		      ok->isEnabled(),
	      "Tab enters the modes at \"A specific window\", and Up moves to Any fullscreen game and chooses it: the list is disabled, OK "
	      "enabled");

	// The modes' access keys, from another control of the page.
	game_sound->setFocus();
	Key(Qt::Key_I, Qt::AltModifier);
	Line(QStringLiteral("Alt+I: focus %1, specific window %2, list enabled %3")
		     .arg(AppFocusName(), check::YesNo(game_window->isChecked()), check::YesNo(game_list->isEnabled())));
	Check(QApplication::focusWidget() == game_window && game_window->isChecked() && !game_any->isChecked() && game_list->isEnabled(),
	      "Alt+I chooses \"A specific window\", with the focus on it, and enables the window list");
	Key(Qt::Key_F, Qt::AltModifier);
	Line(QStringLiteral("Alt+F: focus %1, Any %2, list enabled %3")
		     .arg(AppFocusName(), check::YesNo(game_any->isChecked()), check::YesNo(game_list->isEnabled())));
	Check(QApplication::focusWidget() == game_any && game_any->isChecked() && !game_window->isChecked() && !game_list->isEnabled() &&
		      ok->isEnabled(),
	      "Alt+F chooses Any fullscreen game again, with the focus on it: the list is disabled and OK is enabled");
	// Refresh's access key presses it (a push button's access key leaves the focus where it is).
	int refreshed = 0;
	const QMetaObject::Connection counting = QObject::connect(game_refresh, &QPushButton::clicked, dialog, [&refreshed] { ++refreshed; });
	Key(Qt::Key_R, Qt::AltModifier);
	QObject::disconnect(counting);
	Check(refreshed == 1 && QApplication::focusWidget() == game_any && game_any->isChecked(),
	      "Alt+R presses Refresh once, and the focus and the mode stay as they were");
	keyboard.reset();
	Check(QApplication::activeWindow() != dialog, "after the keys the application's active window is what it was before");

	// The list is the engine's windows, as on the Window page, after Refresh.
	game_window->setChecked(true);
	game_refresh->click();
	RunFor(100);
	const std::vector<WindowInfo> open_windows = engine.windows();
	Check(game_list->count() >= (int)open_windows.size() && (open_windows.empty() || game_list->currentRow() >= 0),
	      "Refresh fills the game window list with the open windows, one chosen");
	game_any->setChecked(true);

	// What the dialog writes, with no capture: Any leaves the saved window as it is; a specific window writes it.
	{
		Settings seen;
		seen.window_title = QStringLiteral("kept");
		seen.window_class = QStringLiteral("KeptClass");
		seen.window_exe = QStringLiteral("kept.exe");
		game_cursor->setChecked(false);
		game_anticheat->setChecked(false);
		game_sound->setChecked(false);
		dialog->apply(&seen);
		Check(seen.capture_kind == CaptureKind::Game && seen.game_mode == GameMode::Any && !seen.capture_cursor && !seen.game_anticheat &&
			      !seen.window_sound && seen.window_title == QStringLiteral("kept") && seen.window_class == QStringLiteral("KeptClass") &&
			      seen.window_exe == QStringLiteral("kept.exe"),
		      "the dialog writes kind game, mode any and the three ticks, and leaves the saved window as it was");
		game_window->setChecked(true);
		Settings window_mode;
		dialog->apply(&window_mode);
		Check(window_mode.capture_kind == CaptureKind::Game && window_mode.game_mode == GameMode::Window &&
			      (game_list->currentRow() < 0 || !window_mode.window_exe.isEmpty()),
		      "with \"A specific window\" the dialog writes mode window and the chosen row's window");
		game_cursor->setChecked(true);
		game_anticheat->setChecked(true);
		game_sound->setChecked(true);
		game_any->setChecked(true);
	}

	// Cancel discards the choice.
	{
		CaptureSourceDialog *discard = window.captureSourceDialogForCheck(); // replaces `dialog`
		discard->show();
		RunFor(100);
		if (auto *choice = discard->findChild<QRadioButton *>(QStringLiteral("gameChoice")))
			choice->setChecked(true);
		discard->reject();
		RunFor(100);
		Check(window.settings().capture_kind == CaptureKind::Card && window.settings().game_mode == GameMode::Any,
		      "Cancel discards the Game choice (the settings still say capture card)");
	}

	// --- Without the game capture plugin (a check-only switch): the Game choice is greyed with the engine's reason as its line
	engine.forceGameUnavailableForCheck(true);
	{
		CaptureSourceDialog *greyed = window.captureSourceDialogForCheck();
		greyed->show();
		RunFor(100);
		auto *choice = greyed->findChild<QRadioButton *>(QStringLiteral("gameChoice"));
		auto *line = greyed->findChild<QLabel *>(QStringLiteral("gameUnavailableMessage"));
		const QString reason = QString::fromStdString(engine.gameCaptureError());
		Line(QStringLiteral("game capture switched off for the check: choice enabled %1, line \"%2\"")
			     .arg(check::YesNo(choice && choice->isEnabled()), line ? line->text() : QString()));
		Check(choice && !choice->isEnabled() && !reason.isEmpty() && line && line->isVisibleTo(greyed) && line->text() == reason &&
			      choice->accessibleDescription() == reason,
		      "without game capture the Game choice is greyed and the engine's reason is the line (and the choice's description)");
		auto *window_greyed = greyed->findChild<QRadioButton *>(QStringLiteral("windowChoice"));
		Check(window_greyed && window_greyed->isEnabled() && greyed->kind() == CaptureKind::Card,
		      "the Window choice stays enabled without game capture");
	}
	engine.forceGameUnavailableForCheck(false);

	// --- A saved Game choice with the plugin not loaded: the message page gives the engine's reason (no source is made while the
	// check-only switch is on, as when the plugin did not load; Any fullscreen game is safe because nothing is created).
	{
		CaptureSourceDialog *unavailable = window.captureSourceDialogForCheck();
		unavailable->show();
		RunFor(100);
		unavailable->findChild<QRadioButton *>(QStringLiteral("gameChoice"))->setChecked(true);
		unavailable->findChild<QRadioButton *>(QStringLiteral("gameAny"))->setChecked(true);
		unavailable->findChild<QCheckBox *>(QStringLiteral("gameSound"))->setChecked(false);
		engine.forceGameUnavailableForCheck(true);
		const QString expected = QString::fromStdString(engine.gameCaptureError()) + QStringLiteral("\nChoose File > Capture Source.");
		unavailable->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		// The message page says the reason once the capture has run 3 s without a picture.
		const bool said = WaitForMessage(window, expected, 8000);
		Line(QStringLiteral("saved Game kind with the plugin not loaded: page %1, message \"%2\"").arg(CurrentPage(window), MessageText(window)));
		Check(said && window.settings().capture_kind == CaptureKind::Game && engine.gameWaitingText().empty(),
		      "with a saved Game choice and the plugin not loaded the message page gives the engine's reason and \"Choose File > Capture "
		      "Source.\" (not \"No picture from ...\")");
		engine.forceGameUnavailableForCheck(false);
		window.useTestPatternForCheck();
		QElapsedTimer clock;
		clock.start();
		while (clock.elapsed() < 5000 && window.statusTexts().value(0) != QStringLiteral("YAVCU test pattern, 360p 30"))
			RunFor(100);
		window.clearMessagesForCheck();
	}

	// --- Capturing the check's game in window mode
	QFileInfo target_info(game_target_path);
	const bool target_exists = !game_target_path.isEmpty() && target_info.exists();
	Line(QStringLiteral("game target: %1 (%2)").arg(game_target_path, target_exists ? QStringLiteral("found") : QStringLiteral("not found")));
	Check(target_exists, "the check's game (yavcu_game_target.exe) is found");
	PROCESS_INFORMATION process = {};
	const bool started = target_exists && StartGame(game_target_path, &process);
	const bool shown = started && WaitForGameWindow(process, 5000);
	Check(shown, "the check's game is started and its window is shown within 5 s");
	if (!shown) {
		EndGame(&process);
		delete window.captureSourceDialogForCheck();
		return;
	}
	// The window section before has shown the window sound notice (one flag for window and game capture); it is cleared here so
	// that this is a first capture with sound, which must show the notice once.
	const bool sound_notice_shown_before = window.settings().window_sound_notice_shown;
	Line(QStringLiteral("window sound notice already shown (by the window capture section): %1")
		     .arg(check::YesNo(sound_notice_shown_before)));
	window.setWindowSoundNoticeShownForCheck(false);
	const int notices_before = window.noticesForCheck().size();
	{
		CaptureSourceDialog *chosen = window.captureSourceDialogForCheck();
		chosen->show();
		RunFor(100);
		chosen->findChild<QRadioButton *>(QStringLiteral("gameChoice"))->setChecked(true);
		auto *window_mode = chosen->findChild<QRadioButton *>(QStringLiteral("gameWindow"));
		window_mode->setChecked(true);
		auto *list = chosen->findChild<QListWidget *>(QStringLiteral("gameWindowList"));
		chosen->findChild<QPushButton *>(QStringLiteral("gameRefresh"))->click();
		RunFor(100);
		const int row = RowOf(list, kGameRow);
		Check(row >= 0, "the check's game is in the game window list of the new dialog");
		if (row < 0) {
			// Never OK without the check's own game chosen (bug sweep 5's D4): the list holds every window of the other programs and
			// the dialog chooses the saved window (by its program alone) or the first row, so OK would hook a program of the
			// owner's with the anti-cheat hook ticked.
			QStringList rows;
			for (int i = 0; i < list->count(); ++i)
				rows << list->item(i)->text();
			Line(QStringLiteral("the game window list without the check's game (%1 rows): %2")
				     .arg(list->count())
				     .arg(rows.join(QStringLiteral(" | "))));
			chosen->reject();
			EndGame(&process);
			delete window.captureSourceDialogForCheck(); // makes a new dialog and deletes the one before; this one goes too
			window.setWindowSoundNoticeShownForCheck(sound_notice_shown_before); // as the window section left it
			return;
		}
		list->setCurrentRow(row);
		// The section before left the sound unticked in the saved settings: ticked again for this capture.
		chosen->findChild<QCheckBox *>(QStringLiteral("gameSound"))->setChecked(true);
		// The pointer passing over the game's window would change its pictures.
		chosen->findChild<QCheckBox *>(QStringLiteral("gameCursor"))->setChecked(false);
		window.clearMessagesForCheck();
		chosen->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
	}
	// OBS's game capture looks for the window every 2 s and hooks it about 2 s later: the colour within 10 s.
	QElapsedTimer hook_clock;
	hook_clock.start();
	int pixel[3] = {};
	const bool coloured = WaitForGameColour(window, 10000, pixel);
	const qint64 hooked_ms = hook_clock.elapsed();
	// The window's poll (every 250 ms) writes the capture field once the first frames have flowed.
	{
		QElapsedTimer clock;
		clock.start();
		while (clock.elapsed() < 3000 && !window.statusTexts().value(0).startsWith(QStringLiteral("YAVCU game target, ")))
			RunFor(50);
	}
	const QString field = window.statusTexts().value(0);
	Line(QStringLiteral("the check's game captured after %1 ms: centre B=%2 G=%3 R=%4, capture field \"%5\", sound source \"%6\", messages: %7")
		     .arg(hooked_ms)
		     .arg(pixel[0])
		     .arg(pixel[1])
		     .arg(pixel[2])
		     .arg(field, QString::fromStdString(engine.soundSourceIdForCheck()), window.messagesForCheck().join(QStringLiteral(" | "))));
	Check(coloured, "within 10 s the window's picture is the game's colour (the centre pixel within 8 of RGB(255, 128, 0))");
	Check(field.startsWith(QStringLiteral("YAVCU game target")),
	      "the capture field names the game's window, \"YAVCU game target\"");
	const Settings &saved = window.settings();
	Check(saved.capture_kind == CaptureKind::Game && saved.game_mode == GameMode::Window && saved.window_title == QStringLiteral("YAVCU game target") &&
		      saved.window_class == QStringLiteral("YavcuGameTarget") && saved.window_exe == QStringLiteral("yavcu_game_target.exe") &&
		      saved.window_sound && saved.game_anticheat && !saved.capture_cursor,
	      "the settings hold kind game, mode window, the game's title, class and program, with the sound and the anti-cheat hook ticked and "
	      "the pointer unticked");
	// The sound source is made by the poll after the hooked signal.
	{
		QElapsedTimer clock;
		clock.start();
		while (clock.elapsed() < 3000 && engine.soundSourceIdForCheck() != "wasapi_process_output_capture")
			RunFor(50);
	}
	Check(engine.captureName() == "YAVCU game target" && engine.soundSourceIdForCheck() == "wasapi_process_output_capture",
	      "the engine names the capture after the hooked window and has the program's sound source for the game");
	const QStringList new_notices = window.noticesForCheck().mid(notices_before);
	Line(QStringLiteral("notices on the first capture of a game with its sound: %1").arg(new_notices.size()));
	Check(new_notices.size() == 1 && new_notices.value(0).contains(QStringLiteral("Include the window's sound")) &&
		      window.settings().window_sound_notice_shown,
	      "the first capture of a game with its sound shows the window sound notice exactly once, and its flag is set");

	// --- The game ends: the message page waits for it again
	EndGame(&process);
	const bool waiting = WaitForMessage(window, QStringLiteral("Waiting for YAVCU game target."), 5000);
	Line(QStringLiteral("the game ended: page %1, message \"%2\"").arg(CurrentPage(window), MessageText(window)));
	Check(waiting, "with the game ended the message page says \"Waiting for YAVCU game target.\" within 5 s");

	// A new dialog opens on the Game page with the saved window (not open) chosen.
	{
		CaptureSourceDialog *again = window.captureSourceDialogForCheck();
		again->show();
		RunFor(100);
		auto *list = again->findChild<QListWidget *>(QStringLiteral("gameWindowList"));
		auto *specific = again->findChild<QRadioButton *>(QStringLiteral("gameWindow"));
		Check(again->kind() == CaptureKind::Game && specific && specific->isChecked() && list && list->isEnabled() &&
			      list->currentRow() == 0 && list->currentItem() && list->currentItem()->text() == kGameRow + QStringLiteral(" (not open)"),
		      "a new dialog opens on the Game page, mode \"A specific window\", with the saved game that is not open as the chosen first row");
	}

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
	Check(pattern && window.settings().capture_kind == CaptureKind::Card && engine.captureName() == "YAVCU test pattern" &&
		      engine.gameWaitingText().empty(),
	      "back on the test pattern: the capture field reads \"YAVCU test pattern, 360p 30\", the kind is capture card again and no game "
	      "state is left");
	delete window.captureSourceDialogForCheck(); // makes a new dialog and deletes the one before; this one goes too
	window.clearMessagesForCheck();
}

} // namespace uicheck
