// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/first_run_check.h"
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include "app/check_harness.h"
#include "app/foreground_watch.h"
#include "app/viewer.h"
#include "core/check_rules.h"
#include "core/settings.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RectText;
using check::YesNo;

namespace {

constexpr int kRunMs = 8000;

QString LoadText(LoadResult result)
{
	switch (result) {
	case LoadResult::Loaded:
		return QStringLiteral("Loaded");
	case LoadResult::Missing:
		return QStringLiteral("Missing");
	case LoadResult::Bad:
		return QStringLiteral("Bad");
	case LoadResult::Unreadable:
		return QStringLiteral("Unreadable");
	}
	return QStringLiteral("(unknown)");
}

QByteArray ReadAll(const QString &path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Keeps a file of the temporary folder beside the report.
void Keep(const QString &from, const QString &to)
{
	QFile::remove(to);
	Line(QStringLiteral("kept %1 as %2: %3").arg(QFileInfo(from).fileName(), to, YesNo(QFile::copy(from, to))));
}

// The frame-count rule of the capture checks (core/check_rules.h) over the whole run: the first
// picture within 5 seconds of the start of the capture, and from it to the close at least 80 % of
// rate x that time reached the output. The rate is the chosen one, or for the device default the one
// the capture timestamps show. The loss is printed (PrintLoss), not judged, in this check.
void CheckFrameCount(const QString &run, const ViewerReport &report)
{
	const Settings &s = report.settings_at_close;
	Line(QStringLiteral("%1: %2 frames presented").arg(run).arg(report.frames_presented));
	FrameCountFigures figures;
	figures.chosen_fps = !s.resolution.isEmpty() && s.frame_interval > 0 ? 10'000'000.0 / (double)s.frame_interval : 0.0;
	figures.timestamp_interval_ns = report.capture_interval_ns;
	figures.first_picture_ms = report.first_picture_ms;
	figures.counted_s = report.first_present_ns && report.closed_ns > report.first_present_ns
				    ? (double)(report.closed_ns - report.first_present_ns) / 1e9
				    : 0.0;
	figures.presented = report.frames_presented;
	figures.output_dropped = report.output_dropped;
	figures.skipped = report.loss.skipped;
	figures.upstream_gaps = report.loss.upstream_gaps;
	figures.monitor = report.monitor;
	figures.refresh_hz = report.refresh_hz;
	figures.min_share = 0.8;
	check::Report(JudgeFrameCounts(figures, (run + QStringLiteral(": ")).toStdString()));
}

void PrintLoss(const QString &run, const ViewerReport &report)
{
	Line(check::LossLine(QStringLiteral(" in %1").arg(run), report.handed_off, report.frames_presented,
			     report.output_dropped, report.loss));
}

} // namespace

int RunFirstRunCheck(QApplication &app, const QString &report_path, const QString &device_text)
{
	if (!check::Open(report_path))
		return 1;
	const ForegroundWatch foreground_watch;

	QTemporaryDir temp;
	Check(temp.isValid() && QDir(temp.path()).isEmpty(),
	      QStringLiteral("an empty temporary data folder exists: %1").arg(temp.path()));
	if (!temp.isValid())
		return check::Finish();
	const QDir folder(temp.path());
	const QString settings_path = folder.filePath(QStringLiteral("settings.json"));
	const QString log_path = folder.filePath(QStringLiteral("yavcu.log"));
	const QString previous_log_path = folder.filePath(QStringLiteral("yavcu.previous.log"));

	ViewerOptions options;
	options.data_folder = temp.path();
	options.force_muted = true;
	options.no_activate = true;
	options.close_after_ms = kRunMs;

	// Run 1: the first start. Before it closes, the picture is kept as evidence, and the volume and
	// the window's place are changed, so run 2 can prove it restored them and did not start fresh.
	QRect default_frame;
	options.before_close = [&](MainWindow &window) {
		check::CheckPresentedPicture(window, report_path + QStringLiteral(".run1.png"), QStringLiteral("run 1: "));
		default_frame = window.frameGeometry();
		QAction *down = window.findChild<QAction *>(QStringLiteral("volumeDown"));
		if (down) {
			down->trigger();
			down->trigger();
		}
		window.move(window.pos() + QPoint(40, 40));
		window.resize(window.width() - 60, window.height() - 60);
	};
	ViewerReport first;
	const int first_code = RunViewer(app, options, &first);
	Line(QStringLiteral("run 1: exit code %1, settings file before the run: %2, load result %3")
		     .arg(first_code)
		     .arg(first.settings_existed ? QStringLiteral("existed") : QStringLiteral("did not exist"),
			  LoadText(first.load)));
	if (!first.engine_error.isEmpty()) {
		Check(false, QStringLiteral("run 1: the engine starts (%1)").arg(first.engine_error));
		Keep(log_path, report_path + QStringLiteral(".run1.log"));
		return check::Finish();
	}
	Check(first_code == 0, "run 1: the viewer ends with exit code 0");
	Check(!first.settings_existed && first.load == LoadResult::Missing,
	      "run 1: the settings file did not exist (LoadSettings returns Missing)");
	Line(QStringLiteral("run 1: first-start choice ran: %1, saved geometry applied: %2")
		     .arg(YesNo(first.first_start_choice), YesNo(first.geometry_restored)));
	Check(first.first_start_choice && !first.geometry_restored,
	      "run 1: the first-start choice ran and the default size was used");
	Line(QStringLiteral("run 1: device chosen: %1, resolution %2, interval %3")
		     .arg(first.device_name.isEmpty() ? QStringLiteral("(none)") : first.device_name,
			  first.settings_at_close.resolution.isEmpty() ? QStringLiteral("device default")
								       : first.settings_at_close.resolution)
		     .arg(first.settings_at_close.frame_interval));
	Check(!first.device_name.isEmpty(), "run 1: a capture device was chosen");
	if (!device_text.isEmpty())
		Check(first.device_name.contains(device_text, Qt::CaseInsensitive),
		      QStringLiteral("run 1: the chosen device's name contains \"%1\"").arg(device_text));
	Line(QStringLiteral("run 1: window frame at the default size %1, after the move and resize %2, screen available %3")
		     .arg(RectText(default_frame), RectText(first.frame_geometry), RectText(first.screen_available)));
	Check(first.screen_available.isValid() && first.screen_available.contains(default_frame) &&
		      first.screen_available.contains(first.frame_geometry),
	      "run 1: the window fits inside the available geometry of the screen it opened on");
	Check(default_frame.isValid() && first.frame_geometry != default_frame,
	      "run 1: before closing, the window was moved and resized away from the default");
	CheckFrameCount(QStringLiteral("run 1"), first);
	PrintLoss(QStringLiteral("run 1"), first);

	Settings saved;
	const LoadResult saved_load = LoadSettings(settings_path, &saved);
	Line(QStringLiteral("run 1: after closing, settings.json exists: %1, load result %2, device %3 (%4), "
			    "resolution %5, interval %6, volume %7")
		     .arg(YesNo(QFileInfo::exists(settings_path)), LoadText(saved_load), saved.device_name, saved.device_id,
			  saved.resolution)
		     .arg(saved.frame_interval)
		     .arg(saved.volume_percent));
	Check(saved_load == LoadResult::Loaded && saved.device_id == first.settings_at_close.device_id &&
		      !saved.device_id.isEmpty() && saved.device_name == first.device_name &&
		      saved.resolution == first.settings_at_close.resolution &&
		      saved.frame_interval == first.settings_at_close.frame_interval,
	      "run 1: settings.json loads as Loaded with the chosen device, resolution and rate");
	Check(saved.volume_percent == 90, "run 1: the volume saved after two Volume Down steps from 100 is 90");
	const QByteArray first_log = ReadAll(log_path);
	Line(QStringLiteral("run 1: yavcu.log exists: %1, %2 bytes").arg(YesNo(QFileInfo::exists(log_path))).arg(first_log.size()));
	Check(!first_log.isEmpty(), "run 1: yavcu.log exists and is not empty");
	Keep(log_path, report_path + QStringLiteral(".run1.log"));

	// Between the runs nothing is edited; what was saved is recorded.
	Line(QStringLiteral("saved: device %1, geometry %2 bytes, volume %3, muted %4")
		     .arg(saved.device_name)
		     .arg(saved.window_geometry.size())
		     .arg(saved.volume_percent)
		     .arg(YesNo(saved.muted)));

	// Run 2: the same folder, nothing changed before it closes; its picture is kept too.
	options.before_close = [&](MainWindow &window) {
		check::CheckPresentedPicture(window, report_path + QStringLiteral(".run2.png"), QStringLiteral("run 2: "));
	};
	ViewerReport second;
	const int second_code = RunViewer(app, options, &second);
	Line(QStringLiteral("run 2: exit code %1, load result %2").arg(second_code).arg(LoadText(second.load)));
	if (!second.engine_error.isEmpty()) {
		Check(false, QStringLiteral("run 2: the engine starts (%1)").arg(second.engine_error));
		Keep(log_path, report_path + QStringLiteral(".run2.log"));
		return check::Finish();
	}
	Check(second_code == 0, "run 2: the viewer ends with exit code 0");
	Check(second.settings_existed && second.load == LoadResult::Loaded, "run 2: the settings load as Loaded");
	Line(QStringLiteral("run 2: first-start choice ran: %1, saved geometry applied: %2")
		     .arg(YesNo(second.first_start_choice), YesNo(second.geometry_restored)));
	Check(!second.first_start_choice, "run 2: no first-start choice ran");
	Line(QStringLiteral("run 2: device %1 (%2), resolution %3, interval %4, volume %5, muted %6")
		     .arg(second.settings_at_close.device_name, second.settings_at_close.device_id,
			  second.settings_at_close.resolution)
		     .arg(second.settings_at_close.frame_interval)
		     .arg(second.settings_at_close.volume_percent)
		     .arg(YesNo(second.settings_at_close.muted)));
	Check(second.settings_at_close.device_id == saved.device_id && second.device_name == saved.device_name &&
		      second.settings_at_close.resolution == saved.resolution &&
		      second.settings_at_close.frame_interval == saved.frame_interval,
	      "run 2: the window's device, resolution and rate equal the saved ones");
	Check(second.settings_at_close.volume_percent == 90 && second.settings_at_close.muted == saved.muted,
	      "run 2: the volume is the saved 90 and the mute equals the saved one");
	Line(QStringLiteral("run 2: window frame %1 (run 1 closed at %2, the default was %3), saved geometry the same bytes "
			    "again: %4")
		     .arg(RectText(second.frame_geometry), RectText(first.frame_geometry), RectText(default_frame),
			  YesNo(second.settings_at_close.window_geometry == saved.window_geometry)));
	Check(second.geometry_restored && !saved.window_geometry.isEmpty() &&
		      second.frame_geometry == first.frame_geometry && second.frame_geometry != default_frame,
	      "run 2: the saved geometry was applied: the window's frame equals the one run 1 saved, not the default");
	CheckFrameCount(QStringLiteral("run 2"), second);
	PrintLoss(QStringLiteral("run 2"), second);
	const QByteArray previous_log = ReadAll(previous_log_path);
	Line(QStringLiteral("run 2: yavcu.previous.log exists: %1, %2 bytes, the same as run 1's log: %3")
		     .arg(YesNo(QFileInfo::exists(previous_log_path)))
		     .arg(previous_log.size())
		     .arg(YesNo(previous_log == first_log)));
	Check(!previous_log.isEmpty() && previous_log == first_log, "run 2: the previous log was kept as yavcu.previous.log");
	Keep(log_path, report_path + QStringLiteral(".run2.log"));
	Keep(settings_path, report_path + QStringLiteral(".settings.json"));
	check::RunFor(100); // deliver the last foreground events
	check::CheckForeground(foreground_watch);
	return check::Finish();
}
