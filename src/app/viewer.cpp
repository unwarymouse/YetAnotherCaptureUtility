// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/viewer.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QScreen>
#include <QStringList>
#include <QTimer>
#include <algorithm>
#include <string>
#include <vector>
#include "app/filter_start.h"
#include "app/plugin_start.h"
#include "engine/adapters.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/shader_cache.h"
#include "ui/main_window.h"
#include "ui/theme.h"

int RunViewer(QApplication &app, const ViewerOptions &options, ViewerReport *window_report, bool *restart,
	      QString *restart_failure_text)
{
	if (restart)
		*restart = false;
	if (restart_failure_text)
		restart_failure_text->clear();
	const QDir folder(options.data_folder);
	const QDir settings_folder(options.settings_folder.isEmpty() ? options.data_folder : options.settings_folder);
	const QString settings_path = settings_folder.filePath(QStringLiteral("yavcu.ini"));
	const QString log_path = folder.filePath(QStringLiteral("yavcu.log"));

	// The settings first (plan 14): the plugins the engine loads depend on them, and a plugin that closed the program while
	// it loaded at the last start is recorded before anything is loaded again.
	const bool existed = QFileInfo::exists(settings_path);
	yavcu::Settings settings;
	QStringList warnings;
	yavcu::LoadResult loaded = yavcu::LoadSettings(settings_path, &settings, &warnings);
	bool migrated = false;
	bool legacy_unreadable = false;
	if (loaded == yavcu::LoadResult::Missing && !options.legacy_settings_path.isEmpty()) {
		migrated = yavcu::LoadLegacyJsonSettings(options.legacy_settings_path, &settings);
		legacy_unreadable = !migrated && QFileInfo::exists(options.legacy_settings_path);
	}
	// A file with unusable lines is copied before anything writes it (the crash marker may save at once).
	const bool bad_lines = loaded == yavcu::LoadResult::Loaded && !warnings.isEmpty();
	const bool kept = bad_lines && yavcu::KeepCopyOfSettingsFile(settings_path);
	// An unreadable file must not be overwritten: an empty path turns saving off.
	const bool unreadable = loaded == yavcu::LoadResult::Unreadable;
	const bool no_saving = unreadable || legacy_unreadable;
	const QString save_path = no_saving ? QString() : settings_path;
	QString marker_log;
	QByteArray plugin_marker_kept; // the marker's text when [plugins] crashed could not be saved
	const QString crashed_plugin =
		TakePluginCrashMarker(settings_folder.path(), &settings, save_path, &marker_log, &plugin_marker_kept);
	// Plan 15: a filter that closed the program while it was set up at the last start is recorded before any filter is set up
	// again.
	yavcu::FilterMarker filter_marker;
	QString filter_marker_log;
	QByteArray filter_marker_kept;
	const bool filter_crashed = TakeFilterCrashMarker(settings_folder.path(), &settings, save_path, &filter_marker,
							  &filter_marker_log, &filter_marker_kept);
	const yavcu::PluginLoadOptions plugin_options =
		PluginOptions(settings_folder.path(), settings, options.system_plugins, options.check_plugin_folder);

	yavcu::Engine engine;
	std::string error;
	// Plan 23: the adapter is decided once, before the engine starts and before any window exists; the windows take it from the
	// engine. A missing or failing preferred GPU falls back to the first one, with a notice shown once after the window.
	const std::vector<yavcu::DxgiAdapter> adapters = yavcu::ListAdapters();
	const yavcu::GpuDecision gpu = yavcu::ChooseGpu(adapters, settings.gpu.toStdString());
	std::string gpu_notice;
	if (!yavcu::StartEngineOnGpu(engine, gpu, log_path.toStdString(),
				     folder.filePath(QStringLiteral("plugin_config")).toStdString(), &error, &plugin_options,
				     &gpu_notice)) {
		if (window_report) {
			window_report->engine_error = QString::fromStdString(error);
			return 1;
		}
		QMessageBox::critical(nullptr, QApplication::applicationName(),
				      QString::fromStdString(error) + QStringLiteral("\n\nThe log is at ") + log_path);
		return 1;
	}
	// The plugins are loaded: a crash the settings could not record is found again at the next start.
	RestoreCrashMarker(PluginMarkerPath(settings_folder.path()), plugin_marker_kept);

	// The shader cache tells its problems in the engine's log. The folder was set before the engine started: what the cache
	// told before this line was kept and is logged now.
	yavcu::SetShaderCacheLog([&engine](const std::string &text) { engine.log(text); });
	if (!marker_log.isEmpty())
		engine.log(marker_log.toStdString());
	if (!filter_marker_log.isEmpty())
		engine.log(filter_marker_log.toStdString());
	// The saved filters (plan 15), set up one at a time under the crash guard before the window starts the first capture.
	bool filters_kept = false;
	const yavcu::FilterFileStatus filters_status =
		engine.loadFilters(FilterSetupFor(settings_folder.path(), settings), &filters_kept);
	// Likewise for the filters once they are set up (a filter added or changed later may still write and delete it).
	RestoreCrashMarker(FilterMarkerPath(settings_folder.path()), filter_marker_kept);

	int result = 0;
	{
		// The normal start: beside the program, or the data folder when the program's folder cannot be written (main.cpp).
		if (!options.settings_folder.isEmpty())
			engine.log("settings: the settings folder is " +
				   QDir::toNativeSeparators(settings_folder.path()).toStdString() +
				   (settings_folder == folder ? " (the program's folder cannot be written)" : " (the program's folder)"));
		if (legacy_unreadable)
			engine.log("settings: settings.json exists but could not be read: " +
				   options.legacy_settings_path.toStdString());
		for (const QString &warning : warnings)
			engine.log("settings: " + warning.toStdString());
		if (migrated)
			engine.log("settings: no yavcu.ini; the settings were read from " +
				   options.legacy_settings_path.toStdString());
		if (bad_lines)
			engine.log("settings: yavcu.ini had " + std::to_string(warnings.size()) + " unusable lines; " +
				   (kept ? "a copy is kept as yavcu.ini.bad" : "a copy could not be kept"));
		if (options.force_muted)
			settings.muted = true;
		// Before the window is constructed, so nothing is shown in the other theme first.
		yavcu::ApplyTheme(settings.dark_mode);
		MainWindow window(engine, settings, no_saving ? QString() : settings_path, options.data_folder, false,
				  options.no_activate);
		// filters.json is written with the settings (plan 15); an unreadable one that could not be kept as filters.bad.json is
		// not overwritten this session.
		window.setFiltersFile(filters_status == yavcu::FilterFileStatus::Unreadable && !filters_kept
					      ? QString()
					      : FilterFilePath(settings_folder.path()));
		window.setSettingsFolder(settings_folder.path()); // plan 25: the profiles beside yavcu.ini
		// A check's run (a report is filled, or the window closes itself) is never held by the closing question's box.
		if (window_report || options.close_after_ms > 0)
			window.setNoClosingQuestion();
		window.show();
		if (!crashed_plugin.isEmpty())
			window.notePluginCrash(crashed_plugin);
		if (filter_crashed)
			window.noteFilterCrash(filter_marker, QString::fromStdString(engine.filterTypeName(filter_marker.type_id)));
		if (filters_status == yavcu::FilterFileStatus::Unreadable)
			window.noteFilterFileUnreadable(filters_kept);
		if (!gpu_notice.empty())
			window.noteGpuNotice(QString::fromStdString(gpu_notice));
		window.warmShaders();
		if (window_report) {
			window_report->settings_existed = existed;
			window_report->load = loaded;
			window_report->migrated = migrated;
			window_report->device_name = window.settings().device_name; // chosen or restored at start
			window_report->gpu_notice = QString::fromStdString(gpu_notice);
		} else if (unreadable) {
			QMessageBox::warning(&window, QApplication::applicationName(),
					     QStringLiteral("The settings file yavcu.ini could not be read. Defaults are in use, "
							    "and changes are not saved in this session."));
		} else if (legacy_unreadable) {
			QMessageBox::warning(&window, QApplication::applicationName(),
					     QStringLiteral("The old settings file settings.json could not be read. Defaults "
							    "are in use, and changes are not saved in this session. Fix "
							    "or delete settings.json, then start again."));
		}
		if (options.close_after_ms > 0 && options.before_close) {
			// The hook may take a while (a frame capture); the close follows 500 ms after it returns.
			QTimer::singleShot(std::max(0, options.close_after_ms - 500), &window, [&window, &options] {
				options.before_close(window);
				QTimer::singleShot(500, &window, &QWidget::close);
			});
		} else if (options.close_after_ms > 0) {
			QTimer::singleShot(options.close_after_ms, &window, &QWidget::close);
		}
		result = app.exec();
		if (restart)
			*restart = window.restartRequested();
		if (restart_failure_text)
			*restart_failure_text = window.restartFailureText();
		if (window_report) {
			window_report->frame_geometry = window.frameGeometry();
			const QScreen *screen = window.screen();
			window_report->screen_available = screen ? screen->availableGeometry() : QRect();
			const yavcu::StatsSnapshot stats = window.stats();
			window_report->frames_presented = stats.presented;
			window_report->output_dropped = stats.dropped;
			window_report->settings_at_close = window.settings();
			window_report->save_failure_shown = window.saveFailureShown();
			window_report->notices = window.noticesForCheck();
			window_report->first_start_choice = window.firstStartChoiceRan();
			window_report->geometry_restored = window.savedGeometryApplied();
			window_report->handed_off = engine.tap().handoffs();
			window_report->loss = engine.frames().loss();
			window_report->first_picture_ms = window.firstPictureMs();
			window_report->first_present_ns = window.firstPresentNs();
			window_report->closed_ns = window.closedNs();
			window_report->capture_interval_ns = window.captureIntervalNs();
			window_report->monitor = screen ? screen->name().toStdString() : std::string();
			if (screen && screen == QGuiApplication::primaryScreen())
				window_report->monitor += " (primary)";
			window_report->refresh_hz = screen ? screen->refreshRate() : 0.0;
		}
	}
	yavcu::SetShaderCacheLog(nullptr); // before the engine goes away: a late save failure would call into it
	engine.stop();
	return result;
}
