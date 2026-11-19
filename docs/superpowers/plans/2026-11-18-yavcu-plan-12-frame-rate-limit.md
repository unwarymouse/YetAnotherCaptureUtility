# Frame Rate Limit Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Frame Rate Limit shows at most N new pictures a second (Off, 10, 15, 20, 24, 30 or Custom 1 to 240), so the owner's e-ink monitors ghost less; the limit and frame generation are exclusive.

**Architecture:** A pure core unit (`core/frame_limit`) holds the drop rule (`FrameLimiter`), the valid values and the texts. The output stage asks the limiter for each newest popped frame before acquiring it; a frame that is not due is neither copied nor presented and is counted as `limited`. The window builds the submenu and the Custom dialog, keeps the setting in `yavcu.ini` (`[video] frame_rate_limit`) and turns frame generation off when a limit is chosen and the limit off when a frame generation mode is chosen. The checks: unit tests, a self-test section, a `ui` section, and a live argument `--limit <fps>`.

**Tech Stack:** C++20, MSVC `/W4`, Qt 6 widgets, Direct3D 11 (unchanged), the repo's unit framework (`tests/check.h`), the app's own checks.

**Spec:** `docs/superpowers/specs/2026-11-18-frame-rate-limit-and-preview-design.md`, section "Plan 12: the frame rate limit". Every statement in it is binding; read it before starting a task. (Its plan 13 section, the preview window, is not part of this plan.)

## Global Constraints

- Work on branch `plan-12-frame-rate-limit`; never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20. LF line endings. Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Nothing under `obs-studio/` is touched; OBS headers only under `src/engine/`.
- Implementers do not run the live or first-run check. Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility`, `dist\bin\64bit\yavcu.ini`, `dist\bin\64bit\shader-cache` or `dist\bin\64bit\shader-cache-checks`.
- Values: the limit is 0 (off) or 1 to 240 fps. Presets: 10, 15, 20, 24, 30. The Custom dialog starts with the current limit, or 20 when the limit is off.
- Menu texts and access keys, exactly: `Frame Rate &Limit` (in the Video menu, right after `Frame &Generation`), entries `&Off`, `1&0 fps`, `1&5 fps`, `&20 fps`, `2&4 fps`, `&30 fps`, separator, `&Custom...`.
- Messages, exactly: `Frame rate limit 20 fps`, `Frame rate limit off`, `Frame rate limit 20 fps; frame generation off`; a frame generation entry's usual message followed by `; frame rate limit off` when it turned a limit off. The status field: `Limit: 20 fps` while a limit is on.
- The rule: a frame is due when its capture time is at or after the due time minus a quarter of the capture's frame interval; the due time then advances by 1/limit from the previous due time. The first frame, a forced frame (the sync test's gray frame) and a frame more than one limit step after the due time are shown and restart the due time at their capture time plus one step.
- The limit acts only while the output stage's applied frame generation is Off (defensive; the window keeps them exclusive).
- The program sends no announcement to a screen reader. Do not weaken or remove an existing check or tolerance; where this plan changes one, the step says why and what stays judged.
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A`; load-dependent `selftest`/`ui` lines (the generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, "no window of the check took the keyboard focus") may fail once: rerun that entry once and report both runs. Any other failing line is the implementer's.
- Commit messages end with `Co-Authored-By: Claude <model> <noreply@anthropic.com>` with the implementer's own model name.
- Comments in plain full sentences, tabs, the surrounding code's style. New files go into `src/CMakeLists.txt` / `tests/CMakeLists.txt` next to their neighbours.

### Commands (PowerShell, repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Reports: `build\app\selftest-report.txt`, `build\app\ui-check-report.txt`.
- Fast unit loop:
  ```powershell
  . .\scripts\env.ps1
  & $CMake --build build\app --config RelWithDebInfo --target yavcu_tests
  $env:PATH = "$PWD\dist\bin\64bit;$env:PATH"; .\build\app\tests\RelWithDebInfo\yavcu_tests.exe frame_limit
  ```
  (The argument filters tests by name prefix; run without it for all.)
- One ctest entry again: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^ui$' --output-on-failure`.

---

## File structure

| File | Task | Responsibility |
| --- | --- | --- |
| `src/core/frame_limit.h`, `.cpp` (new) | 1 | FrameLimiter (the drop rule), valid values, presets, texts. Pure. |
| `tests/test_frame_limit.cpp` (new) | 1 | Their unit tests. |
| `src/core/settings.h`, `.cpp`, `tests/test_settings.cpp` | 1 | `frame_rate_limit` in `[video]`; both set loads with frame generation Off. |
| `src/core/check_rules.h`, `.cpp`, `tests/test_check_rules.cpp` | 1 | `FrameCountFigures::limited` counts as reached. |
| `src/core/frame_stats.h`, `.cpp`, `tests/test_frame_stats.cpp` | 2 | `onLimited`, `StatsSnapshot::limited`. |
| `src/output/output_stage.h`, `.cpp` | 2 | `setFrameRateLimit`, the limiter in `run()`. |
| `src/app/selftest_limit.h`, `.cpp` (new), `src/app/selftest.cpp` | 2 | The self-test section. |
| `src/ui/frame_rate_limit_dialog.h`, `.cpp` (new) | 3 | Custom...'s dialog. |
| `src/ui/main_window.h`, `main_window_menus.cpp`, `main_window_video.cpp`, `main_window.cpp` | 3 | Submenu, exclusion, field text, start-up. |
| `src/app/ui_check_limit.cpp` (new), `ui_check_sections.h`, `ui_check.cpp` | 3, 4 | The `ui` section; the live check's limit. |
| `src/app/main.cpp`, `src/app/ui_check.h`, `scripts/run-check.ps1` | 4 | `--limit <fps>` / `-Limit`. |
| `HANDOFF.md` | 4 | Plan 12's paragraph, owner step 52, live runs to make. |

---

### Task 1: The rule, the setting and the frame-count rule (core)

**Files:** Create `src/core/frame_limit.h`, `src/core/frame_limit.cpp`, `tests/test_frame_limit.cpp`. Modify `src/CMakeLists.txt` (yavcu_core, after `core/shader_cache_format.*`), `tests/CMakeLists.txt` (after `test_shader_cache_format.cpp`), `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/core/check_rules.h`, `src/core/check_rules.cpp`, `tests/test_check_rules.cpp`.

**Interfaces (produces):**
```cpp
// src/core/frame_limit.h
namespace yavcu {
inline constexpr int kFrameLimitMax = 240;
inline constexpr std::array<int, 5> kFrameLimitPresets = {10, 15, 20, 24, 30};
inline constexpr int kFrameLimitCustomDefault = 20;
bool ValidFrameRateLimit(int fps);            // 0 or 1 to 240
bool IsFrameLimitPreset(int fps);             // one of kFrameLimitPresets
std::string FrameLimitMessage(int fps, bool framegen_turned_off); // see Global Constraints
std::string FrameLimitOffSuffix();            // "; frame rate limit off"
std::string FrameLimitFieldText(int fps);     // "Limit: 20 fps"
class FrameLimiter {
public:
	void setLimit(int fps);  // 0 or less: off. Any change restarts the due time.
	int limit() const { return fps_; }
	// Whether the frame with this capture time (the source's own clock) is shown. frame_interval_ns: the capture's frame
	// interval, 0 when not known (no tolerance then). force: shown whatever the due time, and the due time restarts from it.
	bool due(uint64_t capture_ts_ns, uint64_t frame_interval_ns, bool force = false);
private:
	int fps_ = 0;
	uint64_t step_ns_ = 0;
	uint64_t due_ns_ = 0; // 0: the next frame is shown and restarts it
};
}
// src/core/settings.h, struct Settings, after `bool vsync = true;`:
int frame_rate_limit = 0; // Video > Frame Rate Limit (core/frame_limit.h): 0 off, else 1 to 240 fps
// src/core/check_rules.h, struct FrameCountFigures, after `output_dropped`:
uint64_t limited = 0; // held back by the frame rate limit (plan 12): they reached the output
```

- [ ] **Step 1: Write the failing unit tests** (`tests/test_frame_limit.cpp`)

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <cstdint>
#include <string>
#include <vector>
#include "core/frame_limit.h"

using namespace yavcu;

namespace {
constexpr uint64_t kMs = 1'000'000;
constexpr uint64_t k60 = 16'666'667; // ns per frame at 60 fps

// Feeds `count` frames at 60 fps (times start at 1 s, plus jitter[k % jitter.size()] ns) and returns the indexes shown.
std::vector<int> Shown(FrameLimiter &limiter, int count, const std::vector<int64_t> &jitter = {0})
{
	std::vector<int> shown;
	for (int k = 0; k < count; ++k) {
		const uint64_t ts = 1000 * kMs + (uint64_t)k * k60 + (uint64_t)jitter[(size_t)k % jitter.size()];
		if (limiter.due(ts, k60))
			shown.push_back(k);
	}
	return shown;
}
} // namespace

TEST(frame_limit_values)
{
	CHECK(ValidFrameRateLimit(0));
	CHECK(ValidFrameRateLimit(1));
	CHECK(ValidFrameRateLimit(240));
	CHECK(!ValidFrameRateLimit(-1));
	CHECK(!ValidFrameRateLimit(241));
	CHECK(IsFrameLimitPreset(24));
	CHECK(!IsFrameLimitPreset(25));
	CHECK(!IsFrameLimitPreset(0));
}

TEST(frame_limit_texts)
{
	CHECK_EQ(FrameLimitMessage(20, false), std::string("Frame rate limit 20 fps"));
	CHECK_EQ(FrameLimitMessage(20, true), std::string("Frame rate limit 20 fps; frame generation off"));
	CHECK_EQ(FrameLimitMessage(0, false), std::string("Frame rate limit off"));
	CHECK_EQ(FrameLimitOffSuffix(), std::string("; frame rate limit off"));
	CHECK_EQ(FrameLimitFieldText(15), std::string("Limit: 15 fps"));
}

TEST(frame_limit_off_shows_every_frame)
{
	FrameLimiter limiter;
	CHECK_EQ(Shown(limiter, 60).size(), (size_t)60);
}

TEST(frame_limit_20_of_60_is_every_third_frame)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	const std::vector<int> shown = Shown(limiter, 60);
	CHECK_EQ(shown.size(), (size_t)20);
	for (size_t i = 0; i < shown.size(); ++i)
		CHECK_EQ(shown[i], (int)i * 3);
}

TEST(frame_limit_30_of_60_is_every_other_frame)
{
	FrameLimiter limiter;
	limiter.setLimit(30);
	const std::vector<int> shown = Shown(limiter, 60);
	CHECK_EQ(shown.size(), (size_t)30);
	for (size_t i = 0; i < shown.size(); ++i)
		CHECK_EQ(shown[i], (int)i * 2);
}

TEST(frame_limit_25_of_60_averages_25_with_gaps_of_two_and_three)
{
	FrameLimiter limiter;
	limiter.setLimit(25);
	const std::vector<int> shown = Shown(limiter, 600); // 10 seconds
	CHECK(shown.size() >= 249 && shown.size() <= 251);
	for (size_t i = 1; i < shown.size(); ++i) {
		const int gap = shown[i] - shown[i - 1];
		CHECK(gap == 2 || gap == 3);
	}
}

TEST(frame_limit_at_or_above_the_capture_rate_shows_every_frame)
{
	for (const int fps : {60, 61, 120, 240}) {
		FrameLimiter limiter;
		limiter.setLimit(fps);
		CHECK_EQ(Shown(limiter, 120).size(), (size_t)120);
	}
}

TEST(frame_limit_jitter_of_a_fifth_of_an_interval_keeps_every_third_frame)
{
	// Capture times within +-1/10 of an interval of their place (a spread of a fifth).
	const std::vector<int64_t> jitter = {0, 1'500'000, -1'600'000, 1'200'000, -1'000'000, 1'666'000, -1'666'000};
	FrameLimiter limiter;
	limiter.setLimit(20);
	const std::vector<int> shown = Shown(limiter, 120, jitter);
	CHECK_EQ(shown.size(), (size_t)40);
	for (size_t i = 0; i < shown.size(); ++i)
		CHECK_EQ(shown[i], (int)i * 3);
}

TEST(frame_limit_a_gap_restarts_without_a_burst)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	CHECK(limiter.due(1000 * kMs, k60));
	CHECK(!limiter.due(1000 * kMs + k60, k60));
	// One second without frames: the next frame is shown, and the following two are not (no catching up).
	CHECK(limiter.due(2000 * kMs, k60));
	CHECK(!limiter.due(2000 * kMs + k60, k60));
	CHECK(!limiter.due(2000 * kMs + 2 * k60, k60));
	CHECK(limiter.due(2000 * kMs + 3 * k60, k60));
}

TEST(frame_limit_a_new_limit_takes_effect_at_the_next_frame)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	CHECK(limiter.due(1000 * kMs, k60));
	CHECK(!limiter.due(1000 * kMs + k60, k60));
	limiter.setLimit(10);
	CHECK(limiter.due(1000 * kMs + 2 * k60, k60)); // restarted: shown
	for (int k = 3; k < 8; ++k)
		CHECK(!limiter.due(1000 * kMs + (uint64_t)k * k60, k60)); // the next 5 frames are not (100 ms steps)
	CHECK(limiter.due(1000 * kMs + 8 * k60, k60));
	limiter.setLimit(0);
	CHECK(limiter.due(1000 * kMs + 9 * k60, k60));
	CHECK(limiter.due(1000 * kMs + 10 * k60, k60));
}

TEST(frame_limit_a_forced_frame_is_shown_and_restarts_the_due_time)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	CHECK(limiter.due(1000 * kMs, k60));
	CHECK(limiter.due(1000 * kMs + k60, k60, true)); // the sync test's gray frame
	CHECK(!limiter.due(1000 * kMs + 2 * k60, k60));
	CHECK(!limiter.due(1000 * kMs + 3 * k60, k60));
	CHECK(limiter.due(1000 * kMs + 4 * k60, k60)); // three frames after the forced one
}
```

Add `test_frame_limit.cpp` to `tests/CMakeLists.txt` after `test_shader_cache_format.cpp`, and `core/frame_limit.h core/frame_limit.cpp` to yavcu_core after `core/shader_cache_format.h core/shader_cache_format.cpp` (move the closing parenthesis).

- [ ] **Step 2: Run them to see them fail**

Build `yavcu_tests` (Commands). Expected: the build fails, `core/frame_limit.h` not found.

- [ ] **Step 3: Write `src/core/frame_limit.h` and `.cpp`**

The header is the Interfaces block above with `#pragma once`, `#include <array>`, `<cstdint>`, `<string>` and a comment over each item. The implementation:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/frame_limit.h"
#include <algorithm>

namespace yavcu {

bool ValidFrameRateLimit(int fps)
{
	return fps >= 0 && fps <= kFrameLimitMax;
}

bool IsFrameLimitPreset(int fps)
{
	return std::find(kFrameLimitPresets.begin(), kFrameLimitPresets.end(), fps) != kFrameLimitPresets.end();
}

std::string FrameLimitMessage(int fps, bool framegen_turned_off)
{
	if (fps <= 0)
		return "Frame rate limit off";
	return "Frame rate limit " + std::to_string(fps) + " fps" + (framegen_turned_off ? "; frame generation off" : "");
}

std::string FrameLimitOffSuffix()
{
	return "; frame rate limit off";
}

std::string FrameLimitFieldText(int fps)
{
	return "Limit: " + std::to_string(fps) + " fps";
}

void FrameLimiter::setLimit(int fps)
{
	fps_ = fps > 0 ? fps : 0;
	step_ns_ = fps_ ? 1'000'000'000ull / (uint64_t)fps_ : 0;
	due_ns_ = 0;
}

bool FrameLimiter::due(uint64_t capture_ts_ns, uint64_t frame_interval_ns, bool force)
{
	if (fps_ == 0)
		return true;
	// The first frame, a forced one, and one more than a step after the due time (a gap in the capture, or a limit at or
	// above the capture rate) are shown and restart the due time, so nothing is caught up in a burst.
	if (force || due_ns_ == 0 || capture_ts_ns > due_ns_ + step_ns_) {
		due_ns_ = capture_ts_ns + step_ns_;
		return true;
	}
	// A quarter of the capture's interval absorbs jitter in the capture times.
	if (capture_ts_ns + frame_interval_ns / 4 < due_ns_)
		return false;
	// From the previous due time, not from this frame's time: the average rate stays exact on uneven ratios.
	due_ns_ += step_ns_;
	return true;
}

} // namespace yavcu
```

- [ ] **Step 4: Run the unit tests** — `yavcu_tests.exe frame_limit`. Expected: every `frame_limit_*` test passes.

- [ ] **Step 5: The setting** (`settings.h`, `settings.cpp`, `tests/test_settings.cpp`)

Failing tests first, appended to `tests/test_settings.cpp`:

```cpp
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
	CHECK_EQ(s.frame_rate_limit, 240);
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
```

Then the code. `settings.h`: the field from the Interfaces block. `settings.cpp`:
- the file's header comment line for `[video]` (around line 33) gains `frame_rate_limit: 0 (off) or 1 to 240 frames a second; frame generation is off while it is set.` before the crop keys;
- save: `put("frame_rate_limit", QString::number(s.frame_rate_limit));` right after `put("vsync", yes(s.vsync));`;
- load: after `s.vsync = r.flag(QStringLiteral("video.vsync"), s.vsync);`:
  ```cpp
	s.frame_rate_limit = (int)r.integer(QStringLiteral("video.frame_rate_limit"), s.frame_rate_limit, 0, kFrameLimitMax);
  ```
  and, at the end of the load (after every key is read, before the function returns `Loaded`):
  ```cpp
	// The frame rate limit and frame generation are exclusive (plan 12): a file that sets both (edited by hand) keeps the limit.
	if (s.frame_rate_limit > 0 && s.framegen_mode != FrameGenMode::Off) {
		warnings->append(QStringLiteral("video.frame_rate_limit=%1 and framegen.mode=%2: they are exclusive; frame generation is off")
					 .arg(s.frame_rate_limit)
					 .arg(QString::fromLatin1(FrameGenModeName(s.framegen_mode))));
		s.framegen_mode = FrameGenMode::Off;
	}
  ```
  (`warnings` is the same pointer the other `warnings->append` calls of this function use; include `core/frame_limit.h`.)

Run `yavcu_tests.exe settings`. Expected: all pass (the existing ones too).

- [ ] **Step 6: The frame-count rule** (`check_rules.h`, `.cpp`, `tests/test_check_rules.cpp`)

Failing test first, appended to `tests/test_check_rules.cpp` (it uses that file's `Live(fps, hz, seconds, presented, output_dropped)`, `Find` and `Contains` helpers):

```cpp
TEST(frame_rule_frames_held_back_by_the_limit_reached_the_output)
{
	// 60 fps capture limited to 20 on a 60 Hz monitor for 60 s: 1200 presented, 2400 held back.
	FrameCountFigures f = Live(60, 60, 60, 1200, 0);
	f.limited = 2400;
	const auto lines = JudgeFrameCounts(f, "");
	Print(lines);
	CHECK_EQ(Count(lines, RuleLine::Kind::Fail), 0);
	CHECK(Contains(Find(lines, "frames that reached the output").text,
		       "3600 of 3600 expected (1200 presented, 0 dropped by the output, 2400 held back by the frame rate limit)"));
}
```

Code: `const uint64_t reached = f.presented + f.output_dropped + f.limited;` and in the text of rule 2, after `std::to_string(f.output_dropped) + " dropped by the output"`, add `+ (f.limited ? ", " + std::to_string(f.limited) + " held back by the frame rate limit" : std::string())`. The text without a limit stays as it is (the existing tests check it). Update the comment of rule 2 in `check_rules.h`: "presented plus dropped by the output plus held back by the frame rate limit".

Run `yavcu_tests.exe` (all). Expected: all pass.

- [ ] **Step 7: Commit**

```bash
git add src/core/frame_limit.h src/core/frame_limit.cpp tests/test_frame_limit.cpp src/CMakeLists.txt tests/CMakeLists.txt src/core/settings.h src/core/settings.cpp tests/test_settings.cpp src/core/check_rules.h src/core/check_rules.cpp tests/test_check_rules.cpp
git commit -m "Frame rate limit: the drop rule, the setting and the frame-count rule"
```

---

### Task 2: The output stage and the self-test

**Files:** Modify `src/core/frame_stats.h`, `src/core/frame_stats.cpp`, `tests/test_frame_stats.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/app/selftest.cpp`, `src/CMakeLists.txt` (the yavcu executable's sources, next to `app/selftest_sync.*`). Create `src/app/selftest_limit.h`, `src/app/selftest_limit.cpp`.

**Interfaces:**
- Consumes: `FrameLimiter` (Task 1).
- Produces:
```cpp
// frame_stats.h: StatsSnapshot, after `uint64_t dropped = 0;`
uint64_t limited = 0; // frames held back by the frame rate limit (plan 12): neither presented nor dropped
// FrameStats
void onLimited(uint64_t count);
// output_stage.h, OutputStage, public, after setVsync:
// Video > Frame Rate Limit (plan 12): 0 off, else at most fps new pictures a second (core/frame_limit.h). Any thread; the
// output thread applies it at its next frame. It acts only while the applied frame generation is Off.
void setFrameRateLimit(int fps);
// selftest_limit.h
namespace yavcu::selftest { void CheckFrameRateLimit(OutputStage &stage); }
```

- [ ] **Step 1: Failing stats test** (append to `tests/test_frame_stats.cpp`)

```cpp
TEST(frame_stats_limited_frames_are_counted_apart)
{
	yavcu::FrameStats stats;
	stats.onLimited(2);
	stats.onLimited(3);
	stats.onDropped(1);
	const yavcu::StatsSnapshot s = stats.snapshot(0);
	CHECK_EQ(s.limited, (uint64_t)5);
	CHECK_EQ(s.dropped, (uint64_t)1);
	CHECK_EQ(s.presented, (uint64_t)0);
}
```

Build; expected failure: `onLimited` is not a member. Then add `uint64_t limited_ = 0;` beside `dropped_`, `void FrameStats::onLimited(uint64_t count) { limited_ += count; }` beside `onDropped`, and `s.limited = limited_;` beside `s.dropped = dropped_;`. If `FrameStats` has a reset that clears `dropped_`, clear `limited_` there too. Run `yavcu_tests.exe frame_stats`: passes.

- [ ] **Step 2: The output stage**

`output_stage.h`: include `core/frame_limit.h`; the public `setFrameRateLimit` above; private members (with the output thread's other members):
```cpp
	std::atomic<int> frame_limit_{0};  // setFrameRateLimit; read by the output thread
	int applied_frame_limit_ = 0;      // output thread
	FrameLimiter limiter_;             // output thread
```
`output_stage.cpp`:
```cpp
void OutputStage::setFrameRateLimit(int fps)
{
	frame_limit_ = ValidFrameRateLimit(fps) ? fps : 0;
	SetEvent(static_cast<HANDLE>(wake_)); // applied at the next pass, not at the next frame's wait
}
```
(Use the same wake call the other setters use, for example `setVsync`; if they set a flag without waking, do as they do.)

In `run()`, the pop loop (the `while (source_.pop(&message))` block) also notes a sync mark: declare `bool sync_mark_popped = false;` before the loop and set it inside the loop with `if (message.sync_mark) sync_mark_popped = true;`. Then replace the block that starts `if (popped) {` (the one that calls `addDropped(popped - 1)` and `presenter_->acquire(newest.slot)`) with:

```cpp
		if (popped) {
			popped_ns = NowNs();
			if (popped > 1)
				addDropped(popped - 1);
			// The frame rate limit (plan 12): the newest frame is shown only when it is due. One that is not is neither copied
			// nor presented (the screen keeps its picture) and counts as limited, not as dropped. Only without frame generation;
			// the sync test's gray frame is always due, so the test can see it on the screen.
			const int limit = frame_limit_.load();
			if (limit != applied_frame_limit_) {
				applied_frame_limit_ = limit;
				limiter_.setLimit(limit);
			}
			const bool limiting = limit > 0 && applied_kind_ == GenerationKind::Off && !adaptive_running_;
			const bool held_back = limiting && !limiter_.due(newest.capture_ts_ns, captureIntervalNs(), sync_mark_popped);
			if (held_back) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onLimited(1);
			} else if (!needs_rebuild) {
				if (newest.ring_generation != opened_generation_)
					openCurrentRing();
				new_frame = newest.ring_generation == opened_generation_ && presenter_->acquire(newest.slot);
			}
			acquired_ns = NowNs();
			if (new_frame)
				draw = true;
			else if (!held_back)
				addDropped(1);
		}
```

Keep the existing comment above the pop loop and update its last sentence to: "Every popped frame is counted exactly once: presented, dropped, or held back by the frame rate limit." `captureIntervalNs()` is the stage's own median of the capture intervals (it takes `stats_mutex_` itself: call it outside any lock, as above). Nothing else in `run()` changes: with no new frame and no redraw the pass ends at `if (!draw || needs_rebuild)`, so nothing is presented, and a redraw presents the presenter's current (last shown) picture as before.

- [ ] **Step 3: The self-test section** (`src/app/selftest_limit.h`, `.cpp`)

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class OutputStage;
namespace selftest {
// The frame rate limit (plan 12) on the 30 fps test pattern: 10 fps presents about 10 frames a second, evenly; 30 and 60
// present every frame; the held-back frames are counted as limited, not as dropped or lost. Leaves the limit off.
void CheckFrameRateLimit(OutputStage &stage);
} // namespace selftest
} // namespace yavcu
```

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_limit.h"
#include <cstdio>
#include "app/selftest_common.h"
#include "core/frame_stats.h"
#include "output/output_stage.h"

namespace yavcu::selftest {

void CheckFrameRateLimit(OutputStage &stage)
{
	char line[512];
	stage.setFrameRateLimit(10);
	PumpFor(500); // the limit applies from the next frame
	const StatsSnapshot before = stage.stats();
	PumpFor(3000);
	const StatsSnapshot after = stage.stats();
	const uint64_t presented = after.presented - before.presented;
	const uint64_t limited = after.limited - before.limited;
	const uint64_t dropped = after.dropped - before.dropped;
	std::snprintf(line, sizeof(line),
		      "frame rate limit 10 on the 30 fps pattern, 3 s: %llu presented, %llu held back, %llu dropped, %.1f fps, "
		      "jitter %.2f ms",
		      (unsigned long long)presented, (unsigned long long)limited, (unsigned long long)dropped, after.fps,
		      after.jitter_ms);
	Line(line);
	Check(presented >= 27 && presented <= 33, "a limit of 10 presents 9 to 11 frames a second (27 to 33 in 3 s)");
	Check(limited >= 50, "the frames the limit holds back are counted as held back (at least 50 in 3 s)");
	Check(dropped <= 1, "the limit drops no frame at the output (at most 1 in 3 s)");
	Check(after.fps >= 9.0 && after.fps <= 11.0, "the output's rate reads 9 to 11 fps with a limit of 10");
	Check(after.jitter_ms <= 17.0, "the presents are evenly spaced (jitter at most one 60 Hz refresh, 17 ms)");

	for (const int limit : {30, 60}) {
		stage.setFrameRateLimit(limit);
		PumpFor(500);
		const StatsSnapshot a = stage.stats();
		PumpFor(2000);
		const StatsSnapshot b = stage.stats();
		std::snprintf(line, sizeof(line), "frame rate limit %d on the 30 fps pattern, 2 s: %llu presented, %llu held back", limit,
			      (unsigned long long)(b.presented - a.presented), (unsigned long long)(b.limited - a.limited));
		Line(line);
		std::snprintf(line, sizeof(line), "a limit of %d presents every frame of a 30 fps capture (at least 55 in 2 s, none held back)",
			      limit);
		Check(b.presented - a.presented >= 55 && b.limited == a.limited, line);
	}
	stage.setFrameRateLimit(0);
	PumpFor(500);
}

} // namespace yavcu::selftest
```

In `selftest.cpp`, include `app/selftest_limit.h` and call `CheckFrameRateLimit(stage);` right after `CheckCropAndVsync(stage);` (the test pattern is at 30 fps there). Add `app/selftest_limit.h app/selftest_limit.cpp` to the executable's sources in `src/CMakeLists.txt` next to `app/selftest_sync.*`.

- [ ] **Step 4: Build and run the self-test**

`.\build.bat`, or build and run only the self-test: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo; & $CTest --test-dir build\app -C RelWithDebInfo -R '^selftest$' --output-on-failure`. Expected: PASS, with the four new lines in `build\app\selftest-report.txt`, and the self-test's time still under its 240 s limit (it was 164 s; the section adds about 6 s). If a new line fails, read its printed figures before changing anything: a wrong count means the rule or the counting, not the tolerance.

- [ ] **Step 5: Commit**

```bash
git add src/core/frame_stats.h src/core/frame_stats.cpp tests/test_frame_stats.cpp src/output/output_stage.h src/output/output_stage.cpp src/app/selftest_limit.h src/app/selftest_limit.cpp src/app/selftest.cpp src/CMakeLists.txt
git commit -m "Frame rate limit in the output stage, with a self-test section"
```

---

### Task 3: The window and the `ui` section

**Files:** Create `src/ui/frame_rate_limit_dialog.h`, `.cpp`, `src/app/ui_check_limit.cpp`. Modify `src/ui/main_window.h`, `src/ui/main_window_menus.cpp`, `src/ui/main_window_video.cpp`, `src/ui/main_window.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt` (the dialog next to `ui/target_frame_rate_dialog.*`, the section next to `app/ui_check_framegen.cpp`).

**Interfaces:**
- Consumes: Task 1's `core/frame_limit.h`, `Settings::frame_rate_limit`; Task 2's `OutputStage::setFrameRateLimit`, `StatsSnapshot::limited`.
- Produces:
```cpp
// ui/frame_rate_limit_dialog.h
class FrameRateLimitDialog : public QDialog {
	Q_OBJECT
public:
	FrameRateLimitDialog(int fps, QWidget *parent); // fps: the current limit; 0 starts the field at kFrameLimitCustomDefault
	int fps() const;                                // 1 to 240
};
// main_window.h, public, beside applyTargetFpsForCheck:
// Video > Frame Rate Limit: what an entry or Custom...'s OK does (settings, output stage, ticks, field, message, save).
void applyFrameRateLimitForCheck(int fps) { applyFrameRateLimit(fps); }
// private:
void applyFrameRateLimit(int fps);
void syncFrameLimitActions();   // ticks the entry of settings_.frame_rate_limit (Custom... for a value that is no preset)
void syncFrameGenActions();     // ticks the Frame Generation entry of settings_.framegen_mode
// ui_check_sections.h
void CheckFrameRateLimit(MainWindow &window);
```
Action object names: `frameRateLimit` (the submenu), `frameLimit0` (Off), `frameLimit10`, `frameLimit15`, `frameLimit20`, `frameLimit24`, `frameLimit30`, `frameLimitCustom`. The dialog's spin box: `frameLimitFps`.

- [ ] **Step 1: Write the `ui` section first** (`src/app/ui_check_limit.cpp`; it will not build until Step 4)

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QDialogButtonBox>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/frame_stats.h"
#include "core/settings.h"
#include "ui/frame_rate_limit_dialog.h"
#include "ui/main_window.h"

using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {
QAction *Entry(MainWindow &window, const char *name)
{
	return window.findChild<QAction *>(QString::fromLatin1(name));
}
bool OnlyTicked(MainWindow &window, const char *name)
{
	static const char *const names[] = {"frameLimit0",  "frameLimit10", "frameLimit15",    "frameLimit20",
					    "frameLimit24", "frameLimit30", "frameLimitCustom"};
	for (const char *n : names) {
		QAction *a = Entry(window, n);
		if (!a || a->isChecked() != (QString::fromLatin1(n) == QString::fromLatin1(name)))
			return false;
	}
	return true;
}
} // namespace

void CheckFrameRateLimit(MainWindow &window)
{
	// The submenu: its place right after Frame Generation, its entries in order, their access keys.
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *limit_menu = window.findChild<QMenu *>(QStringLiteral("frameRateLimit"));
	Check(video && limit_menu, "Video > Frame Rate Limit exists");
	if (!video || !limit_menu)
		return;
	QStringList video_entries = EntryTexts(*video);
	const int gen_at = video_entries.indexOf(QStringLiteral("Frame &Generation"));
	Check(gen_at >= 0 && video_entries.value(gen_at + 1) == QStringLiteral("Frame Rate &Limit"),
	      "Frame Rate Limit follows Frame Generation in the Video menu, with the access key L");
	QStringList keys;
	Check(UniqueKeys(video_entries, &keys), "the Video menu's access keys are unique with Frame Rate Limit");
	const QStringList entries = EntryTexts(*limit_menu);
	Line(QStringLiteral("Frame Rate Limit entries: %1").arg(WithoutAmpersand(entries).join(QStringLiteral(" | "))));
	Check(entries == QStringList({"&Off", "1&0 fps", "1&5 fps", "&20 fps", "2&4 fps", "&30 fps", "&Custom..."}),
	      "Frame Rate Limit holds Off, 10, 15, 20, 24 and 30 fps and Custom..., with the design's access keys");
	Check(UniqueKeys(entries, &keys), "every Frame Rate Limit entry has an access key and no two share one");
	Check(OnlyTicked(window, "frameLimit0") && window.statusTexts().value(2) == QStringLiteral("Frame gen: off"),
	      "the check starts with the limit Off ticked and the field reading \"Frame gen: off\"");

	// 10 fps on the 30 fps test pattern.
	const int notices = window.messagesForCheck().size();
	Entry(window, "frameLimit10")->trigger();
	RunFor(500);
	const yavcu::StatsSnapshot before = window.stats();
	RunFor(3000);
	const yavcu::StatsSnapshot after = window.stats();
	const uint64_t presented = after.presented - before.presented;
	const uint64_t limited = after.limited - before.limited;
	Line(QStringLiteral("limit 10 on the 30 fps pattern, 3 s: %1 presented, %2 held back, status field \"%3\", messages: %4")
		     .arg(presented)
		     .arg(limited)
		     .arg(window.statusTexts().value(2), window.messagesForCheck().mid(notices).join(QStringLiteral(" | "))));
	Check(presented >= 27 && presented <= 33 && limited >= 50, "a limit of 10 presents 9 to 11 frames a second");
	Check(OnlyTicked(window, "frameLimit10") && window.settings().frame_rate_limit == 10,
	      "choosing 10 fps ticks it and sets the setting");
	Check(window.messagesForCheck().contains(QStringLiteral("Frame rate limit 10 fps")), "the message reads \"Frame rate limit 10 fps\"");
	Check(window.statusTexts().value(2) == QStringLiteral("Limit: 10 fps"), "the field reads \"Limit: 10 fps\"");

	// A frame generation entry turns the limit off; a limit turns frame generation off.
	QAction *always = Entry(window, "frameGen2");
	QAction *gen_off = Entry(window, "frameGen0");
	Check(always && gen_off, "Frame Generation's Off and Always x2 exist");
	if (!always || !gen_off)
		return;
	always->trigger();
	RunFor(300);
	const QString gen_message = window.messagesForCheck().value(window.messagesForCheck().size() - 1);
	Line(QStringLiteral("Always x2 with a limit on: message \"%1\", limit %2").arg(gen_message).arg(window.settings().frame_rate_limit));
	Check(OnlyTicked(window, "frameLimit0") && window.settings().frame_rate_limit == 0 &&
		      gen_message == QStringLiteral("Frame generation always x2; frame rate limit off"),
	      "choosing Always x2 turns the limit off, with the message \"Frame generation always x2; frame rate limit off\"");
	Entry(window, "frameLimit20")->trigger();
	RunFor(1000);
	const QString limit_message = window.messagesForCheck().value(window.messagesForCheck().size() - 1);
	Line(QStringLiteral("20 fps with Always x2 on: message \"%1\", frame generation active %2")
		     .arg(limit_message, check::YesNo(window.frameGenerationActive())));
	Check(gen_off->isChecked() && window.settings().framegen_mode == yavcu::FrameGenMode::Off &&
		      !window.frameGenerationActive() && limit_message == QStringLiteral("Frame rate limit 20 fps; frame generation off"),
	      "choosing 20 fps turns frame generation off, with the message \"Frame rate limit 20 fps; frame generation off\"");
	Check(OnlyTicked(window, "frameLimit20") && window.statusTexts().value(2) == QStringLiteral("Limit: 20 fps"),
	      "20 fps is ticked and the field reads \"Limit: 20 fps\"");

	// Custom...: the dialog's controls, and values through what its OK does.
	{
		FrameRateLimitDialog dialog(20, &window);
		QSpinBox *field = dialog.findChild<QSpinBox *>(QStringLiteral("frameLimitFps"));
		QDialogButtonBox *buttons = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
		Check(field && ok && cancel, "the Custom dialog has the field, OK and Cancel");
		if (field && ok && cancel) {
			Check(field->minimum() == 1 && field->maximum() == 240 && field->value() == 20,
			      "the field ranges from 1 to 240 and starts with the current limit");
			Check(field->accessibleName().contains(QStringLiteral("Frames per second")),
			      "the field's accessible name contains its label \"Frames per second\"");
			Check(ok->isDefault(), "OK is the Custom dialog's default button");
			Check(field->nextInFocusChain() == ok && ok->nextInFocusChain() == cancel,
			      "the Custom dialog's tab order is the field, OK, Cancel");
		}
		FrameRateLimitDialog empty(0, &window);
		QSpinBox *empty_field = empty.findChild<QSpinBox *>(QStringLiteral("frameLimitFps"));
		Check(empty_field && empty_field->value() == 20, "with the limit off, the field starts at 20");
	}
	window.applyFrameRateLimitForCheck(25);
	RunFor(200);
	Check(OnlyTicked(window, "frameLimitCustom") && window.statusTexts().value(2) == QStringLiteral("Limit: 25 fps"),
	      "a custom 25 ticks Custom... and the field reads \"Limit: 25 fps\"");
	window.applyFrameRateLimitForCheck(15);
	RunFor(200);
	Check(OnlyTicked(window, "frameLimit15"), "a custom value equal to a preset (15) ticks that preset");
	// Kept across a restart: the check's window does not write its settings file, so the round trip is made here (as the
	// scaling section does).
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
		yavcu::Settings loaded;
		const bool saved = dir.isValid() && yavcu::SaveSettings(path, window.settings());
		const bool read = saved && yavcu::LoadSettings(path, &loaded) == yavcu::LoadResult::Loaded;
		Check(read && loaded.frame_rate_limit == 15, "the limit is kept across a restart (the settings' round trip reads 15)");
	}

	Entry(window, "frameLimit0")->trigger();
	RunFor(500);
	Check(OnlyTicked(window, "frameLimit0") && window.settings().frame_rate_limit == 0 &&
		      window.statusTexts().value(2) == QStringLiteral("Frame gen: off") &&
		      window.messagesForCheck().value(window.messagesForCheck().size() - 1) == QStringLiteral("Frame rate limit off"),
	      "Off ends the limit: the setting 0, the field \"Frame gen: off\", the message \"Frame rate limit off\"");
}

} // namespace uicheck
```

`statusTexts()` gives the six status fields and `messagesForCheck()` every status bar message the window showed (both exist in `main_window.h`). In `ui_check_sections.h` add the declaration with a comment ("Video > Frame Rate Limit on the 30 fps test pattern: the submenu, ticks and access keys; 10 fps presents 9 to 11 frames a second; the exclusion with frame generation both ways and its messages; the Custom dialog; leaves the limit Off and frame generation Off."). In `ui_check.cpp`, call `uicheck::CheckFrameRateLimit(window);` in the test-pattern part right after `uicheck::CheckFrameGeneration(window);`.

- [ ] **Step 2: Build to see it fail** — expected: `ui/frame_rate_limit_dialog.h` not found, and no `applyFrameRateLimitForCheck`.

- [ ] **Step 3: The dialog** (`src/ui/frame_rate_limit_dialog.h`, `.cpp`), on the pattern of `TargetFrameRateDialog` without the radio buttons:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>

class QSpinBox;

// Video > Frame Rate Limit > Custom...: a number of frames per second, 1 to 240; OK and Cancel.
class FrameRateLimitDialog : public QDialog {
	Q_OBJECT
public:
	FrameRateLimitDialog(int fps, QWidget *parent); // the current limit; 0 starts the field at 20
	int fps() const;

private:
	QSpinBox *fps_;
};
```

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/frame_rate_limit_dialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include "core/frame_limit.h"

FrameRateLimitDialog::FrameRateLimitDialog(int fps, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Frame Rate Limit"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QFormLayout *form = new QFormLayout();
	fps_ = new QSpinBox(this);
	fps_->setObjectName(QStringLiteral("frameLimitFps"));
	fps_->setRange(1, yavcu::kFrameLimitMax);
	fps_->setSingleStep(1);
	fps_->setSuffix(tr(" fps"));
	fps_->setValue(fps > 0 ? fps : yavcu::kFrameLimitCustomDefault);
	// The name contains the visible label "Frames per second".
	fps_->setAccessibleName(tr("Frames per second, frame rate limit"));
	QLabel *label = new QLabel(tr("&Frames per second:"), this);
	label->setBuddy(fps_);
	form->addRow(label, fps_);
	layout->addLayout(form);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(fps_, ok);
	setTabOrder(ok, cancel);
	fps_->setFocus();
	fps_->selectAll();
}

int FrameRateLimitDialog::fps() const
{
	return fps_->value();
}
```

- [ ] **Step 4: The submenu, the exclusion and the field**

`main_window_menus.cpp`, right after the Frame Generation submenu's last line (the Target Frame Rate... `connect`) and before `aspect_action_ = video->addAction(...)`:

```cpp
	// Video > Frame Rate Limit (plan 12): at most N new pictures a second; exclusive with frame generation.
	QMenu *limit_menu = video->addMenu(tr("Frame Rate &Limit"));
	limit_menu->setObjectName(QStringLiteral("frameRateLimit"));
	QActionGroup *limit_group = new QActionGroup(limit_menu);
	limit_group->setExclusive(true);
	QAction *limit_off = limit_menu->addAction(tr("&Off"));
	limit_off->setObjectName(QStringLiteral("frameLimit0"));
	limit_off->setCheckable(true);
	limit_group->addAction(limit_off);
	connect(limit_off, &QAction::triggered, this, [this] { applyFrameRateLimit(0); });
	const QString preset_names[5] = {tr("1&0 fps"), tr("1&5 fps"), tr("&20 fps"), tr("2&4 fps"), tr("&30 fps")};
	for (int i = 0; i < 5; ++i) {
		const int fps = kFrameLimitPresets[(size_t)i];
		QAction *preset = limit_menu->addAction(preset_names[i]);
		preset->setObjectName(QStringLiteral("frameLimit%1").arg(fps));
		preset->setCheckable(true);
		limit_group->addAction(preset);
		connect(preset, &QAction::triggered, this, [this, fps] { applyFrameRateLimit(fps); });
	}
	limit_menu->addSeparator();
	QAction *limit_custom = limit_menu->addAction(tr("&Custom..."));
	limit_custom->setObjectName(QStringLiteral("frameLimitCustom"));
	limit_custom->setCheckable(true); // ticked while a value that is no preset is in effect
	limit_custom->setStatusTip(tr("Choose any frame rate limit from 1 to 240 frames a second."));
	limit_group->addAction(limit_custom);
	connect(limit_custom, &QAction::triggered, this, [this] {
		FrameRateLimitDialog dialog(settings_.frame_rate_limit, this);
		if (dialog.exec() == QDialog::Accepted && dialog.fps() != settings_.frame_rate_limit)
			applyFrameRateLimit(dialog.fps());
		else
			syncFrameLimitActions(); // the group ticked Custom... on the click: put the tick back
	});
	limit_menu->setStatusTip(tr("Show at most this many new pictures a second. Turns frame generation off."));
	syncFrameLimitActions();
```

Includes: `ui/frame_rate_limit_dialog.h`, `core/frame_limit.h`.

`main_window_video.cpp`:

```cpp
void MainWindow::syncFrameLimitActions()
{
	const int fps = settings_.frame_rate_limit;
	const QString name = fps <= 0              ? QStringLiteral("frameLimit0")
			     : IsFrameLimitPreset(fps) ? QStringLiteral("frameLimit%1").arg(fps)
						       : QStringLiteral("frameLimitCustom");
	if (QAction *action = findChild<QAction *>(name))
		action->setChecked(true);
}

void MainWindow::syncFrameGenActions()
{
	static const char *const names[6] = {"frameGen0", "frameGen1", "frameGen2", "frameGen3", "frameGen4", "frameGen5"};
	// The object names follow FrameGenMode's values: Off 0, Auto 1, Always 2, Adaptive 3, X3 4, X4 5.
	if (QAction *action = findChild<QAction *>(QString::fromLatin1(names[(int)settings_.framegen_mode])))
		action->setChecked(true);
}

void MainWindow::applyFrameRateLimit(int fps)
{
	fps = ValidFrameRateLimit(fps) ? fps : 0;
	const bool gen_turned_off = fps > 0 && settings_.framegen_mode != FrameGenMode::Off;
	settings_.frame_rate_limit = fps;
	if (gen_turned_off) {
		settings_.framegen_mode = FrameGenMode::Off;
		frame_gen_failed_ = false;
		syncFrameGenActions();
	}
	if (stage_)
		stage_->setFrameRateLimit(fps);
	syncFrameLimitActions();
	updateFrameGeneration(); // also the field's text
	feedback(QString::fromStdString(FrameLimitMessage(fps, gen_turned_off)));
	scheduleSave();
}
```

(Check the `frameGen%1` object names in `main_window_menus.cpp` against FrameGenMode before relying on the table: Off/Auto/Always are `frameGen0..2` in the loop, Adaptive is `frameGen3`, x3 `frameGen4`, x4 `frameGen5`.)

In `applyFrameGenMode(FrameGenMode mode)`, at its start:
```cpp
	// The limit and frame generation are exclusive (plan 12): a frame generation entry turns the limit off.
	const bool limit_turned_off = mode != FrameGenMode::Off && settings_.frame_rate_limit > 0;
	if (limit_turned_off) {
		settings_.frame_rate_limit = 0;
		if (stage_)
			stage_->setFrameRateLimit(0);
		syncFrameLimitActions();
	}
```
and its `feedback(...)` call's text gets `+ (limit_turned_off ? QString::fromStdString(FrameLimitOffSuffix()) : QString())` (wrap the existing conditional expression in parentheses and append). `applyTargetFps` does not touch the limit.

`frameGenerationText()`: before the final `return`, add
```cpp
	if (settings_.frame_rate_limit > 0)
		return QString::fromStdString(FrameLimitFieldText(settings_.frame_rate_limit));
```
(after the `frame_gen_failed_` and `frame_gen_wanted_` branches: with a limit on, frame generation is off, so those do not apply).

`main_window.cpp`, where the stage gets the settings at start (`stage_->setVsync(settings_.vsync);`): add `stage_->setFrameRateLimit(settings_.frame_rate_limit);`. If the window creates its stage again anywhere (search for other `stage_->setVsync(settings_.vsync)` calls), add it there too.

`main_window.h`: the declarations of the Interfaces block. `src/CMakeLists.txt`: the dialog and `app/ui_check_limit.cpp`.

- [ ] **Step 5: Build and run the `ui` check**

`.\build.bat` (or build, then `& $CTest ... -R '^ui$' --output-on-failure`). Expected: PASS, with the new section's lines in `build\app\ui-check-report.txt`; the `ui` check stays within its time limit (it was 157 s; the section adds about 7 s). `ui_check_video.cpp` checks the Video menu's entries exactly ("Video holds Frame Generation, Keep Aspect Ratio, VSync, Crop... and Scaling, in this order"): add `QStringLiteral("Frame Rate Limit")` after `QStringLiteral("Frame Generation")` in its expected list and make the check's text "Video holds Frame Generation, Frame Rate Limit, Keep Aspect Ratio, VSync, Crop... and Scaling, in this order" (a new entry, not a weaker check).

- [ ] **Step 6: Commit**

```bash
git add src/ui/frame_rate_limit_dialog.h src/ui/frame_rate_limit_dialog.cpp src/ui/main_window.h src/ui/main_window_menus.cpp src/ui/main_window_video.cpp src/ui/main_window.cpp src/app/ui_check_limit.cpp src/app/ui_check_sections.h src/app/ui_check.cpp src/app/ui_check_video.cpp src/CMakeLists.txt
git commit -m "Video > Frame Rate Limit: presets, Custom..., exclusive with frame generation; ui section"
```

---

### Task 4: The live check's limit and HANDOFF

**Files:** Modify `src/app/main.cpp`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `scripts/run-check.ps1`, `HANDOFF.md`.

**Interfaces:**
- Consumes: everything above.
- Produces: `--live-check <report> <seconds> [device] [fps] [mode] [display] [filter] [target] [--limit <fps>] [--sync-test]`; `scripts\run-check.ps1 -Mode live ... -Limit <fps>`; `UiCheckOptions::frame_rate_limit` (int, 0 = none).

- [ ] **Step 1: `main.cpp`**

Right after the `--sync-test` block at the top of `main()` (which takes the last argument off), take `--limit <fps>` off the end the same way, before the positional arguments are read:

```cpp
	// --limit <fps> (plan 12): only with --live-check, after the positional arguments and before --sync-test; taken off here.
	int frame_rate_limit = 0;
	if (argc >= 6 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 2]) == "--limit") {
		const std::string text = argv[argc - 1];
		const bool digits = !text.empty() && text.size() <= 3 &&
				    std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
		frame_rate_limit = digits ? std::stoi(text) : 0;
		if (frame_rate_limit < 1 || frame_rate_limit > 240) {
			std::fprintf(stderr, "The frame rate limit %s is not a whole number from 1 to 240.\n", argv[argc - 1]);
			PrintUsage();
			return 2;
		}
		argc -= 2;
	}
```

After the frame generation mode is parsed (`yavcu::FrameGenMode framegen ...`):
```cpp
	if (frame_rate_limit > 0 && framegen != yavcu::FrameGenMode::Off) {
		std::fprintf(stderr, "--limit and frame generation are exclusive: give the mode off (or none) with --limit.\n");
		PrintUsage();
		return 2;
	}
```
Then `options.frame_rate_limit = frame_rate_limit;` beside `options.sync_test = sync_test;`. Update `PrintUsage`'s live-check line to `... [target fps] [--limit <fps>] [--sync-test]`.

- [ ] **Step 2: `ui_check.h` and `ui_check.cpp`**

`UiCheckOptions`, after `target_fps`: 
```cpp
	// Live only: the window's frame rate limit (Settings::frame_rate_limit), 0 = none (plan 12); exclusive with frame generation.
	int frame_rate_limit = 0;
```
`ui_check.cpp`, where the live settings are set (`settings.framegen_target_fps = options.target_fps;`): add `settings.frame_rate_limit = options.frame_rate_limit;`. Where the frame-count figures are filled (`figures.output_dropped = stage_dropped;`): add `figures.limited = <the window's limited count over the same period>`, read the same way `stage_dropped` is read (the difference of `stats().limited` between the period's start and end snapshots; find where `stage_dropped` is computed and do the same for `limited`). The existing line `"30 seconds: ... handed off, ... presented, ... dropped"` gains `, N held back by the limit` only when `options.frame_rate_limit > 0`.

After the frame-count rule's `check::Report(...)`, for a live run with a limit:
```cpp
	if (options.live && options.frame_rate_limit > 0) {
		// The shown rate: real frames presented over the counted time (from the first picture or the period's start).
		const double shown_fps = counted_s > 0.0 ? (double)presented / counted_s : 0.0;
		const double capture_fps = window.captureIntervalNs() ? 1e9 / (double)window.captureIntervalNs() : 0.0;
		Line(QStringLiteral("frame rate limit: %1 fps; shown %2 fps of a %3 fps capture; %4 frames held back")
			     .arg(options.frame_rate_limit)
			     .arg(shown_fps, 0, 'f', 2)
			     .arg(capture_fps, 0, 'f', 2)
			     .arg(limited));
		if (capture_fps > 0.0 && options.frame_rate_limit < capture_fps * 0.97)
			Check(std::abs(shown_fps - options.frame_rate_limit) <= options.frame_rate_limit * 0.05,
			      QStringLiteral("with a limit of %1 fps the shown rate is within 5 %% of it").arg(options.frame_rate_limit));
		else
			Line(QStringLiteral("the limit is at or above the capture rate: every frame is shown, the rate is not judged"));
	}
```
(`counted_s` and `presented` are the values given to `figures`; hoist `counted_s` out of the figures block if it is local to it.) The status field check (`if (!options.live || options.framegen == yavcu::FrameGenMode::Off) Check(status[2] == "Frame gen: off" ...)`) becomes: with a live limit, `Check(status[2] == QStringLiteral("Limit: %1 fps").arg(options.frame_rate_limit), "the frame generation field reads \"Limit: N fps\"")`; otherwise as before. The report's header line that prints the mode (around `FrameGenModeName(options.framegen)`) also prints `limit N fps` when one is given.

- [ ] **Step 3: `scripts/run-check.ps1`**

A parameter `[int]$Limit = 0` with `$limitGiven = $PSBoundParameters.ContainsKey('Limit')`. Refuse (exit 4, the script's other refusal texts as the model) when `-Limit` is given outside the live mode, outside 1 to 240, or with `-FrameGen` other than `off`: "-Limit applies to the live mode only, takes 1 to 240, and needs frame generation off (no -FrameGen, or -FrameGen off). The check was not started." In the `'live'` switch, before the `--sync-test` line: `if ($limitGiven) { $arguments += '--limit'; $arguments += [string]$Limit }`. Add the usage line to the header comment: `#   ... -Mode live ... [-Limit <fps>]: the window's frame rate limit, 1 to 240; frame generation off.`

- [ ] **Step 4: Build and run the checks** — `.\build.bat`. Expected: no warning; `unit`, `selftest`, `ui`, `frc` pass; `engine` fails on its sound-device line only. Then a refusal test of the script (it does not start the card): `scripts\run-check.ps1 -Mode live -Fps 60 -FrameGen x3 -Limit 20` must print the refusal and exit 4; `scripts\run-check.ps1 -Mode ui -Limit 20` likewise. Do not run a live check.

- [ ] **Step 5: HANDOFF.md**

- A plan 12 paragraph after the plan 11 paragraph at the top: what the owner gets (the spec's "What the owner gets"), the files, the figures the self-test and the `ui` section printed in this task's build (copy them from the reports), and "not merged".
- Owner step 52 at the end of "For the owner to check": "Video > Frame Rate Limit (Alt+D, L): choose 20 fps with a game on the console: the picture changes about 20 times a second, the status bar reads "Limit: 20 fps". Try 10, 15, 24, 30 and Custom... (for example 12): which one ghosts least on each e-ink monitor? Choose a frame generation mode: the limit turns off (the message says so); choose a limit again: frame generation turns off. Report what you saw."
- A section "Live runs of plan 12 (for the controller)", before "Next plans, in order": the controller runs, with the console on and a game in motion, `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Limit 20 -Report build\plan12\live-limit-20.txt`, the same with `-Limit 25` (`live-limit-25.txt`) and with `-Display 2 -Limit 20` (`live-limit-20-42.txt`, the 42 Hz panel); what to read: the `frame rate limit:` line (shown within 5 % of the limit), the frame-count lines (no loss before or at the output), the saved picture (the game).
- In "Next plans, in order": plan 13 is the preview window (same spec, section "Plan 13").

- [ ] **Step 6: Commit**

```bash
git add src/app/main.cpp src/app/ui_check.h src/app/ui_check.cpp scripts/run-check.ps1 HANDOFF.md
git commit -m "Live check: --limit / -Limit; HANDOFF for plan 12"
```
