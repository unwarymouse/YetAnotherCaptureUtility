// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/check_harness.h"
#include <windows.h>
#include <QAccessible>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QScreen>
#include <QTimer>
#include <cstdio>
#include <vector>
#include "app/background_windows.h"
#include "app/foreground_watch.h"
#include "core/crop.h"
#include "core/foreground_guard.h"
#include "core/geometry.h"
#include "engine/check_silence.h"
#include "ui/main_window.h"

namespace check {
namespace {

QFile *g_report = nullptr;
int g_failures = 0;
int g_announcement_events = 0;
QAccessible::UpdateHandler g_previous_handler = nullptr;
bool g_recording = false;
yavcu::ForegroundGuard *g_guard = nullptr;

void CountAnnouncements(QAccessibleEvent *event)
{
	// The program sends no announcements. If one ever slipped through it is counted here and not passed
	// on, so a check does not talk over the owner's screen reader.
	if (event->type() == QAccessible::Announcement) {
		++g_announcement_events;
		return;
	}
	// Other events go to the previous handler; with none installed (the usual case) they are dropped,
	// so the check also keeps them from the platform.
	if (g_previous_handler)
		g_previous_handler(event);
}

} // namespace

bool Open(const QString &report_path)
{
	auto *file = new QFile(report_path);
	if (!file->open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
		std::fprintf(stderr, "The report file %s could not be opened.\n", report_path.toUtf8().constData());
		delete file;
		return false;
	}
	g_report = file;
	g_failures = 0;
	g_announcement_events = 0;
	g_previous_handler = QAccessible::installUpdateHandler(&CountAnnouncements);
	g_recording = true;
	return true;
}

void Line(const QString &text)
{
	const QByteArray utf8 = text.toUtf8();
	ForegroundWatch::setContext(utf8.toStdString());
	std::printf("%s\n", utf8.constData());
	if (g_report) {
		g_report->write(utf8);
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

int Finish()
{
	// The foreground guard's line and check, which covers the whole check, before the result.
	if (const BackgroundWindows *windows = BackgroundWindows::current())
		Line(windows->summary());
	if (yavcu::ForegroundGuard *guard = g_guard) {
		g_guard = nullptr;
		CheckForegroundGuard(*guard);
	}
	// Plan 22: whether the check's sound was silent, and how many buffers were made silent; nothing in the live check.
	const std::string sound = yavcu::CheckSoundLine();
	if (!sound.empty())
		Line(QString::fromStdString(sound));
	Line(g_failures ? QStringLiteral("RESULT: FAIL") : QStringLiteral("RESULT: PASS"));
	delete g_report;
	g_report = nullptr;
	if (g_recording)
		QAccessible::installUpdateHandler(g_previous_handler);
	g_previous_handler = nullptr;
	g_recording = false;
	return g_failures ? 1 : 0;
}

void RunFor(int ms)
{
	QEventLoop loop;
	QTimer::singleShot(ms, &loop, &QEventLoop::quit);
	loop.exec();
}

QString RectText(const QRect &r)
{
	return QStringLiteral("%1x%2 at (%3,%4)").arg(r.width()).arg(r.height()).arg(r.x()).arg(r.y());
}

QString YesNo(bool value)
{
	return value ? QStringLiteral("yes") : QStringLiteral("no");
}

int AnnouncementEvents()
{
	return g_announcement_events;
}

QString LossLine(const QString &label, quint64 handed_off, quint64 presented, quint64 output_dropped,
		 const yavcu::IFrameSource::SourceLoss &loss)
{
	return QStringLiteral("loss%1: %2 handed off, %3 presented, %4 dropped by the output, %5 skipped, %6 late, "
			      "%7 upstream gaps")
		.arg(label)
		.arg(handed_off)
		.arg(presented)
		.arg(output_dropped)
		.arg(loss.skipped)
		.arg(loss.late)
		.arg(loss.upstream_gaps);
}

QString DisplayLine(const yavcu::StatsSnapshot &stats)
{
	return QStringLiteral("display: %1 presents timed on the screen, %2 missed, interval %3 ms, jitter %4 ms, "
			      "pickup to screen %5 ms, %6 waits timed out")
		.arg(stats.displayed)
		.arg(stats.display_missed)
		.arg(stats.display_interval_ms, 0, 'f', 2)
		.arg(stats.display_jitter_ms, 0, 'f', 2)
		.arg(stats.display_delay_ms, 0, 'f', 2)
		.arg(stats.pace_timeouts);
}

void CheckForeground(const ForegroundWatch &watch)
{
	QStringList taken;
	for (const std::string &a : watch.activations())
		taken << QString::fromStdString(a);
	Line(QStringLiteral("windows of the check that took the keyboard focus: %1")
		     .arg(taken.isEmpty() ? QStringLiteral("none") : taken.join(QStringLiteral("; "))));
	Check(watch.installed() && taken.isEmpty(), QStringLiteral("no window of the check took the keyboard focus"));
}

void UseForegroundGuard(yavcu::ForegroundGuard *guard)
{
	g_guard = guard;
}

void CheckForegroundGuard(yavcu::ForegroundGuard &guard)
{
	const yavcu::ForegroundGuard::Result result = guard.finish();
	Line(QString::fromStdString(result.line));
	Check(result.passed, QString::fromLatin1(yavcu::ForegroundGuard::kCheckText));
}

namespace {

// The picture widget's client size in pixels (the size its back buffer must have).
QSize PictureWidgetPixels(MainWindow &window)
{
	RECT client = {};
	if (QWidget *picture = window.findChild<QWidget *>(QStringLiteral("capturePicture")))
		GetClientRect(reinterpret_cast<HWND>(picture->winId()), &client);
	return QSize((int)client.right, (int)client.bottom);
}

void CheckSizes(const QString &label, const QSize &widget, uint32_t width, uint32_t height)
{
	Line(QStringLiteral("%1picture widget %2x%3 pixels, presented picture %4x%5")
		     .arg(label)
		     .arg(widget.width())
		     .arg(widget.height())
		     .arg(width)
		     .arg(height));
	Check(widget.width() == (int)width && widget.height() == (int)height,
	      QStringLiteral("%1the presented picture has the picture widget's size in pixels").arg(label));
}

} // namespace

void CheckPictureSize(MainWindow &window, const QString &label)
{
	std::vector<uint8_t> bgra;
	uint32_t width = 0, height = 0;
	if (!window.captureFrameForCheck(&bgra, &width, &height, 3000) || !width || !height) {
		Line(QStringLiteral("%1presented picture: no frame was captured within 3 seconds").arg(label));
		Check(false, QStringLiteral("%1the presented picture has the picture widget's size in pixels").arg(label));
		return;
	}
	CheckSizes(label, PictureWidgetPixels(window), width, height);
}

void CheckPresentedPicture(MainWindow &window, const QString &png_path, const QString &label)
{
	// An older picture must not stand in for this one if the capture or the save fails.
	QFile::remove(png_path);
	std::vector<uint8_t> bgra;
	uint32_t width = 0, height = 0;
	const bool captured = window.captureFrameForCheck(&bgra, &width, &height, 3000) && width && height;
	if (!captured) {
		Line(QStringLiteral("%1presented picture: no frame was captured within 3 seconds").arg(label));
		Check(false, QStringLiteral("%1the presented picture is not blank").arg(label));
		return;
	}
	const QImage image(bgra.data(), (int)width, (int)height, (int)width * 4, QImage::Format_RGB32);
	const bool saved = image.save(png_path, "PNG");

	// The picture area: where the source picture is drawn inside the back buffer (without the bars). It is the
	// cropped size that is fitted, so a check run with a crop judges the picture and not the bars.
	const QSize source = window.sourceSize();
	yavcu::Rect area = {0, 0, (int)width, (int)height};
	if (source.width() > 0 && source.height() > 0) {
		const yavcu::Size shown = yavcu::CroppedSize(window.crop(), source.width(), source.height());
		area = yavcu::FitRect(shown.w, shown.h, (int)width, (int)height, window.settings().keep_aspect);
	}
	double sum = 0.0;
	quint64 count = 0;
	bool one_colour = true;
	const uint8_t *first = nullptr;
	for (int y = area.y; y < area.y + area.h; ++y) {
		for (int x = area.x; x < area.x + area.w; ++x) {
			const uint8_t *p = bgra.data() + ((size_t)y * width + (size_t)x) * 4;
			if (!first)
				first = p;
			else if (p[0] != first[0] || p[1] != first[1] || p[2] != first[2])
				one_colour = false;
			sum += 0.0722 * p[0] + 0.7152 * p[1] + 0.2126 * p[2];
			++count;
		}
	}
	Line(QStringLiteral("%1presented picture %2x%3, picture area %4x%5 at (%6,%7), mean brightness %8 of 255, "
			    "one colour: %9, saved as %10: %11")
		     .arg(label)
		     .arg(width)
		     .arg(height)
		     .arg(area.w)
		     .arg(area.h)
		     .arg(area.x)
		     .arg(area.y)
		     .arg(count ? sum / (double)count : 0.0, 0, 'f', 1)
		     .arg(YesNo(one_colour), QDir::toNativeSeparators(png_path), YesNo(saved)));
	Check(count > 0 && !one_colour, QStringLiteral("%1the presented picture is not blank").arg(label));
	Check(saved, QStringLiteral("%1the presented picture was saved as %2").arg(label, QDir::toNativeSeparators(png_path)));

	// The back buffer must have the picture widget's own size; a smaller one is stretched to it, blurred.
	CheckSizes(label, PictureWidgetPixels(window), width, height);
}

ChildRun RunChild(const QStringList &arguments, const QString &out_path)
{
	QFile::remove(out_path);
	QProcess child;
	child.start(QCoreApplication::applicationFilePath(), arguments);
	ChildRun run;
	run.started = child.waitForStarted(30000);
	run.finished = run.started && child.waitForFinished(60000);
	if (run.started && !run.finished) {
		child.kill();
		child.waitForFinished(5000);
	}
	run.code = child.exitCode();
	QFile file(out_path);
	if (file.open(QIODevice::ReadOnly))
		run.lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	return run;
}

void PrintChild(const ChildRun &run, const QString &label)
{
	const QString how = !run.started ? QStringLiteral("did not start")
			    : run.finished ? QStringLiteral("ended")
					   : QStringLiteral("timed out");
	Line(QStringLiteral("%1: %2, exit code %3").arg(label, how).arg(run.code));
	for (const QString &line : run.lines)
		Line(QStringLiteral("  %1").arg(line));
}

void Report(const std::vector<yavcu::RuleLine> &lines)
{
	for (const yavcu::RuleLine &line : lines) {
		const QString text = QString::fromStdString(line.text);
		if (line.kind == yavcu::RuleLine::Kind::Info)
			Line(text);
		else
			Check(line.kind == yavcu::RuleLine::Kind::Pass, text);
	}
}

void MonitorOf(const QWidget &window, std::string *name, double *refresh_hz)
{
	const QScreen *screen = window.screen();
	*name = screen ? screen->name().toStdString() : std::string();
	if (screen && screen == QGuiApplication::primaryScreen())
		*name += " (primary)";
	*refresh_hz = screen ? screen->refreshRate() : 0.0;
}

} // namespace check
