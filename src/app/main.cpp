// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <QApplication>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QProcess>
#include <QString>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "app/background_windows.h"
#include "app/check_harness.h"
#include "app/filter_check.h"
#include "app/first_run_check.h"
#include "app/plugin_check.h"
#include "app/selftest.h"
#include "app/ui_check.h"
#include "app/viewer.h"
#include "core/adaptive.h"
#include "core/foreground_guard.h"
#include "core/generator_quality.h"
#include "core/record_presets.h"
#include "core/renderer.h"
#include "core/scaling.h"
#include "core/settings.h"
#include "engine/adapters.h"
#include "engine/check_silence.h"
#include "engine/engine.h"
#include "output/shader_cache.h"
#include "ui/theme.h"

// The folder of yavcu.exe, without a trailing backslash.
static std::wstring ExeFolder()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	return dir;
}

// libobs resolves ../../core and ../../data/libobs from the working directory.
static void SetWorkingDirectoryToExe()
{
	SetCurrentDirectoryW(ExeFolder().c_str());
}

// The full path in the system code page (GetFullPathNameA): read it with QString::fromLocal8Bit, not as UTF-8.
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
			     "       yavcu --selftest <report> [--renderer d3d10|d3d11|d3d12]\n"
			     "       yavcu --ui-check <report> [test plugin folder] [--game-target <path>]\n"
			     "       yavcu --live-check <report> <seconds> [device text | --window <title text> | --game [title text]] [fps] [off|auto|always|adaptive|x3|x4|driver] [display 0|1|2] [scaling filter] [target fps] [--gpu <number|name>] [--renderer d3d10|d3d11|d3d12] [--fullscreen] [--flow-scale 100|50|25] [--performance] [--limit <fps>] [--preview] [--sync-test] [--record <encoder>]\n"
			     "       yavcu --first-run-check <report> [device text]\n"
			     "       yavcu --plugin-check <report> <test plugin folder>\n"
			     "       yavcu --filter-check <report> <test plugin folder>\n");
}

// Writes a failing report, so a stale passing report cannot survive.
static void WriteFailedReport(const QString &path, const QString &error)
{
	QFile file(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
		file.write(QStringLiteral("The engine could not start: %1\nRESULT: FAIL\n").arg(error).toUtf8());
}

// The normal start runs once per user session (the Local\ name), and once per settings folder across the sessions of all
// Windows users (a Global\ name made from the folder), so two users of one portable copy do not use its yavcu.ini and crash
// guard files at the same time. The instance owns the mutex until it has stopped the engine; when the process ends for any
// reason the kernel releases it (abandoned) and closes the handle. The handle is not inherited by child processes.
class InstanceLock {
public:
	// A start right after the previous instance was closed may meet it still stopping: wait up to
	// wait_ms for it to end before giving up.
	InstanceLock(const std::wstring &name, DWORD wait_ms)
	{
		const ULONGLONG start = GetTickCount64();
		for (;;) {
			handle_ = CreateMutexW(nullptr, TRUE, name.c_str());
			const DWORD error = GetLastError();
			const ULONGLONG spent = GetTickCount64() - start;
			const DWORD left = spent >= wait_ms ? 0 : (DWORD)(wait_ms - spent);
			if (handle_ && error != ERROR_ALREADY_EXISTS) {
				owned_ = true; // created, and owned from the start
				return;
			}
			if (handle_) {
				// Another instance owns it: wait for it to end (an ended owner leaves it abandoned).
				const DWORD wait = WaitForSingleObject(handle_, left);
				owned_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
				acquired_ = owned_;
				return;
			}
			if (error != ERROR_ACCESS_DENIED) {
				// Could not be created for another reason: that does not stop the program.
				acquired_ = true;
				return;
			}
			// The mutex of an instance started elevated, or (Global\) by another Windows user, which this process may not
			// open: try again.
			if (!left) {
				acquired_ = false;
				return;
			}
			Sleep(std::min<DWORD>(100, left));
		}
	}
	~InstanceLock()
	{
		if (owned_)
			ReleaseMutex(handle_);
		if (handle_)
			CloseHandle(handle_);
	}
	InstanceLock(const InstanceLock &) = delete;
	InstanceLock &operator=(const InstanceLock &) = delete;
	// False when another normal start still holds it after the wait.
	bool acquired() const { return acquired_; }

private:
	HANDLE handle_ = nullptr;
	bool owned_ = false;
	bool acquired_ = true;
};

// The Global\ lock's name for a settings folder: its path, without case, hashed (a mutex name cannot hold backslashes after the
// namespace). The canonical path where there is one, so the same folder by another path is the same lock.
static std::wstring SettingsFolderLockName(const QString &folder)
{
	const QString canonical = QFileInfo(folder).canonicalFilePath();
	const QString path = QDir::toNativeSeparators(canonical.isEmpty() ? folder : canonical).toLower();
	const QByteArray hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
	return L"Global\\YetAnotherVideoCaptureUtility.Settings." + QString::fromLatin1(hash).toStdWString();
}

// Whether a file can be created in the folder: one is created, then deleted. Unzipped into C:\Program Files, the program's
// folder cannot be written by a normal user, and every save there would fail.
static bool FolderIsWritable(const QString &folder)
{
	QFile file(QDir(folder).filePath(QStringLiteral("yavcu-write-test-%1.tmp").arg(GetCurrentProcessId())));
	if (!file.open(QIODevice::WriteOnly))
		return false;
	file.close();
	file.remove();
	return true;
}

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
	// The plugin check's child (plan 14): no window and no QApplication; the working directory must be the program's folder
	// for libobs to find OBS's own plugins.
	if (argc == 5 && std::string(argv[1]) == "--plugin-child") {
		yavcu::SilenceChecks(nullptr); // plan 22: the checks are silent (the parent prints the line)
		SetWorkingDirectoryToExe();
		return RunPluginChild(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]),
				      QString::fromLocal8Bit(argv[4]));
	}
	// The filter check's child (plan 15), like the plugin check's.
	if (argc == 6 && std::string(argv[1]) == "--filter-child") {
		yavcu::SilenceChecks(nullptr);
		SetWorkingDirectoryToExe();
		return RunFilterChild(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]), QString::fromLocal8Bit(argv[4]),
				      QString::fromLocal8Bit(argv[5]));
	}
	// --record <encoder> (plan 27): only with --live-check, the last of the trailing flags (after --sync-test); taken off first. The
	// encoder is an ini value of Recording Settings: x264, x264_lowcpu, amd, amd_hevc, amd_av1, nvenc, nvenc_hevc, nvenc_av1, qsv
	// or qsv_av1. The check records the measuring period (High, MKV) and judges the file's frames.
	bool record = false;
	yavcu::RecordEncoder record_encoder = yavcu::RecordEncoder::X264;
	if (argc >= 6 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 2]) == "--record") {
		if (!yavcu::ParseRecordEncoder(argv[argc - 1], &record_encoder)) {
			std::string values;
			const std::vector<yavcu::RecordEncoder> &all = yavcu::AllRecordEncoders();
			for (size_t i = 0; i < all.size(); ++i)
				values += (i == 0 ? "" : i + 1 == all.size() ? " or " : ", ") + std::string(yavcu::RecordEncoderIniValue(all[i]));
			std::fprintf(stderr, "The encoder %s is not %s.\n", argv[argc - 1], values.c_str());
			PrintUsage();
			return 2;
		}
		record = true;
		argc -= 2;
	}
	// --sync-test (plan 10): only as the last argument of --live-check (before --record); taken off before the positional arguments
	// are read.
	bool sync_test = false;
	if (argc >= 5 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 1]) == "--sync-test") {
		sync_test = true;
		--argc;
	}
	// --preview (plan 13): only with --live-check, after --limit and before --sync-test; taken off here.
	bool preview = false;
	if (argc >= 5 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 1]) == "--preview") {
		preview = true;
		--argc;
	}
	// --limit <fps> (plan 12): only with --live-check, after the positional arguments and before --sync-test; taken off here.
	int frame_rate_limit = 0;
	if (argc >= 6 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 2]) == "--limit") {
		const std::string text = argv[argc - 1];
		const bool digits = !text.empty() && text.size() <= 3 &&
				    std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
		frame_rate_limit = digits ? std::stoi(text) : 0;
		if (frame_rate_limit < 1 || frame_rate_limit > 240) {
			std::fprintf(stderr, "The frame rate limit %s is not a whole number from 1 to 240.\n", argv[argc - 1]);
			PrintUsage();
			return 2;
		}
		argc -= 2;
	}
	// --game-target <path> (plan 22): only with --ui-check, last (after the test plugin folder when one is given): the check's game
	// (yavcu_game_target.exe, which ctest gives from the build tree); taken off here.
	std::string game_target_arg;
	if (argc >= 5 && std::string(argv[1]) == "--ui-check" && std::string(argv[argc - 2]) == "--game-target") {
		game_target_arg = argv[argc - 1];
		argc -= 2;
	}
	// --window <text> (plan 21): only with --live-check, in the place of the device text (right after the seconds); the window
	// whose title contains the text is captured, with its sound. Taken off here, after --limit and before --fullscreen: the two
	// arguments become an empty device text, so the positional arguments that follow keep their places.
	QString window_text;
	bool window_given = false;
	if (argc >= 6 && std::string(argv[1]) == "--live-check" && std::string(argv[4]) == "--window") {
		// The text is read from the wide command line (the same argument), so a title outside the ANSI code page works; argv
		// holds it converted to that code page, with '?' for what it cannot show.
		int wide_count = 0;
		LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), &wide_count);
		if (wide && wide_count > 5)
			window_text = QString::fromWCharArray(wide[5]);
		else
			window_text = QString::fromLocal8Bit(argv[5]);
		if (wide)
			LocalFree(wide);
		window_given = true;
		if (window_text.isEmpty()) {
			std::fprintf(stderr, "--window needs part of a window's title.\n");
			PrintUsage();
			return 2;
		}
		static char no_device_text[] = "";
		argv[4] = no_device_text;
		for (int i = 5; i < argc; ++i) // includes the terminating null pointer
			argv[i] = argv[i + 1];
		--argc;
	}
	// --game [text] (plan 22): only with --live-check, in the place of the device text, as --window. Without text (the next
	// argument is another option, or none) or with an empty one, any fullscreen game is captured; with text, the first window
	// whose title contains it, by game capture. The text is read from the wide command line as --window's is. The text is the
	// argument after --game unless it begins with "--", so the positional arguments that follow (fps and the rest) need the text
	// before them, empty for any fullscreen game.
	bool game_given = false;
	QString game_text;
	if (argc >= 5 && std::string(argv[1]) == "--live-check" && std::string(argv[4]) == "--game") {
		game_given = true;
		static char no_device_text[] = "";
		if (argc >= 6 && std::strncmp(argv[5], "--", 2) != 0) {
			int wide_count = 0;
			LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), &wide_count);
			if (wide && wide_count > 5)
				game_text = QString::fromWCharArray(wide[5]);
			else
				game_text = QString::fromLocal8Bit(argv[5]);
			if (wide)
				LocalFree(wide);
			argv[4] = no_device_text;
			for (int i = 5; i < argc; ++i) // includes the terminating null pointer
				argv[i] = argv[i + 1];
			--argc;
		} else {
			argv[4] = no_device_text; // an empty device text, so nothing else changes
		}
	}
	// --flow-scale 100|50|25 and --performance (plan 20): only with --live-check, after --fullscreen and before --limit (the
	// order on the command line: --renderer, --fullscreen, --flow-scale, --performance, --limit, --preview, --sync-test); taken
	// off here, --performance first, after --limit and before --fullscreen.
	bool performance = false;
	if (argc >= 5 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 1]) == "--performance") {
		performance = true;
		--argc;
	}
	int flow_scale = 100;
	if (argc >= 6 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 2]) == "--flow-scale") {
		if (!yavcu::ParseFlowScale(argv[argc - 1], &flow_scale)) {
			std::fprintf(stderr, "The flow scale %s is not 100, 50 or 25.\n", argv[argc - 1]);
			PrintUsage();
			return 2;
		}
		argc -= 2;
	}
	// --fullscreen (plan 18): only with --live-check, after --renderer and before --limit; a flag without a type, taken off
	// here, after --limit and before --renderer.
	bool fullscreen = false;
	if (argc >= 5 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 1]) == "--fullscreen") {
		fullscreen = true;
		--argc;
	}
	// --renderer d3d10|d3d11|d3d12 (plan 16): with --selftest after the report, with --live-check after the positional arguments and
	// before --fullscreen and --limit; taken off here, after --fullscreen.
	yavcu::Renderer renderer = yavcu::Renderer::D3D11;
	if (argc >= 5 && (std::string(argv[1]) == "--selftest" || std::string(argv[1]) == "--live-check") &&
	    std::string(argv[argc - 2]) == "--renderer") {
		if (!yavcu::ParseRenderer(argv[argc - 1], &renderer)) {
			std::fprintf(stderr, "The renderer %s is not d3d10, d3d11 or d3d12.\n", argv[argc - 1]);
			PrintUsage();
			return 2;
		}
		argc -= 2;
	}
	// --gpu <number|name> (plan 23): only with --live-check, after the positional arguments and before --renderer (the order on
	// the command line: --gpu, --renderer, --fullscreen, --flow-scale, --performance, --limit, --preview, --sync-test); taken off
	// here, after --renderer. The number is Video > Preferred GPU's (0 Automatic); anything else is a written name.
	std::string gpu_text;
	bool gpu_given = false;
	if (argc >= 6 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 2]) == "--gpu") {
		gpu_text = QString::fromLocal8Bit(argv[argc - 1]).toStdString();
		gpu_given = true;
		argc -= 2;
	}
	// Only no arguments at all starts the viewer; any other command line must be a complete check
	// mode, or the program ends before it opens anything.
	const std::string mode = argc >= 2 ? argv[1] : "";
	const bool viewer = argc == 1;
	const bool selftest = mode == "--selftest" && argc == 3;
	const bool ui_check = mode == "--ui-check" && (argc == 3 || argc == 4);
	const bool live_check = mode == "--live-check" && argc >= 4 && argc <= 10;
	const bool first_run_check = mode == "--first-run-check" && (argc == 3 || argc == 4);
	const bool plugin_check = mode == "--plugin-check" && argc == 4;
	const bool filter_check = mode == "--filter-check" && argc == 4;
	if (!viewer && !selftest && !ui_check && !live_check && !first_run_check && !plugin_check && !filter_check) {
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
	int fps = 0;
	if (live_check && argc >= 6) {
		// Digits only (no sign, no spaces), from 1 to 240. The device text before it may be empty.
		const std::string text = argv[5];
		const bool digits = !text.empty() && text.size() <= 3 &&
				    std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
		fps = digits ? std::stoi(text) : 0;
		if (fps < 1 || fps > 240) {
			std::fprintf(stderr, "The fps value %s is not a whole number from 1 to 240.\n", argv[5]);
			PrintUsage();
			return 2;
		}
	}
	yavcu::FrameGenMode framegen = yavcu::FrameGenMode::Off;
	if (live_check && argc >= 7 && !yavcu::ParseFrameGenMode(argv[6], &framegen)) {
		std::fprintf(stderr, "The frame generation mode %s is not off, auto, always, adaptive, x3, x4 or driver.\n", argv[6]);
		PrintUsage();
		return 2;
	}
	if (frame_rate_limit > 0 && framegen != yavcu::FrameGenMode::Off) {
		std::fprintf(stderr, "--limit and frame generation are exclusive: give the mode off (or none) with --limit.\n");
		PrintUsage();
		return 2;
	}
	// The check window's preferred display, as in the settings: 0 automatic, 1 the primary, 2 the next.
	int display = 0;
	if (live_check && argc >= 8) {
		const std::string text = argv[7];
		if (text != "0" && text != "1" && text != "2") {
			std::fprintf(stderr, "The display value %s is not 0 (automatic), 1 (primary) or 2 (the next one).\n", argv[7]);
			PrintUsage();
			return 2;
		}
		display = text[0] - '0';
	}
	// The check window's scaling filter, by its yavcu.ini value (core/scaling.h); Bilinear when not given.
	yavcu::ScalingFilter scaling = yavcu::ScalingFilter::Bilinear;
	if (live_check && argc >= 9 && !yavcu::ParseScalingFilter(argv[8], &scaling)) {
		std::fprintf(stderr, "The scaling filter %s is not one of bilinear, nearest, integer, sharp_bilinear, lanczos, "
				     "bilinear_cas, fsr1, nis, sgsr, anime4k or xbr.\n",
			     argv[8]);
		PrintUsage();
		return 2;
	}
	// The check window's Adaptive target ([framegen] target_fps): 0 (the monitor's refresh rate) or 30 to 240.
	int target_fps = 0;
	if (live_check && argc == 10) {
		const std::string text = argv[9];
		const bool digits = !text.empty() && text.size() <= 3 &&
				    std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
		target_fps = digits ? std::stoi(text) : -1;
		if (!yavcu::ValidTargetFps(target_fps)) {
			std::fprintf(stderr,
				     "The target frame rate %s is not 0 (the monitor's refresh rate) or a whole number from 30 to 240.\n",
				     argv[9]);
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
	std::string game_target_path; // --ui-check: the check's game, resolved here like the report
	if (!game_target_arg.empty() && !FullPath(game_target_arg.c_str(), &game_target_path)) {
		std::fprintf(stderr, "The game target path %s could not be resolved.\n", game_target_arg.c_str());
		return 2;
	}
	std::string test_plugin_folder; // --plugin-check and --ui-check: the test plugins (plan 14)
	if ((plugin_check || filter_check || (ui_check && argc == 4)) && !FullPath(argv[3], &test_plugin_folder)) {
		std::fprintf(stderr, "The test plugin folder %s could not be resolved.\n", argv[3]);
		return 2;
	}
	SetWorkingDirectoryToExe();

	// Plan 22: the checks that build.bat runs are silent unless YAVCU_CHECK_SOUND=1 (engine/check_silence.h); each prints its
	// "check sound:" line before its result. The live check, the first-run check and the viewer keep their real sound.
	if (selftest || ui_check || plugin_check || filter_check)
		yavcu::SilenceChecks(nullptr);

	if (selftest)
		return yavcu::RunSelfTest(report, renderer);

	// The checks that build.bat runs stay in the background: their foreground guard watches from here to the RESULT line, and
	// their windows never activate (BackgroundWindows, below). The live and first-run checks and the viewer are left as they are.
	const bool background = ui_check || plugin_check || filter_check;
	std::unique_ptr<yavcu::ForegroundGuard> foreground_guard;
	if (background) {
		foreground_guard = std::make_unique<yavcu::ForegroundGuard>();
		check::UseForegroundGuard(foreground_guard.get());
	}

	QApplication app(argc, argv);
	QApplication::setApplicationName(QStringLiteral("Yet Another Video Capture Utility"));
	QApplication::setApplicationVersion(QStringLiteral("0.1.0"));
	std::unique_ptr<BackgroundWindows> background_windows;
	if (background)
		background_windows = std::make_unique<BackgroundWindows>();
	// The default theme, dark, before anything is shown: a message box before the settings are loaded
	// uses it. The normal start applies the saved choice once the settings are loaded.
	yavcu::ApplyTheme(yavcu::Settings{}.dark_mode);
	if (plugin_check)
		return RunPluginCheck(QString::fromLocal8Bit(report.c_str()), QString::fromLocal8Bit(test_plugin_folder.c_str()));
	if (filter_check)
		return RunFilterCheck(QString::fromLocal8Bit(report.c_str()), QString::fromLocal8Bit(test_plugin_folder.c_str()));

	if (viewer) {
		bool restart = false;
		QString restart_failure;
		int code = 0;
		{
			// Only the normal start takes the lock: the check modes use their own folders.
			const InstanceLock lock(L"Local\\YetAnotherVideoCaptureUtility.Instance", 3000);
			if (!lock.acquired()) {
				QMessageBox::information(nullptr, QApplication::applicationName(),
							 QStringLiteral("Yet Another Video Capture Utility is already running."));
				return 1;
			}
			// The shader cache (plan 11) beside the program. The viewer's engine sets the cache's log once it exists:
			// what the cache tells before that (a folder that cannot be written) is kept and given to it then.
			yavcu::SetShaderCacheFolder(ExeFolder() + L"\\shader-cache");
			ViewerOptions options;
			QString error;
			if (!DataFolder(&options.data_folder, &error)) {
				QMessageBox::critical(nullptr, QApplication::applicationName(), error);
				return 1;
			}
			// The settings sit beside the program (portable), or in the data folder when the program's folder cannot be
			// written (as C:\Program Files for a normal user): there nothing could be saved and the crash guards' files could
			// not be written. RunViewer logs the folder. The settings.json of the older versions is migrated once.
			const QString program_folder = QCoreApplication::applicationDirPath();
			options.settings_folder = FolderIsWritable(program_folder) ? program_folder : options.data_folder;
			// The Local\ lock is per Windows session: another user may be running this copy with the same settings folder.
			const InstanceLock folder_lock(SettingsFolderLockName(options.settings_folder), 3000);
			if (!folder_lock.acquired()) {
				QMessageBox::information(nullptr, QApplication::applicationName(),
							 QStringLiteral("Yet Another Video Capture Utility is already running with the same "
									"settings for another Windows user."));
				return 1;
			}
			options.system_plugins = true;
			options.legacy_settings_path = QDir(options.data_folder).filePath(QStringLiteral("settings.json"));
			code = RunViewer(app, options, nullptr, &restart, &restart_failure);
		}
		// Plan 23: Video > Preferred GPU's Yes; plan 25: a profile loaded. After the engine has stopped and the instance lock
		// is released, so the new instance neither waits for nor meets this one.
		if (restart && !QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1)))
			QMessageBox::warning(nullptr, QApplication::applicationName(),
					     restart_failure.isEmpty()
						     ? QStringLiteral("The program could not be started again. Start it again yourself to "
								      "use the preferred GPU.")
						     : restart_failure);
		return code;
	}

	if (first_run_check) {
		// The checks that start the viewer have a cache folder of their own, so the owner's cache is neither read nor written.
		yavcu::SetShaderCacheFolder(ExeFolder() + L"\\shader-cache-checks");
		return RunFirstRunCheck(app, QString::fromLocal8Bit(report.c_str()),
					argc == 4 ? QString::fromLocal8Bit(argv[3]) : QString());
	}

	const QString folder = QDir(QDir::tempPath()).filePath("yavcu-check");
	QDir().mkpath(folder);
	const QString log_path = QDir(folder).filePath("yavcu-check.log");

	yavcu::Engine engine;
	std::string error;
	// Plan 23: a live check's --gpu. An unknown GPU ends the program before the engine starts (a live check must not quietly fall
	// back). Number 0 is Automatic (the first adapter), 1 and up the menu's entries; a written name is found in the same list.
	int gpu_number = 0;
	QString gpu_name; // the written name of the adapter asked for; empty for Automatic
	if (live_check && gpu_given) {
		const std::vector<yavcu::DxgiAdapter> adapters = yavcu::ListAdapters();
		std::vector<std::string> names;
		for (const yavcu::DxgiAdapter &a : adapters)
			names.push_back(a.written_name);
		const bool digits = !gpu_text.empty() && gpu_text.size() <= 2 &&
				    std::all_of(gpu_text.begin(), gpu_text.end(), [](char c) { return c >= '0' && c <= '9'; });
		int number = -1;
		if (digits)
			number = std::stoi(gpu_text);
		else if (const int found = yavcu::FindAdapter(names, gpu_text); found >= 0)
			number = found + 1;
		if (number < 0 || number > (int)adapters.size()) {
			std::fprintf(stderr, "The GPU %s is not 0 (Automatic), a number from 1 to %zu or the name of a GPU.\n", gpu_text.c_str(),
				     adapters.size());
			for (size_t i = 0; i < names.size(); ++i)
				std::fprintf(stderr, "  %zu %s\n", i + 1, names[i].c_str());
			PrintUsage();
			return 2;
		}
		engine.setAdapter(number == 0 ? yavcu::kFirstAdapter : adapters[(size_t)number - 1].dxgi_index);
		gpu_number = number;
		gpu_name = number == 0 ? QString() : QString::fromStdString(names[(size_t)number - 1]);
	}
	// The ui check loads the test plugins (plan 14), with yavcu-test-crash already held back: it would end the check.
	yavcu::PluginLoadOptions plugin_options;
	plugin_options.check_folder = QString::fromLocal8Bit(test_plugin_folder.c_str()).toStdString(); // the engine reads UTF-8
	plugin_options.crashed = {"yavcu-test-crash"};
	plugin_options.marker_path = QDir::toNativeSeparators(QDir(folder).filePath(QStringLiteral("plugin_loading.txt"))).toStdString();
	const bool with_test_plugins = ui_check && !test_plugin_folder.empty();
	if (!engine.start(log_path.toStdString(), QDir(folder).filePath("plugin_config").toStdString(), &error,
			  with_test_plugins ? &plugin_options : nullptr)) {
		WriteFailedReport(QString::fromLocal8Bit(report.c_str()), QString::fromStdString(error));
		return 1;
	}

	// The cache's messages go to the check's log. The live check has a folder of its own beside the program (the owner's
	// cache is not touched); the test-pattern check makes a temporary one in RunUiCheck.
	yavcu::SetShaderCacheLog([&engine](const std::string &text) { engine.log(text); });
	if (live_check)
		yavcu::SetShaderCacheFolder(ExeFolder() + L"\\shader-cache-checks");

	UiCheckOptions options;
	options.report_path = QString::fromLocal8Bit(report.c_str());
	options.live = live_check;
	if (live_check)
		options.seconds = seconds;
	if (live_check && argc >= 5)
		options.device_text = QString::fromLocal8Bit(argv[4]);
	if (window_given)
		options.window_text = window_text;
	options.game = game_given;
	options.game_text = game_text;
	options.fps = fps;
	options.framegen = framegen;
	options.display = display;
	options.scaling = scaling;
	options.target_fps = target_fps;
	options.frame_rate_limit = frame_rate_limit;
	options.renderer = renderer;
	options.gpu_name = gpu_name;
	options.gpu_asked = gpu_given ? QString::fromStdString(gpu_text) : QStringLiteral("automatic");
	options.gpu_number = gpu_number;
	options.fullscreen = fullscreen;
	options.flow_scale = flow_scale;
	options.performance = performance;
	options.preview = preview;
	options.sync_test = sync_test;
	options.record = record;
	options.record_encoder = record_encoder;
	options.test_plugins = with_test_plugins;
	options.game_target_path = QString::fromLocal8Bit(game_target_path.c_str());
	const int result = RunUiCheck(engine, options);
	yavcu::SetShaderCacheLog(nullptr); // before the engine goes away
	engine.stop();
	yavcu::SetShaderCacheFolder(std::wstring());
	if (live_check) {
		// The check log is overwritten by every check run: keep this one beside the report, complete
		// with the engine's shutdown.
		const QString kept = options.report_path + QStringLiteral(".log");
		QFile::remove(kept);
		const bool copied = QFile::copy(log_path, kept);
		std::printf("check log kept as %s: %s\n", kept.toUtf8().constData(), copied ? "yes" : "no");
	}
	return result;
}
