// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/background_windows.h"
#include <windows.h>
#include <QApplication>
#include <QEvent>
#include <QWindowStateChangeEvent>
#include <QGuiApplication>
#include <QSet>
#include <QWidget>
#include <QWindow>
#include "app/check_harness.h"

namespace {

QSet<quintptr> g_background; // the native windows made non-activating
BackgroundWindows *g_current = nullptr;

} // namespace

QString DisplayOfWindow(void *hwnd)
{
	MONITORINFOEXW info = {};
	info.cbSize = sizeof(info);
	const HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(hwnd), MONITOR_DEFAULTTONEAREST);
	if (!monitor || !GetMonitorInfoW(monitor, &info))
		return QStringLiteral("(unknown display)");
	return QStringLiteral("%1 (%2)").arg(QString::fromWCharArray(info.szDevice),
					    (info.dwFlags & MONITORINFOF_PRIMARY) ? QStringLiteral("the primary")
										    : QStringLiteral("not the primary"));
}

BackgroundWindows *BackgroundWindows::current()
{
	return g_current;
}

BackgroundWindows::BackgroundWindows()
{
	g_current = this;
	qApp->installEventFilter(this);
	qApp->installNativeEventFilter(this);
	// Windows that exist and are visible already (none, when it is made before the check's windows).
	for (QWidget *w : QApplication::topLevelWidgets())
		if (w->isVisible())
			makeBackground(w);
}

BackgroundWindows::~BackgroundWindows()
{
	qApp->removeNativeEventFilter(this);
	qApp->removeEventFilter(this);
	g_background.clear();
	g_current = nullptr;
}

void BackgroundWindows::makeBackground(QWidget *window)
{
	window->setAttribute(Qt::WA_ShowWithoutActivating);
	QWindow *handle = window->windowHandle();
	if (!handle)
		return;
	handle->setProperty("_q_showWithoutActivating", QVariant(true)); // what Qt reads when it shows the window
	const Qt::WindowType type = window->windowType();
	const bool popup = type == Qt::Popup || type == Qt::ToolTip;
	// Popups and tooltips are shown without activation by Qt already; their flags stay Qt's own (a menu keeps its keyboard).
	if (!popup && !(handle->flags() & Qt::WindowDoesNotAcceptFocus))
		handle->setFlags(handle->flags() | Qt::WindowDoesNotAcceptFocus); // no new native window: Qt changes the style
	const HWND hwnd = reinterpret_cast<HWND>(handle->winId());
	const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
	if (!(ex & WS_EX_NOACTIVATE))
		SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
	if (!g_background.contains((quintptr)hwnd)) {
		g_background.insert((quintptr)hwnd);
		++windows_;
	}
	// Qt calls SetForegroundWindow for a popup without a parent while no window of the program has its focus (QTBUG-44928),
	// which is always the case in a check: counted, so a check that opens one is seen.
	if (type == Qt::Popup && !QGuiApplication::focusWindow())
		popups_ << (window->objectName().isEmpty() ? QString::fromLatin1(window->metaObject()->className()) : window->objectName());
}

bool BackgroundWindows::eventFilter(QObject *watched, QEvent *event)
{
	// QEvent::Show reaches a window after its native window was made and before Windows is asked to show it.
	if (event->type() == QEvent::Show && watched->isWidgetType()) {
		QWidget *w = static_cast<QWidget *>(watched);
		if (w->isWindow())
			makeBackground(w);
	} else if (event->type() == QEvent::WindowStateChange && watched->isWidgetType()) {
		// Sent after the native window has changed: a window that went fullscreen is on its display now.
		QWidget *w = static_cast<QWidget *>(watched);
		const auto *change = static_cast<QWindowStateChangeEvent *>(event);
		if (w->isWindow() && w->isFullScreen() && !(change->oldState() & Qt::WindowFullScreen) && w->windowHandle())
			check::Line(QStringLiteral("fullscreen: \"%1\" went fullscreen on %2, %3")
					    .arg(w->windowTitle(), DisplayOfWindow(reinterpret_cast<void *>(w->windowHandle()->winId())),
						 check::RectText(w->geometry())));
	}
	return QObject::eventFilter(watched, event);
}

namespace {

// A mouse button message: one from the owner's own mouse (the checks drive their windows with Qt's events, never with
// Windows' input).
bool MouseButton(UINT message)
{
	return (message >= WM_LBUTTONDOWN && message <= WM_MBUTTONDBLCLK) ||
	       (message >= WM_XBUTTONDOWN && message <= WM_XBUTTONDBLCLK) ||
	       (message >= WM_NCLBUTTONDOWN && message <= WM_NCMBUTTONDBLCLK) ||
	       (message >= WM_NCXBUTTONDOWN && message <= WM_NCXBUTTONDBLCLK);
}

} // namespace

bool BackgroundWindows::nativeEventFilter(const QByteArray &, void *message, qintptr *result)
{
	MSG *msg = static_cast<MSG *>(message);
	if (!msg->hwnd)
		return false;
	const HWND root = GetAncestor(msg->hwnd, GA_ROOT);
	if (!g_background.contains((quintptr)root))
		return false;
	if (msg->message == WM_MOUSEACTIVATE) {
		if (result) // null for a message the event dispatcher filters (a posted one)
			*result = MA_NOACTIVATE; // a click on the window or on one of its child windows (the picture) does not activate it
		return true;
	}
	if (MouseButton(msg->message)) {
		// A click of the owner's on a check's window is not passed on: on the title bar Windows would start moving the window,
		// which activates it even with WS_EX_NOACTIVATE, and anywhere it would change what the check measures.
		++clicks_;
		if (result)
			*result = 0;
		return true;
	}
	if (msg->hwnd != root)
		return false;
	if (msg->message == WM_WINDOWPOSCHANGING) {
		// Whatever moves, sizes or shows the window (ShowWindow(SW_MAXIMIZE) included) does not activate it.
		reinterpret_cast<WINDOWPOS *>(msg->lParam)->flags |= SWP_NOACTIVATE;
	} else if (msg->message == WM_ACTIVATE && LOWORD(msg->wParam) != WA_INACTIVE) {
		++activations_;
	}
	return false;
}

QString BackgroundWindows::summary() const
{
	return QStringLiteral("background windows: %1 windows of the check made non-activating (Qt::WindowDoesNotAcceptFocus, "
			      "WS_EX_NOACTIVATE, shown without activation); activations Windows reported to them inside the program: %2; "
			      "popups shown while no window had Qt's focus: %3; clicks of the owner's mouse kept from them: %4")
		.arg(windows_)
		.arg(activations_)
		.arg(popups_.isEmpty() ? QStringLiteral("none") : popups_.join(QStringLiteral(", ")))
		.arg(clicks_);
}
