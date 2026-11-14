// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check.h"
#include <QAccessible>
#include <QAction>
#include <QEventLoop>
#include <QFile>
#include <QLabel>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include "core/capture_defaults.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "ui/main_window.h"

using namespace yavcu;

namespace {

QFile *g_report = nullptr;
int g_failures = 0;
QStringList g_announcements; // screen reader announcements the window raised
QAccessible::UpdateHandler g_previous_handler = nullptr;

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

// Records announcements instead of passing them to the platform, so the check does not talk over
// the owner's screen reader. Other events go on as before.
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

int Finish()
{
	Line(g_failures ? QStringLiteral("RESULT: FAIL") : QStringLiteral("RESULT: PASS"));
	g_report = nullptr;
	QAccessible::installUpdateHandler(g_previous_handler);
	g_previous_handler = nullptr;
	return g_failures ? 1 : 0;
}

// Chooses the device's capture size and rate the way a first start does, skipping disabled entries.
void ChooseFormat(const Engine &engine, Settings *settings)
{
	CaptureConfig config;
	config.device_id = settings->device_id.toStdString();
	std::vector<std::string> resolutions;
	for (const ListItem &r : engine.captureOptions(config).resolutions)
		if (!r.disabled)
			resolutions.push_back(r.value);
	config.resolution = PickDefaultResolution(resolutions);
	std::vector<int64_t> intervals;
	if (!config.resolution.empty())
		for (const ListItem &r : engine.captureOptions(config).frame_intervals)
			if (!r.disabled)
				intervals.push_back(r.int_value);
	if (intervals.empty()) {
		Line(QStringLiteral("no enabled frame rate for %1; using the device default")
			     .arg(config.resolution.empty() ? QStringLiteral("any size")
							    : QString::fromStdString(config.resolution)));
		config.resolution.clear();
	}
	settings->resolution = QString::fromStdString(config.resolution);
	settings->frame_interval = PickDefaultInterval(intervals);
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

	QTemporaryDir temp;
	Settings settings;
	settings.muted = true; // checks stay silent

	if (options.live) {
		const CaptureOptions all = engine.captureOptions({});
		for (const ListItem &device : all.devices) {
			if (device.disabled)
				continue;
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
		ChooseFormat(engine, &settings);
		Line(QStringLiteral("device: %1, %2, interval %3")
			     .arg(settings.device_name, settings.resolution)
			     .arg(settings.frame_interval));
	}

	MainWindow window(engine, settings, temp.filePath("settings.json"), temp.path(), !options.live);
	window.setAttribute(Qt::WA_ShowWithoutActivating); // never take the keyboard focus from the owner
	window.show();
	RunFor(2000); // warm up
	const StatsSnapshot before = window.stats();
	const uint64_t skipped_before = engine.tap().skipped();
	RunFor(options.seconds * 1000);
	const StatsSnapshot after = window.stats();
	const quint64 presented = after.presented - before.presented;
	// Frames the output stage dropped plus frames the frame tap picked up but could not publish.
	const quint64 dropped = (after.dropped - before.dropped) + (engine.tap().skipped() - skipped_before);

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
	Check(status.size() == 6 && !status.contains(QString()), "none of the six status bar fields is empty");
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

	// The capture message: a screen reader must read the message itself, not a fixed name.
	QLabel *message = window.findChild<QLabel *>(QStringLiteral("captureMessage"));
	QAccessibleInterface *message_iface = message ? QAccessible::queryAccessibleInterface(message) : nullptr;
	const QString message_name = message_iface ? message_iface->text(QAccessible::Name) : QString();
	Line(QStringLiteral("capture message: text \"%1\", accessible name \"%2\"")
		     .arg(message ? message->text() : QStringLiteral("(missing)"), message_name));
	Check(message && message_name == message->text() && message_name != QStringLiteral("Capture status"),
	      "the capture message's accessible name is its text");

	// View > Announce Status.
	QAction *announce = window.findChild<QAction *>(QStringLiteral("announceStatus"));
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
		// A restart (a device change) must show the picture again, from frames of the new capture.
		const quint64 presented_before_restart = window.stats().presented;
		window.restartCaptureForCheck();
		RunFor(2000);
		const quint64 after_restart = window.stats().presented - presented_before_restart;
		auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
		const QString current = stack && stack->currentWidget() ? stack->currentWidget()->objectName()
									: QStringLiteral("(none)");
		Line(QStringLiteral("restart: %1 presented in 2 seconds, current page %2").arg(after_restart).arg(current));
		Check(current == QStringLiteral("capturePicture"), "the picture page is current after a restart");
		Check((double)after_restart >= rate * 2 * 0.5, "frames were presented after the restart");
	}

	window.close();
	return Finish();
}
