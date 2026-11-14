// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/settings.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>

namespace yavcu {

static QJsonObject ToJson(const Settings &s)
{
	QJsonObject capture;
	capture["device_id"] = s.device_id;
	capture["device_name"] = s.device_name;
	capture["resolution"] = s.resolution;
	capture["frame_interval"] = s.frame_interval;
	capture["video_format"] = s.video_format;
	capture["use_custom_audio"] = s.use_custom_audio;
	capture["audio_device_id"] = s.audio_device_id;

	QJsonObject audio;
	audio["monitor_id"] = s.monitor_id;
	audio["monitor_name"] = s.monitor_name;
	audio["volume_percent"] = s.volume_percent;
	audio["muted"] = s.muted;

	QJsonObject view;
	view["keep_aspect"] = s.keep_aspect;
	view["always_on_top"] = s.always_on_top;
	view["show_status_bar"] = s.show_status_bar;
	view["dark_mode"] = s.dark_mode;
	view["window_geometry"] = QString::fromLatin1(s.window_geometry.toBase64());

	QJsonObject root;
	root["version"] = 1;
	root["capture"] = capture;
	root["audio"] = audio;
	root["view"] = view;
	return root;
}

static Settings FromJson(const QJsonObject &root)
{
	Settings s;
	const QJsonObject capture = root["capture"].toObject();
	const QJsonObject audio = root["audio"].toObject();
	const QJsonObject view = root["view"].toObject();

	s.device_id = capture["device_id"].toString();
	s.device_name = capture["device_name"].toString();
	s.resolution = capture["resolution"].toString();
	const qint64 interval = capture["frame_interval"].toInteger(s.frame_interval);
	if (interval > 0)
		s.frame_interval = interval;
	s.video_format = capture["video_format"].toInt(0);
	s.use_custom_audio = capture["use_custom_audio"].toBool(false);
	s.audio_device_id = capture["audio_device_id"].toString();

	s.monitor_id = audio["monitor_id"].toString(s.monitor_id);
	s.monitor_name = audio["monitor_name"].toString(s.monitor_name);
	s.volume_percent = std::clamp(audio["volume_percent"].toInt(100), 0, 100);
	s.muted = audio["muted"].toBool(false);

	s.keep_aspect = view["keep_aspect"].toBool(true);
	s.always_on_top = view["always_on_top"].toBool(false);
	s.show_status_bar = view["show_status_bar"].toBool(true);
	s.dark_mode = view["dark_mode"].toBool(true);
	s.window_geometry = QByteArray::fromBase64(view["window_geometry"].toString().toLatin1());
	return s;
}

LoadResult LoadSettings(const QString &path, Settings *out)
{
	*out = Settings{};
	QFile file(path);
	if (!file.exists())
		return LoadResult::Missing;

	if (!file.open(QIODevice::ReadOnly))
		return LoadResult::Unreadable;
	const QByteArray bytes = file.readAll();
	const bool read_ok = file.error() == QFileDevice::NoError;
	file.close();
	if (!read_ok)
		return LoadResult::Unreadable;

	QJsonParseError error;
	const QJsonDocument doc = QJsonDocument::fromJson(bytes, &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject()) {
		const QString bad = QFileInfo(path).dir().filePath(QStringLiteral("settings.bad.json"));
		if (QFile::exists(bad) && !QFile::remove(bad))
			return LoadResult::Unreadable;
		if (!QFile::rename(path, bad))
			return LoadResult::Unreadable;
		return LoadResult::Bad;
	}
	*out = FromJson(doc.object());
	return LoadResult::Loaded;
}

bool SaveSettings(const QString &path, const Settings &settings)
{
	if (!QDir().mkpath(QFileInfo(path).path()))
		return false;
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	file.write(QJsonDocument(ToJson(settings)).toJson());
	return file.commit();
}

} // namespace yavcu
