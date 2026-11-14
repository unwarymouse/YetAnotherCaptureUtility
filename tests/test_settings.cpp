// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/settings.h"
#include <QFile>
#include <QTemporaryDir>

using yavcu::LoadResult;
using yavcu::LoadSettings;
using yavcu::SaveSettings;
using yavcu::Settings;

TEST(settings_missing_file_gives_defaults)
{
	QTemporaryDir dir;
	Settings s;
	s.volume_percent = 12;
	CHECK(LoadSettings(dir.filePath("settings.json"), &s) == LoadResult::Missing);
	CHECK(s == Settings{});
}

TEST(settings_round_trip)
{
	QTemporaryDir dir;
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
	const QString path = dir.filePath("settings.json");
	QFile f(path);
	CHECK(f.open(QIODevice::WriteOnly));
	f.write("{ this is not json");
	f.close();
	Settings s;
	s.muted = true;
	CHECK(LoadSettings(path, &s) == LoadResult::Bad);
	CHECK(s == Settings{});
	CHECK(!QFile::exists(path));
	CHECK(QFile::exists(dir.filePath("settings.bad.json")));
}

TEST(settings_out_of_range_values_are_corrected)
{
	QTemporaryDir dir;
	const QString path = dir.filePath("settings.json");
	QFile f(path);
	CHECK(f.open(QIODevice::WriteOnly));
	f.write(R"({"version":1,"capture":{"frame_interval":-5},"audio":{"volume_percent":250}})");
	f.close();
	Settings s;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.frame_interval, 333333ll);
	CHECK_EQ(s.volume_percent, 100);
}
