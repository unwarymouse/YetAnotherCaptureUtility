// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check_sections.h"
#include <QElapsedTimer>
#include <QLabel>
#include <QStackedWidget>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "app/check_harness.h"
#include "core/capture_defaults.h"
#include "core/capture_text.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RectText;
using check::RunFor;

namespace {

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
// capture field to show that size and rate. The frames are those that reached the output: presented, and with a frame rate
// limit also the ones it held back (a limit of 2 fps presents fewer than 10 frames in 5 seconds, so presents alone could not
// show that frames flow).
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
	quint64 reached_at_size = 0;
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
			const StatsSnapshot now = window.stats();
			reached_at_size = now.presented + now.limited;
			r.frames_after_ms = wait.elapsed();
		} else {
			const StatsSnapshot now = window.stats();
			if (now.presented + now.limited - reached_at_size >= 10)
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

} // namespace

namespace uicheck {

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
	const double capture_rate = window.settings().resolution.isEmpty() || window.settings().frame_interval <= 0
					    ? 0.0
					    : 10'000'000.0 / (double)window.settings().frame_interval;
	// With a frame rate limit the window shows at most the limit's rate: that is the rate the count is judged against.
	const int limit = window.settings().frame_rate_limit;
	const bool limited_rate = limit > 0 && limit < capture_rate;
	const double rate = limited_rate ? (double)limit : capture_rate;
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
	if (window.settings().resolution.isEmpty() || window.settings().frame_interval <= 0) {
		Line(QStringLiteral("enumeration frame count check skipped: the capture uses the device default, whose rate "
				    "is not known"));
		return;
	}
	if (window.frameGenerationActive()) {
		std::string monitor_name;
		double monitor_hz = 0.0;
		check::MonitorOf(window, &monitor_name, &monitor_hz);
		if (monitor_hz < rate * 2.0 * 0.97) {
			Line(QStringLiteral("enumeration frame count not judged: frame generation is on and the monitor (%1 Hz) cannot "
					    "show twice the capture rate (%2 fps), so the real frames shown are capped by the monitor")
				     .arg(monitor_hz, 0, 'f', 2)
				     .arg(rate, 0, 'f', 2));
			return;
		}
	}
	Check((double)presented >= std::floor(expected * 0.8),
	      limited_rate ? QStringLiteral("frames kept flowing during the enumerations (at least 80 % of the expected count at the "
					    "limit's %1 fps)")
				     .arg(limit)
			   : QStringLiteral("frames kept flowing during the enumerations (at least 80 % of the expected count)"));
}

} // namespace uicheck
