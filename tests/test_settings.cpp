// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/settings.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <windows.h>

using yavcu::LoadResult;
using yavcu::LoadSettings;
using yavcu::SaveSettings;
using yavcu::Settings;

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

// Holds a file open with no sharing, so no other open, rename or delete of it succeeds. Closes the
// handle when it goes out of scope or when Close() is called.
class ExclusiveHold {
public:
	explicit ExclusiveHold(const QString &path)
		: handle_(CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()),
				      GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
				      nullptr))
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

TEST(settings_missing_file_gives_defaults)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	Settings s;
	s.volume_percent = 12;
	CHECK(LoadSettings(dir.filePath("settings.json"), &s) == LoadResult::Missing);
	CHECK(s == Settings{});
}

TEST(settings_round_trip)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("sub/settings.json"); // the folder does not exist yet
	Settings a;
	a.device_id = "AVerMedia HD Capture GC573 1:\\\\?\\pci#22ven_1461";
	a.device_name = "AVerMedia HD Capture GC573 1";
	a.resolution = "1920x1080";
	a.frame_interval = 166666;
	a.video_format = 201;
	a.use_custom_audio = true;
	a.audio_device_id = "Line In:xyz";
	a.monitor_id = "{0.0.0.00000000}.{abc}";
	a.monitor_name = "Speakers";
	a.volume_percent = 65;
	a.muted = true;
	a.keep_aspect = false;
	a.always_on_top = true;
	a.show_status_bar = false;
	a.window_geometry = QByteArray::fromHex("01d9d0cb0003000000");
	CHECK(SaveSettings(path, a));
	Settings b;
	CHECK(LoadSettings(path, &b) == LoadResult::Loaded);
	CHECK(a == b);
}

TEST(settings_bad_file_is_set_aside)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	const QByteArray bad = "{ this is not json";
	CHECK(WriteBytes(path, bad));
	Settings s;
	s.muted = true;
	CHECK(LoadSettings(path, &s) == LoadResult::Bad);
	CHECK(s == Settings{});
	CHECK(!QFile::exists(path));
	CHECK(QFile::exists(dir.filePath("settings.bad.json")));
	CHECK(ReadBytes(dir.filePath("settings.bad.json")) == bad);
}

TEST(settings_out_of_range_values_are_corrected)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	CHECK(WriteBytes(path, R"({"version":1,"capture":{"frame_interval":-5},"audio":{"volume_percent":250}})"));
	Settings s;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.frame_interval, 333333ll);
	CHECK_EQ(s.volume_percent, 100);
}

TEST(settings_file_that_cannot_be_opened_is_left_alone)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	const QByteArray good = R"({"version":1,"audio":{"volume_percent":40}})";
	CHECK(WriteBytes(path, good));
	Settings s;
	s.volume_percent = 12;
	{
		ExclusiveHold hold(path);
		CHECK(hold.IsHeld());
		CHECK(LoadSettings(path, &s) == LoadResult::Unreadable);
		hold.Close();
	}
	CHECK(s == Settings{});
	CHECK(!QFile::exists(dir.filePath("settings.bad.json")));
	CHECK(QFile::exists(path));
	CHECK(ReadBytes(path) == good);
}

TEST(settings_bad_file_that_cannot_be_set_aside_is_left_alone)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	const QString older = dir.filePath("settings.bad.json");
	const QByteArray bad = "{ this is not json";
	CHECK(WriteBytes(path, bad));
	CHECK(WriteBytes(older, "older bad content"));
	Settings s;
	s.muted = true;
	{
		ExclusiveHold hold(older);
		CHECK(hold.IsHeld());
		CHECK(LoadSettings(path, &s) == LoadResult::Unreadable);
		hold.Close();
	}
	CHECK(s == Settings{});
	CHECK(QFile::exists(path));
	CHECK(ReadBytes(path) == bad);
}

TEST(settings_root_that_is_not_an_object_is_bad)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	CHECK(WriteBytes(path, "[]"));
	Settings s;
	s.always_on_top = true;
	CHECK(LoadSettings(path, &s) == LoadResult::Bad);
	CHECK(s == Settings{});
	CHECK(!QFile::exists(path));
	CHECK(ReadBytes(dir.filePath("settings.bad.json")) == "[]");
}

TEST(settings_older_bad_file_is_replaced)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	const QString older = dir.filePath("settings.bad.json");
	const QByteArray bad = "{ newer bad content";
	CHECK(WriteBytes(older, "older bad content"));
	CHECK(WriteBytes(path, bad));
	Settings s;
	s.keep_aspect = false;
	CHECK(LoadSettings(path, &s) == LoadResult::Bad);
	CHECK(s == Settings{});
	CHECK(!QFile::exists(path));
	CHECK(ReadBytes(older) == bad);
}

TEST(settings_wrong_typed_field_falls_back_to_its_default)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	CHECK(WriteBytes(path, R"({"version":1,"audio":{"volume_percent":"x","muted":5}})"));
	Settings s;
	s.volume_percent = 12;
	s.muted = true;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.volume_percent, 100);
	CHECK_EQ(s.muted, false);
	CHECK(s == Settings{});
}

TEST(settings_dark_mode_defaults_to_on)
{
	CHECK(Settings{}.dark_mode);
}

TEST(settings_dark_mode_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	Settings a;
	a.dark_mode = false;
	CHECK(SaveSettings(path, a));
	Settings b;
	CHECK(LoadSettings(path, &b) == LoadResult::Loaded);
	CHECK_EQ(b.dark_mode, false);
	CHECK(a == b);
	a.dark_mode = true;
	CHECK(SaveSettings(path, a));
	CHECK(LoadSettings(path, &b) == LoadResult::Loaded);
	CHECK_EQ(b.dark_mode, true);
}

TEST(settings_file_without_dark_mode_loads_as_dark)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	// A file written before the dark theme existed.
	CHECK(WriteBytes(path, R"({"version":1,"view":{"keep_aspect":true,"always_on_top":false,"show_status_bar":true}})"));
	Settings s;
	s.dark_mode = false;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.dark_mode, true);
}

TEST(settings_file_with_dark_mode_false_loads_as_light)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	CHECK(WriteBytes(path, R"({"version":1,"view":{"dark_mode":false}})"));
	Settings s;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.dark_mode, false);
}
