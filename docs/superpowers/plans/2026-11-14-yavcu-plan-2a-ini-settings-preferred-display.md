# Settings in yavcu.ini and a Preferred Display Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Keep all settings in `yavcu.ini` beside `yavcu.exe` (migrating the old `settings.json` once) and let the owner choose Auto, Display 1 or Display 2 as the display the window always opens on.

**Architecture:** `core/settings` changes its file format from JSON to a hand-written INI reader/writer (a bad line falls back to that setting's default and is reported as a warning; the rest is kept). A new pure `core/display_choice` decides which screen and where on it. `RunViewer` takes a settings folder (the exe folder in a normal start, the temporary folder in checks) and migrates `%APPDATA%\...\settings.json` when no `.ini` exists. `MainWindow` applies the preferred display before the native window is created and gets a View > Preferred Display submenu. The first-run check gains runs 3 to 5.

**Tech Stack:** C++20, Qt 6.11 (Core, Widgets), CMake, the repo's own `tests/check.h` unit-test harness.

Spec: `docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md`, piece A.

## Global Constraints

- `yavcu.ini` sits in the same folder as `yavcu.exe` (`dist\bin\64bit`); the log files (`yavcu.log`, `yavcu.previous.log`) and `plugin_config` stay in `%APPDATA%\YetAnotherVideoCaptureUtility`.
- Migration: only when `yavcu.ini` does not exist and `settings.json` does; the JSON file is left in place and never read again once the `.ini` exists.
- A bad line: that setting takes its default, the rest are kept, the log names the line.
- Exe folder not writable: the program keeps running on defaults and shows the existing "The settings could not be saved." notice and announcement.
- The file is written to a temporary file and renamed (`QSaveFile`).
- Format: plain `key=value` lines in sections `[capture]`, `[audio]`, `[view]`, `[display]`, readable by hand; lines starting with `;` or `#` are comments.
- Check modes keep temporary settings folders; a check never reads or writes the owner's `yavcu.ini` or `settings.json`.
- `display.preferred` = `0` (Auto, the default), `1` or `2`. Display 1 is the primary monitor; Display 2 is the first other monitor in Qt's screen order. A set preference always wins at start; the window keeps its saved size and its saved offset inside the display it was on, clamped onto the preferred display; with no saved position it is centred with the default size. A missing Display 2 means the primary monitor.
- Build with no compiler warnings at /W4. All four ctest entries (`unit`, `engine`, `selftest`, `ui`) keep passing.
- Commit messages end with: `Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>`

## Commands used in the steps

Unit tests only (PowerShell, from the repo root):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -Command ". scripts\env.ps1; & $CMake --build build\app --config $Config --target yavcu_tests; if ($LASTEXITCODE) { exit 1 }; & $CTest --test-dir build\app -C $Config -R unit --output-on-failure"
```

Everything (configure, build, all ctest entries, about 2 minutes): `build.bat`.

## File structure

- Modify `src/core/settings.h`, `src/core/settings.cpp`: INI format, `preferred_display`, legacy JSON reader.
- Create `src/core/display_choice.h`, `src/core/display_choice.cpp`: which display, and the placement onto it (pure, no Qt).
- Modify `src/CMakeLists.txt`, `tests/CMakeLists.txt`: the new files.
- Modify `tests/test_settings.cpp` (rewritten for the INI), create `tests/test_display_choice.cpp`.
- Modify `src/app/viewer.h`, `src/app/viewer.cpp`, `src/app/main.cpp`: settings folder, migration, report fields.
- Modify `src/ui/main_window.h`, `src/ui/main_window.cpp`: preferred display at start, submenu, `saveFailureShown()`.
- Modify `src/app/first_run_check.cpp`, `src/app/ui_check.cpp`, `scripts/run-check.ps1`: file names and runs 3 to 5.
- Modify `HANDOFF.md`.

---

### Task 1: INI settings format

**Files:**
- Modify: `src/core/settings.h`
- Modify: `src/core/settings.cpp`
- Test: `tests/test_settings.cpp`

**Interfaces:**
- Produces (used by every later task):
  - `Settings::preferred_display` (`int`, 0 = Auto, 1, 2; default 0).
  - `enum class LoadResult { Loaded, Missing, Unreadable }` (`Bad` is removed).
  - `LoadResult LoadSettings(const QString &path, Settings *out, QStringList *warnings = nullptr);`
  - `bool SaveSettings(const QString &path, const Settings &settings);` (unchanged signature).
  - `bool LoadLegacyJsonSettings(const QString &json_path, Settings *out);` true when the JSON file was read as settings; never modifies the file; `*out` is the defaults when false.

- [ ] **Step 1: Replace `tests/test_settings.cpp` with the INI tests**

Keep the first 61 lines of the current file (includes, `using` lines, `WriteBytes`, `ReadBytes`, `ExclusiveHold`, the closing `} // namespace`) and replace everything after them with the tests below. Add `#include <QStringList>` to the includes.

```cpp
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
```

- [ ] **Step 2: Run the unit tests to verify they fail**

Run the unit-test command above.
Expected: the build FAILS to compile (`preferred_display`, `LoadLegacyJsonSettings` not declared; `QStringList` argument).

- [ ] **Step 3: Replace `src/core/settings.h`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>

namespace yavcu {

struct Settings {
	// capture
	QString device_id;   // win-dshow device id; empty = pick the first device
	QString device_name; // shown in the status bar
	QString resolution;  // "1920x1080"; empty = device default
	qint64 frame_interval = 333333; // 100 ns units; 30 fps
	int video_format = 0;           // DShow::VideoFormat; 0 = any
	bool use_custom_audio = false;
	QString audio_device_id;
	// sound output
	QString monitor_id = QStringLiteral("default");
	QString monitor_name = QStringLiteral("Default");
	int volume_percent = 100; // 0..100
	bool muted = false;
	// view
	bool keep_aspect = true;
	bool always_on_top = false;
	bool show_status_bar = true;
	bool dark_mode = true; // the dark theme; a file without the field gets it
	QByteArray window_geometry; // QWidget::saveGeometry()
	// The display the window opens on at the start: 0 = automatic (where it was last), 1 = the primary
	// display, 2 = the next one. See core/display_choice.h.
	int preferred_display = 0;
	bool operator==(const Settings &) const = default;
};
enum class LoadResult {
	Loaded,     // *out holds the file's settings; a bad line gave its setting the default (see warnings)
	Missing,    // no file; *out holds the defaults
	Unreadable, // the file exists but could not be read; it is left untouched; defaults. The caller must
		    // not save to this path.
};

// Reads the INI file at path (yavcu.ini). Always leaves *out valid. Each line that cannot be used is
// described in *warnings (when given) and its setting keeps the default.
LoadResult LoadSettings(const QString &path, Settings *out, QStringList *warnings = nullptr);
// Writes atomically (a temporary file renamed over the old one); creates the folder if needed.
bool SaveSettings(const QString &path, const Settings &settings);
// Reads the settings.json of the versions before yavcu.ini, for the one-time migration. True when the
// file was read as settings; false (and *out the defaults) when it is missing or not settings JSON. Never
// changes the file.
bool LoadLegacyJsonSettings(const QString &json_path, Settings *out);

} // namespace yavcu
```

- [ ] **Step 4: Replace `src/core/settings.cpp`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/settings.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>

namespace yavcu {

// ---- INI -------------------------------------------------------------------------------------------

static QString OneLine(QString text)
{
	text.replace(QLatin1Char('\r'), QLatin1Char(' '));
	text.replace(QLatin1Char('\n'), QLatin1Char(' '));
	return text.trimmed();
}

static QByteArray ToIni(const Settings &s)
{
	QString out = QStringLiteral("; Yet Another Video Capture Utility settings.\n"
				     "; Edit only while the program is closed: it rewrites this file.\n"
				     "; [display] preferred: 0 = automatic, 1 = display 1 (primary), 2 = display 2.\n");
	auto section = [&out](const char *name) { out += QStringLiteral("\n[%1]\n").arg(QLatin1String(name)); };
	auto put = [&out](const char *key, const QString &value) {
		out += QStringLiteral("%1=%2\n").arg(QLatin1String(key), OneLine(value));
	};
	auto yes = [](bool b) { return b ? QStringLiteral("true") : QStringLiteral("false"); };

	section("capture");
	put("device_id", s.device_id);
	put("device_name", s.device_name);
	put("resolution", s.resolution);
	put("frame_interval", QString::number(s.frame_interval));
	put("video_format", QString::number(s.video_format));
	put("use_custom_audio", yes(s.use_custom_audio));
	put("audio_device_id", s.audio_device_id);
	section("audio");
	put("monitor_id", s.monitor_id);
	put("monitor_name", s.monitor_name);
	put("volume_percent", QString::number(s.volume_percent));
	put("muted", yes(s.muted));
	section("view");
	put("keep_aspect", yes(s.keep_aspect));
	put("always_on_top", yes(s.always_on_top));
	put("show_status_bar", yes(s.show_status_bar));
	put("dark_mode", yes(s.dark_mode));
	put("window_geometry", QString::fromLatin1(s.window_geometry.toBase64()));
	section("display");
	put("preferred", QString::number(s.preferred_display));
	return out.toUtf8();
}

// "section.key" (both lower case) to the text after the first '='. A line that is not a comment, a
// section header or key=value is a warning. Keys under a broken section header are kept under the
// section "?", which nothing reads.
static QHash<QString, QString> ParseIni(const QByteArray &bytes, QStringList *warnings)
{
	QString text = QString::fromUtf8(bytes);
	if (text.startsWith(QChar(0xFEFF))) // the byte order mark Notepad adds
		text.remove(0, 1);
	QHash<QString, QString> values;
	QString section;
	int number = 0;
	for (const QString &raw : text.split(QLatin1Char('\n'))) {
		++number;
		const QString line = raw.trimmed(); // also removes a trailing \r
		if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('#')))
			continue;
		if (line.startsWith(QLatin1Char('['))) {
			if (line.endsWith(QLatin1Char(']'))) {
				section = line.mid(1, line.size() - 2).trimmed().toLower();
			} else {
				section = QStringLiteral("?");
				warnings->append(QStringLiteral("line %1: the section header \"%2\" has no ']'; the lines under it are ignored")
							 .arg(number)
							 .arg(line));
			}
			continue;
		}
		const qsizetype equals = line.indexOf(QLatin1Char('='));
		if (equals <= 0) {
			warnings->append(QStringLiteral("line %1: \"%2\" is not key=value; ignored").arg(number).arg(line));
			continue;
		}
		values.insert(section + QLatin1Char('.') + line.left(equals).trimmed().toLower(), line.mid(equals + 1).trimmed());
	}
	return values;
}

class Reader {
public:
	Reader(const QHash<QString, QString> &values, QStringList *warnings) : values_(values), warnings_(warnings) {}

	QString text(const QString &key, const QString &fallback) const { return values_.value(key, fallback); }

	bool flag(const QString &key, bool fallback) const
	{
		const auto it = values_.constFind(key);
		if (it == values_.constEnd())
			return fallback;
		const QString t = it->toLower();
		if (t == QLatin1String("true") || t == QLatin1String("1") || t == QLatin1String("yes") || t == QLatin1String("on"))
			return true;
		if (t == QLatin1String("false") || t == QLatin1String("0") || t == QLatin1String("no") || t == QLatin1String("off"))
			return false;
		warn(key, *it, QStringLiteral("true or false"));
		return fallback;
	}

	qint64 integer(const QString &key, qint64 fallback, qint64 min, qint64 max) const
	{
		const auto it = values_.constFind(key);
		if (it == values_.constEnd())
			return fallback;
		bool ok = false;
		const qint64 value = it->toLongLong(&ok);
		if (!ok || value < min || value > max) {
			warn(key, *it, QStringLiteral("a whole number from %1 to %2").arg(min).arg(max));
			return fallback;
		}
		return value;
	}

private:
	void warn(const QString &key, const QString &value, const QString &expected) const
	{
		warnings_->append(QStringLiteral("%1=%2: expected %3; the default is used").arg(key, value, expected));
	}
	const QHash<QString, QString> &values_;
	QStringList *warnings_;
};

static Settings FromIni(const QHash<QString, QString> &values, QStringList *warnings)
{
	const Reader r(values, warnings);
	Settings s;
	s.device_id = r.text(QStringLiteral("capture.device_id"), s.device_id);
	s.device_name = r.text(QStringLiteral("capture.device_name"), s.device_name);
	s.resolution = r.text(QStringLiteral("capture.resolution"), s.resolution);
	s.frame_interval = r.integer(QStringLiteral("capture.frame_interval"), s.frame_interval, 1, 1'000'000'000'000ll);
	s.video_format = (int)r.integer(QStringLiteral("capture.video_format"), s.video_format, 0, 1'000'000'000);
	s.use_custom_audio = r.flag(QStringLiteral("capture.use_custom_audio"), s.use_custom_audio);
	s.audio_device_id = r.text(QStringLiteral("capture.audio_device_id"), s.audio_device_id);

	s.monitor_id = r.text(QStringLiteral("audio.monitor_id"), s.monitor_id);
	s.monitor_name = r.text(QStringLiteral("audio.monitor_name"), s.monitor_name);
	s.volume_percent = (int)r.integer(QStringLiteral("audio.volume_percent"), s.volume_percent, 0, 100);
	s.muted = r.flag(QStringLiteral("audio.muted"), s.muted);

	s.keep_aspect = r.flag(QStringLiteral("view.keep_aspect"), s.keep_aspect);
	s.always_on_top = r.flag(QStringLiteral("view.always_on_top"), s.always_on_top);
	s.show_status_bar = r.flag(QStringLiteral("view.show_status_bar"), s.show_status_bar);
	s.dark_mode = r.flag(QStringLiteral("view.dark_mode"), s.dark_mode);
	s.window_geometry = QByteArray::fromBase64(r.text(QStringLiteral("view.window_geometry"), QString()).toLatin1());

	s.preferred_display = (int)r.integer(QStringLiteral("display.preferred"), s.preferred_display, 0, 2);
	return s;
}

LoadResult LoadSettings(const QString &path, Settings *out, QStringList *warnings)
{
	*out = Settings{};
	QFile file(path);
	if (!file.exists())
		return LoadResult::Missing;
	if (!file.open(QIODevice::ReadOnly))
		return LoadResult::Unreadable;
	const QByteArray bytes = file.readAll();
	const bool read_ok = file.error() == QFileDevice::NoError;
	file.close();
	if (!read_ok)
		return LoadResult::Unreadable;

	QStringList local;
	QStringList *collected = warnings ? warnings : &local;
	*out = FromIni(ParseIni(bytes, collected), collected);
	return LoadResult::Loaded;
}

bool SaveSettings(const QString &path, const Settings &settings)
{
	if (!QDir().mkpath(QFileInfo(path).path()))
		return false;
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	file.write(ToIni(settings));
	return file.commit();
}

// ---- the settings.json of the versions before yavcu.ini ---------------------------------------------

static Settings FromLegacyJson(const QJsonObject &root)
{
	Settings s;
	const QJsonObject capture = root["capture"].toObject();
	const QJsonObject audio = root["audio"].toObject();
	const QJsonObject view = root["view"].toObject();

	s.device_id = capture["device_id"].toString();
	s.device_name = capture["device_name"].toString();
	s.resolution = capture["resolution"].toString();
	const qint64 interval = capture["frame_interval"].toInteger(s.frame_interval);
	if (interval > 0)
		s.frame_interval = interval;
	s.video_format = capture["video_format"].toInt(0);
	s.use_custom_audio = capture["use_custom_audio"].toBool(false);
	s.audio_device_id = capture["audio_device_id"].toString();

	s.monitor_id = audio["monitor_id"].toString(s.monitor_id);
	s.monitor_name = audio["monitor_name"].toString(s.monitor_name);
	s.volume_percent = std::clamp(audio["volume_percent"].toInt(100), 0, 100);
	s.muted = audio["muted"].toBool(false);

	s.keep_aspect = view["keep_aspect"].toBool(true);
	s.always_on_top = view["always_on_top"].toBool(false);
	s.show_status_bar = view["show_status_bar"].toBool(true);
	s.dark_mode = view["dark_mode"].toBool(true);
	s.window_geometry = QByteArray::fromBase64(view["window_geometry"].toString().toLatin1());
	return s;
}

bool LoadLegacyJsonSettings(const QString &json_path, Settings *out)
{
	*out = Settings{};
	QFile file(json_path);
	if (!file.open(QIODevice::ReadOnly))
		return false;
	const QByteArray bytes = file.readAll();
	if (file.error() != QFileDevice::NoError)
		return false;
	file.close();
	QJsonParseError error;
	const QJsonDocument doc = QJsonDocument::fromJson(bytes, &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject())
		return false;
	*out = FromLegacyJson(doc.object());
	return true;
}

} // namespace yavcu
```

- [ ] **Step 5: Run the unit tests to verify they pass**

Run the unit-test command.
Expected: `unit` passes; the settings tests are listed as passing. (The app target does not build yet because `viewer.cpp` and `first_run_check.cpp` still use `LoadResult::Bad`; Task 3 fixes that. Build only `yavcu_tests` here, as the command does.)

If `settings_save_fails_when_the_file_is_read_only_and_leaves_it_alone` fails because Windows replaced the read-only file, stop: the read-only approach of Task 5 does not work either; report it instead of changing the test.

- [ ] **Step 6: Commit**

```bash
git add src/core/settings.h src/core/settings.cpp tests/test_settings.cpp
git commit -m "Keep the settings in an INI file, with the old JSON readable for migration

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 2: Display choice and placement

**Files:**
- Create: `src/core/display_choice.h`
- Create: `src/core/display_choice.cpp`
- Create: `tests/test_display_choice.cpp`
- Modify: `src/CMakeLists.txt` (the `yavcu_core` list)
- Modify: `tests/CMakeLists.txt` (the `yavcu_tests` list)

**Interfaces:**
- Consumes: `yavcu::Rect` from `core/geometry.h`.
- Produces (used by Task 4):
  - `int PreferredDisplayIndex(int preferred, int screen_count, int primary_index);` index into the screen list, or -1 for Auto (or an invalid preference).
  - `int ScreenHolding(const Rect &frame, const std::vector<Rect> &screens);` index of the screen with the largest overlap, or -1.
  - `Rect PlaceOnDisplay(const Rect &frame, const Rect &from, const Rect &target);`

- [ ] **Step 1: Write the failing tests**

`tests/test_display_choice.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/display_choice.h"
#include <vector>

using yavcu::PlaceOnDisplay;
using yavcu::PreferredDisplayIndex;
using yavcu::Rect;
using yavcu::ScreenHolding;

TEST(display_auto_chooses_nothing)
{
	CHECK_EQ(PreferredDisplayIndex(0, 2, 0), -1);
}

TEST(display_1_is_the_primary_wherever_it_is_in_the_list)
{
	CHECK_EQ(PreferredDisplayIndex(1, 2, 0), 0);
	CHECK_EQ(PreferredDisplayIndex(1, 2, 1), 1);
	CHECK_EQ(PreferredDisplayIndex(1, 1, 0), 0);
}

TEST(display_2_is_the_first_screen_that_is_not_the_primary)
{
	CHECK_EQ(PreferredDisplayIndex(2, 2, 0), 1);
	CHECK_EQ(PreferredDisplayIndex(2, 2, 1), 0);
	CHECK_EQ(PreferredDisplayIndex(2, 3, 0), 1);
	CHECK_EQ(PreferredDisplayIndex(2, 3, 1), 0);
}

TEST(display_2_missing_falls_back_to_the_primary)
{
	CHECK_EQ(PreferredDisplayIndex(2, 1, 0), 0);
}

TEST(display_unknown_preference_or_no_screens_chooses_nothing)
{
	CHECK_EQ(PreferredDisplayIndex(3, 2, 0), -1);
	CHECK_EQ(PreferredDisplayIndex(-1, 2, 0), -1);
	CHECK_EQ(PreferredDisplayIndex(1, 0, -1), -1);
}

TEST(display_screen_holding_picks_the_largest_overlap)
{
	const std::vector<Rect> screens = {{0, 0, 1920, 1080}, {1920, 0, 1920, 1080}};
	CHECK_EQ(ScreenHolding({100, 100, 800, 600}, screens), 0);
	CHECK_EQ(ScreenHolding({2000, 100, 800, 600}, screens), 1);
	CHECK_EQ(ScreenHolding({1500, 100, 800, 600}, screens), 0); // 420 wide on the first, 380 on the second
	CHECK_EQ(ScreenHolding({5000, 5000, 800, 600}, screens), -1);
}

TEST(display_place_keeps_the_offset_on_the_target)
{
	const Rect from{0, 0, 1920, 1080};
	const Rect target{1920, 0, 1920, 1040};
	const Rect placed = PlaceOnDisplay({100, 50, 800, 600}, from, target);
	CHECK(placed == (Rect{2020, 50, 800, 600}));
}

TEST(display_place_clamps_onto_the_target)
{
	const Rect from{0, 0, 3840, 2160};
	const Rect target{3840, 0, 1920, 1040};
	const Rect placed = PlaceOnDisplay({3000, 1500, 800, 600}, from, target); // offset 3000,1500 does not fit
	CHECK(placed == (Rect{3840 + 1920 - 800, 1040 - 600, 800, 600}));
}

TEST(display_place_shrinks_a_frame_larger_than_the_target)
{
	const Rect from{0, 0, 3840, 2160};
	const Rect target{0, 0, 1280, 720};
	const Rect placed = PlaceOnDisplay({100, 100, 2000, 1500}, from, target);
	CHECK(placed == (Rect{0, 0, 1280, 720}));
}

TEST(display_place_with_no_known_display_centres)
{
	const Rect target{1920, 0, 1920, 1040};
	const Rect placed = PlaceOnDisplay({-5000, -5000, 800, 600}, Rect{}, target);
	CHECK(placed == (Rect{1920 + (1920 - 800) / 2, (1040 - 600) / 2, 800, 600}));
}
```

Add `test_display_choice.cpp` to the `yavcu_tests` list in `tests/CMakeLists.txt` (after `test_settings.cpp`; end that line with `test_settings.cpp` then a new line `test_display_choice.cpp)` closing the list).

- [ ] **Step 2: Run the unit tests to verify they fail**

Run the unit-test command. Expected: compile error, `core/display_choice.h` not found.

- [ ] **Step 3: Write the header and source**

`src/core/display_choice.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <vector>
#include "core/geometry.h"

namespace yavcu {

// Which screen a preference names, as an index into the program's list of screens (the primary one is
// primary_index). preferred 1 is the primary screen; 2 is the first screen that is not the primary one,
// or the primary one when there is no other. Any other preference (0 = automatic, or a value that is not
// 0 to 2) and an empty list give -1: the caller keeps its own placement.
int PreferredDisplayIndex(int preferred, int screen_count, int primary_index);

// Index of the screen that holds the largest part of frame, or -1 when it overlaps none.
int ScreenHolding(const Rect &frame, const std::vector<Rect> &screens);

// frame moved onto the target area: the offset it had inside the screen `from` is kept and clamped so the
// frame lies inside target; a frame larger than the target is shrunk to it. A `from` with no size (the frame
// was on no screen) centres the frame on the target instead.
Rect PlaceOnDisplay(const Rect &frame, const Rect &from, const Rect &target);

} // namespace yavcu
```

`src/core/display_choice.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/display_choice.h"
#include <algorithm>

namespace yavcu {

int PreferredDisplayIndex(int preferred, int screen_count, int primary_index)
{
	if (screen_count <= 0 || primary_index < 0 || primary_index >= screen_count)
		return -1;
	if (preferred == 1)
		return primary_index;
	if (preferred == 2) {
		for (int i = 0; i < screen_count; ++i)
			if (i != primary_index)
				return i;
		return primary_index;
	}
	return -1;
}

static long long Overlap(const Rect &a, const Rect &b)
{
	const int left = std::max(a.x, b.x);
	const int top = std::max(a.y, b.y);
	const int right = std::min(a.x + a.w, b.x + b.w);
	const int bottom = std::min(a.y + a.h, b.y + b.h);
	if (right <= left || bottom <= top)
		return 0;
	return (long long)(right - left) * (bottom - top);
}

int ScreenHolding(const Rect &frame, const std::vector<Rect> &screens)
{
	int best = -1;
	long long best_area = 0;
	for (int i = 0; i < (int)screens.size(); ++i) {
		const long long area = Overlap(frame, screens[i]);
		if (area > best_area) {
			best_area = area;
			best = i;
		}
	}
	return best;
}

Rect PlaceOnDisplay(const Rect &frame, const Rect &from, const Rect &target)
{
	Rect placed = frame;
	placed.w = std::min(placed.w, target.w);
	placed.h = std::min(placed.h, target.h);
	if (from.w <= 0 || from.h <= 0) {
		placed.x = target.x + (target.w - placed.w) / 2;
		placed.y = target.y + (target.h - placed.h) / 2;
		return placed;
	}
	placed.x = std::clamp(target.x + (frame.x - from.x), target.x, target.x + target.w - placed.w);
	placed.y = std::clamp(target.y + (frame.y - from.y), target.y, target.y + target.h - placed.h);
	return placed;
}

} // namespace yavcu
```

In `src/CMakeLists.txt`, add `core/display_choice.h core/display_choice.cpp` to the `yavcu_core` list, after the `core/settings.h core/settings.cpp` line (keep the closing parenthesis on the last entry, `core/sound_device.h core/sound_device.cpp)`).

- [ ] **Step 4: Run the unit tests to verify they pass**

Run the unit-test command. Expected: `unit` passes, including all `display_*` tests.

- [ ] **Step 5: Commit**

```bash
git add src/core/display_choice.h src/core/display_choice.cpp src/CMakeLists.txt tests/test_display_choice.cpp tests/CMakeLists.txt
git commit -m "Choose a display and place a window on it

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 3: Wire the INI into the viewer

The whole app builds again at the end of this task. No behaviour of the checks changes except the file name.

**Files:**
- Modify: `src/app/viewer.h`
- Modify: `src/app/viewer.cpp`
- Modify: `src/app/main.cpp`
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp` (the `saveFailureShown()` accessor, and one `scheduleSave()` call)
- Modify: `src/app/first_run_check.cpp` (file names only; `LoadText`)
- Modify: `src/app/ui_check.cpp:104`
- Modify: `scripts/run-check.ps1:63`

**Interfaces:**
- Consumes: `LoadSettings(path, out, warnings)`, `LoadLegacyJsonSettings` (Task 1).
- Produces (used by Task 5):
  - `ViewerOptions::settings_folder` (`QString`; empty means `data_folder`), `ViewerOptions::legacy_settings_path` (`QString`; empty means no migration).
  - `ViewerReport::save_failure_shown` (`bool`), `ViewerReport::migrated` (`bool`).
  - `MainWindow::saveFailureShown() const`.

- [ ] **Step 1: Edit `src/app/viewer.h`**

Replace the `data_folder` line in `ViewerOptions` and add the two new fields:

```cpp
	QString data_folder;        // yavcu.log, yavcu.previous.log and plugin_config live here
	QString settings_folder;    // yavcu.ini lives here; empty: the data folder (the checks)
	QString legacy_settings_path; // a settings.json of the older versions to migrate when there is no
				      // yavcu.ini; empty: no migration (the checks)
```

In `ViewerReport`, replace the `settings_existed` comment line and add two fields after `load`:

```cpp
	bool settings_existed = false; // yavcu.ini was there before the run
	yavcu::LoadResult load = yavcu::LoadResult::Missing;
	bool migrated = false;         // the settings came from the legacy settings.json
	bool save_failure_shown = false; // the window said "The settings could not be saved."
```

- [ ] **Step 2: Edit `src/app/viewer.cpp`**

Replace the first lines of `RunViewer` (the two path lines):

```cpp
	const QDir folder(options.data_folder);
	const QDir settings_folder(options.settings_folder.isEmpty() ? options.data_folder : options.settings_folder);
	const QString settings_path = settings_folder.filePath(QStringLiteral("yavcu.ini"));
	const QString log_path = folder.filePath(QStringLiteral("yavcu.log"));
```

Replace the block from `const bool existed` to the `ApplyTheme` call and the message-box branches (the `Bad` branch goes away):

```cpp
		const bool existed = QFileInfo::exists(settings_path);
		yavcu::Settings settings;
		QStringList warnings;
		yavcu::LoadResult loaded = yavcu::LoadSettings(settings_path, &settings, &warnings);
		bool migrated = false;
		if (loaded == yavcu::LoadResult::Missing && !options.legacy_settings_path.isEmpty())
			migrated = yavcu::LoadLegacyJsonSettings(options.legacy_settings_path, &settings);
		for (const QString &warning : warnings)
			engine.log("settings: " + warning.toStdString());
		if (migrated)
			engine.log("settings: no yavcu.ini; the settings were read from " +
				   options.legacy_settings_path.toStdString());
		if (options.force_muted)
			settings.muted = true;
		// Before the window is constructed, so nothing is shown in the other theme first.
		yavcu::ApplyTheme(settings.dark_mode);
		// An unreadable file must not be overwritten: an empty path turns saving off.
		const bool unreadable = loaded == yavcu::LoadResult::Unreadable;
		MainWindow window(engine, settings, unreadable ? QString() : settings_path, options.data_folder, false,
				  options.no_activate);
		window.show();
		if (window_report) {
			window_report->settings_existed = existed;
			window_report->load = loaded;
			window_report->migrated = migrated;
			window_report->device_name = window.settings().device_name; // chosen or restored at start
		} else if (unreadable) {
			QMessageBox::warning(&window, QApplication::applicationName(),
					     QStringLiteral("The settings file yavcu.ini could not be read. Defaults are in use, "
							    "and changes are not saved in this session."));
		}
```

(Delete the old `else if (loaded == yavcu::LoadResult::Bad)` branch and the old unreadable branch it replaces; the lines from `if (options.close_after_ms > 0 && options.before_close)` on stay as they are.) After `window_report->settings_at_close = window.settings();` add:

```cpp
			window_report->save_failure_shown = window.saveFailureShown();
```

Add `#include <QStringList>` to the includes.

- [ ] **Step 3: Edit `src/app/main.cpp`**

In the `if (viewer)` block, after `DataFolder(...)` succeeds and before `return RunViewer(...)`:

```cpp
		// The settings sit beside the program; the settings.json of the older versions is migrated once.
		options.settings_folder = QCoreApplication::applicationDirPath();
		options.legacy_settings_path = QDir(options.data_folder).filePath(QStringLiteral("settings.json"));
```

Add `#include <QCoreApplication>` if it is not already included (the file already uses `QApplication`, which includes it; a repeated include is harmless).

- [ ] **Step 4: Edit `src/ui/main_window.h` and `main_window.cpp`**

In the public section of `MainWindow` in `main_window.h`, next to the other accessors such as `firstStartChoiceRan()` (grep for it), add:

```cpp
	bool saveFailureShown() const { return save_failure_shown_; }
```

In `main_window.cpp`, at the very end of the constructor (after `if (settings_.always_on_top) setAlwaysOnTop(true);`), add:

```cpp
	// Writes the file soon after the start: a migration or a first start creates yavcu.ini at once, and a
	// folder that cannot be written is found (and said) now, not at the first change.
	if (!test_pattern_)
		scheduleSave();
```

- [ ] **Step 5: Edit the checks' file names**

`src/app/first_run_check.cpp`:
- In `LoadText`, delete the `case LoadResult::Bad:` and its `return`.
- Line 99: `folder.filePath(QStringLiteral("yavcu.ini"))`.
- Messages: `"run 1: the settings file did not exist (LoadSettings returns Missing)"` stays; the strings `settings.json exists`/`settings.json loads as Loaded` become `yavcu.ini exists`/`yavcu.ini loads as Loaded` (lines 162 and 172).
- Last `Keep`: `Keep(settings_path, report_path + QStringLiteral(".settings.ini"));`

`src/app/ui_check.cpp:104`: `temp.filePath("yavcu.ini")`.

`scripts/run-check.ps1:63`: add `'.settings.ini'` to the `$companions` list (keep `'.settings.json'` so old reports' files are still kept).

- [ ] **Step 6: Build everything and run all tests**

Run: `build.bat`
Expected: no compiler warnings; `unit`, `engine`, `selftest`, `ui` pass. (The `ui` entry takes about 80 s.)

- [ ] **Step 7: Run the first-run check and read its report**

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode first-run -Report build\plan2a\first-run-task3.txt
```
Expected: exit 0, RESULT PASS; `build\plan2a\first-run-task3.txt.settings.ini` exists and starts with `; Yet Another Video Capture Utility settings.` (The run needs the capture card and OBS Studio closed. If OBS is running the script refuses with exit 4: close it.)

- [ ] **Step 8: Prove the migration against the real folders, without touching the owner's data**

Do not run the normal viewer here. The migration is covered by the unit test `settings_legacy_json_is_read_and_left_alone` and by the ordering in `RunViewer`; the owner checks the real start in Task 6's list. State this in the commit message body.

- [ ] **Step 9: Commit**

```bash
git add src/app/viewer.h src/app/viewer.cpp src/app/main.cpp src/ui/main_window.h src/ui/main_window.cpp src/app/first_run_check.cpp src/app/ui_check.cpp scripts/run-check.ps1
git commit -m "Read and write yavcu.ini beside the program, migrating the old settings.json once

The migration itself is covered by a unit test; the real start on the
owner's folders is left to the owner's checklist.

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 4: The preferred display in the window

**Files:**
- Modify: `src/ui/main_window.h`
- Modify: `src/ui/main_window.cpp`

**Interfaces:**
- Consumes: `PreferredDisplayIndex`, `ScreenHolding`, `PlaceOnDisplay` (Task 2); `Settings::preferred_display` (Task 1).
- Produces (used by Task 5): the action object names `preferredDisplay0`, `preferredDisplay1`, `preferredDisplay2` under the View submenu `preferredDisplay`; a triggered one sets `settings().preferred_display` and schedules a save.

- [ ] **Step 1: Header**

In `main_window.h`, change the declaration of `applyDefaultGeometry` (grep for it) to

```cpp
	void applyDefaultGeometry(QScreen *screen);
	void moveToScreen(QScreen *target, const QRect &saved_frame);
```

and make sure `class QScreen;` is forward-declared near the other forward declarations if `<QScreen>` is not already included by the header.

- [ ] **Step 2: Source, helpers**

In `main_window.cpp`, add the includes `<QActionGroup>`, `<vector>` and `"core/display_choice.h"`. After `MostlyOffScreen` (before the `MainWindow::MainWindow` definition) add:

```cpp
static yavcu::Rect ToRect(const QRect &rect)
{
	return {rect.x(), rect.y(), rect.width(), rect.height()};
}

// The screen the preference names; null when the preference is automatic. A missing Display 2 is the
// primary screen (see PreferredDisplayIndex).
static QScreen *PreferredScreen(int preferred)
{
	const QList<QScreen *> screens = QGuiApplication::screens();
	const int index = yavcu::PreferredDisplayIndex(preferred, (int)screens.size(),
						       (int)screens.indexOf(QGuiApplication::primaryScreen()));
	return index >= 0 ? screens[index] : nullptr;
}
```

- [ ] **Step 3: Source, the constructor**

Replace the block from the comment `// The saved geometry is restored before the native window exists` through the `geometry_restored_ = ...;` statement and the later `if (!geometry_restored_) applyDefaultGeometry();` so they read:

```cpp
	// The saved geometry is restored before the native window exists (created below for the output
	// stage), as Qt expects; one that lies mostly outside every screen is not used.
	QRect saved_frame;
	geometry_restored_ = !settings_.window_geometry.isEmpty() && SavedFrame(settings_.window_geometry, &saved_frame) &&
			     !MostlyOffScreen(saved_frame) && restoreGeometry(settings_.window_geometry) &&
			     !MostlyOffScreen(geometry());
	// A preferred display always wins over where the window was last.
	QScreen *preferred_screen = PreferredScreen(settings_.preferred_display);
	if (preferred_screen) {
		engine_.log("preferred display " + std::to_string(settings_.preferred_display) + ": " +
			    preferred_screen->name().toStdString());
		if (geometry_restored_)
			moveToScreen(preferred_screen, saved_frame);
	}
```

and, further down:

```cpp
	if (!geometry_restored_)
		applyDefaultGeometry(preferred_screen); // null: the window's own screen, as before
```

- [ ] **Step 4: Source, the two functions**

Change the head of `applyDefaultGeometry` to take the screen:

```cpp
void MainWindow::applyDefaultGeometry(QScreen *screen)
{
	if (!screen)
		screen = this->screen();
	if (!screen)
		screen = QGuiApplication::primaryScreen();
```

(the old three lines `QScreen *screen = this->screen(); if (!screen) screen = ...primaryScreen();` are replaced by these; the rest of the function is unchanged.) Add after it:

```cpp
// Moves a window whose saved geometry was just restored onto the target screen: its saved size and its
// offset inside the screen it was saved on are kept and clamped (core/display_choice.h). A window saved
// maximized keeps its state; its normal geometry is the one that moves.
void MainWindow::moveToScreen(QScreen *target, const QRect &saved_frame)
{
	std::vector<yavcu::Rect> screens;
	for (const QScreen *screen : QGuiApplication::screens())
		screens.push_back(ToRect(screen->geometry()));
	const int from_index = yavcu::ScreenHolding(ToRect(saved_frame), screens);
	const yavcu::Rect from = from_index >= 0 ? screens[from_index] : yavcu::Rect{};
	const yavcu::Rect placed = yavcu::PlaceOnDisplay(ToRect(saved_frame), from, ToRect(target->availableGeometry()));
	move(pos() + QPoint(placed.x - saved_frame.x(), placed.y - saved_frame.y()));
	resize(width() - (saved_frame.width() - placed.w), height() - (saved_frame.height() - placed.h));
}
```

- [ ] **Step 5: Source, the View submenu**

In `buildMenus`, after the `dark_action_` connect block (before the `// F10 is taken from the menu bar` comment), add:

```cpp
	QMenu *display_menu = view->addMenu(tr("Preferred D&isplay"));
	display_menu->setObjectName(QStringLiteral("preferredDisplay"));
	QActionGroup *display_group = new QActionGroup(display_menu);
	display_group->setExclusive(true);
	const QString display_names[3] = {tr("&Automatic"), tr("Display &1 (primary)"), tr("Display &2")};
	for (int i = 0; i < 3; ++i) {
		QAction *choice = display_menu->addAction(display_names[i]);
		choice->setObjectName(QStringLiteral("preferredDisplay%1").arg(i));
		choice->setCheckable(true);
		display_group->addAction(choice);
		choice->setChecked(settings_.preferred_display == i);
		connect(choice, &QAction::triggered, this, [this, i] {
			settings_.preferred_display = i;
			feedback(i == 0 ? tr("Preferred display automatic")
					: tr("Preferred display %1, used at the next start").arg(i));
			scheduleSave();
		});
	}
```

- [ ] **Step 6: Build and run the unit and ui tests**

Run: `build.bat`
Expected: no warnings; all four entries pass (the menu is built in the ui check's window, so a mistake in it shows there).

- [ ] **Step 7: Commit**

```bash
git add src/ui/main_window.h src/ui/main_window.cpp
git commit -m "Open the window on the preferred display, and choose it in the View menu

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 5: The first-run check proves it

Three more runs after run 2 in `src/app/first_run_check.cpp`: run 3 (preferred display 1 written to the file, then Display 2 chosen through the menu action), run 4 (nothing edited: Display 2 from the file), run 5 (`yavcu.ini` read-only).

**Files:**
- Modify: `src/app/first_run_check.cpp`

**Interfaces:**
- Consumes: `ViewerOptions`, `ViewerReport::save_failure_shown`, `ViewerReport::monitor`, `ViewerReport::screen_available`, `ViewerReport::frame_geometry`, `ViewerReport::settings_at_close` (Task 3); the actions `preferredDisplay2` (Task 4).

- [ ] **Step 1: Includes**

Add `#include <QGuiApplication>` and `#include <QScreen>` to the includes of `first_run_check.cpp`.

- [ ] **Step 2: The runs**

Replace the end of `RunFirstRunCheck`, from the line `Keep(settings_path, report_path + QStringLiteral(".settings.ini"));` through `return check::Finish();`, with:

```cpp
	// Runs 3 to 5 start from what run 2 saved. Each checks one rule of the preferred display.
	const int screen_count = (int)QGuiApplication::screens().size();
	Line(QStringLiteral("screens: %1 connected").arg(screen_count));
	// Where a run's window stood: on the primary screen or not, and whether its frame fits the screen.
	auto check_screen = [](const QString &run, const ViewerReport &report, bool expect_primary) {
		const bool primary = report.monitor.find("(primary)") != std::string::npos;
		Line(QStringLiteral("%1: window on %2, frame %3, screen available %4")
			     .arg(run, QString::fromStdString(report.monitor), RectText(report.frame_geometry),
				  RectText(report.screen_available)));
		Check(primary == expect_primary,
		      QStringLiteral("%1: the window is on %2").arg(run, expect_primary ? QStringLiteral("the primary screen")
											  : QStringLiteral("another screen")));
		Check(report.screen_available.contains(report.frame_geometry),
		      QStringLiteral("%1: the window's frame lies inside its screen").arg(run));
	};

	// Run 3: the file says Display 1; before closing, Display 2 is chosen in the View menu.
	Settings edited;
	Check(LoadSettings(settings_path, &edited) == LoadResult::Loaded, "run 3: the saved settings load");
	edited.preferred_display = 1;
	Check(SaveSettings(settings_path, edited), "run 3: preferred=1 is written to yavcu.ini");
	options.before_close = [&](MainWindow &window) {
		QAction *choice = window.findChild<QAction *>(QStringLiteral("preferredDisplay2"));
		Check(choice != nullptr, "run 3: the View menu has the Display 2 choice");
		if (choice)
			choice->trigger();
	};
	ViewerReport third;
	const int third_code = RunViewer(app, options, &third);
	Check(third_code == 0 && third.engine_error.isEmpty(), "run 3: the viewer ends with exit code 0");
	check_screen(QStringLiteral("run 3 (Display 1)"), third, true);
	Check(third.geometry_restored, "run 3: the saved geometry was restored, then moved onto the preferred display");
	Check(third.settings_at_close.preferred_display == 2, "run 3: choosing Display 2 in the menu changed the setting");
	Settings after_menu;
	Check(LoadSettings(settings_path, &after_menu) == LoadResult::Loaded && after_menu.preferred_display == 2,
	      "run 3: yavcu.ini says preferred=2 after the menu choice");
	PrintLoss(QStringLiteral("run 3"), third);

	// Run 4: nothing edited, Display 2 from the file. With one screen it is the primary screen.
	options.before_close = nullptr;
	ViewerReport fourth;
	const int fourth_code = RunViewer(app, options, &fourth);
	Check(fourth_code == 0 && fourth.engine_error.isEmpty(), "run 4: the viewer ends with exit code 0");
	check_screen(QStringLiteral("run 4 (Display 2)"), fourth, screen_count < 2);
	Check(fourth.settings_at_close.preferred_display == 2, "run 4: preferred=2 was restored from yavcu.ini");
	PrintLoss(QStringLiteral("run 4"), fourth);

	// Run 5: yavcu.ini is read-only, so the window cannot save: it says so and the file stays as it was.
	Check(QFile::setPermissions(settings_path, QFileDevice::ReadOwner), "run 5: yavcu.ini is made read-only");
	const QByteArray before_readonly = ReadAll(settings_path);
	ViewerReport fifth;
	const int fifth_code = RunViewer(app, options, &fifth);
	const bool left_alone = ReadAll(settings_path) == before_readonly;
	QFile::setPermissions(settings_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner); // so the folder can go
	Check(fifth_code == 0 && fifth.engine_error.isEmpty(), "run 5: the viewer ends with exit code 0");
	Check(fifth.load == LoadResult::Loaded, "run 5: the read-only file still loads");
	Check(fifth.save_failure_shown, "run 5: the window said the settings could not be saved");
	Check(left_alone, "run 5: yavcu.ini is unchanged");
	PrintLoss(QStringLiteral("run 5"), fifth);

	Keep(settings_path, report_path + QStringLiteral(".settings.ini"));
	check::RunFor(100); // deliver the last foreground events
	check::CheckForeground(foreground_watch);
	return check::Finish();
```

(The line `Keep(settings_path, ...)` that this block replaces is the last `Keep` of the old function; the new block contains it again at its end. The `Keep(log_path, ... ".run2.log")` before it stays.)

`Check` is `check::Check` (imported by the file's `using` lines) and takes either a `const char *` or a `QString` message, as the existing calls show.

- [ ] **Step 3: Build and run the first-run check**

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -Command ". scripts\env.ps1; & $CMake --build build\app --config $Config --target yavcu"
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode first-run -Report build\plan2a\first-run-task5.txt
```
Expected: exit 0, RESULT PASS, every run 3 to 5 line printed. The check takes about 45 seconds. If the machine has two screens, run 3 prints the primary screen and run 4 the other one; with one screen both print the primary. Look at the report's `window on` lines and say which case it was.

- [ ] **Step 4: Run all tests**

Run: `build.bat`
Expected: no warnings; `unit`, `engine`, `selftest`, `ui` pass.

- [ ] **Step 5: Commit**

```bash
git add src/app/first_run_check.cpp
git commit -m "Check the preferred display and a read-only settings file in the first-run check

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 6: Handoff, owner's checklist and a real run

**Files:**
- Modify: `HANDOFF.md`
- Modify: `docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md` (only if the code differs from it; see step 2)

- [ ] **Step 1: Update `HANDOFF.md`**

- In "What exists", replace the settings bullet (the one starting `- settings in %APPDATA%...`) with: `settings in yavcu.ini beside yavcu.exe (sections [capture], [audio], [view], [display]; a bad line takes its default and the log names it; an old %APPDATA%\YetAnotherVideoCaptureUtility\settings.json is read once when there is no yavcu.ini); yavcu.log (the previous one kept as yavcu.previous.log) stays in %APPDATA%\YetAnotherVideoCaptureUtility.`
- In the View menu bullet add `Preferred Display (Automatic, Display 1, Display 2)`.
- In "Check modes", the `--first-run-check` line: add that runs 3 to 5 check the preferred display (from the file, from the menu action) and a read-only `yavcu.ini`.
- In "For the owner to check", add as step 20 and 21:
  - `20. First start after this version: run.bat creates yavcu.ini beside yavcu.exe and carries the old settings over (device, volume, theme, window place); settings.json in %APPDATA% stays untouched. Alt+V, arrow to Preferred Display: Display 2, Enter ("Preferred display 2, used at the next start" is announced); close and start again: the window opens on the second monitor, at the place it had. Choose Display 1: it opens on the first monitor (the 60 Hz one). Choose Automatic: it opens where it was closed. With one monitor connected, Display 2 opens on the primary.`
  - `21. A window saved maximized, with Display 2 chosen: say whether it opens maximized on Display 2 (not proven by any check).`
- Add under "Known limits": `Preferred display: Display 2 is the first screen in Qt's screen order that is not the primary one; with three or more monitors which one that is was not checked. A window saved maximized and moved by the preference was not checked (owner's step 21).`
- Update the header line about the state, and record the check result (figures from `build\plan2a\`): the first-run check passed with runs 1 to 5, and how many screens were connected.

- [ ] **Step 2: Compare the spec with what was built**

Reread `docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md`, piece A. Where the built code differs (for example the file's comment lines, the menu wording "Preferred Display" with Automatic / Display 1 / Display 2, the notice shown after the first save instead of at the start), correct the spec's wording to match the code.

- [ ] **Step 3: Final run**

```powershell
build.bat
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode first-run -Report build\plan2a\first-run-final.txt
```
Expected: no warnings; four ctest entries pass; first-run check PASS. Copy the figures (test counts, check count of the report) into the `HANDOFF.md` "Build and run" block.

- [ ] **Step 4: Commit**

```bash
git add HANDOFF.md docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md
git commit -m "Record the INI settings and the preferred display in the handoff

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

## Self-review

- **Spec coverage (piece A):** file beside the exe replacing settings.json (Tasks 1, 3); log stays (Task 3, unchanged); migration only when no `.ini` (Task 3 step 2, unit test Task 1); unwritable folder message (Task 3 step 4 writes early, existing notice, Task 5 run 5); bad line takes default and is logged (Task 1, Task 3 step 2); atomic write (Task 1, `QSaveFile`); sectioned readable format (Task 1); checks use temporary folders (Task 3: `settings_folder` empty in checks, `legacy_settings_path` empty); `display.preferred` and the View menu (Tasks 1, 4); Display 1 primary, Display 2 next, always wins, saved size and offset clamped, centred without a saved position, missing display falls to the primary (Tasks 2, 4); unit tests and the first-run check steps (Tasks 1, 2, 5). No gap.
- **Placeholders:** none; every code step has the code.
- **Type consistency:** `LoadSettings(path, out, warnings)` and `LoadLegacyJsonSettings(path, out)` are used as defined in Tasks 1 and 3; `PreferredDisplayIndex`, `ScreenHolding`, `PlaceOnDisplay` match between Tasks 2 and 4; `saveFailureShown()` and `ViewerReport::save_failure_shown` match between Tasks 3 and 5; the action names `preferredDisplay0..2` match between Tasks 4 and 5.
