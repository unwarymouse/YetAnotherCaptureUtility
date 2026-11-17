# Sync Test (F8) and Status Bar Volume Control Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** F8 (Audio > Sync Test) shows one solid dark gray frame and mixes a 50 ms 2 kHz beep into the game's sound at the same source time, then measures when the gray frame reached the screen and when the beep left the sound device, and reports "Sound 12 ms early" (and an advanced "Sync" figure); the live check can do the same 5 times. The status bar gets a mute button and a volume slider.

**Architecture:** The frame tap (the program's hidden libobs filter on the capture source) also filters sound: an armed mark sets the beep's time B from the next sound packet (plus 150 ms), mixes the beep from B, and publishes the first video frame at or after B as a gray frame with `FrameMessage::sync_mark`. The output stage records the first present showing that frame and its screen time. A WASAPI loopback recorder records the sound device; a pure detector finds the beep. Pure functions (`core/sync_tone`, `core/sync_test`) do the beep, the detection, the gap and the texts. The window ties them together (`main_window_audio.cpp`) and adds `VolumeControl` (button and slider) to the status bar.

**Tech Stack:** C++20, MSVC `/W4`, Qt 6 Widgets, libobs filters (`filter_audio`, `filter_video`), Direct3D 11 (`ClearRenderTargetView`), WASAPI loopback (`IAudioClient`, `IAudioCaptureClient`), the repo's unit framework (`tests/check.h`), the app's own checks (`--selftest`, `--ui-check`, `--live-check`), `tests/engine_check.cpp`.

**Spec:** `docs/superpowers/specs/2026-11-17-sync-test-and-volume-design.md`. Every statement in it is binding; read it before starting a task. Choices this plan makes where the design is silent are listed in "Decisions made in this plan" at the end.

## Global Constraints

- Work on branch `plan-10-sync-test-volume`; never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20.
- LF line endings (`.gitattributes` has `* text=auto eol=lf`; `.bat` files stay CRLF).
- Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Licence GPL-2.0-or-later.
- Nothing under `obs-studio/` is touched; OBS headers only under `src/engine/`.
- Never start, stop or kill `obs64.exe`.
- Implementers do not run the live or first-run check (they open the capture card; the controller runs them). Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or `dist\bin\64bit\yavcu.ini`.
- The program sends no announcement to a screen reader; messages are status bar text (`MainWindow::feedback`). A check's window records message texts (`messages_for_check_`).
- Every control has an accessible name that contains its visible label or its role's meaning, and is reachable from the keyboard. All user-visible text is plain English.
- The checks stay silent except the live check's `-SyncTest` marks (the spec allows 5 beeps there).
- The gray is (48, 48, 48). The beep is 2 kHz, 50 ms, 5 ms linear fade in and out, amplitude 0.5 (-6 dBFS). B = the first sound packet's time after arming + 150 ms. The test listens 2.5 s. "In step" is a rounded gap of at most 2 ms.
- The sound delay rule (`applyAudioDelay`, `AdaptiveAudioDelayMs`) is NOT changed in this plan.
- Do not weaken or remove an existing check or tolerance. Where this plan changes an existing check, the step says why and what stays judged; nothing else may change.
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A`; `ui` fails now and then on "the frame tap skipped no frame during the check" and on "no window of the check took the keyboard focus" (with the menu-focus lines) when another program takes the focus (run it again, up to four runs, and report every run); `selftest` and `ui` fail now and then on the generator's timing lines and Adaptive's Gen and Audio figure lines while other programs load the graphics card (rerun up to three times, report every run). "The message fits the room ..." is no longer a known failure after Task 6: it must pass. Any other failing line is the implementer's.
- Commit messages end with the attribution line of the implementer's own session's model: `Co-Authored-By: Claude <model> <noreply@anthropic.com>`, where `<model>` is that model's name (for example `Opus 5.5`). In the commit blocks below it is written `Claude <model>`; write your own model's name there.
- Comments in plain full sentences, tabs for indentation, the surrounding code's style. New source files go into `src/CMakeLists.txt` (or `tests/CMakeLists.txt`) next to their neighbours.

### Commands used in every task (PowerShell, in the repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Expected at the end of every task: no compiler warning; ctest entries `unit`, `selftest`, `ui`, `frc` pass (apart from the known lines above); `engine` fails only on the known line. A failure of the build itself prints `Build failed.`. Reports: `build\app\selftest-report.txt`, `build\app\ui-check-report.txt`.
- Fast unit loop (only the test program):
  ```powershell
  . .\scripts\env.ps1
  & $CMake --build build\app --config RelWithDebInfo --target yavcu_tests
  $env:PATH = "$PWD\dist\bin\64bit;$env:PATH"; .\build\app\tests\RelWithDebInfo\yavcu_tests.exe sync
  ```
  The argument is a substring of the test names to run; the last line is `N tests, 0 failures` when they pass.
- The engine check alone (after a full or `yavcu_engine_check` build):
  ```powershell
  . .\scripts\env.ps1
  & $CTest --test-dir build\app -C RelWithDebInfo -R '^engine$' --output-on-failure
  ```
- Counting a report's checks (Git Bash): `grep -c '^\[PASS\]' build/app/selftest-report.txt; grep -c '^\[FAIL\]' build/app/selftest-report.txt` (the same for `ui-check-report.txt`).

---

## File structure

| File | Task | Responsibility |
| --- | --- | --- |
| `src/core/sync_tone.h`, `.cpp` (new) | 1 | The beep's samples, mixing it into planar sound, the 2 kHz detector, sample times of a recording. Pure. |
| `src/core/sync_test.h`, `.cpp` (new) | 2 | The gap from the four times, the result kinds, the message and figure texts, the median. Pure. |
| `tests/test_sync_tone.cpp`, `tests/test_sync_test.cpp` (new) | 1, 2 | Their unit tests. |
| `src/core/frame_message.h` | 3 | `FrameMessage::sync_mark`. |
| `src/engine/frame_tap.h`, `.cpp` | 3 | The mark: sound filter (beep), video filter (the frame at or after B), gray slot, `armSyncMark`, `syncMark`, `cancelSyncMark`. |
| `tests/engine_check.cpp` | 3, 4 | The mark on the test pattern with sound; the loopback recorder opens or reports why not. |
| `src/engine/loopback_capture.h`, `.cpp` (new) | 4 | `LoopbackRecorder`: WASAPI loopback of one output device on its own thread, mono samples with QPC times. |
| `src/output/output_stage.h`, `.cpp` | 5 | `watchSyncMark`, `stopSyncWatch`, `syncSeen`: the marked frame's first present and its screen time. |
| `src/app/selftest_sync.h`, `.cpp` (new), `src/app/selftest.cpp` | 5 | The self-test section: Off, x2, Adaptive, x3. |
| `src/ui/volume_control.h`, `.cpp` (new) | 6 | The mute button and the slider as one widget. |
| `src/ui/main_window_audio.cpp` (new) | 6, 7 | The Audio menu (moved from `main_window_menus.cpp`), the volume control's wiring, the sync test. |
| `src/ui/main_window.h`, `main_window.cpp`, `main_window_menus.cpp`, `main_window_status.cpp`, `main_window_checks.cpp` | 6, 7 | Members, `feedback`'s focus rule, the status bar, the Sync figure, check accessors. |
| `src/app/ui_check_volume.cpp` (new), `ui_check_sections.h`, `ui_check.cpp` | 6, 7 | The UI check's volume control and Sync Test sections. |
| `src/core/screenshot.h`, `src/core/settings.h`, `.cpp`, `src/ui/settings_dialog.h`, `.cpp`, `main_window_screenshots.cpp` | 8 | The Sync Test key in `[keys]` and File > Settings.... |
| `src/app/main.cpp`, `src/app/ui_check.h`, `ui_check.cpp`, `src/app/ui_check_sync.cpp` (new), `scripts/run-check.ps1` | 9 | `--sync-test` / `-SyncTest`: 5 marks after the measuring period. |
| `HANDOFF.md` | 9 | Plan 10's paragraph, owner steps 49 and 50, "Live runs of plan 10". |

---

### Task 1: The beep and its detector (`core/sync_tone`)

**Files:**
- Create: `src/core/sync_tone.h`, `src/core/sync_tone.cpp`, `tests/test_sync_tone.cpp`
- Modify: `src/CMakeLists.txt` (yavcu_core list, after `core/sound_device.h core/sound_device.cpp`), `tests/CMakeLists.txt` (after `test_pace_catch_up.cpp`)

**Interfaces:**
- Produces (later tasks use exactly these):
  ```cpp
  namespace yavcu {
  inline constexpr double kBeepHz = 2000.0;
  inline constexpr uint64_t kBeepNs = 50'000'000;
  inline constexpr uint64_t kBeepFadeNs = 5'000'000;
  inline constexpr float kBeepAmplitude = 0.5f;
  inline constexpr uint64_t kBeepLeadNs = 150'000'000;
  float BeepSample(uint64_t ns_since_start);
  bool MixBeep(float *const *planes, uint32_t channels, uint32_t frames, uint64_t first_ns, uint32_t rate, uint64_t beep_ns);
  struct TimedSamples { uint32_t rate = 0; std::vector<float> mono; std::vector<std::pair<size_t, uint64_t>> anchors; };
  uint64_t SampleTimeNs(const TimedSamples &samples, size_t index);
  double ToneAmplitude(const float *samples, size_t count, uint32_t rate);
  bool FindBeepStart(const std::vector<float> &mono, uint32_t rate, size_t *start_index);
  }
  ```

- [ ] **Step 1: Write the failing tests** in `tests/test_sync_tone.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "core/sync_tone.h"

using namespace yavcu;

namespace {

// A repeatable noise in -amplitude..amplitude (a linear congruential generator).
struct Noise {
	uint32_t state = 12345;
	float next(float amplitude)
	{
		state = state * 1664525u + 1013904223u;
		return amplitude * (2.0f * (float)(state >> 8) / (float)(1u << 24) - 1.0f);
	}
};

std::vector<float> WithBeep(std::vector<float> mono, uint32_t rate, size_t beep_index)
{
	float *planes[1] = {mono.data()};
	const uint64_t first_ns = 1'000'000'000ull;
	const uint64_t beep_ns = first_ns + (uint64_t)beep_index * 1'000'000'000ull / rate;
	MixBeep(planes, 1, (uint32_t)mono.size(), first_ns, rate, beep_ns);
	return mono;
}

bool Near(size_t found, size_t expected, size_t tolerance)
{
	return found + tolerance >= expected && found <= expected + tolerance;
}

} // namespace

TEST(sync_tone_beep_shape)
{
	CHECK_EQ(BeepSample(0), 0.0f);
	CHECK_EQ(BeepSample(kBeepNs), 0.0f);
	CHECK_EQ(BeepSample(kBeepNs + 1), 0.0f);
	float peak = 0.0f;
	for (uint64_t ns = 0; ns < kBeepNs; ns += 10'000)
		peak = std::max(peak, std::fabs(BeepSample(ns)));
	CHECK(peak > 0.49f && peak <= 0.5f);
	// The fade: at 1 ms in, at most a fifth of the amplitude.
	float early = 0.0f;
	for (uint64_t ns = 0; ns <= 1'000'000; ns += 10'000)
		early = std::max(early, std::fabs(BeepSample(ns)));
	CHECK(early <= 0.101f);
}

TEST(sync_tone_mix_places_beep)
{
	const uint32_t rate = 48000;
	std::vector<float> left(4800, 0.0f), right(4800, 0.0f);
	float *planes[2] = {left.data(), right.data()};
	const uint64_t first_ns = 1'000'000'000ull;
	const uint64_t beep_ns = first_ns + 10'000'000; // sample 480
	CHECK(MixBeep(planes, 2, 4800, first_ns, rate, beep_ns)); // 100 ms: the block reaches the beep's end
	for (size_t i = 0; i < 480; ++i)
		CHECK_EQ(left[i], 0.0f);
	CHECK_NEAR(left[480 + 12], BeepSample(250'000), 1e-6f);
	CHECK_NEAR(left[480 + 1200], BeepSample(25'000'000), 1e-6f);
	CHECK_EQ(left[480 + 2400], 0.0f); // 50 ms after the start: over
	bool same = true;
	for (size_t i = 0; i < left.size(); ++i)
		same = same && left[i] == right[i];
	CHECK(same);
	std::vector<float> early(480, 0.0f);
	float *early_planes[1] = {early.data()};
	CHECK(!MixBeep(early_planes, 1, 480, first_ns, rate, beep_ns)); // ends before the beep: not done
}

TEST(sync_tone_mix_across_blocks)
{
	const uint32_t rate = 48000;
	const uint64_t first_ns = 2'000'000'000ull;
	const uint64_t beep_ns = first_ns + 20'000'000;
	std::vector<float> whole(2400, 0.0f), split(2400, 0.0f);
	float *w[1] = {whole.data()};
	MixBeep(w, 1, 2400, first_ns, rate, beep_ns);
	float *a[1] = {split.data()};
	float *b[1] = {split.data() + 1200};
	MixBeep(a, 1, 1200, first_ns, rate, beep_ns);
	MixBeep(b, 1, 1200, first_ns + 25'000'000, rate, beep_ns);
	bool same = true;
	for (size_t i = 0; i < whole.size(); ++i)
		same = same && std::fabs(whole[i] - split[i]) < 1e-6f;
	CHECK(same);
}

TEST(sync_tone_find_clean)
{
	const std::vector<float> mono = WithBeep(std::vector<float>(48000, 0.0f), 48000, 19200);
	size_t start = 0;
	CHECK(FindBeepStart(mono, 48000, &start));
	CHECK(Near(start, 19200, 48));
}

TEST(sync_tone_find_in_noise)
{
	Noise noise;
	std::vector<float> mono(48000);
	for (float &v : mono)
		v = noise.next(0.3f);
	mono = WithBeep(mono, 48000, 24000);
	size_t start = 0;
	CHECK(FindBeepStart(mono, 48000, &start));
	CHECK(Near(start, 24000, 48));
}

TEST(sync_tone_find_with_music)
{
	// A note at 440 Hz and a quieter one right at 2 kHz all the time: the baseline is the 2 kHz one.
	std::vector<float> mono(48000);
	for (size_t i = 0; i < mono.size(); ++i) {
		const double t = (double)i / 48000.0;
		mono[i] = (float)(0.3 * std::sin(2.0 * 3.141592653589793 * 440.0 * t) +
				  0.05 * std::sin(2.0 * 3.141592653589793 * 2000.0 * t + 1.0));
	}
	mono = WithBeep(mono, 48000, 28800);
	size_t start = 0;
	CHECK(FindBeepStart(mono, 48000, &start));
	CHECK(Near(start, 28800, 48));
}

TEST(sync_tone_find_none)
{
	Noise noise;
	std::vector<float> mono(48000);
	for (float &v : mono)
		v = noise.next(0.3f);
	size_t start = 0;
	CHECK(!FindBeepStart(mono, 48000, &start));
	CHECK(!FindBeepStart(std::vector<float>(48000, 0.0f), 48000, &start));
	CHECK(!FindBeepStart(std::vector<float>(10, 0.0f), 48000, &start));
	CHECK(!FindBeepStart(mono, 0, &start));
}

TEST(sync_tone_find_at_44100)
{
	const std::vector<float> mono = WithBeep(std::vector<float>(44100, 0.0f), 44100, 13230);
	size_t start = 0;
	CHECK(FindBeepStart(mono, 44100, &start));
	CHECK(Near(start, 13230, 44));
}

TEST(sync_tone_sample_time)
{
	TimedSamples s;
	s.rate = 48000;
	CHECK_EQ(SampleTimeNs(s, 0), 0ull);
	s.anchors = {{0, 1000}, {480, 20'000'000}};
	CHECK_EQ(SampleTimeNs(s, 0), 1000ull);
	CHECK_EQ(SampleTimeNs(s, 48), 1000ull + 48ull * 1'000'000'000ull / 48000);
	CHECK_EQ(SampleTimeNs(s, 480), 20'000'000ull);
	CHECK_EQ(SampleTimeNs(s, 960), 30'000'000ull);
}
```

Add `test_sync_tone.cpp` to `tests/CMakeLists.txt` after `test_pace_catch_up.cpp`.

- [ ] **Step 2: Run them to see them fail.** Build `yavcu_tests` (fast loop). Expected: the build fails, `core/sync_tone.h` not found.

- [ ] **Step 3: Write the header** `src/core/sync_tone.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace yavcu {

// The sync test's beep (plan 10): a 2 kHz sine of 50 ms with a 5 ms linear fade in and out, amplitude 0.5 (-6 dBFS). It is
// mixed into the capture source's sound from the time B = the first sound packet's time after the test is armed plus
// kBeepLeadNs (the source's own clock, before libobs's sync offset).
inline constexpr double kBeepHz = 2000.0;
inline constexpr uint64_t kBeepNs = 50'000'000;
inline constexpr uint64_t kBeepFadeNs = 5'000'000;
inline constexpr float kBeepAmplitude = 0.5f;
inline constexpr uint64_t kBeepLeadNs = 150'000'000;

// The beep's value `ns_since_start` after its start; 0 at and after kBeepNs.
float BeepSample(uint64_t ns_since_start);

// Adds the beep, which starts at beep_ns, to `frames` samples of each of `channels` planes (a null plane is skipped) whose
// first sample is at first_ns, `rate` samples a second. Samples before beep_ns or at or after its end are unchanged. True
// when the block reaches the beep's end (nothing of it is left for a later block).
bool MixBeep(float *const *planes, uint32_t channels, uint32_t frames, uint64_t first_ns, uint32_t rate, uint64_t beep_ns);

// A recording: mono samples and the times of some of them (the first sample of each packet: its index and its time on the
// NowNs() clock), indexes rising.
struct TimedSamples {
	uint32_t rate = 0;
	std::vector<float> mono;
	std::vector<std::pair<size_t, uint64_t>> anchors;
};

// The time of sample `index`, counted from the last anchor at or before it; 0 when there is none (or no rate).
uint64_t SampleTimeNs(const TimedSamples &samples, size_t index);

// The amplitude of kBeepHz in `count` samples (Goertzel): a sine of amplitude A at that frequency gives about A.
double ToneAmplitude(const float *samples, size_t count, uint32_t rate);

// Where the beep starts in `mono`. Windows of 2 ms every 1 ms; the baseline is the largest kBeepHz amplitude among the
// windows of the first 100 ms; the beep is there when 30 windows in a row are above max(3 x baseline, 0.005); its start
// is the centre of the first window (going back from that run) whose amplitude is at least half the run's peak, minus
// half the fade. False when it is not found.
bool FindBeepStart(const std::vector<float> &mono, uint32_t rate, size_t *start_index);

} // namespace yavcu
```

- [ ] **Step 4: Write** `src/core/sync_tone.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/sync_tone.h"
#include <algorithm>
#include <cmath>

namespace yavcu {

namespace {
constexpr double kPi = 3.141592653589793;
}

float BeepSample(uint64_t ns)
{
	if (ns >= kBeepNs)
		return 0.0f;
	double envelope = 1.0;
	if (ns < kBeepFadeNs)
		envelope = (double)ns / (double)kBeepFadeNs;
	else if (ns > kBeepNs - kBeepFadeNs)
		envelope = (double)(kBeepNs - ns) / (double)kBeepFadeNs;
	return (float)(kBeepAmplitude * envelope * std::sin(2.0 * kPi * kBeepHz * (double)ns / 1e9));
}

bool MixBeep(float *const *planes, uint32_t channels, uint32_t frames, uint64_t first_ns, uint32_t rate, uint64_t beep_ns)
{
	if (rate == 0)
		return false;
	const uint64_t end_ns = beep_ns + kBeepNs;
	for (uint32_t i = 0; i < frames; ++i) {
		const uint64_t t = first_ns + (uint64_t)i * 1'000'000'000ull / rate;
		if (t < beep_ns || t >= end_ns)
			continue;
		const float value = BeepSample(t - beep_ns);
		for (uint32_t c = 0; c < channels; ++c)
			if (planes[c])
				planes[c][i] += value;
	}
	return first_ns + (uint64_t)frames * 1'000'000'000ull / rate >= end_ns;
}

uint64_t SampleTimeNs(const TimedSamples &samples, size_t index)
{
	const std::pair<size_t, uint64_t> *anchor = nullptr;
	for (const auto &a : samples.anchors) {
		if (a.first > index)
			break;
		anchor = &a;
	}
	if (!anchor || samples.rate == 0)
		return 0;
	return anchor->second + (uint64_t)(index - anchor->first) * 1'000'000'000ull / samples.rate;
}

double ToneAmplitude(const float *samples, size_t count, uint32_t rate)
{
	if (count == 0 || rate == 0)
		return 0.0;
	const double w = 2.0 * kPi * kBeepHz / (double)rate;
	const double coeff = 2.0 * std::cos(w);
	double s1 = 0.0, s2 = 0.0;
	for (size_t i = 0; i < count; ++i) {
		const double s0 = (double)samples[i] + coeff * s1 - s2;
		s2 = s1;
		s1 = s0;
	}
	const double re = s1 - s2 * std::cos(w);
	const double im = s2 * std::sin(w);
	return 2.0 * std::sqrt(re * re + im * im) / (double)count;
}

bool FindBeepStart(const std::vector<float> &mono, uint32_t rate, size_t *start_index)
{
	if (rate == 0)
		return false;
	const size_t window = std::max<size_t>(8, (size_t)std::lround(rate * 0.002));
	const size_t hop = std::max<size_t>(1, (size_t)std::lround(rate * 0.001));
	if (mono.size() < window)
		return false;
	const size_t windows = (mono.size() - window) / hop + 1;
	std::vector<double> amplitude(windows);
	for (size_t w = 0; w < windows; ++w)
		amplitude[w] = ToneAmplitude(mono.data() + w * hop, window, rate);
	const size_t baseline_windows = std::min(windows, (size_t)std::lround(rate * 0.1) / hop);
	double baseline = 0.0;
	for (size_t w = 0; w < baseline_windows; ++w)
		baseline = std::max(baseline, amplitude[w]);
	const double threshold = std::max(3.0 * baseline, 0.005);
	constexpr size_t kNeeded = 30;
	size_t run = 0;
	for (size_t w = baseline_windows; w < windows; ++w) {
		run = amplitude[w] > threshold ? run + 1 : 0;
		if (run < kNeeded)
			continue;
		const size_t first = w + 1 - kNeeded;
		double peak = 0.0;
		for (size_t k = first; k <= w; ++k)
			peak = std::max(peak, amplitude[k]);
		size_t s = first;
		while (s > baseline_windows && amplitude[s - 1] >= 0.5 * peak)
			--s;
		while (s < w && amplitude[s] < 0.5 * peak)
			++s;
		const double centre = (double)(s * hop) + (double)window / 2.0;
		const double start = centre - (double)rate * ((double)kBeepFadeNs / 2.0) / 1e9;
		*start_index = start <= 0.0 ? 0 : (size_t)std::lround(start);
		return true;
	}
	return false;
}

} // namespace yavcu
```

Add `core/sync_tone.h core/sync_tone.cpp` to `yavcu_core` in `src/CMakeLists.txt` after `core/sound_device.h core/sound_device.cpp` (move the closing `)` accordingly).

- [ ] **Step 5: Run the tests.** Fast loop with argument `sync_tone`. Expected: `9 tests, 0 failures`. If only the three `Near(...)` start checks fail with a constant offset (the same sign and size in all of them, under 2 ms), report the offsets before changing anything: the rule in the header is the spec's.

- [ ] **Step 6: Build everything.** `.\build.bat`. Expected as in the Commands section (no other change).

- [ ] **Step 7: Commit**

```bash
git add src/core/sync_tone.h src/core/sync_tone.cpp tests/test_sync_tone.cpp src/CMakeLists.txt tests/CMakeLists.txt
git commit -m "Sync test: the beep, mixing it into planar sound, and its 2 kHz detector (core/sync_tone)

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

### Task 2: The gap and the texts (`core/sync_test`)

**Files:**
- Create: `src/core/sync_test.h`, `src/core/sync_test.cpp`, `tests/test_sync_test.cpp`
- Modify: `src/CMakeLists.txt` (after `core/sync_tone.*`), `tests/CMakeLists.txt` (after `test_sync_tone.cpp`)

**Interfaces:**
- Produces:
  ```cpp
  namespace yavcu {
  enum class SyncResult { Measured, NoSound, NotShown, NoBeepHeard };
  struct SyncInputs { uint64_t beep_ns = 0; uint64_t frame_ns = 0; uint64_t seen_ns = 0; uint64_t heard_ns = 0; };
  struct SyncOutcome { SyncResult result = SyncResult::NoBeepHeard; double gap_ms = 0.0; };
  SyncOutcome EvaluateSync(const SyncInputs &in);
  std::string SyncMessage(const SyncOutcome &outcome);
  std::string SyncFigureText(const SyncOutcome *outcome);
  enum class SyncRefusal { NoPicture, Muted, NoRecorder };
  std::string SyncRefusalMessage(SyncRefusal refusal);
  double MedianMs(std::vector<double> values);
  }
  ```

- [ ] **Step 1: Write the failing tests** `tests/test_sync_test.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/sync_test.h"

using namespace yavcu;

TEST(sync_test_evaluate_order)
{
	CHECK(EvaluateSync({0, 0, 0, 0}).result == SyncResult::NoSound);
	CHECK(EvaluateSync({100, 0, 0, 0}).result == SyncResult::NotShown);
	CHECK(EvaluateSync({100, 120, 0, 900}).result == SyncResult::NotShown);
	CHECK(EvaluateSync({100, 120, 500, 0}).result == SyncResult::NoBeepHeard);
	CHECK(EvaluateSync({100, 120, 500, 900}).result == SyncResult::Measured);
}

TEST(sync_test_gap)
{
	// Heard 12 ms before the frame was seen, the frame 10 ms after the beep in the source:
	// (heard - seen) + (frame - beep) = -12 + 10 = -2 ms.
	const uint64_t ms = 1'000'000;
	SyncOutcome o = EvaluateSync({1000 * ms, 1010 * ms, 5000 * ms, 4988 * ms});
	CHECK(o.result == SyncResult::Measured);
	CHECK_NEAR(o.gap_ms, -2.0, 1e-9);
	// Perfect pipelines: both 80 ms after their source time.
	o = EvaluateSync({1000 * ms, 1016 * ms, 1096 * ms, 1080 * ms});
	CHECK_NEAR(o.gap_ms, 0.0, 1e-9);
	// The sound 40 ms later than the picture.
	o = EvaluateSync({1000 * ms, 1000 * ms, 1080 * ms, 1120 * ms});
	CHECK_NEAR(o.gap_ms, 40.0, 1e-9);
}

TEST(sync_test_messages)
{
	CHECK_EQ(SyncMessage({SyncResult::Measured, -12.4}), std::string("Sound 12 ms early"));
	CHECK_EQ(SyncMessage({SyncResult::Measured, 7.6}), std::string("Sound 8 ms late"));
	CHECK_EQ(SyncMessage({SyncResult::Measured, 2.4}), std::string("Sound and picture in step"));
	CHECK_EQ(SyncMessage({SyncResult::Measured, -2.4}), std::string("Sound and picture in step"));
	CHECK_EQ(SyncMessage({SyncResult::Measured, 2.6}), std::string("Sound 3 ms late"));
	CHECK_EQ(SyncMessage({SyncResult::NoSound, 0.0}), std::string("Sync test: the source has no sound"));
	CHECK_EQ(SyncMessage({SyncResult::NotShown, 0.0}), std::string("Sync test: the frame was not shown"));
	CHECK_EQ(SyncMessage({SyncResult::NoBeepHeard, 0.0}),
		 std::string("Sync test: no beep heard (muted, volume 0, or another sound device)"));
	CHECK_EQ(SyncRefusalMessage(SyncRefusal::NoPicture), std::string("Sync test: no picture"));
	CHECK_EQ(SyncRefusalMessage(SyncRefusal::Muted), std::string("Sync test: unmute the sound first"));
	CHECK_EQ(SyncRefusalMessage(SyncRefusal::NoRecorder), std::string("Sync test: the sound device could not be recorded"));
}

TEST(sync_test_figure)
{
	CHECK_EQ(SyncFigureText(nullptr), std::string("Sync --"));
	const SyncOutcome early{SyncResult::Measured, -12.4};
	const SyncOutcome late{SyncResult::Measured, 7.6};
	const SyncOutcome zero{SyncResult::Measured, 0.3};
	const SyncOutcome failed{SyncResult::NoBeepHeard, 0.0};
	CHECK_EQ(SyncFigureText(&early), std::string("Sync -12 ms"));
	CHECK_EQ(SyncFigureText(&late), std::string("Sync +8 ms"));
	CHECK_EQ(SyncFigureText(&zero), std::string("Sync 0 ms"));
	CHECK_EQ(SyncFigureText(&failed), std::string("Sync --"));
}

TEST(sync_test_median)
{
	CHECK_EQ(MedianMs({}), 0.0);
	CHECK_EQ(MedianMs({5.0}), 5.0);
	CHECK_EQ(MedianMs({9.0, 1.0, 5.0}), 5.0);
	CHECK_EQ(MedianMs({1.0, 2.0, 3.0, 10.0}), 2.5);
}
```

Add `test_sync_test.cpp` to `tests/CMakeLists.txt` after `test_sync_tone.cpp`.

- [ ] **Step 2: Run them to see them fail** (fast loop, `sync_test`): the build fails, `core/sync_test.h` not found.

- [ ] **Step 3: Write** `src/core/sync_test.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

// The sync test (plan 10): what one test found.
enum class SyncResult {
	Measured,    // gap_ms is the sound's time minus the picture's
	NoSound,     // no sound came from the source: no beep could be added
	NotShown,    // the gray frame did not reach the screen, or its screen time was not measured
	NoBeepHeard, // the beep was not found in the recording of the sound device
};

// The four times of one test: B and T on the source's clock, the screen time and the heard time on the NowNs() clock.
// 0: not known.
struct SyncInputs {
	uint64_t beep_ns = 0;  // B, where the beep starts in the source's sound
	uint64_t frame_ns = 0; // T, the gray frame's capture time (at least B)
	uint64_t seen_ns = 0;  // when the gray frame reached the screen
	uint64_t heard_ns = 0; // when the beep's start left the sound device
};

struct SyncOutcome {
	SyncResult result = SyncResult::NoBeepHeard;
	double gap_ms = 0.0; // Measured only: (heard - seen) + (T - B); positive: the sound is late
};

// NoSound when B is 0; NotShown when T or the screen time is 0; NoBeepHeard when the heard time is 0; else Measured.
SyncOutcome EvaluateSync(const SyncInputs &in);

// The status bar message. Measured: rounded to whole ms, "Sound and picture in step" within 2 ms, else "Sound N ms early" or
// "Sound N ms late".
std::string SyncMessage(const SyncOutcome &outcome);

// The advanced status bar's figure: "Sync -12 ms", "Sync +8 ms", "Sync 0 ms"; "Sync --" before the first test and after a
// test that measured nothing.
std::string SyncFigureText(const SyncOutcome *outcome);

// Why a test was not started.
enum class SyncRefusal {
	NoPicture,  // no capture runs
	Muted,      // the sound is muted
	NoRecorder, // the sound device could not be opened for recording
};
std::string SyncRefusalMessage(SyncRefusal refusal);

// The median of the values; 0 for none.
double MedianMs(std::vector<double> values);

} // namespace yavcu
```

- [ ] **Step 4: Write** `src/core/sync_test.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/sync_test.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace yavcu {

SyncOutcome EvaluateSync(const SyncInputs &in)
{
	if (!in.beep_ns)
		return {SyncResult::NoSound, 0.0};
	if (!in.frame_ns || !in.seen_ns)
		return {SyncResult::NotShown, 0.0};
	if (!in.heard_ns)
		return {SyncResult::NoBeepHeard, 0.0};
	const double gap_ns = ((double)in.heard_ns - (double)in.seen_ns) + ((double)in.frame_ns - (double)in.beep_ns);
	return {SyncResult::Measured, gap_ns / 1e6};
}

std::string SyncMessage(const SyncOutcome &outcome)
{
	switch (outcome.result) {
	case SyncResult::NoSound:
		return "Sync test: the source has no sound";
	case SyncResult::NotShown:
		return "Sync test: the frame was not shown";
	case SyncResult::NoBeepHeard:
		return "Sync test: no beep heard (muted, volume 0, or another sound device)";
	case SyncResult::Measured:
		break;
	}
	const long rounded = std::lround(outcome.gap_ms);
	if (std::labs(rounded) <= 2)
		return "Sound and picture in step";
	char text[64];
	std::snprintf(text, sizeof(text), "Sound %ld ms %s", std::labs(rounded), rounded < 0 ? "early" : "late");
	return text;
}

std::string SyncFigureText(const SyncOutcome *outcome)
{
	if (!outcome || outcome->result != SyncResult::Measured)
		return "Sync --";
	const long rounded = std::lround(outcome->gap_ms);
	if (rounded == 0)
		return "Sync 0 ms";
	char text[32];
	std::snprintf(text, sizeof(text), "Sync %+ld ms", rounded);
	return text;
}

std::string SyncRefusalMessage(SyncRefusal refusal)
{
	switch (refusal) {
	case SyncRefusal::NoPicture:
		return "Sync test: no picture";
	case SyncRefusal::Muted:
		return "Sync test: unmute the sound first";
	case SyncRefusal::NoRecorder:
		return "Sync test: the sound device could not be recorded";
	}
	return {};
}

double MedianMs(std::vector<double> values)
{
	if (values.empty())
		return 0.0;
	std::sort(values.begin(), values.end());
	const size_t n = values.size();
	return n % 2 ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2.0;
}

} // namespace yavcu
```

Add `core/sync_test.h core/sync_test.cpp` to `yavcu_core` after `core/sync_tone.*`.

- [ ] **Step 5: Run the tests** (fast loop, `sync`). Expected: `14 tests, 0 failures` (9 + 5).

- [ ] **Step 6: Build everything.** `.\build.bat`, as in the Commands section.

- [ ] **Step 7: Commit**

```bash
git add src/core/sync_test.h src/core/sync_test.cpp tests/test_sync_test.cpp src/CMakeLists.txt tests/CMakeLists.txt
git commit -m "Sync test: the gap from the four times, the messages and the Sync figure (core/sync_test)

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

### Task 3: The mark in the frame tap (beep, gray frame, `sync_mark`)

**Files:**
- Modify: `src/core/frame_message.h`, `src/engine/frame_tap.h`, `src/engine/frame_tap.cpp`, `tests/engine_check.cpp`

**Interfaces:**
- Consumes: `kBeepLeadNs`, `MixBeep` (Task 1).
- Produces:
  ```cpp
  // FrameMessage
  bool sync_mark = false;
  // FrameTap
  struct SyncMark { uint64_t beep_ns = 0; uint64_t frame_ns = 0; bool beep_done = false; };
  bool armSyncMark();          // any thread; false while a mark is under way
  SyncMark syncMark() const;   // any thread; the last mark
  void cancelSyncMark();       // any thread; ends a mark that is under way
  ```

Background the implementer needs (read `src/engine/frame_tap.cpp` first): `TapFilterVideo` runs on libobs's graphics thread when a frame is *chosen for the screen*, so it sees a frame later than the sound filter sees sound of the same time; `OnMainRendered` (same thread) copies the canvas into a ring slot with `CopyResource` and publishes a `Pending` entry as a `FrameMessage` (search for `message.serial = entry.serial`). The ring textures are created with `D3D11_BIND_RENDER_TARGET` (search `td.BindFlags`). Sound filters (`filter_audio`) get planar float audio in libobs's output format (`obs_get_audio_info`), on the thread that outputs the source's sound.

- [ ] **Step 1: Write the failing engine check.** In `tests/engine_check.cpp`, after the last existing frame tap section (before the engine is stopped at the end of `main`), add:

```cpp
	// Plan 10: the sync mark on the test pattern with sound (silent samples, so the beep is the only sound).
	engine.setTestPattern(640, 360, 30, true);
	WaitFor([&] {
		uint32_t w = 0, h = 0;
		return engine.sourceSize(&w, &h) && w == 640 && h == 360;
	}, 3000);
	{
		yavcu::FrameMessage drain;
		while (tap.pop(&drain)) {
		}
	}
	const bool armed = tap.armSyncMark();
	const bool armed_again = tap.armSyncMark();
	Check(armed && !armed_again, "the sync mark is armed once; a second arm while it is under way is ignored");
	int marked_messages = 0;
	auto drain_marks = [&] {
		yavcu::FrameMessage m;
		while (tap.pop(&m))
			if (m.sync_mark)
				++marked_messages;
	};
	const bool done = WaitFor([&] {
		drain_marks();
		const yavcu::FrameTap::SyncMark mark = tap.syncMark();
		return mark.frame_ns && mark.beep_done && marked_messages > 0;
	}, 3000);
	WaitFor([&] { drain_marks(); return false; }, 500); // half a second more: no second marked frame
	const yavcu::FrameTap::SyncMark mark = tap.syncMark();
	std::printf("sync mark: beep %llu ns, frame %llu ns, frame - beep %.1f ms, beep done %s, marked messages %d\n",
		    (unsigned long long)mark.beep_ns, (unsigned long long)mark.frame_ns,
		    mark.frame_ns >= mark.beep_ns ? (double)(mark.frame_ns - mark.beep_ns) / 1e6 : -1.0,
		    mark.beep_done ? "yes" : "no", marked_messages);
	Check(done && mark.beep_ns != 0 && mark.frame_ns >= mark.beep_ns && mark.frame_ns - mark.beep_ns <= 34'000'000,
	      "the marked frame is the first at or after the beep's time (within one frame interval at 30 fps)");
	Check(marked_messages == 1, "exactly one published message carries the sync mark");
	Check(tap.armSyncMark(), "a new mark can be armed once the last one is done");
	tap.cancelSyncMark();
	Check(tap.armSyncMark(), "a cancelled mark can be armed again at once");
	tap.cancelSyncMark();
```

(Use the file's own `WaitFor(const std::function<bool()> &, DWORD)` and `Check`; include `<cstdio>` if it is not there. The tap variable is the one the file already uses, `tap`.)

- [ ] **Step 2: Build to see it fail.** `.\build.bat`: the build fails (`armSyncMark` is not a member).

- [ ] **Step 3: `FrameMessage::sync_mark`.** In `src/core/frame_message.h` add the last member of `FrameMessage`:

```cpp
	// The sync test (plan 10): this frame is the test's gray frame (FrameTap::armSyncMark); at most one per test.
	bool sync_mark = false;
```

- [ ] **Step 4: The tap's interface.** In `src/engine/frame_tap.h`, after `uint32_t pendingForCheck() const;` add:

```cpp
	// The sync test (plan 10). armSyncMark (any thread): the next sound packet the filter sees sets the beep's time B (that
	// packet's time plus kBeepLeadNs, core/sync_tone.h), the beep is mixed into the source's sound from B, and the first video
	// frame whose capture time is at least B is published as a solid gray frame (48, 48, 48) with FrameMessage::sync_mark.
	// False (nothing changes) while a mark is under way: armed, or its beep or frame not done yet. cancelSyncMark ends a mark
	// that is under way (the test gave up); syncMark is the last mark's state.
	struct SyncMark {
		uint64_t beep_ns = 0;   // B on the source's clock; 0: no sound packet since the arm
		uint64_t frame_ns = 0;  // T, the gray frame's capture time; 0: not taken yet
		bool beep_done = false; // the whole beep has been mixed
	};
	bool armSyncMark();
	SyncMark syncMark() const;
	void cancelSyncMark();
```

- [ ] **Step 5: The tap's state.** In `struct FrameTap::Impl` (`frame_tap.cpp`) add, next to the other fields:

```cpp
	// The sync test (plan 10). sync_active is true from armSyncMark until the beep and the frame are both done (or a
	// cancel): the filters look at the rest only then. The rest is under sync_mutex (the sound filter's thread, the graphics
	// thread and the caller of armSyncMark).
	std::atomic<bool> sync_active{false};
	mutable std::mutex sync_mutex;
	bool sync_armed = false;      // waiting for the first sound packet
	FrameTap::SyncMark sync;      // the current or last mark
	// Graphics thread only: the serial of the pickup that is the gray frame (0: none). Set by TapFilterVideo, used and
	// cleared by OnMainRendered.
	uint64_t sync_serial = 0;
	std::array<Microsoft::WRL::ComPtr<ID3D11RenderTargetView>, kRingSlots> slot_views; // made when a slot is first cleared
```

Add a `bool sync_mark = false;` member to `Impl::Pending`. Where the ring's `textures` are replaced or released (search every assignment or `Reset()` of `textures`), release `slot_views` there too (`for (auto &v : slot_views) v.Reset();`). Use the same `ComPtr` type the file already uses for `textures` (if it is not WRL's, use that one).

Add a helper to `Impl`:

```cpp
	// Graphics thread, inside the graphics context: fills the slot with the sync test's gray. False when its view cannot be
	// made (the caller copies the canvas instead and the frame is not marked).
	bool clearSlotGray(uint32_t slot)
	{
		if (!slot_views[slot] && FAILED(device->CreateRenderTargetView(textures[slot].Get(), nullptr, &slot_views[slot])))
			return false;
		const float gray[4] = {48.0f / 255.0f, 48.0f / 255.0f, 48.0f / 255.0f, 1.0f};
		context->ClearRenderTargetView(slot_views[slot].Get(), gray);
		return true;
	}
```

- [ ] **Step 6: The sound filter.** Add before `TapFilterVideo`:

```cpp
// Runs on the thread that outputs the source's sound, once per packet, in libobs's output format (planar float). Passes the
// sound on unchanged except while a sync mark's beep is due (plan 10).
obs_audio_data *TapFilterAudio(void *data, obs_audio_data *audio)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(data);
	if (!d || !audio || !d->sync_active.load(std::memory_order_acquire))
		return audio;
	std::lock_guard<std::mutex> lock(d->sync_mutex);
	if (d->sync_armed) {
		d->sync_armed = false;
		d->sync.beep_ns = audio->timestamp + kBeepLeadNs;
	}
	if (d->sync.beep_ns && !d->sync.beep_done) {
		obs_audio_info info = {};
		if (obs_get_audio_info(&info)) {
			float *planes[MAX_AV_PLANES] = {};
			const uint32_t channels = std::min<uint32_t>((uint32_t)get_audio_channels(info.speakers), MAX_AV_PLANES);
			for (uint32_t c = 0; c < channels; ++c)
				planes[c] = reinterpret_cast<float *>(audio->data[c]);
			d->sync.beep_done =
				MixBeep(planes, channels, audio->frames, audio->timestamp, info.samples_per_sec, d->sync.beep_ns);
		}
		if (d->sync.beep_done && d->sync.frame_ns)
			d->sync_active.store(false, std::memory_order_release);
	}
	return audio;
}
```

(`#include "core/sync_tone.h"` at the top; `get_audio_channels` is in libobs's `media-io/audio-io.h`, which `obs.h` includes.)

- [ ] **Step 7: The video filter.** In `TapFilterVideo`, after `++d->seen_serial;` (inside the `if (d && frame)` block) add:

```cpp
		// The sync test: the first frame at or after the beep's time is the gray frame.
		if (d->sync_active.load(std::memory_order_acquire)) {
			std::lock_guard<std::mutex> lock(d->sync_mutex);
			if (d->sync.beep_ns && !d->sync.frame_ns && frame->timestamp >= d->sync.beep_ns) {
				d->sync.frame_ns = frame->timestamp;
				d->sync_serial = d->seen_serial;
				if (d->sync.beep_done)
					d->sync_active.store(false, std::memory_order_release);
			}
		}
```

- [ ] **Step 8: The gray slot.** In `OnMainRendered`, replace the line `d->context->CopyResource(d->textures[slot].Get(), src);` with:

```cpp
	// The sync test's frame is the gray, not the canvas (plan 10). A marked pickup that an earlier tick superseded is no
	// longer this one: it is forgotten (the test reports the frame as not shown).
	if (d->sync_serial && d->sync_serial < d->seen_serial)
		d->sync_serial = 0;
	bool sync_mark = false;
	if (d->sync_serial && d->sync_serial == d->seen_serial) {
		d->sync_serial = 0;
		sync_mark = d->clearSlotGray(slot);
	}
	if (!sync_mark)
		d->context->CopyResource(d->textures[slot].Get(), src);
```

and after `entry.forced = d->takeForcedLate();` add `entry.sync_mark = sync_mark;`. Where the message is filled from the entry (`message.serial = entry.serial;`), add `message.sync_mark = entry.sync_mark;`.

- [ ] **Step 9: Registration and the three functions.** In `FrameTap::install()`:

```cpp
	info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED; // hidden from every list
	...
	info.filter_video = TapFilterVideo;
	info.filter_audio = TapFilterAudio; // the sync test's beep (plan 10)
```

and the members:

```cpp
bool FrameTap::armSyncMark()
{
	std::lock_guard<std::mutex> lock(d->sync_mutex);
	if (d->sync_active.load(std::memory_order_acquire))
		return false;
	d->sync = SyncMark{};
	d->sync_armed = true;
	d->sync_active.store(true, std::memory_order_release);
	return true;
}

FrameTap::SyncMark FrameTap::syncMark() const
{
	std::lock_guard<std::mutex> lock(d->sync_mutex);
	return d->sync;
}

void FrameTap::cancelSyncMark()
{
	std::lock_guard<std::mutex> lock(d->sync_mutex);
	d->sync_armed = false;
	d->sync_active.store(false, std::memory_order_release);
	// sync_serial belongs to the graphics thread: a frame already chosen is still published gray; the window ignores it.
}
```

- [ ] **Step 10: Build and run.** `.\build.bat`. Expected: the engine check prints the `sync mark:` line and its four new lines pass (the engine entry still fails only on the known sound-device line: check with the engine check alone and read every `[FAIL]`); everything else as in the Commands section. In the UI report, the audio section's lines still pass (the filter now also passes sound through). Paste the `sync mark:` line into your report.

- [ ] **Step 11: Commit**

```bash
git add src/core/frame_message.h src/engine/frame_tap.h src/engine/frame_tap.cpp tests/engine_check.cpp
git commit -m "Frame tap: the sync test's mark (beep from B in the sound, the first frame at or after B published gray with sync_mark)

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

### Task 4: The loopback recorder (`engine/loopback_capture`)

**Files:**
- Create: `src/engine/loopback_capture.h`, `src/engine/loopback_capture.cpp`
- Modify: `src/CMakeLists.txt` (yavcu_engine list; link `ole32` to yavcu_engine), `tests/engine_check.cpp`

**Interfaces:**
- Consumes: `TimedSamples` (Task 1).
- Produces:
  ```cpp
  class LoopbackRecorder {
  public:
  	LoopbackRecorder();
  	~LoopbackRecorder(); // stops
  	bool start(const std::string &device_id, uint32_t max_ms, std::string *error);
  	void stop();
  	bool running() const;
  	TimedSamples take();
  };
  ```

- [ ] **Step 1: Write the failing engine check.** In `tests/engine_check.cpp`, after Task 3's section:

```cpp
	// Plan 10: the loopback recorder on the default output device. On a PC whose device cannot be recorded it must say why.
	{
		yavcu::LoopbackRecorder recorder;
		std::string error;
		const bool opened = recorder.start("default", 600, &error);
		if (opened) {
			Sleep(700);
			recorder.stop();
			const yavcu::TimedSamples s = recorder.take();
			bool rising = true;
			for (size_t i = 1; i < s.anchors.size(); ++i)
				rising = rising && s.anchors[i].first > s.anchors[i - 1].first && s.anchors[i].second > s.anchors[i - 1].second;
			std::printf("loopback: rate %u, %zu samples, %zu packets\n", s.rate, s.mono.size(), s.anchors.size());
			Check(s.rate > 0 && rising && !recorder.running(),
			      "the loopback recorder records the default output device with rising packet times and stops");
		} else {
			std::printf("loopback: not opened: %s\n", error.c_str());
			Check(!error.empty(), "the loopback recorder says why it could not open the default output device");
		}
	}
```

(Nothing may be playing: 0 samples is a valid recording; the rate and the stop are what is judged.)

- [ ] **Step 2: Build to see it fail** (`.\build.bat`: `loopback_capture.h` not found).

- [ ] **Step 3: Write** `src/engine/loopback_capture.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include "core/sync_tone.h"

namespace yavcu {

// Records what is played on one sound output device (WASAPI loopback, shared mode) on a thread of its own, for the sync
// test (plan 10): the mean of the channels, and the NowNs() time of each packet's first sample.
class LoopbackRecorder {
public:
	LoopbackRecorder();
	~LoopbackRecorder(); // stops
	LoopbackRecorder(const LoopbackRecorder &) = delete;
	LoopbackRecorder &operator=(const LoopbackRecorder &) = delete;

	// device_id: the endpoint id, as libobs's monitoring device ids are (UTF-8); "default" or empty: the default output
	// device. Records for at most max_ms (it stops by itself), from now. Waits until the device is open (at most 2 s); false
	// and *error when it could not be opened for recording or its format is neither 32-bit float nor 16-bit PCM.
	bool start(const std::string &device_id, uint32_t max_ms, std::string *error);
	void stop();          // waits for the thread; the recording stays
	bool running() const; // the thread records
	TimedSamples take();  // the recording so far (call after stop()); empties it

private:
	void run(std::string device_id, uint32_t max_ms);

	std::thread thread_;
	std::atomic<bool> stop_requested_{false};
	std::atomic<bool> running_{false};
	std::mutex mutex_;
	TimedSamples samples_; // under mutex_
	// The open result, from the thread to start(): 0 waiting, 1 opened, 2 failed (open_error_).
	std::atomic<int> open_state_{0};
	std::string open_error_; // written before open_state_ is set to 2
};

} // namespace yavcu
```

- [ ] **Step 4: Write** `src/engine/loopback_capture.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/loopback_capture.h"
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <chrono>
#include "core/clock.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

std::wstring Wide(const std::string &utf8)
{
	if (utf8.empty())
		return {};
	const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
	std::wstring w((size_t)n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), w.data(), n);
	return w;
}

std::string HrText(const char *what, HRESULT hr)
{
	char text[128];
	std::snprintf(text, sizeof(text), "%s failed (0x%08lX)", what, (unsigned long)hr);
	return text;
}

} // namespace

LoopbackRecorder::LoopbackRecorder() = default;

LoopbackRecorder::~LoopbackRecorder()
{
	stop();
}

bool LoopbackRecorder::start(const std::string &device_id, uint32_t max_ms, std::string *error)
{
	stop();
	{
		std::lock_guard<std::mutex> lock(mutex_);
		samples_ = TimedSamples{};
	}
	stop_requested_ = false;
	open_state_ = 0;
	open_error_.clear();
	running_ = true;
	thread_ = std::thread(&LoopbackRecorder::run, this, device_id, max_ms);
	const uint64_t deadline = NowNs() + 2'000'000'000ull;
	while (open_state_.load() == 0 && NowNs() < deadline)
		Sleep(5);
	if (open_state_.load() == 1)
		return true;
	stop();
	if (error)
		*error = open_state_.load() == 2 ? open_error_ : std::string("the sound device did not open within 2 seconds");
	return false;
}

void LoopbackRecorder::stop()
{
	stop_requested_ = true;
	if (thread_.joinable())
		thread_.join();
	running_ = false;
}

bool LoopbackRecorder::running() const
{
	return running_.load();
}

TimedSamples LoopbackRecorder::take()
{
	std::lock_guard<std::mutex> lock(mutex_);
	TimedSamples out = std::move(samples_);
	samples_ = TimedSamples{};
	return out;
}

void LoopbackRecorder::run(std::string device_id, uint32_t max_ms)
{
	const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	auto fail = [this](const std::string &text) {
		open_error_ = text;
		open_state_ = 2;
	};
	do {
		ComPtr<IMMDeviceEnumerator> enumerator;
		HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
		if (FAILED(hr)) {
			fail(HrText("Creating the device enumerator", hr));
			break;
		}
		ComPtr<IMMDevice> device;
		hr = device_id.empty() || device_id == "default"
			     ? enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)
			     : enumerator->GetDevice(Wide(device_id).c_str(), &device);
		if (FAILED(hr)) {
			fail(HrText("Finding the sound device", hr));
			break;
		}
		ComPtr<IAudioClient> client;
		hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(client.GetAddressOf()));
		if (FAILED(hr)) {
			fail(HrText("Opening the sound device", hr));
			break;
		}
		WAVEFORMATEX *format = nullptr;
		hr = client->GetMixFormat(&format);
		if (FAILED(hr) || !format) {
			fail(HrText("Reading the sound device's format", hr));
			break;
		}
		bool is_float = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
		bool is_pcm16 = format->wFormatTag == WAVE_FORMAT_PCM && format->wBitsPerSample == 16;
		if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
			const WAVEFORMATEXTENSIBLE *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(format);
			is_float = ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT && format->wBitsPerSample == 32;
			is_pcm16 = ext->SubFormat == KSDATAFORMAT_SUBTYPE_PCM && format->wBitsPerSample == 16;
		}
		const uint32_t channels = format->nChannels;
		const uint32_t rate = format->nSamplesPerSec;
		if ((!is_float && !is_pcm16) || channels == 0) {
			CoTaskMemFree(format);
			fail("the sound device's format is neither 32-bit float nor 16-bit PCM");
			break;
		}
		hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 10'000'000, 0, format, nullptr);
		CoTaskMemFree(format);
		if (FAILED(hr)) {
			fail(HrText("Starting the recording of the sound device", hr));
			break;
		}
		ComPtr<IAudioCaptureClient> capture;
		hr = client->GetService(IID_PPV_ARGS(&capture));
		if (FAILED(hr) || FAILED(hr = client->Start())) {
			fail(HrText("Starting the recording of the sound device", hr));
			break;
		}
		{
			std::lock_guard<std::mutex> lock(mutex_);
			samples_.rate = rate;
		}
		open_state_ = 1;
		const uint64_t end_ns = NowNs() + (uint64_t)max_ms * 1'000'000ull;
		while (!stop_requested_.load() && NowNs() < end_ns) {
			UINT32 packet = 0;
			if (FAILED(capture->GetNextPacketSize(&packet)))
				break;
			if (packet == 0) {
				Sleep(2);
				continue;
			}
			BYTE *data = nullptr;
			UINT32 frames = 0;
			DWORD flags = 0;
			UINT64 qpc = 0;
			if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, &qpc)))
				break;
			{
				std::lock_guard<std::mutex> lock(mutex_);
				// The packet's first sample's time: the counter's value in 100 ns units.
				samples_.anchors.emplace_back(samples_.mono.size(), (uint64_t)qpc * 100ull);
				for (UINT32 i = 0; i < frames; ++i) {
					float sum = 0.0f;
					if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
						for (uint32_t c = 0; c < channels; ++c)
							sum += is_float ? reinterpret_cast<const float *>(data)[(size_t)i * channels + c]
									: (float)reinterpret_cast<const int16_t *>(data)[(size_t)i * channels + c] / 32768.0f;
					}
					samples_.mono.push_back(sum / (float)channels);
				}
			}
			capture->ReleaseBuffer(frames);
		}
		client->Stop();
	} while (false);
	if (open_state_.load() == 0)
		fail("the recording ended before it started");
	if (SUCCEEDED(co))
		CoUninitialize();
	running_ = false;
}

} // namespace yavcu
```

Note: the `UINT64 *pu64QPCPosition` of `GetBuffer` is "the performance counter at the time the first frame was recorded, in 100-nanosecond units", the same clock as `NowNs()` (`core/clock.h` converts the counter to ns). Add `engine/loopback_capture.h engine/loopback_capture.cpp` to `yavcu_engine` in `src/CMakeLists.txt` and `ole32` to its PRIVATE link libraries (`d3d11 dxgi ole32`).

- [ ] **Step 5: Build and run.** `.\build.bat`; then the engine check alone. Expected: the `loopback:` line and its check pass (either branch), Task 3's lines still pass, the entry fails only on the known line. Paste the `loopback:` line into your report.

- [ ] **Step 6: Commit**

```bash
git add src/engine/loopback_capture.h src/engine/loopback_capture.cpp src/CMakeLists.txt tests/engine_check.cpp
git commit -m "Loopback recorder: what one sound device plays, mono, with each packet's time (sync test)

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

### Task 5: The gray frame's screen time in the output stage, and the self-test

**Files:**
- Modify: `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/app/selftest.cpp`, `src/CMakeLists.txt`
- Create: `src/app/selftest_sync.h`, `src/app/selftest_sync.cpp`

**Interfaces:**
- Consumes: `FrameMessage::sync_mark`, `FrameTap::armSyncMark/syncMark/cancelSyncMark` (Task 3).
- Produces:
  ```cpp
  struct OutputStage::SyncSeen {
  	uint64_t pickup_ns = 0; uint32_t present_count = 0; uint64_t display_ns = 0; bool missed = false; int gray_level = -1;
  };
  void OutputStage::watchSyncMark();
  void OutputStage::stopSyncWatch();
  OutputStage::SyncSeen OutputStage::syncSeen() const;
  void CheckSyncMark(OutputStage &stage, Engine &engine); // app/selftest_sync.h
  ```

Background (read these parts of `output_stage.cpp` first): the loop's `display_timing` (search `const bool display_timing = display_timing_;`), the 2 ms wake used while display timing is on (search for where `display_timing` chooses the wait's timeout), `pollDisplayed(bool statistics)`, the Off/x2 present path's `poll_display` and the recording of `presented_frames_`, and `adaptivePresent(uint64_t woke_ns, bool display_timing)`.

- [ ] **Step 1: Write the self-test section first.** `src/app/selftest_sync.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

class Engine;
class OutputStage;

// The sync test's picture side (plan 10), on the test pattern with sound at 30 fps and 640x360: with frame generation off,
// AMD's x2, Adaptive and x3, a mark is armed (FrameTap::armSyncMark) and watched (OutputStage::watchSyncMark). Judged: the
// marked frame is the first at or after the beep's time (within one frame interval), its present's screen time is
// measured, and with frame generation off its picture is gray (48 within 3). x2 is not judged when AMD's generator does
// not start. Leaves frame generation off and the 640x360 pattern at 30 fps without sound.
void CheckSyncMark(OutputStage &stage, Engine &engine);

} // namespace yavcu
```

`src/app/selftest_sync.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_sync.h"
#include <cstdio>
#include <string>
#include "app/selftest_common.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/output_stage.h"

namespace yavcu {

using selftest::Check;
using selftest::Line;
using selftest::PumpFor;

namespace {

struct Mode {
	const char *name;
	GenerationKind kind;
	int multiplier;
};

} // namespace

void CheckSyncMark(OutputStage &stage, Engine &engine)
{
	Line("The sync test's mark on the output stage: the test pattern with sound at 30 fps and 640x360");
	engine.setTestPattern(640, 360, 30, true);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == 640 && h == 360); ++i)
		PumpFor(20);
	engine.setCanvasSize(640, 360);
	const Mode modes[] = {{"off", GenerationKind::Off, 0},
			      {"x2", GenerationKind::AmdX2, 0},
			      {"Adaptive", GenerationKind::Adaptive, 0},
			      {"x3", GenerationKind::Adaptive, 3}};
	for (const Mode &mode : modes) {
		stage.setGeneration(mode.kind, 0, mode.multiplier);
		bool active = mode.kind == GenerationKind::Off;
		for (int waited = 0; !active && waited <= 10000; waited += 20) {
			PumpFor(20);
			active = stage.frameGenerationActive();
		}
		char line[400];
		if (!active) {
			std::snprintf(line, sizeof(line), "sync mark, %s: frame generation did not start (not judged): %s", mode.name,
				      stage.frameGenerationError().c_str());
			Line(line);
			continue;
		}
		PumpFor(1000);
		stage.watchSyncMark();
		const bool armed = engine.tap().armSyncMark();
		OutputStage::SyncSeen seen;
		for (int waited = 0; waited <= 2500; waited += 20) {
			PumpFor(20);
			seen = stage.syncSeen();
			if (seen.display_ns || seen.missed)
				break;
		}
		const FrameTap::SyncMark mark = engine.tap().syncMark();
		stage.stopSyncWatch();
		engine.tap().cancelSyncMark();
		std::snprintf(line, sizeof(line),
			      "sync mark, %s: armed %s, frame - beep %.1f ms, beep done %s, gray frame picked up %s, present %u, "
			      "screen time %s, missed %s, gray level %d",
			      mode.name, armed ? "yes" : "no",
			      mark.frame_ns >= mark.beep_ns && mark.beep_ns ? (double)(mark.frame_ns - mark.beep_ns) / 1e6 : -1.0,
			      mark.beep_done ? "yes" : "no", seen.pickup_ns ? "yes" : "no", seen.present_count,
			      seen.display_ns ? "yes" : "no", seen.missed ? "yes" : "no", seen.gray_level);
		Line(line);
		const std::string name = std::string("sync mark, ") + mode.name + ": ";
		Check(armed && mark.beep_ns && mark.frame_ns >= mark.beep_ns && mark.frame_ns - mark.beep_ns <= 34'000'000,
		      name + "the gray frame is the first at or after the beep's time (within one frame interval)");
		Check(seen.pickup_ns && seen.present_count && seen.display_ns && !seen.missed,
		      name + "the gray frame's present and its time on the screen are measured");
		if (mode.kind == GenerationKind::Off)
			Check(seen.gray_level >= 45 && seen.gray_level <= 51, name + "the marked picture is gray (48 within 3)");
	}
	stage.setGeneration(GenerationKind::Off, 0);
	PumpFor(300);
	engine.setTestPattern(640, 360, 30);
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == 640 && h == 360); ++i)
		PumpFor(20);
}

} // namespace yavcu
```

In `src/app/selftest.cpp`, include `app/selftest_sync.h` and call `CheckSyncMark(stage, engine);` right before the line `CheckAdaptiveOnStage(stage, engine, monitor_hz);`. Add `app/selftest_sync.h app/selftest_sync.cpp` to the `yavcu` executable's list in `src/CMakeLists.txt` next to `app/selftest_adaptive.*`. (`GenerationKind` comes from `core/framegen.h` through `output_stage.h`; if the stage needs the display timing for the screen times, that is Step 3's job, not the self-test's: the self-test must not turn display timing on.)

- [ ] **Step 2: Build to see it fail** (`watchSyncMark` is not a member).

- [ ] **Step 3: The stage's interface.** In `output_stage.h`, after `std::vector<PaceRecord> paceTrace() const;` add:

```cpp
	// The sync test (plan 10), from any thread. watchSyncMark starts afresh: the output thread watches for the next frame
	// published with FrameMessage::sync_mark, then for the first present whose picture is that frame or a moment after it
	// (its pickup time at least the marked frame's, in every mode), then for that present's screen time. While watching, the
	// screen times are asked for every 2 ms even when display timing is off (the display figures are not touched then). Only
	// the exact present count counts: when a later present's time comes first, `missed` is set. With frame generation off,
	// gray_level is the green value at the centre of the marked picture as acquired (the checks' proof of the gray).
	struct SyncSeen {
		uint64_t pickup_ns = 0;     // the marked frame's pickup; 0: not acquired yet
		uint32_t present_count = 0; // the first present showing it; 0: none yet
		uint64_t display_ns = 0;    // that present's screen time; 0: not yet
		bool missed = false;
		int gray_level = -1;
	};
	void watchSyncMark();
	void stopSyncWatch();
	SyncSeen syncSeen() const;
```

and private members:

```cpp
	// The sync test (plan 10). sync_request_ counts watchSyncMark calls; the output thread starts afresh when it differs from
	// sync_applied_. sync_watch_ is true while watching. The result is under sync_mutex_; the output thread's working copy
	// is sync_work_.
	std::atomic<uint32_t> sync_request_{0};
	uint32_t sync_applied_ = 0;
	std::atomic<bool> sync_watch_{false};
	mutable std::mutex sync_mutex_;
	SyncSeen sync_seen_;  // under sync_mutex_
	SyncSeen sync_work_;  // output thread
	bool sync_done_ = false; // output thread: the screen time or the miss is known
	void publishSync();   // output thread: sync_work_ to sync_seen_
	void noteSyncPresent(uint64_t shown_pickup_ns); // output thread, after a successful present
```

- [ ] **Step 4: The stage's implementation.**

```cpp
void OutputStage::watchSyncMark()
{
	{
		std::lock_guard<std::mutex> lock(sync_mutex_);
		sync_seen_ = SyncSeen{};
	}
	sync_request_.fetch_add(1);
	sync_watch_ = true;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::stopSyncWatch()
{
	sync_watch_ = false;
}

OutputStage::SyncSeen OutputStage::syncSeen() const
{
	std::lock_guard<std::mutex> lock(sync_mutex_);
	return sync_seen_;
}

void OutputStage::publishSync()
{
	std::lock_guard<std::mutex> lock(sync_mutex_);
	sync_seen_ = sync_work_;
}

void OutputStage::noteSyncPresent(uint64_t shown_pickup_ns)
{
	if (!sync_work_.pickup_ns || sync_work_.present_count || shown_pickup_ns < sync_work_.pickup_ns)
		return;
	const uint32_t count = presenter_->lastPresentCount();
	if (!count)
		return; // not known: a later present will be the one
	sync_work_.present_count = count;
	publishSync();
}
```

In the output thread's loop:
1. At the top of each pass (next to where `display_timing` is read), start afresh on a new request:
   ```cpp
   		const uint32_t sync_request = sync_request_.load();
   		if (sync_request != sync_applied_) {
   			sync_applied_ = sync_request;
   			sync_work_ = SyncSeen{};
   			sync_done_ = false;
   		}
   		const bool sync_polling = sync_watch_.load() && !sync_done_;
   ```
2. Wherever `display_timing` chooses the 2 ms wake, use `display_timing || sync_polling`. Wherever the loop calls `pollDisplayed(true)` or `pollDisplayed(display_timing)` only when display timing is on (the call after the wake, and the Off/x2 path's `poll_display`), poll when `display_timing || sync_polling` and pass `display_timing` as `statistics`. In the Off/x2 path: `const bool poll_display = display_timing || shown == 2 || sync_polling;` (the rest of that path stays: `presented_frames_` is recorded under `poll_display` as now).
3. After `afterAcquire(newest, ...)` when `new_frame`:
   ```cpp
   		if (new_frame && newest.sync_mark && sync_watch_.load() && !sync_work_.pickup_ns) {
   			sync_work_.pickup_ns = newest.pickup_ns;
   			if (applied_kind_ == GenerationKind::Off) {
   				uint8_t px[4] = {0, 0, 0, 0};
   				if (presenter_->readPixel(newest.width / 2, newest.height / 2, px))
   					sync_work_.gray_level = px[1];
   			}
   			publishSync();
   		}
   ```
   (`readPixel` reads the presenter's own texture, the frame just acquired; it is a check hook, called here on the output thread once per test.)
4. Off/x2 path, right after the block that records `presented_frames_` for `ok && new_frame && !generated`: `if (ok && new_frame && !generated && sync_watch_.load()) noteSyncPresent(newest.pickup_ns);`
5. `adaptivePresent`: give it a third parameter `bool poll` (the caller passes `display_timing || sync_polling`); replace `if (display_timing) pollDisplayed(true);` by `if (poll) pollDisplayed(display_timing);`, and after the present's `pickup_ns` is computed add `if (ok && sync_watch_.load()) noteSyncPresent(pickup_ns);` (before the poll). Update its declaration in the header.
6. `pollDisplayed`, before `if (!statistics) return;`:
   ```cpp
   	if (sync_work_.present_count && !sync_done_) {
   		if (shown.present_count == sync_work_.present_count) {
   			sync_work_.display_ns = shown.display_ns;
   			sync_done_ = true;
   			publishSync();
   		} else if (shown.present_count > sync_work_.present_count) {
   			sync_work_.missed = true;
   			sync_done_ = true;
   			publishSync();
   		}
   	}
   ```

- [ ] **Step 5: Build and run.** `.\build.bat`. Expected: the self-test's new section: four `sync mark, ...:` lines and their checks pass (x2 may print "did not start (not judged)" on a PC without AMD's generator; on this PC it starts). Every other self-test and UI check line as before; the self-test's time printed at its end stays under 150 s (report it). Paste the section into your report. If "the gray frame's present and its time on the screen are measured" fails with `missed yes`, report it: do not loosen the exact-count rule.

- [ ] **Step 6: Commit**

```bash
git add src/output/output_stage.h src/output/output_stage.cpp src/app/selftest_sync.h src/app/selftest_sync.cpp src/app/selftest.cpp src/CMakeLists.txt
git commit -m "Output stage: the sync test's gray frame, its first present and screen time in every mode; self-test section

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

### Task 6: The volume control on the status bar

**Files:**
- Create: `src/ui/volume_control.h`, `src/ui/volume_control.cpp`, `src/ui/main_window_audio.cpp`, `src/app/ui_check_volume.cpp`
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp` (`feedback`, `changeVolume`), `src/ui/main_window_menus.cpp` (the Audio menu moves out), `src/ui/main_window_status.cpp` (`buildStatusBar`), `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt`

**Interfaces:**
- Produces:
  ```cpp
  class VolumeControl : public QWidget {
  	Q_OBJECT
  public:
  	explicit VolumeControl(QWidget *parent);
  	void setVolume(int percent); void setMuted(bool muted); // no signals
  	int volume() const; bool muted() const;
  	QToolButton *muteButton() const; QSlider *slider() const;
  signals:
  	void volumeChosen(int percent); void muteChosen(bool muted); void leaveRequested();
  };
  // MainWindow
  void buildAudioMenu();            // private, main_window_audio.cpp
  void applyMute(bool muted, bool with_message); // private
  VolumeControl *volumeControlForCheck() const;
  ```

- [ ] **Step 1: Write the UI check section first.** `src/app/ui_check_volume.cpp` (declare `void CheckVolumeControl(MainWindow &window);` in `ui_check_sections.h` with the other sections; call it in `ui_check.cpp` right before `CheckStatusMessage` is called, test-pattern runs only, as the other window sections are called). Use the file helpers the other `ui_check_*.cpp` files use (`Check`, `Line`, `RunFor`, `check::YesNo`); look at `ui_check_audio.cpp` for the includes.

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// UI check: the status bar's volume control (plan 10).
#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QSlider>
#include <QStatusBar>
#include <QToolButton>
#include "app/ui_check_sections.h"
#include "ui/main_window.h"
#include "ui/volume_control.h"

namespace uicheck {

void CheckVolumeControl(MainWindow &window)
{
	VolumeControl *control = window.volumeControlForCheck();
	QAction *up = window.findChild<QAction *>(QStringLiteral("volumeUp"));
	QAction *mute_action = window.findChild<QAction *>(QStringLiteral("mute"));
	if (!control || !up || !mute_action) {
		Check(false, "the volume control, Volume Up and Mute exist");
		return;
	}
	QToolButton *button = control->muteButton();
	QSlider *slider = control->slider();
	const QList<QLabel *> fields = StatusFields(window);
	Line(QStringLiteral("volume control: button \"%1\" checkable %2, slider \"%3\" %4 to %5 step %6 page %7, at x %8 (Out field at x %9)")
		     .arg(button->accessibleName())
		     .arg(check::YesNo(button->isCheckable()))
		     .arg(slider->accessibleName())
		     .arg(slider->minimum())
		     .arg(slider->maximum())
		     .arg(slider->singleStep())
		     .arg(slider->pageStep())
		     .arg(control->x())
		     .arg(fields.value(1) ? fields[1]->x() : -1));
	Check(button->accessibleName() == QStringLiteral("Mute") && button->isCheckable() &&
		      slider->accessibleName() == QStringLiteral("Volume") && slider->minimum() == 0 && slider->maximum() == 100 &&
		      slider->singleStep() == 1 && slider->pageStep() == 5,
	      "the mute button is a toggle named Mute and the slider is named Volume, 0 to 100 in steps of 1 and 5");
	Check(control->isVisible() && fields.value(1) && control->x() < fields[1]->x(),
	      "the volume control is on the status bar, before the five permanent fields");
	Check((button->focusPolicy() & Qt::TabFocus) && (slider->focusPolicy() & Qt::TabFocus),
	      "both the mute button and the slider are reachable with Tab");

	const int volume_before = window.settings().volume_percent;
	const bool muted_before = window.settings().muted;
	// The slider: the setting follows, no message.
	window.clearMessagesForCheck();
	slider->setValue(40);
	RunFor(100);
	Check(window.settings().volume_percent == 40 && window.messagesForCheck().isEmpty(),
	      "moving the slider sets the volume and shows no message");
	// Volume Up from the picture: the slider follows, the message shows.
	window.focusPictureForCheck();
	up->trigger();
	RunFor(100);
	Check(slider->value() == 45 && window.messagesForCheck().value(0).startsWith(QStringLiteral("Volume 45 %")),
	      "Volume Up moves the slider and shows its message");
	// While the slider has the focus, Volume Up changes it but shows no message, so the control does not hide.
	slider->setFocus();
	window.clearMessagesForCheck();
	up->trigger();
	RunFor(200);
	Check(slider->value() == 50 && window.messagesForCheck().isEmpty() && window.statusBar()->currentMessage().isEmpty() &&
		      control->isVisible(),
	      "with the focus on the slider, Volume Up moves it and shows no message (the control stays)");
	// Escape returns the focus to the picture.
	QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
	QApplication::sendEvent(slider, &escape);
	RunFor(50);
	Check(!control->isAncestorOf(QApplication::focusWidget()) && window.pictureHasFocusForCheck(),
	      "Escape on the slider gives the focus back to the picture");
	// The mute button and the menu agree both ways; the button shows no message.
	window.clearMessagesForCheck();
	const bool was_muted = window.settings().muted;
	button->click();
	RunFor(100);
	Check(window.settings().muted == !was_muted && mute_action->isChecked() == !was_muted && button->isChecked() == !was_muted &&
		      window.messagesForCheck().isEmpty(),
	      "the mute button switches mute, the menu's tick follows, and no message shows");
	mute_action->trigger();
	RunFor(100);
	Check(window.settings().muted == was_muted && button->isChecked() == was_muted,
	      "Audio > Mute switches mute back and the button follows");
	// Put back what the check found (the checks stay silent).
	slider->setValue(volume_before);
	if (window.settings().muted != muted_before)
		mute_action->trigger();
	window.focusPictureForCheck();
	RunFor(100);
}

} // namespace uicheck
```

(If `StatusFields` is file-local in `ui_check_theme.cpp`, move it into `ui_check_sections.h` / a shared `.cpp` so both files use the same one; do not copy it. `MainWindow::messagesForCheck()`, `clearMessagesForCheck()` exist; add `focusPictureForCheck()` (sets the focus to `stack_->currentWidget()`), `pictureHasFocusForCheck()` (whether `stack_->currentWidget()` or a child has the focus) and `volumeControlForCheck()` in `main_window_checks.cpp` if no such accessors exist yet.) Add `app/ui_check_volume.cpp` to the executable's list.

- [ ] **Step 2: Build to see it fail** (`ui/volume_control.h` not found).

- [ ] **Step 3: The widget.** `src/ui/volume_control.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>

class QSlider;
class QToolButton;

// The status bar's volume control (plan 10): a mute button (a speaker icon, crossed out when muted; a toggle named "Mute")
// and a slider named "Volume", 0 to 100 % (arrow keys 1, Page Up and Down 5, Home and End 0 and 100), about 100 logical
// pixels wide. Both are reachable with Tab; Escape on either asks to leave (leaveRequested). setVolume and setMuted show a
// value without emitting anything; the user's changes emit volumeChosen and muteChosen.
class VolumeControl : public QWidget {
	Q_OBJECT
public:
	explicit VolumeControl(QWidget *parent);
	void setVolume(int percent);
	void setMuted(bool muted);
	int volume() const;
	bool muted() const;
	QToolButton *muteButton() const { return mute_; }
	QSlider *slider() const { return slider_; }

signals:
	void volumeChosen(int percent);
	void muteChosen(bool muted);
	void leaveRequested();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void updateIcon();
	QToolButton *mute_ = nullptr;
	QSlider *slider_ = nullptr;
	bool setting_ = false; // a value is being shown, not chosen
};
```

`src/ui/volume_control.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/volume_control.h"
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QSlider>
#include <QStyle>
#include <QToolButton>

VolumeControl::VolumeControl(QWidget *parent) : QWidget(parent)
{
	QHBoxLayout *layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);
	mute_ = new QToolButton(this);
	mute_->setObjectName(QStringLiteral("muteButton"));
	mute_->setCheckable(true);
	mute_->setAutoRaise(true);
	mute_->setAccessibleName(tr("Mute"));
	mute_->setToolTip(tr("Mute (Ctrl+M)"));
	mute_->setFocusPolicy(Qt::TabFocus);
	slider_ = new QSlider(Qt::Horizontal, this);
	slider_->setObjectName(QStringLiteral("volumeSlider"));
	slider_->setRange(0, 100);
	slider_->setSingleStep(1);
	slider_->setPageStep(5);
	slider_->setFixedWidth(100);
	slider_->setAccessibleName(tr("Volume"));
	slider_->setToolTip(tr("Volume (Ctrl+Up, Ctrl+Down)"));
	slider_->setFocusPolicy(Qt::StrongFocus);
	layout->addWidget(mute_);
	layout->addWidget(slider_);
	mute_->installEventFilter(this);
	slider_->installEventFilter(this);
	connect(slider_, &QSlider::valueChanged, this, [this](int value) {
		if (!setting_)
			emit volumeChosen(value);
	});
	connect(mute_, &QToolButton::toggled, this, [this](bool on) {
		updateIcon();
		if (!setting_)
			emit muteChosen(on);
	});
	updateIcon();
}

void VolumeControl::setVolume(int percent)
{
	setting_ = true;
	slider_->setValue(percent);
	setting_ = false;
}

void VolumeControl::setMuted(bool muted)
{
	setting_ = true;
	mute_->setChecked(muted);
	setting_ = false;
	updateIcon();
}

int VolumeControl::volume() const
{
	return slider_->value();
}

bool VolumeControl::muted() const
{
	return mute_->isChecked();
}

bool VolumeControl::eventFilter(QObject *watched, QEvent *event)
{
	if ((watched == mute_ || watched == slider_) && event->type() == QEvent::KeyPress &&
	    static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
		emit leaveRequested();
		return true;
	}
	return QWidget::eventFilter(watched, event);
}

void VolumeControl::updateIcon()
{
	mute_->setIcon(style()->standardIcon(mute_->isChecked() ? QStyle::SP_MediaVolumeMuted : QStyle::SP_MediaVolume));
}
```

Add `ui/volume_control.h ui/volume_control.cpp` to the executable's list (AUTOMOC is on).

- [ ] **Step 4: The Audio menu moves; the window's wiring.** Create `src/ui/main_window_audio.cpp` (header comment: `// MainWindow: the Audio menu, the status bar's volume control and the sync test (plan 10).`) and move the whole Audio menu block of `buildMenus` (from `QMenu *audio = menuBar()->addMenu(tr("&Audio"));` to the Sync Offset entry's end) into `void MainWindow::buildAudioMenu()` there, unchanged except: keep the `mute` action as a new member `mute_action_`, and its `toggled` handler becomes `applyMute(on, true);`. `buildMenus` calls `buildAudioMenu();` where the block was (the Help menu must stay after Audio). Then add:

```cpp
// Mute on or off: the setting, the engine, the menu's tick and the button agree; with_message shows "Muted" or "Sound on,
// volume N %" (the menu and Ctrl+M do; the button does not, its icon shows it).
void MainWindow::applyMute(bool muted, bool with_message)
{
	settings_.muted = muted;
	engine_.setMuted(muted);
	if (mute_action_ && mute_action_->isChecked() != muted) {
		const QSignalBlocker block(mute_action_);
		mute_action_->setChecked(muted);
	}
	if (volume_control_)
		volume_control_->setMuted(muted);
	if (with_message)
		feedback(muted ? tr("Muted") : tr("Sound on, volume %1 %").arg(settings_.volume_percent));
	scheduleSave();
}
```

In `main_window_status.cpp` `buildStatusBar()`, after `statusBar()->addWidget(capture_label_, 1);`:

```cpp
	// The volume control (plan 10): a normal widget, like the capture field, so it gives its room to a 3-second message and
	// sits just before the permanent fields (the capture field's stretch pushes it there).
	volume_control_ = new VolumeControl(this);
	volume_control_->setObjectName(QStringLiteral("volumeControl"));
	volume_control_->setVolume(settings_.volume_percent);
	volume_control_->setMuted(settings_.muted);
	statusBar()->addWidget(volume_control_, 0);
	connect(volume_control_, &VolumeControl::volumeChosen, this, [this](int percent) {
		settings_.volume_percent = percent;
		engine_.setVolume(percent);
		scheduleSave();
	});
	connect(volume_control_, &VolumeControl::muteChosen, this, [this](bool muted) { applyMute(muted, false); });
	connect(volume_control_, &VolumeControl::leaveRequested, this, [this] { stack_->currentWidget()->setFocus(); });
```

In `main_window.cpp`: `changeVolume` adds `if (volume_control_) volume_control_->setVolume(settings_.volume_percent);` after the engine call. `feedback` becomes:

```cpp
void MainWindow::feedback(const QString &text)
{
	// While the keyboard focus is on the volume control, no message is shown: a message hides the status bar's normal widgets,
	// and the focused control shows the change itself (plan 10).
	if (volume_control_ && volume_control_->isAncestorOf(QApplication::focusWidget()))
		return;
	statusBar()->showMessage(text, 3000);
	if (checks_only_)
		messages_for_check_ << text;
}
```

Members in `main_window.h`: `VolumeControl *volume_control_ = nullptr;` and `QAction *mute_action_ = nullptr;` (forward-declare `class VolumeControl;`), the private `buildAudioMenu()` and `applyMute(bool, bool)`, the check accessors. Add `ui/main_window_audio.cpp` to the executable's list after `ui/main_window_notices.cpp`.

The existing "fits the room" line (`ui_check_theme.cpp`, `CheckStatusMessage`) is not changed: with the control being a normal widget, the message's room includes the control's. If it still fails on the 800x600 primary, report its figures line (do not change the check).

- [ ] **Step 5: Build and run.** `.\build.bat`. Expected: the new section's lines pass (paste them and the `volume control:` line into your report); "the message fits the room ..." passes wherever the window opens (report on which screen: the `default size:` line's "screen available"); every Audio section line as before; `announcement events during the check: 0`.

- [ ] **Step 6: Commit**

```bash
git add src/ui/volume_control.h src/ui/volume_control.cpp src/ui/main_window_audio.cpp src/ui/main_window.h src/ui/main_window.cpp src/ui/main_window_menus.cpp src/ui/main_window_status.cpp src/ui/main_window_checks.cpp src/app/ui_check_volume.cpp src/app/ui_check_sections.h src/app/ui_check.cpp src/app/ui_check_theme.cpp src/CMakeLists.txt
git commit -m "Status bar: mute button and volume slider (the Audio menu moves to main_window_audio.cpp); no message while the control has the focus

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

### Task 7: Audio > Sync Test (F8) in the window, and the Sync figure

**Files:**
- Modify: `src/ui/main_window.h`, `src/ui/main_window_audio.cpp`, `src/ui/main_window_status.cpp`, `src/ui/main_window_checks.cpp`, `src/ui/main_window.cpp` (close), `src/app/ui_check_volume.cpp`, `src/app/ui_check_status.cpp` (the figure count)

**Interfaces:**
- Consumes: Tasks 1 to 5.
- Produces (window):
  ```cpp
  QAction *sync_action_;                       // objectName "syncTest", shortcut F8
  void startSyncTest(); void finishSyncTest(); // private
  bool runSyncTestForCheck(yavcu::SyncOutcome *out); // checks: starts a test and waits for it (at most 5 s); false when refused
  QString syncDetailForCheck() const;          // the last test's times, as the log has them
  ```

- [ ] **Step 1: Write the UI check lines first.** At the end of `CheckVolumeControl` (Task 6's file), before the restore block:

```cpp
	// Audio > Sync Test (plan 10): the entry, its key, the refusals the test pattern allows to check.
	QAction *sync = window.findChild<QAction *>(QStringLiteral("syncTest"));
	Check(sync && sync->text() == QStringLiteral("Sync &Test") && sync->shortcut() == QKeySequence(Qt::Key_F8),
	      "Audio > Sync Test exists with the access key T and the key F8");
	if (sync) {
		const bool muted_now = window.settings().muted;
		if (!muted_now)
			mute_action->trigger();
		window.clearMessagesForCheck();
		sync->trigger();
		RunFor(100);
		Check(window.messagesForCheck().value(0) == QStringLiteral("Sync test: unmute the sound first"),
		      "Sync Test while muted shows \"Sync test: unmute the sound first\" and does not run");
		if (!muted_now)
			mute_action->trigger();
	}
	Check(window.advancedStatusTextsAlwaysForCheck().value(12) == QStringLiteral("Sync --"),
	      "the advanced status bar's last figure reads \"Sync --\" before the first sync test");
```

(`advancedStatusTextsAlwaysForCheck()` returns the thirteen labels' texts whether the bar is shown or not; add it in `main_window_checks.cpp`.) The full test with sound is the live check's (Task 9): the test pattern's sound is silent and the checks stay muted.

- [ ] **Step 2: Build to see it fail.**

- [ ] **Step 3: The entry and the test.** In `buildAudioMenu()`, after the Sync Offset entry:

```cpp
	// Audio > Sync Test (plan 10): a gray frame and a beep, measured at the screen and at the sound device.
	sync_action_ = audio->addAction(tr("Sync &Test"));
	sync_action_->setObjectName(QStringLiteral("syncTest"));
	sync_action_->setShortcut(QKeySequence(Qt::Key_F8));
	sync_action_->setAutoRepeat(false);
	connect(sync_action_, &QAction::triggered, this, &MainWindow::startSyncTest);
	sync_timer_.setSingleShot(true);
	sync_timer_.setInterval(2500);
	connect(&sync_timer_, &QTimer::timeout, this, &MainWindow::finishSyncTest);
```

(Task 8 replaces the fixed `F8` with the key from the settings.) The functions, in `main_window_audio.cpp`:

```cpp
void MainWindow::startSyncTest()
{
	if (sync_running_)
		return; // a second F8 while a test runs is ignored
	if (!stage_ || !engine_.hasSource() || source_w_ == 0) {
		feedback(QString::fromStdString(SyncRefusalMessage(SyncRefusal::NoPicture)));
		return;
	}
	if (settings_.muted) {
		feedback(QString::fromStdString(SyncRefusalMessage(SyncRefusal::Muted)));
		return;
	}
	sync_recorder_ = std::make_unique<LoopbackRecorder>();
	std::string error;
	if (!sync_recorder_->start(settings_.monitor_id.toStdString(), 3000, &error)) {
		logWarning(QStringLiteral("Sync test: the sound device \"%1\" could not be recorded: %2")
				   .arg(settings_.monitor_name, QString::fromStdString(error)));
		sync_recorder_.reset();
		feedback(QString::fromStdString(SyncRefusalMessage(SyncRefusal::NoRecorder)));
		return;
	}
	stage_->watchSyncMark();
	engine_.tap().cancelSyncMark(); // a mark left from an earlier test that gave up
	engine_.tap().armSyncMark();
	sync_running_ = true;
	sync_timer_.start();
}

void MainWindow::finishSyncTest()
{
	if (!sync_running_)
		return;
	sync_running_ = false;
	sync_recorder_->stop();
	const TimedSamples samples = sync_recorder_->take();
	sync_recorder_.reset();
	const FrameTap::SyncMark mark = engine_.tap().syncMark();
	engine_.tap().cancelSyncMark();
	OutputStage::SyncSeen seen;
	if (stage_) {
		seen = stage_->syncSeen();
		stage_->stopSyncWatch();
	}
	size_t start = 0;
	const uint64_t heard_ns = FindBeepStart(samples.mono, samples.rate, &start) ? SampleTimeNs(samples, start) : 0;
	const SyncOutcome outcome = EvaluateSync({mark.beep_ns, mark.frame_ns, seen.missed ? 0 : seen.display_ns, heard_ns});
	sync_last_ = outcome;
	has_sync_last_ = true;
	sync_detail_ = QStringLiteral("beep at %1 ns, gray frame at %2 ns (%3 ms after), screen time %4 ns (present %5%6), "
				      "beep heard at %7 ns (%8 samples at %9 Hz in %10 packets), gap %11 ms")
			       .arg(mark.beep_ns)
			       .arg(mark.frame_ns)
			       .arg(mark.frame_ns >= mark.beep_ns && mark.beep_ns ? (double)(mark.frame_ns - mark.beep_ns) / 1e6 : -1.0, 0,
				    'f', 1)
			       .arg(seen.display_ns)
			       .arg(seen.present_count)
			       .arg(seen.missed ? QStringLiteral(", missed") : QString())
			       .arg(heard_ns)
			       .arg(samples.mono.size())
			       .arg(samples.rate)
			       .arg(samples.anchors.size())
			       .arg(outcome.result == SyncResult::Measured ? QString::number(outcome.gap_ms, 'f', 1) : QStringLiteral("--"));
	engine_.log("Sync test: " + sync_detail_.toStdString() + "; " + SyncMessage(outcome));
	feedback(QString::fromStdString(SyncMessage(outcome)));
}
```

Members (`main_window.h`): `QAction *sync_action_ = nullptr; QTimer sync_timer_; bool sync_running_ = false; std::unique_ptr<yavcu::LoopbackRecorder> sync_recorder_; yavcu::SyncOutcome sync_last_; bool has_sync_last_ = false; QString sync_detail_;` with the includes (`core/sync_test.h`, `core/sync_tone.h`, `engine/loopback_capture.h`, `engine/frame_tap.h`). When the window closes (where it stops the stage), stop a running test first: `sync_timer_.stop(); sync_running_ = false; sync_recorder_.reset(); engine_.tap().cancelSyncMark(); if (stage_) stage_->stopSyncWatch();`.

- [ ] **Step 4: The Sync figure.** In `buildAdvancedStatusBar()`, after `adv_filter_ = make(...)`:

```cpp
	adv_sync_ = make(QStringLiteral("Sync --"), QStringLiteral("Sync -1000 ms"),
			 tr("Sound minus picture at the last sync test (F8); negative: the sound is early"));
```

In `updateAdvancedStatus`: `adv_sync_->setText(QString::fromStdString(SyncFigureText(has_sync_last_ ? &sync_last_ : nullptr)));`. Append `adv_sync_->text()` as the last element of `advancedStatusTexts()` (after `adv_filter_->text()`): the checks that read figures by position keep their indexes. In `ui_check_status.cpp` (and wherever a check counts the advanced figures: search `advancedStatusTexts`), a count of 12 becomes 13; say so in a comment ("plan 10: the Sync figure"). Add `QLabel *adv_sync_ = nullptr;` to the header.

- [ ] **Step 5: Build and run.** `.\build.bat`. Expected: the new lines pass; every check that counts the advanced figures passes with 13; nothing else changes. Paste the new lines.

- [ ] **Step 6: Commit**

```bash
git add src/ui/main_window.h src/ui/main_window.cpp src/ui/main_window_audio.cpp src/ui/main_window_status.cpp src/ui/main_window_checks.cpp src/app/ui_check_volume.cpp src/app/ui_check_status.cpp
git commit -m "Audio > Sync Test (F8): gray frame and beep, measured at the screen and the sound device; the Sync figure

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

### Task 8: The Sync Test key in File > Settings

**Files:**
- Modify: `src/core/screenshot.h`, `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/ui/settings_dialog.h`, `src/ui/settings_dialog.cpp`, `src/ui/main_window.cpp` (the key text check in the constructor), `src/ui/main_window_screenshots.cpp`, `src/ui/main_window_audio.cpp`, `src/app/ui_check_screenshots.cpp` (or wherever the Settings dialog is checked)

**Interfaces:**
- Produces: `inline constexpr const char *kDefaultKeySyncTest = "F8";`, `Settings::key_sync_test`, `ScreenshotKeys::sync_test`, `SettingsDialog` with 4 rows (`ActionName(3)` = "Sync Test").

- [ ] **Step 1: Failing unit tests.** In `tests/test_settings.cpp`, add (following the file's existing screenshot key tests: find them with `grep -n screenshot_raw tests/test_settings.cpp` and copy their structure, saving to a temporary file the same way):

```cpp
TEST(settings_sync_test_key)
{
	Settings s;
	CHECK_EQ(s.key_sync_test, QStringLiteral("F8"));
	// Saved and read back; an empty key (no key) too.
	for (const QString &key : {QStringLiteral("Ctrl+F8"), QString()}) {
		s.key_sync_test = key;
		Settings back;
		CHECK(SaveAndLoad(s, &back)); // the helper the file's key tests use; if it has another name, use that one
		CHECK_EQ(back.key_sync_test, key);
	}
}
```

and a line that the file's text contains `sync_test=` under `[keys]` if the existing key tests check the file's text.

- [ ] **Step 2: Run to see it fail** (fast loop, `settings`): `key_sync_test` is not a member.

- [ ] **Step 3: The setting.** `core/screenshot.h`: `inline constexpr const char *kDefaultKeySyncTest = "F8"; // Audio > Sync Test (plan 10)` after the three screenshot defaults. `core/settings.h`: `QString key_sync_test = QString::fromLatin1(kDefaultKeySyncTest);` after `key_screenshot_both` (comment: the key of Audio > Sync Test). `core/settings.cpp`: `put("sync_test", s.key_sync_test);` after `put("screenshot_both", ...)`, and `s.key_sync_test = r.text(QStringLiteral("keys.sync_test"), s.key_sync_test);` after the `keys.screenshot_both` read. Update the `[keys]` header comment of the file if there is one.

- [ ] **Step 4: The dialog and the window.** The key handling is written for three actions; make it four, in order raw, processed, both, sync test:
  - `ScreenshotKeys` gets `QString sync_test;` (comment: and Audio > Sync Test's); `SettingsDialog`'s arrays `[3]` become `[4]`; `ActionName(3)` returns `tr("Sync Test")`; the group's title "Screenshot keys" becomes "Keys"; its loops run to 4. Keep the rows' object names in the same pattern with the next index.
  - `MainWindow`: in the constructor's readable-key loop add `Key{&settings_.key_sync_test, "sync_test", yavcu::kDefaultKeySyncTest}`; `checkScreenshotKeys`, `screenshotKeys`, `applyScreenshotKeys` handle four (`screenshot_actions_` stays three; use a local array of the four actions `{screenshot_actions_[0], [1], [2], sync_action_}`). The message rules of `applyScreenshotKeys` stay as they are, with "Sync Test" as the fourth name. `buildAudioMenu` sets `sync_action_`'s shortcut from `settings_.key_sync_test` (empty: no key) instead of the fixed F8. Make sure `buildAudioMenu` runs before `checkScreenshotKeys` (it does: both are called from the constructor after the menus are built; verify).
  - The UI check's Settings dialog lines: where they count three rows or name the three actions, they now expect four with "Sync Test" and the key "F8"; Task 7's "F8" line stays. Write in a comment that plan 10 added the row.

- [ ] **Step 5: Build and run.** `.\build.bat`. Expected: the unit tests pass (count +1); the Settings dialog's UI lines pass with four rows; nothing else changes.

- [ ] **Step 6: Commit**

```bash
git add src/core/screenshot.h src/core/settings.h src/core/settings.cpp tests/test_settings.cpp src/ui/settings_dialog.h src/ui/settings_dialog.cpp src/ui/main_window.cpp src/ui/main_window_screenshots.cpp src/ui/main_window_audio.cpp src/app/ui_check_*.cpp
git commit -m "File > Settings: the Sync Test key ([keys] sync_test, default F8) beside the screenshot keys

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

### Task 9: The live check's `-SyncTest`, and HANDOFF

**Files:**
- Create: `src/app/ui_check_sync.cpp`
- Modify: `src/app/main.cpp`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `src/app/ui_check_sections.h`, `src/ui/main_window_checks.cpp`, `src/ui/main_window.h`, `scripts/run-check.ps1`, `src/CMakeLists.txt`, `HANDOFF.md`

**Interfaces:**
- Consumes: `runSyncTestForCheck`, `syncDetailForCheck` (Task 7), `MedianMs`, `SyncMessage` (Task 2).
- Produces: `UiCheckOptions::sync_test`, `--sync-test`, `-SyncTest`, `void RunSyncMarks(MainWindow &window);`, `MainWindow::setVolumeForCheck(int)`, `MainWindow::setMutedForCheck(bool)`.

- [ ] **Step 1: The program's argument.** In `main.cpp`, at the start of `main` before `mode` is used:

```cpp
	// --sync-test (plan 10): only as the last argument of --live-check; taken off before the positional arguments are read.
	bool sync_test = false;
	if (argc >= 5 && std::string(argv[1]) == "--live-check" && std::string(argv[argc - 1]) == "--sync-test") {
		sync_test = true;
		--argc;
	}
```

and `options.sync_test = sync_test;` with the other options. Add `[--sync-test]` at the end of the `--live-check` usage line. `UiCheckOptions` gets `bool sync_test = false; // Live only: 5 sync tests after the measuring period (plan 10)`.

- [ ] **Step 2: The marks.** `src/app/ui_check_sync.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Live check: the sync test after the measuring period (plan 10). Printed, not judged.
#include <vector>
#include "app/ui_check_sections.h"
#include "core/sync_test.h"
#include "ui/main_window.h"

namespace uicheck {

void RunSyncMarks(MainWindow &window)
{
	const int volume = window.settings().volume_percent;
	// The checks are muted; the sync test needs the sound: half volume for the five beeps.
	window.setVolumeForCheck(50);
	window.setMutedForCheck(false);
	RunFor(1000);
	std::vector<double> gaps;
	for (int i = 1; i <= 5; ++i) {
		yavcu::SyncOutcome outcome;
		const bool ran = window.runSyncTestForCheck(&outcome);
		Line(QStringLiteral("sync %1: %2; %3")
			     .arg(i)
			     .arg(ran ? QString::fromStdString(yavcu::SyncMessage(outcome)) : window.messagesForCheck().value(0))
			     .arg(ran ? window.syncDetailForCheck() : QStringLiteral("not run")));
		if (ran && outcome.result == yavcu::SyncResult::Measured)
			gaps.push_back(outcome.gap_ms);
		RunFor(3000);
	}
	QStringList texts;
	for (double g : gaps)
		texts << QString::number(g, 'f', 1);
	Line(QStringLiteral("sync: %1 of 5 measured, gaps %2 ms, median %3 ms (the sound's time minus the picture's: negative is "
			    "the sound early; printed, not judged)")
		     .arg(gaps.size())
		     .arg(texts.isEmpty() ? QStringLiteral("--") : texts.join(QStringLiteral(", ")))
		     .arg(gaps.empty() ? QStringLiteral("--") : QString::number(yavcu::MedianMs(gaps), 'f', 1)));
	window.setMutedForCheck(true);
	window.setVolumeForCheck(volume);
}

} // namespace uicheck
```

Declare it in `ui_check_sections.h`; add the file to the executable. In `ui_check.cpp`, right after the line that takes the pacing trace of the measuring period (`const std::vector<PaceRecord> pace_trace = ...`):

```cpp
	// Plan 10: the sync test after the measuring period, so its gray frames and beeps touch no judged figure.
	if (options.live && options.sync_test)
		uicheck::RunSyncMarks(window);
```

The window's check accessors (`main_window_checks.cpp`): `setVolumeForCheck(int p)` does what the slider does (setting, engine, `volume_control_->setVolume`); `setMutedForCheck(bool m)` calls `applyMute(m, false)`; `runSyncTestForCheck(SyncOutcome *out)`:

```cpp
bool MainWindow::runSyncTestForCheck(yavcu::SyncOutcome *out)
{
	clearMessagesForCheck();
	startSyncTest();
	if (!sync_running_)
		return false; // refused: the message says why
	const uint64_t start = yavcu::NowNs();
	while (sync_running_ && yavcu::NowNs() - start < 5'000'000'000ull)
		QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
	if (sync_running_)
		finishSyncTest();
	*out = sync_last_;
	return true;
}
```

and `syncDetailForCheck()` returns `sync_detail_`.

- [ ] **Step 3: The script.** `scripts/run-check.ps1`: a `[switch]$SyncTest` parameter (after `$Target`); the usage comment's live line gets `[-SyncTest]` with one sentence ("five sync tests after the measuring period: the PC beeps five times at half volume; printed, not judged"); refuse it outside `-Mode live` as `-Display` is refused ("-SyncTest applies to the live mode only. The check was not started.", exit code 4); in the `'live'` case, after the last argument: `if ($SyncTest) { $arguments += '--sync-test'; $duration += 25 }`.

- [ ] **Step 4: Build and run.** `.\build.bat`, as in the Commands section (the live check is the controller's; `--sync-test` is not run by the implementer). Run `scripts\run-check.ps1 -Mode ui -SyncTest -Report build\x.txt` once to see the refusal (exit 4, nothing started).

- [ ] **Step 5: HANDOFF.** In `HANDOFF.md`:
  1. A plan 10 paragraph after the state paragraph at the top: built on `plan-10-sync-test-volume` and not merged; the spec and plan paths; what the owner gets (Audio > Sync Test, F8, the messages, the Sync figure, the key in File > Settings; the mute button and slider, before the permanent fields, no message while focused, giving room to messages); how it works in three sentences (B from the sound packet plus 150 ms, the first frame at or after B gray, the gap with T - B taken out; the screen time of the first present showing it; WASAPI loopback of the monitoring device, the detector's rule); the last full build's figures (warnings, each ctest entry, the unit count, the self-test's and UI check's counts and times, the four `sync mark, ...` lines, the `loopback:` and `sync mark:` lines of the engine check); the limit (screen scan-out and the mixing for the device: the monitor's and the speakers' own delays are not in it); "the controller's live runs are not run yet".
  2. Owner steps after 48:
     - `49. Sync test (F8), with a game and sound on (not muted, volume at a level you can hear): press F8 once in each frame generation mode you use (Off, Always x2, Adaptive, x3). One gray frame flashes and a short beep plays; after about 2.5 seconds the status bar says "Sound N ms early", "Sound N ms late" or "Sound and picture in step" (NVDA+End reads it; with the advanced status bar on, its last figure "Sync" keeps the number). Report the message for each mode and whether the beep and the flash seemed together to you. The number leaves out your monitor's own delay and your speakers' (or receiver's): a TV in a slow picture mode shows the picture later than measured. File > Settings... has its key (Sync Test, F8).`
     - `50. The volume control on the status bar (just before "Out 60 fps"): Tab from the picture reaches the mute button ("Mute, toggle button") and then the slider ("Volume, slider, 100"); the arrow keys move it by 1, Page Up and Down by 5, Home and End to 0 and 100, and the sound follows; Escape returns to the picture. Ctrl+Up while the slider has the focus moves it with no status message; Ctrl+Up from the picture shows "Volume N %" and the slider follows. Space on the mute button mutes (the icon changes, Audio > Mute is ticked, no message). Report what NVDA reads for both controls.`
  3. A section "## Live runs of plan 10 (for the controller)" before "## Next plans, in order": not run yet; the controller runs, with the console on and sound playing (the PC beeps five times per run at half volume):
     ```
     scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -SyncTest -Report build\plan10\live-sync-off.txt
     scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen always -Display 1 -SyncTest -Report build\plan10\live-sync-x2.txt
     scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -SyncTest -Report build\plan10\live-sync-adaptive.txt
     scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen x3 -Display 1 -SyncTest -Report build\plan10\live-sync-x3.txt
     ```
     What to read: the five `sync k:` lines (message and times) and the `sync:` line's median; the saved picture is the game. The medians go into this file; they decide plan 8's follow-up (1) (Known limits, "The sound with Adaptive": the code reading expects the sound about 40 to 60 ms early with Adaptive and x3, and near 0 with Off and x2).
  4. In "Next plans, in order", item 0b: follow-up (1) now reads "measure with plan 10's sync test (live runs of plan 10), then fix the delay rule if the medians say so".

- [ ] **Step 6: Commit**

```bash
git add src/app/main.cpp src/app/ui_check.h src/app/ui_check.cpp src/app/ui_check_sync.cpp src/app/ui_check_sections.h src/ui/main_window_checks.cpp src/ui/main_window.h scripts/run-check.ps1 src/CMakeLists.txt HANDOFF.md
git commit -m "Live check: -SyncTest (five sync tests after the measuring period, printed); HANDOFF for plan 10

Co-Authored-By: Claude <model> <noreply@anthropic.com>"
```

---

## Decisions made in this plan

- The beep is placed first (from the sound side) and the frame follows it (the first frame at or after B), because libobs filters sound on arrival and video only when a frame is chosen for the screen; T - B is taken out of the gap. B = the first packet's time + 150 ms leaves room for the video to catch up.
- The gray is made in the tap's ring slot (`ClearRenderTargetView`), so every later stage, frame generation included, sees it as the captured frame.
- The seen time needs the exact present count; a test whose present was passed over reports "the frame was not shown" rather than an estimate.
- The volume control is a normal status bar widget placed just before the permanent fields, not a permanent one at the far right: a permanent 130 px control would leave a message no room on the 800 logical pixel screen. Messages are suppressed while it has the focus so it never hides under the user's hands.
- The Sync figure is the advanced bar's last (after Filter), so the checks that read figures by position keep their indexes.
- The live check's sync tests run after the measuring period at 50 % volume, so the judged lines are unchanged.
- The self-test does not measure the heard time (the check PC's sound device may refuse to open); the live check does.
