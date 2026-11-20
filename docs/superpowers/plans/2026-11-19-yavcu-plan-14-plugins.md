# Plugins Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The program loads third-party OBS plugins (from `%ProgramData%\obs-studio\plugins` and an installed OBS's legacy `obs-plugins\64bit`) and OBS's VST 3 plugin, guards against a plugin that crashes the program while it loads, and lists every plugin in Help > Plugins... with a Load tick for each third-party one.

**Architecture:** A pure core module (`core/plugin_list`) decides each plugin's state from what was found and the `[plugins]` keys of `yavcu.ini`, and holds the texts and the crash marker's format. An engine module (`engine/plugin_loader`) finds the plugins, loads the third-party ones one at a time with the marker file written around each, and gives the rows to `Engine::plugins()`. Before the engine starts, the app (`app/plugin_start`) takes a marker left by a crash, records the plugin in `[plugins] crashed` and saves at once. A plugin check runs the program as a child process with three test plugins built for it; the ui check covers the dialog.

**Tech Stack:** C++20, MSVC `/W4`, Qt 6 widgets, libobs 33.0.1 (`obs_open_module`, `obs_init_module`, `os_is_obs_plugin`), the repo's unit framework (`tests/check.h`), the engine check, the app's own checks.

**Spec:** `docs/superpowers/specs/2026-11-19-filters-and-plugins-design.md`, section "Plan 14: plugins". Every statement in it is binding; read it before starting a task. Decisions this plan adds where the spec is silent or adjusts it (binding too):
- Duplicates: the first candidate of a name takes the name, whatever its state (loaded, turned off, crashed); later ones never load. Their state text is `not loaded: another plugin has the same name` (instead of the spec's "... is loaded", which is wrong when the first is turned off).
- OBS's own plugins found in an installed OBS's `obs-plugins\64bit` are not listed at all (the dialog lists OBS's own once, from `dist\core`). DLLs that are not OBS plugins (`os_is_obs_plugin` false: `libcef.dll`, `chrome_elf.dll` and the like in that folder) are not listed.
- OBS's own rows come from the folders of `dist\core`: `loaded` when libobs has the module, `failed to load` when it is on the program's list but did not load, else `OBS's own, not used by this program`.
- The checks name: `yavcu.exe --plugin-check <report> <test plugin folder>` (the spec's "`--check plugins`"; the existing modes are `--<name>-check`), a child mode `--plugin-child <settings folder> <plugin folder> <rows file>`, and `--ui-check <report> [<test plugin folder>]`. The test plugins go to `build\app\test-plugins` (`${CMAKE_BINARY_DIR}/test-plugins`; the spec's `build\test-plugins`).
- `yavcu-test-crash` ends the process with `TerminateProcess(GetCurrentProcess(), 3)` instead of `abort()`: the same sudden end without Windows Error Reporting's window, which would block an unattended check.
- The ui check's engine loads the test plugins with `yavcu-test-crash` already in its crashed list, so it never loads the plugin that ends the process. The live and first-run checks load no third-party plugin.
- A plugin whose start-up fails stays in libobs's module list (libobs frees only the modules it loads itself), so libobs still calls its `obs_module_post_load` if it has one. HANDOFF names this as a known limit.
- The crash notice's title is `Plugin not loaded`; it has no "This message is shown once." line (it is shown once per crash, not once ever).

## Global Constraints

- Work on branch `plan-14-plugins`; never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20. LF line endings. Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Nothing under `obs-studio/` is touched; OBS headers only under `src/engine/` and `tests/test_plugins/`.
- Implementers do not run the live or first-run check. Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility`, `dist\bin\64bit\yavcu.ini`, `dist\bin\64bit\shader-cache` or `dist\bin\64bit\shader-cache-checks`. Never put anything into `%ProgramData%\obs-studio` or the installed OBS's folder. Nothing is built into `dist` except what is built there today (`yavcu.exe`, `yavcu_engine_check.exe`).
- Texts, exactly: Help menu `&About`, `&Plugins...` (object name `plugins`), `Open &Log Folder`; the Help menu's object name `helpMenu`. The dialog's title `Plugins`, its label `&Plugins:`, the table's object name `pluginTable` and accessible name `Plugins`, the columns `Load`, `Name`, `Folder`, `State`, the note `Changes apply when the program starts again.` (object name `pluginsNote`), OK (default) and Cancel. The status message after OK with a change: `Plugin changes apply when the program starts again.` The crash notice: `The plugin <name> closed the program while it was loading, so it is not loaded any more. Help > Plugins... can try it again.`
- State texts, exactly: `loaded`, `turned off`, `closed the program while loading`, `not loaded: another plugin has the same name`, `OBS's own, not used by this program`, `failed to load` or `failed to load: <reason>` with the reasons `the file, or a file it needs, could not be opened`, `it is not an OBS plugin`, `it was built for a newer OBS`, `libobs reported an error`, `its start-up failed`.
- OBS plugins the program loads: `win-dshow`, `win-wasapi`, `obs-filters`, `obs-vst`, `obs-vst3`, `nv-filters`.
- `[plugins]` keys: `off` and `crashed`, comma-separated names, items trimmed, empty items dropped, written in the order kept; names compare without case.
- The marker file: `plugin_loading.txt` in the settings folder (where `yavcu.ini` is), holding the plugin's name and its DLL path, one per line.
- The main window's behaviour, texts and checks stay as they are except the Help menu's new entry. The program sends no announcement to a screen reader. Do not weaken or remove an existing check or tolerance.
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A` and on the loopback recorder line (the machine's sound state); load- or desktop-dependent `selftest`/`ui` lines (the generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, "no window of the check took the keyboard focus", "... title bar is readable on screen", the menu keyboard focus) may fail once: rerun that entry once and report both runs. Any other failing line is the implementer's.
- Commit messages end with `Co-Authored-By: Claude <model> <noreply@anthropic.com>` with the implementer's own model name.
- Comments in plain full sentences, tabs, the surrounding code's style. New files go into `src/CMakeLists.txt` / `tests/CMakeLists.txt` next to their neighbours.

### Commands (PowerShell, repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Reports: `build\app\selftest-report.txt`, `build\app\ui-check-report.txt`, `build\app\plugin-check-report.txt`.
- Build only: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`.
- Unit tests: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^unit$' --output-on-failure` (the test exe run directly misses a DLL).
- One ctest entry: `& $CTest --test-dir build\app -C RelWithDebInfo -R '^(engine|plugins|selftest|ui)$' --output-on-failure` (pick one).
- After a CMake file changed, the build step reconfigures by itself.

## File structure

| File | Task | Responsibility |
|---|---|---|
| `src/core/plugin_list.{h,cpp}` | 1 | Origins, states, rows; OBS's names; the decision; marker text; state texts; the dialog's tick rule |
| `src/core/settings.{h,cpp}` | 1 | `PluginSettings` and the `[plugins]` keys |
| `tests/test_plugin_list.cpp`, `tests/test_settings.cpp` | 1 | Unit tests |
| `src/engine/plugin_loader.{h,cpp}` | 2 | Finding plugins, the marker around each load, OBS's own rows |
| `src/engine/engine.{h,cpp}` | 2 | `PluginLoadOptions`, `start(..., plugins)`, `plugins()`, `hasSourceType()`, `obs-vst3` |
| `tests/engine_check.cpp` | 2 | VST 3, OBS's rows, `dist\core` names |
| `tests/test_plugins/*` | 3 | The three test plugins |
| `src/app/plugin_start.{h,cpp}` | 3 | Taking a crash marker before the engine starts; the engine's options |
| `src/app/plugin_check.{h,cpp}`, `src/app/main.cpp` | 3 | The plugin check and its child mode |
| `src/app/viewer.{h,cpp}` | 3 | Settings before the engine; the marker; system plugins for the normal start |
| `src/ui/plugins_dialog.{h,cpp}` | 4 | The dialog |
| `src/ui/main_window*.{h,cpp}` | 4 | Help > Plugins..., `applyPluginSettings`, the crash notice |
| `src/app/ui_check_plugins.cpp`, `ui_check.{h,cpp}`, `ui_check_sections.h`, `main.cpp` | 4 | The ui check's Plugins section |
| `HANDOFF.md` | 4 | Plan 14 paragraph, owner step 54 |

---

### Task 1: Core plugin rules and the `[plugins]` keys

**Files:**
- Create: `src/core/plugin_list.h`, `src/core/plugin_list.cpp`, `tests/test_plugin_list.cpp`
- Modify: `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/CMakeLists.txt` (yavcu_core, after `core/frame_limit.h core/frame_limit.cpp`), `tests/CMakeLists.txt` (after `test_frame_limit.cpp`)

**Interfaces:**
- Produces (exact, later tasks use them): everything in `core/plugin_list.h` below; `yavcu::PluginSettings { QStringList off; QStringList crashed; }` and `Settings::plugins`.

- [ ] **Step 1: Write the failing tests.** Create `tests/test_plugin_list.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <utility>
#include <vector>
#include "core/plugin_list.h"

using namespace yavcu;

namespace {
PluginCandidate C(const char *name, PluginOrigin origin)
{
	return {name, std::string("C:/p/") + name + ".dll", std::string("C:/p/") + name + "/data", origin};
}
} // namespace

TEST(plugin_list_obs_names)
{
	CHECK(IsObsPluginName("win-capture"));
	CHECK(IsObsPluginName("OBS-Browser"));
	CHECK(IsObsPluginName("frontend-tools"));
	CHECK(IsObsPluginName("enc-amf"));
	CHECK(!IsObsPluginName("obs-shaderfilter"));
	CHECK(!IsObsPluginName("yavcu-test-ok"));
	CHECK_EQ(UsedObsPlugins().size(), (size_t)6);
	for (const std::string &name : UsedObsPlugins())
		CHECK(IsObsPluginName(name));
}

TEST(plugin_list_states_in_order)
{
	const std::vector<PluginCandidate> found = {
		C("move-transition", PluginOrigin::ProgramData), C("obs-shaderfilter", PluginOrigin::ProgramData),
		C("crashy", PluginOrigin::ProgramData),          C("win-capture", PluginOrigin::ObsInstall),
		C("obs-browser", PluginOrigin::ProgramData),     C("Move-Transition", PluginOrigin::ObsInstall),
		C("old-plugin", PluginOrigin::ObsInstall)};
	const std::vector<PluginRow> rows = DecidePlugins(found, {"OBS-SHADERFILTER"}, {"crashy"});
	CHECK_EQ(rows.size(), (size_t)6); // win-capture from the installed OBS's folder is OBS's own copy: not listed
	if (rows.size() != 6)
		return;
	CHECK(rows[0].plugin.name == "move-transition" && rows[0].state == PluginState::Load);
	CHECK(rows[1].plugin.name == "obs-shaderfilter" && rows[1].state == PluginState::TurnedOff);
	CHECK(rows[2].plugin.name == "crashy" && rows[2].state == PluginState::Crashed);
	CHECK(rows[3].plugin.name == "obs-browser" && rows[3].state == PluginState::Duplicate);
	CHECK(rows[4].plugin.name == "Move-Transition" && rows[4].state == PluginState::Duplicate);
	CHECK(rows[5].plugin.name == "old-plugin" && rows[5].state == PluginState::Load);
	CHECK(rows[5].plugin.bin_path == "C:/p/old-plugin.dll" && rows[5].plugin.data_path == "C:/p/old-plugin/data");
}

TEST(plugin_list_first_of_a_name_takes_it_whatever_its_state)
{
	const std::vector<PluginRow> rows = DecidePlugins(
		{C("dup", PluginOrigin::ProgramData), C("dup", PluginOrigin::ObsInstall)}, {"dup"}, {});
	CHECK(rows.size() == 2 && rows[0].state == PluginState::TurnedOff && rows[1].state == PluginState::Duplicate);
}

TEST(plugin_list_crashed_wins_over_off)
{
	const std::vector<PluginRow> rows = DecidePlugins({C("x", PluginOrigin::ProgramData)}, {"x"}, {"X"});
	CHECK(rows.size() == 1 && rows[0].state == PluginState::Crashed);
}

TEST(plugin_list_check_folder_is_like_programdata)
{
	const std::vector<PluginRow> rows = DecidePlugins(
		{C("win-dshow", PluginOrigin::CheckFolder), C("yavcu-test-ok", PluginOrigin::CheckFolder)}, {}, {});
	CHECK(rows.size() == 2 && rows[0].state == PluginState::Duplicate && rows[1].state == PluginState::Load);
}

TEST(plugin_list_ticks_shown)
{
	PluginRow obs;
	obs.plugin = C("win-dshow", PluginOrigin::Obs);
	obs.state = PluginState::Loaded;
	PluginRow dup;
	dup.plugin = C("dup", PluginOrigin::ProgramData);
	dup.state = PluginState::Duplicate;
	PluginRow third;
	third.plugin = C("x", PluginOrigin::ObsInstall);
	third.state = PluginState::Crashed;
	CHECK(!obs.third_party() && !obs.has_tick());
	CHECK(dup.third_party() && !dup.has_tick());
	CHECK(third.third_party() && third.has_tick());
}

TEST(plugin_list_marker)
{
	const std::string text = PluginMarkerText(C("crashy", PluginOrigin::ProgramData));
	CHECK(text == "crashy\nC:/p/crashy.dll\n");
	CHECK(PluginMarkerName(text) == "crashy");
	CHECK(PluginMarkerName("crashy\r\nC:/p/crashy.dll\r\n") == "crashy");
	CHECK(PluginMarkerName("  crashy  ") == "crashy");
	CHECK(PluginMarkerName(" \nC:/p/x.dll\n").empty());
	CHECK(PluginMarkerName("").empty());
}

TEST(plugin_list_state_texts)
{
	PluginRow row;
	row.plugin = C("x", PluginOrigin::ProgramData);
	auto text = [&](PluginState state, PluginFailure failure = PluginFailure::None) {
		row.state = state;
		row.failure = failure;
		return PluginStateText(row);
	};
	CHECK(text(PluginState::Loaded) == "loaded");
	CHECK(text(PluginState::TurnedOff) == "turned off");
	CHECK(text(PluginState::Crashed) == "closed the program while loading");
	CHECK(text(PluginState::Duplicate) == "not loaded: another plugin has the same name");
	CHECK(text(PluginState::ObsNotUsed) == "OBS's own, not used by this program");
	CHECK(text(PluginState::Load) == "not loaded yet");
	CHECK(text(PluginState::FailedToLoad) == "failed to load");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::OpenFailed) ==
	      "failed to load: the file, or a file it needs, could not be opened");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::NotAPlugin) == "failed to load: it is not an OBS plugin");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::NewerObs) == "failed to load: it was built for a newer OBS");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::Error) == "failed to load: libobs reported an error");
	CHECK(text(PluginState::FailedToLoad, PluginFailure::StartFailed) == "failed to load: its start-up failed");
}

TEST(plugin_list_ticks_change_the_lists)
{
	std::vector<std::string> off = {"a", "c"};
	std::vector<std::string> crashed = {"d", "e"};
	ApplyPluginTicks({{"A", true}, {"b", false}, {"d", true}, {"e", false}, {"f", true}, {"c", false}}, &off, &crashed);
	CHECK(off == std::vector<std::string>({"c", "b"}));
	CHECK(crashed == std::vector<std::string>({"e"}));
}
```

Add to `tests/test_settings.cpp` (after `settings_round_trip`):

```cpp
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
```

Add `test_plugin_list.cpp` to `tests/CMakeLists.txt` after `test_frame_limit.cpp`.

- [ ] **Step 2: Run the unit tests; they fail to build** (`core/plugin_list.h` and `Settings::plugins` are missing).

- [ ] **Step 3: Write `src/core/plugin_list.h`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace yavcu {

// Where a plugin was found (plan 14).
enum class PluginOrigin {
	Obs,         // OBS's own, shipped in dist\core\<name>\<name>.dll
	ProgramData, // %ProgramData%\obs-studio\plugins\<name>\bin\64bit\<name>.dll
	ObsInstall,  // <installed OBS>\obs-plugins\64bit\<name>.dll (the legacy layout)
	CheckFolder, // checks only: a folder in the %ProgramData% layout, searched instead of the two above
};

enum class PluginState {
	Load,         // to be loaded (DecidePlugins); Loaded or FailedToLoad once tried
	Loaded,
	TurnedOff,    // its name is in [plugins] off
	FailedToLoad, // see PluginFailure
	Crashed,      // its name is in [plugins] crashed: it closed the program while loading
	Duplicate,    // another plugin has the same name (an earlier one, or one of OBS's own)
	ObsNotUsed,   // OBS's own, not on the program's list
};

enum class PluginFailure { None, OpenFailed, NotAPlugin, NewerObs, Error, StartFailed };

struct PluginCandidate {
	std::string name;      // the DLL's file name without ".dll", as found
	std::string bin_path;  // the DLL
	std::string data_path; // its data folder
	PluginOrigin origin = PluginOrigin::ProgramData;
};

struct PluginRow {
	PluginCandidate plugin;
	PluginState state = PluginState::Load;
	PluginFailure failure = PluginFailure::None;
	bool third_party() const { return plugin.origin != PluginOrigin::Obs; }
	// The Plugins dialog shows a Load tick for third-party rows that are not duplicates.
	bool has_tick() const { return third_party() && state != PluginState::Duplicate; }
};

// OBS's own plugin names: the folders under obs-studio/plugins of the vendored OBS source, and plugins older OBS versions
// installed into obs-plugins\64bit. IsObsPluginName compares without case.
const std::vector<std::string> &ObsPluginNames();
bool IsObsPluginName(const std::string &name);
// The OBS plugins this program loads (libobs's safe list).
const std::vector<std::string> &UsedObsPlugins();

// Each third-party candidate's state, in the order given. A candidate from ObsInstall named like one of OBS's own is left
// out (it is OBS's own copy). One from elsewhere named like OBS's own, or named like an earlier candidate (whatever that
// one's state), is Duplicate. Otherwise a name in `crashed` is Crashed, else one in `off` is TurnedOff, else Load. Names
// compare without case.
std::vector<PluginRow> DecidePlugins(const std::vector<PluginCandidate> &found, const std::vector<std::string> &off,
				     const std::vector<std::string> &crashed);

// The text of the crash marker file (plugin_loading.txt): the name and the DLL path, one per line.
std::string PluginMarkerText(const PluginCandidate &plugin);
// The name in a marker's text (its first line, trimmed); empty when there is none.
std::string PluginMarkerName(const std::string &text);

// The Plugins dialog's State column.
std::string PluginStateText(const PluginRow &row);

// The [plugins] lists after the dialog, for each row with a tick (its name, and whether it is ticked). Ticked: the name
// leaves `off` and `crashed`. Not ticked: the name is added to the end of `off`, unless it is in `off` or `crashed` already.
// Names compare without case.
void ApplyPluginTicks(const std::vector<std::pair<std::string, bool>> &ticks, std::vector<std::string> *off,
		      std::vector<std::string> *crashed);

} // namespace yavcu
```

- [ ] **Step 4: Write `src/core/plugin_list.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/plugin_list.h"
#include <algorithm>
#include <cctype>

namespace yavcu {

namespace {

std::string Lower(const std::string &text)
{
	std::string out = text;
	std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return out;
}

bool Contains(const std::vector<std::string> &names, const std::string &name)
{
	const std::string key = Lower(name);
	return std::any_of(names.begin(), names.end(), [&key](const std::string &n) { return Lower(n) == key; });
}

void Remove(std::vector<std::string> *names, const std::string &name)
{
	const std::string key = Lower(name);
	names->erase(std::remove_if(names->begin(), names->end(), [&key](const std::string &n) { return Lower(n) == key; }),
		     names->end());
}

std::string Trimmed(const std::string &text)
{
	const size_t first = text.find_first_not_of(" \t\r");
	if (first == std::string::npos)
		return std::string();
	const size_t last = text.find_last_not_of(" \t\r");
	return text.substr(first, last - first + 1);
}

} // namespace

const std::vector<std::string> &ObsPluginNames()
{
	// The folders under obs-studio/plugins of the vendored OBS 33 source, then plugins of older OBS versions that an
	// installed OBS may still hold in obs-plugins\64bit.
	static const std::vector<std::string> names = {
		"aja", "aja-output-ui", "asio-output-ui", "coreaudio-encoder", "decklink", "decklink-captions",
		"decklink-output-ui", "frontend-tools", "image-source", "linux-alsa", "linux-capture", "linux-jack",
		"linux-pipewire", "linux-pulseaudio", "linux-v4l2", "mac-avcapture", "mac-capture", "mac-syphon",
		"mac-videotoolbox", "mac-virtualcam", "nv-filters", "obs-browser", "obs-ffmpeg", "obs-filters", "obs-libfdk",
		"obs-nvenc", "obs-outputs", "obs-qsv11", "obs-text", "obs-transitions", "obs-vst", "obs-vst3", "obs-webrtc",
		"obs-websocket", "obs-x264", "oss-audio", "rtmp-services", "sndio", "text-freetype2", "vlc-video", "win-asio",
		"win-capture", "win-dshow", "win-wasapi",
		// Older OBS versions.
		"enc-amf", "win-mf", "win-ivcam", "obs-websocket-compat"};
	return names;
}

bool IsObsPluginName(const std::string &name)
{
	return Contains(ObsPluginNames(), name);
}

const std::vector<std::string> &UsedObsPlugins()
{
	static const std::vector<std::string> names = {"win-dshow", "win-wasapi", "obs-filters",
							"obs-vst",   "obs-vst3",   "nv-filters"};
	return names;
}

std::vector<PluginRow> DecidePlugins(const std::vector<PluginCandidate> &found, const std::vector<std::string> &off,
				     const std::vector<std::string> &crashed)
{
	std::vector<PluginRow> rows;
	std::vector<std::string> taken; // the names an earlier candidate took
	for (const PluginCandidate &candidate : found) {
		const bool obs_name = IsObsPluginName(candidate.name);
		if (obs_name && candidate.origin == PluginOrigin::ObsInstall)
			continue; // OBS's own copy in an installed OBS's folder
		PluginRow row;
		row.plugin = candidate;
		if (obs_name || Contains(taken, candidate.name)) {
			row.state = PluginState::Duplicate;
		} else {
			taken.push_back(candidate.name);
			if (Contains(crashed, candidate.name))
				row.state = PluginState::Crashed;
			else if (Contains(off, candidate.name))
				row.state = PluginState::TurnedOff;
			else
				row.state = PluginState::Load;
		}
		rows.push_back(std::move(row));
	}
	return rows;
}

std::string PluginMarkerText(const PluginCandidate &plugin)
{
	return plugin.name + "\n" + plugin.bin_path + "\n";
}

std::string PluginMarkerName(const std::string &text)
{
	return Trimmed(text.substr(0, text.find('\n')));
}

std::string PluginStateText(const PluginRow &row)
{
	switch (row.state) {
	case PluginState::Load:
		return "not loaded yet";
	case PluginState::Loaded:
		return "loaded";
	case PluginState::TurnedOff:
		return "turned off";
	case PluginState::Crashed:
		return "closed the program while loading";
	case PluginState::Duplicate:
		return "not loaded: another plugin has the same name";
	case PluginState::ObsNotUsed:
		return "OBS's own, not used by this program";
	case PluginState::FailedToLoad:
		break;
	}
	switch (row.failure) {
	case PluginFailure::None:
		return "failed to load";
	case PluginFailure::OpenFailed:
		return "failed to load: the file, or a file it needs, could not be opened";
	case PluginFailure::NotAPlugin:
		return "failed to load: it is not an OBS plugin";
	case PluginFailure::NewerObs:
		return "failed to load: it was built for a newer OBS";
	case PluginFailure::Error:
		return "failed to load: libobs reported an error";
	case PluginFailure::StartFailed:
		return "failed to load: its start-up failed";
	}
	return "failed to load";
}

void ApplyPluginTicks(const std::vector<std::pair<std::string, bool>> &ticks, std::vector<std::string> *off,
		      std::vector<std::string> *crashed)
{
	for (const auto &[name, ticked] : ticks) {
		if (ticked) {
			Remove(off, name);
			Remove(crashed, name);
		} else if (!Contains(*off, name) && !Contains(*crashed, name)) {
			off->push_back(name);
		}
	}
}

} // namespace yavcu
```

Add `core/plugin_list.h core/plugin_list.cpp` to `yavcu_core` in `src/CMakeLists.txt` after the frame_limit line (the closing parenthesis moves to the new line).

- [ ] **Step 5: Add the `[plugins]` keys.** In `src/core/settings.h`, before `struct Settings`:

```cpp
// Help > Plugins... (plan 14, core/plugin_list.h): the third-party plugins the owner turned off, and those that closed the
// program while loading; neither is loaded. Names as the plugin's DLL is named, compared without case.
struct PluginSettings {
	QStringList off;
	QStringList crashed;
	bool operator==(const PluginSettings &) const = default;
};
```

and in `struct Settings`, after `PreviewSettings preview;`: `PluginSettings plugins;`.

In `src/core/settings.cpp`, `ToIni`: append to the header comment text, after the `[preview]` line's text (inside the same string literal sequence, before the closing `");`):

```cpp
				     "; [plugins] off, crashed: comma-separated plugin names that are turned off (Help > Plugins...) and that closed the program while loading; neither is loaded.\n"
```

and after the last `[preview]` `put(...)` (`sharpness_sgsr`), before `return out.toUtf8();`:

```cpp
	section("plugins");
	put("off", s.plugins.off.join(QLatin1Char(',')));
	put("crashed", s.plugins.crashed.join(QLatin1Char(',')));
```

In `class Reader`, add after `integer(...)`:

```cpp
	// A comma-separated list: each item trimmed, empty items dropped.
	QStringList names(const QString &key) const
	{
		QStringList out;
		for (const QString &item : values_.value(key).split(QLatin1Char(','))) {
			const QString name = item.trimmed();
			if (!name.isEmpty())
				out.append(name);
		}
		return out;
	}
```

In `FromIni`, before its final `return s;`:

```cpp
	s.plugins.off = r.names(QStringLiteral("plugins.off"));
	s.plugins.crashed = r.names(QStringLiteral("plugins.crashed"));
```

- [ ] **Step 6: Run the unit tests; all pass.** Expected: `[PASS]` for every `plugin_list_*` test and the two new settings tests, `0 failures`.

- [ ] **Step 7: Commit.**

```bash
git add src/core/plugin_list.h src/core/plugin_list.cpp src/core/settings.h src/core/settings.cpp tests/test_plugin_list.cpp tests/test_settings.cpp src/CMakeLists.txt tests/CMakeLists.txt
git commit -m "Plugins: core rules (states, OBS's names, marker text, ticks) and the [plugins] keys"
```

---

### Task 2: The engine finds and loads plugins

**Files:**
- Create: `src/engine/plugin_loader.h`, `src/engine/plugin_loader.cpp`
- Modify: `src/engine/engine.h`, `src/engine/engine.cpp`, `src/CMakeLists.txt` (yavcu_engine: the two files after `engine/loopback_capture.h engine/loopback_capture.cpp`; link `advapi32` besides `d3d11 dxgi ole32`), `tests/engine_check.cpp`

**Interfaces:**
- Consumes: Task 1's `core/plugin_list.h`.
- Produces:
  - `struct yavcu::PluginLoadOptions { bool system_folders = false; std::string check_folder; std::string marker_path; std::vector<std::string> off; std::vector<std::string> crashed; };` in `engine/engine.h`.
  - `bool Engine::start(const std::string &log_path, const std::string &plugin_config_dir, std::string *error, const PluginLoadOptions *plugins = nullptr);` (nullptr: no third-party plugin, as every caller before this plan).
  - `const std::vector<PluginRow> &Engine::plugins() const;` OBS's own rows (the folders of `dist\core`, sorted by name), then the third-party rows in loading order.
  - `bool Engine::hasSourceType(const std::string &id) const;`

- [ ] **Step 1: Write the failing engine check lines.** In `tests/engine_check.cpp`, add `#include "core/plugin_list.h"` and, right after `Check(engine.running(), "engine reports running");`:

```cpp
	// Plan 14: OBS's VST 3 plugin is loaded beside the five of before; OBS's own rows come from dist\core and every one of
	// its folders is one of OBS's names; without plugin options nothing third-party is listed.
	Check(engine.hasSourceType("vst_filter"), "OBS's VST 2 filter is registered (vst_filter)");
	Check(engine.hasSourceType("vst3_filter"), "OBS's VST 3 filter is registered (vst3_filter)");
	Check(!engine.hasSourceType("yavcu_no_such_type"), "an unknown type is not registered");
	{
		const std::vector<yavcu::PluginRow> &rows = engine.plugins();
		std::printf("plugins: %zu rows\n", rows.size());
		bool all_obs = !rows.empty();
		bool all_named = true;
		const yavcu::PluginRow *dshow = nullptr;
		const yavcu::PluginRow *frontend = nullptr;
		const yavcu::PluginRow *vst3 = nullptr;
		for (const yavcu::PluginRow &row : rows) {
			std::printf("  %s: %s\n", row.plugin.name.c_str(), yavcu::PluginStateText(row).c_str());
			all_obs = all_obs && !row.third_party();
			all_named = all_named && yavcu::IsObsPluginName(row.plugin.name);
			if (row.plugin.name == "win-dshow")
				dshow = &row;
			if (row.plugin.name == "frontend-tools")
				frontend = &row;
			if (row.plugin.name == "obs-vst3")
				vst3 = &row;
		}
		Check(all_obs, "without plugin options only OBS's own plugins are listed");
		Check(all_named, "every folder under dist\\core is one of OBS's plugin names");
		Check(dshow && dshow->state == yavcu::PluginState::Loaded, "win-dshow is listed as loaded");
		Check(vst3 && vst3->state == yavcu::PluginState::Loaded, "obs-vst3 is listed as loaded");
		Check(frontend && frontend->state == yavcu::PluginState::ObsNotUsed,
		      "frontend-tools is listed as OBS's own, not used by this program");
	}
```

- [ ] **Step 2: Build; it fails** (`hasSourceType`, `plugins` are missing).

- [ ] **Step 3: Write `src/engine/plugin_loader.h`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>
#include "core/plugin_list.h"
#include "engine/engine.h"

namespace yavcu {

// OBS's own plugins under dist\core (..\..\core from the program's folder): dist\core\<name>\<name>.dll, data in
// dist\core\<name>\data; sorted by name without case.
std::vector<PluginCandidate> FindObsCorePlugins();
// Their rows, after obs_load_core_modules: Loaded when libobs has the module, FailedToLoad when it is on UsedObsPlugins but
// libobs does not have it, else ObsNotUsed.
std::vector<PluginRow> ObsPluginRows(const std::vector<PluginCandidate> &core);
// The third-party candidates: those of options.check_folder alone when it is not empty; else, with system_folders, those of
// %ProgramData%\obs-studio\plugins, then those of the installed OBS's obs-plugins\64bit (HKLM\SOFTWARE\OBS Studio). Each
// folder's candidates sorted by name without case; DLLs that are not OBS plugins (os_is_obs_plugin) are left out.
std::vector<PluginCandidate> FindThirdPartyPlugins(const PluginLoadOptions &options);
// Loads the rows whose state is Load, one at a time, in order. Before each, marker_path (when not empty) is written with
// PluginMarkerText and flushed; after its obs_init_module returns (or its obs_open_module failed) the file is deleted. Each
// row becomes Loaded or FailedToLoad.
void LoadThirdPartyPlugins(std::vector<PluginRow> *rows, const std::string &marker_path);

} // namespace yavcu
```

- [ ] **Step 4: Write `src/engine/plugin_loader.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/plugin_loader.h"
#include <windows.h>
#include <obs.h>
#include <util/platform.h>
#include <algorithm>

namespace yavcu {

namespace {

std::string Utf8(const std::wstring &wide)
{
	if (wide.empty())
		return std::string();
	const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
	std::string out((size_t)size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), out.data(), size, nullptr, nullptr);
	return out;
}

std::wstring Wide(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();
	const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring out((size_t)size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), out.data(), size);
	return out;
}

bool IsFile(const std::wstring &path)
{
	const DWORD attributes = GetFileAttributesW(path.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// The names of the folders (folders true) or files (false) a FindFirstFile pattern matches, sorted without case.
std::vector<std::wstring> List(const std::wstring &pattern, bool folders)
{
	std::vector<std::wstring> out;
	WIN32_FIND_DATAW entry;
	HANDLE find = FindFirstFileW(pattern.c_str(), &entry);
	if (find == INVALID_HANDLE_VALUE)
		return out;
	do {
		const std::wstring name(entry.cFileName);
		const bool is_folder = (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		if (name != L"." && name != L".." && is_folder == folders)
			out.push_back(name);
	} while (FindNextFileW(find, &entry));
	FindClose(find);
	std::sort(out.begin(), out.end(),
		  [](const std::wstring &a, const std::wstring &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
	return out;
}

std::wstring FullPath(const std::wstring &path)
{
	wchar_t full[MAX_PATH];
	const DWORD size = GetFullPathNameW(path.c_str(), MAX_PATH, full, nullptr);
	return size > 0 && size < MAX_PATH ? std::wstring(full, size) : path;
}

std::wstring ProgramFolder()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring folder(exe);
	folder.resize(folder.find_last_of(L'\\'));
	return folder;
}

bool IsObsPlugin(const std::wstring &dll)
{
	return os_is_obs_plugin(Utf8(dll).c_str());
}

// Plugins in the layout of %ProgramData%\obs-studio\plugins: <root>\<name>\bin\64bit\<name>.dll, data in <root>\<name>\data.
void AddNewLayout(const std::wstring &root, PluginOrigin origin, std::vector<PluginCandidate> *out)
{
	for (const std::wstring &name : List(root + L"\\*", true)) {
		const std::wstring dll = root + L"\\" + name + L"\\bin\\64bit\\" + name + L".dll";
		if (!IsFile(dll) || !IsObsPlugin(dll))
			continue;
		out->push_back({Utf8(name), Utf8(dll), Utf8(root + L"\\" + name + L"\\data"), origin});
	}
}

// The folder of an installed OBS (the default value of HKLM\SOFTWARE\OBS Studio); empty without one.
std::wstring ObsInstallFolder()
{
	wchar_t folder[MAX_PATH];
	DWORD size = sizeof(folder);
	if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\OBS Studio", nullptr, RRF_RT_REG_SZ, nullptr, folder, &size) !=
	    ERROR_SUCCESS)
		return std::wstring();
	return folder;
}

PluginFailure FailureOf(int code)
{
	switch (code) {
	case MODULE_FAILED_TO_OPEN:
		return PluginFailure::OpenFailed;
	case MODULE_MISSING_EXPORTS:
		return PluginFailure::NotAPlugin;
	case MODULE_INCOMPATIBLE_VER:
		return PluginFailure::NewerObs;
	default:
		return PluginFailure::Error;
	}
}

// Written with WriteFile and flushed, so the text is on disk before the plugin's code runs: a crash in it ends the process
// at once.
bool WriteMarker(const std::string &path, const std::string &text)
{
	HANDLE file = CreateFileW(Wide(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	DWORD written = 0;
	const bool ok = WriteFile(file, text.data(), (DWORD)text.size(), &written, nullptr) && written == text.size() &&
			FlushFileBuffers(file);
	CloseHandle(file);
	return ok;
}

} // namespace

std::vector<PluginCandidate> FindObsCorePlugins()
{
	const std::wstring core = FullPath(ProgramFolder() + L"\\..\\..\\core");
	std::vector<PluginCandidate> out;
	for (const std::wstring &name : List(core + L"\\*", true))
		out.push_back({Utf8(name), Utf8(core + L"\\" + name + L"\\" + name + L".dll"),
			       Utf8(core + L"\\" + name + L"\\data"), PluginOrigin::Obs});
	return out;
}

std::vector<PluginRow> ObsPluginRows(const std::vector<PluginCandidate> &core)
{
	const std::vector<std::string> &used = UsedObsPlugins();
	std::vector<PluginRow> rows;
	for (const PluginCandidate &candidate : core) {
		PluginRow row;
		row.plugin = candidate;
		if (obs_get_module(candidate.name.c_str()))
			row.state = PluginState::Loaded;
		else if (std::find(used.begin(), used.end(), candidate.name) != used.end())
			row.state = PluginState::FailedToLoad;
		else
			row.state = PluginState::ObsNotUsed;
		rows.push_back(std::move(row));
	}
	return rows;
}

std::vector<PluginCandidate> FindThirdPartyPlugins(const PluginLoadOptions &options)
{
	std::vector<PluginCandidate> out;
	if (!options.check_folder.empty()) {
		AddNewLayout(Wide(options.check_folder), PluginOrigin::CheckFolder, &out);
		return out;
	}
	if (!options.system_folders)
		return out;
	wchar_t program_data[MAX_PATH];
	const DWORD size = GetEnvironmentVariableW(L"ProgramData", program_data, MAX_PATH);
	if (size > 0 && size < MAX_PATH)
		AddNewLayout(std::wstring(program_data, size) + L"\\obs-studio\\plugins", PluginOrigin::ProgramData, &out);
	const std::wstring install = ObsInstallFolder();
	if (!install.empty()) {
		const std::wstring bin = install + L"\\obs-plugins\\64bit";
		for (const std::wstring &file : List(bin + L"\\*.dll", false)) {
			const std::wstring dll = bin + L"\\" + file;
			if (!IsObsPlugin(dll))
				continue;
			const std::wstring name = file.substr(0, file.size() - 4);
			out.push_back({Utf8(name), Utf8(dll), Utf8(install + L"\\data\\obs-plugins\\" + name),
				       PluginOrigin::ObsInstall});
		}
	}
	return out;
}

void LoadThirdPartyPlugins(std::vector<PluginRow> *rows, const std::string &marker_path)
{
	for (PluginRow &row : *rows) {
		if (row.state != PluginState::Load)
			continue;
		const bool guarded = !marker_path.empty() && WriteMarker(marker_path, PluginMarkerText(row.plugin));
		if (!marker_path.empty() && !guarded)
			blog(LOG_WARNING, "plugins: the crash guard's file %s could not be written; %s is loaded without it",
			     marker_path.c_str(), row.plugin.name.c_str());
		obs_module_t *module = nullptr;
		const int code = obs_open_module(&module, row.plugin.bin_path.c_str(), row.plugin.data_path.c_str());
		if (code != MODULE_SUCCESS) {
			row.state = PluginState::FailedToLoad;
			row.failure = FailureOf(code);
		} else if (!obs_init_module(module)) {
			row.state = PluginState::FailedToLoad;
			row.failure = PluginFailure::StartFailed;
		} else {
			row.state = PluginState::Loaded;
		}
		if (guarded)
			DeleteFileW(Wide(marker_path).c_str());
	}
}

} // namespace yavcu
```

- [ ] **Step 5: Change `src/engine/engine.h`.** Add `#include "core/plugin_list.h"`. Before `class Engine`, add:

```cpp
// Third-party plugin loading (plan 14). Engine::start without options loads none.
struct PluginLoadOptions {
	bool system_folders = false; // %ProgramData%\obs-studio\plugins and the installed OBS's obs-plugins\64bit
	std::string check_folder;    // checks: a folder in the %ProgramData% layout, searched instead of the system folders
	std::string marker_path;     // plugin_loading.txt of the crash guard; empty: no guard
	std::vector<std::string> off;     // [plugins] off
	std::vector<std::string> crashed; // [plugins] crashed
};
```

Change the declaration of `start` to `bool start(const std::string &log_path, const std::string &plugin_config_dir, std::string *error, const PluginLoadOptions *plugins = nullptr);` (keep its comment; add "With `plugins`, third-party plugins are loaded after OBS's own (see PluginLoadOptions)."), and add near `running()`:

```cpp
	// Every plugin found at start: OBS's own (the folders of dist\core) first, then the third-party ones in loading order.
	const std::vector<PluginRow> &plugins() const;
	// Whether a source, filter or transition type of this id is registered (a loaded plugin provides it).
	bool hasSourceType(const std::string &id) const;
```

- [ ] **Step 6: Change `src/engine/engine.cpp`.** Add `#include "engine/plugin_loader.h"`. In `struct Engine::Impl` add `std::vector<PluginRow> plugin_rows;`. Change `Engine::start`'s signature to match the header (`const PluginLoadOptions *plugins` as the last parameter). Replace the block from `// obs_load_core_modules() would otherwise try all 28 bundled plugins:` through `obs_post_load_modules();` with:

```cpp
	// obs_load_core_modules() would otherwise try all 28 bundled plugins: frontend-tools crashes the
	// process without the OBS main window, win-capture rewrites the machine-wide OBS hook folder, and
	// rtmp-services contacts obsproject.com. Core plugins not on a non-empty safe list are skipped.
	// The list is UsedObsPlugins (plan 14 added obs-vst3).
	for (const std::string &name : UsedObsPlugins())
		obs_add_safe_module(name.c_str());

	// Only win-dshow is required; it is checked below.
	if (!obs_load_core_modules())
		blog(LOG_WARNING, "One or more OBS plugins failed to load.");
	d->plugin_rows = ObsPluginRows(FindObsCorePlugins());
	// Third-party plugins (plan 14) after OBS's own and before the post-load calls, as OBS itself does.
	if (plugins) {
		std::vector<PluginRow> third = DecidePlugins(FindThirdPartyPlugins(*plugins), plugins->off, plugins->crashed);
		LoadThirdPartyPlugins(&third, plugins->marker_path);
		d->plugin_rows.insert(d->plugin_rows.end(), third.begin(), third.end());
	}
	for (const PluginRow &row : d->plugin_rows)
		blog(LOG_INFO, "plugin %s (%s): %s", row.plugin.name.c_str(), row.plugin.bin_path.c_str(),
		     PluginStateText(row).c_str());
	obs_post_load_modules();
```

Add the two functions:

```cpp
const std::vector<PluginRow> &Engine::plugins() const
{
	return d->plugin_rows;
}

bool Engine::hasSourceType(const std::string &id) const
{
	return d->running && obs_source_get_display_name(id.c_str()) != nullptr;
}
```

In `src/CMakeLists.txt`, add `engine/plugin_loader.h engine/plugin_loader.cpp` to `yavcu_engine` and `advapi32` to its private libraries (`PRIVATE OBS::libobs d3d11 dxgi ole32 advapi32`).

- [ ] **Step 7: Build and run the engine check.** `& $CTest --test-dir build\app -C RelWithDebInfo -R '^engine$' --output-on-failure`. Expected: the new lines PASS (the `plugins:` list shows about 28 rows, `win-dshow: loaded`, `obs-vst3: loaded`, `frontend-tools: OBS's own, not used by this program`), "the engine creates no folders in the program folder" still PASS; only the known sound lines fail. If `obs-vst3` does not load, report the log lines of `%TEMP%\yavcu-engine-check.log` about it and stop (BLOCKED): the plan assumes it loads like `obs-vst`.

- [ ] **Step 8: Run unit, selftest and ui** (`.\build.bat` is fine): unchanged results.

- [ ] **Step 9: Commit.**

```bash
git add src/engine/plugin_loader.h src/engine/plugin_loader.cpp src/engine/engine.h src/engine/engine.cpp src/CMakeLists.txt tests/engine_check.cpp
git commit -m "Plugins: the engine finds and loads third-party plugins one at a time with a crash marker; obs-vst3; plugin rows"
```

---

### Task 3: Test plugins, the crash guard at start, and the plugin check

**Files:**
- Create: `tests/test_plugins/CMakeLists.txt`, `tests/test_plugins/yavcu_test_ok.cpp`, `tests/test_plugins/yavcu_test_fail.cpp`, `tests/test_plugins/yavcu_test_crash.cpp`, `src/app/plugin_start.h`, `src/app/plugin_start.cpp`, `src/app/plugin_check.h`, `src/app/plugin_check.cpp`
- Modify: `tests/CMakeLists.txt`, `src/CMakeLists.txt` (yavcu: the four app files after `app/check_harness.h app/check_harness.cpp`), `src/app/main.cpp`, `src/app/viewer.h`, `src/app/viewer.cpp`

**Interfaces:**
- Consumes: Task 1 (`PluginMarkerName`, `PluginStateText`, `ApplyPluginTicks`, `Settings::plugins`), Task 2 (`PluginLoadOptions`, `Engine::start(..., plugins)`, `Engine::plugins()`, `Engine::hasSourceType()`).
- Produces:
  - `QString PluginMarkerPath(const QString &settings_folder);`
  - `QString TakePluginCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path, QString *log);`
  - `yavcu::PluginLoadOptions PluginOptions(const QString &settings_folder, const yavcu::Settings &settings, bool system_folders, const QString &check_folder);`
  - `ViewerOptions::system_plugins` (bool) and `ViewerOptions::check_plugin_folder` (QString); `RunViewer` calls `MainWindow::notePluginCrash(name)` — Task 4 adds that function; in this task `RunViewer` keeps the name and Task 4 adds the call (see Step 8).
  - The test plugins under `${CMAKE_BINARY_DIR}/test-plugins/<name>/bin/64bit/<name>.dll`: `yavcu-test-ok` (registers the video filter `yavcu_test_filter`, a pass-through), `yavcu-test-fail` (its load returns false), `yavcu-test-crash` (ends the process with exit code 3).

- [ ] **Step 1: The test plugins.** `tests/test_plugins/CMakeLists.txt`:

```cmake
# Plan 14's test plugins, built for the plugin check and the ui check only: never copied into dist. Each goes to
# test-plugins/<name>/bin/64bit/<name>.dll, the layout of %ProgramData%\obs-studio\plugins.
function(yavcu_test_plugin name source)
  add_library(${name} MODULE ${source})
  target_link_libraries(${name} PRIVATE OBS::libobs)
  yavcu_common(${name})
  set(dir "${CMAKE_BINARY_DIR}/test-plugins/${name}/bin/64bit")
  # The generator expression keeps the Visual Studio generator from adding a per-configuration folder.
  set_target_properties(${name} PROPERTIES
    PREFIX ""
    OUTPUT_NAME ${name}
    LIBRARY_OUTPUT_DIRECTORY "${dir}$<0:>"
    RUNTIME_OUTPUT_DIRECTORY "${dir}$<0:>")
endfunction()
yavcu_test_plugin(yavcu-test-ok yavcu_test_ok.cpp)
yavcu_test_plugin(yavcu-test-fail yavcu_test_fail.cpp)
yavcu_test_plugin(yavcu-test-crash yavcu_test_crash.cpp)
```

`tests/test_plugins/yavcu_test_ok.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// A test plugin of plan 14's checks: it loads and registers one video filter that passes the picture through.
#include <obs-module.h>

OBS_DECLARE_MODULE()

namespace {

struct TestFilter {
	obs_source_t *source;
};

const char *TestFilterName(void *)
{
	return "YAVCU test filter";
}

void *TestFilterCreate(obs_data_t *, obs_source_t *source)
{
	return new TestFilter{source};
}

void TestFilterDestroy(void *data)
{
	delete static_cast<TestFilter *>(data);
}

void TestFilterRender(void *data, gs_effect_t *)
{
	obs_source_skip_video_filter(static_cast<TestFilter *>(data)->source);
}

} // namespace

bool obs_module_load(void)
{
	obs_source_info info = {};
	info.id = "yavcu_test_filter";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = TestFilterName;
	info.create = TestFilterCreate;
	info.destroy = TestFilterDestroy;
	info.video_render = TestFilterRender;
	obs_register_source(&info);
	return true;
}
```

`tests/test_plugins/yavcu_test_fail.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// A test plugin of plan 14's checks: its start-up fails, as a plugin's does that finds something it needs missing.
#include <obs-module.h>

OBS_DECLARE_MODULE()

bool obs_module_load(void)
{
	return false;
}
```

`tests/test_plugins/yavcu_test_crash.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// A test plugin of plan 14's checks: it ends the process while it loads, as a crashing plugin would. TerminateProcess
// instead of a real crash or abort(): the same sudden end, without Windows Error Reporting's window, which would block an
// unattended check.
#include <windows.h>
#include <obs-module.h>

OBS_DECLARE_MODULE()

bool obs_module_load(void)
{
	TerminateProcess(GetCurrentProcess(), 3);
	return false;
}
```

In `tests/CMakeLists.txt`, add at its end: `add_subdirectory(test_plugins)`.

- [ ] **Step 2: Build.** The three DLLs exist: `build\app\test-plugins\yavcu-test-ok\bin\64bit\yavcu-test-ok.dll` and the two others. If the generator puts them elsewhere, fix the output properties (not the check's paths).

- [ ] **Step 3: Write `src/app/plugin_start.h` and `.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
#include "core/settings.h"
#include "engine/engine.h"

// Plan 14's crash guard around the engine's start.

// <settings_folder>/plugin_loading.txt, with native separators.
QString PluginMarkerPath(const QString &settings_folder);
// Before the engine starts: a plugin_loading.txt left in settings_folder names the plugin that closed the program while it
// loaded at the last start. Its name is added to settings->plugins.crashed (when not there yet), the settings are saved at
// once to save_path (unless it is empty: saving is off this session), then the file is deleted. Returns the name; empty
// when there is no file, or when the file names no plugin (it is deleted too). *log gets a line for the engine's log
// (empty without a file).
QString TakePluginCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			      QString *log);
// The engine's plugin options: the marker in settings_folder, the [plugins] lists, and the folders to search (the check
// folder when not empty, else the system folders when system_folders).
yavcu::PluginLoadOptions PluginOptions(const QString &settings_folder, const yavcu::Settings &settings, bool system_folders,
				       const QString &check_folder);
```

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/plugin_start.h"
#include <QDir>
#include <QFile>
#include "core/plugin_list.h"

QString PluginMarkerPath(const QString &settings_folder)
{
	return QDir::toNativeSeparators(QDir(settings_folder).filePath(QStringLiteral("plugin_loading.txt")));
}

QString TakePluginCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			      QString *log)
{
	log->clear();
	const QString path = PluginMarkerPath(settings_folder);
	QFile file(path);
	if (!file.exists())
		return QString();
	QByteArray text;
	if (file.open(QIODevice::ReadOnly)) {
		text = file.readAll();
		file.close();
	}
	const QString name = QString::fromStdString(yavcu::PluginMarkerName(text.toStdString()));
	if (name.isEmpty()) {
		QFile::remove(path);
		*log = QStringLiteral("plugins: %1 named no plugin; it is deleted").arg(path);
		return QString();
	}
	if (!settings->plugins.crashed.contains(name, Qt::CaseInsensitive))
		settings->plugins.crashed.append(name);
	const bool saved = !save_path.isEmpty() && yavcu::SaveSettings(save_path, *settings);
	// Deleted only after the settings were saved: a crash before this line finds the file again at the next start.
	QFile::remove(path);
	*log = QStringLiteral("plugins: %1 closed the program while it was loading at the last start, so it is not loaded; %2")
		       .arg(name, saved ? QStringLiteral("[plugins] crashed is saved")
					: QStringLiteral("the settings cannot be saved this session"));
	return name;
}

yavcu::PluginLoadOptions PluginOptions(const QString &settings_folder, const yavcu::Settings &settings, bool system_folders,
				       const QString &check_folder)
{
	yavcu::PluginLoadOptions options;
	options.check_folder = QDir::toNativeSeparators(check_folder).toStdString();
	options.system_folders = system_folders && check_folder.isEmpty();
	options.marker_path = PluginMarkerPath(settings_folder).toStdString();
	for (const QString &name : settings.plugins.off)
		options.off.push_back(name.toStdString());
	for (const QString &name : settings.plugins.crashed)
		options.crashed.push_back(name.toStdString());
	return options;
}
```

- [ ] **Step 4: Write the plugin check, `src/app/plugin_check.h` and `.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

// yavcu --plugin-child <settings folder> <plugin folder> <rows file> (plan 14): loads the settings of the folder, takes a
// crash marker as the normal start does, starts the engine with the plugins of <plugin folder>, writes what it found to
// <rows file> and ends. Run by the plugin check only; needs no QApplication.
int RunPluginChild(const QString &settings_folder, const QString &plugin_folder, const QString &rows_path);
// yavcu --plugin-check <report> <test plugin folder>: runs the child several times with one temporary settings folder and
// checks the crash guard, the states and [plugins]. Needs the QApplication of main().
int RunPluginCheck(const QString &report_path, const QString &plugin_folder);
```

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/plugin_check.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>
#include <string>
#include "app/check_harness.h"
#include "app/plugin_start.h"
#include "core/plugin_list.h"
#include "core/settings.h"
#include "engine/engine.h"

using check::Check;
using check::Line;

int RunPluginChild(const QString &settings_folder, const QString &plugin_folder, const QString &rows_path)
{
	const QString ini = QDir(settings_folder).filePath(QStringLiteral("yavcu.ini"));
	yavcu::Settings settings;
	yavcu::LoadSettings(ini, &settings);
	QString marker_log;
	const QString taken = TakePluginCrashMarker(settings_folder, &settings, ini, &marker_log);
	const yavcu::PluginLoadOptions options = PluginOptions(settings_folder, settings, false, plugin_folder);

	QFile out(rows_path);
	if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return 4;
	yavcu::Engine engine;
	std::string error;
	if (!engine.start(QDir(settings_folder).filePath(QStringLiteral("yavcu.log")).toStdString(),
			  QDir(settings_folder).filePath(QStringLiteral("plugin_config")).toStdString(), &error, &options)) {
		out.write(QStringLiteral("engine error: %1\n").arg(QString::fromStdString(error)).toUtf8());
		return 5;
	}
	if (!marker_log.isEmpty())
		engine.log(marker_log.toStdString());
	QString text = QStringLiteral("marker taken: %1\n").arg(taken.isEmpty() ? QStringLiteral("(none)") : taken);
	for (const yavcu::PluginRow &row : engine.plugins()) {
		if (row.third_party())
			text += QStringLiteral("%1\t%2\n")
					.arg(QString::fromStdString(row.plugin.name), QString::fromStdString(yavcu::PluginStateText(row)));
	}
	text += QStringLiteral("filter yavcu_test_filter: %1\n")
			.arg(engine.hasSourceType("yavcu_test_filter") ? QStringLiteral("yes") : QStringLiteral("no"));
	out.write(text.toUtf8());
	out.close();
	engine.stop();
	return 0;
}

namespace {

struct ChildRun {
	bool finished = false;
	int code = -1;
	QStringList lines; // the rows file's lines
};

ChildRun RunChild(const QString &settings_folder, const QString &plugin_folder)
{
	const QString rows = QDir(settings_folder).filePath(QStringLiteral("rows.txt"));
	QFile::remove(rows);
	QProcess child;
	child.start(QCoreApplication::applicationFilePath(),
		    {QStringLiteral("--plugin-child"), settings_folder, plugin_folder, rows});
	ChildRun run;
	run.finished = child.waitForFinished(60000);
	if (!run.finished) {
		child.kill();
		child.waitForFinished(5000);
	}
	run.code = child.exitCode();
	QFile file(rows);
	if (file.open(QIODevice::ReadOnly))
		run.lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	return run;
}

// The state the child listed for a plugin; "(not listed)" when it did not.
QString StateIn(const ChildRun &run, const QString &name)
{
	for (const QString &line : run.lines) {
		if (line.startsWith(name + QLatin1Char('\t')))
			return line.mid(name.size() + 1);
	}
	return QStringLiteral("(not listed)");
}

QString MarkerName(const QString &settings_folder)
{
	QFile file(PluginMarkerPath(settings_folder));
	if (!file.open(QIODevice::ReadOnly))
		return QString();
	return QString::fromStdString(yavcu::PluginMarkerName(file.readAll().toStdString()));
}

void Print(const ChildRun &run, const QString &label)
{
	Line(QStringLiteral("%1: %2, exit code %3").arg(label, run.finished ? QStringLiteral("ended") : QStringLiteral("timed out")).arg(run.code));
	for (const QString &line : run.lines)
		Line(QStringLiteral("  %1").arg(line));
}

} // namespace

int RunPluginCheck(const QString &report_path, const QString &plugin_folder)
{
	if (!check::Open(report_path))
		return 1;
	Line(QStringLiteral("test plugins: %1").arg(QDir::toNativeSeparators(plugin_folder)));
	const QStringList names = {QStringLiteral("yavcu-test-crash"), QStringLiteral("yavcu-test-fail"), QStringLiteral("yavcu-test-ok")};
	bool built = true;
	for (const QString &name : names)
		built = built && QFileInfo::exists(QDir(plugin_folder).filePath(name + QStringLiteral("/bin/64bit/") + name + QStringLiteral(".dll")));
	Check(built, "the three test plugins are built");
	QTemporaryDir temp;
	Check(temp.isValid(), "a temporary settings folder");
	if (!built || !temp.isValid())
		return check::Finish();
	const QString folder = temp.path();
	const QString ini = QDir(folder).filePath(QStringLiteral("yavcu.ini"));
	const QString marker = PluginMarkerPath(folder);
	const QString closed = QStringLiteral("closed the program while loading");

	// Run 1: yavcu-test-crash is loaded first (the names are sorted) and ends the process.
	const ChildRun first = RunChild(folder, plugin_folder);
	Print(first, QStringLiteral("run 1"));
	Check(first.finished && first.code == 3, "run 1 ended inside yavcu-test-crash (exit code 3)");
	Check(MarkerName(folder) == QStringLiteral("yavcu-test-crash"), "run 1 left plugin_loading.txt naming yavcu-test-crash");

	// Run 2: the marker is taken, the plugin is held back, the others load.
	const ChildRun second = RunChild(folder, plugin_folder);
	Print(second, QStringLiteral("run 2"));
	Check(second.finished && second.code == 0, "run 2 started and ended normally");
	Check(second.lines.contains(QStringLiteral("marker taken: yavcu-test-crash")), "run 2 took the marker of yavcu-test-crash");
	Check(StateIn(second, QStringLiteral("yavcu-test-crash")) == closed, "run 2 lists yavcu-test-crash as closed the program while loading");
	Check(StateIn(second, QStringLiteral("yavcu-test-fail")) == QStringLiteral("failed to load: its start-up failed"),
	      "run 2 lists yavcu-test-fail as failed to load: its start-up failed");
	Check(StateIn(second, QStringLiteral("yavcu-test-ok")) == QStringLiteral("loaded"), "run 2 lists yavcu-test-ok as loaded");
	Check(second.lines.contains(QStringLiteral("filter yavcu_test_filter: yes")), "run 2 has yavcu-test-ok's filter type");
	Check(!QFileInfo::exists(marker), "run 2 left no plugin_loading.txt");
	yavcu::Settings saved;
	yavcu::LoadSettings(ini, &saved);
	Check(saved.plugins.crashed == QStringList({QStringLiteral("yavcu-test-crash")}), "yavcu.ini holds [plugins] crashed=yavcu-test-crash");

	// Run 3: turned off.
	saved.plugins.off = QStringList({QStringLiteral("yavcu-test-ok")});
	Check(yavcu::SaveSettings(ini, saved), "[plugins] off=yavcu-test-ok written");
	const ChildRun third = RunChild(folder, plugin_folder);
	Print(third, QStringLiteral("run 3"));
	Check(third.finished && third.code == 0, "run 3 started and ended normally");
	Check(third.lines.contains(QStringLiteral("marker taken: (none)")), "run 3 found no marker");
	Check(StateIn(third, QStringLiteral("yavcu-test-ok")) == QStringLiteral("turned off"), "run 3 lists yavcu-test-ok as turned off");
	Check(third.lines.contains(QStringLiteral("filter yavcu_test_filter: no")), "run 3 does not have yavcu-test-ok's filter type");
	Check(StateIn(third, QStringLiteral("yavcu-test-crash")) == closed, "run 3 still holds yavcu-test-crash back");

	// Run 4: ticking the crashed plugin in the dialog (its rule) tries it again, and the guard catches it again.
	std::vector<std::string> off;
	std::vector<std::string> crashed = {"yavcu-test-crash"};
	yavcu::ApplyPluginTicks({{"yavcu-test-crash", true}}, &off, &crashed);
	saved.plugins.off.clear();
	saved.plugins.crashed.clear();
	for (const std::string &name : crashed)
		saved.plugins.crashed.append(QString::fromStdString(name));
	Check(saved.plugins.crashed.isEmpty() && yavcu::SaveSettings(ini, saved), "ticking yavcu-test-crash clears [plugins] crashed");
	const ChildRun fourth = RunChild(folder, plugin_folder);
	Print(fourth, QStringLiteral("run 4"));
	Check(fourth.finished && fourth.code == 3, "run 4 tried yavcu-test-crash again and ended inside it");
	Check(MarkerName(folder) == QStringLiteral("yavcu-test-crash"), "run 4 left plugin_loading.txt naming yavcu-test-crash");
	const ChildRun fifth = RunChild(folder, plugin_folder);
	Print(fifth, QStringLiteral("run 5"));
	Check(fifth.finished && fifth.code == 0 && StateIn(fifth, QStringLiteral("yavcu-test-crash")) == closed,
	      "run 5 holds yavcu-test-crash back again");
	return check::Finish();
}
```

Add to `src/CMakeLists.txt` (yavcu), after `app/check_harness.h app/check_harness.cpp`: `app/plugin_start.h app/plugin_start.cpp app/plugin_check.h app/plugin_check.cpp`.

- [ ] **Step 5: Wire the modes in `src/app/main.cpp`.** Add `#include "app/plugin_check.h"`. In `PrintUsage`, change the ui-check line to `"       yavcu --ui-check <report> [test plugin folder]\n"` and add after the first-run line `"       yavcu --plugin-check <report> <test plugin folder>\n"`. At the top of `main`, before the `--live-check ... --sync-test` test, add:

```cpp
	// The plugin check's child (plan 14): no window and no QApplication; the working directory must be the program's folder
	// for libobs to find OBS's own plugins.
	if (argc == 5 && std::string(argv[1]) == "--plugin-child") {
		SetWorkingDirectoryToExe();
		return RunPluginChild(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]),
				      QString::fromLocal8Bit(argv[4]));
	}
```

(the child's three paths are absolute: the parent passes them so). Add `const bool plugin_check = mode == "--plugin-check" && argc == 4;` beside the other mode flags, include it in the "not a complete mode" test, and change `ui_check` to `mode == "--ui-check" && (argc == 3 || argc == 4)`. After the report path is resolved (before `SetWorkingDirectoryToExe();`), resolve the folder argument of both:

```cpp
	std::string test_plugin_folder; // --plugin-check and --ui-check: the test plugins (plan 14)
	if ((plugin_check || (ui_check && argc == 4)) && !FullPath(argv[3], &test_plugin_folder)) {
		std::fprintf(stderr, "The test plugin folder %s could not be resolved.\n", argv[3]);
		return 2;
	}
```

After `yavcu::ApplyTheme(yavcu::Settings{}.dark_mode);` add:

```cpp
	if (plugin_check)
		return RunPluginCheck(QString::fromStdString(report), QString::fromStdString(test_plugin_folder));
```

(Task 4 uses `test_plugin_folder` for the ui check.)

- [ ] **Step 6: The ctest entry.** In `tests/CMakeLists.txt`, after the `ui` entry:

```cmake
add_test(NAME plugins
  COMMAND yavcu --plugin-check "${CMAKE_BINARY_DIR}/plugin-check-report.txt" "${CMAKE_BINARY_DIR}/test-plugins"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
# Five starts of the engine as a child process, each a few seconds.
set_tests_properties(plugins PROPERTIES TIMEOUT 120)
```

- [ ] **Step 7: Build and run `plugins`.** `& $CTest --test-dir build\app -C RelWithDebInfo -R '^plugins$' --output-on-failure`. Expected: `RESULT: PASS`; `build\app\plugin-check-report.txt` shows runs 1 and 4 with exit code 3 and runs 2, 3, 5 with their rows. No window opens (the child has none; the check's QApplication shows none).

- [ ] **Step 8: The normal start takes the marker and loads the system folders.** In `src/app/viewer.h`, `ViewerOptions`, add:

```cpp
	bool system_plugins = false;  // the normal start: third-party plugins of %ProgramData% and the installed OBS (plan 14)
	QString check_plugin_folder;  // checks only: a plugin folder searched instead (empty: none)
```

In `src/app/viewer.cpp`, add `#include "app/plugin_start.h"` and move the loading of the settings before the engine's start, so the engine gets the `[plugins]` lists and a crash marker is taken first. The new order in `RunViewer` (replace from `yavcu::Engine engine;` through the line `engine.log("settings: yavcu.ini had " ...` block; the rest of the block, from `if (options.force_muted)` on, stays as it is but inside the same scope):

```cpp
	// The settings first (plan 14): the plugins the engine loads depend on them, and a plugin that closed the program while
	// it loaded at the last start is recorded before anything is loaded again.
	const bool existed = QFileInfo::exists(settings_path);
	yavcu::Settings settings;
	QStringList warnings;
	yavcu::LoadResult loaded = yavcu::LoadSettings(settings_path, &settings, &warnings);
	bool migrated = false;
	bool legacy_unreadable = false;
	if (loaded == yavcu::LoadResult::Missing && !options.legacy_settings_path.isEmpty()) {
		migrated = yavcu::LoadLegacyJsonSettings(options.legacy_settings_path, &settings);
		legacy_unreadable = !migrated && QFileInfo::exists(options.legacy_settings_path);
	}
	// A file with unusable lines is copied before anything writes it (the crash marker may save at once).
	const bool bad_lines = loaded == yavcu::LoadResult::Loaded && !warnings.isEmpty();
	const bool kept = bad_lines && yavcu::KeepCopyOfSettingsFile(settings_path);
	// An unreadable file must not be overwritten: an empty path turns saving off.
	const bool unreadable = loaded == yavcu::LoadResult::Unreadable;
	const bool no_saving = unreadable || legacy_unreadable;
	const QString save_path = no_saving ? QString() : settings_path;
	QString marker_log;
	const QString crashed_plugin = TakePluginCrashMarker(settings_folder.path(), &settings, save_path, &marker_log);
	const yavcu::PluginLoadOptions plugin_options =
		PluginOptions(settings_folder.path(), settings, options.system_plugins, options.check_plugin_folder);

	yavcu::Engine engine;
	std::string error;
	if (!engine.start(log_path.toStdString(), folder.filePath(QStringLiteral("plugin_config")).toStdString(), &error,
			  &plugin_options)) {
		if (window_report) {
			window_report->engine_error = QString::fromStdString(error);
			return 1;
		}
		QMessageBox::critical(nullptr, QApplication::applicationName(),
				      QString::fromStdString(error) + QStringLiteral("\n\nThe log is at ") + log_path);
		return 1;
	}

	// The shader cache tells its problems in the engine's log. The folder was set before the engine started: what the cache
	// told before this line was kept and is logged now.
	yavcu::SetShaderCacheLog([&engine](const std::string &text) { engine.log(text); });
	if (!marker_log.isEmpty())
		engine.log(marker_log.toStdString());

	int result = 0;
	{
		if (legacy_unreadable)
			engine.log("settings: settings.json exists but could not be read: " +
				   options.legacy_settings_path.toStdString());
		for (const QString &warning : warnings)
			engine.log("settings: " + warning.toStdString());
		if (migrated)
			engine.log("settings: no yavcu.ini; the settings were read from " +
				   options.legacy_settings_path.toStdString());
		if (bad_lines)
			engine.log("settings: yavcu.ini had " + std::to_string(warnings.size()) + " unusable lines; " +
				   (kept ? "a copy is kept as yavcu.ini.bad" : "a copy could not be kept"));
```

Remove the now-duplicate declarations further down (`const bool unreadable = ...`, `const bool no_saving = ...`) and keep `MainWindow window(engine, settings, no_saving ? QString() : settings_path, ...)` as it is. Keep `crashed_plugin` for Task 4 (it adds `if (!crashed_plugin.isEmpty()) window.notePluginCrash(crashed_plugin);` after `window.show();`); until then mark it `(void)crashed_plugin;` with a comment `// Task 4 shows the notice.` — or, if you prefer, leave the variable unused only if `/W4` stays clean. In `src/app/main.cpp`, the normal start sets `options.system_plugins = true;` beside `options.settings_folder = ...`. The first-run check leaves both new options at their defaults (no third-party plugin).

- [ ] **Step 9: Build and run all checks except live and first-run** (`.\build.bat`). Expected: `unit`, `plugins`, `selftest`, `ui`, `frc` pass; `engine` only its known lines. Do not run the normal viewer: the viewer change is checked by the review and by the owner.

- [ ] **Step 10: Commit.**

```bash
git add tests/test_plugins tests/CMakeLists.txt src/app/plugin_start.h src/app/plugin_start.cpp src/app/plugin_check.h src/app/plugin_check.cpp src/app/main.cpp src/app/viewer.h src/app/viewer.cpp src/CMakeLists.txt
git commit -m "Plugins: test plugins, the crash marker taken before the engine starts, the plugin check"
```

---

### Task 4: Help > Plugins..., the crash notice, the ui check, HANDOFF

**Files:**
- Create: `src/ui/plugins_dialog.h`, `src/ui/plugins_dialog.cpp`, `src/app/ui_check_plugins.cpp`
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp` (the poll), `src/ui/main_window_menus.cpp`, `src/ui/main_window_notices.cpp`, `src/app/viewer.cpp`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `src/app/ui_check_sections.h`, `src/app/main.cpp`, `src/CMakeLists.txt` (yavcu: `ui/plugins_dialog.h ui/plugins_dialog.cpp` after `ui/frame_rate_limit_dialog.h ui/frame_rate_limit_dialog.cpp`; `app/ui_check_plugins.cpp` after `app/ui_check_preview.cpp`), `tests/CMakeLists.txt` (the ui entry's argument), `HANDOFF.md`

**Interfaces:**
- Consumes: Tasks 1-3 (`PluginRow`, `PluginStateText`, `ApplyPluginTicks`, `PluginSettings`, `Engine::plugins()`, `PluginLoadOptions`, `test_plugin_folder` in `main.cpp`, `crashed_plugin` in `RunViewer`).
- Produces: `PluginsDialog`; `MainWindow::applyPluginSettings(const yavcu::PluginSettings &)`, `MainWindow::notePluginCrash(const QString &)`, `static QString MainWindow::pluginCrashNoticeText(const QString &)`; `uicheck::CheckPlugins(yavcu::Engine &, MainWindow &, bool test_plugins)`; `UiCheckOptions::test_plugins`.

- [ ] **Step 1: Write the ui check section first** (it fails to build until the rest exists). `src/app/ui_check_plugins.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's Plugins section (plan 14): Help > Plugins..., its dialog by keyboard, and the crash notice.
#include <QAction>
#include <QApplication>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <functional>
#include <memory>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/plugin_list.h"
#include "engine/engine.h"
#include "ui/main_window.h"
#include "ui/plugins_dialog.h"

using check::Check;
using check::Line;
using namespace yavcu;

namespace {

const PluginRow *RowOf(const std::vector<PluginRow> &rows, const char *name)
{
	for (const PluginRow &row : rows) {
		if (row.plugin.name == name)
			return &row;
	}
	return nullptr;
}

int TableRowOf(const QTableWidget &table, const QString &name)
{
	for (int r = 0; r < table.rowCount(); ++r) {
		if (table.item(r, 1) && table.item(r, 1)->text() == name)
			return r;
	}
	return -1;
}

void PressSpace(QTableWidget *table)
{
	QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
	QApplication::sendEvent(table, &press);
	QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
	QApplication::sendEvent(table, &release);
}

// Untick yavcu-test-ok in a dialog (its row made current, Space).
void UntickOk(PluginsDialog &dialog)
{
	QTableWidget *table = dialog.findChild<QTableWidget *>(QStringLiteral("pluginTable"));
	const int row = table ? TableRowOf(*table, QStringLiteral("yavcu-test-ok")) : -1;
	if (row < 0)
		return;
	table->setCurrentCell(row, 1);
	PressSpace(table);
}

// Triggers Help > Plugins...; while its dialog is open, `act` changes it, then it is accepted (ok) or rejected. A dialog that
// did not appear where expected is closed after 5 s, so the check cannot hang.
bool RunDialog(MainWindow &window, QAction *action, const std::function<void(PluginsDialog &)> &act, bool ok)
{
	// Shared and copied: if no dialog opened, the timer fires after this function has returned.
	const std::shared_ptr<bool> seen = std::make_shared<bool>(false);
	QTimer::singleShot(300, &window, [seen, act, ok] {
		PluginsDialog *dialog = qobject_cast<PluginsDialog *>(QApplication::activeModalWidget());
		if (!dialog)
			return;
		*seen = true;
		act(*dialog);
		if (ok)
			dialog->accept();
		else
			dialog->reject();
	});
	QTimer::singleShot(5000, &window, [&window] {
		for (PluginsDialog *dialog : window.findChildren<PluginsDialog *>())
			dialog->reject();
	});
	action->trigger();
	return *seen;
}

} // namespace

namespace uicheck {

void CheckPlugins(Engine &engine, MainWindow &window, bool test_plugins)
{
	Line(QStringLiteral("plugins:"));
	QMenu *help = window.findChild<QMenu *>(QStringLiteral("helpMenu"));
	QAction *action = window.findChild<QAction *>(QStringLiteral("plugins"));
	Check(help && EntryTexts(*help) == QStringList({QStringLiteral("&About"), QStringLiteral("&Plugins..."),
							QStringLiteral("Open &Log Folder")}),
	      "the Help menu holds About, Plugins... and Open Log Folder");
	QStringList keys;
	Check(help && UniqueKeys(EntryTexts(*help), &keys), QStringLiteral("the Help menu's access keys are unique: %1").arg(keys.join(QStringLiteral(", "))));
	Check(action != nullptr, "Help > Plugins... has the object name plugins");

	const std::vector<PluginRow> &rows = engine.plugins();
	for (const PluginRow &row : rows)
		Line(QStringLiteral("  %1: %2").arg(QString::fromStdString(row.plugin.name), QString::fromStdString(PluginStateText(row))));
	const PluginRow *dshow = RowOf(rows, "win-dshow");
	const PluginRow *frontend = RowOf(rows, "frontend-tools");
	Check(dshow && !dshow->third_party() && dshow->state == PluginState::Loaded, "win-dshow is listed as OBS's own and loaded");
	Check(frontend && frontend->state == PluginState::ObsNotUsed, "frontend-tools is listed as OBS's own, not used");
	Check(test_plugins, "the test plugins were given (the ui check runs through ctest with build\\app\\test-plugins)");
	if (!help || !action || !test_plugins)
		return;
	const PluginRow *crash = RowOf(rows, "yavcu-test-crash");
	const PluginRow *fail = RowOf(rows, "yavcu-test-fail");
	const PluginRow *ok = RowOf(rows, "yavcu-test-ok");
	Check(crash && crash->state == PluginState::Crashed, "yavcu-test-crash is held back as crashed");
	Check(fail && fail->state == PluginState::FailedToLoad, "yavcu-test-fail failed to load");
	Check(ok && ok->state == PluginState::Loaded, "yavcu-test-ok is loaded");
	if (!crash || !fail || !ok)
		return;

	// The dialog by itself: its controls, names, ticks and Space.
	{
		PluginsDialog dialog(rows, window.settings().plugins, &window);
		QTableWidget *table = dialog.findChild<QTableWidget *>(QStringLiteral("pluginTable"));
		QLabel *note = dialog.findChild<QLabel *>(QStringLiteral("pluginsNote"));
		QDialogButtonBox *buttons = dialog.findChild<QDialogButtonBox *>();
		Check(table && note && buttons, "the dialog has its table, its note and OK and Cancel");
		if (!table || !note || !buttons)
			return;
		Check(dialog.windowTitle() == QStringLiteral("Plugins"), "the dialog's title is Plugins");
		Check(table->rowCount() == (int)rows.size(), "the table has a row for every plugin");
		QStringList headers;
		for (int c = 0; c < table->columnCount(); ++c)
			headers << table->horizontalHeaderItem(c)->text();
		Check(headers == QStringList({QStringLiteral("Load"), QStringLiteral("Name"), QStringLiteral("Folder"), QStringLiteral("State")}),
		      "the columns are Load, Name, Folder, State");
		Check(table->accessibleName() == QStringLiteral("Plugins"), "the table's accessible name is Plugins");
		Check(note->text() == QStringLiteral("Changes apply when the program starts again."), "the note says changes apply at the next start");
		QPushButton *ok_button = buttons->button(QDialogButtonBox::Ok);
		Check(ok_button && ok_button->isDefault() && buttons->button(QDialogButtonBox::Cancel), "OK is the default button; Cancel is there");
		Check(dialog.focusWidget() == table, "the keyboard focus starts in the table");
		const int r_ok = TableRowOf(*table, QStringLiteral("yavcu-test-ok"));
		const int r_crash = TableRowOf(*table, QStringLiteral("yavcu-test-crash"));
		const int r_dshow = TableRowOf(*table, QStringLiteral("win-dshow"));
		Check(r_ok >= 0 && r_crash >= 0 && r_dshow >= 0, "the table lists yavcu-test-ok, yavcu-test-crash and win-dshow");
		if (r_ok < 0 || r_crash < 0 || r_dshow < 0)
			return;
		Check((table->item(r_ok, 0)->flags() & Qt::ItemIsUserCheckable) && table->item(r_ok, 0)->checkState() == Qt::Checked,
		      "yavcu-test-ok has a ticked Load box");
		Check(table->item(r_crash, 0)->checkState() == Qt::Unchecked, "yavcu-test-crash's Load box is not ticked");
		Check(table->item(r_crash, 3)->text() == QStringLiteral("closed the program while loading"), "yavcu-test-crash's state text");
		Check(table->item(r_ok, 0)->data(Qt::AccessibleTextRole).toString() == QStringLiteral("Load yavcu-test-ok"),
		      "a Load box's accessible text names its plugin");
		Check(!(table->item(r_dshow, 0)->flags() & Qt::ItemIsUserCheckable) && !table->item(r_dshow, 0)->data(Qt::CheckStateRole).isValid(),
		      "OBS's own rows have no Load box");
		table->setCurrentCell(r_ok, 1);
		PressSpace(table);
		Check(table->item(r_ok, 0)->checkState() == Qt::Unchecked, "Space on the Name column unticks yavcu-test-ok");
		table->setCurrentCell(r_crash, 3);
		PressSpace(table);
		Check(table->item(r_crash, 0)->checkState() == Qt::Checked, "Space on the State column ticks yavcu-test-crash");
		table->setCurrentCell(r_dshow, 1);
		PressSpace(table);
		Check(!table->item(r_dshow, 0)->data(Qt::CheckStateRole).isValid(), "Space on an OBS row changes nothing");
		const PluginSettings result = dialog.pluginSettings();
		Check(result.off.contains(QStringLiteral("yavcu-test-ok")) && !result.crashed.contains(QStringLiteral("yavcu-test-crash")),
		      "the dialog's result turns yavcu-test-ok off and tries yavcu-test-crash again");
	}

	// Through the menu entry: Cancel changes nothing, OK stores the lists and says so.
	const PluginSettings before = window.settings().plugins;
	Check(RunDialog(window, action, UntickOk, false), "Help > Plugins... opened its dialog (Cancel)");
	Check(window.settings().plugins == before, "Cancel leaves [plugins] as it was");
	window.clearMessagesForCheck();
	Check(RunDialog(window, action, UntickOk, true), "Help > Plugins... opened its dialog (OK)");
	Check(window.settings().plugins.off.contains(QStringLiteral("yavcu-test-ok")), "OK stores [plugins] off=yavcu-test-ok");
	Check(window.messagesForCheck().contains(QStringLiteral("Plugin changes apply when the program starts again.")),
	      "the status bar says the changes apply at the next start");
	window.applyPluginSettings(before);

	// The crash notice: recorded once for one call.
	const int from = (int)window.noticesForCheck().size();
	window.notePluginCrash(QStringLiteral("yavcu-test-crash"));
	check::RunFor(100);
	Check(NoticesWith(window, from, QStringLiteral("The plugin yavcu-test-crash closed the program while it was loading")) == 1,
	      "the crash notice is recorded once");
	Check(MainWindow::pluginCrashNoticeText(QStringLiteral("x")) ==
		      QStringLiteral("The plugin x closed the program while it was loading, so it is not loaded any more. "
				     "Help > Plugins... can try it again."),
	      "the crash notice's text");
}

} // namespace uicheck
```

In `src/app/ui_check_sections.h`, after `CheckPreviewWindow`'s declaration:

```cpp
// Help > Plugins... (plan 14): the Help menu, OBS's own rows, the test plugins' rows (test_plugins: the ui check was given
// build\app\test-plugins; yavcu-test-crash is held back as crashed), the dialog's controls, names, ticks and Space, Cancel and
// OK through the menu entry, and the crash notice recorded once. Leaves [plugins] as it found it.
void CheckPlugins(yavcu::Engine &engine, MainWindow &window, bool test_plugins);
```

In `src/app/ui_check.h`, `UiCheckOptions`: `bool test_plugins = false; // the test plugins are loaded (plan 14; yavcu-test-crash listed as crashed)`. In `src/app/ui_check.cpp`, after `uicheck::CheckPreviewWindow(window);`: `uicheck::CheckPlugins(engine, window, options.test_plugins);`.

In `src/app/main.cpp`, the check engine's start becomes:

```cpp
	// The ui check loads the test plugins (plan 14), with yavcu-test-crash already held back: it would end the check.
	yavcu::PluginLoadOptions plugin_options;
	plugin_options.check_folder = test_plugin_folder;
	plugin_options.crashed = {"yavcu-test-crash"};
	plugin_options.marker_path = QDir::toNativeSeparators(QDir(folder).filePath(QStringLiteral("plugin_loading.txt"))).toStdString();
	const bool with_test_plugins = ui_check && !test_plugin_folder.empty();
	if (!engine.start(log_path.toStdString(), QDir(folder).filePath("plugin_config").toStdString(), &error,
			  with_test_plugins ? &plugin_options : nullptr)) {
```

and `options.test_plugins = with_test_plugins;` beside the other `options.` lines. In `tests/CMakeLists.txt`, the ui entry's command becomes `COMMAND yavcu --ui-check "${CMAKE_BINARY_DIR}/ui-check-report.txt" "${CMAKE_BINARY_DIR}/test-plugins"`.

- [ ] **Step 2: Build; it fails** (`PluginsDialog`, the window's functions are missing).

- [ ] **Step 3: Write the dialog.** `src/ui/plugins_dialog.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <vector>
#include "core/plugin_list.h"
#include "core/settings.h"

class QTableWidget;

// Help > Plugins... (plan 14): every plugin found, OBS's own and third-party, with its folder and state, and a Load tick for
// each third-party one that is not a duplicate. Changes apply at the next start. OK and Cancel.
class PluginsDialog : public QDialog {
	Q_OBJECT
public:
	PluginsDialog(const std::vector<yavcu::PluginRow> &rows, const yavcu::PluginSettings &current, QWidget *parent);
	// The [plugins] lists the dialog was opened with, with its ticks applied (yavcu::ApplyPluginTicks).
	yavcu::PluginSettings pluginSettings() const;

protected:
	// Space toggles the current row's Load tick, whichever column is current.
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	QTableWidget *table_;
	std::vector<yavcu::PluginRow> rows_;
	yavcu::PluginSettings current_;
};
```

`src/ui/plugins_dialog.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/plugins_dialog.h"
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <string>
#include <utility>

using namespace yavcu;

namespace {

QTableWidgetItem *TextItem(const QString &text)
{
	QTableWidgetItem *item = new QTableWidgetItem(text);
	item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
	return item;
}

} // namespace

PluginsDialog::PluginsDialog(const std::vector<PluginRow> &rows, const PluginSettings &current, QWidget *parent)
	: QDialog(parent), rows_(rows), current_(current)
{
	setWindowTitle(tr("Plugins"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QLabel *label = new QLabel(tr("&Plugins:"), this);
	table_ = new QTableWidget((int)rows_.size(), 4, this);
	table_->setObjectName(QStringLiteral("pluginTable"));
	table_->setAccessibleName(tr("Plugins"));
	table_->setHorizontalHeaderLabels({tr("Load"), tr("Name"), tr("Folder"), tr("State")});
	table_->verticalHeader()->hide();
	table_->setSelectionBehavior(QAbstractItemView::SelectRows);
	table_->setSelectionMode(QAbstractItemView::SingleSelection);
	table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table_->setTabKeyNavigation(false); // Tab leaves the table for the buttons
	label->setBuddy(table_);
	for (int r = 0; r < (int)rows_.size(); ++r) {
		const PluginRow &row = rows_[(size_t)r];
		const QString name = QString::fromStdString(row.plugin.name);
		QTableWidgetItem *load = TextItem(QString());
		if (row.has_tick()) {
			load->setFlags(load->flags() | Qt::ItemIsUserCheckable);
			const bool ticked = row.state != PluginState::TurnedOff && row.state != PluginState::Crashed;
			load->setCheckState(ticked ? Qt::Checked : Qt::Unchecked);
			load->setData(Qt::AccessibleTextRole, tr("Load %1").arg(name));
		}
		table_->setItem(r, 0, load);
		table_->setItem(r, 1, TextItem(name));
		table_->setItem(r, 2, TextItem(QDir::toNativeSeparators(QFileInfo(QString::fromStdString(row.plugin.bin_path)).absolutePath())));
		table_->setItem(r, 3, TextItem(QString::fromStdString(PluginStateText(row))));
	}
	table_->resizeColumnsToContents();
	table_->horizontalHeader()->setStretchLastSection(true);
	if (!rows_.empty())
		table_->setCurrentCell(0, 1);
	table_->installEventFilter(this);
	layout->addWidget(label);
	layout->addWidget(table_);
	QLabel *note = new QLabel(tr("Changes apply when the program starts again."), this);
	note->setObjectName(QStringLiteral("pluginsNote"));
	layout->addWidget(note);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(table_, ok);
	setTabOrder(ok, cancel);
	resize(900, 480);
	table_->setFocus();
}

PluginSettings PluginsDialog::pluginSettings() const
{
	std::vector<std::pair<std::string, bool>> ticks;
	for (int r = 0; r < (int)rows_.size(); ++r) {
		if (rows_[(size_t)r].has_tick())
			ticks.push_back({rows_[(size_t)r].plugin.name, table_->item(r, 0)->checkState() == Qt::Checked});
	}
	std::vector<std::string> off;
	std::vector<std::string> crashed;
	for (const QString &name : current_.off)
		off.push_back(name.toStdString());
	for (const QString &name : current_.crashed)
		crashed.push_back(name.toStdString());
	ApplyPluginTicks(ticks, &off, &crashed);
	PluginSettings out;
	for (const std::string &name : off)
		out.off.append(QString::fromStdString(name));
	for (const std::string &name : crashed)
		out.crashed.append(QString::fromStdString(name));
	return out;
}

bool PluginsDialog::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == table_ && event->type() == QEvent::KeyPress &&
	    static_cast<QKeyEvent *>(event)->key() == Qt::Key_Space) {
		QTableWidgetItem *load = table_->currentRow() >= 0 ? table_->item(table_->currentRow(), 0) : nullptr;
		if (load && (load->flags() & Qt::ItemIsUserCheckable))
			load->setCheckState(load->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
		return true;
	}
	return QDialog::eventFilter(watched, event);
}
```

- [ ] **Step 4: The window.** In `src/ui/main_window.h`, public (near `noticesForCheck`):

```cpp
	// Help > Plugins... (plan 14): stores the [plugins] lists (they apply at the next start) and says so on the status bar.
	void applyPluginSettings(const yavcu::PluginSettings &plugins);
	// Tells the owner that a plugin closed the program while it loaded at the last start: posted like the other notices,
	// recorded in a check's window. RunViewer calls it once at such a start.
	void notePluginCrash(const QString &name);
	static QString pluginCrashNoticeText(const QString &name);
```

private, beside the other pending flags: `QString plugin_crash_pending_; // the plugin of the crash notice that waits for a moment when it may open`.

In `src/ui/main_window_menus.cpp`, add `#include "ui/plugins_dialog.h"`; after `QMenu *help = menuBar()->addMenu(tr("&Help"));` add `help->setObjectName(QStringLiteral("helpMenu"));`; between the About action's `connect(...)` and `QAction *log_folder = ...` add:

```cpp
	QAction *plugins = help->addAction(tr("&Plugins..."));
	plugins->setObjectName(QStringLiteral("plugins"));
	connect(plugins, &QAction::triggered, this, [this] {
		PluginsDialog dialog(engine_.plugins(), settings_.plugins, this);
		if (dialog.exec() != QDialog::Accepted || dialog.pluginSettings() == settings_.plugins)
			return;
		applyPluginSettings(dialog.pluginSettings());
	});
```

and at the end of the file:

```cpp
void MainWindow::applyPluginSettings(const yavcu::PluginSettings &plugins)
{
	settings_.plugins = plugins;
	scheduleSave();
	feedback(tr("Plugin changes apply when the program starts again."));
}
```

In `src/ui/main_window_notices.cpp`, before `queueOlderNotices`:

```cpp
QString MainWindow::pluginCrashNoticeText(const QString &name)
{
	return tr("The plugin %1 closed the program while it was loading, so it is not loaded any more. "
		  "Help > Plugins... can try it again.")
		.arg(name);
}

void MainWindow::notePluginCrash(const QString &name)
{
	if (name.isEmpty())
		return;
	if (checks_only_) {
		notices_for_check_ << pluginCrashNoticeText(name);
		return;
	}
	// Posted like the other notices: RunViewer calls this before the event loop runs.
	plugin_crash_pending_ = name;
	queueOlderNotices();
}
```

In `queueOlderNotices`, add `&& plugin_crash_pending_.isEmpty()` to the "nothing waits" condition. In `showOlderNotice`, after the `gen_off_limit_notice_pending_` branch:

```cpp
	} else if (!plugin_crash_pending_.isEmpty()) {
		const QString name = plugin_crash_pending_;
		plugin_crash_pending_.clear();
		QMessageBox::information(this, tr("Plugin not loaded"), pluginCrashNoticeText(name));
	}
```

In `src/ui/main_window.cpp`, the poll's re-queue condition gets `|| !plugin_crash_pending_.isEmpty()`. In `src/app/viewer.cpp`, after `window.show();` (replacing Task 3's placeholder):

```cpp
		if (!crashed_plugin.isEmpty())
			window.notePluginCrash(crashed_plugin);
```

- [ ] **Step 5: Build and run `ui`.** Expected: the `plugins:` section passes; every earlier line as before (the Help menu's new entry changes no other check: if one compares the Help menu's entries, update it to the three entries and say so in the report). Then `.\build.bat`: all suites as before plus `plugins`.

- [ ] **Step 6: HANDOFF.md.** Change the state paragraph at the top: the branch `plan-14-plugins` holds plan 14 (not merged). Add a "Plan 14 (plugins)" paragraph after plan 13's, from the code: the two folders and the registry key; OBS's own plugins and `obs-vst3`; the duplicate and OBS-name rules; the crash guard (`plugin_loading.txt`, taken before the engine starts, `[plugins] crashed` saved at once, the notice and its title); Help > Plugins... (columns, states, ticks, Space, the note, OK and Cancel, the status message); the `[plugins]` keys; the checks (unit, engine lines, the `plugins` ctest entry with its five runs and the test plugins in `build\app\test-plugins`, the ui section; the ui check's new argument); the known limits: a plugin whose start-up failed stays in libobs's module list and gets libobs's post-load call; a crash after loading is not caught; Qt and the OBS frontend API are the program's (a plugin built for another Qt fails to load, one that needs OBS's main window gets empty answers). In "Next plans", item 1: plan 14 done on the branch; plan 15 (the filter windows) next. Add owner step 54: open Help > Plugins... (Alt+H, P) and read the list by keyboard (Space on a third-party row, Tab to OK); if a third-party OBS plugin is installed, its row says loaded; optionally install one (for example a filter plugin) into `%ProgramData%\obs-studio\plugins`, restart, and it is listed as loaded. Update the build figures (the suites' times) from this task's `.\build.bat`.

- [ ] **Step 7: Commit.**

```bash
git add src/ui/plugins_dialog.h src/ui/plugins_dialog.cpp src/ui/main_window.h src/ui/main_window.cpp src/ui/main_window_menus.cpp src/ui/main_window_notices.cpp src/app/viewer.cpp src/app/ui_check_plugins.cpp src/app/ui_check.h src/app/ui_check.cpp src/app/ui_check_sections.h src/app/main.cpp src/CMakeLists.txt tests/CMakeLists.txt HANDOFF.md
git commit -m "Plugins: Help > Plugins..., the crash notice, the ui check's Plugins section, HANDOFF"
```
