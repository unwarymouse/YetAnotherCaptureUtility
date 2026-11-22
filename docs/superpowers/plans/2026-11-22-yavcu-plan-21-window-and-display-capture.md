# Window and Display Capture Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** File > Capture Source... chooses a capture card (as today), a window or a display. A window or display is captured through Windows Graphics Capture (OBS's own `libobs-winrt.dll`, called from a source of the program's own), with a window's own program sound through OBS's application audio capture. Everything after the source is unchanged.

**Architecture:** A new libobs source `yavcu_window_capture` (engine) loads `libobs-winrt.dll` at run time and draws its capture. Pure code matches a saved window against the open windows. The engine gains source kinds in `CaptureConfig`, a second (audio) source for a window's sound, and a window watch the main window polls. The frame tap and the user's filters attach to the video source and to the source that carries the sound. The device dialog grows into the Capture Source dialog.

**Tech Stack:** C++20, MSVC `/W4`, libobs 33.0.1 (`obs_source_info`, `obs_enter_graphics`), `libobs-winrt.dll` (Windows Graphics Capture), `win-wasapi`'s `wasapi_process_output_capture`, Win32 window enumeration, Qt 6 widgets, `tests/check.h`, the engine check, the app's checks.

**Spec:** `docs/superpowers/specs/2026-11-22-window-and-display-capture-design.md` (binding). Decisions this plan adds:

1. **The source never applies `window_normal`**: a minimized window keeps being drawn from libobs-winrt's last texture (the spec's "a minimized window shows its last picture"). The capture is started inside `obs_enter_graphics()`/`obs_leave_graphics()` in `video_tick`, at most once a second, and freed in `video_render` when `winrt_capture_active` is false (OBS's `window-capture.c` `wc_tick`/`wc_render` pattern), and freed in `destroy` through a graphics-thread task, not waited for, as OBS does (`obs_queue_task(OBS_TASK_GRAPHICS, ..., false)`: libobs runs `destroy` on its destruction thread, and libobs-winrt's FrameArrived handler runs on the graphics thread, so freeing the capture there cannot race it; a wait would hang if the graphics thread had stopped).
2. **The window's sound source goes into output channel 1** (`obs_set_output_source(1, ...)`), so libobs treats it as active and its monitoring runs, as OBS's desktop audio channels do; channel 0 stays the video source. It is taken out of the output mix (`obs_source_set_audio_mixers(0)`), as the card's source is.
3. **The frame tap's sync beep and the user's audio filters attach to the sound source**: `FrameTap::attachTo(obs_source *video, obs_source *audio)` and `FilterChain::attachTo(obs_source *video, obs_source *audio)` (audio may be the video source itself, as for the card, or null for no sound).
4. **The window watch is polled**: `Engine::updateWindowCapture()` (the main window calls it at each poll; it acts at most once a second) re-matches a gone window against the window list and gives the source the new handle; `Engine::windowWaiting()` tells the window to show the waiting message. The source itself only notices that its window is gone (`IsWindow`) and frees its capture.
5. **Display order**: display 1 is the primary display and display 2 the next one, as `core/display_choice` (`[display] preferred`) counts them; the engine's display list uses the same order.
6. **The live check's `--window <text>`** takes the place of the device text: `yavcu --live-check <report> <seconds> --window <text> ...`; it is taken off in `main.cpp` with the other flags (after `--limit`, before `--fullscreen`), and the window whose title contains the text (case-insensitive) is captured with its sound.

## Global Constraints

- Branch `plan-21-window-capture` from `master` (Task 1); never commit to or switch to `master`.
- Windows 10, MSVC `/W4` no warnings, C++20, LF, SPDX header. Nothing under `obs-studio/` is touched. `win-capture` is never loaded and nothing under `C:\ProgramData` is written.
- Implementers do not run the live or first-run check; never `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or the settings, filters, markers and shader caches in `dist\bin\64bit`. Checks' test windows are the check's own windows, shown without activation.
- Exact texts (the spec's): menu `Capture &Source...` (`captureSource`, today's shortcut of `captureDevice`); dialog title `Capture Source`; choices `&Capture card`, `&Window`, `&Display`; `windowList` (accessible name `Windows`), `&Refresh`, `Capture the mouse &pointer`, `Include the window's &sound`; `displayList` (accessible name `Displays`), rows `Display 1 (1600x1200)`; `Sound &from a program:` with `(none)` first; the unavailable line `Window and display capture need Windows 10 version 1903 or later.`; the waiting message `The window <title> is not open; waiting for it.`; the sound notice title `Window sound` and its text; the window row `<title> – <program>.exe` (an en dash with spaces).
- Settings: `[capture] kind=card|window|display` (warning `capture.kind=<value>: expected card, window or display; the default is used`), `window_title`, `window_class`, `window_exe`, `display` (1 or 2), `cursor`, `window_sound`, `display_sound_window`, `window_sound_notice_shown`.
- Do not weaken or remove a check. Known flaky lines as in plans 16 to 19 (rerun once, report both).
- Commit trailer `Co-Authored-By: Claude <model> <noreply@anthropic.com>`; comments in full sentences.
- Commands: `.\build.bat`; build only `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`; entries `unit`, `engine`, `selftest`, `ui` via `& $CTest --test-dir build\app -C RelWithDebInfo -R '^<name>$' --output-on-failure`.

---

### Task 1: Matching windows, and the settings

**Files:** Create `src/core/window_match.{h,cpp}`, `tests/test_window_match.cpp`. Modify `src/core/settings.{h,cpp}`, `tests/test_settings.cpp`, `src/CMakeLists.txt`, `tests/CMakeLists.txt`.

**Produces:** in `core/window_match.h` (namespace `yavcu`):

```cpp
enum class CaptureKind { Card, Window, Display };
const char *CaptureKindIniValue(CaptureKind kind);              // "card", "window", "display"
bool ParseCaptureKind(const std::string &text, CaptureKind *kind); // exact; false, unchanged, otherwise
struct WindowTarget {
	std::string title, window_class, exe; // exe: the file name only, "game.exe"
	bool operator==(const WindowTarget &) const = default;
};
struct WindowInfo {
	WindowTarget target;
	uint64_t handle = 0; // the HWND as a number
};
// The best match for a saved target: same exe and title, else same exe (the first such, in the list's order); -1 none.
int BestWindow(const std::vector<WindowInfo> &windows, const WindowTarget &target);
// OBS's window text, "title:class:exe", each part with ':' written as "#3A" and '#' as "#22" (window-helpers.c's encoding).
std::string ObsWindowText(const WindowTarget &target);
bool ParseObsWindowText(const std::string &text, WindowTarget *target);
// The dialog's row: "<title> – <exe>" (U+2013 with a space each side), the title "(untitled)" when empty.
std::string WindowRowText(const WindowTarget &target);
```

`Settings` gains `CaptureKind capture_kind = Card; QString window_title, window_class, window_exe; int capture_display = 1; bool capture_cursor = true; bool window_sound = true; QString display_sound_window; bool window_sound_notice_shown = false;` (in the `[capture]` section, after today's card keys).

- [ ] **Step 1:** `git switch -c plan-21-window-capture`.
- [ ] **Step 2: Failing tests** (`tests/test_window_match.cpp`): the kind's values and parse; `BestWindow` with candidates [A: exe `game.exe` title `Menu`, B: exe `game.exe` title `Level 1`, C: exe `other.exe` title `Level 1`] and target {`game.exe`, `Level 1`} → 1; target {`game.exe`, `Credits`} → 0 (same exe, first); target {`none.exe`, `Level 1`} → -1; an empty list → -1. `ObsWindowText({"a:b#c", "Cls", "x.exe"})` == `"a#3Ab#22c:Cls:x.exe"` and back; a text with fewer than three parts fails. `WindowRowText({"Doom", "", "doom.exe"})` == `"Doom – doom.exe"` (UTF-8), `({"", "", "x.exe"})` == `"(untitled) – x.exe"`. In `tests/test_settings.cpp`: the round trip sets every new key; a bad `kind` warns with the exact text and reads as card; `display` outside 1..2 reads as 1 (with a warning `capture.display=<value>: expected 1 or 2; the default is used`). If a test pins the exact `[capture]` text, add the new keys at the place step 3 writes them. Build: fails.
- [ ] **Step 3: Code**: `core/window_match.cpp` implements the header (check OBS's encoding in `obs-studio/libobs/util/windows/window-helpers.c`, `encode_dstr`/`decode_dstr`, and follow it exactly; it is read-only reference). `settings.{h,cpp}`: the fields, written after today's `[capture]` keys, read back with the warnings; the header comment lists them. Files into the CMake lists.
- [ ] **Step 4:** `unit` passes, no warning. **Commit**: "Plan 21 task 1: window matching, OBS's window text, and the capture source settings".

---

### Task 2: The window capture source and the engine

**Files:** Create `src/engine/window_capture.{h,cpp}`, `src/engine/window_list.{h,cpp}`. Modify `src/engine/engine.{h,cpp}`, `src/engine/frame_tap.{h,cpp}`, `src/engine/filter_chain.{h,cpp}`, `src/CMakeLists.txt`, `tests/engine_check.cpp`.

**Consumes:** Task 1. **Produces:**
- `void RegisterWindowCapture(); bool WindowCaptureAvailable();` (`engine/window_capture.h`; registered in `Engine::start` with the frame tap's types). Source id `yavcu_window_capture`; settings `kind` (`"window"`/`"display"`), `hwnd` (int), `monitor` (int, 1-based in decision 5's order), `cursor` (bool).
- `std::vector<WindowInfo> ListWindows(); std::vector<std::string> ListDisplays();` (`engine/window_list.h`; rows `Display N (WxH)`); `HMONITOR DisplayMonitor(int index);`.
- `CaptureConfig` gains `CaptureKind kind = Card; WindowTarget window; int display = 1; bool cursor = true; bool window_sound = true; std::string display_sound_window;`.
- `Engine`: `bool windowCaptureAvailable() const; std::vector<WindowInfo> windows() const; std::vector<std::string> displays() const; std::vector<ListItem> soundPrograms() const; void updateWindowCapture(); bool windowWaiting() const; std::string captureName() const;`.
- `FrameTap::attachTo(obs_source *video, obs_source *audio)`, `FilterChain::attachTo(obs_source *video, obs_source *audio)` (decision 3).

- [ ] **Step 1: Failing engine check lines** in `tests/engine_check.cpp`, a new section "window capture (plan 21)" after the existing sections (follow their style and helpers):
  1. `WindowCaptureAvailable()` is true on this PC (Windows 10 19045).
  2. The check makes a Win32 window (class `YavcuCheckCapture`, title `YAVCU capture check`, 320x200 client, shown without activation, `WM_PAINT` fills the client with RGB(0, 160, 255)); `setCapture` with kind Window and that target (matched through `windows()`): within 3 s the source's size is 320x200 and the frame tap's newest frame's centre pixel (`FrameTap::pixelForCheck`, as plan 15's check reads it) is within 8 of (B 255, G 160, R 0).
  3. Destroying the window: within 3 s `updateWindowCapture()` (called every 100 ms by the check) leaves `windowWaiting()` true; a new window of the same class and title: within 3 s `windowWaiting()` is false and the colour is back.
  4. Kind Display, display 1: within 3 s the source's size equals the primary display's size.
  5. Kind Window with `window_sound` true: an application audio source exists (`Engine` exposes `soundSourceIdForCheck()` returning `"wasapi_process_output_capture"`) with `window` equal to `ObsWindowText(target)`; with `window_sound` false, none.
  Then back to the test pattern. Build: fails.
- [ ] **Step 2: The source** `src/engine/window_capture.cpp` (OBS headers allowed under `src/engine/`):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The program's own window and display capture (plan 21): Windows Graphics Capture through OBS's libobs-winrt.dll, loaded at run
// time, so win-capture (which rewrites C:\ProgramData\obs-studio-hook when it loads) is never needed. The pattern follows OBS's
// window-capture.c (wc_tick, wc_render): the capture starts inside the graphics context in video_tick, at most once a second, and
// is freed in video_render once it is no longer active. A minimized window keeps its last picture (decision 1).
#include "engine/window_capture.h"
#include <windows.h>
#include <obs-module.h>
#include <atomic>
#include "engine/window_list.h"

struct winrt_capture;

namespace yavcu {
namespace {

struct WinrtExports {
	BOOL (*supported)() = nullptr;
	winrt_capture *(*init_window)(BOOL cursor, HWND window, BOOL client_area, BOOL force_sdr) = nullptr;
	winrt_capture *(*init_monitor)(BOOL cursor, HMONITOR monitor, BOOL force_sdr) = nullptr;
	void (*free_capture)(winrt_capture *capture) = nullptr;
	BOOL (*active)(const winrt_capture *capture) = nullptr;
	void (*render)(winrt_capture *capture) = nullptr;
	uint32_t (*width)(const winrt_capture *capture) = nullptr;
	uint32_t (*height)(const winrt_capture *capture) = nullptr;
};

// libobs-winrt.dll beside obs.dll; loaded once, never unloaded while the program runs.
const WinrtExports *Winrt()
{
	static const WinrtExports exports = [] {
		WinrtExports x;
		HMODULE module = LoadLibraryW(L"libobs-winrt.dll");
		if (!module)
			return x;
		x.supported = reinterpret_cast<decltype(x.supported)>(GetProcAddress(module, "winrt_capture_supported"));
		x.init_window = reinterpret_cast<decltype(x.init_window)>(GetProcAddress(module, "winrt_capture_init_window"));
		x.init_monitor = reinterpret_cast<decltype(x.init_monitor)>(GetProcAddress(module, "winrt_capture_init_monitor"));
		x.free_capture = reinterpret_cast<decltype(x.free_capture)>(GetProcAddress(module, "winrt_capture_free"));
		x.active = reinterpret_cast<decltype(x.active)>(GetProcAddress(module, "winrt_capture_active"));
		x.render = reinterpret_cast<decltype(x.render)>(GetProcAddress(module, "winrt_capture_render"));
		x.width = reinterpret_cast<decltype(x.width)>(GetProcAddress(module, "winrt_capture_width"));
		x.height = reinterpret_cast<decltype(x.height)>(GetProcAddress(module, "winrt_capture_height"));
		return x;
	}();
	return &exports;
}

bool Complete(const WinrtExports *x)
{
	return x->supported && x->init_window && x->init_monitor && x->free_capture && x->active && x->render && x->width &&
	       x->height;
}

struct Capture {
	obs_source_t *source = nullptr;
	bool display = false;
	HWND window = nullptr;
	int monitor = 1;
	bool cursor = true;
	winrt_capture *capture = nullptr;
	float retry_in = 0.0f;
};

void FreeCapture(Capture *c) // inside the graphics context
{
	if (c->capture) {
		Winrt()->free_capture(c->capture);
		c->capture = nullptr;
	}
}

void Update(void *data, obs_data_t *settings)
{
	auto *c = static_cast<Capture *>(data);
	obs_enter_graphics();
	FreeCapture(c);
	obs_leave_graphics();
	c->display = strcmp(obs_data_get_string(settings, "kind"), "display") == 0;
	c->window = reinterpret_cast<HWND>(static_cast<intptr_t>(obs_data_get_int(settings, "hwnd")));
	c->monitor = (int)obs_data_get_int(settings, "monitor");
	c->cursor = obs_data_get_bool(settings, "cursor");
	c->retry_in = 0.0f;
}

void *Create(obs_data_t *settings, obs_source_t *source)
{
	auto *c = new Capture;
	c->source = source;
	Update(c, settings);
	return c;
}

void Destroy(void *data)
{
	auto *c = static_cast<Capture *>(data);
	obs_enter_graphics();
	FreeCapture(c);
	obs_leave_graphics();
	delete c;
}

void Tick(void *data, float seconds)
{
	auto *c = static_cast<Capture *>(data);
	if (!Complete(Winrt()))
		return;
	if (!c->display && c->window && !IsWindow(c->window)) {
		obs_enter_graphics();
		FreeCapture(c);
		obs_leave_graphics();
		c->window = nullptr; // the engine's window watch finds it again (decision 4)
	}
	if (c->capture || (!c->display && !c->window))
		return;
	c->retry_in -= seconds;
	if (c->retry_in > 0.0f)
		return;
	c->retry_in = 1.0f;
	obs_enter_graphics();
	c->capture = c->display ? Winrt()->init_monitor(c->cursor, DisplayMonitor(c->monitor), TRUE)
				: Winrt()->init_window(c->cursor, c->window, TRUE, TRUE);
	obs_leave_graphics();
}

void Render(void *data, gs_effect_t *)
{
	auto *c = static_cast<Capture *>(data);
	if (!c->capture)
		return;
	if (Winrt()->active(c->capture))
		Winrt()->render(c->capture);
	else
		FreeCapture(c); // video_render runs inside the graphics context
}

uint32_t Width(void *data)
{
	auto *c = static_cast<Capture *>(data);
	return c->capture ? Winrt()->width(c->capture) : 0;
}

uint32_t Height(void *data)
{
	auto *c = static_cast<Capture *>(data);
	return c->capture ? Winrt()->height(c->capture) : 0;
}

const char *Name(void *)
{
	return "YAVCU window capture";
}

} // namespace

bool WindowCaptureAvailable()
{
	const WinrtExports *x = Winrt();
	return Complete(x) && x->supported();
}

void RegisterWindowCapture()
{
	obs_source_info info = {};
	info.id = "yavcu_window_capture";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB;
	info.get_name = Name;
	info.create = Create;
	info.destroy = Destroy;
	info.update = Update;
	info.video_tick = Tick;
	info.video_render = Render;
	info.get_width = Width;
	info.get_height = Height;
	obs_register_source(&info);
}

} // namespace yavcu
```

  The handle the engine passes is the window's `HWND` as a number (`WindowInfo::handle`). The window being gone sets `window` to null; `Engine::updateWindowCapture` sees it through `IsWindow` on its own copy of the handle and re-matches.
- [ ] **Step 3: The window list** `src/engine/window_list.cpp`: `ListWindows()` with `EnumWindows`: visible (`IsWindowVisible`), not cloaked (`DwmGetWindowAttribute(DWMWA_CLOAKED)`), no owner (`GetWindow(GW_OWNER)` null), not `WS_EX_TOOLWINDOW`, a title (`GetWindowTextW`, UTF-8), not of this process (`GetWindowThreadProcessId` != `GetCurrentProcessId()`); class (`GetClassNameW`); exe (`OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION)`, `QueryFullProcessImageNameW`, the file name only); in z-order (the enumeration's order). `ListDisplays()` and `DisplayMonitor(index)`: `EnumDisplayMonitors`, the primary first (`MONITORINFOF_PRIMARY`), then the others in enumeration order (decision 5); rows `Display N (WxH)` from `rcMonitor`.
- [ ] **Step 4: The engine.** In `engine.cpp`:
  - `Engine::Impl` gains `obs_source_t *sound = nullptr;` (the application audio source, when it is a separate source), `WindowTarget window_target; HWND window_handle = nullptr; bool window_waiting = false; uint64_t window_check_ns = 0; CaptureKind kind = Card;`.
  - `setSource(video, sound)`: `obs_set_output_source(0, video)`, then `if (sound && sound != video) obs_set_output_source(1, sound)` (decision 2), `tap.attachTo(video, sound)`, `filters.attachTo(video, sound)`, `applyAudio()` on the sound carrier (`sound ? sound : video`). `clearSource()` detaches both, clears channel 1, turns monitoring off and releases the sound source before the video source, then waits for the destroy queue.
  - `setCapture(config)`: by `config.kind`: Card as today (the sound carrier is the card's own source); Window: match `config.window` against `ListWindows()` (`BestWindow`); create `yavcu_window_capture` (`kind "window"`, `hwnd` the match or 0, `cursor`); with `window_sound`, create `wasapi_process_output_capture` (settings `window` = `ObsWindowText(config.window)`, `priority` = 1 (OBS's `WINDOW_PRIORITY_EXE`: check its value in `obs-studio/plugins/win-wasapi/win-wasapi.cpp` and use the constant's number)); `window_waiting = (no match)`; Display: `yavcu_window_capture` (`kind "display"`, `monitor` = `config.display`, `cursor`), with `display_sound_window` non-empty a `wasapi_process_output_capture` for it.
  - `updateWindowCapture()`: at most once a second; for kind Window: when `window_handle` is null or `!IsWindow(window_handle)`, re-match; a match updates the source's settings (`hwnd`) with `obs_source_update` and clears `window_waiting`; no match sets it.
  - `windows()`, `displays()`, `soundPrograms()` (the `window` list of `obs_get_source_properties("wasapi_process_output_capture")`, label and value as `ListItem`, `(none)` added first by the dialog, not here), `windowCaptureAvailable()`, `windowWaiting()`, `captureName()` (the window's title, `Display N`, or the card's name as today), `soundSourceIdForCheck()`.
  - `FrameTap::attachTo(video, audio)`: the tap filter on `video`, the sync beep on `audio` (skipped when null); `detach` both. `FilterChain::attachTo(video, audio)`: video filters on `video`, audio filters on `audio` (held unattached, as for a source without sound, when null).
- [ ] **Step 5: Build and run** the `engine` entry (the new section passes; the known sound lines may fail as before), `unit`, `selftest`, `ui`, `filters`; then the full `.\build.bat`.
- [ ] **Step 6: Commit**: "Plan 21 task 2: the window and display capture source, the window list, and the engine's source kinds".

---

### Task 3: The Capture Source dialog and the windows

**Files:** Create `src/ui/capture_source_dialog.{h,cpp}` (from `src/ui/device_dialog.{h,cpp}`, which it replaces: `git mv` them, then extend). Modify `src/ui/main_window*.{h,cpp}`, `src/ui/main_window_menus.cpp`, `src/ui/main_window_notices.cpp`, `src/ui/preview_window.cpp` (only if it shows the capture name), `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, the ui check files that check `captureDevice` (`CheckCaptureDeviceEntry` and the device dialog section), `src/CMakeLists.txt`. Create `src/app/ui_check_window_capture.cpp`.

**Consumes:** Tasks 1 and 2.

- [ ] **Step 1: Failing ui section** `CheckWindowCaptureSource(Engine &, MainWindow &)` (after `CheckDeviceDialog` in `ui_check.cpp`): File > `Capture &Source...` (`captureSource`, the old shortcut; `captureDevice` gone; update `CheckCaptureDeviceEntry` and the device dialog section to the new names without loosening them); the dialog opened through `MainWindow::captureSourceDialogForCheck()` (a non-modal instance the check drives, as the device dialog check does today): the three choices, `windowList` (contains the check's own test window `YAVCU capture check – yavcu.exe` after `&Refresh`), the two ticks, `displayList` (2 rows on this PC), the sound list with `(none)` first, the tab order, names; choosing the test window (painted RGB(0,160,255), shown without activation) and OK: within 3 s the window's picture is that colour (`captureFrameForCheck`, centre pixel within 8), the capture field reads `YAVCU capture check`, `settings().capture_kind == Window` and the window target saved; the sound notice recorded once; destroying the test window: the message page shows `The window YAVCU capture check is not open; waiting for it.` within 3 s; a new one: the picture comes back; then back to the test pattern (the check's own path). Build: fails.
- [ ] **Step 2: The dialog.** `CaptureSourceDialog(Engine &, const Settings &, QWidget *)`: the radio buttons, a `QStackedWidget` page per choice (the card page is today's device dialog content, unchanged), the window page (`windowList` filled from `engine.windows()` with `WindowRowText`, the current target selected when present, `&Refresh`, the ticks), the display page (`displayList` from `engine.displays()`, the cursor tick, the sound list from `engine.soundPrograms()` with `(none)` first); Window and Display greyed with the unavailable line when `!engine.windowCaptureAvailable()`. `apply(Settings *)` writes the chosen kind and its keys (the card's as today).
- [ ] **Step 3: The main window.** The menu entry renamed; `createCapture()` builds `CaptureConfig` from the settings by kind (`ToConfig` extended); `poll()` calls `engine_.updateWindowCapture()` and, for kind Window, shows the waiting message while `engine_.windowWaiting()` (through the same message page the "No signal" texts use); the capture field uses `engine_.captureName()` for Window and Display; the sound notice (`showWindowSoundNoticeOnce()`, the Adaptive notice's pattern, flag `window_sound_notice_shown`) when a window is captured with its sound; the first-start choice (`ChooseFirstCapture`) is only for the card. A saved Window or Display kind is started at the next start.
- [ ] **Step 4: Build and run** `unit`, `ui` (the section passes), then the full `.\build.bat`.
- [ ] **Step 5: Commit**: "Plan 21 task 3: File > Capture Source with window and display capture".

---

### Task 4: The live check's window, HANDOFF

**Files:** Modify `src/app/main.cpp`, `src/app/ui_check.{h,cpp}`, `scripts/run-check.ps1`, `HANDOFF.md`.

- [ ] **Step 1: `--window <text>`** (decision 6): `UiCheckOptions::window_text`; the live run sets `settings.capture_kind = Window` with the first window whose title contains the text (case-insensitive) from `engine.windows()`, `window_sound = true`; the report prints `window: <row text>` (or `window: none matches "<text>"` and the check fails); the frame figures as for a card. `run-check.ps1 -Window <text>` (live only; exclusive with `-Device`; refusals exit 4, message `-Window applies to the live mode only and cannot be used with -Device. The check was not started.`); usage text.
- [ ] **Step 2: HANDOFF** (Edit tool; check added lines for control characters): a "Plan 21 (window and display capture)" paragraph before plan 19's (branch, spec, plan, what the owner gets, how it works, the checks, final build figures from the real run); check modes; owner step 61 (spec text); "## Live runs of plan 21 (for the controller)": a game or video player in a window with `-Window`, Off and Adaptive, a Video filter on, the sound on; Known limits (the spec's); "Next plans": plan 21 built, plan 22 (game capture) next, plans 20 and the preferred GPU on hold.
- [ ] **Step 3: Full `.\build.bat`**, figures into HANDOFF and the report. **Commit**: "Plan 21 task 4: the live check's window, and HANDOFF".
