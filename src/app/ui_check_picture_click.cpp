// SPDX-License-Identifier: GPL-2.0-or-later
// UI check: clicks on the picture with Always on Top (2026-12-03, core/picture_click.h, ui/main_window_click.cpp). A window of the
// check's own stands for the focused program's window under the picture; the window is told to count it as another program's.
// The owner's pointer is never read (a check's window starts no watch timer) and no click is sent.
#include <windows.h>
#include <QAction>
#include <QMenuBar>
#include <cstdlib>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/picture_click.h"
#include "ui/main_window.h"
#include "ui/video_widget.h"

using check::Check;
using check::Line;
using check::RunFor;
using yavcu::PictureClick;

namespace {

constexpr LONG_PTR kPassStyles = WS_EX_LAYERED | WS_EX_TRANSPARENT;

// The brightness (0..255) of each pixel of a strip as the screen shows it; empty when it could not be read.
std::vector<int> ScreenStrip(const RECT &r)
{
	const int w = r.right - r.left;
	const int h = r.bottom - r.top;
	std::vector<int> out;
	if (w <= 0 || h <= 0)
		return out;
	HDC screen = GetDC(nullptr);
	HDC memory = CreateCompatibleDC(screen);
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = w;
	info.bmiHeader.biHeight = -h; // top-down
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (screen && memory && bitmap && bits) {
		HGDIOBJ old = SelectObject(memory, bitmap);
		if (BitBlt(memory, 0, 0, w, h, screen, r.left, r.top, SRCCOPY)) {
			GdiFlush();
			const uint8_t *p = static_cast<const uint8_t *>(bits);
			for (int i = 0; i < w * h; ++i, p += 4)
				out.push_back((int)(0.0722 * p[0] + 0.7152 * p[1] + 0.2126 * p[2]));
		}
		SelectObject(memory, old);
	}
	if (bitmap)
		DeleteObject(bitmap);
	if (memory)
		DeleteDC(memory);
	if (screen)
		ReleaseDC(nullptr, screen);
	return out;
}

// The mean absolute difference of two readings (-1 when either failed or they differ in size), and the spread (max - min) of
// the first.
void Compare(const std::vector<int> &a, const std::vector<int> &b, double *difference, int *spread)
{
	*difference = -1.0;
	*spread = -1;
	if (a.empty() || a.size() != b.size())
		return;
	long long sum = 0;
	int lo = 255, hi = 0;
	for (size_t i = 0; i < a.size(); ++i) {
		sum += std::abs(a[i] - b[i]);
		lo = std::min(lo, a[i]);
		hi = std::max(hi, a[i]);
	}
	*difference = (double)sum / (double)a.size();
	*spread = hi - lo;
}

// The picture as the screen shows it, read twice 300 ms apart: the test pattern's bar moves, so a picture that goes on showing
// differs, and each reading holds the bar and the background (spread).
QString PictureOnScreen(const RECT &strip, bool *moving)
{
	const std::vector<int> first = ScreenStrip(strip);
	RunFor(300);
	const std::vector<int> second = ScreenStrip(strip);
	double difference = -1.0;
	int spread = -1;
	Compare(first, second, &difference, &spread);
	*moving = difference > 0.5 && spread > 8;
	return QStringLiteral("mean change %1, spread %2").arg(difference, 0, 'f', 1).arg(spread);
}

LRESULT CALLBACK StandInProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (message == WM_MOUSEACTIVATE)
		return MA_NOACTIVATE;
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

// The focused program's window: a popup that never activates, shown without activation.
HWND MakeStandIn()
{
	WNDCLASSW wc = {};
	wc.lpfnWndProc = StandInProc;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"YavcuPictureClickStandIn";
	wc.hbrBackground = (HBRUSH)GetStockObject(GRAY_BRUSH);
	RegisterClassW(&wc); // fails harmlessly when it is registered already
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"YAVCU picture click stand-in", WS_POPUP, 0, 0,
				    10, 10, nullptr, nullptr, wc.hInstance, nullptr);
	return hwnd;
}

} // namespace

namespace uicheck {

void CheckPictureClicks(MainWindow &window)
{
	QAction *on_top = window.findChild<QAction *>(QStringLiteral("alwaysOnTop"));
	VideoWidget *video = window.findChild<VideoWidget *>();
	Check(on_top && on_top->text() == QStringLiteral("Always on &Top") && on_top->isCheckable(),
	      "View > Always on Top exists, named alwaysOnTop, checkable");
	Check(video && video->hasClickFilterForCheck(), "the picture asks the window about a click while the window is not active");
	if (!on_top || !video)
		return;
	if (on_top->isChecked())
		on_top->trigger(); // the section starts with Always on Top off
	const HWND top = reinterpret_cast<HWND>(window.winId());
	const HWND picture = reinterpret_cast<HWND>(video->winId());
	RECT area = {};
	if (!video->isVisible() || !GetWindowRect(picture, &area) || area.right - area.left < 100 || area.bottom - area.top < 60) {
		Check(false, "the picture page is shown, at least 100x60 pixels, for the picture click checks");
		return;
	}
	const QPoint centre((area.left + area.right) / 2, (area.top + area.bottom) / 2);
	const POINT centre_pt = {centre.x(), centre.y()};
	// The menu bar's middle in physical pixels: its place in the client area (Qt's units) times the window's ratio.
	const QWidget *menu_bar = window.menuBar();
	const qreal ratio = window.devicePixelRatioF();
	POINT menu_pt = {qRound((menu_bar->x() + menu_bar->width() / 2) * ratio), qRound((menu_bar->y() + menu_bar->height() / 2) * ratio)};
	ClientToScreen(top, &menu_pt);
	const QPoint menu_point(menu_pt.x, menu_pt.y);
	RECT window_rect = {};
	GetWindowRect(top, &window_rect);
	Check(menu_bar->isVisible() && menu_point.y() < area.top && menu_point.y() > window_rect.top,
	      "the menu bar's middle is above the picture, inside the window");

	HWND stand_in = MakeStandIn();
	if (!stand_in) {
		Check(false, "the check's stand-in for the focused program's window was made");
		return;
	}
	const int notices_before = (int)window.noticesForCheck().size();
	window.setOnTopClickNoticeShownForCheck(false);

	// Always on Top off: nothing changes, whoever has the focus.
	window.setFocusedWindowForCheck(stand_in, true);
	window.evaluatePictureClickForCheck(centre);
	Check(window.pictureClickForCheck() == PictureClick::Normal && !window.clickWatchWantedForCheck() && !window.pictureDropsClickForCheck(),
	      "Always on Top off: a click on the picture is the window's own, no watch, none dropped");

	on_top->trigger();
	RunFor(200);
	const bool topmost = (GetWindowLongPtrW(top, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
	Check(on_top->isChecked() && topmost && window.settings().always_on_top, "Always on Top on: the entry ticked, the window topmost");
	Check(window.clickWatchWantedForCheck(), "Always on Top on, the window not active: the window watches the pointer");
	const QStringList notices = window.noticesForCheck().mid(notices_before);
	Check(notices == QStringList({QString::fromLatin1(yavcu::OnTopClickNoticeText())}) && window.settings().on_top_click_notice_shown,
	      "turning Always on Top on gives the notice once and sets [view] on_top_click_notice_shown");

	// The stand-in directly under the window (a window placed after a topmost one is topmost too), over the picture's middle.
	SetWindowPos(stand_in, top, area.left + 20, area.top + 20, (area.right - area.left) - 40, (area.bottom - area.top) - 40,
		     SWP_NOACTIVATE | SWP_SHOWWINDOW);
	RunFor(200);
	const HWND at_centre = WindowFromPoint(centre_pt);
	const bool readable = at_centre && GetAncestor(at_centre, GA_ROOT) == top;
	Line(QStringLiteral("picture clicks: picture %1, its middle at (%2,%3), the window there before: %4")
		     .arg(check::RectText(QRect(area.left, area.top, area.right - area.left, area.bottom - area.top)))
		     .arg(centre.x())
		     .arg(centre.y())
		     .arg(readable ? QStringLiteral("this window") : QStringLiteral("another (an always-on-top window covers it)")));
	// Across the whole width, three quarters down: the test pattern's white bar moves along the lower half only, so it is always
	// somewhere on this strip.
	const int strip_y = area.top + (area.bottom - area.top) * 3 / 4;
	const RECT strip = {area.left + 2, strip_y - 2, area.right - 2, strip_y + 2};
	bool moving_before = false;
	const QString before = readable ? PictureOnScreen(strip, &moving_before) : QString();

	// The focused program's window under the picture: the click passes through.
	window.evaluatePictureClickForCheck(centre);
	RunFor(200);
	LONG_PTR ex = GetWindowLongPtrW(top, GWL_EXSTYLE);
	const HWND passed_to = WindowFromPoint(centre_pt);
	Check(window.pictureClickForCheck() == PictureClick::PassThrough && (ex & kPassStyles) == kPassStyles,
	      "another program focused, its window under the picture: the click passes through (WS_EX_LAYERED and WS_EX_TRANSPARENT)");
	Check(passed_to == stand_in, "Windows gives a click at the picture's middle to the window under it");
	Check(window.pictureDropsClickForCheck(), "a click the window does get then (before the pointer was read there) is dropped");
	if (readable) {
		bool moving_through = false;
		const QString through = PictureOnScreen(strip, &moving_through);
		Line(QStringLiteral("picture clicks: the picture on screen, normal: %1; passing clicks through: %2").arg(before, through));
		Check(moving_before && moving_through, "the picture goes on showing on screen while clicks pass through it");
	} else {
		Line(QStringLiteral("picture clicks: the picture on screen not read (another always-on-top window covers it)"));
	}

	// The menu bar: the window takes the click, so it is the way back.
	window.evaluatePictureClickForCheck(menu_point);
	ex = GetWindowLongPtrW(top, GWL_EXSTYLE);
	Check(window.pictureClickForCheck() == PictureClick::Normal && !(ex & kPassStyles),
	      "the pointer on the menu bar: the window takes the click, without the pass-through styles");

	// The focused program's window not under the picture's middle: the click is dropped, the focus stays.
	SetWindowPos(stand_in, top, area.left, area.top, 10, 10, SWP_NOACTIVATE);
	RunFor(100);
	window.evaluatePictureClickForCheck(centre);
	ex = GetWindowLongPtrW(top, GWL_EXSTYLE);
	Check(window.pictureClickForCheck() == PictureClick::Ignore && !(ex & kPassStyles) && window.pictureDropsClickForCheck(),
	      "the focused program's window not under the pointer: the click is dropped, without the pass-through styles");

	// This program focused (the stand-in counted as the program's own): the window takes the click.
	window.setFocusedWindowForCheck(stand_in, false);
	SetWindowPos(stand_in, top, area.left + 20, area.top + 20, (area.right - area.left) - 40, (area.bottom - area.top) - 40,
		     SWP_NOACTIVATE);
	window.evaluatePictureClickForCheck(centre);
	Check(window.pictureClickForCheck() == PictureClick::Normal && !window.pictureDropsClickForCheck(),
	      "this program focused: a click on the picture is the window's own");

	// Back to passing through, then Always on Top off: the styles go, the watch stops.
	window.setFocusedWindowForCheck(stand_in, true);
	window.evaluatePictureClickForCheck(centre);
	const bool passing = window.pictureClickForCheck() == PictureClick::PassThrough;
	on_top->trigger();
	RunFor(200);
	ex = GetWindowLongPtrW(top, GWL_EXSTYLE);
	Check(passing && !on_top->isChecked() && !(ex & WS_EX_TOPMOST) && !(ex & kPassStyles) &&
		      window.pictureClickForCheck() == PictureClick::Normal && !window.clickWatchWantedForCheck() &&
		      !window.pictureDropsClickForCheck(),
	      "Always on Top off while passing through: the styles and the watch go, the window not topmost");

	// On again: no second notice.
	on_top->trigger();
	RunFor(100);
	on_top->trigger();
	RunFor(100);
	Check((int)window.noticesForCheck().size() == notices_before + 1, "turning Always on Top on a second time gives no notice");

	window.setFocusedWindowForCheck(nullptr, true);
	DestroyWindow(stand_in);
	RunFor(100);
	ex = GetWindowLongPtrW(top, GWL_EXSTYLE);
	Check(!on_top->isChecked() && !(ex & (kPassStyles | WS_EX_TOPMOST)), "the section leaves Always on Top off and the styles clear");
}

} // namespace uicheck
