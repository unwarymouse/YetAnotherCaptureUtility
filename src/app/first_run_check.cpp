// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/first_run_check.h"
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QTemporaryDir>
#include "app/check_harness.h"
#include "app/foreground_watch.h"
#include "app/viewer.h"
#include "core/check_rules.h"
#include "core/renderer.h"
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
	const QString settings_path = folder.filePath(QStringLiteral("yavcu.ini"));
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
		// Plan 16: run 2 must start on the Direct3D 12 chosen here.
		if (QAction *d3d12 = window.findChild<QAction *>(QStringLiteral("renderer12")))
			d3d12->trigger();
		// Plan 18: run 2 must start with Driver frame generation chosen here (its notice is recorded, not shown).
		if (QAction *driver = window.findChild<QAction *>(QStringLiteral("frameGen6")))
			driver->trigger();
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
	// Plan 18: choosing Driver before the close recorded its notice, once (a check's window records the text instead of a box).
	int run1_driver_notices = 0;
	for (const QString &notice : first.notices)
		if (notice.contains(QStringLiteral("Driver frame generation shows real frames")))
			++run1_driver_notices;
	Line(QStringLiteral("run 1: Driver notices recorded: %1 (of %2 notices)").arg(run1_driver_notices).arg(first.notices.size()));
	Check(run1_driver_notices == 1, "run 1: exactly one Driver notice was recorded");

	Settings saved;
	const LoadResult saved_load = LoadSettings(settings_path, &saved);
	Line(QStringLiteral("run 1: after closing, yavcu.ini exists: %1, load result %2, device %3 (%4), "
			    "resolution %5, interval %6, volume %7")
		     .arg(YesNo(QFileInfo::exists(settings_path)), LoadText(saved_load), saved.device_name, saved.device_id,
			  saved.resolution)
		     .arg(saved.frame_interval)
		     .arg(saved.volume_percent));
	Check(saved_load == LoadResult::Loaded && saved.device_id == first.settings_at_close.device_id &&
		      !saved.device_id.isEmpty() && saved.device_name == first.device_name &&
		      saved.resolution == first.settings_at_close.resolution &&
		      saved.frame_interval == first.settings_at_close.frame_interval,
	      "run 1: yavcu.ini loads as Loaded with the chosen device, resolution and rate");
	Check(saved.volume_percent == 90, "run 1: the volume saved after two Volume Down steps from 100 is 90");
	Line(QStringLiteral("run 1: Driver notice flag saved: %1").arg(YesNo(saved.framegen_driver_notice_shown)));
	Check(saved.framegen_driver_notice_shown, "run 1: yavcu.ini has the Driver notice's flag set (it is shown once)");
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
	QString run2_renderer_field;
	bool run2_d3d12_ticked = false;
	bool run2_driver_ticked = false;
	options.before_close = [&](MainWindow &window) {
		check::CheckPresentedPicture(window, report_path + QStringLiteral(".run2.png"), QStringLiteral("run 2: "));
		const QStringList status = window.statusTexts();
		run2_renderer_field = status.size() == 6 ? status[3] : QString();
		const QAction *d3d12 = window.findChild<QAction *>(QStringLiteral("renderer12"));
		run2_d3d12_ticked = d3d12 && d3d12->isChecked();
		const QAction *driver = window.findChild<QAction *>(QStringLiteral("frameGen6"));
		run2_driver_ticked = driver && driver->isChecked();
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
	Line(QStringLiteral("run 2: renderer setting %1, Direct3D 12 ticked %2, Renderer field %3")
		     .arg(QString::fromLatin1(RendererIniValue(second.settings_at_close.renderer)), YesNo(run2_d3d12_ticked),
			  run2_renderer_field));
	Check(saved.renderer == Renderer::D3D12 && second.settings_at_close.renderer == Renderer::D3D12 && run2_d3d12_ticked &&
		      run2_renderer_field == QStringLiteral("Direct3D 12"),
	      "run 2: the renderer is the saved Direct3D 12 (ticked, and the Renderer field reads it)");
	Line(QStringLiteral("run 2: frame generation setting %1, Driver ticked %2")
		     .arg(QString::fromLatin1(FrameGenModeName(second.settings_at_close.framegen_mode)), YesNo(run2_driver_ticked)));
	Check(saved.framegen_mode == FrameGenMode::Driver && second.settings_at_close.framegen_mode == FrameGenMode::Driver &&
		      run2_driver_ticked,
	      "run 2: the frame generation mode is the saved Driver (the entry is ticked)");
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
	// Runs 3 to 5 start from what run 2 saved. Each checks one rule of the preferred display.
	const int screen_count = (int)QGuiApplication::screens().size();
	Line(QStringLiteral("screens: %1 connected").arg(screen_count));
	// Where a run's window stood: on the primary screen or not, and whether its frame fits the screen.
	auto check_screen = [](const QString &run, const ViewerReport &report, bool expect_primary) {
		const bool primary = report.monitor.find("(primary)") != std::string::npos;
		Line(QStringLiteral("%1: window on %2, frame %3, screen available %4")
			     .arg(run, QString::fromStdString(report.monitor), RectText(report.frame_geometry),
				  RectText(report.screen_available)));
		Check(primary == expect_primary,
		      QStringLiteral("%1: the window is on %2").arg(run, expect_primary ? QStringLiteral("the primary screen")
											  : QStringLiteral("another screen")));
		Check(report.screen_available.contains(report.frame_geometry),
		      QStringLiteral("%1: the window's frame lies inside its screen").arg(run));
	};

	// Run 3: the file says Display 1; before closing, Display 2 is chosen in the View menu.
	Settings edited;
	Check(LoadSettings(settings_path, &edited) == LoadResult::Loaded, "run 3: the saved settings load");
	edited.preferred_display = 1;
	Check(SaveSettings(settings_path, edited), "run 3: preferred=1 is written to yavcu.ini");
	// The window must start on the primary screen (Display 1) and, once Display 2 is chosen, follow at once:
	// on another screen when there is one, else it stays on the primary one.
	bool third_started_on_primary = false;
	options.before_close = [&](MainWindow &window) {
		third_started_on_primary = window.screen() == QGuiApplication::primaryScreen();
		QAction *choice = window.findChild<QAction *>(QStringLiteral("preferredDisplay2"));
		Check(choice != nullptr, "run 3: the View menu has the Display 2 choice");
		if (choice)
			choice->trigger();
	};
	ViewerReport third;
	const int third_code = RunViewer(app, options, &third);
	Check(third_code == 0 && third.engine_error.isEmpty(), "run 3: the viewer ends with exit code 0");
	Check(third_started_on_primary, "run 3: preferred=1 from the file: the window started on the primary screen");
	check_screen(QStringLiteral("run 3 (Display 2 chosen in the menu)"), third, screen_count < 2);
	Check(third.geometry_restored, "run 3: the saved geometry was restored, then moved onto the preferred display");
	Check(third.settings_at_close.preferred_display == 2, "run 3: choosing Display 2 in the menu changed the setting");
	Settings after_menu;
	Check(LoadSettings(settings_path, &after_menu) == LoadResult::Loaded && after_menu.preferred_display == 2,
	      "run 3: yavcu.ini says preferred=2 after the menu choice");
	PrintLoss(QStringLiteral("run 3"), third);

	// Run 4: nothing edited, Display 2 from the file. With one screen it is the primary screen.
	options.before_close = nullptr;
	ViewerReport fourth;
	const int fourth_code = RunViewer(app, options, &fourth);
	Check(fourth_code == 0 && fourth.engine_error.isEmpty(), "run 4: the viewer ends with exit code 0");
	check_screen(QStringLiteral("run 4 (Display 2)"), fourth, screen_count < 2);
	Check(fourth.settings_at_close.preferred_display == 2, "run 4: preferred=2 was restored from yavcu.ini");
	PrintLoss(QStringLiteral("run 4"), fourth);

	// Run 5: yavcu.ini is read-only, so the window cannot save: it says so and the file stays as it was.
	Check(QFile::setPermissions(settings_path, QFileDevice::ReadOwner), "run 5: yavcu.ini is made read-only");
	const QByteArray before_readonly = ReadAll(settings_path);
	ViewerReport fifth;
	const int fifth_code = RunViewer(app, options, &fifth);
	const bool left_alone = ReadAll(settings_path) == before_readonly;
	QFile::setPermissions(settings_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner); // so the folder can go
	Check(fifth_code == 0 && fifth.engine_error.isEmpty(), "run 5: the viewer ends with exit code 0");
	Check(fifth.load == LoadResult::Loaded, "run 5: the read-only file still loads");
	Check(fifth.save_failure_shown, "run 5: the window said the settings could not be saved");
	// Said in a message box, once: a check's window records the text instead of opening the box.
	QString notices_text = fifth.notices.join(QStringLiteral(" | "));
	notices_text.replace(QLatin1Char('\n'), QLatin1Char(' '));
	Line(QStringLiteral("run 5: notices recorded: %1").arg(notices_text));
	Check(fifth.notices.size() == 1 && fifth.notices[0].startsWith(QStringLiteral("The settings could not be saved.")),
	      "run 5: the notice \"The settings could not be saved.\" was shown once, as a message box");
	Check(left_alone, "run 5: yavcu.ini is unchanged");
	PrintLoss(QStringLiteral("run 5"), fifth);

	Keep(settings_path, report_path + QStringLiteral(".settings.ini"));
	Line(QStringLiteral("announcement events during the check: %1 (accessibility active: %2)")
		     .arg(check::AnnouncementEvents())
		     .arg(check::YesNo(QAccessible::isActive())));
	Check(check::AnnouncementEvents() == 0, "the program sent no announcement to a screen reader");
	check::RunFor(100); // deliver the last foreground events
	check::CheckForeground(foreground_watch);
	return check::Finish();
}
