// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/plugin_start.h"
#include <QDir>
#include <QFile>
#include <QStringList>
#include "core/plugin_list.h"
#include "engine/plugin_loader.h"

QString PluginMarkerPath(const QString &settings_folder)
{
	return QDir::toNativeSeparators(QDir(settings_folder).filePath(QStringLiteral("plugin_loading.txt")));
}

QString TakePluginCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			      QString *log, QByteArray *kept_text)
{
	log->clear();
	if (kept_text)
		kept_text->clear();
	const QString path = PluginMarkerPath(settings_folder);
	QFile file(path);
	if (!file.exists())
		return QString();
	QByteArray text;
	if (file.open(QIODevice::ReadOnly)) {
		text = file.readAll();
		file.close();
	}
	// A crash in obs_post_load_modules (the post-load marker) names every third-party plugin loaded then: each is held back,
	// as it cannot be told which one closed the program. Any other marker names the one plugin that was loading.
	QStringList names;
	const bool post_load = text.startsWith(yavcu::kPostLoadMarkerStart);
	if (post_load) {
		const QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
		for (int i = 1; i < lines.size(); ++i) {
			const QString name = lines[i].trimmed();
			if (!name.isEmpty() && !names.contains(name, Qt::CaseInsensitive))
				names.append(name);
		}
	} else {
		const QString name = QString::fromStdString(yavcu::PluginMarkerName(text.toStdString()));
		if (!name.isEmpty())
			names.append(name);
	}
	if (names.isEmpty()) {
		QFile::remove(path);
		*log = QStringLiteral("plugins: %1 named no plugin; it is deleted").arg(path);
		return QString();
	}
	for (const QString &name : names)
		if (!settings->plugins.crashed.contains(name, Qt::CaseInsensitive))
			settings->plugins.crashed.append(name);
	const bool saved = !save_path.isEmpty() && yavcu::SaveSettings(save_path, *settings);
	// Deleted only when the settings were saved: a crash before this line, or a save that failed, finds the file again at the
	// next start. The guard writes and deletes the same file while the plugins load, so the caller writes it back from
	// *kept_text after that.
	if (saved)
		QFile::remove(path);
	else if (kept_text)
		*kept_text = text;
	const QString list = names.join(QStringLiteral(", "));
	*log = QStringLiteral("plugins: %1 closed the program %2 at the last start, so %3 not loaded; %4")
		       .arg(list,
			    post_load ? QStringLiteral("after loading, while the plugins were being set up (post-load)")
				      : QStringLiteral("while it was loading"),
			    names.size() > 1 ? QStringLiteral("they are") : QStringLiteral("it is"),
			    saved ? QStringLiteral("[plugins] crashed is saved")
				  : QStringLiteral("the settings cannot be saved this session"));
	return list;
}

void RestoreCrashMarker(const QString &path, const QByteArray &text)
{
	if (text.isEmpty() || QFile::exists(path))
		return;
	QFile file(path);
	if (file.open(QIODevice::WriteOnly))
		file.write(text);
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
