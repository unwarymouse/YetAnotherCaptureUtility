// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <QApplication>
#include <QDir>
#include <QMessageBox>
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

int main(int argc, char **argv)
{
	// Resolve report paths before the working directory changes.
	const std::string mode = argc >= 2 ? argv[1] : "";
	std::string report;
	if (argc >= 3 && !FullPath(argv[2], &report)) {
		std::fprintf(stderr, "The report path %s could not be resolved.\n", argv[2]);
		return 2;
	}
	SetWorkingDirectoryToExe();

	if (mode == "--selftest" && !report.empty())
		return yavcu::RunSelfTest(report);

	QApplication app(argc, argv);
	QApplication::setApplicationName(QStringLiteral("Yet Another Video Capture Utility"));
	QApplication::setApplicationVersion(QStringLiteral("0.1.0"));

	const bool checking = (mode == "--ui-check" || mode == "--live-check") && !report.empty();
	const QString folder = checking ? QDir::tempPath()
					: QDir(qEnvironmentVariable("APPDATA")).filePath("YetAnotherVideoCaptureUtility");
	QDir().mkpath(folder);
	const QString settings_path = QDir(folder).filePath("settings.json");
	const QString log_path = QDir(folder).filePath(checking ? "yavcu-check.log" : "yavcu.log");

	yavcu::Engine engine;
	std::string error;
	if (!engine.start(log_path.toStdString(), QDir(folder).filePath("plugin_config").toStdString(), &error)) {
		if (checking)
			return 1;
		QMessageBox::critical(nullptr, QApplication::applicationName(),
				      QString::fromStdString(error) + QStringLiteral("\n\nThe log is at ") + log_path);
		return 1;
	}

	int result = 0;
	if (checking) {
		UiCheckOptions options;
		options.report_path = QString::fromStdString(report);
		options.live = mode == "--live-check";
		if (options.live && argc >= 4)
			options.seconds = QString::fromLatin1(argv[3]).toInt();
		if (options.live && argc >= 5)
			options.device_text = QString::fromLocal8Bit(argv[4]);
		if (options.seconds <= 0)
			options.seconds = 4;
		result = RunUiCheck(engine, options);
	} else {
		yavcu::Settings settings;
		const yavcu::LoadResult loaded = yavcu::LoadSettings(settings_path, &settings);
		// An unreadable file must not be overwritten: an empty path turns saving off.
		const bool unreadable = loaded == yavcu::LoadResult::Unreadable;
		MainWindow window(engine, settings, unreadable ? QString() : settings_path, folder);
		if (loaded == yavcu::LoadResult::Bad)
			window.showNotice(QStringLiteral(
				"The settings file could not be read and was set aside as settings.bad.json. Defaults are in use."));
		else if (unreadable)
			window.showNotice(QStringLiteral("The settings file could not be read. Defaults are in use, and "
							 "changes are not saved in this session."));
		window.show();
		result = app.exec();
	}
	engine.stop();
	return result;
}
