// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/profile_files.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QTemporaryDir>
#include <windows.h>

using yavcu::DeleteProfile;
using yavcu::ListProfiles;
using yavcu::ProfileFiles;
using yavcu::ProfilesFolder;
using yavcu::ReadProfile;
using yavcu::RenameProfile;
using yavcu::WriteFileAtomically;
using yavcu::WriteProfile;

namespace {

bool WriteBytes(const QString &path, const QByteArray &bytes)
{
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly))
		return false;
	const bool ok = f.write(bytes) == bytes.size();
	f.close();
	return ok;
}

QByteArray ReadBytes(const QString &path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly))
		return {};
	return f.readAll();
}

// Holds a file open with no sharing, so no other open, rename or delete of it succeeds.
class ExclusiveHold {
public:
	explicit ExclusiveHold(const QString &path)
		: handle_(CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ, 0,
				      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr))
	{
	}
	~ExclusiveHold() { Close(); }
	ExclusiveHold(const ExclusiveHold &) = delete;
	ExclusiveHold &operator=(const ExclusiveHold &) = delete;
	bool IsHeld() const { return handle_ != INVALID_HANDLE_VALUE; }
	void Close()
	{
		if (handle_ != INVALID_HANDLE_VALUE) {
			CloseHandle(handle_);
			handle_ = INVALID_HANDLE_VALUE;
		}
	}

private:
	HANDLE handle_;
};

} // namespace

TEST(profile_files_list_only_folders_with_settings)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	CHECK(ListProfiles(dir.path()).isEmpty());
	CHECK(ListProfiles(QString()).isEmpty());
	CHECK(ProfilesFolder(dir.path()) == QDir(dir.path()).filePath("profiles"));
	for (const char *name : {"switch", "PS5", "Atari"}) {
		CHECK(QDir().mkpath(dir.filePath(QString("profiles/") + name)));
		CHECK(WriteBytes(dir.filePath(QString("profiles/") + name + "/yavcu.ini"), "[video]\n"));
	}
	CHECK(QDir().mkpath(dir.filePath("profiles/Empty")));
	CHECK(WriteBytes(dir.filePath("profiles/Empty/filters.json"), "{\"filters\": []}"));
	CHECK(WriteBytes(dir.filePath("profiles/Loose.ini"), "[video]\n"));
	CHECK(ListProfiles(dir.path()) == (QStringList{"Atari", "PS5", "switch"}));
}

TEST(profile_files_write_and_read)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	QString reason;
	CHECK(WriteProfile(dir.path(), "PS5", "[video]\ncrop_top=16\n", "{\"filters\": []}", &reason));
	const QString folder = dir.filePath("profiles/PS5");
	CHECK(ReadBytes(folder + "/yavcu.ini") == QByteArray("[video]\ncrop_top=16\n"));
	CHECK(ReadBytes(folder + "/filters.json") == QByteArray("{\"filters\": []}"));
	ProfileFiles files;
	CHECK(ReadProfile(dir.path(), "PS5", &files, &reason));
	CHECK(reason.isEmpty());
	CHECK(files.settings == QByteArray("[video]\ncrop_top=16\n"));
	CHECK(files.filters == QByteArray("{\"filters\": []}"));
	CHECK(WriteProfile(dir.path(), "PS5", "[video]\ncrop_top=8\n", "{\"filters\": [{}]}", &reason));
	CHECK(ReadBytes(folder + "/yavcu.ini") == QByteArray("[video]\ncrop_top=8\n"));
	CHECK(ReadBytes(folder + "/filters.json") == QByteArray("{\"filters\": [{}]}"));
	QStringList names = QDir(folder).entryList(QDir::Files);
	names.sort();
	CHECK(names == (QStringList{"filters.json", "yavcu.ini"}));
}

TEST(profile_files_a_profile_without_filters_has_none)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	CHECK(QDir().mkpath(dir.filePath("profiles/Hand")));
	CHECK(WriteBytes(dir.filePath("profiles/Hand/yavcu.ini"), "[video]\n"));
	ProfileFiles files;
	QString reason;
	CHECK(ReadProfile(dir.path(), "Hand", &files, &reason));
	CHECK(files.settings == QByteArray("[video]\n"));
	CHECK(files.filters.isEmpty());
}

TEST(profile_files_read_failures_give_their_reason)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	QString reason;
	CHECK(WriteProfile(dir.path(), "PS5", "[video]\n", "{\"filters\": []}", &reason));
	const QString ini = dir.filePath("profiles/PS5/yavcu.ini");
	const QString json = dir.filePath("profiles/PS5/filters.json");
	ProfileFiles files;
	{
		ExclusiveHold hold(ini);
		CHECK(hold.IsHeld());
		reason.clear();
		CHECK(!ReadProfile(dir.path(), "PS5", &files, &reason));
		CHECK(reason == QStringLiteral("its yavcu.ini could not be read"));
		CHECK(files.settings.isEmpty() && files.filters.isEmpty());
	}
	{
		ExclusiveHold hold(json);
		CHECK(hold.IsHeld());
		reason.clear();
		CHECK(!ReadProfile(dir.path(), "PS5", &files, &reason));
		CHECK(reason == QStringLiteral("its filters.json could not be read"));
		CHECK(files.settings.isEmpty() && files.filters.isEmpty());
	}
	for (const char *bad : {"not json", "{\"other\": []}", "[1]"}) {
		CHECK(WriteBytes(json, bad));
		reason.clear();
		CHECK(!ReadProfile(dir.path(), "PS5", &files, &reason));
		CHECK(reason == QStringLiteral("its filters.json is not a list of filters"));
		CHECK(files.settings.isEmpty() && files.filters.isEmpty());
	}
	reason.clear();
	CHECK(!ReadProfile(dir.path(), "Missing", &files, &reason));
	CHECK(reason == QStringLiteral("its yavcu.ini could not be read"));
}

TEST(profile_files_write_failure_gives_its_reason)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	CHECK(WriteBytes(dir.filePath("profiles"), "a file, not a folder"));
	QString reason;
	CHECK(!WriteProfile(dir.path(), "PS5", "[video]\n", "{\"filters\": []}", &reason));
	CHECK(reason == QStringLiteral("its folder could not be written"));
}

TEST(profile_files_rename_and_delete)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	QString reason;
	CHECK(WriteProfile(dir.path(), "PS5", "[video]\n", "{\"filters\": []}", &reason));
	CHECK(RenameProfile(dir.path(), "PS5", "PS5 Pro"));
	CHECK(ListProfiles(dir.path()) == (QStringList{"PS5 Pro"}));
	CHECK(RenameProfile(dir.path(), "PS5 Pro", "ps5 pro"));
	CHECK(ListProfiles(dir.path()) == (QStringList{"ps5 pro"}));
	CHECK(WriteProfile(dir.path(), "Atari", "[video]\n", "{\"filters\": []}", &reason));
	CHECK(!RenameProfile(dir.path(), "Atari", "ps5 pro"));
	CHECK(ListProfiles(dir.path()) == (QStringList{"Atari", "ps5 pro"}));
	CHECK(DeleteProfile(dir.path(), "ps5 pro"));
	CHECK(!QDir(dir.filePath("profiles/ps5 pro")).exists());
	CHECK(ListProfiles(dir.path()) == (QStringList{"Atari"}));
	CHECK(DeleteProfile(dir.path(), "Atari"));
	CHECK(ListProfiles(dir.path()).isEmpty());
	CHECK(!DeleteProfile(dir.path(), "Atari"));
}

TEST(profile_files_rename_onto_a_name_differing_in_capitals_fails)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	QString reason;
	CHECK(WriteProfile(dir.path(), "PS5", "[video]\n", "{\"filters\": []}", &reason));
	CHECK(WriteProfile(dir.path(), "Atari", "[video]\n", "{\"filters\": []}", &reason));
	CHECK(!RenameProfile(dir.path(), "Atari", "ps5"));
	CHECK(ListProfiles(dir.path()) == (QStringList{"Atari", "PS5"}));
}

TEST(profile_files_names_cannot_leave_the_profiles_folder)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	QString reason;
	CHECK(WriteProfile(dir.path(), "PS5", "[video]\n", "{\"filters\": []}", &reason));
	CHECK(WriteBytes(dir.filePath("yavcu.ini"), "[video]\n"));
	const QStringList bad = {QString(), ".", "..", "a/b", "a\\b", "../PS5", dir.path(), dir.filePath("profiles/PS5"), "C:", "x:y"};
	for (const QString &name : bad) {
		CHECK(!DeleteProfile(dir.path(), name));
		CHECK(!RenameProfile(dir.path(), "PS5", name));
		CHECK(!RenameProfile(dir.path(), name, "Other"));
		reason.clear();
		CHECK(!WriteProfile(dir.path(), name, "[video]\n", "{\"filters\": []}", &reason));
		CHECK(reason == QStringLiteral("its folder could not be written"));
		ProfileFiles files;
		reason.clear();
		CHECK(!ReadProfile(dir.path(), name, &files, &reason));
		CHECK(reason == QStringLiteral("its yavcu.ini could not be read"));
		CHECK(QDir(dir.path()).exists() && QFileInfo::exists(dir.filePath("yavcu.ini")));
		CHECK(ListProfiles(dir.path()) == (QStringList{"PS5"}));
	}
	// A null reason is allowed.
	ProfileFiles files;
	CHECK(!ReadProfile(dir.path(), "Missing", &files, nullptr));
	CHECK(ReadProfile(dir.path(), "PS5", &files, nullptr));
	CHECK(!WriteProfile(dir.path(), "..", "[video]\n", "{}", nullptr));
}

TEST(profile_files_write_atomically)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("a.txt");
	CHECK(WriteFileAtomically(path, "abc"));
	CHECK(ReadBytes(path) == QByteArray("abc"));
	CHECK(!WriteFileAtomically(dir.filePath("no-such-folder/a.txt"), "abc"));
}
