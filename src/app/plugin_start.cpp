// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/plugin_start.h"
#include <QDir>
#include <QFile>
#include "core/plugin_list.h"

QString PluginMarkerPath(const QString &settings_folder)
{
	return QDir::toNativeSeparators(QDir(settings_folder).filePath(QStringLiteral("plugin_loading.txt")));
}

QString TakePluginCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			      QString *log)
{
	log->clear();
	const QString path = PluginMarkerPath(settings_folder);
	QFile file(path);
	if (!file.exists())
		return QString();
	QByteArray text;
	if (file.open(QIODevice::ReadOnly)) {
		text = file.readAll();
		file.close();
	}
	const QString name = QString::fromStdString(yavcu::PluginMarkerName(text.toStdString()));
	if (name.isEmpty()) {
		QFile::remove(path);
		*log = QStringLiteral("plugins: %1 named no plugin; it is deleted").arg(path);
		return QString();
	}
	if (!settings->plugins.crashed.contains(name, Qt::CaseInsensitive))
		settings->plugins.crashed.append(name);
	const bool saved = !save_path.isEmpty() && yavcu::SaveSettings(save_path, *settings);
	// Deleted only after the settings were saved: a crash before this line finds the file again at the next start.
	QFile::remove(path);
	*log = QStringLiteral("plugins: %1 closed the program while it was loading at the last start, so it is not loaded; %2")
		       .arg(name, saved ? QStringLiteral("[plugins] crashed is saved")
					: QStringLiteral("the settings cannot be saved this session"));
	return name;
}

yavcu::PluginLoadOptions PluginOptions(const QString &settings_folder, const yavcu::Settings &settings, bool system_folders,
				       const QString &check_folder)
{
	yavcu::PluginLoadOptions options;
	options.check_folder = QDir::toNativeSeparators(check_folder).toStdString();
	options.system_folders = system_folders && check_folder.isEmpty();
	options.marker_path = PluginMarkerPath(settings_folder).toStdString();
	for (const QString &name : settings.plugins.off)
		options.off.push_back(name.toStdString());
	for (const QString &name : settings.plugins.crashed)
		options.crashed.push_back(name.toStdString());
	return options;
}
