// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's part for plan 22: File > Capture Source > Game. The game that is captured is the check's own program
// (tests/game_capture_target.cpp, yavcu_game_target.exe: a Direct3D 11 window cleared to RGB(255, 128, 0)), started without
// activation and ended by the check; game capture is only ever used in window mode here, so no other program is hooked.
#include "app/ui_check_sections.h"
#include <windows.h>
#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <cstdlib>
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

	// The page.
	game_choice->setChecked(true);
	RunFor(100);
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

	const QStringList game_keys = AccessKeys(*dialog);
	Line(QStringLiteral("access keys with the game page: %1").arg(game_keys.join(QStringLiteral(", "))));
	Check(AllDifferent(game_keys) && game_keys.contains(QStringLiteral("g")) && game_keys.contains(QStringLiteral("f")) &&
		      game_keys.contains(QStringLiteral("i")) && game_keys.contains(QStringLiteral("a")),
	      "no two shown entries of the dialog share an access key with the game page shown (the four choices C, W, D, G; F, I, R, P, A, S)");
	// The other pages, with the four choices shown.
	for (QRadioButton *choice : {card_choice, window_choice, display_choice}) {
		choice->setChecked(true);
		RunFor(50);
		const QStringList keys = AccessKeys(*dialog);
		Check(AllDifferent(keys) && keys.contains(QStringLiteral("g")), QStringLiteral("access keys are different on the %1 page too, with G among them")
										.arg(choice->objectName().left(choice->objectName().size() - 6)));
	}
	game_choice->setChecked(true);
	RunFor(50);

	// Tab order: the four choices, then the page's controls; the real Tab skips what is disabled and the radio that is not chosen.
	Check(ChainFrom(card_choice, {card_choice, window_choice, display_choice, game_choice, device}) ==
		      QList<QWidget *>({card_choice, window_choice, display_choice, game_choice, device}),
	      "the tab order is the four choices, then the controls of the page");
	Check(ChainFrom(game_any, {game_any, game_window, game_list, game_refresh, game_cursor, game_anticheat, game_sound, ok, cancel}) ==
		      QList<QWidget *>({game_any, game_window, game_list, game_refresh, game_cursor, game_anticheat, game_sound, ok, cancel}),
	      "the game page's tab order is the two modes, the list, Refresh, the three ticks, OK and Cancel");
	// The dialog of a check is shown without activation, so the radio buttons' own Tab and arrow handling (which follows the active
	// window) is not what this walk sees: it may stop on the other mode's button. The list and the other controls are what it is
	// about, the mode buttons are left out of it.
	game_any->setFocus();
	QList<QWidget *> walked;
	for (int i = 0; i < 6; ++i) {
		PressKey(dialog->focusWidget() ? dialog->focusWidget() : dialog, Qt::Key_Tab);
		if (dialog->focusWidget() != game_window && dialog->focusWidget() != game_any)
			walked << dialog->focusWidget();
	}
	{
		QStringList names;
		for (QWidget *w : walked)
			names << (w ? w->objectName() : QStringLiteral("(none)"));
		Line(QStringLiteral("Tab from Any fullscreen game reached: %1").arg(names.join(QStringLiteral(", "))));
	}
	Check(walked == QList<QWidget *>({game_refresh, game_cursor, game_anticheat, game_sound, ok}),
	      "Tab on the game page with Any chosen goes Refresh, the pointer tick, the anti-cheat tick, the sound tick, then OK (the disabled "
	      "list is skipped)");

	// Choosing the modes (by their buttons; the arrow keys between radio buttons follow the active window, which a check's dialog is not).
	game_window->click();
	RunFor(50);
	Check(game_window->isChecked() && game_list->isEnabled(), "choosing \"A specific window\" enables the window list");
	Check(game_list->accessibleDescription().isEmpty() == (game_list->count() > 0),
	      "the enabled window list has no description unless it lists no window");
	game_window->setFocus();
	walked.clear();
	for (int i = 0; i < 3; ++i) {
		PressKey(dialog->focusWidget() ? dialog->focusWidget() : dialog, Qt::Key_Tab);
		walked << dialog->focusWidget();
	}
	Check(walked == QList<QWidget *>({game_list, game_refresh, game_cursor}),
	      "Tab with \"A specific window\" chosen goes the window list, Refresh, the pointer tick");
	Check(ok->isEnabled() == (game_list->currentRow() >= 0), "with a specific window OK is enabled when a row is chosen");
	game_any->click();
	RunFor(50);
	Check(game_any->isChecked() && !game_list->isEnabled() && ok->isEnabled(),
	      "choosing Any fullscreen game again disables the list, and OK is enabled");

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
		if (row >= 0)
			list->setCurrentRow(row);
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
	int sound_notices = 0;
	for (const QString &notice : window.noticesForCheck())
		sound_notices += notice.contains(QStringLiteral("Include the window's sound")) ? 1 : 0;
	Check(sound_notices <= 1 && window.settings().window_sound_notice_shown && window.noticesForCheck().size() - notices_before <= 1,
	      "the window sound notice is recorded once in all (shared with window capture) and its flag is set");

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
