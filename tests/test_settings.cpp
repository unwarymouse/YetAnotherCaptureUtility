// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/settings.h"
#include "core/profiles.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>
#include <windows.h>

using yavcu::FilterSettings;
using yavcu::LoadResult;
using yavcu::LoadSettings;
using yavcu::SaveSettings;
using yavcu::Settings;
using yavcu::SettingsFromText;
using yavcu::SettingsText;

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
	a.renderer = yavcu::Renderer::D3D12;
	a.framegen_mode = yavcu::FrameGenMode::Driver;
	a.framegen_driver_notice_shown = true;
	a.capture_kind = yavcu::CaptureKind::Window;
	a.window_title = "Level 1: the \"start\"";
	a.window_class = "UnrealWindow";
	a.window_exe = "game.exe";
	a.capture_display = 2;
	a.capture_cursor = false;
	a.window_sound = false;
	a.display_sound_window = "Music Player:MusicWnd:player.exe";
	a.window_sound_notice_shown = true;
	a.game_mode = yavcu::GameMode::Window;
	a.game_anticheat = false;
	CHECK(SaveSettings(path, a));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(warnings.isEmpty());
}

TEST(settings_plugins_round_trip)
{
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	Settings s;
	s.plugins.off = QStringList({QStringLiteral("obs-shaderfilter"), QStringLiteral("move-transition")});
	s.plugins.crashed = QStringList({QStringLiteral("bad-plugin")});
	CHECK(SaveSettings(path, s));
	Settings back;
	CHECK(LoadSettings(path, &back) == LoadResult::Loaded);
	CHECK(back.plugins == s.plugins);
	CHECK(back == s);
	CHECK(ReadBytes(path).contains("\n[plugins]\noff=obs-shaderfilter,move-transition\ncrashed=bad-plugin\n"));
}

TEST(settings_plugins_unknown_names_are_kept)
{
	// A name that no plugin found has (a plugin that was removed) survives a load and a save unchanged.
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	CHECK(WriteBytes(path, "[plugins]\noff=no-such-plugin,Another-Missing\ncrashed=gone-for-good\n"));
	Settings s;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK(s.plugins.off == QStringList({QStringLiteral("no-such-plugin"), QStringLiteral("Another-Missing")}));
	CHECK(s.plugins.crashed == QStringList({QStringLiteral("gone-for-good")}));
	CHECK(SaveSettings(path, s));
	Settings back;
	CHECK(LoadSettings(path, &back) == LoadResult::Loaded);
	CHECK(back.plugins == s.plugins);
	CHECK(ReadBytes(path).contains("\n[plugins]\noff=no-such-plugin,Another-Missing\ncrashed=gone-for-good\n"));
}

TEST(settings_plugin_lists_trim_and_drop_empty_items)
{
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	CHECK(WriteBytes(path, "[plugins]\noff= a , ,b,\ncrashed=\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.plugins.off == QStringList({QStringLiteral("a"), QStringLiteral("b")}));
	CHECK(s.plugins.crashed.isEmpty());
	CHECK(warnings.isEmpty());
	CHECK(Settings{}.plugins.off.isEmpty() && Settings{}.plugins.crashed.isEmpty());
}

TEST(settings_plugin_names_with_a_comma_round_trip)
{
	// A plugin's name is its folder name, which may hold a comma or a percent sign: they are encoded as the filter names are.
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	Settings s;
	s.plugins.off = QStringList({QStringLiteral("foo,bar"), QStringLiteral("100%"), QString::fromUtf8("Ende\xE3\x80\x80")});
	s.plugins.crashed = QStringList({QStringLiteral("a,b")});
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("\n[plugins]\noff=foo%2Cbar,100%25,Ende%E3%80%80\ncrashed=a%2Cb\n"));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back.plugins.off == s.plugins.off);
	CHECK(back.plugins.crashed == s.plugins.crashed);
	CHECK(warnings.isEmpty());
}

TEST(settings_filters_round_trip)
{
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	Settings s;
	s.filters.video_window_geometry = QByteArray("\x01\x02video", 7);
	s.filters.audio_window_geometry = QByteArray("audio\xff", 6);
	s.filters.crashed = QStringList({QStringLiteral("video:Crash Test"), QStringLiteral("audio:Gain%2C loud")});
	CHECK(SaveSettings(path, s));
	Settings back;
	CHECK(LoadSettings(path, &back) == LoadResult::Loaded);
	CHECK(back.filters == s.filters);
	CHECK(back == s);
	CHECK(ReadBytes(path).contains("\n[filters]\nvideo_window_geometry=" + s.filters.video_window_geometry.toBase64() +
				       "\naudio_window_geometry=" + s.filters.audio_window_geometry.toBase64() +
				       "\ncrashed=video:Crash Test,audio:Gain%2C loud\n"));
}

TEST(settings_filters_crashed_items_trimmed)
{
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	CHECK(WriteBytes(path, "[filters]\ncrashed= video:A , ,audio:B,\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.filters.crashed == QStringList({QStringLiteral("video:A"), QStringLiteral("audio:B")}));
	CHECK(s.filters.video_window_geometry.isEmpty() && s.filters.audio_window_geometry.isEmpty());
	CHECK(warnings.isEmpty());
	CHECK(Settings{}.filters == FilterSettings{});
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
	CHECK(text.contains("[video]\nvsync=false\nrenderer=d3d11\ngpu=\nframe_rate_limit=0\ncrop_top=140\ncrop_bottom=150\ncrop_left=8\ncrop_right=12\n"));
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

TEST(settings_scaling_defaults)
{
	const Settings s;
	CHECK(s.scaling == yavcu::ScalingFilter::Bilinear);
	CHECK(s.scale_mode == yavcu::ScaleMode::Fit);
	CHECK_EQ(s.scale_percent, 100);
	CHECK_EQ(s.sharpness_bilinear_cas, 50);
	CHECK_EQ(s.sharpness_fsr1, 90);
	CHECK_EQ(s.sharpness_nis, 50);
	CHECK_EQ(s.sharpness_sgsr, 100);
	CHECK_EQ(s.scaling_fallback_notice_shown, false);
	CHECK_EQ(yavcu::SharpnessOf(s, yavcu::ScalingFilter::Fsr1), 90);
	CHECK_EQ(yavcu::SharpnessOf(s, yavcu::ScalingFilter::Nearest), -1);
	const yavcu::ScalingChoice c = yavcu::ScalingChoiceOf(s);
	CHECK(c.filter == yavcu::ScalingFilter::Bilinear && c.mode == yavcu::ScaleMode::Fit && c.percent == 100 && c.sharpness == 0);
}

TEST(settings_scaling_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.scaling = yavcu::ScalingFilter::Fsr1;
	a.scale_mode = yavcu::ScaleMode::Custom;
	a.scale_percent = 150;
	a.sharpness_bilinear_cas = 10;
	a.sharpness_fsr1 = 20;
	a.sharpness_nis = 30;
	a.sharpness_sgsr = 40;
	a.scaling_fallback_notice_shown = true;
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("crop_right=0\nscaling=fsr1\nscale_mode=custom\nscale_percent=150\n"));
	CHECK(text.contains("[scaling]\nsharpness_bilinear_cas=10\nsharpness_fsr1=20\nsharpness_nis=30\nsharpness_sgsr=40\n"
			    "fallback_notice_shown=true\n"));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(warnings.isEmpty());
	const yavcu::ScalingChoice c = yavcu::ScalingChoiceOf(b);
	CHECK(c.filter == yavcu::ScalingFilter::Fsr1 && c.mode == yavcu::ScaleMode::Custom && c.percent == 150 && c.sharpness == 20);
}

TEST(settings_every_scaling_filter_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	for (int i = 0; i < yavcu::kScalingFilterCount; ++i) {
		Settings a;
		a.scaling = yavcu::FilterAt(i);
		CHECK(SaveSettings(path, a));
		Settings b;
		CHECK(LoadSettings(path, &b) == LoadResult::Loaded);
		CHECK(b.scaling == yavcu::FilterAt(i));
	}
}

TEST(settings_bad_scaling_values_fall_back)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[video]\nscaling=lanczos3\nscale_mode=zoom\nscale_percent=20\n"
			       "[scaling]\nsharpness_fsr1=101\nsharpness_nis=-1\nfallback_notice_shown=perhaps\nsharpness_sgsr=70\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.scaling == yavcu::ScalingFilter::Bilinear); // an unknown value reads as bilinear
	CHECK(s.scale_mode == yavcu::ScaleMode::Fit);
	CHECK_EQ(s.scale_percent, 100);
	CHECK_EQ(s.sharpness_fsr1, 90);
	CHECK_EQ(s.sharpness_nis, 50);
	CHECK_EQ(s.scaling_fallback_notice_shown, false);
	CHECK_EQ(s.sharpness_sgsr, 70); // the rest of the section is kept
	CHECK_EQ(warnings.size(), 6);
}

TEST(settings_scaling_values_are_read_without_case_and_any_whole_percent)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[video]\nscaling=FSR1\nscale_mode=CUSTOM\nscale_percent=103\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.scaling == yavcu::ScalingFilter::Fsr1);
	CHECK(s.scale_mode == yavcu::ScaleMode::Custom);
	CHECK_EQ(s.scale_percent, 103);
	CHECK(warnings.isEmpty());
	CHECK(WriteBytes(path, "[video]\nscale_percent=805\n"));
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK_EQ(s.scale_percent, 100);
}

TEST(settings_set_sharpness_clamps_and_ignores_filters_without_it)
{
	Settings s;
	yavcu::SetSharpness(&s, yavcu::ScalingFilter::Nis, 150);
	CHECK_EQ(s.sharpness_nis, 100);
	yavcu::SetSharpness(&s, yavcu::ScalingFilter::BilinearCas, -4);
	CHECK_EQ(s.sharpness_bilinear_cas, 0);
	yavcu::SetSharpness(&s, yavcu::ScalingFilter::Sgsr, 35);
	CHECK_EQ(s.sharpness_sgsr, 35);
	const Settings before = s;
	yavcu::SetSharpness(&s, yavcu::ScalingFilter::Lanczos, 10);
	CHECK(s == before);
	s.scaling = yavcu::ScalingFilter::Sgsr;
	CHECK_EQ(yavcu::ScalingChoiceOf(s).sharpness, 35);
}

TEST(settings_screenshot_keys_default_to_f11_f12_and_f10)
{
	const Settings s;
	CHECK(s.key_screenshot_raw == "F11");
	CHECK(s.key_screenshot_processed == "F12");
	CHECK(s.key_screenshot_both == "F10");
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("[keys]\nscreenshot_raw=F11\nscreenshot_processed=F12\nscreenshot_both=F10\n"));
	// A file without the section gives the defaults.
	CHECK(WriteBytes(path, "[audio]\nvolume_percent=40\n"));
	Settings b;
	b.key_screenshot_raw = "Ctrl+9";
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(b.key_screenshot_raw == "F11" && b.key_screenshot_processed == "F12" && b.key_screenshot_both == "F10");
	CHECK(warnings.isEmpty());
}

TEST(settings_screenshot_keys_round_trip_and_an_empty_key_means_no_key)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.key_screenshot_raw = "Ctrl+Shift+F5";
	a.key_screenshot_processed = QString(); // no key
	a.key_screenshot_both = "Alt+P";
	CHECK(SaveSettings(path, a));
	CHECK(ReadBytes(path).contains("screenshot_raw=Ctrl+Shift+F5\nscreenshot_processed=\nscreenshot_both=Alt+P\n"));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(b.key_screenshot_processed.isEmpty()); // not the default F12
	CHECK(a == b);
	CHECK(warnings.isEmpty());
}

TEST(settings_sync_test_key_defaults_to_f9_and_round_trips)
{
	// F9 since the filter toggle keys (2026-11-20): F8 is Audio > Filters Enabled's default now.
	const Settings s;
	CHECK(s.key_sync_test == "F9");
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("[keys]\nscreenshot_raw=F11\nscreenshot_processed=F12\nscreenshot_both=F10\nsync_test=F9\n"));
	// A file without the key gives the default.
	CHECK(WriteBytes(path, "[keys]\nscreenshot_raw=F5\n"));
	Settings none;
	none.key_sync_test = "Ctrl+9";
	CHECK(LoadSettings(path, &none) == LoadResult::Loaded);
	CHECK(none.key_sync_test == "F9");
	// Saved and read back; an empty key (no key) too; F8 too, since the file has audio_filters then.
	for (const QString &key : {QStringLiteral("Ctrl+F8"), QString(), QStringLiteral("F8")}) {
		Settings a;
		a.key_sync_test = key;
		CHECK(SaveSettings(path, a));
		CHECK(ReadBytes(path).contains(QByteArray("sync_test=") + key.toUtf8() + "\n"));
		Settings b;
		QStringList warnings;
		CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
		CHECK(b.key_sync_test == key);
		CHECK(a == b);
		CHECK(warnings.isEmpty());
	}
}

TEST(settings_filter_toggle_keys_default_to_f7_and_f8_and_round_trip)
{
	const Settings s;
	CHECK(s.key_video_filters == "F7");
	CHECK(s.key_audio_filters == "F8");
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("[keys]\nscreenshot_raw=F11\nscreenshot_processed=F12\nscreenshot_both=F10\nsync_test=F9\n"
				       "video_filters=F7\naudio_filters=F8\n"));
	// A file without them gives the defaults.
	CHECK(WriteBytes(path, "[keys]\nscreenshot_raw=F5\n"));
	Settings none;
	none.key_video_filters = "Ctrl+1";
	none.key_audio_filters = "Ctrl+2";
	CHECK(LoadSettings(path, &none) == LoadResult::Loaded);
	CHECK(none.key_video_filters == "F7" && none.key_audio_filters == "F8");
	// Saved and read back; an empty key (no key) too.
	const QString keys[3][2] = {{"Ctrl+F7", "Alt+Shift+F8"}, {QString(), QString()}, {"F3", QString()}};
	for (const auto &pair : keys) {
		Settings a;
		a.key_video_filters = pair[0];
		a.key_audio_filters = pair[1];
		CHECK(SaveSettings(path, a));
		CHECK(ReadBytes(path).contains(QByteArray("video_filters=") + pair[0].toUtf8() + "\naudio_filters=" + pair[1].toUtf8() +
					       "\n"));
		Settings b;
		QStringList warnings;
		CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
		CHECK(b.key_video_filters == pair[0] && b.key_audio_filters == pair[1]);
		CHECK(a == b);
		CHECK(warnings.isEmpty());
	}
}

TEST(settings_filter_toggle_keys_that_are_not_keys_are_kept_as_written_for_the_window)
{
	// As the other keys: the text is kept as written; the window judges it (it reads as the default, with a log warning).
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[keys]\nvideo_filters=Ctrl+Banana\naudio_filters= Right \n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.key_video_filters == "Ctrl+Banana");
	CHECK(s.key_audio_filters == "Right");
	CHECK(warnings.isEmpty());
}

TEST(settings_sync_test_f8_of_a_file_from_before_the_filter_keys_reads_as_f9)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	// Written before the change (no audio_filters line): its F8 was the old default and is F9 now.
	CHECK(WriteBytes(path, "[keys]\nscreenshot_raw=F11\nscreenshot_processed=F12\nscreenshot_both=F10\nsync_test=F8\n"));
	Settings old;
	QStringList warnings;
	CHECK(LoadSettings(path, &old, &warnings) == LoadResult::Loaded);
	CHECK(old.key_sync_test == "F9");
	CHECK(old.key_audio_filters == "F8" && old.key_video_filters == "F7");
	CHECK(warnings.isEmpty());
	// Another key in such a file is kept.
	CHECK(WriteBytes(path, "[keys]\nsync_test=Ctrl+F8\n"));
	Settings other;
	CHECK(LoadSettings(path, &other) == LoadResult::Loaded);
	CHECK(other.key_sync_test == "Ctrl+F8");
	// A file that has audio_filters (written after the change) keeps whatever sync_test holds, F8 included, also with an empty
	// audio_filters (no key).
	for (const QByteArray &audio : {QByteArray("F6"), QByteArray()}) {
		CHECK(WriteBytes(path, "[keys]\nsync_test=F8\naudio_filters=" + audio + "\n"));
		Settings now;
		CHECK(LoadSettings(path, &now) == LoadResult::Loaded);
		CHECK(now.key_sync_test == "F8");
		CHECK(now.key_audio_filters == QString::fromLatin1(audio));
	}
}

TEST(settings_header_comment_names_the_filter_toggle_keys)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(SaveSettings(path, Settings{}));
	const QByteArray text = ReadBytes(path);
	const qsizetype keys_line = text.indexOf("; [keys] ");
	CHECK(keys_line >= 0);
	const QByteArray line = text.mid(keys_line, text.indexOf('\n', keys_line) - keys_line);
	CHECK(line.contains("video_filters") && line.contains("audio_filters") && line.contains("sync_test"));
}

TEST(settings_screenshot_keys_are_read_without_case_in_the_name_and_with_spaces)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[Keys]\r\nScreenshot_Raw = F5 \r\nscreenshot_both=F6\r\n"));
	Settings s;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK(s.key_screenshot_raw == "F5" && s.key_screenshot_both == "F6" && s.key_screenshot_processed == "F12");
}

TEST(settings_framegen_adaptive_defaults)
{
	const Settings s;
	CHECK_EQ(s.framegen_target_fps, 0);
	CHECK_EQ(s.framegen_adaptive_notice_shown, false);
	CHECK_EQ(s.framegen_driver_notice_shown, false);
}

TEST(settings_framegen_adaptive_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.framegen_mode = yavcu::FrameGenMode::Adaptive;
	a.framegen_target_fps = 72;
	a.framegen_adaptive_notice_shown = true;
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("[framegen]\nmode=adaptive\nvsync_notice_shown=false\ntarget_fps=72\nadaptive_notice_shown=true\n"
			    "driver_notice_shown=false\n"));
	CHECK(text.contains("; [framegen] mode: off, auto, always (x2 frame generation), x3 or x4 (3 or 4 times the game's rate, "
			    "at most the monitor's refresh rate), adaptive (to the target frame rate) or driver (real frames in "
			    "fullscreen with VSync off, for AMD Fluid Motion Frames). target_fps (adaptive only): 0 "
			    "(the monitor's refresh rate) or 30 to 240. vsync_notice_shown, adaptive_notice_shown, "
			    "driver_notice_shown: true or false."));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(warnings.isEmpty());
}

TEST(settings_framegen_target_fps_takes_0_and_30_to_240)
{
	for (const int value : {0, 30, 60, 144, 240}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[framegen]\ntarget_fps=") + QByteArray::number(value) + "\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK_EQ(s.framegen_target_fps, value);
		CHECK(warnings.isEmpty());
	}
}

TEST(settings_bad_framegen_target_fps_reads_as_0_with_a_warning)
{
	for (const char *value : {"29", "241", "-60", "sixty", "1", ""}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[framegen]\ntarget_fps=") + value + "\nadaptive_notice_shown=true\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK_EQ(s.framegen_target_fps, 0);
		CHECK_EQ(s.framegen_adaptive_notice_shown, true); // the rest of the section is kept
		CHECK_EQ(warnings.size(), 1);
		CHECK(!warnings.isEmpty() && warnings.first().contains("framegen.target_fps=") && warnings.first().contains("30 to 240"));
	}
}

TEST(settings_bad_framegen_mode_warning_names_the_seven_modes)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[framegen]\nmode=sometimes\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK_EQ(warnings.size(), 1);
	CHECK(!warnings.isEmpty() && warnings.first().contains("expected off, auto, always, adaptive, x3, x4 or driver"));
}

TEST(settings_framegen_x3_and_x4_round_trip)
{
	const yavcu::FrameGenMode modes[2] = {yavcu::FrameGenMode::X3, yavcu::FrameGenMode::X4};
	const char *names[2] = {"x3", "x4"};
	for (int i = 0; i < 2; ++i) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		Settings a;
		a.framegen_mode = modes[i];
		a.framegen_target_fps = 72; // kept for Adaptive while x3 or x4 is chosen
		CHECK(SaveSettings(path, a));
		CHECK(ReadBytes(path).contains(QByteArray("[framegen]\nmode=") + names[i] + "\n"));
		Settings b;
		QStringList warnings;
		CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
		CHECK(a == b);
		CHECK(warnings.isEmpty());
	}
}

TEST(settings_framegen_x5_reads_as_off_with_a_warning)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[framegen]\nmode=x5\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK_EQ(warnings.size(), 1);
}

TEST(settings_frame_rate_limit_defaults_to_off_and_round_trips)
{
	CHECK_EQ(Settings{}.frame_rate_limit, 0);
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.frame_rate_limit = 25;
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("frame_rate_limit=25"));
	Settings loaded;
	CHECK(LoadSettings(path, &loaded) == LoadResult::Loaded);
	CHECK_EQ(loaded.frame_rate_limit, 25);
}

TEST(settings_frame_rate_limit_out_of_range_is_corrected)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[video]\nframe_rate_limit=500\n"));
	Settings s;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.frame_rate_limit, 0);
	CHECK(WriteBytes(path, "[video]\nframe_rate_limit=-4\n"));
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.frame_rate_limit, 0);
}

TEST(settings_frame_rate_limit_with_frame_generation_loads_with_frame_generation_off)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[framegen]\nmode=adaptive\n[video]\nframe_rate_limit=20\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK_EQ(s.frame_rate_limit, 20);
	CHECK_EQ(warnings.size(), 1);
	CHECK(warnings.value(0).contains("frame_rate_limit"));
}

TEST(settings_limit_and_framegen_notices_default_to_not_shown_and_round_trip)
{
	const Settings defaults;
	CHECK_EQ(defaults.limit_framegen_off_notice_shown, false);
	CHECK_EQ(defaults.framegen_limit_off_notice_shown, false);
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.limit_framegen_off_notice_shown = true;
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("limit_framegen_off_notice_shown=true"));
	CHECK(ReadBytes(path).contains("framegen_limit_off_notice_shown=false"));
	Settings loaded;
	CHECK(LoadSettings(path, &loaded) == LoadResult::Loaded);
	CHECK_EQ(loaded.limit_framegen_off_notice_shown, true);
	CHECK_EQ(loaded.framegen_limit_off_notice_shown, false);
}

TEST(settings_preview_defaults_round_trip_and_exclusion)
{
	const Settings defaults;
	CHECK(!defaults.preview.open && !defaults.preview.initialized && defaults.preview.vsync);
	CHECK(defaults.preview.framegen_mode == yavcu::FrameGenMode::Off && defaults.preview.frame_rate_limit == 0);
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.preview.open = true;
	s.preview.initialized = true;
	s.preview.window_geometry = QByteArray("\x01\x02geometry", 10);
	s.preview.fullscreen = true;
	s.preview.framegen_mode = yavcu::FrameGenMode::X3;
	s.preview.framegen_target_fps = 90;
	s.preview.vsync = false;
	s.preview.scaling = yavcu::ScalingFilter::Fsr1;
	s.preview.scale_mode = yavcu::ScaleMode::Custom;
	s.preview.scale_percent = 150;
	s.preview.sharpness_bilinear_cas = 11;
	s.preview.sharpness_fsr1 = 33;
	s.preview.sharpness_nis = 22;
	s.preview.sharpness_sgsr = 44;
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("[preview]\nopen=true\ninitialized=true\n"));
	Settings loaded;
	CHECK(LoadSettings(path, &loaded) == LoadResult::Loaded);
	CHECK(loaded.preview == s.preview);
	CHECK(WriteBytes(path, "[preview]\nframegen_mode=adaptive\nframe_rate_limit=20\ntarget_fps=7\n"));
	QStringList warnings;
	CHECK(LoadSettings(path, &loaded, &warnings) == LoadResult::Loaded);
	CHECK(loaded.preview.framegen_mode == yavcu::FrameGenMode::Off && loaded.preview.frame_rate_limit == 20);
	CHECK_EQ(loaded.preview.framegen_target_fps, 0);
	CHECK_EQ(warnings.size(), 2); // the bad target and the exclusion
}

TEST(settings_preview_view_store_and_copy)
{
	Settings main;
	main.framegen_mode = yavcu::FrameGenMode::Adaptive;
	main.vsync = false;
	main.scaling = yavcu::ScalingFilter::Nis;
	main.crop_top = 12;
	main.keep_aspect = false;
	main.preview.scaling = yavcu::ScalingFilter::Xbr;
	main.preview.frame_rate_limit = 15;
	Settings view = yavcu::PreviewView(main);
	CHECK(view.scaling == yavcu::ScalingFilter::Xbr && view.frame_rate_limit == 15);
	CHECK(view.framegen_mode == yavcu::FrameGenMode::Off && view.vsync);
	CHECK(view.crop_top == 12 && !view.keep_aspect); // crop and aspect stay the main window's
	view.scale_percent = 300;
	view.scale_mode = yavcu::ScaleMode::Custom;
	view.crop_top = 99; // not a preview field: not stored
	yavcu::StorePreviewVideo(&main, view);
	CHECK(main.preview.scale_percent == 300 && main.preview.scale_mode == yavcu::ScaleMode::Custom);
	CHECK_EQ(main.crop_top, 12);
	CHECK(main.scaling == yavcu::ScalingFilter::Nis); // the main window's own fields are untouched
	yavcu::CopyMainVideoToPreview(&main);
	CHECK(main.preview.initialized && main.preview.framegen_mode == yavcu::FrameGenMode::Adaptive);
	CHECK(main.preview.scaling == yavcu::ScalingFilter::Nis && !main.preview.vsync && main.preview.frame_rate_limit == 0);
}

TEST(settings_choose_limit_and_mode_keep_them_exclusive)
{
	Settings s;
	s.framegen_mode = yavcu::FrameGenMode::Always;
	CHECK(yavcu::ChooseFrameRateLimit(&s, 20));
	CHECK(s.frame_rate_limit == 20 && s.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK(!yavcu::ChooseFrameRateLimit(&s, 10)); // frame generation was off already
	CHECK(yavcu::ChooseFrameGenMode(&s, yavcu::FrameGenMode::X4));
	CHECK(s.frame_rate_limit == 0 && s.framegen_mode == yavcu::FrameGenMode::X4);
	CHECK(!yavcu::ChooseFrameGenMode(&s, yavcu::FrameGenMode::Off));
	s.frame_rate_limit = 30;
	CHECK(!yavcu::ChooseFrameGenMode(&s, yavcu::FrameGenMode::Off)); // Off leaves the limit alone
	CHECK_EQ(s.frame_rate_limit, 30);
	CHECK(!yavcu::ChooseFrameRateLimit(&s, 500));
	CHECK_EQ(s.frame_rate_limit, 0); // an invalid value reads as 0
}

TEST(settings_preview_video_fields_are_each_copied_and_not_swapped)
{
	using yavcu::FrameGenMode;
	using yavcu::ScaleMode;
	using yavcu::ScalingFilter;
	Settings main; // every video field has a value of its own in main and a different one in main.preview
	main.framegen_mode = FrameGenMode::Adaptive;
	main.framegen_target_fps = 60;
	main.vsync = false;
	main.frame_rate_limit = 25;
	main.scaling = ScalingFilter::Nis;
	main.scale_mode = ScaleMode::Custom;
	main.scale_percent = 200;
	main.sharpness_bilinear_cas = 10;
	main.sharpness_fsr1 = 20;
	main.sharpness_nis = 30;
	main.sharpness_sgsr = 40;
	main.preview.framegen_mode = FrameGenMode::X3;
	main.preview.framegen_target_fps = 120;
	main.preview.vsync = true;
	main.preview.frame_rate_limit = 45;
	main.preview.scaling = ScalingFilter::Fsr1;
	main.preview.scale_mode = ScaleMode::Fit;
	main.preview.scale_percent = 150;
	main.preview.sharpness_bilinear_cas = 61;
	main.preview.sharpness_fsr1 = 72;
	main.preview.sharpness_nis = 83;
	main.preview.sharpness_sgsr = 94;
	const Settings original = main;

	const Settings view = yavcu::PreviewView(main); // the preview's values, not the main window's
	CHECK(view.framegen_mode == FrameGenMode::X3);
	CHECK_EQ(view.framegen_target_fps, 120);
	CHECK(view.vsync);
	CHECK_EQ(view.frame_rate_limit, 45);
	CHECK(view.scaling == ScalingFilter::Fsr1);
	CHECK(view.scale_mode == ScaleMode::Fit);
	CHECK_EQ(view.scale_percent, 150);
	CHECK_EQ(view.sharpness_bilinear_cas, 61);
	CHECK_EQ(view.sharpness_fsr1, 72);
	CHECK_EQ(view.sharpness_nis, 83);
	CHECK_EQ(view.sharpness_sgsr, 94);
	CHECK(main == original); // viewing changes nothing

	Settings other; // the view stored into another Settings: every field arrives in its own place
	yavcu::StorePreviewVideo(&other, view);
	CHECK(other.preview.framegen_mode == FrameGenMode::X3);
	CHECK_EQ(other.preview.framegen_target_fps, 120);
	CHECK(other.preview.vsync);
	CHECK_EQ(other.preview.frame_rate_limit, 45);
	CHECK(other.preview.scaling == ScalingFilter::Fsr1);
	CHECK(other.preview.scale_mode == ScaleMode::Fit);
	CHECK_EQ(other.preview.scale_percent, 150);
	CHECK_EQ(other.preview.sharpness_bilinear_cas, 61);
	CHECK_EQ(other.preview.sharpness_fsr1, 72);
	CHECK_EQ(other.preview.sharpness_nis, 83);
	CHECK_EQ(other.preview.sharpness_sgsr, 94);
	CHECK(!other.preview.open && !other.preview.initialized && other.preview.window_geometry.isEmpty() && !other.preview.fullscreen);

	yavcu::CopyMainVideoToPreview(&main); // the main window's values
	CHECK(main.preview.initialized);
	CHECK(main.preview.framegen_mode == FrameGenMode::Adaptive);
	CHECK_EQ(main.preview.framegen_target_fps, 60);
	CHECK(!main.preview.vsync);
	CHECK_EQ(main.preview.frame_rate_limit, 25);
	CHECK(main.preview.scaling == ScalingFilter::Nis);
	CHECK(main.preview.scale_mode == ScaleMode::Custom);
	CHECK_EQ(main.preview.scale_percent, 200);
	CHECK_EQ(main.preview.sharpness_bilinear_cas, 10);
	CHECK_EQ(main.preview.sharpness_fsr1, 20);
	CHECK_EQ(main.preview.sharpness_nis, 30);
	CHECK_EQ(main.preview.sharpness_sgsr, 40);
	CHECK(main.framegen_mode == original.framegen_mode && main.scale_percent == original.scale_percent); // main stays
}

TEST(settings_renderer_is_written_and_read)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	CHECK(s.renderer == yavcu::Renderer::D3D11); // the default
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("\nrenderer=d3d11\n"));
	s.renderer = yavcu::Renderer::D3D12;
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("\nrenderer=d3d12\n"));
	CHECK(ReadBytes(path).contains("renderer: d3d10, d3d11 or d3d12 (Video > Renderer)."));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back.renderer == yavcu::Renderer::D3D12);
	CHECK(warnings.isEmpty());
	s.renderer = yavcu::Renderer::D3D10;
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("\nrenderer=d3d10\n"));
	Settings ten;
	warnings.clear();
	CHECK(LoadSettings(path, &ten, &warnings) == LoadResult::Loaded);
	CHECK(ten.renderer == yavcu::Renderer::D3D10);
	CHECK(warnings.isEmpty());
}

TEST(settings_bad_renderer_reads_as_d3d11_with_a_warning)
{
	for (const char *value : {"D3D10", "D3D12", "12", ""}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[video]\nrenderer=") + value + "\nvsync=false\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK(s.renderer == yavcu::Renderer::D3D11);
		CHECK_EQ(s.vsync, false); // the rest of the section is kept
		CHECK_EQ(warnings.size(), 1);
		CHECK(!warnings.isEmpty() && warnings.first() == QStringLiteral("video.renderer=%1: expected d3d10, d3d11 or d3d12; the default is used")
									.arg(QString::fromLatin1(value)));
	}
}

TEST(settings_capture_source_defaults)
{
	const Settings s;
	CHECK(s.capture_kind == yavcu::CaptureKind::Card);
	CHECK(s.window_title.isEmpty() && s.window_class.isEmpty() && s.window_exe.isEmpty());
	CHECK_EQ(s.capture_display, 1);
	CHECK_EQ(s.capture_cursor, true);
	CHECK_EQ(s.window_sound, true);
	CHECK(s.display_sound_window.isEmpty());
	CHECK_EQ(s.window_sound_notice_shown, false);
	CHECK(s.game_mode == yavcu::GameMode::Any);
	CHECK_EQ(s.game_anticheat, true);
}

TEST(settings_capture_source_keys_are_written_and_read)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.capture_kind = yavcu::CaptureKind::Display;
	s.capture_display = 2;
	s.window_exe = "game.exe";
	CHECK(SaveSettings(path, s));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\nkind=display\n"));
	CHECK(text.contains("\nwindow_exe=game.exe\n"));
	CHECK(text.contains("\ndisplay=2\n"));
	CHECK(text.contains("\ncursor=true\n"));
	CHECK(text.contains("\nwindow_sound=true\n"));
	CHECK(text.contains("\nwindow_sound_notice_shown=false\n"));
	CHECK(text.contains("\ngame_mode=any\n"));
	CHECK(text.contains("\ngame_anticheat=true\n"));
	CHECK(text.contains("[capture] kind: card, window, display or game"));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back == s);
	CHECK(warnings.isEmpty());
}

TEST(settings_bad_capture_kind_reads_as_card_with_a_warning)
{
	for (const char *value : {"Card", "screen", "", "1"}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[capture]\nkind=") + value + "\nwindow_exe=game.exe\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK(s.capture_kind == yavcu::CaptureKind::Card);
		CHECK(s.window_exe == QStringLiteral("game.exe")); // the rest of the section is kept
		CHECK_EQ(warnings.size(), 1);
		CHECK(!warnings.isEmpty() &&
		      warnings.first() == QStringLiteral("capture.kind=%1: expected card, window, display or game; the default is used")
						  .arg(QString::fromLatin1(value)));
	}
}

TEST(settings_game_capture_keys_round_trip)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.capture_kind = yavcu::CaptureKind::Game;
	s.game_mode = yavcu::GameMode::Window;
	s.game_anticheat = false;
	s.window_title = "Level 1";
	s.window_exe = "game.exe";
	CHECK(SaveSettings(path, s));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\nkind=game\n"));
	CHECK(text.contains("\ngame_mode=window\n"));
	CHECK(text.contains("\ngame_anticheat=false\n"));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back == s);
	CHECK(back.capture_kind == yavcu::CaptureKind::Game);
	CHECK(back.game_mode == yavcu::GameMode::Window);
	CHECK_EQ(back.game_anticheat, false);
	CHECK(warnings.isEmpty());
}

TEST(settings_bad_game_mode_reads_as_any_with_a_warning)
{
	for (const char *value : {"Window", "fullscreen", "", "1"}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[capture]\nkind=game\ngame_mode=") + value + "\ngame_anticheat=false\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK(s.game_mode == yavcu::GameMode::Any);
		CHECK(s.capture_kind == yavcu::CaptureKind::Game); // the rest of the section is kept
		CHECK_EQ(s.game_anticheat, false);
		CHECK_EQ(warnings.size(), 1);
		CHECK(!warnings.isEmpty() &&
		      warnings.first() == QStringLiteral("capture.game_mode=%1: expected any or window; the default is used")
						  .arg(QString::fromLatin1(value)));
	}
}

TEST(settings_capture_display_1_to_9_is_read_without_a_warning)
{
	for (int display = 1; display <= 9; ++display) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[capture]\ndisplay=") + QByteArray::number(display) + "\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK_EQ(s.capture_display, display);
		CHECK(warnings.isEmpty());
	}
}

TEST(settings_capture_display_outside_1_to_9_reads_as_1_with_a_warning)
{
	for (const char *value : {"0", "10", "-1", "x", "", "02", "1.5"}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[capture]\ndisplay=") + value + "\ncursor=false\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK_EQ(s.capture_display, 1);
		CHECK_EQ(s.capture_cursor, false);
		CHECK_EQ(warnings.size(), 1);
		CHECK(!warnings.isEmpty() &&
		      warnings.first() == QStringLiteral("capture.display=%1: expected 1 to 9; the default is used")
						  .arg(QString::fromLatin1(value)));
	}
}

TEST(settings_generator_quality_defaults_and_round_trip)
{
	Settings d;
	CHECK((d.framegen_quality == yavcu::GeneratorQuality{100, false}));
	CHECK((d.preview.framegen_quality == yavcu::GeneratorQuality{100, false}));

	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.framegen_quality = {50, true};
	s.preview.framegen_quality = {25, false};
	CHECK(SaveSettings(path, s));
	const QByteArray bytes = ReadBytes(path);
	CHECK(bytes.contains("[framegen]\n"));
	CHECK(bytes.contains("flow_scale=50\n"));
	CHECK(bytes.contains("performance=true\n"));
	Settings loaded;
	QStringList warnings;
	CHECK(LoadSettings(path, &loaded, &warnings) == LoadResult::Loaded);
	CHECK(warnings.isEmpty());
	CHECK(loaded.framegen_quality == s.framegen_quality);
	CHECK(loaded.preview.framegen_quality == s.preview.framegen_quality);
}

TEST(settings_flow_scale_bad_value_warns)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[framegen]\nflow_scale=75\nperformance=true\n[preview]\nflow_scale=abc\n"));
	Settings loaded;
	QStringList warnings;
	CHECK(LoadSettings(path, &loaded, &warnings) == LoadResult::Loaded);
	CHECK((loaded.framegen_quality == yavcu::GeneratorQuality{100, true}));
	CHECK_EQ(loaded.preview.framegen_quality.flow_scale, 100);
	CHECK_EQ(warnings.size(), 2);
	CHECK(warnings.contains(QStringLiteral("framegen.flow_scale=75: expected 100, 50 or 25; the default is used")));
	CHECK(warnings.contains(QStringLiteral("preview.flow_scale=abc: expected 100, 50 or 25; the default is used")));
}

TEST(settings_preview_copies_generator_quality)
{
	Settings main;
	main.framegen_quality = {25, true};
	main.preview.framegen_quality = {50, false};
	Settings view = yavcu::PreviewView(main);
	CHECK((view.framegen_quality == yavcu::GeneratorQuality{50, false}));
	view.framegen_quality = {100, true};
	yavcu::StorePreviewVideo(&main, view);
	CHECK((main.preview.framegen_quality == yavcu::GeneratorQuality{100, true}));
	CHECK((main.framegen_quality == yavcu::GeneratorQuality{25, true})); // the main window's own value is untouched
	main.preview.initialized = false;
	yavcu::CopyMainVideoToPreview(&main);
	CHECK(main.preview.framegen_quality == main.framegen_quality);
	CHECK(main.preview.initialized);
}

TEST(settings_gpu_default_and_round_trip)
{
	CHECK(Settings{}.gpu.isEmpty());
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.gpu = QStringLiteral("AMD Radeon(TM) Graphics #2");
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("gpu=AMD Radeon(TM) Graphics #2\n"));
	CHECK(text.indexOf("gpu=") > text.indexOf("[video]\n"));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(b.gpu == QStringLiteral("AMD Radeon(TM) Graphics #2"));
	CHECK(warnings.isEmpty());

	CHECK(WriteBytes(path, "[video]\nvsync=true\n"));
	Settings c;
	c.gpu = QStringLiteral("stale");
	warnings.clear();
	CHECK(LoadSettings(path, &c, &warnings) == LoadResult::Loaded);
	CHECK(c.gpu.isEmpty()); // no key: Automatic
	CHECK(warnings.isEmpty());

	CHECK(WriteBytes(path, "[video]\ngpu=A GPU that is not here\n"));
	Settings d;
	warnings.clear();
	CHECK(LoadSettings(path, &d, &warnings) == LoadResult::Loaded);
	CHECK(d.gpu == QStringLiteral("A GPU that is not here")); // an unknown value is kept
	CHECK(warnings.isEmpty());
}

TEST(settings_header_comment_names_the_gpu_key)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(SaveSettings(path, Settings{}));
	const QByteArray text = ReadBytes(path);
	const qsizetype video_line = text.indexOf("; [video] vsync:");
	CHECK(video_line >= 0);
	const QByteArray line = text.mid(video_line, text.indexOf('\n', video_line) - video_line);
	CHECK(line.contains("gpu:"));
}

TEST(settings_reshade_last_folder_default_and_round_trip)
{
	CHECK(Settings{}.reshade_last_folder.isEmpty());
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.reshade_last_folder = QStringLiteral("Q:\\Games\\reshade-shaders\\Shaders");
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("[reshade]\nlast_folder=Q:\\Games\\reshade-shaders\\Shaders\n"));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back.reshade_last_folder == s.reshade_last_folder);
	CHECK(back == s);
	CHECK(warnings.isEmpty());
	// A file without a [reshade] section: empty, and no warning.
	CHECK(WriteBytes(path, "[audio]\nvolume_percent=50\n"));
	Settings none;
	warnings.clear();
	CHECK(LoadSettings(path, &none, &warnings) == LoadResult::Loaded);
	CHECK(none.reshade_last_folder.isEmpty());
	CHECK(warnings.isEmpty());
}

TEST(settings_header_comment_names_the_reshade_folder)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(SaveSettings(path, Settings{}));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\n; [reshade] last_folder:"));
}

TEST(settings_profile_current_round_trip)
{
	CHECK(Settings{}.profile.isEmpty());
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.profile = QStringLiteral("PS5 (60 Hz)");
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("[profiles]\ncurrent=PS5 (60 Hz)\n"));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back.profile == s.profile);
	CHECK(back == s);
	CHECK(warnings.isEmpty());
	// A file without a [profiles] section: empty, and no warning.
	CHECK(WriteBytes(path, "[audio]\nvolume_percent=50\n"));
	Settings none;
	warnings.clear();
	CHECK(LoadSettings(path, &none, &warnings) == LoadResult::Loaded);
	CHECK(none.profile.isEmpty());
	CHECK(warnings.isEmpty());
}

TEST(settings_header_comment_names_the_profile_key)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(SaveSettings(path, Settings{}));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\n; [profiles] current:"));
}

TEST(settings_record_defaults_and_round_trip)
{
	const Settings defaults;
	CHECK(defaults.record_folder.isEmpty() && defaults.record_format == yavcu::RecordFormat::Mkv &&
	      defaults.record_encoder == yavcu::RecordEncoder::X264 && defaults.record_quality == yavcu::RecordQuality::High &&
	      defaults.record_advanced.isEmpty() && !defaults.record_notice_shown && defaults.key_record == QStringLiteral("Ctrl+R"));
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	Settings s;
	s.record_folder = QStringLiteral("D:\\Clips");
	s.record_format = yavcu::RecordFormat::HybridMp4;
	s.record_encoder = yavcu::RecordEncoder::Amd;
	s.record_quality = yavcu::RecordQuality::Advanced;
	s.record_advanced.insert(QStringLiteral("amd"), QStringLiteral("{\"cqp\": 18, \"preset\": \"quality\"}"));
	s.record_notice_shown = true;
	s.key_record = QStringLiteral("Ctrl+Shift+R");
	CHECK(SaveSettings(path, s));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\n[record]\n") && text.contains("\nfolder=D:\\Clips\n") && text.contains("\nformat=hybrid_mp4\n") &&
	      text.contains("\nencoder=amd\n") && text.contains("\nquality=advanced\n"));
	CHECK(text.contains("\nadvanced_amd={\"cqp\": 18, \"preset\": \"quality\"}\n"));
	CHECK(text.indexOf("\n[view]\n") < text.indexOf("\nrecord_notice_shown=true\n") &&
	      text.indexOf("\nrecord_notice_shown=true\n") < text.indexOf("\n[display]\n"));
	CHECK(text.indexOf("\n[keys]\n") < text.indexOf("\nrecord=Ctrl+Shift+R\n") &&
	      text.indexOf("\nrecord=Ctrl+Shift+R\n") < text.indexOf("\n[preview]\n"));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back == s);
	CHECK(warnings.isEmpty());
	// A format, encoder and quality that are not known: the defaults, one warning each.
	warnings.clear();
	const Settings bad = SettingsFromText("[record]\nformat=flv\nencoder=jim\nquality=hq\n", &warnings);
	CHECK(bad.record_format == yavcu::RecordFormat::Mkv && bad.record_encoder == yavcu::RecordEncoder::X264 &&
	      bad.record_quality == yavcu::RecordQuality::High);
	CHECK(warnings.size() == 3);
}

TEST(settings_header_comment_names_the_record_keys)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(SaveSettings(path, Settings{}));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\n; [record] folder:"));
}

TEST(settings_text_is_what_save_writes)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.crop_top = 16;
	s.device_name = QStringLiteral("GC573");
	s.profile = QStringLiteral("PS5");
	CHECK(SaveSettings(path, s));
	CHECK(SettingsText(s) == ReadBytes(path));
	CHECK(SettingsFromText(SettingsText(s)) == s);
	// A bad line: its setting keeps the default and is described once.
	QStringList warnings;
	const Settings bad = SettingsFromText("[video]\ncrop_top=oops\n", &warnings);
	CHECK(bad.crop_top == 0);
	CHECK(warnings.size() == 1);
	// Without a list of warnings it does not crash.
	const Settings quiet = SettingsFromText("[video]\ncrop_top=oops\n");
	CHECK(quiet.crop_top == 0);
}

TEST(settings_deinterlace_defaults_and_round_trip)
{
	const Settings defaults;
	CHECK(defaults.deinterlace == yavcu::DeinterlaceMode::Off && defaults.field_order == yavcu::FieldOrder::Top &&
	      !defaults.deinterlace_notice_shown);
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	Settings s;
	s.deinterlace = yavcu::DeinterlaceMode::Yadif2x;
	s.field_order = yavcu::FieldOrder::Bottom;
	s.deinterlace_notice_shown = true;
	CHECK(SaveSettings(path, s));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\ndeinterlace=yadif_2x\n") && text.contains("\ndeinterlace_field_order=bottom\n") &&
	      text.contains("\ndeinterlace_notice_shown=true\n"));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back == s);
	CHECK(warnings.isEmpty());
	CHECK(text.contains("deinterlace (Video > Deinterlacing, capture devices only):")); // the header comment names the keys
}

TEST(settings_on_top_click_notice_round_trip)
{
	CHECK(!Settings().on_top_click_notice_shown);
	QTemporaryDir dir;
	const QString path = QDir(dir.path()).filePath(QStringLiteral("yavcu.ini"));
	Settings s;
	s.on_top_click_notice_shown = true;
	CHECK(SaveSettings(path, s));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("\n[view]\n") && text.contains("\non_top_click_notice_shown=true\n"));
	CHECK(text.contains("on_top_click_notice_shown: true or false")); // the header comment names the key
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back == s);
	CHECK(warnings.isEmpty());
	// This PC's own, like the other notices: not in a profile.
	CHECK(yavcu::IsPcKey(QStringLiteral("view"), QStringLiteral("on_top_click_notice_shown")));
}

TEST(settings_deinterlace_unknown_values_warn)
{
	QStringList warnings;
	const Settings s = SettingsFromText("[capture]\ndeinterlace=sideways\ndeinterlace_field_order=middle\n", &warnings);
	CHECK(s.deinterlace == yavcu::DeinterlaceMode::Off && s.field_order == yavcu::FieldOrder::Top);
	CHECK_EQ(warnings.size(), 2);
}
