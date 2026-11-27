// SPDX-License-Identifier: GPL-2.0-or-later
// File > Profile's folders (plan 25): <settings folder>\profiles\<name>\yavcu.ini (the profile's keys, core/profiles.h) and
// filters.json (the filters as the program saves them). The settings folder is the folder of yavcu.ini, the program's folder.
#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>

namespace yavcu {

QString ProfilesFolder(const QString &settings_folder);
// The profiles: the folders of ProfilesFolder that hold a yavcu.ini, sorted (SortProfileNames); empty without a settings folder.
QStringList ListProfiles(const QString &settings_folder);

struct ProfileFiles {
	QByteArray settings; // yavcu.ini
	QByteArray filters;  // filters.json; empty when the profile has none (no filters, plan decision 8)
};
// False with *reason (null allowed; "its yavcu.ini could not be read", "its filters.json could not be read", "its filters.json is not a list of
// filters") when the files cannot be used; *out is then empty.
bool ReadProfile(const QString &settings_folder, const QString &name, ProfileFiles *out, QString *reason);
// Makes the folder and writes filters.json, then yavcu.ini, each through a temporary file; false with *reason ("its folder could
// not be written").
bool WriteProfile(const QString &settings_folder, const QString &name, const QByteArray &settings_text,
		  const QByteArray &filters_text, QString *reason);
// MoveFileExW of the folder (a change of capitals alone works); false when it failed or the name is taken.
bool RenameProfile(const QString &settings_folder, const QString &from, const QString &to);
// The folder and everything in it; false when it was not there or could not be removed.
bool DeleteProfile(const QString &settings_folder, const QString &name);
// QSaveFile: the bytes, or nothing when the write fails.
bool WriteFileAtomically(const QString &path, const QByteArray &bytes);

} // namespace yavcu
