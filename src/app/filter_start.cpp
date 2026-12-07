// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/filter_start.h"
#include <QDir>
#include <QFile>

QString FilterMarkerPath(const QString &settings_folder)
{
	return QDir::toNativeSeparators(QDir(settings_folder).filePath(QStringLiteral("filter_loading.txt")));
}

QString FilterFilePath(const QString &settings_folder)
{
	return QDir::toNativeSeparators(QDir(settings_folder).filePath(QStringLiteral("filters.json")));
}

bool TakeFilterCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			   yavcu::FilterMarker *marker, QString *log, QByteArray *kept_text)
{
	log->clear();
	if (kept_text)
		kept_text->clear();
	const QString path = FilterMarkerPath(settings_folder);
	QFile file(path);
	if (!file.exists())
		return false;
	QByteArray text;
	if (file.open(QIODevice::ReadOnly)) {
		text = file.readAll();
		file.close();
	}
	yavcu::FilterMarker found;
	if (!yavcu::ParseFilterMarker(text.toStdString(), &found)) {
		QFile::remove(path);
		*log = QStringLiteral("filters: %1 named no filter; it is deleted").arg(path);
		return false;
	}
	const QString item = QString::fromStdString(yavcu::HeldBackItem(found));
	bool saved = true;
	if (!item.isEmpty()) {
		if (!settings->filters.crashed.contains(item))
			settings->filters.crashed.append(item);
		saved = !save_path.isEmpty() && yavcu::SaveSettings(save_path, *settings);
	}
	// Deleted only when the settings were saved: a crash before this line, or a save that failed, finds the file again at the
	// next start. The guard writes and deletes the same file while the filters are set up, so the caller writes it back from
	// *kept_text after that.
	if (saved)
		QFile::remove(path);
	else if (kept_text)
		*kept_text = text;
	const QString outcome = item.isEmpty() ? QStringLiteral("nothing is held back")
				: saved	       ? QStringLiteral("it is held back; [filters] crashed is saved")
					       : QStringLiteral("it is held back; the settings cannot be saved this session");
	// "set up" runs mostly at the start; "add" and "change" only while the program runs.
	const QString when = found.step == yavcu::FilterStep::SetUp ? QStringLiteral("at the last start") : QStringLiteral("during the last run");
	*log = QStringLiteral("filters: the %1 filter %2 (%3) closed the program at the step \"%4\" %5; %6")
		       .arg(QString::fromLatin1(yavcu::FilterKindName(found.kind)), QString::fromStdString(found.name),
			    QString::fromStdString(found.type_id), QString::fromLatin1(yavcu::FilterStepName(found.step)), when, outcome);
	*marker = found;
	return true;
}

yavcu::FilterSetup FilterSetupFor(const QString &settings_folder, const yavcu::Settings &settings)
{
	yavcu::FilterSetup setup;
	setup.file_path = FilterFilePath(settings_folder).toStdString();
	setup.marker_path = FilterMarkerPath(settings_folder).toStdString();
	for (const QString &item : settings.filters.crashed)
		setup.crashed.push_back(item.toStdString());
	return setup;
}
