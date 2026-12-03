// SPDX-License-Identifier: GPL-2.0-or-later
// What the main window and the preview window share besides the Video menu (plan 13; moved from main_window.cpp and
// main_window_video.cpp).
#include "ui/window_shared.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QEventLoop>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QWidget>
#include <QWindow>
#include <algorithm>
#include "core/deinterlace.h"
#include "core/settings.h"
#include "output/output_stage.h"

using namespace yavcu;

// The frame rectangle a saveGeometry() blob holds. Qt's format starts with the magic number
// 0x1D9D0CB, a major and a minor version, then the frame geometry (QDataStream version Qt_4_0).
// Read here so a saved position can be judged before restoreGeometry, which itself moves a window
// that would be lost onto a screen, keeping its size.
static bool SavedFrame(const QByteArray &geometry, QRect *frame)
{
	QDataStream stream(geometry);
	stream.setVersion(QDataStream::Qt_4_0);
	quint32 magic = 0;
	quint16 major = 0, minor = 0;
	stream >> magic >> major >> minor >> *frame;
	return stream.status() == QDataStream::Ok && magic == 0x1D9D0CB && major >= 1;
}

// True when less than half of the rectangle lies on the screens.
static bool MostlyOffScreen(const QRect &rect)
{
	const qint64 area = (qint64)rect.width() * rect.height();
	if (area <= 0)
		return true;
	qint64 on_screens = 0;
	for (const QScreen *screen : QGuiApplication::screens()) {
		const QRect part = rect.intersected(screen->geometry());
		on_screens += (qint64)part.width() * part.height();
	}
	return on_screens * 2 < area;
}

bool RestoreGeometryOnScreen(QWidget &window, const QByteArray &geometry, QRect *saved_frame)
{
	return !geometry.isEmpty() && SavedFrame(geometry, saved_frame) && !MostlyOffScreen(*saved_frame) &&
	       window.restoreGeometry(geometry) && !MostlyOffScreen(window.geometry());
}

void FullscreenState::remember(const QWidget &window)
{
	was_maximized_ = window.isMaximized();
	normal_geometry_ = window.saveGeometry(); // what closing in fullscreen saves
}

namespace {
QPointer<QScreen> g_check_fullscreen_screen;
}

void SetCheckFullscreenScreen(QScreen *screen)
{
	g_check_fullscreen_screen = screen;
}

QScreen *CheckFullscreenScreen()
{
	return g_check_fullscreen_screen;
}

namespace {

// A move to a display with another scale reaches Qt in steps (the display change, the new scale, the geometry), queued as window
// system events: they are taken here, so a fullscreen asked for next does not meet them later and fall out of its state.
void Settle()
{
	QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

} // namespace

void FullscreenState::enter(QWidget &window)
{
	// A check's window goes to the check's display first (Qt's fullscreen fills the display the window is on, the nearest
	// one). A maximized window stays on its own display: moved off it and back, its return to maximized made Windows activate
	// it (WM_ACTIVATE from Qt's ShowWindow when it leaves fullscreen, the ui check's fullscreen from maximized, 2026-11-27).
	moved_ = false;
	QScreen *target = g_check_fullscreen_screen;
	if (target && window.screen() != target && !window.isMaximized()) {
		home_geometry_ = window.geometry();
		const QRect area = target->availableGeometry();
		window.move(area.topLeft() + QPoint(area.width() / 8, area.height() / 8));
		Settle();
		moved_ = true;
	}
	// showFullScreen() without its show and activateWindow(): fullscreen is asked for from the window, so it is active
	// already, and a check's window must not take the keyboard focus. A state change of a visible window needs no show.
	window.setWindowState((window.windowState() & ~(Qt::WindowMinimized | Qt::WindowMaximized)) | Qt::WindowFullScreen);
}

void FullscreenState::leave(QWidget &window)
{
	// showMaximized() and showNormal() without their show(), which may activate the window; it is visible already.
	const Qt::WindowStates kept =
		window.windowState() & ~(Qt::WindowMinimized | Qt::WindowMaximized | Qt::WindowFullScreen);
	if (moved_) {
		// Out of fullscreen on the check's display, back to where it was (it was not maximized).
		moved_ = false;
		window.setWindowState(kept);
		Settle();
		// Qt converts the first move with the scale of the display the window leaves; on a display with another scale the
		// size comes out wrong, so the geometry is set again once the window is back on its own display.
		window.setGeometry(home_geometry_);
		Settle();
		if (QWindow *handle = window.windowHandle())
			handle->setGeometry(home_geometry_); // nothing happens when it is right already
		Settle();
		return;
	}
	window.setWindowState(was_maximized_ ? kept | Qt::WindowMaximized : kept);
}

QByteArray FullscreenState::geometryToSave(const QWidget &window) const
{
	return window.isFullScreen() ? normal_geometry_ : window.saveGeometry();
}

bool OutputFlow::presentedRecently(const StatsSnapshot &s, uint64_t now_ns)
{
	const quint64 reached = s.presented + s.limited;
	if (reached != reached_count_) {
		reached_count_ = reached;
		reached_grown_ns_ = now_ns;
	}
	// The last source frame, not the last present: Adaptive presents at every refresh also when the capture sends nothing.
	return (s.last_frame_ns != 0 && now_ns > s.last_frame_ns && now_ns - s.last_frame_ns < 1'000'000'000ull) ||
	       (reached_grown_ns_ != 0 && now_ns - reached_grown_ns_ < 1'000'000'000ull);
}

double TwoFieldPictureRate(const Settings &s)
{
	// frame_interval is DirectShow's, in 100 ns units (333333: 30 fps); 0 or less is the device's default.
	if (!IsTwoFieldMode(s.deinterlace) || s.capture_kind != CaptureKind::Card || s.frame_interval <= 0)
		return 0.0;
	return 2.0 * 1e7 / (double)s.frame_interval;
}

QString UpdateGeneration(OutputStage &stage, FrameGenMode mode, int target_fps, double monitor_hz, GenerationRequest *requested,
			 bool *wanted, bool *failed, double min_capture_fps)
{
	const uint64_t interval_ns = stage.captureIntervalNs();
	const double capture_fps = std::max(interval_ns ? 1e9 / (double)interval_ns : 0.0, min_capture_fps);
	const GenerationRequest request = DecideGeneration(mode, target_fps, capture_fps, monitor_hz, *failed);
	if (request != *requested) {
		*requested = request;
		*wanted = request.kind != GenerationKind::Off;
		stage.setGeneration(request.kind, request.target_fps, request.multiplier);
	}
	// A generator that could not start (no AMD driver, a shader that does not compile) or stopped: said once, and no new
	// attempt until the mode is changed; the picture keeps showing without it, and the saved setting stays.
	const QString error = QString::fromStdString(stage.frameGenerationError());
	if (*wanted && !error.isEmpty()) {
		*failed = true;
		*wanted = false;
		*requested = GenerationRequest();
		stage.setGeneration(GenerationKind::Off, 0);
		return error;
	}
	return QString();
}
