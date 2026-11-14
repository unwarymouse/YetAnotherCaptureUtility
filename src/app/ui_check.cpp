// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check.h"
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include "core/capture_defaults.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "ui/main_window.h"

using namespace yavcu;

namespace {

QFile *g_report = nullptr;
int g_failures = 0;

void Line(const QString &text)
{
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

int Finish()
{
	Line(g_failures ? QStringLiteral("RESULT: FAIL") : QStringLiteral("RESULT: PASS"));
	g_report = nullptr;
	return g_failures ? 1 : 0;
}

} // namespace

int RunUiCheck(Engine &engine, const UiCheckOptions &options)
{
	g_failures = 0;
	QFile report(options.report_path);
	if (report.open(QIODevice::WriteOnly | QIODevice::Text))
		g_report = &report;

	QTemporaryDir temp;
	Settings settings;
	settings.muted = true; // checks stay silent

	if (options.live) {
		const CaptureOptions all = engine.captureOptions({});
		for (const ListItem &device : all.devices) {
			const QString name = QString::fromStdString(device.label);
			if (options.device_text.isEmpty() || name.contains(options.device_text, Qt::CaseInsensitive)) {
				settings.device_id = QString::fromStdString(device.value);
				settings.device_name = name;
				break;
			}
		}
		Check(!settings.device_id.isEmpty(),
		      QStringLiteral("a capture device matching \"%1\" is present").arg(options.device_text));
		if (settings.device_id.isEmpty())
			return Finish();
		CaptureConfig config;
		config.device_id = settings.device_id.toStdString();
		std::vector<std::string> resolutions;
		for (const ListItem &r : engine.captureOptions(config).resolutions)
			resolutions.push_back(r.value);
		config.resolution = PickDefaultResolution(resolutions);
		std::vector<int64_t> intervals;
		for (const ListItem &r : engine.captureOptions(config).frame_intervals)
			intervals.push_back(r.int_value);
		settings.resolution = QString::fromStdString(config.resolution);
		settings.frame_interval = PickDefaultInterval(intervals);
		Line(QStringLiteral("device: %1, %2, interval %3")
			     .arg(settings.device_name, settings.resolution)
			     .arg(settings.frame_interval));
	}

	MainWindow window(engine, settings, temp.filePath("settings.json"), temp.path(), !options.live);
	window.show();
	RunFor(2000); // warm up
	const StatsSnapshot before = window.stats();
	RunFor(options.seconds * 1000);
	const StatsSnapshot after = window.stats();
	const quint64 presented = after.presented - before.presented;
	const quint64 dropped = after.dropped - before.dropped;

	const QStringList status = window.statusTexts();
	Line(QStringLiteral("title: %1").arg(window.windowTitle()));
	Line(QStringLiteral("menus: %1").arg(window.menuTitles().join(", ")));
	Line(QStringLiteral("status: %1").arg(status.join(" | ")));
	Line(QStringLiteral("%1 seconds: %2 presented, %3 dropped, jitter %4 ms, delay %5 ms")
		     .arg(options.seconds)
		     .arg(presented)
		     .arg(dropped)
		     .arg(after.jitter_ms, 0, 'f', 2)
		     .arg(after.delay_ms, 0, 'f', 2));

	Check(window.windowTitle() == QStringLiteral("Yet Another Video Capture Utility"), "the window title is correct");
	Check(window.menuTitles() == QStringList({"File", "View", "Help"}), "the menus are File, View, Help");
	Check(status.size() == 6, "the status bar has six fields");
	if (status.size() == 6) {
		Check(status[2] == QStringLiteral("Frame gen: off"), "the frame generation field reads \"Frame gen: off\"");
		Check(status[3] == QStringLiteral("Direct3D 11"), "the renderer field reads \"Direct3D 11\"");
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

	window.close();
	return Finish();
}
