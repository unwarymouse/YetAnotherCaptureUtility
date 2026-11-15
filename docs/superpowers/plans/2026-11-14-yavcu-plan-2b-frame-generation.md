# Built-in Frame Generation (AMD AMF FRC on Direct3D 11) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let the owner turn on frame generation (Off / Auto / Always x2) so a 30 fps capture is shown at 60 fps on a 60 Hz monitor, with the sound delayed by the video path's measured added delay and a manual Sync Offset.

**Architecture:** A new `AmfFrc` class wraps AMD's frame rate conversion on the presenter's own Direct3D 11 device ("submit twice", the method the probe proved). `D3D11Presenter` owns it: on each new source frame it produces an in-between frame, and `OutputStage` presents the in-between frame and then the real frame, each for one vertical blank (`Present(1)` paces them). Pure logic (when generation is active, the statistics) lives in `core/` with unit tests. `MainWindow` decides each 250 ms whether generation should be on, shows it in the status bar, and sets the audio delay in the engine.

**Tech Stack:** C++20, Qt 6.11, Direct3D 11, AMD AMF 1.5 headers in `third_party/amf` (fetched by `scripts/fetch-amf.ps1`), libobs 33.0.1, the repo's own `tests/check.h` harness.

Spec: `docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md`, piece B. Probe results: `docs/notes/frc-probe-results.md`.

## Global Constraints

- Setting `framegen.mode` = `off` (default), `auto` or `always`; View menu item "Frame Generation" (Off, Auto, Always x2), saved at once, announced. Stored in `yavcu.ini` (`[framegen] mode=`).
- `auto`: x2 only when the capture rate is at most half the monitor's refresh rate (30 fps on 60 Hz gives 60 fps); at a higher capture rate it does nothing. `always`: always x2, even above the monitor rate (the output then drops frames, by design). The monitor rate is that of the display the window is on, re-read when the window moves.
- AMD frame rate conversion `FRC_x2_PRESENT`, profile high, fallback off, through the app's own device and textures; "submit twice" (each input submitted twice; the in-between frame is the first output of the second submission); about 2.82 ms per input.
- If AMF is missing or fails, the mode falls back to Off for that session with a status message and an announcement; nothing else changes.
- With generation active, output is paced to the vertical blank: every real frame and every in-between frame is shown for one refresh, none dropped. With generation Off, the output keeps the newest-frame-only behaviour.
- Audio: when generation is active the audio delay is the video path's measured added delay (the time the real frame waits behind its in-between frame); Audio > Sync Offset... is a manual correction in milliseconds on top, saved as `audio.sync_offset_ms`; positive delays the sound.
- Measures: output fps (all presents), present-interval jitter, delay from engine pickup to present, dropped, generated frames; shown in the status bar and read by View > Announce Status. The status bar keeps its six fields; the frame generation field reads `Frame gen: off` when off.
- Live-check targets with generation active: added delay at most 33 ms on top of the 25 ms Off limit, generator at most 8 ms per frame, present-interval jitter at most 2 ms standard deviation (when the monitor rate is at least twice the capture rate), no lost frames.
- Direct3D 11 only. No Direct3D 12 or 10 presenter, no driver-assisted mode, no filter windows in this plan.
- Build with no compiler warnings at /W4. Unit tests (`unit`), `selftest`, `ui` and the new `frc` ctest entry pass; the `engine` entry fails on a pre-existing WASAPI error (`audio_monitor_init_wasapi` 8889000A) unrelated to this plan and is reported as it is.
- Check modes never touch the owner's `yavcu.ini`; they use temporary folders.
- Commit messages end with: `Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>`

## Commands used in the steps

Unit tests only (PowerShell, repo root):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -Command ". scripts\env.ps1; & $CMake --build build\app --config $Config --target yavcu_tests; if ($LASTEXITCODE) { exit 1 }; & $CTest --test-dir build\app -C $Config -R unit --output-on-failure"
```

Everything (configure, build, all ctest entries, about 2 minutes): `.\build.bat` from PowerShell.

The AMF headers are in `third_party\amf` (ignored by git). If `third_party\amf\amf\public\include\components\FRC.h` is missing, run `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-amf.ps1` once.

## File structure

- Create `src/core/framegen.h`, `src/core/framegen.cpp`: the mode, and when generation is active (pure).
- Modify `src/core/settings.h`, `src/core/settings.cpp`: `framegen_mode`, `audio_sync_offset_ms`, INI keys.
- Modify `src/core/frame_stats.h`, `src/core/frame_stats.cpp`: generated presents, added delay, generator time.
- Create `src/output/amf_frc.h`, `src/output/amf_frc.cpp`: the AMF wrapper (D3D11).
- Create `tests/frc_check.cpp`: GPU check of `AmfFrc` (ctest `frc`).
- Modify `src/output/presenter.h`, `src/output/d3d11_presenter.h/.cpp`, `src/output/output_stage.h/.cpp`: frame generation in the output path.
- Modify `src/engine/engine.h`, `src/engine/engine.cpp`, `tests/engine_check.cpp`: audio delay.
- Create `src/ui/sync_offset_dialog.h`, `src/ui/sync_offset_dialog.cpp`; modify `src/ui/main_window.h/.cpp`: menu, decision logic, label, audio delay.
- Create `src/app/ui_check_framegen.cpp`; modify `src/app/ui_check_sections.h`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `src/app/main.cpp`, `scripts/run-check.ps1`: UI check section, live-check option.
- Modify `src/CMakeLists.txt`, `tests/CMakeLists.txt`, `HANDOFF.md`.

---

### Task 1: Frame generation mode, activity rule, settings

**Files:**
- Create: `src/core/framegen.h`, `src/core/framegen.cpp`
- Modify: `src/core/settings.h`, `src/core/settings.cpp`, `src/CMakeLists.txt` (the `yavcu_core` list), `tests/CMakeLists.txt` (the `yavcu_tests` list)
- Test: `tests/test_framegen.cpp` (create), `tests/test_settings.cpp` (append)

**Interfaces:**
- Produces (used by Tasks 4, 6, 7):
  - `enum class FrameGenMode { Off = 0, Auto = 1, Always = 2 };`
  - `const char *FrameGenModeName(FrameGenMode mode);` returns `"off"`, `"auto"` or `"always"`.
  - `bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode);` case-insensitive; false (and `*mode` unchanged) for anything else.
  - `bool FrameGenActive(FrameGenMode mode, double capture_fps, double monitor_hz);`
  - `Settings::framegen_mode` (default `Off`) and `Settings::audio_sync_offset_ms` (`int`, default 0, range -1000..1000).

- [ ] **Step 1: Write the failing tests**

`tests/test_framegen.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/framegen.h"

using yavcu::FrameGenActive;
using yavcu::FrameGenMode;
using yavcu::FrameGenModeName;
using yavcu::ParseFrameGenMode;

TEST(framegen_mode_names_round_trip)
{
	for (FrameGenMode m : {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always}) {
		FrameGenMode parsed = FrameGenMode::Off;
		CHECK(ParseFrameGenMode(FrameGenModeName(m), &parsed));
		CHECK(parsed == m);
	}
}

TEST(framegen_mode_parse_ignores_case_and_rejects_other_text)
{
	FrameGenMode m = FrameGenMode::Auto;
	CHECK(ParseFrameGenMode("ALWAYS", &m));
	CHECK(m == FrameGenMode::Always);
	CHECK(!ParseFrameGenMode("sometimes", &m));
	CHECK(m == FrameGenMode::Always); // unchanged
	CHECK(!ParseFrameGenMode("", &m));
}

TEST(framegen_off_is_never_active)
{
	CHECK(!FrameGenActive(FrameGenMode::Off, 30.0, 60.0));
	CHECK(!FrameGenActive(FrameGenMode::Off, 0.0, 0.0));
}

TEST(framegen_always_is_active_whatever_the_rates)
{
	CHECK(FrameGenActive(FrameGenMode::Always, 30.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Always, 60.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Always, 0.0, 0.0)); // rates not known yet
}

TEST(framegen_auto_needs_the_capture_at_most_half_the_monitor_rate)
{
	CHECK(FrameGenActive(FrameGenMode::Auto, 30.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Auto, 29.97, 59.94));
	CHECK(FrameGenActive(FrameGenMode::Auto, 30.0, 59.94)); // 3 % slack for the monitor's real rate
	CHECK(FrameGenActive(FrameGenMode::Auto, 25.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Auto, 30.0, 144.0));
	CHECK(!FrameGenActive(FrameGenMode::Auto, 60.0, 60.0));
	CHECK(!FrameGenActive(FrameGenMode::Auto, 50.0, 60.0));
	CHECK(!FrameGenActive(FrameGenMode::Auto, 30.0, 42.0)); // a 42 Hz monitor cannot show 60 fps
}

TEST(framegen_auto_is_off_while_a_rate_is_unknown)
{
	CHECK(!FrameGenActive(FrameGenMode::Auto, 0.0, 60.0));
	CHECK(!FrameGenActive(FrameGenMode::Auto, 30.0, 0.0));
}
```

Add `test_framegen.cpp` to the `yavcu_tests` list in `tests/CMakeLists.txt` (after `test_display_choice.cpp`).

Append to `tests/test_settings.cpp`:

```cpp
TEST(settings_framegen_and_sync_offset_default_to_off_and_zero)
{
	CHECK(Settings{}.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK_EQ(Settings{}.audio_sync_offset_ms, 0);
}

TEST(settings_framegen_and_sync_offset_round_trip)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.framegen_mode = yavcu::FrameGenMode::Auto;
	a.audio_sync_offset_ms = -35;
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("[framegen]\nmode=auto\n"));
	CHECK(text.contains("sync_offset_ms=-35\n"));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(warnings.isEmpty());
}

TEST(settings_bad_framegen_mode_and_sync_offset_fall_back)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[framegen]\nmode=sometimes\n[audio]\nsync_offset_ms=5000\n"));
	Settings s;
	s.framegen_mode = yavcu::FrameGenMode::Always;
	s.audio_sync_offset_ms = 9;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK_EQ(s.audio_sync_offset_ms, 0);
	CHECK_EQ(warnings.size(), 2);
}
```

- [ ] **Step 2: Run the unit tests to verify they fail**

Run the unit-test command. Expected: compile error (`core/framegen.h` not found, `framegen_mode` not a member).

- [ ] **Step 3: Write `src/core/framegen.h` and `src/core/framegen.cpp`**

`src/core/framegen.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

enum class FrameGenMode { Off = 0, Auto = 1, Always = 2 };

// "off", "auto", "always".
const char *FrameGenModeName(FrameGenMode mode);
// Case-insensitive. False, with *mode unchanged, for any other text.
bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode);

// Whether frames are generated (x2) now.
// Off: never. Always: always, also while the rates are not known yet. Auto: when the capture rate is at
// most half the monitor's refresh rate (with 3 % of slack, so 30 fps on a 59.94 Hz monitor qualifies);
// false while either rate is not known (0).
bool FrameGenActive(FrameGenMode mode, double capture_fps, double monitor_hz);

} // namespace yavcu
```

`src/core/framegen.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/framegen.h"
#include <algorithm>
#include <cctype>

namespace yavcu {

const char *FrameGenModeName(FrameGenMode mode)
{
	switch (mode) {
	case FrameGenMode::Off:
		return "off";
	case FrameGenMode::Auto:
		return "auto";
	case FrameGenMode::Always:
		return "always";
	}
	return "off";
}

bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode)
{
	std::string lower = text;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	for (FrameGenMode candidate : {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always}) {
		if (lower == FrameGenModeName(candidate)) {
			*mode = candidate;
			return true;
		}
	}
	return false;
}

bool FrameGenActive(FrameGenMode mode, double capture_fps, double monitor_hz)
{
	switch (mode) {
	case FrameGenMode::Off:
		return false;
	case FrameGenMode::Always:
		return true;
	case FrameGenMode::Auto:
		return capture_fps > 0.0 && monitor_hz > 0.0 && capture_fps * 2.0 <= monitor_hz * 1.03;
	}
	return false;
}

} // namespace yavcu
```

Add `core/framegen.h core/framegen.cpp` to the `yavcu_core` list in `src/CMakeLists.txt` (after the `core/display_choice` entry).

- [ ] **Step 4: Settings fields and INI keys**

In `src/core/settings.h` add `#include "core/framegen.h"` after the `<QStringList>` include, and in `struct Settings` after `int preferred_display = 0;`:

```cpp
	// Frame generation (core/framegen.h) and the manual audio sync correction in milliseconds (positive
	// delays the sound), -1000 to 1000.
	FrameGenMode framegen_mode = FrameGenMode::Off;
	int audio_sync_offset_ms = 0;
```

In `src/core/settings.cpp`, in `ToIni`: after `put("muted", yes(s.muted));` add `put("sync_offset_ms", QString::number(s.audio_sync_offset_ms));`; and after the `section("display"); put("preferred", ...)` pair add:

```cpp
	section("framegen");
	put("mode", QString::fromLatin1(FrameGenModeName(s.framegen_mode)));
```

Also add `"; [framegen] mode: off, auto or always (x2 frame generation).\n"` as a fourth comment line in the header string, after the `[display]` line.

In `FromIni`, after the `s.muted = ...` line add:

```cpp
	s.audio_sync_offset_ms = (int)r.integer(QStringLiteral("audio.sync_offset_ms"), s.audio_sync_offset_ms, -1000, 1000);
```

and before `return s;` add:

```cpp
	const QString mode_text = r.text(QStringLiteral("framegen.mode"), QString::fromLatin1(FrameGenModeName(s.framegen_mode)));
	if (!ParseFrameGenMode(mode_text.toStdString(), &s.framegen_mode))
		warnings->append(QStringLiteral("framegen.mode=%1: expected off, auto or always; the default is used").arg(mode_text));
```

- [ ] **Step 5: Run the unit tests to verify they pass**

Run the unit-test command. Expected: `unit` passes, including the new `framegen_*` and `settings_framegen_*` tests, and every earlier settings test (the INI text tests check substrings, so the extra header line and key do not break them).

- [ ] **Step 6: Commit**

```bash
git add src/core/framegen.h src/core/framegen.cpp src/core/settings.h src/core/settings.cpp src/CMakeLists.txt tests/CMakeLists.txt tests/test_framegen.cpp tests/test_settings.cpp
git commit -m "Add the frame generation mode, its activity rule and the sync offset to the settings

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 2: Statistics for generated frames

**Files:**
- Modify: `src/core/frame_stats.h`, `src/core/frame_stats.cpp`
- Test: `tests/test_frame_stats.cpp` (append)

**Interfaces:**
- Produces (used by Tasks 4, 6, 7):
  - `FrameStats::onGeneratedPresent(uint64_t present_ns, double generate_ms)`: a generated (in-between) frame was presented. It counts in the present intervals (fps, jitter) but not in `presented` or the delay mean.
  - `FrameStats::onPresent(pickup_ns, present_ns)` is unchanged for a real frame, and when it directly follows `onGeneratedPresent` (less than 100 ms later) it records the time between the two as one added-delay sample.
  - New `StatsSnapshot` fields: `uint64_t generated`, `double added_delay_ms` (mean of the last 64 samples, 0 with none), `double generate_ms` (mean of the last 64 values, 0 with none).
  - `StatsSnapshot::delay_ms` becomes the mean over the real frames only.

- [ ] **Step 1: Write the failing tests** (append to `tests/test_frame_stats.cpp`)

```cpp
TEST(stats_generated_presents_count_in_fps_and_jitter_but_not_in_presented_or_delay)
{
	FrameStats stats;
	const uint64_t start = 5'000'000'000ull;
	const uint64_t interval = 16'666'667ull; // 60 presents a second: generated, real, generated, real ...
	uint64_t t = start;
	for (int i = 0; i < 30; ++i) {
		stats.onGeneratedPresent(t, 2.0);
		t += interval;
		stats.onPresent(t - 20'000'000ull, t); // the real frame waited 20 ms
		t += interval;
	}
	const uint64_t last = t - interval;
	const StatsSnapshot s = stats.snapshot(last);
	CHECK_NEAR(s.fps, 60.0, 0.01);
	CHECK_NEAR(s.jitter_ms, 0.0, 0.001);
	CHECK_NEAR(s.delay_ms, 20.0, 0.001); // the generated frames are not in the mean
	CHECK_EQ(s.presented, 30ull);
	CHECK_EQ(s.generated, 30ull);
	CHECK_NEAR(s.added_delay_ms, 16.666667, 0.001); // the real frame follows its in-between frame by one refresh
	CHECK_NEAR(s.generate_ms, 2.0, 0.001);
}

TEST(stats_a_real_frame_without_a_generated_one_adds_no_delay_sample)
{
	FrameStats stats;
	stats.onPresent(1'000'000'000ull, 1'005'000'000ull);
	stats.onPresent(1'033'000'000ull, 1'038'000'000ull);
	const StatsSnapshot s = stats.snapshot(1'038'000'000ull);
	CHECK_EQ(s.generated, 0ull);
	CHECK_EQ(s.added_delay_ms, 0.0);
	CHECK_EQ(s.generate_ms, 0.0);
	CHECK_NEAR(s.delay_ms, 5.0, 0.001);
}

TEST(stats_a_generated_frame_far_before_the_real_one_is_not_one_group)
{
	FrameStats stats;
	stats.onGeneratedPresent(1'000'000'000ull, 1.0);
	stats.onPresent(1'500'000'000ull, 1'600'000'000ull); // 600 ms later: another group, no sample
	const StatsSnapshot s = stats.snapshot(1'600'000'000ull);
	CHECK_EQ(s.added_delay_ms, 0.0);
}
```

- [ ] **Step 2: Run the unit tests to verify they fail**

Run the unit-test command. Expected: compile error (`onGeneratedPresent`, `generated` not members).

- [ ] **Step 3: Implement**

`src/core/frame_stats.h`: add to `StatsSnapshot` after `dropped`:

```cpp
	uint64_t generated = 0;        // in-between frames presented (frame generation)
	double added_delay_ms = 0.0;   // mean wait of a real frame behind its in-between frame; 0 without one
	double generate_ms = 0.0;      // mean time the generator took per source frame
```

(Keep `last_present_ns` last.) Replace the class with:

```cpp
// Rolling statistics over the most recent presented frames. Not thread-safe;
// the owner guards it.
class FrameStats {
public:
	void onPresent(uint64_t pickup_ns, uint64_t present_ns);
	// An in-between frame of frame generation was presented: it counts in the present intervals (fps and
	// jitter), not in `presented` or the delay mean. generate_ms is the generator's time for its source frame.
	void onGeneratedPresent(uint64_t present_ns, double generate_ms);
	void onDropped(uint64_t count);
	StatsSnapshot snapshot(uint64_t now_ns) const;

private:
	// The mean of the last kSamples values.
	class Samples {
	public:
		void add(double value);
		double mean() const;

	private:
		static constexpr std::size_t kSamples = 64;
		std::array<double, kSamples> values_{};
		std::size_t next_ = 0;
		std::size_t count_ = 0;
	};
	void push(uint64_t present_ns, uint64_t delay_ns, bool real);

	static constexpr std::size_t kWindow = 256;
	static constexpr uint64_t kGroupGapNs = 100'000'000ull; // a real frame this soon after its in-between frame
	std::array<uint64_t, kWindow> present_{};
	std::array<uint64_t, kWindow> delay_{};
	std::array<bool, kWindow> real_{};
	std::size_t count_ = 0;
	std::size_t next_ = 0;
	uint64_t presented_ = 0;
	uint64_t dropped_ = 0;
	uint64_t generated_ = 0;
	uint64_t last_generated_ns_ = 0; // 0: none waiting for its real frame
	Samples added_;
	Samples generate_;
};
```

`src/core/frame_stats.cpp`: replace `onPresent` and add the new functions:

```cpp
void FrameStats::Samples::add(double value)
{
	values_[next_] = value;
	next_ = (next_ + 1) % kSamples;
	if (count_ < kSamples)
		++count_;
}

double FrameStats::Samples::mean() const
{
	if (!count_)
		return 0.0;
	double sum = 0.0;
	for (std::size_t i = 0; i < count_; ++i)
		sum += values_[i];
	return sum / (double)count_;
}

void FrameStats::push(uint64_t present_ns, uint64_t delay_ns, bool real)
{
	present_[next_] = present_ns;
	delay_[next_] = delay_ns;
	real_[next_] = real;
	next_ = (next_ + 1) % kWindow;
	if (count_ < kWindow)
		++count_;
}

void FrameStats::onPresent(uint64_t pickup_ns, uint64_t present_ns)
{
	push(present_ns, present_ns >= pickup_ns ? present_ns - pickup_ns : 0, true);
	++presented_;
	if (last_generated_ns_ && present_ns >= last_generated_ns_ && present_ns - last_generated_ns_ < kGroupGapNs)
		added_.add((double)(present_ns - last_generated_ns_) / 1e6);
	last_generated_ns_ = 0;
}

void FrameStats::onGeneratedPresent(uint64_t present_ns, double generate_ms)
{
	push(present_ns, 0, false);
	++generated_;
	last_generated_ns_ = present_ns;
	generate_.add(generate_ms);
}
```

In `snapshot`: set `s.generated = generated_; s.added_delay_ms = added_.mean(); s.generate_ms = generate_.mean();` next to the `presented`/`dropped` assignments; add `std::size_t real_count = 0;` beside `delay_sum`; replace `delay_sum += (double)delay_[k] / 1e6;` with

```cpp
		if (real_[k]) {
			delay_sum += (double)delay_[k] / 1e6;
			++real_count;
		}
```

and replace `s.delay_ms = delay_sum / (double)count_;` with `s.delay_ms = real_count ? delay_sum / (double)real_count : 0.0;`.

Add `#include <array>` is already in the header; nothing else.

- [ ] **Step 4: Run the unit tests to verify they pass**

Run the unit-test command. Expected: `unit` passes, including all earlier `stats_*` tests (the default behaviour without generated frames is unchanged).

- [ ] **Step 5: Commit**

```bash
git add src/core/frame_stats.h src/core/frame_stats.cpp tests/test_frame_stats.cpp
git commit -m "Count generated frames in the statistics, and measure the delay they add

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 3: The AMF frame rate conversion wrapper and its GPU check

**Files:**
- Create: `src/output/amf_frc.h`, `src/output/amf_frc.cpp`
- Create: `tests/frc_check.cpp`
- Modify: `src/CMakeLists.txt`, `tests/CMakeLists.txt`

**Interfaces:**
- Consumes: the AMF headers in `third_party/amf/amf` (`public/include/...`).
- Produces (used by Task 4):
  - `class AmfFrc` in `namespace yavcu`: `bool init(ID3D11Device *device, uint32_t width, uint32_t height, std::string *error);` `void shutdown();` `bool running() const;` `bool process(ID3D11Texture2D *frame, int64_t pts, int64_t duration, ID3D11Texture2D **between, std::string *error);` `double lastProcessMs() const;`
  - `process` submits `frame` (BGRA, the init size, on the init device) twice. `*between` is the in-between frame of the previous and this frame: a texture owned by AMF, valid until the next `process`/`shutdown`, or null for the first frame. `pts` and `duration` are in 100 ns units and must rise from frame to frame.

- [ ] **Step 1: CMake**

In `src/CMakeLists.txt`, before `add_library(yavcu_output ...)` add:

```cmake
set(AMF_ROOT "${CMAKE_SOURCE_DIR}/third_party/amf/amf" CACHE PATH "The 'amf' folder of the AMF SDK")
if(NOT EXISTS "${AMF_ROOT}/public/include/components/FRC.h")
  message(FATAL_ERROR "AMF headers not found under ${AMF_ROOT}. Run scripts/fetch-amf.ps1 first.")
endif()
```

Add `output/amf_frc.h output/amf_frc.cpp` to the `yavcu_output` source list, and after its `target_link_libraries` line:

```cmake
target_include_directories(yavcu_output PRIVATE "${AMF_ROOT}")
```

In `tests/CMakeLists.txt` append:

```cmake
add_executable(yavcu_frc_check frc_check.cpp)
target_include_directories(yavcu_frc_check PRIVATE "${AMF_ROOT}")
target_link_libraries(yavcu_frc_check PRIVATE yavcu_output d3d11 dxgi)
yavcu_common(yavcu_frc_check)
add_test(NAME frc COMMAND yavcu_frc_check)
set_tests_properties(frc PROPERTIES TIMEOUT 120)
```

- [ ] **Step 2: Write the GPU check (the failing test)**

`tests/frc_check.cpp` (the pattern is the probe's: a 64 px white bar on black that moves 48 px per input; the in-between frame must show the bar between its two neighbours):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Checks AmfFrc on the real GPU: 12 inputs with a bar that moves 48 px each; from the second input on the
// generated frame must show the bar between the bars of its two neighbours. Exit 0 passes (or skips: no AMF
// runtime on this machine), 1 fails.
#include <windows.h>
#include <d3d11.h>
#include <d3d10.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#include "output/amf_frc.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kWidth = 1920;
constexpr int kHeight = 1080;
constexpr int kBar = 64;
constexpr int kStep = 48;
constexpr int kFrames = 12;
constexpr int64_t kDuration = 333333; // 30 fps in 100 ns units

double BarCentre(int frame)
{
	return 200.0 + kStep * frame + kBar / 2.0 - 0.5;
}

ComPtr<ID3D11Texture2D> MakeFrame(ID3D11Device *device, int frame)
{
	std::vector<uint8_t> pixels((size_t)kWidth * kHeight * 4, 0);
	const int left = 200 + kStep * frame;
	for (int y = 0; y < kHeight; ++y)
		for (int x = left; x < left + kBar; ++x) {
			uint8_t *p = &pixels[((size_t)y * kWidth + x) * 4];
			p[0] = p[1] = p[2] = 255;
			p[3] = 255;
		}
	D3D11_TEXTURE2D_DESC d = {};
	d.Width = kWidth;
	d.Height = kHeight;
	d.MipLevels = 1;
	d.ArraySize = 1;
	d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	d.SampleDesc.Count = 1;
	d.Usage = D3D11_USAGE_DEFAULT;
	d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	D3D11_SUBRESOURCE_DATA init = {pixels.data(), (UINT)kWidth * 4, 0};
	ComPtr<ID3D11Texture2D> tex;
	device->CreateTexture2D(&d, &init, &tex);
	return tex;
}

// The centre of the bright pixels of the middle row, or -1 when the row has none.
double ReadBarCentre(ID3D11Device *device, ID3D11Texture2D *tex)
{
	D3D11_TEXTURE2D_DESC d;
	tex->GetDesc(&d);
	d.ArraySize = 1;
	d.MipLevels = 1;
	d.Usage = D3D11_USAGE_STAGING;
	d.BindFlags = 0;
	d.MiscFlags = 0;
	d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device->CreateTexture2D(&d, nullptr, &staging)))
		return -1.0;
	ComPtr<ID3D11DeviceContext> ctx;
	device->GetImmediateContext(&ctx);
	ctx->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, tex, 0, nullptr);
	D3D11_MAPPED_SUBRESOURCE m;
	if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m)))
		return -1.0;
	const uint8_t *row = static_cast<const uint8_t *>(m.pData) + (size_t)m.RowPitch * (kHeight / 2);
	double sum = 0.0;
	int count = 0;
	for (int x = 0; x < kWidth; ++x)
		if (row[x * 4 + 2] > 128) {
			sum += x;
			++count;
		}
	ctx->Unmap(staging.Get(), 0);
	return count ? sum / count : -1.0;
}

} // namespace

int main()
{
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> ctx;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
				     D3D11_SDK_VERSION, &device, nullptr, &ctx))) {
		std::printf("RESULT: FAIL (no Direct3D 11 device)\n");
		return 1;
	}
	ComPtr<ID3D10Multithread> mt;
	if (SUCCEEDED(device.As(&mt)))
		mt->SetMultithreadProtected(TRUE);

	yavcu::AmfFrc frc;
	std::string error;
	if (!frc.init(device.Get(), kWidth, kHeight, &error)) {
		if (error.find("amfrt64.dll") != std::string::npos) {
			std::printf("RESULT: SKIPPED (%s)\n", error.c_str());
			return 0;
		}
		std::printf("RESULT: FAIL (init: %s)\n", error.c_str());
		return 1;
	}

	int in_between = 0;
	int matched = 0;
	double worst_ms = 0.0;
	std::vector<ComPtr<ID3D11Texture2D>> keep; // the inputs stay alive for the whole run
	for (int i = 0; i < kFrames; ++i) {
		ComPtr<ID3D11Texture2D> in = MakeFrame(device.Get(), i);
		if (!in) {
			std::printf("RESULT: FAIL (input %d could not be created)\n", i);
			return 1;
		}
		keep.push_back(in);
		ID3D11Texture2D *between = nullptr;
		if (!frc.process(in.Get(), (int64_t)i * kDuration, kDuration, &between, &error)) {
			std::printf("RESULT: FAIL (process %d: %s)\n", i, error.c_str());
			return 1;
		}
		worst_ms = std::fmax(worst_ms, frc.lastProcessMs());
		if (i == 0) {
			if (between) {
				std::printf("RESULT: FAIL (the first input produced an in-between frame)\n");
				return 1;
			}
			continue;
		}
		if (!between) {
			std::printf("input %2d: no in-between frame\n", i);
			continue;
		}
		++in_between;
		const double centre = ReadBarCentre(device.Get(), between);
		const double expected = (BarCentre(i - 1) + BarCentre(i)) / 2.0;
		const bool ok = centre >= 0.0 && std::fabs(centre - expected) <= 12.0;
		matched += ok ? 1 : 0;
		std::printf("input %2d: in-between bar centre %.1f, expected %.1f, %s, %.2f ms\n", i, centre, expected,
			    ok ? "moved" : "not between", frc.lastProcessMs());
	}
	frc.shutdown();
	std::printf("in-between frames %d of %d, bar between its neighbours in %d (need at least 8); slowest process %.2f ms\n",
		    in_between, kFrames - 1, matched, worst_ms);
	const bool pass = matched >= 8;
	std::printf("RESULT: %s\n", pass ? "PASS" : "FAIL");
	return pass ? 0 : 1;
}
```

- [ ] **Step 3: Write the header `src/output/amf_frc.h`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>

struct ID3D11Device;
struct ID3D11Texture2D;

namespace yavcu {

// AMD frame rate conversion (AMF FRC, mode x2) on a Direct3D 11 device: for each source frame it
// produces the frame between the previous source frame and this one. Frames are submitted twice, as AMD's
// AMF_FRC_API.md describes: that returns the in-between frame with no source frame of delay.
// Not thread-safe: every call on one thread (the output thread), as the Direct3D device.
class AmfFrc {
public:
	AmfFrc();
	~AmfFrc();
	AmfFrc(const AmfFrc &) = delete;
	AmfFrc &operator=(const AmfFrc &) = delete;

	// Loads the AMF runtime from the AMD driver and starts the conversion of BGRA frames of this size
	// on `device`. The device must be multithread protected. On failure *error says why; a missing
	// runtime says "amfrt64.dll".
	bool init(ID3D11Device *device, uint32_t width, uint32_t height, std::string *error);
	void shutdown();
	bool running() const;

	// Submits one source frame: a BGRA texture of the init size on the init device, which must stay
	// unchanged until the second following process() call returns. pts and duration are in 100 ns units;
	// pts must rise. *between is the in-between frame of the previous and this frame: a texture owned by
	// AMF, valid until the next process() or shutdown(), null for the first frame (or when AMF returned
	// none). False, with *error, on a failure; the conversion then needs init() again.
	bool process(ID3D11Texture2D *frame, int64_t pts, int64_t duration, ID3D11Texture2D **between, std::string *error);
	// Milliseconds the last process() took (calls only; the GPU work follows asynchronously).
	double lastProcessMs() const;

private:
	struct Impl;
	std::unique_ptr<Impl> d_;
};

} // namespace yavcu
```

- [ ] **Step 4: Write `src/output/amf_frc.cpp`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/amf_frc.h"
#include <windows.h>
#include <d3d11.h>
#include <array>
#include <cstdio>
#pragma warning(push, 0)
#include "public/include/core/Factory.h"
#include "public/include/core/Context.h"
#include "public/include/core/Surface.h"
#include "public/include/core/Trace.h"
#include "public/include/core/Variant.h"
#include "public/include/core/Version.h"
#include "public/include/components/Component.h"
#include "public/include/components/FRC.h"
#pragma warning(pop)

namespace yavcu {
namespace {

bool Fail(std::string *error, const char *what, AMF_RESULT result)
{
	if (error) {
		char text[160];
		std::snprintf(text, sizeof(text), "%s (AMF result %d)", what, (int)result);
		*error = text;
	}
	return false;
}

double NowMs()
{
	static const LARGE_INTEGER freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f;
	}();
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

} // namespace

struct AmfFrc::Impl {
	HMODULE dll = nullptr;
	amf::AMFFactory *factory = nullptr;
	amf::AMFContextPtr context;
	amf::AMFComponentPtr component;
	// Kept so the conversion's history never refers to a surface that was released.
	std::array<amf::AMFSurfacePtr, 3> inputs;
	size_t next_input = 0;
	amf::AMFSurfacePtr between; // keeps the returned texture alive until the next call
	uint64_t frames = 0;
	double last_ms = 0.0;
};

AmfFrc::AmfFrc() : d_(std::make_unique<Impl>()) {}

AmfFrc::~AmfFrc()
{
	shutdown();
}

void AmfFrc::shutdown()
{
	d_->between = nullptr;
	for (auto &s : d_->inputs)
		s = nullptr;
	d_->next_input = 0;
	d_->frames = 0;
	if (d_->component) {
		d_->component->Terminate();
		d_->component = nullptr;
	}
	if (d_->context) {
		d_->context->Terminate();
		d_->context = nullptr;
	}
	d_->factory = nullptr;
	if (d_->dll) {
		FreeLibrary(d_->dll);
		d_->dll = nullptr;
	}
}

bool AmfFrc::running() const
{
	return d_->component != nullptr;
}

double AmfFrc::lastProcessMs() const
{
	return d_->last_ms;
}

bool AmfFrc::init(ID3D11Device *device, uint32_t width, uint32_t height, std::string *error)
{
	shutdown();
	auto fail = [this](std::string *e, const char *what, AMF_RESULT r) {
		const bool result = Fail(e, what, r);
		shutdown();
		return result;
	};
	d_->dll = LoadLibraryW(AMF_DLL_NAME);
	if (!d_->dll) {
		if (error)
			*error = "The AMD AMF runtime (amfrt64.dll) is not installed. Frame generation needs an AMD graphics driver.";
		return false;
	}
	auto init_fn = (AMFInit_Fn)GetProcAddress(d_->dll, AMF_INIT_FUNCTION_NAME);
	auto version_fn = (AMFQueryVersion_Fn)GetProcAddress(d_->dll, AMF_QUERY_VERSION_FUNCTION_NAME);
	if (!init_fn || !version_fn)
		return fail(error, "amfrt64.dll lacks AMFInit or AMFQueryVersion", AMF_FAIL);
	amf_uint64 runtime = 0;
	version_fn(&runtime);
	AMF_RESULT res = init_fn(AMF_FULL_VERSION, &d_->factory);
	if (res != AMF_OK || !d_->factory)
		res = init_fn(runtime, &d_->factory); // the runtime's own version, when the headers' is newer
	if (res != AMF_OK || !d_->factory)
		return fail(error, "AMFInit failed", res);
	res = d_->factory->CreateContext(&d_->context);
	if (res != AMF_OK)
		return fail(error, "AMF could not create its context", res);
	res = d_->context->InitDX11(device);
	if (res != AMF_OK)
		return fail(error, "AMF could not use the Direct3D 11 device", res);
	res = d_->factory->CreateComponent(d_->context, AMFFRC, &d_->component);
	if (res != AMF_OK || !d_->component)
		return fail(error, "AMF could not create the frame rate conversion", res);

	struct Prop {
		const wchar_t *name;
		amf::AMFVariant value;
	};
	const Prop props[] = {
		{AMF_FRC_ENGINE_TYPE, amf::AMFVariant((amf_int64)FRC_ENGINE_DX11)},
		{AMF_FRC_MODE, amf::AMFVariant((amf_int64)FRC_x2_PRESENT)},
		{AMF_FRC_ENABLE_FALLBACK, amf::AMFVariant(false)},
		{AMF_FRC_INDICATOR, amf::AMFVariant(false)},
		{AMF_FRC_PROFILE, amf::AMFVariant((amf_int64)FRC_PROFILE_HIGH)},
		{AMF_FRC_MV_SEARCH_MODE, amf::AMFVariant((amf_int64)FRC_MV_SEARCH_NATIVE)},
		{AMF_FRC_USE_FUTURE_FRAME, amf::AMFVariant(false)},
	};
	for (const Prop &p : props) {
		res = d_->component->SetProperty(p.name, static_cast<const amf::AMFVariantStruct &>(p.value));
		if (res != AMF_OK)
			return fail(error, "AMF refused a frame rate conversion setting", res);
	}
	res = d_->component->Init(amf::AMF_SURFACE_BGRA, (amf_int32)width, (amf_int32)height);
	if (res != AMF_OK)
		return fail(error, "AMF could not start the frame rate conversion", res);
	return true;
}

bool AmfFrc::process(ID3D11Texture2D *frame, int64_t pts, int64_t duration, ID3D11Texture2D **between, std::string *error)
{
	*between = nullptr;
	if (!d_->component)
		return Fail(error, "The frame rate conversion is not running", AMF_NOT_INITIALIZED);
	const double start = NowMs();
	amf::AMFSurfacePtr input;
	AMF_RESULT res = d_->context->CreateSurfaceFromDX11Native(frame, &input, nullptr);
	if (res != AMF_OK || !input)
		return Fail(error, "AMF could not use the frame texture", res);
	input->SetPts(pts);
	input->SetDuration(duration);
	d_->inputs[d_->next_input++ % d_->inputs.size()] = input;

	amf::AMFSurfacePtr in_between;
	for (int pass = 0; pass < 2; ++pass) {
		res = d_->component->SubmitInput(input);
		if (res != AMF_OK && res != AMF_NEED_MORE_INPUT)
			return Fail(error, "AMF refused a frame", res);
		// AMF returns AMF_REPEAT with a surface while more are waiting; a null surface ends the list.
		for (int call = 0; call < 4; ++call) {
			amf::AMFDataPtr data;
			d_->component->QueryOutput(&data);
			if (data == nullptr)
				break;
			if (pass == 1 && call == 0 && d_->frames >= 1)
				in_between = amf::AMFSurfacePtr(data);
		}
	}
	++d_->frames;
	d_->between = in_between;
	if (in_between && in_between->GetPlanesCount() > 0)
		*between = static_cast<ID3D11Texture2D *>(in_between->GetPlaneAt(0)->GetNative());
	d_->last_ms = NowMs() - start;
	return true;
}

} // namespace yavcu
```

- [ ] **Step 5: Build and run the check**

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -Command ". scripts\env.ps1; & $CMake -S . -B build\app; & $CMake --build build\app --config $Config --target yavcu_frc_check; if ($LASTEXITCODE) { exit 1 }; & $CTest --test-dir build\app -C $Config -R frc --output-on-failure"
```

Expected: no compiler warnings; the `frc` test passes with `RESULT: PASS`, at least 8 "moved" lines and a slowest process time of a few milliseconds (the probe measured 1.2 ms median for the calls with the own device). If the build reports warnings from the AMF headers, the `#pragma warning(push, 0)` block is not wide enough: widen it, do not disable /W4. If `RESULT: FAIL (init: ...)` appears on this machine (AMD RX 7900 XTX with AMF 1.5.2.0), stop and report the exact text: it means the wrapper differs from the probe.

- [ ] **Step 6: Commit**

```bash
git add src/output/amf_frc.h src/output/amf_frc.cpp src/CMakeLists.txt tests/CMakeLists.txt tests/frc_check.cpp
git commit -m "Wrap AMD frame rate conversion on the Direct3D 11 device, with a GPU check

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 4: Frame generation in the output path

The presenter owns the converter; the output stage presents the in-between frame and then the real frame. With generation off nothing changes.

**Files:**
- Modify: `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`

**Interfaces:**
- Consumes: `AmfFrc` (Task 3), `FrameStats::onGeneratedPresent` (Task 2).
- Produces (used by Tasks 6, 7):
  - `PresentParams::generated` (`bool`): draw the in-between frame of the last `acquire()`.
  - `IPresenter` virtuals with defaults (so `FlakyPresenter` in the self-test needs no change): `bool setFrameGeneration(bool on, std::string *error)` (default: false, "not supported"), `bool frameGenerationOn() const` (false), `std::string frameGenerationError() const` (empty), `uint32_t displayFrames() const` (1), `double lastGenerateMs() const` (0).
  - `OutputStage::setFrameGeneration(bool on)`, `bool frameGenerationActive() const`, `std::string frameGenerationError() const`.

- [ ] **Step 1: `src/output/presenter.h`**

Add to `PresentParams` after `capture`:

```cpp
	// Frame generation: draw the in-between frame of the last acquire() (see IPresenter::displayFrames)
	// instead of the frame itself. Ignored when there is none.
	bool generated = false;
```

Add to `IPresenter`, before `apiName()`:

```cpp
	// Frame generation (x2). The presenter owns the generator.
	// setFrameGeneration(true) asks for it: the generator may be built later, when the frame size is
	// known; it returns false, with *error, when it cannot be built now. frameGenerationOn() is true only
	// while the generator runs; frameGenerationError() is the reason it stopped or could not start (empty
	// otherwise). After an acquire() with the generator running, displayFrames() is 2 (present with
	// `generated` first, then the frame itself) or 1 (the first frame after a start, or no generator).
	virtual bool setFrameGeneration(bool on, std::string *error)
	{
		(void)on;
		if (error)
			*error = "This renderer does not support frame generation.";
		return false;
	}
	virtual bool frameGenerationOn() const { return false; }
	virtual std::string frameGenerationError() const { return std::string(); }
	virtual uint32_t displayFrames() const { return 1; }
	virtual double lastGenerateMs() const { return 0.0; } // the generator's time for the last acquire()
```

- [ ] **Step 2: `src/output/d3d11_presenter.h`**

Add `#include <memory>` and `#include "output/amf_frc.h"`. In the public section add the overrides:

```cpp
	bool setFrameGeneration(bool on, std::string *error) override;
	bool frameGenerationOn() const override { return frc_ && frc_->running(); }
	std::string frameGenerationError() const override { return fg_error_; }
	uint32_t displayFrames() const override { return display_frames_; }
	double lastGenerateMs() const override { return frc_ ? frc_->lastProcessMs() : 0.0; }
```

In the private section add the methods and members:

```cpp
	bool buildGeneration(std::string *error);
	void stopGeneration();

	std::unique_ptr<AmfFrc> frc_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, 3> fg_inputs_; // copies the converter reads
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> between_view_;   // the in-between frame of the last acquire
	uint32_t fg_next_ = 0;
	int64_t fg_pts_ = 0;
	uint32_t display_frames_ = 1;
	bool fg_wanted_ = false; // survives a rebuild of the device: the generator is built again
	std::string fg_error_;
```

- [ ] **Step 3: `src/output/d3d11_presenter.cpp`**

Add `#include <d3d10.h>` after `#include <d3dcompiler.h>`.

In `releaseAll()`, at its start (before `target_.Reset();`) add:

```cpp
	stopGeneration(); // fg_wanted_ stays: openRing builds the generator again for the new device
```

In `init()`, after `hr = device_.As(&device1_); ... return fail("Direct3D 11.1 is not available", hr);` block add:

```cpp
	// AMF works on this device from the output thread's calls and its own worker threads.
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(device_.As(&multithread)))
		multithread->SetMultithreadProtected(TRUE);
```

In `openRing()`, in the final `if (new_size) { ... }` block after `have_frame_ = false;` add:

```cpp
		if (fg_wanted_) {
			std::string text;
			if (!buildGeneration(&text)) {
				fg_wanted_ = false;
				fg_error_ = text;
			}
		}
```

Replace `acquire()` with:

```cpp
bool D3D11Presenter::acquire(uint32_t slot)
{
	if (slot >= kRingSlots || !ring_[slot] || !frame_)
		return false;
	context_->CopyResource(frame_.Get(), ring_[slot].Get());
	have_frame_ = true;
	display_frames_ = 1;
	between_view_.Reset();
	if (frc_ && frc_->running()) {
		// The converter keeps the last frames: it reads copies that are not overwritten for three frames.
		ID3D11Texture2D *input = fg_inputs_[fg_next_++ % fg_inputs_.size()].Get();
		context_->CopyResource(input, frame_.Get());
		constexpr int64_t kStep = 333333; // AMF only needs rising times; the pacer sets the real display time
		ID3D11Texture2D *between = nullptr;
		std::string text;
		if (frc_->process(input, fg_pts_, kStep, &between, &text)) {
			fg_pts_ += kStep;
			if (between && SUCCEEDED(device_->CreateShaderResourceView(between, nullptr, &between_view_)))
				display_frames_ = 2;
		} else {
			fg_error_ = text;
			fg_wanted_ = false;
			stopGeneration();
		}
	}
	return true;
}

bool D3D11Presenter::setFrameGeneration(bool on, std::string *error)
{
	fg_error_.clear();
	if (!on) {
		fg_wanted_ = false;
		stopGeneration();
		return true;
	}
	fg_wanted_ = true;
	if (!frame_w_)
		return true; // built when the first ring opens and the frame size is known
	if (!buildGeneration(error)) {
		fg_error_ = error ? *error : std::string("Frame generation could not start.");
		fg_wanted_ = false;
		return false;
	}
	return true;
}

bool D3D11Presenter::buildGeneration(std::string *error)
{
	stopGeneration();
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = frame_w_;
	td.Height = frame_h_;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; // as the probe's inputs
	for (auto &texture : fg_inputs_) {
		const HRESULT hr = device_->CreateTexture2D(&td, nullptr, &texture);
		if (FAILED(hr))
			return Fail(error, "Could not create a frame generation texture", hr);
	}
	auto frc = std::make_unique<AmfFrc>();
	if (!frc->init(device_.Get(), frame_w_, frame_h_, error)) {
		fg_error_ = error ? *error : std::string();
		return false;
	}
	frc_ = std::move(frc);
	fg_next_ = 0;
	fg_pts_ = 0;
	return true;
}

void D3D11Presenter::stopGeneration()
{
	between_view_.Reset();
	frc_.reset();
	for (auto &texture : fg_inputs_)
		texture.Reset();
	display_frames_ = 1;
}
```

In `present()` replace `context_->PSSetShaderResources(0, 1, frame_view_.GetAddressOf());` with:

```cpp
			ID3D11ShaderResourceView *view = params.generated && between_view_ ? between_view_.Get() : frame_view_.Get();
			context_->PSSetShaderResources(0, 1, &view);
```

- [ ] **Step 4: `src/output/output_stage.h`**

In the public section after `rebuild()`:

```cpp
	// Frame generation (x2), asked for from any thread and applied by the output thread. Active only while
	// the presenter's generator runs; the error is the reason it could not start or stopped (empty
	// otherwise). With it active each new source frame is presented twice: the in-between frame, then
	// the frame, each for one vertical blank.
	void setFrameGeneration(bool on);
	bool frameGenerationActive() const { return fg_on_; }
	std::string frameGenerationError() const;
```

In the private section add:

```cpp
	std::atomic<bool> fg_wanted_{false};
	std::atomic<bool> fg_on_{false};
	bool fg_applied_ = false;    // output thread: what the presenter was last asked
	std::string fg_error_seen_;  // output thread: the last presenter error passed on
	std::string fg_error_;       // under error_mutex_
```

- [ ] **Step 5: `src/output/output_stage.cpp`**

Add `#include <algorithm>` after `#include <windows.h>`. Add after `rebuild()`:

```cpp
void OutputStage::setFrameGeneration(bool on)
{
	fg_wanted_ = on;
	SetEvent(static_cast<HANDLE>(wake_));
}

std::string OutputStage::frameGenerationError() const
{
	std::lock_guard<std::mutex> lock(error_mutex_);
	return fg_error_;
}
```

In `run()`, after the `if (needs_rebuild) { ... } else if (size) { ... }` block and before `// Take the newest frame`, add:

```cpp
		if (fg_wanted_ != fg_applied_ && !needs_rebuild) {
			fg_applied_ = fg_wanted_;
			std::string text;
			presenter_->setFrameGeneration(fg_applied_, &text); // the error is read below
		}
```

After the `if (popped) { ... }` block (the one ending with `addDropped(1); }`), add:

```cpp
		fg_on_ = presenter_->frameGenerationOn();
		{
			const std::string text = presenter_->frameGenerationError();
			if (text != fg_error_seen_) {
				fg_error_seen_ = text;
				{
					std::lock_guard<std::mutex> lock(error_mutex_);
					fg_error_ = text;
				}
				if (!text.empty() && log_)
					log_("Frame generation: " + text);
			}
		}
```

Replace everything from `if (!draw || needs_rebuild) continue;` to the end of the loop body (the `else needs_rebuild = true;` line) with:

```cpp
		if (!draw || needs_rebuild)
			continue;
		// With frame generation a new source frame is presented twice: the in-between frame, then the frame
		// itself. Present(1) waits for the vertical blank, which paces the two.
		const uint32_t shown = new_frame ? std::max<uint32_t>(1, presenter_->displayFrames()) : 1;
		for (uint32_t index = 0; index < shown && running_; ++index) {
			const bool generated = index + 1 < shown;
			PresentParams params;
			params.keep_aspect = keep_aspect_;
			params.generated = generated;
			params.capture = new_frame && !generated && capture_requested_;
			const bool ok = presenter_->present(params);
			if (params.capture)
				finishCapture(ok);
			const uint64_t now = NowNs();
			if (new_frame) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				if (!ok) {
					if (!generated)
						stats_.onDropped(1);
				} else if (generated) {
					stats_.onGeneratedPresent(now, presenter_->lastGenerateMs());
				} else {
					stats_.onPresent(newest.pickup_ns, now);
				}
			}
			if (new_frame && ok && !generated && first_present_ns_ == 0)
				first_present_ns_ = now;
			// A failed present usually means the graphics device was reset or removed: rebuild.
			noteResult(ok, "Could not present the picture (the graphics device may have been reset).");
			if (ok) {
				logged_error_.clear();
			} else {
				needs_rebuild = true;
				break;
			}
		}
```

- [ ] **Step 6: Build and run the whole suite**

Run `.\build.bat`. Expected: no compiler warnings; `unit`, `selftest`, `ui` pass; `frc` passes; `engine` fails only with the known WASAPI line. With generation never requested, the output path behaves exactly as before: the selftest and ui check are the proof.

- [ ] **Step 7: Commit**

```bash
git add src/output/presenter.h src/output/d3d11_presenter.h src/output/d3d11_presenter.cpp src/output/output_stage.h src/output/output_stage.cpp
git commit -m "Present an in-between frame before each real frame when frame generation runs

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 5: Audio delay in the engine

**Files:**
- Modify: `src/engine/engine.h`, `src/engine/engine.cpp`, `tests/engine_check.cpp`

**Interfaces:**
- Produces (used by Task 6): `void Engine::setAudioDelayMs(int ms);` (clamped to -1000..1000; remembered, applied to the current and every later source) and `int Engine::audioDelayMs() const;` (the sync offset libobs holds for the current source, in milliseconds; the remembered value without a source).

- [ ] **Step 1: Write the failing check**

In `tests/engine_check.cpp`, in the sound part, after the line `Check(monitoring_as_expected, "the source is monitored at every unmuted step and not while muted");` (grep for it; line ~437) add:

```cpp
	// The audio delay: libobs's sync offset of the source, in milliseconds.
	engine.setAudioDelayMs(40);
	Check(engine.audioDelayMs() == 40, "a source with audio holds the audio delay of 40 ms");
	engine.setAudioDelayMs(-20);
	Check(engine.audioDelayMs() == -20, "a negative audio delay (earlier sound) is held too");
	engine.setAudioDelayMs(5000);
	Check(engine.audioDelayMs() == 1000, "an audio delay above 1000 ms is clamped to 1000 ms");
	engine.setAudioDelayMs(0);
```

If the surrounding code at that line has no source with audio set (read the lines above it: the sound steps use `setTestPattern(..., true)`), place the new lines where a with-audio test pattern source is current and say so in the report.

- [ ] **Step 2: Run to verify it fails**

`powershell -NoProfile -ExecutionPolicy Bypass -Command ". scripts\env.ps1; & $CMake --build build\app --config $Config --target yavcu_engine_check"`. Expected: compile error (`setAudioDelayMs` not a member).

- [ ] **Step 3: Implement**

`src/engine/engine.h`, after `void setMuted(bool muted);`:

```cpp
	// Delays the sound by ms (-1000 to 1000; negative plays it earlier): libobs's sync offset of the
	// source. Remembered, and applied to the current and every later source.
	void setAudioDelayMs(int ms);
	int audioDelayMs() const; // what libobs holds for the current source; the remembered value without one
```

`src/engine/engine.cpp`: in `struct Engine::Impl` add `int audio_delay_ms = 0;` after `bool muted = false;`; in `applyAudio()` after `obs_source_set_volume(source, (float)volume / 100.0f);` add:

```cpp
		obs_source_set_sync_offset(source, (int64_t)audio_delay_ms * 1'000'000); // nanoseconds
```

and after `Engine::setMuted` add:

```cpp
void Engine::setAudioDelayMs(int ms)
{
	d->audio_delay_ms = std::clamp(ms, -1000, 1000);
	d->applyAudio();
}

int Engine::audioDelayMs() const
{
	if (d->source && (obs_source_get_output_flags(d->source) & OBS_SOURCE_AUDIO))
		return (int)(obs_source_get_sync_offset(d->source) / 1'000'000);
	return d->audio_delay_ms;
}
```

- [ ] **Step 4: Run to verify it passes**

Run `.\build.bat`. Expected: no warnings; `unit`, `selftest`, `ui`, `frc` pass; the `engine` entry's new lines print `[PASS]` (the entry as a whole still fails on the known WASAPI line: read the output and confirm the three new checks pass and that line is the only failure).

- [ ] **Step 5: Commit**

```bash
git add src/engine/engine.h src/engine/engine.cpp tests/engine_check.cpp
git commit -m "Let the engine delay the sound by a number of milliseconds

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 6: The window: menu, decision, status field, audio delay, Sync Offset dialog

**Files:**
- Create: `src/ui/sync_offset_dialog.h`, `src/ui/sync_offset_dialog.cpp`
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/CMakeLists.txt` (the `yavcu` source list)

**Interfaces:**
- Consumes: `FrameGenMode`, `FrameGenActive`, `Settings::framegen_mode`, `Settings::audio_sync_offset_ms` (Task 1); `StatsSnapshot::added_delay_ms` (Task 2); `OutputStage::setFrameGeneration/frameGenerationActive/frameGenerationError` (Task 4); `Engine::setAudioDelayMs` (Task 5).
- Produces (used by Task 7): the actions `frameGen0`, `frameGen1`, `frameGen2` (Off, Auto, Always x2) in the View submenu `frameGen`, and `syncOffset` in the Audio menu; `MainWindow::frameGenerationActive() const`, `MainWindow::frameGenerationError() const`.

- [ ] **Step 1: The dialog**

`src/ui/sync_offset_dialog.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>

class QSpinBox;

// Audio > Sync Offset: a manual correction of the sound's delay in milliseconds, on top of the delay the
// program adds by itself for frame generation. Positive delays the sound.
class SyncOffsetDialog : public QDialog {
	Q_OBJECT
public:
	SyncOffsetDialog(int current_ms, QWidget *parent);
	int offsetMs() const;

private:
	QSpinBox *spin_;
};
```

`src/ui/sync_offset_dialog.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/sync_offset_dialog.h"
#include <QDialogButtonBox>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

SyncOffsetDialog::SyncOffsetDialog(int current_ms, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Sync Offset"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QLabel *label = new QLabel(tr("&Audio delay in milliseconds (positive delays the sound, negative plays it earlier):"), this);
	label->setWordWrap(true);
	spin_ = new QSpinBox(this);
	spin_->setObjectName(QStringLiteral("syncOffsetValue"));
	spin_->setRange(-1000, 1000);
	spin_->setSingleStep(5);
	spin_->setSuffix(tr(" ms"));
	spin_->setValue(current_ms);
	label->setBuddy(spin_); // the label's text is the spin box's accessible name
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(label);
	layout->addWidget(spin_);
	layout->addWidget(buttons);
	spin_->setFocus();
}

int SyncOffsetDialog::offsetMs() const
{
	return spin_->value();
}
```

Add `ui/sync_offset_dialog.h ui/sync_offset_dialog.cpp` to the `yavcu` source list in `src/CMakeLists.txt` (after `ui/device_dialog.h ui/device_dialog.cpp`; AUTOMOC is already on for the target).

- [ ] **Step 2: `src/ui/main_window.h`**

Add `#include "core/framegen.h"` with the other core includes (if the header includes `core/settings.h` it is already pulled in; add it anyway for clarity). In the public section next to `saveFailureShown()`:

```cpp
	bool frameGenerationActive() const { return stage_ && stage_->frameGenerationActive(); }
	QString frameGenerationError() const { return stage_ ? QString::fromStdString(stage_->frameGenerationError()) : QString(); }
```

(`stage_` is the `std::unique_ptr<OutputStage>` member; if the header only forward-declares `OutputStage`, define these two in `main_window.cpp` instead and declare them in the header.) In the private section next to `showOnPreferredDisplay()`:

```cpp
	void updateFrameGeneration(); // decides, from the mode and the two rates, whether frames are generated; label and audio delay
	void applyAudioDelay(bool force);
	QString frameGenerationText() const;
	bool frame_gen_wanted_ = false;   // what the output stage was last asked
	bool frame_gen_failed_ = false;   // the generator could not run: no new attempt until the mode is changed
	int applied_audio_delay_ms_ = 0;  // what the engine was last given: the automatic part plus the Sync Offset
	bool audio_delay_has_auto_ = false; // that value included the delay frame generation adds
```

- [ ] **Step 3: `src/ui/main_window.cpp`: menus**

Add `#include "ui/sync_offset_dialog.h"`. In `buildMenus()`, in the View menu directly after the Preferred Display submenu's `for` loop (before the `// F10 is taken from the menu bar` comment), add:

```cpp
	QMenu *framegen_menu = view->addMenu(tr("Frame &Generation"));
	framegen_menu->setObjectName(QStringLiteral("frameGen"));
	QActionGroup *framegen_group = new QActionGroup(framegen_menu);
	framegen_group->setExclusive(true);
	const QString framegen_names[3] = {tr("&Off"), tr("&Auto (x2 when the capture is at most half the monitor rate)"),
					   tr("Always &x2")};
	const FrameGenMode framegen_modes[3] = {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always};
	for (int i = 0; i < 3; ++i) {
		QAction *choice = framegen_menu->addAction(framegen_names[i]);
		choice->setObjectName(QStringLiteral("frameGen%1").arg(i));
		choice->setCheckable(true);
		framegen_group->addAction(choice);
		choice->setChecked(settings_.framegen_mode == framegen_modes[i]);
		const FrameGenMode mode = framegen_modes[i];
		connect(choice, &QAction::triggered, this, [this, mode] {
			settings_.framegen_mode = mode;
			frame_gen_failed_ = false; // a changed mode is a new attempt
			updateFrameGeneration();
			feedback(mode == FrameGenMode::Off ? tr("Frame generation off")
				 : mode == FrameGenMode::Auto  ? tr("Frame generation automatic")
							       : tr("Frame generation always x2"));
			scheduleSave();
		});
	}
```

In the Audio menu, after the `mute` action's `connect` block and before `QMenu *help = ...`, add:

```cpp
	audio->addSeparator();
	QAction *sync_offset = audio->addAction(tr("Sync &Offset..."));
	sync_offset->setObjectName(QStringLiteral("syncOffset"));
	connect(sync_offset, &QAction::triggered, this, [this] {
		SyncOffsetDialog dialog(settings_.audio_sync_offset_ms, this);
		if (dialog.exec() != QDialog::Accepted || dialog.offsetMs() == settings_.audio_sync_offset_ms)
			return;
		settings_.audio_sync_offset_ms = dialog.offsetMs();
		applyAudioDelay(true);
		feedback(tr("Sync offset %1 ms").arg(settings_.audio_sync_offset_ms));
		scheduleSave();
	});
```

- [ ] **Step 4: `src/ui/main_window.cpp`: logic**

In the constructor, after `engine_.setMuted(settings_.muted);` add `engine_.setAudioDelayMs(settings_.audio_sync_offset_ms); applied_audio_delay_ms_ = settings_.audio_sync_offset_ms;`. After `startCapture();` (before the `if (settings_.always_on_top)` line) add `updateFrameGeneration();`.

Add these functions after `showOnPreferredDisplay()`:

```cpp
// The text of the status bar's frame generation field.
QString MainWindow::frameGenerationText() const
{
	if (frame_gen_failed_)
		return QStringLiteral("Frame gen: failed");
	if (frame_gen_wanted_)
		return stage_ && stage_->frameGenerationActive() ? QStringLiteral("Frame gen: x2")
								 : QStringLiteral("Frame gen: starting");
	return settings_.framegen_mode == FrameGenMode::Auto ? QStringLiteral("Frame gen: auto (idle)")
							     : QStringLiteral("Frame gen: off");
}

// Called at every poll and when the mode changes: asks the output stage for generation when the mode and
// the two rates say so (the capture rate from the capture timestamps, the monitor rate of the screen the
// window is on), tells the owner once when it could not start, and keeps the field and the audio delay
// in step.
void MainWindow::updateFrameGeneration()
{
	if (!stage_ || !stage_ok_)
		return;
	const uint64_t interval_ns = stage_->captureIntervalNs();
	const double capture_fps = interval_ns ? 1e9 / (double)interval_ns : 0.0;
	const QScreen *current = screen();
	const double monitor_hz = current ? current->refreshRate() : 0.0;
	const bool want = !frame_gen_failed_ && FrameGenActive(settings_.framegen_mode, capture_fps, monitor_hz);
	if (want != frame_gen_wanted_) {
		frame_gen_wanted_ = want;
		stage_->setFrameGeneration(want);
	}
	// A generator that could not start (no AMD driver) or stopped: say it once and stop trying until the
	// mode is changed; the picture keeps showing without it, and the saved setting stays.
	const QString error = QString::fromStdString(stage_->frameGenerationError());
	if (frame_gen_wanted_ && !error.isEmpty()) {
		frame_gen_failed_ = true;
		frame_gen_wanted_ = false;
		stage_->setFrameGeneration(false);
		feedback(tr("Frame generation could not run: %1").arg(error));
	}
	framegen_label_->setText(frameGenerationText());
	applyAudioDelay(false);
}

// The sound's delay: the delay frame generation adds to the picture (measured: how long a real frame waits
// behind its in-between frame), plus the owner's Sync Offset. Changed in steps of at least 3 ms, so the
// sound is not touched for jitter; `force` applies any change (a mode or offset change).
void MainWindow::applyAudioDelay(bool force)
{
	const bool generating = frame_gen_wanted_ && stage_ && stage_->frameGenerationActive();
	const int automatic = generating ? qRound(stage_->stats().added_delay_ms) : 0;
	const int total = std::clamp(automatic + settings_.audio_sync_offset_ms, -1000, 1000);
	// Apply when generation just started or stopped, when forced (a changed Sync Offset), or when the
	// value moved by 3 ms or more.
	const bool changed_state = generating != audio_delay_has_auto_;
	if (total == applied_audio_delay_ms_ && !changed_state)
		return;
	if (!force && !changed_state && std::abs(total - applied_audio_delay_ms_) < 3)
		return;
	audio_delay_has_auto_ = generating;
	applied_audio_delay_ms_ = total;
	engine_.setAudioDelayMs(total);
}
```

In `poll()` (grep for `delay_label_->setText`; the status field updates are there), add `updateFrameGeneration();` as the last statement of the status-update part. `buildStatusBar()` keeps its `framegen_label_->setText(QStringLiteral("Frame gen: off"));` (the field starts at "off"; `updateFrameGeneration()` sets it from then on). Add `#include <cstdlib>` and `#include <algorithm>` to `main_window.cpp` if missing (`std::abs`, `std::clamp`).

- [ ] **Step 5: Build and run the suite**

Run `.\build.bat`. Expected: no warnings; `unit`, `selftest`, `ui`, `frc` pass (the ui check still expects `Frame gen: off` at the start: the default mode is Off, so the field is unchanged); `engine` fails only with the known line.

- [ ] **Step 6: Commit**

```bash
git add src/ui/sync_offset_dialog.h src/ui/sync_offset_dialog.cpp src/ui/main_window.h src/ui/main_window.cpp src/CMakeLists.txt
git commit -m "Add the Frame Generation menu, the status field, the audio delay and the Sync Offset dialog

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 7: UI check section and live-check option

**Files:**
- Create: `src/app/ui_check_framegen.cpp`
- Modify: `src/app/ui_check_sections.h`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `src/app/main.cpp`, `scripts/run-check.ps1`, `src/CMakeLists.txt`

**Interfaces:**
- Consumes: the actions `frameGen0..2`, `syncOffset` and the accessors of Task 6; `StatsSnapshot::generated/added_delay_ms/generate_ms` (Task 2); `FrameGenActive` (Task 1); the harness functions `Line`, `Check`, `RunFor` (look at the top of `src/app/ui_check_audio.cpp` for how a section includes `check_harness.h` and uses them).
- Produces: `uicheck::CheckFrameGeneration(MainWindow &window)`; `UiCheckOptions::framegen` (`yavcu::FrameGenMode`); the command line `yavcu --live-check <report> <seconds> [device text] [fps] [framegen]` where framegen is `off`, `auto` or `always`; `run-check.ps1 -FrameGen <off|auto|always>` (requires `-Fps`).

- [ ] **Step 1: The test-pattern section**

Declare in `src/app/ui_check_sections.h` (inside `namespace uicheck`, after `CheckAudio`'s declaration):

```cpp
// Frame generation on the test pattern: View > Frame Generation > Always x2 makes the output present
// in-between frames (when the AMD runtime is present; the section says "skipped" otherwise), the status
// field follows, and Off stops it with the picture still flowing.
void CheckFrameGeneration(MainWindow &window);
```

`src/app/ui_check_framegen.cpp` (copy the include block and the `using` lines from the top of `src/app/ui_check_audio.cpp`; the body below uses `Line`, `Check`, `RunFor` as that file does, and `StatsSnapshot` from `core/frame_stats.h`):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QString>
#include <QStringList>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/frame_stats.h"
#include "ui/main_window.h"

using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

void CheckFrameGeneration(MainWindow &window)
{
	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *always = window.findChild<QAction *>(QStringLiteral("frameGen2"));
	Check(off && always, "View > Frame Generation has the Off and Always x2 choices");
	if (!off || !always)
		return;

	const yavcu::StatsSnapshot before = window.stats();
	always->trigger();
	RunFor(3000);
	const yavcu::StatsSnapshot after = window.stats();
	const QStringList status = window.statusTexts();
	if (!window.frameGenerationActive()) {
		// Not a failure: a machine without the AMD runtime cannot generate frames; the mode falls back to off.
		Line(QStringLiteral("frame generation: skipped, it did not start: %1")
			     .arg(window.frameGenerationError().isEmpty() ? QStringLiteral("(no reason given)")
									  : window.frameGenerationError()));
		off->trigger();
		RunFor(500);
		return;
	}
	Line(QStringLiteral("frame generation: %1 generated, %2 presented in 3 s, generator %3 ms, added delay %4 ms")
		     .arg(after.generated - before.generated)
		     .arg(after.presented - before.presented)
		     .arg(after.generate_ms, 0, 'f', 2)
		     .arg(after.added_delay_ms, 0, 'f', 2));
	Check(after.generated > before.generated + 30, "frame generation presented in-between frames (more than 30 in 3 s)");
	Check(status.size() == 6 && status[2] == QStringLiteral("Frame gen: x2"), "the frame generation field reads \"Frame gen: x2\"");
	Check(after.presented > before.presented + 30, "the real frames kept flowing with frame generation on");

	off->trigger();
	RunFor(1500);
	const yavcu::StatsSnapshot stopped = window.stats();
	RunFor(1500);
	const yavcu::StatsSnapshot later = window.stats();
	Check(!window.frameGenerationActive(), "Off stops frame generation");
	Check(window.statusTexts().size() == 6 && window.statusTexts()[2] == QStringLiteral("Frame gen: off"),
	      "the frame generation field reads \"Frame gen: off\" again");
	Check(later.generated == stopped.generated, "no in-between frames after Off");
	Check(later.presented > stopped.presented + 15, "the picture still flows after Off");
}

} // namespace uicheck
```

Add `app/ui_check_framegen.cpp` to the `yavcu` source list in `src/CMakeLists.txt` (next to `app/ui_check_theme.cpp`). In `src/app/ui_check.cpp`, in the block `if (!options.live) { uicheck::CheckTheme(...) ... }` add `uicheck::CheckFrameGeneration(window);` as its first statement, so it runs before the theme checks.

- [ ] **Step 2: The live-check option**

`src/app/ui_check.h`: add `#include "core/framegen.h"` and to `UiCheckOptions`:

```cpp
	// Live only: the frame generation mode of the window (the checks use no saved settings).
	yavcu::FrameGenMode framegen = yavcu::FrameGenMode::Off;
```

`src/app/main.cpp`:
- `PrintUsage`: change the live line to `"       yavcu --live-check <report> <seconds> [device text] [fps] [off|auto|always]\n"`.
- `const bool live_check = mode == "--live-check" && argc >= 4 && argc <= 6;` becomes `argc <= 7`.
- The fps block `if (live_check && argc == 6)` becomes `if (live_check && argc >= 6)` (it reads `argv[5]`, unchanged).
- After the fps block add:

```cpp
	yavcu::FrameGenMode framegen = yavcu::FrameGenMode::Off;
	if (live_check && argc == 7 && !yavcu::ParseFrameGenMode(argv[6], &framegen)) {
		std::fprintf(stderr, "The frame generation mode %s is not off, auto or always.\n", argv[6]);
		PrintUsage();
		return 2;
	}
```

- Where the options are filled (next to `options.fps = fps;`): `options.framegen = framegen;`. Add `#include "core/framegen.h"` if `ui_check.h`'s include does not reach `main.cpp`.

`scripts/run-check.ps1`: add the parameter `[string]$FrameGen = ''` after `[int]$Fps = 0,`; after the `-Fps applies to the live mode only` block add:

```powershell
$frameGenGiven = $PSBoundParameters.ContainsKey('FrameGen')
if ($frameGenGiven -and $Mode -ne 'live') {
    Write-Host "-FrameGen applies to the live mode only. The check was not started."
    exit 2
}
if ($frameGenGiven -and (@('off', 'auto', 'always') -notcontains $FrameGen.ToLower())) {
    Write-Host "-FrameGen must be off, auto or always. The check was not started."
    exit 2
}
if ($frameGenGiven -and -not $fpsGiven) {
    Write-Host "-FrameGen needs -Fps as well (the program takes them in that order). The check was not started."
    exit 2
}
```

and where the arguments are built (the line `if ($fpsGiven) { $arguments += [string]$Fps }`) add after it `if ($frameGenGiven) { $arguments += $FrameGen.ToLower() }`. Also add the usage line `#   ... -Mode live [-Seconds n] [-Device text] [-Fps n [-FrameGen off|auto|always]] [-Report path]` to the comment block at the top.

- [ ] **Step 3: The live-check judging**

In `src/app/ui_check.cpp`:

1. Before the `MainWindow window(...)` line, after `ChooseRate`: `settings.framegen_mode = options.live ? options.framegen : yavcu::FrameGenMode::Off;`
2. After the `const StatsSnapshot after = window.stats();` line the existing code computes `presented`; leave it. After the line `Line(check::LossLine(...));` (before `if (!options.live) Check(tap_skipped == 0, ...)`), add:

```cpp
	if (options.live) {
		Line(QStringLiteral("frame generation: mode %1, active %2, %3 generated, added delay %4 ms, generator %5 ms per frame, "
				    "output %6 fps")
			     .arg(QString::fromLatin1(yavcu::FrameGenModeName(options.framegen)),
				  window.frameGenerationActive() ? QStringLiteral("yes") : QStringLiteral("no"))
			     .arg(after.generated - before.generated)
			     .arg(after.added_delay_ms, 0, 'f', 2)
			     .arg(after.generate_ms, 0, 'f', 2)
			     .arg(after.fps, 0, 'f', 2));
	}
```

3. Replace the `Check(status[2] == QStringLiteral("Frame gen: off"), ...)` line and the later live delay check. The status field check becomes:

```cpp
			if (!options.live || options.framegen == yavcu::FrameGenMode::Off)
				Check(status[2] == QStringLiteral("Frame gen: off"), "the frame generation field reads \"Frame gen: off\"");
```

The line `Check(status_text.contains(QStringLiteral("Direct3D 11")) && status_text.contains(QStringLiteral("Frame gen: off")), ...)` becomes a check that names `window.statusTexts()[2]` instead of the fixed text:

```cpp
	Check(status_text.contains(QStringLiteral("Direct3D 11")) && status_text.contains(status.size() == 6 ? status[2] : QString()),
	      "the status announcement names \"Direct3D 11\" and the frame generation field");
```

and the live branch `Check(after.delay_ms <= 25.0, ...)` becomes:

```cpp
			// The frame counts are judged by the frame-count rule above.
			const double monitor_hz = figures_hz;
			const bool expect_generating =
				yavcu::FrameGenActive(options.framegen, rate, monitor_hz);
			if (options.framegen == yavcu::FrameGenMode::Off) {
				Check(after.delay_ms <= 25.0, "the mean delay from pickup to present is at most 25 ms");
			} else {
				const QString fg_message =
					QStringLiteral("frame generation is %1 (mode %2, capture %3 fps, monitor %4 Hz)%5")
						.arg(expect_generating ? QStringLiteral("active") : QStringLiteral("idle"),
						     QString::fromLatin1(yavcu::FrameGenModeName(options.framegen)))
						.arg(rate, 0, 'f', 2)
						.arg(monitor_hz, 0, 'f', 2)
						.arg(window.frameGenerationError().isEmpty() ? QString()
											     : QStringLiteral(": ") + window.frameGenerationError());
				Check(window.frameGenerationActive() == expect_generating, fg_message);
				if (window.frameGenerationActive()) {
					const quint64 generated = after.generated - before.generated;
					Check(generated * 10 >= presented * 9, "in-between frames were presented for at least 90 % of the real frames");
					Check(after.delay_ms <= 25.0 + 33.0, "the mean delay from pickup to present is at most 58 ms (25 ms plus 33 ms)");
					Check(after.generate_ms <= 8.0, "the generator took at most 8 ms per frame");
					if (monitor_hz >= rate * 2.0 * 0.97) {
						Check(after.jitter_ms <= 2.0, "the present interval jitter is at most 2 ms standard deviation");
						Check(std::abs(after.fps - rate * 2.0) <= rate * 2.0 * 0.05, "the output rate is within 5 % of twice the capture rate");
					}
				}
			}
```

where `figures_hz` is the monitor refresh rate the check already collects with `check::MonitorOf(window, &figures.monitor, &figures.refresh_hz);` inside the frame-count block: hoist `double figures_hz = 0.0;` above that block, and after the `MonitorOf` call add `figures_hz = figures.refresh_hz;`. (`Check` in this file takes a `const char *` or a `QString`, as its existing calls show.) Add `#include <cmath>` and `#include "core/framegen.h"` if missing.

- [ ] **Step 4: Build and run**

Run `.\build.bat` (no warnings; `unit`, `selftest`, `frc` pass; `ui` now includes the frame generation section: read `build\app\ui-check-report.txt` and quote its `frame generation:` line, which on this machine must show generated frames, not "skipped"; `engine` fails only with the known line).

Then run the first-run check (it must still pass) and a short live run with frame generation off, to prove the live path is unchanged:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode first-run -Report build\plan2b\first-run-task7.txt
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Seconds 20 -Device GC573 -Fps 30 -FrameGen off -Report build\plan2b\live-off-task7.txt
```

Both need the capture card and OBS Studio closed (the script refuses with exit 4 otherwise: say so; do not close OBS). Expected: both PASS; the live report's `frame generation:` line reads `mode off, active no`.

- [ ] **Step 5: Commit**

```bash
git add src/app/ui_check_framegen.cpp src/app/ui_check_sections.h src/app/ui_check.h src/app/ui_check.cpp src/app/main.cpp scripts/run-check.ps1 src/CMakeLists.txt
git commit -m "Check frame generation on the test pattern and in the live check

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

### Task 8: Measure it on the monitors, and the handoff

**Files:**
- Modify: `HANDOFF.md`, `docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md` (only where the code differs)

- [ ] **Step 1: Which monitors exist**

Run the first-run check (`-Mode first-run -Report build\plan2b\first-run-final.txt`) and read its `screens:` line and `window on ...` lines. Record the connected screens, their names and refresh rates (the live report's `window on monitor:` line prints the rate in Hz). The target of this plan is a 60 Hz monitor; say plainly whether one is connected.

- [ ] **Step 2: Live runs on the GC573 at 30 fps**

If a 60 Hz monitor is connected, put the window on it first: set `preferred=` to its Display number in `dist\bin\64bit\yavcu.ini` is NOT done by this task (the owner's file). Instead the checks open on the screen Qt gives them; to land on the 60 Hz monitor, the owner makes it the Windows primary monitor. State in the report which monitor each run used.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 30 -FrameGen off    -Report build\plan2b\live-off.txt
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 30 -FrameGen always -Report build\plan2b\live-always.txt
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 30 -FrameGen auto   -Report build\plan2b\live-auto.txt
```

Read each report. Record, per run: the monitor and rate, `RESULT`, presented/generated, output fps, jitter, mean delay, added delay, generator ms per frame, every FAIL line. Do not change a check to make it pass: a failure that comes from the monitor (for example the 42 Hz monitor cannot show 60 fps, so `always` there reports a lower output rate) is reported as it is, with its cause. If a failure points at the code (generator over 8 ms, delay over 58 ms, jitter over 2 ms on a 60 Hz monitor), stop and report the figures: the numbers decide the next step (the settle-first items of the earlier handoff: the pacing of the output, the late GPU copies under load, the frame budget).

- [ ] **Step 3: Update `HANDOFF.md`**

- Header state: plan 2 (frame generation) on its branch/merged, with the figures of step 2.
- "What exists": the View > Frame Generation submenu (Off, Auto, Always x2), the status field values (`Frame gen: off`, `x2`, `auto (idle)`, `starting`, `failed`), Audio > Sync Offset..., `yavcu.ini` keys `[framegen] mode` and `[audio] sync_offset_ms`, the `frc` ctest entry and `yavcu_frc_check`, the live-check argument (`-FrameGen`).
- "Spec targets": replace the "not measured on the 60 Hz monitor" lines with the measured figures (or say they could not be measured and why).
- "Known limits": remove the output-pacing limit text that this plan replaced (60 fps capture on a monitor slower than 60 Hz still drops frames at the output with generation off); add: Direct3D 11 only; AMD only (no AMF runtime means a status message and mode off for the session); the in-between frame uses `FRC_x2_PRESENT` profile high; the audio delay steps in 3 ms and the measured added delay is the one refresh between the two presents; behaviour under GPU load from other programs not measured; frame quality on real video not judged by a check.
- "For the owner to check": add steps: (a) View > Frame Generation > Always x2 with the console picture moving: smoother, no doubled or smeared edges (by eye); (b) Auto on the 60 Hz monitor at 30 fps shows `Frame gen: x2`, on a monitor too slow for it `auto (idle)`; (c) Audio > Sync Offset...: change it while the sound plays, lip sync follows, the value is kept after a restart; (d) compare sound and picture with generation on and off: the sound should not run ahead of the picture; (e) with AMD's driver absent, or if it fails: a message and `Frame gen: failed` (cannot be produced here).
- "Next plans": remove item 2.

- [ ] **Step 4: Compare the spec with what was built**

Reread piece B of the spec; correct its wording where the code differs (for example the status field values, the Auto menu text, the 3 ms steps of the audio delay, the live-check argument).

- [ ] **Step 5: Final run and commit**

```powershell
.\build.bat
```

Expected: no warnings; `unit`, `selftest`, `ui`, `frc` pass; `engine` fails only with the known WASAPI line (report it as it is). Copy the test counts into HANDOFF's "Build and run" block from the output.

```bash
git add HANDOFF.md docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md
git commit -m "Record frame generation, its measurements and the owner's checks in the handoff

Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>"
```

---

## Self-review

- **Spec coverage (piece B):** modes Off/Auto/Always in the settings and View menu (Tasks 1, 6); Auto rule with slack (Task 1); AMF x2, profile high, fallback off, submit twice, own device (Tasks 3, 4); fallback to Off with a message when AMF is missing or fails (Tasks 3, 4, 6); pacer: in-between frame then real frame, each one vblank, Off keeps newest-frame-only (Task 4); audio delay equal to the measured added delay plus Sync Offset dialog saved as `audio.sync_offset_ms` (Tasks 2, 5, 6); measures in the status bar and Announce Status (Tasks 2, 6); live check at 30 fps with the 25 ms + 33 ms delay, 8 ms generator, 2 ms jitter (Task 7); settle-by-running items (Task 8: pacing, late copies and frame budget are measured by the live runs; "query only against submit twice by eye" is not done: submit twice is built as the spec says, and the owner's step (a) judges the picture by eye).
- **Placeholders:** none; the two spots that depend on an unread file are marked with the file to copy from (`ui_check_audio.cpp` include block, the `Check` overloads) and a fallback instruction.
- **Type consistency:** `FrameGenMode`, `FrameGenActive`, `ParseFrameGenMode`, `FrameGenModeName` (Task 1) are used with those names in Tasks 6 and 7; `onGeneratedPresent(uint64_t, double)` and the three snapshot fields (Task 2) match Tasks 4 and 7; `AmfFrc::process(ID3D11Texture2D*, int64_t, int64_t, ID3D11Texture2D**, std::string*)` (Task 3) matches Task 4; `PresentParams::generated`, `displayFrames`, `lastGenerateMs`, `frameGenerationOn/Error` (Task 4) match the output stage and the window; `setAudioDelayMs/audioDelayMs` (Task 5) match Task 6; action names `frameGen0..2` and `syncOffset` match between Tasks 6 and 7.
