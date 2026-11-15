// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/settings.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QStringList>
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
	CHECK(LoadSettings(dir.filePath("yavcu.ini"), &s) == LoadResult::Missing);
	CHECK(s == Settings{});
}

TEST(settings_preferred_display_defaults_to_auto)
{
	CHECK_EQ(Settings{}.preferred_display, 0);
}

TEST(settings_round_trip)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("sub/yavcu.ini"); // the folder does not exist yet
	Settings a;
	a.device_id = "AVerMedia HD Capture GC573 1:\\\\?\\pci#22ven_1461;x=y";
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
	a.advanced_status_bar = true;
	a.always_on_top = true;
	a.show_status_bar = false;
	a.dark_mode = false;
	a.preferred_display = 2;
	a.window_geometry = QByteArray::fromHex("01d9d0cb0003000000");
	CHECK(SaveSettings(path, a));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(warnings.isEmpty());
}

TEST(settings_file_is_plain_ini_text)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.volume_percent = 65;
	a.preferred_display = 2;
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("[audio]\n"));
	CHECK(text.contains("volume_percent=65\n"));
	CHECK(text.contains("[display]\npreferred=2\n"));
	CHECK(!text.contains("{")); // not JSON
}

TEST(settings_bad_lines_fall_back_and_the_rest_is_kept)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "this line is nothing\n"
			       "[audio]\n"
			       "volume_percent=abc\n"
			       "muted=true\n"
			       "[view\n"
			       "dark_mode=false\n"
			       "[view]\n"
			       "keep_aspect=maybe\n"
			       "always_on_top=true\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK_EQ(s.volume_percent, 100); // not a number: the default
	CHECK_EQ(s.muted, true);         // the rest of the section is kept
	CHECK_EQ(s.dark_mode, true);     // under the broken header: ignored, the default
	CHECK_EQ(s.keep_aspect, true);   // not a yes/no value: the default
	CHECK_EQ(s.always_on_top, true); // the next good section works again
	CHECK_EQ(warnings.size(), 4);    // the nothing line, the number, the header, the yes/no
}

TEST(settings_out_of_range_values_are_corrected)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[capture]\nframe_interval=-5\n[audio]\nvolume_percent=250\n[display]\npreferred=7\n"));
	Settings s;
	s.preferred_display = 2;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.frame_interval, 333333ll);
	CHECK_EQ(s.volume_percent, 100);
	CHECK_EQ(s.preferred_display, 0);
}

TEST(settings_comments_bom_crlf_case_and_spaces_are_accepted)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "\xEF\xBB\xBF; a comment\r\n# another\r\n[Audio]\r\n  Volume_Percent = 40 \r\n"
			       "[Unknown]\r\nthing=1\r\n[display]\r\npreferred=1\r\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK_EQ(s.volume_percent, 40);
	CHECK_EQ(s.preferred_display, 1);
	CHECK(warnings.isEmpty()); // an unknown section and key are not errors
}

TEST(settings_file_that_cannot_be_opened_is_left_alone)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	const QByteArray good = "[audio]\nvolume_percent=40\n";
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
	CHECK(QFile::exists(path));
	CHECK(ReadBytes(path) == good);
}

TEST(settings_save_fails_when_the_file_is_read_only_and_leaves_it_alone)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	const QByteArray good = "[audio]\nvolume_percent=40\n";
	CHECK(WriteBytes(path, good));
	CHECK(QFile::setPermissions(path, QFileDevice::ReadOwner));
	Settings a;
	a.volume_percent = 10;
	CHECK(!SaveSettings(path, a));
	CHECK(ReadBytes(path) == good);
	CHECK(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner)); // so the folder can be removed
}

TEST(settings_dark_mode_defaults_to_on)
{
	CHECK(Settings{}.dark_mode);
}

TEST(settings_dark_mode_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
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
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[view]\nkeep_aspect=true\nalways_on_top=false\nshow_status_bar=true\n"));
	Settings s;
	s.dark_mode = false;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.dark_mode, true);
}

TEST(settings_file_with_dark_mode_false_loads_as_light)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[view]\ndark_mode=false\n"));
	Settings s;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.dark_mode, false);
}

TEST(settings_legacy_json_is_read_and_left_alone)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	const QByteArray json = R"({"version":1,"capture":{"device_id":"cam:1","device_name":"Cam","resolution":"1280x720",)"
				R"("frame_interval":166666},"audio":{"volume_percent":40,"muted":true},)"
				R"("view":{"dark_mode":false,"window_geometry":"AQIDBA=="}})";
	CHECK(WriteBytes(path, json));
	Settings s;
	CHECK(yavcu::LoadLegacyJsonSettings(path, &s));
	CHECK_EQ(s.device_id, QStringLiteral("cam:1"));
	CHECK_EQ(s.device_name, QStringLiteral("Cam"));
	CHECK_EQ(s.resolution, QStringLiteral("1280x720"));
	CHECK_EQ(s.frame_interval, 166666ll);
	CHECK_EQ(s.volume_percent, 40);
	CHECK_EQ(s.muted, true);
	CHECK_EQ(s.dark_mode, false);
	CHECK(s.window_geometry == QByteArray::fromHex("01020304"));
	CHECK_EQ(s.preferred_display, 0);
	CHECK(ReadBytes(path) == json);
}

TEST(settings_keep_copy_copies_replaces_an_older_bad_and_leaves_the_original)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "first"));
	CHECK(WriteBytes(path + ".bad", "older"));
	CHECK(yavcu::KeepCopyOfSettingsFile(path));
	CHECK(ReadBytes(path + ".bad") == QByteArray("first"));
	CHECK(ReadBytes(path) == QByteArray("first"));
	CHECK(!yavcu::KeepCopyOfSettingsFile(dir.filePath("missing.ini")));
}

TEST(settings_legacy_json_that_is_missing_or_invalid_gives_false_and_defaults)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("settings.json");
	Settings s;
	s.muted = true;
	CHECK(!yavcu::LoadLegacyJsonSettings(path, &s));
	CHECK(s == Settings{});
	CHECK(WriteBytes(path, "{ this is not json"));
	s.muted = true;
	CHECK(!yavcu::LoadLegacyJsonSettings(path, &s));
	CHECK(s == Settings{});
	CHECK(QFile::exists(path)); // never moved or deleted
}

TEST(settings_framegen_and_sync_offset_default_to_off_and_zero)
{
	CHECK(Settings{}.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK_EQ(Settings{}.framegen_vsync_notice_shown, false);
	CHECK_EQ(Settings{}.audio_sync_offset_ms, 0);
}

TEST(settings_framegen_and_sync_offset_round_trip)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.framegen_mode = yavcu::FrameGenMode::Auto;
	a.framegen_vsync_notice_shown = true;
	a.audio_sync_offset_ms = -35;
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("[framegen]\nmode=auto\nvsync_notice_shown=true\n"));
	CHECK(text.contains("sync_offset_ms=-35\n"));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(warnings.isEmpty());
}

TEST(settings_video_defaults_to_vsync_on_and_no_crop)
{
	CHECK_EQ(Settings{}.vsync, true);
	CHECK_EQ(Settings{}.crop_top, 0);
	CHECK_EQ(Settings{}.crop_bottom, 0);
	CHECK_EQ(Settings{}.crop_left, 0);
	CHECK_EQ(Settings{}.crop_right, 0);
}

TEST(settings_video_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.vsync = false;
	a.crop_top = 140;
	a.crop_bottom = 150;
	a.crop_left = 8;
	a.crop_right = 12;
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("[video]\nvsync=false\ncrop_top=140\ncrop_bottom=150\ncrop_left=8\ncrop_right=12\n"));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK_EQ(b.vsync, false);
	CHECK_EQ(b.crop_top, 140);
	CHECK_EQ(b.crop_bottom, 150);
	CHECK_EQ(b.crop_left, 8);
	CHECK_EQ(b.crop_right, 12);
	CHECK(warnings.isEmpty());
}

TEST(settings_bad_video_values_fall_back)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[video]\ncrop_top=9000\ncrop_left=-3\nvsync=maybe\ncrop_right=5\n"));
	Settings s;
	s.vsync = false;
	s.crop_top = 7;
	s.crop_left = 7;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK_EQ(s.vsync, true);
	CHECK_EQ(s.crop_top, 0);
	CHECK_EQ(s.crop_left, 0);
	CHECK_EQ(s.crop_right, 5); // the rest of the section is kept
	CHECK_EQ(warnings.size(), 3);
}

TEST(settings_bad_framegen_mode_and_sync_offset_fall_back)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[framegen]\nmode=sometimes\n[audio]\nsync_offset_ms=5000\n"));
	Settings s;
	s.framegen_mode = yavcu::FrameGenMode::Always;
	s.audio_sync_offset_ms = 9;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK_EQ(s.audio_sync_offset_ms, 0);
	CHECK_EQ(warnings.size(), 2);
}

TEST(settings_advanced_status_bar_defaults_to_off_and_round_trips)
{
	CHECK_EQ(Settings{}.advanced_status_bar, false);
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.advanced_status_bar = true;
	CHECK(SaveSettings(path, a));
	Settings b;
	CHECK(LoadSettings(path, &b) == LoadResult::Loaded);
	CHECK_EQ(b.advanced_status_bar, true);
	CHECK(a == b);
}
