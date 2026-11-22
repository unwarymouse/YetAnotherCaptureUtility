# Game Capture Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** File > Capture Source... gains Game: OBS's game capture (built from OBS's source in place, as a plugin of the program's own) hooks a game, windowed or in exclusive fullscreen, with OBS Studio's installed signed hook first and the build's unsigned hook as the fallback, and writes nothing under `C:\ProgramData` or the registry.

**Architecture:** `yavcu-game-capture.dll` compiles OBS's `game-capture.c` and its helpers in place, with two files of the program's own replacing `plugin-main.c` (registers only game capture, loads the graphics offsets) and `game-capture-file-init.c` (`get_hook_path` picks the installed hook when present; no copying, registry or download). The engine opens it with the prebuilt data folder, creates `game_capture` for the Game kind, and follows its `hooked`/`unhooked` signals for the waiting message, the capture field and the sound source. The dialog gains the Game page.

**Tech Stack:** C (OBS's sources, C17 as OBS builds them) and C++20, MSVC, libobs 33.0.1, OBS's `shared/ipc-util`, `shared/obs-inject-library`, `shared/obs-hook-config`, jansson (from OBS's deps), Qt 6, `tests/check.h`, the engine check, the app's checks.

**Spec:** `docs/superpowers/specs/2026-11-22-game-capture-design.md` (binding). Decisions this plan adds:

1. **Where the plugin lives**: `yavcu-game-capture.dll` is built into `dist\bin\64bit` (beside `yavcu.exe`; the one new file there). The engine opens it from the exe's folder, data path `<exe folder>\..\..\core\win-capture\data` (the prebuilt OBS data: helpers, fallback hooks, `compatibility.json`, locale), read-only.
2. **OBS's own compile options** for the plugin's C files (`/W3`, OBS's definitions, as `obs_properties_view` was built in plan 15), the program's `/W4` for its own two C files; OBS headers allowed under `src/game_capture/`.
3. **The check-only hook switch** is an exported C function of the plugin, `yavcu_game_capture_force_own_hook(bool)`, that makes `get_hook_path` ignore the installed hook; the engine calls it through `GetProcAddress` on the module (`Engine::forceOwnHookForCheck(bool)`).
4. **Installed hook present** = both `C:\ProgramData\obs-studio-hook\graphics-hook32.dll` and `graphics-hook64.dll` exist (the dialog's hook line; the plugin decides per bitness).
5. **The sound for a game** is made on `hooked` (with the hooked window's text, "same executable" priority) when sound is on, and kept across `unhooked`; a new `hooked` with another executable replaces it.
6. **The tap**: `game_capture` draws itself, so plan 21's rule (pickup in the rendered callback, changed frames only, 400 ms keep-alive) applies unchanged.

## Global Constraints

- Branch `plan-22-game-capture` from `master` (Task 1); never commit to or switch to `master`.
- Windows 10, MSVC, no warnings in the program's code (`/W4`), OBS's files with OBS's options and no new warning beyond OBS's own; LF; SPDX header (`GPL-2.0-or-later`) on the program's files. Nothing under `obs-studio/` is touched. `win-capture` is never loaded. Nothing is written under `C:\ProgramData` or `HKCU/HKLM\SOFTWARE\Khronos` by the program or its checks.
- Implementers do not run the live or first-run check; never `run.bat` or the normal viewer; never touch the user's settings, filters, markers and shader caches. The checks' test program is the check's own and is shown without activation where possible.
- Exact texts (the spec's): `&Game`; `Any &fullscreen game`; `A specific &window:`; `gameWindowList` (accessible name `Game windows`); `Capture the mouse &pointer`; `Use the &anti-cheat compatibility hook`; `Include the game's &sound`; `hookLine` texts `Hook: OBS Studio's signed hook (installed)` / `Hook: this program's own hook (unsigned; anti-cheat in online games may block it)`; waiting texts `Waiting for a game to go fullscreen.` / `Waiting for <title>.`; settings `kind=game`, `game_mode=any|window`, `game_anticheat`; warnings as the spec gives them.
- Do not weaken or remove a check. Known flaky lines as in plans 16 to 21 (rerun once, report both).
- Commit trailer `Co-Authored-By: Claude <model> <noreply@anthropic.com>`; comments in full sentences.
- Commands: `.\build.bat`; build only `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`; entries `unit`, `engine`, `selftest`, `ui`.

---

### Task 1: The plugin, the names and the settings

**Files:** Create `src/game_capture/CMakeLists.txt`, `src/game_capture/plugin_main.c`, `src/game_capture/hook_files.c`, `src/game_capture/compat-config.h`. Modify `CMakeLists.txt` (top level: `add_subdirectory(src/game_capture)`), `src/core/window_match.{h,cpp}`, `src/core/settings.{h,cpp}`, `tests/test_window_match.cpp`, `tests/test_settings.cpp`, `src/engine/engine.{h,cpp}`, `tests/engine_check.cpp`.

**Produces:** `CaptureKind::Game` (`"game"`), `enum class GameMode { Any, Window }` with `GameModeIniValue`/`ParseGameMode` (`"any"`, `"window"`), `std::string HookLineText(bool installed)`; `Settings::game_mode` (Any), `Settings::game_anticheat` (true); the plugin DLL; `Engine::gameCaptureAvailable() const`, `Engine::gameCaptureError() const`, `Engine::installedHookPresent() const`.

- [ ] **Step 1:** `git switch -c plan-22-game-capture`.
- [ ] **Step 2: Failing tests**: the kind `game` parses and writes; the kind warning lists `card, window, display or game`; `GameMode` values and parse; `HookLineText(true/false)` exact; the settings round trip with `kind=game`, `game_mode=window`, `game_anticheat=false`; `game_mode` bad value warns with the exact text and reads as `any`. Engine check (a new section "game capture plugin (plan 22)"): `gameCaptureAvailable()` true and `hasSourceType("game_capture")`; `installedHookPresent()` equals both installed files existing (the check reads them itself). Build: fails.
- [ ] **Step 3: The plugin.** `src/game_capture/CMakeLists.txt`: a `MODULE` library `yavcu-game-capture` with, from `${CMAKE_SOURCE_DIR}/obs-studio/plugins/win-capture/`, `game-capture.c`, `load-graphics-offsets.c`, `app-helpers.c`, `audio-helpers.c`, `cursor-capture.c`, `nt-stuff.c`, `compat-helpers.c`, plus the shared sources they need compiled in place (`obs-studio/shared/ipc-util/ipc-util/*.c`, `obs-studio/shared/obs-inject-library/inject-library.c`, and the include folder `obs-studio/shared/obs-hook-config`; the obfuscate code OBS links as `OBS::obfuscate`: find it under `obs-studio/libobs` and compile it in place), plus `plugin_main.c` and `hook_files.c`; include folders: this folder first (for `compat-config.h`), `obs-studio/plugins/win-capture`, the shared folders; link `OBS::libobs`, jansson from OBS's deps (as `find_package(jansson)` finds it in `${_obs_deps}`; if no CMake package, the import library and include folder under `obs-studio/.deps/obs-deps-*/`), `w32-pthreads` (OBS's install-dev), `psapi`, `dwmapi`; OBS's compile options (decision 2) and definitions `OBS_VERSION="33.0.1"`, `UNICODE`, `_UNICODE`, `_CRT_SECURE_NO_WARNINGS`; `/IGNORE:4098`; output `RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO` and `LIBRARY_OUTPUT_DIRECTORY_RELWITHDEBINFO` `${YAVCU_DIST}/bin/64bit` (decision 1). If a source needs a header that only win-capture's CMake generates, write it in this folder (as `compat-config.h`).
  `src/game_capture/compat-config.h`:

```c
/* SPDX-License-Identifier: GPL-2.0-or-later */
/* For OBS's compat-helpers.c, compiled in place by yavcu-game-capture (plan 22): no compatibility-list download. */
#pragma once
#define COMPAT_URL ""
```

  `src/game_capture/hook_files.c` (replaces `game-capture-file-init.c`; keep every function `game-capture.c` and the others link from it, as no-ops where OBS's did file or registry work):

```c
/* SPDX-License-Identifier: GPL-2.0-or-later */
/* yavcu-game-capture (plan 22): the hook path for OBS's game-capture.c without OBS's game-capture-file-init.c, which copies hooks
 * into C:\ProgramData\obs-studio-hook, changes its permissions and registers a Vulkan layer. Here the installed OBS Studio's hook is
 * used when it exists there (read-only), else the module's own copy; nothing is written. */
#include <windows.h>
#include <shlobj.h>
#include <obs-module.h>
#include <util/platform.h>

static volatile LONG force_own_hook = 0;

/* Checks only (plan 22 decision 3): ignore the installed hook. */
__declspec(dllexport) void yavcu_game_capture_force_own_hook(bool on)
{
	InterlockedExchange(&force_own_hook, on ? 1 : 0);
}

static bool installed_hook(bool b64, wchar_t *path, size_t count)
{
	PWSTR program_data = NULL;
	if (FAILED(SHGetKnownFolderPath(&FOLDERID_ProgramData, 0, NULL, &program_data)))
		return false;
	_snwprintf_s(path, count, _TRUNCATE, L"%s\\obs-studio-hook\\graphics-hook%s.dll", program_data, b64 ? L"64" : L"32");
	CoTaskMemFree(program_data);
	return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

char *get_hook_path(bool b64)
{
	wchar_t path[MAX_PATH];
	if (!InterlockedCompareExchange(&force_own_hook, 0, 0) && installed_hook(b64, path, MAX_PATH)) {
		char *utf8 = NULL;
		os_wcs_to_utf8_ptr(path, 0, &utf8);
		return utf8;
	}
	return obs_module_file(b64 ? "graphics-hook64.dll" : "graphics-hook32.dll");
}

/* game-capture-file-init.c's start-up: nothing to copy or register here. */
void init_hook_files(void) {}
```

  `src/game_capture/plugin_main.c` (replaces `plugin-main.c`):

```c
/* SPDX-License-Identifier: GPL-2.0-or-later */
/* yavcu-game-capture (plan 22): registers only OBS's game capture (game-capture.c, compiled in place, unchanged), after loading the
 * graphics offsets the hook needs. No window or display capture (plan 21 has its own), no compatibility-list download, no hook copying. */
#include <windows.h>
#include <obs-module.h>
#include <util/platform.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("win-capture", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "YAVCU game capture (OBS's game capture)";
}

extern struct obs_source_info game_capture_info;
extern bool load_graphics_offsets(bool is32bit, bool use_hook_address_cache, const char *config_path);

/* plugin-main.c's globals that the compiled files may reference. */
bool graphics_uses_d3d11 = false;
bool wgc_supported = false;

static HANDLE init_hooks_thread = NULL;

static DWORD WINAPI init_hooks(LPVOID param)
{
	char *config_path = param;
	load_graphics_offsets(false, false, config_path);
	load_graphics_offsets(true, false, config_path);
	bfree(config_path);
	return 0;
}

void wait_for_hook_initialization(void)
{
	static bool initialized = false;
	if (!initialized) {
		if (init_hooks_thread) {
			WaitForSingleObject(init_hooks_thread, INFINITE);
			CloseHandle(init_hooks_thread);
			init_hooks_thread = NULL;
		}
		initialized = true;
	}
}

bool obs_module_load(void)
{
	obs_enter_graphics();
	graphics_uses_d3d11 = gs_get_device_type() == GS_DEVICE_DIRECT3D_11;
	obs_leave_graphics();
	char *config_path = obs_module_config_path(NULL);
	if (config_path)
		os_mkdirs(config_path); /* the engine's module config folder, not ProgramData */
	init_hooks_thread = CreateThread(NULL, 0, init_hooks, config_path, 0, NULL);
	obs_register_source(&game_capture_info);
	return true;
}

void obs_module_unload(void)
{
	wait_for_hook_initialization();
}
```

  Check every symbol the compiled files need against OBS's `plugin-main.c` (for example `compat_json_free` and other externs) and define what is missing here, with OBS's behaviour minus downloads; list each in the report. `load_graphics_offsets` runs `get-graphics-offsets32/64.exe` from the data folder (read-only).
- [ ] **Step 4: The engine opens it** (in `Engine::start`, after the core plugins and before the third-party plugins): `obs_open_module(&module, "<exe folder>/yavcu-game-capture.dll", "<exe folder>/../../core/win-capture/data")`, `obs_init_module(module)`; failures logged and kept as `gameCaptureError()` (`gameCaptureAvailable()` false). `installedHookPresent()` per decision 4. Core: `CaptureKind::Game`, `GameMode`, `HookLineText`; settings keys.
- [ ] **Step 5:** `unit` and `engine` (the new section; known sound line) pass; full `.\build.bat`. **Commit**: "Plan 22 task 1: the game capture plugin, the names and the settings".

---

### Task 2: The game source, the test program, and the engine check

**Files:** Create `tests/game_capture_target.cpp`. Modify `src/engine/engine.{h,cpp}`, `tests/engine_check.cpp`, `tests/CMakeLists.txt`.

**Produces:** `CaptureConfig` gains `GameMode game_mode = Any; bool game_anticheat = true;` (and uses `window`, `cursor`, `window_sound`); `Engine::gameHooked() const`, `Engine::gameWaitingText() const` (empty when hooked), `Engine::forceOwnHookForCheck(bool)`; the capture field's name for Game is the hooked window's title.

- [ ] **Step 1: The test program** `tests/game_capture_target.cpp` (an executable `yavcu_game_target`, built into `build\app\tests\...`, never into `dist`): a 320x200 window (class `YavcuGameTarget`, title `YAVCU game target`), a Direct3D 11 device and flip-model swap chain, cleared to RGB(255, 128, 0) and presented with VSync 60 times a second until the window is closed or `--seconds N` pass. SPDX header.
- [ ] **Step 2: Failing engine check lines** (section "game capture (plan 22)"): before the section, snapshot `C:\ProgramData\obs-studio-hook` (names, sizes, write times) and the values under `HKCU\SOFTWARE\Khronos\Vulkan\ImplicitLayers` (and HKLM read-only); start the target (`CreateProcess`, its path from the build tree passed on the check's command line or found beside the check); `setCapture` Game, window mode, its target: within 10 s `gameHooked()` and the tap's newest frame's centre pixel within 8 of (B 0, G 128, R 255); the log names the hook path under `obs-studio-hook` when installed; then `forceOwnHookForCheck(true)`, a new target process, the same within 10 s, and the log names the module's own hook; ending the target: not hooked and `gameWaitingText()` == `Waiting for YAVCU game target.` within 5 s; after the section, the snapshot is unchanged. Back to the test pattern; `forceOwnHookForCheck(false)`. Build: fails.
- [ ] **Step 3: The engine.** `setCapture` for Game: create `game_capture` with `capture_mode` `"any_fullscreen"` or `"window"`, `window` = `ObsWindowText(config.window)`, `priority` = 2 (same executable; check `game-capture.c`'s setting name and values), `capture_cursor`, `anti_cheat_hook`; connect its signal handler's `hooked` and `unhooked` (`signal_handler_connect(obs_source_get_signal_handler(...), "hooked", ...)`, the calldata's `title`, `class`, `executable`): hooked sets the state, the capture name, and (decision 5) creates or replaces the sound source in channel 1 with the hooked window's text; unhooked clears hooked and sets the waiting text. The signals arrive on libobs's threads: guard the state with the engine's mutex and do source creation on the thread the engine uses for sources (queue it to the next `updateWindowCapture()` poll, which plan 21's main window already calls). `forceOwnHookForCheck` through `GetProcAddress(module, "yavcu_game_capture_force_own_hook")` (the module handle from `obs_get_module_lib`).
- [ ] **Step 4:** `engine` (the section passes; known sound line), `unit`, `selftest`, `ui`, `filters`; full `.\build.bat`. **Commit**: "Plan 22 task 2: the game source, its signals and sound, and the engine check".

---

### Task 3: The Game page and the windows

**Files:** Modify `src/ui/capture_source_dialog.{h,cpp}`, `src/ui/main_window*.{h,cpp}`, `src/app/ui_check_window_capture.cpp` (or a new `src/app/ui_check_game_capture.cpp`), `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt`.

- [ ] **Step 1: Failing ui lines** (a section after the window capture section): `&Game` exists; on the Game page the two mode buttons (`Any &fullscreen game` checked by default), `gameWindowList` disabled while Any is chosen and enabled with A specific window, `&Refresh`, the three ticks with their defaults, `hookLine` reading `HookLineText(engine.installedHookPresent())`; unique access keys on each page (the dialog's existing rule extended to four choices; if a key clashes, change the new texts' keys and report it); the tab order; capturing the test program (`yavcu_game_target`, started by the check, its path as in Task 2) in window mode: its colour in the window within 10 s, the capture field `YAVCU game target`, `settings().capture_kind == Game`; ending it: the message page shows `Waiting for YAVCU game target.` within 5 s; back to the test pattern. When `gameCaptureAvailable()` is false the Game choice is greyed with `gameCaptureError()` as its line (checked through a check-only override, or skipped with a printed line when it cannot be faked). Build: fails.
- [ ] **Step 2: The dialog** (the Game page, sharing the window list's filling and Refresh with the Window page; `apply` writes kind, mode, window target, ticks); **the main window**: `createCapture` for Game, `poll` shows `engine_.gameWaitingText()` through the message page while not hooked, the capture field uses `engine_.captureName()`, plan 21's sound notice when a game is captured with its sound.
- [ ] **Step 3:** `unit`, `ui`; full `.\build.bat`. **Commit**: "Plan 22 task 3: the Game page in File > Capture Source".

---

### Task 4: The live check's game, HANDOFF

**Files:** Modify `src/app/main.cpp`, `src/app/ui_check.{h,cpp}`, `scripts/run-check.ps1`, `HANDOFF.md`.

- [ ] **Step 1: `--game [text]`** in the device text's place, as plan 21's `--window` (taken off with it; without text: Any fullscreen game; with text: the first window whose title contains it, console windows skipped, read from the wide command line); the report prints `game: any fullscreen` or `game: <row>` and, at the end, whether a game was hooked and its title; `run-check.ps1 -Game [text]` (live only, exclusive with `-Device` and `-Window`; refusals exit 4).
- [ ] **Step 2: HANDOFF** (Edit tool; then a `python -I` byte check of the changed lines): a "Plan 22 (game capture)" paragraph before plan 21's (branch, spec, plan, what the owner gets, how it works, the hook choice and why, what is never written, the checks, final build figures from the real run); check modes; owner step 62 (spec text); "## Live runs of plan 22 (for the controller)": a game in exclusive fullscreen with `-Game`, Off and Adaptive, the log's hook path; Known limits (the spec's); "Next plans": plan 22 built; plans 20 and the preferred GPU on hold.
- [ ] **Step 3: Full `.\build.bat`**, figures into HANDOFF. **Commit**: "Plan 22 task 4: the live check's game, and HANDOFF".
