// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check_sections.h"
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QScreen>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#include <algorithm>
#include <functional>
#include "app/check_harness.h"
#include "core/geometry.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RectText;
using check::RunFor;

namespace uicheck {

QString FocusName(const QWidget &window)
{
	const QWidget *focus = window.focusWidget();
	if (!focus)
		return QStringLiteral("(none)");
	return focus->objectName().isEmpty() ? QString::fromLatin1(focus->metaObject()->className()) : focus->objectName();
}

namespace {

// Delivers one key as QApplication delivers a key from the keyboard: to the open popup menu if there
// is one, else to the window's focus widget; first the ShortcutOverride event (QMenuBar's filter on
// the window learns from it that Alt alone was pressed), then the press, then the release. Through
// QCoreApplication::sendEvent, so the window does not need to be the foreground window and the
// check takes no keyboard focus. Unhandled key events travel up to the window, where the menu bar
// filters them, as they do from the keyboard.
void SendKey(QWidget &window, Qt::Key key, Qt::KeyboardModifiers press_modifiers = Qt::NoModifier,
	     Qt::KeyboardModifiers release_modifiers = Qt::NoModifier)
{
	auto target = [&window]() -> QWidget * {
		if (QWidget *popup = QApplication::activePopupWidget())
			return popup;
		return window.focusWidget() ? window.focusWidget() : &window;
	};
	QKeyEvent shortcut_override(QEvent::ShortcutOverride, key, press_modifiers);
	QCoreApplication::sendEvent(target(), &shortcut_override);
	QKeyEvent press(QEvent::KeyPress, key, press_modifiers);
	QCoreApplication::sendEvent(target(), &press);
	QKeyEvent release(QEvent::KeyRelease, key, release_modifiers);
	QCoreApplication::sendEvent(target(), &release);
}

// Alt pressed and released alone: the menu bar's keyboard mode (Windows sets the Alt modifier on the
// press, not on the release).
void PressAlt(QWidget &window)
{
	SendKey(window, Qt::Key_Alt, Qt::AltModifier, Qt::NoModifier);
}

QString ActiveActionName(QMenuBar *bar)
{
	QAction *active = bar ? bar->activeAction() : nullptr;
	return active ? active->text().remove(QLatin1Char('&')) : QStringLiteral("(none)");
}

// What View > Zoom percent should show for the current picture, from the screen's available area
// and the window's minimum size, as the window sizes itself: the window grows or shrinks by the
// difference between the zoomed picture and the picture area now.
QString ExpectedZoomText(MainWindow &window, int percent)
{
	const QSize source = window.sourceSize();
	const Size zoomed = ZoomedSize(source.width(), source.height(), percent);
	const qreal ratio = window.devicePixelRatioF();
	const QSize target(qRound(zoomed.w / ratio), qRound(zoomed.h / ratio));
	const QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
	const QSize wanted = window.size() + (target - (stack ? stack->size() : QSize()));
	const QMargins frame = window.windowHandle() ? window.windowHandle()->frameMargins() : QMargins();
	const QSize room = window.screen() ? window.screen()->availableGeometry().size().shrunkBy(frame) : QSize();
	if (wanted.width() > room.width() || wanted.height() > room.height())
		return QStringLiteral("Zoom %1 % does not fit this screen; the window is as large as the screen allows.")
			.arg(percent);
	if (wanted.width() < window.minimumWidth() || wanted.height() < window.minimumHeight())
		return QStringLiteral("Zoom %1 % is smaller than the window can be; the window is as small as it can be.")
			.arg(percent);
	return QStringLiteral("Zoom %1 %").arg(percent);
}

// From the message page: Alt, a restart whose picture arrives while the menu bar is in keyboard
// mode, then `leave` (Escape, or a menu item chosen). Returns the line's text; *ok is the outcome.
QString MenuThenPicture(Engine &engine, MainWindow &window, const QString &how, const std::function<void()> &leave,
			bool *ok)
{
	auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
	QWidget *picture = window.findChild<QWidget *>(QStringLiteral("capturePicture"));
	// Start on the message page, with the focus on the message.
	window.restartCaptureForCheck();
	RunFor(100);
	engine.clearCapture();
	RunFor(3500);
	const QString page_before = stack && stack->currentWidget() ? stack->currentWidget()->objectName() : QString();
	const QString focus_before = FocusName(window);

	PressAlt(window);
	RunFor(50);
	const bool keyboard_mode = window.focusWidget() == window.menuBar() && window.menuBar()->activeAction();
	const QString active_after_alt = ActiveActionName(window.menuBar());
	window.restartCaptureForCheck(); // the picture arrives while the menu bar is in keyboard mode
	RunFor(2000);
	const QString page_in_menu = stack && stack->currentWidget() ? stack->currentWidget()->objectName() : QString();
	const QString focus_in_menu = FocusName(window);
	const bool held = window.focusWidget() == window.menuBar();

	leave();
	RunFor(400); // past one poll of the window (every 250 ms)
	const QString focus_after = FocusName(window);
	const QString active_after = ActiveActionName(window.menuBar());
	*ok = keyboard_mode && held && page_in_menu == QStringLiteral("capturePicture") && picture &&
	      window.focusWidget() == picture && !window.menuBar()->activeAction() && !QApplication::activePopupWidget();
	return QStringLiteral("menu by keyboard, then %1: page %2, focus %3; after Alt: keyboard mode %4 (active %5); "
			      "page %6, focus %7; after leaving the menu: focus %8, active action %9")
		.arg(how, page_before, focus_before, check::YesNo(keyboard_mode), active_after_alt, page_in_menu,
		     focus_in_menu, focus_after, active_after);
}

} // namespace

void CheckMenuKeyboardFocus(Engine &engine, MainWindow &window)
{
	// Escape leaves the menu bar's keyboard mode.
	bool escape_ok = false;
	Line(MenuThenPicture(engine, window, QStringLiteral("Escape"), [&window] { SendKey(window, Qt::Key_Escape); },
			     &escape_ok));
	Check(escape_ok, "after Alt, a page switch to the picture and Escape, the picture widget has the keyboard focus "
			 "and the menu bar has no active action");

	// A menu item chosen while the menu bar is in keyboard mode: Video > Keep Aspect Ratio, twice, so the
	// setting ends unchanged. Opening the menu by keyboard (Right, Down) cannot be part of the
	// check: a Qt popup menu takes the foreground (tried: the foreground watch caught the popup, and
	// GetForegroundWindow() was the popup's window 100 ms after Down). So the item's action is
	// triggered as the chosen item triggers it, the menu is still in use afterwards (the focus move
	// stays held), and the menu is then left with Escape.
	QAction *aspect = window.findChild<QAction *>(QStringLiteral("keepAspect"));
	const bool keep_before = window.settings().keep_aspect;
	bool toggled = false, held_after_item = false;
	QString focus_after_item, active_after_item;
	auto choose_then_leave = [&] {
		if (aspect)
			aspect->trigger();
		toggled = window.settings().keep_aspect != keep_before;
		if (aspect)
			aspect->trigger();
		RunFor(400); // past one poll: the menu is still in use, so the focus stays on the menu bar
		focus_after_item = FocusName(window);
		active_after_item = ActiveActionName(window.menuBar());
		held_after_item = window.focusWidget() == window.menuBar() && window.menuBar()->activeAction();
		SendKey(window, Qt::Key_Escape);
	};
	bool item_ok = false;
	const QString item_line = MenuThenPicture(engine, window, QStringLiteral("Video > Keep Aspect Ratio twice and Escape"),
						  choose_then_leave, &item_ok);
	const bool restored = window.settings().keep_aspect == keep_before;
	Line(item_line + QStringLiteral("; after the item: focus %1, active action %2, setting changed by the first %3, "
					"unchanged after the second %4")
				 .arg(focus_after_item, active_after_item, check::YesNo(toggled), check::YesNo(restored)));
	Check(aspect && toggled && restored, "Video > Keep Aspect Ratio chosen twice from the menu leaves the setting unchanged");
	Check(held_after_item, "while the menu bar is still in keyboard mode after a menu item, the focus move stays held");
	Check(item_ok, "after Alt, a page switch to the picture, a menu item and Escape, the picture widget has the keyboard "
		       "focus and the menu bar has no active action");

	// Back to the "No picture from ..." message, where the steps after this one start.
	window.restartCaptureForCheck();
	RunFor(100);
	engine.clearCapture();
	RunFor(3500);
}

void CheckWindowBehaviour(Engine &engine, MainWindow &window, QLabel *message, double rate)
{
	auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
	auto current_page = [stack] {
		return stack && stack->currentWidget() ? stack->currentWidget()->objectName() : QStringLiteral("(none)");
	};

	// A restart whose new capture delivers nothing must end on the "No picture" message, although
	// frames of the old capture were still presented just after the restart.
	window.clearMessagesForCheck();
	// The picture is shown here, not the message: the program writes "Starting the capture..." only when the
	// message page is the current one (see startCapture). The label holds a marker, so that a text the program
	// wrote would show.
	if (message)
		message->setText(QStringLiteral("(before the restart)"));
	const QString page_before_restart = current_page();
	window.restartCaptureForCheck();
	const QString starting_text = message ? message->text() : QString();
	Line(QStringLiteral("page %1 before the restart, %2 right after; message label right after the restart: \"%3\"")
		     .arg(page_before_restart, current_page(), starting_text));
	Check(page_before_restart == QStringLiteral("capturePicture") && current_page() == QStringLiteral("capturePicture") &&
		      starting_text == QStringLiteral("(before the restart)"),
	      "a restart while the picture is shown keeps the picture page and writes no starting message (that message is for the message page)");
	RunFor(100);
	engine.clearCapture(); // the new capture is gone: no frame can come
	RunFor(3500);
	const QString dead_page = current_page();
	const QString dead_text = message ? message->text() : QString();
	// The text the program builds for the device the check runs on (the test pattern).
	const QString expected_dead_text =
		QStringLiteral("No picture from YAVCU test pattern.\n"
			       "The device may be missing, in use by another program (such as OBS), "
			       "or have no signal.\nChoose File > Capture Source to try again.");
	const bool dead_shown = message && message->isVisible() && message->text() == expected_dead_text;
	Line(QStringLiteral("restart without frames: current page %1, message \"%2\", label visible with the expected text %3")
		     .arg(dead_page, QString(dead_text).replace(QLatin1Char('\n'), QLatin1Char(' ')),
			  dead_shown ? QStringLiteral("yes") : QStringLiteral("no")));
	Check(dead_page == QStringLiteral("captureMessage") && dead_text.startsWith(QStringLiteral("No picture from")),
	      "a restart that delivers no frame shows \"No picture from ...\"");
	Check(dead_shown, "the message label is visible and shows \"No picture from YAVCU test pattern.\" with the "
			  "usual explanation");
	Line(QStringLiteral("focus on the message page: %1").arg(FocusName(window)));
	Check(message && window.focusWidget() == message,
	      "the message label has the keyboard focus while the message page is shown");
	// Zoom without a picture says why it does nothing.
	if (QAction *zoom50 = window.findChild<QAction *>(QStringLiteral("zoom50"))) {
		window.clearMessagesForCheck();
		zoom50->trigger();
		Line(QStringLiteral("zoom without a picture: %1").arg(window.messagesForCheck().join(" | ")));
		Check(window.messagesForCheck() == QStringList({QStringLiteral("Zoom needs a picture first")}),
		      "Zoom without a picture shows the message \"Zoom needs a picture first\"");
	} else {
		Check(false, "View > Zoom 50 % exists");
	}

	// The menu bar holding the focus without an active entry is not the menu in use (it is what is left
	// when the keyboard mode ends while the widget that had the focus is hidden): a new message takes
	// the focus at once.
	{
		window.menuBar()->setFocus();
		const bool menu_focused = window.focusWidget() == window.menuBar() && !window.menuBar()->activeAction();
		window.restartCaptureForCheck();
		const QString menu_start_text = message ? message->text() : QString();
		Line(QStringLiteral("message label right after the restart with the menu bar focused: \"%1\"").arg(menu_start_text));
		Check(menu_start_text == QStringLiteral("Starting the capture..."),
		      "a restart with the menu bar focused shows \"Starting the capture...\" at once");
		RunFor(100);
		engine.clearCapture();
		RunFor(300);
		const QString focus_after = FocusName(window);
		const bool moved = message && window.focusWidget() == message;
		RunFor(3200); // the "No picture from ..." message again
		Line(QStringLiteral("focus while the menu bar has it without an active entry: %1 after a new message; page then %2")
			     .arg(focus_after, current_page()));
		Check(menu_focused && moved,
		      "a new message takes the focus from a menu bar that has it without an active entry");
	}

	// The menu used by keyboard while the page switches: Alt, the picture arrives, then Escape (or a
	// menu item is chosen). The focus must reach the picture once the menu is left.
	CheckMenuKeyboardFocus(engine, window);

	// A device change that is tried again on the same dead device: the same failure text is the
	// result again, and it must be shown again. No device change may be shown on the status bar.
	window.clearMessagesForCheck();
	window.restartAsDeviceChangeForCheck();
	const QString retry_start_text = message ? message->text() : QString();
	Line(QStringLiteral("message label right after the retry of the dead device: \"%1\"").arg(retry_start_text));
	Check(retry_start_text == QStringLiteral("Starting the capture..."),
	      "a retry of the dead device shows \"Starting the capture...\" at once");
	RunFor(100);
	engine.clearCapture();
	RunFor(3500);
	const QString retry_page = current_page();
	const QString retry_text = message ? message->text() : QString();
	Line(QStringLiteral("device change retried without frames: current page %1, status bar messages: %2")
		     .arg(retry_page, QString(window.messagesForCheck().join(" | ")).replace(QLatin1Char('\n'), QLatin1Char(' '))));
	Check(retry_page == QStringLiteral("captureMessage") && retry_text == dead_text &&
		      window.messagesForCheck().isEmpty(),
	      "a device change retried on a dead device shows the same \"No picture from ...\" message again on the "
	      "message page, and shows no device change on the status bar");

	// Restarting again brings the picture back, from frames of the new capture.
	window.clearMessagesForCheck();
	const quint64 presented_before_restart = window.stats().presented;
	window.restartCaptureForCheck();
	const QString second_start_text = message ? message->text() : QString();
	Line(QStringLiteral("message label right after the restart that brings the picture back: \"%1\"").arg(second_start_text));
	Check(second_start_text == QStringLiteral("Starting the capture..."),
	      "a restart from the message page that brings the picture back shows \"Starting the capture...\" at once");
	RunFor(2000);
	const quint64 after_restart = window.stats().presented - presented_before_restart;
	const QString live_page = current_page();
	const QString capture_field = window.statusTexts().value(0);
	Line(QStringLiteral("restart with frames: %1 presented in 2 seconds, current page %2, capture field \"%3\", "
			    "status bar messages: %4")
		     .arg(after_restart)
		     .arg(live_page, capture_field, window.messagesForCheck().join(" | ")));
	Check(live_page == QStringLiteral("capturePicture"), "the picture page is current after the second restart");
	Line(QStringLiteral("focus on the picture page: %1").arg(FocusName(window)));
	Check(window.focusWidget() && window.focusWidget()->objectName() == QStringLiteral("capturePicture"),
	      "the picture widget has the keyboard focus once the picture page is back");
	Check((double)after_restart >= rate * 2 * 0.5, "frames were presented after the second restart");
	Check(capture_field == QStringLiteral("YAVCU test pattern, 360p 30"),
	      "the capture field reads \"YAVCU test pattern, 360p 30\" after the second restart");
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Picture shown")}),
	      "a restart from the message shows the message \"Picture shown\" (\"Starting the capture...\" is on the "
	      "message page only)");
	Check(window.messagesForCheck().filter(QStringLiteral("Capture device changed")).isEmpty(),
	      "a plain restart after a failed device change shows no device change");

	// A device change is shown on the status bar when the new capture's first frames flow, with the real size.
	const QString changed = QStringLiteral("Capture device changed to YAVCU test pattern, 640x360 at 30 fps");
	window.clearMessagesForCheck();
	window.restartAsDeviceChangeForCheck();
	RunFor(2000);
	Line(QStringLiteral("device change from the picture: current page %1, status bar messages: %2")
		     .arg(current_page(), window.messagesForCheck().join(" | ")));
	Check(current_page() == QStringLiteral("capturePicture") && window.messagesForCheck() == QStringList({changed}),
	      QStringLiteral("a device change from the picture shows only the message \"%1\"").arg(changed));

	// From the message page: the change, and no "Picture shown".
	window.restartCaptureForCheck();
	RunFor(100);
	engine.clearCapture();
	RunFor(3500);
	window.clearMessagesForCheck();
	window.restartAsDeviceChangeForCheck();
	const QString change_start_text = message ? message->text() : QString();
	Line(QStringLiteral("message label right after the device change from the message: \"%1\"").arg(change_start_text));
	Check(change_start_text == QStringLiteral("Starting the capture..."),
	      "a device change from the message page shows \"Starting the capture...\" at once");
	RunFor(2000);
	Line(QStringLiteral("device change from the message: current page %1, status bar messages: %2")
		     .arg(current_page(), window.messagesForCheck().join(" | ")));
	Check(current_page() == QStringLiteral("capturePicture") &&
		      window.messagesForCheck() == QStringList({changed}),
	      QStringLiteral("a device change from the message shows only the message \"%1\" and not \"Picture shown\"")
		      .arg(changed));
	Check(window.statusTexts().value(0) == QStringLiteral("YAVCU test pattern, 360p 30"),
	      "the capture field reads \"YAVCU test pattern, 360p 30\" after the device change");

	// The capture field while a capture starts: "starting" at once, the mode once frames flow, and
	// never "no signal" in between.
	{
		const QString flowing_field = QStringLiteral("YAVCU test pattern, 360p 30");
		window.restartCaptureForCheck();
		const QString first_field = window.statusTexts().value(0);
		QStringList seen = {first_field};
		qint64 flowing_ms = -1;
		QElapsedTimer since;
		since.start();
		while (since.elapsed() < 3000) {
			RunFor(20);
			const QString field = window.statusTexts().value(0);
			if (field != seen.last())
				seen << field;
			if (field == flowing_field && seen.size() > 1) {
				flowing_ms = since.elapsed();
				break;
			}
		}
		Line(QStringLiteral("capture field after a restart: %1 (the mode after %2 ms)")
			     .arg(seen.join(QStringLiteral(" -> ")))
			     .arg(flowing_ms));
		Check(first_field == QStringLiteral("YAVCU test pattern, starting"),
		      "directly after a restart the capture field reads \"YAVCU test pattern, starting\"");
		Check(flowing_ms >= 0, "the capture field reads \"YAVCU test pattern, 360p 30\" once frames flow");
		Check(seen.filter(QStringLiteral("no signal")).isEmpty(),
		      "the capture field never reads \"no signal\" while the capture starts");
	}

	// Fullscreen and zoom say what they did, or why they did nothing.
	{
		QAction *fullscreen = window.findChild<QAction *>(QStringLiteral("fullscreen"));
		QAction *zoom50 = window.findChild<QAction *>(QStringLiteral("zoom50"));
		QAction *zoom100 = window.findChild<QAction *>(QStringLiteral("zoom100"));
		Check(fullscreen && zoom50 && zoom100, "View has Fullscreen, Zoom 50 % and Zoom 100 %");
		QWidget *picture = window.findChild<QWidget *>(QStringLiteral("capturePicture"));
		if (fullscreen && zoom50 && zoom100 && picture) {
			const WId picture_id = picture->winId();
			RunFor(300);
			window.clearMessagesForCheck();
			zoom50->trigger();
			RunFor(300);
			const QRect frame_before = window.frameGeometry();
			fullscreen->trigger();
			RunFor(500);
			const bool was_fullscreen = window.isFullScreen();
			const QRect full_geometry = window.geometry();
			const QRect screen_geometry = window.screen() ? window.screen()->geometry() : QRect();
			// The back buffer follows every size change (the picture-size check of the default size,
			// again in fullscreen, after it and after a zoom).
			check::CheckPictureSize(window, QStringLiteral("in fullscreen: "));
			zoom50->trigger();
			fullscreen->trigger();
			RunFor(500);
			const QRect frame_after = window.frameGeometry();
			check::CheckPictureSize(window, QStringLiteral("after leaving fullscreen: "));
			zoom100->trigger();
			RunFor(300);
			check::CheckPictureSize(window, QStringLiteral("after Zoom 100 %: "));
			Line(QStringLiteral("fullscreen and zoom messages: %1").arg(window.messagesForCheck().join(" | ")));
			Check(window.messagesForCheck() == QStringList({QStringLiteral("Zoom 50 %"),
							      QStringLiteral("Fullscreen on. Escape leaves fullscreen."),
							      QStringLiteral("Zoom is not available in fullscreen"),
							      QStringLiteral("Fullscreen off."), QStringLiteral("Zoom 100 %")}),
			      "Zoom, Fullscreen on, Zoom in fullscreen and Fullscreen off each show their message");
			Check(was_fullscreen && !window.isFullScreen(), "the window entered fullscreen and left it again");
			Line(QStringLiteral("fullscreen: window %1 on a screen of %2; frame %3 before, %4 after leaving")
				     .arg(RectText(full_geometry), RectText(screen_geometry), RectText(frame_before),
					  RectText(frame_after)));
			Check(screen_geometry.isValid() && full_geometry == screen_geometry,
			      "in fullscreen the window's geometry equals its screen's geometry");
			Check(frame_after == frame_before, "after leaving fullscreen the frame is back where it was");

			// A maximized window: zoom says why it does nothing, and fullscreen returns to maximized.
			// A visible window is maximized with SW_MAXIMIZE, which activates it, and so is a window
			// that leaves fullscreen for maximized. The check must not take the keyboard focus, so it
			// makes those two changes while its window is hidden, where Qt only records the state: the
			// first is shown again (Qt shows it maximized without activating it); for the second the
			// check reads the state the window chose when leaving fullscreen. That Qt then shows that
			// state on the screen is not checked here.
			window.clearMessagesForCheck();
			window.hide();
			window.setWindowState(Qt::WindowMaximized);
			window.show();
			RunFor(500);
			const bool maximized = window.isMaximized();
			zoom50->trigger();
			fullscreen->trigger();
			RunFor(500);
			const bool maximized_fullscreen = window.isFullScreen();
			window.hide();
			fullscreen->trigger();
			const bool maximized_again = window.isMaximized() && !window.isFullScreen(); // the state the window chose
			window.setWindowState(Qt::WindowNoState);
			window.show();
			RunFor(500);
			Line(QStringLiteral("maximized: %1, fullscreen from maximized: %2, maximized again after: %3; "
					    "messages: %4")
				     .arg(check::YesNo(maximized), check::YesNo(maximized_fullscreen),
					  check::YesNo(maximized_again), window.messagesForCheck().join(" | ")));
			Check(window.messagesForCheck().value(0) == QStringLiteral("Zoom is not available while the window is maximized"),
			      "zoom on a maximized window shows the message \"Zoom is not available while the window is maximized\"");
			Check(maximized && maximized_fullscreen && maximized_again,
			      "a maximized window that goes fullscreen is maximized again when it leaves fullscreen");

			// A picture larger than the screen allows at 100 %.
			engine.setTestPattern(1920, 1080, 30);
			for (int i = 0; i < 30 && window.sourceSize() != QSize(1920, 1080); ++i)
				RunFor(100);
			window.clearMessagesForCheck();
			const QString expected100 = ExpectedZoomText(window, 100);
			zoom100->trigger();
			RunFor(400);
			const QString expected50 = ExpectedZoomText(window, 50);
			zoom50->trigger();
			RunFor(400);
			const QRect available = window.screen() ? window.screen()->availableGeometry() : QRect();
			Line(QStringLiteral("zoom with a 1920x1080 picture on a screen with %1 available: %2 (expected: %3 | %4)")
				     .arg(RectText(available), window.messagesForCheck().join(" | "), expected100, expected50));
			Check(window.sourceSize() == QSize(1920, 1080) && window.messagesForCheck() == QStringList({expected100, expected50}),
			      "Zoom 100 % and Zoom 50 % of a 1920x1080 picture say whether it fits the screen's available area");
			window.restartCaptureForCheck(); // back to the 640x360 pattern
			RunFor(1500);

			const quint64 presented_before = window.stats().presented;
			RunFor(1000);
			const quint64 presented_after = window.stats().presented - presented_before;
			Line(QStringLiteral("picture window handle the same throughout: %1; %2 frames presented in the "
					    "second after")
				     .arg(check::YesNo(picture->winId() == picture_id))
				     .arg(presented_after));
			Check(picture->winId() == picture_id && presented_after >= 20,
			      "the picture keeps its window handle through fullscreen, maximize and zoom, and frames "
			      "still flow");
		}
	}
}

void CheckCaptureSourceEntry(MainWindow &window, bool live)
{
	QAction *source_action = window.findChild<QAction *>(QStringLiteral("captureSource"));
	QAction *first_menu = window.menuBar()->actions().value(0);
	QMenu *file_menu = first_menu ? first_menu->menu() : nullptr;
	Check(source_action && source_action->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_D) &&
		      window.actions().contains(source_action) && file_menu && !file_menu->actions().isEmpty() &&
		      file_menu->actions().first() == source_action,
	      "File > Capture Source is the first File entry, with the shortcut Ctrl+D, also in fullscreen");
	Check(source_action && source_action->text() == QStringLiteral("Capture &Source...") &&
		      !window.findChild<QAction *>(QStringLiteral("captureDevice")),
	      "the entry is titled \"Capture &Source...\" and there is no File > Capture Device entry any more");
	if (source_action && !live) {
		// In test-pattern mode the entry must not open the dialog (or touch a device).
		bool dialog_opened = false;
		QTimer::singleShot(500, &window, [&dialog_opened] {
			if (QWidget *modal = QApplication::activeModalWidget()) {
				dialog_opened = true;
				modal->close();
			}
		});
		source_action->trigger();
		RunFor(700);
		Check(!dialog_opened && window.settings().device_id == QStringLiteral("test"),
		      "File > Capture Source does nothing in test-pattern mode");
	}
}

// The size of the window's frame at the default size on the given screen: the rule of
// MainWindow::applyDefaultGeometry for a window without the advanced status bar. A picture area of 1280x720,
// made smaller in its own aspect ratio so the whole window, with its frame and bars, stays within 90 % of the
// screen's available area.
static QSize ExpectedDefaultFrameSize(const MainWindow &window, const QScreen &screen)
{
	const QRect available = screen.availableGeometry();
	const QMargins frame = window.windowHandle() ? window.windowHandle()->frameMargins() : QMargins();
	const int frame_w = frame.left() + frame.right();
	const int frame_h = frame.top() + frame.bottom();
	const int bars_h = window.menuBar()->sizeHint().height() +
			   (window.settings().show_status_bar ? window.statusBar()->sizeHint().height() : 0);
	const double scale = std::min({1.0, (available.width() * 9 / 10 - frame_w) / 1280.0,
				       (available.height() * 9 / 10 - frame_h - bars_h) / 720.0});
	const QSize picture(std::max(160, (int)(1280.0 * scale)), std::max(90, (int)(720.0 * scale)));
	return QSize(picture.width() + frame_w, picture.height() + bars_h + frame_h);
}

void CheckOffScreenGeometry(Engine &engine, const Settings &settings, const QString &folder,
			    const QRect &default_frame)
{
	QWidget probe; // never shown: its frame is its geometry
	probe.setGeometry(-20000, -20000, 800, 600);
	Settings off_screen = settings;
	off_screen.window_geometry = probe.saveGeometry();
	MainWindow second(engine, off_screen, QString(), folder, true, true);
	second.show();
	RunFor(1000);
	const QScreen *screen = second.screen();
	const QRect available = screen ? screen->availableGeometry() : QRect();
	const QRect frame = second.frameGeometry();
	// The default size depends on the screen the window opened on, and the two check windows need not open on
	// the same one: the expectation is worked out for this window's own screen.
	const QSize expected = screen ? ExpectedDefaultFrameSize(second, *screen) : QSize();
	Line(QStringLiteral("saved geometry entirely off screen (frame %1): window frame %2, saved geometry applied %3, "
			    "expected default frame size %4x%5 on this screen (the first window's default frame was %6, "
			    "on its own screen), screen available %7")
		     .arg(RectText(probe.frameGeometry()), RectText(frame), check::YesNo(second.savedGeometryApplied()))
		     .arg(expected.width())
		     .arg(expected.height())
		     .arg(RectText(default_frame), RectText(available)));
	Check(available.isValid() && available.contains(frame) && frame.size() == expected && !second.savedGeometryApplied() &&
		      !second.settings().advanced_status_bar,
	      "a saved geometry entirely off screen gives a window inside its screen at the default size for that screen");
	second.close();
}

void CheckAdvancedBarDefaultSize(Engine &engine, const Settings &settings, const QString &folder)
{
	// No saved geometry and the bar on from the start: the window takes the default size, and the picture
	// area keeps its 16:9 shape because the bar's height at the picture's width (it wraps in a narrow
	// window) is counted, not the height of one row.
	Settings with_bar = settings;
	with_bar.window_geometry.clear();
	with_bar.advanced_status_bar = true;
	MainWindow third(engine, with_bar, QString(), folder, true, true);
	third.show();
	RunFor(1000);
	const QScreen *screen = third.screen();
	const QRect available = screen ? screen->availableGeometry() : QRect();
	const QRect frame = third.frameGeometry();
	const QWidget *stack = third.findChild<QWidget *>(QStringLiteral("pictureStack"));
	const QSize area = stack ? stack->size() : QSize();
	const int wanted_height = qRound(area.width() * 9.0 / 16.0);
	Line(QStringLiteral("default size with the advanced bar on: window frame %1, picture area %2x%3 (16:9 would be %4 high), "
			    "bar visible %5, screen available %6")
		     .arg(RectText(frame))
		     .arg(area.width())
		     .arg(area.height())
		     .arg(wanted_height)
		     .arg(check::YesNo(third.advancedStatusBarVisibleForCheck()), RectText(available)));
	Check(third.advancedStatusBarVisibleForCheck() && available.isValid() && available.contains(frame) &&
		      !third.savedGeometryApplied() && qAbs(area.height() - wanted_height) <= 2,
	      "with the advanced bar on from the start, the default window fits its screen and the picture area is 16:9");
	third.close();
}

} // namespace uicheck
