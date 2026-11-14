// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check.h"
#include <windows.h>
#include "app/capture_choice.h"
#include <QAccessible>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QScreen>
#include <QFile>
#include <QLabel>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
#include "core/capture_defaults.h"
#include "core/capture_text.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "ui/device_dialog.h"
#include "ui/main_window.h"

using namespace yavcu;

namespace {

QFile *g_report = nullptr;
int g_failures = 0;
QStringList g_announcements; // screen reader announcements the window raised
QAccessible::UpdateHandler g_previous_handler = nullptr;
QString g_last_line;       // the last report line, to say where a window was activated
QStringList g_activations; // windows of the check that became the foreground window, and when

void Line(const QString &text)
{
	g_last_line = text;
	std::printf("%s\n", text.toUtf8().constData());
	if (g_report) {
		g_report->write(text.toUtf8());
		g_report->write("\n");
		g_report->flush();
	}
}

void Check(bool ok, const QString &what)
{
	Line(QStringLiteral("[%1] %2").arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), what));
	if (!ok)
		++g_failures;
}

void RunFor(int ms)
{
	QEventLoop loop;
	QTimer::singleShot(ms, &loop, &QEventLoop::quit);
	loop.exec();
}

// Records announcements instead of passing them to the platform, so the check does not talk over
// the owner's screen reader. Other events go to the previous handler; with none installed (the
// usual case) they are dropped, so the check also keeps them from the platform.
void RecordAnnouncements(QAccessibleEvent *event)
{
	if (event->type() == QAccessible::Announcement) {
		if (auto *announcement = dynamic_cast<QAccessibleAnnouncementEvent *>(event))
			g_announcements << announcement->message();
		return;
	}
	if (g_previous_handler)
		g_previous_handler(event);
}

// Records every window of this process that becomes the foreground window, that is, takes the keyboard
// focus from the owner. (Qt's own active window is not that: Windows may activate a window of a
// background thread without giving it the keyboard.)
void CALLBACK OnForeground(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object_id, LONG, DWORD, DWORD)
{
	if (!hwnd || object_id != OBJID_WINDOW)
		return;
	wchar_t title[256] = {};
	GetWindowTextW(hwnd, title, 256);
	g_activations << QStringLiteral("\"%1\" after the line \"%2\"").arg(QString::fromWCharArray(title), g_last_line);
}

struct ForegroundWatch {
	ForegroundWatch()
		: hook(SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &OnForeground,
				       GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT))
	{
	}
	~ForegroundWatch()
	{
		if (hook)
			UnhookWinEvent(hook);
	}
	ForegroundWatch(const ForegroundWatch &) = delete;
	ForegroundWatch &operator=(const ForegroundWatch &) = delete;
	HWINEVENTHOOK hook;
};

int Finish()
{
	Line(g_failures ? QStringLiteral("RESULT: FAIL") : QStringLiteral("RESULT: PASS"));
	g_report = nullptr;
	QAccessible::installUpdateHandler(g_previous_handler);
	g_previous_handler = nullptr;
	return g_failures ? 1 : 0;
}

QString RectText(const QRect &r)
{
	return QStringLiteral("%1x%2 at (%3,%4)").arg(r.width()).arg(r.height()).arg(r.x()).arg(r.y());
}

QString FocusName(const QWidget &window)
{
	const QWidget *focus = window.focusWidget();
	if (!focus)
		return QStringLiteral("(none)");
	return focus->objectName().isEmpty() ? QString::fromLatin1(focus->metaObject()->className()) : focus->objectName();
}

CaptureConfig ConfigOf(const Settings &s)
{
	CaptureConfig c;
	c.device_id = s.device_id.toStdString();
	c.resolution = s.resolution.toStdString();
	c.frame_interval = s.frame_interval;
	c.video_format = s.video_format;
	c.use_custom_audio = s.use_custom_audio;
	c.audio_device_id = s.audio_device_id.toStdString();
	return c;
}

QString PageOf(MainWindow &window)
{
	auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
	return stack && stack->currentWidget() ? stack->currentWidget()->objectName() : QStringLiteral("(none)");
}

std::vector<int64_t> EnabledIntervals(const Engine &engine, CaptureConfig config, const std::string &resolution)
{
	config.resolution = resolution;
	std::vector<int64_t> out;
	for (const ListItem &r : engine.captureOptions(config).frame_intervals)
		if (!r.disabled)
			out.push_back(r.int_value);
	return out;
}

// One switch through the Capture Device dialog's path: the time the call blocked the UI thread, then
// up to 5 seconds for at least 10 frames of the new capture at the expected size and for the window's
// capture field to show that size and rate.
struct SwitchResult {
	qint64 blocked_ms = 0;
	qint64 frames_after_ms = -1; // -1: no frames of the expected size
	qint64 field_after_ms = -1;  // -1: the capture field never showed the chosen mode
	uint32_t width = 0, height = 0;
	QString capture_field;
	QString failure; // the "No picture" message, if shown
	bool ok = false;
};

SwitchResult SwitchCapture(Engine &engine, MainWindow &window, const CaptureConfig &config, int want_w, int want_h)
{
	SwitchResult r;
	QElapsedTimer blocked;
	blocked.start();
	window.chooseCaptureForCheck(config, window.settings().device_name);
	r.blocked_ms = blocked.elapsed();

	const QString want_field = QString::fromStdString(
		CaptureLabel(window.settings().device_name.toStdString(), CaptureState::Flowing, want_w, want_h,
			     config.frame_interval));
	QElapsedTimer wait;
	wait.start();
	bool sized = false;
	bool frames = false;
	quint64 presented_at_size = 0;
	while (wait.elapsed() < 5000) {
		RunFor(50);
		if (PageOf(window) == QStringLiteral("captureMessage")) {
			auto *message = window.findChild<QLabel *>(QStringLiteral("captureMessage"));
			const QString text = message ? message->text() : QString();
			if (text.startsWith(QStringLiteral("No picture from"))) {
				r.failure = QString(text).replace(QLatin1Char('\n'), QLatin1Char(' '));
				break;
			}
		}
		uint32_t w = 0, h = 0;
		if (!engine.sourceSize(&w, &h) || (int)w != want_w || (int)h != want_h)
			continue;
		if (!sized) {
			sized = true;
			presented_at_size = window.stats().presented;
			r.frames_after_ms = wait.elapsed();
		} else if (window.stats().presented - presented_at_size >= 10) {
			frames = true;
		}
		if (r.field_after_ms < 0 && window.statusTexts().value(0) == want_field)
			r.field_after_ms = wait.elapsed();
		if (frames && r.field_after_ms >= 0) {
			r.ok = true;
			break;
		}
	}
	r.capture_field = window.statusTexts().value(0);
	const bool sized_now = engine.sourceSize(&r.width, &r.height);
	r.ok = r.ok && sized_now && (int)r.width == want_w && (int)r.height == want_h;
	return r;
}

QString Describe(const QString &target, const SwitchResult &r)
{
	QString text = QStringLiteral("to %1 blocked %2 ms, ").arg(target).arg(r.blocked_ms);
	if (r.frames_after_ms >= 0)
		text += QStringLiteral("picture at the chosen size after %1 ms, ").arg(r.frames_after_ms);
	else
		text += QStringLiteral("no picture at the chosen size within 5 s, ");
	if (r.field_after_ms >= 0)
		text += QStringLiteral("capture field after %1 ms, ").arg(r.field_after_ms);
	else
		text += QStringLiteral("capture field not showing the chosen mode within 5 s, ");
	text +=QStringLiteral("size %1x%2, capture field \"%3\"").arg(r.width).arg(r.height).arg(r.capture_field);
	if (!r.failure.isEmpty())
		text += QStringLiteral(", message \"%1\"").arg(r.failure);
	return text;
}

// Live only: three switches to another enabled resolution (or rate) and back on the same device.
void CheckRestarts(Engine &engine, MainWindow &window)
{
	const Settings start = window.settings();
	const CaptureConfig base = ConfigOf(start);
	int cur_w = 0, cur_h = 0;
	if (!ParseResolution(base.resolution, &cur_w, &cur_h)) {
		Line(QStringLiteral("restart check skipped: the capture uses the device default size"));
		return;
	}
	CaptureConfig device_only;
	device_only.device_id = base.device_id;
	std::vector<std::string> sizes;
	for (const ListItem &r : engine.captureOptions(device_only).resolutions)
		if (!r.disabled)
			sizes.push_back(r.value);

	// The other size: 1280x720, else the next smaller one, else the next larger one.
	std::string other;
	int other_w = 0, other_h = 0;
	for (const std::string &s : sizes) {
		int w = 0, h = 0;
		if (s == "1280x720" && ParseResolution(s, &w, &h) && (w != cur_w || h != cur_h)) {
			other = s;
			other_w = w;
			other_h = h;
		}
	}
	const long long cur_area = (long long)cur_w * cur_h;
	for (int pass = 0; pass < 2 && other.empty(); ++pass) {
		long long best = 0;
		for (const std::string &s : sizes) {
			int w = 0, h = 0;
			if (!ParseResolution(s, &w, &h) || (w == cur_w && h == cur_h))
				continue;
			const long long area = (long long)w * h;
			const bool smaller = area < cur_area;
			if (pass == 0 ? (smaller && area > best) : (!smaller && (best == 0 || area < best))) {
				best = area;
				other = s;
				other_w = w;
				other_h = h;
			}
		}
	}

	CaptureConfig away = base;
	QString away_text, back_text;
	int away_w = cur_w, away_h = cur_h;
	if (!other.empty()) {
		const std::vector<int64_t> intervals = EnabledIntervals(engine, base, other);
		away.resolution = other;
		away.frame_interval = std::find(intervals.begin(), intervals.end(), base.frame_interval) != intervals.end()
					      ? base.frame_interval
					      : PickDefaultInterval(intervals);
		away_w = other_w;
		away_h = other_h;
		away_text = QString::fromStdString(other);
		back_text = QString::fromStdString(base.resolution);
		Line(QStringLiteral("restart check: switching between %1 and %2 at %3 fps")
			     .arg(back_text, away_text, QString::fromStdString(FpsText(away.frame_interval))));
	} else {
		int64_t other_rate = 0;
		for (int64_t i : EnabledIntervals(engine, base, base.resolution))
			if (i != base.frame_interval && other_rate == 0)
				other_rate = i;
		if (other_rate == 0) {
			Line(QStringLiteral("restart check skipped: the device lists one enabled resolution and one enabled rate"));
			return;
		}
		away.frame_interval = other_rate;
		away_text = QString::fromStdString(FpsText(other_rate)) + QStringLiteral(" fps");
		back_text = QString::fromStdString(FpsText(base.frame_interval)) + QStringLiteral(" fps");
		Line(QStringLiteral("restart check: one enabled resolution; switching between %1 and %2 at %3")
			     .arg(back_text, away_text, QString::fromStdString(base.resolution)));
	}

	for (int round = 1; round <= 3; ++round) {
		const SwitchResult there = SwitchCapture(engine, window, away, away_w, away_h);
		const SwitchResult again = SwitchCapture(engine, window, base, cur_w, cur_h);
		Line(QStringLiteral("restart %1: %2; back %3").arg(round).arg(Describe(away_text, there), Describe(back_text, again)));
		Check(there.ok && again.ok,
		      QStringLiteral("restart %1: after each switch frames flow at the chosen size and the capture field "
				     "shows it within 5 seconds")
			      .arg(round));
	}
}

// Live only: the dialog's list query, ten times while frames flow.
void CheckEnumeration(Engine &engine, MainWindow &window)
{
	const CaptureConfig config = ConfigOf(window.settings());
	const double rate = 10'000'000.0 / (double)window.settings().frame_interval;
	const quint64 presented_before = window.stats().presented;
	QElapsedTimer all;
	all.start();
	double min_ms = 0.0, max_ms = 0.0;
	for (int i = 0; i < 10; ++i) {
		QElapsedTimer one;
		one.start();
		(void)engine.captureOptions(config);
		const double ms = (double)one.nsecsElapsed() / 1e6;
		min_ms = i == 0 ? ms : std::min(min_ms, ms);
		max_ms = std::max(max_ms, ms);
	}
	const double elapsed_s = (double)all.nsecsElapsed() / 1e9;
	const quint64 presented = window.stats().presented - presented_before;
	const double expected = std::floor(rate * elapsed_s);
	Line(QStringLiteral("enumeration while streaming: 10 calls in %1 ms, %2 ms to %3 ms per call; %4 presented, %5 expected")
		     .arg(elapsed_s * 1000.0, 0, 'f', 1)
		     .arg(min_ms, 0, 'f', 1)
		     .arg(max_ms, 0, 'f', 1)
		     .arg(presented)
		     .arg(expected, 0, 'f', 0));
	Check((double)presented >= std::floor(expected * 0.8),
	      "frames kept flowing during the enumerations (at least 80 % of the expected count)");
}

} // namespace

int RunUiCheck(Engine &engine, const UiCheckOptions &options)
{
	g_failures = 0;
	QFile report(options.report_path);
	if (!report.open(QIODevice::WriteOnly | QIODevice::Text)) {
		std::fprintf(stderr, "The report file %s could not be opened.\n", options.report_path.toUtf8().constData());
		return 1;
	}
	g_report = &report;
	g_announcements.clear();
	g_previous_handler = QAccessible::installUpdateHandler(&RecordAnnouncements);
	g_activations.clear();
	const ForegroundWatch foreground_watch;

	QTemporaryDir temp;
	Settings settings;
	settings.muted = true; // checks stay silent
	const QString made_up_sound_device = QStringLiteral("{yavcu-check-made-up-sound-device}");
	if (!options.live) {
		// A saved sound device that is not present: the window must fall back to "default".
		settings.monitor_id = made_up_sound_device;
		settings.monitor_name = QStringLiteral("Made-up sound device");
	}

	if (options.live) {
		// The first-start choice the window itself makes, for the device asked for.
		const bool chosen = ChooseFirstCapture(engine, options.device_text, &settings);
		Check(chosen, QStringLiteral("a capture device matching \"%1\" is present").arg(options.device_text));
		if (!chosen)
			return Finish();
		Line(QStringLiteral("device: %1, %2, interval %3")
			     .arg(settings.device_name,
				  settings.resolution.isEmpty() ? QStringLiteral("device default (no enabled rate)")
								: settings.resolution)
			     .arg(settings.frame_interval));
	}

	// Never take the keyboard focus from the owner.
	MainWindow window(engine, settings, temp.filePath("settings.json"), temp.path(), !options.live, true);
	window.show();
	RunFor(2000); // warm up
	const StatsSnapshot before = window.stats();
	const uint64_t skipped_before = engine.tap().skipped();
	const uint64_t handoffs_before = engine.tap().handoffs();
	const uint64_t late_before = engine.tap().late();
	RunFor(options.seconds * 1000);
	const StatsSnapshot after = window.stats();
	const quint64 presented = after.presented - before.presented;
	// Frames the output stage dropped plus frames the frame tap picked up but could not publish.
	const quint64 stage_dropped = after.dropped - before.dropped;
	const quint64 tap_skipped = engine.tap().skipped() - skipped_before;
	const quint64 handoffs = engine.tap().handoffs() - handoffs_before;
	const quint64 tap_late = engine.tap().late() - late_before;
	const quint64 dropped = stage_dropped + tap_skipped;

	const QStringList status = window.statusTexts();
	Line(QStringLiteral("title: %1").arg(window.windowTitle()));
	Line(QStringLiteral("menus: %1").arg(window.menuTitles().join(", ")));
	Line(QStringLiteral("status: %1").arg(status.join(" | ")));
	Line(QStringLiteral("%1 seconds: %2 handed off, %3 presented, %4 dropped, jitter %5 ms, delay %6 ms, "
			    "frame tap: %7 skipped, %8 late")
		     .arg(options.seconds)
		     .arg(handoffs)
		     .arg(presented)
		     .arg(dropped)
		     .arg(after.jitter_ms, 0, 'f', 2)
		     .arg(after.delay_ms, 0, 'f', 2)
		     .arg(tap_skipped)
		     .arg(tap_late));
	if (options.live) {
		Line(QStringLiteral("dropped in the %1 seconds: %2 by the output stage, %3 skipped by the frame tap")
			     .arg(options.seconds)
			     .arg(stage_dropped)
			     .arg(tap_skipped));
		const QScreen *screen = window.screen();
		const QRect area = screen ? screen->geometry() : QRect();
		Line(QStringLiteral("window on monitor: %1%2, %3x%4 at (%5,%6), refresh rate %7 Hz, scale %8")
			     .arg(screen ? screen->name() : QStringLiteral("(unknown)"),
				  screen && screen == QApplication::primaryScreen() ? QStringLiteral(" (primary)") : QString())
			     .arg(area.width())
			     .arg(area.height())
			     .arg(area.x())
			     .arg(area.y())
			     .arg(screen ? screen->refreshRate() : 0.0, 0, 'f', 2)
			     .arg(screen ? screen->devicePixelRatio() : 0.0, 0, 'f', 2));
	}

	Check(window.windowTitle() == QStringLiteral("Yet Another Video Capture Utility"), "the window title is correct");
	Check(window.menuTitles() == QStringList({"File", "View", "Audio", "Help"}),
	      "the menus are File, View, Audio, Help");
	Check(status.size() == 6 && !status.contains(QString()), "none of the six status bar fields is empty");
	if (status.size() == 6) {
		Check(status[2] == QStringLiteral("Frame gen: off"), "the frame generation field reads \"Frame gen: off\"");
		Check(status[3] == QStringLiteral("Direct3D 11"), "the renderer field reads \"Direct3D 11\"");
	}

	// The default size: the check's settings hold no window geometry.
	{
		const QScreen *screen = window.screen();
		const QRect available = screen ? screen->availableGeometry() : QRect();
		const QRect frame = window.frameGeometry();
		QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
		Line(QStringLiteral("default size: window frame %1, picture area %2x%3, screen available %4")
			     .arg(RectText(frame))
			     .arg(stack ? stack->width() : 0)
			     .arg(stack ? stack->height() : 0)
			     .arg(RectText(available)));
		Check(available.isValid() && available.contains(frame),
		      "with no saved geometry the window's frame fits inside the available geometry of its screen");
	}
	if (!options.live) {
		Line(QStringLiteral("sound device after a made-up saved id: %1 (%2)")
			     .arg(window.settings().monitor_id, window.settings().monitor_name));
		Check(window.settings().monitor_id == QStringLiteral("default") &&
			      window.settings().monitor_name == QStringLiteral("Default"),
		      "a saved sound device that is not present falls back to \"default\"");
	}

	const double rate = 10'000'000.0 / (double)window.settings().frame_interval;
	const double expected = rate * options.seconds;
	if (!options.live) {
		if (status.size() == 6)
			Check(status[0] == QStringLiteral("YAVCU test pattern, 360p 30"),
			      "the capture field reads \"YAVCU test pattern, 360p 30\"");
		Check((double)presented >= expected * 0.85, "at least 85 % of the expected frames were presented");
	} else {
		Check((double)presented >= expected * 0.9, "at least 90 % of the expected frames were presented");
		Check(dropped * 200 <= presented, "at most 0.5 % of the frames were dropped");
		Check(after.delay_ms <= 25.0, "the mean delay from pickup to present is at most 25 ms");
	}

	// The capture message: a screen reader must read the message itself, not a fixed name.
	QLabel *message = window.findChild<QLabel *>(QStringLiteral("captureMessage"));
	QAccessibleInterface *message_iface = message ? QAccessible::queryAccessibleInterface(message) : nullptr;
	const QString message_name = message_iface ? message_iface->text(QAccessible::Name) : QString();
	Line(QStringLiteral("capture message: text \"%1\", accessible name \"%2\"")
		     .arg(message ? message->text() : QStringLiteral("(missing)"), message_name));
	Check(message && message_name == message->text() && message_name != QStringLiteral("Capture status"),
	      "the capture message's accessible name is its text");

	Line(QStringLiteral("announcements since the start: %1").arg(g_announcements.join(" | ")));
	Check(g_announcements.contains(QStringLiteral("Picture shown")), "the first picture is announced as \"Picture shown\"");

	// View > Announce Status.
	QAction *announce =window.findChild<QAction *>(QStringLiteral("announceStatus"));
	Check(announce && announce->shortcut() == QKeySequence(Qt::Key_F10) && window.actions().contains(announce),
	      "View > Announce Status has the shortcut F10, also in fullscreen");
	g_announcements.clear();
	if (announce)
		announce->trigger();
	const QString status_text = window.statusAnnouncement();
	Line(QStringLiteral("status announcement: %1").arg(g_announcements.isEmpty() ? QStringLiteral("(none)")
										      : g_announcements.last()));
	Check(!g_announcements.isEmpty() && g_announcements.last() == status_text,
	      "Announce Status announces the status text");
	Check(status_text.contains(QStringLiteral("Direct3D 11")) && status_text.contains(QStringLiteral("Frame gen: off")),
	      "the status announcement names \"Direct3D 11\" and \"Frame gen: off\"");

	if (!options.live) {
		auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
		auto current_page = [stack] {
			return stack && stack->currentWidget() ? stack->currentWidget()->objectName() : QStringLiteral("(none)");
		};

		// A restart whose new capture delivers nothing must end on the "No picture" message, although
		// frames of the old capture were still presented just after the restart.
		g_announcements.clear();
		window.restartCaptureForCheck();
		RunFor(100);
		engine.clearCapture(); // the new capture is gone: no frame can come
		RunFor(3500);
		const QString dead_page = current_page();
		const QString dead_text = message ? message->text() : QString();
		const bool dead_announced = g_announcements.contains(dead_text);
		Line(QStringLiteral("restart without frames: current page %1, message \"%2\", announced %3")
			     .arg(dead_page, QString(dead_text).replace(QLatin1Char('\n'), QLatin1Char(' ')),
				  dead_announced ? QStringLiteral("yes") : QStringLiteral("no")));
		Check(dead_page == QStringLiteral("captureMessage") && dead_text.startsWith(QStringLiteral("No picture from")),
		      "a restart that delivers no frame shows \"No picture from ...\"");
		Check(dead_announced, "the \"No picture from ...\" message is announced");
		Line(QStringLiteral("focus on the message page: %1").arg(FocusName(window)));
		Check(message && window.focusWidget() == message,
		      "the message label has the keyboard focus while the message page is shown");
		// Zoom without a picture says why it does nothing.
		if (QAction *zoom50 = window.findChild<QAction *>(QStringLiteral("zoom50"))) {
			g_announcements.clear();
			zoom50->trigger();
			Line(QStringLiteral("zoom without a picture: %1").arg(g_announcements.join(" | ")));
			Check(g_announcements == QStringList({QStringLiteral("Zoom needs a picture first")}),
			      "Zoom without a picture announces \"Zoom needs a picture first\"");
		} else {
			Check(false, "View > Zoom 50 % exists");
		}

		// A device change that is tried again on the same dead device: the same failure text is the
		// result again, and it must be spoken again. No device change may be announced.
		g_announcements.clear();
		window.restartAsDeviceChangeForCheck();
		RunFor(100);
		engine.clearCapture();
		RunFor(3500);
		const QString retry_page = current_page();
		const QString retry_text = message ? message->text() : QString();
		Line(QStringLiteral("device change retried without frames: current page %1, announced: %2")
			     .arg(retry_page, QString(g_announcements.join(" | ")).replace(QLatin1Char('\n'), QLatin1Char(' '))));
		Check(retry_page == QStringLiteral("captureMessage") && retry_text == dead_text &&
			      g_announcements == QStringList({QStringLiteral("Starting the capture..."), retry_text}),
		      "a device change retried on a dead device announces \"Starting the capture...\", then the same "
		      "\"No picture from ...\" message again, and no device change");

		// Restarting again brings the picture back, from frames of the new capture.
		g_announcements.clear();
		const quint64 presented_before_restart = window.stats().presented;
		window.restartCaptureForCheck();
		RunFor(2000);
		const quint64 after_restart = window.stats().presented - presented_before_restart;
		const QString live_page = current_page();
		const QString capture_field = window.statusTexts().value(0);
		Line(QStringLiteral("restart with frames: %1 presented in 2 seconds, current page %2, capture field \"%3\", "
				    "announced: %4")
			     .arg(after_restart)
			     .arg(live_page, capture_field, g_announcements.join(" | ")));
		Check(live_page == QStringLiteral("capturePicture"), "the picture page is current after the second restart");
		Line(QStringLiteral("focus on the picture page: %1").arg(FocusName(window)));
		Check(window.focusWidget() && window.focusWidget()->objectName() == QStringLiteral("capturePicture"),
		      "the picture widget has the keyboard focus once the picture page is back");
		Check((double)after_restart >= rate * 2 * 0.5, "frames were presented after the second restart");
		Check(capture_field == QStringLiteral("YAVCU test pattern, 360p 30"),
		      "the capture field reads \"YAVCU test pattern, 360p 30\" after the second restart");
		Check(g_announcements.value(0) == QStringLiteral("Starting the capture...") &&
			      g_announcements.contains(QStringLiteral("Picture shown")),
		      "a restart from the message announces \"Starting the capture...\", then \"Picture shown\"");
		Check(g_announcements.filter(QStringLiteral("Capture device changed")).isEmpty(),
		      "a plain restart after a failed device change announces no device change");

		// A device change is announced when the new capture's first frames flow, with the real size.
		const QString changed = QStringLiteral("Capture device changed to YAVCU test pattern, 640x360 at 30 fps");
		g_announcements.clear();
		window.restartAsDeviceChangeForCheck();
		RunFor(2000);
		Line(QStringLiteral("device change from the picture: current page %1, announced: %2")
			     .arg(current_page(), g_announcements.join(" | ")));
		Check(current_page() == QStringLiteral("capturePicture") && g_announcements == QStringList({changed}),
		      QStringLiteral("a device change from the picture announces only \"%1\"").arg(changed));

		// From the message page: "Starting the capture...", then the change, and no "Picture shown".
		window.restartCaptureForCheck();
		RunFor(100);
		engine.clearCapture();
		RunFor(3500);
		g_announcements.clear();
		window.restartAsDeviceChangeForCheck();
		RunFor(2000);
		Line(QStringLiteral("device change from the message: current page %1, announced: %2")
			     .arg(current_page(), g_announcements.join(" | ")));
		Check(current_page() == QStringLiteral("capturePicture") &&
			      g_announcements == QStringList({QStringLiteral("Starting the capture..."), changed}),
		      QStringLiteral("a device change from the message announces \"Starting the capture...\", then \"%1\", "
				     "and not \"Picture shown\"")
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
			if (fullscreen && zoom50 && zoom100) {
				RunFor(300);
				g_announcements.clear();
				zoom50->trigger();
				RunFor(300);
				fullscreen->trigger();
				RunFor(500);
				const bool was_fullscreen = window.isFullScreen();
				zoom50->trigger();
				fullscreen->trigger();
				RunFor(500);
				zoom100->trigger();
				RunFor(300);
				Line(QStringLiteral("fullscreen and zoom announcements: %1").arg(g_announcements.join(" | ")));
				Check(g_announcements == QStringList({QStringLiteral("Zoom 50 %"),
								      QStringLiteral("Fullscreen on. Escape leaves fullscreen."),
								      QStringLiteral("Zoom is not available in fullscreen"),
								      QStringLiteral("Fullscreen off."), QStringLiteral("Zoom 100 %")}),
				      "Zoom, Fullscreen on, Zoom in fullscreen and Fullscreen off are each announced");
				Check(was_fullscreen && !window.isFullScreen(), "the window entered fullscreen and left it again");
			}
		}
	}

	// File > Capture Device.
	QAction *device_action = window.findChild<QAction *>(QStringLiteral("captureDevice"));
	QAction *first_menu = window.menuBar()->actions().value(0);
	QMenu *file_menu = first_menu ? first_menu->menu() : nullptr;
	Check(device_action && device_action->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_D) &&
		      window.actions().contains(device_action) && file_menu && !file_menu->actions().isEmpty() &&
		      file_menu->actions().first() == device_action,
	      "File > Capture Device is the first File entry, with the shortcut Ctrl+D, also in fullscreen");
	if (device_action && !options.live) {
		// In test-pattern mode the entry must not open the dialog (or touch a device).
		bool dialog_opened = false;
		QTimer::singleShot(500, &window, [&dialog_opened] {
			if (QWidget *modal = QApplication::activeModalWidget()) {
				dialog_opened = true;
				modal->close();
			}
		});
		device_action->trigger();
		RunFor(700);
		Check(!dialog_opened && window.settings().device_id == QStringLiteral("test"),
		      "File > Capture Device does nothing in test-pattern mode");
	}

	// Audio > Volume Up, Volume Down and Mute. The test pattern has no sound: this proves the menu,
	// the settings and the announcements, not what is heard. With a real capture card an unmute
	// would play its sound and a device switch would move it, so live mode only looks at the menu.
	if (options.live) {
		QAction *audio_menu = window.menuBar()->actions().value(2);
		QAction *up = window.findChild<QAction *>("volumeUp");
		QAction *down = window.findChild<QAction *>("volumeDown");
		QAction *mute = window.findChild<QAction *>("mute");
		Check(audio_menu && audio_menu->menu() && up && down && mute,
		      "the Audio menu has Volume Up, Volume Down and Mute");
		Check(mute && mute->isChecked(), "Mute is ticked when the settings say muted");
	} else {
		QAction *up = window.findChild<QAction *>("volumeUp");
		QAction *down = window.findChild<QAction *>("volumeDown");
		QAction *mute = window.findChild<QAction *>("mute");
		Check(up && down && mute, "the Audio menu has Volume Up, Volume Down and Mute");
		if (up && down && mute) {
			Check(up->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_Up) &&
				      down->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_Down) &&
				      mute->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_M) && window.actions().contains(up) &&
				      window.actions().contains(down) && window.actions().contains(mute),
			      "Volume Up, Volume Down and Mute have the shortcuts Ctrl+Up, Ctrl+Down and Ctrl+M, also in fullscreen");
			Check(mute->isChecked(), "Mute is ticked when the settings say muted");
			Check(!mute->autoRepeat(), "holding Ctrl+M does not repeat Mute");
			QAction *fullscreen = nullptr;
			for (QAction *a : window.actions())
				if (a->shortcuts().contains(QKeySequence(Qt::Key_F11)))
					fullscreen = a;
			Check(fullscreen && !fullscreen->autoRepeat(), "holding F11 does not repeat Fullscreen");
			const int start = window.settings().volume_percent; // 100 in the check's settings
			g_announcements.clear();
			down->trigger();
			down->trigger();
			Check(window.settings().volume_percent == start - 10, "Volume Down lowers the volume by 5 each time");
			const QString lowered = QStringLiteral("Volume %1 %, muted").arg(start - 10);
			Check(window.statusBar()->currentMessage() == lowered,
			      QStringLiteral("the status bar shows \"%1\" while muted").arg(lowered));
			up->trigger();
			Check(window.settings().volume_percent == start - 5, "Volume Up raises the volume by 5");
			up->trigger();
			up->trigger();
			Check(window.settings().volume_percent == 100, "the volume stops at 100");
			Line(QStringLiteral("volume announcements: %1").arg(g_announcements.join(" | ")));
			Check(g_announcements == QStringList({"Volume 95 %, muted", "Volume 90 %, muted", "Volume 95 %, muted",
							      "Volume 100 %, muted", "Volume 100 %, muted"}),
			      "every volume step is announced with \"muted\" while muted, also a repeat at the limit");
			mute->trigger();
			Check(!window.settings().muted, "Mute toggles the setting");
			Line(QStringLiteral("unmute announcement: %1").arg(g_announcements.value(g_announcements.size() - 1)));
			Check(g_announcements.value(g_announcements.size() - 1) == QStringLiteral("Sound on, volume 100 %") &&
				      window.statusBar()->currentMessage() == QStringLiteral("Sound on, volume 100 %"),
			      "unmuting shows and announces \"Sound on, volume 100 %\"");
			g_announcements.clear();
			down->trigger();
			up->trigger();
			Line(QStringLiteral("volume announcements with sound on: %1").arg(g_announcements.join(" | ")));
			Check(g_announcements == QStringList({"Volume 95 %", "Volume 100 %"}) &&
				      window.statusBar()->currentMessage() == QStringLiteral("Volume 100 %"),
			      "with sound on a volume step shows and announces \"Volume n %\" alone");
			mute->trigger();
			Check(window.settings().muted, "Mute toggles back");
			Line(QStringLiteral("mute announcement: %1").arg(g_announcements.value(g_announcements.size() - 1)));
			Check(g_announcements.value(g_announcements.size() - 1) == QStringLiteral("Muted") &&
				      window.statusBar()->currentMessage() == QStringLiteral("Muted"),
			      "muting shows and announces \"Muted\"");

			// The clamp at 0.
			for (int i = 0; i < 21; ++i)
				down->trigger();
			const int bottom = window.settings().volume_percent;
			up->trigger();
			const int one_up = window.settings().volume_percent;
			Line(QStringLiteral("volume clamp: 21 x Volume Down from 100 gives %1, then Volume Up gives %2")
				     .arg(bottom)
				     .arg(one_up));
			Check(bottom == 0 && one_up == 5, "the volume stops at 0, and Volume Up from there gives 5");
			for (int i = 0; i < 20 && window.settings().volume_percent < 100; ++i)
				up->trigger();
			Check(window.settings().volume_percent == 100, "the volume is back at 100");
		}
	}

	// Audio > Output Device. Test-pattern mode only: choosing a device moves the sound.
	if (!options.live) {
		QMenu *devices = window.findChild<QMenu *>(QStringLiteral("outputDevice"));
		QAction *audio_menu = window.menuBar()->actions().value(2);
		Check(devices && audio_menu && audio_menu->menu() && !audio_menu->menu()->actions().isEmpty() &&
			      audio_menu->menu()->actions().first() == devices->menuAction(),
		      "Output Device is the first Audio entry, a submenu");
		if (devices) {
			emit devices->aboutToShow();
			const std::vector<AudioDevice> listed = engine.monitorDevices();
			QStringList names;
			for (const AudioDevice &d : listed)
				names << QString::fromStdString(d.name);
			Line(QStringLiteral("sound output devices: %1").arg(names.isEmpty() ? QStringLiteral("(none)")
										       : names.join(", ")));
			const QList<QAction *> entries = devices->actions();
			if (listed.empty()) {
				Check(entries.size() == 1 && !entries[0]->isEnabled() &&
					      entries[0]->text() == QStringLiteral("No sound output device"),
				      "with no sound output device the submenu shows one disabled entry \"No sound output device\"");
			} else {
				const QStringList expected_names = QStringList({QStringLiteral("Default")}) + names;
				Check(entries.size() == expected_names.size(),
				      "the Output Device submenu lists Default and every sound output device the engine reports");
				QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(devices);
				QStringList accessible;
				bool grouped = entries.size() == expected_names.size() && iface && iface->childCount() == entries.size();
				for (int i = 0; grouped && i < entries.size(); ++i) {
					QAccessibleInterface *child = iface->child(i);
					accessible << (child ? child->text(QAccessible::Name) : QString());
					grouped = entries[i]->isCheckable() && entries[i]->actionGroup() &&
						  entries[i]->actionGroup() == entries[0]->actionGroup() &&
						  entries[i]->actionGroup()->isExclusive();
				}
				Line(QStringLiteral("output device accessible names: %1").arg(accessible.join(" | ")));
				Check(grouped && accessible == expected_names,
				      "every Output Device entry is checkable, in one exclusive group, with the device name as its accessible name");
				int ticked = 0;
				for (QAction *entry : entries)
					ticked += entry->isChecked() ? 1 : 0;
				Check(ticked == 1 && !entries.isEmpty() && entries[0]->isChecked(),
				      "Default is ticked with the default settings");
			}
			if (!listed.empty() && entries.size() == (int)listed.size() + 1) {
				const QStringList expected_names = QStringList({QStringLiteral("Default")}) + names;
				g_announcements.clear();
				entries.value(1)->trigger();
				const QString chosen = QStringLiteral("Sound output: %1").arg(names[0]);
				Line(QStringLiteral("device announcement: %1").arg(g_announcements.value(g_announcements.size() - 1)));
				Check(window.settings().monitor_id == QString::fromStdString(listed[0].id) &&
					      window.settings().monitor_name == names[0] &&
					      g_announcements.value(g_announcements.size() - 1) == chosen,
				      "choosing a device stores it and announces \"Sound output: <name>\"");
				emit devices->aboutToShow(); // rebuilt: the old entries are gone
				Check(devices->actions().size() == expected_names.size() && devices->actions().value(1)->isChecked() &&
					      !devices->actions().value(0)->isChecked(),
				      "the chosen device is ticked when the submenu opens again");
				devices->actions().value(0)->trigger();
				Check(window.settings().monitor_id == QStringLiteral("default") &&
					      window.settings().monitor_name == QStringLiteral("Default") &&
					      g_announcements.value(g_announcements.size() - 1) == QStringLiteral("Sound output: Default"),
				      "choosing Default goes back to the default device");

				// The sound path itself: with the test pattern's silent audio, sound on, a device chosen
				// and Default again, then muted. The clean engine stop after the check is the assertion
				// that matters here (a monitor left behind crashes the shutdown).
				QAction *mute = window.findChild<QAction *>(QStringLiteral("mute"));
				if (mute && window.settings().muted) {
					engine.setTestPattern(640, 360, 30, true);
					RunFor(500);
					const quint64 presented_before_sound = window.stats().presented;
					mute->trigger(); // sound on
					RunFor(300);
					emit devices->aboutToShow();
					devices->actions().value(1)->trigger();
					RunFor(300);
					mute->trigger(); // muted again
					RunFor(300);
					devices->actions().value(0)->trigger(); // back to Default while muted
					const quint64 presented_with_sound = window.stats().presented - presented_before_sound;
					Line(QStringLiteral("sound path with silent audio: sound on, %1 chosen, muted, then Default; %2 frames "
							    "presented meanwhile")
						     .arg(names[0])
						     .arg(presented_with_sound));
					Check(window.settings().muted && window.settings().monitor_id == QStringLiteral("default") &&
						      presented_with_sound > 0,
					      "with silent audio, choosing a sound device while unmuted and muting again keeps the "
					      "picture flowing");
				}
			}
		}
	}

	{
		const CaptureOptions all = engine.captureOptions({});
		std::vector<const ListItem *> enabled_devices;
		for (const ListItem &d : all.devices)
			if (!d.disabled)
				enabled_devices.push_back(&d);
		QStringList device_names;
		for (const ListItem *d : enabled_devices)
			device_names << QString::fromStdString(d->label);
		Line(QStringLiteral("capture devices: %1").arg(device_names.isEmpty() ? QStringLiteral("(none)")
										 : device_names.join(", ")));

		DeviceDialog dialog(engine, CaptureConfig{}, &window);
		QComboBox *device = dialog.findChild<QComboBox *>("device");
		QComboBox *resolution = dialog.findChild<QComboBox *>("resolution");
		QComboBox *rate_list = dialog.findChild<QComboBox *>("rate");
		QComboBox *format = dialog.findChild<QComboBox *>("format");
		QCheckBox *custom_audio = dialog.findChild<QCheckBox *>("customAudio");
		QComboBox *audio_device = dialog.findChild<QComboBox *>("audioDevice");
		const bool found = device && resolution && rate_list && format && custom_audio && audio_device;
		Check(found, "the Capture Device dialog has its six controls");
		if (found) {
			Check(device->count() == (int)enabled_devices.size(),
			      "the dialog lists every enabled capture device the engine reports");
			Check(resolution->count() >= 1 && resolution->itemText(0) == QStringLiteral("Device default"),
			      "the resolution list starts with \"Device default\"");
			bool named = !custom_audio->accessibleName().isEmpty();
			for (QComboBox *box : {device, resolution, rate_list, format, audio_device})
				named = named && !box->accessibleName().isEmpty();
			Check(named, "every control in the dialog has an accessible name");

			// Every list has a label with a mnemonic whose buddy is the list.
			const QList<QLabel *> labels = dialog.findChildren<QLabel *>();
			bool labelled = custom_audio->text().contains(QLatin1Char('&'));
			for (QComboBox *box : {device, resolution, rate_list, format, audio_device}) {
				bool has = false;
				for (QLabel *label : labels)
					has = has || (label->buddy() == box && label->text().contains(QLatin1Char('&')));
				labelled = labelled && has;
			}
			Check(labelled, "every control in the dialog has a label with a mnemonic");

			// Tab order: the six controls in visual order, then OK and Cancel.
			QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
			QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
			QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
			const QList<QWidget *> visual = {device, resolution, rate_list, format, custom_audio, audio_device, ok, cancel};
			QList<QWidget *> chain;
			QWidget *w = device;
			for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
				if (visual.contains(w) && !chain.contains(w))
					chain << w;
			Check(ok && cancel && chain == visual, "the dialog's tab order follows the visual order, then OK and Cancel");

			const QString no_device_text =
				QStringLiteral("No capture device was found. Connect one and open this dialog again.");
			QLabel *no_device = dialog.findChild<QLabel *>(QStringLiteral("noDeviceMessage"));
			if (enabled_devices.empty()) {
				Check(no_device && !no_device->isHidden() && no_device->text() == no_device_text &&
					      dialog.accessibleDescription() == no_device_text,
				      "with no capture device the dialog shows the reason at the top and as its description");
				Check(!device->isEnabled() &&
					      device->accessibleDescription() == QStringLiteral("No capture device was found") &&
					      ok && !ok->isEnabled() && dialog.focusWidget() == cancel,
				      "with no capture device the device list is disabled and says \"No capture device was found\", "
				      "OK is disabled and Cancel has the focus");
			} else {
				Check(device->isEnabled() && device->accessibleDescription().isEmpty() && ok && ok->isEnabled(),
				      "with a capture device the device list and OK are enabled");
				Check(dialog.focusWidget() == device, "the device list has the focus when the dialog opens");
				Check((!no_device || no_device->isHidden()) && dialog.accessibleDescription().isEmpty(),
				      "with a capture device the dialog shows no \"No capture device\" message");
			}

			Line(QStringLiteral("audio devices in the dialog: %1").arg(audio_device->count()));
			if (audio_device->count() == 0) {
				Check(!custom_audio->isEnabled() && !custom_audio->isChecked() &&
					      custom_audio->accessibleDescription() == QStringLiteral("No other audio device was found"),
				      "with no audio device the check box is disabled, unticked, and says \"No other audio device "
				      "was found\"");
			} else {
				Check(custom_audio->isEnabled() && custom_audio->accessibleDescription().isEmpty(),
				      "with audio devices the check box is enabled");
				Check(!audio_device->isEnabled() && !audio_device->accessibleDescription().isEmpty(),
				      "the audio device list is disabled until the check box is ticked, and says why");
				custom_audio->setChecked(true);
				Check(audio_device->isEnabled() && audio_device->accessibleDescription().isEmpty(),
				      "ticking the check box enables the audio device list");
				custom_audio->setChecked(false);
			}

			if (!enabled_devices.empty()) {
				Check(dialog.config().device_id == enabled_devices[0]->value,
				      "the dialog starts on the first device when none is configured");
				Check(!dialog.deviceName().isEmpty(), "the dialog reports the chosen device's name");
			}

			// The device default has no rate or format to choose.
			if (resolution->count() >= 2)
				resolution->setCurrentIndex(1);
			resolution->setCurrentIndex(0);
			Check(dialog.config().resolution.empty(), "with \"Device default\" the dialog's choice has no resolution");
			Check(!rate_list->isEnabled() &&
				      rate_list->accessibleDescription() == QStringLiteral("Choose a resolution first") &&
				      !format->isEnabled() &&
				      format->accessibleDescription() == QStringLiteral("Choose a resolution first"),
			      "with \"Device default\" the rate and format lists are disabled and say \"Choose a resolution first\"");

			// The format list belongs to one rate: for each rate of the first resolution it must hold the
			// enabled formats the engine lists for that rate, in the same order.
			if (resolution->count() >= 2)
				resolution->setCurrentIndex(1);
			if (resolution->currentIndex() >= 1 && rate_list->count() >= 1) {
				bool all_match = rate_list->isEnabled();
				QStringList lines;
				for (int i = 0; i < rate_list->count(); ++i) {
					rate_list->setCurrentIndex(i);
					CaptureConfig partial;
					partial.device_id = device->currentData().toString().toStdString();
					partial.resolution = resolution->currentData().toString().toStdString();
					partial.frame_interval = rate_list->currentData().toLongLong();
					QStringList expected_labels, shown_labels;
					QList<int> expected_values, shown_values;
					for (const ListItem &f : engine.captureOptions(partial).video_formats) {
						if (f.disabled)
							continue;
						expected_labels << QString::fromStdString(f.label);
						expected_values << (int)f.int_value;
					}
					for (int j = 0; j < format->count(); ++j) {
						shown_labels << format->itemText(j);
						shown_values << format->itemData(j).toInt();
					}
					const bool match = shown_labels == expected_labels && shown_values == expected_values;
					lines << QStringLiteral("%1: %2 (%3)")
							 .arg(rate_list->itemText(i), shown_labels.join(", "),
							      match ? QStringLiteral("matches") : QStringLiteral("engine: ") + expected_labels.join(", "));
					all_match = all_match && match && format->isEnabled() == !expected_labels.isEmpty();
				}
				Line(QStringLiteral("formats for %1 on %2: %3")
					     .arg(resolution->currentText(), device->currentText(), lines.join("; ")));
				Check(all_match, "for each rate the format list holds the engine's enabled formats for that rate, "
						 "in the same order");
			} else {
				Line(QStringLiteral("skipped the format comparison: the first device lists no resolution with a rate"));
			}

			// The dialog keeps the engine's answers: choosing resolutions it has shown before asks nothing.
			if (resolution->count() >= 3) {
				const int opened_with = dialog.captureOptionsCalls();
				for (int pass = 0; pass < 2; ++pass) {
					resolution->setCurrentIndex(1);
					resolution->setCurrentIndex(2);
				}
				const int queries_before = dialog.captureOptionsCalls();
				resolution->setCurrentIndex(1);
				resolution->setCurrentIndex(2);
				const int again = dialog.captureOptionsCalls() - queries_before;
				Line(QStringLiteral("dialog engine queries: %1 before choosing resolutions, %2 after two rounds of %3 "
						    "and %4, %5 more for the same two again")
					     .arg(opened_with)
					     .arg(queries_before)
					     .arg(resolution->itemText(1), resolution->itemText(2))
					     .arg(again));
				Check(again == 0, "choosing the same resolutions again asks the engine nothing (the dialog keeps "
						  "the answers)");
			} else {
				Line(QStringLiteral("skipped the dialog cache check: fewer than two resolutions are listed"));
			}

			// Enter accepts and Esc cancels.
			dialog.setAttribute(Qt::WA_ShowWithoutActivating);
			auto press = [&dialog](int key) {
				dialog.show();
				RunFor(100);
				QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
				// The widget that has the focus when the dialog opens: the device list, or Cancel.
				QApplication::sendEvent(dialog.focusWidget() ? dialog.focusWidget() : &dialog, &event);
				RunFor(100);
			};
			// OK is disabled without a device, so Enter can only be checked with one.
			if (!enabled_devices.empty()) {
				dialog.setResult(QDialog::Rejected);
				press(Qt::Key_Return);
				Check(ok && ok->isDefault() && dialog.result() == QDialog::Accepted && !dialog.isVisible(),
				      "Enter accepts the dialog (OK is the default button)");
			}
			press(Qt::Key_Escape);
			Check(dialog.result() == QDialog::Rejected && !dialog.isVisible(), "Esc cancels the dialog");
		}
	}

	// Live only, after the measuring period: restarts on the same device, then the dialog's list query
	// while frames flow.
	if (options.live) {
		CheckRestarts(engine, window);
		CheckEnumeration(engine, window);
	}

	if (!options.live) {
		const IFrameSource::SourceLoss loss = engine.frames().loss();
		Line(QStringLiteral("frame loss at the end: %1 skipped, %2 late, %3 upstream gaps, graphics device lost: %4")
			     .arg(loss.skipped)
			     .arg(loss.late)
			     .arg(loss.upstream_gaps)
			     .arg(loss.device_lost ? QStringLiteral("yes") : QStringLiteral("no")));
		Check(loss.skipped == 0 && !loss.device_lost, "the frame tap skipped no frame during the check");
	}

	window.close();
	Line(QStringLiteral("windows of the check that took the keyboard focus: %1")
		     .arg(g_activations.isEmpty() ? QStringLiteral("none") : g_activations.join(QStringLiteral("; "))));
	Check(g_activations.isEmpty(), "no window of the check took the keyboard focus");
	return Finish();
}
