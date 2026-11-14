// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <shlobj.h>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QString>
#include <cstdio>
#include <string>
#include "app/first_run_check.h"
#include "app/selftest.h"
#include "app/ui_check.h"
#include "app/viewer.h"
#include "engine/engine.h"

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
			     "       yavcu --live-check <report> <seconds> [device text]\n"
			     "       yavcu --first-run-check <report> [device text]\n");
}

// Writes a failing report, so a stale passing report cannot survive.
static void WriteFailedReport(const QString &path, const QString &error)
{
	QFile file(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
		file.write(QStringLiteral("The engine could not start: %1\nRESULT: FAIL\n").arg(error).toUtf8());
}

// The normal start runs once per user session. The kernel closes the handle, and so ends the
// mutex, when the process ends for any reason. The handle is not inherited by child processes.
class InstanceLock {
public:
	InstanceLock()
		: handle_(CreateMutexW(nullptr, FALSE, L"Local\\YetAnotherVideoCaptureUtility.Instance")),
		  last_error_(GetLastError())
	{
	}
	~InstanceLock()
	{
		if (handle_)
			CloseHandle(handle_);
	}
	InstanceLock(const InstanceLock &) = delete;
	InstanceLock &operator=(const InstanceLock &) = delete;
	// False when another normal start holds it (also one started elevated, whose mutex this process
	// may not open). A mutex that could not be created for another reason does not stop the program.
	bool acquired() const
	{
		return handle_ ? last_error_ != ERROR_ALREADY_EXISTS : last_error_ != ERROR_ACCESS_DENIED;
	}

private:
	HANDLE handle_ = nullptr; // declared before last_error_: initialised first
	DWORD last_error_ = 0;    // GetLastError() right after CreateMutexW
};

// %APPDATA%\YetAnotherVideoCaptureUtility from the Windows known-folder API, created if missing.
static bool DataFolder(QString *folder, QString *error)
{
	PWSTR roaming = nullptr;
	const HRESULT hr = SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT, nullptr, &roaming);
	const QString base = SUCCEEDED(hr) && roaming ? QString::fromWCharArray(roaming) : QString();
	CoTaskMemFree(roaming); // also on failure, as the documentation asks
	if (base.isEmpty()) {
		*error = QStringLiteral("The application data folder of this Windows account could not be found.");
		return false;
	}
	*folder = QDir(base).filePath(QStringLiteral("YetAnotherVideoCaptureUtility"));
	if (!QDir().mkpath(*folder)) {
		*error = QStringLiteral("The settings folder %1 could not be created.").arg(QDir::toNativeSeparators(*folder));
		return false;
	}
	return true;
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
	const bool first_run_check = mode == "--first-run-check" && (argc == 3 || argc == 4);
	if (!viewer && !selftest && !ui_check && !live_check && !first_run_check) {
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

	if (viewer) {
		// Only the normal start takes the lock: the check modes use their own folders.
		const InstanceLock lock;
		if (!lock.acquired()) {
			QMessageBox::information(nullptr, QApplication::applicationName(),
						 QStringLiteral("Yet Another Video Capture Utility is already running."));
			return 1;
		}
		ViewerOptions options;
		QString error;
		if (!DataFolder(&options.data_folder, &error)) {
			QMessageBox::critical(nullptr, QApplication::applicationName(), error);
			return 1;
		}
		return RunViewer(app, options, nullptr);
	}

	if (first_run_check)
		return RunFirstRunCheck(app, QString::fromStdString(report),
					argc == 4 ? QString::fromLocal8Bit(argv[3]) : QString());

	const QString folder = QDir(QDir::tempPath()).filePath("yavcu-check");
	QDir().mkpath(folder);
	const QString log_path = QDir(folder).filePath("yavcu-check.log");

	yavcu::Engine engine;
	std::string error;
	if (!engine.start(log_path.toStdString(), QDir(folder).filePath("plugin_config").toStdString(), &error)) {
		WriteFailedReport(QString::fromStdString(report), QString::fromStdString(error));
		return 1;
	}

	UiCheckOptions options;
	options.report_path = QString::fromStdString(report);
	options.live = live_check;
	if (live_check)
		options.seconds = seconds;
	if (argc == 5)
		options.device_text = QString::fromLocal8Bit(argv[4]);
	const int result = RunUiCheck(engine, options);
	engine.stop();
	return result;
}
