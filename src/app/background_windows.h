// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QStringList>

class QWidget;

// The checks that build.bat runs stay in the background (the ui, plugin and filter checks; not the live and first-run checks,
// not the viewer). While one exists, every top-level window of the program (the main window, the preview, the filter windows,
// dialogs, message boxes, the properties panel's pickers, menus and tooltips) is made one that Windows never activates, as it is
// shown: Qt::WindowDoesNotAcceptFocus on its native window (Qt then shows it without activation and refuses requestActivate(),
// which would call SetForegroundWindow) and the WS_EX_NOACTIVATE style (a click does not activate it, and Windows does not pick it
// when the foreground window closes or is minimized). Every move, size or show of such a window is also made with SWP_NOACTIVATE.
// A click of the owner's mouse on such a window is not passed on (WM_MOUSEACTIVATE answers MA_NOACTIVATE, the button messages
// are taken). It also tells where each fullscreen window went (check::Line) and counts what could still activate a window.
class BackgroundWindows : public QObject, public QAbstractNativeEventFilter {
public:
	BackgroundWindows();
	~BackgroundWindows() override;
	BackgroundWindows(const BackgroundWindows &) = delete;
	BackgroundWindows &operator=(const BackgroundWindows &) = delete;

	// The check's information line: how many windows were made non-activating, how many activations Windows still reported to
	// them inside the program (WM_ACTIVATE, which happens without the keyboard focus too), and the popups shown while no window
	// of the program had Qt's focus (Qt calls SetForegroundWindow for such a popup; none is expected).
	QString summary() const;
	static BackgroundWindows *current(); // the one that exists, or null

	bool nativeEventFilter(const QByteArray &type, void *message, qintptr *result) override;

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void makeBackground(QWidget *window);

	int windows_ = 0;
	int activations_ = 0;
	int clicks_ = 0;
	QStringList popups_;
};

// "\\.\DISPLAY1 (not the primary)": the display a native window is on (the nearest one).
QString DisplayOfWindow(void *hwnd);
