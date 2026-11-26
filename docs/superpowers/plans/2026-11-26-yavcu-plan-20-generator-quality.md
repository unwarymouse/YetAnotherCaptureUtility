# Generator Quality Settings Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Frame Generation gains Flow Scale (100 %, 50 %, 25 %) and Performance Mode, Lossless Scaling's two quality settings, for the program's own generator (Adaptive, x3, x4), in the main window and the preview window, saved, taking effect at once, and measured by the generator bench and the live check.

**Architecture:** A pure `core/generator_quality.{h,cpp}` holds the values, the parse, the menu names and the messages. `FrameGenerator::setQuality` keeps them (across `release()`, as the timing switch) and, on a change, forgets the pair and its fields. `motionField` stops the search at the level the flow scale names and expands the stopping level's smoothed field down to the frame's block grid with `cs_refine` in an expand-only form; Performance Mode makes the smaller levels' pass count a member (1 instead of `kSmallLevelPasses`) and turns off the half-pixel offsets of `cs_layers`' window match. Two constants join the existing constant buffer. `IPresenter::setGeneratorQuality` (default nothing) reaches the generator through `D3D11Presenter` (which owns it for all three renderers: the Direct3D 12 and 10 renderers of plans 16 and 19 are `IOutputDevice`s under it); `OutputStage::setGeneratorQuality` is asked from any thread and applied by the output thread. The shared `AddFrameGenMenu` builds the entries in both windows.

**Tech Stack:** C++20, MSVC, Direct3D 11 compute shaders (HLSL, cs_5_0, FXC), Qt 6, `tests/check.h`, the self-test's generator bench, the ui check, the live check.

**Spec:** `docs/superpowers/specs/2026-11-22-generator-quality-settings-design.md` (binding; approved by the owner on 2026-11-26). Decisions this plan adds:

1. **The core file** is a new `src/core/generator_quality.{h,cpp}` (the spec allows it or `core/framegen`), unit-tested in a new `tests/test_generator_quality.cpp`.
2. **The stopping level** is `FlowScaleStopLevel(flow_scale)`: 0 (100 %), 1 (50 %), 2 (25 %). In `FrameGenerator::motionField` the smallest level (3) is searched and smoothed as today, and each level `k` from 2 down to 0 is refined and smoothed as today while `k >= stop`. Each level `k < stop` is an expansion: one `cs_refine` dispatch with `refine_expand = 1`, which takes the parent's doubled vector (the existing prediction, `field_in` at the parent times 2) as it is, with no candidates, and stores its mean-removed sum and brightness change at that level (both are needed by the frame-size smoothing, the check and the layers). A skipped level `k >= 1` (only level 1, at 25 %) writes the expansion straight into `smoothed[k]` and is not smoothed (its 2 by 2 children share one vector); level 0 writes it into `matched[0]` and then gets the frame-size smoothing once, as today, so `field_[0]`, `field_smoothed_[0]` and everything after them (the noise measurement, the forward-backward check, the layers, the warp, `readField`) keep their meaning and run at the frame's size unchanged.
3. **Two constants** in the existing constant buffer (`GenData` / `FrameGenerator::Constants`): `half_pixel` (1, or 0 in Performance Mode) and `refine_expand` (0, or 1 for an expansion dispatch). The spec foresaw a constant for the half-pixel skip only; the expansion needs one too, since `cs_refine` otherwise tries its 14 candidates and an expansion would cost what a refinement costs. The buffer grows from 144 to 160 bytes (10 rows of 16; no `uint2` straddles a row).
4. **"The half-pixel refinement"** is the half-pixel step of `cs_layers`' `WindowMismatch` (each pixel's window matched under nine offsets of a half pixel or none): in Performance Mode only the plain offset (s = 4) is tried. The noise measurement's `HalfPixelCost` is not touched: it sets the pair's noise cost, which decides which blocks match badly, and skipping it would change the generator's judgement, not only its speed.
5. **The pass count** becomes the member `small_level_passes_`, set by `setQuality` to `GeneratorSetting::kPerformanceSmallLevelPasses` (1, new) or `GeneratorSetting::kSmallLevelPasses` (2).
6. **A change** (`setQuality` with a value other than the current one) sets `motion_key_ = 0` and calls `forgetPair()`: the next `makeFrame` computes its pair's fields with the new setting, also for the pair key whose fields were cached, and that pair follows none (no temporal prediction from fields made with the old setting). An unchanged value does nothing. The value survives `release()` and `resize()`.
7. **The stage** keeps the asked value under a mutex with a request counter, as `setGeneration` does, and passes it to the presenter in the output loop right after `applyGenerationRequest`; it is not sent again after a rebuild (the presenter object and its generator's value stay). `OutputStage::generatorQuality()` gives the last asked value (the checks).
8. **Performance Mode's entry** connects `QAction::triggered(bool)` (not `toggled`), so a tick set by code (`TickGeneratorQuality` after Copy Settings from Main Window) does not run it. The Flow Scale submenu's status tip is set with `QMenu::setStatusTip`, as Frame Rate Limit and Renderer do.
9. **The preview's warning** follows the main window's: `preview.flow_scale=<value>: expected 100, 50 or 25; the default is used`.
10. **The bench's judgement:** the bar's limit at t = 0.5 belongs to the flow scale (1 pixel at 100 %, today's limit; 2 at 50 %; 4 at 25 %) and applies with and without Performance Mode. The pan's difference is printed for all six settings (judged at 100 % without Performance Mode by the existing lines). The time is that of a made frame that computes its pair's fields (pair key 0, as the existing 4 ms line), in each scene, judged on the least of the runs (`GenBench::timedRuns`, as every bench timing line); each of the five other settings must be below 100 % without Performance Mode in each scene.
11. **The live report** prints `generator quality: flow scale N %, performance mode on|off` in every live run (with the stage's value beside the asked one), and the `adaptive:` line carries the two beside the generator's time.
12. **The ui check** gets a section of its own, `src/app/ui_check_quality.cpp` (`CheckGeneratorQuality`, `CheckGeneratorQualityRestored`). `CheckAdaptive`'s exact list of the Frame Generation entries (ui_check_adaptive.cpp) is extended by the two entries and the second separator: an update of the expected menu, not a weaker check.

## Global Constraints

- Branch `plan-20-generator-quality` from `master` (Task 1); never commit to or switch to `master`.
- Windows 10, MSVC, no warnings (`/W4`), LF, SPDX header (`GPL-2.0-or-later`) on new files; comments in full sentences. Nothing under `obs-studio/` is touched.
- Implementers never run the live or first-run check, never `run.bat` or the normal viewer, and never touch the user's settings (`yavcu.ini` beside the program), filters, markers or shader caches (`shader-cache`, `shader-cache-checks`). `run-check.ps1`'s refusals (exit 4 before anything starts) may be tried.
- The checks are silent by default (plan 22: `YAVCU_CHECK_SOUND=1` for real sound) and stay so; the new sections play no sound.
- Exact texts (the spec's): `Flow &Scale` (object name `flowScale`), its entries `1&00 %` (`flowScale100`, the default), `&50 %` (`flowScale50`), `&25 %` (`flowScale25`), exclusive ticks, placed after `&Target Frame Rate...` and a separator; the submenu's status tip `The resolution the program's own frame generator measures motion at. Lower is faster and misses small moving details. Used by Adaptive, x3 and x4.`; `&Performance Mode` (`performanceMode`), a tick entry, status tip `Fewer refinement passes in the program's own frame generator: faster, slightly rougher. Used by Adaptive, x3 and x4.`; messages `Flow scale 100 %`, `Flow scale 50 %`, `Flow scale 25 %`, `Performance mode on`, `Performance mode off` (the preview's with the prefix `Preview: `); settings `[framegen] flow_scale=100|50|25`, `[framegen] performance=true|false`, `[preview] flow_scale`, `[preview] performance`; warning `framegen.flow_scale=<value>: expected 100, 50 or 25; the default is used` (and decision 9's for the preview). Live check `--flow-scale 100|50|25` and `--performance` (after `--fullscreen`, before `--limit`), `run-check.ps1 -FlowScale`, `-Performance`.
- Do not weaken or remove a check. Known flaky lines as in plans 16 to 22 (rerun once, report both): `engine`'s sound lines (`audio_monitor_init_wasapi: Failed to initialize: 8889000A`); in `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`: generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, keyboard focus and title bar lines, the menu keyboard focus, the x3/x4 "rate shown ... (within 1)" lines, "at least 30 frames are presented in the 1.5 seconds after a rebuild", the engine's upstream-gap line. A new bench time line that fails is reported with its figures, not loosened (the controller decides).
- The self-test takes about 174 s against ctest's 240 s; print the new section's own duration. The ui check takes about 258 s against 360 s.
- Commit trailer `Co-Authored-By: Claude <model> <noreply@anthropic.com>` (the implementer's model).
- Commands: `.\build.bat` (configure, build, the nine entries); build only `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`; one entry `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^<entry>$' --output-on-failure` with the entries `unit`, `engine`, `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`, `plugins`, `filters`, `frc`.

---

### Task 1: The quality values and the settings

**Files:** Create `src/core/generator_quality.h`, `src/core/generator_quality.cpp`, `tests/test_generator_quality.cpp`. Modify `src/CMakeLists.txt` (the core list, after `core/framegen.h core/framegen.cpp`), `tests/CMakeLists.txt` (after `test_framegen.cpp`), `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`.

**Produces:** `struct GeneratorQuality { int flow_scale = 100; bool performance = false; }` with `operator==`; `kFlowScales`, `ValidFlowScale`, `ParseFlowScale`, `FlowScaleStopLevel`, `FlowScaleMenuText`, `FlowScaleObjectName`, `FlowScaleMessage`, `PerformanceModeMessage`; `Settings::framegen_quality`, `PreviewSettings::framegen_quality`, copied by `PreviewView`, `StorePreviewVideo` and `CopyMainVideoToPreview`.

- [ ] **Step 1:** `git switch -c plan-20-generator-quality`.
- [ ] **Step 2: Failing unit tests.** `tests/test_generator_quality.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include "core/generator_quality.h"

using yavcu::FlowScaleMenuText;
using yavcu::FlowScaleMessage;
using yavcu::FlowScaleObjectName;
using yavcu::FlowScaleStopLevel;
using yavcu::GeneratorQuality;
using yavcu::ParseFlowScale;
using yavcu::PerformanceModeMessage;
using yavcu::ValidFlowScale;

TEST(generator_quality_defaults_are_full_quality)
{
	const GeneratorQuality q;
	CHECK_EQ(q.flow_scale, 100);
	CHECK(!q.performance);
	CHECK(q == GeneratorQuality{});
	CHECK(!(q == GeneratorQuality{50, false}));
	CHECK(!(q == GeneratorQuality{100, true}));
	CHECK(yavcu::kFlowScales.size() == 3 && yavcu::kFlowScales[0] == 100 && yavcu::kFlowScales[1] == 50 &&
	      yavcu::kFlowScales[2] == 25);
}

TEST(flow_scale_parse_takes_exactly_100_50_and_25)
{
	int p = 0;
	CHECK(ParseFlowScale("100", &p) && p == 100);
	CHECK(ParseFlowScale("50", &p) && p == 50);
	CHECK(ParseFlowScale("25", &p) && p == 25);
	for (const char *bad : {"", "75", "0", "-50", "+50", " 50", "50 ", "050", "50%", "fifty", "1000"}) {
		p = 7;
		CHECK(!ParseFlowScale(bad, &p));
		CHECK_EQ(p, 7); // unchanged
	}
	CHECK(ValidFlowScale(100) && ValidFlowScale(50) && ValidFlowScale(25));
	CHECK(!ValidFlowScale(75) && !ValidFlowScale(0) && !ValidFlowScale(200));
}

TEST(flow_scale_stop_levels)
{
	CHECK_EQ(FlowScaleStopLevel(100), 0);
	CHECK_EQ(FlowScaleStopLevel(50), 1);
	CHECK_EQ(FlowScaleStopLevel(25), 2);
	CHECK_EQ(FlowScaleStopLevel(75), 0); // anything else is full quality
}

TEST(flow_scale_menu_names_and_object_names)
{
	CHECK(FlowScaleMenuText(100) == "1&00 %");
	CHECK(FlowScaleMenuText(50) == "&50 %");
	CHECK(FlowScaleMenuText(25) == "&25 %");
	CHECK(FlowScaleMenuText(75).empty());
	CHECK(FlowScaleObjectName(100) == "flowScale100");
	CHECK(FlowScaleObjectName(50) == "flowScale50");
	CHECK(FlowScaleObjectName(25) == "flowScale25");
	CHECK(FlowScaleObjectName(75).empty());
}

TEST(generator_quality_messages)
{
	CHECK(FlowScaleMessage(100) == "Flow scale 100 %");
	CHECK(FlowScaleMessage(50) == "Flow scale 50 %");
	CHECK(FlowScaleMessage(25) == "Flow scale 25 %");
	CHECK(PerformanceModeMessage(true) == "Performance mode on");
	CHECK(PerformanceModeMessage(false) == "Performance mode off");
}
```

  `tests/test_settings.cpp`, three new tests in the file's style (`QTemporaryDir`, `SaveSettings`, `LoadSettings`, `ReadBytes`, `WriteBytes`):
  - `settings_generator_quality_defaults_and_round_trip`: defaults `{100, false}` for `Settings::framegen_quality` and `preview.framegen_quality`; a saved file with main `{50, true}` and preview `{25, false}` holds `"flow_scale=50\n"` and `"performance=true\n"` under `[framegen]` (check with `ReadBytes(path).contains("[framegen]\n")` and the two lines) and reads back equal (`loaded == s` for the two fields, `loaded.preview == s.preview`).
  - `settings_flow_scale_bad_value_warns`: `WriteBytes(path, "[framegen]\nflow_scale=75\nperformance=true\n[preview]\nflow_scale=abc\n")`: `loaded.framegen_quality == GeneratorQuality{100, true}`, `loaded.preview.framegen_quality.flow_scale == 100`, and `warnings` contains exactly `framegen.flow_scale=75: expected 100, 50 or 25; the default is used` and `preview.flow_scale=abc: expected 100, 50 or 25; the default is used`.
  - `settings_preview_copies_generator_quality`: `main.framegen_quality = {25, true}`, `main.preview.framegen_quality = {50, false}`: `PreviewView(main).framegen_quality == GeneratorQuality{50, false}`; `StorePreviewVideo(&main, view)` with `view.framegen_quality = {100, true}` sets `main.preview.framegen_quality` to it and leaves `main.framegen_quality` alone; `CopyMainVideoToPreview(&main)` makes `main.preview.framegen_quality == main.framegen_quality` and `main.preview.initialized`.
  Build only: fails (no header).
- [ ] **Step 3: The core file.** `src/core/generator_quality.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The quality settings of the program's own frame generator (plan 20): Flow Scale and Performance Mode, Lossless Scaling's
// names, so its advice carries over. Used by Adaptive, x3 and x4 (output/frame_generator.h); kept and unused with Off, Auto,
// Always x2 and Driver.
#pragma once
#include <array>
#include <string>

namespace yavcu {

struct GeneratorQuality {
	// The resolution the motion search stops at, in % of the frame's: 100 (the frame's size, the default), 50 or 25. The
	// pyramid halves, so only these fit without a resample.
	int flow_scale = 100;
	// One smoothing pass at the smaller levels instead of two, and no half-pixel offsets in the pixels' layer choice.
	bool performance = false;
	bool operator==(const GeneratorQuality &) const = default;
};

// The flow scales in menu order.
constexpr std::array<int, 3> kFlowScales = {100, 50, 25};
bool ValidFlowScale(int percent);
// Exactly "100", "50" or "25" (no sign, spaces or leading zero); false, with *percent unchanged, for any other text.
bool ParseFlowScale(const std::string &text, int *percent);
// The pyramid level the motion search stops at: 0 for 100 %, 1 for 50 %, 2 for 25 %; 0 for any other value.
int FlowScaleStopLevel(int percent);
// The Flow Scale entries: "1&00 %", "&50 %", "&25 %", and their object names "flowScale100", "flowScale50", "flowScale25";
// empty for any other value.
std::string FlowScaleMenuText(int percent);
std::string FlowScaleObjectName(int percent);
// The status bar messages: "Flow scale 100 %" (50 %, 25 %); "Performance mode on", "Performance mode off".
std::string FlowScaleMessage(int percent);
std::string PerformanceModeMessage(bool on);

} // namespace yavcu
```

  `src/core/generator_quality.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/generator_quality.h"

namespace yavcu {

bool ValidFlowScale(int percent)
{
	return percent == 100 || percent == 50 || percent == 25;
}

bool ParseFlowScale(const std::string &text, int *percent)
{
	int value = 0;
	if (text == "100")
		value = 100;
	else if (text == "50")
		value = 50;
	else if (text == "25")
		value = 25;
	else
		return false;
	*percent = value;
	return true;
}

int FlowScaleStopLevel(int percent)
{
	return percent == 50 ? 1 : percent == 25 ? 2 : 0;
}

std::string FlowScaleMenuText(int percent)
{
	switch (percent) {
	case 100:
		return "1&00 %";
	case 50:
		return "&50 %";
	case 25:
		return "&25 %";
	default:
		return std::string();
	}
}

std::string FlowScaleObjectName(int percent)
{
	return ValidFlowScale(percent) ? "flowScale" + std::to_string(percent) : std::string();
}

std::string FlowScaleMessage(int percent)
{
	return "Flow scale " + std::to_string(percent) + " %";
}

std::string PerformanceModeMessage(bool on)
{
	return on ? "Performance mode on" : "Performance mode off";
}

} // namespace yavcu
```

- [ ] **Step 4: The settings.** `settings.h`: `#include "core/generator_quality.h"`; in `Settings` after `framegen_driver_notice_shown`: `// Video > Frame Generation > Flow Scale and Performance Mode (plan 20): the program's own generator's quality.` `GeneratorQuality framegen_quality;`; in `PreviewSettings` after `framegen_target_fps`: `GeneratorQuality framegen_quality; // the preview's own (plan 20)`. `settings.cpp`:
  - Save, `[framegen]` after `driver_notice_shown`: `put("flow_scale", QString::number(s.framegen_quality.flow_scale));` `put("performance", yes(s.framegen_quality.performance));`; `[preview]` after `target_fps`: the same two with `p.framegen_quality`.
  - Load, after `framegen.driver_notice_shown`:

```cpp
	// Plan 20: exactly 100, 50 or 25; anything else reads as 100 with a warning.
	const QString flow_text = r.text(QStringLiteral("framegen.flow_scale"), QString::number(s.framegen_quality.flow_scale));
	if (!ParseFlowScale(flow_text.toStdString(), &s.framegen_quality.flow_scale))
		warnings->append(QStringLiteral("framegen.flow_scale=%1: expected 100, 50 or 25; the default is used").arg(flow_text));
	s.framegen_quality.performance = r.flag(QStringLiteral("framegen.performance"), s.framegen_quality.performance);
```

    and after `preview.target_fps` the same with `preview.flow_scale`, `preview.performance`, `p.framegen_quality` and the warning `preview.flow_scale=%1: expected 100, 50 or 25; the default is used`.
  - The file's header comment: the `[framegen]` line ends `... driver_notice_shown: true or false. flow_scale (the program's own generator: adaptive, x3 and x4): 100, 50 or 25. performance: true or false.\n`; the `[preview]` list reads `framegen_mode, target_fps, flow_scale, performance, vsync, ...`. If a unit test compares the header text, extend its expected text the same way.
  - `VideoFieldsToPreview` and `VideoFieldsFromPreview`: `to->framegen_quality = from.framegen_quality;` after the target; their comment says "The twelve video fields".
- [ ] **Step 5:** `unit` passes; full `.\build.bat` (every entry as before; known flaky lines rerun once). **Commit**: "Plan 20 task 1: the generator quality values and their settings".

---

### Task 2: The generator: flow scale, performance mode, and the bench

**Files:** Modify `src/output/frame_generator.h`, `src/output/frame_generator.cpp`, `src/output/frame_generator_hlsl.cpp`, `src/app/selftest_framegen.cpp`.

**Consumes:** `GeneratorQuality`, `kFlowScales`, `FlowScaleStopLevel` (Task 1).
**Produces:** `void FrameGenerator::setQuality(const GeneratorQuality &quality)`, `const GeneratorQuality &FrameGenerator::quality() const`; `GeneratorSetting::kPerformanceSmallLevelPasses`; the self-test's section "generator quality (plan 20)".

- [ ] **Step 1: Failing bench lines.** In `selftest_framegen.cpp` a new `void CheckQualitySettings(GenBench &bench, const Scenes &s)`, called in `CheckGeneratorBench` after `CheckEdgeDenseTiming(bench, scenes);` and before `CompareWithAmd(bench, scenes);`, printing its duration (`GetTickCount64` before and after) on its last line. For each `percent` of `kFlowScales` and each `performance` of `{false, true}` (six settings, in that order), `gen.setQuality(GeneratorQuality{percent, performance})`, then:
  - the bar: `gen.makeFrame(s.bar_a.srv.Get(), s.bar_b.srv.Get(), 0, 0.5f)` and `ReadOutput`, `BarEdges`; its place `kBarX + kBarStep * 0.5` and that plus `kBarW`; the limit `percent == 100 ? 1.0 : percent == 50 ? 2.0 : 4.0`; a line `generator bench, quality flow scale %d %%, performance mode %s: the bar at t = 0.5 has its edges at %.2f and %.2f, its place %.2f and %.2f` and the check `"at flow scale %d %%, performance mode %s, the moving bar is at its place at t = 0.5 within %.0f pixel(s) at both edges"`;
  - the pan: `gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0, 0.5f)`, `Difference` against `PanFrame(s.pan_canvas, 12, 6)` away from the edges (64 pixels, `no_skip`), printed as the existing pan line is (mean and largest), not judged;
  - the time: `bench.timedRuns([&] { gen.makeFrame(s.bar_a.srv.Get(), s.bar_b.srv.Get(), 0, 0.5f); }, 4.0)` and `bench.timedRuns([&] { gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0, 0.5f); }, 4.0)` (pair key 0: every run computes the pair's fields), kept per setting as `GenBench::Timing bar_ms, pan_ms`, printed `generator bench, quality flow scale %d %%, performance mode %s: a made frame with its pair's fields takes min %.3f ms (median %.3f, max %.3f of %zu) on the bar, min %.3f ms (median %.3f, max %.3f of %zu) on the pan`.
  After the six: for each of the five settings after the first (`{100, true}`, `{50, false}`, `{50, true}`, `{25, false}`, `{25, true}`) and each scene (the bar's `bar_ms`, the pan's `pan_ms`), `Check(full.min >= 0.0 && row.min >= 0.0 && row.min < full.min, what)` with `what` `"at flow scale %d %%, performance mode %s, a made frame on the %s takes less graphics-card time than at 100 %% without performance mode (%.3f against %.3f ms, the least of the runs)"` (the scene's name `bar` or `pan`; `full` the first setting's timing of the same scene). Then the change rule, with `gen.setTiming(true)` and a helper that makes one frame of the pan with a key, flushes, and waits (up to 2 s, `Sleep(1)`) for `gen.takeGpuTime(&ms, &new_pair)`, giving 1 (computed), 0 (reused) or -1 (no time): key `FrameGenerator::PairKey(41, 42)` at the default setting twice (1, then 0); `setQuality({50, false})` and the same key (1); `setQuality({50, false})` again and the same key (0); `setQuality(GeneratorQuality{})` and the same key (1); `gen.setTiming(false)`; one check `"a changed generator quality computes the same pair's motion fields again, and an unchanged one reuses them (1 0 1 0 1: %d %d %d %d %d)"`. The section ends at the default setting (`gen.setQuality(GeneratorQuality{})`), so the sections after it measure what they measured. Build: fails (`setQuality` missing).
- [ ] **Step 2: The setting's members.** `frame_generator.h`: `#include "core/generator_quality.h"`. In `GeneratorSetting`, the comment of `kSmallLevelPasses` gains "(at full quality; Performance Mode, plan 20, uses kPerformanceSmallLevelPasses)" and below it:

```cpp
	// Performance Mode (plan 20, core/generator_quality.h): one pass at the smaller levels.
	static constexpr int kPerformanceSmallLevelPasses = 1;
```

  The struct's opening comment says the owner's two quality settings are `GeneratorQuality` (plan 20), not values here. In `FrameGenerator`, public, after `forgetPair()`:

```cpp
	// Flow Scale and Performance Mode (plan 20). Applied to the next pair whose fields are computed; a change forgets the last
	// pair (as forgetPair) and its cached fields, so the next makeFrame computes them anew, also for the same pair key. An
	// unchanged value does nothing. Kept across release() and resize(), as the timing switch.
	void setQuality(const GeneratorQuality &quality);
	const GeneratorQuality &quality() const { return quality_; }
```

  private, beside `timing_on_`: `GeneratorQuality quality_;` and `int small_level_passes_ = GeneratorSetting::kSmallLevelPasses; // the smaller levels' smoothing passes (setQuality)`. `release()` and `resize()` leave both alone.

```cpp
void FrameGenerator::setQuality(const GeneratorQuality &quality)
{
	if (quality == quality_)
		return;
	quality_ = quality;
	small_level_passes_ =
		quality.performance ? GeneratorSetting::kPerformanceSmallLevelPasses : GeneratorSetting::kSmallLevelPasses;
	motion_key_ = 0; // the cached fields were made with the old setting
	forgetPair();    // and the next pair takes no prediction from them
}
```

- [ ] **Step 3: The constants.** `FrameGenerator::Constants`: replace `uint32_t row_end;` with

```cpp
	uint32_t half_pixel;    // layers: 1 tries the nine half-pixel offsets of a pixel's window, 0 the plain one (Performance Mode)
	uint32_t refine_expand; // refine: 1 takes the parent's doubled vector as it is (a level below the flow scale's), 0 refines
	uint32_t row_end[3];    // not in GenData: the buffer is a whole number of 16 byte rows
```

  and the assertion `static_assert(sizeof(Constants) == 160, "the shaders' GenData is 148 bytes, in 10 rows of 16");`. `levelConstants` sets `c.half_pixel = quality_.performance ? 0u : 1u;` and `c.refine_expand = 0u;`. In `kGeneratorPrelude`'s `GenData`, after `flat_share`, the same two `uint` fields with the same comments.
- [ ] **Step 4: The shaders.** `cs_refine`, after `int2 predicted = ...;`:

```hlsl
	// Flow Scale below 100 % (plan 20): a level below the one the motion search stops at takes its parent's doubled vector as
	// it is, without candidates; its mean-removed sum and brightness change are this level's (the frame-size smoothing, the
	// check and the layers read them).
	if (refine_expand != 0u) {
		float expanded_change;
		uint expanded_sad = BlockCost(origin, predicted, expanded_change);
		field_out[id.xy] = int4(predicted, (int)expanded_sad, asint(expanded_change));
		return;
	}
```

  `WindowMismatch`: the body of the `s` loop goes inside `if (half_pixel != 0u || s == 4) { ... }` (s is known in each unrolled pass, so the test folds away for s = 4); its comment and `cs_layers`' gain "(Performance Mode, plan 20: the plain offset only)". The kernel table at the top of the file: `cs_refine`'s row notes "or, below the flow scale's level, the parent's doubled vector (plan 20)". The shader cache's key follows the source, so the kernels compile anew once.
- [ ] **Step 5: The loop.** `FrameGenerator::motionField` (decision 2):

```cpp
	const size_t top = GeneratorSetting::kLevels - 1;
	// Flow Scale (plan 20): the search stops at this level; each level below it is the expansion of the one above.
	const size_t stop = (size_t)FlowScaleStopLevel(quality_.flow_scale);
	const int passes = small_level_passes_;
	auto smooth = [&](size_t k) {
		if (k == 0) {
			smoothLevel(0, from[0], to[0], matched[0], smoothed[0], kNoCount);
			return;
		}
		const Texture *source = &matched[k];
		for (int pass = 0; pass < passes; ++pass) {
			const bool last = pass == passes - 1;
			const Texture *target = (passes - 1 - pass) % 2 == 0 ? &smoothed[k] : &field_scratch_[k];
			smoothLevel((int)k, from[k], to[k], *source, *target, last && k == top ? cut_offset : kNoCount);
			source = target;
		}
	};
	smooth(top);
	for (size_t k = top; k-- > 0;) {
		const bool expand = k < stop;
		Constants c = levelConstants((int)k);
		c.refine_expand = expand ? 1u : 0u;
		Bind bind;
		bind.srv[2] = from[k].srv.Get();
		bind.srv[3] = to[k].srv.Get();
		bind.srv[4] = smoothed[k + 1].srv.Get();
		// A skipped smaller level is its expansion, smoothed already; the frame's size is always smoothed once.
		bind.uav[1] = expand && k > 0 ? smoothed[k].uav.Get() : matched[k].uav.Get();
		dispatch(refine_cs_.Get(), c, bind, blocks_[k].w, blocks_[k].h);
		if (!expand || k == 0)
			smooth(k);
	}
```

  The function's comments say so (the scene-cut counts at the smallest level and the frame-size work are unchanged). Nothing else in `computeMotion` changes.
- [ ] **Step 6:** `selftest` (the new section passes; every existing bench line as before; known flaky lines rerun once), `selftest-d3d12`, `selftest-d3d10` (they leave the bench out: unchanged), `unit`; full `.\build.bat`. Put the six settings' bar places and times in the report. **Commit**: "Plan 20 task 2: the generator's flow scale and performance mode, and the bench".

---

### Task 3: The stage, the presenter, the menus and the windows

**Files:** Create `src/app/ui_check_quality.cpp`. Modify `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/ui/video_menu.h`, `src/ui/video_menu.cpp`, `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/ui/main_window_video.cpp`, `src/ui/preview_window.h`, `src/ui/preview_window.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/app/ui_check_adaptive.cpp`, `src/CMakeLists.txt` (the ui check list).

**Consumes:** Task 1's names and settings, `FrameGenerator::setQuality` (Task 2).
**Produces:** `virtual void IPresenter::setGeneratorQuality(const GeneratorQuality &quality)`; `void OutputStage::setGeneratorQuality(const GeneratorQuality &quality)`, `GeneratorQuality OutputStage::generatorQuality() const`; `VideoMenuActions::flow_scale` (`std::function<void(int)>`), `VideoMenuActions::performance` (`std::function<void(bool)>`); `void TickGeneratorQuality(QObject *root, const yavcu::GeneratorQuality &quality)`; `MainWindow::applyFlowScale(int)`, `MainWindow::applyPerformanceMode(bool)`, the same two in `PreviewWindow`; `yavcu::GeneratorQuality PreviewWindow::generatorQualityForCheck() const`; `uicheck::CheckGeneratorQuality(MainWindow &)`, `uicheck::CheckGeneratorQualityRestored(yavcu::Engine &, const yavcu::Settings &, const QString &folder)`.

- [ ] **Step 1: Failing ui lines** (`ui_check_quality.cpp`, declared in `ui_check_sections.h`; `CheckGeneratorQuality(window)` called in `ui_check.cpp` after `CheckDriverMode(window)`, `CheckGeneratorQualityRestored(engine, settings, temp.path())` after `CheckMultipliersRestored`):
  1. The place: in `frameGen`'s actions, after `targetFrameRate` a separator, then the `flowScale` menu's `menuAction()`, then `performanceMode`; texts `Flow &Scale` and `&Performance Mode`; `UniqueKeys(EntryTexts(*framegen))` (S and P beside O, A, X, 3, 4, D, R, T); the submenu's entries `1&00 %`, `&50 %`, `&25 %` with their object names, checkable, one exclusive group, unique keys (1, 5, 2), `flowScale100` ticked; `flowScale`'s `statusTip()` and `performanceMode`'s exact (Global Constraints); `performanceMode` checkable and unticked; `window.settings().framegen_quality == GeneratorQuality{}` and `window.stageForCheck()->generatorQuality() == GeneratorQuality{}`.
  2. With frame generation Off: `flowScale50` triggered: `messagesForCheck()` exactly `Flow scale 50 %`, the setting 50, the tick, the stage `{50, false}`; then `flowScale25` (`Flow scale 25 %`); `performanceMode` triggered: `Performance mode on`, the setting, the tick, the stage `{25, true}`; triggered again: `Performance mode off`; `flowScale100`: `Flow scale 100 %`. The mode stays Off (kept and unused).
  3. Taking effect at once: Adaptive (`frameGen3`) chosen, wait (at most 30 s) for `frameGenerationActive()`; `flowScale25` and `performanceMode` triggered while it runs; over the next second the stage's `generated` count grows and `frameGenerationActive()` stays true; then `flowScale100`, Performance Mode off and Off (`frameGen0`), as the section found them.
  4. The preview: opened with `previewWindow` (it is initialized by `CheckPreviewWindow` already, so it keeps its own settings): its `flowScale`, `flowScale100`, `flowScale50`, `flowScale25`, `performanceMode` exist with the same texts and tips, ticked from `settings().preview.framegen_quality`; its `flowScale25` triggered: the message `Preview: Flow scale 25 %`, `settings().preview.framegen_quality.flow_scale == 25`, the main window's unchanged, `preview->generatorQualityForCheck()` `{25, false}`; its `performanceMode`: `Preview: Performance mode on`; the main window's `flowScale50` then the preview's `copyFromMain`: `settings().preview.framegen_quality == settings().framegen_quality` (`{50, false}`), the preview's `flowScale50` ticked and `performanceMode` unticked, its stage `{50, false}`; the main window put back to 100; the preview closed (`closePreview`).
  5. `CheckGeneratorQualityRestored`: a `MainWindow` (as `CheckMultipliersRestored` makes one) started with `framegen_quality = {25, true}` and `preview.initialized = false`: `flowScale25` and `performanceMode` ticked, `stageForCheck()->generatorQuality() == {25, true}` (the stage gets the setting at start); its `previewWindow` opened: `settings().preview.framegen_quality == {25, true}` (the first open copied it), the preview's ticks and `generatorQualityForCheck()` the same; closed.
  `ui_check_adaptive.cpp`: `expected` gains `Flow &Scale` and `&Performance Mode` after `&Target Frame Rate...`, the size check becomes `actions.size() == 12 && actions[7]->isSeparator() && actions[9]->isSeparator()`, and the two lines' texts name the new entries and keys (S, P). Build: fails.
- [ ] **Step 2: The presenter and the stage.** `presenter.h`: `#include "core/generator_quality.h"`; after `takeGeneratorTime`:

```cpp
	// The program's own generator's Flow Scale and Performance Mode (plan 20, FrameGenerator::setQuality), output thread: taken
	// at its next pair and kept across init(). The default does nothing.
	virtual void setGeneratorQuality(const GeneratorQuality &quality) { (void)quality; }
```

  `d3d11_presenter.h`: `void setGeneratorQuality(const GeneratorQuality &quality) override { generator_.setQuality(quality); }` (the one generator serves Direct3D 11, 12 and 10: those are output devices under this presenter). `output_stage.h`, public after `setGeneratorTiming`:

```cpp
	// Flow Scale and Performance Mode of the program's own generator (plan 20, core/generator_quality.h), asked for from any
	// thread and applied by the output thread (as setGeneration): the presenter's generator takes it at its next pair. Kept
	// across rebuilds (the presenter keeps it). generatorQuality: the last asked (the checks).
	void setGeneratorQuality(const GeneratorQuality &quality);
	GeneratorQuality generatorQuality() const;
```

  private: `void applyGeneratorQuality(bool needs_rebuild); // a new setGeneratorQuality: passed to the presenter`, `mutable std::mutex quality_mutex_;`, `GeneratorQuality quality_; // under quality_mutex_`, `std::atomic<uint32_t> quality_request_{0}; // counts setGeneratorQuality calls`, `uint32_t quality_applied_request_ = 0; // output thread`. `output_stage.cpp`:

```cpp
void OutputStage::setGeneratorQuality(const GeneratorQuality &quality)
{
	{
		std::lock_guard<std::mutex> lock(quality_mutex_);
		quality_ = quality;
	}
	++quality_request_;
	SetEvent(static_cast<HANDLE>(wake_));
}

GeneratorQuality OutputStage::generatorQuality() const
{
	std::lock_guard<std::mutex> lock(quality_mutex_);
	return quality_;
}

void OutputStage::applyGeneratorQuality(bool needs_rebuild)
{
	const uint32_t request = quality_request_;
	if (request == quality_applied_request_ || needs_rebuild)
		return;
	quality_applied_request_ = request;
	GeneratorQuality quality;
	{
		std::lock_guard<std::mutex> lock(quality_mutex_);
		quality = quality_;
	}
	presenter_->setGeneratorQuality(quality);
}
```

  and in the output loop `applyGeneratorQuality(needs_rebuild);` right after `applyGenerationRequest(needs_rebuild);`.
- [ ] **Step 3: The menu builder.** `video_menu.h`: `#include "core/generator_quality.h"`; `VideoMenuActions` gains `std::function<void(int)> flow_scale; // an entry of Flow Scale (100, 50 or 25)` and `std::function<void(bool)> performance; // Performance Mode ticked or not`; declare `TickGeneratorQuality`. `AddFrameGenMenu`, after Target Frame Rate...'s `connect`:

```cpp
	// Plan 20: the program's own generator's quality, Lossless Scaling's names; kept and unused with Off, Auto, Always x2 and
	// Driver (the status tips say where they apply).
	framegen_menu->addSeparator();
	QMenu *flow = framegen_menu->addMenu(tr("Flow &Scale"));
	flow->setObjectName(QStringLiteral("flowScale"));
	flow->setStatusTip(tr("The resolution the program's own frame generator measures motion at. Lower is faster and misses small "
			      "moving details. Used by Adaptive, x3 and x4."));
	QActionGroup *flow_group = new QActionGroup(flow);
	flow_group->setExclusive(true);
	for (const int percent : kFlowScales) {
		QAction *choice = flow->addAction(QString::fromStdString(FlowScaleMenuText(percent)));
		choice->setObjectName(QString::fromStdString(FlowScaleObjectName(percent)));
		choice->setCheckable(true);
		flow_group->addAction(choice);
		choice->setChecked(s.framegen_quality.flow_scale == percent);
		QObject::connect(choice, &QAction::triggered, video, [a, percent] { a.flow_scale(percent); });
	}
	QAction *performance = framegen_menu->addAction(tr("&Performance Mode"));
	performance->setObjectName(QStringLiteral("performanceMode"));
	performance->setCheckable(true);
	performance->setChecked(s.framegen_quality.performance);
	performance->setStatusTip(tr("Fewer refinement passes in the program's own frame generator: faster, slightly rougher. Used "
				     "by Adaptive, x3 and x4."));
	// triggered, not toggled: a tick set by TickGeneratorQuality does not choose anything.
	QObject::connect(performance, &QAction::triggered, video, [a](bool on) { a.performance(on); });
```

```cpp
void TickGeneratorQuality(QObject *root, const GeneratorQuality &quality)
{
	if (QAction *flow = root->findChild<QAction *>(QString::fromStdString(FlowScaleObjectName(quality.flow_scale))))
		flow->setChecked(true);
	if (QAction *performance = root->findChild<QAction *>(QStringLiteral("performanceMode")))
		performance->setChecked(quality.performance);
}
```

- [ ] **Step 4: The windows.** `MainWindow` (declared beside `applyFrameGenMode`; defined in `main_window_video.cpp` after `applyTargetFps`):

```cpp
void MainWindow::applyFlowScale(int percent)
{
	if (!ValidFlowScale(percent))
		return;
	settings_.framegen_quality.flow_scale = percent;
	if (stage_)
		stage_->setGeneratorQuality(settings_.framegen_quality);
	feedback(QString::fromStdString(FlowScaleMessage(percent)));
	scheduleSave();
}

void MainWindow::applyPerformanceMode(bool on)
{
	settings_.framegen_quality.performance = on;
	if (stage_)
		stage_->setGeneratorQuality(settings_.framegen_quality);
	feedback(QString::fromStdString(PerformanceModeMessage(on)));
	scheduleSave();
}
```

  `mainVideoActions()`: `actions.flow_scale = [this](int percent) { applyFlowScale(percent); };` and `actions.performance = [this](bool on) { applyPerformanceMode(on); };`. `main_window.cpp`, the start: `stage_->setGeneratorQuality(settings_.framegen_quality);` after `stage_->setScaling(ScalingChoiceOf(settings_));`. `PreviewWindow`: the same two apply functions on `view_` with `stage_->setGeneratorQuality(view_.framegen_quality)`, `say(...)` (which adds `Preview: `) and `store()`; `videoActions()` sets the two actions; the constructor calls `stage_->setGeneratorQuality(view_.framegen_quality);` after `setScaling`; `copyFromMain()` calls it after `setScaling`; `updateTicks()` calls `TickGeneratorQuality(this, view_.framegen_quality);`; `generatorQualityForCheck() const { return stage_ ? stage_->generatorQuality() : yavcu::GeneratorQuality{}; }`.
- [ ] **Step 5:** `ui` (the new section and every existing line; known flaky lines rerun once), `unit`, `selftest`; full `.\build.bat`. **Commit**: "Plan 20 task 3: Flow Scale and Performance Mode in both windows".

---

### Task 4: The live check's flags, HANDOFF

**Files:** Modify `src/app/main.cpp`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `scripts/run-check.ps1`, `HANDOFF.md`.

**Consumes:** `ParseFlowScale`, `GeneratorQuality` (Task 1); `OutputStage::generatorQuality()` (Task 3).

- [ ] **Step 1: The flags.** `main.cpp`, after the `--game` block and before `--fullscreen`:

```cpp
	// --flow-scale 100|50|25 and --performance (plan 20): only with --live-check, after --fullscreen and before --limit (the
	// order on the command line: --renderer, --fullscreen, --flow-scale, --performance, --limit, --preview, --sync-test); taken
	// off here, --performance first, after --limit and before --fullscreen.
	bool performance = false;
	if (argc >= 5 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 1]) == "--performance") {
		performance = true;
		--argc;
	}
	int flow_scale = 100;
	if (argc >= 6 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 2]) == "--flow-scale") {
		if (!yavcu::ParseFlowScale(argv[argc - 1], &flow_scale)) {
			std::fprintf(stderr, "The flow scale %s is not 100, 50 or 25.\n", argv[argc - 1]);
			PrintUsage();
			return 2;
		}
		argc -= 2;
	}
```

  the usage line gains `[--flow-scale 100|50|25] [--performance]` after `[--fullscreen]`; `options.flow_scale = flow_scale; options.performance = performance;`. `UiCheckOptions` gains `int flow_scale = 100;` and `bool performance = false;` (comment: "Live only: the window's Flow Scale and Performance Mode (Settings::framegen_quality, plan 20)"). `ui_check.cpp`: in the live settings block `settings.framegen_quality = yavcu::GeneratorQuality{options.flow_scale, options.performance};`; in every live run a line `generator quality: flow scale %1 %, performance mode %2 (the stage's: flow scale %3 %, performance mode %4)` from the options and `window.stageForCheck()->generatorQuality()`, and `Check(<the two equal>, "the window's output stage has the generator quality asked for")`; `JudgeAdaptive` gains a last parameter `const yavcu::GeneratorQuality &quality` and its `adaptive:` line reads `generator %6 ms per made frame (%7 measured; flow scale N %, performance mode on|off)`.
  `run-check.ps1`: parameters `[int]$FlowScale = 100,` and `[switch]$Performance,`; refusals (exit 4): `-FlowScale applies to the live mode only and takes 100, 50 or 25. The check was not started.` (when given outside the live mode or with another value) and `-Performance applies to the live mode only. The check was not started.`; the arguments after `--fullscreen`: `if ($flowScaleGiven) { $arguments += '--flow-scale'; $arguments += [string]$FlowScale }` and `if ($Performance) { $arguments += '--performance' }`; the header's usage lines and the exit code 4 list name both. Try only the refusals (`-Mode ui -FlowScale 50`, `-Mode live -FlowScale 75`, `-Mode selftest -Performance`: exit 4, nothing started).
- [ ] **Step 2: HANDOFF** (Edit tool; then a `python -I` byte check of the changed lines: LF only, no stray byte):
  - The state lines at the top: plan 20 built on `plan-20-generator-quality`, not merged.
  - A "Plan 20 (generator quality)" paragraph before plan 22's: branch, spec, plan, what the owner gets (the entries, the tips, the messages, the settings, the preview's own), how it works (decisions 2 to 7: the stopping level and the expansion, the two constants, the half-pixel step that is skipped and the one that is not, the pass count), the checks (unit, the bench's six settings with their bar places and times from the real run, the ui section, the live flags), the final build figures from the real run.
  - Check modes (`--live-check`'s description): `--flow-scale` and `--performance` in the order of Step 1, the `generator quality:` line.
  - "The program's own frame generator: what the bench measured": the six settings' figures.
  - "For the owner to check", owner step 60: "Adaptive (or x3) on the console; Flow Scale 50 % and 25 %, Performance Mode on and off: does the picture still look right in motion (small moving things, text)?"
  - "## Live runs of plan 20 (for the controller)": with the console on and its picture moving, `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Report build\plan20\live-adaptive-100.txt`, then the same with `-FlowScale 50` (`live-adaptive-50.txt`), `-FlowScale 25` (`live-adaptive-25.txt`) and each with `-Performance` (`live-adaptive-100-perf.txt` and so on): compare the `adaptive:` line's generator time per made frame and the made frames with their pair's fields across the six; look at the saved picture beside each report (small moving things, text); one run with `-FrameGen x3 -FlowScale 25 -Performance`.
  - Known limits: no 75 % (the pyramid halves; it would need a resample); no settings for AMD's x2 engine; Performance Mode's half-pixel skip only touches blocks that straddle two motions, and the noise measurement keeps its half-pixel offsets; at 50 % and 25 % a moving object's edge is placed from 16 or 32 pixel blocks of motion before the frame-size check (the bench's 2 and 4 pixel limits).
  - "Next plans": plan 20 built (branch, awaiting merge, its live runs and owner step 60); next the preferred GPU; HDR skipped.
- [ ] **Step 3: Full `.\build.bat`**, figures into HANDOFF. **Commit**: "Plan 20 task 4: the live check's flow scale and performance mode, and HANDOFF".
