// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/profile_files.h"
#include <windows.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include "core/profiles.h"

namespace yavcu {
namespace {

QString ProfileFolder(const QString &settings_folder, const QString &name)
{
	return QDir(ProfilesFolder(settings_folder)).filePath(name);
}

bool ReadAll(const QString &path, QByteArray *out)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return false;
	*out = file.readAll();
	return file.error() == QFileDevice::NoError;
}

const wchar_t *Wide(const QString &text)
{
	return reinterpret_cast<const wchar_t *>(text.utf16());
}

} // namespace

QString ProfilesFolder(const QString &settings_folder)
{
	return QDir(settings_folder).filePath(QStringLiteral("profiles"));
}

QStringList ListProfiles(const QString &settings_folder)
{
	QStringList names;
	if (settings_folder.isEmpty())
		return names;
	const QDir dir(ProfilesFolder(settings_folder));
	for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
		if (QFileInfo(QDir(dir.filePath(name)).filePath(QStringLiteral("yavcu.ini"))).isFile())
			names << name;
	return SortProfileNames(names);
}

bool ReadProfile(const QString &settings_folder, const QString &name, ProfileFiles *out, QString *reason)
{
	*out = ProfileFiles{};
	const QDir dir(ProfileFolder(settings_folder, name));
	ProfileFiles files;
	if (!ReadAll(dir.filePath(QStringLiteral("yavcu.ini")), &files.settings)) {
		*reason = QStringLiteral("its yavcu.ini could not be read");
		return false;
	}
	const QString filters = dir.filePath(QStringLiteral("filters.json"));
	if (QFileInfo::exists(filters)) {
		if (!ReadAll(filters, &files.filters)) {
			*reason = QStringLiteral("its filters.json could not be read");
			return false;
		}
		const QJsonDocument doc = QJsonDocument::fromJson(files.filters);
		if (!doc.isObject() || !doc.object().value(QStringLiteral("filters")).isArray()) {
			*reason = QStringLiteral("its filters.json is not a list of filters");
			return false;
		}
	}
	*out = files;
	return true;
}

bool WriteFileAtomically(const QString &path, const QByteArray &bytes)
{
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	if (file.write(bytes) != bytes.size()) {
		file.cancelWriting();
		return false;
	}
	return file.commit();
}

bool WriteProfile(const QString &settings_folder, const QString &name, const QByteArray &settings_text,
		  const QByteArray &filters_text, QString *reason)
{
	const QDir dir(ProfileFolder(settings_folder, name));
	// filters.json first: the folder is listed as a profile once its yavcu.ini exists.
	if (!QDir().mkpath(dir.path()) || !WriteFileAtomically(dir.filePath(QStringLiteral("filters.json")), filters_text) ||
	    !WriteFileAtomically(dir.filePath(QStringLiteral("yavcu.ini")), settings_text)) {
		*reason = QStringLiteral("its folder could not be written");
		return false;
	}
	return true;
}

bool RenameProfile(const QString &settings_folder, const QString &from, const QString &to)
{
	const QString a = QDir::toNativeSeparators(ProfileFolder(settings_folder, from));
	const QString b = QDir::toNativeSeparators(ProfileFolder(settings_folder, to));
	return MoveFileExW(Wide(a), Wide(b), 0) != 0;
}

bool DeleteProfile(const QString &settings_folder, const QString &name)
{
	QDir dir(ProfileFolder(settings_folder, name));
	return !name.isEmpty() && dir.exists() && dir.removeRecursively();
}

} // namespace yavcu
