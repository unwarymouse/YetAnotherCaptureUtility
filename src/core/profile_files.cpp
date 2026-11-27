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

// The folder of a profile; empty for a name that is not a plain folder name directly inside ProfilesFolder ("", ".", "..", a name
// with / \ or :, or anything else whose cleaned path has another parent), so no call can reach outside the profiles' folder.
QString ProfileFolder(const QString &settings_folder, const QString &name)
{
	if (settings_folder.isEmpty() || name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..") ||
	    name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) || name.contains(QLatin1Char(':')))
		return QString();
	const QString folder = QDir::cleanPath(QDir(ProfilesFolder(settings_folder)).filePath(name));
	const QString parent = QDir::cleanPath(ProfilesFolder(settings_folder));
	if (QFileInfo(folder).dir().path().compare(parent, Qt::CaseInsensitive) != 0)
		return QString();
	return folder;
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
	QString local_reason;
	QString &why = reason ? *reason : local_reason;
	const QString folder = ProfileFolder(settings_folder, name);
	const QDir dir(folder);
	ProfileFiles files;
	if (folder.isEmpty() || !ReadAll(dir.filePath(QStringLiteral("yavcu.ini")), &files.settings)) {
		why = QStringLiteral("its yavcu.ini could not be read");
		return false;
	}
	const QString filters = dir.filePath(QStringLiteral("filters.json"));
	if (QFileInfo::exists(filters)) {
		if (!ReadAll(filters, &files.filters)) {
			why = QStringLiteral("its filters.json could not be read");
			return false;
		}
		const QJsonDocument doc = QJsonDocument::fromJson(files.filters);
		if (!doc.isObject() || !doc.object().value(QStringLiteral("filters")).isArray()) {
			why = QStringLiteral("its filters.json is not a list of filters");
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
	const QString folder = ProfileFolder(settings_folder, name);
	const QDir dir(folder);
	// filters.json first: the folder is listed as a profile once its yavcu.ini exists. Each file is atomic but the pair is not, so
	// a failure between them can leave a mix of old and new files, and the caller reports it.
	if (folder.isEmpty() || !QDir().mkpath(dir.path()) ||
	    !WriteFileAtomically(dir.filePath(QStringLiteral("filters.json")), filters_text) ||
	    !WriteFileAtomically(dir.filePath(QStringLiteral("yavcu.ini")), settings_text)) {
		if (reason)
			*reason = QStringLiteral("its folder could not be written");
		return false;
	}
	return true;
}

bool RenameProfile(const QString &settings_folder, const QString &from, const QString &to)
{
	const QString from_folder = ProfileFolder(settings_folder, from);
	const QString to_folder = ProfileFolder(settings_folder, to);
	if (from_folder.isEmpty() || to_folder.isEmpty())
		return false;
	const QString a = QDir::toNativeSeparators(from_folder);
	const QString b = QDir::toNativeSeparators(to_folder);
	return MoveFileExW(Wide(a), Wide(b), 0) != 0;
}

bool DeleteProfile(const QString &settings_folder, const QString &name)
{
	const QString folder = ProfileFolder(settings_folder, name);
	QDir dir(folder);
	return !folder.isEmpty() && dir.exists() && dir.removeRecursively();
}

} // namespace yavcu
