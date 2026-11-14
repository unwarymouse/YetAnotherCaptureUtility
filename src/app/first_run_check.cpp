// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/first_run_check.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cstdio>
#include "app/viewer.h"
#include "core/settings.h"

using namespace yavcu;

namespace {

constexpr int kRunMs = 8000;

class Report {
public:
	explicit Report(QFile *file) : file_(file) {}
	void line(const QString &text)
	{
		std::printf("%s\n", text.toUtf8().constData());
		file_->write(text.toUtf8());
		file_->write("\n");
		file_->flush();
	}
	void check(bool ok, const QString &what)
	{
		line(QStringLiteral("[%1] %2").arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), what));
		if (!ok)
			++failures_;
	}
	int finish()
	{
		line(failures_ ? QStringLiteral("RESULT: FAIL") : QStringLiteral("RESULT: PASS"));
		return failures_ ? 1 : 0;
	}

private:
	QFile *file_;
	int failures_ = 0;
};

QString RectText(const QRect &r)
{
	return QStringLiteral("%1x%2 at (%3,%4)").arg(r.width()).arg(r.height()).arg(r.x()).arg(r.y());
}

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

QString YesNo(bool value)
{
	return value ? QStringLiteral("yes") : QStringLiteral("no");
}

QByteArray ReadAll(const QString &path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Keeps a file of the temporary folder beside the report.
void Keep(Report &report, const QString &from, const QString &to)
{
	QFile::remove(to);
	report.line(QStringLiteral("kept %1 as %2: %3")
			    .arg(QFileInfo(from).fileName(), to, YesNo(QFile::copy(from, to))));
}

} // namespace

int RunFirstRunCheck(QApplication &app, const QString &report_path, const QString &device_text)
{
	QFile file(report_path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
		std::fprintf(stderr, "The report file %s could not be opened.\n", report_path.toUtf8().constData());
		return 1;
	}
	Report report(&file);

	QTemporaryDir temp;
	report.check(temp.isValid() && QDir(temp.path()).isEmpty(),
		     QStringLiteral("an empty temporary data folder exists: %1").arg(temp.path()));
	if (!temp.isValid())
		return report.finish();
	const QDir folder(temp.path());
	const QString settings_path = folder.filePath(QStringLiteral("settings.json"));
	const QString log_path = folder.filePath(QStringLiteral("yavcu.log"));
	const QString previous_log_path = folder.filePath(QStringLiteral("yavcu.previous.log"));

	ViewerOptions options;
	options.data_folder = temp.path();
	options.force_muted = true;
	options.no_activate = true;
	options.close_after_ms = kRunMs;

	// Run 1: the first start.
	ViewerReport first;
	const int first_code = RunViewer(app, options, &first);
	report.line(QStringLiteral("run 1: exit code %1, settings file before the run: %2, load result %3")
			    .arg(first_code)
			    .arg(first.settings_existed ? QStringLiteral("existed") : QStringLiteral("did not exist"),
				 LoadText(first.load)));
	if (!first.engine_error.isEmpty()) {
		report.check(false, QStringLiteral("run 1: the engine starts (%1)").arg(first.engine_error));
		Keep(report, log_path, report_path + QStringLiteral(".run1.log"));
		return report.finish();
	}
	report.check(first_code == 0, "run 1: the viewer ends with exit code 0");
	report.check(!first.settings_existed && first.load == LoadResult::Missing,
		     "run 1: the settings file did not exist (LoadSettings returns Missing)");
	report.line(QStringLiteral("run 1: device chosen: %1, resolution %2, interval %3")
			    .arg(first.device_name.isEmpty() ? QStringLiteral("(none)") : first.device_name,
				 first.settings_at_close.resolution.isEmpty() ? QStringLiteral("device default")
									      : first.settings_at_close.resolution)
			    .arg(first.settings_at_close.frame_interval));
	report.check(!first.device_name.isEmpty(), "run 1: a capture device was chosen");
	if (!device_text.isEmpty())
		report.check(first.device_name.contains(device_text, Qt::CaseInsensitive),
			     QStringLiteral("run 1: the chosen device's name contains \"%1\"").arg(device_text));
	report.line(QStringLiteral("run 1: window frame %1, screen available %2")
			    .arg(RectText(first.frame_geometry), RectText(first.screen_available)));
	report.check(first.screen_available.isValid() && first.screen_available.contains(first.frame_geometry),
		     "run 1: the window fits inside the available geometry of the screen it opened on");
	report.line(QStringLiteral("run 1: %1 frames presented").arg(first.frames_presented));
	report.check(first.frames_presented > 0, "run 1: frames were presented");

	Settings saved;
	const LoadResult saved_load = LoadSettings(settings_path, &saved);
	report.line(QStringLiteral("run 1: after closing, settings.json exists: %1, load result %2, device %3 (%4), "
				   "resolution %5, interval %6")
			    .arg(YesNo(QFileInfo::exists(settings_path)), LoadText(saved_load), saved.device_name,
				 saved.device_id, saved.resolution)
			    .arg(saved.frame_interval));
	report.check(saved_load == LoadResult::Loaded && saved.device_id == first.settings_at_close.device_id &&
			     !saved.device_id.isEmpty() && saved.device_name == first.device_name &&
			     saved.resolution == first.settings_at_close.resolution &&
			     saved.frame_interval == first.settings_at_close.frame_interval,
		     "run 1: settings.json loads as Loaded with the chosen device, resolution and rate");
	const QByteArray first_log = ReadAll(log_path);
	report.line(QStringLiteral("run 1: yavcu.log exists: %1, %2 bytes")
			    .arg(YesNo(QFileInfo::exists(log_path)))
			    .arg(first_log.size()));
	report.check(!first_log.isEmpty(), "run 1: yavcu.log exists and is not empty");
	Keep(report, log_path, report_path + QStringLiteral(".run1.log"));

	// Between the runs nothing is edited; what was saved is recorded.
	report.line(QStringLiteral("saved: device %1, geometry %2 bytes, volume %3, muted %4")
			    .arg(saved.device_name)
			    .arg(saved.window_geometry.size())
			    .arg(saved.volume_percent)
			    .arg(YesNo(saved.muted)));

	// Run 2: the same folder.
	ViewerReport second;
	const int second_code = RunViewer(app, options, &second);
	report.line(QStringLiteral("run 2: exit code %1, load result %2").arg(second_code).arg(LoadText(second.load)));
	if (!second.engine_error.isEmpty()) {
		report.check(false, QStringLiteral("run 2: the engine starts (%1)").arg(second.engine_error));
		Keep(report, log_path, report_path + QStringLiteral(".run2.log"));
		return report.finish();
	}
	report.check(second_code == 0, "run 2: the viewer ends with exit code 0");
	report.check(second.settings_existed && second.load == LoadResult::Loaded, "run 2: the settings load as Loaded");
	report.line(QStringLiteral("run 2: device %1, volume %2, muted %3")
			    .arg(second.settings_at_close.device_name)
			    .arg(second.settings_at_close.volume_percent)
			    .arg(YesNo(second.settings_at_close.muted)));
	report.check(second.settings_at_close.device_id == saved.device_id &&
			     second.device_name == saved.device_name &&
			     second.settings_at_close.volume_percent == saved.volume_percent &&
			     second.settings_at_close.muted == saved.muted,
		     "run 2: the window's device, volume and mute equal the saved ones");
	report.line(QStringLiteral("run 2: window frame %1 (run 1 closed at %2), saved geometry the same bytes again: %3")
			    .arg(RectText(second.frame_geometry), RectText(first.frame_geometry),
				 YesNo(second.settings_at_close.window_geometry == saved.window_geometry)));
	report.check(!saved.window_geometry.isEmpty() && second.frame_geometry == first.frame_geometry,
		     "run 2: the window's geometry equals the saved geometry");
	report.line(QStringLiteral("run 2: %1 frames presented").arg(second.frames_presented));
	report.check(second.frames_presented > 0, "run 2: frames were presented");
	const QByteArray previous_log = ReadAll(previous_log_path);
	report.line(QStringLiteral("run 2: yavcu.previous.log exists: %1, %2 bytes, the same as run 1's log: %3")
			    .arg(YesNo(QFileInfo::exists(previous_log_path)))
			    .arg(previous_log.size())
			    .arg(YesNo(previous_log == first_log)));
	report.check(!previous_log.isEmpty() && previous_log == first_log,
		     "run 2: the previous log was kept as yavcu.previous.log");
	Keep(report, log_path, report_path + QStringLiteral(".run2.log"));
	Keep(report, settings_path, report_path + QStringLiteral(".settings.json"));
	return report.finish();
}
