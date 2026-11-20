# Filter Windows Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Filters... and Audio > Filters... open a window each where the owner adds, ticks, renames, orders, removes and sets up OBS filters (OBS's own, third-party, VST) on the capture, with OBS's own properties panel compiled in, the filters saved in `filters.json` in OBS's format, and a crash guard that holds back a saved filter that closed the program while it was being set up.

**Architecture:** A pure core module (`core/filter_rules`) holds the rules: names, the Add menu's type rule, the libobs index of a moved filter between the program's hidden filters, the marker's text, the `[filters] crashed` items, the decision at start and the texts. The engine owns the user's filters apart from the capture source (`engine/filter_chain`), reads and writes `filters.json` through libobs's `obs_data` (`engine/filter_file`), attaches the filters to every new capture source after the frame tap and the sync beep, and runs every step that executes a filter's own set-up code under the marker file `filter_loading.txt`. The app takes a marker left by a crash before the filters are set up (`app/filter_start`). The UI compiles OBS's `shared/properties-view` in place into a static library and wraps it (`ui/filter_panel`) with this program's keyboard fixes; `ui/filters_window` is the window, owned by `MainWindow`. A filter check runs the program as a child process seven times with the test plugin's crash filter; the self-test and the ui check get a section each.

**Tech Stack:** C++20, MSVC `/W4`, Qt 6 widgets, libobs 33.0.1 (`obs_load_source`, `obs_save_source`, `obs_source_filter_add/remove/set_index`, `obs_enum_filter_types`, `gs_timer`), OBS's `shared/properties-view` (C++17, compiled from the vendored source), the repo's unit framework (`tests/check.h`), the engine check, the app's own checks.

**Spec:** `docs/superpowers/specs/2026-11-19-filters-and-plugins-design.md`, section "Plan 15: filter windows". Every statement in it is binding; read it before starting a task. Decisions this plan adds where the spec is silent, or adjusts it after the research below (binding too):

1. **The kind of each saved filter.** `filters.json` is `{"filters": [ ... ]}` with each entry exactly what `obs_save_source` writes for the filter, the video list first, then the audio list, each in its list's order (which is libobs's order of application: `obs_save_source` writes a source's filters from the end of its array, `obs.c` lines 2538-2545, and `obs_load_source` adds them back in that order, lines 2381-2394). The kind (video or audio window) is kept in the entry's `private_settings` as `"yavcu_kind": "video"` or `"audio"`, which `obs_save_source` writes (`obs.c` 2521) and `obs_load_source` reads back (2376-2379). Reason: the kind cannot be derived from a type that is not loaded, nor from a type with both flags (it is listed in both windows). An entry without the key is audio when its type is registered with `OBS_SOURCE_AUDIO` and without `OBS_SOURCE_VIDEO`, else video.
2. **A type that is not registered is never created.** `obs_source_create` with an unknown id makes a non-private *input* source ("Source ID not found", `owns_info_id`, `obs-source.c` 480-486), and `obs_source_filter_add` skips the compatibility check for exactly such sources (3146), so libobs would attach a dead input source to the capture. Such an entry is kept as read (an `obs_data` object) and written back unchanged; libobs never sees it. An entry whose type is registered but is not a filter type (`obs_enum_filter_types` does not list it) is treated the same way: a hand-edited file must not open a capture device.
3. **A step on a video filter ends after the graphics thread has ticked twice.** `obs_source_update` does not run a video source's `update`: it counts it and the graphics thread runs it at the next tick (`obs-source.c` 1124-1125, 1422-1423); most filters call `obs_source_update` from their `create`. So a guarded step that creates or updates a filter whose type has `OBS_SOURCE_VIDEO` deletes the marker only after two ticks of the graphics thread have started since the call (a tick callback counts them; at most 250 ms are waited). `filter_add` (`obs_source_filter_add`) and audio filters' `update` run on the calling thread, so those steps end when the call returns. A crash in a video filter's first draw within that wait is also blamed on the step.
4. **Every attach is guarded as "set up"**, not only the first capture's: a crash in `filter_add` when the capture changes later is the same crash, and the filter is held back at the next start.
5. **"Flushes".** The marker is written with `WriteFile`, so the text is Windows' before the step runs (a crash of the program cannot lose it); the steps "set up" and "add" also call `FlushFileBuffers` as plan 14 does. The step "change" does not: a slider sends a change many times a second, and `FlushFileBuffers` only guards against a crash of Windows itself.
6. **Access keys, checked against the menus and the window.** Video menu today: Frame &Generation (G), Frame Rate &Limit (L), &Keep Aspect Ratio (K), &VSync (V), &Crop... (C), &Scaling (S): `&Filters...` (F) is free; it is the last entry, after a separator. Audio menu today: &Output Device (O), Volume &Up (U), Volume &Down (D), &Mute (M), &Sync Offset... (S), Sync &Test (T): `&Filters...` (F) is free; last entry, after a separator; the Audio menu gets the object name `audioMenu`. The window: the list's label `&Filters:` (F), `&Add` (A), `&Remove` (R), `Move &Up` (U), `Move Do&wn` (W), `&Defaults` (D), `Close` (no key; Escape closes). The spec's `Try &Again` clashes with `&Add` (both A), so it is **`Try A&gain`** (G).
7. **The mouse wheel.** OBS's ignore-wheel widgets (`SliderIgnoreScroll`, `OBS::SpinBox`, `OBS::DoubleSpinBox`, `SpinBoxIgnoreScroll`) still take the wheel while they have the keyboard focus (`slider-ignorewheel.cpp`, `SpinBox.cpp` 201-208), and the panel's combo boxes are plain `QComboBox` (`properties-view.cpp` 661). So the panel filters the wheel on every spin box, slider and combo box it holds and scrolls the panel instead: the wheel never changes a value.
8. **The panel works on a copy.** OBS's filters window gives the panel the filter's own settings object (`OBSBasicFilters::UpdatePropertiesView`, `frontend/dialogs/OBSBasicFilters.cpp` 255-266), which the panel writes before any callback runs (`WidgetInfo::ControlChanged`). Here the panel gets a copy (the type's defaults with the filter's values applied), its "visual update" callback (called at once on every change, `properties-view.cpp` 2128-2134) sends the copy as JSON to `Engine::changeFilterSettings`, which runs `obs_source_update` under the step "change"; the 500 ms undo callback is not used, and deferred updates are turned off (`SetDeferrable(false)`), so every change applies at once. The filter's own settings, and so `filters.json`, change only inside the guarded update.
9. **OBS's texts and icons.** The panel asks Qt for OBS's translation keys (`tr("Basic.PropertiesWindow.NoProperties")` and 19 more, all of `properties-view.cpp`'s `tr()` calls); the program installs a translator that answers them with the English texts of `obs-studio/frontend/data/locale/en-US.ini`. The help icons (`:/res/images/help.svg`) are not shipped: the long description stays the tooltip and becomes the control's accessible description. `obs_frontend_is_theme_dark()` is answered by the shipped `obs-frontend-api.dll` (no frontend behind it: false). The editable list's buttons, which OBS draws with theme icons this program does not have, get the texts Add, Remove, Edit, Move Up, Move Down.
10. **How the panel is compiled.** `obs-studio/shared/properties-view` and the six helpers of `obs-studio/shared/qt` it needs (wrappers, plain-text-edit, vertical-scroll-area, slider-ignorewheel, icon-label, obs-spinbox) are INTERFACE libraries in OBS's tree; here their files are listed, in place (nothing copied, nothing under `obs-studio/` changed), in a static library `obs_properties_view` with AUTOMOC and OBS's own compiler options (`cmake/windows/compilerconfig.cmake`: C++17, `/W3 /utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor`, `NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS`), linked to `OBS::libobs`, `OBS::obs-frontend-api` (found in `obs-studio/build_x64/install-dev/cmake`) and `Qt6::Widgets`. The program's `/W4` is for its own code; `src/ui/filter_panel.cpp` includes OBS's headers under `#pragma warning(push, 3)`. OBS headers are allowed in `src/ui/filter_panel.cpp` besides `src/engine/` and `tests/test_plugins/`.
11. **Names.** Names are trimmed (spaces, tabs, line breaks) and compared exactly, as libobs's `obs_source_get_filter_by_name` does. An empty name is refused without a message. In `[filters] crashed` and in the marker, a name's `%`, `,`, CR and LF are written as `%25`, `%2C`, `%0D`, `%0A`. The marker is four lines: the step (`set up`, `add`, `change`), the kind (`video`, `audio`), the name, the type id.
12. **Rows that are not set up.** Rename and the tick work on set-up rows only; a greyed row can be selected, moved and removed. Removing a held-back row also removes its `[filters] crashed` item. The Remove button asks the same Yes/No box as Delete. Defaults has no confirmation box (OBS asks; the spec does not). The rename clash message: `A filter named <name> is already in the list.` (box title `Rename Filter`; recorded instead in a check's window). Remove box title `Remove Filter`. The panel's notes: `No filter is selected.`, `This filter's plugin is not loaded, so its settings cannot be shown here. They are kept, and the filter works again once its plugin loads.`, `This filter closed the program while it was being set up, so it is not used. Its settings are kept. Try Again sets it up again.`
13. **The file.** `filters.json` is written by the settings' save timer (500 ms after the last change, the spec's "about one second", the timer `yavcu.ini` uses) and when the main window closes, also in a check's window (to the file the check gave it). An unreadable file (not JSON, no `"filters"` array, or an entry without a string `name` and a `versioned_id`/`id`) is renamed to `filters.bad.json` (replacing an older one); when that rename fails, `filters.json` is not written that session. The notice (the spec gives no text), title `Filters not loaded`: `The file filters.json could not be read, so the program starts without filters. It is kept as filters.bad.json.`, or without the copy: `The file filters.json could not be read, so the program starts without filters, and filter changes are not saved in this session.` The other notices' titles: `Filter not used` (set up), `Filter not added` (add), `Filter settings not changed` (change); their texts are the spec's. `filters.json` is saved even when `yavcu.ini` cannot be (separate files).
14. **The checks' names.** The spec's "`--check filters`" is `yavcu.exe --filter-check <report> <test plugin folder>` (ctest entry `filters`, report `build\app\filter-check-report.txt`), with the child mode `--filter-child <settings folder> <plugin folder> <out file> <action>` (`start`, `retry`, `change-crash`). `yavcu_test_crash_filter` ends the process with `TerminateProcess(GetCurrentProcess(), 3)` (plan 14's reason: no Windows Error Reporting window) in its `create` and in its `update` while `crash` is true (the "change" crash needs the update). The children hold `yavcu-test-crash` back, as the ui check does.
15. **The engine check's pixels** are read from the newest frame the frame tap published (`FrameTap::pixelForCheck`, a one-pixel staging copy inside the graphics context).
16. **The self-test's graphics-card time.** libobs gives no per-filter time; a hidden effect filter `yavcu_filter_timer` (`OBS_SOURCE_CAP_DISABLED`) is attached outermost while timing is on and wraps the chain below it in `gs_timer` queries (read back eight frames later, so `gs_timer_get_data`, which waits, does not wait). The figure includes the capture's own drawing, so the self-test prints it with and without the three filters. The timer type is never listed.
17. **Window lifetime.** A filter window is created when it is opened and deleted when it is closed (`Qt::WA_DeleteOnClose`, its geometry stored first); the main window closes both before it saves at its own close. The window is a top-level window owned by the main window; in a check's window it is shown without activation.
18. **An audio filter on a source without sound** is not attached (libobs's `filter_compatible`, `obs-source.c` 3116-3125, refuses it silently); it stays in the list and is attached to the next source with sound. The test pattern of the checks has no sound.
19. **Unit tests of the file module** (`tests/test_filter_file.cpp`) link `yavcu_engine` for libobs's `obs_data` (no engine start; `obs.dll` is found through the `unit` entry's PATH).

## Global Constraints

- Work on branch `plan-15-filter-windows` (made from `master` in Task 1); never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20 for the program's code; OBS's panel files compile in their own library with OBS's options and no warning either. LF line endings. Every C++ file of the program starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Nothing under `obs-studio/` is touched: its files are compiled where they are. OBS headers only under `src/engine/`, `src/ui/filter_panel.cpp` and `tests/test_plugins/`.
- Implementers do not run the live or first-run check. Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility`, `dist\bin\64bit\yavcu.ini`, `dist\bin\64bit\filters.json`, `dist\bin\64bit\filters.bad.json`, `dist\bin\64bit\filter_loading.txt`, `dist\bin\64bit\plugin_loading.txt`, `dist\bin\64bit\shader-cache` or `dist\bin\64bit\shader-cache-checks`. Never put anything into `%ProgramData%\obs-studio` or the installed OBS's folder. Nothing is built into `dist` except what is built there today (`yavcu.exe`, `yavcu_engine_check.exe`).
- Texts, exactly: Video menu `&Filters...` (object name `videoFilters`), Audio menu `&Filters...` (object name `audioFilters`; the Audio menu's object name `audioMenu`). Window titles `Video Filters - Yet Another Video Capture Utility` and `Audio Filters - Yet Another Video Capture Utility`. The list's label `&Filters:`, the list's object name `filterList` and accessible names `Video filters` / `Audio filters`. Buttons `&Add` (`addFilter`, its menu `addFilterMenu`, entries `addFilterType_<type id>`), `&Remove` (`removeFilter`), `Move &Up` (`moveFilterUp`), `Move Do&wn` (`moveFilterDown`), `Try A&gain` (`retryFilter`), `&Defaults` (`filterDefaults`), `Close` (`closeFilters`). The panel: object name `filterSettings`, accessible name `Filter settings`; its note label `filterPanelNote`. Row texts `<name>`, `<name> (not available)`, `<name> (closed the program while starting)`. The Remove box `Remove the filter <name>?` (Yes and No, No the default). The notices of the spec and of decision 13.
- Files in the settings folder (where `yavcu.ini` is): `filters.json`, `filters.bad.json`, `filter_loading.txt`. `yavcu.ini` group `[filters]`: `video_window_geometry`, `audio_window_geometry` (base64, like the preview's) and `crashed` (comma-separated `video:<name>` / `audio:<name>`, items trimmed, empty items dropped).
- The filter types listed: those `obs_enum_filter_types` returns with `OBS_SOURCE_VIDEO` (video window) or `OBS_SOURCE_AUDIO` (audio window) in their output flags, without `OBS_SOURCE_CAP_DISABLED` or `OBS_SOURCE_DEPRECATED`, never `yavcu_frame_tap`, `yavcu_sync_beep` or `yavcu_filter_timer`; sorted by display name without case.
- Keyboard: every control reachable by Tab (the list, the buttons, the panel top to bottom, Defaults, Close); every panel control has an accessible name from its property's description; the wheel never changes a value; Escape closes the window; Space toggles the current row's tick; F2 renames; Delete removes after the Yes/No box; Ctrl+Up and Ctrl+Down move. The program sends no announcement to a screen reader (no `QAccessible` announcement event).
- The main window's behaviour, texts and checks stay as they are except the two new menu entries (the `ui` line that lists the Video menu's entries gets `Filters...` at its end). The preview window's menus do not get the entry. Do not weaken or remove an existing check or tolerance.
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A` and on the loopback recorder line (the machine's sound state); load- or desktop-dependent `selftest`/`ui` lines (the generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, "no window of the check took the keyboard focus", "... title bar is readable on screen", the menu keyboard focus, the engine's "no upstream gap ... in the phases without a canvas or source change") may fail once: rerun that entry once and report both runs. Any other failing line is the implementer's.
- Commit messages end with `Co-Authored-By: Claude <model> <noreply@anthropic.com>` with the implementer's own model name.
- Comments in plain full sentences, tabs, the surrounding code's style. New files go into `src/CMakeLists.txt` / `tests/CMakeLists.txt` next to their neighbours.

### Commands (PowerShell, repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Reports: `build\app\selftest-report.txt`, `build\app\ui-check-report.txt`, `build\app\plugin-check-report.txt`, `build\app\filter-check-report.txt`.
- Build only: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`.
- Unit tests: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^unit$' --output-on-failure` (the test exe run directly misses a DLL).
- One ctest entry: `& $CTest --test-dir build\app -C RelWithDebInfo -R '^(engine|plugins|filters|selftest|ui)$' --output-on-failure` (pick one).
- After a CMake file changed, the build step reconfigures by itself.

## File structure

| File | Task | Responsibility |
|---|---|---|
| `src/core/filter_rules.{h,cpp}` | 1 | Kinds, states, steps, rows, types; names; the Add menu's rule; moves and the libobs index; crashed items; the marker; the decision at start; texts |
| `src/core/settings.{h,cpp}` | 1 | `FilterSettings` and the `[filters]` keys |
| `tests/test_filter_rules.cpp`, `tests/test_settings.cpp` | 1 | Unit tests |
| `src/engine/filter_file.{h,cpp}` | 2 | `filters.json` read and write through `obs_data`; `filters.bad.json` |
| `src/engine/filter_chain.{h,cpp}` | 2 | The user's filters: ownership, attach and detach, the guarded steps, the timer filter |
| `src/engine/engine.{h,cpp}`, `src/engine/frame_tap.{h,cpp}` | 2 | `FilterSetup`, the engine's filter API; `FrameTap::pixelForCheck` |
| `tests/test_filter_file.cpp`, `tests/engine_check.cpp` | 2 | Unit tests of the file; engine check lines |
| `tests/test_plugins/yavcu_test_ok.cpp` | 3 | `yavcu_test_crash_filter` |
| `src/app/filter_start.{h,cpp}` | 3 | The marker taken before the filters are set up; the engine's filter setup |
| `src/app/filter_check.{h,cpp}`, `src/app/main.cpp`, `src/app/viewer.cpp` | 3 | The filter check and its child; the viewer loads the filters |
| `src/CMakeLists.txt` (`obs_properties_view`), `CMakeLists.txt` | 4 | OBS's panel compiled in |
| `src/ui/filter_panel.{h,cpp}` | 4 | The panel with the program's fixes |
| `src/app/ui_check_filters.cpp` (panel part), `ui_check_sections.h`, `ui_check.cpp` | 4 | The ui check's panel section |
| `src/ui/filters_window.{h,cpp}` | 5 | The window |
| `src/ui/main_window*.{h,cpp}`, `src/app/viewer.cpp` | 5 | Menus, ownership, saving, notices |
| `src/app/ui_check_filters.cpp` (windows part), `ui_check_video.cpp`, `ui_check.cpp`, `ui_check_sections.h` | 5 | The ui check's windows section |
| `src/app/selftest_filters.{h,cpp}`, `src/app/selftest.cpp` | 6 | The self-test's section |
| `HANDOFF.md` | 6 | Plan 15 paragraph, owner step 55 |

---

### Task 1: Core filter rules and the `[filters]` keys

**Files:**
- Create: `src/core/filter_rules.h`, `src/core/filter_rules.cpp`, `tests/test_filter_rules.cpp`
- Modify: `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/CMakeLists.txt` (yavcu_core, after `core/plugin_list.h core/plugin_list.cpp`), `tests/CMakeLists.txt` (after `test_plugin_list.cpp`)

**Interfaces:**
- Produces (exact, later tasks use them): everything in `core/filter_rules.h` below; `yavcu::FilterSettings { QByteArray video_window_geometry; QByteArray audio_window_geometry; QStringList crashed; }` and `Settings::filters`.

- [ ] **Step 0: Make the branch.** `git checkout -b plan-15-filter-windows` (from `master` at the commit of this plan).

- [ ] **Step 1: Write the failing tests.** Create `tests/test_filter_rules.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/filter_rules.h"

using namespace yavcu;

TEST(filter_names_unique)
{
	CHECK(UniqueFilterName("Color Correction", {}) == "Color Correction");
	CHECK(UniqueFilterName("Color Correction", {"Color Correction"}) == "Color Correction 2");
	CHECK(UniqueFilterName("Color Correction", {"Color Correction", "Color Correction 2"}) == "Color Correction 3");
	CHECK(UniqueFilterName("Color Correction", {"Color Correction 2"}) == "Color Correction");
	CHECK(UniqueFilterName("  Sharpen ", {"Sharpen"}) == "Sharpen 2");
	CHECK(UniqueFilterName("", {}) == "Filter");
	CHECK(UniqueFilterName("Gain", {"gain"}) == "Gain");
	CHECK(TrimmedFilterName("  My Filter \t") == "My Filter");
	CHECK(TrimmedFilterName(" \n ").empty());
	CHECK(FilterNameTaken({"A", "B"}, "B") && !FilterNameTaken({"A", "B"}, "b"));
}

TEST(filter_types_listed_and_sorted)
{
	const uint32_t video = 1, audio = 2, async = 4, deprecated = 1u << 8, disabled = 1u << 10;
	CHECK(ListedFilterType(FilterKind::Video, "color_filter_v2", video));
	CHECK(!ListedFilterType(FilterKind::Audio, "color_filter_v2", video));
	CHECK(ListedFilterType(FilterKind::Audio, "noise_suppress_filter_v2", audio));
	CHECK(ListedFilterType(FilterKind::Video, "async_delay_filter", video | async));
	CHECK(ListedFilterType(FilterKind::Video, "both", video | audio) && ListedFilterType(FilterKind::Audio, "both", video | audio));
	CHECK(!ListedFilterType(FilterKind::Video, "color_filter", video | disabled));
	CHECK(!ListedFilterType(FilterKind::Video, "old_filter", video | deprecated));
	// The program's own types are never listed, whatever their flags.
	CHECK(!ListedFilterType(FilterKind::Video, "yavcu_frame_tap", video | async));
	CHECK(!ListedFilterType(FilterKind::Audio, "yavcu_sync_beep", audio));
	CHECK(!ListedFilterType(FilterKind::Video, "yavcu_filter_timer", video));
	std::vector<FilterType> types = {{"b", "sharpen"}, {"a", "Color Correction"}, {"c", "Sharpen"}, {"d", "crop/pad"}};
	SortFilterTypes(&types);
	CHECK(types.size() == 4 && types[0].id == "a" && types[1].id == "d" && types[2].id == "b" && types[3].id == "c");
}

TEST(filter_moves)
{
	size_t to = 9;
	CHECK(MovedPosition(3, 1, -1, &to) && to == 0);
	CHECK(MovedPosition(3, 1, 1, &to) && to == 2);
	CHECK(!MovedPosition(3, 0, -1, &to));
	CHECK(!MovedPosition(3, 2, 1, &to));
	CHECK(!MovedPosition(3, 3, -1, &to));
	CHECK(!MovedPosition(3, 1, 2, &to));
}

TEST(filter_chain_index_with_hidden_filters)
{
	// libobs's array for a source with the frame tap and the sync beep (added first, so at its end), then the video list
	// [v0, v1, v2] and the audio list [a0], each added at index 0: [a0, v2, v1, v0, beep, tap].
	ChainLayout layout;
	layout.video = {true, true, true};
	layout.audio = {true};
	CHECK(ChainIndex(layout, FilterKind::Video, 0) == 3);
	CHECK(ChainIndex(layout, FilterKind::Video, 1) == 2);
	CHECK(ChainIndex(layout, FilterKind::Video, 2) == 1);
	CHECK(ChainIndex(layout, FilterKind::Audio, 0) == 0);
	// Never at or past the program's own filters (indexes 4 and 5 here), and never before the timer (outer) at index 0.
	layout.outer = 1;
	CHECK(ChainIndex(layout, FilterKind::Video, 0) == 4);
	CHECK(ChainIndex(layout, FilterKind::Audio, 0) == 1);
	// A row that is not attached (not available, held back, or an audio filter on a source without sound) has no index and
	// takes no place: [v2, v0, tap].
	layout.outer = 0;
	layout.video = {true, false, true};
	layout.audio = {false};
	CHECK(ChainIndex(layout, FilterKind::Video, 1) == -1);
	CHECK(ChainIndex(layout, FilterKind::Audio, 0) == -1);
	CHECK(ChainIndex(layout, FilterKind::Video, 0) == 1);
	CHECK(ChainIndex(layout, FilterKind::Video, 2) == 0);
	CHECK(ChainIndex(layout, FilterKind::Video, 3) == -1);
	// A move: [v0, v1] are attached as [v1, v0, tap]; after the rows are swapped, the moved filter (now row 0) belongs at index
	// 1, which the engine gives obs_source_filter_set_index; the other one follows into index 0 by itself.
	layout.video = {true, true};
	layout.audio = {};
	CHECK(ChainIndex(layout, FilterKind::Video, 0) == 1 && ChainIndex(layout, FilterKind::Video, 1) == 0);
}

TEST(filter_crashed_items)
{
	CHECK(CrashedFilterItem(FilterKind::Video, "Color Correction") == "video:Color Correction");
	CHECK(CrashedFilterItem(FilterKind::Audio, "Gain, loud 100%") == "audio:Gain%2C loud 100%25");
	FilterKind kind = FilterKind::Video;
	std::string name;
	CHECK(ParseCrashedFilterItem("audio:Gain%2C loud 100%25", &kind, &name) && kind == FilterKind::Audio &&
	      name == "Gain, loud 100%");
	CHECK(ParseCrashedFilterItem(" video: Sharpen ", &kind, &name) && kind == FilterKind::Video && name == "Sharpen");
	CHECK(!ParseCrashedFilterItem("Sharpen", &kind, &name));
	CHECK(!ParseCrashedFilterItem("picture:Sharpen", &kind, &name));
	CHECK(!ParseCrashedFilterItem("video:", &kind, &name));
	const std::vector<std::string> crashed = {"video:Crash Test", "audio:Gain%2C loud 100%25", "nonsense"};
	CHECK(IsFilterHeldBack(crashed, FilterKind::Video, "Crash Test"));
	CHECK(!IsFilterHeldBack(crashed, FilterKind::Audio, "Crash Test"));
	CHECK(IsFilterHeldBack(crashed, FilterKind::Audio, "Gain, loud 100%"));
	CHECK(WithoutCrashedFilter(crashed, FilterKind::Video, "Crash Test") ==
	      std::vector<std::string>({"audio:Gain%2C loud 100%25", "nonsense"}));
	CHECK(DecodeFilterName("100%") == "100%" && DecodeFilterName("a%0Ab") == "a\nb" && DecodeFilterName("%zz") == "%zz");
	CHECK(EncodeFilterName("a\r\nb") == "a%0D%0Ab");
}

TEST(filter_marker_steps)
{
	FilterMarker m;
	m.step = FilterStep::SetUp;
	m.kind = FilterKind::Video;
	m.name = "Crash Test";
	m.type_id = "yavcu_test_crash_filter";
	CHECK(FilterMarkerText(m) == "set up\nvideo\nCrash Test\nyavcu_test_crash_filter\n");
	FilterMarker back;
	CHECK(ParseFilterMarker(FilterMarkerText(m), &back) && back.step == FilterStep::SetUp && back.kind == FilterKind::Video &&
	      back.name == "Crash Test" && back.type_id == "yavcu_test_crash_filter");
	m.step = FilterStep::Add;
	m.kind = FilterKind::Audio;
	m.name = "Noise, 2";
	m.type_id = "noise_suppress_filter_v2";
	CHECK(FilterMarkerText(m) == "add\naudio\nNoise%2C 2\nnoise_suppress_filter_v2\n");
	CHECK(ParseFilterMarker(FilterMarkerText(m), &back) && back.step == FilterStep::Add && back.kind == FilterKind::Audio &&
	      back.name == "Noise, 2" && back.type_id == "noise_suppress_filter_v2");
	m.step = FilterStep::Change;
	CHECK(ParseFilterMarker(FilterMarkerText(m), &back) && back.step == FilterStep::Change);
	CHECK(ParseFilterMarker("change\r\nvideo\r\nSharpen\r\nsharpness_filter_v2\r\n", &back) && back.name == "Sharpen" &&
	      back.type_id == "sharpness_filter_v2");
	CHECK(!ParseFilterMarker("", &back));
	CHECK(!ParseFilterMarker("set up\nvideo\nSharpen\n", &back));
	CHECK(!ParseFilterMarker("crashed\nvideo\nSharpen\nsharpness_filter_v2\n", &back));
	CHECK(!ParseFilterMarker("set up\nvideo\n \nsharpness_filter_v2\n", &back));
}

TEST(filter_decision_at_start)
{
	FilterMarker m;
	m.kind = FilterKind::Video;
	m.name = "Crash Test";
	m.type_id = "yavcu_test_crash_filter";
	m.step = FilterStep::SetUp;
	CHECK(HeldBackItem(m) == "video:Crash Test"); // held back
	m.step = FilterStep::Add;
	CHECK(HeldBackItem(m).empty()); // it was never written to filters.json: nothing to hold back
	m.step = FilterStep::Change;
	CHECK(HeldBackItem(m).empty()); // the file holds the settings from before the change
	m.step = FilterStep::SetUp;
	m.kind = FilterKind::Audio;
	m.name = "Gain, loud";
	CHECK(HeldBackItem(m) == "audio:Gain%2C loud");
}

TEST(filter_texts)
{
	FilterRow row;
	row.name = "Sharpen";
	CHECK(FilterRowText(row) == "Sharpen");
	row.state = FilterState::NotAvailable;
	CHECK(FilterRowText(row) == "Sharpen (not available)");
	row.state = FilterState::HeldBack;
	CHECK(FilterRowText(row) == "Sharpen (closed the program while starting)");
	CHECK(FilterStateName(FilterState::Ready) == "ready" && FilterStateName(FilterState::NotAvailable) == "not available" &&
	      FilterStateName(FilterState::HeldBack) == "held back");
	CHECK(std::string(FilterKindName(FilterKind::Audio)) == "audio" && std::string(FilterStepName(FilterStep::SetUp)) == "set up");
	FilterMarker m;
	m.name = "Crash Test";
	m.type_id = "yavcu_test_crash_filter";
	m.step = FilterStep::SetUp;
	m.kind = FilterKind::Video;
	CHECK(FilterCrashNoticeText(m, "YAVCU test crash filter") ==
	      "The filter Crash Test closed the program while it was being set up, so it is not used. Its settings are kept. "
	      "Video > Filters... can try it again.");
	m.kind = FilterKind::Audio;
	CHECK(FilterCrashNoticeText(m, "x").find("Audio > Filters... can try it again.") != std::string::npos);
	m.step = FilterStep::Add;
	CHECK(FilterCrashNoticeText(m, "YAVCU test crash filter") ==
	      "The filter type YAVCU test crash filter closed the program while it was added.");
	CHECK(FilterCrashNoticeText(m, "") == "The filter type yavcu_test_crash_filter closed the program while it was added.");
	m.step = FilterStep::Change;
	CHECK(FilterCrashNoticeText(m, "x") == "The filter Crash Test closed the program when its settings were changed. The "
					      "settings from before the change are kept.");
	CHECK(FilterCrashNoticeTitle(FilterStep::SetUp) == "Filter not used" && FilterCrashNoticeTitle(FilterStep::Add) == "Filter not added" &&
	      FilterCrashNoticeTitle(FilterStep::Change) == "Filter settings not changed");
	CHECK(FilterFileNoticeTitle() == "Filters not loaded");
	CHECK(FilterFileNoticeText(true) ==
	      "The file filters.json could not be read, so the program starts without filters. It is kept as filters.bad.json.");
	CHECK(FilterFileNoticeText(false) == "The file filters.json could not be read, so the program starts without filters, and "
					     "filter changes are not saved in this session.");
}
```

Add to `tests/test_settings.cpp` (after `settings_plugin_lists_trim_and_drop_empty_items`):

```cpp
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
```

Add `test_filter_rules.cpp` to `tests/CMakeLists.txt` after `test_plugin_list.cpp` (the closing parenthesis moves to the new line).

- [ ] **Step 2: Run the unit tests; they fail to build** (`core/filter_rules.h` and `Settings::filters` are missing).

- [ ] **Step 3: Write `src/core/filter_rules.h`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

// The filter windows (plan 15): Video > Filters... and Audio > Filters... each keep one list of filters on the capture.
enum class FilterKind { Video, Audio };

// A row of a list. Ready: created (and attached to the capture while one runs). NotAvailable: its type is not registered (its
// plugin is turned off or missing), or libobs made no filter of it; its entry is kept as read. HeldBack: it closed the program
// while it was set up at an earlier start ([filters] crashed); its entry is kept as read.
enum class FilterState { Ready, NotAvailable, HeldBack };

// The steps the crash guard covers (filter_loading.txt).
enum class FilterStep { SetUp, Add, Change };

enum class FilterFileStatus { Missing, Loaded, Unreadable };

struct FilterRow {
	uint64_t id = 0;        // the engine's id of the filter in this run
	std::string name;
	std::string type_id;    // the versioned type id ("color_filter_v2")
	std::string type_name;  // the type's display name; the id when the type is not registered
	FilterState state = FilterState::Ready;
	bool enabled = true;    // the tick
};

struct FilterType {
	std::string id;   // versioned
	std::string name; // display name
};

const char *FilterKindName(FilterKind kind); // "video", "audio"
bool ParseFilterKind(const std::string &text, FilterKind *kind);
const char *FilterStepName(FilterStep step); // "set up", "add", "change"
bool ParseFilterStep(const std::string &text, FilterStep *step);

// Names. A name is trimmed (spaces, tabs and line breaks at both ends); an empty one is no name. Names compare exactly.
std::string TrimmedFilterName(const std::string &text);
bool FilterNameTaken(const std::vector<std::string> &names, const std::string &name);
// A new filter's name: base (trimmed; "Filter" when empty) when it is free, else "base 2", "base 3", ... the first that is free.
std::string UniqueFilterName(const std::string &base, const std::vector<std::string> &names);

// The Add menu: sorted by display name without case, then by id.
void SortFilterTypes(std::vector<FilterType> *types);
// Whether a type belongs in a window's Add menu. output_flags are libobs's OBS_SOURCE_* bits (passed as a number, so this file
// needs no OBS header): video (1 << 0) for the video window, audio (1 << 1) for the audio window, and neither CAP_DISABLED
// (1 << 10, also CAP_OBSOLETE) nor DEPRECATED (1 << 8). The program's own types (yavcu_frame_tap, yavcu_sync_beep,
// yavcu_filter_timer) are never listed.
bool ListedFilterType(FilterKind kind, const std::string &id, uint32_t output_flags);

// A move of a row by delta (-1 up, +1 down) in a list of count rows: false when it would leave the list.
bool MovedPosition(size_t count, size_t position, int delta, size_t *to);

// Which rows of the two lists are attached to the capture source, and how many of the program's filters were added after
// them (the self-test's timer). The program's own filters added before them (the frame tap, the sync beep) need no count:
// libobs inserts each added filter at index 0, so those stay at the end of the array, after every user filter.
struct ChainLayout {
	size_t outer = 0;
	std::vector<bool> video; // per row of the video list
	std::vector<bool> audio; // per row of the audio list
};
// The index obs_source_filter_set_index takes for the row at `position` of its kind's list, so that the attached user filters
// are in the order libobs would have after adding them one by one: the video list's in order, then the audio list's. -1 when
// that row is not attached (or does not exist).
int ChainIndex(const ChainLayout &layout, FilterKind kind, size_t position);

// [filters] crashed items and the marker: a name's '%', ',', CR and LF as %25, %2C, %0D and %0A.
std::string EncodeFilterName(const std::string &name);
std::string DecodeFilterName(const std::string &text);
std::string CrashedFilterItem(FilterKind kind, const std::string &name); // "video:<encoded name>"
bool ParseCrashedFilterItem(const std::string &item, FilterKind *kind, std::string *name);
bool IsFilterHeldBack(const std::vector<std::string> &crashed, FilterKind kind, const std::string &name);
std::vector<std::string> WithoutCrashedFilter(const std::vector<std::string> &crashed, FilterKind kind, const std::string &name);

// filter_loading.txt: the step, the kind, the (encoded) name and the type id, one per line.
struct FilterMarker {
	FilterStep step = FilterStep::SetUp;
	FilterKind kind = FilterKind::Video;
	std::string name;
	std::string type_id;
};
std::string FilterMarkerText(const FilterMarker &marker);
bool ParseFilterMarker(const std::string &text, FilterMarker *marker);
// The decision at start for a marker left by a crash: the [filters] crashed item it adds (the filter is held back) for the step
// "set up"; empty for "add" (the new filter was never written to filters.json) and "change" (filters.json holds the settings
// from before the change, which were set up at the last start).
std::string HeldBackItem(const FilterMarker &marker);

// Texts.
std::string FilterRowText(const FilterRow &row);    // "<name>", "<name> (not available)", "<name> (closed the program while starting)"
std::string FilterStateName(FilterState state);     // "ready", "not available", "held back" (the checks' output)
std::string FilterCrashNoticeTitle(FilterStep step);
// The notice for a marker taken at start; type_name is the type's display name (the id when empty) for the step "add".
std::string FilterCrashNoticeText(const FilterMarker &marker, const std::string &type_name);
std::string FilterFileNoticeTitle();
std::string FilterFileNoticeText(bool kept); // kept: the file was kept as filters.bad.json

} // namespace yavcu
```

- [ ] **Step 4: Write `src/core/filter_rules.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/filter_rules.h"
#include <algorithm>
#include <cctype>

namespace yavcu {

namespace {

constexpr uint32_t kVideoFlag = 1u << 0;        // OBS_SOURCE_VIDEO
constexpr uint32_t kAudioFlag = 1u << 1;        // OBS_SOURCE_AUDIO
constexpr uint32_t kDeprecatedFlag = 1u << 8;   // OBS_SOURCE_DEPRECATED
constexpr uint32_t kCapDisabledFlag = 1u << 10; // OBS_SOURCE_CAP_DISABLED (and OBS_SOURCE_CAP_OBSOLETE)

std::string Lower(const std::string &text)
{
	std::string out = text;
	std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return out;
}

std::string Trim(const std::string &text)
{
	const char *space = " \t\r\n";
	const size_t first = text.find_first_not_of(space);
	if (first == std::string::npos)
		return std::string();
	const size_t last = text.find_last_not_of(space);
	return text.substr(first, last - first + 1);
}

int HexValue(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

} // namespace

const char *FilterKindName(FilterKind kind)
{
	return kind == FilterKind::Audio ? "audio" : "video";
}

bool ParseFilterKind(const std::string &text, FilterKind *kind)
{
	const std::string key = Lower(Trim(text));
	if (key == "video") {
		*kind = FilterKind::Video;
		return true;
	}
	if (key == "audio") {
		*kind = FilterKind::Audio;
		return true;
	}
	return false;
}

const char *FilterStepName(FilterStep step)
{
	switch (step) {
	case FilterStep::SetUp:
		return "set up";
	case FilterStep::Add:
		return "add";
	case FilterStep::Change:
		return "change";
	}
	return "set up";
}

bool ParseFilterStep(const std::string &text, FilterStep *step)
{
	const std::string key = Lower(Trim(text));
	for (const FilterStep candidate : {FilterStep::SetUp, FilterStep::Add, FilterStep::Change}) {
		if (key == FilterStepName(candidate)) {
			*step = candidate;
			return true;
		}
	}
	return false;
}

std::string TrimmedFilterName(const std::string &text)
{
	return Trim(text);
}

bool FilterNameTaken(const std::vector<std::string> &names, const std::string &name)
{
	return std::find(names.begin(), names.end(), name) != names.end();
}

std::string UniqueFilterName(const std::string &base, const std::vector<std::string> &names)
{
	const std::string trimmed = Trim(base).empty() ? std::string("Filter") : Trim(base);
	if (!FilterNameTaken(names, trimmed))
		return trimmed;
	for (int n = 2;; ++n) {
		const std::string candidate = trimmed + " " + std::to_string(n);
		if (!FilterNameTaken(names, candidate))
			return candidate;
	}
}

void SortFilterTypes(std::vector<FilterType> *types)
{
	std::sort(types->begin(), types->end(), [](const FilterType &a, const FilterType &b) {
		const std::string la = Lower(a.name);
		const std::string lb = Lower(b.name);
		return la != lb ? la < lb : a.id < b.id;
	});
}

bool ListedFilterType(FilterKind kind, const std::string &id, uint32_t output_flags)
{
	if (id == "yavcu_frame_tap" || id == "yavcu_sync_beep" || id == "yavcu_filter_timer")
		return false;
	if (output_flags & (kDeprecatedFlag | kCapDisabledFlag))
		return false;
	return (output_flags & (kind == FilterKind::Video ? kVideoFlag : kAudioFlag)) != 0;
}

bool MovedPosition(size_t count, size_t position, int delta, size_t *to)
{
	if (position >= count || (delta != -1 && delta != 1))
		return false;
	if (delta < 0 && position == 0)
		return false;
	if (delta > 0 && position + 1 >= count)
		return false;
	*to = delta < 0 ? position - 1 : position + 1;
	return true;
}

int ChainIndex(const ChainLayout &layout, FilterKind kind, size_t position)
{
	const std::vector<bool> &own = kind == FilterKind::Video ? layout.video : layout.audio;
	if (position >= own.size() || !own[position])
		return -1;
	const size_t video_attached = (size_t)std::count(layout.video.begin(), layout.video.end(), true);
	const size_t audio_attached = (size_t)std::count(layout.audio.begin(), layout.audio.end(), true);
	const size_t before = (size_t)std::count(own.begin(), own.begin() + (std::ptrdiff_t)position, true);
	// The filter's place in the order of additions: the attached video rows first, then the attached audio rows. The last one
	// added is at index 0, after the outer filters.
	const size_t added = (kind == FilterKind::Video ? 0 : video_attached) + before;
	return (int)(layout.outer + (video_attached + audio_attached - 1 - added));
}

std::string EncodeFilterName(const std::string &name)
{
	std::string out;
	for (const char c : name) {
		switch (c) {
		case '%':
			out += "%25";
			break;
		case ',':
			out += "%2C";
			break;
		case '\r':
			out += "%0D";
			break;
		case '\n':
			out += "%0A";
			break;
		default:
			out += c;
		}
	}
	return out;
}

std::string DecodeFilterName(const std::string &text)
{
	std::string out;
	for (size_t i = 0; i < text.size(); ++i) {
		if (text[i] == '%' && i + 2 < text.size() && HexValue(text[i + 1]) >= 0 && HexValue(text[i + 2]) >= 0) {
			out += (char)(HexValue(text[i + 1]) * 16 + HexValue(text[i + 2]));
			i += 2;
		} else {
			out += text[i];
		}
	}
	return out;
}

std::string CrashedFilterItem(FilterKind kind, const std::string &name)
{
	return std::string(FilterKindName(kind)) + ":" + EncodeFilterName(name);
}

bool ParseCrashedFilterItem(const std::string &item, FilterKind *kind, std::string *name)
{
	const size_t colon = item.find(':');
	if (colon == std::string::npos)
		return false;
	FilterKind parsed = FilterKind::Video;
	if (!ParseFilterKind(item.substr(0, colon), &parsed))
		return false;
	const std::string decoded = DecodeFilterName(Trim(item.substr(colon + 1)));
	if (decoded.empty())
		return false;
	*kind = parsed;
	*name = decoded;
	return true;
}

bool IsFilterHeldBack(const std::vector<std::string> &crashed, FilterKind kind, const std::string &name)
{
	for (const std::string &item : crashed) {
		FilterKind k = FilterKind::Video;
		std::string n;
		if (ParseCrashedFilterItem(item, &k, &n) && k == kind && n == name)
			return true;
	}
	return false;
}

std::vector<std::string> WithoutCrashedFilter(const std::vector<std::string> &crashed, FilterKind kind, const std::string &name)
{
	std::vector<std::string> out;
	for (const std::string &item : crashed) {
		FilterKind k = FilterKind::Video;
		std::string n;
		if (ParseCrashedFilterItem(item, &k, &n) && k == kind && n == name)
			continue;
		out.push_back(item);
	}
	return out;
}

std::string FilterMarkerText(const FilterMarker &marker)
{
	return std::string(FilterStepName(marker.step)) + "\n" + FilterKindName(marker.kind) + "\n" + EncodeFilterName(marker.name) +
	       "\n" + marker.type_id + "\n";
}

bool ParseFilterMarker(const std::string &text, FilterMarker *marker)
{
	std::vector<std::string> lines;
	size_t start = 0;
	while (start <= text.size() && lines.size() < 4) {
		const size_t end = text.find('\n', start);
		lines.push_back(Trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start)));
		if (end == std::string::npos)
			break;
		start = end + 1;
	}
	if (lines.size() < 4)
		return false;
	FilterMarker parsed;
	if (!ParseFilterStep(lines[0], &parsed.step) || !ParseFilterKind(lines[1], &parsed.kind))
		return false;
	parsed.name = DecodeFilterName(lines[2]);
	parsed.type_id = lines[3];
	if (parsed.name.empty() || parsed.type_id.empty())
		return false;
	*marker = parsed;
	return true;
}

std::string HeldBackItem(const FilterMarker &marker)
{
	return marker.step == FilterStep::SetUp ? CrashedFilterItem(marker.kind, marker.name) : std::string();
}

std::string FilterRowText(const FilterRow &row)
{
	switch (row.state) {
	case FilterState::Ready:
		return row.name;
	case FilterState::NotAvailable:
		return row.name + " (not available)";
	case FilterState::HeldBack:
		return row.name + " (closed the program while starting)";
	}
	return row.name;
}

std::string FilterStateName(FilterState state)
{
	switch (state) {
	case FilterState::Ready:
		return "ready";
	case FilterState::NotAvailable:
		return "not available";
	case FilterState::HeldBack:
		return "held back";
	}
	return "ready";
}

std::string FilterCrashNoticeTitle(FilterStep step)
{
	switch (step) {
	case FilterStep::SetUp:
		return "Filter not used";
	case FilterStep::Add:
		return "Filter not added";
	case FilterStep::Change:
		return "Filter settings not changed";
	}
	return "Filter not used";
}

std::string FilterCrashNoticeText(const FilterMarker &marker, const std::string &type_name)
{
	switch (marker.step) {
	case FilterStep::SetUp:
		return "The filter " + marker.name +
		       " closed the program while it was being set up, so it is not used. Its settings are kept. " +
		       (marker.kind == FilterKind::Audio ? "Audio" : "Video") + " > Filters... can try it again.";
	case FilterStep::Add:
		return "The filter type " + (type_name.empty() ? marker.type_id : type_name) + " closed the program while it was added.";
	case FilterStep::Change:
		return "The filter " + marker.name +
		       " closed the program when its settings were changed. The settings from before the change are kept.";
	}
	return std::string();
}

std::string FilterFileNoticeTitle()
{
	return "Filters not loaded";
}

std::string FilterFileNoticeText(bool kept)
{
	return kept ? "The file filters.json could not be read, so the program starts without filters. It is kept as filters.bad.json."
		    : "The file filters.json could not be read, so the program starts without filters, and filter changes are not "
		      "saved in this session.";
}

} // namespace yavcu
```

Add `core/filter_rules.h core/filter_rules.cpp` to `yavcu_core` in `src/CMakeLists.txt` after the plugin_list line (the closing parenthesis moves to the new line).

- [ ] **Step 5: Add the `[filters]` keys.** In `src/core/settings.h`, after `struct PluginSettings`:

```cpp
// Video > Filters... and Audio > Filters... (plan 15, core/filter_rules.h): the two windows' places, and the filters that closed
// the program while they were set up ("video:<name>" or "audio:<name>", CrashedFilterItem); those are held back until Try Again.
struct FilterSettings {
	QByteArray video_window_geometry;
	QByteArray audio_window_geometry;
	QStringList crashed;
	bool operator==(const FilterSettings &) const = default;
};
```

and in `struct Settings`, after `PluginSettings plugins;`: `FilterSettings filters;`.

In `src/core/settings.cpp`, `ToIni`: append to the header comment text, after the `[plugins]` line's text (inside the same string literal sequence, before the closing `");`):

```cpp
				     "; [filters] video_window_geometry, audio_window_geometry: the places of Video > Filters... and Audio > Filters.... crashed: comma-separated video:<name> and audio:<name> of filters that closed the program while they were set up; they are not used until Try Again in their window.\n"
```

and after the two `[plugins]` `put(...)` lines, before `return out.toUtf8();`:

```cpp
	section("filters");
	put("video_window_geometry", QString::fromLatin1(s.filters.video_window_geometry.toBase64()));
	put("audio_window_geometry", QString::fromLatin1(s.filters.audio_window_geometry.toBase64()));
	put("crashed", s.filters.crashed.join(QLatin1Char(',')));
```

In `FromIni`, before its final `return s;`:

```cpp
	s.filters.video_window_geometry =
		QByteArray::fromBase64(r.text(QStringLiteral("filters.video_window_geometry"), QString()).toLatin1());
	s.filters.audio_window_geometry =
		QByteArray::fromBase64(r.text(QStringLiteral("filters.audio_window_geometry"), QString()).toLatin1());
	s.filters.crashed = r.names(QStringLiteral("filters.crashed"));
```

- [ ] **Step 6: Run the unit tests; all pass.** Expected: every `filter_*` test and the two new settings tests pass, `0 failures`.

- [ ] **Step 7: Commit.**

```bash
git add src/core/filter_rules.h src/core/filter_rules.cpp src/core/settings.h src/core/settings.cpp tests/test_filter_rules.cpp tests/test_settings.cpp src/CMakeLists.txt tests/CMakeLists.txt
git commit -m "Filters: core rules (names, types, moves, crashed items, marker, decision at start, texts) and the [filters] keys"
```

---

### Task 2: The engine's filter chain, `filters.json` and the guarded steps

**Files:**
- Create: `src/engine/filter_file.h`, `src/engine/filter_file.cpp`, `src/engine/filter_chain.h`, `src/engine/filter_chain.cpp`, `tests/test_filter_file.cpp`
- Modify: `src/engine/engine.h`, `src/engine/engine.cpp`, `src/engine/frame_tap.h`, `src/engine/frame_tap.cpp`, `src/CMakeLists.txt` (yavcu_engine: the four files after `engine/plugin_loader.h engine/plugin_loader.cpp`), `tests/CMakeLists.txt` (`test_filter_file.cpp` after `test_filter_rules.cpp`; `yavcu_tests` links `yavcu_engine` too), `tests/engine_check.cpp`

**Interfaces:**
- Consumes: Task 1's `core/filter_rules.h`.
- Produces:
  - `engine/filter_file.h`: `struct yavcu::SavedFilter { FilterKind kind; bool kind_saved; std::string name; std::string type_id; std::string json; };`, `FilterFileStatus ReadFilterFile(const std::string &path, std::vector<SavedFilter> *out);`, `std::string FilterFileText(const std::vector<std::string> &entries);`, `bool WriteFilterFile(const std::string &path, const std::vector<std::string> &entries);`, `std::string BadFilterFilePath(const std::string &path);`, `bool KeepBadFilterFile(const std::string &path);`.
  - `engine/engine.h`: `struct yavcu::FilterSetup { std::string file_path; std::string marker_path; std::vector<std::string> crashed; };` and on `Engine`: `FilterFileStatus loadFilters(const FilterSetup &setup, bool *kept_bad);`, `bool saveFilters(const std::string &path) const;`, `std::vector<FilterType> filterTypes(FilterKind kind) const;`, `std::string filterTypeName(const std::string &type_id) const;`, `std::vector<FilterRow> filters(FilterKind kind) const;`, `uint64_t addFilter(FilterKind kind, const std::string &type_id);`, `void removeFilter(uint64_t id);`, `bool renameFilter(uint64_t id, const std::string &name);`, `void setFilterEnabled(uint64_t id, bool enabled);`, `bool moveFilter(uint64_t id, int delta);`, `void changeFilterSettings(uint64_t id, const std::string &settings_json);`, `void resetFilterSettings(uint64_t id);`, `bool retryFilter(uint64_t id);`, `obs_source *filterSource(uint64_t id) const;` (with the global forward declaration `struct obs_source;`), `void setFilterTiming(bool on);`, `void filterTimingTotals(uint64_t *frames, uint64_t *total_ns) const;`, `std::vector<std::string> sourceFilterNamesForCheck() const;`, `std::string filterSettingsJsonForCheck(uint64_t id) const;`, `bool canvasPixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4]);`.
  - `FrameTap::pixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4])`.

- [ ] **Step 1: Write the failing unit tests.** Create `tests/test_filter_file.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// filters.json (plan 15): read and written through libobs's obs_data, without starting the engine.
#include "check.h"
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>
#include <string>
#include <vector>
#include "engine/filter_file.h"

using namespace yavcu;

namespace {

std::string PathIn(const QTemporaryDir &dir, const char *name)
{
	return QDir(dir.path()).filePath(QString::fromLatin1(name)).toStdString();
}

bool Write(const std::string &path, const QByteArray &bytes)
{
	QFile file(QString::fromStdString(path));
	return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

QByteArray Read(const std::string &path)
{
	QFile file(QString::fromStdString(path));
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

const char *const kColor = R"({"prev_ver":553648129,"name":"Color Correction","uuid":"6c1f0b46-0000-4000-8000-000000000001",)"
			   R"("id":"color_filter","versioned_id":"color_filter_v2","settings":{"gamma":0.5},"enabled":true,)"
			   R"("private_settings":{"yavcu_kind":"video"}})";
const char *const kNoise = R"({"name":"Noise Suppression","id":"noise_suppress_filter","versioned_id":"noise_suppress_filter_v2",)"
			   R"("settings":{"method":"speex"},"enabled":false,"private_settings":{"yavcu_kind":"audio"}})";
// A type no plugin registers, with a number beyond a double's exact range: kept exactly.
const char *const kUnknown = R"({"name":"Gone","id":"yavcu_no_such_filter","settings":{"strength":7,"big":9007199254740993},)"
			     R"("enabled":true})";

} // namespace

TEST(filter_file_missing)
{
	QTemporaryDir dir;
	std::vector<SavedFilter> saved = {SavedFilter{}};
	CHECK(ReadFilterFile(PathIn(dir, "filters.json"), &saved) == FilterFileStatus::Missing);
	CHECK(saved.empty());
}

TEST(filter_file_round_trip)
{
	QTemporaryDir dir;
	const std::string path = PathIn(dir, "filters.json");
	CHECK(WriteFilterFile(path, {kColor, kNoise, kUnknown}));
	std::vector<SavedFilter> saved;
	CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Loaded);
	CHECK(saved.size() == 3);
	if (saved.size() != 3)
		return;
	CHECK(saved[0].name == "Color Correction" && saved[0].type_id == "color_filter_v2" && saved[0].kind == FilterKind::Video &&
	      saved[0].kind_saved);
	CHECK(saved[1].name == "Noise Suppression" && saved[1].type_id == "noise_suppress_filter_v2" &&
	      saved[1].kind == FilterKind::Audio && saved[1].kind_saved);
	// An entry of a type no plugin registers is read as it is: its id is its type when it has no versioned_id; no kind saved.
	CHECK(saved[2].name == "Gone" && saved[2].type_id == "yavcu_no_such_filter" && !saved[2].kind_saved);
	CHECK(saved[2].json.find("9007199254740993") != std::string::npos);
	// Written again from what was read: the same entries.
	std::vector<std::string> entries;
	for (const SavedFilter &s : saved)
		entries.push_back(s.json);
	const std::string again = PathIn(dir, "again.json");
	CHECK(WriteFilterFile(again, entries));
	std::vector<SavedFilter> back;
	CHECK(ReadFilterFile(again, &back) == FilterFileStatus::Loaded && back.size() == 3);
	for (size_t i = 0; i < back.size() && i < saved.size(); ++i)
		CHECK(back[i].json == saved[i].json);
	// OBS's format: {"filters": [ ... ]}, in the order given.
	const QByteArray text = Read(path);
	CHECK(text.contains("\"filters\"") && text.indexOf("Color Correction") < text.indexOf("Noise Suppression") &&
	      text.indexOf("Noise Suppression") < text.indexOf("\"Gone\""));
	CHECK(FilterFileText({}).find("\"filters\"") != std::string::npos);
}

TEST(filter_file_unreadable)
{
	QTemporaryDir dir;
	const std::string path = PathIn(dir, "filters.json");
	std::vector<SavedFilter> saved;
	for (const char *bad : {"not json at all", "", "[1, 2]", R"({"filters": "none"})", R"({"other": []})",
				R"({"filters": [{"id": "color_filter"}]})", R"({"filters": [{"name": "No Type"}]})"}) {
		CHECK(Write(path, bad));
		CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Unreadable && saved.empty());
	}
	CHECK(Write(path, R"({"filters": []})"));
	CHECK(ReadFilterFile(path, &saved) == FilterFileStatus::Loaded && saved.empty());
	// Kept as filters.bad.json, replacing an older one.
	CHECK(Write(path, "broken"));
	const std::string bad = BadFilterFilePath(path);
	CHECK(QFileInfo(QString::fromStdString(bad)).fileName() == QStringLiteral("filters.bad.json"));
	CHECK(Write(bad, "older"));
	CHECK(KeepBadFilterFile(path));
	CHECK(!QFileInfo::exists(QString::fromStdString(path)));
	CHECK(Read(bad) == "broken");
}
```

In `tests/CMakeLists.txt`: add `test_filter_file.cpp` after `test_filter_rules.cpp`, and replace `target_link_libraries(yavcu_tests PRIVATE yavcu_core)` with:

```cmake
# yavcu_engine for the filters.json module (plan 15), which uses libobs's obs_data; the engine is not started.
target_link_libraries(yavcu_tests PRIVATE yavcu_core yavcu_engine)
```

- [ ] **Step 2: Build; it fails** (`engine/filter_file.h` is missing).

- [ ] **Step 3: Write `src/engine/filter_file.h` and `.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>
#include "core/filter_rules.h"

namespace yavcu {

// filters.json (plan 15): {"filters": [ ... ]}, each entry what obs_save_source writes for a filter, the video list's filters
// first, then the audio list's. Read and written through libobs's obs_data (no engine start needed), so an entry comes back
// exactly as libobs wrote it, also one of a type that is not registered.
struct SavedFilter {
	FilterKind kind = FilterKind::Video;
	bool kind_saved = false; // the entry's private_settings hold "yavcu_kind"
	std::string name;
	std::string type_id;     // versioned_id, or id when the entry has none
	std::string json;        // the entry (obs_data_get_json)
};

// Missing: no file. Unreadable: not JSON, no "filters" array, or an entry without a name or a type (*out stays empty).
FilterFileStatus ReadFilterFile(const std::string &path, std::vector<SavedFilter> *out);
// The file's text for these entries (each a JSON object), indented as OBS writes its scene collections.
std::string FilterFileText(const std::vector<std::string> &entries);
// Writes it through a temporary file that then replaces the old one.
bool WriteFilterFile(const std::string &path, const std::vector<std::string> &entries);
// <folder>\filters.bad.json for <folder>\filters.json.
std::string BadFilterFilePath(const std::string &path);
// Renames an unreadable file to BadFilterFilePath, replacing an older one.
bool KeepBadFilterFile(const std::string &path);

} // namespace yavcu
```

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/filter_file.h"
#include <windows.h>
#include <obs-data.h>

namespace yavcu {

namespace {

std::wstring Wide(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();
	const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring out((size_t)size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), out.data(), size);
	return out;
}

bool IsFile(const std::string &path)
{
	const DWORD attributes = GetFileAttributesW(Wide(path).c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// {"filters": [entries]}; null when an entry is not a JSON object.
obs_data_t *Root(const std::vector<std::string> &entries)
{
	obs_data_t *root = obs_data_create();
	obs_data_array_t *array = obs_data_array_create();
	bool ok = true;
	for (const std::string &entry : entries) {
		obs_data_t *item = obs_data_create_from_json(entry.c_str());
		if (!item) {
			ok = false;
			continue;
		}
		obs_data_array_push_back(array, item);
		obs_data_release(item);
	}
	obs_data_set_array(root, "filters", array);
	obs_data_array_release(array);
	if (!ok) {
		obs_data_release(root);
		return nullptr;
	}
	return root;
}

} // namespace

FilterFileStatus ReadFilterFile(const std::string &path, std::vector<SavedFilter> *out)
{
	out->clear();
	if (!IsFile(path))
		return FilterFileStatus::Missing;
	obs_data_t *root = obs_data_create_from_json_file(path.c_str());
	if (!root)
		return FilterFileStatus::Unreadable;
	FilterFileStatus status = FilterFileStatus::Unreadable;
	obs_data_array_t *filters = obs_data_get_array(root, "filters"); // null when missing or not an array
	if (filters) {
		status = FilterFileStatus::Loaded;
		const size_t count = obs_data_array_count(filters);
		for (size_t i = 0; i < count && status == FilterFileStatus::Loaded; ++i) {
			obs_data_t *item = obs_data_array_item(filters, i);
			SavedFilter saved;
			saved.name = obs_data_get_string(item, "name");
			const char *versioned = obs_data_get_string(item, "versioned_id");
			saved.type_id = *versioned ? versioned : obs_data_get_string(item, "id");
			obs_data_t *priv = obs_data_get_obj(item, "private_settings");
			if (priv) {
				saved.kind_saved = ParseFilterKind(obs_data_get_string(priv, "yavcu_kind"), &saved.kind);
				obs_data_release(priv);
			}
			const char *json = obs_data_get_json(item);
			saved.json = json ? json : "";
			obs_data_release(item);
			if (saved.name.empty() || saved.type_id.empty() || saved.json.empty())
				status = FilterFileStatus::Unreadable;
			else
				out->push_back(std::move(saved));
		}
		obs_data_array_release(filters);
	}
	obs_data_release(root);
	if (status != FilterFileStatus::Loaded)
		out->clear();
	return status;
}

std::string FilterFileText(const std::vector<std::string> &entries)
{
	obs_data_t *root = Root(entries);
	if (!root)
		return std::string();
	const char *json = obs_data_get_json_pretty(root);
	const std::string text = json ? json : "";
	obs_data_release(root);
	return text;
}

bool WriteFilterFile(const std::string &path, const std::vector<std::string> &entries)
{
	obs_data_t *root = Root(entries);
	if (!root)
		return false;
	const bool ok = obs_data_save_json_pretty_safe(root, path.c_str(), "tmp", nullptr);
	obs_data_release(root);
	return ok;
}

std::string BadFilterFilePath(const std::string &path)
{
	const std::string ending = ".json";
	if (path.size() >= ending.size() && path.compare(path.size() - ending.size(), ending.size(), ending) == 0)
		return path.substr(0, path.size() - ending.size()) + ".bad.json";
	return path + ".bad";
}

bool KeepBadFilterFile(const std::string &path)
{
	return MoveFileExW(Wide(path).c_str(), Wide(BadFilterFilePath(path)).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

} // namespace yavcu
```

Add `engine/filter_file.h engine/filter_file.cpp` to `yavcu_engine` in `src/CMakeLists.txt` after the plugin_loader line.

- [ ] **Step 4: Run the unit tests; the three `filter_file_*` tests pass** (and every earlier one). libobs prints "Failed reading json string" lines for the unreadable cases: they are expected.

- [ ] **Step 5: Write the failing engine check lines.** In `tests/engine_check.cpp`, add `#include "core/filter_rules.h"` and `#include "engine/filter_file.h"` beside the other includes, and insert this block right before the line `engine.clearCapture();` that is followed by `Check(!engine.hasSource(), "no source after clearCapture");` (the source there is the test pattern with sound of the sync mark section):

```cpp
	// Plan 15: the user's filters on the test pattern with sound.
	{
		using yavcu::FilterKind;
		using yavcu::FilterState;
		auto drain = [&] {
			yavcu::FrameMessage m;
			while (tap.pop(&m)) {
			}
		};
		// The pixel (8, 8) of the newest frame, 300 ms after a change (frames are consumed meanwhile, so they are published).
		auto pixel = [&](uint8_t out[4]) {
			WaitFor([&] { drain(); return false; }, 300);
			return engine.canvasPixelForCheck(8, 8, out);
		};
		auto differs = [](const uint8_t *a, const uint8_t *b, int by) {
			for (int i = 0; i < 3; ++i)
				if (std::abs((int)a[i] - (int)b[i]) > by)
					return true;
			return false;
		};
		auto names_text = [](const std::vector<std::string> &names) {
			std::string text;
			for (const std::string &n : names)
				text += (text.empty() ? "" : " | ") + n;
			return text;
		};
		uint8_t plain[4] = {}, graded[4] = {}, restored[4] = {}, after_change[4] = {};
		const bool read_plain = pixel(plain);
		const uint64_t color = engine.addFilter(FilterKind::Video, "color_filter_v2");
		engine.changeFilterSettings(color, "{\"gamma\":1.0}");
		const bool read_graded = pixel(graded);
		engine.setFilterEnabled(color, false);
		const bool read_restored = pixel(restored);
		engine.setFilterEnabled(color, true);
		std::printf("Color Correction, gamma 1.0, at (8,8): B=%d G=%d R=%d without, B=%d G=%d R=%d with, B=%d G=%d R=%d turned off\n",
			    plain[0], plain[1], plain[2], graded[0], graded[1], graded[2], restored[0], restored[1], restored[2]);
		Check(color != 0 && read_plain && read_graded && differs(plain, graded, 8),
		      "a Color Correction filter with gamma 1.0 changes the test pattern's pixels");
		Check(read_restored && !differs(plain, restored, 3), "turning it off restores them");
		std::vector<std::string> names = engine.sourceFilterNamesForCheck();
		std::printf("filters on the source, in the order applied: %s\n", names_text(names).c_str());
		Check(names == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep", "Color Correction"}),
		      "the frame tap and the sync beep stay first, the user's filter follows");
		const std::vector<yavcu::FilterRow> video_rows = engine.filters(FilterKind::Video);
		Check(video_rows.size() == 1 && video_rows[0].name == "Color Correction" && video_rows[0].state == FilterState::Ready &&
			      engine.filters(FilterKind::Audio).empty(),
		      "the lists hold only the user's filter: the program's own stay hidden");

		const uint64_t sharpen = engine.addFilter(FilterKind::Video, "sharpness_filter_v2");
		const uint64_t noise = engine.addFilter(FilterKind::Audio, "noise_suppress_filter_v2");
		names = engine.sourceFilterNamesForCheck();
		Check(sharpen && noise &&
			      names == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep", "Color Correction", "Sharpen",
								 "Noise Suppression"}),
		      "Sharpen and Noise Suppression follow in the order of their lists (video, then audio)");
		const bool moved = engine.moveFilter(sharpen, -1);
		names = engine.sourceFilterNamesForCheck();
		Check(moved && names == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep", "Sharpen", "Color Correction",
								   "Noise Suppression"}),
		      "Move Up puts Sharpen before Color Correction, still after the program's own filters");
		Check(!engine.moveFilter(sharpen, -1) && engine.sourceFilterNamesForCheck() == names,
		      "the first filter of a list does not move up past the program's filters");
		engine.moveFilter(sharpen, 1);

		// A source change keeps them, in order, with their state.
		engine.setTestPattern(640, 360, 30, true);
		WaitFor([&] {
			uint32_t fw = 0, fh = 0;
			return engine.sourceSize(&fw, &fh);
		}, 3000);
		names = engine.sourceFilterNamesForCheck();
		std::printf("after a source change: %s\n", names_text(names).c_str());
		Check(names == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep", "Color Correction", "Sharpen",
							 "Noise Suppression"}),
		      "the filters survive a source change, in order, after the program's own");
		Check(pixel(after_change) && differs(plain, after_change, 8), "and Color Correction still changes the picture");

		// Save and load: the same lists and settings, attached again.
		const std::string path = std::string(temp) + "yavcu-engine-check-filters.json";
		const std::string color_settings = engine.filterSettingsJsonForCheck(color);
		Check(engine.saveFilters(path), "the filters are saved to a file");
		yavcu::FilterSetup setup;
		setup.file_path = path;
		bool kept = false;
		Check(engine.loadFilters(setup, &kept) == yavcu::FilterFileStatus::Loaded, "the file is loaded again");
		const std::vector<yavcu::FilterRow> loaded_video = engine.filters(FilterKind::Video);
		const std::vector<yavcu::FilterRow> loaded_audio = engine.filters(FilterKind::Audio);
		Check(loaded_video.size() == 2 && loaded_video[0].name == "Color Correction" && loaded_video[1].name == "Sharpen" &&
			      loaded_audio.size() == 1 && loaded_audio[0].name == "Noise Suppression" &&
			      engine.filterSettingsJsonForCheck(loaded_video[0].id) == color_settings,
		      "a save and load round trip gives the same lists and settings");
		Check(engine.sourceFilterNamesForCheck() == names, "and attaches them again in the same order");

		// An entry of a type that is not registered: kept as not available and written back unchanged.
		std::vector<yavcu::SavedFilter> saved;
		yavcu::ReadFilterFile(path, &saved);
		std::vector<std::string> entries;
		for (const yavcu::SavedFilter &s : saved)
			entries.push_back(s.json);
		entries.push_back(R"({"id":"yavcu_no_such_filter","versioned_id":"yavcu_no_such_filter","name":"Missing One",)"
				  R"("enabled":true,"settings":{"strength":7},"private_settings":{"yavcu_kind":"video"}})");
		yavcu::WriteFilterFile(path, entries);
		std::vector<yavcu::SavedFilter> with_unknown;
		yavcu::ReadFilterFile(path, &with_unknown);
		const std::string unknown_before = with_unknown.empty() ? std::string() : with_unknown.back().json;
		engine.loadFilters(setup, &kept);
		const std::vector<yavcu::FilterRow> rows_unknown = engine.filters(FilterKind::Video);
		Check(rows_unknown.size() == 3 && rows_unknown[2].name == "Missing One" &&
			      rows_unknown[2].state == FilterState::NotAvailable &&
			      yavcu::FilterRowText(rows_unknown[2]) == "Missing One (not available)",
		      "an entry of a type that is not registered stays in the list as not available");
		Check(engine.sourceFilterNamesForCheck() == names, "and is not attached to the source");
		engine.saveFilters(path);
		std::vector<yavcu::SavedFilter> written;
		yavcu::ReadFilterFile(path, &written);
		Check(!unknown_before.empty() && written.size() == 4 && written.back().json == unknown_before,
		      "and is written back unchanged");

		for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
			for (const yavcu::FilterRow &row : engine.filters(kind))
				engine.removeFilter(row.id);
		DeleteFileA(path.c_str());
		Check(engine.sourceFilterNamesForCheck() == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep"}) &&
			      engine.filters(FilterKind::Video).empty(),
		      "removing every filter leaves the program's own filters only");
	}
```

- [ ] **Step 6: Build; it fails** (the engine's filter functions are missing).

- [ ] **Step 7: Write `src/engine/filter_chain.h`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "core/filter_rules.h"

struct obs_source;

namespace yavcu {

// The user's filters (plan 15). Owns one reference to each filter source, apart from the capture source. attachTo adds them to
// a new capture source after the program's own filters (the frame tap, the sync beep), in their lists' order (the video list,
// then the audio list), and detach removes them before the source goes, so a change of the capture keeps them and their state.
// Every move keeps each user filter between the program's own filters and the timer (core/filter_rules.h, ChainIndex).
// Every step that runs a filter's own code to set it up or change it (create, update, filter_add, rename, enable) is guarded by
// the marker file (Impl::guarded in filter_chain.cpp). Owner thread only (the UI thread), as OBS's filters window does it.
class FilterChain {
public:
	FilterChain();
	~FilterChain();
	FilterChain(const FilterChain &) = delete;
	FilterChain &operator=(const FilterChain &) = delete;

	// After the plugins are loaded: the timer's type and source, and the tick callback the guard counts ticks with.
	void install();
	// Before obs_shutdown: detaches and releases every filter and the timer.
	void uninstall();
	// Replaces the lists with the filters of file_path: each set up under the guard (step "set up"), in the file's order; a
	// filter in `crashed` is held back and one of a type that is not registered is not available (both keep their entries as
	// read). An unreadable file is renamed to filters.bad.json (*kept_bad: that worked) and the lists stay empty. marker_path
	// (empty: no guard) is the guard's file for this and every later step.
	FilterFileStatus load(const std::string &file_path, const std::string &marker_path, const std::vector<std::string> &crashed,
			      bool *kept_bad);
	bool save(const std::string &path) const;
	void attachTo(obs_source *source); // after the frame tap; each filter_add is a "set up" step
	void detach();

	std::vector<FilterType> types(FilterKind kind) const;
	std::vector<FilterRow> rows(FilterKind kind) const;
	// A new filter of the type at the end of its list, named after the type's display name (step "add"): its id, 0 when the
	// type is not a listed filter type of that kind.
	uint64_t add(FilterKind kind, const std::string &type_id);
	void remove(uint64_t id);
	bool rename(uint64_t id, const std::string &name); // Ready rows; false when the name is empty or taken
	void setEnabled(uint64_t id, bool enabled);        // Ready rows
	bool move(uint64_t id, int delta);                 // -1 up, +1 down; false at an end of the list
	void changeSettings(uint64_t id, const std::string &settings_json); // obs_source_update (step "change")
	void resetSettings(uint64_t id);                   // every value back to its default (step "change")
	bool retry(uint64_t id);                           // Try Again on a HeldBack row (step "set up"): true when it is Ready
	obs_source *source(uint64_t id) const;             // Ready rows; null otherwise

	// The self-test's figure: the graphics-card time of the drawing of the capture with its filters (the timer filter wraps it).
	void setTiming(bool on);
	void timingTotals(uint64_t *frames, uint64_t *total_ns) const;
	// Checks: the names of the filters on the source, in the order applied; a filter's settings (user values) as JSON.
	std::vector<std::string> attachedNames() const;
	std::string settingsJson(uint64_t id) const;

	struct Impl; // public only so the file-local libobs callbacks in filter_chain.cpp can name it

private:
	std::unique_ptr<Impl> d;
};

} // namespace yavcu
```

- [ ] **Step 8: Write `src/engine/filter_chain.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/filter_chain.h"
#include <windows.h>
#include <obs.h>
#include <graphics/graphics.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <utility>
#include "core/clock.h"
#include "engine/filter_file.h"

namespace yavcu {

namespace {

constexpr const char *kTimerId = "yavcu_filter_timer";
constexpr size_t kTimerSlots = 8;
// A step on a video filter waits for the graphics thread's next ticks at most this long (the canvas runs at 120 fps).
constexpr uint64_t kTickWaitNs = 250'000'000ull;

std::wstring Wide(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();
	const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring out((size_t)size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), out.data(), size);
	return out;
}

// Written with WriteFile: once it returns the text is Windows', so a crash of the program cannot lose it. flush also asks
// Windows to put it on the disk (FlushFileBuffers), which only matters for a crash of Windows itself; the step "change" can
// run a hundred times a second while a slider moves and does without it.
bool WriteMarker(const std::string &path, const std::string &text, bool flush)
{
	HANDLE file = CreateFileW(Wide(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	DWORD written = 0;
	bool ok = WriteFile(file, text.data(), (DWORD)text.size(), &written, nullptr) && written == text.size();
	if (ok && flush)
		ok = FlushFileBuffers(file) != 0;
	CloseHandle(file);
	return ok;
}

// Whether libobs lists the id as a filter type (a registered type that is not a filter, such as a capture source, is not one).
bool IsFilterType(const std::string &id)
{
	const char *type = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &type); ++i)
		if (type && id == type)
			return true;
	return false;
}

std::string TypeName(const std::string &id)
{
	const char *name = obs_source_get_display_name(id.c_str());
	return name && *name ? std::string(name) : id;
}

// libobs runs the update of a source with video at its next tick on the graphics thread, not in obs_source_update
// (obs-source.c: obs_source_update and obs_source_video_tick).
bool HasVideo(const std::string &type_id)
{
	return (obs_get_source_output_flags(type_id.c_str()) & OBS_SOURCE_VIDEO) != 0;
}

void SetKind(obs_source_t *filter, FilterKind kind)
{
	obs_data_t *priv = obs_source_get_private_settings(filter);
	obs_data_set_string(priv, "yavcu_kind", FilterKindName(kind));
	obs_data_release(priv);
}

void CollectName(obs_source_t *, obs_source_t *filter, void *param)
{
	const char *name = obs_source_get_name(filter);
	static_cast<std::vector<std::string> *>(param)->push_back(name ? name : "");
}

// The timer (the self-test's figure): an effect filter attached outermost while timing is on. Its draw wraps the drawing of
// the capture with the filters below it in timestamp queries; a slot is read kTimerSlots frames after it was timed, when the
// graphics card has long finished it, so gs_timer_get_data (which waits for its result) does not wait.
struct TimerSlot {
	gs_timer_range_t *range = nullptr;
	gs_timer_t *timer = nullptr;
	bool pending = false;
};

struct TimerData {
	explicit TimerData(obs_source_t *s) : source(s) {}
	obs_source_t *source;
	std::array<TimerSlot, kTimerSlots> slots{};
	size_t next = 0;                   // graphics thread
	std::atomic<uint64_t> frames{0};   // read from any thread
	std::atomic<uint64_t> total_ns{0};
};

const char *TimerName(void *)
{
	return "YAVCU filter timer";
}

void *TimerCreate(obs_data_t *, obs_source_t *source)
{
	return new TimerData(source);
}

void TimerDestroy(void *data)
{
	TimerData *t = static_cast<TimerData *>(data);
	obs_enter_graphics();
	for (TimerSlot &slot : t->slots) {
		if (slot.timer)
			gs_timer_destroy(slot.timer);
		if (slot.range)
			gs_timer_range_destroy(slot.range);
	}
	obs_leave_graphics();
	delete t;
}

// Inside the graphics context (libobs draws the filters there).
void TimerRender(void *data, gs_effect_t *)
{
	TimerData *t = static_cast<TimerData *>(data);
	TimerSlot &slot = t->slots[t->next];
	t->next = (t->next + 1) % kTimerSlots;
	if (slot.pending) {
		uint64_t ticks = 0, frequency = 0;
		bool disjoint = true;
		if (gs_timer_get_data(slot.timer, &ticks) && gs_timer_range_get_data(slot.range, &disjoint, &frequency) && !disjoint &&
		    frequency) {
			t->total_ns += (uint64_t)((double)ticks * 1e9 / (double)frequency);
			++t->frames;
		}
		slot.pending = false;
	}
	if (!slot.range)
		slot.range = gs_timer_range_create();
	if (!slot.timer)
		slot.timer = gs_timer_create();
	const bool timed = slot.range && slot.timer;
	if (timed) {
		gs_timer_range_begin(slot.range);
		gs_timer_begin(slot.timer);
	}
	obs_source_skip_video_filter(t->source);
	if (timed) {
		gs_timer_end(slot.timer);
		gs_timer_range_end(slot.range);
		slot.pending = true;
	}
}

} // namespace

struct FilterChain::Impl {
	struct Entry {
		uint64_t id = 0;
		FilterKind kind = FilterKind::Video;
		std::string name;
		std::string type_id;
		FilterState state = FilterState::Ready;
		obs_source_t *source = nullptr; // Ready: one reference
		obs_data_t *saved = nullptr;    // NotAvailable and HeldBack: the entry as read, one reference
		bool attached = false;
	};
	std::vector<Entry> video;
	std::vector<Entry> audio;
	obs_source_t *parent = nullptr; // the capture source the filters are on
	obs_source_t *timer = nullptr;
	bool timing = false;
	bool timer_attached = false;
	bool installed = false;
	std::string marker_path;
	uint64_t next_id = 1;
	std::atomic<uint64_t> ticks{0}; // counted by the tick callback on the graphics thread

	std::vector<Entry> &list(FilterKind kind) { return kind == FilterKind::Video ? video : audio; }
	const std::vector<Entry> &list(FilterKind kind) const { return kind == FilterKind::Video ? video : audio; }

	Entry *find(uint64_t id, size_t *position = nullptr)
	{
		for (std::vector<Entry> *l : {&video, &audio}) {
			for (size_t i = 0; i < l->size(); ++i) {
				if ((*l)[i].id == id) {
					if (position)
						*position = i;
					return &(*l)[i];
				}
			}
		}
		return nullptr;
	}
	const Entry *find(uint64_t id) const { return const_cast<Impl *>(this)->find(id); }

	std::vector<std::string> names(FilterKind kind, uint64_t except = 0) const
	{
		std::vector<std::string> out;
		for (const Entry &e : list(kind))
			if (e.id != except)
				out.push_back(e.name);
		return out;
	}

	ChainLayout layout() const
	{
		ChainLayout l;
		l.outer = timer_attached ? 1 : 0;
		for (const Entry &e : video)
			l.video.push_back(e.attached);
		for (const Entry &e : audio)
			l.audio.push_back(e.attached);
		return l;
	}

	// Waits until `count` ticks have started after this call: when the second one starts, the source pass of the first one,
	// which runs every update counted before it, has ended.
	void waitTicks(uint64_t count)
	{
		const uint64_t start = ticks.load();
		const uint64_t deadline = NowNs() + kTickWaitNs;
		while (ticks.load() < start + count && NowNs() < deadline)
			Sleep(1);
	}

	// One guarded step: the marker (plan 15's crash guard) is written before `work` and deleted after it. A step that created
	// or updated a filter with video (video_work) ends only when the graphics thread has ticked twice since, because libobs runs
	// such a filter's update at its next tick. Without a marker path the step runs unguarded.
	template<typename Work> void guarded(FilterStep step, const Entry &e, bool video_work, Work &&work)
	{
		bool written = false;
		if (!marker_path.empty()) {
			FilterMarker marker;
			marker.step = step;
			marker.kind = e.kind;
			marker.name = e.name;
			marker.type_id = e.type_id;
			written = WriteMarker(marker_path, FilterMarkerText(marker), step != FilterStep::Change);
			if (!written)
				blog(LOG_WARNING, "filters: the crash guard's file %s could not be written; the step \"%s\" of %s runs without it",
				     marker_path.c_str(), FilterStepName(step), e.name.c_str());
		}
		work();
		if (written && video_work)
			waitTicks(2);
		if (written)
			DeleteFileW(Wide(marker_path).c_str());
	}

	// Puts an attached filter at its place among the attached ones (libobs added it at index 0).
	void place(Entry &e, size_t position)
	{
		if (!parent || !e.attached)
			return;
		const int index = ChainIndex(layout(), e.kind, position);
		if (index >= 0)
			obs_source_filter_set_index(parent, e.source, (size_t)index);
	}

	void attach(Entry &e, size_t position)
	{
		if (!parent || e.state != FilterState::Ready || e.attached)
			return;
		guarded(FilterStep::SetUp, e, false, [&] { obs_source_filter_add(parent, e.source); });
		// libobs refuses a filter the source cannot take (an audio filter on a source without sound) without saying so.
		e.attached = obs_source_filter_get_index(parent, e.source) >= 0;
		place(e, position);
	}

	void detachEntry(Entry &e)
	{
		if (parent && e.attached)
			obs_source_filter_remove(parent, e.source);
		e.attached = false;
	}

	// Creates a filter from its saved entry (step "set up") and attaches it while a source is there. NotAvailable when libobs
	// made no filter of it.
	void setUp(Entry &e, size_t position, obs_data_t *data)
	{
		obs_source_t *created = nullptr;
		guarded(FilterStep::SetUp, e, HasVideo(e.type_id), [&] { created = obs_load_source(data); });
		if (created && obs_source_get_type(created) != OBS_SOURCE_TYPE_FILTER) {
			obs_source_release(created);
			created = nullptr;
		}
		if (!created) {
			e.state = FilterState::NotAvailable;
			obs_data_addref(data);
			e.saved = data;
			blog(LOG_WARNING, "filters: %s (%s) could not be set up; its entry is kept", e.name.c_str(), e.type_id.c_str());
			return;
		}
		SetKind(created, e.kind);
		e.source = created;
		e.state = FilterState::Ready;
		attach(e, position);
	}

	void release(Entry &e)
	{
		detachEntry(e);
		if (e.source)
			obs_source_release(e.source);
		if (e.saved)
			obs_data_release(e.saved);
		e.source = nullptr;
		e.saved = nullptr;
	}

	void attachTimer()
	{
		if (!parent || !timer || !timing || timer_attached)
			return;
		obs_source_filter_add(parent, timer); // at index 0: outside every user filter
		timer_attached = obs_source_filter_get_index(parent, timer) >= 0;
	}

	void detachTimer()
	{
		if (parent && timer_attached)
			obs_source_filter_remove(parent, timer);
		timer_attached = false;
	}

	void clear()
	{
		detachTimer();
		for (std::vector<Entry> *l : {&video, &audio}) {
			for (Entry &e : *l)
				release(e);
			l->clear();
		}
	}

	TimerData *timerData() const { return timer ? static_cast<TimerData *>(obs_obj_get_data(timer)) : nullptr; }
};

namespace {

void OnTick(void *param, float)
{
	++static_cast<FilterChain::Impl *>(param)->ticks;
}

} // namespace

FilterChain::FilterChain() : d(std::make_unique<Impl>()) {}

FilterChain::~FilterChain()
{
	uninstall();
}

void FilterChain::install()
{
	if (d->installed)
		return;
	obs_source_info info = {};
	info.id = kTimerId;
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CAP_DISABLED; // hidden from every list
	info.get_name = TimerName;
	info.create = TimerCreate;
	info.destroy = TimerDestroy;
	info.video_render = TimerRender;
	obs_register_source(&info);
	d->timer = obs_source_create_private(kTimerId, "YAVCU filter timer", nullptr);
	obs_add_tick_callback(OnTick, d.get());
	d->installed = true;
}

void FilterChain::uninstall()
{
	if (!d->installed)
		return;
	d->clear();
	d->parent = nullptr;
	obs_remove_tick_callback(OnTick, d.get());
	if (d->timer) {
		obs_source_release(d->timer);
		d->timer = nullptr;
	}
	d->timing = false;
	d->installed = false;
}

FilterFileStatus FilterChain::load(const std::string &file_path, const std::string &marker_path,
				   const std::vector<std::string> &crashed, bool *kept_bad)
{
	d->clear();
	d->marker_path = marker_path;
	if (kept_bad)
		*kept_bad = false;
	std::vector<SavedFilter> saved;
	const FilterFileStatus status = ReadFilterFile(file_path, &saved);
	if (status == FilterFileStatus::Unreadable) {
		const bool kept = KeepBadFilterFile(file_path);
		if (kept_bad)
			*kept_bad = kept;
		blog(LOG_WARNING, "filters: %s could not be read; %s; no filter is used", file_path.c_str(),
		     kept ? "it is kept as filters.bad.json" : "it could not be kept as filters.bad.json");
		d->attachTimer();
		return status;
	}
	for (const SavedFilter &s : saved) {
		Impl::Entry e;
		e.id = d->next_id++;
		e.name = s.name;
		e.type_id = s.type_id;
		e.kind = s.kind;
		const bool known = IsFilterType(s.type_id);
		if (!s.kind_saved && known) {
			const uint32_t flags = obs_get_source_output_flags(s.type_id.c_str());
			e.kind = (flags & OBS_SOURCE_AUDIO) && !(flags & OBS_SOURCE_VIDEO) ? FilterKind::Audio : FilterKind::Video;
		}
		obs_data_t *data = obs_data_create_from_json(s.json.c_str());
		if (!data)
			continue; // cannot happen: the text is libobs's own
		std::vector<Impl::Entry> &l = d->list(e.kind);
		const bool held_back = IsFilterHeldBack(crashed, e.kind, e.name);
		if (held_back || !known) {
			e.state = held_back ? FilterState::HeldBack : FilterState::NotAvailable;
			e.saved = data; // the reference is the entry's
			l.push_back(std::move(e));
		} else {
			l.push_back(std::move(e));
			d->setUp(l.back(), l.size() - 1, data);
			obs_data_release(data);
		}
		const Impl::Entry &added = l.back();
		blog(LOG_INFO, "filters: %s filter %s (%s): %s", FilterKindName(added.kind), added.name.c_str(), added.type_id.c_str(),
		     FilterStateName(added.state).c_str());
	}
	d->attachTimer();
	return status;
}

bool FilterChain::save(const std::string &path) const
{
	std::vector<std::string> entries;
	for (const std::vector<Impl::Entry> *l : {&d->video, &d->audio}) {
		for (const Impl::Entry &e : *l) {
			obs_data_t *data = e.source ? obs_save_source(e.source) : e.saved;
			if (!data)
				continue;
			const char *json = obs_data_get_json(data);
			if (json)
				entries.push_back(json);
			if (e.source)
				obs_data_release(data);
		}
	}
	return WriteFilterFile(path, entries);
}

void FilterChain::attachTo(obs_source *source)
{
	detach();
	d->parent = source;
	if (!source)
		return;
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio}) {
		std::vector<Impl::Entry> &l = d->list(kind);
		for (size_t i = 0; i < l.size(); ++i)
			d->attach(l[i], i);
	}
	d->attachTimer();
}

void FilterChain::detach()
{
	if (!d->parent)
		return;
	d->detachTimer();
	for (std::vector<Impl::Entry> *l : {&d->video, &d->audio})
		for (Impl::Entry &e : *l)
			d->detachEntry(e);
	d->parent = nullptr;
}

std::vector<FilterType> FilterChain::types(FilterKind kind) const
{
	std::vector<FilterType> out;
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &id); ++i) {
		if (!id || !ListedFilterType(kind, id, obs_get_source_output_flags(id)))
			continue;
		out.push_back({id, TypeName(id)});
	}
	SortFilterTypes(&out);
	return out;
}

std::vector<FilterRow> FilterChain::rows(FilterKind kind) const
{
	std::vector<FilterRow> out;
	for (const Impl::Entry &e : d->list(kind)) {
		FilterRow row;
		row.id = e.id;
		row.name = e.name;
		row.type_id = e.type_id;
		row.type_name = TypeName(e.type_id);
		row.state = e.state;
		if (e.source)
			row.enabled = obs_source_enabled(e.source);
		else
			row.enabled = !e.saved || !obs_data_has_user_value(e.saved, "enabled") || obs_data_get_bool(e.saved, "enabled");
		out.push_back(row);
	}
	return out;
}

uint64_t FilterChain::add(FilterKind kind, const std::string &type_id)
{
	if (!IsFilterType(type_id) || !ListedFilterType(kind, type_id, obs_get_source_output_flags(type_id.c_str())))
		return 0;
	std::vector<Impl::Entry> &l = d->list(kind);
	Impl::Entry e;
	e.id = d->next_id++;
	e.kind = kind;
	e.type_id = type_id;
	e.name = UniqueFilterName(TypeName(type_id), d->names(kind));
	l.push_back(e);
	Impl::Entry &added = l.back();
	const size_t position = l.size() - 1;
	obs_source_t *created = nullptr;
	// Created and attached in one step: filters.json gets the filter only after this returned (the window saves afterwards).
	d->guarded(FilterStep::Add, added, HasVideo(type_id), [&] {
		created = obs_source_create(type_id.c_str(), added.name.c_str(), nullptr, nullptr);
		if (created && d->parent)
			obs_source_filter_add(d->parent, created);
	});
	if (!created) {
		l.pop_back();
		return 0;
	}
	SetKind(created, kind);
	added.source = created;
	added.state = FilterState::Ready;
	added.attached = d->parent && obs_source_filter_get_index(d->parent, created) >= 0;
	d->place(added, position);
	blog(LOG_INFO, "filters: added the %s filter %s (%s)", FilterKindName(kind), added.name.c_str(), type_id.c_str());
	return added.id;
}

void FilterChain::remove(uint64_t id)
{
	size_t position = 0;
	Impl::Entry *e = d->find(id, &position);
	if (!e)
		return;
	std::vector<Impl::Entry> &l = d->list(e->kind);
	d->release(*e);
	l.erase(l.begin() + (std::ptrdiff_t)position);
}

bool FilterChain::rename(uint64_t id, const std::string &name)
{
	Impl::Entry *e = d->find(id);
	const std::string trimmed = TrimmedFilterName(name);
	if (!e || e->state != FilterState::Ready || trimmed.empty() || FilterNameTaken(d->names(e->kind, id), trimmed))
		return false;
	if (trimmed == e->name)
		return true;
	d->guarded(FilterStep::Change, *e, false, [&] { obs_source_set_name(e->source, trimmed.c_str()); });
	e->name = trimmed;
	return true;
}

void FilterChain::setEnabled(uint64_t id, bool enabled)
{
	Impl::Entry *e = d->find(id);
	if (!e || e->state != FilterState::Ready || obs_source_enabled(e->source) == enabled)
		return;
	d->guarded(FilterStep::Change, *e, false, [&] { obs_source_set_enabled(e->source, enabled); });
}

bool FilterChain::move(uint64_t id, int delta)
{
	size_t position = 0;
	Impl::Entry *e = d->find(id, &position);
	if (!e)
		return false;
	std::vector<Impl::Entry> &l = d->list(e->kind);
	size_t to = 0;
	if (!MovedPosition(l.size(), position, delta, &to))
		return false;
	std::swap(l[position], l[to]);
	// Only the moved filter changes its place among the attached ones; the others keep their order.
	d->place(l[to], to);
	return true;
}

void FilterChain::changeSettings(uint64_t id, const std::string &settings_json)
{
	Impl::Entry *e = d->find(id);
	if (!e || e->state != FilterState::Ready)
		return;
	obs_data_t *data = obs_data_create_from_json(settings_json.c_str());
	if (!data)
		return;
	d->guarded(FilterStep::Change, *e, HasVideo(e->type_id), [&] { obs_source_update(e->source, data); });
	obs_data_release(data);
}

void FilterChain::resetSettings(uint64_t id)
{
	Impl::Entry *e = d->find(id);
	if (!e || e->state != FilterState::Ready)
		return;
	// As OBS's Defaults does (OBSBasicFilters::ResetFilters): every user value goes, and the filter takes its defaults.
	d->guarded(FilterStep::Change, *e, HasVideo(e->type_id), [&] {
		obs_data_t *live = obs_source_get_settings(e->source);
		obs_data_clear(live);
		obs_data_release(live);
		obs_source_update(e->source, nullptr);
	});
}

bool FilterChain::retry(uint64_t id)
{
	size_t position = 0;
	Impl::Entry *e = d->find(id, &position);
	if (!e || e->state != FilterState::HeldBack || !e->saved)
		return false;
	obs_data_t *data = e->saved;
	e->saved = nullptr;
	if (!IsFilterType(e->type_id)) {
		e->saved = data;
		e->state = FilterState::NotAvailable;
		return false;
	}
	d->setUp(*e, position, data);
	obs_data_release(data);
	return e->state == FilterState::Ready;
}

obs_source *FilterChain::source(uint64_t id) const
{
	const Impl::Entry *e = d->find(id);
	return e && e->state == FilterState::Ready ? e->source : nullptr;
}

void FilterChain::setTiming(bool on)
{
	d->timing = on;
	if (!on) {
		d->detachTimer();
		return;
	}
	if (TimerData *t = d->timerData()) {
		t->frames = 0;
		t->total_ns = 0;
	}
	d->attachTimer();
}

void FilterChain::timingTotals(uint64_t *frames, uint64_t *total_ns) const
{
	const TimerData *t = d->timerData();
	*frames = t ? t->frames.load() : 0;
	*total_ns = t ? t->total_ns.load() : 0;
}

std::vector<std::string> FilterChain::attachedNames() const
{
	std::vector<std::string> names;
	if (d->parent)
		obs_source_enum_filters(d->parent, CollectName, &names); // from the end of the array: the order applied
	return names;
}

std::string FilterChain::settingsJson(uint64_t id) const
{
	const Impl::Entry *e = d->find(id);
	if (!e || !e->source)
		return std::string();
	obs_data_t *settings = obs_source_get_settings(e->source);
	const char *json = obs_data_get_json(settings);
	const std::string text = json ? json : "";
	obs_data_release(settings);
	return text;
}

} // namespace yavcu
```

- [ ] **Step 9: The frame tap's pixel for the check.** In `src/engine/frame_tap.h`, after `pendingForCheck`:

```cpp
	// For the engine check only (plan 15): B, G, R, A of the pixel (x, y) of the newest frame published. False before the first
	// frame, outside the frame, or when the copy cannot be read. Owner thread.
	bool pixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4]);
```

In `src/engine/frame_tap.cpp`, add `#include <cstring>` beside the other standard headers, and after `FrameTap::pendingForCheck`:

```cpp
bool FrameTap::pixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4])
{
	if (!d->installed)
		return false;
	bool ok = false;
	// Inside the graphics context: OnMainRendered, the only writer of the slots and of protected_slot, runs inside it too.
	obs_enter_graphics();
	const uint32_t slot = d->protected_slot;
	if (d->device && d->context && slot < kRingSlots && d->textures[slot] && x < d->ring.width && y < d->ring.height) {
		D3D11_TEXTURE2D_DESC desc = {};
		d->textures[slot]->GetDesc(&desc);
		desc.Width = 1;
		desc.Height = 1;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.SampleDesc.Count = 1;
		desc.SampleDesc.Quality = 0;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		desc.MiscFlags = 0;
		ComPtr<ID3D11Texture2D> staging;
		if (SUCCEEDED(d->device->CreateTexture2D(&desc, nullptr, &staging))) {
			const D3D11_BOX box = {x, y, 0, x + 1, y + 1, 1};
			d->context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, d->textures[slot].Get(), 0, &box);
			D3D11_MAPPED_SUBRESOURCE mapped = {};
			if (SUCCEEDED(d->context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
				std::memcpy(bgra, mapped.pData, 4);
				d->context->Unmap(staging.Get(), 0);
				ok = true;
			}
		}
	}
	obs_leave_graphics();
	return ok;
}
```

- [ ] **Step 10: The engine's API.** In `src/engine/engine.h`, add `#include "core/filter_rules.h"`; before `namespace yavcu {` add:

```cpp
struct obs_source; // libobs's obs_source_t, for the filter windows' panel (plan 15)
```

and after `struct PluginLoadOptions`:

```cpp
// The user's filters at start (plan 15): filters.json, the crash guard's marker, and the filters held back.
struct FilterSetup {
	std::string file_path;            // filters.json
	std::string marker_path;          // filter_loading.txt; empty: no guard
	std::vector<std::string> crashed; // [filters] crashed: these filters are held back
};
```

In `class Engine`, after `void setPreviewFrames(bool on);`:

```cpp
	// The user's filters (plan 15, engine/filter_chain.h). Owner thread. They are on every source after the frame tap and the
	// sync beep, in their lists' order (video, then audio), and they stay when the source changes. Every call that runs a
	// filter's own set-up or change code is guarded by the marker file of the last loadFilters (see FilterChain).
	// Replaces the lists with the filters of setup.file_path, set up one at a time (the current source gets them at once).
	FilterFileStatus loadFilters(const FilterSetup &setup, bool *kept_bad);
	bool saveFilters(const std::string &path) const;
	std::vector<FilterType> filterTypes(FilterKind kind) const;   // the Add menu, sorted
	std::string filterTypeName(const std::string &type_id) const; // the display name; the id when it is not registered
	std::vector<FilterRow> filters(FilterKind kind) const;
	uint64_t addFilter(FilterKind kind, const std::string &type_id); // 0: not added
	void removeFilter(uint64_t id);
	bool renameFilter(uint64_t id, const std::string &name);
	void setFilterEnabled(uint64_t id, bool enabled);
	bool moveFilter(uint64_t id, int delta);
	void changeFilterSettings(uint64_t id, const std::string &settings_json);
	void resetFilterSettings(uint64_t id);
	bool retryFilter(uint64_t id);
	obs_source *filterSource(uint64_t id) const; // for the properties panel; null unless the filter is set up
	// The self-test: the graphics-card time of drawing the capture with its filters (FilterChain::setTiming).
	void setFilterTiming(bool on);
	void filterTimingTotals(uint64_t *frames, uint64_t *total_ns) const;
	// Checks: the filters on the current source in the order applied, the program's own included (empty without a source); a
	// filter's settings as JSON; a pixel of the newest frame published (FrameTap::pixelForCheck).
	std::vector<std::string> sourceFilterNamesForCheck() const;
	std::string filterSettingsJsonForCheck(uint64_t id) const;
	bool canvasPixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4]);
```

In `src/engine/engine.cpp`: add `#include "engine/filter_chain.h"`. In `struct Engine::Impl`, after `FrameTap tap;` add `FilterChain filters; // the user's filters (plan 15)`. In `setSource`, after `tap.attachTo(source);` add:

```cpp
		filters.attachTo(source); // the user's filters after the program's own (plan 15)
```

In `clearSource`, before `tap.detach();` add:

```cpp
		filters.detach(); // the user's filters stay for the next source (plan 15)
```

In `Engine::start`, after the two lines `if (!d->tap.installed())` / `return fail("The frame handoff could not be set up.", true);` add `d->filters.install();`. In `Engine::stop`, after `d->clearSource();` add `d->filters.uninstall();`. Add at the end of the file, before the closing `} // namespace yavcu`:

```cpp
FilterFileStatus Engine::loadFilters(const FilterSetup &setup, bool *kept_bad)
{
	if (kept_bad)
		*kept_bad = false;
	if (!d->running)
		return FilterFileStatus::Missing;
	return d->filters.load(setup.file_path, setup.marker_path, setup.crashed, kept_bad);
}

bool Engine::saveFilters(const std::string &path) const
{
	return d->running && d->filters.save(path);
}

std::vector<FilterType> Engine::filterTypes(FilterKind kind) const
{
	return d->running ? d->filters.types(kind) : std::vector<FilterType>();
}

std::string Engine::filterTypeName(const std::string &type_id) const
{
	const char *name = d->running ? obs_source_get_display_name(type_id.c_str()) : nullptr;
	return name && *name ? std::string(name) : type_id;
}

std::vector<FilterRow> Engine::filters(FilterKind kind) const
{
	return d->running ? d->filters.rows(kind) : std::vector<FilterRow>();
}

uint64_t Engine::addFilter(FilterKind kind, const std::string &type_id)
{
	return d->running ? d->filters.add(kind, type_id) : 0;
}

void Engine::removeFilter(uint64_t id)
{
	if (d->running)
		d->filters.remove(id);
}

bool Engine::renameFilter(uint64_t id, const std::string &name)
{
	return d->running && d->filters.rename(id, name);
}

void Engine::setFilterEnabled(uint64_t id, bool enabled)
{
	if (d->running)
		d->filters.setEnabled(id, enabled);
}

bool Engine::moveFilter(uint64_t id, int delta)
{
	return d->running && d->filters.move(id, delta);
}

void Engine::changeFilterSettings(uint64_t id, const std::string &settings_json)
{
	if (d->running)
		d->filters.changeSettings(id, settings_json);
}

void Engine::resetFilterSettings(uint64_t id)
{
	if (d->running)
		d->filters.resetSettings(id);
}

bool Engine::retryFilter(uint64_t id)
{
	return d->running && d->filters.retry(id);
}

obs_source *Engine::filterSource(uint64_t id) const
{
	return d->running ? d->filters.source(id) : nullptr;
}

void Engine::setFilterTiming(bool on)
{
	if (d->running)
		d->filters.setTiming(on);
}

void Engine::filterTimingTotals(uint64_t *frames, uint64_t *total_ns) const
{
	*frames = 0;
	*total_ns = 0;
	if (d->running)
		d->filters.timingTotals(frames, total_ns);
}

std::vector<std::string> Engine::sourceFilterNamesForCheck() const
{
	return d->running ? d->filters.attachedNames() : std::vector<std::string>();
}

std::string Engine::filterSettingsJsonForCheck(uint64_t id) const
{
	return d->running ? d->filters.settingsJson(id) : std::string();
}

bool Engine::canvasPixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4])
{
	return d->running && d->tap.pixelForCheck(x, y, bgra);
}
```

In `src/CMakeLists.txt`, add `engine/filter_chain.h engine/filter_chain.cpp` to `yavcu_engine` after the filter_file line.

- [ ] **Step 11: Build and run the unit tests and the engine check.** `& $CTest --test-dir build\app -C RelWithDebInfo -R '^(unit|engine)$' --output-on-failure`. Expected: `unit` passes; in `engine` the new lines PASS (the Color Correction line prints three triples, the first and the third within 3 of each other; the order lines list `YAVCU frame tap | YAVCU sync beep | ...`), "the engine stops with no memory leak" and "the engine creates no folders in the program folder" still PASS; only the known sound lines fail. If the gamma line fails with "with" equal to "without", print `engine.filterSettingsJsonForCheck(color)` in that report line and report it (BLOCKED): the plan assumes `color_filter_v2` takes `gamma`.

- [ ] **Step 12: Run selftest and ui** (`.\build.bat` is fine): unchanged results.

- [ ] **Step 13: Commit.**

```bash
git add src/engine/filter_file.h src/engine/filter_file.cpp src/engine/filter_chain.h src/engine/filter_chain.cpp src/engine/engine.h src/engine/engine.cpp src/engine/frame_tap.h src/engine/frame_tap.cpp src/CMakeLists.txt tests/CMakeLists.txt tests/test_filter_file.cpp tests/engine_check.cpp
git commit -m "Filters: the engine's filter chain (after the program's own filters, kept across sources), filters.json, the guarded steps, the timer"
```

---

### Task 3: The crash filter, the marker at start, the filter check, the viewer loads the filters

**Files:**
- Create: `src/app/filter_start.h`, `src/app/filter_start.cpp`, `src/app/filter_check.h`, `src/app/filter_check.cpp`
- Modify: `tests/test_plugins/yavcu_test_ok.cpp`, `src/app/main.cpp`, `src/app/viewer.cpp`, `src/CMakeLists.txt` (yavcu: the four app files after `app/plugin_start.h app/plugin_start.cpp app/plugin_check.h app/plugin_check.cpp`), `tests/CMakeLists.txt` (the `filters` entry after `plugins`)

**Interfaces:**
- Consumes: Task 1 (`FilterMarker`, `ParseFilterMarker`, `HeldBackItem`, `WithoutCrashedFilter`, `FilterCrashNoticeText`, `FilterFileNoticeText`, `FilterStateName`, `Settings::filters`), Task 2 (`FilterSetup`, `Engine::loadFilters`, `filters`, `retryFilter`, `changeFilterSettings`, `saveFilters`, `filterTypeName`), plan 14's `PluginOptions` and `PluginMarkerPath` (`app/plugin_start.h`).
- Produces:
  - `QString FilterMarkerPath(const QString &settings_folder);`, `QString FilterFilePath(const QString &settings_folder);`
  - `bool TakeFilterCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path, yavcu::FilterMarker *marker, QString *log);`
  - `yavcu::FilterSetup FilterSetupFor(const QString &settings_folder, const yavcu::Settings &settings);`
  - In `RunViewer` (Task 5 uses them): `filter_crashed` (bool), `filter_marker` (`yavcu::FilterMarker`), `filters_status` (`yavcu::FilterFileStatus`), `filters_kept` (bool).
  - The test plugin `yavcu-test-ok` registers `yavcu_test_crash_filter` (a pass-through video filter whose `create` and `update` end the process with exit code 3 while its setting `crash` is true; property `crash`, default false).

- [ ] **Step 1: The crash filter.** Replace `tests/test_plugins/yavcu_test_ok.cpp` with:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// A test plugin of the checks: it loads and registers two video filters that pass the picture through. yavcu_test_filter is
// plan 14's. yavcu_test_crash_filter (plan 15) ends the process in its create and in its update while its setting "crash" is
// true, as a filter that crashes while it is set up or changed would: TerminateProcess instead of a real crash or abort(), the
// same sudden end without Windows Error Reporting's window, which would block an unattended check.
#include <windows.h>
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

const char *CrashFilterName(void *)
{
	return "YAVCU test crash filter";
}

void EndIfAsked(obs_data_t *settings)
{
	if (obs_data_get_bool(settings, "crash"))
		TerminateProcess(GetCurrentProcess(), 3);
}

void *TestFilterCreate(obs_data_t *, obs_source_t *source)
{
	return new TestFilter{source};
}

void *CrashFilterCreate(obs_data_t *settings, obs_source_t *source)
{
	EndIfAsked(settings);
	return new TestFilter{source};
}

// A video filter's update runs on libobs's graphics thread at its next tick.
void CrashFilterUpdate(void *, obs_data_t *settings)
{
	EndIfAsked(settings);
}

void CrashFilterDefaults(obs_data_t *settings)
{
	obs_data_set_default_bool(settings, "crash", false);
}

obs_properties_t *CrashFilterProperties(void *)
{
	obs_properties_t *props = obs_properties_create();
	obs_properties_add_bool(props, "crash", "End the program when set up or changed");
	return props;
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

	obs_source_info crash = {};
	crash.id = "yavcu_test_crash_filter";
	crash.type = OBS_SOURCE_TYPE_FILTER;
	crash.output_flags = OBS_SOURCE_VIDEO;
	crash.get_name = CrashFilterName;
	crash.create = CrashFilterCreate;
	crash.destroy = TestFilterDestroy;
	crash.update = CrashFilterUpdate;
	crash.get_defaults = CrashFilterDefaults;
	crash.get_properties = CrashFilterProperties;
	crash.video_render = TestFilterRender;
	obs_register_source(&crash);
	return true;
}
```

- [ ] **Step 2: Build; run `plugins`.** `& $CTest --test-dir build\app -C RelWithDebInfo -R '^plugins$' --output-on-failure`: still `RESULT: PASS` (the plugin loads as before; it registers one type more).

- [ ] **Step 3: Write `src/app/filter_start.h` and `.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
#include "core/filter_rules.h"
#include "core/settings.h"
#include "engine/engine.h"

// Plan 15's crash guard around the setting up of the saved filters.

// <settings_folder>/filter_loading.txt and <settings_folder>/filters.json, with native separators.
QString FilterMarkerPath(const QString &settings_folder);
QString FilterFilePath(const QString &settings_folder);
// Before the filters are set up: a filter_loading.txt left in settings_folder names the filter, and the step, that closed the
// program at the last start. For the step "set up" its item is added to settings->filters.crashed (once) and the settings are
// saved at once to save_path (unless it is empty: saving is off this session); then the file is deleted. True with *marker when
// the file named a filter; false when there is no file or it named none (it is deleted too). *log gets a line for the engine's
// log (empty without a file).
bool TakeFilterCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			   yavcu::FilterMarker *marker, QString *log);
// The engine's filter setup: filters.json and the marker in settings_folder, and the [filters] crashed items.
yavcu::FilterSetup FilterSetupFor(const QString &settings_folder, const yavcu::Settings &settings);
```

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/filter_start.h"
#include <QDir>
#include <QFile>

QString FilterMarkerPath(const QString &settings_folder)
{
	return QDir::toNativeSeparators(QDir(settings_folder).filePath(QStringLiteral("filter_loading.txt")));
}

QString FilterFilePath(const QString &settings_folder)
{
	return QDir::toNativeSeparators(QDir(settings_folder).filePath(QStringLiteral("filters.json")));
}

bool TakeFilterCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			   yavcu::FilterMarker *marker, QString *log)
{
	log->clear();
	const QString path = FilterMarkerPath(settings_folder);
	QFile file(path);
	if (!file.exists())
		return false;
	QByteArray text;
	if (file.open(QIODevice::ReadOnly)) {
		text = file.readAll();
		file.close();
	}
	yavcu::FilterMarker found;
	if (!yavcu::ParseFilterMarker(text.toStdString(), &found)) {
		QFile::remove(path);
		*log = QStringLiteral("filters: %1 named no filter; it is deleted").arg(path);
		return false;
	}
	const QString item = QString::fromStdString(yavcu::HeldBackItem(found));
	bool saved = true;
	if (!item.isEmpty()) {
		if (!settings->filters.crashed.contains(item))
			settings->filters.crashed.append(item);
		saved = !save_path.isEmpty() && yavcu::SaveSettings(save_path, *settings);
	}
	// Deleted only after the settings were saved: a crash before this line finds the file again at the next start.
	QFile::remove(path);
	const QString outcome = item.isEmpty() ? QStringLiteral("nothing is held back")
				: saved	       ? QStringLiteral("it is held back; [filters] crashed is saved")
					       : QStringLiteral("it is held back; the settings cannot be saved this session");
	*log = QStringLiteral("filters: the %1 filter %2 (%3) closed the program at the step \"%4\" at the last start; %5")
		       .arg(QString::fromLatin1(yavcu::FilterKindName(found.kind)), QString::fromStdString(found.name),
			    QString::fromStdString(found.type_id), QString::fromLatin1(yavcu::FilterStepName(found.step)), outcome);
	*marker = found;
	return true;
}

yavcu::FilterSetup FilterSetupFor(const QString &settings_folder, const yavcu::Settings &settings)
{
	yavcu::FilterSetup setup;
	setup.file_path = FilterFilePath(settings_folder).toStdString();
	setup.marker_path = FilterMarkerPath(settings_folder).toStdString();
	for (const QString &item : settings.filters.crashed)
		setup.crashed.push_back(item.toStdString());
	return setup;
}
```

- [ ] **Step 4: Write the filter check, `src/app/filter_check.h` and `.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

// yavcu --filter-child <settings folder> <plugin folder> <out file> <action> (plan 15): loads the settings of the folder, takes a
// filter crash marker as the normal start does, starts the engine with the plugins of <plugin folder> (yavcu-test-crash held
// back), sets up the filters of the folder's filters.json, starts the test pattern (the first capture: each filter is attached),
// writes what it found to <out file> line by line (flushed, so a run that ends inside a filter leaves what it wrote), then does
// the action: start (nothing more), retry (Try Again on "Crash Test"), change-crash (sets "Crash Test"'s crash to true). Run by
// the filter check only; needs no QApplication.
int RunFilterChild(const QString &settings_folder, const QString &plugin_folder, const QString &out_path, const QString &action);
// yavcu --filter-check <report> <test plugin folder>: runs the child seven times with one temporary settings folder and a
// filters.json with Color Correction, the crash filter and Sharpen, and checks the guard's three steps. Needs the QApplication
// of main().
int RunFilterCheck(const QString &report_path, const QString &plugin_folder);
```

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/filter_check.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>
#include <string>
#include <vector>
#include "app/check_harness.h"
#include "app/filter_start.h"
#include "app/plugin_start.h"
#include "core/filter_rules.h"
#include "core/settings.h"
#include "engine/engine.h"

using check::Check;
using check::Line;

namespace {

const char *const kCrashName = "Crash Test";

void Put(QFile &out, const QString &line)
{
	out.write((line + QLatin1Char('\n')).toUtf8());
	out.flush();
}

QString MarkerLine(bool taken, const yavcu::FilterMarker &m)
{
	if (!taken)
		return QStringLiteral("marker taken: (none)");
	return QStringLiteral("marker taken: %1|%2|%3|%4")
		.arg(QString::fromLatin1(yavcu::FilterStepName(m.step)), QString::fromLatin1(yavcu::FilterKindName(m.kind)),
		     QString::fromStdString(m.name), QString::fromStdString(m.type_id));
}

void PutRows(QFile &out, yavcu::Engine &engine, const QString &prefix)
{
	for (const yavcu::FilterKind kind : {yavcu::FilterKind::Video, yavcu::FilterKind::Audio}) {
		for (const yavcu::FilterRow &row : engine.filters(kind))
			Put(out, QStringLiteral("%1\t%2\t%3\t%4")
					 .arg(prefix, QString::fromLatin1(yavcu::FilterKindName(kind)), QString::fromStdString(row.name),
					      QString::fromStdString(yavcu::FilterStateName(row.state))));
	}
}

uint64_t IdOf(yavcu::Engine &engine, const char *name)
{
	for (const yavcu::FilterRow &row : engine.filters(yavcu::FilterKind::Video))
		if (row.name == name)
			return row.id;
	return 0;
}

} // namespace

int RunFilterChild(const QString &settings_folder, const QString &plugin_folder, const QString &out_path, const QString &action)
{
	const QString ini = QDir(settings_folder).filePath(QStringLiteral("yavcu.ini"));
	yavcu::Settings settings;
	yavcu::LoadSettings(ini, &settings);
	yavcu::FilterMarker marker;
	QString marker_log;
	const bool taken = TakeFilterCrashMarker(settings_folder, &settings, ini, &marker, &marker_log);
	yavcu::PluginLoadOptions plugin_options = PluginOptions(settings_folder, settings, false, plugin_folder);
	// The test plugin that ends the process while it loads would end every run: it is held back as a normal start holds it.
	plugin_options.crashed.push_back("yavcu-test-crash");

	QFile out(out_path);
	if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return 4;
	yavcu::Engine engine;
	std::string error;
	if (!engine.start(QDir(settings_folder).filePath(QStringLiteral("yavcu.log")).toStdString(),
			  QDir(settings_folder).filePath(QStringLiteral("plugin_config")).toStdString(), &error, &plugin_options)) {
		Put(out, QStringLiteral("engine error: %1").arg(QString::fromStdString(error)));
		return 5;
	}
	if (!marker_log.isEmpty())
		engine.log(marker_log.toStdString());
	Put(out, MarkerLine(taken, marker));
	bool kept = false;
	const yavcu::FilterFileStatus status = engine.loadFilters(FilterSetupFor(settings_folder, settings), &kept);
	Put(out, QStringLiteral("file: %1")
			 .arg(status == yavcu::FilterFileStatus::Missing  ? QStringLiteral("missing")
			      : status == yavcu::FilterFileStatus::Loaded ? QStringLiteral("loaded")
									  : QStringLiteral("unreadable")));
	// The notices a normal start shows once (MainWindow::noteFilterCrash and noteFilterFileUnreadable post these texts).
	if (taken)
		Put(out, QStringLiteral("notice: %1")
				 .arg(QString::fromStdString(yavcu::FilterCrashNoticeText(marker, engine.filterTypeName(marker.type_id)))));
	if (status == yavcu::FilterFileStatus::Unreadable)
		Put(out, QStringLiteral("notice: %1").arg(QString::fromStdString(yavcu::FilterFileNoticeText(kept))));
	// The first capture: each filter is attached (its filter_add) under the guard, as at the viewer's first capture.
	engine.setTestPattern(320, 180, 30);
	PutRows(out, engine, QStringLiteral("row"));
	Put(out, QStringLiteral("crashed: %1").arg(settings.filters.crashed.join(QLatin1Char(','))));
	if (action == QLatin1String("retry")) {
		const uint64_t id = IdOf(engine, kCrashName);
		Put(out, QStringLiteral("retrying %1").arg(QLatin1String(kCrashName)));
		const bool ok = id && engine.retryFilter(id);
		Put(out, QStringLiteral("retry: %1").arg(ok ? QStringLiteral("yes") : QStringLiteral("no")));
		if (ok) {
			// What the window does after a Try Again that worked: the item leaves [filters] crashed, both files are saved.
			std::vector<std::string> crashed;
			for (const QString &item : settings.filters.crashed)
				crashed.push_back(item.toStdString());
			settings.filters.crashed.clear();
			for (const std::string &item : yavcu::WithoutCrashedFilter(crashed, yavcu::FilterKind::Video, kCrashName))
				settings.filters.crashed.append(QString::fromStdString(item));
			yavcu::SaveSettings(ini, settings);
			engine.saveFilters(FilterFilePath(settings_folder).toStdString());
		}
		PutRows(out, engine, QStringLiteral("after"));
	} else if (action == QLatin1String("change-crash")) {
		const uint64_t id = IdOf(engine, kCrashName);
		Put(out, QStringLiteral("changing %1").arg(QLatin1String(kCrashName)));
		if (id)
			engine.changeFilterSettings(id, "{\"crash\":true}");
		Put(out, QStringLiteral("change returned"));
	}
	Put(out, QStringLiteral("end"));
	out.close();
	engine.stop();
	return 0;
}

namespace {

struct ChildRun {
	bool started = false;
	bool finished = false;
	int code = -1;
	QStringList lines; // the out file's lines
};

ChildRun RunChild(const QString &settings_folder, const QString &plugin_folder, const QString &action)
{
	const QString out = QDir(settings_folder).filePath(QStringLiteral("child.txt"));
	QFile::remove(out);
	QProcess child;
	child.start(QCoreApplication::applicationFilePath(),
		    {QStringLiteral("--filter-child"), settings_folder, plugin_folder, out, action});
	ChildRun run;
	run.started = child.waitForStarted(30000);
	run.finished = run.started && child.waitForFinished(60000);
	if (run.started && !run.finished) {
		child.kill();
		child.waitForFinished(5000);
	}
	run.code = child.exitCode();
	QFile file(out);
	if (file.open(QIODevice::ReadOnly))
		run.lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	return run;
}

void Print(const ChildRun &run, const QString &label)
{
	const QString how = !run.started ? QStringLiteral("did not start")
			    : run.finished ? QStringLiteral("ended")
					   : QStringLiteral("timed out");
	Line(QStringLiteral("%1: %2, exit code %3").arg(label, how).arg(run.code));
	for (const QString &line : run.lines)
		Line(QStringLiteral("  %1").arg(line));
}

// The state a "row" (or "after") line gives the video filter of that name; "(not listed)" without one.
QString StateIn(const ChildRun &run, const QString &name, const QString &prefix = QStringLiteral("row"))
{
	for (const QString &line : run.lines) {
		const QStringList fields = line.split(QLatin1Char('\t'));
		if (fields.size() == 4 && fields[0] == prefix && fields[1] == QStringLiteral("video") && fields[2] == name)
			return fields[3];
	}
	return QStringLiteral("(not listed)");
}

QStringList NoticesIn(const ChildRun &run)
{
	QStringList notices;
	for (const QString &line : run.lines)
		if (line.startsWith(QStringLiteral("notice: ")))
			notices << line.mid(8);
	return notices;
}

bool ReadMarker(const QString &settings_folder, yavcu::FilterMarker *marker)
{
	QFile file(FilterMarkerPath(settings_folder));
	return file.open(QIODevice::ReadOnly) && yavcu::ParseFilterMarker(file.readAll().toStdString(), marker);
}

QByteArray ReadAll(const QString &path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool WriteAll(const QString &path, const QByteArray &bytes)
{
	QFile file(path);
	return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

// The three filters, in OBS's format: the keys obs_load_source reads; the others take their defaults.
QByteArray InitialFilters()
{
	return QByteArray(R"({
    "filters": [
        {"id": "color_filter", "versioned_id": "color_filter_v2", "name": "Color Correction", "enabled": true,
         "settings": {"gamma": 0.5}, "private_settings": {"yavcu_kind": "video"}},
        {"id": "yavcu_test_crash_filter", "versioned_id": "yavcu_test_crash_filter", "name": "Crash Test", "enabled": true,
         "settings": {"crash": true}, "private_settings": {"yavcu_kind": "video"}},
        {"id": "sharpness_filter", "versioned_id": "sharpness_filter_v2", "name": "Sharpen", "enabled": true,
         "settings": {}, "private_settings": {"yavcu_kind": "video"}}
    ]
}
)");
}

// The crash filter's setting "crash" in filters.json: read (found false when there is no such entry) or written.
bool CrashSetting(const QString &path, bool *crash)
{
	const QJsonArray filters = QJsonDocument::fromJson(ReadAll(path)).object().value(QStringLiteral("filters")).toArray();
	for (const QJsonValue &value : filters) {
		const QJsonObject entry = value.toObject();
		if (entry.value(QStringLiteral("name")).toString() == QLatin1String(kCrashName)) {
			*crash = entry.value(QStringLiteral("settings")).toObject().value(QStringLiteral("crash")).toBool(false);
			return true;
		}
	}
	return false;
}

bool SetCrashSetting(const QString &path, bool crash)
{
	QJsonObject root = QJsonDocument::fromJson(ReadAll(path)).object();
	QJsonArray filters = root.value(QStringLiteral("filters")).toArray();
	bool found = false;
	for (qsizetype i = 0; i < filters.size(); ++i) {
		QJsonObject entry = filters[i].toObject();
		if (entry.value(QStringLiteral("name")).toString() != QLatin1String(kCrashName))
			continue;
		QJsonObject settings = entry.value(QStringLiteral("settings")).toObject();
		settings.insert(QStringLiteral("crash"), crash);
		entry.insert(QStringLiteral("settings"), settings);
		filters[i] = entry;
		found = true;
	}
	root.insert(QStringLiteral("filters"), filters);
	return found && WriteAll(path, QJsonDocument(root).toJson());
}

} // namespace

int RunFilterCheck(const QString &report_path, const QString &plugin_folder)
{
	if (!check::Open(report_path))
		return 1;
	Line(QStringLiteral("test plugins: %1").arg(QDir::toNativeSeparators(plugin_folder)));
	const bool built = QFileInfo::exists(QDir(plugin_folder).filePath(QStringLiteral("yavcu-test-ok/bin/64bit/yavcu-test-ok.dll")));
	Check(built, "the test plugin yavcu-test-ok (with the crash filter) is built");
	QTemporaryDir temp;
	Check(temp.isValid(), "a temporary settings folder");
	if (!built || !temp.isValid())
		return check::Finish();
	const QString folder = temp.path();
	const QString ini = QDir(folder).filePath(QStringLiteral("yavcu.ini"));
	const QString file = FilterFilePath(folder);
	const QString held = QStringLiteral("video:Crash Test");
	const QString crash_name = QLatin1String(kCrashName);
	Check(WriteAll(file, InitialFilters()), "filters.json holds Color Correction, the crash filter (crash true) and Sharpen");
	const QByteArray initial = ReadAll(file);
	const QString set_up_notice = QString::fromStdString(yavcu::FilterCrashNoticeText(
		{yavcu::FilterStep::SetUp, yavcu::FilterKind::Video, kCrashName, "yavcu_test_crash_filter"}, std::string()));
	const QString change_notice = QString::fromStdString(yavcu::FilterCrashNoticeText(
		{yavcu::FilterStep::Change, yavcu::FilterKind::Video, kCrashName, "yavcu_test_crash_filter"}, std::string()));
	yavcu::FilterMarker marker;

	// Run 1: Color Correction is set up, then the crash filter's create ends the process.
	const ChildRun first = RunChild(folder, plugin_folder, QStringLiteral("start"));
	Print(first, QStringLiteral("run 1"));
	Check(first.finished && first.code == 3, "run 1 ended inside the crash filter's set-up (exit code 3)");
	Check(ReadMarker(folder, &marker) && marker.step == yavcu::FilterStep::SetUp && marker.kind == yavcu::FilterKind::Video &&
		      marker.name == kCrashName && marker.type_id == "yavcu_test_crash_filter",
	      "run 1 left filter_loading.txt naming the crash filter and the step set up");

	// Run 2: the marker is taken, the crash filter is held back, the other two are set up.
	const ChildRun second = RunChild(folder, plugin_folder, QStringLiteral("start"));
	Print(second, QStringLiteral("run 2"));
	Check(second.finished && second.code == 0, "run 2 started and ended normally");
	Check(second.lines.contains(QStringLiteral("marker taken: set up|video|Crash Test|yavcu_test_crash_filter")),
	      "run 2 took the marker");
	Check(StateIn(second, crash_name) == QStringLiteral("held back") &&
		      StateIn(second, QStringLiteral("Color Correction")) == QStringLiteral("ready") &&
		      StateIn(second, QStringLiteral("Sharpen")) == QStringLiteral("ready"),
	      "run 2 holds the crash filter back and sets up Color Correction and Sharpen");
	Check(NoticesIn(second) == QStringList({set_up_notice}), "run 2 has the set-up notice, once");
	Check(!QFileInfo::exists(FilterMarkerPath(folder)), "run 2 left no filter_loading.txt");
	Check(ReadAll(file) == initial, "run 2 left filters.json unchanged");
	yavcu::Settings saved;
	yavcu::LoadSettings(ini, &saved);
	Check(saved.filters.crashed == QStringList({held}), "yavcu.ini holds [filters] crashed=video:Crash Test");

	// Run 3: Try Again with crash still true: set up again under the guard, and the process ends again.
	const ChildRun third = RunChild(folder, plugin_folder, QStringLiteral("retry"));
	Print(third, QStringLiteral("run 3"));
	Check(third.finished && third.code == 3 && third.lines.contains(QStringLiteral("retrying Crash Test")) &&
		      !third.lines.contains(QStringLiteral("retry: yes")),
	      "run 3: Try Again set the crash filter up again and the program ended inside it");
	Check(ReadMarker(folder, &marker) && marker.step == yavcu::FilterStep::SetUp && marker.name == kCrashName,
	      "run 3 left the marker of the step set up");

	// Run 4: held back again.
	const ChildRun fourth = RunChild(folder, plugin_folder, QStringLiteral("start"));
	Print(fourth, QStringLiteral("run 4"));
	yavcu::LoadSettings(ini, &saved);
	Check(fourth.finished && fourth.code == 0 && StateIn(fourth, crash_name) == QStringLiteral("held back") &&
		      saved.filters.crashed == QStringList({held}) && ReadAll(file) == initial,
	      "run 4 holds it back again, with one crashed item, and filters.json unchanged");

	// Run 5: with crash false in the file, Try Again sets it up and clears [filters] crashed.
	Check(SetCrashSetting(file, false), "the crash filter's setting crash is set false in filters.json");
	const ChildRun fifth = RunChild(folder, plugin_folder, QStringLiteral("retry"));
	Print(fifth, QStringLiteral("run 5"));
	yavcu::LoadSettings(ini, &saved);
	Check(fifth.finished && fifth.code == 0 && fifth.lines.contains(QStringLiteral("retry: yes")) &&
		      StateIn(fifth, crash_name, QStringLiteral("after")) == QStringLiteral("ready"),
	      "run 5: Try Again sets the crash filter up");
	Check(saved.filters.crashed.isEmpty(), "and [filters] crashed is empty again");
	Check(!QFileInfo::exists(FilterMarkerPath(folder)), "run 5 left no filter_loading.txt");

	// Run 6: a change that crashes (crash set true in the running child): filters.json keeps the settings from before it.
	const ChildRun sixth = RunChild(folder, plugin_folder, QStringLiteral("change-crash"));
	Print(sixth, QStringLiteral("run 6"));
	Check(sixth.finished && sixth.code == 3 && sixth.lines.contains(QStringLiteral("changing Crash Test")) &&
		      !sixth.lines.contains(QStringLiteral("change returned")),
	      "run 6 ended inside the crash filter's update");
	Check(ReadMarker(folder, &marker) && marker.step == yavcu::FilterStep::Change && marker.name == kCrashName,
	      "run 6 left the marker of the step change");
	bool crash = true;
	Check(CrashSetting(file, &crash) && !crash, "filters.json still holds crash false");

	// Run 7: nothing is held back; the filter is set up with the settings from before the change.
	const ChildRun seventh = RunChild(folder, plugin_folder, QStringLiteral("start"));
	Print(seventh, QStringLiteral("run 7"));
	yavcu::LoadSettings(ini, &saved);
	Check(seventh.finished && seventh.code == 0 &&
		      seventh.lines.contains(QStringLiteral("marker taken: change|video|Crash Test|yavcu_test_crash_filter")) &&
		      StateIn(seventh, crash_name) == QStringLiteral("ready") && saved.filters.crashed.isEmpty(),
	      "run 7 takes the change marker, holds nothing back and sets the crash filter up");
	Check(NoticesIn(seventh) == QStringList({change_notice}), "run 7 has the change notice, once");
	return check::Finish();
}
```

`FilterMarker` is an aggregate (Task 1), so `{step, kind, name, type_id}` builds one.

Add to `src/CMakeLists.txt` (yavcu), after `app/plugin_start.h app/plugin_start.cpp app/plugin_check.h app/plugin_check.cpp`: `app/filter_start.h app/filter_start.cpp app/filter_check.h app/filter_check.cpp`.

- [ ] **Step 5: Wire the modes in `src/app/main.cpp`.** Add `#include "app/filter_check.h"`. In `PrintUsage`, after the plugin-check line add `"       yavcu --filter-check <report> <test plugin folder>\n"`. At the top of `main`, after the `--plugin-child` block:

```cpp
	// The filter check's child (plan 15), like the plugin check's.
	if (argc == 6 && std::string(argv[1]) == "--filter-child") {
		SetWorkingDirectoryToExe();
		return RunFilterChild(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]), QString::fromLocal8Bit(argv[4]),
				      QString::fromLocal8Bit(argv[5]));
	}
```

Add `const bool filter_check = mode == "--filter-check" && argc == 4;` after `plugin_check`'s line, add `&& !filter_check` to the "not a complete mode" condition, change the test plugin folder's condition to `(plugin_check || filter_check || (ui_check && argc == 4))`, and after `if (plugin_check) return RunPluginCheck(...);` add:

```cpp
	if (filter_check)
		return RunFilterCheck(QString::fromStdString(report), QString::fromStdString(test_plugin_folder));
```

- [ ] **Step 6: The ctest entry.** In `tests/CMakeLists.txt`, after the `plugins` entry:

```cmake
add_test(NAME filters
  COMMAND yavcu --filter-check "${CMAKE_BINARY_DIR}/filter-check-report.txt" "${CMAKE_BINARY_DIR}/test-plugins"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
# Seven starts of the engine as a child process, each with the test plugins, the saved filters and the test pattern.
set_tests_properties(filters PROPERTIES TIMEOUT 120)
```

- [ ] **Step 7: Build and run `filters`.** `& $CTest --test-dir build\app -C RelWithDebInfo -R '^filters$' --output-on-failure`. Expected: `RESULT: PASS`; `build\app\filter-check-report.txt` shows runs 1, 3 and 6 with exit code 3 and runs 2, 4, 5 and 7 with their rows. No window opens. If run 6 ends with code 0 ("change returned" listed), the update did not run within the wait: report the child's lines (BLOCKED), do not lengthen the wait.

- [ ] **Step 8: The normal start takes the marker and loads the filters.** In `src/app/viewer.cpp`, add `#include "app/filter_start.h"`. After the line `const QString crashed_plugin = TakePluginCrashMarker(...);` add:

```cpp
	// Plan 15: a filter that closed the program while it was set up at the last start is recorded before any filter is set up
	// again.
	yavcu::FilterMarker filter_marker;
	QString filter_marker_log;
	const bool filter_crashed =
		TakeFilterCrashMarker(settings_folder.path(), &settings, save_path, &filter_marker, &filter_marker_log);
```

After the two lines `if (!marker_log.isEmpty())` / `engine.log(marker_log.toStdString());` add:

```cpp
	if (!filter_marker_log.isEmpty())
		engine.log(filter_marker_log.toStdString());
	// The saved filters (plan 15), set up one at a time under the crash guard before the window starts the first capture.
	bool filters_kept = false;
	const yavcu::FilterFileStatus filters_status =
		engine.loadFilters(FilterSetupFor(settings_folder.path(), settings), &filters_kept);
	// Task 5 of plan 15 shows these in boxes; until then they go to the log.
	if (filter_crashed)
		engine.log("filters: notice: " +
			   yavcu::FilterCrashNoticeText(filter_marker, engine.filterTypeName(filter_marker.type_id)));
	if (filters_status == yavcu::FilterFileStatus::Unreadable)
		engine.log("filters: notice: " + yavcu::FilterFileNoticeText(filters_kept));
```

The first-run check runs the viewer with its own temporary folder as the settings folder, so its filters are its own (none). Do not run the normal viewer: this is checked by the review and by the owner.

- [ ] **Step 9: Build and run all checks except live and first-run** (`.\build.bat`). Expected: `unit`, `plugins`, `filters`, `selftest`, `ui`, `frc` pass; `engine` only its known lines.

- [ ] **Step 10: Commit.**

```bash
git add tests/test_plugins/yavcu_test_ok.cpp src/app/filter_start.h src/app/filter_start.cpp src/app/filter_check.h src/app/filter_check.cpp src/app/main.cpp src/app/viewer.cpp src/CMakeLists.txt tests/CMakeLists.txt
git commit -m "Filters: the crash filter, the marker taken at start, the filter check, the viewer sets up the saved filters"
```

---

### Task 4: OBS's properties panel compiled in, with the program's keyboard fixes

**Files:**
- Create: `src/ui/filter_panel.h`, `src/ui/filter_panel.cpp`, `src/app/ui_check_filters.cpp`
- Modify: `CMakeLists.txt` (`find_package(obs-frontend-api ...)`), `src/CMakeLists.txt` (the library `obs_properties_view` before `add_executable(yavcu`; yavcu: `ui/filter_panel.h ui/filter_panel.cpp` after `ui/plugins_dialog.h ui/plugins_dialog.cpp`, `app/ui_check_filters.cpp` after `app/ui_check_plugins.cpp`, and the link), `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`

**Interfaces:**
- Consumes: Task 2 (`Engine::addFilter`, `removeFilter`, `filterSource`, `changeFilterSettings`, `resetFilterSettings`, `filterSettingsJsonForCheck`), Task 3's `yavcu_test_filter` (plan 14's, no properties).
- Produces:
  - `class FilterPanel : public QWidget` (`ui/filter_panel.h`): `FilterPanel(yavcu::Engine &engine, QWidget *parent = nullptr)`, `void showFilter(uint64_t id, const QString &note)`, `uint64_t filterId() const`, `void reload()`, `QList<QWidget *> controls() const`, `QLabel *note() const`, `QWidget *view() const`, `bool showsSource(const void *source) const`, `void takeSettings(const std::string &settings_json)`; signals `rebuilt()` and `settingsChanged()`.
  - `uicheck::CheckFilterPanel(yavcu::Engine &engine, bool test_plugins)`.

- [ ] **Step 1: Write the ui check's panel section first** (it fails to build until the panel exists). Create `src/app/ui_check_filters.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's filter sections (plan 15): OBS's properties panel with the program's fixes, and (Task 5) the filter windows.
#include <QAbstractSlider>
#include <QApplication>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QWheelEvent>
#include <string>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/filter_rules.h"
#include "engine/engine.h"
#include "ui/filter_panel.h"

using check::Check;
using check::Line;
using check::RunFor;
using namespace yavcu;

namespace {

// A filter's settings without spaces, so a test of their text does not depend on libobs's JSON layout.
std::string Compact(std::string json)
{
	std::string out;
	for (const char c : json)
		if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
			out += c;
	return out;
}

// The panel's Gamma controls (Color Correction's gamma is a slider with a spin box).
void GammaControls(const FilterPanel &panel, QDoubleSpinBox **spin, QAbstractSlider **slider)
{
	*spin = nullptr;
	*slider = nullptr;
	for (QWidget *control : panel.controls()) {
		if (control->accessibleName() != QStringLiteral("Gamma"))
			continue;
		if (QDoubleSpinBox *s = qobject_cast<QDoubleSpinBox *>(control))
			*spin = s;
		if (QAbstractSlider *s = qobject_cast<QAbstractSlider *>(control))
			*slider = s;
	}
}

void Wheel(QWidget *target)
{
	const QPointF inside(5, 5);
	QWheelEvent wheel(inside, target->mapToGlobal(inside), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
			  Qt::NoScrollPhase, false);
	QApplication::sendEvent(target, &wheel);
}

} // namespace

namespace uicheck {

void CheckFilterPanel(Engine &engine, bool test_plugins)
{
	Line(QStringLiteral("filter panel:"));
	const uint64_t id = engine.addFilter(FilterKind::Video, "color_filter_v2");
	Check(id != 0, "a Color Correction filter is added through the engine");
	if (!id)
		return;
	FilterPanel panel(engine);
	panel.setAttribute(Qt::WA_ShowWithoutActivating); // a check's window never takes the keyboard focus
	panel.resize(640, 520);
	panel.show();
	panel.showFilter(id, QString());
	RunFor(500); // OBS's panel builds its controls in a queued call
	const QList<QWidget *> controls = panel.controls();
	QStringList names;
	bool all_named = !controls.isEmpty();
	for (QWidget *control : controls) {
		names << QStringLiteral("%1 (%2)").arg(control->accessibleName(), QString::fromLatin1(control->metaObject()->className()));
		all_named = all_named && !control->accessibleName().isEmpty();
	}
	Line(QStringLiteral("  controls: %1").arg(names.join(QStringLiteral(" | "))));
	Check(all_named, "every control of Color Correction's panel has an accessible name");
	Check(panel.view() && panel.view()->objectName() == QStringLiteral("filterSettings") &&
		      panel.view()->accessibleName() == QStringLiteral("Filter settings") && panel.view()->focusPolicy() == Qt::NoFocus,
	      "the panel is filterSettings, named Filter settings, and is no tab stop itself");
	QDoubleSpinBox *gamma = nullptr;
	QAbstractSlider *gamma_slider = nullptr;
	GammaControls(panel, &gamma, &gamma_slider);
	Check(gamma && gamma_slider, "the Gamma property has a slider and a spin box, both named Gamma");
	if (gamma && gamma_slider) {
		// The wheel: OBS's own spin boxes and sliders take it while they have the focus; the panel's filter scrolls instead.
		gamma->setFocus();
		const double spin_before = gamma->value();
		const int slider_before = gamma_slider->value();
		Wheel(gamma);
		Wheel(gamma_slider);
		Check(gamma->value() == spin_before && gamma_slider->value() == slider_before,
		      "the mouse wheel changes neither Gamma control, also with the focus on the spin box");
		gamma->setValue(1.0);
		RunFor(100);
		const std::string json = Compact(engine.filterSettingsJsonForCheck(id));
		Line(QStringLiteral("  settings after Gamma 1.0: %1").arg(QString::fromStdString(json)));
		Check(json.find("\"gamma\":1.0") != std::string::npos, "a value set in the panel reaches the filter at once");
	}
	// Defaults through the engine, and the panel built again from the filter.
	engine.resetFilterSettings(id);
	panel.reload();
	RunFor(500);
	GammaControls(panel, &gamma, &gamma_slider);
	Check(gamma && gamma->value() == 0.0 && Compact(engine.filterSettingsJsonForCheck(id)).find("gamma") == std::string::npos,
	      "after the reset the panel shows Gamma 0 and the filter holds no gamma of its own");
	// A filter without settings (the test plugin's): OBS's text for it, through the program's translator.
	if (test_plugins) {
		const uint64_t plain = engine.addFilter(FilterKind::Video, "yavcu_test_filter");
		panel.showFilter(plain, QString());
		RunFor(500);
		QStringList texts;
		for (QLabel *label : panel.findChildren<QLabel *>())
			if (label->isVisibleTo(&panel))
				texts << label->text();
		Check(texts.contains(QStringLiteral("No properties available")),
		      QStringLiteral("a filter without settings shows OBS's \"No properties available\" (labels: %1)")
			      .arg(texts.join(QStringLiteral(" | "))));
		panel.showFilter(0, QString());
		engine.removeFilter(plain);
	}
	panel.showFilter(0, QStringLiteral("No filter is selected."));
	RunFor(100);
	Check(panel.note()->isVisibleTo(&panel) && panel.note()->text() == QStringLiteral("No filter is selected.") &&
		      panel.controls().isEmpty() && !panel.view(),
	      "without a filter the panel shows its note and no control");
	engine.removeFilter(id);
}

} // namespace uicheck
```

In `src/app/ui_check_sections.h`, after `CheckPlugins`'s declaration:

```cpp
// The filter panel (plan 15) on a Color Correction filter added through the engine: every control named, the panel itself no tab
// stop, the wheel changing no value, a value reaching the filter, a reset shown again, OBS's "No properties available"
// (test_plugins: the test plugin's filter has no settings), the note without a filter. Leaves no filter.
void CheckFilterPanel(yavcu::Engine &engine, bool test_plugins);
```

In `src/app/ui_check.cpp`, after `uicheck::CheckPlugins(engine, window, options.test_plugins);`: `uicheck::CheckFilterPanel(engine, options.test_plugins);`. Add `app/ui_check_filters.cpp` to yavcu in `src/CMakeLists.txt` after `app/ui_check_plugins.cpp`.

- [ ] **Step 2: Build; it fails** (`ui/filter_panel.h` is missing).

- [ ] **Step 3: Compile OBS's panel.** In the top `CMakeLists.txt`, after `find_package(libobs REQUIRED CONFIG)`:

```cmake
# The OBS frontend API: OBS's properties panel (plan 15) asks it whether OBS's theme is dark. The shipped obs-frontend-api.dll has
# no frontend behind it and answers false.
find_package(obs-frontend-api REQUIRED CONFIG)
```

In `src/CMakeLists.txt`, before `add_executable(yavcu`:

```cmake
# OBS's properties panel (plan 15): obs-studio/shared/properties-view and the helper widgets of obs-studio/shared/qt it uses,
# compiled where they are (nothing is copied or changed; GPL-2.0-or-later, like the program). In OBS's tree they are INTERFACE
# libraries whose files join each user; here they form one static library, built with OBS's own options
# (obs-studio/cmake/windows/compilerconfig.cmake and cmake/common/compiler_common.cmake: C++17, /W3). The program's /W4 is for
# its own code.
set(OBS_SHARED "${OBS_ROOT}/shared")
add_library(obs_properties_view STATIC
  "${OBS_SHARED}/properties-view/properties-view.cpp"
  "${OBS_SHARED}/properties-view/properties-view.hpp"
  "${OBS_SHARED}/properties-view/properties-view.moc.hpp"
  "${OBS_SHARED}/properties-view/double-slider.cpp"
  "${OBS_SHARED}/properties-view/double-slider.hpp"
  "${OBS_SHARED}/properties-view/spinbox-ignorewheel.cpp"
  "${OBS_SHARED}/properties-view/spinbox-ignorewheel.hpp"
  "${OBS_SHARED}/qt/wrappers/qt-wrappers.cpp"
  "${OBS_SHARED}/qt/wrappers/qt-wrappers.hpp"
  "${OBS_SHARED}/qt/plain-text-edit/plain-text-edit.cpp"
  "${OBS_SHARED}/qt/plain-text-edit/plain-text-edit.hpp"
  "${OBS_SHARED}/qt/vertical-scroll-area/vertical-scroll-area.cpp"
  "${OBS_SHARED}/qt/vertical-scroll-area/vertical-scroll-area.hpp"
  "${OBS_SHARED}/qt/slider-ignorewheel/slider-ignorewheel.cpp"
  "${OBS_SHARED}/qt/slider-ignorewheel/slider-ignorewheel.hpp"
  "${OBS_SHARED}/qt/icon-label/IconLabel.cpp"
  "${OBS_SHARED}/qt/icon-label/IconLabel.hpp"
  "${OBS_SHARED}/qt/obs-spinbox/AutoSelectLineEdit.cpp"
  "${OBS_SHARED}/qt/obs-spinbox/AutoSelectLineEdit.hpp"
  "${OBS_SHARED}/qt/obs-spinbox/DoubleSpinBox.cpp"
  "${OBS_SHARED}/qt/obs-spinbox/DoubleSpinBox.hpp"
  "${OBS_SHARED}/qt/obs-spinbox/SpinBox.cpp"
  "${OBS_SHARED}/qt/obs-spinbox/SpinBox.hpp")
target_include_directories(obs_properties_view PUBLIC
  "${OBS_SHARED}/properties-view"
  "${OBS_SHARED}/qt/wrappers"
  "${OBS_SHARED}/qt/plain-text-edit"
  "${OBS_SHARED}/qt/vertical-scroll-area"
  "${OBS_SHARED}/qt/slider-ignorewheel"
  "${OBS_SHARED}/qt/icon-label"
  "${OBS_SHARED}/qt/obs-spinbox")
target_link_libraries(obs_properties_view PUBLIC OBS::libobs OBS::obs-frontend-api Qt6::Widgets)
target_compile_options(obs_properties_view PRIVATE /W3 /utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor)
target_compile_definitions(obs_properties_view PRIVATE NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
# AUTOMOC handles the files' own includes of moc_<name>.cpp; properties-view.moc.hpp, which no file includes that way, is moc'd
# into the library's mocs_compilation.cpp because it is listed above.
set_target_properties(obs_properties_view PROPERTIES AUTOMOC ON CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
```

Add `ui/filter_panel.h ui/filter_panel.cpp` to yavcu after `ui/plugins_dialog.h ui/plugins_dialog.cpp`, and `obs_properties_view` to yavcu's libraries: `target_link_libraries(yavcu PRIVATE yavcu_core yavcu_engine yavcu_output obs_properties_view Qt6::Widgets shell32 ole32 uuid dwmapi d3d11 d3dcompiler)`.

- [ ] **Step 4: Write `src/ui/filter_panel.h`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QList>
#include <QString>
#include <QWidget>
#include <cstdint>
#include <string>

class OBSPropertiesView;
class QLabel;
class QVBoxLayout;

namespace yavcu {
class Engine;
}

// The settings of one filter (plan 15): OBS's properties panel (obs-studio/shared/properties-view, OBSPropertiesView) on a copy
// of the filter's settings, with this program's fixes: every control gets an accessible name from its property's description
// (the label OBS shows beside it) and its long description as the accessible description; the mouse wheel never changes a value
// (it scrolls the panel); the editable list's buttons, which OBS draws with theme icons this program does not have, get texts;
// the panel itself is no tab stop. Every change goes at once to Engine::changeFilterSettings (the crash guard's step "change").
class FilterPanel : public QWidget {
	Q_OBJECT
public:
	explicit FilterPanel(yavcu::Engine &engine, QWidget *parent = nullptr);
	~FilterPanel() override;
	// Shows the settings of the filter (it must be set up: Engine::filterSource), or, for 0, the note instead.
	void showFilter(uint64_t id, const QString &note);
	uint64_t filterId() const { return id_; }
	// Builds the panel again from the filter's settings now (after Defaults, or when the filter asks: update_properties).
	void reload();
	// The panel's controls (the widgets a Tab stops at) in their order on the screen, top to bottom and left to right; empty
	// while the note shows or before OBS's panel has built them (it does so in a queued call; rebuilt() follows).
	QList<QWidget *> controls() const;
	QLabel *note() const { return note_; }
	QWidget *view() const; // OBS's panel while a filter's settings show; null otherwise
	// For the panel's update callback (file-local in filter_panel.cpp): whether this panel shows the filter source, and the
	// settings it changed, as JSON.
	bool showsSource(const void *source) const;
	void takeSettings(const std::string &settings_json);

signals:
	void rebuilt();         // the controls were made (again)
	void settingsChanged(); // a setting was changed in the panel and the filter took it

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void build();
	void fixControls();
	void disconnectSource();

	yavcu::Engine &engine_;
	uint64_t id_ = 0;
	QVBoxLayout *layout_ = nullptr;
	QLabel *note_ = nullptr;
	OBSPropertiesView *view_ = nullptr;
	void *signal_source_ = nullptr; // obs_source_t * (one reference) whose update_properties signal is connected
};
```

- [ ] **Step 5: Write `src/ui/filter_panel.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/filter_panel.h"
#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTranslator>
#include <QVBoxLayout>
#include <cstring>
#include <utility>
#include "engine/engine.h"
// OBS's panel and libobs, at OBS's own warning level (the program's /W4 is for its own code).
#pragma warning(push, 3)
#include <obs.h>
#include <properties-view.hpp>
#pragma warning(pop)

namespace {

// The texts OBS's panel asks Qt for by the keys of OBS's own translation, which this program does not load: the English texts
// of obs-studio/frontend/data/locale/en-US.ini for every key properties-view.cpp passes to tr(). Other texts pass through.
class PanelTexts final : public QTranslator {
public:
	using QTranslator::QTranslator;
	bool isEmpty() const override { return false; }
	QString translate(const char *, const char *source, const char *, int) const override
	{
		static const std::pair<const char *, const char *> kTexts[] = {
			{"Basic.PropertiesView.FPS.Rational", "Rational FPS Values"},
			{"Basic.PropertiesView.FPS.Simple", "Simple FPS Values"},
			{"Basic.PropertiesView.FPS.ValidFPSRanges", "Valid FPS Ranges:"},
			{"Basic.PropertiesView.UrlButton.OpenUrl", "Open URL"},
			{"Basic.PropertiesView.UrlButton.Text", "Open this link in your default web browser?"},
			{"Basic.PropertiesView.UrlButton.Text.Url", "URL: %1"},
			{"Basic.PropertiesWindow.AddDir", "Add Directory"},
			{"Basic.PropertiesWindow.AddEditableListDir", "Add directory to '%1'"},
			{"Basic.PropertiesWindow.AddEditableListEntry", "Add entry to '%1'"},
			{"Basic.PropertiesWindow.AddEditableListFiles", "Add files to '%1'"},
			{"Basic.PropertiesWindow.AddFiles", "Add Files"},
			{"Basic.PropertiesWindow.AddURL", "Add Path/URL"},
			{"Basic.PropertiesWindow.AutoSelectFormat", "%1 (autoselect: %2)"},
			{"Basic.PropertiesWindow.EditEditableListEntry", "Edit entry from '%1'"},
			{"Basic.PropertiesWindow.NoProperties", "No properties available"},
			{"Basic.PropertiesWindow.SelectColor", "Select color"},
			{"Basic.PropertiesWindow.SelectFont", "Select font"},
			{"Basic.PropertiesWindow.SelectFont.WindowTitle", "Pick a Font"},
			{"Basic.Settings.Video.Denominator", "Denominator"},
			{"Basic.Settings.Video.Numerator", "Numerator"},
		};
		if (!source)
			return QString();
		for (const auto &[key, text] : kTexts)
			if (std::strcmp(source, key) == 0)
				return QString::fromUtf8(text);
		return QString();
	}
};

void InstallPanelTexts()
{
	static PanelTexts *texts = nullptr;
	if (texts || !QCoreApplication::instance())
		return;
	texts = new PanelTexts(QCoreApplication::instance());
	QCoreApplication::installTranslator(texts);
}

// OBS's editable list draws its buttons with these theme icons (properties-view.cpp, NewButton).
const std::pair<const char *, const char *> kIconTexts[] = {
	{"icon-plus", "Add"}, {"icon-trash", "Remove"}, {"icon-gear", "Edit"}, {"icon-up", "Move Up"}, {"icon-down", "Move Down"}};

QList<FilterPanel *> &Panels()
{
	static QList<FilterPanel *> panels;
	return panels;
}

// OBS's "visual update" callback: called at once on every change, with the panel's copy of the settings.
void OnPanelChange(void *source, obs_data_t *settings)
{
	for (FilterPanel *panel : Panels()) {
		if (panel->showsSource(source)) {
			const char *json = obs_data_get_json(settings);
			panel->takeSettings(json ? json : "{}");
			return;
		}
	}
}

// A filter asks for its panel to be built again (obs_source_update_properties); the signal may come from any thread.
void OnUpdateProperties(void *data, calldata_t *)
{
	FilterPanel *panel = static_cast<FilterPanel *>(data);
	QMetaObject::invokeMethod(panel, [panel] { panel->reload(); }, Qt::QueuedConnection);
}

QString Plain(QString text)
{
	text.remove(QLatin1Char('&'));
	text = text.trimmed();
	if (text.endsWith(QLatin1Char(':')))
		text.chop(1);
	return text.trimmed();
}

// A form row's label: a QLabel, or the widget OBS puts a label and a help icon in.
QString LabelText(QLayoutItem *item)
{
	QWidget *widget = item ? item->widget() : nullptr;
	if (!widget)
		return QString();
	if (QLabel *label = qobject_cast<QLabel *>(widget))
		return Plain(label->text());
	if (QLayout *inner = widget->layout()) {
		for (int i = 0; i < inner->count(); ++i) {
			QLabel *label = qobject_cast<QLabel *>(inner->itemAt(i)->widget());
			if (label && !label->text().isEmpty())
				return Plain(label->text());
		}
	}
	return QString();
}

bool IsControl(QWidget *widget)
{
	return (widget->focusPolicy() & Qt::TabFocus) && !widget->isHidden() && !widget->focusProxy();
}

// Widgets whose children are their own (a spin box's line edit, a combo box's list): not searched further.
bool IsLeaf(QWidget *widget)
{
	return qobject_cast<QAbstractButton *>(widget) || qobject_cast<QAbstractSpinBox *>(widget) ||
	       qobject_cast<QComboBox *>(widget) || qobject_cast<QAbstractSlider *>(widget) ||
	       qobject_cast<QAbstractScrollArea *>(widget) || qobject_cast<QLineEdit *>(widget);
}

void CollectLayout(QLayout *layout, QList<QWidget *> *out);

void CollectWidget(QWidget *widget, QList<QWidget *> *out)
{
	if (IsControl(widget))
		out->append(widget);
	if (!IsLeaf(widget) && widget->layout())
		CollectLayout(widget->layout(), out);
}

void CollectItem(QLayoutItem *item, QList<QWidget *> *out)
{
	if (!item)
		return;
	if (item->widget())
		CollectWidget(item->widget(), out);
	else if (item->layout())
		CollectLayout(item->layout(), out);
}

// In the order on the screen: a form row by row (label, field, or the spanning item), other layouts item by item.
void CollectLayout(QLayout *layout, QList<QWidget *> *out)
{
	if (QFormLayout *form = qobject_cast<QFormLayout *>(layout)) {
		for (int row = 0; row < form->rowCount(); ++row) {
			CollectItem(form->itemAt(row, QFormLayout::LabelRole), out);
			CollectItem(form->itemAt(row, QFormLayout::FieldRole), out);
			CollectItem(form->itemAt(row, QFormLayout::SpanningRole), out);
		}
		return;
	}
	for (int i = 0; i < layout->count(); ++i)
		CollectItem(layout->itemAt(i), out);
}

// A control's name: its row's label; a button's own text after it ("Color: Select color"), or alone in a row without a label (a
// check box); a group's title. The long description (OBS's tooltip) becomes the accessible description.
void NameControls(const QList<QWidget *> &controls, const QString &label)
{
	for (QWidget *control : controls) {
		if (control->accessibleName().isEmpty()) {
			QString own;
			if (QAbstractButton *button = qobject_cast<QAbstractButton *>(control))
				own = Plain(button->text());
			else if (QGroupBox *group = qobject_cast<QGroupBox *>(control))
				own = Plain(group->title());
			QString name = label.isEmpty() ? own : own.isEmpty() ? label : label + QStringLiteral(": ") + own;
			if (name.isEmpty())
				name = Plain(control->toolTip());
			control->setAccessibleName(name);
		}
		if (control->accessibleDescription().isEmpty() && !control->toolTip().isEmpty() &&
		    control->toolTip() != control->accessibleName())
			control->setAccessibleDescription(control->toolTip());
	}
}

void NameRows(QFormLayout *form)
{
	for (int row = 0; row < form->rowCount(); ++row) {
		QLayoutItem *label = form->itemAt(row, QFormLayout::LabelRole);
		QLayoutItem *field = form->itemAt(row, QFormLayout::FieldRole);
		QLayoutItem *span = form->itemAt(row, QFormLayout::SpanningRole);
		if (field) {
			QList<QWidget *> controls;
			CollectItem(field, &controls);
			NameControls(controls, LabelText(label));
		}
		if (!span)
			continue;
		if (QGroupBox *group = qobject_cast<QGroupBox *>(span->widget())) {
			// A group (OBS_PROPERTY_GROUP): its title names it, its rows name their own controls.
			if (group->accessibleName().isEmpty())
				group->setAccessibleName(Plain(group->title()));
			if (QFormLayout *inner = qobject_cast<QFormLayout *>(group->layout()))
				NameRows(inner);
			continue;
		}
		QList<QWidget *> controls;
		CollectItem(span, &controls);
		NameControls(controls, QString());
	}
}

} // namespace

FilterPanel::FilterPanel(yavcu::Engine &engine, QWidget *parent) : QWidget(parent), engine_(engine)
{
	InstallPanelTexts();
	Panels().append(this);
	layout_ = new QVBoxLayout(this);
	layout_->setContentsMargins(0, 0, 0, 0);
	note_ = new QLabel(tr("No filter is selected."), this);
	note_->setObjectName(QStringLiteral("filterPanelNote"));
	note_->setWordWrap(true);
	note_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
	layout_->addWidget(note_, 1);
}

FilterPanel::~FilterPanel()
{
	disconnectSource();
	Panels().removeAll(this);
}

void FilterPanel::showFilter(uint64_t id, const QString &note)
{
	id_ = id;
	if (!note.isEmpty())
		note_->setText(note);
	build();
}

void FilterPanel::reload()
{
	build();
}

QWidget *FilterPanel::view() const
{
	return view_;
}

bool FilterPanel::showsSource(const void *source) const
{
	return id_ && source && engine_.filterSource(id_) == source;
}

void FilterPanel::takeSettings(const std::string &settings_json)
{
	engine_.changeFilterSettings(id_, settings_json);
	emit settingsChanged();
}

QList<QWidget *> FilterPanel::controls() const
{
	QList<QWidget *> out;
	QWidget *container = view_ ? view_->widget() : nullptr;
	if (container && container->layout())
		CollectLayout(container->layout(), &out);
	return out;
}

void FilterPanel::build()
{
	disconnectSource();
	if (view_) {
		view_->hide();
		view_->deleteLater();
		view_ = nullptr;
	}
	obs_source_t *source = id_ ? engine_.filterSource(id_) : nullptr;
	note_->setVisible(source == nullptr);
	if (!source) {
		emit rebuilt();
		return;
	}
	// A copy: the type's defaults with the filter's own values on them. The panel writes into it; the filter's settings change
	// only in Engine::changeFilterSettings, under the crash guard.
	obs_data_t *settings = obs_get_source_defaults(obs_source_get_id(source));
	if (!settings)
		settings = obs_data_create();
	obs_data_t *live = obs_source_get_settings(source);
	obs_data_apply(settings, live);
	obs_data_release(live);
	view_ = new OBSPropertiesView(OBSData(settings), source, (PropertiesReloadCallback)obs_source_properties, nullptr,
				      OnPanelChange);
	obs_data_release(settings);
	view_->SetDeferrable(false); // every change applies at once
	view_->setObjectName(QStringLiteral("filterSettings"));
	view_->setAccessibleName(tr("Filter settings"));
	// The scroll area is no tab stop: Tab goes from control to control (and still scrolls each into view).
	view_->setFocusPolicy(Qt::NoFocus);
	layout_->addWidget(view_, 1);
	connect(view_, &OBSPropertiesView::PropertiesRefreshed, this, [this] {
		fixControls();
		emit rebuilt();
	});
	signal_source_ = obs_source_get_ref(source);
	signal_handler_connect(obs_source_get_signal_handler(source), "update_properties", OnUpdateProperties, this);
}

void FilterPanel::fixControls()
{
	QWidget *container = view_ ? view_->widget() : nullptr;
	QFormLayout *form = container ? qobject_cast<QFormLayout *>(container->layout()) : nullptr;
	if (!form)
		return;
	for (QPushButton *button : container->findChildren<QPushButton *>()) {
		if (!button->text().isEmpty() || !button->icon().isNull())
			continue;
		const QString classes = button->property("class").toString();
		for (const auto &[icon, text] : kIconTexts) {
			if (classes.contains(QLatin1String(icon))) {
				button->setText(QCoreApplication::translate("FilterPanel", text));
				break;
			}
		}
	}
	NameRows(form);
	for (QWidget *control : controls()) {
		if (qobject_cast<QAbstractSpinBox *>(control) || qobject_cast<QAbstractSlider *>(control) ||
		    qobject_cast<QComboBox *>(control))
			control->installEventFilter(this);
	}
}

bool FilterPanel::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::Wheel && view_) {
		// The wheel scrolls the panel; it never changes the value under the mouse.
		QCoreApplication::sendEvent(view_->verticalScrollBar(), event);
		return true;
	}
	return QWidget::eventFilter(watched, event);
}

void FilterPanel::disconnectSource()
{
	if (!signal_source_)
		return;
	obs_source_t *source = static_cast<obs_source_t *>(signal_source_);
	signal_handler_disconnect(obs_source_get_signal_handler(source), "update_properties", OnUpdateProperties, this);
	obs_source_release(source);
	signal_source_ = nullptr;
}
```

- [ ] **Step 6: Build.** Expected: no warning from the program's files; `obs_properties_view` builds without a warning too. If OBS's files do not compile (a header they need is not found), report the first error (BLOCKED): do not copy or edit OBS's files.

- [ ] **Step 7: Run `ui`.** `& $CTest --test-dir build\app -C RelWithDebInfo -R '^ui$' --output-on-failure`. Expected: the `filter panel:` section passes (its `controls:` line lists the six sliders and spin boxes and the two "Select color" buttons with their names, for example `Gamma (DoubleSlider) | Gamma (OBS::DoubleSpinBox) | ... | Color Multiply: Select color (QPushButton)`); every earlier line as before.

- [ ] **Step 8: Commit.**

```bash
git add CMakeLists.txt src/CMakeLists.txt src/ui/filter_panel.h src/ui/filter_panel.cpp src/app/ui_check_filters.cpp src/app/ui_check_sections.h src/app/ui_check.cpp
git commit -m "Filters: OBS's properties panel compiled in place, with accessible names, no wheel changes and OBS's texts"
```

---

### Task 5: The filter windows, the menu entries, saving and the notices

**Files:**
- Create: `src/ui/filters_window.h`, `src/ui/filters_window.cpp`
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp` (the poll, `saveNow`, `closeEvent`), `src/ui/main_window_menus.cpp`, `src/ui/main_window_audio.cpp`, `src/ui/main_window_notices.cpp`, `src/app/viewer.cpp`, `src/app/ui_check_filters.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/app/ui_check_video.cpp`, `src/CMakeLists.txt` (yavcu: `ui/filters_window.h ui/filters_window.cpp` after `ui/filter_panel.h ui/filter_panel.cpp`)

**Interfaces:**
- Consumes: Tasks 1-4 (`FilterRow`, `FilterRowText`, `TrimmedFilterName`, `FilterNameTaken`, `WithoutCrashedFilter`, `FilterCrashNoticeText`, `FilterCrashNoticeTitle`, `FilterFileNoticeText`, `FilterFileNoticeTitle`, the engine's filter API, `FilterPanel`, `FilterFilePath`, the viewer's `filter_crashed`, `filter_marker`, `filters_status`, `filters_kept`).
- Produces: `class FiltersWindow` (`FiltersWindow(MainWindow &owner, yavcu::Engine &engine, yavcu::FilterKind kind, bool checks_only)`, `kind()`, `refresh(uint64_t select = 0)`, `list()`, `panel()`, `addMenu()`); on `MainWindow`: `openFiltersWindow(yavcu::FilterKind)`, `filtersWindow(yavcu::FilterKind) const`, `setFiltersFile(const QString &)`, `noteFilterCrash(const yavcu::FilterMarker &, const QString &type_name)`, `noteFilterFileUnreadable(bool kept)`, `setFilterSettingsForCheck(const yavcu::FilterSettings &)`; `uicheck::CheckFilters(yavcu::Engine &, MainWindow &, bool test_plugins, const QString &folder)`.

- [ ] **Step 1: Write the ui check's windows section first** (it fails to build until the window exists). In `src/app/ui_check_filters.cpp`, add these includes beside the others:

```cpp
#include <QAction>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <memory>
#include <vector>
#include "ui/filters_window.h"
#include "ui/main_window.h"
#include "ui/preview_window.h"
```

add to the file's anonymous namespace (after `Wheel`):

```cpp
void Press(QWidget *target, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier, const QString &text = QString())
{
	QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
	QApplication::sendEvent(target, &press);
	QKeyEvent release(QEvent::KeyRelease, key, modifiers, text);
	QApplication::sendEvent(target, &release);
}

// B, G, R of the pixel (8, 8) of the next frame a window presents.
bool Pixel(const std::vector<uint8_t> &bgra, uint32_t width, uint32_t height, uint8_t out[3])
{
	if (width < 16 || height < 16 || bgra.size() < (size_t)width * height * 4)
		return false;
	const uint8_t *p = bgra.data() + ((size_t)8 * width + 8) * 4;
	out[0] = p[0];
	out[1] = p[1];
	out[2] = p[2];
	return true;
}

bool MainPixel(MainWindow &window, uint8_t out[3])
{
	std::vector<uint8_t> bgra;
	uint32_t width = 0, height = 0;
	return window.captureFrameForCheck(&bgra, &width, &height, 3000) && Pixel(bgra, width, height, out);
}

bool PreviewPixel(PreviewWindow &preview, uint8_t out[3])
{
	std::vector<uint8_t> bgra;
	uint32_t width = 0, height = 0;
	return preview.captureFrameForCheck(&bgra, &width, &height, 3000) && Pixel(bgra, width, height, out);
}

bool Differs(const uint8_t *a, const uint8_t *b, int by)
{
	for (int i = 0; i < 3; ++i)
		if (std::abs((int)a[i] - (int)b[i]) > by)
			return true;
	return false;
}

QString Bgr(const uint8_t *p)
{
	return QStringLiteral("B=%1 G=%2 R=%3").arg(p[0]).arg(p[1]).arg(p[2]);
}

QStringList ItemTexts(const QListWidget &list)
{
	QStringList texts;
	for (int i = 0; i < list.count(); ++i)
		texts << list.item(i)->text();
	return texts;
}

bool IsTabStop(QWidget *widget, QWidget *window)
{
	return (widget->focusPolicy() & Qt::TabFocus) && widget->isVisibleTo(window) && widget->isEnabled() && !widget->focusProxy();
}

QWidget *NextTabStop(QWidget *from)
{
	for (QWidget *w = from->nextInFocusChain(); w && w != from; w = w->nextInFocusChain())
		if (IsTabStop(w, from->window()))
			return w;
	return nullptr;
}

// The stops Tab should go through, from the list to Close: the list, the enabled buttons, Try Again when it shows, the panel's
// enabled controls top to bottom, Defaults when enabled, Close.
QList<QWidget *> ExpectedTabStops(FiltersWindow &window)
{
	QList<QWidget *> stops;
	auto add = [&](QWidget *w) {
		if (w && IsTabStop(w, &window))
			stops << w;
	};
	add(window.list());
	for (const char *name : {"addFilter", "removeFilter", "moveFilterUp", "moveFilterDown", "retryFilter"})
		add(window.findChild<QPushButton *>(QLatin1String(name)));
	for (QWidget *control : window.panel()->controls())
		add(control);
	add(window.findChild<QPushButton *>(QStringLiteral("filterDefaults")));
	add(window.findChild<QPushButton *>(QStringLiteral("closeFilters")));
	return stops;
}

bool TabOrderIs(const QList<QWidget *> &stops, QString *where)
{
	for (int i = 0; i + 1 < stops.size(); ++i) {
		QWidget *next = NextTabStop(stops[i]);
		if (next != stops[i + 1]) {
			*where = QStringLiteral("after %1 (%2) comes %3")
					 .arg(stops[i]->objectName(), stops[i]->accessibleName(),
					      next ? QStringLiteral("%1 (%2)").arg(next->objectName(), next->accessibleName()) : QStringLiteral("nothing"));
			return false;
		}
	}
	return true;
}

QDoubleSpinBox *GammaSpin(FiltersWindow &window)
{
	QDoubleSpinBox *spin = nullptr;
	QAbstractSlider *slider = nullptr;
	GammaControls(*window.panel(), &spin, &slider);
	return spin;
}

struct BoxSeen {
	bool seen = false;
	QString text;
	bool no_default = false;
};

// Delete on the list; the Remove box that opens is answered with `answer`. A box still open after 5 s gets No, so the check
// cannot hang; neither timer acts once this has returned.
BoxSeen AnswerRemoveBox(QListWidget *list, QMessageBox::StandardButton answer)
{
	const std::shared_ptr<BoxSeen> seen = std::make_shared<BoxSeen>();
	const std::shared_ptr<bool> done = std::make_shared<bool>(false);
	QTimer::singleShot(300, list, [seen, done, answer] {
		QMessageBox *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
		if (*done || !box)
			return;
		seen->seen = true;
		seen->text = box->text();
		seen->no_default = box->defaultButton() == box->button(QMessageBox::No);
		if (QAbstractButton *button = box->button(answer))
			button->click();
	});
	QTimer::singleShot(5000, list, [done] {
		if (*done)
			return;
		if (QMessageBox *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
			if (QAbstractButton *no = box->button(QMessageBox::No))
				no->click();
	});
	Press(list, Qt::Key_Delete);
	*done = true;
	return *seen;
}

// F2 on the current row, the text typed into the editor, Return. False when no editor opened.
bool RenameByKeyboard(QListWidget *list, const QString &text)
{
	Press(list, Qt::Key_F2);
	RunFor(50);
	QLineEdit *editor = list->findChild<QLineEdit *>();
	if (!editor || !editor->isVisible())
		return false;
	editor->setText(text);
	Press(editor, Qt::Key_Return);
	RunFor(150); // the editor is deleted later
	return true;
}

QStringList SavedNames(const QString &path)
{
	QFile file(path);
	QStringList names;
	if (!file.open(QIODevice::ReadOnly))
		return names;
	for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("filters")).toArray())
		names << value.toObject().value(QStringLiteral("name")).toString();
	return names;
}

std::vector<std::string> Names(std::initializer_list<const char *> names)
{
	return std::vector<std::string>(names.begin(), names.end());
}

void RemoveAllFilters(Engine &engine)
{
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
		for (const FilterRow &row : engine.filters(kind))
			engine.removeFilter(row.id);
}
```

and in `namespace uicheck`, after `CheckFilterPanel`:

```cpp
void CheckFilters(Engine &engine, MainWindow &window, bool test_plugins, const QString &folder)
{
	Line(QStringLiteral("filter windows:"));
	// 1. The entries: last in Video and in Audio, with an access key no other entry of the menu has.
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *audio = window.findChild<QMenu *>(QStringLiteral("audioMenu"));
	QAction *video_entry = window.findChild<QAction *>(QStringLiteral("videoFilters"));
	QAction *audio_entry = window.findChild<QAction *>(QStringLiteral("audioFilters"));
	QStringList video_keys, audio_keys;
	Check(video && video_entry && !EntryTexts(*video).isEmpty() && EntryTexts(*video).last() == QStringLiteral("&Filters...") &&
		      video->actions().contains(video_entry) && UniqueKeys(EntryTexts(*video), &video_keys),
	      QStringLiteral("Video > Filters... (videoFilters) is the Video menu's last entry, with its own access key (%1)")
		      .arg(video_keys.join(QStringLiteral(", "))));
	Check(audio && audio_entry && !EntryTexts(*audio).isEmpty() && EntryTexts(*audio).last() == QStringLiteral("&Filters...") &&
		      audio->actions().contains(audio_entry) && UniqueKeys(EntryTexts(*audio), &audio_keys),
	      QStringLiteral("Audio > Filters... (audioFilters) is the Audio menu's last entry, with its own access key (%1)")
		      .arg(audio_keys.join(QStringLiteral(", "))));
	if (!video_entry || !audio_entry)
		return;

	// 2. Opening, once per kind.
	video_entry->trigger();
	RunFor(400);
	FiltersWindow *fw = window.filtersWindow(FilterKind::Video);
	Check(fw && fw->isVisible() && fw->windowTitle() == QStringLiteral("Video Filters - Yet Another Video Capture Utility"),
	      "Video > Filters... opens the window \"Video Filters - Yet Another Video Capture Utility\"");
	if (!fw)
		return;
	video_entry->trigger();
	RunFor(200);
	Check(window.filtersWindow(FilterKind::Video) == fw && window.findChildren<FiltersWindow *>().size() == 1,
	      "opening it again raises the same window");

	// 3. Its controls.
	QListWidget *list = fw->list();
	QPushButton *add = fw->findChild<QPushButton *>(QStringLiteral("addFilter"));
	QPushButton *remove = fw->findChild<QPushButton *>(QStringLiteral("removeFilter"));
	QPushButton *up = fw->findChild<QPushButton *>(QStringLiteral("moveFilterUp"));
	QPushButton *down = fw->findChild<QPushButton *>(QStringLiteral("moveFilterDown"));
	QPushButton *retry = fw->findChild<QPushButton *>(QStringLiteral("retryFilter"));
	QPushButton *defaults = fw->findChild<QPushButton *>(QStringLiteral("filterDefaults"));
	QPushButton *close = fw->findChild<QPushButton *>(QStringLiteral("closeFilters"));
	QLabel *list_label = nullptr;
	for (QLabel *label : fw->findChildren<QLabel *>())
		if (label->buddy() == list)
			list_label = label;
	const bool all = list && add && remove && up && down && retry && defaults && close && list_label;
	Check(all, "the window has its list, its label, Add, Remove, Move Up, Move Down, Try Again, Defaults and Close");
	if (!all)
		return;
	QStringList window_keys;
	Check(list_label->text() == QStringLiteral("&Filters:") && add->text() == QStringLiteral("&Add") &&
		      remove->text() == QStringLiteral("&Remove") && up->text() == QStringLiteral("Move &Up") &&
		      down->text() == QStringLiteral("Move Do&wn") && retry->text() == QStringLiteral("Try A&gain") &&
		      defaults->text() == QStringLiteral("&Defaults") && close->text() == QStringLiteral("Close") &&
		      UniqueKeys({list_label->text(), add->text(), remove->text(), up->text(), down->text(), retry->text(), defaults->text()},
				 &window_keys),
	      QStringLiteral("the window's texts and their access keys (%1)").arg(window_keys.join(QStringLiteral(", "))));
	Check(list->objectName() == QStringLiteral("filterList") && list->accessibleName() == QStringLiteral("Video filters") &&
		      list->count() == 0 && retry->isHidden() && fw->focusWidget() == list,
	      "the list (filterList, \"Video filters\") is empty, Try Again is hidden, the focus starts in the list");

	// 4. The Add menu.
	const QStringList types = EntryTexts(*fw->addMenu());
	Line(QStringLiteral("  Add menu: %1").arg(types.join(QStringLiteral(" | "))));
	QStringList sorted = types;
	std::sort(sorted.begin(), sorted.end(),
		  [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
	const bool none_hidden = !types.contains(QStringLiteral("YAVCU frame tap")) && !types.contains(QStringLiteral("YAVCU sync beep")) &&
				 !types.contains(QStringLiteral("YAVCU filter timer"));
	Check(types == sorted && types.contains(QStringLiteral("Color Correction")) && types.contains(QStringLiteral("Sharpen")) &&
		      none_hidden && !types.contains(QStringLiteral("Noise Suppression")) &&
		      (!test_plugins || types.contains(QStringLiteral("YAVCU test filter"))),
	      "the Add menu lists the video filter types sorted by name (the test plugin's included), not the program's own");
	QAction *add_color = fw->findChild<QAction *>(QStringLiteral("addFilterType_color_filter_v2"));
	Check(add_color != nullptr, "Color Correction's entry is addFilterType_color_filter_v2");
	if (!add_color)
		return;

	// 5. Add: a new filter is named after its type, " 2" when that is taken, and selected.
	add_color->trigger();
	RunFor(400);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Color Correction")}) && list->currentRow() == 0 &&
		      list->item(0)->checkState() == Qt::Checked,
	      "Add > Color Correction adds a ticked row \"Color Correction\" and selects it");
	add_color->trigger();
	RunFor(400);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Color Correction"), QStringLiteral("Color Correction 2")}) &&
		      list->currentRow() == 1,
	      "a second one is named \"Color Correction 2\" and selected");
	// A third filter: the test plugin's when the check has it, else Sharpen.
	const QString third_type = test_plugins ? QStringLiteral("yavcu_test_filter") : QStringLiteral("sharpness_filter_v2");
	const QString third_name = test_plugins ? QStringLiteral("YAVCU test filter") : QStringLiteral("Sharpen");
	QAction *add_third = fw->findChild<QAction *>(QStringLiteral("addFilterType_") + third_type);
	if (add_third)
		add_third->trigger();
	RunFor(400);
	Check(add_third && list->count() == 3 && list->item(2)->text() == third_name,
	      QStringLiteral("%1 is added from the Add menu").arg(third_name));

	// 6. The panel of the selected filter: its controls named, the tab order.
	list->setCurrentRow(1);
	RunFor(500);
	QDoubleSpinBox *gamma = GammaSpin(*fw);
	bool all_named = !fw->panel()->controls().isEmpty();
	for (QWidget *control : fw->panel()->controls())
		all_named = all_named && !control->accessibleName().isEmpty();
	Check(gamma && all_named, "the selected filter's panel shows its controls, each with an accessible name");
	QString where;
	Check(TabOrderIs(ExpectedTabStops(*fw), &where),
	      QStringLiteral("Tab goes from the list through the buttons, the panel top to bottom, Defaults and Close%1")
		      .arg(where.isEmpty() ? QString() : QStringLiteral(": ") + where));
	if (!gamma)
		return;

	// 7. A value changes the picture at once, in the main window and in the preview.
	uint8_t plain[3] = {}, graded[3] = {}, preview_graded[3] = {}, untick[3] = {};
	const bool read_plain = MainPixel(window, plain);
	gamma->setValue(1.0);
	RunFor(400);
	const bool read_graded = MainPixel(window, graded);
	window.setPreviewOpen(true);
	RunFor(1500);
	PreviewWindow *preview = window.previewWindow();
	const bool read_preview = preview && PreviewPixel(*preview, preview_graded);
	QMenu *preview_video = preview ? preview->findChild<QMenu *>(QStringLiteral("videoMenu")) : nullptr;
	Check(preview_video && !EntryTexts(*preview_video).contains(QStringLiteral("&Filters...")),
	      "the preview's Video menu has no Filters... entry (there is one filter chain, on the capture)");
	window.setPreviewOpen(false);
	RunFor(300);
	Line(QStringLiteral("  pixel (8,8): %1 without, %2 with Gamma 1.0, %3 in the preview")
		     .arg(Bgr(plain), Bgr(graded), Bgr(preview_graded)));
	Check(read_plain && read_graded && Differs(plain, graded, 8), "Gamma 1.0 in the panel changes the main window's picture at once");
	Check(read_preview && Differs(plain, preview_graded, 8), "the preview shows the filtered picture too");

	// 8. Space toggles the current row's tick: off restores the picture.
	Press(list, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
	RunFor(400);
	const bool read_untick = MainPixel(window, untick);
	Check(list->item(1)->checkState() == Qt::Unchecked && !engine.filters(FilterKind::Video)[1].enabled && read_untick &&
		      !Differs(plain, untick, 3),
	      "Space unticks the row: the filter is off and the picture is as without it");
	Press(list, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
	RunFor(200);
	Check(list->item(1)->checkState() == Qt::Checked && engine.filters(FilterKind::Video)[1].enabled, "Space ticks it again");

	// 9. F2 renames; a name in use is refused with a message.
	Check(RenameByKeyboard(list, QStringLiteral("Gamma Up")) && list->item(1)->text() == QStringLiteral("Gamma Up") &&
		      engine.filters(FilterKind::Video)[1].name == "Gamma Up",
	      "F2, a new name and Return rename the filter");
	const int notices_from = (int)window.noticesForCheck().size();
	Check(RenameByKeyboard(list, QStringLiteral("Color Correction")) && list->item(1)->text() == QStringLiteral("Gamma Up") &&
		      NoticesWith(window, notices_from, QStringLiteral("A filter named Color Correction is already in the list.")) == 1,
	      "a name another filter has is refused, with the message");

	// 10. Moves: Ctrl+Up and Move Down; the program's own filter stays first on the source.
	std::vector<std::string> tail = {third_name.toStdString()}; // the third filter, last on the source until it is removed
	auto on_source = [&](std::initializer_list<const char *> head) {
		std::vector<std::string> expected = Names(head);
		expected.insert(expected.end(), tail.begin(), tail.end());
		return engine.sourceFilterNamesForCheck() == expected;
	};
	Press(list, Qt::Key_Up, Qt::ControlModifier);
	RunFor(200);
	Check(list->currentRow() == 0 && list->item(0)->text() == QStringLiteral("Gamma Up") &&
		      on_source({"YAVCU frame tap", "Gamma Up", "Color Correction"}),
	      "Ctrl+Up moves Gamma Up first, after the frame tap on the source");
	Press(list, Qt::Key_Up, Qt::ControlModifier);
	RunFor(100);
	Check(list->currentRow() == 0 && on_source({"YAVCU frame tap", "Gamma Up", "Color Correction"}),
	      "Ctrl+Up on the first row changes nothing");
	down->click();
	RunFor(200);
	Check(list->currentRow() == 1 && list->item(1)->text() == QStringLiteral("Gamma Up") &&
		      on_source({"YAVCU frame tap", "Color Correction", "Gamma Up"}),
	      "Move Down moves it back");

	// 11. Defaults: the filter's own values go.
	defaults->click();
	RunFor(500);
	gamma = GammaSpin(*fw);
	Check(gamma && gamma->value() == 0.0 &&
		      Compact(engine.filterSettingsJsonForCheck(engine.filters(FilterKind::Video)[1].id)).find("gamma") == std::string::npos,
	      "Defaults puts Gamma back to 0");

	// 12. Remove with its box: No keeps the filter; Yes removes it and selects the row above.
	const int last = list->count() - 1; // the third filter
	list->setCurrentRow(last);
	RunFor(200);
	const QString last_name = list->item(last)->text();
	const BoxSeen no = AnswerRemoveBox(list, QMessageBox::No);
	Check(no.seen && no.no_default && no.text == QStringLiteral("Remove the filter %1?").arg(last_name) && list->count() == last + 1,
	      QStringLiteral("Delete asks \"Remove the filter %1?\" with No as the default; No keeps it").arg(last_name));
	const BoxSeen yes = AnswerRemoveBox(list, QMessageBox::Yes);
	Check(yes.seen && list->count() == last && list->currentRow() == last - 1,
	      "Yes removes it and the row above becomes current");
	tail.clear();

	// 13. filters.json: written about half a second after the last change.
	RunFor(900);
	const QString file = QDir(folder).filePath(QStringLiteral("filters.json"));
	Check(SavedNames(file) == QStringList({QStringLiteral("Color Correction"), QStringLiteral("Gamma Up")}),
	      QStringLiteral("filters.json holds the list (%1)").arg(SavedNames(file).join(QStringLiteral(", "))));

	// 14. Escape closes the window; its place is kept; it opens again with the same list.
	Press(list, Qt::Key_Escape);
	RunFor(300);
	Check(!window.filtersWindow(FilterKind::Video) && !window.settings().filters.video_window_geometry.isEmpty(),
	      "Escape closes the window and its geometry is kept ([filters] video_window_geometry)");
	video_entry->trigger();
	RunFor(400);
	fw = window.filtersWindow(FilterKind::Video);
	Check(fw && ItemTexts(*fw->list()) == QStringList({QStringLiteral("Color Correction"), QStringLiteral("Gamma Up")}),
	      "opened again it lists the same filters");
	if (fw)
		fw->findChild<QPushButton *>(QStringLiteral("closeFilters"))->click();
	RunFor(300);

	// 15. The audio window: its own types; on the test pattern, which has no sound, an audio filter is listed but not attached.
	audio_entry->trigger();
	RunFor(400);
	FiltersWindow *aw = window.filtersWindow(FilterKind::Audio);
	const QStringList audio_types = aw ? EntryTexts(*aw->addMenu()) : QStringList();
	Line(QStringLiteral("  audio Add menu: %1").arg(audio_types.join(QStringLiteral(" | "))));
	Check(aw && aw->windowTitle() == QStringLiteral("Audio Filters - Yet Another Video Capture Utility") &&
		      aw->list()->accessibleName() == QStringLiteral("Audio filters") &&
		      audio_types.contains(QStringLiteral("Noise Suppression")) && !audio_types.contains(QStringLiteral("Color Correction")),
	      "Audio > Filters... opens \"Audio Filters - ...\" with the audio filter types");
	QAction *add_noise = aw ? aw->findChild<QAction *>(QStringLiteral("addFilterType_noise_suppress_filter_v2")) : nullptr;
	if (add_noise)
		add_noise->trigger();
	RunFor(400);
	Check(aw && ItemTexts(*aw->list()) == QStringList({QStringLiteral("Noise Suppression")}) &&
		      on_source({"YAVCU frame tap", "Color Correction", "Gamma Up"}),
	      "Noise Suppression is added to the audio list; on a source without sound it is not attached");
	if (aw)
		Press(aw->list(), Qt::Key_Escape);
	RunFor(300);

	// 16. Rows that are not set up: a type that is not registered, and a filter held back by [filters] crashed.
	RemoveAllFilters(engine);
	const QString made = QDir(folder).filePath(QStringLiteral("filters-held.json"));
	{
		QFile out(made);
		const bool written = out.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
				     out.write(R"({"filters": [
        {"id": "yavcu_no_such_filter", "versioned_id": "yavcu_no_such_filter", "name": "Gone", "enabled": true,
         "settings": {}, "private_settings": {"yavcu_kind": "video"}},
        {"id": "sharpness_filter", "versioned_id": "sharpness_filter_v2", "name": "Held Sharpen", "enabled": true,
         "settings": {}, "private_settings": {"yavcu_kind": "video"}}]}
)") > 0;
		Check(written, "a filters file with an unknown type and a held-back Sharpen is written");
	}
	FilterSettings held_settings = window.settings().filters;
	held_settings.crashed = QStringList({QStringLiteral("video:Held Sharpen")});
	window.setFilterSettingsForCheck(held_settings);
	FilterSetup setup;
	setup.file_path = made.toStdString();
	setup.crashed = {"video:Held Sharpen"};
	bool kept = false;
	engine.loadFilters(setup, &kept);
	video_entry->trigger();
	RunFor(500);
	fw = window.filtersWindow(FilterKind::Video);
	if (!fw)
		return;
	list = fw->list();
	retry = fw->findChild<QPushButton *>(QStringLiteral("retryFilter"));
	defaults = fw->findChild<QPushButton *>(QStringLiteral("filterDefaults"));
	const QColor grey = fw->palette().color(QPalette::Disabled, QPalette::Text);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Gone (not available)"),
					      QStringLiteral("Held Sharpen (closed the program while starting)")}) &&
		      list->item(0)->foreground().color() == grey && list->item(1)->foreground().color() == grey &&
		      !list->item(0)->data(Qt::CheckStateRole).isValid() && !list->item(1)->data(Qt::CheckStateRole).isValid(),
	      "a filter of an unknown type and a held-back filter are greyed rows without a tick, named as the spec says");
	list->setCurrentRow(0);
	RunFor(300);
	Check(fw->panel()->note()->isVisibleTo(fw) && fw->panel()->controls().isEmpty() && !defaults->isEnabled() && retry->isHidden(),
	      "the row not available has no settings panel, Defaults is off, Try Again is hidden");
	Press(list, Qt::Key_F2);
	RunFor(100);
	Check(!list->findChild<QLineEdit *>(), "F2 does not rename a greyed row");
	Press(list, Qt::Key_Down, Qt::ControlModifier);
	RunFor(200);
	Check(list->currentRow() == 1 && list->item(1)->text() == QStringLiteral("Gone (not available)"), "a greyed row can be moved");
	list->setCurrentRow(0);
	RunFor(300);
	Check(!retry->isHidden() && NextTabStop(fw->findChild<QPushButton *>(QStringLiteral("moveFilterDown"))) == retry,
	      "on the held-back row Try Again shows, after Move Down in the tab order");
	retry->click();
	RunFor(500);
	Check(list->item(0)->text() == QStringLiteral("Held Sharpen") && list->item(0)->checkState() == Qt::Checked &&
		      window.settings().filters.crashed.isEmpty() && retry->isHidden(),
	      "Try Again sets the held-back filter up and takes it off [filters] crashed");
	list->setCurrentRow(1);
	RunFor(200);
	AnswerRemoveBox(list, QMessageBox::Yes);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Held Sharpen")}), "a greyed row can be removed");
	fw->findChild<QPushButton *>(QStringLiteral("closeFilters"))->click();
	RunFor(300);

	// 17. The notices: each recorded once.
	const int from = (int)window.noticesForCheck().size();
	FilterMarker marker;
	marker.kind = FilterKind::Video;
	marker.name = "Crash Test";
	marker.type_id = "yavcu_test_crash_filter";
	marker.step = FilterStep::SetUp;
	window.noteFilterCrash(marker, QStringLiteral("YAVCU test crash filter"));
	marker.step = FilterStep::Add;
	window.noteFilterCrash(marker, QStringLiteral("YAVCU test crash filter"));
	marker.step = FilterStep::Change;
	window.noteFilterCrash(marker, QStringLiteral("YAVCU test crash filter"));
	window.noteFilterFileUnreadable(true);
	RunFor(100);
	Check(NoticesWith(window, from, QStringLiteral("closed the program while it was being set up, so it is not used")) == 1 &&
		      NoticesWith(window, from, QStringLiteral("The filter type YAVCU test crash filter closed the program while it was added.")) == 1 &&
		      NoticesWith(window, from, QStringLiteral("closed the program when its settings were changed")) == 1 &&
		      NoticesWith(window, from, QStringLiteral("filters.json could not be read")) == 1,
	      "each filter notice is recorded once");

	RemoveAllFilters(engine);
	Check(engine.filters(FilterKind::Video).empty() && engine.filters(FilterKind::Audio).empty() &&
		      engine.sourceFilterNamesForCheck() == Names({"YAVCU frame tap"}) && !window.filtersWindow(FilterKind::Video) &&
		      !window.filtersWindow(FilterKind::Audio),
	      "the section leaves no filter and no filter window");
}
```

Add `#include <algorithm>` and `#include <cstdlib>` to the file's includes too.

In `src/app/ui_check_sections.h`, after `CheckFilterPanel`'s declaration:

```cpp
// Video > Filters... and Audio > Filters... (plan 15) by keyboard on the 30 fps test pattern: the entries, opening once per kind,
// the window's texts and keys, the Add menu (test_plugins: with the test plugin's filter), Add and its names, the panel's names
// and the tab order, the picture in both windows, Space, F2 and a refused clash, Ctrl+Up and Move Down on the source, Defaults,
// Remove with its box, filters.json in `folder`, Escape and the kept geometry, the audio window, greyed rows and Try Again (loaded
// from a file made in `folder`), the notices. Leaves no filter and no filter window.
void CheckFilters(yavcu::Engine &engine, MainWindow &window, bool test_plugins, const QString &folder);
```

In `src/app/ui_check.cpp`: after the line `MainWindow window(engine, settings, temp.filePath("yavcu.ini"), temp.path(), !options.live, true);` add `window.setFiltersFile(temp.filePath(QStringLiteral("filters.json"))); // plan 15: the check's own file`, and after `uicheck::CheckFilterPanel(engine, options.test_plugins);` add `uicheck::CheckFilters(engine, window, options.test_plugins, temp.path());`.

In `src/app/ui_check_video.cpp`, `CheckVideoMenu`'s list of entries gets the new last entry (the line that compares `entries`):

```cpp
	Check(entries == QStringList({QStringLiteral("Frame Generation"), QStringLiteral("Frame Rate Limit"),
				      QStringLiteral("Keep Aspect Ratio"), QStringLiteral("VSync"), QStringLiteral("Crop..."),
				      QStringLiteral("Scaling"), QStringLiteral("Filters...")}),
	      "Video holds Frame Generation, Frame Rate Limit, Keep Aspect Ratio, VSync, Crop..., Scaling and Filters..., in this order");
```

- [ ] **Step 2: Build; it fails** (`ui/filters_window.h` and the window's functions are missing).

- [ ] **Step 3: Write `src/ui/filters_window.h`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>
#include <cstdint>
#include <string>
#include <vector>
#include "core/filter_rules.h"

class FilterPanel;
class MainWindow;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QPushButton;

namespace yavcu {
class Engine;
}

// Video > Filters... and Audio > Filters... (plan 15): one kind's filters on the capture, a row each with a tick (on or off) and
// its name; the buttons Add (a menu of the types), Remove, Move Up, Move Down and Try Again (while a held-back row is current);
// the current filter's settings in OBS's properties panel (FilterPanel) with Defaults; Close. A top-level window owned by the
// main window, modeless; Escape closes it and its geometry is kept per kind. Space toggles the current row's tick (the list's
// own handling of a checkable row), F2 renames it, Delete removes it after a Yes/No box, Ctrl+Up and Ctrl+Down move it. Every
// change applies at once (the engine's guarded steps) and the main window saves filters.json afterwards.
class FiltersWindow : public QWidget {
	Q_OBJECT
public:
	FiltersWindow(MainWindow &owner, yavcu::Engine &engine, yavcu::FilterKind kind, bool checks_only);
	yavcu::FilterKind kind() const { return kind_; }
	// Builds the list again from the engine; the row of `select` becomes current (0: the current row's filter stays current,
	// else the first row).
	void refresh(uint64_t select = 0);
	// Checks: the window's parts.
	QListWidget *list() const { return list_; }
	FilterPanel *panel() const { return panel_; }
	QMenu *addMenu() const { return add_menu_; }

protected:
	void keyPressEvent(QKeyEvent *event) override;
	void closeEvent(QCloseEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override; // the list's keys: Ctrl+Up, Ctrl+Down, Delete, Escape

private:
	const yavcu::FilterRow *currentRow() const;
	void currentChanged();
	void updateButtons();
	void fixTabOrder();
	void addFilter(const std::string &type_id);
	void removeCurrent();
	void moveCurrent(int delta);
	void retryCurrent();
	void resetCurrent();
	void itemChanged(QListWidgetItem *item);
	void refuseName(const QString &name);
	static QString noteFor(const yavcu::FilterRow *row);

	MainWindow &owner_;
	yavcu::Engine &engine_;
	yavcu::FilterKind kind_;
	bool checks_only_ = false;
	std::vector<yavcu::FilterRow> rows_; // the list's rows, in order
	QListWidget *list_ = nullptr;
	QPushButton *add_ = nullptr;
	QMenu *add_menu_ = nullptr;
	QPushButton *remove_ = nullptr;
	QPushButton *up_ = nullptr;
	QPushButton *down_ = nullptr;
	QPushButton *retry_ = nullptr;
	FilterPanel *panel_ = nullptr;
	QPushButton *defaults_ = nullptr;
	QPushButton *close_ = nullptr;
};
```

- [ ] **Step 4: Write `src/ui/filters_window.cpp`.**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/filters_window.h"
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include "engine/engine.h"
#include "ui/filter_panel.h"
#include "ui/main_window.h"
#include "ui/window_shared.h"

using namespace yavcu;

namespace {

QString Q(const std::string &text)
{
	return QString::fromStdString(text);
}

} // namespace

FiltersWindow::FiltersWindow(MainWindow &owner, Engine &engine, FilterKind kind, bool checks_only)
	: QWidget(&owner, Qt::Window), owner_(owner), engine_(engine), kind_(kind), checks_only_(checks_only)
{
	const bool video = kind == FilterKind::Video;
	setWindowTitle(video ? tr("Video Filters - Yet Another Video Capture Utility")
			     : tr("Audio Filters - Yet Another Video Capture Utility"));
	setObjectName(video ? QStringLiteral("videoFiltersWindow") : QStringLiteral("audioFiltersWindow"));
	if (checks_only)
		setAttribute(Qt::WA_ShowWithoutActivating); // a check's window never takes the keyboard focus

	QLabel *list_label = new QLabel(tr("&Filters:"), this);
	list_ = new QListWidget(this);
	list_->setObjectName(QStringLiteral("filterList"));
	list_->setAccessibleName(video ? tr("Video filters") : tr("Audio filters"));
	list_->setSelectionMode(QAbstractItemView::SingleSelection);
	list_->setEditTriggers(QAbstractItemView::EditKeyPressed); // F2
	list_->installEventFilter(this);
	list_label->setBuddy(list_);

	add_ = new QPushButton(tr("&Add"), this);
	add_->setObjectName(QStringLiteral("addFilter"));
	add_menu_ = new QMenu(add_);
	add_menu_->setObjectName(QStringLiteral("addFilterMenu"));
	for (const FilterType &type : engine_.filterTypes(kind_)) {
		QString text = Q(type.name);
		text.replace(QLatin1Char('&'), QStringLiteral("&&"));
		QAction *action = add_menu_->addAction(text);
		action->setObjectName(QStringLiteral("addFilterType_") + Q(type.id));
		const std::string id = type.id;
		connect(action, &QAction::triggered, this, [this, id] { addFilter(id); });
	}
	if (add_menu_->isEmpty())
		add_menu_->addAction(tr("No filter types are loaded"))->setEnabled(false);
	add_->setMenu(add_menu_);
	remove_ = new QPushButton(tr("&Remove"), this);
	remove_->setObjectName(QStringLiteral("removeFilter"));
	up_ = new QPushButton(tr("Move &Up"), this);
	up_->setObjectName(QStringLiteral("moveFilterUp"));
	down_ = new QPushButton(tr("Move Do&wn"), this);
	down_->setObjectName(QStringLiteral("moveFilterDown"));
	// The spec's "Try &Again" would share A with &Add.
	retry_ = new QPushButton(tr("Try A&gain"), this);
	retry_->setObjectName(QStringLiteral("retryFilter"));
	retry_->hide();
	panel_ = new FilterPanel(engine_, this);
	defaults_ = new QPushButton(tr("&Defaults"), this);
	defaults_->setObjectName(QStringLiteral("filterDefaults"));
	close_ = new QPushButton(tr("Close"), this);
	close_->setObjectName(QStringLiteral("closeFilters"));
	// Return in a panel's text field must not press a button.
	for (QPushButton *button : {add_, remove_, up_, down_, retry_, defaults_, close_})
		button->setAutoDefault(false);

	QHBoxLayout *list_buttons = new QHBoxLayout;
	for (QPushButton *button : {add_, remove_, up_, down_, retry_})
		list_buttons->addWidget(button);
	list_buttons->addStretch(1);
	QVBoxLayout *left = new QVBoxLayout;
	left->addWidget(list_label);
	left->addWidget(list_, 1);
	left->addLayout(list_buttons);
	QHBoxLayout *panel_buttons = new QHBoxLayout;
	panel_buttons->addWidget(defaults_);
	panel_buttons->addStretch(1);
	QVBoxLayout *right = new QVBoxLayout;
	right->addWidget(new QLabel(tr("Settings:"), this));
	right->addWidget(panel_, 1);
	right->addLayout(panel_buttons);
	QHBoxLayout *columns = new QHBoxLayout;
	columns->addLayout(left, 2);
	columns->addLayout(right, 3);
	QHBoxLayout *bottom = new QHBoxLayout;
	bottom->addStretch(1);
	bottom->addWidget(close_);
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->addLayout(columns, 1);
	layout->addLayout(bottom);

	connect(list_, &QListWidget::currentRowChanged, this, [this] { currentChanged(); });
	connect(list_, &QListWidget::itemChanged, this, &FiltersWindow::itemChanged);
	connect(remove_, &QPushButton::clicked, this, &FiltersWindow::removeCurrent);
	connect(up_, &QPushButton::clicked, this, [this] { moveCurrent(-1); });
	connect(down_, &QPushButton::clicked, this, [this] { moveCurrent(1); });
	connect(retry_, &QPushButton::clicked, this, &FiltersWindow::retryCurrent);
	connect(defaults_, &QPushButton::clicked, this, &FiltersWindow::resetCurrent);
	connect(close_, &QPushButton::clicked, this, &QWidget::close);
	connect(panel_, &FilterPanel::rebuilt, this, &FiltersWindow::fixTabOrder);
	connect(panel_, &FilterPanel::settingsChanged, this, [this] { owner_.filtersChanged(); });

	setMinimumSize(640, 400);
	QRect saved_frame;
	const QByteArray &geometry =
		video ? owner_.settings_.filters.video_window_geometry : owner_.settings_.filters.audio_window_geometry;
	if (!RestoreGeometryOnScreen(*this, geometry, &saved_frame))
		resize(900, 540);
	refresh();
	list_->setFocus();
}

const FilterRow *FiltersWindow::currentRow() const
{
	const int row = list_->currentRow();
	return row >= 0 && row < (int)rows_.size() ? &rows_[(size_t)row] : nullptr;
}

void FiltersWindow::refresh(uint64_t select)
{
	if (!select && currentRow())
		select = currentRow()->id;
	rows_ = engine_.filters(kind_);
	int current = rows_.empty() ? -1 : 0;
	{
		const QSignalBlocker block(list_);
		list_->clear();
		for (size_t i = 0; i < rows_.size(); ++i) {
			const FilterRow &row = rows_[i];
			QListWidgetItem *item = new QListWidgetItem(Q(FilterRowText(row)));
			if (row.state == FilterState::Ready) {
				item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
				item->setCheckState(row.enabled ? Qt::Checked : Qt::Unchecked);
			} else {
				// Greyed, but it can still be selected, moved and removed.
				item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
				item->setForeground(palette().brush(QPalette::Disabled, QPalette::Text));
			}
			list_->addItem(item);
			if (row.id == select)
				current = (int)i;
		}
		list_->setCurrentRow(current);
	}
	currentChanged();
}

QString FiltersWindow::noteFor(const FilterRow *row)
{
	if (!row)
		return tr("No filter is selected.");
	if (row->state == FilterState::NotAvailable)
		return tr("This filter's plugin is not loaded, so its settings cannot be shown here. They are kept, and the filter works "
			  "again once its plugin loads.");
	if (row->state == FilterState::HeldBack)
		return tr("This filter closed the program while it was being set up, so it is not used. Its settings are kept. Try Again "
			  "sets it up again.");
	return QString();
}

void FiltersWindow::currentChanged()
{
	const FilterRow *row = currentRow();
	const uint64_t id = row && row->state == FilterState::Ready ? row->id : 0;
	// The same filter keeps its panel (and the keyboard focus in it).
	if (id == 0 || panel_->filterId() != id)
		panel_->showFilter(id, noteFor(row));
	updateButtons();
	fixTabOrder();
}

void FiltersWindow::updateButtons()
{
	const FilterRow *row = currentRow();
	const int index = list_->currentRow();
	remove_->setEnabled(row != nullptr);
	up_->setEnabled(row && index > 0);
	down_->setEnabled(row && index + 1 < (int)rows_.size());
	retry_->setVisible(row && row->state == FilterState::HeldBack);
	defaults_->setEnabled(row && row->state == FilterState::Ready);
}

// The list, the buttons under it, the panel top to bottom, Defaults, Close. The panel's controls are made again whenever OBS's
// panel refreshes, after the window's other widgets, so the order is set again each time (FilterPanel::rebuilt).
void FiltersWindow::fixTabOrder()
{
	QList<QWidget *> order = {list_, add_, remove_, up_, down_, retry_};
	order += panel_->controls();
	order << defaults_ << close_;
	for (int i = 0; i + 1 < order.size(); ++i)
		setTabOrder(order[i], order[i + 1]);
}

void FiltersWindow::addFilter(const std::string &type_id)
{
	const uint64_t id = engine_.addFilter(kind_, type_id);
	if (!id)
		return;
	owner_.filtersChanged();
	refresh(id);
}

void FiltersWindow::removeCurrent()
{
	const FilterRow *row = currentRow();
	if (!row)
		return;
	const FilterRow chosen = *row;
	const int index = list_->currentRow();
	QMessageBox box(QMessageBox::Question, tr("Remove Filter"), tr("Remove the filter %1?").arg(Q(chosen.name)),
			QMessageBox::Yes | QMessageBox::No, this);
	box.setDefaultButton(QMessageBox::No);
	if (checks_only_)
		box.setAttribute(Qt::WA_ShowWithoutActivating);
	if (box.exec() != QMessageBox::Yes)
		return;
	if (panel_->filterId() == chosen.id)
		panel_->showFilter(0, noteFor(nullptr)); // the panel lets go of the filter before it goes
	engine_.removeFilter(chosen.id);
	if (chosen.state == FilterState::HeldBack)
		owner_.forgetCrashedFilter(kind_, Q(chosen.name));
	owner_.filtersChanged();
	// The row that takes its place becomes current (the one above when it was the last).
	const std::vector<FilterRow> after = engine_.filters(kind_);
	refresh(after.empty() ? 0 : after[std::min((size_t)index, after.size() - 1)].id);
}

void FiltersWindow::moveCurrent(int delta)
{
	const FilterRow *row = currentRow();
	if (!row)
		return;
	const uint64_t id = row->id;
	if (!engine_.moveFilter(id, delta))
		return;
	owner_.filtersChanged();
	refresh(id);
}

void FiltersWindow::retryCurrent()
{
	const FilterRow *row = currentRow();
	if (!row || row->state != FilterState::HeldBack)
		return;
	const FilterRow chosen = *row;
	// Under the crash guard (step "set up"): if it closes the program again, it is held back again at the next start.
	const bool ok = engine_.retryFilter(chosen.id);
	if (ok) {
		owner_.forgetCrashedFilter(kind_, Q(chosen.name));
		owner_.filtersChanged();
	}
	refresh(chosen.id);
	if (ok)
		list_->setFocus(); // Try Again is hidden now
}

void FiltersWindow::resetCurrent()
{
	const FilterRow *row = currentRow();
	if (!row || row->state != FilterState::Ready)
		return;
	engine_.resetFilterSettings(row->id);
	owner_.filtersChanged();
	panel_->reload();
}

void FiltersWindow::itemChanged(QListWidgetItem *item)
{
	const int index = list_->row(item);
	if (index < 0 || index >= (int)rows_.size())
		return;
	FilterRow &row = rows_[(size_t)index];
	if (row.state != FilterState::Ready)
		return;
	const bool ticked = item->checkState() == Qt::Checked;
	if (ticked != row.enabled) {
		engine_.setFilterEnabled(row.id, ticked);
		row.enabled = ticked;
		owner_.filtersChanged();
	}
	const std::string text = item->text().toStdString();
	if (text == row.name)
		return;
	// A rename (F2): trimmed; an empty name is refused without a word, one another filter has with a message.
	const std::string name = TrimmedFilterName(text);
	std::vector<std::string> others;
	for (const FilterRow &other : rows_)
		if (other.id != row.id)
			others.push_back(other.name);
	const bool taken = !name.empty() && FilterNameTaken(others, name);
	if (!name.empty() && !taken && engine_.renameFilter(row.id, name)) {
		row.name = name;
		owner_.filtersChanged();
	}
	{
		const QSignalBlocker block(list_);
		item->setText(Q(row.name));
	}
	if (taken)
		refuseName(Q(name));
}

void FiltersWindow::refuseName(const QString &name)
{
	const QString text = tr("A filter named %1 is already in the list.").arg(name);
	if (checks_only_) {
		owner_.notices_for_check_ << text;
		return;
	}
	// Posted: this runs inside the list's commit of the edited text.
	QTimer::singleShot(0, this, [this, text] { QMessageBox::warning(this, tr("Rename Filter"), text); });
}

bool FiltersWindow::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == list_ && event->type() == QEvent::KeyPress) {
		const QKeyEvent *key = static_cast<QKeyEvent *>(event);
		const Qt::KeyboardModifiers modifiers = key->modifiers() & ~Qt::KeypadModifier;
		if (modifiers == Qt::ControlModifier && key->key() == Qt::Key_Up) {
			moveCurrent(-1);
			return true;
		}
		if (modifiers == Qt::ControlModifier && key->key() == Qt::Key_Down) {
			moveCurrent(1);
			return true;
		}
		if (modifiers == Qt::NoModifier && key->key() == Qt::Key_Delete) {
			removeCurrent();
			return true;
		}
		if (modifiers == Qt::NoModifier && key->key() == Qt::Key_Escape) {
			close();
			return true;
		}
	}
	return QWidget::eventFilter(watched, event);
}

void FiltersWindow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
		close();
		return;
	}
	QWidget::keyPressEvent(event);
}

void FiltersWindow::closeEvent(QCloseEvent *event)
{
	QByteArray &geometry =
		kind_ == FilterKind::Video ? owner_.settings_.filters.video_window_geometry : owner_.settings_.filters.audio_window_geometry;
	geometry = saveGeometry();
	owner_.scheduleSave();
	event->accept();
}
```

Add `ui/filters_window.h ui/filters_window.cpp` to yavcu in `src/CMakeLists.txt` after `ui/filter_panel.h ui/filter_panel.cpp`.

- [ ] **Step 5: The main window.** In `src/ui/main_window.h`: add `#include <QList>`, `#include <QPair>`, `#include <QPointer>` and `#include "core/filter_rules.h"`; add `class FiltersWindow;` beside `class PreviewWindow;`; after `friend class PreviewWindow;` add:

```cpp
	// The filter windows (plan 15) read and write their part of the settings, record a check's messages, and save through this
	// window.
	friend class FiltersWindow;
```

public, after `PreviewWindow *previewWindow() const { return preview_.get(); }`:

```cpp
	// Video > Filters... and Audio > Filters... (plan 15): opens the window of that kind, or raises it when it is open.
	void openFiltersWindow(yavcu::FilterKind kind);
	FiltersWindow *filtersWindow(yavcu::FilterKind kind) const;
	// filters.json: written with the settings' save (also in a check's window); empty: the filters are not saved (an unreadable
	// file that could not be kept as filters.bad.json). RunViewer and the ui check set it.
	void setFiltersFile(const QString &path) { filters_path_ = path; }
	// The filter that closed the program at the last start (app/filter_start.h), and a filters.json that could not be read: posted
	// like the other notices, recorded in a check's window. RunViewer calls them once at such a start.
	void noteFilterCrash(const yavcu::FilterMarker &marker, const QString &type_name);
	void noteFilterFileUnreadable(bool kept);
	// Checks: [filters] as a start would have it (the crashed items of a check's held-back filter).
	void setFilterSettingsForCheck(const yavcu::FilterSettings &filters) { settings_.filters = filters; }
```

private, after `void shutDownPreview();`:

```cpp
	// A filter window changed a filter: filters.json is written with the next save.
	void filtersChanged();
	// Try Again worked, or a held-back row was removed: its item leaves [filters] crashed.
	void forgetCrashedFilter(yavcu::FilterKind kind, const QString &name);
	// The main window closes: both filter windows close (each stores its geometry first).
	void closeFilterWindows();
```

and beside the other members (after `std::unique_ptr<PreviewWindow> closed_preview_;`):

```cpp
	// The filter windows while they are open (plan 15); each is deleted when it closes (Qt::WA_DeleteOnClose).
	QPointer<FiltersWindow> video_filters_;
	QPointer<FiltersWindow> audio_filters_;
	QString filters_path_;      // filters.json; empty: not saved
	bool filters_dirty_ = false; // a filter changed since the last save
	QList<QPair<QString, QString>> filter_notices_pending_; // the title and text of each filter notice that waits
```

In `src/ui/main_window_menus.cpp`, add `#include "ui/filters_window.h"`; after `AddScalingMenu(video, settings_, actions, &sharpness_action_);` and `updateSharpnessAction();` add:

```cpp
	// Plan 15: the capture's video filters. The preview's menus do not get the entry: there is one filter chain, on the capture.
	video->addSeparator();
	QAction *video_filters = video->addAction(tr("&Filters..."));
	video_filters->setObjectName(QStringLiteral("videoFilters"));
	video_filters->setStatusTip(tr("Add, change and order the video filters of the capture."));
	connect(video_filters, &QAction::triggered, this, [this] { openFiltersWindow(FilterKind::Video); });
```

and at the end of the file:

```cpp
void MainWindow::openFiltersWindow(FilterKind kind)
{
	QPointer<FiltersWindow> &window = kind == FilterKind::Video ? video_filters_ : audio_filters_;
	if (!window) {
		window = new FiltersWindow(*this, engine_, kind, checks_only_);
		window->setAttribute(Qt::WA_DeleteOnClose);
		window->show(); // without being activated in a check's window (its constructor's attribute)
		return;
	}
	window->show();
	window->raise();
	if (!checks_only_)
		window->activateWindow();
}

FiltersWindow *MainWindow::filtersWindow(FilterKind kind) const
{
	return kind == FilterKind::Video ? video_filters_.data() : audio_filters_.data();
}

void MainWindow::filtersChanged()
{
	filters_dirty_ = true;
	scheduleSave();
}

void MainWindow::forgetCrashedFilter(FilterKind kind, const QString &name)
{
	std::vector<std::string> crashed;
	for (const QString &item : settings_.filters.crashed)
		crashed.push_back(item.toStdString());
	settings_.filters.crashed.clear();
	for (const std::string &item : WithoutCrashedFilter(crashed, kind, name.toStdString()))
		settings_.filters.crashed.append(QString::fromStdString(item));
	scheduleSave();
}

void MainWindow::closeFilterWindows()
{
	if (video_filters_)
		video_filters_->close();
	if (audio_filters_)
		audio_filters_->close();
}
```

In `src/ui/main_window_audio.cpp`, after `QMenu *audio = menuBar()->addMenu(tr("&Audio"));` add `audio->setObjectName(QStringLiteral("audioMenu"));`, and before `return audio;`:

```cpp
	// Plan 15: the capture's audio filters.
	audio->addSeparator();
	QAction *audio_filters = audio->addAction(tr("&Filters..."));
	audio_filters->setObjectName(QStringLiteral("audioFilters"));
	audio_filters->setStatusTip(tr("Add, change and order the audio filters of the capture."));
	connect(audio_filters, &QAction::triggered, this, [this] { openFiltersWindow(FilterKind::Audio); });
```

In `src/ui/main_window.cpp`, `saveNow` becomes:

```cpp
void MainWindow::saveNow()
{
	// filters.json (plan 15) first: it is saved also in a check's window and in test-pattern mode, to the file it was given.
	if (filters_dirty_ && !filters_path_.isEmpty()) {
		filters_dirty_ = false;
		if (!engine_.saveFilters(filters_path_.toStdString()))
			showSaveFailureNoticeOnce();
	}
	if (test_pattern_ || settings_path_.isEmpty())
		return;
	// In fullscreen, the geometry the window had when fullscreen was entered.
	settings_.window_geometry = fullscreen_state_.geometryToSave(*this);
	if (!SaveSettings(settings_path_, settings_))
		showSaveFailureNoticeOnce();
}
```

In `closeEvent`, after `shutDownPreview();` add `closeFilterWindows(); // their geometry goes into the settings saved below (plan 15)`. In `poll`, the re-queue condition `... || !plugin_crash_pending_.isEmpty())` becomes `... || !plugin_crash_pending_.isEmpty() || !filter_notices_pending_.isEmpty())`.

In `src/ui/main_window_notices.cpp`, before `queueOlderNotices`:

```cpp
void MainWindow::noteFilterCrash(const FilterMarker &marker, const QString &type_name)
{
	const QString text = QString::fromStdString(FilterCrashNoticeText(marker, type_name.toStdString()));
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	// Posted like the other notices: RunViewer calls this before the event loop runs.
	filter_notices_pending_.append({QString::fromStdString(FilterCrashNoticeTitle(marker.step)), text});
	queueOlderNotices();
}

void MainWindow::noteFilterFileUnreadable(bool kept)
{
	const QString text = QString::fromStdString(FilterFileNoticeText(kept));
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	filter_notices_pending_.append({QString::fromStdString(FilterFileNoticeTitle()), text});
	queueOlderNotices();
}
```

In `queueOlderNotices`, the "nothing waits" condition gets `&& filter_notices_pending_.isEmpty()` after `plugin_crash_pending_.isEmpty()`. In `showOlderNotice`, after the `plugin_crash_pending_` branch:

```cpp
	} else if (!filter_notices_pending_.isEmpty()) {
		const QPair<QString, QString> notice = filter_notices_pending_.takeFirst();
		QMessageBox::information(this, notice.first, notice.second);
	}
```

- [ ] **Step 6: The viewer shows the notices and saves the filters.** In `src/app/viewer.cpp`, remove Task 3's lines

```cpp
	// Task 5 of plan 15 shows these in boxes; until then they go to the log.
	if (filter_crashed)
		engine.log("filters: notice: " +
			   yavcu::FilterCrashNoticeText(filter_marker, engine.filterTypeName(filter_marker.type_id)));
	if (filters_status == yavcu::FilterFileStatus::Unreadable)
		engine.log("filters: notice: " + yavcu::FilterFileNoticeText(filters_kept));
```

and after `MainWindow window(engine, settings, ...);` (before `window.show();`) add:

```cpp
		// filters.json is written with the settings (plan 15); an unreadable one that could not be kept as filters.bad.json is
		// not overwritten this session.
		window.setFiltersFile(filters_status == yavcu::FilterFileStatus::Unreadable && !filters_kept
					      ? QString()
					      : FilterFilePath(settings_folder.path()));
```

and after `if (!crashed_plugin.isEmpty()) window.notePluginCrash(crashed_plugin);`:

```cpp
		if (filter_crashed)
			window.noteFilterCrash(filter_marker, QString::fromStdString(engine.filterTypeName(filter_marker.type_id)));
		if (filters_status == yavcu::FilterFileStatus::Unreadable)
			window.noteFilterFileUnreadable(filters_kept);
```

- [ ] **Step 7: Build and run `ui`.** `& $CTest --test-dir build\app -C RelWithDebInfo -R '^ui$' --output-on-failure`. Expected: the `filter panel:` and `filter windows:` sections pass; the Video menu line lists `... | Scaling | Filters...`; every earlier line as before. Then `.\build.bat`: all suites as before plus `filters`.

- [ ] **Step 8: Commit.**

```bash
git add src/ui/filters_window.h src/ui/filters_window.cpp src/ui/main_window.h src/ui/main_window.cpp src/ui/main_window_menus.cpp src/ui/main_window_audio.cpp src/ui/main_window_notices.cpp src/app/viewer.cpp src/app/ui_check_filters.cpp src/app/ui_check_sections.h src/app/ui_check.cpp src/app/ui_check_video.cpp src/CMakeLists.txt
git commit -m "Filters: Video > Filters... and Audio > Filters..., the window by keyboard, filters.json saved, the notices, the ui check's section"
```

---

### Task 6: The self-test's filter section, HANDOFF

**Files:**
- Create: `src/app/selftest_filters.h`, `src/app/selftest_filters.cpp`
- Modify: `src/app/selftest.cpp`, `src/CMakeLists.txt` (yavcu: `app/selftest_filters.h app/selftest_filters.cpp` after `app/selftest_preview.h app/selftest_preview.cpp`), `HANDOFF.md`

**Interfaces:**
- Consumes: Task 2 (`Engine::addFilter`, `changeFilterSettings`, `removeFilter`, `setFilterTiming`, `filterTimingTotals`, `sourceFilterNamesForCheck`), the self-test's helpers (`selftest_common.h`).
- Produces: `void yavcu::selftest::CheckFilterChain(Engine &engine, OutputStage &stage);`

- [ ] **Step 1: Write the section.** `src/app/selftest_filters.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class Engine;
class OutputStage;
namespace selftest {
// The user's filters (plan 15) on the 30 fps test pattern: with Color Correction, Sharpen and Crop/Pad on, frames flow as
// without them (presented + dropped + held back within 2 of the frames handed off, no frame skipped by the tap), and the
// graphics-card time of drawing the capture with the filters is printed, then without them. About 5.5 s. Leaves no filter.
void CheckFilterChain(Engine &engine, OutputStage &stage);
} // namespace selftest
} // namespace yavcu
```

`src/app/selftest_filters.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_filters.h"
#include <cstdio>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/filter_rules.h"
#include "core/frame_message.h"
#include "core/frame_stats.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/output_stage.h"

namespace yavcu::selftest {

namespace {

// The mean graphics-card time per frame since the totals `frames` and `total_ns` were taken; *timed gets the frames counted.
double MeanSince(Engine &engine, uint64_t frames, uint64_t total_ns, uint64_t *timed)
{
	uint64_t frames_now = 0, total_now = 0;
	engine.filterTimingTotals(&frames_now, &total_now);
	*timed = frames_now - frames;
	return *timed ? (double)(total_now - total_ns) / (double)*timed / 1e6 : 0.0;
}

} // namespace

void CheckFilterChain(Engine &engine, OutputStage &stage)
{
	char line[640];
	FrameTap &tap = engine.tap();
	const uint64_t color = engine.addFilter(FilterKind::Video, "color_filter_v2");
	const uint64_t sharpen = engine.addFilter(FilterKind::Video, "sharpness_filter_v2");
	const uint64_t crop = engine.addFilter(FilterKind::Video, "crop_filter");
	Check(color && sharpen && crop, "Color Correction, Sharpen and Crop/Pad are added to the 30 fps pattern");
	if (color && sharpen && crop) {
		engine.changeFilterSettings(color, "{\"gamma\":0.4}");
		engine.setFilterTiming(true);
		PumpFor(500);
		const uint64_t handoffs_before = tap.handoffs();
		const IFrameSource::SourceLoss loss_before = tap.loss();
		const StatsSnapshot before = stage.stats();
		uint64_t frames_before = 0, ns_before = 0;
		engine.filterTimingTotals(&frames_before, &ns_before);
		PumpFor(3000);
		const uint64_t handoffs = tap.handoffs() - handoffs_before;
		const IFrameSource::SourceLoss loss_after = tap.loss();
		const StatsSnapshot after = stage.stats();
		uint64_t timed = 0;
		const double filters_ms = MeanSince(engine, frames_before, ns_before, &timed);
		const uint64_t presented = after.presented - before.presented;
		const uint64_t dropped = after.dropped - before.dropped;
		const uint64_t limited = after.limited - before.limited;
		const uint64_t skipped = loss_after.skipped - loss_before.skipped;
		const uint64_t sum = presented + dropped + limited;
		std::snprintf(line, sizeof(line),
			      "three video filters (Color Correction with gamma 0.4, Sharpen, Crop/Pad) on the 30 fps pattern, 3 s: %llu "
			      "frames handed off, %llu presented, %llu dropped, %llu held back, %llu skipped by the tap; drawing the "
			      "capture with its filters took %.3f ms per frame on the graphics card (%llu frames timed)",
			      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)dropped,
			      (unsigned long long)limited, (unsigned long long)skipped, filters_ms, (unsigned long long)timed);
		Line(line);
		Check(handoffs >= 80 && handoffs <= 100, "with three video filters about 90 frames are handed off in 3 seconds");
		Check(sum + 2 >= handoffs && sum <= handoffs + 2,
		      "with three video filters, presented + dropped + held back equal the frames handed off (within 2)");
		Check(skipped == 0, "the frame tap skips no frame with three video filters");
		Check(timed >= 60, "the graphics-card time of the filters is measured on at least 60 frames");

		// The same drawing without the filters, for comparison (printed, not judged).
		engine.removeFilter(color);
		engine.removeFilter(sharpen);
		engine.removeFilter(crop);
		PumpFor(300);
		engine.filterTimingTotals(&frames_before, &ns_before);
		PumpFor(1500);
		uint64_t bare_timed = 0;
		const double bare_ms = MeanSince(engine, frames_before, ns_before, &bare_timed);
		std::snprintf(line, sizeof(line),
			      "without the filters drawing the capture took %.3f ms per frame on the graphics card (%llu frames timed); "
			      "the three filters added about %.3f ms",
			      bare_ms, (unsigned long long)bare_timed, filters_ms - bare_ms);
		Line(line);
		engine.setFilterTiming(false);
	} else {
		for (const uint64_t id : {color, sharpen, crop})
			if (id)
				engine.removeFilter(id);
	}
	Check(engine.sourceFilterNamesForCheck() == std::vector<std::string>({"YAVCU frame tap"}),
	      "afterwards only the frame tap is on the pattern");
}

} // namespace yavcu::selftest
```

In `src/app/selftest.cpp`, add `#include "app/selftest_filters.h"` beside `#include "app/selftest_preview.h"`, and after `CheckPreviewStage(engine, stage); // a second output stage on the preview source (selftest_preview.cpp)` add:

```cpp
	CheckFilterChain(engine, stage); // the user's filters on the pattern (selftest_filters.cpp, plan 15)
```

Add `app/selftest_filters.h app/selftest_filters.cpp` to yavcu in `src/CMakeLists.txt` after `app/selftest_preview.h app/selftest_preview.cpp`.

- [ ] **Step 2: Build and run `selftest`.** `& $CTest --test-dir build\app -C RelWithDebInfo -R '^selftest$' --output-on-failure`. Expected: the four new lines pass, the two figure lines print a time per frame (a fraction of a millisecond to a few milliseconds) with at least 60 frames timed; "the output logs no failure during the clean run" still passes; the run takes about 6 s longer than before (it prints its time; the ctest limit is 240 s). If `timed` is 0 (the graphics card gives no timestamp), report the line (BLOCKED): do not drop the check.

- [ ] **Step 3: HANDOFF.md.** Change the state paragraph at the top: the branch `plan-15-filter-windows` holds plan 15 (not merged). Add a "Plan 15 (filter windows)" paragraph before the plan 14 paragraph, from the code: Video > &Filters... and Audio > &Filters... (Alt+D, F and Alt+A, F; the last entry of each menu, after a separator; object names `videoFilters`, `audioFilters`; the preview's menus do not have it); the window (titles, the list with its tick and name, Add with its menu of types sorted by name and the rule of the listed types, Remove, Move Up, Move Down, Try A&gain and why its key is G, the panel with Defaults, Close; Space, F2, Delete with the Yes/No box with No as the default, Ctrl+Up and Ctrl+Down, Escape; the tab order; the names " 2", " 3"; a refused name's message; greyed rows "(not available)" and "(closed the program while starting)"; the geometry per kind in `[filters]`); the panel (OBS's `shared/properties-view` compiled in place with OBS's options into `obs_properties_view`; on a copy of the settings; the accessible names; the wheel; the 20 texts of OBS's locale; no help icons; the editable list's button texts); the chain in the engine (after the frame tap and the sync beep, video list then audio list, kept across sources, an audio filter not attached to a source without sound); `filters.json` (OBS's format, the kind in `private_settings.yavcu_kind`, an entry of a type that is not registered kept unchanged and never created, written by the save timer and at close, `filters.bad.json`); the crash guard (`filter_loading.txt` with its four lines; the steps "set up" (every load and every attach), "add", "change"; a video filter's step ends after two graphics ticks because libobs runs its update at the next tick; "change" is written without `FlushFileBuffers`; the decision at start and `[filters] crashed`; the four notices and their titles); the checks (unit: `filter_rules`, the `[filters]` keys, `filter_file` linking `yavcu_engine`; the engine lines; the ctest entry `filters` with its seven runs and what each shows; the self-test section with its two figures from the build's run; the ui sections `filter panel:` and `filter windows:`, and the Video menu line that now ends with Filters...). Known limits: a filter's crash while it draws or processes sound after its set-up is not caught (except within the two ticks a video step waits); a crash in a filter's `destroy` or `filter_remove` (Remove, a source change) is not guarded; when `yavcu.ini` cannot be saved the crashed item is lost, as plan 14's; OBS's help icons are not shown; the panel's tooltips are OBS's long descriptions; a filter that needs the OBS frontend gets the frontend API's empty answers. In "Next plans", item 1: plan 15 done on the branch; next is the next roadmap item. Add owner step 55: open Video > Filters... (Alt+D, F) on the console; Add > Color Correction (Alt+A, then the arrow keys and Enter); Tab into the panel and change Gamma with the arrow keys: the picture changes at once in the main window (and in the preview if it is open); Space on the row turns it off and on; F2 renames it; then Audio > Filters... (Alt+A, F), Add > Noise Suppression; a VST 2.x or VST 3 plug-in (Add > VST 2.x Plug-in or VST 3 Plug-in) if one is installed, choosing it in the panel; close the program, start it again: both windows list the filters as they were and the picture and sound have them. Report what the screen reader said in the list and in the panel. Update the build figures (the suites' times) from this task's `.\build.bat`.

- [ ] **Step 4: Run everything once more** (`.\build.bat`). Expected: no compiler warning; `unit`, `plugins`, `filters`, `selftest`, `ui`, `frc` pass; `engine` fails only on its known sound lines. Record the times and the self-test's two filter figures in HANDOFF (Step 3).

- [ ] **Step 5: Commit.**

```bash
git add src/app/selftest_filters.h src/app/selftest_filters.cpp src/app/selftest.cpp src/CMakeLists.txt HANDOFF.md
git commit -m "Filters: the self-test's section (three video filters, their graphics-card time), HANDOFF with owner step 55"
```
