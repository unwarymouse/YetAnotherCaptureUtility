# Fixed x3 and x4 Frame Generation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Frame Generation gets `Always x&3` and `Always x&4` after `Always &x2`: the program's own generator (plan 8) shows 3 or 4 frames for each of the game's frames, held to the monitor's refresh rate, on Adaptive's machinery. Before that, `main_window.cpp` (2106 lines), `selftest_scaling.cpp` (1423 lines) and the Adaptive stage section of `selftest_framegen.cpp` (2929 lines) are split into smaller files with no change in behaviour.

**Architecture:** x3 and x4 are Adaptive with one difference: the target. A new core class `MultipliedTarget` (`src/core/adaptive.*`, unit tested) turns the game's real rate (`AdaptiveTimeline::realFps`) into "N times the game's rate as a whole number, held to the monitor's rate", with a step of 0.75 fps before the whole number changes so the frame-time grid stays still. The output stage takes a multiplier with `setGeneration(GenerationKind::Adaptive, target, multiplier)`; at each present it asks `MultipliedTarget` instead of `EffectiveTargetFps` and passes the target and its hold to the stats. The window adds two menu entries, two `FrameGenMode` values (`x3`, `x4` in `yavcu.ini`), the messages, the Gen figure and the notice; the checks get scenarios and lines for them.

**Tech Stack:** C++20, MSVC `/W4`, Qt 6 Widgets, Direct3D 11 (no shader changes), the repo's unit framework (`tests/check.h`), the app's own checks (`--selftest`, `--ui-check`, `--live-check`).

**Spec:** `docs/superpowers/specs/2026-11-16-fixed-x3-x4-design.md`. Every statement in it is binding; read it before starting a task. Choices this plan makes where the design is silent are listed in "Decisions made in this plan" at the end.

## Global Constraints

- Work on branch `plan-9-fixed-x3-x4`; never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20.
- LF line endings (`.gitattributes` has `* text=auto eol=lf`; `.bat` files stay CRLF).
- Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Licence GPL-2.0-or-later. No third-party frame interpolation code.
- Nothing under `obs-studio/` is touched; OBS headers only under `src/engine/`.
- Never start, stop or kill `obs64.exe`.
- Implementers do not run the live or first-run check (they open the capture card; the controller runs them). Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or `dist\bin\64bit\yavcu.ini`.
- The program sends no announcement to a screen reader; messages are status bar text. A caveat the user must know is a one-time message box (posted, waiting while a menu or another box is open); a check's window records the text instead of opening the box.
- Every control has an accessible name that contains its visible label and is reachable from the keyboard. All user-visible text is plain English.
- Do not weaken or remove an existing check or tolerance. Where this plan changes an existing check, the step says why and what stays judged; nothing else may change.
- x3 and x4 make nothing above the screen's rate ("make only what shows", the owner's choice of 2026-11-16). Always x2 stays on AMD's generator. No multiplier above 4.
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A`; `ui` fails now and then on "the frame tap skipped no frame during the check" (run it again, up to four runs, and report every run) and on "the message fits the room the five permanent fields leave" whenever its window opens on the 800x600 primary; `selftest` fails now and then on the frame generation median lag line, on the generator bench's timing lines and on "about 180 frames are handed off in 3 seconds at 60 fps" while other programs load the graphics card (rerun up to three times, report every run). Any other failing line is the implementer's.
- Commit messages end with the attribution line of the implementer's own session's model: `Co-Authored-By: Claude <model> <noreply@anthropic.com>`, where `<model>` is that model's name (for example `Opus 5.5`). In the commit blocks below it is written `Claude <model>`; write your own model's name there.
- Comments in plain full sentences, tabs for indentation, the surrounding code's style. New source files go into `src/CMakeLists.txt` next to their neighbours.

### Commands used in every task (PowerShell, in the repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Expected at the end of every task: no compiler warning; ctest entries `unit`, `selftest`, `ui`, `frc` pass (apart from the known lines above); `engine` fails only on the known line. A failure of the build itself prints `Build failed.`. Reports: `build\app\selftest-report.txt`, `build\app\ui-check-report.txt`.
- Fast unit loop (only the test program):
  ```powershell
  . .\scripts\env.ps1
  & $CMake --build build\app --config RelWithDebInfo --target yavcu_tests
  $env:PATH = "$PWD\dist\bin\64bit;$env:PATH"; .\build\app\tests\RelWithDebInfo\yavcu_tests.exe adaptive
  ```
  The argument is a substring of the test names to run (`adaptive`, `framegen`, `settings`, `status_text`, `frame_stats`); the last line is `N tests, 0 failures` when they pass.
- Counting a report's checks (Git Bash): `grep -c '^\[PASS\]' build/app/selftest-report.txt; grep -c '^\[FAIL\]' build/app/selftest-report.txt` (the same for `ui-check-report.txt`). If the reports mark lines differently, count the way the report's last lines summarise.

---

## File structure

| File | Task | Responsibility |
| --- | --- | --- |
| `src/ui/main_window.cpp` | 1 | What stays: file helpers, the status bar's accessible interface, constructor and destructor, window geometry and display, capture and device choice, `poll`, pictures and messages, sound, fullscreen, zoom, saving, close and key events. |
| `src/ui/main_window_menus.cpp` (new) | 1, 6 | `MainWindow::buildMenus`. Task 6 adds the two entries here. |
| `src/ui/main_window_status.cpp` (new) | 1, 6 | The status bar and the advanced status bar (`buildStatusBar` to `advancedStatusBarVisibleForCheck`). Task 6 changes the Gen figure here. |
| `src/ui/main_window_video.cpp` (new) | 1, 6 | Frame generation (`frameGenerationActive` to `applyAudioDelay`), crop, scaling, sharpness and scale factor (`crop` to `showScalingFailureNotice`). Task 6 changes the frame generation functions here. |
| `src/ui/main_window_screenshots.cpp` (new) | 1 | The screenshot keys and screenshots (`checkScreenshotKeys` to `showScreenshotFailure`, with `WriteJpeg`). |
| `src/ui/main_window_checks.cpp` (new) | 1 | The checks' accessors (`stats` to `captureIntervalNs`). |
| `src/ui/main_window_notices.cpp` (new) | 1, 6 | The one-time notices (`frameGenVsyncNoticeText` to `showOlderNotice`). |
| `src/app/selftest_scaling.cpp` | 2 | The scaling filters on the output stage and `CheckScaling`. |
| `src/app/selftest_scaling_bench.cpp` (new) | 2 | The scaling filters on a still frame on a device of their own (`Bench`, `CheckBench`), entered through `CheckScalingBench()`. |
| `src/app/selftest_scaling.h` | 2 | Adds `CheckScalingBench()` and the shared `selftest::Choice`. |
| `src/app/selftest_adaptive.cpp`, `.h` (new) | 2, 5 | Adaptive on the output stage (moved from `selftest_framegen.cpp`); Task 5 adds the x3 and x4 scenarios. |
| `src/app/selftest_framegen.cpp`, `.h` | 2 | Keeps the generator bench and the repeat bench. |
| `src/core/framegen.*` | 3 | `FrameGenMode::X3`, `X4`; `FrameGenMultiplier`; `UsesOwnGenerator`. |
| `src/core/adaptive.*` | 3 | `MultipliedTarget`, `MultipliedRate`, `kMultiplierStepFps`. |
| `src/core/settings.cpp` | 3 | The file's header comment and the mode warning name `x3` and `x4`. |
| `src/core/status_text.*` | 4 | `MultiplierMessage`, `TargetFrameRateUnusedMessage`, `MultipliedGeneratorText`. |
| `src/core/frame_stats.*` | 4 | `setAdaptiveTarget`; `StatsSnapshot::adaptive_target_fps`, `adaptive_held`. |
| `src/output/output_stage.*` | 5 | The multiplier in `setGeneration`; `MultipliedTarget` at each present. |
| `src/app/ui_check_multipliers.cpp` (new), `ui_check_sections.h`, `ui_check_adaptive.cpp`, `ui_check.cpp` | 6, 7 | The UI check's x3 and x4 section; shared helpers; the live check's x3 and x4. |
| `src/app/main.cpp`, `scripts/run-check.ps1` | 7 | `x3` and `x4` accepted by the live check. |
| `tests/CMakeLists.txt` | 5, 6 | The `selftest` and `ui` time limits. |
| `HANDOFF.md` | 7 | Plan 9 as built. |

---

### Task 1: Split `main_window.cpp` (no change in behaviour)

**Files:**
- Modify: `src/ui/main_window.cpp`
- Create: `src/ui/main_window_menus.cpp`, `src/ui/main_window_status.cpp`, `src/ui/main_window_video.cpp`, `src/ui/main_window_screenshots.cpp`, `src/ui/main_window_checks.cpp`, `src/ui/main_window_notices.cpp`
- Modify: `src/CMakeLists.txt` (line 91: `ui/main_window.h ui/main_window.cpp`)

**Interfaces:**
- Consumes: nothing new.
- Produces: the same `MainWindow` class, its definitions spread over seven files. Task 6 edits `main_window_menus.cpp` (`buildMenus`), `main_window_status.cpp` (`updateAdvancedStatus`), `main_window_video.cpp` (`frameGenerationText`, `updateFrameGeneration`, `applyFrameGenMode`, `applyTargetFps`) and `main_window_notices.cpp`.

This is a move. Function bodies, comments and their order inside each file stay exactly as they are; `main_window.h` does not change.

- [ ] **Step 1: Record the baseline.** Run `.\build.bat` once on the branch as it is. Write down: the unit test count (`N tests, 0 failures` in the build log), the `[PASS]` and `[FAIL]` counts of `build\app\selftest-report.txt` and `build\app\ui-check-report.txt`, and which lines failed. Save a copy of the original file for Step 4: `git show HEAD:src/ui/main_window.cpp > build/main_window.orig.cpp` (Git Bash; `build/` is ignored).

- [ ] **Step 2: Move the functions.** Cut each range below out of `src/ui/main_window.cpp` (the line numbers are those of the file at the start of the task; find each function by its name) into the new file named, in the same order:

  | New file | Functions (from, to, inclusive) | Lines at the start |
  | --- | --- | --- |
  | `main_window_menus.cpp` | `MainWindow::buildMenus` | 322 to 623 |
  | `main_window_status.cpp` | `MainWindow::buildStatusBar` to `MainWindow::advancedStatusBarVisibleForCheck` | 624 to 802 |
  | `main_window_video.cpp` | `MainWindow::frameGenerationActive` to `MainWindow::applyAudioDelay` (with the comment block above `updateFrameGeneration` and above `applyAudioDelay`), then `MainWindow::crop` to `MainWindow::showScalingFailureNotice` | 874 to 1005, 1421 to 1551 |
  | `main_window_screenshots.cpp` | `MainWindow::checkScreenshotKeys` to `MainWindow::showScreenshotFailure`, the file-level `static QString WriteJpeg(...)` included | 1644 to 1864 |
  | `main_window_checks.cpp` | `MainWindow::stats` to `MainWindow::captureIntervalNs` | 1865 to 1941 |
  | `main_window_notices.cpp` | `MainWindow::frameGenVsyncNoticeText` to `MainWindow::showOlderNotice` | 1942 to 2032 |

  Each new file starts with:
  ```cpp
  // SPDX-License-Identifier: GPL-2.0-or-later
  // MainWindow: <one line saying which part, for example "the Video menu's frame generation, crop and scaling">
  // (split out of main_window.cpp in plan 9).
  #include "ui/main_window.h"
  <the Qt, standard and project includes the moved code uses, in the order main_window.cpp lists them>

  using namespace yavcu;
  ```
  The file-level helpers at the top of `main_window.cpp` (`ToConfig`, `SavedFrame`, `MostlyOffScreen`, `ToRect`, `ReadKeyText`, `PreferredScreen`, and the anonymous namespace with `StatusBarAccessible` and `StatusBarFactory`) stay in `main_window.cpp` unless every use of one moved into one new file: then the helper moves with it (still `static` or in an anonymous namespace). No helper is used by two files after the split (checked when this plan was written: all six static helpers are used only by functions that stay); if one turns out to be, stop and report instead of making a shared header. Remove from `main_window.cpp` the includes nothing left in it uses (MSVC does not warn about unused includes; check by reading).

- [ ] **Step 3: Add the files to the build.** In `src/CMakeLists.txt` replace `ui/main_window.h ui/main_window.cpp` with:
  ```cmake
  ui/main_window.h ui/main_window.cpp ui/main_window_menus.cpp ui/main_window_status.cpp ui/main_window_video.cpp
  ui/main_window_screenshots.cpp ui/main_window_checks.cpp ui/main_window_notices.cpp
  ```
  keeping the indentation of the surrounding lines.

- [ ] **Step 4: Prove it is a move.** In Git Bash:
  ```bash
  grep -v '^#include' build/main_window.orig.cpp | sort > build/split-old.txt
  cat src/ui/main_window.cpp src/ui/main_window_*.cpp | grep -v '^#include' | sort > build/split-new.txt
  diff build/split-old.txt build/split-new.txt
  ```
  Expected: the only differences are lines added by the new files' heads (the SPDX line, the `// MainWindow: ...` comment lines, `using namespace yavcu;`) and blank lines. Any other line (a changed or lost line of code) is a mistake: fix it.

- [ ] **Step 5: Build and run everything.** `.\build.bat`. Expected: no compiler warning; the unit test count, the self-test's and the UI check's `[PASS]`/`[FAIL]` counts equal Step 1's (a known flaky line may differ; rerun as the Global Constraints say and report each run). `wc -l src/ui/main_window*.cpp`: `main_window.cpp` about 1000 lines, none of the new files above 400.

- [ ] **Step 6: Commit.**
  ```bash
  git add src/ui/main_window.cpp src/ui/main_window_*.cpp src/CMakeLists.txt
  git commit -m "Split main_window.cpp into seven files by area (no change in behaviour)

  Co-Authored-By: Claude <model> <noreply@anthropic.com>"
  ```

---

### Task 2: Split `selftest_scaling.cpp`; move Adaptive's stage section out of `selftest_framegen.cpp` (no change in behaviour)

**Files:**
- Modify: `src/app/selftest_scaling.cpp`, `src/app/selftest_scaling.h`
- Create: `src/app/selftest_scaling_bench.cpp`
- Modify: `src/app/selftest_framegen.cpp`, `src/app/selftest_framegen.h`
- Create: `src/app/selftest_adaptive.cpp`, `src/app/selftest_adaptive.h`
- Modify: `src/app/selftest.cpp` (its includes), `src/CMakeLists.txt` (lines 82 and 83)

**Interfaces:**
- Consumes: nothing new.
- Produces:
  - `void yavcu::CheckScalingBench();` in `selftest_scaling.h`: the still-frame part of the scaling section, exactly what `CheckScaling` did before its `Line("scaling on the output stage")`.
  - `ScalingChoice yavcu::selftest::Choice(ScalingFilter filter, ScaleMode mode = ScaleMode::Fit, int percent = 100, int sharpness = 0);` in `selftest_scaling.h` (defined in `selftest_scaling.cpp`).
  - `void yavcu::CheckAdaptiveOnStage(OutputStage &stage, Engine &engine, double monitor_hz);` declared in `selftest_adaptive.h` (moved from `selftest_framegen.h`, same comment). Inside `selftest_adaptive.cpp`'s anonymous namespace: `kAdaptiveW`, `kAdaptiveH`, `kGameStep`, `kProbeRow`, `struct AdaptiveFigures`, `AdaptiveFigures Analyse(const OutputStage::AdaptiveRecords &, double refresh_ms)`, `bool RunScenario(OutputStage &, Engine &, const TestPatternMotion &, uint32_t measure_ms, StatsSnapshot *, OutputStage::AdaptiveRecords *)`, `void JudgeScenario(const char *name, const StatsSnapshot &, const AdaptiveFigures &, double monitor_hz, double game_fps, bool sized)`, `void CheckAdaptiveScalingTextures(OutputStage &)`. Task 5 adds to this file.

- [ ] **Step 1: Save the originals.** Git Bash:
  ```bash
  git show HEAD:src/app/selftest_scaling.cpp > build/selftest_scaling.orig.cpp
  git show HEAD:src/app/selftest_framegen.cpp > build/selftest_framegen.orig.cpp
  ```

- [ ] **Step 2: Split the scaling section.**
  - `selftest_scaling_bench.cpp` gets lines 25 to 1222 of `selftest_scaling.cpp` as they are (from `namespace {` after `namespace yavcu {`, through the end of `CheckBench`), except `Choice`, `kEnlarge` and `kShrink`, which stay in `selftest_scaling.cpp`; then, after the anonymous namespace closes, the new entry function, made of the first lines of today's `CheckScaling`:
    ```cpp
    } // namespace

    void CheckScalingBench()
    {
    	Line("scaling: a still frame of the test pattern on a device of its own");
    	Bench bench;
    	std::string error;
    	const bool ready = bench.init(&error);
    	if (!ready)
    		Line("scaling bench: " + error);
    	Check(ready, "the scaling bench's device, picture and chain are built");
    	if (ready)
    		CheckBench(bench);
    }

    } // namespace yavcu
    ```
    Its head: the SPDX line, `#include "app/selftest_scaling.h"`, the includes of lines 3 to 20 that its code uses, `using Microsoft::WRL::ComPtr;`.
  - `selftest_scaling.cpp` keeps `kEnlarge`, `kShrink` and the stage functions (`WaitForFilter` to `CheckFirstUseGap`); `Choice` moves out of the anonymous namespace into `namespace selftest` (its default arguments only in the header), and `CheckScaling` begins with `CheckScalingBench();` in place of the nine lines moved:
    ```cpp
    void CheckScaling(OutputStage &stage)
    {
    	CheckScalingBench();

    	Line("scaling on the output stage");
    	// ... unchanged from here
    ```
  - Constants used by both files (for example `kPatternW`, `kPatternH`, if the stage part uses them): move them into `selftest_scaling.h` inside `namespace yavcu::selftest` as `constexpr`. Constants used by one file go to that file.
  - `selftest_scaling.h` becomes:
    ```cpp
    // SPDX-License-Identifier: GPL-2.0-or-later
    #pragma once
    #include "core/scaling.h"

    namespace yavcu {
    class OutputStage;

    // The scaling section of the self-test (selftest_scaling.cpp). First the filters on a still frame of the test
    // pattern, on a Direct3D 11 device of its own (exact pixels, the old bilinear path, the processor's Lanczos,
    // fallbacks, sharpness, properties of the ports); then each filter on the output stage, enlarging and shrinking
    // (the picture's size, the filter in use, the graphics card's time per present). Leaves the stage with Bilinear,
    // fit, keep-aspect off and a 400x300 back buffer, as CheckCropAndVsync left it.
    void CheckScaling(OutputStage &stage);
    // The first part of CheckScaling: the filters on a still frame on a device of their own (selftest_scaling_bench.cpp).
    void CheckScalingBench();

    namespace selftest {
    // A scaling choice for the self-test's scaling sections (defined in selftest_scaling.cpp).
    ScalingChoice Choice(ScalingFilter filter, ScaleMode mode = ScaleMode::Fit, int percent = 100, int sharpness = 0);
    <the shared constexpr constants, if any>
    } // namespace selftest

    } // namespace yavcu
    ```

- [ ] **Step 3: Move Adaptive's stage section.** From `selftest_framegen.cpp` move into `selftest_adaptive.cpp`: the block from `constexpr uint32_t kAdaptiveW = 1280;` (line 2252) through the end of `CheckAdaptiveScalingTextures` (the line before `} // namespace` at 2582), into an anonymous namespace; and `CheckAdaptiveOnStage` (2831 to 2928) after it. If a function in the moved block uses a helper that stays (for example one of the bench's), or a function that stays uses something moved (for example `CheckRepeatBench` and `kAdaptiveW`), stop and report which, instead of duplicating it. `selftest_adaptive.cpp`'s head:
  ```cpp
  // SPDX-License-Identifier: GPL-2.0-or-later
  // Adaptive frame generation on the output stage (moved out of selftest_framegen.cpp in plan 9; plan 9 adds x3 and x4).
  #include "app/selftest_adaptive.h"
  <the includes of selftest_framegen.cpp lines 3 to 23 that the moved code uses>

  namespace yavcu {
  namespace {

  using namespace selftest;
  ```
  `selftest_adaptive.h`:
  ```cpp
  // SPDX-License-Identifier: GPL-2.0-or-later
  #pragma once

  namespace yavcu {

  class Engine;
  class OutputStage;

  <the comment and declaration of CheckAdaptiveOnStage, moved from selftest_framegen.h as they are>

  } // namespace yavcu
  ```
  Remove that declaration and its comment from `selftest_framegen.h`. In `selftest.cpp` add `#include "app/selftest_adaptive.h"` after `#include "app/selftest_framegen.h"` (line 14), and change the comment above the call at line 890 from `(selftest_framegen.cpp)` to `(selftest_adaptive.cpp)`. Remove from `selftest_framegen.cpp` the includes nothing left in it uses.

- [ ] **Step 4: Add the files to the build.** `src/CMakeLists.txt` lines 82 and 83 become:
  ```cmake
  app/selftest_common.h app/selftest_scaling.h app/selftest_scaling.cpp app/selftest_scaling_bench.cpp
  app/selftest_framegen.h app/selftest_framegen.cpp app/selftest_adaptive.h app/selftest_adaptive.cpp
  ```

- [ ] **Step 5: Prove it is a move.** Git Bash:
  ```bash
  cat build/selftest_scaling.orig.cpp | grep -v '^#include' | sort > build/split-old.txt
  cat src/app/selftest_scaling.cpp src/app/selftest_scaling_bench.cpp | grep -v '^#include' | sort > build/split-new.txt
  diff build/split-old.txt build/split-new.txt
  cat build/selftest_framegen.orig.cpp | grep -v '^#include' | sort > build/split-old2.txt
  cat src/app/selftest_framegen.cpp src/app/selftest_adaptive.cpp | grep -v '^#include' | sort > build/split-new2.txt
  diff build/split-old2.txt build/split-new2.txt
  ```
  Expected differences only: the new files' heads (SPDX, comments, `using ...;`, `namespace yavcu {`, `namespace {`, `} // namespace`, `} // namespace yavcu`), `CheckScalingBench`'s three framing lines (`void CheckScalingBench()`, `{`, `}`) and the call `CheckScalingBench();`, `Choice`'s default arguments moved to the header (its definition line now reads `ScalingChoice Choice(ScalingFilter filter, ScaleMode mode, int percent, int sharpness)`), and blank lines.

- [ ] **Step 6: Build and run everything.** `.\build.bat`. Expected: no compiler warning; the self-test's `[PASS]`/`[FAIL]` counts and its line texts equal Task 1's run (the lines come in the same order: `diff <(grep -o '^\[[A-Z]*\].*' old-report) <(grep -o '^\[[A-Z]*\].*' new-report)` shows only figures that vary from run to run, if you kept a copy of Task 1's report; keep one now: `copy build\app\selftest-report.txt build\task2-selftest.txt`). `wc -l`: `selftest_framegen.cpp` about 2250, `selftest_adaptive.cpp` about 440, `selftest_scaling.cpp` about 220, `selftest_scaling_bench.cpp` about 1220.

- [ ] **Step 7: Commit.**
  ```bash
  git add src/app/selftest_scaling.cpp src/app/selftest_scaling.h src/app/selftest_scaling_bench.cpp src/app/selftest_framegen.cpp src/app/selftest_framegen.h src/app/selftest_adaptive.cpp src/app/selftest_adaptive.h src/app/selftest.cpp src/CMakeLists.txt
  git commit -m "Split the scaling self-test (still frame, output stage) and move Adaptive's stage section into selftest_adaptive.cpp (no change in behaviour)

  Co-Authored-By: Claude <model> <noreply@anthropic.com>"
  ```

---

### Task 3: The x3 and x4 modes, their settings and their target (core, unit tested)

**Files:**
- Modify: `src/core/framegen.h`, `src/core/framegen.cpp`
- Modify: `src/core/adaptive.h`, `src/core/adaptive.cpp`
- Modify: `src/core/settings.cpp` (lines 30 to 32: the header comment; line 258: the warning)
- Test: `tests/test_framegen.cpp`, `tests/test_adaptive.cpp`, `tests/test_settings.cpp`

**Interfaces:**
- Consumes: `KnownRate(double)` and `kMinGeneratingFps` (already in `adaptive.cpp` / `adaptive.h`).
- Produces:
  - `enum class FrameGenMode { Off = 0, Auto = 1, Always = 2, Adaptive = 3, X3 = 4, X4 = 5 };` names `"x3"`, `"x4"`.
  - `int yavcu::FrameGenMultiplier(FrameGenMode mode);` 3, 4, else 0.
  - `bool yavcu::UsesOwnGenerator(FrameGenMode mode);` true for Adaptive, X3, X4.
  - `constexpr double yavcu::kMultiplierStepFps = 0.75;`
  - `struct yavcu::MultipliedRate { double fps = 0.0; bool held = false; };`
  - `class yavcu::MultipliedTarget { public: void reset(); MultipliedRate onRealFps(double real_fps, int multiplier, double monitor_hz); double gameFps() const; };`

- [ ] **Step 1: Write the failing tests.**

  `tests/test_framegen.cpp`: add `using yavcu::FrameGenMultiplier;` and `using yavcu::UsesOwnGenerator;` after the existing `using` lines, and at the end:
  ```cpp
  TEST(framegen_x3_and_x4_mode_names_round_trip)
  {
  	CHECK(std::string(FrameGenModeName(FrameGenMode::X3)) == "x3");
  	CHECK(std::string(FrameGenModeName(FrameGenMode::X4)) == "x4");
  	FrameGenMode parsed = FrameGenMode::Off;
  	CHECK(ParseFrameGenMode("x3", &parsed));
  	CHECK(parsed == FrameGenMode::X3);
  	CHECK(ParseFrameGenMode("X4", &parsed));
  	CHECK(parsed == FrameGenMode::X4);
  	CHECK(!ParseFrameGenMode("x2", &parsed)); // Always x2 is "always"
  	CHECK(!ParseFrameGenMode("x5", &parsed));
  	CHECK(parsed == FrameGenMode::X4); // unchanged
  }

  TEST(framegen_multiplier_of_each_mode)
  {
  	CHECK_EQ(FrameGenMultiplier(FrameGenMode::X3), 3);
  	CHECK_EQ(FrameGenMultiplier(FrameGenMode::X4), 4);
  	for (FrameGenMode m : {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always, FrameGenMode::Adaptive})
  		CHECK_EQ(FrameGenMultiplier(m), 0);
  }

  TEST(framegen_own_generator_modes_are_adaptive_x3_and_x4)
  {
  	CHECK(UsesOwnGenerator(FrameGenMode::Adaptive));
  	CHECK(UsesOwnGenerator(FrameGenMode::X3));
  	CHECK(UsesOwnGenerator(FrameGenMode::X4));
  	CHECK(!UsesOwnGenerator(FrameGenMode::Off));
  	CHECK(!UsesOwnGenerator(FrameGenMode::Auto));
  	CHECK(!UsesOwnGenerator(FrameGenMode::Always)); // x2 is AMD's
  }

  TEST(framegen_x3_and_x4_are_active_whatever_the_rates)
  {
  	CHECK(FrameGenActive(FrameGenMode::X3, 30.0, 60.0));
  	CHECK(FrameGenActive(FrameGenMode::X4, 60.0, 60.0));
  	CHECK(FrameGenActive(FrameGenMode::X3, 0.0, 0.0)); // the target follows the game's rate once it is known
  }
  ```

  `tests/test_adaptive.cpp`, after `adaptive_effective_target_is_held_to_the_monitor_rate`:
  ```cpp
  TEST(adaptive_multiplied_target_is_n_times_the_game_rate_held_to_the_monitor)
  {
  	struct Case {
  		double real;
  		int multiplier;
  		double hz;
  		double fps;
  		bool held;
  	};
  	const Case cases[] = {
  		{20.0, 3, 60.0, 60.0, false},   // 3 x 20 is the monitor's rate: shown, not held
  		{30.0, 3, 60.0, 60.0, true},    // 90 held to 60
  		{20.0, 4, 60.0, 60.0, true},    // 80 held to 60
  		{15.0, 4, 60.0, 60.0, false},
  		{15.0, 3, 60.0, 45.0, false},   // below the monitor's rate: a grid of 45
  		{20.0, 3, 59.94, 59.94, false}, // 60 against 59.94 is within 0.5 %: not held
  		{14.985, 3, 60.0, 45.0, false}, // the game's rate as a whole number
  		{30.0, 4, 144.0, 120.0, false},
  		{30.0, 3, 41.7, 41.7, true},    // the owner's 42 Hz panel
  		{20.0, 3, 0.0, 60.0, false},    // no known monitor rate: as it is
  	};
  	for (const Case &c : cases) {
  		MultipliedTarget target;
  		const MultipliedRate rate = target.onRealFps(c.real, c.multiplier, c.hz);
  		CHECK_NEAR(rate.fps, c.fps, 1e-9);
  		CHECK_EQ(rate.held, c.held);
  	}
  }

  TEST(adaptive_multiplied_target_keeps_the_game_rate_through_jitter)
  {
  	MultipliedTarget target;
  	CHECK_NEAR(target.onRealFps(20.0, 3, 144.0).fps, 60.0, 1e-9);
  	CHECK_NEAR(target.onRealFps(20.6, 3, 144.0).fps, 60.0, 1e-9); // 0.6 away: the rate in use stays 20
  	CHECK_NEAR(target.onRealFps(19.3, 3, 144.0).fps, 60.0, 1e-9);
  	CHECK_EQ(target.gameFps(), 20.0);
  	CHECK_NEAR(target.onRealFps(19.2, 3, 144.0).fps, 57.0, 1e-9); // 0.8 away: 19
  	CHECK_EQ(target.gameFps(), 19.0);
  	CHECK_NEAR(target.onRealFps(24.0, 4, 144.0).fps, 96.0, 1e-9); // a changed rate, or multiplier, is followed at once
  	target.reset();
  	CHECK_EQ(target.gameFps(), 0.0);
  }

  TEST(adaptive_multiplied_target_below_10_fps_or_unknown_is_the_monitor_rate)
  {
  	MultipliedTarget target;
  	CHECK_NEAR(target.onRealFps(0.0, 3, 60.0).fps, 60.0, 1e-9); // the real rate is not known yet
  	CHECK(!target.onRealFps(0.0, 3, 60.0).held);
  	CHECK_NEAR(target.onRealFps(8.0, 4, 60.0).fps, 60.0, 1e-9); // below 10 Adaptive's rule stays: no frame is made
  	CHECK(!GeneratesFrames(8.0));
  	CHECK_NEAR(target.onRealFps(std::numeric_limits<double>::quiet_NaN(), 3, 60.0).fps, 60.0, 1e-9);
  	CHECK_EQ(MultipliedTarget().onRealFps(0.0, 3, 0.0).fps, 0.0);           // nothing known
  	CHECK_NEAR(MultipliedTarget().onRealFps(20.0, 2, 60.0).fps, 60.0, 1e-9); // not 3 or 4: the monitor's rate
  }
  ```

  `tests/test_settings.cpp`:
  - In `settings_framegen_adaptive_round_trips` (line 610), the expected header text becomes the new one (the comment changed because it must name x3 and x4; the test still judges that the header comment is written):
    ```cpp
    	CHECK(text.contains("; [framegen] mode: off, auto, always (x2 frame generation), x3 or x4 (3 or 4 times the game's rate, "
    			    "at most the monitor's refresh rate) or adaptive (to the target frame rate). target_fps (adaptive only): 0 "
    			    "(the monitor's refresh rate) or 30 to 240."));
    ```
  - Rename `settings_bad_framegen_mode_warning_names_the_four_modes` to `settings_bad_framegen_mode_warning_names_the_six_modes`, and its last line becomes:
    ```cpp
    	CHECK(!warnings.isEmpty() && warnings.first().contains("expected off, auto, always, adaptive, x3 or x4"));
    ```
  - Add:
    ```cpp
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
    ```

- [ ] **Step 2: Run them to see them fail.** The fast unit loop with `framegen`. Expected: the build fails (`X3`, `FrameGenMultiplier`, `MultipliedTarget` not declared).

- [ ] **Step 3: Implement the modes.** `src/core/framegen.h`:
  ```cpp
  enum class FrameGenMode { Off = 0, Auto = 1, Always = 2, Adaptive = 3, X3 = 4, X4 = 5 };

  // What frame generation the output stage runs (output/output_stage.h): none, AMD's x2 (Auto and Always x2), or the
  // program's own generator (Adaptive, x3 and x4: Adaptive's machinery, to a target frame rate or to 3 or 4 times the
  // game's rate).
  enum class GenerationKind { Off = 0, AmdX2 = 1, Adaptive = 2 };

  // "off", "auto", "always", "adaptive", "x3", "x4".
  const char *FrameGenModeName(FrameGenMode mode);
  // Case-insensitive. False, with *mode unchanged, for any other text.
  bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode);
  // The fixed multiplier of a mode (plan 9): 3 for X3, 4 for X4, 0 for every other mode (Always x2 is AMD's generator).
  int FrameGenMultiplier(FrameGenMode mode);
  // Whether a mode runs on the program's own generator (GenerationKind::Adaptive): Adaptive, X3 and X4.
  bool UsesOwnGenerator(FrameGenMode mode);
  ```
  and in the comment of `FrameGenActive`: `Always, Adaptive, x3 and x4: always, ...`. `src/core/framegen.cpp`: in `FrameGenModeName` add
  ```cpp
  	case FrameGenMode::X3:
  		return "x3";
  	case FrameGenMode::X4:
  		return "x4";
  ```
  in `ParseFrameGenMode`'s list add `FrameGenMode::X3, FrameGenMode::X4`; in `FrameGenActive` add `case FrameGenMode::X3:` and `case FrameGenMode::X4:` to the `Always`/`Adaptive` cases; and add:
  ```cpp
  int FrameGenMultiplier(FrameGenMode mode)
  {
  	return mode == FrameGenMode::X3 ? 3 : mode == FrameGenMode::X4 ? 4 : 0;
  }

  bool UsesOwnGenerator(FrameGenMode mode)
  {
  	return mode == FrameGenMode::Adaptive || FrameGenMultiplier(mode) > 0;
  }
  ```

- [ ] **Step 4: Implement the target.** `src/core/adaptive.h`, after `EffectiveTargetFps`:
  ```cpp
  // ---- Fixed multipliers (plan 9) ------------------------------------------------------------------------------------

  // x3 and x4 run on Adaptive's machinery with one difference: the target is `multiplier` times the game's real rate, held to
  // the monitor's rate (nothing the screen cannot show is made: the owner's choice of 2026-11-16). The game's rate is used as
  // a whole number that changes only when the real rate is kMultiplierStepFps or more away from it: TargetFrameTimes starts a
  // new grid at every changed rate, and the real rate jitters by a fraction of a frame (20.0, 19.9, 20.1 for a 20 fps game).
  // While that whole number is below kMinGeneratingFps (no frame is made then; also before the real rate is known), and for a
  // multiplier other than 3 or 4, the target is the monitor's rate, as Adaptive's default target, so that rule stays as it is.
  constexpr double kMultiplierStepFps = 0.75;

  struct MultipliedRate {
  	double fps = 0.0;  // the rate frames are made for (what TargetFrameTimes is given); 0 when nothing is known
  	bool held = false; // multiplier times the game's rate is above the monitor's rate by more than 0.5 %: held to it
  };

  class MultipliedTarget {
  public:
  	void reset();
  	// At every frame time of x3 or x4: the game's real rate (AdaptiveTimeline::realFps), the multiplier and the monitor's
  	// (panel's) rate, 0 when not known. A monitor rate that is not known leaves the product as it is.
  	MultipliedRate onRealFps(double real_fps, int multiplier, double monitor_hz);
  	double gameFps() const { return game_fps_; } // the whole-number rate in use; 0 before the first

  private:
  	double game_fps_ = 0.0;
  };
  ```
  `src/core/adaptive.cpp`, after `EffectiveTargetFps`:
  ```cpp
  void MultipliedTarget::reset()
  {
  	*this = MultipliedTarget();
  }

  MultipliedRate MultipliedTarget::onRealFps(double real_fps, int multiplier, double monitor_hz)
  {
  	const double real = std::isfinite(real_fps) && real_fps > 0.0 ? real_fps : 0.0;
  	if (game_fps_ == 0.0 || std::fabs(real - game_fps_) >= kMultiplierStepFps)
  		game_fps_ = std::round(real);
  	const bool monitor_known = KnownRate(monitor_hz);
  	MultipliedRate rate;
  	if ((multiplier != 3 && multiplier != 4) || game_fps_ < kMinGeneratingFps) {
  		rate.fps = monitor_known ? monitor_hz : 0.0;
  		return rate;
  	}
  	const double wanted = (double)multiplier * game_fps_;
  	if (!monitor_known) {
  		rate.fps = wanted;
  		return rate;
  	}
  	rate.held = wanted > monitor_hz * 1.005;
  	rate.fps = std::min(wanted, monitor_hz);
  	return rate;
  }
  ```

- [ ] **Step 5: The settings texts.** `src/core/settings.cpp` lines 30 to 32 become:
  ```cpp
  				     "; [framegen] mode: off, auto, always (x2 frame generation), x3 or x4 (3 or 4 times the game's rate, at "
  				     "most the monitor's refresh rate) or adaptive (to the target frame rate). target_fps (adaptive only): 0 "
  				     "(the monitor's refresh rate) or 30 to 240. vsync_notice_shown, adaptive_notice_shown: true or false.\n"
  ```
  and line 258:
  ```cpp
  		warnings->append(QStringLiteral("framegen.mode=%1: expected off, auto, always, adaptive, x3 or x4; the default is used").arg(mode_text));
  ```

- [ ] **Step 6: Run the tests.** The fast unit loop with `framegen`, then `adaptive`, then `settings`. Expected: `N tests, 0 failures` each. Then the whole unit program (no argument): 0 failures.

- [ ] **Step 7: Build and run everything.** `.\build.bat`. Expected as in the Commands section. (The window does not offer x3 or x4 yet; a `yavcu.ini` with `mode=x3` would run the program's own generator as Adaptive at the target: Task 6 completes that. Nothing in the checks writes such a file.)

- [ ] **Step 8: Commit.**
  ```bash
  git add src/core/framegen.h src/core/framegen.cpp src/core/adaptive.h src/core/adaptive.cpp src/core/settings.cpp tests/test_framegen.cpp tests/test_adaptive.cpp tests/test_settings.cpp
  git commit -m "x3 and x4 modes, their yavcu.ini names, and their target: N times the game's rate held to the monitor's

  Co-Authored-By: Claude <model> <noreply@anthropic.com>"
  ```

---

### Task 4: The texts and the stats figures of x3 and x4 (core, unit tested)

**Files:**
- Modify: `src/core/status_text.h`, `src/core/status_text.cpp`
- Modify: `src/core/frame_stats.h`, `src/core/frame_stats.cpp`
- Test: `tests/test_status_text.cpp`, `tests/test_frame_stats.cpp`

**Interfaces:**
- Consumes: `Format`, `Measurable`, `Whole`, `Tenths` (status_text.cpp's own helpers).
- Produces:
  - `std::string yavcu::MultiplierMessage(int multiplier);` → `"Frame generation always x3"`.
  - `std::string yavcu::TargetFrameRateUnusedMessage();` → `"The target frame rate is used with Adaptive; x3 and x4 follow the game's rate."`
  - `std::string yavcu::MultipliedGeneratorText(double real_fps, int multiplier, double shown_fps, bool held, double generator_ms, uint64_t timed);`
  - `void FrameStats::setAdaptiveTarget(double target_fps, bool held);`, `StatsSnapshot::adaptive_target_fps` (double), `StatsSnapshot::adaptive_held` (bool), both cleared by `restartAdaptive()`.

- [ ] **Step 1: Write the failing tests.** `tests/test_status_text.cpp`, after `status_text_adaptive_generator_figure`:
  ```cpp
  TEST(status_text_multiplier_messages)
  {
  	CHECK(yavcu::MultiplierMessage(3) == "Frame generation always x3");
  	CHECK(yavcu::MultiplierMessage(4) == "Frame generation always x4");
  	CHECK(yavcu::TargetFrameRateUnusedMessage() == "The target frame rate is used with Adaptive; x3 and x4 follow the game's rate.");
  }

  TEST(status_text_multiplied_generator_figure)
  {
  	const double nan = std::numeric_limits<double>::quiet_NaN();
  	CHECK(yavcu::MultipliedGeneratorText(20.0, 3, 60.0, false, 2.1, 5) == "Gen 20 x3 to 60 fps 2.1 ms");
  	CHECK(yavcu::MultipliedGeneratorText(30.0, 3, 60.0, true, 2.1, 5) == "Gen 30 x3, held to 60 fps 2.1 ms");
  	CHECK(yavcu::MultipliedGeneratorText(15.0, 4, 59.94, false, 1.25, 1) == "Gen 15 x4 to 60 fps 1.3 ms");
  	CHECK(yavcu::MultipliedGeneratorText(15.0, 3, 45.0, false, 0.8, 0) == "Gen 15 x3 to 45 fps --"); // not measured yet
  	CHECK(yavcu::MultipliedGeneratorText(0.0, 3, 60.0, false, 1.0, 3) == "Gen --");                   // no real rate yet
  	CHECK(yavcu::MultipliedGeneratorText(30.0, 4, nan, true, nan, 3) == "Gen 30 x4, held to -- fps --");
  }
  ```
  `tests/test_frame_stats.cpp`, after `frame_stats_adaptive_figures_and_generator_time_restart_with_adaptive`:
  ```cpp
  TEST(frame_stats_adaptive_target_and_hold_restart_with_adaptive)
  {
  	FrameStats stats;
  	StatsSnapshot s = stats.snapshot(1'000'000'000ull);
  	CHECK_EQ(s.adaptive_target_fps, 0.0);
  	CHECK(!s.adaptive_held);
  	stats.setAdaptiveTarget(60.0, true);
  	s = stats.snapshot(1'000'000'000ull);
  	CHECK_NEAR(s.adaptive_target_fps, 60.0, 1e-9);
  	CHECK(s.adaptive_held);
  	stats.restartAdaptive();
  	s = stats.snapshot(1'000'000'000ull);
  	CHECK_EQ(s.adaptive_target_fps, 0.0);
  	CHECK(!s.adaptive_held);
  }
  ```

- [ ] **Step 2: Run them to see them fail.** Fast unit loop with `status_text`. Expected: the build fails (the functions are not declared).

- [ ] **Step 3: Implement the texts.** `src/core/status_text.h`, after `AdaptiveGeneratorText`:
  ```cpp
  // Status bar messages of Always x3 and Always x4 (plan 9): "Frame generation always x3".
  std::string MultiplierMessage(int multiplier);
  // The message when Target Frame Rate... is used while x3 or x4 runs (the value is kept for Adaptive).
  std::string TargetFrameRateUnusedMessage();
  // The Gen figure while x3 or x4 runs: "Gen 20 x3 to 60 fps 2.1 ms", or "Gen 30 x3, held to 60 fps 2.1 ms" while 3 times the
  // game's rate is above the monitor's rate: the game's real rate, the multiplier, the rate shown (whole numbers) and the
  // generator's time as in AdaptiveGeneratorText ("--" before its first measurement or for a time or rate that is no figure);
  // "Gen --" while the real rate is not known.
  std::string MultipliedGeneratorText(double real_fps, int multiplier, double shown_fps, bool held, double generator_ms,
  				    uint64_t timed);
  ```
  `src/core/status_text.cpp`, at the end of the namespace:
  ```cpp
  std::string MultiplierMessage(int multiplier)
  {
  	return Format("Frame generation always x%d", multiplier);
  }

  std::string TargetFrameRateUnusedMessage()
  {
  	return "The target frame rate is used with Adaptive; x3 and x4 follow the game's rate.";
  }

  std::string MultipliedGeneratorText(double real_fps, int multiplier, double shown_fps, bool held, double generator_ms,
  				    uint64_t timed)
  {
  	if (!Measurable(real_fps) || real_fps <= 0.0)
  		return "Gen --";
  	const std::string shown = Measurable(shown_fps) ? Whole(shown_fps) : std::string("--");
  	const std::string time = timed > 0 && Measurable(generator_ms) ? Tenths(generator_ms) + " ms" : std::string("--");
  	return "Gen " + Whole(real_fps) + Format(" x%d", multiplier) + (held ? ", held to " : " to ") + shown + " fps " + time;
  }
  ```
  (If `Format` is a template declared in an anonymous namespace above, these definitions after it can use it; check that `Whole(59.94)` gives `"60"`, as the Adaptive test at line 217 shows.)

- [ ] **Step 4: Implement the figures.** `src/core/frame_stats.h`: in `StatsSnapshot`, after `adaptive_new_frames`, add
  ```cpp
  	// x3 and x4 (plan 9): the rate frames are made for and whether it is held to the monitor's rate (MultipliedTarget), as
  	// the output thread last passed them; with Adaptive the target in use and false. 0 and false after restartAdaptive().
  	double adaptive_target_fps = 0.0;
  	bool adaptive_held = false;
  ```
  in `FrameStats`, after `setAdaptiveFigures`:
  ```cpp
  	void setAdaptiveTarget(double target_fps, bool held);
  ```
  and the members `double adaptive_target_fps_ = 0.0;` and `bool adaptive_held_ = false;` beside `adaptive_hitches_`. `src/core/frame_stats.cpp`:
  ```cpp
  void FrameStats::setAdaptiveTarget(double target_fps, bool held)
  {
  	adaptive_target_fps_ = target_fps;
  	adaptive_held_ = held;
  }
  ```
  in `restartAdaptive()` add `adaptive_target_fps_ = 0.0;` and `adaptive_held_ = false;`; in `snapshot()` after `s.adaptive_hitches = adaptive_hitches_;` add `s.adaptive_target_fps = adaptive_target_fps_;` and `s.adaptive_held = adaptive_held_;`.

- [ ] **Step 5: Run the tests.** Fast unit loop with `status_text`, then `frame_stats`, then everything. Expected: 0 failures.

- [ ] **Step 6: Build and run everything.** `.\build.bat`. Expected as in the Commands section.

- [ ] **Step 7: Commit.**
  ```bash
  git add src/core/status_text.h src/core/status_text.cpp src/core/frame_stats.h src/core/frame_stats.cpp tests/test_status_text.cpp tests/test_frame_stats.cpp
  git commit -m "x3 and x4 texts (messages, Gen figure) and the stats' target and hold

  Co-Authored-By: Claude <model> <noreply@anthropic.com>"
  ```

---

### Task 5: The output stage runs x3 and x4; the self-test's scenarios

**Files:**
- Modify: `src/output/output_stage.h` (line 71, `setGeneration`; members near lines 262 and 278)
- Modify: `src/output/output_stage.cpp` (`setGeneration` at 193, `updateGenerationState` at about 992, `adaptivePresent` at about 1106)
- Modify: `src/app/selftest_adaptive.cpp`, `src/app/selftest_adaptive.h`
- Modify: `src/app/selftest.cpp` (the time line at about 1005), `tests/CMakeLists.txt` (line 38), `scripts/run-check.ps1` (lines 140 to 146)

**Interfaces:**
- Consumes: `MultipliedTarget`, `MultipliedRate` (Task 3); `FrameStats::setAdaptiveTarget`, `StatsSnapshot::adaptive_target_fps`, `adaptive_held` (Task 4); in `selftest_adaptive.cpp` the moved `RunScenario`, `Analyse`, `JudgeScenario`, `kGameStep` (Task 2).
- Produces: `void OutputStage::setGeneration(GenerationKind kind, int target_fps, int multiplier = 0);` (Task 6 calls it with 3 or 4).

- [ ] **Step 1: The stage.** `src/output/output_stage.h`: replace the declaration and add to its comment:
  ```cpp
  	// ... Called again with Adaptive while Adaptive is on, it changes only the target. multiplier (plan 9): 0 for Adaptive's
  	// target_fps; 3 or 4 for x3 and x4, whose target is that many times the game's real rate, held to the monitor's rate
  	// (core/adaptive.h, MultipliedTarget), target_fps unused; ignored for other kinds.
  	void setGeneration(GenerationKind kind, int target_fps, int multiplier = 0);
  ```
  Beside `std::atomic<int> adaptive_target_fps_{0};` add `std::atomic<int> adaptive_multiplier_{0}; // 0, 3 or 4`; beside `TargetFrameTimes frame_times_;` add `MultipliedTarget multiplied_; // x3 and x4: the target from the game's rate (output thread)`.

  `src/output/output_stage.cpp`, `setGeneration`:
  ```cpp
  void OutputStage::setGeneration(GenerationKind kind, int target_fps, int multiplier)
  {
  	adaptive_target_fps_ = target_fps;
  	adaptive_multiplier_ = kind == GenerationKind::Adaptive ? multiplier : 0;
  	fg_kind_ = (int)kind;
  	++fg_request_;
  	SetEvent(static_cast<HANDLE>(wake_));
  }
  ```
  In `updateGenerationState`, after `frame_times_.reset();` add `multiplied_.reset();`. In `adaptivePresent`, replace
  ```cpp
  	const double fps = EffectiveTargetFps(adaptive_target_fps_, monitor_hz);
  ```
  with
  ```cpp
  	// x3 and x4 (plan 9): the target is the multiplier times the game's real rate, held to the panel's rate; Adaptive: its
  	// target. The rest of the path is the same.
  	const int multiplier = adaptive_multiplier_;
  	MultipliedRate target{EffectiveTargetFps(adaptive_target_fps_, monitor_hz), false};
  	if (multiplier)
  		target = multiplied_.onRealFps(timeline_.realFps(), multiplier, monitor_hz);
  	const double fps = target.fps;
  ```
  and in the stats block, after `stats_.setAdaptiveFigures(...);`, add `stats_.setAdaptiveTarget(fps, target.held);`. The comment above `applyGenerationRequest`'s early return ("Only the target changed") now reads "Only the target or the multiplier changed: the next present uses it." Nothing else in the stage changes: x3 and x4 are `GenerationKind::Adaptive`.

- [ ] **Step 2: The self-test scenarios.** In `src/app/selftest_adaptive.cpp`, inside the anonymous namespace after `JudgeScenario`, add:
  ```cpp
  // x3 and x4 (plan 9) on Adaptive's machinery: the target is the multiplier times the game's rate, held to the monitor's rate.
  // Each scenario's target, hold and rate shown are judged against what the multiplier calls for at this monitor's rate; where
  // the target is the monitor's rate the scenario is judged as Adaptive's are (JudgeScenario: one frame per refresh, the frame
  // times the refreshes' own, the bar where its frames and moment put it, the steps). Below the monitor's rate the frame times
  // lie on the target's own grid, which JudgeScenario's refresh lines do not describe: there frames made is judged, the rest
  // printed. Called while Adaptive runs; leaves Adaptive at the monitor's rate (no multiplier).
  void CheckMultipliers(OutputStage &stage, Engine &engine, double monitor_hz)
  {
  	Line("x3 and x4 frame generation on the output stage: the test pattern at 60 fps and 1280x720 carrying a slower game");
  	const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
  	struct Scenario {
  		int multiplier;
  		uint32_t repeats; // each game frame this many times in the 60 fps pattern
  		double game_fps;
  		const char *name;
  	};
  	const Scenario scenarios[] = {
  		{3, 3, 20.0, "x3, a 20 fps game in the 60 fps pattern"},
  		{4, 3, 20.0, "x4, a 20 fps game in the 60 fps pattern"},
  		{4, 4, 15.0, "x4, a 15 fps game in the 60 fps pattern"},
  		{3, 4, 15.0, "x3, a 15 fps game in the 60 fps pattern"},
  	};
  	for (const Scenario &c : scenarios) {
  		stage.setGeneration(GenerationKind::Adaptive, 0, c.multiplier);
  		TestPatternMotion motion;
  		motion.step = kGameStep;
  		motion.repeats = {c.repeats};
  		StatsSnapshot s;
  		OutputStage::AdaptiveRecords records;
  		const bool sized = RunScenario(stage, engine, motion, 2500, &s, &records);
  		const AdaptiveFigures a = Analyse(records, refresh_ms);
  		const double wanted = c.multiplier * c.game_fps;
  		const bool held = monitor_hz > 0.0 && wanted > monitor_hz * 1.005;
  		const double expected = monitor_hz > 0.0 ? std::min(wanted, monitor_hz) : wanted;
  		const bool at_monitor_rate = monitor_hz > 0.0 && expected >= monitor_hz * 0.995;
  		char line[600];
  		std::snprintf(line, sizeof(line), "%s: real %.1f fps, the stage's target %.2f fps (held %s), shown %.1f fps, D %.1f ms; "
  			      "%d times %.0f is %.0f, the monitor %.2f Hz: expected %.2f fps, held %s; %llu presents, %llu made",
  			      c.name, s.adaptive_real_fps, s.adaptive_target_fps, s.adaptive_held ? "yes" : "no", s.adaptive_shown_fps,
  			      s.adaptive_delay_ms, c.multiplier, c.game_fps, wanted, monitor_hz, expected, held ? "yes" : "no",
  			      (unsigned long long)a.presents, (unsigned long long)a.made);
  		Line(line);
  		std::snprintf(line, sizeof(line), "%s: the target is %.2f fps, %d times the game's rate%s, and the stage reports the hold "
  			      "as %s", c.name, expected, c.multiplier, held ? " held to the monitor's rate" : "", held ? "held" : "not held");
  		Check(sized && std::fabs(s.adaptive_target_fps - expected) <= 0.01 && s.adaptive_held == held, line);
  		std::snprintf(line, sizeof(line), "%s: the rate shown is %.0f fps (within 1)", c.name, expected);
  		Check(sized && std::fabs(s.adaptive_shown_fps - expected) <= 1.0, line);
  		if (at_monitor_rate) {
  			JudgeScenario(c.name, s, a, monitor_hz, c.game_fps, sized);
  		} else {
  			std::snprintf(line, sizeof(line), "%s: frames are made between the game's frames", c.name);
  			Check(sized && a.made > 0, line);
  			std::snprintf(line, sizeof(line), "%s: below the monitor's rate the frame times lie on the target's grid; the bar's "
  				      "largest distance from its place %.2f pixel over %llu presents (printed, not judged)", c.name, a.worst,
  				      (unsigned long long)a.checked);
  			Line(line);
  		}
  	}
  	stage.setGeneration(GenerationKind::Adaptive, 0);
  }
  ```
  (Add `#include <algorithm>` and `<cmath>` if the file does not have them.) In `CheckAdaptiveOnStage`, call it right after `JudgeScenario("a 20 fps game after the source was opened again ...", ...)` and before `CheckAdaptiveScalingTextures(stage);`:
  ```cpp
  		CheckMultipliers(stage, engine, monitor_hz);
  ```
  In `selftest_adaptive.h`, append to `CheckAdaptiveOnStage`'s comment: `Then x3 and x4 (plan 9): a 20 fps game at x3 (60, not held) and at x4 (held to 60), a 15 fps game at x4 (60, not held) and at x3 (45 below a 60 Hz monitor's rate): the target, the hold and the rate shown; at the monitor's rate also Adaptive's judged lines.`

- [ ] **Step 3: The self-test's time limit.** The four scenarios add about 22 s (2.5 s to settle and 2.5 s measured each) to about 115 s. `tests/CMakeLists.txt` line 37 and 38 become:
  ```cmake
  # 180 s: plan 9's x3 and x4 scenarios made the self-test take about 140 s (it prints its time); plan 8's had made it 100 to 115 s.
  set_tests_properties(selftest PROPERTIES TIMEOUT 180)
  ```
  `src/app/selftest.cpp` at about line 1005:
  ```cpp
  	// The run time (printed, not judged): ctest and run-check.ps1 allow the self-test 180 s; above 150 s it is told here.
  	const double took_s = (double)(GetTickCount64() - started_ms) / 1000.0;
  	std::snprintf(line, sizeof(line), "the self-test took %.1f s%s", took_s,
  		      took_s > 150.0 ? ", more than 150 s (the time limits are 180 s)" : "");
  ```
  `scripts/run-check.ps1`: `'selftest' { ... $duration = 180 }`, and the comment above says `the self-test 180 (it takes about 140 with plan 9's x3 and x4 scenarios; the same as ctest's limit)`.

- [ ] **Step 4: Build and run everything.** `.\build.bat`. Expected as in the Commands section, and in the self-test report the new section: the four `x3, ...`/`x4, ...` figure lines, and these lines passing: the target and hold of each scenario; the rate shown (60, 60, 60, 45 on a 60 Hz screen); for the three at 60 every JudgeScenario line (real rate within 1, one frame per refresh, the screen interval counts equal, the frame times the refreshes' own, woken at most 4 ms late, frames made, the bar within 1 pixel, the steps within 1 pixel); for x3 at 15 fps frames made. Paste every line of the section into your report, and the self-test's time. **If a judged line fails: stop and report its figures; do not change a limit or a rule of the timeline.**

- [ ] **Step 5: Commit.**
  ```bash
  git add src/output/output_stage.h src/output/output_stage.cpp src/app/selftest_adaptive.cpp src/app/selftest_adaptive.h src/app/selftest.cpp tests/CMakeLists.txt scripts/run-check.ps1
  git commit -m "Output stage runs x3 and x4 on Adaptive's path (target N times the game's rate, held to the panel); self-test scenarios

  Co-Authored-By: Claude <model> <noreply@anthropic.com>"
  ```

---

### Task 6: The window: two menu entries, messages, notice, Gen figure; the UI check

**Files:**
- Modify: `src/ui/main_window.h` (beside `requested_target_` at line 187)
- Modify: `src/ui/main_window_menus.cpp` (`buildMenus`, the Frame Generation submenu)
- Modify: `src/ui/main_window_video.cpp` (`frameGenerationText`, `updateFrameGeneration`, `applyFrameGenMode`, `applyTargetFps`)
- Modify: `src/ui/main_window_status.cpp` (`updateAdvancedStatus`)
- Create: `src/app/ui_check_multipliers.cpp`
- Modify: `src/app/ui_check_sections.h`, `src/app/ui_check_adaptive.cpp`, `src/app/ui_check.cpp` (the section calls at about 591 and 626), `src/CMakeLists.txt` (line 87), `tests/CMakeLists.txt` (lines 42 and 43)

**Interfaces:**
- Consumes: `FrameGenMode::X3`, `X4`, `FrameGenMultiplier`, `UsesOwnGenerator` (Task 3); `MultiplierMessage`, `TargetFrameRateUnusedMessage`, `MultipliedGeneratorText`, `StatsSnapshot::adaptive_held`, `adaptive_target_fps` (Task 4); `OutputStage::setGeneration(kind, target, multiplier)` (Task 5).
- Produces: the entries `frameGen4` (`Always x&3`) and `frameGen5` (`Always x&4`); the field texts `Frame gen: x3`, `Frame gen: x4`; in `ui_check_sections.h`: `void CheckMultipliers(MainWindow &window);`, `void CheckMultipliersRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);`, and the shared helpers `int NoticesWith(const MainWindow &window, int from, const QString &text);`, `QString GenFigure(const MainWindow &window);`, `int AudioFigureMs(const MainWindow &window);`.

- [ ] **Step 1: The UI check first (it fails until the window has the entries).**

  Shared helpers: in `src/app/ui_check_adaptive.cpp` take `NoticesWith`, `AudioFigureMs` and `GenFigure` out of the anonymous namespace (they stay defined there, below it, in `namespace uicheck`), and declare them in `ui_check_sections.h` after `WithoutAmpersand`:
  ```cpp
  // Helpers of the frame generation sections (ui_check_adaptive.cpp): the notices recorded from position `from` on that contain
  // `text`; the advanced status bar's sixth text, the Gen figure (empty while the bar is off); its seventh, the Audio figure,
  // as a number of ms (INT_MIN when it is not that text).
  int NoticesWith(const MainWindow &window, int from, const QString &text);
  QString GenFigure(const MainWindow &window);
  int AudioFigureMs(const MainWindow &window);
  ```
  and after `CheckAdaptiveRestored`:
  ```cpp
  // Video > Frame Generation > Always x3 and Always x4 on the test pattern (plan 9): their place after Always x2, texts, access
  // keys and ticks; their messages and settings; no notice once Adaptive's was shown; x3 running on the 30 fps pattern (the
  // field, the Gen figure with its multiplier and hold, the stats' target, the Audio figure following D); x4 while x3 runs
  // (the generator keeps running); Target Frame Rate... while x4 runs (saved, its message says it is not used); the settings'
  // round trip. Runs after CheckAdaptive (whose notice flag it expects set). Leaves frame generation off, the monitor's rate as
  // the target and the advanced bar off.
  void CheckMultipliers(MainWindow &window);
  // Test-pattern mode, after the check's window closed: windows started with x3 and with x4 tick their entry and show no
  // notice; in a window whose notice flag is clear, the first of Always x4, Always x3 and Adaptive records the notice and the
  // others do not.
  void CheckMultipliersRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);
  ```

  Update `CheckAdaptive` (`ui_check_adaptive.cpp`, lines 82 to 99) for the submenu's new entries; what it judges stays (the entries and their order, the separator before Target Frame Rate..., unique access keys):
  ```cpp
  	// The submenu: Off, Auto, Always x2, Always x3, Always x4 (plan 9), Adaptive, a separator, Target Frame Rate...
  	...
  	const QStringList expected = {QStringLiteral("&Off"), QStringLiteral("&Auto (x2 when the capture is at most half the monitor rate)"),
  				      QStringLiteral("Always &x2"), QStringLiteral("Always x&3"), QStringLiteral("Always x&4"),
  				      QStringLiteral("A&daptive (to the target frame rate)"), QStringLiteral("&Target Frame Rate...")};
  	...
  	Check(entries == expected, "Frame Generation holds Off, Auto, Always x2, Always x3, Always x4, Adaptive and Target Frame "
  				   "Rate..., with the design's access keys");
  	const QList<QAction *> actions = framegen->actions();
  	Check(actions.size() == 8 && actions[6]->isSeparator(), "a separator stands between Adaptive and Target Frame Rate...");
  	QStringList keys;
  	Check(UniqueKeys(entries, &keys), "every Frame Generation entry has an access key and no two share one (3 and 4 for Always "
  					  "x3 and x4, D for Adaptive, T for Target Frame Rate...)");
  ```

  Create `src/app/ui_check_multipliers.cpp`:
  ```cpp
  // SPDX-License-Identifier: GPL-2.0-or-later
  // The UI check's section of Always x3 and Always x4 (plan 9).
  #include <climits>
  #include <QAction>
  #include <QActionGroup>
  #include <QMenu>
  #include <QRegularExpression>
  #include <QTemporaryDir>
  #include "app/check_harness.h"
  #include "app/ui_check_sections.h"
  #include "core/adaptive.h"
  #include "core/settings.h"
  #include "core/status_text.h"
  #include "ui/main_window.h"

  using namespace yavcu;
  using check::Check;
  using check::Line;
  using check::RunFor;

  namespace uicheck {

  namespace {

  // The Gen figure of a multiplier: "Gen <real> x<n> to <shown> fps <time> ms", or "..., held to ..." when held. The real rate
  // within 2 of real_fps, the shown rate within 3 % of shown_fps, a measured time above 0.
  bool GenFigureFits(const QString &gen, int multiplier, bool held, double real_fps, double shown_fps)
  {
  	const QString pattern = QStringLiteral("^Gen (\\d+) x%1%2 (\\d+) fps (\\d+\\.\\d) ms$")
  					.arg(multiplier)
  					.arg(held ? QStringLiteral(", held to") : QStringLiteral(" to"));
  	const QRegularExpressionMatch m = QRegularExpression(pattern).match(gen);
  	return m.hasMatch() && qAbs(m.captured(1).toDouble() - real_fps) <= 2.0 &&
  	       qAbs(m.captured(2).toDouble() - shown_fps) <= shown_fps * 0.03 && m.captured(3).toDouble() > 0.0;
  }

  } // namespace

  void CheckMultipliers(MainWindow &window)
  {
  	QMenu *framegen = window.findChild<QMenu *>(QStringLiteral("frameGen"));
  	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
  	QAction *x2 = window.findChild<QAction *>(QStringLiteral("frameGen2"));
  	QAction *adaptive = window.findChild<QAction *>(QStringLiteral("frameGen3"));
  	QAction *x3 = window.findChild<QAction *>(QStringLiteral("frameGen4"));
  	QAction *x4 = window.findChild<QAction *>(QStringLiteral("frameGen5"));
  	Check(framegen && off && x2 && adaptive && x3 && x4,
  	      "Always x3 (frameGen4) and Always x4 (frameGen5) exist beside Off, Always x2 and Adaptive");
  	if (!framegen || !off || !x2 || !adaptive || !x3 || !x4)
  		return;
  	const QList<QAction *> actions = framegen->actions();
  	Check(actions.indexOf(x3) == actions.indexOf(x2) + 1 && actions.indexOf(x4) == actions.indexOf(x3) + 1 &&
  		      actions.indexOf(adaptive) == actions.indexOf(x4) + 1,
  	      "Always x3 and Always x4 follow Always x2 in that order, and Adaptive follows them");
  	Check(x3->text() == QStringLiteral("Always x&3") && x4->text() == QStringLiteral("Always x&4"),
  	      "the entries read \"Always x3\" and \"Always x4\", with the access keys 3 and 4");
  	Check(x3->isCheckable() && x4->isCheckable() && x3->actionGroup() == off->actionGroup() &&
  		      x4->actionGroup() == off->actionGroup(),
  	      "Always x3 and Always x4 are tick entries of the frame generation group");
  	Check(!x3->statusTip().isEmpty() && !x4->statusTip().isEmpty(), "Always x3 and Always x4 have a status tip");
  	Check(window.settings().framegen_adaptive_notice_shown, "the Adaptive notice's flag is set (CheckAdaptive recorded it)");

  	// x3 chosen: the message, the setting and the tick; no notice, Adaptive's was shown already.
  	const QString notice = QString::fromStdString(AdaptiveNoticeText());
  	const int notices_before = (int)window.noticesForCheck().size();
  	window.clearMessagesForCheck();
  	x3->trigger();
  	Line(QStringLiteral("Always x3 chosen: messages \"%1\"").arg(window.messagesForCheck().join(QStringLiteral(" | "))));
  	Check(window.messagesForCheck() == QStringList({QStringLiteral("Frame generation always x3")}) &&
  		      window.settings().framegen_mode == FrameGenMode::X3 && x3->isChecked(),
  	      "choosing Always x3 shows the message \"Frame generation always x3\", sets the setting and ticks the entry");
  	Check(NoticesWith(window, notices_before, notice) == 0, "after Adaptive's notice was shown, Always x3 shows none");

  	// x3 running on the 30 fps test pattern (every picture new): 3 x 30 = 90 fps, held to the monitor's rate below 89.5 Hz.
  	int ready_ms = -1;
  	for (int waited = 0; waited <= 30000; waited += 25) {
  		if (window.frameGenerationActive()) {
  			ready_ms = waited;
  			break;
  		}
  		RunFor(25);
  	}
  	Line(QStringLiteral("Always x3 active %1 ms after it was chosen (-1: not within 30 s); error \"%2\"")
  		     .arg(ready_ms)
  		     .arg(window.frameGenerationError()));
  	Check(ready_ms >= 0, "Always x3 starts the program's own generator on the test pattern within 30 seconds");
  	QAction *advanced = window.findChild<QAction *>(QStringLiteral("advancedStatus"));
  	Check(advanced != nullptr, "View > Advanced Status Bar exists");
  	if (advanced)
  		advanced->trigger();
  	RunFor(3000);
  	const double hz = window.monitorHzForCheck();
  	const bool held3 = 90.0 > hz * 1.005;
  	const double shown3 = hz > 0.0 ? qMin(90.0, hz) : 90.0;
  	const QStringList status = window.statusTexts();
  	QString gen = GenFigure(window);
  	StatsSnapshot s = window.stats();
  	Line(QStringLiteral("with Always x3: status field \"%1\", Gen figure \"%2\", the stage's target %3 fps (held %4), monitor %5 Hz")
  		     .arg(status.size() == 6 ? status[2] : QString(), gen)
  		     .arg(s.adaptive_target_fps, 0, 'f', 2)
  		     .arg(check::YesNo(s.adaptive_held))
  		     .arg(hz, 0, 'f', 2));
  	Check(status.size() == 6 && status[2] == QStringLiteral("Frame gen: x3"), "the frame generation field reads \"Frame gen: x3\"");
  	Check(GenFigureFits(gen, 3, held3, 30.0, shown3),
  	      QStringLiteral("the Gen figure reads \"Gen 30 x3%1 %2 fps <time> ms\" (the real rate within 2, the shown rate within 3 %, "
  			     "a measured time)")
  		      .arg(held3 ? QStringLiteral(", held to") : QStringLiteral(" to"))
  		      .arg(shown3, 0, 'f', 0));
  	Check(qAbs(s.adaptive_target_fps - shown3) <= 0.01 && s.adaptive_held == held3,
  	      "the stage's target is 3 times the test pattern's 30 fps held to the monitor's rate, and its hold is reported");
  	const int audio_ms = AudioFigureMs(window);
  	const int expected_audio_ms = AdaptiveAudioDelayMs(s.adaptive_delay_ms, hz);
  	Line(QStringLiteral("Audio figure %1 ms, Adaptive's rule from D %2 ms: %3 ms").arg(audio_ms).arg(s.adaptive_delay_ms, 0, 'f', 2).arg(expected_audio_ms));
  	Check(audio_ms != INT_MIN && qAbs(audio_ms - expected_audio_ms) <= 3,
  	      "with Always x3 the Audio figure follows D as with Adaptive (D plus half a refresh, within 3 ms)");

  	// x4 while x3 runs: only the multiplier changes, the generator keeps running.
  	window.clearMessagesForCheck();
  	x4->trigger();
  	Check(window.messagesForCheck() == QStringList({QStringLiteral("Frame generation always x4")}) &&
  		      window.settings().framegen_mode == FrameGenMode::X4 && x4->isChecked(),
  	      "choosing Always x4 shows the message \"Frame generation always x4\", sets the setting and ticks the entry");
  	bool stayed = true;
  	for (int waited = 0; waited < 1500; waited += 50) {
  		stayed = stayed && window.frameGenerationActive();
  		RunFor(50);
  	}
  	Check(stayed, "from Always x3 to Always x4 the generator keeps running (it is not started again)");
  	const bool held4 = 120.0 > hz * 1.005;
  	const double shown4 = hz > 0.0 ? qMin(120.0, hz) : 120.0;
  	gen = GenFigure(window);
  	s = window.stats();
  	Line(QStringLiteral("with Always x4: status field \"%1\", Gen figure \"%2\", the stage's target %3 fps (held %4)")
  		     .arg(window.statusTexts().value(2), gen)
  		     .arg(s.adaptive_target_fps, 0, 'f', 2)
  		     .arg(check::YesNo(s.adaptive_held)));
  	Check(window.statusTexts().value(2) == QStringLiteral("Frame gen: x4") && GenFigureFits(gen, 4, held4, 30.0, shown4) &&
  		      qAbs(s.adaptive_target_fps - shown4) <= 0.01 && s.adaptive_held == held4,
  	      "with Always x4 the field reads \"Frame gen: x4\", the Gen figure names x4 and its hold, and the stage's target is 4 times "
  	      "30 fps held to the monitor's rate");

  	// Target Frame Rate... while x4 runs: the value is saved for Adaptive, the message says x3 and x4 do not use it, the target
  	// stays the multiplier's.
  	window.clearMessagesForCheck();
  	window.applyTargetFpsForCheck(72);
  	RunFor(500);
  	const QString unused = QString::fromStdString(TargetFrameRateUnusedMessage());
  	Check(window.messagesForCheck() == QStringList({unused}) && window.settings().framegen_target_fps == 72 &&
  		      qAbs(window.stats().adaptive_target_fps - shown4) <= 0.01,
  	      QStringLiteral("a target of 72 while Always x4 runs is saved, shows the message \"%1\" and leaves x4's target as it is")
  		      .arg(unused));

  	// The settings, with x4 and the target, survive a save and a load unchanged.
  	{
  		QTemporaryDir dir;
  		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
  		Settings loaded;
  		const bool saved = dir.isValid() && SaveSettings(path, window.settings());
  		const bool read = saved && LoadSettings(path, &loaded) == LoadResult::Loaded;
  		Check(read && loaded == window.settings() && loaded.framegen_mode == FrameGenMode::X4 && loaded.framegen_target_fps == 72,
  		      "the window's settings, Always x4 and the target included, survive a save and a load unchanged");
  	}

  	// Back to the defaults, so later sections are not affected.
  	window.applyTargetFpsForCheck(0);
  	if (advanced)
  		advanced->trigger();
  	off->trigger();
  	RunFor(800);
  	window.clearMessagesForCheck();
  	Check(window.settings().framegen_mode == FrameGenMode::Off && window.settings().framegen_target_fps == 0 &&
  		      !window.frameGenerationActive() && window.statusTexts().value(2) == QStringLiteral("Frame gen: off"),
  	      "Off ends Always x4: the settings end with frame generation off, the field reads \"Frame gen: off\"");
  }

  void CheckMultipliersRestored(Engine &engine, const Settings &settings, const QString &folder)
  {
  	// Windows started with x3 and with x4 (as a saved yavcu.ini gives them) tick their entry; the notice comes from the menu
  	// choice only, so none is shown and the flag stays clear.
  	const FrameGenMode modes[2] = {FrameGenMode::X3, FrameGenMode::X4};
  	const QString names[2] = {QStringLiteral("frameGen4"), QStringLiteral("frameGen5")};
  	for (int i = 0; i < 2; ++i) {
  		Settings with = settings;
  		with.window_geometry.clear();
  		with.framegen_mode = modes[i];
  		with.framegen_adaptive_notice_shown = false;
  		MainWindow restored(engine, with, QString(), folder, true, true);
  		restored.show();
  		RunFor(800);
  		QAction *entry = restored.findChild<QAction *>(names[i]);
  		Check(entry && entry->isChecked() && restored.settings().framegen_mode == modes[i] &&
  			      restored.noticesForCheck().isEmpty() && !restored.settings().framegen_adaptive_notice_shown,
  		      QStringLiteral("a window started with %1 ticks its entry and shows no notice")
  			      .arg(QString::fromLatin1(FrameGenModeName(modes[i]))));
  		restored.close();
  	}
  	// The notice once across x3, x4 and Adaptive: a window whose flag is clear records it at the first of them only.
  	Settings with = settings;
  	with.window_geometry.clear();
  	with.framegen_mode = FrameGenMode::Off;
  	with.framegen_adaptive_notice_shown = false;
  	MainWindow fresh(engine, with, QString(), folder, true, true);
  	fresh.show();
  	RunFor(800);
  	QAction *off = fresh.findChild<QAction *>(QStringLiteral("frameGen0"));
  	QAction *adaptive = fresh.findChild<QAction *>(QStringLiteral("frameGen3"));
  	QAction *x3 = fresh.findChild<QAction *>(QStringLiteral("frameGen4"));
  	QAction *x4 = fresh.findChild<QAction *>(QStringLiteral("frameGen5"));
  	if (off && adaptive && x3 && x4) {
  		const QString notice = QString::fromStdString(AdaptiveNoticeText());
  		x4->trigger();
  		RunFor(300);
  		const int after_x4 = NoticesWith(fresh, 0, notice);
  		x3->trigger();
  		RunFor(300);
  		adaptive->trigger();
  		RunFor(300);
  		Line(QStringLiteral("notice once across the three: after Always x4 %1, after Always x3 and Adaptive %2")
  			     .arg(after_x4)
  			     .arg(NoticesWith(fresh, 0, notice)));
  		Check(after_x4 == 1 && NoticesWith(fresh, 0, notice) == 1 && fresh.settings().framegen_adaptive_notice_shown,
  		      "Always x4 chosen first records the Adaptive notice once; Always x3 and Adaptive after it record none");
  		off->trigger();
  		RunFor(300);
  	} else {
  		Check(false, "the fresh window has Off, Adaptive, Always x3 and Always x4");
  	}
  	fresh.close();
  }

  } // namespace uicheck
  ```

  `src/app/ui_check.cpp`: after `uicheck::CheckAdaptive(window);` add `uicheck::CheckMultipliers(window);`; after `uicheck::CheckAdaptiveRestored(engine, settings, temp.path());` add `uicheck::CheckMultipliersRestored(engine, settings, temp.path());`. `src/CMakeLists.txt` line 87: add `app/ui_check_multipliers.cpp` after `app/ui_check_adaptive.cpp`.

  The UI check's time limit, `tests/CMakeLists.txt` lines 42 and 43:
  ```cmake
  # 300 s: plan 9's x3 and x4 section starts the generator once more (about 7 s) and runs it about 10 s, and its restored-window
  # check opens three windows; the ui check took 211 s of 240 on the merged master of plan 8.
  set_tests_properties(ui PROPERTIES TIMEOUT 300)
  ```
  and in `scripts/run-check.ps1` the `'ui'` duration stays 90 (the limit is that plus 120 s, 210 s; raise it to `$duration = 180` and change the comment to `the UI check 180 (it takes about 230 s with plan 9's section; the limit below is this plus 120 s)`).

- [ ] **Step 2: Build and run the UI check to see it fail.** `.\build.bat`. Expected: `ui` fails on the new section's lines (`frameGen4` does not exist) and on `CheckAdaptive`'s entry lines; nothing else new fails.

- [ ] **Step 3: The window.** `src/ui/main_window.h`, after `int requested_target_ = 0;`:
  ```cpp
  	int requested_multiplier_ = 0;    // and x3's or x4's multiplier (0 for Adaptive's target and the others)
  ```
  `src/ui/main_window_menus.cpp`, between the loop that adds Off, Auto and Always x2 and the `QAction *adaptive = ...` line:
  ```cpp
  	// Always x3 and Always x4 (plan 9): the program's own generator at 3 or 4 times the game's rate, held to the monitor's.
  	for (const int n : {3, 4}) {
  		const FrameGenMode mode = n == 3 ? FrameGenMode::X3 : FrameGenMode::X4;
  		QAction *fixed = framegen_menu->addAction(n == 3 ? tr("Always x&3") : tr("Always x&4"));
  		fixed->setObjectName(QStringLiteral("frameGen%1").arg(n + 1)); // frameGen4, frameGen5
  		fixed->setCheckable(true);
  		framegen_group->addAction(fixed);
  		fixed->setChecked(settings_.framegen_mode == mode);
  		fixed->setStatusTip(n == 3 ? tr("The program's own frame generator shows three frames for each of the game's, at most the "
  						 "monitor's refresh rate, a game frame later.")
  					   : tr("The program's own frame generator shows four frames for each of the game's, at most the "
  						 "monitor's refresh rate, a game frame later."));
  		connect(fixed, &QAction::triggered, this, [this, mode] { applyFrameGenMode(mode); });
  	}
  ```
  `src/ui/main_window_video.cpp`:
  - `frameGenerationText()`: the running branch becomes
    ```cpp
    		if (requested_kind_ != GenerationKind::Adaptive)
    			return QStringLiteral("Frame gen: x2");
    		return requested_multiplier_ ? QStringLiteral("Frame gen: x%1").arg(requested_multiplier_)
    					     : QStringLiteral("Frame gen: adaptive");
    ```
  - `updateFrameGeneration()`: the kind, target and request become
    ```cpp
    	const int multiplier = FrameGenMultiplier(settings_.framegen_mode);
    	const GenerationKind kind = !want ? GenerationKind::Off
    				    : UsesOwnGenerator(settings_.framegen_mode) ? GenerationKind::Adaptive
    										: GenerationKind::AmdX2;
    	const int target = kind == GenerationKind::Adaptive && !multiplier ? settings_.framegen_target_fps : 0;
    	const int applied_multiplier = kind == GenerationKind::Adaptive ? multiplier : 0;
    	if (kind != requested_kind_ || target != requested_target_ || applied_multiplier != requested_multiplier_) {
    		requested_kind_ = kind;
    		requested_target_ = target;
    		requested_multiplier_ = applied_multiplier;
    		frame_gen_wanted_ = kind != GenerationKind::Off;
    		stage_->setGeneration(kind, target, applied_multiplier);
    	}
    ```
    and in the error branch add `requested_multiplier_ = 0;` after `requested_target_ = 0;`. Update the comment above the function: `AMD's x2 for Auto and Always x2, the program's own generator for Adaptive (with its target) and for x3 and x4 (with their multiplier)`.
  - `applyFrameGenMode()`:
    ```cpp
    	feedback(mode == FrameGenMode::Off      ? tr("Frame generation off")
    		 : mode == FrameGenMode::Auto   ? tr("Frame generation automatic")
    		 : mode == FrameGenMode::Always ? tr("Frame generation always x2")
    		 : FrameGenMultiplier(mode)     ? QString::fromStdString(MultiplierMessage(FrameGenMultiplier(mode)))
    						: QString::fromStdString(AdaptiveMessage(settings_.framegen_target_fps, monitorHz())));
    	scheduleSave();
    	if (mode != FrameGenMode::Off)
    		showFrameGenVsyncNoticeOnce();
    	// x3 and x4 have Adaptive's caveat (about one game frame of delay): its notice, once across the three.
    	if (UsesOwnGenerator(mode))
    		showAdaptiveNoticeOnce();
    ```
  - `applyTargetFps()`:
    ```cpp
    	settings_.framegen_target_fps = ValidTargetFps(target_fps) ? target_fps : 0;
    	updateFrameGeneration();
    	// x3 and x4 follow the game's rate: the value is kept for Adaptive, and the message says so.
    	feedback(FrameGenMultiplier(settings_.framegen_mode)
    			 ? QString::fromStdString(TargetFrameRateUnusedMessage())
    			 : QString::fromStdString(TargetFrameRateMessage(settings_.framegen_target_fps, monitorHz())));
    	scheduleSave();
    ```
  `src/ui/main_window_status.cpp`, `updateAdvancedStatus()`:
  ```cpp
  	// With Adaptive: the game's real rate, the rate shown and the generator's time ("Gen 20 to 60 fps 1.2 ms"); with x3 and
  	// x4 the multiplier and the hold too ("Gen 30 x3, held to 60 fps 2.1 ms").
  	const bool adaptive_on = generating && requested_kind_ == GenerationKind::Adaptive;
  	const std::string gen_text =
  		!adaptive_on ? GeneratorText(generating, s.generate_ms)
  		: requested_multiplier_ ? MultipliedGeneratorText(s.adaptive_real_fps, requested_multiplier_, s.adaptive_shown_fps,
  								  s.adaptive_held, s.generator_ms, s.generator_timed)
  					: AdaptiveGeneratorText(s.adaptive_real_fps, s.adaptive_shown_fps, s.generator_ms, s.generator_timed);
  	adv_gen_->setText(QString::fromStdString(gen_text));
  ```
  Add the `core/framegen.h` and `core/status_text.h` includes where a file needs them and does not have them.

- [ ] **Step 4: Build and run everything.** `.\build.bat`. Expected as in the Commands section; in the UI report the new section's lines all pass (paste them, with the `Gen figure` lines and the monitor rate, into your report), `CheckAdaptive`'s updated entry lines pass, and `announcement events during the check: 0`. Report the UI check's time (the ctest line). If the "keeps running from x3 to x4" line fails, stop and report: it means the stage restarted the generator for a changed multiplier (Task 5's early return).

- [ ] **Step 5: Commit.**
  ```bash
  git add src/ui/main_window.h src/ui/main_window_menus.cpp src/ui/main_window_video.cpp src/ui/main_window_status.cpp src/app/ui_check_multipliers.cpp src/app/ui_check_sections.h src/app/ui_check_adaptive.cpp src/app/ui_check.cpp src/CMakeLists.txt tests/CMakeLists.txt scripts/run-check.ps1
  git commit -m "Video > Frame Generation > Always x3 and Always x4: messages, notice, Gen figure; UI check section

  Co-Authored-By: Claude <model> <noreply@anthropic.com>"
  ```

---

### Task 7: The live check takes x3 and x4; HANDOFF

**Files:**
- Modify: `src/app/main.cpp` (line 48, the usage; line 176, the error)
- Modify: `src/app/ui_check.cpp` (`JudgeAdaptive` at line 80 and its call at about 458; lines 243, 258, 261, 368, 454)
- Modify: `scripts/run-check.ps1` (lines 6, 9, 59 and 60)
- Modify: `HANDOFF.md`

**Interfaces:**
- Consumes: `UsesOwnGenerator`, `FrameGenMultiplier` (Task 3); `MultipliedGeneratorText`, `adaptive_target_fps`, `adaptive_held` (Task 4).
- Produces: `--live-check ... x3|x4 ...` and `run-check.ps1 -FrameGen x3|x4`, judged with Adaptive's lines.

- [ ] **Step 1: The program's arguments.** `src/app/main.cpp` line 48: `[off|auto|always|adaptive|x3|x4]`; line 176: `"The frame generation mode %s is not off, auto, always, adaptive, x3 or x4.\n"`.

- [ ] **Step 2: The live check's judging.** In `src/app/ui_check.cpp` replace `options.framegen == yavcu::FrameGenMode::Adaptive` by `yavcu::UsesOwnGenerator(options.framegen)` at lines 243, 258 (the repeat figures), 261 (`adaptive_check`) and 454, and `options.framegen != yavcu::FrameGenMode::Adaptive` by `!yavcu::UsesOwnGenerator(options.framegen)` at line 368; in the comments there, "Adaptive" becomes "Adaptive, x3 or x4" where it names the mode. The line at 246 prints `adaptive started` for all three: make it `the program's own generator started`. `JudgeAdaptive` gets a last parameter `int multiplier` (the call passes `yavcu::FrameGenMultiplier(options.framegen)`); in its first `Line(...)`, the target's text becomes:
  ```cpp
  		     .arg(multiplier ? QStringLiteral("x%1 (%1 times the game's rate, held to the monitor's rate)").arg(multiplier)
  				     : target_fps > 0 ? QStringLiteral("%1 fps").arg(target_fps)
  						      : QStringLiteral("the monitor's refresh rate"))
  ```
  and right after that line, for x3 and x4 only:
  ```cpp
  	if (multiplier)
  		Line(QStringLiteral("x%1: frames made for %2 fps, held to the monitor's rate: %3; the Gen figure reads \"%4\" (printed, "
  				    "not judged)")
  			     .arg(multiplier)
  			     .arg(after.adaptive_target_fps, 0, 'f', 2)
  			     .arg(check::YesNo(after.adaptive_held))
  			     .arg(QString::fromStdString(MultipliedGeneratorText(after.adaptive_real_fps, multiplier,
  										 after.adaptive_shown_fps, after.adaptive_held,
  										 after.generator_ms, after.generator_timed))));
  ```
  (If `check::YesNo` is not reachable there, use `after.adaptive_held ? "yes" : "no"`.) The judged lines of `JudgeAdaptive` are unchanged and apply to x3 and x4 as they are (the spec: "the same judged lines as Adaptive"). `-Target` stays Adaptive's only.

- [ ] **Step 3: The script.** `scripts/run-check.ps1`: lines 6 and 9 `-FrameGen off|auto|always|adaptive|x3|x4`; line 59 `@('off', 'auto', 'always', 'adaptive', 'x3', 'x4')`; line 60 `"-FrameGen must be off, auto, always, adaptive, x3 or x4. The check was not started."`. Check the refusal without a card: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Fps 60 -FrameGen x5 -Display 1` prints that message and returns 4; `... -FrameGen x3 -Display 1 -Target 40` is refused (exit 4) by the `-Target` rule. Do not start a live check.

- [ ] **Step 4: Build and run everything.** `.\build.bat`. Expected as in the Commands section. (The live lines run only in the controller's live check.)

- [ ] **Step 5: HANDOFF.** In `HANDOFF.md`:
  - Replace the plan 9 paragraph at the top with plan 9 as built: the branch, the spec and this plan's paths; what the owner gets (the entries, the messages, the Gen figure, the field, the notice, Target Frame Rate... while x3 or x4 runs, `yavcu.ini`'s `x3`/`x4`); how it works (Adaptive's path; target N times the game's whole-number rate with the 0.75 fps step; held to the panel's rate; below 10 fps Adaptive's rule); the files split in Tasks 1 and 2 (names and sizes); this task's `.\build.bat` figures (unit count, self-test and UI counts and times, the x3/x4 self-test lines with their figures, the failing known lines) and the log's path if you saved one (`.\build.bat *> .superpowers\sdd\plan-9-build.log`); "the live runs are the controller's (section Live runs of plan 9, not run yet)".
  - Known limits: "On the owner's screens (60 Hz, and 42 Hz composed at 60) x3 of a game above 20 fps and x4 of a game above 15 fps are held to the screen's rate and look the same as Adaptive at its default target." And: "Below the monitor's rate (for example x3 of a 15 fps game on a 60 Hz screen: 45 fps) the self-test judges the target, the hold, the rate shown and that frames are made, not the bar's positions (printed)."
  - "Build and run": the `-FrameGen` values with `x3|x4`; the self-test's limit 180 s and the UI check's 300 s, with their measured times.
  - Add a section "Live runs of plan 9 (for the controller)" after "Live runs of plan 8", with the commands to run (console on, a game with motion; check the saved picture; `-Display 1`, the owner's 60 Hz primary, and `-Display 2`, the 42 Hz panel):
    ```
    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen x3 -Display 1 -Report build\plan9\live-x3.txt
    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen x4 -Display 1 -Report build\plan9\live-x4.txt
    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen x3 -Display 2 -Report build\plan9\live-x3-42.txt
    ```
    and what to read: the judged Adaptive lines; the `x3:` line (target, hold, Gen figure).
  - "For the owner to check": the next free step number(s): choose Video > Frame Generation > Always x3, then Always x4, with the advanced status bar on: the Gen figure reads "Gen <game rate> x3, held to 60 fps ..." for a game above 20 fps; the picture moves as smoothly as with Adaptive; Target Frame Rate... says it is not used.
  - "Next plans, in order", item 0b: plan 9 built (not merged); next the follow-ups listed there and the next roadmap item.

- [ ] **Step 6: Commit.**
  ```bash
  git add src/app/main.cpp src/app/ui_check.cpp scripts/run-check.ps1 HANDOFF.md
  git commit -m "Live check takes x3 and x4 (Adaptive's judged lines, the multiplier's target and hold printed); HANDOFF for plan 9

  Co-Authored-By: Claude <model> <noreply@anthropic.com>"
  ```

---

## Decisions made in this plan

1. **The game's rate as a whole number with a 0.75 fps step.** The design says "N times the game's real rate"; `AdaptiveTimeline::realFps()` changes by fractions at every new frame, and `TargetFrameTimes` starts a new grid at every changed rate, which would shift the frame times at every present below the monitor's rate. A whole number that changes only when the real rate is 0.75 fps or more away keeps the grid still and still follows a changed game rate within about a second (the real rate's own window).
2. **"Held" means more than 0.5 % above the monitor's rate**, the tolerance `TargetFrameTimes` already uses for "at the monitor's rate". So x3 of a 20 fps game on a 59.94 Hz screen is "Gen 20 x3 to 60 fps", not "held".
3. **Below 10 fps, and before the real rate is known, the target is the monitor's rate** (Adaptive's default target), so the below-10 rule behaves exactly as with Adaptive.
4. **The stage reports the target and the hold** (`StatsSnapshot::adaptive_target_fps`, `adaptive_held`), so the window's Gen figure and the checks read the stage's own decision instead of working it out again.
5. **The status bar's frame generation field reads "Frame gen: x3" / "Frame gen: x4"** while they run (the design names the Gen figure only; Adaptive's field reads "Frame gen: adaptive").
6. **Object names `frameGen4` (x3) and `frameGen5` (x4)**: `frameGen0` to `frameGen3` keep their meaning for the existing checks.
7. **A fourth self-test scenario, x3 of a 15 fps game (45 fps on a 60 Hz screen)**, beyond the design's three: it is the only one where the multiplier sets a rate below the screen's, which the three others (all at 60) cannot show. Its frame times lie on the target's grid, which `JudgeScenario`'s refresh lines do not describe, so it judges the target, the hold, the rate shown and that frames are made, and prints the bar's distance.
8. **The Adaptive stage section moves to `selftest_adaptive.cpp`** (Task 2): x3 and x4's scenarios belong next to Adaptive's, and `selftest_framegen.cpp` (2929 lines) should not grow. The owner approved splitting `main_window.cpp` and `selftest_scaling.cpp`; this is the same rule ("split before adding") applied to the file plan 9 adds to.
9. **Time limits**: the self-test's ctest limit 150 → 180 s (about 22 s of new scenarios on about 115 s), the UI check's 240 → 300 s (the generator started once more, two more windows; it took 211 s on plan 8's merged master). `run-check.ps1`'s durations follow.
10. **The notice once across Adaptive, x3 and x4** is judged in a fresh window (`CheckMultipliersRestored`): the check's main window already has the flag set by `CheckAdaptive`.
