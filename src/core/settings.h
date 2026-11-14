// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QString>

namespace yavcu {

struct Settings {
	// capture
	QString device_id;   // win-dshow device id; empty = pick the first device
	QString device_name; // shown in the status bar
	QString resolution;  // "1920x1080"; empty = device default
	qint64 frame_interval = 333333; // 100 ns units; 30 fps
	int video_format = 0;           // DShow::VideoFormat; 0 = any
	bool use_custom_audio = false;
	QString audio_device_id;
	// sound output
	QString monitor_id = QStringLiteral("default");
	QString monitor_name = QStringLiteral("Default");
	int volume_percent = 100; // 0..100
	bool muted = false;
	// view
	bool keep_aspect = true;
	bool always_on_top = false;
	bool show_status_bar = true;
	bool dark_mode = true; // the dark theme; a file without the field gets it
	QByteArray window_geometry; // QWidget::saveGeometry()
	bool operator==(const Settings &) const = default;
};
enum class LoadResult {
	Loaded,     // *out holds the file's settings
	Missing,    // no file; *out holds the defaults
	Bad,        // the file was not valid settings JSON and has been moved to settings.bad.json; defaults
	Unreadable, // the file exists but could not be read, or could not be set aside; it is left
	            // untouched; defaults. The caller must not save to this path.
};

// Always leaves *out valid. See LoadResult for what happens to the file.
LoadResult LoadSettings(const QString &path, Settings *out);
// Writes atomically; creates the folder if needed.
bool SaveSettings(const QString &path, const Settings &settings);

} // namespace yavcu
