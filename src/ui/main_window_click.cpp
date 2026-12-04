// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: clicks on the picture with Always on Top (2026-12-03). The owner's report: with the window on top of a game and the
// game focused, a click meant for the game went to this window, which took the focus (the game keeps the mouse but leaves the
// pointer free under this window). While another program has the focus, a click on the picture now passes through to that
// program's window under it, or is dropped where that window is not under it; the title bar, the menus and the status bar take
// clicks as before. See core/picture_click.h.
#include "ui/main_window.h"
#include <windows.h>
#include <dwmapi.h>
#include <QEvent>
#include <QHideEvent>
#include <QShowEvent>
#include <QMessageBox>
#include <QTimer>
#include "ui/video_widget.h"

using namespace yavcu;

namespace {

// How often the pointer is read while the watch runs: a pass-through window gets no mouse messages, so leaving the picture (for
// the title bar, say) is seen only this way.
constexpr int kClickWatchMs = 15;

DWORD ProgramOf(HWND hwnd)
{
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	return pid;
}

// The window a click at `pt` reaches when `top` lets it through: the first window below `top` in the Z order that is shown, not
// cloaked (a suspended store app, a window on another virtual desktop), not itself click-through and holds the point.
HWND WindowBelowAt(HWND top, POINT pt)
{
	for (HWND w = GetWindow(top, GW_HWNDNEXT); w; w = GetWindow(w, GW_HWNDNEXT)) {
		if (!IsWindowVisible(w) || IsIconic(w))
			continue;
		BOOL cloaked = FALSE;
		if (SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
			continue;
		const LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
		if ((ex & WS_EX_LAYERED) && (ex & WS_EX_TRANSPARENT))
			continue;
		RECT r = {};
		if (GetWindowRect(w, &r) && PtInRect(&r, pt))
			return w;
	}
	return nullptr;
}

} // namespace

void MainWindow::setUpPictureClicks()
{
	click_timer_ = new QTimer(this);
	click_timer_->setInterval(kClickWatchMs);
	connect(click_timer_, &QTimer::timeout, this, [this] {
		POINT pt = {};
		if (GetCursorPos(&pt))
			evaluatePictureClick(pt.x, pt.y);
	});
	// A click that comes before the timer has read the pointer there (the pointer was still): dropped, the focus stays.
	video_->setClickFilter([this] { return pictureDropsClick(); });
	// The pointer over the picture: the answer at once, not at the next reading. A check's window ignores the owner's pointer.
	connect(video_, &VideoWidget::pointerOver, this, [this] {
		POINT pt = {};
		if (click_timer_->isActive() && GetCursorPos(&pt))
			evaluatePictureClick(pt.x, pt.y);
	});
}

void MainWindow::changeEvent(QEvent *event)
{
	QMainWindow::changeEvent(event);
	if (event->type() == QEvent::ActivationChange || event->type() == QEvent::WindowStateChange)
		updateClickWatch();
}

void MainWindow::showEvent(QShowEvent *event)
{
	QMainWindow::showEvent(event);
	updateClickWatch(); // a window shown without being activated (Always on Top from the settings) watches from now
}

void MainWindow::hideEvent(QHideEvent *event)
{
	QMainWindow::hideEvent(event);
	updateClickWatch();
}

void MainWindow::updateClickWatch()
{
	if (!click_timer_)
		return; // before setUpPictureClicks
	click_watch_wanted_ = settings_.always_on_top && isVisible() && !isMinimized() && !isActiveWindow() && !closing_;
	if (click_watch_wanted_ && !checks_only_) {
		if (!click_timer_->isActive())
			click_timer_->start();
		POINT pt = {};
		if (GetCursorPos(&pt))
			evaluatePictureClick(pt.x, pt.y);
		return;
	}
	click_timer_->stop();
	if (!click_watch_wanted_)
		applyPictureClick(PictureClick::Normal);
}

void MainWindow::evaluatePictureClickForCheck(const QPoint &screen_pixel)
{
	evaluatePictureClick(screen_pixel.x(), screen_pixel.y());
}

void MainWindow::evaluatePictureClick(int screen_x, int screen_y)
{
	const HWND top = reinterpret_cast<HWND>(winId());
	const HWND picture = reinterpret_cast<HWND>(video_->winId());
	const HWND focused = focused_for_check_ ? static_cast<HWND>(focused_for_check_) : GetForegroundWindow();
	// A check's stand-in may count as another program's (no window belongs to process 0).
	const DWORD own = focused_for_check_ && focused_other_for_check_ ? 0 : GetCurrentProcessId();
	const POINT pt = {screen_x, screen_y};
	PictureClickSituation s;
	s.always_on_top = settings_.always_on_top && !closing_;
	s.other_program_focused = focused && ProgramOf(focused) != own;
	RECT area = {};
	// The picture page only: the message page (no picture) takes clicks as before.
	s.pointer_on_picture = isVisible() && !isMinimized() && IsWindowVisible(picture) && GetWindowRect(picture, &area) &&
			       PtInRect(&area, pt);
	if (s.always_on_top && s.other_program_focused && s.pointer_on_picture) {
		const HWND below = WindowBelowAt(top, pt);
		s.focused_window_below = below && ProgramOf(below) == ProgramOf(focused);
	}
	applyPictureClick(DecidePictureClick(s));
}

void MainWindow::applyPictureClick(PictureClick click)
{
	if (click == picture_click_)
		return;
	picture_click_ = click;
	const HWND top = reinterpret_cast<HWND>(winId());
	const LONG_PTR ex = GetWindowLongPtrW(top, GWL_EXSTYLE);
	if (click == PictureClick::PassThrough) {
		// Windows passes clicks through a window only when it is layered as well; opaque, so it looks the same (checked with a
		// flip-model swap chain in a child window: the picture goes on showing).
		SetWindowLongPtrW(top, GWL_EXSTYLE, ex | WS_EX_LAYERED | WS_EX_TRANSPARENT);
		SetLayeredWindowAttributes(top, 0, 255, LWA_ALPHA);
	} else if (ex & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) {
		// Qt never makes this window layered (it is opaque), so both styles are this file's.
		SetWindowLongPtrW(top, GWL_EXSTYLE, ex & ~(LONG_PTR)(WS_EX_LAYERED | WS_EX_TRANSPARENT));
	}
}

bool MainWindow::pictureDropsClick()
{
	if (!settings_.always_on_top || closing_)
		return false;
	const HWND focused = focused_for_check_ ? static_cast<HWND>(focused_for_check_) : GetForegroundWindow();
	const DWORD own = focused_for_check_ && focused_other_for_check_ ? 0 : GetCurrentProcessId();
	const bool drop = focused && ProgramOf(focused) != own;
	// The next clicks go through where that program's window is under the picture.
	POINT pt = {};
	if (drop && click_timer_ && click_timer_->isActive() && GetCursorPos(&pt))
		evaluatePictureClick(pt.x, pt.y);
	return drop;
}

void MainWindow::showOnTopClickNoticeOnce()
{
	if (settings_.on_top_click_notice_shown || on_top_click_notice_pending_)
		return;
	if (checks_only_) {
		settings_.on_top_click_notice_shown = true;
		scheduleSave();
		notices_for_check_ << QString::fromLatin1(OnTopClickNoticeText());
		return;
	}
	// Posted like the other notices: the menu action's slot must not start the box's event loop.
	on_top_click_notice_pending_ = true;
	queueOlderNotices();
}
