// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QString>
#include <cstdio>
#include <string>
#include "app/selftest.h"
#include "app/ui_check.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "ui/main_window.h"

// libobs resolves ../../core and ../../data/libobs from the working directory.
static void SetWorkingDirectoryToExe()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());
}

static bool FullPath(const char *path, std::string *full_path)
{
	char full[MAX_PATH];
	const DWORD length = GetFullPathNameA(path, MAX_PATH, full, nullptr);
	if (length == 0 || length >= MAX_PATH)
		return false;
	*full_path = full;
	return true;
}

static void PrintUsage()
{
	std::fprintf(stderr, "Usage: yavcu\n"
			     "       yavcu --selftest <report>\n"
			     "       yavcu --ui-check <report>\n"
			     "       yavcu --live-check <report> <seconds> [device text]\n");
}

// Writes a failing report, so a stale passing report cannot survive.
static void WriteFailedReport(const QString &path, const QString &error)
{
	QFile file(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
		file.write(QStringLiteral("The engine could not start: %1\nRESULT: FAIL\n").arg(error).toUtf8());
}

int main(int argc, char **argv)
{
	// Only no arguments at all starts the viewer; any other command line must be a complete check
	// mode, or the program ends before it opens anything.
	const std::string mode = argc >= 2 ? argv[1] : "";
	const bool viewer = argc == 1;
	const bool selftest = mode == "--selftest" && argc == 3;
	const bool ui_check = mode == "--ui-check" && argc == 3;
	const bool live_check = mode == "--live-check" && (argc == 4 || argc == 5);
	if (!viewer && !selftest && !ui_check && !live_check) {
		PrintUsage();
		return 2;
	}
	int seconds = 0;
	if (live_check) {
		bool ok = false;
		seconds = QString::fromLocal8Bit(argv[3]).toInt(&ok);
		// The check multiplies the seconds by 1000 into an int: at most one day.
		if (!ok || seconds <= 0 || seconds > 86400) {
			std::fprintf(stderr, "The seconds value %s is not a whole number from 1 to 86400.\n", argv[3]);
			PrintUsage();
			return 2;
		}
	}

	// Resolve the report path before the working directory changes.
	std::string report;
	if (!viewer && !FullPath(argv[2], &report)) {
		std::fprintf(stderr, "The report path %s could not be resolved.\n", argv[2]);
		return 2;
	}
	SetWorkingDirectoryToExe();

	if (selftest)
		return yavcu::RunSelfTest(report);

	QApplication app(argc, argv);
	QApplication::setApplicationName(QStringLiteral("Yet Another Video Capture Utility"));
	QApplication::setApplicationVersion(QStringLiteral("0.1.0"));

	const bool checking = ui_check || live_check;
	const QString folder = checking ? QDir(QDir::tempPath()).filePath("yavcu-check")
					: QDir(qEnvironmentVariable("APPDATA")).filePath("YetAnotherVideoCaptureUtility");
	QDir().mkpath(folder);
	const QString settings_path = QDir(folder).filePath("settings.json");
	const QString log_path = QDir(folder).filePath(checking ? "yavcu-check.log" : "yavcu.log");

	yavcu::Engine engine;
	std::string error;
	if (!engine.start(log_path.toStdString(), QDir(folder).filePath("plugin_config").toStdString(), &error)) {
		if (checking) {
			WriteFailedReport(QString::fromStdString(report), QString::fromStdString(error));
			return 1;
		}
		QMessageBox::critical(nullptr, QApplication::applicationName(),
				      QString::fromStdString(error) + QStringLiteral("\n\nThe log is at ") + log_path);
		return 1;
	}

	int result = 0;
	if (checking) {
		UiCheckOptions options;
		options.report_path = QString::fromStdString(report);
		options.live = live_check;
		if (live_check)
			options.seconds = seconds;
		if (argc == 5)
			options.device_text = QString::fromLocal8Bit(argv[4]);
		result = RunUiCheck(engine, options);
	} else {
		yavcu::Settings settings;
		const yavcu::LoadResult loaded = yavcu::LoadSettings(settings_path, &settings);
		// An unreadable file must not be overwritten: an empty path turns saving off.
		const bool unreadable = loaded == yavcu::LoadResult::Unreadable;
		MainWindow window(engine, settings, unreadable ? QString() : settings_path, folder);
		window.show();
		// A message box, not a status bar message, so a screen reader reads it.
		if (loaded == yavcu::LoadResult::Bad)
			QMessageBox::warning(&window, QApplication::applicationName(),
					     QStringLiteral("The settings file could not be read and was set aside as "
							    "settings.bad.json. Defaults are in use."));
		else if (unreadable)
			QMessageBox::warning(&window, QApplication::applicationName(),
					     QStringLiteral("The settings file could not be read. Defaults are in use, and "
							    "changes are not saved in this session."));
		result = app.exec();
	}
	engine.stop();
	return result;
}
