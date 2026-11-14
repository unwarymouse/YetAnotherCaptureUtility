// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/viewer.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QScreen>
#include <QTimer>
#include <algorithm>
#include <string>
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "ui/main_window.h"
#include "ui/theme.h"

int RunViewer(QApplication &app, const ViewerOptions &options, ViewerReport *window_report)
{
	const QDir folder(options.data_folder);
	const QString settings_path = folder.filePath(QStringLiteral("settings.json"));
	const QString log_path = folder.filePath(QStringLiteral("yavcu.log"));

	yavcu::Engine engine;
	std::string error;
	if (!engine.start(log_path.toStdString(), folder.filePath(QStringLiteral("plugin_config")).toStdString(), &error)) {
		if (window_report) {
			window_report->engine_error = QString::fromStdString(error);
			return 1;
		}
		QMessageBox::critical(nullptr, QApplication::applicationName(),
				      QString::fromStdString(error) + QStringLiteral("\n\nThe log is at ") + log_path);
		return 1;
	}

	int result = 0;
	{
		const bool existed = QFileInfo::exists(settings_path);
		yavcu::Settings settings;
		const yavcu::LoadResult loaded = yavcu::LoadSettings(settings_path, &settings);
		if (options.force_muted)
			settings.muted = true;
		// Before the window is constructed, so nothing is shown in the other theme first.
		yavcu::ApplyTheme(settings.dark_mode);
		// An unreadable file must not be overwritten: an empty path turns saving off.
		const bool unreadable = loaded == yavcu::LoadResult::Unreadable;
		MainWindow window(engine, settings, unreadable ? QString() : settings_path, options.data_folder, false,
				  options.no_activate);
		window.show();
		if (window_report) {
			window_report->settings_existed = existed;
			window_report->load = loaded;
			window_report->device_name = window.settings().device_name; // chosen or restored at start
		} else if (loaded == yavcu::LoadResult::Bad) {
			// A message box, not a status bar message, so a screen reader reads it.
			QMessageBox::warning(&window, QApplication::applicationName(),
					     QStringLiteral("The settings file could not be read and was set aside as "
							    "settings.bad.json. Defaults are in use."));
		} else if (unreadable) {
			QMessageBox::warning(&window, QApplication::applicationName(),
					     QStringLiteral("The settings file could not be read. Defaults are in use, and "
							    "changes are not saved in this session."));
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
		if (window_report) {
			window_report->frame_geometry = window.frameGeometry();
			const QScreen *screen = window.screen();
			window_report->screen_available = screen ? screen->availableGeometry() : QRect();
			const yavcu::StatsSnapshot stats = window.stats();
			window_report->frames_presented = stats.presented;
			window_report->output_dropped = stats.dropped;
			window_report->settings_at_close = window.settings();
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
	engine.stop();
	return result;
}
