# Profiles Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** File > Profile: named sets of all the program's settings and its filters (one per console, for example), kept in `<settings folder>\profiles\<name>\`; Save, Save As, Rename and Delete; an unsaved mark (` *`) in the menu and the window title; the question Save, Don't Save or Cancel when switching, closing or choosing Save As; loading a profile writes its settings (keeping the PC's own keys) and its filters over the program's and starts the program again as Preferred GPU does; and the plan 24 follow-up: a new ReShade filter starts at `<program folder>\shaders` when no folder was used before.

**Architecture:** `core/settings` gains `SettingsText` and `SettingsFromText` (what `SaveSettings` writes and `LoadSettings` reads, as bytes) and `Settings::profile` (`[profiles] current`). A pure `core/profiles.{h,cpp}` holds the PC's own keys (`IsPcKey`), the text work on settings text (`ProfileText`, `MergeProfile`), the comparisons (`SameFilters`, `ProfileDiffers`), the name rules (`CheckProfileName`) and every text. `core/profile_files.{h,cpp}` lists, reads, writes, renames and deletes the profiles' folders. `Engine::filtersText()` gives the filters.json text of the running filters without writing a file. The window's part is `ui/main_window_profiles.cpp` (the submenu, the state, the questions, Save, Save As, Rename, Delete, loading) and `ui/profile_name_dialog.{h,cpp}` (the Save As and Rename dialog). `saveNow` updates the unsaved mark after each save; `closeEvent` asks first. Loading writes the files, stops every later write of the window, and restarts through plan 23's path in `main.cpp`; a check's window only counts the restart (the check-only switch) and the check reads the written files.

**Tech Stack:** C++20, MSVC, Qt 6 (`QMenu`, `QActionGroup`, `QDialog`, `QMessageBox`, `QSaveFile`, `QJsonDocument`, `QProcess::startDetached`), libobs 33 (`obs_save_source` through `FilterChain`), `tests/check.h`, the engine check, the ui check.

**Spec:** `docs/superpowers/specs/2026-11-27-profiles-design.md` (binding; approved by the owner on 2026-11-27). Decisions this plan adds:

1. **The files.** `src/core/profiles.{h,cpp}` (pure, `tests/test_profiles.cpp`), `src/core/profile_files.{h,cpp}` (the folders, `tests/test_profile_files.cpp`), `src/ui/main_window_profiles.cpp` (MainWindow's part, as the other `main_window_*.cpp` files), `src/ui/profile_name_dialog.{h,cpp}`, the ui check's section `src/app/ui_check_profiles.cpp`.
2. **The settings as text.** `QByteArray SettingsText(const Settings &)` is the old file-local `ToIni` made public (`SaveSettings` writes it); `Settings SettingsFromText(const QByteArray &, QStringList *warnings = nullptr)` is `FromIni(ParseIni(...))` (`LoadSettings` uses it). Everything a profile does is on this text, so a key added later is the profile's without any change here (the spec).
3. **A profile's text.** `ProfileText` keeps the header comment as it is, then each section that keeps a key (`\n[section]\n` and its `key=value` lines in their order); a section left with no key is left out (so a profile has no `[plugins]`, `[reshade]` or `[profiles]`). `MergeProfile(working, profile)` is the working text's header, the profile text's keys that are not the PC's, then the working text's PC keys; a profile key the profile's file lacks is left out, so it reads as its default (a profile saved before a key existed had that key's default). The merged text is never written as it is: it is read with `SettingsFromText` and written with `SaveSettings`.
4. **Unsaved changes.** Compared in memory: `ProfileDiffers(settings_, engine_.filtersText(), <profile's yavcu.ini>, <profile's filters.json>)`, the profile's files read from the disk each time (they are small; a hand-edited profile counts). The settings side is `SettingsText(SettingsFromText(SettingsText(working)))` against `SettingsText(SettingsFromText(MergeProfile(that, profile)))`, so the PC's keys (the working state's on both sides) do not count and the same state always gives the same text. A profile whose files cannot be read counts as changed. `updateProfileState()` runs at the end of every `saveNow` (also in a check's or test-pattern window, which writes no yavcu.ini), on the File menu's `aboutToShow`, and after every profile action. It changes the ticked entry's text and the title in place; the entries are made again only on `aboutToShow` and after a profile action, never while the submenu may be open.
5. **A window without a settings folder** (every ui check window but the profile section's, and none of the owner's): the submenu shows `No profiles` and its four entries are disabled. `RunViewer` calls `setSettingsFolder(<the folder of yavcu.ini>)` before `show()`. With saving off (an unreadable yavcu.ini), the profiles are listed and can be saved, but loading is refused with the notice `The profile <name> could not be loaded: the settings cannot be saved in this run.`
6. **The name.** The typed text loses its leading spaces and tabs (`ProfileNameFromText`; the settings file trims its values, so `[profiles] current= PS5` would never be found again); trailing ones are refused by the spec's rule. A control character (below U+0020) gives the spec's bad-character reason. A reserved name is judged on the part before the first dot, its trailing spaces taken off (`con`, `Nul.txt`, `LPT9.tar.gz`); the reason names the name as typed. Rename's list of names to avoid leaves out the profile being renamed, so a change of capitals alone is a rename; the same name exactly closes the dialog and changes nothing.
7. **Loading, in order:** the chosen profile's files are read first (a failure: the notice, nothing asked, nothing changed); then the unsaved-changes question (Cancel: the tick goes back); then, with the preview's and the filter windows' places stored, the merged settings (`[profiles] current` the chosen name, the window's place as `saveNow` would write it) and the profile's filters.json (or `{"filters": []}` when it has none) are written over the program's: filters.json first, then yavcu.ini (a failure: the notice `... could not be loaded: the program's settings or filters could not be written.`, and the working filters are written back at the next save). From then on the window writes nothing (`profile_loaded_`: `saveNow` and the close-time save do nothing; no closing question). A check's window then only counts the restart (`restartRequestsForCheck()`); otherwise `restart_requested_`, the restart's failure text, and `close()`. `RunViewer` gains `QString *restart_failure_text`, and `main` shows that text when it is not empty, else Preferred GPU's.
8. **A profile without filters.json** (made by hand) loads as no filters and compares as `{"filters": []}`. A filters.json that is not a JSON object with a `filters` array cannot be loaded (`its filters.json is not a list of filters`).
9. **The closing question** is asked in `closeEvent` before anything is torn down, with a modal box (a close is not a menu slot). Cancel ignores the event and also cancels a Preferred GPU restart that asked for the close (`restart_requested_` false). Not asked while `session_ending_` (Windows ends the session) or after a load.
10. **Menu slots are posted.** Every profile entry's slot runs its work through `postProfileAction`: at once in a check's window, else `QTimer::singleShot(0, ...)` (a menu action's slot must not start a box's event loop, as plan 23 does), so the questions there are modal `QMessageBox`es. The Save As and Rename dialog is opened with `open()` (window-modal, not blocking); in a check's window with `show()` and `Qt::WA_ShowWithoutActivating`, never `exec()`, never activated: the check fills it and presses OK or Cancel itself (`profileDialogForCheck()`).
11. **Texts the spec does not give** (flagged to the owner): the buttons of the unsaved-changes box `&Save`, `Do&n't Save` and `&Cancel` (Qt's Discard button reads `Discard` on Windows); the status bar messages `Profile <name> saved`, `Profile renamed to <name>`, `Profile <name> deleted`; the notices `The profile <name> could not be saved: its folder could not be written.`, `The profile <from> could not be renamed to <to>.`, `The profile <name> could not be deleted.`; the restart failure `The program could not be started again. Start it again yourself to use the profile <name>.`; the load reasons `its yavcu.ini could not be read`, `its filters.json could not be read`, `its filters.json is not a list of filters`, `the settings cannot be saved in this run`, `the filters cannot be saved in this run`, `the program's settings or filters could not be written`; the object names `profileNone` (the `No profiles` entry), `profileNameDialog`, `profileName` (the field, accessible name `Profile name`) and `profileNameReason` (the reason label). The notices are boxes titled `Profile` (`QMessageBox::warning`), posted and waiting like the other notices, recorded in a check's window.
12. **The folders.** Rename is `MoveFileExW(from, to, 0)` (a change of capitals alone works on NTFS); Delete is `QDir::removeRecursively`; a profile's files are written with `QSaveFile` (filters.json first: a folder is listed once its yavcu.ini exists).
13. **The ReShade start folder.** `setSettingsFolder` sets the process-wide last folder (`SetReshadeLastFolder`) to `<settings folder>\shaders` (native separators) when `[reshade] last_folder` is empty and that folder exists; `filtersChanged` does not copy that folder into `[reshade] last_folder` (it would be the default again at the next start), any other folder as before. For the owner the settings folder is the program's folder (`dist\bin\64bit`).

## Global Constraints

- Branch `plan-25-profiles` from `master` (Task 1); never commit to or switch to `master`. Stage files by name (`git add <path> ...`), never `git add -A` or `git add .`: the untracked `shaders/` folder at the repository's root holds third-party shaders and is never committed.
- Windows 10, MSVC, no warnings (`/W4`), LF, SPDX header (`GPL-2.0-or-later`) on new files; comments in full sentences. Nothing under `obs-studio/` is touched.
- Checks never restart the program: a check-only switch stops the restart (a check's window, `checks_only_`, only counts it: `restartRequestsForCheck()`), and the check reads the written files instead.
- Checks never write the user's real yavcu.ini, filters.json or profiles. They use temporary folders: the ui check's profile section works in `<the check's temporary folder>\profiles-check`, its windows get that folder's `yavcu.ini`, `filters.json` and settings folder; no other check window gets a settings folder.
- Checks stay silent and in the background: no `activateWindow`, `raise` or `SetForegroundWindow` in checks, and every entry keeps its guard line `no window of the check became the foreground window`. Dialogs and question boxes in checks are answered by the check, without showing them modally to the owner (decision 10: no `exec()`, no modal box in a check's window).
- Keyboard and screen reader: every dialog control has a label with an access key, an accessible name and a description where the spec gives one. The owner uses a keyboard and a screen reader. The Save As and Rename field: label `Profile &name:` as its buddy, accessible name `Profile name`, accessible description the reason under it (empty when there is none). No announcement is sent (the ui check's line "the program sent no announcement to a screen reader" stays).
- Implementers never run `run.bat`, the live check, the first-run check or the normal viewer. They never touch the user's settings (`yavcu.ini` beside the program), filters (`filters.json` beside the program), profiles (`profiles\` beside the program), shaders (`dist\bin\64bit\shaders`), markers or shader caches.
- One build at a time (never two `build.bat`, `cmake --build` or `ctest` at once).
- The checks are silent by default (plan 22) and stay so; the new section plays no sound.
- Exact texts (the spec's): the submenu `&Profile` (object name `profileMenu`) after `Se&ttings...` and before the separator above `E&xit`; its status tip `Named sets of all the settings and filters. Loading a profile starts the program again.`; the entries `&1 <name>` to `&9 <name>`, then `<name>` with no access key (a `&` of a name doubled), object names `profile1`, `profile2`, ..., exclusive ticks, ` *` after the unsaved one; `No profiles` (disabled); a separator; `&Save` (`profileSave`), `Save &As...` (`profileSaveAs`), `&Rename...` (`profileRename`), `&Delete...` (`profileDelete`; Rename and Delete disabled with no profile in use); the title `Yet Another Video Capture Utility - <name>` and ` *` after the name, without a profile `Yet Another Video Capture Utility`; the dialog titles `Save Profile As` and `Rename Profile`, the label `Profile &name:`, OK and Cancel; the reasons `Enter a name.`, `A name cannot contain \ / : * ? " < > |.`, `<name> is a name Windows keeps for itself.`, `A name cannot end with a dot or a space.`, `A profile named <name> already exists.`; the question `Profile`, `Save the changes to profile <name>?` (Save the default, Don't Save, Cancel); `Delete Profile`, `Delete the profile <name>? Its saved settings and filters are removed.` (Yes, No the default); the notice `The profile <name> could not be loaded: <reason>.`; `[profiles] current=<name>`; the folders `<settings folder>\profiles\<name>\yavcu.ini` and `filters.json`. Decision 11's texts.
- The PC's own keys (the spec's list, never in a profile, never replaced by a load): `[view] window_geometry`, `[preview] window_geometry`, `[filters] video_window_geometry`, `[filters] audio_window_geometry`; every `*_notice_shown` key; `[preview] initialized`; `[plugins] crashed`, `[filters] crashed`; `[plugins] off`; `[reshade] last_folder`; the `[profiles]` section. Every other key is the profile's.
- Do not weaken or remove a check. The File menu's expected list growing by Profile is an update. The known flaky lines can be noted rather than chased (rerun once, report both): `engine`'s sound line ("the log has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi: Failed to initialize: 8889000A`, which fails on every run on this PC); in `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`: generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, keyboard focus and title bar lines, the menu keyboard focus, the x3/x4 "rate shown ... (within 1)" lines, "at least 30 frames are presented in the 1.5 seconds after a rebuild", the engine's upstream-gap line.
- Time: the ui check takes about 284 s against ctest's 360 s, `engine` about 63 s against 120 s, `unit` 0.6 s against 60 s. The new ui section prints its own duration and may add at most 20 s; the unit tests at most 5 s; the engine check's new lines nothing measurable.
- Commit trailer `Co-Authored-By: Claude <model> <noreply@anthropic.com>` (the implementer's model).
- Commands: `.\build.bat` (configure, build, the nine entries); build only `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`; one entry `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^<entry>$' --output-on-failure` with the entries `unit`, `engine`, `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`, `plugins`, `filters`, `frc`. A changed `CMakeLists.txt` needs the configure step: run `.\build.bat` once, or `. .\scripts\env.ps1; & $CMake -S . -B build\app` before the build-only command.

---

### Task 1: The settings as text, `[profiles] current`, and the pure profile rules

**Files:** Create `src/core/profiles.h`, `src/core/profiles.cpp`, `tests/test_profiles.cpp`. Modify `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/CMakeLists.txt` (the core list, after `core/gpu_choice.h core/gpu_choice.cpp`), `tests/CMakeLists.txt` (after `test_gpu_choice.cpp`).

**Produces:** `QByteArray SettingsText(const Settings &)`, `Settings SettingsFromText(const QByteArray &, QStringList *warnings = nullptr)`, `Settings::profile` (`QString`, `[profiles] current`); in `core/profiles.h`: `IsPcKey`, `ProfileText`, `MergeProfile`, `SameFilters`, `ProfileDiffers`, `CheckProfileName`, `ProfileNameFromText`, `SortProfileNames`, `enum class ProfileAnswer { Save, DontSave, Cancel }`, and the texts `ProfileMenuText`, `ProfileStatusTip`, `ProfileEntryText`, `ProfileEntryObjectName`, `NoProfilesText`, `ProfileSaveText`, `ProfileSaveAsText`, `ProfileRenameText`, `ProfileDeleteText`, `ProfileWindowTitle`, `ProfileSaveAsTitle`, `ProfileRenameTitle`, `ProfileNameLabel`, `ProfileQuestionTitle`, `ProfileChangesQuestion`, `ProfileDeleteTitle`, `ProfileDeleteQuestion`, `ProfileLoadFailedNotice`, `ProfileSaveFailedNotice`, `ProfileRenameFailedNotice`, `ProfileDeleteFailedNotice`, `ProfileRestartFailedText`, `ProfileSavedMessage`, `ProfileRenamedMessage`, `ProfileDeletedMessage`, `ProfileNoSavingReason`, `ProfileNoFiltersReason`, `ProfileWriteFailedReason`.

- [ ] **Step 1:** `git switch -c plan-25-profiles`.
- [ ] **Step 2: Failing unit tests.** `tests/test_settings.cpp`, three new tests at the end, in the file's style:
  - `settings_profile_current_round_trip`: `Settings{}.profile.isEmpty()`; a saved file with `s.profile = "PS5 (60 Hz)"` holds `"[profiles]\ncurrent=PS5 (60 Hz)\n"` and reads back equal (`back == s`) with no warning; `"[audio]\nvolume_percent=50\n"` (no `[profiles]`) reads `profile` empty with no warning.
  - `settings_header_comment_names_the_profile_key`: the saved default file contains `"\n; [profiles] current:"`.
  - `settings_text_is_what_save_writes`: for a `Settings s` with `crop_top = 16`, `device_name = "GC573"`, `profile = "PS5"`: `SettingsText(s) == ReadBytes(path)` after `SaveSettings(path, s)`; `SettingsFromText(SettingsText(s)) == s`; `SettingsFromText("[video]\ncrop_top=oops\n", &warnings)` gives `crop_top == 0` and one warning; `SettingsFromText("[video]\ncrop_top=oops\n")` (no list) does not crash.

  `tests/test_profiles.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include "core/profiles.h"
#include "core/scaling.h"
#include "core/settings.h"

using yavcu::CheckProfileName;
using yavcu::IsPcKey;
using yavcu::MergeProfile;
using yavcu::ProfileDiffers;
using yavcu::ProfileText;
using yavcu::SameFilters;
using yavcu::ScalingFilter;
using yavcu::Settings;
using yavcu::SettingsFromText;
using yavcu::SettingsText;

namespace {

// Whether the text has a "key=..." line under "[section]", as the settings' reader would find it.
bool HasKey(const QByteArray &text, const QString &section, const QString &key)
{
	QString current;
	for (const QString &raw : QString::fromUtf8(text).split(QLatin1Char('\n'))) {
		const QString line = raw.trimmed();
		if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
			current = line.mid(1, line.size() - 2).trimmed().toLower();
			continue;
		}
		if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || !line.contains(QLatin1Char('=')))
			continue;
		if (current == section && line.section(QLatin1Char('='), 0, 0).trimmed().toLower() == key)
			return true;
	}
	return false;
}

// The spec's list of the PC's own keys, as the settings file writes them.
const char *const kPcKeys[][2] = {
	{"view", "window_geometry"},
	{"preview", "window_geometry"},
	{"filters", "video_window_geometry"},
	{"filters", "audio_window_geometry"},
	{"capture", "window_sound_notice_shown"},
	{"framegen", "vsync_notice_shown"},
	{"framegen", "adaptive_notice_shown"},
	{"framegen", "driver_notice_shown"},
	{"video", "limit_framegen_off_notice_shown"},
	{"video", "framegen_limit_off_notice_shown"},
	{"scaling", "fallback_notice_shown"},
	{"preview", "initialized"},
	{"plugins", "crashed"},
	{"plugins", "off"},
	{"filters", "crashed"},
	{"reshade", "last_folder"},
	{"profiles", "current"},
};

// Settings with every PC key away from its default.
Settings WithPcKeys()
{
	Settings s;
	s.window_geometry = QByteArray("main window");
	s.preview.window_geometry = QByteArray("preview window");
	s.filters.video_window_geometry = QByteArray("video filters");
	s.filters.audio_window_geometry = QByteArray("audio filters");
	s.window_sound_notice_shown = true;
	s.framegen_vsync_notice_shown = true;
	s.framegen_adaptive_notice_shown = true;
	s.framegen_driver_notice_shown = true;
	s.limit_framegen_off_notice_shown = true;
	s.framegen_limit_off_notice_shown = true;
	s.scaling_fallback_notice_shown = true;
	s.preview.initialized = true;
	s.plugins.crashed = QStringList({QStringLiteral("crashed-plugin")});
	s.plugins.off = QStringList({QStringLiteral("off-plugin")});
	s.filters.crashed = QStringList({QStringLiteral("video:Crashed")});
	s.reshade_last_folder = QStringLiteral("Q:\\Shaders");
	s.profile = QStringLiteral("PS5");
	return s;
}

const QString kBadCharacters = QStringLiteral("A name cannot contain \\ / : * ? \" < > |.");

} // namespace

TEST(profiles_pc_keys_are_the_specs_list)
{
	for (const auto &k : kPcKeys)
		CHECK(IsPcKey(QString::fromLatin1(k[0]), QString::fromLatin1(k[1])));
	CHECK(IsPcKey("VIEW", "Window_Geometry")); // without case, as the reader
	CHECK(IsPcKey("future", "something_notice_shown")); // every *_notice_shown key, also a later one
	CHECK(IsPcKey("profiles", "anything"));            // the whole [profiles] section
	CHECK(!IsPcKey("video", "crop_top"));
	CHECK(!IsPcKey("capture", "device_id"));
	CHECK(!IsPcKey("video", "gpu"));
	CHECK(!IsPcKey("keys", "screenshot_raw"));
	CHECK(!IsPcKey("preview", "open"));
	CHECK(!IsPcKey("preview", "scaling"));
	CHECK(!IsPcKey("video", "a_key_added_later")); // a new key is the profile's
	CHECK(!IsPcKey("future", "key"));
}

TEST(profiles_profile_text_leaves_out_every_pc_key)
{
	Settings s = WithPcKeys();
	s.crop_top = 16;
	s.device_name = QStringLiteral("GC573");
	const QByteArray text = ProfileText(SettingsText(s));
	for (const auto &k : kPcKeys)
		CHECK(!HasKey(text, QString::fromLatin1(k[0]), QString::fromLatin1(k[1])));
	CHECK(HasKey(text, "capture", "device_name"));
	CHECK(HasKey(text, "video", "crop_top"));
	CHECK(HasKey(text, "preview", "scaling"));
	CHECK(HasKey(text, "keys", "screenshot_raw"));
	CHECK(text.contains("crop_top=16\n"));
	CHECK(!text.contains("[plugins]") && !text.contains("[reshade]") && !text.contains("[profiles]"));
	CHECK(text.startsWith("; Yet Another Video Capture Utility settings.\n"));
	const Settings back = SettingsFromText(text);
	CHECK(back.crop_top == 16 && back.device_name == QStringLiteral("GC573"));
	CHECK(back.window_geometry.isEmpty() && !back.framegen_vsync_notice_shown && back.profile.isEmpty());
}

TEST(profiles_an_unknown_key_is_the_profiles)
{
	const QByteArray working = "; header\n\n[video]\ncrop_top=1\nold_unknown=1\n\n[view]\nwindow_geometry=AAAA\n";
	const QByteArray profile = "; header\n\n[video]\ncrop_top=2\nnew_unknown=2\n\n[future]\nkey=3\n";
	const QByteArray kept = ProfileText(profile);
	CHECK(kept.contains("new_unknown=2\n") && kept.contains("[future]\nkey=3\n"));
	const QByteArray merged = MergeProfile(working, profile);
	CHECK(merged.startsWith("; header\n"));
	CHECK(merged.contains("crop_top=2\n") && !merged.contains("crop_top=1"));
	CHECK(merged.contains("new_unknown=2\n") && !merged.contains("old_unknown=1"));
	CHECK(merged.contains("[view]\nwindow_geometry=AAAA\n"));
}

TEST(profiles_merge_takes_the_profiles_keys_and_keeps_the_pcs)
{
	Settings working = WithPcKeys();
	working.crop_top = 5;
	working.device_id = QStringLiteral("working device");
	// The profile was saved on another day, with other PC values, and edited by hand to hold a PC line: none of them comes back.
	Settings other;
	other.crop_top = 7;
	other.scaling = ScalingFilter::Lanczos;
	other.device_id = QStringLiteral("profile device");
	other.window_geometry = QByteArray("profile's window");
	other.plugins.off = QStringList({QStringLiteral("profile-off")});
	const QByteArray profile = SettingsText(other) + "\n[framegen]\nvsync_notice_shown=false\n";
	const Settings merged = SettingsFromText(MergeProfile(SettingsText(working), profile));
	CHECK(merged.crop_top == 7 && merged.scaling == ScalingFilter::Lanczos && merged.device_id == QStringLiteral("profile device"));
	CHECK(merged.window_geometry == working.window_geometry && merged.preview.window_geometry == working.preview.window_geometry);
	CHECK(merged.filters.video_window_geometry == working.filters.video_window_geometry &&
	      merged.filters.audio_window_geometry == working.filters.audio_window_geometry);
	CHECK(merged.window_sound_notice_shown && merged.framegen_vsync_notice_shown && merged.framegen_adaptive_notice_shown &&
	      merged.framegen_driver_notice_shown && merged.limit_framegen_off_notice_shown && merged.framegen_limit_off_notice_shown &&
	      merged.scaling_fallback_notice_shown && merged.preview.initialized);
	CHECK(merged.plugins.off == working.plugins.off && merged.plugins.crashed == working.plugins.crashed &&
	      merged.filters.crashed == working.filters.crashed);
	CHECK(merged.reshade_last_folder == working.reshade_last_folder && merged.profile == working.profile);
}

TEST(profiles_a_key_the_profile_lacks_reads_as_its_default)
{
	Settings working;
	working.crop_top = 5;
	working.sharpness_fsr1 = 10;
	const Settings merged = SettingsFromText(MergeProfile(SettingsText(working), "[video]\nscaling=lanczos\n"));
	CHECK(merged.scaling == ScalingFilter::Lanczos);
	CHECK(merged.crop_top == 0 && merged.sharpness_fsr1 == Settings{}.sharpness_fsr1);
}

TEST(profiles_same_filters)
{
	CHECK(SameFilters("{\"filters\": [{\"a\": 1, \"b\": [1, 2]}]}", "{\n  \"filters\": [\n    {\"b\": [1, 2], \"a\": 1}\n  ]\n}"));
	CHECK(!SameFilters("{\"filters\": [{\"a\": 1}]}", "{\"filters\": [{\"a\": 2}]}"));
	CHECK(!SameFilters("{\"filters\": [{\"a\": 1}, {\"b\": 1}]}", "{\"filters\": [{\"b\": 1}, {\"a\": 1}]}")); // their order counts
	CHECK(SameFilters("", "{\"filters\": []}"));
	CHECK(SameFilters("  \n", ""));
	CHECK(SameFilters("not json", "not json"));
	CHECK(!SameFilters("not json", "{\"filters\": []}"));
}

TEST(profiles_differs)
{
	Settings s;
	s.crop_top = 16;
	const QByteArray filters = "{\"filters\": [{\"name\": \"Sharpen\", \"id\": \"sharpness_filter_v2\"}]}";
	const QByteArray profile = ProfileText(SettingsText(s));
	CHECK(!ProfileDiffers(s, filters, profile, filters));
	Settings moved = s; // only PC keys changed
	moved.window_geometry = QByteArray("elsewhere");
	moved.framegen_adaptive_notice_shown = true;
	moved.profile = QStringLiteral("Other");
	CHECK(!ProfileDiffers(moved, filters, profile, filters));
	Settings changed = s;
	changed.crop_top = 8;
	CHECK(ProfileDiffers(changed, filters, profile, filters));
	CHECK(ProfileDiffers(s, "{\"filters\": []}", profile, filters));
	CHECK(!ProfileDiffers(s, "{\"filters\":[{\"id\":\"sharpness_filter_v2\",\"name\":\"Sharpen\"}]}", profile, filters));
	// A profile written before a key existed: the key's default is the profile's value.
	QByteArray without_crop = ProfileText(SettingsText(Settings{}));
	without_crop.replace("crop_top=0\n", "");
	CHECK(!ProfileDiffers(Settings{}, "", without_crop, ""));
}

TEST(profiles_name_rules)
{
	const QStringList none;
	CHECK(CheckProfileName("PS5", none).isEmpty());
	CHECK(CheckProfileName("Switch (docked) 60 Hz", none).isEmpty());
	CHECK(CheckProfileName("", none) == QStringLiteral("Enter a name."));
	CHECK(CheckProfileName("   ", none) == QStringLiteral("Enter a name."));
	for (const char *c : {"\\", "/", ":", "*", "?", "\"", "<", ">", "|"})
		CHECK(CheckProfileName(QStringLiteral("a") + QString::fromLatin1(c) + QStringLiteral("b"), none) == kBadCharacters);
	CHECK(CheckProfileName("a\tb", none) == kBadCharacters); // control characters too (plan decision 6)
	for (const char *r : {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
			      "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"})
		CHECK(CheckProfileName(QString::fromLatin1(r), none) == QString::fromLatin1(r) + QStringLiteral(" is a name Windows keeps for itself."));
	CHECK(CheckProfileName("con", none) == QStringLiteral("con is a name Windows keeps for itself."));
	CHECK(CheckProfileName("Nul.txt", none) == QStringLiteral("Nul.txt is a name Windows keeps for itself."));
	CHECK(CheckProfileName("lpt9.tar.gz", none) == QStringLiteral("lpt9.tar.gz is a name Windows keeps for itself."));
	for (const char *ok : {"CONSOLE", "COM0", "COM10", "LPT", "AUX1", "CON2", "PRN-2"})
		CHECK(CheckProfileName(QString::fromLatin1(ok), none).isEmpty());
	CHECK(CheckProfileName("PS5.", none) == QStringLiteral("A name cannot end with a dot or a space."));
	CHECK(CheckProfileName("PS5 ", none) == QStringLiteral("A name cannot end with a dot or a space."));
}

TEST(profiles_names_clash_without_capitals)
{
	const QStringList existing = {QStringLiteral("PS5"), QStringLiteral("Switch")};
	CHECK(CheckProfileName("ps5", existing) == QStringLiteral("A profile named ps5 already exists."));
	CHECK(CheckProfileName("SWITCH", existing) == QStringLiteral("A profile named SWITCH already exists."));
	CHECK(CheckProfileName("PS5 Pro", existing).isEmpty());
	CHECK(CheckProfileName("PS5?", {QStringLiteral("PS5?")}) == kBadCharacters); // the rules in the spec's order
}

TEST(profiles_typed_name_loses_its_leading_spaces)
{
	CHECK(yavcu::ProfileNameFromText("  PS5") == QStringLiteral("PS5"));
	CHECK(yavcu::ProfileNameFromText("\tPS5") == QStringLiteral("PS5"));
	CHECK(yavcu::ProfileNameFromText("PS5 ") == QStringLiteral("PS5 ")); // refused by the rule, not changed
}

TEST(profiles_sorted_without_capitals)
{
	CHECK(yavcu::SortProfileNames({"switch", "PS5", "Atari", "ps4"}) == QStringList({"Atari", "ps4", "PS5", "switch"}));
}

TEST(profiles_menu_texts)
{
	CHECK(yavcu::ProfileMenuText() == QStringLiteral("&Profile"));
	CHECK(yavcu::ProfileStatusTip() ==
	      QStringLiteral("Named sets of all the settings and filters. Loading a profile starts the program again."));
	CHECK(yavcu::ProfileEntryText(1, "PS5", false) == QStringLiteral("&1 PS5"));
	CHECK(yavcu::ProfileEntryText(2, "Switch", true) == QStringLiteral("&2 Switch *"));
	CHECK(yavcu::ProfileEntryText(9, "Nine", false) == QStringLiteral("&9 Nine"));
	CHECK(yavcu::ProfileEntryText(10, "Ten", false) == QStringLiteral("10 Ten")); // no access key from 10 on
	CHECK(yavcu::ProfileEntryText(11, "Eleven", true) == QStringLiteral("11 Eleven *"));
	CHECK(yavcu::ProfileEntryText(3, "R&D", false) == QStringLiteral("&3 R&&D")); // a '&' of the name is shown
	CHECK(yavcu::ProfileEntryObjectName(1) == QStringLiteral("profile1"));
	CHECK(yavcu::ProfileEntryObjectName(12) == QStringLiteral("profile12"));
	CHECK(yavcu::NoProfilesText() == QStringLiteral("No profiles"));
	CHECK(yavcu::ProfileSaveText() == QStringLiteral("&Save"));
	CHECK(yavcu::ProfileSaveAsText() == QStringLiteral("Save &As..."));
	CHECK(yavcu::ProfileRenameText() == QStringLiteral("&Rename..."));
	CHECK(yavcu::ProfileDeleteText() == QStringLiteral("&Delete..."));
}

TEST(profiles_window_title)
{
	CHECK(yavcu::ProfileWindowTitle(QString(), false) == QStringLiteral("Yet Another Video Capture Utility"));
	CHECK(yavcu::ProfileWindowTitle(QString(), true) == QStringLiteral("Yet Another Video Capture Utility"));
	CHECK(yavcu::ProfileWindowTitle("PS5", false) == QStringLiteral("Yet Another Video Capture Utility - PS5"));
	CHECK(yavcu::ProfileWindowTitle("PS5", true) == QStringLiteral("Yet Another Video Capture Utility - PS5 *"));
}

TEST(profiles_dialog_question_and_notice_texts)
{
	CHECK(yavcu::ProfileSaveAsTitle() == QStringLiteral("Save Profile As"));
	CHECK(yavcu::ProfileRenameTitle() == QStringLiteral("Rename Profile"));
	CHECK(yavcu::ProfileNameLabel() == QStringLiteral("Profile &name:"));
	CHECK(yavcu::ProfileQuestionTitle() == QStringLiteral("Profile"));
	CHECK(yavcu::ProfileChangesQuestion("PS5") == QStringLiteral("Save the changes to profile PS5?"));
	CHECK(yavcu::ProfileDeleteTitle() == QStringLiteral("Delete Profile"));
	CHECK(yavcu::ProfileDeleteQuestion("PS5") ==
	      QStringLiteral("Delete the profile PS5? Its saved settings and filters are removed."));
	CHECK(yavcu::ProfileLoadFailedNotice("PS5", "its yavcu.ini could not be read") ==
	      QStringLiteral("The profile PS5 could not be loaded: its yavcu.ini could not be read."));
	CHECK(yavcu::ProfileSaveFailedNotice("PS5", "its folder could not be written") ==
	      QStringLiteral("The profile PS5 could not be saved: its folder could not be written."));
	CHECK(yavcu::ProfileRenameFailedNotice("PS5", "PS5 Pro") == QStringLiteral("The profile PS5 could not be renamed to PS5 Pro."));
	CHECK(yavcu::ProfileDeleteFailedNotice("PS5") == QStringLiteral("The profile PS5 could not be deleted."));
	CHECK(yavcu::ProfileRestartFailedText("PS5") ==
	      QStringLiteral("The program could not be started again. Start it again yourself to use the profile PS5."));
	CHECK(yavcu::ProfileSavedMessage("PS5") == QStringLiteral("Profile PS5 saved"));
	CHECK(yavcu::ProfileRenamedMessage("PS5 Pro") == QStringLiteral("Profile renamed to PS5 Pro"));
	CHECK(yavcu::ProfileDeletedMessage("PS5") == QStringLiteral("Profile PS5 deleted"));
	CHECK(yavcu::ProfileNoSavingReason() == QStringLiteral("the settings cannot be saved in this run"));
	CHECK(yavcu::ProfileNoFiltersReason() == QStringLiteral("the filters cannot be saved in this run"));
	CHECK(yavcu::ProfileWriteFailedReason() == QStringLiteral("the program's settings or filters could not be written"));
}
```

  Build only: fails (no header).
- [ ] **Step 3: The settings as text.** `settings.h`, in `Settings` after `reshade_last_folder`:

```cpp
	// File > Profile (plan 25, core/profiles.h): the profile in use, the name of a folder in <settings folder>\profiles; empty: none.
	// A name whose folder has no yavcu.ini is no profile in use (the window clears it).
	QString profile;
```

  and after `SaveSettings`:

```cpp
// What SaveSettings writes (UTF-8), and the settings LoadSettings reads from such a text: each line that cannot be used is
// described in *warnings (when given) and its setting keeps the default. Profiles (plan 25) work on this text.
QByteArray SettingsText(const Settings &settings);
Settings SettingsFromText(const QByteArray &text, QStringList *warnings = nullptr);
```

  `settings.cpp`: `ToIni` becomes `QByteArray SettingsText(const Settings &s)` (no longer `static`), its header comment gains, after the `[reshade]` line: `"; [profiles] current: the profile in use (File > Profile), the name of a folder in the profiles folder beside this file; empty: none. A profile holds every key but this PC's own: the window positions, the *_notice_shown keys, [preview] initialized, [plugins] off and crashed, [filters] crashed, [reshade] last_folder and [profiles].\n"`, and after the `reshade` section: `section("profiles"); put("current", s.profile);`. `FromIni` gains, after the `reshade_last_folder` line: `s.profile = r.text(QStringLiteral("profiles.current"), s.profile); // plan 25: any text; the window checks that the folder exists`. New:

```cpp
Settings SettingsFromText(const QByteArray &text, QStringList *warnings)
{
	QStringList local;
	QStringList *collected = warnings ? warnings : &local;
	return FromIni(ParseIni(text, collected), collected);
}
```

  `LoadSettings` ends with `*out = SettingsFromText(bytes, collected); return LoadResult::Loaded;` (its `local` list stays for the `collected` pointer), `SaveSettings` writes `SettingsText(settings)`. `ParseIni`, `Reader` and `FromIni` move above `SettingsFromText` if needed; nothing else changes.
- [ ] **Step 4: The profile rules.** `src/core/profiles.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// File > Profile (plan 25): named sets of the settings and filters. The PC's own keys, a profile's text and the merge at loading
// (on the settings' text, SettingsText), the comparisons that find unsaved changes, the name rules, and every text of the
// submenu, its dialog, its questions and its notices. The folders are read and written by core/profile_files.h.
#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include "core/settings.h"

namespace yavcu {

// The PC's own keys (the spec's list): the window positions, every *_notice_shown key, [preview] initialized, the crash records,
// [plugins] off, [reshade] last_folder and the [profiles] section. Never written to a profile, never replaced by loading one;
// every other key, also one added later, is the profile's. Section and key compared without case.
bool IsPcKey(const QString &section, const QString &key);
// The settings text without the PC's keys: the header comment as it is, then each section that keeps a key, as "\n[section]\n"
// and its kept key lines in their order. Comments and empty lines inside the sections are left out.
QByteArray ProfileText(const QByteArray &settings_text);
// The working text's header, the profile text's keys that are not the PC's, then the working text's PC keys, each in its
// section. A profile key the profile's text lacks is left out, so it reads as its default. Read it with SettingsFromText.
QByteArray MergeProfile(const QByteArray &working_text, const QByteArray &profile_text);
// Two filters.json texts hold the same filters: equal as JSON values (key order and spacing do not count; the order of the
// filters does). An empty text counts as {"filters": []}; a text that is not JSON equals only the same text.
bool SameFilters(const QByteArray &a, const QByteArray &b);
// Unsaved changes: the working state differs from a profile's files. The profile's keys are compared as text after the settings'
// own writing (plan decision 4), the filters by SameFilters.
bool ProfileDiffers(const Settings &working, const QByteArray &working_filters, const QByteArray &profile_settings,
		    const QByteArray &profile_filters);
// Empty for a good name, else the reason shown under the field, in the spec's order of the rules. existing: the names it must not
// match, capitals not counted.
QString CheckProfileName(const QString &name, const QStringList &existing);
// The name a typed text gives: its leading spaces and tabs taken off (plan decision 6).
QString ProfileNameFromText(const QString &typed);
// Sorted by name, capitals not counted; the same names but for capitals by their exact text.
QStringList SortProfileNames(QStringList names);

// The answer to "Save the changes to profile <name>?". DontSave is also what a caller gets when nothing had to be asked.
enum class ProfileAnswer { Save, DontSave, Cancel };

QString ProfileMenuText();   // "&Profile"
QString ProfileStatusTip();
// "&1 <name>" to "&9 <name>", then "<number> <name>"; " *" after an unsaved one; a '&' of the name doubled.
QString ProfileEntryText(int number, const QString &name, bool unsaved);
QString ProfileEntryObjectName(int number); // "profile<number>"
QString NoProfilesText();
QString ProfileSaveText();
QString ProfileSaveAsText();
QString ProfileRenameText();
QString ProfileDeleteText();
// "Yet Another Video Capture Utility - <name>" with " *" when unsaved; without a name the program's name alone.
QString ProfileWindowTitle(const QString &name, bool unsaved);
QString ProfileSaveAsTitle();
QString ProfileRenameTitle();
QString ProfileNameLabel();
QString ProfileQuestionTitle(); // also the notices' title
QString ProfileChangesQuestion(const QString &name);
QString ProfileDeleteTitle();
QString ProfileDeleteQuestion(const QString &name);
QString ProfileLoadFailedNotice(const QString &name, const QString &reason);
// Plan decision 11's texts.
QString ProfileSaveFailedNotice(const QString &name, const QString &reason);
QString ProfileRenameFailedNotice(const QString &from, const QString &to);
QString ProfileDeleteFailedNotice(const QString &name);
QString ProfileRestartFailedText(const QString &name);
QString ProfileSavedMessage(const QString &name);
QString ProfileRenamedMessage(const QString &name);
QString ProfileDeletedMessage(const QString &name);
QString ProfileNoSavingReason();
QString ProfileNoFiltersReason();
QString ProfileWriteFailedReason();

} // namespace yavcu
```

  `src/core/profiles.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/profiles.h"
#include <QJsonDocument>
#include <QJsonParseError>
#include <QList>
#include <algorithm>

namespace yavcu {
namespace {

struct KeyLine {
	QString section; // lower case, as the settings' reader keeps it
	QString key;     // lower case
	QString line;    // the trimmed "key=value" line
};

// The lines before the first section header (the header comment, kept as they are) and the key lines with their sections, read
// as the settings' reader reads them: trimmed, "[name]" a section ("?" for a header without ']'), "key=value" a key; comments,
// empty lines and other lines inside the sections are left out.
void SplitIni(const QByteArray &text, QStringList *header, QList<KeyLine> *keys)
{
	QString all = QString::fromUtf8(text);
	if (all.startsWith(QChar(0xFEFF)))
		all.remove(0, 1);
	QString section;
	bool in_header = true;
	for (const QString &raw : all.split(QLatin1Char('\n'))) {
		const QString line = raw.trimmed();
		if (line.startsWith(QLatin1Char('['))) {
			in_header = false;
			section = line.endsWith(QLatin1Char(']')) ? line.mid(1, line.size() - 2).trimmed().toLower() : QStringLiteral("?");
			continue;
		}
		if (in_header) {
			header->append(raw);
			continue;
		}
		if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('#')))
			continue;
		const qsizetype equals = line.indexOf(QLatin1Char('='));
		if (equals <= 0)
			continue;
		keys->append({section, line.left(equals).trimmed().toLower(), line});
	}
}

// The header, then the key lines, a "\n[section]\n" before each run of one section.
QByteArray JoinIni(const QStringList &header, const QList<KeyLine> &keys)
{
	QString out = header.join(QLatin1Char('\n'));
	if (!out.isEmpty() && !out.endsWith(QLatin1Char('\n')))
		out += QLatin1Char('\n');
	QString section;
	bool first = true;
	for (const KeyLine &k : keys) {
		if (first || k.section != section) {
			out += QStringLiteral("\n[%1]\n").arg(k.section);
			section = k.section;
			first = false;
		}
		out += k.line + QLatin1Char('\n');
	}
	return out.toUtf8();
}

QString MenuEscaped(QString name)
{
	return name.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

} // namespace

bool IsPcKey(const QString &section, const QString &key)
{
	const QString s = section.trimmed().toLower();
	const QString k = key.trimmed().toLower();
	if (s == QLatin1String("profiles") || k.endsWith(QLatin1String("_notice_shown")))
		return true;
	static const QStringList pc = {
		QStringLiteral("view.window_geometry"),       QStringLiteral("preview.window_geometry"),
		QStringLiteral("filters.video_window_geometry"), QStringLiteral("filters.audio_window_geometry"),
		QStringLiteral("preview.initialized"),        QStringLiteral("plugins.crashed"),
		QStringLiteral("filters.crashed"),            QStringLiteral("plugins.off"),
		QStringLiteral("reshade.last_folder"),
	};
	return pc.contains(s + QLatin1Char('.') + k);
}

QByteArray ProfileText(const QByteArray &settings_text)
{
	QStringList header;
	QList<KeyLine> keys;
	SplitIni(settings_text, &header, &keys);
	QList<KeyLine> kept;
	for (const KeyLine &k : keys)
		if (!IsPcKey(k.section, k.key))
			kept.append(k);
	return JoinIni(header, kept);
}

QByteArray MergeProfile(const QByteArray &working_text, const QByteArray &profile_text)
{
	QStringList header, unused;
	QList<KeyLine> working, profile;
	SplitIni(working_text, &header, &working);
	SplitIni(profile_text, &unused, &profile);
	QList<KeyLine> merged;
	for (const KeyLine &k : profile)
		if (!IsPcKey(k.section, k.key))
			merged.append(k);
	for (const KeyLine &k : working)
		if (IsPcKey(k.section, k.key))
			merged.append(k);
	return JoinIni(header, merged);
}

bool SameFilters(const QByteArray &a, const QByteArray &b)
{
	auto parse = [](const QByteArray &text, bool *ok) {
		const QByteArray t = text.trimmed().isEmpty() ? QByteArray("{\"filters\": []}") : text;
		QJsonParseError error;
		const QJsonDocument doc = QJsonDocument::fromJson(t, &error);
		*ok = error.error == QJsonParseError::NoError;
		return doc;
	};
	bool a_ok = false, b_ok = false;
	const QJsonDocument da = parse(a, &a_ok);
	const QJsonDocument db = parse(b, &b_ok);
	if (!a_ok || !b_ok)
		return a == b;
	return da == db;
}

bool ProfileDiffers(const Settings &working, const QByteArray &working_filters, const QByteArray &profile_settings,
		    const QByteArray &profile_filters)
{
	const QByteArray now = SettingsText(SettingsFromText(SettingsText(working)));
	const QByteArray loaded = SettingsText(SettingsFromText(MergeProfile(now, profile_settings)));
	return now != loaded || !SameFilters(working_filters, profile_filters);
}

QString CheckProfileName(const QString &name, const QStringList &existing)
{
	if (name.trimmed().isEmpty())
		return QStringLiteral("Enter a name.");
	static const QString bad = QStringLiteral("\\/:*?\"<>|");
	for (const QChar c : name)
		if (c.unicode() < 0x20 || bad.contains(c))
			return QStringLiteral("A name cannot contain \\ / : * ? \" < > |.");
	static const QStringList reserved = {
		QStringLiteral("CON"),  QStringLiteral("PRN"),  QStringLiteral("AUX"),  QStringLiteral("NUL"),
		QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"), QStringLiteral("COM5"),
		QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"), QStringLiteral("COM9"),
		QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"), QStringLiteral("LPT4"), QStringLiteral("LPT5"),
		QStringLiteral("LPT6"), QStringLiteral("LPT7"), QStringLiteral("LPT8"), QStringLiteral("LPT9"),
	};
	// Windows keeps these names with any extension: the part before the first dot, its trailing spaces taken off.
	QString base = name.section(QLatin1Char('.'), 0, 0);
	while (base.endsWith(QLatin1Char(' ')))
		base.chop(1);
	if (reserved.contains(base.toUpper()))
		return QStringLiteral("%1 is a name Windows keeps for itself.").arg(name);
	if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')))
		return QStringLiteral("A name cannot end with a dot or a space.");
	for (const QString &other : existing)
		if (other.compare(name, Qt::CaseInsensitive) == 0)
			return QStringLiteral("A profile named %1 already exists.").arg(name);
	return QString();
}

QString ProfileNameFromText(const QString &typed)
{
	qsizetype first = 0;
	while (first < typed.size() && (typed[first] == QLatin1Char(' ') || typed[first] == QLatin1Char('\t')))
		++first;
	return typed.mid(first);
}

QStringList SortProfileNames(QStringList names)
{
	std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) {
		const int c = a.compare(b, Qt::CaseInsensitive);
		return c != 0 ? c < 0 : a < b;
	});
	return names;
}

QString ProfileMenuText() { return QStringLiteral("&Profile"); }
QString ProfileStatusTip()
{
	return QStringLiteral("Named sets of all the settings and filters. Loading a profile starts the program again.");
}
QString ProfileEntryText(int number, const QString &name, bool unsaved)
{
	return (number <= 9 ? QStringLiteral("&") : QString()) + QString::number(number) + QLatin1Char(' ') + MenuEscaped(name) +
	       (unsaved ? QStringLiteral(" *") : QString());
}
QString ProfileEntryObjectName(int number) { return QStringLiteral("profile%1").arg(number); }
QString NoProfilesText() { return QStringLiteral("No profiles"); }
QString ProfileSaveText() { return QStringLiteral("&Save"); }
QString ProfileSaveAsText() { return QStringLiteral("Save &As..."); }
QString ProfileRenameText() { return QStringLiteral("&Rename..."); }
QString ProfileDeleteText() { return QStringLiteral("&Delete..."); }
QString ProfileWindowTitle(const QString &name, bool unsaved)
{
	const QString program = QStringLiteral("Yet Another Video Capture Utility");
	if (name.isEmpty())
		return program;
	return program + QStringLiteral(" - ") + name + (unsaved ? QStringLiteral(" *") : QString());
}
QString ProfileSaveAsTitle() { return QStringLiteral("Save Profile As"); }
QString ProfileRenameTitle() { return QStringLiteral("Rename Profile"); }
QString ProfileNameLabel() { return QStringLiteral("Profile &name:"); }
QString ProfileQuestionTitle() { return QStringLiteral("Profile"); }
QString ProfileChangesQuestion(const QString &name) { return QStringLiteral("Save the changes to profile %1?").arg(name); }
QString ProfileDeleteTitle() { return QStringLiteral("Delete Profile"); }
QString ProfileDeleteQuestion(const QString &name)
{
	return QStringLiteral("Delete the profile %1? Its saved settings and filters are removed.").arg(name);
}
QString ProfileLoadFailedNotice(const QString &name, const QString &reason)
{
	return QStringLiteral("The profile %1 could not be loaded: %2.").arg(name, reason);
}
QString ProfileSaveFailedNotice(const QString &name, const QString &reason)
{
	return QStringLiteral("The profile %1 could not be saved: %2.").arg(name, reason);
}
QString ProfileRenameFailedNotice(const QString &from, const QString &to)
{
	return QStringLiteral("The profile %1 could not be renamed to %2.").arg(from, to);
}
QString ProfileDeleteFailedNotice(const QString &name) { return QStringLiteral("The profile %1 could not be deleted.").arg(name); }
QString ProfileRestartFailedText(const QString &name)
{
	return QStringLiteral("The program could not be started again. Start it again yourself to use the profile %1.").arg(name);
}
QString ProfileSavedMessage(const QString &name) { return QStringLiteral("Profile %1 saved").arg(name); }
QString ProfileRenamedMessage(const QString &name) { return QStringLiteral("Profile renamed to %1").arg(name); }
QString ProfileDeletedMessage(const QString &name) { return QStringLiteral("Profile %1 deleted").arg(name); }
QString ProfileNoSavingReason() { return QStringLiteral("the settings cannot be saved in this run"); }
QString ProfileNoFiltersReason() { return QStringLiteral("the filters cannot be saved in this run"); }
QString ProfileWriteFailedReason() { return QStringLiteral("the program's settings or filters could not be written"); }

} // namespace yavcu
```

  (clang-format may put the one-line functions on several lines; either is fine.)
- [ ] **Step 5:** `unit` passes (the new tests and every old one); full `.\build.bat` (every entry as before; known flaky lines noted). Put the unit tests' count and time in the report. **Commit**: "Plan 25 task 1: the settings as text and the profile rules".

---

### Task 2: The profiles' folders, and the running filters as text

**Files:** Create `src/core/profile_files.h`, `src/core/profile_files.cpp`, `tests/test_profile_files.cpp`. Modify `src/CMakeLists.txt` (the core list, after `core/profiles.h core/profiles.cpp`), `tests/CMakeLists.txt` (after `test_profiles.cpp`), `src/engine/filter_chain.h`, `src/engine/filter_chain.cpp`, `src/engine/engine.h`, `src/engine/engine.cpp`, `tests/engine_check.cpp`.

**Consumes:** `SortProfileNames` (Task 1); `SameFilters` (Task 1, in the engine check).
**Produces:** `QString ProfilesFolder(const QString &settings_folder)`, `QStringList ListProfiles(const QString &settings_folder)`, `struct ProfileFiles { QByteArray settings; QByteArray filters; }`, `bool ReadProfile(const QString &settings_folder, const QString &name, ProfileFiles *out, QString *reason)`, `bool WriteProfile(const QString &settings_folder, const QString &name, const QByteArray &settings_text, const QByteArray &filters_text, QString *reason)`, `bool RenameProfile(const QString &settings_folder, const QString &from, const QString &to)`, `bool DeleteProfile(const QString &settings_folder, const QString &name)`, `bool WriteFileAtomically(const QString &path, const QByteArray &bytes)`; `std::string FilterChain::text() const`, `std::string Engine::filtersText() const`.

- [ ] **Step 1: Failing unit tests.** `tests/test_profile_files.cpp` (its own copy of `test_settings.cpp`'s `WriteBytes`, `ReadBytes` and `ExclusiveHold` in an anonymous namespace, with `<windows.h>`):
  - `profile_files_list_only_folders_with_settings`: in a `QTemporaryDir` `dir`, `ListProfiles(dir.path())` is empty (no `profiles` folder); `ListProfiles(QString())` is empty; folders `profiles\switch`, `profiles\PS5`, `profiles\Atari` with a `yavcu.ini` each, `profiles\Empty` with only `filters.json`, and a file `profiles\Loose.ini`: `ListProfiles(dir.path()) == {"Atari", "PS5", "switch"}`; `ProfilesFolder(dir.path()) == QDir(dir.path()).filePath("profiles")`.
  - `profile_files_write_and_read`: `WriteProfile(dir.path(), "PS5", "[video]\ncrop_top=16\n", "{\"filters\": []}", &reason)` is true; `profiles\PS5\yavcu.ini` and `filters.json` hold exactly those bytes; `ReadProfile` gives them back (true, reason untouched); written again with other bytes, the files hold the new ones (no `.tmp`-like leftovers: the folder lists exactly `filters.json` and `yavcu.ini`).
  - `profile_files_a_profile_without_filters_has_none`: a folder with only `yavcu.ini`: `ReadProfile` true, `out.filters.isEmpty()`.
  - `profile_files_read_failures_give_their_reason`: `yavcu.ini` held by `ExclusiveHold`: false, `reason == "its yavcu.ini could not be read"`; `filters.json` held: false, `"its filters.json could not be read"`; `filters.json` holding `not json`, then `{"other": []}`, then `[1]`: false, `"its filters.json is not a list of filters"` each; a missing profile: false, `"its yavcu.ini could not be read"`.
  - `profile_files_write_failure_gives_its_reason`: a file (not a folder) named `profiles` in the settings folder: `WriteProfile` false, `reason == "its folder could not be written"`.
  - `profile_files_rename_and_delete`: `RenameProfile(dir, "PS5", "PS5 Pro")` true, `ListProfiles == {"PS5 Pro"}`; a change of capitals alone, `RenameProfile(dir, "PS5 Pro", "ps5 pro")` true and `ListProfiles == {"ps5 pro"}`; `RenameProfile` to a name that exists is false and changes nothing; `DeleteProfile(dir, "ps5 pro")` true, the folder is gone, `ListProfiles` empty; `DeleteProfile` of a missing profile is false.
  - `profile_files_write_atomically`: `WriteFileAtomically(path, "abc")` true and the file holds `abc`; into a folder that does not exist: false.
  Build only: fails.
- [ ] **Step 2: The folders.** `src/core/profile_files.h`:

```cpp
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
// False with *reason ("its yavcu.ini could not be read", "its filters.json could not be read", "its filters.json is not a list of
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
```

  `src/core/profile_files.cpp`:

```cpp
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
```

- [ ] **Step 3: The running filters as text.** `filter_chain.h`, after `save`: `// The text save would write (FilterFileText of the same entries). std::string text() const;`. `filter_chain.cpp`: the loop of `save` moves into a file-local `std::vector<std::string> SavedEntries(const FilterChain::Impl &d)` (above `save`, the same code over `d.video` and `d.audio`); `save` returns `WriteFilterFile(path, SavedEntries(*d));`, and `std::string FilterChain::text() const { return FilterFileText(SavedEntries(*d)); }`. `engine.h`, after `saveFilters`: `// Plan 25: the text saveFilters would write, without a file; {"filters": []} (as FilterFileText writes it) when not running. std::string filtersText() const;`, and `engine.cpp`: `return d->running ? d->filters.text() : FilterFileText({});` (with `#include "engine/filter_file.h"` if it is not there).
- [ ] **Step 4: The engine check's lines.** `tests/engine_check.cpp`, in the filter section, right after `Check(engine.saveFilters(path), "the filters are saved to a file");`: read the saved file's bytes (`std::ifstream(path, std::ios::binary)`, `std::istreambuf_iterator`) into `saved_text`, then `Check(yavcu::SameFilters(QByteArray::fromStdString(engine.filtersText()), QByteArray::fromStdString(saved_text)), "plan 25: the filters as text are the saved file's filters");`. After the check `"a save and load round trip gives the same lists and settings"`: `Check(yavcu::SameFilters(QByteArray::fromStdString(engine.filtersText()), QByteArray::fromStdString(saved_text)), "plan 25: after a load the filters as text are the loaded file's, so a loaded profile has no unsaved change");` (`#include "core/profiles.h"`, `<QByteArray>`, `<fstream>`, `<iterator>`). Build: passes once Step 3 is in.
- [ ] **Step 5:** `unit` and `engine` (the two new lines; every existing line as before; the sound line is the known one); full `.\build.bat`. **Commit**: "Plan 25 task 2: the profiles' folders and the filters as text".

---

### Task 3: File > Profile: the submenu, Save, Save As, Rename, Delete, the unsaved mark and the closing question

**Files:** Create `src/ui/main_window_profiles.cpp`, `src/ui/profile_name_dialog.h`, `src/ui/profile_name_dialog.cpp`, `src/app/ui_check_profiles.cpp`. Modify `src/ui/main_window.h`, `src/ui/main_window.cpp` (`saveNow`, `closeEvent`), `src/ui/main_window_menus.cpp` (`buildMenus`), `src/ui/main_window_notices.cpp` (`queueOlderNotices`, `showOlderNotice`), `src/app/viewer.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/app/ui_check_screenshots.cpp`, `src/CMakeLists.txt` (the app list: `ui/main_window_profiles.cpp` after `ui/main_window_audio.cpp`, `ui/profile_name_dialog.h ui/profile_name_dialog.cpp` after `ui/sync_offset_dialog.h ui/sync_offset_dialog.cpp`, `app/ui_check_profiles.cpp` after `app/ui_check_reshade.cpp`).

**Consumes:** Task 1's rules and texts, `SettingsText`, `Settings::profile`; Task 2's `ListProfiles`, `ReadProfile`, `WriteProfile`, `RenameProfile`, `DeleteProfile`, `Engine::filtersText`.
**Produces:** `MainWindow::setSettingsFolder(const QString &)`, `setProfileAnswerForCheck(yavcu::ProfileAnswer)`, `setProfileDeleteAnswerForCheck(bool)`, `profileQuestionsForCheck()`, `profileDialogForCheck()`, `profileUnsaved()`; the private `buildProfileMenu`, `rebuildProfileMenu`, `updateProfileState`, `postProfileAction`, `profileChangesAnswer`, `writeProfile`, `saveProfile`, `saveProfileAs`, `renameProfile`, `deleteProfile`, `openProfileNameDialog`, `noteProfileNotice`, `writeSettingsAndFilters`; `class ProfileNameDialog` (`name()`, `nameEdit()`, `reasonLabel()`, `okButton()`, `accept()`); `uicheck::CheckProfiles(yavcu::Engine &, const yavcu::Settings &, const QString &folder)`.

- [ ] **Step 1: Failing ui lines.** `src/app/ui_check_profiles.cpp` (SPDX header; a file comment: "The ui check's File > Profile section (plan 25). Its windows work in <the check's folder>\profiles-check only; a check's window answers the questions with the answers the check sets, its dialog is filled and closed by the check, and a load only counts the restart."), declared in `ui_check_sections.h` (`// File > Profile (plan 25), after the restored-window sections: its own windows in <folder>\profiles-check. Leaves no filter, no window and no profile folder outside that folder.`), called in `ui_check.cpp` right after `uicheck::CheckGpuRestored(engine, settings, temp.path());`. It prints its duration on its last line (`profiles section: %1 s`). Helpers in its anonymous namespace: `QAction *Find(const MainWindow &, const QString &object_name)`; `QMenu *FileMenu(MainWindow &)` (the menu bar's first menu); `QStringList ProfileEntries(const QMenu &)` (the texts of the entries before the submenu's first separator); `bool Fill(ProfileNameDialog *, const QString &text)` (sets the field's text and clicks `okButton()`; true when the dialog is still visible after `RunFor(50)`); `QByteArray Bytes(const QString &path)`. The folder `sub = <folder>\profiles-check` is made first. The window W1 is `Settings with = settings; with.window_geometry.clear();` with the PC values `with.framegen_vsync_notice_shown = true;`, `with.plugins.off = {"yavcu-check-off"};`, `with.filters.video_window_geometry = QByteArray("yavcu-check");`, made as `MainWindow w1(engine, with, QDir(sub).filePath("yavcu.ini"), sub, true, true); w1.setFiltersFile(QDir(sub).filePath("filters.json")); w1.setSettingsFolder(sub); w1.show(); RunFor(500);`. The lines (each `Check` with the text in quotes; values printed with `Line` where a figure helps):
  1. The place: `FileMenu(w1)`'s actions are exactly `captureSource`, `settings`, the `profileMenu` menu's `menuAction()`, a separator and `E&xit`; the submenu's title `&Profile`, its `statusTip()` the spec's; with no profiles its actions are `profileNone` (text `No profiles`, disabled), a separator, `profileSave`, `profileSaveAs`, `profileRename`, `profileDelete` with the spec's texts; Save and Save As enabled, Rename and Delete disabled; the title `Yet Another Video Capture Utility`. "File > Profile sits after Settings... with its texts, object names and status tip, and with no profile Rename and Delete are disabled".
  2. Save As with bad names (no profile, so no question): `profileSaveAs` triggered: `w1.profileDialogForCheck()` is not null, visible, not modal (`!isModal()`), titled `Save Profile As`, its field `profileName` empty, its label `Profile &name:` with the field as buddy (`findChildren<QLabel *>()` holds one whose `buddy()` is the field), the field's `accessibleName()` `Profile name`, and `okButton()` and a Cancel button: "the Save As dialog has its title, its labelled field (access key N, accessible name Profile name) and OK and Cancel". For each of `""`, `"a/b"`, `"a|b"`, `"con"`, `"com1.txt"`, `"PS5."`, `"PS5 "`: `Fill` keeps the dialog open, `reasonLabel()->text()` is `CheckProfileName(<the name>, {})`'s reason and visible, and the field's `accessibleDescription()` the same: one `Check` per name, "Save As with \"<name>\" stays open and gives the reason \"<reason>\" as the field's accessible description". Then `Fill(dialog, "PS5")` closes it (`RunFor(100)`, `profileDialogForCheck()` null): `sub\profiles\PS5\yavcu.ini` and `filters.json` exist; `profile1` is `&1 PS5`, ticked; `w1.settings().profile == "PS5"`; the title `Yet Another Video Capture Utility - PS5`; Rename and Delete enabled; the profile's yavcu.ini has none of the spec's PC keys (no key line whose key is `window_geometry`, `initialized`, `crashed`, `off`, `last_folder` or `video_window_geometry`/`audio_window_geometry`, or ends with `_notice_shown`; no `[profiles]`) and has `crop_top=`: "a good name saves the profile, ticks it and names it in the title, and its yavcu.ini holds none of the PC's keys".
  3. A clash and Cancel: `profileSaveAs` again: its field starts as `PS5`; `Fill(dialog, "ps5")` stays open with `A profile named ps5 already exists.`; the Cancel button clicked: the dialog closes, `ListProfiles(sub) == {"PS5"}`: "a name that differs only in capitals is refused, and Cancel saves nothing".
  4. The unsaved mark: `w1.applyCropForCheck({0, 16, 0, 0})`, `w1.saveNowForCheck()`: the title ends ` - PS5 *`, `profile1`'s text `&1 PS5 *`, `w1.profileUnsaved()`: "a settings change gives \" *\" in the entry and the title"; `profileSave` triggered: no question recorded, the title without ` *`, the profile's yavcu.ini has `crop_top=16`: "Save writes the profile in use and clears the mark"; a filter: `const uint64_t color = engine.addFilter(FilterKind::Video, "color_filter_v2"); w1.filtersChangedForCheck(); w1.saveNowForCheck();`: ` *` again: "a filter change gives the mark"; Save: the mark clears and the profile's filters.json holds `"Color Correction"`; a change and the File menu opened (`applyCropForCheck({0, 8, 0, 0})`, then at once `emit FileMenu(w1)->aboutToShow();`, no save in between): ` *`: "opening the File menu finds an unsaved change"; then `applyCropForCheck({0, 16, 0, 0})` and Save again (no mark).
  5. Save As with unsaved changes: `applyCropForCheck({0, 8, 0, 0})`, `setProfileAnswerForCheck(ProfileAnswer::Save)`, `profileSaveAs` triggered: `profileQuestionsForCheck()` ends with `Profile: Save the changes to profile PS5?`; PS5's yavcu.ini now has `crop_top=8`; the dialog opens with `PS5`; `Fill(dialog, "Switch")` closes it: `profile2` `&2 Switch` ticked, the title `... - Switch`, Switch's yavcu.ini equal to PS5's: "Save As with unsaved changes asks first, Save writes the profile in use, and the new profile gets the same state". Then Switch made different for the load later: `applyCropForCheck({0, 24, 0, 0})`, `engine.removeFilter(color)`, `filtersChangedForCheck()`, Save: Switch has `crop_top=24` and no filter. `setProfileAnswerForCheck(ProfileAnswer::Cancel)`.
  6. Rename: `profileRename` triggered: the dialog is titled `Rename Profile` and starts with `Switch`; `Fill(dialog, "PS5")` stays open with `A profile named PS5 already exists.`; `Fill(dialog, "Switch 2")` closes it: `sub\profiles\Switch` is gone, `sub\profiles\Switch 2\yavcu.ini` exists, `profile2` `&2 Switch 2` ticked, `settings().profile == "Switch 2"`, the title `... - Switch 2`: "Rename renames the folder and keeps the profile in use".
  7. Delete: Save As `Spare` (no unsaved change, no question): ticked; `profileDelete` with `setProfileDeleteAnswerForCheck(false)`: the question `Delete Profile: Delete the profile Spare? Its saved settings and filters are removed.` recorded, the folder kept: "Delete answered No keeps the profile"; with `true`: the folder is gone, no entry ticked, `settings().profile` empty, the title `Yet Another Video Capture Utility`, Rename and Delete disabled, the entries `&1 PS5` and `&2 Switch 2`: "Delete answered Yes removes the folder and leaves no profile in use". `setProfileDeleteAnswerForCheck(false)`. Then Save As `Spare` again (it is the profile in use for Task 4's lines), `w1.close()`, `RunFor(200)`: no new question (Spare has no unsaved change), `!w1.isVisible()`.
  8. The closing question: W2, `with.profile = "PS5"` (its working state is not PS5's: crop 0 against 8), made as W1 in `sub`: `profile1` ticked, the title `... - PS5 *` (unsaved at once): "a window started with a profile ticks it, and a state that is not the profile's is marked unsaved"; `setProfileAnswerForCheck(Cancel)`, `close()`, `RunFor(200)`: still visible, the question `Profile: Save the changes to profile PS5?` recorded: "the closing question answered Cancel keeps the window open"; `DontSave`, `close()`: closed, PS5's files byte for byte as before: "Don't Save closes and leaves the profile unchanged". W3 the same with `Save`: closed, PS5's yavcu.ini now has `crop_top=0`: "Save saves the profile and closes". W4 with `with.profile = "Gone"`: no entry ticked, `settings().profile` empty, the title `Yet Another Video Capture Utility`: "a profile named in the settings that no longer exists is no profile in use"; closed without a question.
  9. The end: every filter of `engine.filters(Video)` and `(Audio)` removed; nothing outside `sub` was written (the check's own `yavcu.ini` at `<folder>\yavcu.ini` still does not exist).
  `ui_check_screenshots.cpp`: the File line becomes `Check(file_actions.size() == 5 && file_actions[0]->objectName() == "captureSource" && file_actions[1] == settings_entry && file_actions[2]->menu() && file_actions[2]->menu()->objectName() == "profileMenu" && file_actions[3]->isSeparator() && file_actions[4]->text() == "E&xit", "File holds Capture Source..., Settings..., Profile, a separator and Exit")`; the unique-key line stays (P is new). Build: fails.
- [ ] **Step 2: The dialog.** `src/ui/profile_name_dialog.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QStringList>

class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;

// File > Profile > Save As... and Rename... (plan 25): one field, "Profile &name:", and OK and Cancel. OK with a bad name keeps the
// dialog open and shows the reason under the field, as the field's accessible description (core/profiles.h, CheckProfileName).
class ProfileNameDialog : public QDialog {
	Q_OBJECT
public:
	// existing: the names the new one must not match, capitals not counted.
	ProfileNameDialog(const QString &title, const QString &name, const QStringList &existing, QWidget *parent);
	QString name() const; // the typed text without its leading spaces (ProfileNameFromText)
	QLineEdit *nameEdit() const { return edit_; }
	QLabel *reasonLabel() const { return reason_; }
	QPushButton *okButton() const;
	void accept() override;

private:
	QStringList existing_;
	QLineEdit *edit_ = nullptr;
	QLabel *reason_ = nullptr;
	QDialogButtonBox *buttons_ = nullptr;
};
```

  `src/ui/profile_name_dialog.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/profile_name_dialog.h"
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include "core/profiles.h"

ProfileNameDialog::ProfileNameDialog(const QString &title, const QString &name, const QStringList &existing, QWidget *parent)
	: QDialog(parent), existing_(existing)
{
	setObjectName(QStringLiteral("profileNameDialog"));
	setWindowTitle(title);
	QVBoxLayout *layout = new QVBoxLayout(this);
	QLabel *label = new QLabel(yavcu::ProfileNameLabel(), this);
	edit_ = new QLineEdit(name, this);
	edit_->setObjectName(QStringLiteral("profileName"));
	edit_->setAccessibleName(tr("Profile name"));
	label->setBuddy(edit_); // Alt+N
	// The reason a name is refused: shown under the field and given to it as its accessible description.
	reason_ = new QLabel(this);
	reason_->setObjectName(QStringLiteral("profileNameReason"));
	reason_->setWordWrap(true);
	reason_->setVisible(false);
	buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(label);
	layout->addWidget(edit_);
	layout->addWidget(reason_);
	layout->addWidget(buttons_);
	edit_->selectAll();
	edit_->setFocus();
}

QString ProfileNameDialog::name() const
{
	return yavcu::ProfileNameFromText(edit_->text());
}

QPushButton *ProfileNameDialog::okButton() const
{
	return buttons_->button(QDialogButtonBox::Ok);
}

void ProfileNameDialog::accept()
{
	const QString reason = yavcu::CheckProfileName(name(), existing_);
	reason_->setText(reason);
	reason_->setVisible(!reason.isEmpty());
	edit_->setAccessibleDescription(reason);
	if (!reason.isEmpty()) {
		edit_->setFocus();
		edit_->selectAll();
		return;
	}
	QDialog::accept();
}
```

- [ ] **Step 3: The window's members.** `main_window.h`: `#include <functional>`, `#include "core/profiles.h"`, `class ProfileNameDialog;` beside the other forward declarations. Public, after `setFilterSettingsForCheck`:

```cpp
	// File > Profile (plan 25): the folder of yavcu.ini (the program's folder). The profiles are in its "profiles" folder; a window
	// without it has no profiles (the submenu shows No profiles and its four entries are disabled). RunViewer and the ui check's
	// profile section set it, before show().
	void setSettingsFolder(const QString &folder);
	// Checks (plan 25): the answer a check's window gives the unsaved-changes question (default Cancel) and the delete question
	// (default No); the questions it was asked ("<title>: <text>"); the open Save As or Rename dialog (null when none); whether the
	// profile in use has unsaved changes.
	void setProfileAnswerForCheck(yavcu::ProfileAnswer answer) { profile_answer_for_check_ = answer; }
	void setProfileDeleteAnswerForCheck(bool yes) { profile_delete_yes_for_check_ = yes; }
	QStringList profileQuestionsForCheck() const { return profile_questions_for_check_; }
	ProfileNameDialog *profileDialogForCheck() const;
	bool profileUnsaved() const { return profile_unsaved_; }
```

  Private, before the Preferred GPU block:

```cpp
	// File > Profile (plan 25, main_window_profiles.cpp).
	void buildProfileMenu(QMenu *file);
	void rebuildProfileMenu();  // the entries made again: on the File menu's aboutToShow and after a profile action
	void updateProfileState();  // the unsaved mark: the ticked entry's text and the title, in place
	void postProfileAction(std::function<void()> action); // plan decision 10
	// The unsaved-changes question when the profile in use has unsaved changes; DontSave when nothing had to be asked.
	yavcu::ProfileAnswer profileChangesAnswer();
	bool writeProfile(const QString &name); // the working state into the profile's folder; false with its notice
	void saveProfile();
	void saveProfileAs();
	void renameProfile();
	void deleteProfile();
	void openProfileNameDialog(const QString &title, const QString &name, const QStringList &existing,
				   std::function<void(const QString &)> on_ok);
	void noteProfileNotice(const QString &text); // a box titled Profile, posted like the other notices; recorded in a check
	bool writeSettingsAndFilters(); // the save itself (saveNow writes, then updates the profile's state)
	QString settings_folder_;           // empty: no profiles
	QMenu *profile_menu_ = nullptr;
	QActionGroup *profile_group_ = nullptr;
	QAction *profile_separator_ = nullptr;
	QAction *profile_save_ = nullptr;
	QAction *profile_save_as_ = nullptr;
	QAction *profile_rename_ = nullptr;
	QAction *profile_delete_ = nullptr;
	QList<QAction *> profile_entries_;  // the entries before the separator ("No profiles" or one per profile)
	bool profile_unsaved_ = false;
	QPointer<ProfileNameDialog> profile_dialog_;
	yavcu::ProfileAnswer profile_answer_for_check_ = yavcu::ProfileAnswer::Cancel;
	bool profile_delete_yes_for_check_ = false;
	QStringList profile_questions_for_check_;
	QStringList profile_notices_pending_; // the profile notices that wait for a moment when a box may open
```

- [ ] **Step 4: The submenu and the actions.** `main_window_menus.cpp`, `buildMenus`, after the `settings_action`'s `connect` and before `file->addSeparator();`: `buildProfileMenu(file); // plan 25: File > Profile, before the separator above Exit`. `src/ui/main_window_profiles.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: File > Profile (plan 25): named sets of the settings and filters in <settings folder>\profiles\<name>.
#include "ui/main_window.h"
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include "core/profile_files.h"
#include "core/profiles.h"
#include "engine/engine.h"
#include "ui/profile_name_dialog.h"

using namespace yavcu;

void MainWindow::setSettingsFolder(const QString &folder)
{
	settings_folder_ = folder;
	// [profiles] current names the profile in use only when its folder holds a yavcu.ini (the spec); the name as it is listed.
	QString current;
	for (const QString &name : ListProfiles(folder))
		if (!settings_.profile.isEmpty() && name.compare(settings_.profile, Qt::CaseInsensitive) == 0)
			current = name;
	if (current != settings_.profile) {
		settings_.profile = current;
		scheduleSave();
	}
	rebuildProfileMenu();
	updateProfileState();
}

ProfileNameDialog *MainWindow::profileDialogForCheck() const
{
	return profile_dialog_.data();
}

void MainWindow::buildProfileMenu(QMenu *file)
{
	profile_menu_ = file->addMenu(ProfileMenuText());
	profile_menu_->setObjectName(QStringLiteral("profileMenu"));
	profile_menu_->setStatusTip(ProfileStatusTip());
	profile_menu_->menuAction()->setStatusTip(ProfileStatusTip());
	profile_group_ = new QActionGroup(profile_menu_);
	profile_group_->setExclusive(true);
	profile_separator_ = profile_menu_->addSeparator();
	auto add = [this](const QString &text, const char *name, void (MainWindow::*slot)()) {
		QAction *action = profile_menu_->addAction(text);
		action->setObjectName(QString::fromLatin1(name));
		connect(action, &QAction::triggered, this, [this, slot] { postProfileAction([this, slot] { (this->*slot)(); }); });
		return action;
	};
	profile_save_ = add(ProfileSaveText(), "profileSave", &MainWindow::saveProfile);
	profile_save_as_ = add(ProfileSaveAsText(), "profileSaveAs", &MainWindow::saveProfileAs);
	profile_rename_ = add(ProfileRenameText(), "profileRename", &MainWindow::renameProfile);
	profile_delete_ = add(ProfileDeleteText(), "profileDelete", &MainWindow::deleteProfile);
	// The spec: the unsaved check also runs on opening the File menu; the entries are made again then (the submenu is closed).
	connect(file, &QMenu::aboutToShow, this, [this] {
		rebuildProfileMenu();
		updateProfileState();
	});
	rebuildProfileMenu();
}

void MainWindow::rebuildProfileMenu()
{
	if (!profile_menu_)
		return;
	for (QAction *old : profile_entries_) {
		profile_group_->removeAction(old);
		profile_menu_->removeAction(old);
		old->setObjectName(QString()); // a check's findChild must not find it before it is deleted
		old->deleteLater();             // this may run inside the slot of one of them
	}
	profile_entries_.clear();
	const QStringList names = ListProfiles(settings_folder_);
	if (names.isEmpty()) {
		QAction *none = new QAction(NoProfilesText(), profile_menu_);
		none->setObjectName(QStringLiteral("profileNone"));
		none->setEnabled(false);
		profile_menu_->insertAction(profile_separator_, none);
		profile_entries_ << none;
	}
	for (int i = 0; i < names.size(); ++i) {
		const QString name = names[i];
		const bool current = name == settings_.profile;
		QAction *entry = new QAction(ProfileEntryText(i + 1, name, current && profile_unsaved_), profile_menu_);
		entry->setObjectName(ProfileEntryObjectName(i + 1));
		entry->setCheckable(true);
		entry->setChecked(current);
		entry->setData(i + 1);
		entry->setProperty("profileName", name);
		profile_group_->addAction(entry);
		profile_menu_->insertAction(profile_separator_, entry);
		connect(entry, &QAction::triggered, this, [this, name] { postProfileAction([this, name] { chooseProfile(name); }); });
		profile_entries_ << entry;
	}
	const bool folder = !settings_folder_.isEmpty();
	const bool in_use = folder && !settings_.profile.isEmpty();
	profile_save_->setEnabled(folder);
	profile_save_as_->setEnabled(folder);
	profile_rename_->setEnabled(in_use);
	profile_delete_->setEnabled(in_use);
}

void MainWindow::updateProfileState()
{
	const QString in_use = settings_folder_.isEmpty() ? QString() : settings_.profile;
	bool unsaved = false;
	if (!in_use.isEmpty()) {
		ProfileFiles files;
		QString reason;
		unsaved = !ReadProfile(settings_folder_, in_use, &files, &reason) ||
			  ProfileDiffers(settings_, QByteArray::fromStdString(engine_.filtersText()), files.settings, files.filters);
	}
	profile_unsaved_ = unsaved;
	setWindowTitle(ProfileWindowTitle(in_use, unsaved));
	for (QAction *entry : profile_entries_)
		if (entry->isCheckable())
			entry->setText(ProfileEntryText(entry->data().toInt(), entry->property("profileName").toString(),
							entry->isChecked() && unsaved));
}

void MainWindow::postProfileAction(std::function<void()> action)
{
	if (checks_only_) {
		action(); // a check's window opens no box: the questions are answered at once
		return;
	}
	// Posted: a menu action's slot must not start a box's event loop.
	QTimer::singleShot(0, this, [this, action] {
		if (!closing_)
			action();
	});
}

ProfileAnswer MainWindow::profileChangesAnswer()
{
	updateProfileState();
	if (settings_folder_.isEmpty() || settings_.profile.isEmpty() || !profile_unsaved_)
		return ProfileAnswer::DontSave;
	const QString title = ProfileQuestionTitle();
	const QString text = ProfileChangesQuestion(settings_.profile);
	if (checks_only_) {
		profile_questions_for_check_ << QStringLiteral("%1: %2").arg(title, text);
		return profile_answer_for_check_;
	}
	QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
	box.button(QMessageBox::Save)->setText(tr("&Save"));
	box.button(QMessageBox::Discard)->setText(tr("Do&n't Save")); // Qt's own text is "Discard" on Windows
	box.button(QMessageBox::Cancel)->setText(tr("&Cancel"));
	box.setDefaultButton(QMessageBox::Save);
	box.setEscapeButton(QMessageBox::Cancel);
	const int answer = box.exec();
	return answer == QMessageBox::Save ? ProfileAnswer::Save
	       : answer == QMessageBox::Discard ? ProfileAnswer::DontSave
						: ProfileAnswer::Cancel;
}

bool MainWindow::writeProfile(const QString &name)
{
	QString reason;
	if (!WriteProfile(settings_folder_, name, ProfileText(SettingsText(settings_)),
			  QByteArray::fromStdString(engine_.filtersText()), &reason)) {
		noteProfileNotice(ProfileSaveFailedNotice(name, reason));
		return false;
	}
	return true;
}

void MainWindow::saveProfile()
{
	if (settings_folder_.isEmpty())
		return;
	if (settings_.profile.isEmpty()) {
		saveProfileAs(); // the spec: with no profile in use, Save works as Save As
		return;
	}
	if (writeProfile(settings_.profile))
		feedback(ProfileSavedMessage(settings_.profile));
	updateProfileState();
}

void MainWindow::saveProfileAs()
{
	if (settings_folder_.isEmpty())
		return;
	const ProfileAnswer answer = profileChangesAnswer();
	if (answer == ProfileAnswer::Cancel || (answer == ProfileAnswer::Save && !writeProfile(settings_.profile)))
		return;
	openProfileNameDialog(ProfileSaveAsTitle(), settings_.profile, ListProfiles(settings_folder_), [this](const QString &name) {
		if (!writeProfile(name))
			return;
		settings_.profile = name;
		scheduleSave(); // [profiles] current
		rebuildProfileMenu();
		updateProfileState();
		feedback(ProfileSavedMessage(name));
	});
}

void MainWindow::renameProfile()
{
	const QString from = settings_.profile;
	if (settings_folder_.isEmpty() || from.isEmpty())
		return;
	QStringList others = ListProfiles(settings_folder_);
	others.removeAll(from); // plan decision 6: a change of capitals alone is a rename
	openProfileNameDialog(ProfileRenameTitle(), from, others, [this, from](const QString &to) {
		if (to == from)
			return;
		if (!RenameProfile(settings_folder_, from, to)) {
			noteProfileNotice(ProfileRenameFailedNotice(from, to));
			return;
		}
		settings_.profile = to;
		scheduleSave();
		rebuildProfileMenu();
		updateProfileState();
		feedback(ProfileRenamedMessage(to));
	});
}

void MainWindow::deleteProfile()
{
	const QString name = settings_.profile;
	if (settings_folder_.isEmpty() || name.isEmpty())
		return;
	const QString title = ProfileDeleteTitle();
	const QString text = ProfileDeleteQuestion(name);
	bool yes = false;
	if (checks_only_) {
		profile_questions_for_check_ << QStringLiteral("%1: %2").arg(title, text);
		yes = profile_delete_yes_for_check_;
	} else {
		yes = QMessageBox::question(this, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
	}
	if (!yes)
		return;
	if (!DeleteProfile(settings_folder_, name)) {
		noteProfileNotice(ProfileDeleteFailedNotice(name));
		return;
	}
	settings_.profile.clear(); // the working state stays as it is
	scheduleSave();
	rebuildProfileMenu();
	updateProfileState();
	feedback(ProfileDeletedMessage(name));
}

void MainWindow::openProfileNameDialog(const QString &title, const QString &name, const QStringList &existing,
				       std::function<void(const QString &)> on_ok)
{
	if (profile_dialog_)
		profile_dialog_->close();
	ProfileNameDialog *dialog = new ProfileNameDialog(title, name, existing, this);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	profile_dialog_ = dialog;
	connect(dialog, &QDialog::accepted, this, [dialog, on_ok] { on_ok(dialog->name()); });
	if (checks_only_) {
		// Not modal and never activated: the check fills it and presses OK or Cancel itself.
		dialog->setAttribute(Qt::WA_ShowWithoutActivating);
		dialog->show();
		return;
	}
	dialog->open(); // window-modal; the keyboard focus is in the name field
}

void MainWindow::noteProfileNotice(const QString &text)
{
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	profile_notices_pending_ << text;
	queueOlderNotices();
}
```

  The `chooseProfile` slot is declared and stubbed in this task (`void chooseProfile(const QString &name);` in the private profile block; in `main_window_profiles.cpp` a body that only calls `rebuildProfileMenu();`, replaced in Task 4). `main_window_notices.cpp`: `queueOlderNotices`' condition gains `&& profile_notices_pending_.isEmpty()` beside `filter_notices_pending_.isEmpty()`; `showOlderNotice` gains, after the filter notices' branch: `else if (!profile_notices_pending_.isEmpty()) { QMessageBox::warning(this, ProfileQuestionTitle(), profile_notices_pending_.takeFirst()); }` (`#include "core/profiles.h"`).
- [ ] **Step 5: Saving and closing.** `main_window.cpp`: the body of `saveNow` becomes `bool MainWindow::writeSettingsAndFilters()` unchanged, and:

```cpp
bool MainWindow::saveNow()
{
	const bool saved = writeSettingsAndFilters();
	updateProfileState(); // plan 25: the unsaved mark after each settings and filters save
	return saved;
}
```

  `closeEvent`, at its top, before `closing_ = true;`:

```cpp
	// Plan 25: the unsaved changes of the profile in use are asked about before anything closes. Not when Windows ends the session
	// (the working state is saved as before). Cancel keeps the window open, and a Preferred GPU restart that asked for the close
	// is cancelled with it.
	if (!closing_ && !session_ending_) {
		const ProfileAnswer answer = profileChangesAnswer();
		if (answer == ProfileAnswer::Cancel || (answer == ProfileAnswer::Save && !writeProfile(settings_.profile))) {
			restart_requested_ = false;
			event->ignore();
			return;
		}
	}
```

  (`#include "core/profiles.h"` and `"ui/profile_name_dialog.h"`; `if (profile_dialog_) profile_dialog_->close();` after `closeFilterWindows();`.) `viewer.cpp`, after `window.setFiltersFile(...)` and before `window.show()`: `window.setSettingsFolder(settings_folder.path()); // plan 25: the profiles beside yavcu.ini`.
- [ ] **Step 6:** `ui` (the new section and every existing line; known flaky lines noted), `unit`; full `.\build.bat`. Put the section's duration, the ui check's total and every new line's result in the report. **Commit**: "Plan 25 task 3: File > Profile, Save, Save As, Rename, Delete and the closing question".

---

### Task 4: Loading a profile and the restart

**Files:** Modify `src/ui/main_window.h`, `src/ui/main_window.cpp` (`writeSettingsAndFilters`, `closeEvent`), `src/ui/main_window_profiles.cpp` (`chooseProfile`), `src/app/viewer.h`, `src/app/viewer.cpp`, `src/app/main.cpp`, `src/app/ui_check_profiles.cpp`.

**Consumes:** Task 1's `MergeProfile`, `SettingsFromText`, `SettingsText`, `ProfileLoadFailedNotice`, `ProfileRestartFailedText`, the reasons; Task 2's `ReadProfile`, `WriteFileAtomically`; Task 3's window members; plan 23's `restart_requested_`, `restart_requests_for_check_`, `RunViewer(..., bool *restart)`.
**Produces:** `MainWindow::chooseProfile(const QString &)` (the real body), `QString MainWindow::restartFailureText() const`, the members `bool profile_loaded_ = false;` and `QString restart_failure_text_;`; `int RunViewer(QApplication &, const ViewerOptions &, ViewerReport *, bool *restart = nullptr, QString *restart_failure_text = nullptr)`.

- [ ] **Step 1: Failing ui lines** (`CheckProfiles`, in W1 after Task 3's step 7 Save As `Spare` and before `w1.close()`; the close then asks nothing and writes nothing):
  1. A profile that cannot be loaded: `sub\profiles\Broken\yavcu.ini` (`[video]\ncrop_top=4\n`) and `filters.json` (`not json`) written by the check, `emit FileMenu(w1)->aboutToShow();` (the entries made again: `&1 Broken`, `&2 PS5`, `&3 Spare`, `&4 Switch 2`), the `Broken` entry triggered: `noticesForCheck()` ends with `The profile Broken could not be loaded: its filters.json is not a list of filters.`, no question asked, `restartRequestsForCheck() == 0`, `sub\yavcu.ini` does not exist, `sub\filters.json` unchanged, `Spare` ticked again: "a profile whose files cannot be read gives its notice and changes nothing". `sub\profiles\Broken` removed by the check.
  2. Unsaved changes answered Cancel: `applyCropForCheck({0, 4, 0, 0})`, `saveNowForCheck()` (Spare unsaved), `setProfileAnswerForCheck(Cancel)`, the `Switch 2` entry triggered: the question `Profile: Save the changes to profile Spare?` recorded, `restartRequestsForCheck() == 0`, `sub\yavcu.ini` does not exist, Spare still ticked: "loading with unsaved changes answered Cancel changes nothing".
  3. The Switch profile edited by hand to hold PC lines: the check appends `\n[view]\nwindow_geometry=AAAA\n[plugins]\noff=other\n[framegen]\nvsync_notice_shown=false\n[reshade]\nlast_folder=Q:\\elsewhere\n` to `sub\profiles\Switch 2\yavcu.ini`.
  4. Don't Save: `setProfileAnswerForCheck(DontSave)`, the `Switch 2` entry triggered: the question asked again; `restartRequestsForCheck() == 1`; the window still shown: "the load counts the restart and restarts nothing (the check-only switch)"; `sub\filters.json` byte for byte `sub\profiles\Switch 2\filters.json`: "the profile's filters.json is written over the program's"; `LoadSettings(sub\yavcu.ini)` gives `crop_top == 24`, `profile == "Switch 2"`: "the profile's settings are written and it is the profile in use"; and the PC's keys of W1: `window_geometry == w1.saveGeometry()` (not empty), `framegen_vsync_notice_shown == true`, `plugins.off == {"yavcu-check-off"}`, `filters.video_window_geometry == "yavcu-check"`, `reshade_last_folder == w1.settings().reshade_last_folder`: "the window positions and the other PC keys are kept". Spare's files unchanged (Don't Save).
  5. Nothing more is written (a test-pattern window writes filters.json, so the filters show it): `const uint64_t extra = engine.addFilter(FilterKind::Video, "color_filter_v2"); w1.filtersChangedForCheck(); w1.saveNowForCheck();`: `sub\filters.json` and `sub\yavcu.ini` byte for byte as after step 4: "after a load the window writes nothing more"; `engine.removeFilter(extra)`; `w1.close()`: no new question, closed, both files still unchanged.
  Build: fails.
- [ ] **Step 2: Loading.** `main_window.h`, private profile block: `bool profile_loaded_ = false; // a profile was loaded: the files are its own until the program starts again` and `QString restart_failure_text_;`; public after `restartRequested`: `// Plan 25: the box main shows when the program cannot start itself again after a profile was loaded; empty: Preferred GPU's. QString restartFailureText() const { return restart_failure_text_; }`. `main_window_profiles.cpp` (`#include <QDir>`, `"engine/filter_file.h"`, `"ui/filters_window.h"`, `"ui/preview_window.h"`), replacing Task 3's stub:

```cpp
// A profile's entry that is not ticked (plan decision 7): its files first, then the unsaved-changes question, then its filters.json
// and settings over the program's, and the program starts again.
void MainWindow::chooseProfile(const QString &name)
{
	if (name == settings_.profile) {
		rebuildProfileMenu(); // the tick stays
		return;
	}
	ProfileFiles files;
	QString reason;
	if (!ReadProfile(settings_folder_, name, &files, &reason)) {
		noteProfileNotice(ProfileLoadFailedNotice(name, reason));
		rebuildProfileMenu();
		return;
	}
	if (settings_path_.isEmpty() || filters_path_.isEmpty()) {
		noteProfileNotice(ProfileLoadFailedNotice(name, settings_path_.isEmpty() ? ProfileNoSavingReason() : ProfileNoFiltersReason()));
		rebuildProfileMenu();
		return;
	}
	const ProfileAnswer answer = profileChangesAnswer();
	if (answer == ProfileAnswer::Cancel || (answer == ProfileAnswer::Save && !writeProfile(settings_.profile))) {
		rebuildProfileMenu();
		return;
	}
	// The PC's own state as it is now: the windows' places go into the settings first.
	if (preview_)
		preview_->storeWindowForSession();
	for (FiltersWindow *filters : {video_filters_.data(), audio_filters_.data()})
		if (filters)
			filters->storeGeometry();
	Settings working = settings_;
	working.window_geometry = fullscreen_state_.geometryToSave(*this);
	Settings loaded = SettingsFromText(MergeProfile(SettingsText(working), files.settings));
	loaded.profile = name;
	const QByteArray filters = files.filters.isEmpty() ? QByteArray::fromStdString(FilterFileText({})) : files.filters;
	if (!WriteFileAtomically(filters_path_, filters) || !SaveSettings(settings_path_, loaded)) {
		filters_dirty_ = true; // the working filters go back into filters.json at the next save
		noteProfileNotice(ProfileLoadFailedNotice(name, ProfileWriteFailedReason()));
		rebuildProfileMenu();
		return;
	}
	// From here on the files are the profile's: saveNow and the close-time save write nothing, and no question is asked.
	profile_loaded_ = true;
	save_timer_.stop();
	if (checks_only_) {
		++restart_requests_for_check_; // a check never restarts or closes anything: it reads the files
		return;
	}
	restart_requested_ = true;
	restart_failure_text_ = ProfileRestartFailedText(name);
	close(); // main starts the program again once the engine has stopped and the instance lock is released (plan 23)
}
```

  `main_window.cpp`: `writeSettingsAndFilters` starts with `if (profile_loaded_) return false; // plan 25: the files are a loaded profile's`; `closeEvent`'s question condition becomes `if (!closing_ && !session_ending_ && !profile_loaded_)`.
- [ ] **Step 3: The restart.** `viewer.h`: `int RunViewer(QApplication &app, const ViewerOptions &options, ViewerReport *window_report, bool *restart = nullptr, QString *restart_failure_text = nullptr);` and its comment gains "*restart_failure_text, when not null, gets the box's text main shows when the restart fails (plan 25; empty: Preferred GPU's)". `viewer.cpp`: `if (restart_failure_text) restart_failure_text->clear();` at the top, and after `*restart = window.restartRequested();`: `if (restart_failure_text) *restart_failure_text = window.restartFailureText();`. `main.cpp`, the viewer branch: `QString restart_failure;` beside `bool restart = false;`, `code = RunViewer(app, options, nullptr, &restart, &restart_failure);`, and the box's text `restart_failure.isEmpty() ? QStringLiteral("The program could not be started again. Start it again yourself to use the preferred GPU.") : restart_failure` (the comment: "Plan 23: Video > Preferred GPU's Yes; plan 25: a profile loaded.").
- [ ] **Step 4:** `ui` (the new lines and every existing one), `unit`; full `.\build.bat`. **Commit**: "Plan 25 task 4: loading a profile and the restart".

---

### Task 5: A new ReShade filter starts at the program's shaders folder

**Files:** Modify `src/ui/main_window.h`, `src/ui/main_window_profiles.cpp` (`setSettingsFolder`), `src/ui/main_window_menus.cpp` (`filtersChanged`), `src/app/ui_check_profiles.cpp`.

**Consumes:** `SetReshadeLastFolder`, `ReshadeLastFolder`, `kReshadeFilterId` (plan 24); `Engine::filterSettingsJsonForCheck`; Task 3's `setSettingsFolder`.
**Produces:** the member `QString reshade_program_shaders_; // <settings folder>\shaders when it is the ReShade start folder (plan 25)`.

- [ ] **Step 1: Failing ui lines** (`CheckProfiles`, after Task 3's step 8 and before the end):
  1. W5 in `sub` with `with.reshade_last_folder` empty, after the check made `sub\shaders`: `QString::fromStdString(ReshadeLastFolder()) == QDir::toNativeSeparators(QDir(sub).filePath("shaders"))`; `const uint64_t id = engine.addFilter(FilterKind::Video, kReshadeFilterId)`: `id != 0` and its settings' `shaders_folder` (`QJsonDocument::fromJson(QByteArray::fromStdString(engine.filterSettingsJsonForCheck(id))).object().value("shaders_folder").toString()`) is that folder: "with <program folder>\shaders present and no last folder, a new ReShade filter starts there"; `w5.filtersChangedForCheck()`: `w5.settings().reshade_last_folder` is still empty: "the program's shaders folder is not written as the last folder"; the filter removed, W5 closed.
  2. W6 in `sub` with `with.reshade_last_folder = "Q:\\yavcu-check\\last"`: `ReshadeLastFolder()` is that text: "a last folder wins over the program's shaders folder"; closed.
  3. W7 in a folder without `shaders` (`<folder>\profiles-check-2`, made by the check) and no last folder: `ReshadeLastFolder()` is empty: "without the program's shaders folder a new ReShade filter has no folder, as before"; closed.
  4. `SetReshadeLastFolder(std::string())` at the section's end (as the ReShade section does), so no later window inherits the check's folder.
  Build: fails.
- [ ] **Step 2: The start folder.** `setSettingsFolder`, before `rebuildProfileMenu();` (`#include <QDir>`, `<QFileInfo>`, `"reshade/reshade_filter.h"`):

```cpp
	// Plan 24's follow-up (plan decision 13): with no folder used before, a new ReShade filter starts at <program folder>\shaders
	// when it exists. The constructor has given the last folder ([reshade] last_folder) already.
	reshade_program_shaders_.clear();
	const QString shaders = QDir(folder).filePath(QStringLiteral("shaders"));
	if (settings_.reshade_last_folder.isEmpty() && !folder.isEmpty() && QFileInfo(shaders).isDir()) {
		reshade_program_shaders_ = QDir::toNativeSeparators(shaders);
		SetReshadeLastFolder(reshade_program_shaders_.toStdString());
	}
```

  `filtersChanged`: the condition becomes `if (!last.isEmpty() && last != settings_.reshade_last_folder && last != reshade_program_shaders_)` with the comment line "The program's own shaders folder is the start folder again at the next start, so it is not written (plan 25)."
- [ ] **Step 3:** `ui` (the new lines; the ReShade section's lines as before), `unit`; full `.\build.bat`. **Commit**: "Plan 25 task 5: a new ReShade filter starts at the program's shaders folder".

---

### Task 6: HANDOFF

**Files:** Modify `HANDOFF.md`.

- [ ] **Step 1: HANDOFF** (Edit tool; then a `python -I` byte check of the changed lines: LF only, no stray byte):
  - The state lines at the top: plan 25 built on `plan-25-profiles`, not merged; and in plan 24's sentence, owner step 64 done: "the owner reported on 2026-11-27 that the ReShade shaders work, and put a copy of the shaders at `dist\bin\64bit\shaders` (git-ignored)".
  - Owner step 64 under "For the owner to check": marked done with the same words and date (its text kept; a line "Done 2026-11-27: the owner reported that the ReShade shaders work; a copy of the shaders is at `dist\bin\64bit\shaders` (git-ignored), which plan 25's start folder uses for a new ReShade filter when no folder was used before.").
  - A "Plan 25 (profiles)" paragraph before plan 24's: branch, spec, plan (decisions and constraints in `.superpowers\sdd\p25-constraints.md`), the commits; what the owner gets (File > Profile with its entries, texts and object names, the status tip; the title with ` *`; Save, Save As with the dialog, its label `Profile &name:` (Alt+N) and the five reasons read as the field's description; Rename, Delete with its question; the unsaved-changes question when switching, closing and choosing Save As, its buttons `&Save`, `Do&n't Save`, `&Cancel` (decision 11); loading writes the profile's settings, keeping the PC's own keys (the spec's list), and its filters, and restarts; `[profiles] current`; the folders; the ReShade start folder `<program folder>\shaders`, decision 13); how it works (decisions 2 to 10, 12: the settings as text, a profile's text and the merge, the unsaved check in memory against the files after each save and on opening the File menu, the load's order and the stop of every later write, the restart through plan 23's path, the posted menu slots and the dialog never modal in a check); the checks (unit: the PC keys, the merge, the names, `SameFilters`, `ProfileDiffers`, the texts, the folders; the engine check's two filter-text lines; the ui section with its duration); this plan's texts flagged for the owner (decision 11, the leading spaces of decision 6, a missing filters.json as no filters, decision 8, a Preferred GPU restart cancelled with the closing question, decision 9); the final build figures from the real run.
  - "For the owner to check", owner step 65 (the spec's words): "Profiles (plan 25): 1. Make two profiles, for example two consoles with different devices and filters. 2. Switch between them: the question, the restart, and each profile coming back right. 3. Check that the window position stays. 4. Check the screen reader's reading of the dialogs." with how: File > Profile (Alt+F, P); Save As (A), type a name, Enter; try a bad name (for example `con` or a name ending with a dot) and listen for the reason read as the field's description; change the capture device and a filter, Alt+F, P, A again for the second profile; switch with Alt+F, P, 1 or 2: the question `Save the changes to profile <name>?` (S, N or Escape), then the program starts again by itself with the other profile; check the window's place and the preview's, the filters (Video > Filters...), the device; Rename (R) and Delete (D, its question with No as the default). Listen for: the entries' numbers and names and the ` *`, the title read with the profile's name, the dialog's field label and description, the question's buttons. Report whether the program restarted by itself each time, what came back wrong, and whether the texts this plan added read well (decision 11).
  - "## Live runs of plan 25 (for the controller)": the live check does not use profiles, so the controller's part is the final `.\build.bat` log's `profiles section` lines and owner step 65; no live run is needed for this plan (nothing on the picture path changed).
  - Known limits (the spec's three and this plan's): (1) loading a profile always restarts the program, which takes a few seconds; (2) a profile's capture device that is missing at the start behaves as a missing device does today (the first-start choice may then mark the profile unsaved); (3) profiles are kept next to the program, like yavcu.ini, so copying the program's folder copies them; (4) a profile holds `[preview] open` and the preview's video settings (the spec's "everything"), so the preview opens or stays closed with the profile; (5) a Windows logoff or shutdown closes without the question and keeps the working state (the spec), not checked by the ui check (it cannot end a session); (6) the unsaved check reads the profile's files at every save (small files); a profile edited by hand while the program runs counts as changed.
  - "Next plans": plan 25 built (branch, awaiting merge, owner step 65); owner step 64 done; the open follow-ups carried over: the live runs and owner steps of plans 16 (57), 18 (58), 19 (59), 20 (60), 21 (61), 22 (62), 23 (63) and 25 (65); the spec's "Not in this plan" (shortcut keys for profiles and a profile on the command line; import, export and sharing parts; a profile applied without a restart); the rest of the list as it stands.
- [ ] **Step 2: Full `.\build.bat`**, figures into HANDOFF. **Commit**: "Plan 25 task 6: HANDOFF".

---

## Self-review against the spec

- **Decisions (owner):** everything in a profile but the PC's keys, unknown and later keys the profile's (Task 1: `IsPcKey`, `ProfileText`, `MergeProfile`, tests 1 to 5); explicit saving, the working state still kept for the next start (Task 3: `saveNow` unchanged in what it writes, the profile written only by Save, Save As and the questions); File > Profile, no shortcut keys (Task 3 Step 4); loading restarts through plan 23's path (Task 4); Save, Don't Save, Cancel at switching, closing and Save As (Tasks 3 and 4, decision 9); the ReShade start folder (Task 5).
- **What the owner gets:** the submenu's place, entries `&1`..`&9` and the tenth without a key, ticks, ` *`, `No profiles`, the four entries and their enabling, the status tip (Task 1 texts, Task 3 Step 4, ui lines 1 and 4); the title (Task 1, Task 3 `updateProfileState`); Save As's dialog, start text, the five reasons as the field's accessible description, the question first and the same state for the new profile (Task 3 Steps 2 and 4, ui lines 2, 3, 5); Rename keeping the profile in use (ui line 6); Delete only of the profile in use, Yes and No with No the default, no profile in use after it (ui line 7); loading's three steps and the notice for unreadable files (Task 4, decision 7); the closing question, Windows' session end not asking (Task 3 Step 5, ui line 8); `[profiles] current`, a missing profile is none (Task 1, Task 3 `setSettingsFolder`, ui line 8); the folders and the folders without yavcu.ini not listed (Task 2); unsaved changes as text after the settings' writing and filters as JSON values, after each settings and filters save and on opening the File menu (Tasks 1 and 3, decision 4).
- **How it works:** `core/profiles` pure with `IsPcKey`, `ProfileText`, `MergeProfile`, `CheckProfileName`, `SameFilters` and the texts (Task 1); the window's part in `ui/main_window_profiles.cpp` with the dialog in `ui/profile_name_dialog` (decision 1), using the window's saving (Task 3); the restart reusing plan 23's, the settings saved before and the filters from the profile's file (Task 4); the check-only switch and the check reading the files (Task 4 ui lines); the header comment's line (Task 1).
- **Checks:** every unit test the spec lists (Task 1: PC keys out of `ProfileText` and kept by `MergeProfile`, unknown keys, every name rule, case-insensitive clashes, `SameFilters` with keys in another order, the round trip, the menu texts with ` *`, `&1` and the tenth); the ui check's items in a temporary folder (Tasks 3 to 5), silent and in the background with the guard line unchanged; owner step 65 (Task 6).
- **Known limits and Not in this plan:** in HANDOFF (Task 6).
- **Names:** `Settings::profile`, `SettingsText`, `SettingsFromText`, `IsPcKey`, `ProfileText`, `MergeProfile`, `SameFilters`, `ProfileDiffers`, `CheckProfileName`, `ProfileNameFromText`, `SortProfileNames`, `ProfileAnswer`, `ProfilesFolder`, `ListProfiles`, `ProfileFiles`, `ReadProfile`, `WriteProfile`, `RenameProfile`, `DeleteProfile`, `WriteFileAtomically`, `FilterChain::text`, `Engine::filtersText`, `ProfileNameDialog`, `setSettingsFolder`, `chooseProfile`, `profile_loaded_`, `restartFailureText`, `reshade_program_shaders_`, `CheckProfiles` and the object names `profileMenu`, `profile<n>`, `profileNone`, `profileSave`, `profileSaveAs`, `profileRename`, `profileDelete`, `profileNameDialog`, `profileName`, `profileNameReason` are used the same way in every task.
