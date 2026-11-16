# Adaptive Frame Generation and the Program's Own Frame Generator Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Frame Generation gets a fourth choice, `A&daptive (to the target frame rate)`, and `&Target Frame Rate...`: the program's own shader-based frame generator shows a game that runs slower than the capture (for example a 20 fps game in a 60 fps capture) at the target frame rate, one frame per monitor refresh, late by about one game frame; on the way the scaling filters stop stalling the picture at their first use, and x2's catch-up stops wasting a frame every second under graphics-card load.

**Architecture:** Everything that decides, and needs no graphics card, is in `src/core/adaptive.*` and unit tested: repeat or new frame from block-difference figures, the timeline (which pair of the game's new frames and which t to show for a frame time), the delay D, the frame times of a target, and the below-10-frames rule. `src/output/compile_ahead.*` compiles shaders on a worker thread, so no present waits for a compiler; the scaling chain, the generator and the repeat detector use it. `src/output/frame_generator.*` (compute shaders, shader model 5) makes one motion field per pair of real frames and the picture at any t between them; `src/output/repeat_detector.*` compares each captured picture with the one before it. The presenter owns both and a history of the game's new frames; the output thread, while Adaptive runs, takes each picture as it comes, presents once per monitor refresh (it waits on the swap chain's frame-latency object) and asks the core timeline what to show. The window owns the menu, the dialog, the messages, the notice and the Gen figure.

**Tech Stack:** C++20, MSVC `/W4`, Qt 6 Widgets, Direct3D 11 with HLSL Shader Model 5 compiled at run time by `D3DCompile` (FXC; `cs_5_0` and `ps_5_0`), the repo's unit framework (`tests/check.h`), the app's own checks (`--selftest`, `--ui-check`, `--live-check`).

**Spec:** `docs/superpowers/specs/2026-11-15-adaptive-frame-generation-design.md`. Every statement in it is binding; read it before starting a task. Where this plan had to choose something the design leaves open, the choice is listed in "Decisions made in this plan" at the end.

## Global Constraints

- Work on branch `plan-8-adaptive-frame-generation`; never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20.
- LF line endings (`.gitattributes` has `* text=auto eol=lf`; `.bat` files stay CRLF).
- Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Licence GPL-2.0-or-later. No code from GPL-3.0 projects and no third-party frame interpolation code: the generator is written for this program (no Lossless Scaling, Magpie, SVP, RIFE or FSR 3 code, not even as a model to copy from).
- Nothing under `obs-studio/` is touched; OBS headers only under `src/engine/`.
- Never start, stop or kill `obs64.exe`.
- Implementers do not run the live or first-run check (they open the capture card; the controller runs them). Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or `dist\bin\64bit\yavcu.ini`.
- The program sends no announcement to a screen reader; messages are status bar text. A caveat the user must know is a one-time message box, posted (never opened from inside a slot that goes on with stale state) and waiting while a menu or another box is open; a check's window records the text instead of opening the box.
- Every control has an accessible name that contains its visible label and is reachable from the keyboard; no dialog traps the keyboard. All user-visible text is plain English.
- Do not weaken or remove an existing check or tolerance. (Where this plan changes an existing check, the step says why and what stays judged; nothing else may change.)
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A`; `ui` fails now and then on "the frame tap skipped no frame during the check" (run it again, up to four runs, and report every run); `selftest` fails now and then on the frame generation median lag line and on "about 180 frames are handed off in 3 seconds at 60 fps" while other programs load the graphics card (Task 8 works on the first; until then rerun up to three times and report every run). Any other failing line is the implementer's.
- Commit messages end with the attribution line of the implementer's own session's model: `Co-Authored-By: Claude <model> <noreply@anthropic.com>`, where `<model>` is that model's name (for example `Opus 5.5`). In the commit blocks below it is written `Claude <model>`; write your own model's name there.
- Plan 7's lessons: `Pass` is a reserved word in HLSL (name constant buffers `...Data`, as plan 7's `PassData`); FXC shader model 5 only (`ps_5_0`, `cs_5_0`), no wave intrinsics; shaders are compiled through Task 2's helper, never inside a present; a timing query costs work per present, so time only while someone reads the time (as the scaling timing does since plan 7's final fix); check windows record notices instead of opening boxes; the `ui` ctest timeout is 180 s (raise it only with a stated reason); `failScalingFilterForCheck(-1)` only stops failing filters chosen later (a filter that has failed stays on Bilinear until the output is built again); HANDOFF claims only what the code does and what was measured.
- Comments in plain full sentences, tabs for indentation, the surrounding code's style. New source files go into `src/CMakeLists.txt` (tests into `tests/CMakeLists.txt`) next to their neighbours.

### Commands used in every task (PowerShell, in the repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Expected at the end of every task: no compiler warning; ctest entries `unit`, `selftest`, `ui`, `frc` pass; `engine` fails only on the known line. A failure of the build itself prints `Build failed.`.
- Fast unit loop (only the test program):
  ```powershell
  . .\scripts\env.ps1
  & $CMake --build build\app --config RelWithDebInfo --target yavcu_tests
  $env:PATH = "$PWD\dist\bin\64bit;$env:PATH"; .\build\app\tests\RelWithDebInfo\yavcu_tests.exe adaptive
  ```
  The argument is a substring of the test names to run (`adaptive`, `framegen`, `settings`, `status_text`, `frame_stats`, `catch_up`); the last line is `N tests, 0 failures` when they pass.
- One check with its report printed: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode selftest` (or `-Mode ui`). Expected: the report ends with `RESULT: PASS` and `Exit code: 0`.
- Commit (one per task, at its end), for example:
  ```powershell
  git add -A
  git commit -m @'
  <title line>

  Co-Authored-By: Claude <model> <noreply@anthropic.com>
  '@
  ```

## File map

| File | Task | Responsibility |
|---|---|---|
| `src/core/framegen.h/.cpp`, `tests/test_framegen.cpp` | 1 | `FrameGenMode::Adaptive` |
| `src/core/settings.h/.cpp`, `tests/test_settings.cpp` | 1 | `[framegen] target_fps`, `adaptive_notice_shown`, the header comment |
| `src/core/status_text.h/.cpp`, `tests/test_status_text.cpp` | 1 | The three messages, the notice text, the Adaptive Gen figure |
| `src/core/adaptive.h/.cpp`, `tests/test_adaptive.cpp` | 1 | Repeats, target frame times, the rules, the timeline and D, the checks' edge helpers |
| `src/output/compile_ahead.h/.cpp` | 2 | The compile-ahead worker |
| `src/output/scaling_chain.h/.cpp` | 2 | Filters built ahead; `prepareAhead`, `stateOf` |
| `src/output/presenter.h`, `d3d11_presenter.h/.cpp` | 2, 5, 6 | `prepareScaling`; repeat detection; Adaptive |
| `src/output/output_stage.h/.cpp` | 2, 5, 6 | Compile ahead when chosen; repeat figures; Adaptive on the output thread |
| `src/app/selftest.cpp`, `src/app/selftest_scaling.cpp` | 2, 3, 5, 6, 8 | The first-use gap line; the new sections' calls |
| `src/output/frame_generator.h/.cpp` | 3, 4 | The motion field; the frame at t |
| `src/app/selftest_framegen.h/.cpp` | 3, 4, 5, 6 | The generator's bench, the repeat bench, Adaptive on the output stage |
| `src/output/repeat_detector.h/.cpp` | 5 | Block differences on the graphics card |
| `src/core/frame_stats.h/.cpp`, `tests/test_frame_stats.cpp` | 5, 6, 8 | Repeat figures; Adaptive's figures; the catch-up's repeated skips |
| `src/app/ui_check.h/.cpp`, `src/app/main.cpp`, `scripts/run-check.ps1` | 5, 7, 9 | Live repeat figures line; the saved-nothing line; `-FrameGen adaptive`, `-Target` |
| `src/engine/engine.h/.cpp`, `src/engine/test_pattern.cpp` | 6 | The test pattern's repeats, step and hitch |
| `src/ui/target_frame_rate_dialog.h/.cpp` | 7 | The Target Frame Rate dialog |
| `src/ui/main_window.h/.cpp` | 5, 7 | Check hook; menu, notice, Gen figure, audio delay |
| `src/app/ui_check_adaptive.cpp`, `ui_check_sections.h` | 7 | UI check section |
| `src/core/pace_catch_up.h/.cpp`, `tests/test_pace_catch_up.cpp` | 8 | The catch-up's longer self-check and back-off |
| `HANDOFF.md` | 9 | Documentation |

---

### Task 1: Core model

**Files:**
- Create: `src/core/adaptive.h`, `src/core/adaptive.cpp`, `tests/test_adaptive.cpp`
- Modify: `src/core/framegen.h`, `src/core/framegen.cpp`, `tests/test_framegen.cpp`, `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/core/status_text.h`, `src/core/status_text.cpp`, `tests/test_status_text.cpp`, `src/CMakeLists.txt` (add `core/adaptive.h core/adaptive.cpp` to `yavcu_core` after `core/framegen.h core/framegen.cpp`), `tests/CMakeLists.txt` (add `test_adaptive.cpp` after `test_framegen.cpp`)

**Interfaces:**
- Consumes: nothing new.
- Produces (later tasks use exactly these names):
  - `src/core/framegen.h`: `FrameGenMode::Adaptive` (value 3, ini `adaptive`); `FrameGenActive(FrameGenMode::Adaptive, ...)` is always true.
  - `src/core/adaptive.h`: everything in the header below (`BlockDiffFigures`, `kBlockPixels`, `kRepeatThresholdLevels`, `BlockThreshold`, `IsRepeat`, `kRepeatBins`, `RepeatBin`, `RepeatBinName`, `kTargetFpsMin`, `kTargetFpsMax`, `ValidTargetFps`, `EffectiveTargetFps`, `TargetFrameTimes`, `kMinGeneratingFps`, `GeneratesFrames`, `AdaptiveAudioDelayMs`, `kBarLevel`, `RisingEdge`, `FallingEdge`, `kAdaptiveHistory`, `kAdaptiveWindowNs`, `kRateWindowNs`, `kMaxDelayNs`, `kShrinkNsPerSecond`, `kSnapNs`, `kOffsetSlewNsPerSecond`, `kGeneratorAllowanceNs`, `AdaptiveKind`, `AdaptiveShow`, `AdaptiveTimeline`).
  - `src/core/settings.h`: `int framegen_target_fps = 0;`, `bool framegen_adaptive_notice_shown = false;`.
  - `src/core/status_text.h`: `std::string AdaptiveMessage(int target_fps, double monitor_hz);`, `std::string TargetFrameRateMessage(int target_fps, double monitor_hz);`, `std::string AdaptiveNoticeText();`, `std::string AdaptiveGeneratorText(double real_fps, double shown_fps, double generator_ms, uint64_t timed);`.

- [ ] **Step 1: Write the header `src/core/adaptive.h`** (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace yavcu {

// Adaptive frame generation (plan 8): the decisions that need no graphics card. The output thread feeds the timeline
// every captured picture and the game's new frames, and asks it at every frame time what to show.

// ---- Repeats -------------------------------------------------------------------------------------------------------

// The block-difference figures of one captured picture against the picture before it (output/repeat_detector.h): the
// picture is cut into blocks of 8 by 8 pixels, and a block's figure is the sum of the absolute differences of its
// pixels' brightness (0 to 255 each), so 0 to 16320 for a whole block.
struct BlockDiffFigures {
	uint32_t blocks = 0;  // blocks compared; 0: nothing was compared (the first picture, or a new size)
	uint32_t largest = 0; // the largest block figure
	uint32_t changed = 0; // blocks whose figure is above the detector's threshold (information for the checks)
	bool operator==(const BlockDiffFigures &) const = default;
};

constexpr uint32_t kBlockPixels = 64;
// The starting threshold, to be set from the capture card's noise on the owner's console (the live check prints the
// distribution): a block has changed when the mean brightness difference of its pixels is above this many levels of 255.
constexpr double kRepeatThresholdLevels = 2.0;
// The threshold as a block figure: levels times 64, rounded down; 0 for levels at or below 0 (or not a number).
uint32_t BlockThreshold(double threshold_levels);
// A repeat: something was compared and no block changed by more than the threshold. A picture with nothing to compare
// with (blocks 0) is a new frame.
bool IsRepeat(const BlockDiffFigures &figures, double threshold_levels = kRepeatThresholdLevels);

// The live check's distribution of each picture's largest block figure, in bins of the mean difference per pixel
// (levels of 255): 0, at most 0.25, 0.5, 1, 2, 4, 8, 16, 32, and above 32.
constexpr int kRepeatBins = 10;
int RepeatBin(uint32_t largest);
const char *RepeatBinName(int bin); // "0", "<=0.25", "<=0.5", "<=1", "<=2", "<=4", "<=8", "<=16", "<=32", ">32" (clamped)

// ---- The target ----------------------------------------------------------------------------------------------------

constexpr int kTargetFpsMin = 30;
constexpr int kTargetFpsMax = 240;
// [framegen] target_fps: 0 (the monitor's refresh rate) or kTargetFpsMin to kTargetFpsMax.
bool ValidTargetFps(int target_fps);
// The rate frames are made for: the target (the monitor's rate for 0, and for a value that is not valid), held to the
// monitor's rate. A custom target with no known monitor rate is used as it is; 0 when nothing is known.
double EffectiveTargetFps(int target_fps, double monitor_hz);

// The frame times of a target. The output thread calls onRefresh once per monitor refresh (when the swap chain can take a
// frame) with the time it woke for it. With a target at the monitor's rate (within 0.5 %), or no known rate, every
// refresh is a frame time of its own: the wake time. Below it the frame times lie on a grid of 1 / effective_fps seconds
// that starts half a refresh before the first wake (so that a wake a little early or late, up to a quarter of a refresh,
// still sees the same frame time), and each refresh shows the newest frame time at or before its wake: a target that
// does not divide the monitor's rate shows unevenly, as in Lossless Scaling. A changed rate starts a new grid.
class TargetFrameTimes {
public:
	void reset();
	// The frame time to show at this refresh; *new_frame says whether it differs from the one of the last call.
	uint64_t onRefresh(uint64_t wake_ns, double effective_fps, double monitor_hz, bool *new_frame);

private:
	double grid_fps_ = 0.0; // the rate of the grid in use; 0: every refresh is a frame time
	uint64_t anchor_ns_ = 0;
	bool have_last_ = false;
	uint64_t last_ns_ = 0;
};

// ---- Rules ---------------------------------------------------------------------------------------------------------

constexpr double kMinGeneratingFps = 10.0;
// Frames are made only while the game shows at least 10 new frames a second (a still picture has none).
bool GeneratesFrames(double real_fps);
// The sound's delay with Adaptive, in ms: D plus half a monitor refresh (a frame time is the refresh at which its present
// is made, and Off shows a frame half a refresh after its arrival on average), rounded, at most 1000. D below 0 or not a
// number counts as 0; without a known monitor rate D alone. A starting value: the controller's live measurement replaces it.
int AdaptiveAudioDelayMs(double delay_ms, double monitor_hz);

// ---- The checks' bar positions -------------------------------------------------------------------------------------

// The green level half-way between the test pattern's background (128) and its white bar (255).
constexpr double kBarLevel = 191.5;
// In a row of 4-byte pixels (B, G, R, A or R, G, B, A: green is channel 1 in both), the first place from the left where
// `channel` rises through `level`, between two neighbouring pixels, to a part of a pixel. Pixel k's centre is at k + 0.5,
// so a hard step from pixel k - 1 (low) to pixel k (high) with the level half-way gives exactly k: the bar's first pixel.
// -1 when it never rises through it.
double RisingEdge(const uint8_t *row, uint32_t width, int channel, double level);
// The same for the first fall through `level` after `from` (a position as RisingEdge returns it; below 0: from the start):
// a hard step from pixel k - 1 (high) to pixel k (low) gives k, the first pixel after the bar. -1 when there is none.
double FallingEdge(const uint8_t *row, uint32_t width, int channel, double level, double from);

// ---- The timeline --------------------------------------------------------------------------------------------------

constexpr std::size_t kAdaptiveHistory = 8;          // new frames kept (the presenter keeps as many textures)
constexpr int64_t kAdaptiveWindowNs = 2'000'000'000;  // "recent": the waits D is made from, and the clocks' offset
constexpr int64_t kRateWindowNs = 1'000'000'000;      // the real rate: the new frames of the last second
constexpr int64_t kMaxDelayNs = 150'000'000;          // D at most; a longer wait is a stall, not a frame rate
constexpr int64_t kShrinkNsPerSecond = 10'000'000;    // D shrinks by at most 10 ms a second
constexpr int64_t kSnapNs = 1'000'000;                // a moment within 1 ms of a real frame shows that frame
constexpr int64_t kOffsetSlewNsPerSecond = 2'000'000; // after the first 2 seconds the clocks' offset moves at most 2 ms a second
constexpr int64_t kGeneratorAllowanceNs = 4'000'000;  // the generator's time in D: the bench's limit at 1080p (Task 4)

enum class AdaptiveKind {
	Nothing, // no new frame yet: the newest captured picture as it is
	Real,    // the kept frame `a` as it is
	Between, // the frame at t between the kept frames a and b
};

// What to show at one frame time.
struct AdaptiveShow {
	AdaptiveKind kind = AdaptiveKind::Nothing;
	uint64_t a = 0;            // the id of the real frame (Real), or of the earlier frame of the pair (Between)
	uint64_t b = 0;            // the later frame of the pair (Between); a for Real
	double t = 0.0;            // Between: 0 < t < 1; 0 otherwise
	uint64_t moment_ns = 0;    // the moment shown, on the source's clock: a real frame's capture time, or the moment between
	uint64_t a_capture_ns = 0; // the capture times of a and b (both a's for Real)
	uint64_t b_capture_ns = 0;
	bool hitch = false;        // frames are made and the moment passed the newest real frame: that frame is shown (again)
	bool generating = false;   // frames are made now (GeneratesFrames of the real rate)
};

// The game's timeline, shown late by D. The capture times come from the source's own clock; the moment shown for a frame
// time (the NowNs() clock) is "frame time minus D", mapped onto the source's clock by the smallest arrival-minus-capture
// time of the last 2 seconds. D is the longest recent wait (how long after the moment of a new frame the next new frame
// arrived: their gap plus its lateness) plus an allowance for the generator; it grows at once and shrinks slowly. The
// moment never goes back (after D grew the last picture is shown again) and never past the newest real frame (a hitch).
// Below 10 new frames a second only real frames are shown. Not thread-safe: the output thread owns it.
class AdaptiveTimeline {
public:
	void reset();
	// Every captured picture, repeats included, as the output thread has it: its capture time (the source's clock), the
	// engine's pickup time and the arrival time (NowNs(), after its repeat check).
	void onPicture(uint64_t capture_ns, uint64_t pickup_ns, uint64_t arrival_ns);
	// A picture that is a new frame of the game (after onPicture for it), kept under `id`; the newest kAdaptiveHistory are kept.
	void onNewFrame(uint64_t id, uint64_t capture_ns, uint64_t arrival_ns);
	// What to show at frame_ns (TargetFrameTimes). Updates D first. want_real: a screenshot waits, so the next real frame
	// is shown instead of a frame between (forward, never back).
	AdaptiveShow decide(uint64_t frame_ns, uint64_t allowance_ns, bool want_real = false);
	int64_t delayNs() const { return delay_ns_; }
	double realFps() const; // new frames whose capture time is within the last second of the newest picture's
	bool generating() const { return GeneratesFrames(realFps()); }
	uint64_t hitches() const { return hitches_; } // frame times at which a hitch was shown, since reset()
	// The NowNs() time a picture of capture time capture_ns would have been picked up at (the smallest pickup-minus-capture
	// time of the last 2 seconds added): a present's pickup time for the delay figures. capture_ns before any picture.
	uint64_t pickupOf(uint64_t capture_ns) const;
	std::size_t kept() const { return kept_count_; }
	int64_t offsetNs() const { return offset_; } // arrival minus capture as used; for the checks

private:
	struct Kept {
		uint64_t id = 0;
		int64_t capture = 0;
	};
	struct Picture {
		int64_t arrival = 0;
		int64_t arrival_offset = 0; // arrival minus capture
		int64_t pickup_offset = 0;  // pickup minus capture
	};
	struct Wait {
		int64_t arrival = 0;
		int64_t wait = 0;
	};
	static constexpr std::size_t kPictureRing = 256;
	static constexpr std::size_t kWaitRing = 64;
	static constexpr std::size_t kRateRing = 512;
	const Kept &keptAt(std::size_t i) const { return kept_[(kept_first_ + i) % kAdaptiveHistory]; } // 0: the oldest

	std::array<Kept, kAdaptiveHistory> kept_{};
	std::size_t kept_first_ = 0;
	std::size_t kept_count_ = 0;
	std::array<Picture, kPictureRing> pictures_{};
	std::size_t pictures_next_ = 0;
	std::size_t pictures_count_ = 0;
	std::array<Wait, kWaitRing> waits_{};
	std::size_t waits_next_ = 0;
	std::size_t waits_count_ = 0;
	std::array<int64_t, kRateRing> new_captures_{};
	std::size_t new_next_ = 0;
	std::size_t new_count_ = 0;
	bool have_offset_ = false;
	int64_t offset_ = 0;
	int64_t pickup_offset_ = 0;
	int64_t offset_time_ = 0;   // the arrival of the last update of the offsets
	int64_t first_arrival_ = 0; // the first picture's arrival since reset()
	bool have_newest_ = false;
	int64_t newest_capture_ = 0; // the newest picture's capture time: the source's "now"
	bool have_decided_ = false;
	int64_t delay_ns_ = 0;
	int64_t last_decide_ns_ = 0;
	bool have_moment_ = false;
	int64_t last_moment_ = 0; // where the next moment starts at least
	int64_t last_shown_ = 0;  // the moment the last decision showed
	uint64_t hitches_ = 0;
};

} // namespace yavcu
```

- [ ] **Step 2: Write the failing unit tests `tests/test_adaptive.cpp`** (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>
#include "core/adaptive.h"

using namespace yavcu;

namespace {

constexpr uint64_t kMs = 1'000'000ull;
constexpr uint64_t kSecond = 1'000'000'000ull;
constexpr uint64_t kP = 16'666'667ull; // one picture of a 60 fps capture, and one refresh of a 60 Hz monitor
constexpr uint64_t kStart = 1'000'000'000ull;

// A 60 fps capture: picture k has the capture time kStart + k * kP, is picked up 3 ms after it and arrives on the output
// thread arrival_delay(k) after it (5 ms unless a test says otherwise); is_new(k) says which pictures are new frames of the
// game (every third: a 20 fps game). The refreshes come every kP, refresh_offset after the pictures. Everything happens in
// time order up to `until`; every decision is kept with its frame time; want_real(i) asks the i-th decision for a real frame.
struct Sim {
	AdaptiveTimeline timeline;
	std::function<bool(uint64_t)> is_new = [](uint64_t k) { return k % 3 == 0; };
	std::function<uint64_t(uint64_t)> arrival_delay = [](uint64_t) { return 5 * kMs; };
	std::function<bool(size_t)> want_real = [](size_t) { return false; };
	uint64_t refresh_offset = 20 * kMs;
	uint64_t next_picture = 0;
	uint64_t next_refresh = 0;
	uint64_t next_id = 1;
	std::vector<std::pair<uint64_t, AdaptiveShow>> shows;

	void runUntil(uint64_t until)
	{
		for (;;) {
			const uint64_t capture = kStart + next_picture * kP;
			const uint64_t arrival = capture + arrival_delay(next_picture);
			const uint64_t refresh = kStart + refresh_offset + next_refresh * kP;
			if (std::min(arrival, refresh) > until)
				return;
			if (arrival <= refresh) {
				timeline.onPicture(capture, capture + 3 * kMs, arrival);
				if (is_new(next_picture))
					timeline.onNewFrame(next_id++, capture, arrival);
				++next_picture;
			} else {
				const bool real = want_real(shows.size());
				shows.push_back({refresh, timeline.decide(refresh, (uint64_t)kGeneratorAllowanceNs, real)});
				++next_refresh;
			}
		}
	}
	// The decisions whose frame time is at or after from_ns.
	std::vector<AdaptiveShow> from(uint64_t from_ns) const
	{
		std::vector<AdaptiveShow> out;
		for (const auto &s : shows)
			if (s.first >= from_ns)
				out.push_back(s.second);
		return out;
	}
};

// The wakes of a 60 Hz monitor with up to 1.5 ms of jitter either way.
uint64_t JitteredWake(int j)
{
	const int64_t jitter = ((int64_t)((j * 7919) % 31) - 15) * 100'000;
	return (uint64_t)((int64_t)(kStart + (uint64_t)j * kP) + jitter);
}

} // namespace

TEST(adaptive_block_threshold_is_the_mean_level_times_64)
{
	CHECK_EQ(BlockThreshold(2.0), 128u);
	CHECK_EQ(BlockThreshold(0.5), 32u);
	CHECK_EQ(BlockThreshold(2.01), 128u); // 128.64, rounded down
	CHECK_EQ(BlockThreshold(0.0), 0u);
	CHECK_EQ(BlockThreshold(-1.0), 0u);
	CHECK_EQ(BlockThreshold(std::numeric_limits<double>::quiet_NaN()), 0u);
}

TEST(adaptive_a_repeat_has_no_block_above_the_threshold)
{
	CHECK_EQ(kRepeatThresholdLevels, 2.0);
	CHECK(IsRepeat(BlockDiffFigures{100, 0, 0}));
	CHECK(IsRepeat(BlockDiffFigures{100, 128, 0})); // at the threshold of 2 levels
	CHECK(!IsRepeat(BlockDiffFigures{100, 129, 1}));
	CHECK(!IsRepeat(BlockDiffFigures{0, 0, 0})); // nothing was compared: a new frame
	CHECK(IsRepeat(BlockDiffFigures{100, 0, 0}, 0.0));
	CHECK(!IsRepeat(BlockDiffFigures{100, 1, 1}, 0.0));
}

TEST(adaptive_repeat_bins_are_mean_levels_per_pixel)
{
	CHECK_EQ(RepeatBin(0), 0);
	CHECK_EQ(RepeatBin(1), 1);
	CHECK_EQ(RepeatBin(16), 1); // 0.25 levels
	CHECK_EQ(RepeatBin(17), 2);
	CHECK_EQ(RepeatBin(32), 2);
	CHECK_EQ(RepeatBin(64), 3);
	CHECK_EQ(RepeatBin(128), 4);
	CHECK_EQ(RepeatBin(129), 5);
	CHECK_EQ(RepeatBin(2048), 8);
	CHECK_EQ(RepeatBin(2049), 9);
	CHECK_EQ(RepeatBin(16320), 9);
	CHECK(std::string(RepeatBinName(0)) == "0");
	CHECK(std::string(RepeatBinName(4)) == "<=2");
	CHECK(std::string(RepeatBinName(9)) == ">32");
	CHECK(std::string(RepeatBinName(42)) == ">32"); // clamped
}

TEST(adaptive_target_fps_is_0_or_30_to_240)
{
	CHECK(ValidTargetFps(0));
	CHECK(ValidTargetFps(30));
	CHECK(ValidTargetFps(240));
	CHECK(!ValidTargetFps(29));
	CHECK(!ValidTargetFps(241));
	CHECK(!ValidTargetFps(-60));
}

TEST(adaptive_effective_target_is_held_to_the_monitor_rate)
{
	CHECK_EQ(EffectiveTargetFps(0, 60.0), 60.0);
	CHECK_EQ(EffectiveTargetFps(0, 144.0), 144.0);
	CHECK_EQ(EffectiveTargetFps(30, 60.0), 30.0);
	CHECK_EQ(EffectiveTargetFps(72, 60.0), 60.0);
	CHECK_EQ(EffectiveTargetFps(240, 240.0), 240.0);
	CHECK_EQ(EffectiveTargetFps(0, 0.0), 0.0);    // the monitor's rate is not known
	CHECK_EQ(EffectiveTargetFps(72, 0.0), 72.0);  // a custom target as it is
	CHECK_EQ(EffectiveTargetFps(25, 60.0), 60.0); // not a valid target: the monitor's rate
}

TEST(adaptive_target_at_the_monitor_rate_makes_every_refresh_a_frame_time)
{
	TargetFrameTimes times;
	for (int j = 0; j < 30; ++j) {
		bool fresh = false;
		const uint64_t wake = kStart + (uint64_t)j * kP + (uint64_t)(j % 3) * 300'000ull;
		CHECK_EQ(times.onRefresh(wake, EffectiveTargetFps(0, 60.0), 60.0, &fresh), wake);
		CHECK(fresh);
	}
	// 120 is held to 60 by EffectiveTargetFps; 59.8 is within 0.5 % of 60.
	bool fresh = false;
	CHECK_EQ(times.onRefresh(kStart, EffectiveTargetFps(120, 60.0), 60.0, &fresh), kStart);
	CHECK(fresh);
	CHECK_EQ(times.onRefresh(kStart + kP, 59.8, 60.0, &fresh), kStart + kP);
	CHECK(fresh);
}

TEST(adaptive_target_of_half_the_monitor_rate_changes_every_second_refresh)
{
	TargetFrameTimes times;
	std::vector<bool> fresh_at;
	uint64_t previous = 0;
	for (int j = 0; j < 120; ++j) {
		bool fresh = false;
		const uint64_t t = times.onRefresh(JitteredWake(j), 30.0, 60.0, &fresh);
		CHECK(t <= JitteredWake(j));
		CHECK(j == 0 || t >= previous);
		previous = t;
		fresh_at.push_back(fresh);
	}
	CHECK(fresh_at[0]);
	for (int j = 1; j < 120; ++j)
		CHECK(fresh_at[(size_t)j] == (j % 2 == 0));
}

TEST(adaptive_target_that_does_not_divide_the_monitor_rate_shows_unevenly)
{
	TargetFrameTimes times;
	int fresh_count = 0;
	int last_fresh = 0;
	bool saw_one = false, saw_two = false, saw_other = false;
	for (int j = 0; j < 61; ++j) {
		bool fresh = false;
		times.onRefresh(kStart + (uint64_t)j * kP, 40.0, 60.0, &fresh);
		if (!fresh)
			continue;
		if (fresh_count > 0) {
			const int gap = j - last_fresh;
			saw_one = saw_one || gap == 1;
			saw_two = saw_two || gap == 2;
			saw_other = saw_other || (gap != 1 && gap != 2);
		}
		++fresh_count;
		last_fresh = j;
	}
	CHECK(fresh_count >= 40 && fresh_count <= 42);
	CHECK(saw_one && saw_two && !saw_other);
}

TEST(adaptive_frames_are_made_from_10_new_frames_a_second)
{
	CHECK(!GeneratesFrames(0.0));
	CHECK(!GeneratesFrames(9.99));
	CHECK(GeneratesFrames(10.0));
	CHECK(GeneratesFrames(20.0));
	CHECK(!GeneratesFrames(std::numeric_limits<double>::quiet_NaN()));
}

TEST(adaptive_audio_delay_is_d_plus_half_a_refresh)
{
	CHECK_EQ(AdaptiveAudioDelayMs(54.0, 60.0), 62);    // 54 + 8.33
	CHECK_EQ(AdaptiveAudioDelayMs(54.0, 0.0), 54);     // no monitor rate: D alone
	CHECK_EQ(AdaptiveAudioDelayMs(104.4, 120.0), 109); // 104.4 + 4.17
	CHECK_EQ(AdaptiveAudioDelayMs(-5.0, 60.0), 8);     // no D: half a refresh
	CHECK_EQ(AdaptiveAudioDelayMs(std::numeric_limits<double>::quiet_NaN(), 60.0), 8);
	CHECK_EQ(AdaptiveAudioDelayMs(5000.0, 60.0), 1000); // at most 1000 ms
}

TEST(adaptive_edges_of_a_bar_in_a_row)
{
	// 32 pixels of B, G, R, A: green 128, then 255 from pixel 10 to 19, then 128 again.
	std::vector<uint8_t> row(32 * 4, 0);
	for (int x = 0; x < 32; ++x)
		row[(size_t)x * 4 + 1] = (uint8_t)((x >= 10 && x < 20) ? 255 : 128);
	const double left = RisingEdge(row.data(), 32, 1, kBarLevel);
	CHECK_NEAR(left, 10.0, 1e-9);
	CHECK_NEAR(FallingEdge(row.data(), 32, 1, kBarLevel, left), 20.0, 1e-9);
	// The same bar a quarter of a pixel further right, drawn with bilinear weights: its edges follow within 0.1 pixel.
	for (int x = 0; x < 32; ++x)
		row[(size_t)x * 4 + 1] = (uint8_t)(x == 10 ? 223 : x == 20 ? 160 : (x > 10 && x < 20) ? 255 : 128);
	const double moved = RisingEdge(row.data(), 32, 1, kBarLevel);
	CHECK_NEAR(moved, 10.25, 0.1);
	CHECK_NEAR(FallingEdge(row.data(), 32, 1, kBarLevel, moved), 20.25, 0.1);
	// None: -1.
	const std::vector<uint8_t> flat(32 * 4, 128);
	CHECK_EQ(RisingEdge(flat.data(), 32, 1, kBarLevel), -1.0);
	CHECK_EQ(FallingEdge(row.data(), 32, 1, kBarLevel, 25.0), -1.0);
}

TEST(adaptive_timeline_shows_nothing_before_the_first_new_frame)
{
	AdaptiveTimeline timeline;
	CHECK(timeline.decide(kStart, (uint64_t)kGeneratorAllowanceNs).kind == AdaptiveKind::Nothing);
	timeline.onPicture(kStart, kStart + 3 * kMs, kStart + 5 * kMs);
	CHECK(timeline.decide(kStart + 10 * kMs, (uint64_t)kGeneratorAllowanceNs).kind == AdaptiveKind::Nothing);
	CHECK_EQ(timeline.kept(), 0u);
}

TEST(adaptive_timeline_steps_a_third_of_a_20_fps_game_in_a_60_fps_capture)
{
	Sim sim; // a new frame every third picture
	sim.runUntil(kStart + 3 * kSecond);
	const std::vector<AdaptiveShow> shows = sim.from(kStart + 1500 * kMs);
	CHECK(shows.size() > 80);
	CHECK(sim.timeline.realFps() >= 19.0 && sim.timeline.realFps() <= 21.0);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000); // the 50 ms wait plus 4 ms
	CHECK_EQ(sim.timeline.hitches(), 0u);
	for (size_t i = 0; i < shows.size(); ++i) {
		CHECK(shows[i].kind == AdaptiveKind::Between);
		CHECK(shows[i].generating);
		if (i == 0)
			continue;
		// A third of the game's step each time, also from one pair to the next.
		CHECK(shows[i].a == shows[i - 1].a || shows[i].a == shows[i - 1].b);
		const double step = shows[i].a == shows[i - 1].a ? shows[i].t - shows[i - 1].t : shows[i].t + 1.0 - shows[i - 1].t;
		CHECK_NEAR(step, 1.0 / 3.0, 1e-6);
	}
}

TEST(adaptive_timeline_follows_the_capture_times_of_uneven_repeats)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 5 == 0 || k % 5 == 2; }; // repeats 2, 3, 2, 3: frames 33 and 50 ms apart
	sim.runUntil(kStart + 3 * kSecond);
	const std::vector<AdaptiveShow> shows = sim.from(kStart + 1500 * kMs);
	CHECK(shows.size() > 80);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000); // the longest wait, 50 ms, plus 4 ms
	bool saw_short = false, saw_long = false;
	for (size_t i = 0; i < shows.size(); ++i) {
		const AdaptiveShow &s = shows[i];
		CHECK(s.kind == AdaptiveKind::Between);
		const uint64_t gap = s.b_capture_ns - s.a_capture_ns;
		CHECK(gap == 2 * kP || gap == 3 * kP);
		saw_short = saw_short || gap == 2 * kP;
		saw_long = saw_long || gap == 3 * kP;
		CHECK(s.a_capture_ns < s.moment_ns && s.moment_ns < s.b_capture_ns);
		CHECK_NEAR(s.t, (double)(s.moment_ns - s.a_capture_ns) / (double)gap, 1e-12);
		if (i > 0)
			CHECK_EQ(s.moment_ns - shows[i - 1].moment_ns, kP); // one refresh of the game's time per refresh
	}
	CHECK(saw_short && saw_long);
}

TEST(adaptive_delay_grows_at_once_and_shrinks_slowly)
{
	Sim sim;
	// The new frame due at picture 120 (2 s) does not come: the next one arrives 100 ms after the one before.
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k != 120; };
	sim.runUntil(kStart + 120 * kP + 10 * kMs);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	const uint64_t late_arrival = kStart + 123 * kP + 5 * kMs;
	sim.runUntil(late_arrival + kP); // a decision after the late frame arrived
	CHECK(sim.timeline.delayNs() >= 103'990'000 && sim.timeline.delayNs() <= 104'010'000); // its 100 ms wait plus 4 ms, at once
	sim.runUntil(late_arrival + kSecond);
	CHECK(sim.timeline.delayNs() >= 103'990'000 && sim.timeline.delayNs() <= 104'010'000); // still in the 2 second window
	sim.runUntil(late_arrival + 2500 * kMs);
	CHECK(sim.timeline.delayNs() >= 98'500'000 && sim.timeline.delayNs() <= 99'500'000); // 10 ms a second for half a second
	sim.runUntil(late_arrival + 8 * kSecond);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
}

TEST(adaptive_hitch_shows_the_newest_frame_again)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k <= 117; }; // the game stops after 2 seconds
	sim.runUntil(kStart + 2600 * kMs);
	const uint64_t last_id = 40; // pictures 0, 3, ..., 117
	size_t first_hitch = sim.shows.size();
	for (size_t i = 0; i < sim.shows.size(); ++i)
		if (sim.shows[i].second.hitch) {
			first_hitch = i;
			break;
		}
	CHECK(first_hitch < sim.shows.size());
	CHECK(sim.timeline.hitches() >= 1u);
	for (size_t i = first_hitch; i < sim.shows.size(); ++i) {
		CHECK(sim.shows[i].second.kind == AdaptiveKind::Real);
		CHECK_EQ(sim.shows[i].second.a, last_id);
		CHECK_EQ(sim.shows[i].second.moment_ns, kStart + 117 * kP); // nothing beyond the newest real frame
	}
}

TEST(adaptive_moment_never_goes_back)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k != 120 && k != 240; }; // two late frames: D grows twice
	sim.runUntil(kStart + 6 * kSecond);
	for (size_t i = 1; i < sim.shows.size(); ++i)
		CHECK(sim.shows[i].second.moment_ns >= sim.shows[i - 1].second.moment_ns);
	// After the first late frame the last picture is held while the timeline catches up with the larger D.
	bool held = false;
	for (size_t i = 1; i < sim.shows.size(); ++i)
		if (sim.shows[i].first > kStart + 123 * kP && sim.shows[i].second.kind == AdaptiveKind::Real &&
		    sim.shows[i - 1].second.kind == AdaptiveKind::Real && sim.shows[i].second.a == sim.shows[i - 1].second.a)
			held = true;
	CHECK(held);
}

TEST(adaptive_below_10_new_frames_a_second_only_real_frames_are_shown)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 8 == 0; }; // 7.5 new frames a second
	sim.runUntil(kStart + 3 * kSecond);
	CHECK(sim.timeline.realFps() >= 7.0 && sim.timeline.realFps() <= 8.0);
	CHECK(!sim.timeline.generating());
	for (const auto &s : sim.shows)
		CHECK(s.second.kind != AdaptiveKind::Between);
	CHECK_EQ(sim.timeline.hitches(), 0u);
}

TEST(adaptive_a_still_picture_shows_only_real_frames)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k < 60; }; // one second of a 20 fps game, then a still picture
	sim.runUntil(kStart + 3 * kSecond);
	CHECK(!sim.timeline.generating());
	for (const AdaptiveShow &s : sim.from(kStart + 2200 * kMs)) {
		CHECK(s.kind == AdaptiveKind::Real);
		CHECK(!s.generating);
	}
}

TEST(adaptive_a_moment_within_1_ms_of_a_real_frame_shows_that_frame)
{
	Sim sim;
	sim.refresh_offset = 59 * kMs + 1; // with D 54.000001 ms and the 5 ms offset the moments fall on the capture times
	sim.runUntil(kStart + 3 * kSecond);
	int real = 0, between = 0;
	for (const auto &s : sim.shows) {
		if (s.first < kStart + 1500 * kMs)
			continue;
		const uint64_t j = (s.first - kStart - sim.refresh_offset) / kP;
		if (j % 3 == 0) {
			CHECK(s.second.kind == AdaptiveKind::Real);
			CHECK_EQ(s.second.moment_ns, kStart + j * kP);
			++real;
		} else {
			CHECK(s.second.kind == AdaptiveKind::Between);
			CHECK_NEAR(s.second.t, (double)(j % 3) / 3.0, 1e-6);
			++between;
		}
	}
	CHECK(real > 20 && between > 40);
}

TEST(adaptive_a_waiting_screenshot_gets_the_next_real_frame)
{
	Sim sim;
	sim.want_real = [](size_t i) { return i == 121; };
	sim.runUntil(kStart + 3 * kSecond);
	CHECK(sim.shows.size() > 125);
	const AdaptiveShow &before = sim.shows[120].second;
	const AdaptiveShow &shot = sim.shows[121].second;
	const AdaptiveShow &after = sim.shows[122].second;
	CHECK(before.kind == AdaptiveKind::Between);
	CHECK(shot.kind == AdaptiveKind::Real);
	CHECK_EQ(shot.a, before.b); // the later real frame of the pair: forward, never back
	CHECK_EQ(shot.moment_ns, before.b_capture_ns);
	CHECK(after.kind == AdaptiveKind::Real && after.a == shot.a); // held until the timeline catches up
}

TEST(adaptive_timeline_keeps_the_last_eight_new_frames)
{
	Sim sim;
	sim.runUntil(kStart + 2 * kSecond);
	CHECK_EQ(sim.timeline.kept(), kAdaptiveHistory);
	const uint64_t newest_id = sim.next_id - 1;
	CHECK(sim.shows.back().second.a + kAdaptiveHistory > newest_id);
}

TEST(adaptive_real_rate_counts_the_new_frames_of_the_last_second)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 2 == 0; }; // 30 new frames a second
	sim.runUntil(kStart + 2 * kSecond);
	CHECK(sim.timeline.realFps() >= 29.0 && sim.timeline.realFps() <= 31.0);
}

TEST(adaptive_pickup_time_of_a_moment_uses_the_smallest_pickup_offset)
{
	Sim sim;
	sim.runUntil(kStart + kSecond);
	CHECK_EQ(sim.timeline.pickupOf(kStart + 500 * kMs), kStart + 503 * kMs); // pickup 3 ms after the capture
}

TEST(adaptive_clock_offset_follows_a_smaller_latency_by_2_ms_a_second)
{
	Sim sim;
	sim.arrival_delay = [](uint64_t k) { return k < 180 ? 10 * kMs : 5 * kMs; }; // 10 ms for 3 seconds, then 5 ms
	sim.runUntil(kStart + 179 * kP + 11 * kMs);
	CHECK_EQ(sim.timeline.offsetNs(), (int64_t)(10 * kMs));
	sim.runUntil(kStart + 180 * kP + kSecond + 6 * kMs);
	CHECK(sim.timeline.offsetNs() >= 7'900'000 && sim.timeline.offsetNs() <= 8'100'000);
	sim.runUntil(kStart + 180 * kP + 4 * kSecond);
	CHECK_EQ(sim.timeline.offsetNs(), (int64_t)(5 * kMs));
}
```

- [ ] **Step 3: Add the files to the CMake lists and run the tests to see them fail.** In `src/CMakeLists.txt` add `core/adaptive.h core/adaptive.cpp` to `yavcu_core` after `core/framegen.h core/framegen.cpp`; in `tests/CMakeLists.txt` add `test_adaptive.cpp` after `test_framegen.cpp`. Run the fast unit loop with the filter `adaptive`. Expected: the build stops with unresolved externals for `AdaptiveTimeline::decide`, `BlockThreshold` and the other functions (the header exists, `adaptive.cpp` does not yet). Create `src/core/adaptive.cpp` with only `// SPDX-License-Identifier: GPL-2.0-or-later` and `#include "core/adaptive.h"` if CMake refuses a missing file, and run again: the same unresolved externals.

- [ ] **Step 4: Implement `src/core/adaptive.cpp`** (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/adaptive.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace yavcu {

namespace {

bool KnownRate(double value)
{
	return std::isfinite(value) && value > 0.0;
}

// `from` moved toward `to` by at most `step`.
int64_t Toward(int64_t from, int64_t to, int64_t step)
{
	return from < to ? std::min(to, from + step) : std::max(to, from - step);
}

void SetReal(AdaptiveShow *show, uint64_t id, int64_t capture)
{
	show->kind = AdaptiveKind::Real;
	show->a = id;
	show->b = id;
	show->t = 0.0;
	show->moment_ns = (uint64_t)capture;
	show->a_capture_ns = (uint64_t)capture;
	show->b_capture_ns = (uint64_t)capture;
}

} // namespace

uint32_t BlockThreshold(double threshold_levels)
{
	if (!(threshold_levels > 0.0)) // also not a number
		return 0;
	return (uint32_t)std::floor(std::min(threshold_levels, 255.0) * (double)kBlockPixels);
}

bool IsRepeat(const BlockDiffFigures &figures, double threshold_levels)
{
	return figures.blocks > 0 && figures.largest <= BlockThreshold(threshold_levels);
}

int RepeatBin(uint32_t largest)
{
	// The bins' upper ends as block figures: 0.25, 0.5, 1, 2, 4, 8, 16 and 32 levels times 64 pixels.
	static const uint32_t kEnds[kRepeatBins - 2] = {16, 32, 64, 128, 256, 512, 1024, 2048};
	if (largest == 0)
		return 0;
	for (int i = 0; i < kRepeatBins - 2; ++i)
		if (largest <= kEnds[i])
			return i + 1;
	return kRepeatBins - 1;
}

const char *RepeatBinName(int bin)
{
	static const char *const kNames[kRepeatBins] = {"0", "<=0.25", "<=0.5", "<=1", "<=2", "<=4", "<=8", "<=16", "<=32", ">32"};
	return kNames[std::clamp(bin, 0, kRepeatBins - 1)];
}

bool ValidTargetFps(int target_fps)
{
	return target_fps == 0 || (target_fps >= kTargetFpsMin && target_fps <= kTargetFpsMax);
}

double EffectiveTargetFps(int target_fps, double monitor_hz)
{
	const bool monitor_known = KnownRate(monitor_hz);
	if (!ValidTargetFps(target_fps) || target_fps == 0)
		return monitor_known ? monitor_hz : 0.0;
	return monitor_known ? std::min((double)target_fps, monitor_hz) : (double)target_fps;
}

void TargetFrameTimes::reset()
{
	*this = TargetFrameTimes();
}

uint64_t TargetFrameTimes::onRefresh(uint64_t wake_ns, double effective_fps, double monitor_hz, bool *new_frame)
{
	if (!KnownRate(effective_fps) || !KnownRate(monitor_hz) || effective_fps >= monitor_hz * 0.995) {
		// Every refresh is a frame time of its own.
		grid_fps_ = 0.0;
		*new_frame = true;
		have_last_ = true;
		last_ns_ = wake_ns;
		return wake_ns;
	}
	if (grid_fps_ != effective_fps) {
		grid_fps_ = effective_fps;
		const uint64_t half_refresh = (uint64_t)std::llround(0.5e9 / monitor_hz);
		anchor_ns_ = wake_ns > half_refresh ? wake_ns - half_refresh : 0;
	}
	const uint64_t period = (uint64_t)std::llround(1e9 / effective_fps);
	const uint64_t k = wake_ns > anchor_ns_ ? (wake_ns - anchor_ns_) / period : 0;
	const uint64_t frame = anchor_ns_ + k * period;
	*new_frame = !have_last_ || frame != last_ns_;
	have_last_ = true;
	last_ns_ = frame;
	return frame;
}

bool GeneratesFrames(double real_fps)
{
	return std::isfinite(real_fps) && real_fps >= kMinGeneratingFps;
}

int AdaptiveAudioDelayMs(double delay_ms, double monitor_hz)
{
	const double d = std::isfinite(delay_ms) && delay_ms > 0.0 ? delay_ms : 0.0;
	const double half_refresh = KnownRate(monitor_hz) ? 500.0 / monitor_hz : 0.0;
	return (int)std::lround(std::min(d + half_refresh, 1000.0));
}

double RisingEdge(const uint8_t *row, uint32_t width, int channel, double level)
{
	for (uint32_t x = 1; x < width; ++x) {
		const double before = row[(size_t)(x - 1) * 4 + (size_t)channel];
		const double here = row[(size_t)x * 4 + (size_t)channel];
		if (before < level && here >= level)
			return (double)x - 0.5 + (level - before) / (here - before);
	}
	return -1.0;
}

double FallingEdge(const uint8_t *row, uint32_t width, int channel, double level, double from)
{
	const uint32_t start = from < 0.0 ? 1u : std::max<uint32_t>(1u, (uint32_t)std::floor(from) + 1u);
	for (uint32_t x = start; x < width; ++x) {
		const double before = row[(size_t)(x - 1) * 4 + (size_t)channel];
		const double here = row[(size_t)x * 4 + (size_t)channel];
		if (before >= level && here < level)
			return (double)x - 0.5 + (before - level) / (before - here);
	}
	return -1.0;
}

void AdaptiveTimeline::reset()
{
	*this = AdaptiveTimeline();
}

void AdaptiveTimeline::onPicture(uint64_t capture_ns, uint64_t pickup_ns, uint64_t arrival_ns)
{
	const int64_t capture = (int64_t)capture_ns;
	const int64_t arrival = (int64_t)arrival_ns;
	pictures_[pictures_next_] = {arrival, arrival - capture, (int64_t)pickup_ns - capture};
	pictures_next_ = (pictures_next_ + 1) % kPictureRing;
	pictures_count_ = std::min(pictures_count_ + 1, kPictureRing);
	if (!have_offset_)
		first_arrival_ = arrival;
	newest_capture_ = have_newest_ ? std::max(newest_capture_, capture) : capture;
	have_newest_ = true;
	// The smallest offsets of the last 2 seconds: followed at once in the first 2 seconds, then by at most
	// kOffsetSlewNsPerSecond, so that the moment shown moves by at most a fraction of a frame when they change.
	int64_t min_arrival = std::numeric_limits<int64_t>::max();
	int64_t min_pickup = std::numeric_limits<int64_t>::max();
	for (std::size_t i = 0; i < pictures_count_; ++i) {
		const Picture &p = pictures_[i];
		if (arrival - p.arrival > kAdaptiveWindowNs)
			continue;
		min_arrival = std::min(min_arrival, p.arrival_offset);
		min_pickup = std::min(min_pickup, p.pickup_offset);
	}
	if (!have_offset_ || arrival - first_arrival_ < kAdaptiveWindowNs) {
		offset_ = min_arrival;
		pickup_offset_ = min_pickup;
	} else {
		const int64_t dt = std::clamp<int64_t>(arrival - offset_time_, 0, 10'000'000'000);
		const int64_t step = kOffsetSlewNsPerSecond * dt / 1'000'000'000;
		offset_ = Toward(offset_, min_arrival, step);
		pickup_offset_ = Toward(pickup_offset_, min_pickup, step);
	}
	have_offset_ = true;
	offset_time_ = arrival;
}

void AdaptiveTimeline::onNewFrame(uint64_t id, uint64_t capture_ns, uint64_t arrival_ns)
{
	const int64_t capture = (int64_t)capture_ns;
	const int64_t arrival = (int64_t)arrival_ns;
	if (kept_count_ > 0) {
		// How long after the moment of the new frame before it this one arrived: the gap between them plus its lateness.
		const int64_t wait = arrival - (keptAt(kept_count_ - 1).capture + offset_);
		if (wait >= 0 && wait <= kMaxDelayNs) {
			waits_[waits_next_] = {arrival, wait};
			waits_next_ = (waits_next_ + 1) % kWaitRing;
			waits_count_ = std::min(waits_count_ + 1, kWaitRing);
		}
	}
	if (kept_count_ == kAdaptiveHistory) {
		kept_first_ = (kept_first_ + 1) % kAdaptiveHistory;
		--kept_count_;
	}
	kept_[(kept_first_ + kept_count_) % kAdaptiveHistory] = {id, capture};
	++kept_count_;
	new_captures_[new_next_] = capture;
	new_next_ = (new_next_ + 1) % kRateRing;
	new_count_ = std::min(new_count_ + 1, kRateRing);
}

double AdaptiveTimeline::realFps() const
{
	if (!have_newest_)
		return 0.0;
	std::size_t n = 0;
	for (std::size_t i = 0; i < new_count_; ++i) {
		const int64_t c = new_captures_[i];
		if (c <= newest_capture_ && newest_capture_ - c < kRateWindowNs)
			++n;
	}
	return (double)n * 1e9 / (double)kRateWindowNs;
}

uint64_t AdaptiveTimeline::pickupOf(uint64_t capture_ns) const
{
	return have_offset_ ? (uint64_t)((int64_t)capture_ns + pickup_offset_) : capture_ns;
}

AdaptiveShow AdaptiveTimeline::decide(uint64_t frame_time_ns, uint64_t allowance_ns, bool want_real)
{
	AdaptiveShow show;
	if (kept_count_ == 0 || !have_offset_)
		return show;
	const int64_t frame_ns = (int64_t)frame_time_ns;
	const int64_t allowance = (int64_t)allowance_ns;
	// D: the longest wait of the last 2 seconds plus the allowance for the generator, at most kMaxDelayNs; it grows at once
	// and shrinks by at most kShrinkNsPerSecond.
	int64_t wanted = allowance;
	for (std::size_t i = 0; i < waits_count_; ++i)
		if (frame_ns - waits_[i].arrival <= kAdaptiveWindowNs)
			wanted = std::max(wanted, waits_[i].wait + allowance);
	wanted = std::min(wanted, kMaxDelayNs);
	if (!have_decided_ || wanted >= delay_ns_) {
		delay_ns_ = wanted;
	} else {
		const int64_t dt = std::max<int64_t>(0, frame_ns - last_decide_ns_);
		delay_ns_ = std::max(wanted, delay_ns_ - kShrinkNsPerSecond * dt / 1'000'000'000);
	}
	have_decided_ = true;
	last_decide_ns_ = frame_ns;

	int64_t moment = frame_ns - delay_ns_ - offset_;
	if (have_moment_ && moment < last_moment_)
		moment = last_moment_; // never back: the last picture is shown again while the timeline catches up
	const bool gen = generating();
	show.generating = gen;
	const Kept &oldest = keptAt(0);
	const Kept &newest = keptAt(kept_count_ - 1);
	int64_t next_moment = moment;
	if (moment <= oldest.capture) {
		SetReal(&show, oldest.id, oldest.capture);
		next_moment = oldest.capture;
	} else if (moment >= newest.capture) {
		// Nothing is drawn beyond the newest real frame. Past it while frames are made, the next new frame is late: a hitch.
		SetReal(&show, newest.id, newest.capture);
		next_moment = newest.capture;
		if (gen && moment > newest.capture) {
			show.hitch = true;
			++hitches_;
		}
	} else {
		std::size_t i = 0;
		while (i + 2 < kept_count_ && keptAt(i + 1).capture <= moment)
			++i;
		const Kept &a = keptAt(i);
		const Kept &b = keptAt(i + 1);
		if (!gen) {
			// No frame is made: the real frame at or before the moment, but never one before the last picture shown.
			if (a.capture >= last_shown_) {
				SetReal(&show, a.id, a.capture);
			} else {
				SetReal(&show, b.id, b.capture);
				next_moment = b.capture;
			}
		} else if (want_real) {
			// A waiting screenshot: the next real frame (forward; it has arrived), then held until the timeline gets there.
			SetReal(&show, b.id, b.capture);
			next_moment = b.capture;
		} else if (moment - a.capture < kSnapNs) {
			SetReal(&show, a.id, a.capture);
		} else if (b.capture - moment < kSnapNs) {
			SetReal(&show, b.id, b.capture);
			next_moment = b.capture;
		} else {
			show.kind = AdaptiveKind::Between;
			show.a = a.id;
			show.b = b.id;
			show.a_capture_ns = (uint64_t)a.capture;
			show.b_capture_ns = (uint64_t)b.capture;
			show.t = (double)(moment - a.capture) / (double)(b.capture - a.capture);
			show.moment_ns = (uint64_t)moment;
		}
	}
	last_moment_ = next_moment;
	have_moment_ = true;
	last_shown_ = (int64_t)show.moment_ns;
	return show;
}

} // namespace yavcu
```

- [ ] **Step 5: Run the adaptive tests.** Fast unit loop with the filter `adaptive`. Expected: every `adaptive_*` test `[PASS]`, last line `25 tests, 0 failures`. If a timeline test fails, read its figures before changing anything: the tests were worked out by hand from the arithmetic in their comments (for example D = 50 000 001 + 4 000 000 ns); a mismatch is a defect in `adaptive.cpp`, not in the test. Change a test only if its arithmetic is wrong, and say so in the report.

- [ ] **Step 6: Write the failing framegen, settings and status text tests.** Append to `tests/test_framegen.cpp` (add `#include <string>` after `#include <limits>`):

```cpp
TEST(framegen_adaptive_mode_name_round_trips)
{
	FrameGenMode parsed = FrameGenMode::Off;
	CHECK(std::string(FrameGenModeName(FrameGenMode::Adaptive)) == "adaptive");
	CHECK(ParseFrameGenMode("adaptive", &parsed));
	CHECK(parsed == FrameGenMode::Adaptive);
	parsed = FrameGenMode::Off;
	CHECK(ParseFrameGenMode("ADAPTIVE", &parsed));
	CHECK(parsed == FrameGenMode::Adaptive);
}

TEST(framegen_adaptive_is_active_whatever_the_rates)
{
	CHECK(FrameGenActive(FrameGenMode::Adaptive, 30.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Adaptive, 60.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Adaptive, 0.0, 0.0)); // Adaptive itself decides from the game's rate
}
```

  Append to `tests/test_settings.cpp`:

```cpp
TEST(settings_framegen_adaptive_defaults)
{
	const Settings s;
	CHECK_EQ(s.framegen_target_fps, 0);
	CHECK_EQ(s.framegen_adaptive_notice_shown, false);
}

TEST(settings_framegen_adaptive_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.framegen_mode = yavcu::FrameGenMode::Adaptive;
	a.framegen_target_fps = 72;
	a.framegen_adaptive_notice_shown = true;
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("[framegen]\nmode=adaptive\nvsync_notice_shown=false\ntarget_fps=72\nadaptive_notice_shown=true\n"));
	CHECK(text.contains("; [framegen] mode: off, auto, always (x2 frame generation) or adaptive (to the target frame rate). "
			    "target_fps: 0 (the monitor's refresh rate) or 30 to 240."));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(warnings.isEmpty());
}

TEST(settings_framegen_target_fps_takes_0_and_30_to_240)
{
	for (const int value : {0, 30, 60, 144, 240}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[framegen]\ntarget_fps=") + QByteArray::number(value) + "\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK_EQ(s.framegen_target_fps, value);
		CHECK(warnings.isEmpty());
	}
}

TEST(settings_bad_framegen_target_fps_reads_as_0_with_a_warning)
{
	for (const char *value : {"29", "241", "-60", "sixty", "1", ""}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[framegen]\ntarget_fps=") + value + "\nadaptive_notice_shown=true\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK_EQ(s.framegen_target_fps, 0);
		CHECK_EQ(s.framegen_adaptive_notice_shown, true); // the rest of the section is kept
		CHECK_EQ(warnings.size(), 1);
		CHECK(!warnings.isEmpty() && warnings.first().contains("framegen.target_fps=") && warnings.first().contains("30 to 240"));
	}
}

TEST(settings_bad_framegen_mode_warning_names_the_four_modes)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[framegen]\nmode=sometimes\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK_EQ(warnings.size(), 1);
	CHECK(!warnings.isEmpty() && warnings.first().contains("expected off, auto, always or adaptive"));
}
```

  Append to `tests/test_status_text.cpp`:

```cpp
TEST(status_text_adaptive_messages)
{
	CHECK(yavcu::AdaptiveMessage(0, 60.0) == "Frame generation adaptive, target 60 fps");
	CHECK(yavcu::AdaptiveMessage(0, 59.94) == "Frame generation adaptive, target 60 fps");
	CHECK(yavcu::AdaptiveMessage(72, 60.0) == "Frame generation adaptive, target 72 fps");
	CHECK(yavcu::AdaptiveMessage(0, 0.0) == "Frame generation adaptive, target the monitor's refresh rate");
	CHECK(yavcu::TargetFrameRateMessage(0, 60.0) == "Target frame rate: monitor's refresh rate (60 fps)");
	CHECK(yavcu::TargetFrameRateMessage(0, 0.0) == "Target frame rate: monitor's refresh rate");
	CHECK(yavcu::TargetFrameRateMessage(72, 144.0) == "Target frame rate: 72 fps");
	CHECK(yavcu::AdaptiveNoticeText() ==
	      "Adaptive frame generation adds delay: about one of the game's frames. It works best when the capture runs at the "
	      "console's own rate, usually 60 fps (File > Capture Device).");
}

TEST(status_text_adaptive_generator_figure)
{
	const double nan = std::numeric_limits<double>::quiet_NaN();
	CHECK(yavcu::AdaptiveGeneratorText(20.0, 60.0, 1.2, 5) == "Gen 20 to 60 fps 1.2 ms");
	CHECK(yavcu::AdaptiveGeneratorText(19.6, 59.94, 1.25, 1) == "Gen 20 to 60 fps 1.3 ms");
	CHECK(yavcu::AdaptiveGeneratorText(24.0, 60.0, 0.8, 0) == "Gen 24 to 60 fps --"); // not measured yet
	CHECK(yavcu::AdaptiveGeneratorText(8.0, 8.0, 0.0, 0) == "Gen 8 to 8 fps --");    // below 10: no frame is made
	CHECK(yavcu::AdaptiveGeneratorText(0.0, 60.0, 1.0, 3) == "Gen --");              // no real rate yet
	CHECK(yavcu::AdaptiveGeneratorText(30.0, 60.0, nan, 3) == "Gen 30 to 60 fps --");
	CHECK(yavcu::AdaptiveGeneratorText(30.0, 1e30, 1e30, 3) == "Gen 30 to 9999 fps 9999.0 ms");
}
```

  Fast unit loop without a filter. Expected: the build stops (`'Adaptive': is not a member of 'yavcu::FrameGenMode'`, `'framegen_target_fps': is not a member of 'yavcu::Settings'`, `'AdaptiveMessage': is not a member of 'yavcu'`).

- [ ] **Step 7: Implement Adaptive in `framegen`.** `src/core/framegen.h`, replace the enum and the comments of the three functions:

```cpp
enum class FrameGenMode { Off = 0, Auto = 1, Always = 2, Adaptive = 3 };

// "off", "auto", "always", "adaptive".
const char *FrameGenModeName(FrameGenMode mode);
// Case-insensitive. False, with *mode unchanged, for any other text.
bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode);

// Whether frames are generated now.
// Off: never. Always and Adaptive: always, also while the rates are not known yet (Adaptive decides itself, from the game's
// rate, whether it makes frames; core/adaptive.h). Auto: when the capture rate is at most half the monitor's refresh rate
// (with 3 % of slack, so 30 fps on a 59.94 Hz monitor qualifies); false while either rate is not known (0).
bool FrameGenActive(FrameGenMode mode, double capture_fps, double monitor_hz);
```

  `src/core/framegen.cpp`: in `FrameGenModeName` add `case FrameGenMode::Adaptive: return "adaptive";` after the `Always` case; in `ParseFrameGenMode` the loop list becomes `{FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always, FrameGenMode::Adaptive}`; in `FrameGenActive` the `Always` case becomes:

```cpp
	case FrameGenMode::Always:
	case FrameGenMode::Adaptive:
		return true;
```

- [ ] **Step 8: Implement the settings.** `src/core/settings.h`, after `bool framegen_vsync_notice_shown = false; ...`:

```cpp
	// Adaptive frame generation (core/adaptive.h): the target frame rate, 0 = the monitor's refresh rate, else 30 to 240;
	// and the one-time notice that Adaptive adds delay.
	int framegen_target_fps = 0;
	bool framegen_adaptive_notice_shown = false;
```

  `src/core/settings.cpp`: add `#include "core/adaptive.h"` after `#include "core/crop.h"`. In `ToIni`, replace the header line `"; [framegen] mode: off, auto or always (x2 frame generation).\n"` with:

```cpp
				     "; [framegen] mode: off, auto, always (x2 frame generation) or adaptive (to the target frame rate). "
				     "target_fps: 0 (the monitor's refresh rate) or 30 to 240. vsync_notice_shown, adaptive_notice_shown: "
				     "true or false.\n"
```

  and after `put("vsync_notice_shown", yes(s.framegen_vsync_notice_shown));`:

```cpp
	put("target_fps", QString::number(s.framegen_target_fps));
	put("adaptive_notice_shown", yes(s.framegen_adaptive_notice_shown));
```

  In `FromIni`, the mode warning's text becomes `"framegen.mode=%1: expected off, auto, always or adaptive; the default is used"`, and after the line that reads `framegen.vsync_notice_shown`:

```cpp
	// 0 (the monitor's refresh rate) or 30 to 240; anything else reads as 0, and the warning names what is accepted.
	const QString target_text = r.text(QStringLiteral("framegen.target_fps"), QString::number(s.framegen_target_fps));
	bool target_ok = false;
	const int target = target_text.toInt(&target_ok);
	if (target_ok && ValidTargetFps(target))
		s.framegen_target_fps = target;
	else
		warnings->append(QStringLiteral("framegen.target_fps=%1: expected 0 (the monitor's refresh rate) or a whole number "
						"from 30 to 240; the default is used")
					 .arg(target_text));
	s.framegen_adaptive_notice_shown =
		r.flag(QStringLiteral("framegen.adaptive_notice_shown"), s.framegen_adaptive_notice_shown);
```

- [ ] **Step 9: Implement the texts.** `src/core/status_text.h`, at the end of the namespace:

```cpp
// Status bar messages of Adaptive frame generation (Video > Frame Generation). The monitor's rate is rounded; 0, a negative
// rate or one that is not a number counts as not known.
// "Frame generation adaptive, target 60 fps": the target in use (a custom target, or the monitor's rate for 0);
// "Frame generation adaptive, target the monitor's refresh rate" while that is not known.
std::string AdaptiveMessage(int target_fps, double monitor_hz);
// "Target frame rate: monitor's refresh rate (60 fps)", "Target frame rate: monitor's refresh rate" (not known),
// "Target frame rate: 72 fps".
std::string TargetFrameRateMessage(int target_fps, double monitor_hz);
// The one-time notice of Adaptive (the window adds "This message is shown once.").
std::string AdaptiveNoticeText();
// The Gen figure while Adaptive runs: "Gen 20 to 60 fps 1.2 ms": the game's real rate and the rate shown (whole numbers),
// then the generator's graphics-card time per made frame (one decimal); "--" for the time before its first measurement
// (timed 0) or a time that is no figure (also for the rate shown); "Gen --" while the real rate is not known (0 or no figure).
std::string AdaptiveGeneratorText(double real_fps, double shown_fps, double generator_ms, uint64_t timed);
```

  `src/core/status_text.cpp`: inside the anonymous namespace, after `Hundredths`:

```cpp
// The monitor's rate rounded, or 0 when it is not known.
long long RoundedHz(double hz)
{
	return Measurable(hz) && hz > 0.0 ? std::llround(std::min(hz, kLargest)) : 0;
}
```

  and at the end of the namespace `yavcu`:

```cpp
std::string AdaptiveMessage(int target_fps, double monitor_hz)
{
	if (target_fps > 0)
		return Format("Frame generation adaptive, target %d fps", target_fps);
	const long long hz = RoundedHz(monitor_hz);
	if (hz <= 0)
		return "Frame generation adaptive, target the monitor's refresh rate";
	return Format("Frame generation adaptive, target %lld fps", hz);
}

std::string TargetFrameRateMessage(int target_fps, double monitor_hz)
{
	if (target_fps > 0)
		return Format("Target frame rate: %d fps", target_fps);
	const long long hz = RoundedHz(monitor_hz);
	if (hz <= 0)
		return "Target frame rate: monitor's refresh rate";
	return Format("Target frame rate: monitor's refresh rate (%lld fps)", hz);
}

std::string AdaptiveNoticeText()
{
	return "Adaptive frame generation adds delay: about one of the game's frames. It works best when the capture runs at "
	       "the console's own rate, usually 60 fps (File > Capture Device).";
}

std::string AdaptiveGeneratorText(double real_fps, double shown_fps, double generator_ms, uint64_t timed)
{
	if (!Measurable(real_fps) || real_fps <= 0.0)
		return "Gen --";
	const std::string shown = Measurable(shown_fps) ? Whole(shown_fps) : std::string("--");
	const std::string time = timed > 0 && Measurable(generator_ms) ? Tenths(generator_ms) + " ms" : std::string("--");
	return "Gen " + Whole(real_fps) + " to " + shown + " fps " + time;
}
```

- [ ] **Step 10: Run all unit tests.** Fast unit loop without a filter. Expected: every test `[PASS]`, the last line `N tests, 0 failures` (the older tests still pass: `settings_framegen_and_sync_offset_round_trip` still finds `[framegen]\nmode=auto\nvsync_notice_shown=true\n` because the new keys follow `vsync_notice_shown`).

- [ ] **Step 11: Full build.** `.\build.bat`. Expected as in the Commands section (nothing outside the core uses the new code yet; the window's `framegen_modes` loop still has three entries).

- [ ] **Step 12: Commit.**

```powershell
git add -A
git commit -m @'
Core of Adaptive frame generation: repeats, target frame times, the timeline and D, settings keys and texts

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

### Task 2: Compile ahead

**Files:**
- Create: `src/output/compile_ahead.h`, `src/output/compile_ahead.cpp`
- Modify: `src/output/scaling_chain.h`, `src/output/scaling_chain.cpp`, `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/app/selftest.cpp` (the `FlakyPresenter`), `src/app/selftest_scaling.cpp`, `src/CMakeLists.txt` (add `output/compile_ahead.h output/compile_ahead.cpp` to `yavcu_output` after `output/shader_compile.h output/shader_compile.cpp`)

**Interfaces:**
- Consumes: `CompileShader` (`src/output/shader_compile.h`), `FilterInfo` (`core/scaling.h`).
- Produces:
  - `class CompileAhead` (`src/output/compile_ahead.h`): `void submit(int key, std::function<void()> job)`, `bool busy(int key) const`, `void cancelAndWait()`, `bool waitIdle(uint32_t timeout_ms)`. Tasks 3 and 5 own one each.
  - `ScalingChain`: `enum class State { Ready, Pending, Failed }`, `void prepareAhead(ScalingFilter filter)`, `State stateOf(ScalingFilter filter, std::string *error)`; `bool prepare(ScalingFilter, std::string *)` stays (it now waits for the worker).
  - `IPresenter::prepareScaling(ScalingFilter chosen)` (default: nothing); `D3D11Presenter::prepareScaling`.
  - `OutputStage`: the chosen filter is compiled ahead when it is chosen and after every build of the output (`prepared_scaling_`).

How the threads share the chain: the worker only compiles and makes objects with the device (`ID3D11Device` creation calls are free-threaded: the presenter's device is made without `D3D11_CREATE_DEVICE_SINGLETHREADED`), one job at a time, and sets a filter's bit in the atomic `built_` (or `failed_`, after writing its text) at the end of its job. The output thread reads a filter's shaders only after it has seen that bit, so every shader object is written before it is read; shaders shared by several filters (Nearest's, Lanczos's) are written only while they are still empty, by a job, and read only after a filter that needs them has its bit. `release()` cancels and waits for the worker before it resets anything. While a chosen filter compiles, the present draws Bilinear (the Filter figure shows Bilinear meanwhile).

- [ ] **Step 1: Write the failing self-test line.** In `src/app/selftest_scaling.cpp`, in the anonymous namespace before `CheckScaling`'s definition (after `CheckFailedFilterReturnsAfterRebuild`), add:

```cpp
// The first use of a filter after the output was built again (its shaders went with the old device): the presents go on
// while the filter's shaders compile. Plan 7 measured about 14 frames, about 470 ms, without a present at NVIDIA Image
// Scaling's first use, when its shaders were compiled inside a present. Measured on the pacing trace: the longest time
// between the ends of two real presents, at most 100 ms (three source frames of the 30 fps pattern).
void CheckFirstUseGap(OutputStage &stage)
{
	stage.setScalingTiming(false);
	stage.setScaling(Choice(ScalingFilter::Bilinear));
	stage.resize(1280, 720);
	stage.rebuild();
	PumpFor(1500);
	stage.setDisplayTiming(true); // clears the pacing trace
	PumpFor(300);
	ScalingChoice nis = Choice(ScalingFilter::Nis);
	nis.sharpness = kDefaultSharpnessNis;
	stage.setScaling(nis);
	PumpFor(1500);
	const std::vector<PaceRecord> trace = stage.paceTrace();
	stage.setDisplayTiming(false);
	const StatsSnapshot s = stage.stats();
	uint64_t largest_ns = 0;
	uint64_t previous_ns = 0;
	size_t presents = 0;
	for (const PaceRecord &r : trace) {
		const uint64_t end_ns = r.presents[r.frames > 1 ? 1 : 0].present_end_ns;
		if (!end_ns)
			continue;
		if (previous_ns && end_ns > previous_ns)
			largest_ns = std::max(largest_ns, end_ns - previous_ns);
		previous_ns = end_ns;
		++presents;
	}
	char line[320];
	std::snprintf(line, sizeof(line),
		      "first use of NVIDIA Image Scaling after a rebuild of the output: %zu real presents in 1.8 s, the longest time "
		      "between two of them %.1f ms, in use %s",
		      presents, (double)largest_ns / 1e6, FilterInfo(s.scaling_filter).name);
	Line(line);
	Check(presents >= 30 && largest_ns <= 100'000'000ull,
	      "the first use of a filter after a rebuild leaves no gap of more than 100 ms between two presents (its shaders are "
	      "compiled ahead, not inside a present)");
	Check(s.scaling_filter == ScalingFilter::Nis, "once its shaders were compiled ahead, NVIDIA Image Scaling is in use");
}
```

  In `CheckScaling`, after `CheckFailedFilterReturnsAfterRebuild(stage);` add `CheckFirstUseGap(stage);`.

- [ ] **Step 2: Run it to see it fail.** Build only the program and run the self-test:
  ```powershell
  . .\scripts\env.ps1
  & $CMake --build build\app --config RelWithDebInfo --target yavcu
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode selftest
  ```
  Expected: `[FAIL] the first use of a filter after a rebuild leaves no gap of more than 100 ms ...` with a longest time of several hundred ms in the line above it (plan 7 measured about 470 ms; any figure above 100 ms confirms it). Paste both lines into the report. **If the line passes on today's code (100 ms or less): stop and report; do not go on with this task** (the evidence the task rests on does not hold, and the controller decides).

- [ ] **Step 3: The helper.** `src/output/compile_ahead.h` (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace yavcu {

// Compiles shaders ahead of their first use, on a worker thread of its own (plan 8), so that no present waits for a
// compiler. A job is work that compiles shader text (D3DCompile) and makes objects with a Direct3D 11 device's creation
// calls, which may be made from any thread; a job never touches a device context. Jobs run one after the other, in the
// order they were queued, so two jobs never write the same object at once. The thread starts with the first job.
class CompileAhead {
public:
	CompileAhead() = default;
	~CompileAhead(); // drops the waiting jobs, waits for the running one, ends the thread
	CompileAhead(const CompileAhead &) = delete;
	CompileAhead &operator=(const CompileAhead &) = delete;

	// Queues `job` under `key`, unless a job with that key is waiting or running. Returns at once.
	void submit(int key, std::function<void()> job);
	// A job with this key is waiting or running.
	bool busy(int key) const;
	// Drops the waiting jobs and waits for the running one: an owner calls it before it releases what its jobs write.
	void cancelAndWait();
	// Waits until no job is waiting or running, at most timeout_ms; true when that is so.
	bool waitIdle(uint32_t timeout_ms);

private:
	void run();

	mutable std::mutex mutex_;
	std::condition_variable work_; // a job was queued, or the thread must end
	std::condition_variable idle_; // a job ended
	std::deque<std::pair<int, std::function<void()>>> queue_;
	bool running_job_ = false;
	int running_key_ = 0;
	bool stop_ = false;
	std::thread thread_;
};

} // namespace yavcu
```

  `src/output/compile_ahead.cpp` (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/compile_ahead.h"
#include <chrono>

namespace yavcu {

CompileAhead::~CompileAhead()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		queue_.clear();
		stop_ = true;
	}
	work_.notify_all();
	if (thread_.joinable())
		thread_.join();
}

void CompileAhead::submit(int key, std::function<void()> job)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (stop_ || (running_job_ && running_key_ == key))
		return;
	for (const auto &waiting : queue_)
		if (waiting.first == key)
			return;
	queue_.emplace_back(key, std::move(job));
	if (!thread_.joinable())
		thread_ = std::thread(&CompileAhead::run, this);
	work_.notify_one();
}

bool CompileAhead::busy(int key) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (running_job_ && running_key_ == key)
		return true;
	for (const auto &waiting : queue_)
		if (waiting.first == key)
			return true;
	return false;
}

void CompileAhead::cancelAndWait()
{
	std::unique_lock<std::mutex> lock(mutex_);
	queue_.clear();
	idle_.wait(lock, [this] { return !running_job_; });
}

bool CompileAhead::waitIdle(uint32_t timeout_ms)
{
	std::unique_lock<std::mutex> lock(mutex_);
	return idle_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [this] { return queue_.empty() && !running_job_; });
}

void CompileAhead::run()
{
	std::unique_lock<std::mutex> lock(mutex_);
	for (;;) {
		work_.wait(lock, [this] { return stop_ || !queue_.empty(); });
		if (stop_)
			return;
		std::pair<int, std::function<void()>> job = std::move(queue_.front());
		queue_.pop_front();
		running_job_ = true;
		running_key_ = job.first;
		lock.unlock();
		job.second();
		lock.lock();
		running_job_ = false;
		idle_.notify_all();
	}
}

} // namespace yavcu
```

  Add `output/compile_ahead.h output/compile_ahead.cpp` to `yavcu_output` in `src/CMakeLists.txt` after `output/shader_compile.h output/shader_compile.cpp`.

- [ ] **Step 4: The chain's declaration.** Replace the whole content of `src/output/scaling_chain.h` (the members and functions of plan 7 are unchanged unless named here):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "core/scaling.h"
#include "output/compile_ahead.h"

namespace yavcu {

// Draws the captured frame into a render target as a ScalingPlan says (core/scaling.h), on the presenter's device
// and immediate context. A filter's shaders are built ahead on the chain's worker thread (CompileAhead, plan 8): when the
// presenter asks (prepareAhead: the filter was chosen, the output was built again), never inside a draw; Bilinear's (the
// presenter's shader before plan 7) at init. The textures between passes are kept and made again when a size changes. The
// graphics card's time of each draw is measured with timestamp queries and read back a few presents later, never waited
// for, and only while the timing is switched on (setTiming). Every call is made on one thread (the output thread, or the
// self-test's bench thread); the worker only compiles and makes objects with the device, one filter at a time, and a
// filter's objects are read only after its bit in built_ is set (see plan 8, Task 2). The definitions are in
// scaling_chain.cpp and, per group of filters, scaling_amd.cpp, scaling_nis_sgsr.cpp, scaling_anime4k.cpp and scaling_xbr.cpp.
class ScalingChain {
public:
	ScalingChain() = default;
	~ScalingChain() { release(); }
	ScalingChain(const ScalingChain &) = delete;
	ScalingChain &operator=(const ScalingChain &) = delete;

	// Builds what every plan needs: the bilinear shader, the samplers, the constant buffers, the vertex shader of
	// the other passes. False, with *error, when the bilinear path cannot be built (the presenter's init fails then).
	// Forgets which filters failed before. Bilinear is Ready afterwards.
	bool init(ID3D11Device *device, ID3D11DeviceContext *context, std::string *error);
	// Waits for the worker, then releases everything.
	void release();

	enum class State { Ready, Pending, Failed };
	// Starts building `filter` on the worker thread unless it is built, has failed or is being built; returns at once.
	// Does nothing before init().
	void prepareAhead(ScalingFilter filter);
	// Whether `filter` can be drawn now; never compiles. Pending: being built ahead, or not asked for yet (call
	// prepareAhead). Failed: the first such answer for a filter sets *error to why; later ones leave it untouched, until init().
	State stateOf(ScalingFilter filter, std::string *error);
	// The synchronous form, for the self-test's bench: builds `filter` if needed and waits for the worker (at most 60 s).
	// True when it can be drawn; the first false for a filter sets *error, later calls return false without a text, until init().
	bool prepare(ScalingFilter filter, std::string *error);
	// Draws `frame` (the whole captured texture, frame_size) as `plan` says into `target`, which the caller has
	// cleared to black; plan.used must be Ready. False, with *error, when a texture of the plan cannot be made: nothing
	// has been drawn then, and the filter counts as failed.
	bool draw(ID3D11ShaderResourceView *frame, Size frame_size, const ScalingPlan &plan, ID3D11RenderTargetView *target,
		  std::string *error);
	// The newest graphics-card time of a draw that has not been taken yet: its filter and its time in ms. False when
	// no new one has come back.
	bool takeGpuTime(ScalingFilter *filter, double *ms);
	// Checks: `filter` (an int value of ScalingFilter; -1 none) fails whenever it is built, with the text "The check made
	// this filter fail to build.", through the normal failure path, until this is called with -1 (the choice survives
	// init()). With -1 a filter that has already failed stays failed: only init() lets it be built again.
	void failForCheck(int filter);
	// True when the device was removed or reset (GetDeviceRemovedReason fails): a draw that failed then failed because of
	// the device, not the filter, and the present's own failure leads to the rebuild.
	bool deviceRemoved() const { return device_ && FAILED(device_->GetDeviceRemovedReason()); }
	// Whether the draws are timed (off after init and release). Off, no timestamp query is begun, ended or polled and
	// takeGpuTime has nothing; the queries are made the first time it is turned on (after init), so nothing is
	// allocated for timing until someone reads the time. Turning it on forgets draws still waiting for their result.
	void setTiming(bool on);

private:
	// A texture between passes and its views.
	struct Texture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
		Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
		Size size;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	};
	// What one pass reads and writes.
	struct PassIo {
		ID3D11ShaderResourceView *input = nullptr; // the frame for the first pass, else the previous pass's texture
		ID3D11Resource *input_resource = nullptr;  // the same as a resource (CopySource copies from it)
		Size input_size;                           // the whole input texture's size
		ID3D11RenderTargetView *output = nullptr;  // the pass's texture, or the target for the last pass
		ID3D11Resource *output_resource = nullptr; // the pass's texture; null for the last pass
		Rect viewport;                             // where the pass draws: `visible` for the last pass, else the whole texture
	};
	// One set of timestamp queries; a slot is used again once its result has been read.
	struct Timing {
		Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
		Microsoft::WRL::ComPtr<ID3D11Query> begin;
		Microsoft::WRL::ComPtr<ID3D11Query> end;
		ScalingFilter filter = ScalingFilter::Bilinear;
		uint64_t serial = 0;
		bool pending = false;
	};

	// The worker's job for one filter: compiles and makes its shaders and tables. True when it can be drawn.
	bool build(ScalingFilter filter, std::string *error);
	bool ensureTexture(Texture *texture, Size size, DXGI_FORMAT format, bool unordered, std::string *error);
	bool makePixelShader(const std::string &source, const char *what, const char *entry, const D3D_SHADER_MACRO *defines,
			     ID3DInclude *include, Microsoft::WRL::ComPtr<ID3D11PixelShader> *shader, std::string *error);
	bool makeComputeShader(const std::string &source, const char *what, const char *entry, const D3D_SHADER_MACRO *defines,
			       ID3DInclude *include, Microsoft::WRL::ComPtr<ID3D11ComputeShader> *shader, std::string *error);
	// The Pass constant buffer (b0) for `pass` drawn at `viewport`, with the two pass parameters.
	void setPassConstants(const ScalingPass &pass, const Rect &viewport, float param0, float param1);
	// A filter's own constants (b1), at most 64 bytes.
	void setFilterConstants(const void *data, size_t bytes);
	// One full-viewport triangle with pass_vs_ and `shader`, the inputs at t0.., both constant buffers and both samplers.
	void drawPass(ID3D11PixelShader *shader, ID3D11ShaderResourceView *const *inputs, UINT input_count,
		      ID3D11RenderTargetView *output, const Rect &viewport);
	void unbind(UINT inputs); // clears the shader resources and the render target the last pass bound
	bool runPass(const ScalingPlan &plan, const ScalingPass &pass, const PassIo &io, std::string *error);
	void drawBilinear(const ScalingPass &pass, const PassIo &io);
	void createTimingQueries(); // optional: a slot whose queries cannot be made is never used
	Timing *beginTiming(ScalingFilter filter);
	void endTiming(Timing *timing);
	void pollTiming();

	// Built here (scaling_chain.cpp).
	bool buildOwn(Microsoft::WRL::ComPtr<ID3D11PixelShader> *shader, const char *entry, const char *what, std::string *error);
	bool buildLanczos(std::string *error); // Task 3
	// Built in scaling_amd.cpp (Task 5): Bilinear + CAS, and FSR 1's EASU and RCAS.
	bool buildCas(std::string *error);
	bool buildFsr(std::string *error);
	bool runCas(const ScalingPass &pass, const PassIo &io, float sharpness);
	bool runFsrEasu(const ScalingPass &pass, const PassIo &io);
	bool runFsrRcas(const ScalingPass &pass, const PassIo &io, float stops);
	// Built in scaling_nis_sgsr.cpp (Task 6).
	bool buildNis(std::string *error);
	bool buildSgsr(std::string *error);
	bool runNis(const ScalingPass &pass, const PassIo &io, float sharpness, std::string *error);
	bool runSgsr(const ScalingPass &pass, const PassIo &io, float edge_sharpness);
	// Built in scaling_anime4k.cpp (Task 7) and scaling_xbr.cpp (Task 8).
	bool buildAnime4K(std::string *error);
	bool runAnime4K(const ScalingPass &pass, const PassIo &io, std::string *error);
	bool buildXbr(std::string *error);
	bool runXbr(const ScalingPass &pass, const PassIo &io);

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	// The bilinear path: the presenter's shader before plan 7, unchanged, with its 32-byte constant buffer.
	Microsoft::WRL::ComPtr<ID3D11VertexShader> bilinear_vs_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> bilinear_ps_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> crop_buffer_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp_; // also the bilinear path's sampler
	Microsoft::WRL::ComPtr<ID3D11SamplerState> point_clamp_;
	// Every other pass: the shared vertex shader and the two constant buffers (b0 Pass, b1 the filter's own).
	Microsoft::WRL::ComPtr<ID3D11VertexShader> pass_vs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> pass_buffer_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> filter_buffer_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> nearest_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> sharp_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> lanczos_h_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> lanczos_v_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> cas_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> easu_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> rcas_ps_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> nis_cs_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> nis_coef_scale_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> nis_coef_usm_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> nis_buffer_; // NISConfig, 256 bytes
	uint32_t nis_block_w_ = 32;
	uint32_t nis_block_h_ = 24;
	Texture nis_output_; // the scaler's result (an unordered access texture), copied into the output
	Microsoft::WRL::ComPtr<ID3D11PixelShader> sgsr_ps_;
	std::array<Microsoft::WRL::ComPtr<ID3D11PixelShader>, 9> anime4k_ps_;
	std::array<Texture, 8> anime4k_textures_; // conv2d_tf, conv2d_1_tf .. conv2d_6_tf, conv2d_last_tf
	Microsoft::WRL::ComPtr<ID3D11PixelShader> xbr_ps_;
	std::vector<Texture> textures_; // one per pass output except the last
	// Compile ahead (plan 8): the worker, and what it has done. built_ and failed_ hold ScalingBit of each filter; a job
	// writes its filter's text into fail_text_ before it sets the filter's bit in failed_. reported_ (calling thread only):
	// the failures stateOf has passed on.
	CompileAhead ahead_;
	std::atomic<uint32_t> built_{0};
	std::atomic<uint32_t> failed_{0};
	std::array<std::string, kScalingFilterCount> fail_text_;
	uint32_t reported_ = 0;
	std::atomic<int> fail_for_check_{-1};
	bool timing_on_ = false;
	bool timing_queries_made_ = false; // createTimingQueries ran since init
	std::array<Timing, 4> timing_;
	std::size_t timing_next_ = 0;
	uint64_t timing_serial_ = 0;     // the serial of the newest draw that was timed
	uint64_t time_serial_ = 0;       // the serial of the newest time read back
	uint64_t taken_serial_ = 0;      // the serial of the last time takeGpuTime returned
	ScalingFilter time_filter_ = ScalingFilter::Bilinear;
	double time_ms_ = 0.0;
};

} // namespace yavcu
```

- [ ] **Step 5: The chain's definitions.** In `src/output/scaling_chain.cpp`:
  - At the end of `init()`, directly before its final `return true;`: `built_ = ScalingBit(ScalingFilter::Bilinear); // drawn from the start, the fallback of every other filter`.
  - At the start of `release()`, before `textures_.clear();`: `ahead_.cancelAndWait(); // no job may write what is released below`. Replace its line `built_ = failed_ = 0;` with:
    ```cpp
    	built_ = 0;
    	failed_ = 0;
    	reported_ = 0;
    	for (std::string &text : fail_text_)
    		text.clear();
    ```
  - Replace the whole function `prepare` with these four functions:

```cpp
void ScalingChain::prepareAhead(ScalingFilter filter)
{
	const uint32_t bit = ScalingBit(filter);
	if (!device_ || (built_ & bit) || (failed_ & bit) || ahead_.busy((int)filter))
		return;
	ahead_.submit((int)filter, [this, filter] {
		const uint32_t own = ScalingBit(filter);
		std::string text;
		if (build(filter, &text)) {
			built_ |= own;
		} else {
			fail_text_[(size_t)filter] = text; // before the bit: the reader takes the text only after seeing the bit
			failed_ |= own;
		}
	});
}

ScalingChain::State ScalingChain::stateOf(ScalingFilter filter, std::string *error)
{
	const uint32_t bit = ScalingBit(filter);
	if (failed_ & bit) {
		if (!(reported_ & bit)) {
			reported_ |= bit;
			if (error)
				*error = fail_text_[(size_t)filter];
		}
		return State::Failed;
	}
	return (built_ & bit) ? State::Ready : State::Pending;
}

bool ScalingChain::prepare(ScalingFilter filter, std::string *error)
{
	prepareAhead(filter);
	ahead_.waitIdle(60'000);
	return stateOf(filter, error) == State::Ready;
}

bool ScalingChain::build(ScalingFilter filter, std::string *error)
{
	if ((int)filter == fail_for_check_) {
		if (error)
			*error = "The check made this filter fail to build.";
		return false;
	}
	std::string text;
	bool ok = true;
	switch (filter) {
	case ScalingFilter::Bilinear:
		break;
	case ScalingFilter::Nearest:
	case ScalingFilter::Integer:
		ok = buildOwn(&nearest_ps_, "ps_nearest", "Could not compile the Nearest shader", &text);
		break;
	case ScalingFilter::SharpBilinear:
		ok = buildOwn(&sharp_ps_, "ps_sharp", "Could not compile the Sharp Bilinear shader", &text);
		break;
	case ScalingFilter::Lanczos:
		ok = buildLanczos(&text);
		break;
	case ScalingFilter::BilinearCas:
		ok = buildCas(&text);
		break;
	case ScalingFilter::Fsr1:
		ok = buildFsr(&text);
		break;
	case ScalingFilter::Nis:
		// The scaler's result is copied into the output pixel for pixel by the Nearest shader.
		ok = buildOwn(&nearest_ps_, "ps_nearest", "Could not compile the Nearest shader", &text) && buildNis(&text);
		break;
	case ScalingFilter::Sgsr:
		ok = buildSgsr(&text);
		break;
	case ScalingFilter::Anime4K:
		ok = buildLanczos(&text) && buildAnime4K(&text);
		break;
	case ScalingFilter::Xbr:
		ok = buildLanczos(&text) && buildXbr(&text);
		break;
	}
	if (!ok && error)
		*error = text;
	return ok;
}
```

  - `failForCheck` stays as it is (its `built_ &= ~ScalingBit(...)` is now an atomic `fetch_and`; the next `prepareAhead` of that filter goes through `build()` and fails).
  - `draw()`'s two lines `failed_ |= ScalingBit(plan.used);` stay as they are (now atomic).

- [ ] **Step 6: The presenter.** `src/output/presenter.h`, in `IPresenter` after `takeScalingFailure`:

```cpp
	// Compile ahead (plan 8), output thread: the scaling filter chosen now. The presenter starts building its shaders (and
	// Lanczos's, for a filter that only enlarges) on a worker thread and returns at once; until they are ready the presents
	// draw Bilinear. Called when a filter is chosen and after every build of the output. The default does nothing.
	virtual void prepareScaling(ScalingFilter chosen) { (void)chosen; }
```

  `src/output/d3d11_presenter.h`, after `bool takeScalingFailure(ScalingFilter *filter, std::string *text) override;`: `void prepareScaling(ScalingFilter chosen) override;`

  `src/output/d3d11_presenter.cpp`, after `takeScalingFailure`:

```cpp
void D3D11Presenter::prepareScaling(ScalingFilter chosen)
{
	// The chosen filter, and Lanczos, which stands in for a filter that only enlarges while the picture is drawn smaller
	// than the capture (Anime4K and xBR use it for their last step too).
	chain_.prepareAhead(chosen);
	if (!FilterInfo(chosen).can_shrink)
		chain_.prepareAhead(ScalingFilter::Lanczos);
}
```

  In `present()`, replace the block

```cpp
		std::string failure;
		if (!chain_.prepare(plan.used, &failure)) {
			// The filter cannot be built: Bilinear is drawn, the setting is kept, the stage logs the reason once (not when the
			// device was removed or reset: the rebuild that follows builds the filter again).
			if (!chain_.deviceRemoved())
				noteScalingFailure(plan.used, failure);
			plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, BilinearInstead(params.scaling));
		}
```

  with

```cpp
		std::string failure;
		switch (chain_.stateOf(plan.used, &failure)) {
		case ScalingChain::State::Ready:
			break;
		case ScalingChain::State::Pending:
			// Its shaders are being compiled ahead (or a fallback's Lanczos was not asked for yet): Bilinear meanwhile. The
			// present never waits for a compiler.
			chain_.prepareAhead(plan.used);
			plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, BilinearInstead(params.scaling));
			break;
		case ScalingChain::State::Failed:
			// The filter cannot be built: Bilinear is drawn, the setting is kept, the stage logs the reason once (not when the
			// device was removed or reset: the rebuild that follows builds the filter again).
			if (!chain_.deviceRemoved())
				noteScalingFailure(plan.used, failure);
			plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, BilinearInstead(params.scaling));
			break;
		}
```

- [ ] **Step 7: The output stage.** `src/output/output_stage.h`, private, after `uint32_t opened_generation_ = 0; // output thread`:

```cpp
	int prepared_scaling_ = -1; // output thread: the filter last passed to IPresenter::prepareScaling; -1 after a build of the output
```

  `src/output/output_stage.cpp`: in `start()`, after `opened_generation_ = 0;`: `prepared_scaling_ = -1; // the new presenter compiles the chosen filter ahead`. In `run()`, in the successful rebuild branch after `opened_generation_ = 0; // the new device opens the ring again`: `prepared_scaling_ = -1; // the new device compiles the chosen filter again`. After the frame generation request block (the `if (request != fg_applied_request_ && !needs_rebuild) { ... }` block), before `// Take the newest frame; ...`:

```cpp
		// Compile ahead (plan 8): the chosen scaling filter's shaders are built on the chain's worker thread when the filter
		// is chosen and after every build of the output, so that no present waits for a compiler.
		if (!needs_rebuild) {
			ScalingFilter chosen = ScalingFilter::Bilinear;
			{
				std::lock_guard<std::mutex> lock(scaling_mutex_);
				chosen = scaling_.filter;
			}
			if ((int)chosen != prepared_scaling_) {
				presenter_->prepareScaling(chosen);
				prepared_scaling_ = (int)chosen;
			}
		}
```

- [ ] **Step 8: The self-test's presenter wrapper and the count of a filter's presents.** In `src/app/selftest.cpp`, `FlakyPresenter`, after `takeScalingFailure`: `void prepareScaling(ScalingFilter filter) override { inner_->prepareScaling(filter); }`.

  In `src/app/selftest_scaling.cpp`, add in the anonymous namespace before `CheckOnStage`:

```cpp
// Waits until the output's filter in use is `filter`, at most timeout_ms; the milliseconds it took, or -1.
int WaitForFilter(OutputStage &stage, ScalingFilter filter, int timeout_ms)
{
	for (int waited = 0; waited <= timeout_ms; waited += 20) {
		if (stage.stats().scaling_filter == filter)
			return waited;
		PumpFor(20);
	}
	return -1;
}
```

  and change the start of `CheckOnStage` from

```cpp
	ScalingChoice choice = Choice(filter);
	choice.sharpness = std::max(0, FilterInfo(filter).default_sharpness);
	const uint64_t presented_before = stage.stats().presented;
	stage.setScaling(choice);
	stage.resize((uint32_t)area.w, (uint32_t)area.h);
	PumpFor(500);
```

  to

```cpp
	ScalingChoice choice = Choice(filter);
	choice.sharpness = std::max(0, FilterInfo(filter).default_sharpness);
	const ScalingPlan plan = PlanScaling(Size{kPatternW, kPatternH}, Crop{}, area, true, choice);
	stage.setScaling(choice);
	stage.resize((uint32_t)area.w, (uint32_t)area.h);
	// The filter's shaders are compiled ahead (plan 8): until they are ready the presents draw Bilinear, and those are not
	// presents of this filter. Its presents are counted from the moment it is in use.
	const int ready_ms = WaitForFilter(stage, plan.used, 5000);
	{
		char ready[160];
		std::snprintf(ready, sizeof(ready), "output %s at %dx%d: in use %d ms after it was chosen (-1: not within 5 s)",
			      FilterInfo(filter).name, area.w, area.h, ready_ms);
		Line(ready);
	}
	const uint64_t presented_before = stage.stats().presented;
	PumpFor(500);
```

  and delete the later line `const ScalingPlan plan = PlanScaling(Size{kPatternW, kPatternH}, Crop{}, area, true, choice);` in the same function (the plan is computed above). Every judged line of `CheckOnStage` stays as it is; only the moment from which "the window's presents" are counted moves to when the filter is in use (before this task no present happened while a filter compiled, so the window held only the filter's own presents; now the Bilinear presents during the compile would count against it).

- [ ] **Step 9: Build and run everything.** `.\build.bat`. Expected as in the Commands section; in the self-test report: `[PASS] the first use of a filter after a rebuild leaves no gap of more than 100 ms ...` with its longest time (paste the line), `[PASS] once its shaders were compiled ahead, NVIDIA Image Scaling is in use`, every `output <filter> at ...: in use N ms after it was chosen` line with N from 0 to a few hundred, and every older scaling line passing (the UI check's Scaling section included: its failure notice of Sharp Bilinear still comes once). **If the gap line still fails after the change** (for example because the graphics driver turns the compiled shader into the card's own code only at its first draw): stop and report the figure; do not work around it (no dummy draws, no warm-up passes).

- [ ] **Step 10: Commit.**

```powershell
git add -A
git commit -m @'
Compile ahead: scaling filters are compiled on a worker thread when chosen and after a rebuild, never inside a present

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

### Task 3: Generator: the motion field

**Files:**
- Create: `src/output/frame_generator.h`, `src/output/frame_generator.cpp`, `src/app/selftest_framegen.h`, `src/app/selftest_framegen.cpp`
- Modify: `src/app/selftest.cpp` (one call), `src/CMakeLists.txt` (add `output/frame_generator.h output/frame_generator.cpp` to `yavcu_output` after `output/scaling_amd.cpp ... output/scaling_xbr.cpp`; add `app/selftest_framegen.h app/selftest_framegen.cpp` to `yavcu` after `app/selftest_common.h app/selftest_scaling.h app/selftest_scaling.cpp`)

**Interfaces:**
- Consumes: `CompileAhead` (Task 2), `CompileShader` (`src/output/shader_compile.h`), `selftest::Line`, `Check`, `PumpFor` (`src/app/selftest_common.h`).
- Produces (Tasks 4 and 6 use exactly these names):
  - `struct GeneratorSetting` (static constants `kBlock`, `kLevels`, `kSearch`, `kLambda`, `kCutBlockSad`, `kCutTenths`, `kAgreeLevels`), `struct MotionVector { int x; int y; uint32_t sad; }`.
  - `class FrameGenerator`: `void start(ID3D11Device *, ID3D11DeviceContext *)`, `bool shadersReady() const`, `std::string error() const`, `bool resize(uint32_t width, uint32_t height, std::string *error)`, `bool ready() const`, `void release()`, `bool computeMotion(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key)`, `bool readMotion(std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h)`, `bool readCutFigures(uint32_t *poor, uint32_t *blocks)`.
  - `src/app/selftest_framegen.h`: `void CheckGeneratorBench();` (Task 4 adds checks to it).
  - The shaders' resource slots (fixed for Task 4): `t0` frame A (or the frame for `cs_luma`), `t1` frame B, `t2` A's brightness level, `t3` B's, `t4` the field read by `cs_refine` and `cs_smooth`, `t5` the smoothed field, `t6` the keys at t, `t7` the keys at 1, `t8` the cut figures; `u0` a brightness level, `u1` a field, `u2` keys, `u3` the cut figures, `u4` the made frame; `b0` `GenData` (64 bytes), `s0` linear clamp.

The motion field is A's: one vector per 8 by 8 block of A, where that block's content is in B. Its levels: the frame's brightness and three halvings (a 1920x1080 frame: 1920x1080, 960x540, 480x270, 240x135). At the smallest level every vector up to 8 of its pixels each way is tried (up to 64 pixels of the frame); at each larger level the doubled vectors of the block's parent and of the parent's four neighbours and zero are tried, then the best one moved by one pixel each way; so the setting finds motion up to about 71 pixels per pair of frames at the frame's size. A vector's cost is its sum of brightness differences plus 4 per pixel it lies away from the predicted vector (the doubled vector of the block's parent at the smaller level; zero at the smallest level): among equal matches the one nearest the prediction wins, so the flat inside of a moving object keeps the motion its edges show at the smaller levels (a plain length cost would give it zero, as zero matches a flat area perfectly), and a flat area where nothing moves stays still. Then each block takes the vector median of its 3 by 3 neighbourhood, its sum of differences is measured again, and the blocks whose mean difference is above 20 levels are counted for Task 4's scene-cut rule.

- [ ] **Step 1: Write the bench (the failing self-test lines).** `src/app/selftest_framegen.h` (complete; Tasks 5 and 6 add declarations):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// The program's own frame generator on still test frames, on a Direct3D 11 device of its own (plan 8): the motion field of
// a moving bar, of a panning patterned background and of a still box on it, and the generator's time at 1920x1080 (and,
// from Task 4, the frames at t, a scene cut and the same bar through AMD's generator).
void CheckGeneratorBench();

} // namespace yavcu
```

  `src/app/selftest_framegen.cpp` (complete for this task):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_framegen.h"
#include <windows.h>
#include <d3d11.h>
#include <d3d10.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/adaptive.h"
#include "output/frame_generator.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {
namespace {

using namespace selftest;

constexpr uint32_t kW = 1920;
constexpr uint32_t kH = 1080;
// The bar: the test pattern's colours, a white bar 64 pixels wide over rows 500 to 899, at x 603 in A and 627 in B (24
// pixels per pair, not on a block edge).
constexpr int kBarX = 603;
constexpr int kBarW = 64;
constexpr int kBarTop = 500;
constexpr int kBarBottom = 900;
constexpr int kBarStep = 24;
constexpr uint32_t kBarRow = 700; // a row through the bar
// The pan: a patterned background that moves 24 pixels right and 12 down per pair. Its frames are parts of one larger
// canvas: the frame at shift (sx, sy) starts at (32 - sx, 16 - sy) of it.
constexpr int kPanX = 24;
constexpr int kPanY = 12;
constexpr uint32_t kCanvasW = kW + 64;
constexpr uint32_t kCanvasH = kH + 32;
// The still box on the pan: 240 by 160 pixels at (840, 460), a pattern of its own, in the same place in A and B.
constexpr int kBoxX = 840;
constexpr int kBoxY = 460;
constexpr int kBoxW = 240;
constexpr int kBoxH = 160;

uint32_t Hash(int x, int y, uint32_t seed)
{
	uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return h ^ (h >> 16);
}

// Value noise: random values at whole positions, joined smoothly; 0 to 1.
double ValueNoise(double x, double y, uint32_t seed)
{
	const double fx = std::floor(x);
	const double fy = std::floor(y);
	const int xi = (int)fx;
	const int yi = (int)fy;
	double u = x - fx;
	double v = y - fy;
	u = u * u * (3.0 - 2.0 * u);
	v = v * v * (3.0 - 2.0 * v);
	auto at = [&](int dx, int dy) { return (double)(Hash(xi + dx, yi + dy, seed) & 0xffffu) / 65535.0; };
	const double top = at(0, 0) + (at(1, 0) - at(0, 0)) * u;
	const double bottom = at(0, 1) + (at(1, 1) - at(0, 1)) * u;
	return top + (bottom - top) * v;
}

// A pattern with detail at 64, 16 and 4 pixels, so that every level of the generator's pyramid has something to match; 0 to 1.
double Pattern(double x, double y, uint32_t seed)
{
	return 0.5 * ValueNoise(x / 64.0, y / 64.0, seed) + 0.3 * ValueNoise(x / 16.0, y / 16.0, seed + 1) +
	       0.2 * ValueNoise(x / 4.0, y / 4.0, seed + 2);
}

// A picture of the pattern, w x h, 8-bit B, G, R, A; each colour from its own seeds, base to base + range.
std::vector<uint8_t> PatternCanvas(uint32_t w, uint32_t h, uint32_t seed, double base, double range)
{
	std::vector<uint8_t> out((size_t)w * h * 4);
	for (uint32_t y = 0; y < h; ++y)
		for (uint32_t x = 0; x < w; ++x) {
			uint8_t *p = &out[((size_t)y * w + x) * 4];
			for (uint32_t c = 0; c < 3; ++c)
				p[c] = (uint8_t)std::lround(base + range * Pattern((double)x, (double)y, seed + 10u * c));
			p[3] = 255;
		}
	return out;
}

// The kW x kH part of a canvas kCanvasW pixels wide whose top left corner is (x0, y0).
std::vector<uint8_t> Crop(const std::vector<uint8_t> &canvas, uint32_t x0, uint32_t y0)
{
	std::vector<uint8_t> out((size_t)kW * kH * 4);
	for (uint32_t y = 0; y < kH; ++y)
		std::memcpy(&out[(size_t)y * kW * 4], &canvas[((size_t)(y + y0) * kCanvasW + x0) * 4], (size_t)kW * 4);
	return out;
}

// The pan's frame at the shift (sx, sy) from A.
std::vector<uint8_t> PanFrame(const std::vector<uint8_t> &canvas, int sx, int sy)
{
	return Crop(canvas, (uint32_t)(32 - sx), (uint32_t)(16 - sy));
}

// The still box drawn over a frame.
void PutBox(std::vector<uint8_t> *frame, const std::vector<uint8_t> &box)
{
	for (int y = 0; y < kBoxH; ++y)
		std::memcpy(&(*frame)[((size_t)(kBoxY + y) * kW + kBoxX) * 4], &box[(size_t)y * kBoxW * 4], (size_t)kBoxW * 4);
}

// The bar's frame with the bar at x.
std::vector<uint8_t> BarFrame(int x)
{
	std::vector<uint8_t> out((size_t)kW * kH * 4);
	for (uint32_t y = 0; y < kH; ++y)
		for (uint32_t px = 0; px < kW; ++px) {
			const bool white = (int)y >= kBarTop && (int)y < kBarBottom && (int)px >= x && (int)px < x + kBarW;
			uint8_t *p = &out[((size_t)y * kW + px) * 4];
			p[0] = white ? 255 : 64;
			p[1] = white ? 255 : 128;
			p[2] = white ? 255 : 192;
			p[3] = 255;
		}
	return out;
}

struct BenchFrame {
	ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> srv;
};

// The bench: a device of its own (multithread protected, so AMD's generator can work on it in Task 4), the generator on it
// started and sized for 1920x1080, and the graphics card's time of any work.
class GenBench {
public:
	bool init(std::string *error)
	{
		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
		if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
					     D3D11_SDK_VERSION, &device_, nullptr, &context_))) {
			*error = "D3D11CreateDevice failed";
			return false;
		}
		ComPtr<ID3D10Multithread> multithread;
		if (SUCCEEDED(device_.As(&multithread)))
			multithread->SetMultithreadProtected(TRUE);
		const ULONGLONG start = GetTickCount64();
		generator_.start(device_.Get(), context_.Get());
		while (!generator_.shadersReady() && generator_.error().empty() && GetTickCount64() - start < 10000)
			Sleep(5);
		compile_ms_ = GetTickCount64() - start;
		if (!generator_.shadersReady()) {
			*error = generator_.error().empty() ? std::string("the frame generator's shaders were not ready within 10 s")
							    : generator_.error();
			return false;
		}
		return generator_.resize(kW, kH, error);
	}

	// A still frame as a texture the generator (and AMD's generator) can read.
	bool upload(const std::vector<uint8_t> &bgra, BenchFrame *frame)
	{
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = kW;
		td.Height = kH;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; // as the presenter's frame generation inputs
		const D3D11_SUBRESOURCE_DATA data = {bgra.data(), kW * 4, 0};
		return SUCCEEDED(device_->CreateTexture2D(&td, &data, &frame->texture)) &&
		       SUCCEEDED(device_->CreateShaderResourceView(frame->texture.Get(), nullptr, &frame->srv));
	}

	// The graphics card's time of `work` in ms (timestamp queries around it, waited for); -1 when it could not be measured.
	double timed(const std::function<void()> &work)
	{
		D3D11_QUERY_DESC qd = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
		ComPtr<ID3D11Query> disjoint, begin, end;
		device_->CreateQuery(&qd, &disjoint);
		qd.Query = D3D11_QUERY_TIMESTAMP;
		device_->CreateQuery(&qd, &begin);
		device_->CreateQuery(&qd, &end);
		if (!disjoint || !begin || !end)
			return -1.0;
		context_->Begin(disjoint.Get());
		context_->End(begin.Get());
		work();
		context_->End(end.Get());
		context_->End(disjoint.Get());
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj = {};
		UINT64 t0 = 0, t1 = 0;
		for (int i = 0; i < 2000 && context_->GetData(disjoint.Get(), &dj, sizeof(dj), 0) == S_FALSE; ++i)
			Sleep(1);
		for (int i = 0; i < 2000 && context_->GetData(begin.Get(), &t0, sizeof(t0), 0) == S_FALSE; ++i)
			Sleep(1);
		for (int i = 0; i < 2000 && context_->GetData(end.Get(), &t1, sizeof(t1), 0) == S_FALSE; ++i)
			Sleep(1);
		if (dj.Disjoint || dj.Frequency == 0 || t1 < t0)
			return -1.0;
		return (double)(t1 - t0) * 1000.0 / (double)dj.Frequency;
	}

	FrameGenerator &generator() { return generator_; }
	ID3D11Device *device() const { return device_.Get(); }
	ID3D11DeviceContext *context() const { return context_.Get(); }
	uint64_t compileMs() const { return compile_ms_; }

private:
	ComPtr<ID3D11Device> device_;
	ComPtr<ID3D11DeviceContext> context_;
	FrameGenerator generator_; // declared after the device: released before it
	uint64_t compile_ms_ = 0;
};

// The bench's pictures: the bar, the pan, the still box on the pan, and the B of a scene cut (a different, dark pattern).
struct Scenes {
	std::vector<uint8_t> pan_canvas;
	std::vector<uint8_t> box;
	BenchFrame bar_a, bar_b, pan_a, pan_b, box_a, box_b, cut_b;
};

bool MakeScenes(GenBench &bench, Scenes *s)
{
	s->pan_canvas = PatternCanvas(kCanvasW, kCanvasH, 1, 40.0, 175.0);
	s->box = PatternCanvas((uint32_t)kBoxW, (uint32_t)kBoxH, 77, 30.0, 200.0);
	std::vector<uint8_t> box_a = PanFrame(s->pan_canvas, 0, 0);
	std::vector<uint8_t> box_b = PanFrame(s->pan_canvas, kPanX, kPanY);
	PutBox(&box_a, s->box);
	PutBox(&box_b, s->box);
	const std::vector<uint8_t> dark = PatternCanvas(kCanvasW, kCanvasH, 101, 10.0, 50.0);
	return bench.upload(BarFrame(kBarX), &s->bar_a) && bench.upload(BarFrame(kBarX + kBarStep), &s->bar_b) &&
	       bench.upload(PanFrame(s->pan_canvas, 0, 0), &s->pan_a) &&
	       bench.upload(PanFrame(s->pan_canvas, kPanX, kPanY), &s->pan_b) && bench.upload(box_a, &s->box_a) &&
	       bench.upload(box_b, &s->box_b) && bench.upload(PanFrame(dark, 0, 0), &s->cut_b);
}

// The blocks of `field` (bw blocks a row) in [bx0, bx1) x [by0, by1), leaving out those in the rectangle `skip` (bx, by, bx
// end, by end; all 0: none): how many there are (*total) and how many have the vector (vx, vy); *other gets the first that has not.
size_t CountVector(const std::vector<MotionVector> &field, uint32_t bw, int bx0, int bx1, int by0, int by1, int vx, int vy,
		   const int skip[4], size_t *total, std::string *other)
{
	size_t matching = 0;
	*total = 0;
	other->clear();
	for (int by = by0; by < by1; ++by)
		for (int bx = bx0; bx < bx1; ++bx) {
			if (bx >= skip[0] && bx < skip[2] && by >= skip[1] && by < skip[3])
				continue;
			const MotionVector &v = field[(size_t)by * bw + (size_t)bx];
			++*total;
			if (v.x == vx && v.y == vy) {
				++matching;
			} else if (other->empty()) {
				char text[96];
				std::snprintf(text, sizeof(text), "; block (%d, %d) has (%d, %d)", bx, by, v.x, v.y);
				*other = text;
			}
		}
	return matching;
}

void CheckMotionField(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	const int no_skip[4] = {0, 0, 0, 0};
	std::vector<MotionVector> field;
	uint32_t bw = 0, bh = 0;
	size_t total = 0;
	std::string other;
	char line[400];

	// The bar: the blocks wholly inside A's bar (x 603 to 666, rows 500 to 899) move with it.
	const bool bar_read = gen.computeMotion(s.bar_a.srv.Get(), s.bar_b.srv.Get(), 0) && gen.readMotion(&field, &bw, &bh);
	const size_t bar_moved = bar_read ? CountVector(field, bw, 76, 83, 63, 112, kBarStep, 0, no_skip, &total, &other) : 0;
	std::snprintf(line, sizeof(line), "generator bench, motion of the bar (24 pixels right per pair): %zu of %zu blocks inside "
		      "the bar have (24, 0)%s; field %ux%u blocks", bar_moved, total, other.c_str(), bw, bh);
	Line(line);
	Check(bar_read && bw == 240 && bh == 135 && total == 7 * 49 && bar_moved == total,
	      "the motion field gives every block inside the moving bar the bar's vector, (24, 0)");

	// The pan: every block away from the frame's edges (where new content comes in) moves as the background does.
	const bool pan_read = gen.computeMotion(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0) && gen.readMotion(&field, &bw, &bh);
	const size_t pan_moved =
		pan_read ? CountVector(field, bw, 8, (int)bw - 8, 8, (int)bh - 8, kPanX, kPanY, no_skip, &total, &other) : 0;
	std::snprintf(line, sizeof(line), "generator bench, motion of the pan (24 right, 12 down per pair): %zu of %zu blocks "
		      "away from the edges have (24, 12)%s", pan_moved, total, other.c_str());
	Line(line);
	Check(pan_read && total > 0 && pan_moved == total, "the motion field gives the panning background its vector, (24, 12), in every block away from the edges");
	uint32_t poor = 0, blocks = 0;
	const bool cut_read = pan_read && gen.readCutFigures(&poor, &blocks);
	std::snprintf(line, sizeof(line), "generator bench, the pan's blocks that match badly (a mean above 20 levels): %u of %u", poor, blocks);
	Line(line);
	Check(cut_read && blocks == 240u * 135u && poor * 10u < blocks, "fewer than a tenth of the pan's blocks match badly (no scene cut)");

	// The still box on the pan: the blocks inside the box (one block in from its edges, where the 3 by 3 smoothing reaches the
	// pan) stay; the background two blocks or more away from the box moves.
	const bool box_read = gen.computeMotion(s.box_a.srv.Get(), s.box_b.srv.Get(), 0) && gen.readMotion(&field, &bw, &bh);
	const size_t box_still = box_read ? CountVector(field, bw, 106, 134, 59, 76, 0, 0, no_skip, &total, &other) : 0;
	std::snprintf(line, sizeof(line), "generator bench, motion of the still box on the pan: %zu of %zu blocks inside the box "
		      "have (0, 0)%s", box_still, total, other.c_str());
	Line(line);
	Check(box_read && total == 28 * 17 && box_still == total, "the motion field gives the still box zero motion");
	const int around_box[4] = {103, 56, 137, 79};
	const size_t box_pan = box_read ? CountVector(field, bw, 8, (int)bw - 8, 8, (int)bh - 8, kPanX, kPanY, around_box, &total, &other) : 0;
	std::snprintf(line, sizeof(line), "generator bench, the background around the still box: %zu of %zu blocks have (24, 12)%s",
		      box_pan, total, other.c_str());
	Line(line);
	Check(box_read && total > 0 && box_pan == total, "beside the still box the background keeps its own vector, (24, 12)");

	// The time of one motion field at 1920x1080 (the pan: every block has texture).
	const double ms = bench.timed([&] { gen.computeMotion(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0); });
	std::snprintf(line, sizeof(line), "generator bench, one motion field of a 1920x1080 pair: %.3f ms on the graphics card "
		      "(the limit is 3 ms)", ms);
	Line(line);
	Check(ms >= 0.0 && ms <= 3.0, "the motion field of a 1920x1080 pair takes at most 3 ms of graphics-card time");
}

} // namespace

void CheckGeneratorBench()
{
	Line("frame generator: still test frames at 1920x1080 on a device of its own");
	GenBench bench;
	std::string error;
	const bool ready = bench.init(&error);
	if (!ready)
		Line("frame generator bench: " + error);
	Check(ready, "the frame generator's shaders are compiled ahead and its textures made for 1920x1080");
	if (!ready)
		return;
	char line[160];
	std::snprintf(line, sizeof(line), "frame generator bench: the shaders were compiled ahead in %llu ms",
		      (unsigned long long)bench.compileMs());
	Line(line);
	Scenes scenes;
	const bool made = MakeScenes(bench, &scenes);
	Check(made, "the generator bench's pictures are made");
	if (!made)
		return;
	CheckMotionField(bench, scenes);
}

} // namespace yavcu
```

  In `src/app/selftest.cpp` add `#include "app/selftest_framegen.h"` after `#include "app/selftest_common.h"`, and after `CheckScaling(stage);`:

```cpp
	// The program's own frame generator on still frames, on a device of its own (selftest_framegen.cpp).
	CheckGeneratorBench();
```

  Add both new files to `src/CMakeLists.txt` as listed above.

- [ ] **Step 2: Run the build to see it fail.** `& $CMake --build build\app --config RelWithDebInfo --target yavcu` (after `. .\scripts\env.ps1`). Expected: `fatal error C1083: Cannot open include file: 'output/frame_generator.h'`.

- [ ] **Step 3: The generator's declaration** `src/output/frame_generator.h` (complete for this task; Task 4 adds the frame at t):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#include "output/compile_ahead.h"

namespace yavcu {

// The one fixed setting of the program's own frame generator (plan 8; not a user setting). Starting values, kept as long
// as the self-test's bench passes with them (HANDOFF.md, "The program's own frame generator"); changing one is the
// controller's decision, never an implementer's.
struct GeneratorSetting {
	static constexpr int kBlock = 8;                  // a block is 8 by 8 pixels at every level (the design)
	static constexpr int kLevels = 4;                 // the brightness pyramid: the frame and three halvings
	static constexpr int kSearch = 8;                 // the full search at the smallest level: up to 8 of its pixels each way
	static constexpr float kLambda = 4.0f;            // the cost of one pixel away from the predicted vector, in units of a block's sum of differences
	static constexpr uint32_t kCutBlockSad = 20 * 64; // a block matches badly above a mean of 20 levels of 255 per pixel
	static constexpr uint32_t kCutTenths = 7;         // a scene cut: more than 7 tenths of the blocks match badly
	static constexpr float kAgreeLevels = 24.0f;      // two samples agree when red, green and blue differ by at most 24 in sum
};

// One vector of the motion field: where the 8 by 8 block of A is in B (pixels of the frame), and the sum of the brightness
// differences of that match (0 to 16320).
struct MotionVector {
	int x = 0;
	int y = 0;
	uint32_t sad = 0;
};

// The program's own frame generator (plan 8), written for this program. From two real frames A and B (8-bit BGRA textures
// of the captured size on the presenter's device) it computes one motion field per pair: hierarchical block matching on
// the brightness, then a smoothing pass (and, from Task 4, the picture at any moment t between them). Compute shaders,
// shader model 5, compiled on a worker thread of its own (CompileAhead) when the generator starts, never inside a present.
// Every other call is made on the thread that owns the device context (the output thread, or the self-test's bench).
class FrameGenerator {
public:
	FrameGenerator() = default;
	~FrameGenerator() { release(); }
	FrameGenerator(const FrameGenerator &) = delete;
	FrameGenerator &operator=(const FrameGenerator &) = delete;

	// Starts compiling the shaders for `device` on the worker thread and returns at once; nothing happens when they are
	// built or being built for this device. The worker makes only the device's creation calls.
	void start(ID3D11Device *device, ID3D11DeviceContext *context);
	bool shadersReady() const;
	// Why the shaders could not be built; empty while they are being built, and when they were.
	std::string error() const;
	// The textures for frames of width x height. False, with *error, when one cannot be made. After start().
	bool resize(uint32_t width, uint32_t height, std::string *error);
	// The shaders are built and the textures made.
	bool ready() const;
	// Waits for the worker and releases everything; the next start() builds again.
	void release();

	// The motion field of the pair (a, b), both frames of the resize() size. `pair_key` names the pair: the same non-zero
	// key as the last call reuses its field (one field per pair); 0 always computes. False when not ready.
	bool computeMotion(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key);
	// Checks: the last field (one vector per block of the frame, row by row) and its scene-cut figures (the blocks whose
	// mean brightness difference is above 20 levels, and all blocks). Both wait for the graphics card.
	bool readMotion(std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h);
	bool readCutFigures(uint32_t *poor, uint32_t *blocks);

private:
	struct Texture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
		Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
	};
	// What one dispatch reads (t0 to t8) and writes (u0 to u4).
	struct Bind {
		ID3D11ShaderResourceView *srv[9] = {};
		ID3D11UnorderedAccessView *uav[5] = {};
	};
	struct Extent {
		uint32_t w = 0;
		uint32_t h = 0;
	};
	struct Constants; // the shaders' GenData (frame_generator.cpp)

	void buildShaders(); // the worker thread's job
	bool makeTexture(Texture *texture, uint32_t width, uint32_t height, DXGI_FORMAT format, std::string *error);
	Constants levelConstants(int level) const;
	void dispatch(ID3D11ComputeShader *shader, const Constants &constants, const Bind &bind, uint32_t width, uint32_t height);

	static constexpr int kIdle = 0;
	static constexpr int kCompiling = 1;
	static constexpr int kBuilt = 2;
	static constexpr int kFailed = 3;
	std::atomic<int> state_{kIdle};
	std::string error_; // written by the worker before state_ becomes kFailed
	CompileAhead ahead_;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	// Made by the worker.
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> luma_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> down_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> search_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> refine_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> smooth_cs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> stats_; // 16 bytes, raw: blocks that match badly, all blocks
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> stats_srv_;
	Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> stats_uav_;
	// Made by resize().
	std::array<Texture, GeneratorSetting::kLevels> luma_a_;
	std::array<Texture, GeneratorSetting::kLevels> luma_b_;
	std::array<Texture, GeneratorSetting::kLevels> field_;
	Texture field_final_;
	std::array<Extent, GeneratorSetting::kLevels> sizes_{};
	std::array<Extent, GeneratorSetting::kLevels> blocks_{};
	uint32_t width_ = 0;
	uint32_t height_ = 0;
	uint64_t motion_key_ = 0;
};

} // namespace yavcu
```

- [ ] **Step 4: The generator** `src/output/frame_generator.cpp` (complete for this task):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The program's own frame generator (plan 8), written for this program: no third-party code.
#include "output/frame_generator.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "output/shader_compile.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// The resources and helpers every kernel shares.
const char kGeneratorPrelude[] = R"(
cbuffer GenData : register(b0) // "Pass" is a reserved word of HLSL; this buffer is named for the generator
{
	uint2 size;          // the level's size in pixels (down: the output level's)
	uint2 blocks;        // the level's block grid, 8 by 8 pixels a block
	uint2 coarse_blocks; // refine: the block grid of the next smaller level
	int search;          // search: the full search's range, in pixels of the level
	float lambda;        // the cost of one pixel away from the predicted vector, in units of a block's sum of differences
	float t;             // splat, warp: the moment between A (0) and B (1)
	uint cut_block_sad;  // smooth: a block matches badly above this sum of brightness differences
	float agree;         // warp: two samples agree when red, green and blue differ by at most this in sum (levels of 255)
	uint cut_tenths;     // warp: a scene cut when more than this many tenths of the blocks match badly
	uint2 full_size;     // down: the input level's size; warp: the frame's size
	uint2 full_blocks;   // splat, warp: the frame's block grid
};
Texture2D<float4> frame_a : register(t0);   // luma: the frame; warp: A
Texture2D<float4> frame_b : register(t1);   // warp: B
Texture2D<float> luma_a : register(t2);     // down: the larger level; search, refine, smooth: A's brightness
Texture2D<float> luma_b : register(t3);     // search, refine, smooth: B's brightness
Texture2D<int4> field_in : register(t4);    // refine: the smaller level's field; smooth: the frame-size field
Texture2D<int4> field_final : register(t5); // splat, warp: the smoothed field (xy: the vector, z: its sum of differences)
Texture2D<uint> keys_t : register(t6);      // warp: where A's blocks are at t (a block key per cell; none: kNoBlock)
Texture2D<uint> keys_b : register(t7);      // warp: where A's blocks are in B
ByteAddressBuffer stats_in : register(t8);  // warp: 0: blocks that match badly, 4: all blocks
RWTexture2D<float> luma_out : register(u0);
RWTexture2D<int4> field_out : register(u1);
RWTexture2D<uint> keys_out : register(u2);
RWByteAddressBuffer stats_out : register(u3);
RWTexture2D<unorm float4> color_out : register(u4);
SamplerState linear_clamp : register(s0);

static const uint kNoBlock = 0xffffffff;

// The sum of the absolute brightness differences between the 8 by 8 block at `origin` of A's level and the block at
// origin + v of B's level. Positions are clamped to the level (a block at the edge repeats its last column or row).
uint BlockSad(int2 origin, int2 v)
{
	int2 last = int2(size) - 1;
	float sum = 0.0;
	[unroll] for (int y = 0; y < 8; ++y) {
		[unroll] for (int x = 0; x < 8; ++x) {
			int2 p = min(origin + int2(x, y), last);
			int2 q = clamp(p + v, int2(0, 0), last);
			sum += abs(luma_a.Load(int3(p, 0)) - luma_b.Load(int3(q, 0)));
		}
	}
	return (uint)(sum + 0.5);
}

// A vector's cost: its sum of differences plus lambda for each pixel it lies away from the predicted vector (the doubled
// vector of the block's parent at the smaller level; zero at the smallest level). Among equal matches the one nearest the
// prediction wins: the flat inside of a moving object keeps the motion its edges show at the smaller levels, and a flat area
// where nothing moves stays still.
float Cost(uint sad, int2 v, int2 predicted)
{
	return (float)sad + lambda * (float)(abs(v.x - predicted.x) + abs(v.y - predicted.y));
}
)";

// The motion field: brightness, the pyramid, the search, the refinement and the smoothing.
const char kMotionKernels[] = R"(
// The brightness of a frame (0 to 255) at its full size.
[numthreads(8, 8, 1)]
void cs_luma(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= size.x || id.y >= size.y)
		return;
	float3 c = frame_a.Load(int3(id.xy, 0)).rgb;
	luma_out[id.xy] = dot(c, float3(0.299, 0.587, 0.114)) * 255.0;
}

// A level half the size of the one before it (full_size): the mean of each 2 by 2 square.
[numthreads(8, 8, 1)]
void cs_down(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= size.x || id.y >= size.y)
		return;
	int2 p = int2(id.xy) * 2;
	int2 last = int2(full_size) - 1;
	float s = luma_a.Load(int3(min(p, last), 0)) + luma_a.Load(int3(min(p + int2(1, 0), last), 0)) +
		  luma_a.Load(int3(min(p + int2(0, 1), last), 0)) + luma_a.Load(int3(min(p + int2(1, 1), last), 0));
	luma_out[id.xy] = s * 0.25;
}

// The smallest level: every vector up to `search` pixels each way is tried for each block (the prediction is zero).
[numthreads(8, 8, 1)]
void cs_search(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 origin = int2(id.xy) * 8;
	int2 best_v = int2(0, 0);
	uint best_sad = BlockSad(origin, best_v);
	float best_cost = Cost(best_sad, best_v, int2(0, 0));
	[loop] for (int dy = -search; dy <= search; ++dy) {
		[loop] for (int dx = -search; dx <= search; ++dx) {
			int2 v = int2(dx, dy);
			uint sad = BlockSad(origin, v);
			float cost = Cost(sad, v, int2(0, 0));
			if (cost < best_cost) {
				best_cost = cost;
				best_sad = sad;
				best_v = v;
			}
		}
	}
	field_out[id.xy] = int4(best_v, (int)best_sad, 0);
}

static const int2 kNeighbours[5] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};

// A larger level: the doubled vectors of the block's parent at the smaller level and of the parent's four neighbours, and
// zero, are tried; the best is then moved by one pixel in each direction where that is better. The parent's doubled vector
// is the prediction.
[numthreads(8, 8, 1)]
void cs_refine(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 origin = int2(id.xy) * 8;
	int2 parent = min(int2(id.xy) / 2, int2(coarse_blocks) - 1);
	int2 predicted = field_in.Load(int3(parent, 0)).xy * 2;
	int2 best_v = int2(0, 0);
	uint best_sad = BlockSad(origin, best_v);
	float best_cost = Cost(best_sad, best_v, predicted);
	[unroll] for (int i = 0; i < 5; ++i) {
		int2 c = clamp(parent + kNeighbours[i], int2(0, 0), int2(coarse_blocks) - 1);
		int2 v = field_in.Load(int3(c, 0)).xy * 2;
		uint sad = BlockSad(origin, v);
		float cost = Cost(sad, v, predicted);
		if (cost < best_cost) {
			best_cost = cost;
			best_sad = sad;
			best_v = v;
		}
	}
	int2 centre = best_v;
	[loop] for (int dy = -1; dy <= 1; ++dy) {
		[loop] for (int dx = -1; dx <= 1; ++dx) {
			if (dx == 0 && dy == 0)
				continue;
			int2 v = centre + int2(dx, dy);
			uint sad = BlockSad(origin, v);
			float cost = Cost(sad, v, predicted);
			if (cost < best_cost) {
				best_cost = cost;
				best_sad = sad;
				best_v = v;
			}
		}
	}
	field_out[id.xy] = int4(best_v, (int)best_sad, 0);
}

// The field at the frame's size, smoothed: each block takes the vector median of its 3 by 3 neighbourhood (the vector whose
// distances to the other eight add up to the least; its own on a tie), which removes stray vectors and keeps edges. The
// chosen vector's sum of differences is measured again for this block, and the blocks that match badly are counted for
// the scene-cut rule.
[numthreads(8, 8, 1)]
void cs_smooth(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 v[9];
	[unroll] for (int y = 0; y < 3; ++y) {
		[unroll] for (int x = 0; x < 3; ++x) {
			int2 c = clamp(int2(id.xy) + int2(x - 1, y - 1), int2(0, 0), int2(blocks) - 1);
			v[y * 3 + x] = field_in.Load(int3(c, 0)).xy;
		}
	}
	int best = 4;
	int best_sum = 0x7fffffff;
	[unroll] for (int i = 0; i < 9; ++i) {
		int sum = 0;
		[unroll] for (int j = 0; j < 9; ++j)
			sum += abs(v[i].x - v[j].x) + abs(v[i].y - v[j].y);
		if (sum < best_sum || (sum == best_sum && i == 4)) {
			best_sum = sum;
			best = i;
		}
	}
	int2 chosen = v[best];
	uint sad = BlockSad(int2(id.xy) * 8, chosen);
	field_out[id.xy] = int4(chosen, (int)sad, 0);
	uint ignored;
	stats_out.InterlockedAdd(0, sad > cut_block_sad ? 1u : 0u, ignored);
	stats_out.InterlockedAdd(4, 1u, ignored);
}
)";

// The text handed to the compiler: the prelude and every kernel.
std::string GeneratorSource()
{
	return std::string(kGeneratorPrelude) + kMotionKernels;
}

bool Fail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		std::snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

} // namespace

// The shaders' GenData, field for field.
struct FrameGenerator::Constants {
	uint32_t size[2];
	uint32_t blocks[2];
	uint32_t coarse_blocks[2];
	int32_t search;
	float lambda;
	float t;
	uint32_t cut_block_sad;
	float agree;
	uint32_t cut_tenths;
	uint32_t full_size[2];
	uint32_t full_blocks[2];
};

void FrameGenerator::start(ID3D11Device *device, ID3D11DeviceContext *context)
{
	if (device_.Get() == device && state_ != kIdle)
		return;
	release();
	device_ = device;
	context_ = context;
	state_ = kCompiling;
	ahead_.submit(0, [this] { buildShaders(); });
}

bool FrameGenerator::shadersReady() const
{
	return state_ == kBuilt;
}

std::string FrameGenerator::error() const
{
	return state_ == kFailed ? error_ : std::string();
}

bool FrameGenerator::ready() const
{
	return state_ == kBuilt && width_ > 0;
}

void FrameGenerator::buildShaders()
{
	const std::string source = GeneratorSource();
	struct Kernel {
		const char *entry;
		ComPtr<ID3D11ComputeShader> *shader;
	};
	const Kernel kernels[] = {{"cs_luma", &luma_cs_},
				  {"cs_down", &down_cs_},
				  {"cs_search", &search_cs_},
				  {"cs_refine", &refine_cs_},
				  {"cs_smooth", &smooth_cs_}};
	std::string text;
	for (const Kernel &k : kernels) {
		ComPtr<ID3DBlob> blob;
		const std::string what = std::string("Could not compile the frame generator's shader ") + k.entry;
		if (!CompileShader(source, k.entry, "cs_5_0", nullptr, nullptr, what.c_str(), &blob, &text)) {
			error_ = text;
			state_ = kFailed;
			return;
		}
		const HRESULT hr = device_->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
								k.shader->ReleaseAndGetAddressOf());
		if (FAILED(hr)) {
			Fail(&text, "Could not create the frame generator's shader", hr);
			error_ = text;
			state_ = kFailed;
			return;
		}
	}
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 64;
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	HRESULT hr = device_->CreateBuffer(&bd, nullptr, &constants_);
	D3D11_SAMPLER_DESC sd = {};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.MaxLOD = D3D11_FLOAT32_MAX;
	if (SUCCEEDED(hr))
		hr = device_->CreateSamplerState(&sd, &linear_clamp_);
	D3D11_BUFFER_DESC sb = {};
	sb.ByteWidth = 16;
	sb.Usage = D3D11_USAGE_DEFAULT;
	sb.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	sb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&sb, nullptr, &stats_);
	D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Format = DXGI_FORMAT_R32_TYPELESS;
	srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
	srv.BufferEx.FirstElement = 0;
	srv.BufferEx.NumElements = 4;
	srv.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(stats_.Get(), &srv, &stats_srv_);
	D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.Format = DXGI_FORMAT_R32_TYPELESS;
	uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uav.Buffer.FirstElement = 0;
	uav.Buffer.NumElements = 4;
	uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device_->CreateUnorderedAccessView(stats_.Get(), &uav, &stats_uav_);
	if (FAILED(hr)) {
		Fail(&text, "Could not create the frame generator's buffers", hr);
		error_ = text;
		state_ = kFailed;
		return;
	}
	state_ = kBuilt;
}

void FrameGenerator::release()
{
	ahead_.cancelAndWait(); // no job may write what is released below
	for (Texture &t : luma_a_)
		t = Texture{};
	for (Texture &t : luma_b_)
		t = Texture{};
	for (Texture &t : field_)
		t = Texture{};
	field_final_ = Texture{};
	stats_uav_.Reset();
	stats_srv_.Reset();
	stats_.Reset();
	linear_clamp_.Reset();
	constants_.Reset();
	smooth_cs_.Reset();
	refine_cs_.Reset();
	search_cs_.Reset();
	down_cs_.Reset();
	luma_cs_.Reset();
	context_.Reset();
	device_.Reset();
	error_.clear();
	state_ = kIdle;
	width_ = height_ = 0;
	motion_key_ = 0;
}

bool FrameGenerator::makeTexture(Texture *t, uint32_t width, uint32_t height, DXGI_FORMAT format, std::string *error)
{
	*t = Texture{};
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = std::max(width, 1u);
	td.Height = std::max(height, 1u);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = format;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	HRESULT hr = device_->CreateTexture2D(&td, nullptr, &t->texture);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(t->texture.Get(), nullptr, &t->srv);
	if (SUCCEEDED(hr))
		hr = device_->CreateUnorderedAccessView(t->texture.Get(), nullptr, &t->uav);
	if (FAILED(hr)) {
		*t = Texture{};
		return Fail(error, "Could not create a frame generator texture", hr);
	}
	return true;
}

bool FrameGenerator::resize(uint32_t width, uint32_t height, std::string *error)
{
	if (!device_ || !width || !height) {
		if (error)
			*error = "The frame generator has no device or no frame size.";
		return false;
	}
	if (width_ == width && height_ == height && field_final_.texture)
		return true;
	width_ = height_ = 0;
	motion_key_ = 0;
	uint32_t w = width, h = height;
	for (int k = 0; k < GeneratorSetting::kLevels; ++k) {
		sizes_[(size_t)k] = Extent{w, h};
		blocks_[(size_t)k] = Extent{(w + 7) / 8, (h + 7) / 8};
		if (!makeTexture(&luma_a_[(size_t)k], w, h, DXGI_FORMAT_R32_FLOAT, error) ||
		    !makeTexture(&luma_b_[(size_t)k], w, h, DXGI_FORMAT_R32_FLOAT, error) ||
		    !makeTexture(&field_[(size_t)k], blocks_[(size_t)k].w, blocks_[(size_t)k].h, DXGI_FORMAT_R32G32B32A32_SINT, error))
			return false;
		w = (w + 1) / 2;
		h = (h + 1) / 2;
	}
	if (!makeTexture(&field_final_, blocks_[0].w, blocks_[0].h, DXGI_FORMAT_R32G32B32A32_SINT, error))
		return false;
	width_ = width;
	height_ = height;
	return true;
}

FrameGenerator::Constants FrameGenerator::levelConstants(int level) const
{
	static_assert(sizeof(Constants) == 64, "the shaders' GenData is 64 bytes");
	Constants c = {};
	const size_t k = (size_t)level;
	c.size[0] = sizes_[k].w;
	c.size[1] = sizes_[k].h;
	c.blocks[0] = blocks_[k].w;
	c.blocks[1] = blocks_[k].h;
	if (level + 1 < GeneratorSetting::kLevels) {
		c.coarse_blocks[0] = blocks_[k + 1].w;
		c.coarse_blocks[1] = blocks_[k + 1].h;
	}
	c.search = GeneratorSetting::kSearch;
	c.lambda = GeneratorSetting::kLambda;
	c.t = 0.0f;
	c.cut_block_sad = GeneratorSetting::kCutBlockSad;
	c.agree = GeneratorSetting::kAgreeLevels;
	c.cut_tenths = GeneratorSetting::kCutTenths;
	c.full_size[0] = width_;
	c.full_size[1] = height_;
	c.full_blocks[0] = blocks_[0].w;
	c.full_blocks[1] = blocks_[0].h;
	return c;
}

void FrameGenerator::dispatch(ID3D11ComputeShader *shader, const Constants &constants, const Bind &bind, uint32_t width,
			      uint32_t height)
{
	D3D11_MAPPED_SUBRESOURCE mapped;
	// A failed Map on a dynamic buffer means the device is lost: the dispatch goes ahead with the old contents and the next
	// Present reports the failure.
	if (SUCCEEDED(context_->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		std::memcpy(mapped.pData, &constants, sizeof(constants));
		context_->Unmap(constants_.Get(), 0);
	}
	context_->CSSetShader(shader, nullptr, 0);
	context_->CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
	context_->CSSetSamplers(0, 1, linear_clamp_.GetAddressOf());
	context_->CSSetShaderResources(0, 9, bind.srv);
	context_->CSSetUnorderedAccessViews(0, 5, bind.uav, nullptr);
	context_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
	ID3D11ShaderResourceView *no_srv[9] = {};
	ID3D11UnorderedAccessView *no_uav[5] = {};
	context_->CSSetShaderResources(0, 9, no_srv);
	context_->CSSetUnorderedAccessViews(0, 5, no_uav, nullptr);
	context_->CSSetShader(nullptr, nullptr, 0);
}

bool FrameGenerator::computeMotion(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key)
{
	if (!ready() || !a || !b)
		return false;
	if (pair_key != 0 && pair_key == motion_key_)
		return true; // one field per pair
	// The brightness pyramids of A and B.
	ID3D11ShaderResourceView *frames[2] = {a, b};
	for (int f = 0; f < 2; ++f) {
		std::array<Texture, GeneratorSetting::kLevels> &luma = f == 0 ? luma_a_ : luma_b_;
		Bind bind;
		bind.srv[0] = frames[f];
		bind.uav[0] = luma[0].uav.Get();
		dispatch(luma_cs_.Get(), levelConstants(0), bind, sizes_[0].w, sizes_[0].h);
		for (int k = 1; k < GeneratorSetting::kLevels; ++k) {
			Constants c = levelConstants(k);
			c.full_size[0] = sizes_[(size_t)k - 1].w;
			c.full_size[1] = sizes_[(size_t)k - 1].h;
			Bind down;
			down.srv[2] = luma[(size_t)k - 1].srv.Get();
			down.uav[0] = luma[(size_t)k].uav.Get();
			dispatch(down_cs_.Get(), c, down, sizes_[(size_t)k].w, sizes_[(size_t)k].h);
		}
	}
	// The full search at the smallest level.
	const int top = GeneratorSetting::kLevels - 1;
	{
		Bind bind;
		bind.srv[2] = luma_a_[(size_t)top].srv.Get();
		bind.srv[3] = luma_b_[(size_t)top].srv.Get();
		bind.uav[1] = field_[(size_t)top].uav.Get();
		dispatch(search_cs_.Get(), levelConstants(top), bind, blocks_[(size_t)top].w, blocks_[(size_t)top].h);
	}
	// Refined at each larger level.
	for (int k = top - 1; k >= 0; --k) {
		Bind bind;
		bind.srv[2] = luma_a_[(size_t)k].srv.Get();
		bind.srv[3] = luma_b_[(size_t)k].srv.Get();
		bind.srv[4] = field_[(size_t)k + 1].srv.Get();
		bind.uav[1] = field_[(size_t)k].uav.Get();
		dispatch(refine_cs_.Get(), levelConstants(k), bind, blocks_[(size_t)k].w, blocks_[(size_t)k].h);
	}
	// Smoothed at the frame's size; the blocks that match badly are counted.
	const UINT zero[4] = {0, 0, 0, 0};
	context_->ClearUnorderedAccessViewUint(stats_uav_.Get(), zero);
	{
		Bind bind;
		bind.srv[2] = luma_a_[0].srv.Get();
		bind.srv[3] = luma_b_[0].srv.Get();
		bind.srv[4] = field_[0].srv.Get();
		bind.uav[1] = field_final_.uav.Get();
		bind.uav[3] = stats_uav_.Get();
		dispatch(smooth_cs_.Get(), levelConstants(0), bind, blocks_[0].w, blocks_[0].h);
	}
	motion_key_ = pair_key;
	return true;
}

bool FrameGenerator::readMotion(std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h)
{
	if (!ready())
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	field_final_.texture->GetDesc(&td);
	td.BindFlags = 0;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging)))
		return false;
	context_->CopyResource(staging.Get(), field_final_.texture.Get());
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	field->resize((size_t)td.Width * td.Height);
	for (UINT y = 0; y < td.Height; ++y) {
		const int32_t *row =
			reinterpret_cast<const int32_t *>(static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y);
		for (UINT x = 0; x < td.Width; ++x) {
			MotionVector &v = (*field)[(size_t)y * td.Width + x];
			v.x = row[(size_t)x * 4 + 0];
			v.y = row[(size_t)x * 4 + 1];
			v.sad = (uint32_t)row[(size_t)x * 4 + 2];
		}
	}
	context_->Unmap(staging.Get(), 0);
	*blocks_w = td.Width;
	*blocks_h = td.Height;
	return true;
}

bool FrameGenerator::readCutFigures(uint32_t *poor, uint32_t *blocks)
{
	if (!ready())
		return false;
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 16;
	bd.Usage = D3D11_USAGE_STAGING;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Buffer> staging;
	if (FAILED(device_->CreateBuffer(&bd, nullptr, &staging)))
		return false;
	context_->CopyResource(staging.Get(), stats_.Get());
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	const uint32_t *v = static_cast<const uint32_t *>(mapped.pData);
	*poor = v[0];
	*blocks = v[1];
	context_->Unmap(staging.Get(), 0);
	return true;
}

} // namespace yavcu
```

  Add `output/frame_generator.h output/frame_generator.cpp` to `yavcu_output` in `src/CMakeLists.txt`.

- [ ] **Step 5: Build and run the self-test.**
  ```powershell
  & $CMake --build build\app --config RelWithDebInfo --target yavcu
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode selftest
  ```
  Expected: no compiler warning; the report has `frame generator bench: the shaders were compiled ahead in N ms` and these lines passing: `the frame generator's shaders are compiled ahead ...`, `the motion field gives every block inside the moving bar the bar's vector, (24, 0)` (343 of 343), `... the panning background its vector, (24, 12) ...`, `fewer than a tenth of the pan's blocks match badly`, `the motion field gives the still box zero motion` (476 of 476), `beside the still box the background keeps its own vector`, `the motion field of a 1920x1080 pair takes at most 3 ms ...` with its time. Paste every `generator bench` line into the report.
  - **If a kernel does not compile with FXC (`cs_5_0`), or the shaders take more than 10 s to compile: stop and report the compiler's message and the time; do not rewrite the algorithm.** A plain coding mistake in the plan's text (a typo, a wrong slot) may be fixed; say what was fixed.
  - **If the time is above 3 ms, or a motion line fails with the setting as written: stop and report the printed figures; do not change `GeneratorSetting` or the kernels' design** (the controller decides; a limit is never loosened by an implementer).

- [ ] **Step 6: Full build.** `.\build.bat`. Expected as in the Commands section.

- [ ] **Step 7: Commit.**

```powershell
git add -A
git commit -m @'
The program's own frame generator: one motion field per pair (pyramid, block matching, smoothing), and its bench

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

### Task 4: Generator: frames at time t

**Files:**
- Modify: `src/output/frame_generator.h`, `src/output/frame_generator.cpp`, `src/app/selftest_framegen.cpp`

**Interfaces:**
- Consumes: Task 3's `FrameGenerator`, `GeneratorSetting`, the shader slots; `AmfFrc` (`src/output/amf_frc.h`); `RisingEdge`, `FallingEdge`, `kBarLevel` (Task 1).
- Produces (Task 6 uses exactly these): `bool FrameGenerator::makeFrame(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key, float t)`, `ID3D11ShaderResourceView *FrameGenerator::output() const`, `ID3D11Texture2D *FrameGenerator::outputTexture() const` (an `R8G8B8A8_UNORM` texture of the frame's size: a typed unordered-access store of `B8G8R8A8` is optional in Direct3D 11), `void FrameGenerator::setTiming(bool on)`, `bool FrameGenerator::takeGpuTime(double *ms)`.

How a frame at t is made. Once per pair, after the field: where A's blocks land in B (the field "splatted" at t = 1: each block's centre moves by its vector and the block claims the cell under it; of several blocks claiming one cell, the one whose match is best wins, because a block whose content is being covered matches badly). For each t: the same splat at t, then each output pixel tries the vectors of its cell at t and of the four cells beside it, and zero: a sample of A moved back by t of the vector and a sample of B moved forward by 1 - t of it. The vector whose two samples agree best wins (the cell's own on a tie). Samples that agree (red, green and blue within 24 levels in sum) are mixed by t. Where they do not, something appears or disappears: the sample that agrees with the motion found wins: A's when A's block at A's sample moves with the vector, B's when B's content at B's sample is newly visible (no block of A lands there) or moved there with the vector; otherwise the nearer frame's. On a scene cut (more than 7 tenths of the blocks matching worse than a mean of 20 levels) the frame at every t is A as it is, so that the cut appears at B's own moment and no ghost of either picture is drawn.

- [ ] **Step 1: Write the failing bench lines.** In `src/app/selftest_framegen.cpp`: add `#include "output/amf_frc.h"` after `#include "output/frame_generator.h"`. In the anonymous namespace, after `MakeScenes`, add:

```cpp
// A 4-byte texture read back row by row (no padding), in its own byte order.
bool ReadTexture(ID3D11Device *device, ID3D11DeviceContext *context, ID3D11Texture2D *texture, std::vector<uint8_t> *pixels,
		 uint32_t *width, uint32_t *height)
{
	if (!texture)
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	texture->GetDesc(&td);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.BindFlags = 0;
	td.MiscFlags = 0;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device->CreateTexture2D(&td, nullptr, &staging)))
		return false;
	context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture, 0, nullptr);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	const size_t row = (size_t)td.Width * 4;
	pixels->resize(row * td.Height);
	for (UINT y = 0; y < td.Height; ++y)
		std::memcpy(pixels->data() + row * y, static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y, row);
	context->Unmap(staging.Get(), 0);
	*width = td.Width;
	*height = td.Height;
	return true;
}

// The generator's last made frame as B, G, R, A (it is written as R, G, B, A).
bool ReadOutput(GenBench &bench, std::vector<uint8_t> *bgra)
{
	uint32_t w = 0, h = 0;
	if (!ReadTexture(bench.device(), bench.context(), bench.generator().outputTexture(), bgra, &w, &h) || w != kW || h != kH)
		return false;
	for (size_t i = 0; i < bgra->size(); i += 4)
		std::swap((*bgra)[i], (*bgra)[i + 2]);
	return true;
}

// The bar's two edges in row kBarRow of a kW-wide B, G, R, A picture (green rising and falling through kBarLevel).
void BarEdges(const std::vector<uint8_t> &bgra, double *left, double *right)
{
	const uint8_t *row = &bgra[(size_t)kBarRow * kW * 4];
	*left = RisingEdge(row, kW, 1, kBarLevel);
	*right = FallingEdge(row, kW, 1, kBarLevel, *left);
}

// Pixels of row kBarRow that are neither the background nor the bar (green 140 to 245), more than 2 pixels from both
// edges: a ghost or a smear. Printed, not judged.
int MixedPixels(const std::vector<uint8_t> &bgra, double left, double right)
{
	int mixed = 0;
	for (uint32_t x = 0; x < kW; ++x) {
		const int g = bgra[((size_t)kBarRow * kW + x) * 4 + 1];
		const double centre = (double)x + 0.5;
		if (g >= 140 && g <= 245 && std::fabs(centre - left) > 2.0 && std::fabs(centre - right) > 2.0)
			++mixed;
	}
	return mixed;
}

// The mean (over blue, green and red) and the largest absolute difference between two kW x kH pictures inside [x0, x1) x
// [y0, y1), leaving out the rectangle `skip` (x, y, x end, y end; all 0: none).
void Difference(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, int x0, int x1, int y0, int y1, const int skip[4],
		double *mean, int *largest)
{
	double sum = 0.0;
	size_t count = 0;
	*largest = 0;
	for (int y = y0; y < y1; ++y)
		for (int x = x0; x < x1; ++x) {
			if (x >= skip[0] && x < skip[2] && y >= skip[1] && y < skip[3])
				continue;
			const size_t i = ((size_t)y * kW + (size_t)x) * 4;
			for (int c = 0; c < 3; ++c) {
				const int d = std::abs((int)a[i + (size_t)c] - (int)b[i + (size_t)c]);
				sum += d;
				*largest = std::max(*largest, d);
			}
			++count;
		}
	*mean = count ? sum / (3.0 * (double)count) : 256.0;
}

// The frames at t of the design's checks: the bar at t = 1/3, 1/2 and 3/4 within 1 pixel, the pan as a whole, the still box
// in its place, a scene cut without a blend; then the time of a motion field and one frame at 1920x1080.
void CheckFramesAtT(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	const double moments[3] = {1.0 / 3.0, 0.5, 0.75};
	const int no_skip[4] = {0, 0, 0, 0};
	std::vector<uint8_t> out;
	char line[480];
	char what[200];
	// The bar. Its pair's motion field is computed once (key 1) and reused for the three moments.
	for (const double t : moments) {
		const bool made = gen.makeFrame(s.bar_a.srv.Get(), s.bar_b.srv.Get(), 1, (float)t) && ReadOutput(bench, &out);
		double left = -1.0, right = -1.0;
		if (made)
			BarEdges(out, &left, &right);
		const double want_left = kBarX + kBarStep * t;
		const double want_right = want_left + kBarW;
		std::snprintf(line, sizeof(line), "generator bench, the bar at t = %.3f: edges at %.2f and %.2f, its place %.2f and %.2f; "
			      "%d mixed pixels in the row away from the edges", t, left, right, want_left, want_right,
			      made ? MixedPixels(out, left, right) : -1);
		Line(line);
		std::snprintf(what, sizeof(what), "the moving bar is at its place at t = %.3f, within 1 pixel at both edges", t);
		Check(made && std::fabs(left - want_left) <= 1.0 && std::fabs(right - want_right) <= 1.0, what);
	}
	// The pan: the frame at t is the background moved by t of its motion (24 t right, 12 t down: whole pixels at these t).
	for (const double t : moments) {
		const int sx = (int)std::lround(kPanX * t);
		const int sy = (int)std::lround(kPanY * t);
		const bool made = gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 3, (float)t) && ReadOutput(bench, &out);
		double mean = 256.0;
		int largest = 256;
		if (made)
			Difference(out, PanFrame(s.pan_canvas, sx, sy), 64, (int)kW - 64, 64, (int)kH - 64, no_skip, &mean, &largest);
		std::snprintf(line, sizeof(line), "generator bench, the pan at t = %.3f against the background moved by (%d, %d), away "
			      "from the edges: mean difference %.3f, largest %d of 255", t, sx, sy, mean, largest);
		Line(line);
		std::snprintf(what, sizeof(what), "the panning background moves as a whole at t = %.3f (a mean difference of at most 1 "
			      "of 255 from the background moved by t)", t);
		Check(made && mean <= 1.0, what);
	}
	// The still box on the pan: inside the box (8 pixels in from its edges) the box as it is; the background 48 pixels or more
	// away from it moves as a whole.
	const int around_box[4] = {kBoxX - 48, kBoxY - 48, kBoxX + kBoxW + 48, kBoxY + kBoxH + 48};
	for (const double t : moments) {
		const int sx = (int)std::lround(kPanX * t);
		const int sy = (int)std::lround(kPanY * t);
		std::vector<uint8_t> reference = PanFrame(s.pan_canvas, sx, sy);
		PutBox(&reference, s.box);
		const bool made = gen.makeFrame(s.box_a.srv.Get(), s.box_b.srv.Get(), 4, (float)t) && ReadOutput(bench, &out);
		double box_mean = 256.0, pan_mean = 256.0;
		int box_largest = 256, pan_largest = 256;
		if (made) {
			Difference(out, reference, kBoxX + 8, kBoxX + kBoxW - 8, kBoxY + 8, kBoxY + kBoxH - 8, no_skip, &box_mean, &box_largest);
			Difference(out, reference, 64, (int)kW - 64, 64, (int)kH - 64, around_box, &pan_mean, &pan_largest);
		}
		std::snprintf(line, sizeof(line), "generator bench, the still box at t = %.3f: inside it mean %.3f, largest %d of 255; "
			      "the background around it mean %.3f, largest %d", t, box_mean, box_largest, pan_mean, pan_largest);
		Line(line);
		std::snprintf(what, sizeof(what), "the still box stays where it is at t = %.3f (inside it every pixel within 2 of 255)", t);
		Check(made && box_largest <= 2, what);
		std::snprintf(what, sizeof(what), "around the still box the background moves as a whole at t = %.3f (mean at most 1)", t);
		Check(made && pan_mean <= 1.0, what);
	}
	// A scene cut: B is another, dark picture. The frame at t = 0.5 is A as it is.
	const bool cut_made = gen.makeFrame(s.pan_a.srv.Get(), s.cut_b.srv.Get(), 2, 0.5f) && ReadOutput(bench, &out);
	uint32_t poor = 0, blocks = 0;
	const bool cut_read = cut_made && gen.readCutFigures(&poor, &blocks);
	const std::vector<uint8_t> a = PanFrame(s.pan_canvas, 0, 0);
	size_t differing = 0;
	if (cut_made)
		for (size_t i = 0; i < a.size(); i += 4)
			differing += (out[i] != a[i] || out[i + 1] != a[i + 1] || out[i + 2] != a[i + 2]) ? 1 : 0;
	std::snprintf(line, sizeof(line), "generator bench, a scene cut: %u of %u blocks match badly; the frame at t = 0.5 differs "
		      "from A in %zu pixels", poor, blocks, differing);
	Line(line);
	Check(cut_read && poor * 10u > blocks * 7u && differing == 0,
	      "a scene cut gives no blended frame: the frame at t = 0.5 is A as it is");
	// The time of a motion field and one frame at 1920x1080 (the pan: every block has texture).
	const double ms = bench.timed([&] { gen.makeFrame(s.pan_a.srv.Get(), s.pan_b.srv.Get(), 0, 0.5f); });
	std::snprintf(line, sizeof(line), "generator bench, a motion field and one frame of a 1920x1080 pair: %.3f ms on the graphics "
		      "card (the limit is 4 ms)", ms);
	Line(line);
	Check(ms >= 0.0 && ms <= 4.0, "a motion field and one frame of a 1920x1080 pair take at most 4 ms of graphics-card time");
}

// The same bar through AMD's generator (AmfFrc, as Always x2 uses it) at t = 0.5: both position errors printed side by side,
// not judged (the design).
void CompareWithAmd(GenBench &bench, const Scenes &s)
{
	FrameGenerator &gen = bench.generator();
	std::vector<uint8_t> ours;
	double our_left = -1.0, our_right = -1.0;
	if (gen.makeFrame(s.bar_a.srv.Get(), s.bar_b.srv.Get(), 1, 0.5f) && ReadOutput(bench, &ours))
		BarEdges(ours, &our_left, &our_right);
	const double want_left = kBarX + kBarStep * 0.5;
	const double want_right = want_left + kBarW;
	char line[520];
	AmfFrc frc;
	std::string error;
	if (!frc.init(bench.device(), kW, kH, &error)) {
		std::snprintf(line, sizeof(line), "generator bench, the bar at t = 0.5 (its place %.2f to %.2f): the program's generator "
			      "%.2f to %.2f (errors %+.2f and %+.2f pixels); AMD's generator did not start, so it is not compared: %s",
			      want_left, want_right, our_left, our_right, our_left - want_left, our_right - want_right, error.c_str());
		Line(line);
		return;
	}
	ID3D11Texture2D *between = nullptr;
	bool ok = frc.process(s.bar_a.texture.Get(), 0, 333333, &between, &error);
	between = nullptr;
	ok = ok && frc.process(s.bar_b.texture.Get(), 333333, 333333, &between, &error);
	double amd_left = -1.0, amd_right = -1.0;
	std::vector<uint8_t> amd;
	uint32_t w = 0, h = 0;
	if (ok && between && ReadTexture(bench.device(), bench.context(), between, &amd, &w, &h) && w == kW && h == kH)
		BarEdges(amd, &amd_left, &amd_right);
	frc.shutdown();
	std::snprintf(line, sizeof(line), "generator bench, the bar at t = 0.5 (its place %.2f to %.2f): the program's generator "
		      "%.2f to %.2f (errors %+.2f and %+.2f pixels), AMD's generator %.2f to %.2f (errors %+.2f and %+.2f pixels)%s%s",
		      want_left, want_right, our_left, our_right, our_left - want_left, our_right - want_right, amd_left, amd_right,
		      amd_left - want_left, amd_right - want_right, ok ? "" : "; AMD's generator failed: ", ok ? "" : error.c_str());
	Line(line);
}
```

  At the end of `CheckGeneratorBench`, after `CheckMotionField(bench, scenes);`:

```cpp
	CheckFramesAtT(bench, scenes);
	CompareWithAmd(bench, scenes);
	Line("generator bench, the fixed setting (printed): blocks of 8 by 8 pixels, 4 levels, a full search of 8 pixels each way at "
	     "the smallest level (motion up to about 71 pixels per pair at the frame's size), 4 per pixel away from the predicted "
	     "vector, a scene cut when more than 7 tenths of the blocks match worse than a mean of 20 levels, two samples agreeing "
	     "within 24 levels");
```

  Build the program (`& $CMake --build build\app --config RelWithDebInfo --target yavcu`). Expected: `'makeFrame': is not a member of 'yavcu::FrameGenerator'` (and `outputTexture`).

- [ ] **Step 2: The declaration.** In `src/output/frame_generator.h`: replace the comment block above `class FrameGenerator` so that its second sentence reads "From two real frames A and B (8-bit BGRA textures of the captured size on the presenter's device) it computes one motion field per pair (hierarchical block matching on the brightness, then a smoothing pass) and, from it, the picture at any moment t between them." In the public part after `readCutFigures`:

```cpp
	// The picture at t (0 to 1) between a and b into output(): the pair's motion field first when pair_key is new (or 0),
	// then the frame. On a scene cut the picture is a as it is. False when not ready.
	bool makeFrame(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key, float t);
	// The last made frame: an R8G8B8A8 texture of the frame's size (the views read it as red, green, blue).
	ID3D11ShaderResourceView *output() const { return output_.srv.Get(); }
	ID3D11Texture2D *outputTexture() const { return output_.texture.Get(); }
	// The graphics-card time of each makeFrame (its motion field included when it made one), off by default, like the
	// scaling chain's timing: off, no timestamp query is begun, ended or polled, and the queries are made the first time it is
	// on. takeGpuTime: the newest time not taken yet, in ms; false when none came back. The switch survives release().
	void setTiming(bool on);
	bool takeGpuTime(double *ms);
```

  In the private part, after `struct Constants; ...`:

```cpp
	struct Timing {
		Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
		Microsoft::WRL::ComPtr<ID3D11Query> begin;
		Microsoft::WRL::ComPtr<ID3D11Query> end;
		uint64_t serial = 0;
		bool pending = false;
	};
	// Where A's blocks are at t, into `keys`: one block key per cell (kNoBlock where none lands).
	void splatInto(const Texture &keys, float t);
	Timing *beginTiming();
	void endTiming(Timing *timing);
	void pollTiming();
```

  after `Microsoft::WRL::ComPtr<ID3D11ComputeShader> smooth_cs_;`:

```cpp
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> splat_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> warp_cs_;
```

  and after `Texture field_final_;`:

```cpp
	Texture keys_t_;  // R32_UINT, a cell per block: A's blocks at the frame's t
	Texture keys_b_;  // the same at t = 1 (where A's blocks are in B), once per pair
	Texture output_;  // R8G8B8A8_UNORM, the frame's size
	bool timing_on_ = false;
	bool timing_made_ = false; // the queries were made since the last release()
	std::array<Timing, 4> timing_;
	std::size_t timing_next_ = 0;
	uint64_t timing_serial_ = 0;
	uint64_t time_serial_ = 0;
	uint64_t taken_serial_ = 0;
	double time_ms_ = 0.0;
```

- [ ] **Step 3: The kernels and the code.** In `src/output/frame_generator.cpp`, after `kMotionKernels`, add:

```cpp
// The frame at t: the splat and the warp.
const char kFrameKernels[] = R"(
// A block key's vector: the smoothed field's vector of the block the key names, and its sum of differences; false for an
// empty cell.
bool KeyVector(uint key, out int2 v, out uint sad)
{
	v = int2(0, 0);
	sad = 0;
	if (key == kNoBlock)
		return false;
	uint index = key & 0xfffffu;
	int2 block = int2(index % full_blocks.x, index / full_blocks.x);
	int4 f = field_final.Load(int3(block, 0));
	v = f.xy;
	sad = (uint)f.z;
	return true;
}

// Where A's blocks are at the moment t (t = 1: where they are in B): each block's centre moves by t of its vector and the
// block claims the cell under it. Of the blocks that claim one cell, the one whose match is best wins (the content that is
// still there in B; a block whose content is being covered matches badly). A key is the block's sum of differences (a
// quarter of it, at most 4095) above its index (20 bits), so the smallest key is the best match.
[numthreads(8, 8, 1)]
void cs_splat(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_final.Load(int3(id.xy, 0));
	float2 centre = float2(id.xy) * 8.0 + 4.0 + t * float2(f.xy);
	int2 cell = int2(floor(centre / 8.0));
	if (cell.x < 0 || cell.y < 0 || cell.x >= (int)full_blocks.x || cell.y >= (int)full_blocks.y)
		return;
	uint key = (min((uint)f.z >> 2, 4095u) << 20) | ((id.y * full_blocks.x + id.x) & 0xfffffu);
	uint ignored;
	InterlockedMin(keys_out[uint2(cell)], key, ignored);
}

// A sample of a frame at a position in pixels (pixel k's centre at k + 0.5): bilinear, clamped at the edges.
float3 SampleAt(Texture2D<float4> tex, float2 p)
{
	return tex.SampleLevel(linear_clamp, p / float2(full_size), 0).rgb;
}

// A's motion at a position of A: the smoothed vector of the block under it.
int2 FieldAt(float2 p)
{
	int2 b = clamp(int2(floor(p / 8.0)), int2(0, 0), int2(full_blocks) - 1);
	return field_final.Load(int3(b, 0)).xy;
}

bool Fits(int2 a, int2 b)
{
	return abs(a.x - b.x) + abs(a.y - b.y) <= 2;
}

// B's side at a position of B: newly visible there (no block of A lands on it), or moved there with v.
bool FitsInB(float2 p, int2 v)
{
	int2 c = clamp(int2(floor(p / 8.0)), int2(0, 0), int2(full_blocks) - 1);
	int2 w;
	uint sad;
	if (!KeyVector(keys_b.Load(int3(c, 0)), w, sad))
		return true;
	return Fits(w, v);
}

static const int2 kCells[5] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};

// The picture at t. On a scene cut, A as it is. Otherwise each pixel tries the vectors of its cell at t and of the four
// cells beside it, and zero: a sample of A moved back by t of the vector and a sample of B moved forward by 1 - t of it. The
// vector whose two samples agree best wins (the first on a tie: the cell's own). Samples that agree are mixed by t. Where
// they do not (something appears or disappears), the sample that agrees with the motion found wins: A's if A's block there
// moves with the vector, B's if B's content there is newly visible or moved there with it; otherwise the nearer frame's.
[numthreads(8, 8, 1)]
void cs_warp(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_size.x || id.y >= full_size.y)
		return;
	uint poor = stats_in.Load(0);
	uint all = max(stats_in.Load(4), 1u);
	if (poor * 10u > all * cut_tenths) {
		color_out[id.xy] = float4(frame_a.Load(int3(id.xy, 0)).rgb, 1.0);
		return;
	}
	float2 centre = float2(id.xy) + 0.5;
	int2 cell = int2(id.xy) / 8;
	float best_error = 1e30;
	int2 best_v = int2(0, 0);
	float3 best_a = float3(0.0, 0.0, 0.0);
	float3 best_b = float3(0.0, 0.0, 0.0);
	[unroll] for (int i = 0; i < 6; ++i) {
		int2 v = int2(0, 0);
		uint sad = 0;
		bool have = true;
		if (i < 5) {
			int2 c = clamp(cell + kCells[i], int2(0, 0), int2(full_blocks) - 1);
			have = KeyVector(keys_t.Load(int3(c, 0)), v, sad);
		}
		if (have) {
			float3 a = SampleAt(frame_a, centre - t * float2(v));
			float3 b = SampleAt(frame_b, centre + (1.0 - t) * float2(v));
			float3 d = abs(a - b);
			float e = d.r + d.g + d.b;
			if (e < best_error) {
				best_error = e;
				best_v = v;
				best_a = a;
				best_b = b;
			}
		}
	}
	float3 colour;
	if (best_error * 255.0 <= agree) {
		colour = lerp(best_a, best_b, t);
	} else {
		bool a_fits = Fits(FieldAt(centre - t * float2(best_v)), best_v);
		bool b_fits = FitsInB(centre + (1.0 - t) * float2(best_v), best_v);
		if (a_fits && !b_fits)
			colour = best_a;
		else if (b_fits && !a_fits)
			colour = best_b;
		else
			colour = t < 0.5 ? best_a : best_b;
	}
	color_out[id.xy] = float4(colour, 1.0);
}
)";
```

  `GeneratorSource()` becomes `return std::string(kGeneratorPrelude) + kMotionKernels + kFrameKernels;`. In `buildShaders`, the kernel list becomes:

```cpp
	const Kernel kernels[] = {{"cs_luma", &luma_cs_},     {"cs_down", &down_cs_},   {"cs_search", &search_cs_},
				  {"cs_refine", &refine_cs_}, {"cs_smooth", &smooth_cs_}, {"cs_splat", &splat_cs_},
				  {"cs_warp", &warp_cs_}};
```

  In `release()`, after `field_final_ = Texture{};`:

```cpp
	keys_t_ = Texture{};
	keys_b_ = Texture{};
	output_ = Texture{};
	for (Timing &t : timing_)
		t = Timing{};
	timing_made_ = false; // timing_on_ stays: a switch, not an object
	timing_next_ = 0;
	timing_serial_ = time_serial_ = taken_serial_ = 0;
	warp_cs_.Reset();
	splat_cs_.Reset();
```

  In `resize()`, before `width_ = width;`:

```cpp
	if (!makeTexture(&keys_t_, blocks_[0].w, blocks_[0].h, DXGI_FORMAT_R32_UINT, error) ||
	    !makeTexture(&keys_b_, blocks_[0].w, blocks_[0].h, DXGI_FORMAT_R32_UINT, error) ||
	    !makeTexture(&output_, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, error))
		return false;
```

  In `computeMotion()`, before `motion_key_ = pair_key;`:

```cpp
	// Where A's blocks are in B (the field at t = 1), for the frames' choice where samples disagree.
	splatInto(keys_b_, 1.0f);
```

  At the end of the file (inside the namespace):

```cpp
void FrameGenerator::splatInto(const Texture &keys, float t)
{
	const UINT none[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
	context_->ClearUnorderedAccessViewUint(keys.uav.Get(), none);
	Constants c = levelConstants(0);
	c.t = t;
	Bind bind;
	bind.srv[5] = field_final_.srv.Get();
	bind.uav[2] = keys.uav.Get();
	dispatch(splat_cs_.Get(), c, bind, blocks_[0].w, blocks_[0].h);
}

bool FrameGenerator::makeFrame(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key, float t)
{
	if (!ready() || !a || !b)
		return false;
	Timing *timing = beginTiming();
	const bool ok = computeMotion(a, b, pair_key);
	if (ok) {
		splatInto(keys_t_, t);
		Constants c = levelConstants(0);
		c.t = t;
		Bind bind;
		bind.srv[0] = a;
		bind.srv[1] = b;
		bind.srv[5] = field_final_.srv.Get();
		bind.srv[6] = keys_t_.srv.Get();
		bind.srv[7] = keys_b_.srv.Get();
		bind.srv[8] = stats_srv_.Get();
		bind.uav[4] = output_.uav.Get();
		dispatch(warp_cs_.Get(), c, bind, width_, height_);
	}
	endTiming(timing);
	return ok;
}

void FrameGenerator::setTiming(bool on)
{
	if (on == timing_on_)
		return;
	timing_on_ = on;
	for (Timing &t : timing_)
		t.pending = false; // what was measured before the switch belongs to older frames
}

FrameGenerator::Timing *FrameGenerator::beginTiming()
{
	if (!timing_on_ || !device_)
		return nullptr;
	if (!timing_made_) {
		// Optional: a slot whose queries cannot be made is never used.
		timing_made_ = true;
		for (Timing &t : timing_) {
			D3D11_QUERY_DESC qd = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
			ComPtr<ID3D11Query> disjoint, begin, end;
			if (FAILED(device_->CreateQuery(&qd, &disjoint)))
				continue;
			qd.Query = D3D11_QUERY_TIMESTAMP;
			if (FAILED(device_->CreateQuery(&qd, &begin)) || FAILED(device_->CreateQuery(&qd, &end)))
				continue;
			t.disjoint = disjoint;
			t.begin = begin;
			t.end = end;
		}
	}
	pollTiming();
	Timing &t = timing_[timing_next_ % timing_.size()];
	if (!t.disjoint || t.pending)
		return nullptr; // its result has not come back yet: this frame is not timed
	++timing_next_;
	t.serial = ++timing_serial_;
	context_->Begin(t.disjoint.Get());
	context_->End(t.begin.Get());
	return &t;
}

void FrameGenerator::endTiming(Timing *t)
{
	if (!t)
		return;
	context_->End(t->end.Get());
	context_->End(t->disjoint.Get());
	t->pending = true;
}

void FrameGenerator::pollTiming()
{
	for (Timing &t : timing_) {
		if (!t.pending)
			continue;
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
		UINT64 begin = 0, end = 0;
		if (context_->GetData(t.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
		    context_->GetData(t.begin.Get(), &begin, sizeof(begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
		    context_->GetData(t.end.Get(), &end, sizeof(end), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
			continue;
		t.pending = false;
		if (disjoint.Disjoint || disjoint.Frequency == 0 || end < begin || t.serial <= time_serial_)
			continue;
		time_serial_ = t.serial;
		time_ms_ = (double)(end - begin) * 1000.0 / (double)disjoint.Frequency;
	}
}

bool FrameGenerator::takeGpuTime(double *ms)
{
	if (!timing_on_ || !context_)
		return false;
	pollTiming();
	if (time_serial_ <= taken_serial_)
		return false;
	taken_serial_ = time_serial_;
	*ms = time_ms_;
	return true;
}
```

- [ ] **Step 4: Build and run the self-test.**
  ```powershell
  & $CMake --build build\app --config RelWithDebInfo --target yavcu
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode selftest
  ```
  Expected: no compiler warning; Task 3's lines still pass; new lines passing: the bar at t = 0.333, 0.500 and 0.750 within 1 pixel at both edges (places 611 to 675, 615 to 679, 621 to 685); the pan as a whole at the three moments (mean at most 1); the still box (largest at most 2) and the background around it at the three moments; the scene cut (`differs from A in 0 pixels`); the time of a motion field and one frame at most 4 ms. The AMD line printed (or "did not start"). **If a kernel does not compile, or a check fails with the setting and the kernels as written: stop and report every `generator bench` line; do not change `GeneratorSetting`, the thresholds or the kernels' design** (a plain typo in the plan's text may be fixed; say what).

- [ ] **Step 5: Record the fixed setting.** Copy every `generator bench` line of the report (the motion counts, the edges at each t, the mean and largest differences, the cut figures, both times, the AMD comparison and the setting line) into the task report under the heading "The fixed setting and its figures". These are the figures Task 9 copies into `HANDOFF.md`; the setting stays the starting one of `GeneratorSetting` (the design's "chosen from the measurements": it passed every check of the bench with these figures). Do not tighten or loosen a limit; report the measured times so the controller can set the limits from them.

- [ ] **Step 6: Full build.** `.\build.bat`. Expected as in the Commands section.

- [ ] **Step 7: Commit.**

```powershell
git add -A
git commit -m @'
The program's own frame generator: the frame at any t (splat, warp, occlusion choice, scene cut), bench and AMD comparison

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

### Task 5: Repeat detection on the graphics card

**Files:**
- Create: `src/output/repeat_detector.h`, `src/output/repeat_detector.cpp`
- Modify: `src/core/frame_stats.h`, `src/core/frame_stats.cpp`, `tests/test_frame_stats.cpp`, `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/app/ui_check.cpp`, `src/app/selftest_framegen.h`, `src/app/selftest_framegen.cpp`, `src/app/selftest.cpp`, `src/CMakeLists.txt` (add `output/repeat_detector.h output/repeat_detector.cpp` to `yavcu_output` after `output/frame_generator.h output/frame_generator.cpp`)

**Interfaces:**
- Consumes: `BlockDiffFigures`, `BlockThreshold`, `IsRepeat`, `kRepeatThresholdLevels`, `RepeatBin`, `RepeatBinName`, `kRepeatBins` (Task 1); `CompileAhead` (Task 2).
- Produces (Task 6 uses exactly these):
  - `class RepeatDetector`: `void start(ID3D11Device *, ID3D11DeviceContext *)`, `bool ready() const`, `std::string error() const`, `void release()`, `bool compare(ID3D11ShaderResourceView *current, ID3D11ShaderResourceView *previous, uint32_t width, uint32_t height, BlockDiffFigures *figures)`.
  - `IPresenter::setRepeatDetection(bool on)`, `IPresenter::repeatFigures(BlockDiffFigures *figures)`; in `D3D11Presenter`: `RepeatDetector detector_`, the copy of the previous picture `previous_` (`OwnTexture`), `bool detectionWanted() const`, `bool ensurePrevious(std::string *error)`.
  - `FrameStats::onRepeatFigures(const BlockDiffFigures &)`, `FrameStats::restartRepeatFigures()`; `StatsSnapshot::repeat_compared`, `repeat_bins`, `new_bins` (`std::array<uint64_t, kRepeatBins>`).
  - `OutputStage::setRepeatFigures(bool on)` (checks); `MainWindow::setRepeatFiguresForCheck(bool on)`.
  - `src/app/selftest_framegen.h`: `void CheckRepeatBench(OutputStage &stage);`.
  - The live check's line `repeat figures: ...` (printed in live runs with frame generation Off or Adaptive).

The comparison waits for its read-back (a 16-byte copy after one small dispatch), so it costs the output thread a short wait per picture; it runs only while a check asks for the figures or Adaptive runs (Task 6). The starting threshold is 2 levels (a block counts as changed when its pixels' brightness differs by more than 2 of 255 in the mean): a cursor of 2 by 2 pixels that changes by 40 levels still makes a new frame (4 x 40 = 160 > 128); the controller sets the threshold from the live line's distribution on the owner's console.

- [ ] **Step 1: Failing statistics test.** Append to `tests/test_frame_stats.cpp`:

```cpp
TEST(frame_stats_repeat_figures_are_counted_in_bins_apart_for_repeats_and_new_frames)
{
	FrameStats stats;
	stats.onRepeatFigures(yavcu::BlockDiffFigures{100, 0, 0});    // a repeat, bin 0
	stats.onRepeatFigures(yavcu::BlockDiffFigures{100, 100, 0});  // a repeat at 1.6 levels, bin 4 (at most 2)
	stats.onRepeatFigures(yavcu::BlockDiffFigures{100, 1600, 3}); // a new frame at 25 levels, bin 8 (at most 32)
	stats.onRepeatFigures(yavcu::BlockDiffFigures{0, 0, 0});      // nothing compared: not counted
	const StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.repeat_compared, 3u);
	CHECK_EQ(s.repeat_bins[0], 1u);
	CHECK_EQ(s.repeat_bins[4], 1u);
	CHECK_EQ(s.new_bins[8], 1u);
	uint64_t total = 0;
	for (int i = 0; i < yavcu::kRepeatBins; ++i)
		total += s.repeat_bins[(size_t)i] + s.new_bins[(size_t)i];
	CHECK_EQ(total, 3u);
	stats.restartRepeatFigures();
	const StatsSnapshot r = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(r.repeat_compared, 0u);
	CHECK_EQ(r.repeat_bins[0], 0u);
	CHECK_EQ(r.new_bins[8], 0u);
}
```

  Fast unit loop with the filter `frame_stats`. Expected: build error (`'onRepeatFigures': is not a member of 'yavcu::FrameStats'`).

- [ ] **Step 2: Implement the statistics.** `src/core/frame_stats.h`: add `#include "core/adaptive.h"` after `#include <cstdint>`; at the end of `StatsSnapshot`:

```cpp
	// Repeat detection (plan 8, core/adaptive.h), while it is asked for or Adaptive runs: the pictures compared since the
	// counts last started, and each picture's largest block figure in the bins of RepeatBin, apart for repeats and new frames
	// (IsRepeat with the threshold in use).
	uint64_t repeat_compared = 0;
	std::array<uint64_t, kRepeatBins> repeat_bins{};
	std::array<uint64_t, kRepeatBins> new_bins{};
```

  In `FrameStats`'s public part, after `onScalingFailed`:

```cpp
	// Repeat detection: one captured picture's block-difference figures (nothing is counted when nothing was compared), and
	// the counts started again (OutputStage::setRepeatFigures).
	void onRepeatFigures(const BlockDiffFigures &figures);
	void restartRepeatFigures();
```

  and in its private part, after `uint32_t scaling_failed_ = 0;`:

```cpp
	uint64_t repeat_compared_ = 0;
	std::array<uint64_t, kRepeatBins> repeat_bins_{};
	std::array<uint64_t, kRepeatBins> new_bins_{};
```

  `src/core/frame_stats.cpp`, after `onScalingFailed`:

```cpp
void FrameStats::onRepeatFigures(const BlockDiffFigures &figures)
{
	if (figures.blocks == 0)
		return;
	++repeat_compared_;
	const size_t bin = (size_t)RepeatBin(figures.largest);
	if (IsRepeat(figures))
		++repeat_bins_[bin];
	else
		++new_bins_[bin];
}

void FrameStats::restartRepeatFigures()
{
	repeat_compared_ = 0;
	repeat_bins_ = {};
	new_bins_ = {};
}
```

  and in `snapshot()`, after `s.scaling_failed = scaling_failed_;`:

```cpp
	s.repeat_compared = repeat_compared_;
	s.repeat_bins = repeat_bins_;
	s.new_bins = new_bins_;
```

  Fast unit loop, filter `frame_stats`: every test `[PASS]`.

- [ ] **Step 3: The detector.** `src/output/repeat_detector.h` (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdint>
#include <string>
#include "core/adaptive.h"
#include "output/compile_ahead.h"

namespace yavcu {

// Repeat detection (plan 8): the block-difference figures of one captured picture against the one before it, on the graphics
// card (blocks of 8 by 8 pixels, the sum of each block's brightness differences; core/adaptive.h), read back at once. Its
// compute shader (shader model 5) is compiled ahead on a worker thread of its own when it starts. Every other call is made
// on the thread that owns the device context.
class RepeatDetector {
public:
	RepeatDetector() = default;
	~RepeatDetector() { release(); }
	RepeatDetector(const RepeatDetector &) = delete;
	RepeatDetector &operator=(const RepeatDetector &) = delete;

	// Starts compiling its shader for `device` (nothing when it is built or being built for this device); returns at once.
	void start(ID3D11Device *device, ID3D11DeviceContext *context);
	bool ready() const;
	std::string error() const; // why it could not be built; empty otherwise
	void release();
	// The figures of `current` against `previous` (8-bit frames of width x height): one dispatch, then a read-back that waits
	// for the graphics card. False when it is not ready or the read-back failed.
	bool compare(ID3D11ShaderResourceView *current, ID3D11ShaderResourceView *previous, uint32_t width, uint32_t height,
		     BlockDiffFigures *figures);

private:
	void build(); // the worker thread's job

	static constexpr int kIdle = 0;
	static constexpr int kCompiling = 1;
	static constexpr int kBuilt = 2;
	static constexpr int kFailed = 3;
	std::atomic<int> state_{kIdle};
	std::string error_; // written by the worker before state_ becomes kFailed
	CompileAhead ahead_;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> cs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> figures_; // 16 bytes, raw: blocks, the largest figure, blocks above the threshold
	Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> figures_uav_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> staging_;
};

} // namespace yavcu
```

  `src/output/repeat_detector.cpp` (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/repeat_detector.h"
#include <cstdio>
#include <cstring>
#include "output/shader_compile.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// One group of 8 by 8 threads per block: each thread adds its pixel's brightness difference (0 to 255) to the block's sum;
// the first thread then adds the block to the figures.
const char kRepeatShader[] = R"(
cbuffer RepeatData : register(b0)
{
	uint2 size;     // the pictures' size in pixels
	uint threshold; // a block counts as changed above this sum of brightness differences
	uint unused;
};
Texture2D<float4> current : register(t0);
Texture2D<float4> previous : register(t1);
RWByteAddressBuffer figures : register(u0); // 0: blocks, 4: the largest block figure, 8: blocks above the threshold
groupshared uint g_sum;

uint Brightness(float3 c)
{
	return (uint)(dot(c, float3(0.299, 0.587, 0.114)) * 255.0 + 0.5);
}

[numthreads(8, 8, 1)]
void cs_blockdiff(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
	if (index == 0)
		g_sum = 0;
	GroupMemoryBarrierWithGroupSync();
	uint2 p = group.xy * 8 + local.xy;
	if (p.x < size.x && p.y < size.y) {
		uint a = Brightness(current.Load(int3(p, 0)).rgb);
		uint b = Brightness(previous.Load(int3(p, 0)).rgb);
		InterlockedAdd(g_sum, a > b ? a - b : b - a);
	}
	GroupMemoryBarrierWithGroupSync();
	if (index == 0) {
		uint ignored;
		figures.InterlockedAdd(0, 1u, ignored);
		figures.InterlockedMax(4, g_sum, ignored);
		figures.InterlockedAdd(8, g_sum > threshold ? 1u : 0u, ignored);
	}
}
)";

std::string HrText(const char *what, HRESULT hr)
{
	char text[256];
	std::snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
	return text;
}

} // namespace

void RepeatDetector::start(ID3D11Device *device, ID3D11DeviceContext *context)
{
	if (device_.Get() == device && state_ != kIdle)
		return;
	release();
	device_ = device;
	context_ = context;
	state_ = kCompiling;
	ahead_.submit(0, [this] { build(); });
}

bool RepeatDetector::ready() const
{
	return state_ == kBuilt;
}

std::string RepeatDetector::error() const
{
	return state_ == kFailed ? error_ : std::string();
}

void RepeatDetector::build()
{
	ComPtr<ID3DBlob> blob;
	std::string text;
	if (!CompileShader(kRepeatShader, "cs_blockdiff", "cs_5_0", nullptr, nullptr, "Could not compile the repeat detection shader",
			   &blob, &text)) {
		error_ = text;
		state_ = kFailed;
		return;
	}
	HRESULT hr = device_->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &cs_);
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 16;
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&bd, nullptr, &constants_);
	D3D11_BUFFER_DESC fb = {};
	fb.ByteWidth = 16;
	fb.Usage = D3D11_USAGE_DEFAULT;
	fb.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	fb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&fb, nullptr, &figures_);
	D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.Format = DXGI_FORMAT_R32_TYPELESS;
	uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uav.Buffer.FirstElement = 0;
	uav.Buffer.NumElements = 4;
	uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device_->CreateUnorderedAccessView(figures_.Get(), &uav, &figures_uav_);
	D3D11_BUFFER_DESC sb = {};
	sb.ByteWidth = 16;
	sb.Usage = D3D11_USAGE_STAGING;
	sb.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&sb, nullptr, &staging_);
	if (FAILED(hr)) {
		error_ = HrText("Could not create the repeat detection's shader or buffers", hr);
		state_ = kFailed;
		return;
	}
	state_ = kBuilt;
}

void RepeatDetector::release()
{
	ahead_.cancelAndWait();
	staging_.Reset();
	figures_uav_.Reset();
	figures_.Reset();
	constants_.Reset();
	cs_.Reset();
	context_.Reset();
	device_.Reset();
	error_.clear();
	state_ = kIdle;
}

bool RepeatDetector::compare(ID3D11ShaderResourceView *current, ID3D11ShaderResourceView *previous, uint32_t width,
			     uint32_t height, BlockDiffFigures *figures)
{
	if (!ready() || !current || !previous || !width || !height)
		return false;
	const uint32_t constants[4] = {width, height, BlockThreshold(kRepeatThresholdLevels), 0};
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
		return false;
	std::memcpy(mapped.pData, constants, sizeof(constants));
	context_->Unmap(constants_.Get(), 0);
	const UINT zero[4] = {0, 0, 0, 0};
	context_->ClearUnorderedAccessViewUint(figures_uav_.Get(), zero);
	ID3D11ShaderResourceView *inputs[2] = {current, previous};
	context_->CSSetShader(cs_.Get(), nullptr, 0);
	context_->CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
	context_->CSSetShaderResources(0, 2, inputs);
	context_->CSSetUnorderedAccessViews(0, 1, figures_uav_.GetAddressOf(), nullptr);
	context_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
	ID3D11ShaderResourceView *no_inputs[2] = {};
	ID3D11UnorderedAccessView *no_uav = nullptr;
	context_->CSSetShaderResources(0, 2, no_inputs);
	context_->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
	context_->CSSetShader(nullptr, nullptr, 0);
	context_->CopyResource(staging_.Get(), figures_.Get());
	if (FAILED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	const uint32_t *v = static_cast<const uint32_t *>(mapped.pData);
	figures->blocks = v[0];
	figures->largest = v[1];
	figures->changed = v[2];
	context_->Unmap(staging_.Get(), 0);
	return true;
}

} // namespace yavcu
```

  Add `output/repeat_detector.h output/repeat_detector.cpp` to `yavcu_output` in `src/CMakeLists.txt`.

- [ ] **Step 4: The presenter.** `src/output/presenter.h`: add `#include "core/adaptive.h"` after `#include "core/crop.h"`; in `IPresenter` after `prepareScaling`:

```cpp
	// Repeat detection (plan 8), output thread: while it is on (or while Adaptive runs, Task 6), each acquire() compares the
	// new picture with the one acquired before it on the graphics card; repeatFigures gives the figures of the last acquire()
	// (false when nothing was compared: the first picture, a new size, detection off or not built yet). The defaults detect nothing.
	virtual void setRepeatDetection(bool on) { (void)on; }
	virtual bool repeatFigures(BlockDiffFigures *figures)
	{
		(void)figures;
		return false;
	}
```

  `src/output/d3d11_presenter.h`: add `#include "output/repeat_detector.h"` after `#include "output/presenter.h"`; in the public part after `void prepareScaling(ScalingFilter chosen) override;`:

```cpp
	void setRepeatDetection(bool on) override;
	bool repeatFigures(BlockDiffFigures *figures) override;
```

  in the private part, after `void stopGeneration();`:

```cpp
	// A texture of the presenter's own with its view.
	struct OwnTexture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
	};
	// Repeat detection (plan 8): wanted by a check, survives a rebuild of the device.
	bool detectionWanted() const { return repeat_wanted_; }
	// The copy of the previous picture, at the frame's size (made when detection is wanted and the size is known).
	bool ensurePrevious(std::string *error);
	RepeatDetector detector_;
	OwnTexture previous_;
	bool have_previous_ = false;
	bool repeat_wanted_ = false;
	bool repeat_compared_ = false;
	BlockDiffFigures repeat_figures_;
```

  `src/output/d3d11_presenter.cpp`:
  - In `releaseAll()`, after `stopGeneration(); ...`: 
    ```cpp
    	detector_.release(); // repeat_wanted_ stays: init starts it again for the new device
    	previous_ = OwnTexture{};
    	have_previous_ = false;
    	repeat_compared_ = false;
    ```
  - At the end of `init()`, before `if (!createTarget())`: `if (detectionWanted()) detector_.start(device_.Get(), context_.Get()); // compiled ahead for the new device`
  - In `openRing()`, inside `if (new_size) { ... }` after `have_frame_ = false;`:
    ```cpp
    		previous_ = OwnTexture{};
    		have_previous_ = false;
    		if (detectionWanted()) {
    			std::string ignored; // without the copy nothing is compared; the next size tries again
    			ensurePrevious(&ignored);
    		}
    ```
  - In `acquire()`, after `have_frame_ = true;`:
    ```cpp
    	// Repeat detection: this picture against the previous one, then this one kept as the previous one.
    	repeat_compared_ = false;
    	if (detectionWanted() && detector_.ready() && previous_.texture) {
    		if (have_previous_)
    			repeat_compared_ = detector_.compare(frame_view_.Get(), previous_.srv.Get(), frame_w_, frame_h_, &repeat_figures_);
    		context_->CopyResource(previous_.texture.Get(), frame_.Get());
    		have_previous_ = true;
    	}
    ```
  - After `prepareScaling`:

```cpp
void D3D11Presenter::setRepeatDetection(bool on)
{
	repeat_wanted_ = on;
	if (!detectionWanted()) {
		detector_.release();
		previous_ = OwnTexture{};
		have_previous_ = false;
		repeat_compared_ = false;
		return;
	}
	if (device_) {
		detector_.start(device_.Get(), context_.Get());
		std::string ignored; // without the copy nothing is compared
		ensurePrevious(&ignored);
	}
}

bool D3D11Presenter::repeatFigures(BlockDiffFigures *figures)
{
	if (!repeat_compared_)
		return false;
	*figures = repeat_figures_;
	return true;
}

bool D3D11Presenter::ensurePrevious(std::string *error)
{
	if (!device_ || !frame_w_)
		return true; // made when the first ring opens and the frame size is known
	if (previous_.texture)
		return true;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = frame_w_;
	td.Height = frame_h_;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	HRESULT hr = device_->CreateTexture2D(&td, nullptr, &previous_.texture);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(previous_.texture.Get(), nullptr, &previous_.srv);
	if (FAILED(hr)) {
		previous_ = OwnTexture{};
		return Fail(error, "Could not create the copy of the previous picture", hr);
	}
	have_previous_ = false;
	return true;
}
```

- [ ] **Step 5: The output stage and the window's hook.** `src/output/output_stage.h`, public, after `setScalingTiming`:

```cpp
	// Checks (plan 8): the presenter compares each picture with the one before it (repeat detection) and stats() counts the
	// figures (StatsSnapshot::repeat_*). From any thread; turning it on starts the counts again.
	void setRepeatFigures(bool on);
```

  private, after `std::atomic<bool> scaling_timing_{false};`:

```cpp
	std::atomic<bool> repeat_figures_{false};
	bool repeat_figures_applied_ = false; // output thread: what the presenter was last told
```

  `src/output/output_stage.cpp`, after `setScalingTiming`:

```cpp
void OutputStage::setRepeatFigures(bool on)
{
	if (on) {
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.restartRepeatFigures();
	}
	repeat_figures_ = on;
	SetEvent(static_cast<HANDLE>(wake_));
}
```

  In `run()`, after the compile-ahead block of Task 2:

```cpp
		// Repeat figures (checks, plan 8): the presenter compares the pictures while they are asked for.
		const bool repeat_wanted = repeat_figures_;
		if (repeat_wanted != repeat_figures_applied_ && !needs_rebuild) {
			presenter_->setRepeatDetection(repeat_wanted);
			repeat_figures_applied_ = repeat_wanted;
		}
```

  and directly after the block `if (popped) { ... }` (before `fg_on_ = presenter_->frameGenerationOn();`):

```cpp
		if (new_frame && repeat_figures_applied_) {
			BlockDiffFigures figures;
			if (presenter_->repeatFigures(&figures)) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onRepeatFigures(figures);
			}
		}
```

  `src/ui/main_window.h`, public, after `setScalingTimingForCheck`:

```cpp
	// Checks: the repeat figures of the output stage (OutputStage::setRepeatFigures): each picture compared with the one before.
	void setRepeatFiguresForCheck(bool on);
```

  `src/ui/main_window.cpp`, after `MainWindow::setScalingTimingForCheck`:

```cpp
void MainWindow::setRepeatFiguresForCheck(bool on)
{
	if (stage_)
		stage_->setRepeatFigures(on);
}
```

- [ ] **Step 6: The bench and the output stage check.** `src/app/selftest_framegen.h`: add `class OutputStage;` before the first function, and after `CheckGeneratorBench`:

```cpp
// Repeat detection (plan 8): still pictures at 1920x1080 on a device of its own (identical pictures, one changed block, a
// cursor of 2 by 2 pixels, a level of noise everywhere), then the output stage on the moving 30 fps pattern (every picture new).
void CheckRepeatBench(OutputStage &stage);
```

  `src/app/selftest_framegen.cpp`: add `#include "output/output_stage.h"` and `#include "output/repeat_detector.h"` after `#include "output/frame_generator.h"`; in the anonymous namespace, before its closing brace:

```cpp
// A copy of a kW x kH picture with the w x h rectangle at (x, y) brightened by `add` in blue, green and red (at most 255).
std::vector<uint8_t> Brightened(std::vector<uint8_t> picture, int x, int y, int w, int h, int add)
{
	for (int py = y; py < y + h; ++py)
		for (int px = x; px < x + w; ++px)
			for (int c = 0; c < 3; ++c) {
				uint8_t &v = picture[((size_t)py * kW + (size_t)px) * 4 + (size_t)c];
				v = (uint8_t)std::min(255, (int)v + add);
			}
	return picture;
}

// A copy with one level of noise on every pixel: blue, green and red each 1 up or down, by a fixed pattern.
std::vector<uint8_t> Noisy(std::vector<uint8_t> picture)
{
	for (uint32_t y = 0; y < kH; ++y)
		for (uint32_t x = 0; x < kW; ++x)
			for (uint32_t c = 0; c < 3; ++c) {
				uint8_t &v = picture[((size_t)y * kW + x) * 4 + c];
				const bool up = (Hash((int)x, (int)y, 900u + c) & 1u) != 0;
				v = (uint8_t)(up ? std::min(255, v + 1) : std::max(0, v - 1));
			}
	return picture;
}
```

  and after `CheckGeneratorBench`'s definition:

```cpp
void CheckRepeatBench(OutputStage &stage)
{
	Line("repeat detection: still pictures at 1920x1080 on a device of its own");
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	bool ready = SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
						 2, D3D11_SDK_VERSION, &device, nullptr, &context));
	RepeatDetector detector;
	if (ready) {
		detector.start(device.Get(), context.Get());
		const ULONGLONG start = GetTickCount64();
		while (!detector.ready() && detector.error().empty() && GetTickCount64() - start < 10000)
			Sleep(5);
		ready = detector.ready();
	}
	if (!ready)
		Line("repeat detection bench: " + (detector.error().empty() ? std::string("no device, or not built within 10 s") : detector.error()));
	Check(ready, "the repeat detection's shader is compiled ahead");
	if (ready) {
		auto upload = [&](const std::vector<uint8_t> &bgra, BenchFrame *frame) {
			D3D11_TEXTURE2D_DESC td = {};
			td.Width = kW;
			td.Height = kH;
			td.MipLevels = 1;
			td.ArraySize = 1;
			td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			td.SampleDesc.Count = 1;
			td.Usage = D3D11_USAGE_DEFAULT;
			td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			const D3D11_SUBRESOURCE_DATA data = {bgra.data(), kW * 4, 0};
			return SUCCEEDED(device->CreateTexture2D(&td, &data, &frame->texture)) &&
			       SUCCEEDED(device->CreateShaderResourceView(frame->texture.Get(), nullptr, &frame->srv));
		};
		const std::vector<uint8_t> base = Crop(PatternCanvas(kCanvasW, kCanvasH, 5, 40.0, 175.0), 32, 16);
		BenchFrame a, same, patch, cursor, noise;
		const bool made = upload(base, &a) && upload(base, &same) && upload(Brightened(base, 1000, 496, 4, 4, 100), &patch) &&
				  upload(Brightened(base, 300, 200, 2, 2, 40), &cursor) && upload(Noisy(base), &noise);
		Check(made, "the repeat detection bench's pictures are made");
		if (made) {
			struct Case {
				const char *name;
				BenchFrame *picture;
			};
			const Case cases[] = {{"the same picture", &same}, {"one 4 by 4 patch brighter by 100", &patch},
					      {"a cursor of 2 by 2 pixels brighter by 40", &cursor}, {"one level of noise on every pixel", &noise}};
			BlockDiffFigures figures[4];
			bool compared[4] = {};
			char line[320];
			for (int i = 0; i < 4; ++i) {
				const ULONGLONG before = GetTickCount64();
				compared[i] = detector.compare(cases[i].picture->srv.Get(), a.srv.Get(), kW, kH, &figures[i]);
				std::snprintf(line, sizeof(line), "repeat detection, %s: %u blocks, the largest block figure %u (a mean of %.2f "
					      "levels), %u changed blocks: %s; %llu ms with the read-back", cases[i].name, figures[i].blocks,
					      figures[i].largest, figures[i].largest / 64.0, figures[i].changed,
					      IsRepeat(figures[i]) ? "a repeat" : "a new frame", (unsigned long long)(GetTickCount64() - before));
				Line(line);
			}
			Check(compared[0] && figures[0].blocks == 240u * 135u && figures[0].largest == 0 && IsRepeat(figures[0]),
			      "identical pictures read as a repeat (no block differs)");
			Check(compared[1] && !IsRepeat(figures[1]) && figures[1].changed == 1,
			      "a picture with one changed 4 by 4 patch reads as a new frame, with one changed block");
			Check(compared[2] && !IsRepeat(figures[2]), "a change of 2 by 2 pixels by 40 levels (a cursor) reads as a new frame");
			Check(compared[3] && IsRepeat(figures[3]), "one level of noise on every pixel reads as a repeat");
		}
	}
	detector.release();

	// On the output stage: the 30 fps pattern moves its bar in every picture, so every picture compared is a new frame.
	stage.setRepeatFigures(true);
	PumpFor(1500);
	const StatsSnapshot s = stage.stats();
	stage.setRepeatFigures(false);
	uint64_t repeats = 0, news = 0;
	for (int i = 0; i < kRepeatBins; ++i) {
		repeats += s.repeat_bins[(size_t)i];
		news += s.new_bins[(size_t)i];
	}
	char line[200];
	std::snprintf(line, sizeof(line), "repeat detection on the output stage, 1.5 s of the moving 30 fps pattern: %llu pictures "
		      "compared, %llu repeats, %llu new frames", (unsigned long long)s.repeat_compared, (unsigned long long)repeats,
		      (unsigned long long)news);
	Line(line);
	Check(s.repeat_compared >= 30 && repeats == 0 && news == s.repeat_compared,
	      "on the output stage every picture of the moving test pattern reads as a new frame");
}
```

  The patch at (1000, 496) lies inside one block (1000 and 496 are multiples of 8). In `src/app/selftest.cpp`, after `CheckGeneratorBench();`:

```cpp
	// Repeat detection (selftest_framegen.cpp): still pictures, then the output stage on the 30 fps pattern.
	CheckRepeatBench(stage);
```

- [ ] **Step 7: The live check's line.** In `src/app/ui_check.cpp`, in the anonymous namespace after `FailedFilters`:

```cpp
// The live check's distribution of the repeat figures (plan 8): from it the controller sets the noise threshold on the
// owner's console (repeats should sit at 0 or near it, the game's new frames above the threshold).
QString RepeatFiguresLine(const StatsSnapshot &s)
{
	QStringList repeats, news;
	for (int i = 0; i < kRepeatBins; ++i) {
		repeats << QStringLiteral("%1: %2").arg(QString::fromLatin1(RepeatBinName(i))).arg(s.repeat_bins[(size_t)i]);
		news << QStringLiteral("%1: %2").arg(QString::fromLatin1(RepeatBinName(i))).arg(s.new_bins[(size_t)i]);
	}
	return QStringLiteral("repeat figures: %1 pictures compared; each picture's largest block difference as a mean of its pixels "
			      "in levels of 255; repeats: %2; new frames: %3; the threshold is %4 levels (a block counts as changed "
			      "above it)")
		.arg(s.repeat_compared)
		.arg(repeats.join(QStringLiteral(", ")), news.join(QStringLiteral(", ")))
		.arg(kRepeatThresholdLevels, 0, 'f', 1);
}
```

  (add `#include "core/adaptive.h"` after `#include "app/ui_check_sections.h"`). In `RunUiCheck`, before `const uint64_t period_start_ns = NowNs();`:

```cpp
	// The repeat figures of the period (plan 8), in live runs with frame generation Off or Adaptive (with x2 the comparison
	// would change its timing).
	const bool repeat_figures = options.live && (options.framegen == yavcu::FrameGenMode::Off ||
						     options.framegen == yavcu::FrameGenMode::Adaptive);
	if (repeat_figures)
		window.setRepeatFiguresForCheck(true);
```

  after `window.setScalingTimingForCheck(false);` (the one after the period): `if (repeat_figures) window.setRepeatFiguresForCheck(false);`; and in the `if (options.live)` block that prints the `scaling:` line, after it:

```cpp
		if (repeat_figures)
			Line(RepeatFiguresLine(after));
		else
			Line(QStringLiteral("repeat figures: not measured (with x2 frame generation the comparison would change its timing)"));
```

- [ ] **Step 8: Build and run everything.** `.\build.bat`. Expected as in the Commands section; the self-test report has the four `repeat detection, ...` lines (the same picture: largest figure 0; the patch: one changed block; the cursor: a new frame; the noise: a repeat with a largest figure of at most 64) with their times, the four bench checks passing, and `repeat detection on the output stage ...: N pictures compared, 0 repeats, N new frames` passing. Paste these lines into the report. **If identical pictures do not give 0, or the stage's moving pattern gives a repeat: stop and report** (the repeat rule of Adaptive rests on both).

- [ ] **Step 9: Commit.**

```powershell
git add -A
git commit -m @'
Repeat detection on the graphics card: block differences per picture, statistics, bench, and the live check's distribution line

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

### Task 6: Adaptive in the output stage

**Files:**
- Modify: `src/core/framegen.h`, `src/core/frame_stats.h`, `src/core/frame_stats.cpp`, `tests/test_frame_stats.cpp`, `src/engine/engine.h`, `src/engine/engine.cpp`, `src/engine/test_pattern.cpp`, `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/app/selftest_framegen.h`, `src/app/selftest_framegen.cpp`, `src/app/selftest.cpp`

**Interfaces:**
- Consumes: everything of `core/adaptive.h` (Task 1); `FrameGenerator::start/resize/ready/makeFrame/output/outputTexture/setTiming/takeGpuTime/error` (Tasks 3, 4); `RepeatDetector` and the presenter's repeat detection (Task 5); `prepareScaling` (Task 2).
- Produces (Tasks 7 and 9 use exactly these):
  - `src/core/framegen.h`: `enum class GenerationKind { Off = 0, AmdX2 = 1, Adaptive = 2 };`.
  - `OutputStage::setGeneration(GenerationKind kind, int target_fps)`; `setFrameGeneration(bool on)` stays (it is `setGeneration(on ? AmdX2 : Off, 0)`); `frameGenerationActive()` is true while x2 runs or Adaptive's generator is ready; `OutputStage::setGeneratorTiming(bool on)`; `OutputStage::setAdaptiveRecording(bool on, int probe_row)`, `AdaptiveRecords adaptiveRecords() const` with `AdaptiveFrameRecord`, `AdaptivePresentRecord`, `AdaptiveRecords` and `kAdaptiveRecords`.
  - `StatsSnapshot`: `adaptive`, `adaptive_real_fps`, `adaptive_shown_fps`, `adaptive_delay_ms`, `adaptive_delay_mean_ms`, `adaptive_generating`, `adaptive_hitches`, `adaptive_repeats`, `adaptive_new_frames`, `generator_ms`, `generator_timed`; `FrameStats::onAdaptivePicture`, `onAdaptivePresent`, `onGeneratorTime`, `restartGeneratorTime`, `setAdaptiveFigures`, `restartAdaptive`.
  - `IPresenter`: `setAdaptive`, `adaptiveReady`, `adaptiveEpoch`, `keepNewFrame`, `prepareAdaptive`, `setGeneratorTiming`, `takeGeneratorTime`, `setRowProbe`, `takeRowProbe`, `paceHandle`; `struct RowProbe`, `kProbeFrameTag`; `PresentParams::adaptive`.
  - `Engine::setTestPattern(width, height, fps, with_audio, const TestPatternMotion &motion)` with `struct TestPatternMotion { uint32_t step; std::vector<uint32_t> repeats; uint32_t hitch_after; uint32_t hitch_ms; }`.
  - `src/app/selftest_framegen.h`: `void CheckAdaptiveOnStage(OutputStage &stage, Engine &engine, double monitor_hz);`.

How Adaptive runs on the output thread. While it is asked for, the presenter builds the generator and the repeat detector (their shaders compiled ahead) and a history of `kAdaptiveHistory` textures; until they are ready the output runs as with frame generation off. Once ready, the thread waits on the frame event, its wake event and the swap chain's frame-latency object together. A frame event: the newest picture is taken and acquired at once (as before), compared with the previous picture, and given to the timeline; a new frame of the game is copied into the history under a new id. The frame-latency object (once per monitor refresh): the frame time of this refresh (`TargetFrameTimes`), the timeline's decision for it (a kept frame, the frame between two at t, or the newest picture before the first new frame), the picture made or chosen, and one present with VSync. A refresh without a new frame time (a target below the monitor's rate) presents the same picture again. Each captured picture counts once in `presented` (shown in the timeline or set aside as a repeat), so the frame-count rules keep their meaning; each present counts in the present window (fps, the delay from the moment's pickup time). A screenshot waits for a present that shows a real frame (the timeline then gives the next real frame instead of a frame between). Off, Auto and Always x2 take exactly the path they took before this task (the wait has two handles and the same time-outs; only the scaling block of the present loop moved into a function of its own, unchanged).

**If X does not hold, stop and report, do not work around it:** the swap chain's frame-latency object (`IDXGISwapChain2::GetFrameLatencyWaitableObject`, the handle `waitForPace` waits on) must be signalled once per monitor refresh while one present follows each signal; the self-test's "one frame is shown per monitor refresh" line shows it. The test pattern's repeated pictures must reach the output as identical pictures (the scenarios' real rates and the repeat counts show it). If either does not hold, report the figures.

- [ ] **Step 1: Failing statistics tests.** Append to `tests/test_frame_stats.cpp`:

```cpp
TEST(frame_stats_adaptive_counts_pictures_as_presented_and_presents_in_the_rate)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (int i = 0; i < 60; ++i) {
		stats.onAdaptivePicture(i % 3 != 0); // 60 pictures, 20 of them new
		stats.onAdaptivePresent(t, t - 70'000'000ull, i % 3 != 0, true, 54'000'000ull); // 70 ms from the moment's pickup
		t += 16'666'667ull;
	}
	const StatsSnapshot s = stats.snapshot(t - 16'666'667ull);
	CHECK_EQ(s.presented, 60u); // every picture taken in counts as one that reached the output
	CHECK_EQ(s.generated, 40u);
	CHECK_EQ(s.adaptive_repeats, 40u);
	CHECK_EQ(s.adaptive_new_frames, 20u);
	CHECK(s.adaptive);
	CHECK_NEAR(s.fps, 60.0, 0.01); // the presents
	CHECK_NEAR(s.adaptive_shown_fps, 60.0, 0.01);
	CHECK_NEAR(s.delay_ms, 70.0, 0.01);
	CHECK_NEAR(s.adaptive_delay_mean_ms, 54.0, 0.001);
}

TEST(frame_stats_adaptive_shown_rate_counts_only_new_pictures)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (int i = 0; i < 61; ++i) {
		// A target of 30 on a 60 Hz monitor: every second present shows the same picture again.
		stats.onAdaptivePresent(t, t - 10'000'000ull, false, i % 2 == 0, 30'000'000ull);
		t += 16'666'667ull;
	}
	const StatsSnapshot s = stats.snapshot(t - 16'666'667ull);
	CHECK_NEAR(s.adaptive_shown_fps, 30.0, 0.01);
	CHECK_NEAR(s.fps, 60.0, 0.01);
}

TEST(frame_stats_adaptive_figures_and_generator_time_restart_with_adaptive)
{
	FrameStats stats;
	stats.setAdaptiveFigures(20.0, 54'000'000ull, true, 2);
	stats.onGeneratorTime(1.0);
	stats.onGeneratorTime(2.0);
	StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK(s.adaptive);
	CHECK_NEAR(s.adaptive_real_fps, 20.0, 1e-9);
	CHECK_NEAR(s.adaptive_delay_ms, 54.0, 1e-9);
	CHECK(s.adaptive_generating);
	CHECK_EQ(s.adaptive_hitches, 2u);
	CHECK_NEAR(s.generator_ms, 1.5, 1e-9);
	CHECK_EQ(s.generator_timed, 2u);
	stats.restartAdaptive();
	s = stats.snapshot(1'000'000'000ull);
	CHECK(!s.adaptive);
	CHECK_EQ(s.adaptive_real_fps, 0.0);
	CHECK_EQ(s.generator_timed, 0u);
	CHECK_EQ(s.generator_ms, 0.0);
	stats.onGeneratorTime(3.0);
	stats.restartGeneratorTime();
	CHECK_EQ(stats.snapshot(1'000'000'000ull).generator_timed, 0u);
}

TEST(frame_stats_adaptive_delay_mean_restarts_with_the_display_figures)
{
	FrameStats stats;
	stats.onAdaptivePresent(5'000'000'000ull, 4'900'000'000ull, true, true, 60'000'000ull);
	stats.onAdaptivePresent(5'016'666'667ull, 4'916'666'667ull, true, true, 40'000'000ull);
	CHECK_NEAR(stats.snapshot(5'100'000'000ull).adaptive_delay_mean_ms, 50.0, 1e-9);
	stats.restartDisplay();
	CHECK_EQ(stats.snapshot(5'100'000'000ull).adaptive_delay_mean_ms, 0.0);
	stats.onAdaptivePresent(5'033'333'334ull, 4'933'333'334ull, true, true, 54'000'000ull);
	CHECK_NEAR(stats.snapshot(5'100'000'000ull).adaptive_delay_mean_ms, 54.0, 1e-9);
}
```

  Fast unit loop with the filter `frame_stats`. Expected: build error (`'onAdaptivePicture': is not a member of 'yavcu::FrameStats'`).

- [ ] **Step 2: Implement the statistics.** `src/core/frame_stats.h`, at the end of `StatsSnapshot` (after the repeat figures):

```cpp
	// Adaptive frame generation (plan 8): whether it ran since restartAdaptive(); the game's new frames per second and D as
	// the output thread last passed them; whether frames are made now; the frame times at which a hitch was shown; the
	// pictures set aside as repeats and the new frames since restartAdaptive(); the presents of a new picture per second (the
	// rate shown, measured as fps is); the mean D over the presents since the display figures last started (restartDisplay)
	// or restartAdaptive().
	bool adaptive = false;
	double adaptive_real_fps = 0.0;
	double adaptive_shown_fps = 0.0;
	double adaptive_delay_ms = 0.0;
	double adaptive_delay_mean_ms = 0.0;
	bool adaptive_generating = false;
	uint64_t adaptive_hitches = 0;
	uint64_t adaptive_repeats = 0;
	uint64_t adaptive_new_frames = 0;
	// The program's own generator's graphics-card time per made frame: the mean of the last 64 measured (0 before the first),
	// while OutputStage::setGeneratorTiming is on.
	double generator_ms = 0.0;
	uint64_t generator_timed = 0;
```

  In `FrameStats`'s public part, after `restartRepeatFigures`:

```cpp
	// Adaptive (plan 8). A captured picture taken into the timeline: counted in `presented` (the frame-count rules count it
	// as a frame that reached the output) and as a repeat or a new frame.
	void onAdaptivePicture(bool repeat);
	// A present of Adaptive at present_ns, for the moment picked up at pickup_ns (AdaptiveTimeline::pickupOf): counted in the
	// present window (fps, jitter, the delay mean), in `generated` when the generator made its picture, in the rate shown when
	// its picture differs from the previous present's; delay_ns is D at that present.
	void onAdaptivePresent(uint64_t present_ns, uint64_t pickup_ns, bool made, bool new_picture, uint64_t delay_ns);
	void onGeneratorTime(double gpu_ms); // one made frame's graphics-card time
	void restartGeneratorTime();         // the generator timing was switched: the measured times start again
	// The timeline's figures as the output thread last saw them.
	void setAdaptiveFigures(double real_fps, uint64_t delay_ns, bool generating, uint64_t hitches);
	void restartAdaptive(); // Adaptive (re)started: its figures start again (`presented` and `generated` are running counts)
```

  In its private part, after the repeat members:

```cpp
	bool adaptive_ = false;
	double adaptive_real_fps_ = 0.0;
	uint64_t adaptive_delay_ns_ = 0;
	bool adaptive_generating_ = false;
	uint64_t adaptive_hitches_ = 0;
	uint64_t adaptive_repeats_ = 0;
	uint64_t adaptive_new_ = 0;
	double adaptive_delay_sum_ms_ = 0.0; // since restartDisplay() or restartAdaptive()
	uint64_t adaptive_delay_count_ = 0;
	std::array<uint64_t, kWindow> shown_{}; // the times of the presents of a new picture
	std::size_t shown_count_ = 0;
	std::size_t shown_next_ = 0;
	Samples generator_;
	uint64_t generator_timed_ = 0;
```

  `src/core/frame_stats.cpp`: in `restartDisplay()`, after `display_ = Display();`:

```cpp
	adaptive_delay_sum_ms_ = 0.0; // the mean D covers the same presents as the display figures
	adaptive_delay_count_ = 0;
```

  after `restartRepeatFigures`:

```cpp
void FrameStats::onAdaptivePicture(bool repeat)
{
	++presented_;
	if (repeat)
		++adaptive_repeats_;
	else
		++adaptive_new_;
}

void FrameStats::onAdaptivePresent(uint64_t present_ns, uint64_t pickup_ns, bool made, bool new_picture, uint64_t delay_ns)
{
	adaptive_ = true;
	push(present_ns, present_ns >= pickup_ns ? present_ns - pickup_ns : 0, true);
	if (made)
		++generated_;
	if (new_picture) {
		shown_[shown_next_] = present_ns;
		shown_next_ = (shown_next_ + 1) % kWindow;
		if (shown_count_ < kWindow)
			++shown_count_;
	}
	adaptive_delay_sum_ms_ += (double)delay_ns / 1e6;
	++adaptive_delay_count_;
}

void FrameStats::onGeneratorTime(double gpu_ms)
{
	generator_.add(gpu_ms);
	++generator_timed_;
}

void FrameStats::restartGeneratorTime()
{
	generator_ = Samples{};
	generator_timed_ = 0;
}

void FrameStats::setAdaptiveFigures(double real_fps, uint64_t delay_ns, bool generating, uint64_t hitches)
{
	adaptive_ = true;
	adaptive_real_fps_ = real_fps;
	adaptive_delay_ns_ = delay_ns;
	adaptive_generating_ = generating;
	adaptive_hitches_ = hitches;
}

void FrameStats::restartAdaptive()
{
	adaptive_ = false;
	adaptive_real_fps_ = 0.0;
	adaptive_delay_ns_ = 0;
	adaptive_generating_ = false;
	adaptive_hitches_ = 0;
	adaptive_repeats_ = 0;
	adaptive_new_ = 0;
	adaptive_delay_sum_ms_ = 0.0;
	adaptive_delay_count_ = 0;
	shown_count_ = 0;
	shown_next_ = 0;
	generator_ = Samples{};
	generator_timed_ = 0;
}
```

  In `snapshot()`, after the repeat lines (`s.new_bins = new_bins_;`), before `if (!count_) return s;`:

```cpp
	s.adaptive = adaptive_;
	s.adaptive_real_fps = adaptive_real_fps_;
	s.adaptive_delay_ms = (double)adaptive_delay_ns_ / 1e6;
	s.adaptive_delay_mean_ms = adaptive_delay_count_ ? adaptive_delay_sum_ms_ / (double)adaptive_delay_count_ : 0.0;
	s.adaptive_generating = adaptive_generating_;
	s.adaptive_hitches = adaptive_hitches_;
	s.adaptive_repeats = adaptive_repeats_;
	s.adaptive_new_frames = adaptive_new_;
	s.generator_ms = generator_.mean();
	s.generator_timed = generator_timed_;
	{
		// The rate shown: the presents of a new picture in the last second, measured as fps is.
		std::size_t recent = 0;
		uint64_t oldest = 0, newest = 0;
		const std::size_t first = (shown_next_ + kWindow - shown_count_) % kWindow;
		for (std::size_t i = 0; i < shown_count_; ++i) {
			const uint64_t t = shown_[(first + i) % kWindow];
			if (t <= now_ns && now_ns - t <= 1'000'000'000ull) {
				if (!recent)
					oldest = t;
				newest = t;
				++recent;
			}
		}
		if (recent >= 3 && newest > oldest)
			s.adaptive_shown_fps = (double)(recent - 1) * 1e9 / (double)(newest - oldest);
	}
```

  Fast unit loop, filter `frame_stats`: every test `[PASS]`.

- [ ] **Step 3: `GenerationKind`.** In `src/core/framegen.h`, after the `FrameGenMode` enum:

```cpp
// What frame generation the output stage runs (output/output_stage.h): none, AMD's x2 (Auto and Always x2), or the
// program's own generator to a target frame rate (Adaptive).
enum class GenerationKind { Off = 0, AmdX2 = 1, Adaptive = 2 };
```

- [ ] **Step 4: The test pattern's repeats, step and hitch.** `src/engine/engine.h`, before `class Engine`:

```cpp
// The test pattern's motion (plan 8's checks of Adaptive frame generation): the bar moves `step` pixels per game frame, and
// each game frame is output as repeats[k % repeats.size()] identical pictures (all 1: every picture is new, as before plan
// 8); after hitch_after pictures (0: never) the pattern outputs nothing for hitch_ms, once, then goes on with the next game
// frame.
struct TestPatternMotion {
	uint32_t step = 8;
	std::vector<uint32_t> repeats{1};
	uint32_t hitch_after = 0;
	uint32_t hitch_ms = 0;
};
```

  and the declaration of `setTestPattern` becomes:

```cpp
	// A synthetic source instead. With with_audio it also outputs silent audio (48 kHz stereo, zero
	// samples), so the sound path (monitoring, device changes, mute) can be checked without a sound. `motion` (plan 8) makes
	// the bar's step and repeated pictures; the default is the pattern of before plan 8.
	void setTestPattern(uint32_t width, uint32_t height, uint32_t fps, bool with_audio = false,
			    const TestPatternMotion &motion = TestPatternMotion{});
```

  `src/engine/engine.cpp`: the definition's signature becomes `void Engine::setTestPattern(uint32_t width, uint32_t height, uint32_t fps, bool with_audio, const TestPatternMotion &motion)`, and after `obs_data_set_bool(settings, "audio", with_audio);`:

```cpp
	obs_data_set_int(settings, "step", motion.step);
	std::string repeats;
	for (const uint32_t r : motion.repeats)
		repeats += (repeats.empty() ? "" : ",") + std::to_string(r);
	obs_data_set_string(settings, "repeats", repeats.c_str());
	obs_data_set_int(settings, "hitch_after", motion.hitch_after);
	obs_data_set_int(settings, "hitch_ms", motion.hitch_ms);
```

  (add `#include <string>` to `engine.cpp` if it is not there). `src/engine/test_pattern.cpp`: add `#include <cstdlib>` and `#include <string>`; in `struct TestPattern` after `bool audio = false; ...`:

```cpp
	uint32_t step = 8;                // pixels the bar moves per game frame
	std::vector<uint32_t> repeats{1}; // pictures per game frame, in turn
	uint32_t hitch_after = 0;         // pictures before the one hitch; 0: none
	uint32_t hitch_ms = 0;
```

  In `Run`, replace `uint32_t n = 0;` with:

```cpp
	uint32_t n = 0;     // pictures output
	uint32_t game = 0;  // the game frame being output
	uint32_t shown = 0; // pictures of it output so far
	bool hitched = false;
```

  replace `const uint32_t bar = (n * 8) % tp->width;` with `const uint32_t bar = (uint32_t)(((uint64_t)game * tp->step) % tp->width);`, and replace the three lines `++n;`, `next += interval;`, `os_sleepto_ns(next);` at the end of the loop with:

```cpp
		++n;
		if (++shown >= tp->repeats[game % tp->repeats.size()]) {
			++game;
			shown = 0;
		}
		next += interval;
		if (!hitched && tp->hitch_after && n == tp->hitch_after) {
			// The one hitch: nothing for hitch_ms, then the next game frame.
			hitched = true;
			next += (uint64_t)tp->hitch_ms * 1'000'000ull;
			if (shown) {
				++game;
				shown = 0;
			}
		}
		os_sleepto_ns(next);
```

  (with the defaults, step 8 and repeats {1}, `game` equals `n` and the bar is `(n * 8) % width` as before). In `GetDefaults` add:

```cpp
	obs_data_set_default_int(settings, "step", 8);
	obs_data_set_default_string(settings, "repeats", "1");
	obs_data_set_default_int(settings, "hitch_after", 0);
	obs_data_set_default_int(settings, "hitch_ms", 0);
```

  In `CreatePattern`, before `tp->thread = std::thread(Run, tp);`:

```cpp
	tp->step = (uint32_t)obs_data_get_int(settings, "step");
	if (!tp->step)
		tp->step = 8;
	tp->repeats.clear();
	const char *repeats = obs_data_get_string(settings, "repeats");
	const std::string text = repeats ? repeats : "";
	std::size_t start = 0;
	for (;;) {
		const std::size_t comma = text.find(',', start);
		const std::string part = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
		const unsigned long value = std::strtoul(part.c_str(), nullptr, 10);
		if (value >= 1 && value <= 1000)
			tp->repeats.push_back((uint32_t)value);
		if (comma == std::string::npos)
			break;
		start = comma + 1;
	}
	if (tp->repeats.empty())
		tp->repeats.push_back(1);
	tp->hitch_after = (uint32_t)obs_data_get_int(settings, "hitch_after");
	tp->hitch_ms = (uint32_t)obs_data_get_int(settings, "hitch_ms");
```

- [ ] **Step 5: Write the failing self-test section.** `src/app/selftest_framegen.h`: add `class Engine;` beside `class OutputStage;`, and after `CheckRepeatBench`:

```cpp
// Adaptive frame generation on the output stage (plan 8), on the engine's test pattern at 60 fps and 1280x720 carrying a
// slower game: 20 fps (each picture three times), 30 fps, uneven repeats (2, 3, 2, 3), and a hitch. Judged: the real rate,
// one frame shown per refresh, the bar where its real frames and the moment put it (within 1 pixel), even steps at 60 Hz,
// a hitch held and D grown; printed: D, the generator's time, the rate shown. Leaves the stage with frame generation off
// and the 640x360 pattern at 30 fps.
void CheckAdaptiveOnStage(OutputStage &stage, Engine &engine, double monitor_hz);
```

  `src/app/selftest_framegen.cpp`: add `#include <map>` after `#include <functional>` and `#include "engine/engine.h"` after `#include "core/adaptive.h"`. In the anonymous namespace, before its closing brace:

```cpp
constexpr uint32_t kAdaptiveW = 1280;
constexpr uint32_t kAdaptiveH = 720;
constexpr uint32_t kGameStep = 24; // the bar's step per game frame
constexpr int kProbeRow = 540;     // a row through the pattern's bar (it fills the lower half)

// What the records of one scenario show.
struct AdaptiveFigures {
	uint64_t presents = 0;
	uint64_t made = 0;
	uint64_t real = 0;
	uint64_t held = 0;    // presents of the same picture as the one before
	uint64_t hitches = 0;
	uint64_t checked = 0; // presents whose bar was compared with its place
	double worst = 0.0;   // the largest distance from that place, pixels
	uint64_t steps = 0;   // consecutive new pictures whose step was compared
	double worst_step = 0.0;
	double delay_before_hitch_ms = -1.0; // D at the last present before the first hitch
	double delay_after_hitch_ms = -1.0;  // the largest D from the first hitch on
};

// The bar's place for a present: its real frames' bar positions (the kept frames' records, by capture time) mixed by the
// present's t. Pairs across the bar's wrap at the right edge (a jump of more than two steps) are left out. expected_step > 0
// also compares the step between two consecutive new pictures (with D unchanged between them, within 0.5 ms) with it.
AdaptiveFigures Analyse(const OutputStage::AdaptiveRecords &records, double expected_step)
{
	std::map<uint64_t, double> bar_at;
	for (const OutputStage::AdaptiveFrameRecord &f : records.frames)
		if (f.probe_x >= 0.0)
			bar_at[f.capture_ns] = f.probe_x;
	AdaptiveFigures a;
	bool have_previous = false;
	double previous_x = 0.0;
	double previous_delay = 0.0;
	bool hitch_seen = false;
	for (const OutputStage::AdaptivePresentRecord &p : records.presents) {
		++a.presents;
		if (p.kind == AdaptiveKind::Between)
			++a.made;
		else if (p.kind == AdaptiveKind::Real)
			++a.real;
		if (!p.new_picture)
			++a.held;
		if (p.hitch) {
			++a.hitches;
			hitch_seen = true;
		}
		if (hitch_seen)
			a.delay_after_hitch_ms = std::max(a.delay_after_hitch_ms, p.delay_ms);
		else
			a.delay_before_hitch_ms = p.delay_ms;
		const auto xa = bar_at.find(p.a_capture_ns);
		const auto xb = bar_at.find(p.b_capture_ns);
		const bool known = p.kind != AdaptiveKind::Nothing && p.new_picture && p.probe_x >= 0.0 && xa != bar_at.end() &&
				   xb != bar_at.end() && std::fabs(xb->second - xa->second) <= 2.0 * kGameStep;
		if (known) {
			const double expected = xa->second + (xb->second - xa->second) * p.t;
			a.worst = std::max(a.worst, std::fabs(p.probe_x - expected));
			++a.checked;
			const double moved = p.probe_x - previous_x;
			if (expected_step > 0.0 && have_previous && std::fabs(moved) <= 2.0 * kGameStep &&
			    std::fabs(p.delay_ms - previous_delay) <= 0.5) {
				a.worst_step = std::max(a.worst_step, std::fabs(moved - expected_step));
				++a.steps;
			}
		}
		have_previous = known;
		previous_x = p.probe_x;
		previous_delay = p.delay_ms;
	}
	return a;
}

// The test pattern at 1280x720 and 60 fps with `motion`, the canvas at that size, 2.5 seconds to settle (the timeline needs
// about half a second for the game's rate, D its first window of 2 seconds), then measure_ms with display timing and
// Adaptive's records. False when the pattern did not report its size.
bool RunScenario(OutputStage &stage, Engine &engine, const TestPatternMotion &motion, uint32_t measure_ms, StatsSnapshot *after,
		 OutputStage::AdaptiveRecords *records)
{
	engine.setTestPattern(kAdaptiveW, kAdaptiveH, 60, false, motion);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == kAdaptiveW && h == kAdaptiveH); ++i)
		PumpFor(20);
	engine.setCanvasSize(kAdaptiveW, kAdaptiveH);
	PumpFor(2500);
	stage.setDisplayTiming(true);
	stage.setAdaptiveRecording(true, kProbeRow);
	PumpFor(measure_ms);
	*after = stage.stats();
	*records = stage.adaptiveRecords();
	stage.setAdaptiveRecording(false, -1);
	stage.setDisplayTiming(false);
	return w == kAdaptiveW && h == kAdaptiveH;
}

// The judged lines of one scenario: game_fps the game's rate; step the bar's expected step between two shown frames (0: not
// judged); `sized` whether the pattern reported its size.
void JudgeScenario(const char *name, const StatsSnapshot &s, const AdaptiveFigures &a, double monitor_hz, double game_fps,
		   double step, bool sized)
{
	const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
	char line[700];
	std::snprintf(line, sizeof(line),
		      "Adaptive, %s: real %.1f fps, shown %.1f fps, D %.1f ms (mean %.1f), generator %.3f ms (%llu timed); %llu "
		      "presents: %llu made, %llu real, %llu held, %llu hitches; display: interval %.2f ms (one refresh %.2f ms), %llu "
		      "missed of %llu; bar positions: %llu checked, the largest distance from its place %.2f pixel; steps: %llu "
		      "compared, the largest difference from %.2f pixels %.2f",
		      name, s.adaptive_real_fps, s.adaptive_shown_fps, s.adaptive_delay_ms, s.adaptive_delay_mean_ms, s.generator_ms,
		      (unsigned long long)s.generator_timed, (unsigned long long)a.presents, (unsigned long long)a.made,
		      (unsigned long long)a.real, (unsigned long long)a.held, (unsigned long long)a.hitches, s.display_interval_ms,
		      refresh_ms, (unsigned long long)s.display_missed, (unsigned long long)s.displayed,
		      (unsigned long long)a.checked, a.worst, (unsigned long long)a.steps, step, a.worst_step);
	Line(line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: the game's real rate reads %.0f fps (within 1)", name, game_fps);
	Check(sized && std::fabs(s.adaptive_real_fps - game_fps) <= 1.0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: one frame is shown per monitor refresh (the mean interval on the screen "
		      "within 0.5 ms of one refresh, at least 99 %% of the presents seen)", name);
	Check(sized && refresh_ms > 0.0 && s.displayed >= 30 && std::fabs(s.display_interval_ms - refresh_ms) <= 0.5 &&
		      s.display_missed * 100 <= s.displayed,
	      line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: frames are made between the game's frames", name);
	Check(sized && a.made > 0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: the bar is where its real frames and the moment shown put it, within 1 "
		      "pixel", name);
	Check(sized && a.checked >= 30 && a.worst <= 1.0, line);
	if (step > 0.0) {
		std::snprintf(line, sizeof(line), "Adaptive, %s: the bar moves an even %.0f pixels from one shown frame to the next, "
			      "within 1 pixel", name, step);
		Check(sized && a.steps >= 30 && a.worst_step <= 1.0, line);
	}
}
```

  After `CheckRepeatBench`'s definition:

```cpp
void CheckAdaptiveOnStage(OutputStage &stage, Engine &engine, double monitor_hz)
{
	Line("Adaptive frame generation on the output stage: the test pattern at 60 fps and 1280x720 carrying a slower game");
	TestPatternMotion twenty;
	twenty.step = kGameStep;
	twenty.repeats = {3};
	engine.setTestPattern(kAdaptiveW, kAdaptiveH, 60, false, twenty);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == kAdaptiveW && h == kAdaptiveH); ++i)
		PumpFor(20);
	engine.setCanvasSize(kAdaptiveW, kAdaptiveH);
	stage.setGeneratorTiming(true);
	stage.setGeneration(GenerationKind::Adaptive, 0);
	int ready_ms = -1;
	for (int waited = 0; waited <= 10000; waited += 20) {
		if (stage.frameGenerationActive()) {
			ready_ms = waited;
			break;
		}
		PumpFor(20);
	}
	const std::string error = stage.frameGenerationError();
	char line[400];
	std::snprintf(line, sizeof(line), "Adaptive was active %d ms after it was asked for (-1: not within 10 s)%s%s", ready_ms,
		      error.empty() ? "" : "; error: ", error.c_str());
	Line(line);
	Check(ready_ms >= 0, "Adaptive frame generation starts (its shaders compiled ahead, its textures made) within 10 seconds");
	if (ready_ms >= 0) {
		const bool at_60 = std::fabs(monitor_hz - 60.0) <= 60.0 * 0.03;
		if (!at_60)
			Line("Adaptive: the monitor is not at 60 Hz, so the even steps are printed, not judged");
		StatsSnapshot s;
		OutputStage::AdaptiveRecords records;
		// A 20 fps game: each picture three times. At 60 Hz the bar moves a third of its 24-pixel step per refresh.
		bool sized = RunScenario(stage, engine, twenty, 3000, &s, &records);
		AdaptiveFigures a = Analyse(records, at_60 ? kGameStep / 3.0 : 0.0);
		JudgeScenario("a 20 fps game in the 60 fps pattern", s, a, monitor_hz, 20.0, at_60 ? kGameStep / 3.0 : 0.0, sized);
		Check(sized && s.generator_timed > 0 && s.generator_ms <= 8.0,
		      "with Adaptive the generator takes at most 8 ms of graphics-card time per made frame at 1280x720");
		// A 30 fps game: each picture twice; half a step per refresh.
		TestPatternMotion thirty = twenty;
		thirty.repeats = {2};
		sized = RunScenario(stage, engine, thirty, 2500, &s, &records);
		a = Analyse(records, at_60 ? kGameStep / 2.0 : 0.0);
		JudgeScenario("a 30 fps game in the 60 fps pattern", s, a, monitor_hz, 30.0, at_60 ? kGameStep / 2.0 : 0.0, sized);
		// Uneven repeats: 2, 3, 2, 3 (24 new frames a second, 33 and 50 ms apart): the positions follow the capture times.
		TestPatternMotion uneven = twenty;
		uneven.repeats = {2, 3};
		sized = RunScenario(stage, engine, uneven, 2500, &s, &records);
		a = Analyse(records, 0.0);
		JudgeScenario("uneven repeats (2, 3, 2, 3) in the 60 fps pattern", s, a, monitor_hz, 24.0, 0.0, sized);
		// A hitch: after 3.5 seconds of the pattern (inside the measured window) nothing comes for 50 ms.
		TestPatternMotion hitch = twenty;
		hitch.hitch_after = 210;
		hitch.hitch_ms = 50;
		sized = RunScenario(stage, engine, hitch, 3000, &s, &records);
		a = Analyse(records, 0.0);
		std::snprintf(line, sizeof(line), "Adaptive, a hitch of 50 ms in a 20 fps game: %llu frame times with a hitch, %llu held "
			      "presents, D %.1f ms before it and up to %.1f ms after it", (unsigned long long)a.hitches,
			      (unsigned long long)a.held, a.delay_before_hitch_ms, a.delay_after_hitch_ms);
		Line(line);
		Check(sized && a.hitches >= 1 && a.held >= 1, "a hitch shows the last real picture again (held presents, a hitch counted)");
		Check(sized && a.delay_before_hitch_ms >= 0.0 && a.delay_after_hitch_ms >= a.delay_before_hitch_ms + 30.0,
		      "after a hitch D grows (by at least 30 ms for a hitch of 50 ms)");
	}
	stage.setGeneration(GenerationKind::Off, 0);
	stage.setGeneratorTiming(false);
	engine.setTestPattern(640, 360, 30);
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == 640 && h == 360); ++i)
		PumpFor(20);
	engine.setCanvasSize(640, 360);
	PumpFor(700);
}
```

  In `src/app/selftest.cpp`, after the frame generation block (after its `stage.setFrameGeneration(false); PumpFor(300); }`) and before `{ StopWatchdog watchdog; stage.stop(); }`:

```cpp
	// Adaptive frame generation on the output stage (selftest_framegen.cpp): the pattern at 60 fps with repeated pictures.
	CheckAdaptiveOnStage(stage, engine, monitor_hz);
```

  Build the program. Expected: build errors (`'setGeneration': is not a member of 'yavcu::OutputStage'`, `'AdaptiveRecords' is not a member`).

- [ ] **Step 6: The presenter interface.** `src/output/presenter.h`: after `struct DisplayedPresent { ... };`:

```cpp
// A row read back for the checks (IPresenter::setRowProbe): the tag it was read for, and the test pattern's bar there.
struct RowProbe {
	uint64_t tag = 0;     // a kept frame's id with kProbeFrameTag set, or a present's tag (prepareAdaptive)
	double edge_x = -1.0; // RisingEdge of the green channel at kBarLevel (core/adaptive.h); -1 when there is none
};
constexpr uint64_t kProbeFrameTag = 1ull << 63;
```

  In `PresentParams`, after `bool generated = false;`:

```cpp
	// Adaptive (plan 8): draw the picture of the last prepareAdaptive() instead of the frame.
	bool adaptive = false;
```

  In `IPresenter`, after `repeatFigures`:

```cpp
	// Adaptive frame generation (plan 8), output thread. The presenter owns the program's own generator, the repeat detector
	// and a history of kAdaptiveHistory textures. setAdaptive(true) asks for them: built when the frame size is known (their
	// shaders compiled ahead); adaptiveReady() is true once all are ready; a failure is told by frameGenerationError().
	// adaptiveEpoch() changes whenever the history is made again (a new size, a new device): the timeline must start again.
	virtual void setAdaptive(bool on) { (void)on; }
	virtual bool adaptiveReady() const { return false; }
	virtual uint32_t adaptiveEpoch() const { return 0; }
	// Keeps the picture of the last acquire() as the game's new frame `id` (slot id % kAdaptiveHistory). False when not ready.
	virtual bool keepNewFrame(uint64_t id)
	{
		(void)id;
		return false;
	}
	// Makes the picture the next present(adaptive) draws: a kept frame, the frame at t between two kept frames, or (Nothing)
	// the last acquired picture. probe_tag != 0 reads the probe row of it (setRowProbe). False when it could not: the last
	// acquired picture is drawn then.
	virtual bool prepareAdaptive(const AdaptiveShow &show, uint64_t probe_tag)
	{
		(void)show;
		(void)probe_tag;
		return false;
	}
	// The generator's graphics-card time per made frame (FrameGenerator::setTiming, takeGpuTime).
	virtual void setGeneratorTiming(bool on) { (void)on; }
	virtual bool takeGeneratorTime(double *ms)
	{
		(void)ms;
		return false;
	}
	// Checks: row `row` (-1: none) of each kept frame and of each prepared picture is read back without waiting; takeRowProbe
	// gives the next one that came back.
	virtual void setRowProbe(int row) { (void)row; }
	virtual bool takeRowProbe(RowProbe *probe)
	{
		(void)probe;
		return false;
	}
	// The waitable object the swap chain signals when it can take a frame (waitForPace waits on it); null without one.
	virtual void *paceHandle() const { return nullptr; }
```

- [ ] **Step 7: The presenter.** Replace the whole content of `src/output/d3d11_presenter.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_3.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <array>
#include <memory>
#include <utility>
#include <vector>
#include "output/amf_frc.h"
#include "output/frame_generator.h"
#include "output/presenter.h"
#include "output/repeat_detector.h"
#include "output/scaling_chain.h"

namespace yavcu {

class D3D11Presenter final : public IPresenter {
public:
	~D3D11Presenter() override { releaseAll(); } // the generators go before the device members
	bool init(void *hwnd, std::string *error) override;
	bool openRing(const RingInfo &ring, std::string *error) override;
	bool acquire(uint32_t slot) override;
	bool present(const PresentParams &params) override;
	bool resize(uint32_t width, uint32_t height) override;
	bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) override;
	bool readBackBuffer(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override;
	bool readRawFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override;
	bool setFrameGeneration(bool on, std::string *error) override;
	bool frameGenerationOn() const override { return frc_ && frc_->running(); }
	std::string frameGenerationError() const override;
	uint32_t displayFrames() const override { return display_frames_; }
	bool waitForPace(uint32_t timeout_ms) override;
	bool pollDisplayed(DisplayedPresent *shown) override;
	uint32_t lastPresentCount() const override { return last_present_count_; }
	double lastGenerateMs() const override { return frc_ ? frc_->lastProcessMs() : 0.0; }
	const char *apiName() const override { return "Direct3D 11"; }
	ScalingFilter scalingFilterUsed() const override { return scaling_used_; }
	bool scalingFellBack() const override { return scaling_fell_back_; }
	bool takeScalingTime(ScalingFilter *filter, double *ms) override { return chain_.takeGpuTime(filter, ms); }
	bool takeScalingFailure(ScalingFilter *filter, std::string *text) override;
	void prepareScaling(ScalingFilter chosen) override;
	void setRepeatDetection(bool on) override;
	bool repeatFigures(BlockDiffFigures *figures) override;
	void setAdaptive(bool on) override;
	bool adaptiveReady() const override;
	uint32_t adaptiveEpoch() const override { return adaptive_epoch_; }
	bool keepNewFrame(uint64_t id) override;
	bool prepareAdaptive(const AdaptiveShow &show, uint64_t probe_tag) override;
	void setGeneratorTiming(bool on) override { generator_.setTiming(on); }
	bool takeGeneratorTime(double *ms) override { return generator_.takeGpuTime(ms); }
	void setRowProbe(int row) override;
	bool takeRowProbe(RowProbe *probe) override;
	void *paceHandle() const override { return waitable_; }

private:
	void releaseAll();
	bool createTarget();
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

	// A texture of the presenter's own with its view.
	struct OwnTexture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
	};
	// Repeat detection (plan 8): wanted by a check, or by Adaptive; both survive a rebuild of the device.
	bool detectionWanted() const { return repeat_wanted_ || adaptive_wanted_; }
	// The copy of the previous picture, at the frame's size (made when detection is wanted and the size is known).
	bool ensurePrevious(std::string *error);
	RepeatDetector detector_;
	OwnTexture previous_;
	bool have_previous_ = false;
	bool repeat_wanted_ = false;
	bool repeat_compared_ = false;
	BlockDiffFigures repeat_figures_;

	// Adaptive (plan 8): the generator, the history of new frames, the picture of the last prepareAdaptive.
	bool buildAdaptive(std::string *error); // the textures for the frame size; the shaders are compiled ahead
	void stopAdaptive();
	void probeRow(ID3D11Texture2D *source, uint64_t tag);
	FrameGenerator generator_;
	std::array<OwnTexture, kAdaptiveHistory> history_;
	std::array<uint64_t, kAdaptiveHistory> history_ids_{};
	ID3D11ShaderResourceView *adaptive_view_ = nullptr; // not owned: a history view, the generator's output or frame_view_
	ID3D11Texture2D *adaptive_raw_ = nullptr;           // the real frame it shows (screenshots); null for a made frame
	bool adaptive_wanted_ = false;                      // survives a rebuild of the device: built again with the first ring
	std::string adaptive_error_;
	uint32_t adaptive_epoch_ = 0;
	struct Probe {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> staging; // one row
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		UINT width = 0;
		uint64_t tag = 0;
		bool pending = false;
	};
	std::array<Probe, 16> probes_;
	int probe_row_ = -1;

	// Scaling: the chain owns the bilinear shader of before plan 7 and every filter. Released before the device.
	ScalingChain chain_;
	ScalingFilter scaling_used_ = ScalingFilter::Bilinear;
	bool scaling_fell_back_ = false;
	std::vector<std::pair<ScalingFilter, std::string>> scaling_failures_; // reported by present(), taken by takeScalingFailure
	void noteScalingFailure(ScalingFilter filter, const std::string &text);

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_;
	Microsoft::WRL::ComPtr<IDXGISwapChain2> swap2_;
	UINT last_displayed_count_ = 0; // PresentCount of the last reported display time
	UINT last_present_count_ = 0;   // the swap chain's count of the last successful present(); 0: unknown
	HANDLE waitable_ = nullptr; // owned: closed in releaseAll
	void setupPacing();         // latency 1 and the waitable handle; after creating or resizing the swap chain
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, kRingSlots> ring_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> frame_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> frame_view_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> captured_; // staging copy of the back buffer (checks, screenshots)
	Microsoft::WRL::ComPtr<ID3D11Texture2D> captured_raw_; // staging copy of the frame shown (screenshots)
	uint32_t frame_w_ = 0;
	uint32_t frame_h_ = 0;
	uint32_t back_w_ = 0;
	uint32_t back_h_ = 0;
	bool have_frame_ = false;
	bool tearing_ = false;
	UINT swap_flags_ = 0;
};

} // namespace yavcu
```

  `src/output/d3d11_presenter.cpp`:
  - In `releaseAll()`, after the repeat detection lines of Task 5:
    ```cpp
    	stopAdaptive(); // adaptive_wanted_ stays: openRing builds it again for the new device
    	for (Probe &p : probes_)
    		p = Probe{};
    ```
  - At the end of `init()`, after Task 5's `if (detectionWanted()) detector_.start(...)` line: `if (adaptive_wanted_) generator_.start(device_.Get(), context_.Get()); // compiled ahead; the textures come with the first ring`
  - In `openRing()`, inside `if (new_size) { ... }`, after Task 5's lines:
    ```cpp
    		adaptive_view_ = nullptr; // it pointed at textures of the old size
    		adaptive_raw_ = nullptr;
    		if (adaptive_wanted_) {
    			std::string text;
    			if (!buildAdaptive(&text)) {
    				adaptive_wanted_ = false;
    				adaptive_error_ = text;
    				stopAdaptive();
    			}
    		}
    ```
  - In `present()`, the line `ID3D11ShaderResourceView *view = params.generated && between_view_ ? between_view_.Get() : frame_view_.Get();` becomes:
    ```cpp
    		ID3D11ShaderResourceView *view = params.adaptive && adaptive_view_      ? adaptive_view_
    						 : params.generated && between_view_ ? between_view_.Get()
    										     : frame_view_.Get();
    ```
    and the raw copy block (`captured_raw_.Reset(); if (params.capture_raw && have_frame_ && frame_) { ... }`) becomes:
    ```cpp
    	captured_raw_.Reset();
    	// The frame shown as the capture source delivered it: with Adaptive the kept frame the present shows (a screenshot is
    	// served only at a present of a real frame), otherwise the copy this presenter draws from.
    	ID3D11Texture2D *raw_source = params.adaptive ? adaptive_raw_ : frame_.Get();
    	if (params.capture_raw && have_frame_ && raw_source) {
    		D3D11_TEXTURE2D_DESC desc;
    		raw_source->GetDesc(&desc);
    		desc.BindFlags = 0;
    		desc.MiscFlags = 0;
    		desc.Usage = D3D11_USAGE_STAGING;
    		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    		if (SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, &captured_raw_)))
    			context_->CopyResource(captured_raw_.Get(), raw_source);
    	}
    ```
  - After `repeatFigures` (Task 5), add:

```cpp
std::string D3D11Presenter::frameGenerationError() const
{
	if (!fg_error_.empty())
		return fg_error_;
	if (!adaptive_error_.empty())
		return adaptive_error_;
	if (adaptive_wanted_ && !generator_.error().empty())
		return "The frame generator could not be built: " + generator_.error();
	if (adaptive_wanted_ && !detector_.error().empty())
		return "The repeat detection could not be built: " + detector_.error();
	return std::string();
}

void D3D11Presenter::setAdaptive(bool on)
{
	adaptive_error_.clear();
	if (!on) {
		adaptive_wanted_ = false;
		stopAdaptive();
		return;
	}
	if (adaptive_wanted_)
		return; // on already
	adaptive_wanted_ = true;
	std::string text;
	if (!buildAdaptive(&text)) {
		adaptive_error_ = text;
		adaptive_wanted_ = false;
		stopAdaptive();
	}
}

bool D3D11Presenter::buildAdaptive(std::string *error)
{
	if (!device_)
		return true; // built by init() and the first ring
	generator_.start(device_.Get(), context_.Get()); // nothing new when started for this device already
	detector_.start(device_.Get(), context_.Get());
	if (!frame_w_)
		return true; // the textures come with the first ring, when the frame size is known
	if (!generator_.resize(frame_w_, frame_h_, error) || !ensurePrevious(error))
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = frame_w_;
	td.Height = frame_h_;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	for (OwnTexture &t : history_) {
		t = OwnTexture{};
		HRESULT hr = device_->CreateTexture2D(&td, nullptr, &t.texture);
		if (SUCCEEDED(hr))
			hr = device_->CreateShaderResourceView(t.texture.Get(), nullptr, &t.srv);
		if (FAILED(hr))
			return Fail(error, "Could not create a texture of the frame history", hr);
	}
	history_ids_ = {};
	adaptive_view_ = nullptr;
	adaptive_raw_ = nullptr;
	++adaptive_epoch_;
	return true;
}

void D3D11Presenter::stopAdaptive()
{
	generator_.release();
	for (OwnTexture &t : history_)
		t = OwnTexture{};
	history_ids_ = {};
	adaptive_view_ = nullptr;
	adaptive_raw_ = nullptr;
	if (!detectionWanted()) {
		detector_.release();
		previous_ = OwnTexture{};
		have_previous_ = false;
		repeat_compared_ = false;
	}
}

bool D3D11Presenter::adaptiveReady() const
{
	return adaptive_wanted_ && generator_.ready() && detector_.ready() && history_[0].texture && previous_.texture;
}

bool D3D11Presenter::keepNewFrame(uint64_t id)
{
	if (!adaptiveReady() || !have_frame_)
		return false;
	const size_t slot = (size_t)(id % kAdaptiveHistory);
	context_->CopyResource(history_[slot].texture.Get(), frame_.Get());
	history_ids_[slot] = id;
	if (probe_row_ >= 0)
		probeRow(history_[slot].texture.Get(), id | kProbeFrameTag);
	return true;
}

bool D3D11Presenter::prepareAdaptive(const AdaptiveShow &show, uint64_t probe_tag)
{
	// The newest picture as it is, unless the decision names kept frames that are still in the history.
	adaptive_view_ = frame_view_.Get();
	adaptive_raw_ = frame_.Get();
	bool ok = show.kind == AdaptiveKind::Nothing;
	ID3D11Texture2D *shown = frame_.Get();
	const size_t slot_a = (size_t)(show.a % kAdaptiveHistory);
	const size_t slot_b = (size_t)(show.b % kAdaptiveHistory);
	if (show.kind != AdaptiveKind::Nothing && adaptiveReady() && history_ids_[slot_a] == show.a && history_ids_[slot_b] == show.b) {
		if (show.kind == AdaptiveKind::Real) {
			adaptive_view_ = history_[slot_a].srv.Get();
			adaptive_raw_ = history_[slot_a].texture.Get();
			shown = adaptive_raw_;
			ok = true;
		} else {
			// One motion field per pair: the pair's key is the same for every frame made between them.
			const uint64_t pair_key = (show.a << 32) | (show.b & 0xffffffffull);
			if (generator_.makeFrame(history_[slot_a].srv.Get(), history_[slot_b].srv.Get(), pair_key, (float)show.t)) {
				adaptive_view_ = generator_.output();
				adaptive_raw_ = nullptr;
				shown = generator_.outputTexture();
				ok = true;
			}
		}
	}
	if (probe_tag && probe_row_ >= 0)
		probeRow(shown, probe_tag);
	return ok;
}

void D3D11Presenter::setRowProbe(int row)
{
	probe_row_ = row;
	if (row < 0)
		for (Probe &p : probes_)
			p.pending = false; // nobody reads them any more
}

void D3D11Presenter::probeRow(ID3D11Texture2D *source, uint64_t tag)
{
	if (probe_row_ < 0 || !source || (uint32_t)probe_row_ >= frame_h_)
		return;
	D3D11_TEXTURE2D_DESC desc;
	source->GetDesc(&desc);
	for (Probe &p : probes_) {
		if (p.pending)
			continue;
		if (!p.staging || p.format != desc.Format || p.width != desc.Width) {
			D3D11_TEXTURE2D_DESC sd = {};
			sd.Width = desc.Width;
			sd.Height = 1;
			sd.MipLevels = 1;
			sd.ArraySize = 1;
			sd.Format = desc.Format;
			sd.SampleDesc.Count = 1;
			sd.Usage = D3D11_USAGE_STAGING;
			sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			p.staging.Reset();
			if (FAILED(device_->CreateTexture2D(&sd, nullptr, &p.staging)))
				return;
			p.format = desc.Format;
			p.width = desc.Width;
		}
		const D3D11_BOX box = {0, (UINT)probe_row_, 0, desc.Width, (UINT)probe_row_ + 1, 1};
		context_->CopySubresourceRegion(p.staging.Get(), 0, 0, 0, 0, source, 0, &box);
		p.tag = tag;
		p.pending = true;
		return;
	}
	// Every probe still waits for its read-back: this row is not read.
}

bool D3D11Presenter::takeRowProbe(RowProbe *probe)
{
	for (Probe &p : probes_) {
		if (!p.pending)
			continue;
		D3D11_MAPPED_SUBRESOURCE mapped;
		const HRESULT hr = context_->Map(p.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
		if (hr == DXGI_ERROR_WAS_STILL_DRAWING)
			continue;
		p.pending = false;
		if (FAILED(hr))
			continue;
		probe->tag = p.tag;
		probe->edge_x = RisingEdge(static_cast<const uint8_t *>(mapped.pData), p.width, 1, kBarLevel);
		context_->Unmap(p.staging.Get(), 0);
		return true;
	}
	return false;
}
```

- [ ] **Step 8: The output stage's declaration.** Replace the whole content of `src/output/output_stage.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "core/adaptive.h"
#include "core/crop.h"
#include "core/frame_message.h"
#include "core/frame_stats.h"
#include "core/framegen.h"
#include "core/pace_catch_up.h"
#include "core/pace_trace.h"
#include "core/scaling.h"
#include "output/presenter.h"

namespace yavcu {

// Owns the output thread: waits for frames, copies each one out of the shared
// ring and presents it. All presenter calls happen on that thread while it runs.
// When presenting or a rebuild fails, the thread keeps trying to build the
// presenter again, at most once a second, until it works or the stage stops.
class OutputStage {
public:
	OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter);
	~OutputStage();

	bool start(void *hwnd, std::string *error);
	// Waits for the output thread while letting messages sent to this thread's windows through,
	// so a window call on the output thread cannot deadlock against it.
	void stop();

	void resize(uint32_t width, uint32_t height); // new picture area in pixels
	void requestRedraw();
	void setKeepAspect(bool keep);
	// The crop and the VSync choice, from any thread; the output thread applies them with the next present.
	// With frame generation active VSync is on whatever the choice.
	void setCrop(const Crop &crop);
	void setVsync(bool on);
	// Video > Scaling (core/scaling.h), from any thread; applied with the next present (a redraw is asked for).
	void setScaling(const ScalingChoice &choice);
	// Checks: the scaling filter (an int value of ScalingFilter; -1 none) fails every time the presenter builds it, through
	// the normal failure path, also after a rebuild of the output, until this is called with -1. Calling it with -1 only
	// stops failing filters that are chosen later: a filter that has already failed stays on Bilinear until the output is
	// built again (rebuild()), which makes the chain try every filter afresh.
	void failScalingFilterForCheck(int filter);
	// The graphics-card time of the scaling draws (off by default): while on, the presenter times each present's scaling
	// draws and stats() has the time (StatsSnapshot::scaling_ms, scaling_timed); off, it begins, ends and polls no timing
	// query, allocates nothing for timing, and stats() has no time ("--" in the texts). The filter in use, the fallback
	// flag and the failed filters are reported either way. From any thread; changing it starts the measured figures again.
	void setScalingTiming(bool on);
	// Checks (plan 8): the presenter compares each picture with the one before it (repeat detection) and stats() counts the
	// figures (StatsSnapshot::repeat_*). From any thread; turning it on starts the counts again. Adaptive compares anyway.
	void setRepeatFigures(bool on);
	void rebuild(); // tears the presenter down and builds it again on the same window

	// Frame generation, asked for from any thread and applied by the output thread. AmdX2: AMD's x2 as before plan 8, each
	// new source frame presented twice, the in-between frame, then the frame (the presenter's frame-latency wait before each
	// present puts them one vertical blank apart). Adaptive (plan 8): the program's own generator to target_fps (0: the
	// monitor's refresh rate): the output presents once per monitor refresh and shows the game's timeline late by D
	// (core/adaptive.h). Active only while the presenter's generator runs (Adaptive: its shaders compiled and its textures
	// made); the error is the reason it could not start or stopped (empty otherwise). Called again with Adaptive while
	// Adaptive is on, it changes only the target.
	void setGeneration(GenerationKind kind, int target_fps);
	// AMD's x2 on or off: setGeneration(on ? AmdX2 : Off, 0), as before plan 8.
	void setFrameGeneration(bool on);
	bool frameGenerationActive() const { return fg_on_; }
	std::string frameGenerationError() const;
	// The graphics-card time of the program's own generator (off by default), like setScalingTiming: while on, each made frame
	// is timed and stats() has the time (StatsSnapshot::generator_ms, generator_timed); off, no timing query is used. From any
	// thread; changing it starts the measured times again.
	void setGeneratorTiming(bool on);

	// Display timing (checks and measurements; off by default): while on, the output thread asks the
	// presenter every 2 ms which present has reached the screen, and stats() has the display figures
	// (StatsSnapshot::display_*). Off, it asks nothing and wakes only for frames and requests. Turning it
	// on (also when it is on already) starts the display figures again from nothing.
	void setDisplayTiming(bool on);

	// Checks: asks the output thread to copy the back buffer of the next new source frame it presents
	// (not a plain redraw) and waits for it, at most timeout_ms. Like stop(), the wait lets messages
	// sent to this thread's windows through and holds no lock the output thread needs. False when the
	// stage is not running, no such frame was presented in time, or the copy failed.
	bool captureFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height, uint32_t timeout_ms);

	// Screenshots: what one capture request asks for and gives back. The processed picture is the back buffer of
	// captureFrame (as drawn in the picture area: cropped, scaled, with the black around it); the raw picture is the
	// frame the output draws from, as the capture source delivered it, at its full size, before the crop, the scaling
	// and frame generation (8-bit B, G, R, A, the alpha opaque). Both are taken at the same present, so they show the
	// same source frame. With Adaptive the present is one that shows a real frame (the timeline gives the next real frame
	// instead of a frame between while a request waits).
	struct FrameCapture {
		bool want_processed = false;
		bool want_raw = false;
		std::vector<uint8_t> processed; // set when want_processed and the capture succeeded
		uint32_t processed_width = 0;
		uint32_t processed_height = 0;
		std::vector<uint8_t> raw; // set when want_raw and the capture succeeded
		uint32_t raw_width = 0;
		uint32_t raw_height = 0;
	};
	// Like captureFrame, for the pictures `capture` asks for; the same rules: served only on a new source frame that is
	// really presented (never an in-between frame), a timeout withdraws the request, the wait holds no lock the output
	// thread needs. False when nothing was asked for, the stage is not running, no such frame was presented in time, or a
	// copy failed.
	bool captureFrames(FrameCapture *capture, uint32_t timeout_ms);

	// Checks (plan 8): what Adaptive did, recorded while setAdaptiveRecording is on (at most kAdaptiveRecords of each; later
	// ones are not recorded). probe_row >= 0 also reads that row of each kept frame and of each present's picture (before
	// the scaling) and records the test pattern's bar there (RisingEdge of the green channel at kBarLevel; -1 when not found
	// or not read back yet). Turning it on clears the records.
	static constexpr std::size_t kAdaptiveRecords = 4096;
	struct AdaptiveFrameRecord {
		uint64_t id = 0;
		uint64_t capture_ns = 0;
		double probe_x = -1.0;
	};
	struct AdaptivePresentRecord {
		uint64_t present_ns = 0; // NowNs() after the present call
		uint64_t frame_ns = 0;   // the frame time (TargetFrameTimes)
		AdaptiveKind kind = AdaptiveKind::Nothing;
		uint64_t a = 0;
		uint64_t b = 0;
		uint64_t a_capture_ns = 0;
		uint64_t b_capture_ns = 0;
		uint64_t moment_ns = 0;
		double t = 0.0;
		bool hitch = false;
		bool new_picture = false; // the picture differs from the previous present's
		bool generating = false;
		double delay_ms = 0.0;    // D at this present
		uint64_t tag = 0;         // the probe's tag; 0: no probe (the same picture again)
		double probe_x = -1.0;
	};
	struct AdaptiveRecords {
		std::vector<AdaptiveFrameRecord> frames;
		std::vector<AdaptivePresentRecord> presents;
	};
	void setAdaptiveRecording(bool on, int probe_row);
	AdaptiveRecords adaptiveRecords() const;

	// The most recent failure text of init, openRing, resize or present; empty when the last of
	// these operations succeeded.
	std::string lastError() const;
	// Set before start(). Called once per new failure text: on the output thread while it runs, and by
	// start() on the calling thread when start() fails (the output thread is not running then).
	void setLog(std::function<void(const std::string &)> log);

	StatsSnapshot stats() const;
	// Checks: NowNs() of the first new frame presented since start(); 0 before it.
	uint64_t firstPresentNs() const { return first_present_ns_; }
	// Checks: the median interval between the capture timestamps of the last kIntervals frames taken
	// from the source (presented or dropped); 0 before two frames. The source's own frame rate,
	// unaffected by frames lost on the way.
	uint64_t captureIntervalNs() const;
	// Checks and diagnostics: the pacing trace, one record per source frame presented while display timing
	// was on (newest kPaceRecords at most), oldest first; setDisplayTiming(true) clears it. A record's screen
	// times are filled in as the presenter reports them, so the newest records may not have them yet.
	// Only the checks read it, but it is recorded in normal use too: the advanced status bar turns display
	// timing on (and restarts it every 2 seconds), so the ring (kPaceRecords records, about 1.1 MB) is
	// allocated and written then, at the cost of one lock per present and per 2 ms poll. (Adaptive's presents
	// are not traced: they are not source frames.)
	std::vector<PaceRecord> paceTrace() const;
	const char *apiName() const { return presenter_->apiName(); }
	IPresenter &presenter() { return *presenter_; } // direct calls only after stop()

private:
	void run();
	void openCurrentRing();
	void addDropped(uint64_t count);
	void noteResult(bool ok, const std::string &failure); // output thread
	// Output thread, after presenting a new frame: `taken` is what that present was asked to copy (kCaptureProcessed,
	// kCaptureRaw).
	void finishCapture(bool presented, uint8_t taken);
	static constexpr uint8_t kCaptureProcessed = 1;
	static constexpr uint8_t kCaptureRaw = 2;
	// Output thread: asks for the newest shown present. A real present that was recorded gives the display
	// rule of the catch-up its leg (present end to screen); `statistics` (display timing on) also passes the
	// present to the statistics and the trace.
	void pollDisplayed(bool statistics);
	void updateRefreshPeriod(); // output thread: the monitor's refresh period for the display rule, at most once a second
	// Output thread, only while display timing is on: the pacing trace (see paceTrace). The newest record is
	// the one of the source frame being presented.
	void tracePush(const PaceRecord &record);
	void tracePresent(uint32_t index, const PacePresent &present); // sets the newest record's present
	void traceLeftOut();                                          // the newest record: its in-between frame was left out
	void traceDiscardNewest();                                    // the frame was not presented after all
	void traceDisplayed(uint32_t present_count, uint64_t display_ns);
	// Output thread, plan 8: the steps of the loop that run() calls in turn.
	void applyGenerationRequest(bool needs_rebuild); // a new setGeneration: the presenter switched
	void applyCheckSwitches(bool needs_rebuild);     // repeat figures, generator timing, row probe
	void prepareChosenScaling();                     // compile ahead of the chosen filter (Task 2)
	void updateGenerationState();                    // fg_on_, the error, Adaptive running or not
	void afterAcquire(const FrameMessage &frame);    // repeat figures; Adaptive's picture
	void adaptivePicture(const FrameMessage &frame, const BlockDiffFigures &figures, bool compared);
	bool adaptivePresent(uint64_t woke_ns, bool display_timing); // false when the present failed
	void takeScalingResults(const PresentParams &params, bool ok); // a present's scaling failures, filter and time
	void takeRowProbes();

	IFrameSource &source_;
	std::unique_ptr<IPresenter> presenter_;
	std::thread thread_;
	void *hwnd_ = nullptr;
	void *wake_ = nullptr; // auto-reset event: resize, redraw, rebuild, stop
	std::atomic<bool> running_{false};
	std::atomic<bool> redraw_{false};
	std::atomic<bool> rebuild_requested_{false};
	std::atomic<bool> keep_aspect_{true};
	std::atomic<bool> vsync_{true};
	std::mutex crop_mutex_;
	Crop crop_; // under crop_mutex_
	std::mutex scaling_mutex_;
	ScalingChoice scaling_; // under scaling_mutex_
	std::atomic<int> scaling_fail_for_check_{-1};
	std::atomic<bool> scaling_timing_{false};
	std::atomic<bool> repeat_figures_{false};
	bool repeat_figures_applied_ = false; // output thread: what the presenter was last told
	std::atomic<int> fg_kind_{0};         // GenerationKind of the last setGeneration
	std::atomic<int> adaptive_target_fps_{0};
	std::atomic<bool> fg_on_{false};
	std::atomic<uint32_t> fg_request_{0}; // counts setGeneration calls
	uint32_t fg_applied_request_ = 0;    // output thread: the last request passed to the presenter
	GenerationKind applied_kind_ = GenerationKind::Off; // output thread: what the presenter was last switched to
	std::string fg_error_seen_;  // output thread: the last presenter error passed on
	std::string fg_error_;       // under error_mutex_
	std::atomic<uint64_t> pending_size_{0}; // (width << 32) | height; 0 = none
	std::atomic<bool> display_timing_{false};
	// Adaptive (plan 8), output thread.
	bool adaptive_wanted_ = false;  // asked for: the presenter builds its generator
	bool adaptive_running_ = false; // the generator is ready: the output presents once per refresh
	uint32_t adaptive_epoch_ = 0;   // IPresenter::adaptiveEpoch when the timeline last started
	AdaptiveTimeline timeline_;
	TargetFrameTimes frame_times_;
	AdaptiveShow show_;             // the last decision
	bool have_show_ = false;
	uint64_t adaptive_next_id_ = 1; // the next new frame's id
	uint64_t present_serial_ = 0;   // the tag of the last decision's probe
	uint32_t pictures_since_present_ = 0;
	uint64_t last_pickup_ns_ = 0;   // the last acquired picture's pickup
	std::atomic<bool> generator_timing_{false};
	bool generator_timing_applied_ = false;
	std::atomic<int> probe_row_{-1};
	int probe_row_applied_ = -1;
	std::atomic<bool> adaptive_recording_{false};
	mutable std::mutex records_mutex_;
	AdaptiveRecords records_; // under records_mutex_
	// Output thread: the presenter's count and the pickup time of the last real frames presented, to find
	// the pickup time of a present when its display time arrives (some refreshes later).
	struct PresentedFrame {
		uint32_t present_count = 0; // 0: empty
		uint64_t pickup_ns = 0;
		uint64_t present_end_ns = 0; // NowNs() when its present call returned; 0 for Adaptive's (no display leg)
		bool from_pair = false;      // it followed its own in-between frame (its present had a wait before it that blocked on that one)
	};
	std::array<PresentedFrame, 16> presented_frames_{};
	std::size_t presented_frames_next_ = 0;
	// Output thread: decides when a source frame that is behind is presented without its in-between frame.
	PaceCatchUp catch_up_;
	uint64_t published_wasted_ = 0; // the catch-up's figures as last passed to the statistics
	uint64_t published_limit_ns_ = 0;
	uint64_t published_display_wasted_ = 0;
	uint64_t published_display_limit_ns_ = 0;
	uint64_t published_display_off_since_ns_ = 0;
	uint64_t refresh_period_ns_ = 0;      // the monitor's refresh period (0: not known); output thread
	uint64_t next_refresh_check_ns_ = 0;  // output thread: 0 asks again at once (after a rebuild or resize)
	void resetCatchUp();   // output thread: catch_up_.reset(), figures passed on
	void publishCatchUp(bool force = false); // output thread: passes the catch-up's skips that did not hold and limits to the statistics
	static constexpr std::size_t kPaceRecords = 8192;
	mutable std::mutex pace_mutex_;
	std::vector<PaceRecord> pace_ring_; // under pace_mutex_: kPaceRecords entries once the first record is pushed
	std::size_t pace_next_ = 0;         // under pace_mutex_: where the next record goes
	std::size_t pace_count_ = 0;        // under pace_mutex_: records held, at most kPaceRecords
	mutable std::mutex stats_mutex_;
	FrameStats stats_;
	static constexpr std::size_t kIntervals = 256;
	std::array<uint64_t, kIntervals> intervals_{}; // under stats_mutex_: capture timestamp deltas
	std::size_t intervals_next_ = 0;               // under stats_mutex_
	uint64_t last_capture_ts_ = 0;                 // output thread
	std::atomic<uint64_t> first_present_ns_{0};
	mutable std::mutex error_mutex_;
	std::string last_error_; // under error_mutex_
	std::function<void(const std::string &)> log_; // set before start (see setLog)
	std::string logged_error_; // output thread: the last text passed to log_
	uint32_t opened_generation_ = 0; // output thread
	int prepared_scaling_ = -1; // output thread: the filter last passed to IPresenter::prepareScaling; -1 after a build of the output

	// captureFrame: the caller asks under capture_mutex_ and waits on capture_done_event_; the output
	// thread checks the atomic flag, copies the back buffer, and answers under the mutex. The flag is
	// only changed under the mutex and is true exactly while a request is open (capture_wanted_ != 0).
	void *capture_done_event_ = nullptr; // auto-reset
	std::atomic<bool> capture_requested_{false};
	std::atomic<uint8_t> capture_what_{0}; // the open request's pictures (kCapture...); set before capture_requested_
	std::mutex capture_mutex_;
	uint64_t capture_serial_ = 0;   // under capture_mutex_: the last request made
	uint64_t capture_wanted_ = 0;   // under capture_mutex_: the open request, 0 = none
	uint64_t capture_answered_ = 0; // under capture_mutex_: the request the result belongs to
	bool capture_ok_ = false;       // under capture_mutex_
	std::vector<uint8_t> capture_pixels_; // under capture_mutex_
	uint32_t capture_width_ = 0;    // under capture_mutex_
	uint32_t capture_height_ = 0;   // under capture_mutex_
	std::vector<uint8_t> capture_raw_pixels_; // under capture_mutex_
	uint32_t capture_raw_width_ = 0;  // under capture_mutex_
	uint32_t capture_raw_height_ = 0; // under capture_mutex_
};

} // namespace yavcu
```

- [ ] **Step 9: The output stage's definitions.** In `src/output/output_stage.cpp`:
  - In `start()`, after `prepared_scaling_ = -1; ...` (Task 2): `adaptive_running_ = false; // starts again once the presenter's generator is ready` and `have_show_ = false;`.
  - Replace `setFrameGeneration` with:

```cpp
void OutputStage::setGeneration(GenerationKind kind, int target_fps)
{
	adaptive_target_fps_ = target_fps;
	fg_kind_ = (int)kind;
	++fg_request_;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::setFrameGeneration(bool on)
{
	setGeneration(on ? GenerationKind::AmdX2 : GenerationKind::Off, 0);
}

void OutputStage::setGeneratorTiming(bool on)
{
	if (generator_timing_.exchange(on) == on)
		return;
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.restartGeneratorTime();
	}
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::setAdaptiveRecording(bool on, int probe_row)
{
	if (on) {
		std::lock_guard<std::mutex> lock(records_mutex_);
		records_.frames.clear();
		records_.presents.clear();
	}
	probe_row_ = on ? probe_row : -1;
	adaptive_recording_ = on;
	SetEvent(static_cast<HANDLE>(wake_));
}

OutputStage::AdaptiveRecords OutputStage::adaptiveRecords() const
{
	std::lock_guard<std::mutex> lock(records_mutex_);
	return records_;
}
```

  - Replace the whole function `run()` with:

```cpp
void OutputStage::run()
{
	bool needs_rebuild = false;
	uint64_t next_rebuild_ns = 0;
	bool wait_failure_logged = false;
	{
		// The statistics carry the catch-up's limits from the start (0 would read as "not running").
		updateRefreshPeriod();
		publishCatchUp(true);
	}
	while (running_) {
		// With display timing on, the thread also wakes every 2 ms to ask for the newest shown present: the
		// presenter knows only the newest, and one is shown per monitor refresh at most. The present loop below
		// asks as well, after each wait and each present, because those can block for a refresh. A present
		// whose time is still not seen is counted in display_missed.
		// While Adaptive runs (plan 8) the thread presents once per monitor refresh: it also waits on the swap chain's
		// frame-latency object and presents when that is signalled, and it takes each new frame as it comes, for the
		// timeline (not to present it on its own). Without that object it presents at every wake-up (Present then waits for
		// the refresh). Off and x2 wait as before.
		const bool display_timing = display_timing_;
		const bool adaptive = adaptive_running_;
		HANDLE pace = adaptive ? static_cast<HANDLE>(presenter_->paceHandle()) : nullptr;
		HANDLE handles[3] = {static_cast<HANDLE>(source_.frameEvent()), static_cast<HANDLE>(wake_), pace};
		const DWORD timeout = adaptive ? (pace ? 100 : 0) : (display_timing ? 2 : 100);
		const DWORD waited = WaitForMultipleObjects(pace ? 3 : 2, handles, FALSE, timeout);
		if (waited == WAIT_FAILED) {
			if (!wait_failure_logged && log_)
				log_("The output thread could not wait for frames (Windows error " +
				     std::to_string(GetLastError()) + ").");
			wait_failure_logged = true;
			Sleep(100); // poll instead of spinning
		}
		if (!running_)
			break;
		const uint64_t woke_ns = NowNs();
		const bool refresh_due = adaptive && (!pace || waited == WAIT_OBJECT_0 + 2);
		if (display_timing)
			pollDisplayed(true);

		bool draw = redraw_.exchange(false);
		const uint64_t size = pending_size_.exchange(0);
		if (rebuild_requested_.exchange(false)) {
			needs_rebuild = true;
			next_rebuild_ns = 0; // a requested rebuild runs at once
		}
		if (needs_rebuild) {
			// init also takes the window's current size, so a pending resize is not needed.
			const uint64_t now = NowNs();
			if (now >= next_rebuild_ns) {
				if (!running_)
					break; // stopping: skip window work the stopping thread would wait for
				next_rebuild_ns = now + kRebuildIntervalNs;
				std::string error;
				const bool ok = presenter_->init(hwnd_, &error);
				const uint64_t rebuild_took_ns = NowNs() - now;
				if (rebuild_took_ns >= kSlowCallNs && log_)
					log_("The output's rebuild took " + std::to_string(rebuild_took_ns / 1'000'000ull) + " ms.");
				noteResult(ok, error.empty() ? std::string("Could not build the Direct3D 11 output again.")
							     : error);
				if (ok) {
					needs_rebuild = false;
					opened_generation_ = 0; // the new device opens the ring again
					prepared_scaling_ = -1; // the new device compiles the chosen filter again
					presented_frames_ = {}; // and its swap chain counts its presents from the start
					resetCatchUp();         // the lags of the old output say nothing about the new one
					next_refresh_check_ns_ = 0; // the window may be on another monitor now
					{
						std::lock_guard<std::mutex> lock(stats_mutex_);
						stats_.forgetLastDisplayed();
					}
					draw = true;
				}
			}
		} else if (size) {
			if (!running_)
				break;
			const uint32_t width = (uint32_t)(size >> 32);
			const uint32_t height = (uint32_t)size;
			next_refresh_check_ns_ = 0; // a resized window may have moved to another monitor
			const bool ok = presenter_->resize(width, height);
			noteResult(ok, "Could not resize the picture to " + std::to_string(width) + "x" +
					       std::to_string(height) + ".");
			draw = true;
		}
		applyGenerationRequest(needs_rebuild);
		applyCheckSwitches(needs_rebuild);
		if (!needs_rebuild)
			prepareChosenScaling();

		// Take the newest frame; older ones that queued up are counted as dropped. Every popped
		// frame is counted exactly once: presented, or dropped.
		FrameMessage message, newest;
		uint64_t popped = 0;
		// Capture timestamp deltas of this wake-up (usually one; a longer backlog keeps its first 16).
		std::array<uint64_t, 16> deltas{};
		std::size_t delta_count = 0;
		while (source_.pop(&message)) {
			newest = message;
			++popped;
			if (last_capture_ts_ && message.capture_ts_ns > last_capture_ts_ && delta_count < deltas.size())
				deltas[delta_count++] = message.capture_ts_ns - last_capture_ts_;
			last_capture_ts_ = message.capture_ts_ns;
		}
		if (delta_count) {
			std::lock_guard<std::mutex> lock(stats_mutex_);
			for (std::size_t i = 0; i < delta_count; ++i) {
				intervals_[intervals_next_] = deltas[i];
				intervals_next_ = (intervals_next_ + 1) % kIntervals;
			}
		}
		bool new_frame = false;
		uint64_t popped_ns = 0;   // for the lag of the frame (catch-up) and the pacing trace
		uint64_t acquired_ns = 0; // the same
		if (popped) {
			popped_ns = NowNs();
			if (popped > 1)
				addDropped(popped - 1);
			if (!needs_rebuild) {
				if (newest.ring_generation != opened_generation_)
					openCurrentRing();
				new_frame = newest.ring_generation == opened_generation_ &&
					    presenter_->acquire(newest.slot);
			}
			acquired_ns = NowNs();
			if (new_frame)
				draw = true;
			else
				addDropped(1);
		}

		updateGenerationState();
		if (new_frame)
			afterAcquire(newest);
		takeRowProbes();

		if (adaptive_running_) {
			// Adaptive: one present per monitor refresh, whatever came in meanwhile.
			if (refresh_due && !needs_rebuild && !adaptivePresent(woke_ns, display_timing))
				needs_rebuild = true;
			updateRefreshPeriod(); // after the present: its cost counts as no frame's lag
			continue;
		}

		if (!draw || needs_rebuild) {
			updateRefreshPeriod(); // idle: its cost counts as no frame's lag
			continue;
		}
		// With frame generation a new source frame is presented twice: the in-between frame, then the frame
		// itself. The swap chain has three buffers and a maximum frame latency of 1, and waitForPace blocks
		// before each present until the previous one has been taken, so the two presents reach the screen
		// one vertical blank apart instead of queueing back to back.
		const uint32_t shown = new_frame ? std::max<uint32_t>(1, presenter_->displayFrames()) : 1;
		// A source frame without an in-between frame says nothing about being behind: start counting again.
		if (new_frame && shown != 2)
			resetCatchUp();
		// How many presents this source frame gets: `shown`, or 1 when it is behind and its in-between frame is
		// left out (decided after the first wait, below).
		uint32_t planned = shown;
		bool left_out = false;
		bool left_out_by_display = false; // left out by the display rule (else by a lag rule)
		// The time from a real present's end to the screen is watched for the display rule of the catch-up while
		// the frame has an in-between frame (with generation, the polls below and the recording of the real
		// present with its end time), whether or not display timing is on. Everything that feeds the
		// statistics and the trace stays tied to display timing.
		const bool poll_display = display_timing || shown == 2;
		// The pacing trace: one record per new source frame, pushed now and completed present by present.
		const bool trace = new_frame && display_timing;
		if (trace) {
			PaceRecord record;
			record.pickup_ns = newest.pickup_ns;
			record.capture_ts_ns = newest.capture_ts_ns;
			record.popped_ns = popped_ns;
			record.acquired_ns = acquired_ns;
			record.frames = std::min<uint32_t>(shown, 2);
			record.dropped_before = (uint32_t)(popped - 1);
			tracePush(record);
		}
		uint32_t presents_done = 0;
		for (uint32_t index = 0; index < planned && running_; ++index) {
			const uint64_t present_start_ns = NowNs();
			// The wait is never skipped, whatever the VSync choice. The frame-latency object is a semaphore:
			// every completed present releases one signal and every wait consumes one. A present without a
			// wait leaves a signal behind, and from then on every wait returns at once, so the two presents
			// of a generated pair would be queued back to back. With VSync off the wait costs nothing, as it
			// returns at once whenever the previous frame has been taken.
			const bool vsync = vsync_ || shown > 1;
			const bool paced = presenter_->waitForPace(100);
			const uint64_t wait_end_ns = NowNs();
			if (!paced) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onPaceTimeout();
			}
			// The path carries a backlog that nothing removes while every refresh is used by a pair of presents:
			// when this source frame has waited, or the compositor holds a frame more than it should (the
			// display rule, see PaceCatchUp), present only its real frame, which frees one refresh. The
			// display rule exists because of a measurement of 2026-11-15 (MiSTer picture, 60 Hz): the time from a
			// real present's end to the screen was 33.0 ms (2 refreshes) in every console-off run and became
			// 49.6 ms (3 refreshes) in a console-on run, with nothing different on this side (same waits, same
			// present times, a lag under 1 ms): the compositor held one frame more, and as a present arrives at
			// every refresh nothing drained it. Its cause is not known, only its effect. The wait's poll comes
			// first: it may bring the leg of an earlier present that decides this.
			if (poll_display)
				pollDisplayed(display_timing); // the wait may have taken a refresh: ask before and after the present too
			if (index == 0 && new_frame && shown == 2) {
				PaceSkipReason why = PaceSkipReason::None;
				const bool skip = catch_up_.onFrame(
					PaceLagNs(newest.pickup_ns, wait_end_ns, popped_ns, acquired_ns), wait_end_ns, &why);
				publishCatchUp();
				if (skip) {
					planned = 1;
					left_out = true;
					left_out_by_display = why == PaceSkipReason::Display;
					if (trace)
						traceLeftOut();
				}
			}
			const bool generated = index + 1 < planned;
			PresentParams params;
			params.keep_aspect = keep_aspect_;
			params.vsync = vsync;
			{
				std::lock_guard<std::mutex> lock(crop_mutex_);
				params.crop = crop_;
			}
			{
				std::lock_guard<std::mutex> lock(scaling_mutex_);
				params.scaling = scaling_;
			}
			params.scaling_fail_for_check = scaling_fail_for_check_;
			params.scaling_timing = scaling_timing_;
			params.generated = generated;
			const uint8_t capture_taken = new_frame && !generated && capture_requested_ ? capture_what_.load() : (uint8_t)0;
			params.capture = (capture_taken & kCaptureProcessed) != 0;
			params.capture_raw = (capture_taken & kCaptureRaw) != 0;
			const bool ok = presenter_->present(params);
			const uint64_t present_took_ns = NowNs() - present_start_ns;
			if (present_took_ns >= kSlowCallNs && log_)
				log_("Presenting a frame took " + std::to_string(present_took_ns / 1'000'000ull) +
				     " ms (the wait for the swap chain included).");
			takeScalingResults(params, ok);
			// Recorded before the poll below: a frame shown in between is matched with its pickup time.
			if (ok && new_frame && !generated && poll_display) {
				const uint32_t count = presenter_->lastPresentCount();
				if (count) {
					presented_frames_[presented_frames_next_] = {count, newest.pickup_ns, present_start_ns + present_took_ns, planned == 2};
					presented_frames_next_ = (presented_frames_next_ + 1) % presented_frames_.size();
				}
			}
			if (trace && index < 2) {
				PacePresent traced;
				traced.wait_start_ns = present_start_ns;
				traced.wait_end_ns = wait_end_ns;
				traced.wait_timed_out = !paced;
				traced.present_end_ns = present_start_ns + present_took_ns;
				traced.present_count = ok ? presenter_->lastPresentCount() : 0;
				traced.generated = generated;
				tracePresent(index, traced); // before the poll below, which may report this very present
			}
			if (poll_display)
				pollDisplayed(display_timing);
			if (capture_taken)
				finishCapture(ok, capture_taken);
			const uint64_t now = NowNs();
			if (new_frame) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				if (!ok) {
					stats_.onDropped(1); // the loop breaks after a failed present: once per new frame
				} else if (generated) {
					stats_.onGeneratedPresent(now, presenter_->lastGenerateMs());
				} else {
					stats_.onPresent(newest.pickup_ns, now);
					if (left_out)
						stats_.onGenerationSkip(left_out_by_display);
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
			++presents_done;
		}
		if (trace && presents_done < planned)
			traceDiscardNewest(); // a present failed or the stage is stopping: not a whole source frame
		updateRefreshPeriod(); // after the presents of a frame: its cost counts as no frame's lag
	}
	fg_on_ = false;
}
```

  (Compared with the function before this task: the wait has the third handle only while Adaptive runs; the generation request, the compile ahead (Task 2) and the repeat switch (Task 5) moved into `applyGenerationRequest`, `prepareChosenScaling` and `applyCheckSwitches`; `fg_on_` and the error into `updateGenerationState`; Task 5's repeat figures into `afterAcquire`; the scaling block after `present()` into `takeScalingResults`, unchanged; the Adaptive branch is new. Nothing else changed.)

  - Add after `run()`:

```cpp
void OutputStage::applyGenerationRequest(bool needs_rebuild)
{
	const uint32_t request = fg_request_;
	if (request == fg_applied_request_ || needs_rebuild)
		return;
	fg_applied_request_ = request;
	const GenerationKind kind = (GenerationKind)fg_kind_.load();
	if (kind == GenerationKind::Adaptive && applied_kind_ == GenerationKind::Adaptive)
		return; // only the target changed: the next present uses it
	applied_kind_ = kind;
	fg_error_seen_.clear(); // a repeated identical error is passed on and logged again
	resetCatchUp();        // frame generation is switched: start again
	{
		std::lock_guard<std::mutex> lock(error_mutex_);
		fg_error_.clear();
	}
	if (kind != GenerationKind::Adaptive)
		presenter_->setAdaptive(false);
	std::string text;
	presenter_->setFrameGeneration(kind == GenerationKind::AmdX2, &text); // the error is read in updateGenerationState
	if (kind == GenerationKind::Adaptive)
		presenter_->setAdaptive(true);
	adaptive_wanted_ = kind == GenerationKind::Adaptive;
	if (!adaptive_wanted_)
		adaptive_running_ = false;
}

void OutputStage::applyCheckSwitches(bool needs_rebuild)
{
	if (needs_rebuild)
		return;
	// Repeat figures (checks, Task 5): the presenter compares the pictures while they are asked for.
	const bool repeat = repeat_figures_;
	if (repeat != repeat_figures_applied_) {
		presenter_->setRepeatDetection(repeat);
		repeat_figures_applied_ = repeat;
	}
	const bool timing = generator_timing_;
	if (timing != generator_timing_applied_) {
		presenter_->setGeneratorTiming(timing);
		generator_timing_applied_ = timing;
	}
	const int row = probe_row_;
	if (row != probe_row_applied_) {
		presenter_->setRowProbe(row);
		probe_row_applied_ = row;
	}
}

void OutputStage::prepareChosenScaling()
{
	// Compile ahead (Task 2): the chosen scaling filter's shaders are built on the chain's worker thread when the filter is
	// chosen and after every build of the output, so that no present waits for a compiler.
	ScalingFilter chosen = ScalingFilter::Bilinear;
	{
		std::lock_guard<std::mutex> lock(scaling_mutex_);
		chosen = scaling_.filter;
	}
	if ((int)chosen != prepared_scaling_) {
		presenter_->prepareScaling(chosen);
		prepared_scaling_ = (int)chosen;
	}
}

void OutputStage::updateGenerationState()
{
	// Adaptive runs once the presenter's generator, repeat detector and history are ready. A new start, or a history made
	// again (a new frame size, a new device), starts its timeline again.
	const bool ready = adaptive_wanted_ && presenter_->adaptiveReady();
	const uint32_t epoch = presenter_->adaptiveEpoch();
	if (ready && (!adaptive_running_ || epoch != adaptive_epoch_)) {
		timeline_.reset();
		frame_times_.reset();
		have_show_ = false;
		pictures_since_present_ = 0;
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.restartAdaptive();
	}
	adaptive_running_ = ready;
	adaptive_epoch_ = epoch;
	fg_on_ = presenter_->frameGenerationOn() || adaptive_running_;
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

void OutputStage::afterAcquire(const FrameMessage &frame)
{
	last_pickup_ns_ = frame.pickup_ns;
	++pictures_since_present_;
	BlockDiffFigures figures;
	const bool compared = presenter_->repeatFigures(&figures);
	if (compared && (repeat_figures_applied_ || adaptive_running_)) {
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.onRepeatFigures(figures);
	}
	if (adaptive_running_)
		adaptivePicture(frame, figures, compared);
}

void OutputStage::adaptivePicture(const FrameMessage &frame, const BlockDiffFigures &figures, bool compared)
{
	const uint64_t arrival_ns = NowNs();
	timeline_.onPicture(frame.capture_ts_ns, frame.pickup_ns, arrival_ns);
	// A picture with nothing to compare with (the first) is a new frame.
	const bool repeat = compared && IsRepeat(figures);
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.onAdaptivePicture(repeat);
	}
	if (repeat)
		return; // set aside: the timeline shows the game's new frames only
	const uint64_t id = adaptive_next_id_++;
	if (!presenter_->keepNewFrame(id))
		return;
	timeline_.onNewFrame(id, frame.capture_ts_ns, arrival_ns);
	if (adaptive_recording_) {
		std::lock_guard<std::mutex> lock(records_mutex_);
		if (records_.frames.size() < kAdaptiveRecords)
			records_.frames.push_back(AdaptiveFrameRecord{id, frame.capture_ts_ns, -1.0});
	}
}

bool OutputStage::adaptivePresent(uint64_t woke_ns, bool display_timing)
{
	const double hz = refresh_period_ns_ ? 1e9 / (double)refresh_period_ns_ : 0.0;
	const double fps = EffectiveTargetFps(adaptive_target_fps_, hz);
	bool new_slot = false;
	const uint64_t frame_ns = frame_times_.onRefresh(woke_ns, fps, hz, &new_slot);
	bool new_picture = false;
	bool made = false;
	uint64_t tag = 0;
	if (new_slot || !have_show_) {
		// A waiting screenshot asks for a real frame.
		const AdaptiveShow show = timeline_.decide(frame_ns, (uint64_t)kGeneratorAllowanceNs, capture_requested_.load());
		new_picture = !have_show_ || show.kind != show_.kind || show.a != show_.a || show.b != show_.b || show.t != show_.t ||
			      (show.kind == AdaptiveKind::Nothing && pictures_since_present_ > 0);
		show_ = show;
		have_show_ = true;
		tag = ++present_serial_;
		const bool prepared = presenter_->prepareAdaptive(show_, adaptive_recording_ ? tag : 0);
		made = prepared && show_.kind == AdaptiveKind::Between;
	}
	pictures_since_present_ = 0;
	PresentParams params;
	params.keep_aspect = keep_aspect_;
	params.vsync = true; // frame generation always presents with VSync
	{
		std::lock_guard<std::mutex> lock(crop_mutex_);
		params.crop = crop_;
	}
	{
		std::lock_guard<std::mutex> lock(scaling_mutex_);
		params.scaling = scaling_;
	}
	params.scaling_fail_for_check = scaling_fail_for_check_;
	params.scaling_timing = scaling_timing_;
	params.adaptive = true;
	// A screenshot is served at a present that shows a real frame (never a made one).
	const uint8_t capture_taken =
		show_.kind != AdaptiveKind::Between && capture_requested_ ? capture_what_.load() : (uint8_t)0;
	params.capture = (capture_taken & kCaptureProcessed) != 0;
	params.capture_raw = (capture_taken & kCaptureRaw) != 0;
	const uint64_t present_start_ns = NowNs();
	const bool ok = presenter_->present(params);
	const uint64_t present_took_ns = NowNs() - present_start_ns;
	if (present_took_ns >= kSlowCallNs && log_)
		log_("Presenting a frame took " + std::to_string(present_took_ns / 1'000'000ull) +
		     " ms (the wait for the swap chain included).");
	takeScalingResults(params, ok);
	// The present's pickup time: when the moment it shows was picked up (the newest picture's own before the first new frame).
	const uint64_t pickup_ns = show_.kind == AdaptiveKind::Nothing ? last_pickup_ns_ : timeline_.pickupOf(show_.moment_ns);
	if (ok && display_timing) {
		// Matched with its screen time later; no end time: the catch-up's display rule does not watch Adaptive.
		const uint32_t count = presenter_->lastPresentCount();
		if (count) {
			presented_frames_[presented_frames_next_] = {count, pickup_ns, 0, false};
			presented_frames_next_ = (presented_frames_next_ + 1) % presented_frames_.size();
		}
	}
	if (display_timing)
		pollDisplayed(true);
	if (capture_taken)
		finishCapture(ok, capture_taken);
	double gpu_ms = 0.0;
	const bool timed = ok && generator_timing_applied_ && presenter_->takeGeneratorTime(&gpu_ms);
	const uint64_t now = NowNs();
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		if (ok)
			stats_.onAdaptivePresent(now, pickup_ns, made, new_picture, (uint64_t)timeline_.delayNs());
		// Not when the timing was switched off meanwhile: setGeneratorTiming(false) has forgotten the times already.
		if (timed && generator_timing_)
			stats_.onGeneratorTime(gpu_ms);
		stats_.setAdaptiveFigures(timeline_.realFps(), (uint64_t)timeline_.delayNs(), timeline_.generating(),
					  timeline_.hitches());
	}
	if (ok && adaptive_recording_) {
		AdaptivePresentRecord r;
		r.present_ns = now;
		r.frame_ns = frame_ns;
		r.kind = show_.kind;
		r.a = show_.a;
		r.b = show_.b;
		r.a_capture_ns = show_.a_capture_ns;
		r.b_capture_ns = show_.b_capture_ns;
		r.moment_ns = show_.moment_ns;
		r.t = show_.t;
		r.hitch = new_slot && show_.hitch;
		r.new_picture = new_picture;
		r.generating = show_.generating;
		r.delay_ms = (double)timeline_.delayNs() / 1e6;
		r.tag = tag;
		std::lock_guard<std::mutex> lock(records_mutex_);
		if (records_.presents.size() < kAdaptiveRecords)
			records_.presents.push_back(r);
	}
	if (ok && first_present_ns_ == 0)
		first_present_ns_ = now;
	// A failed present usually means the graphics device was reset or removed: rebuild.
	noteResult(ok, "Could not present the picture (the graphics device may have been reset).");
	if (ok)
		logged_error_.clear();
	return ok;
}

void OutputStage::takeScalingResults(const PresentParams &params, bool ok)
{
	if (!ok)
		return;
	// A filter that could not be built: logged, and counted for the window's one-time message box.
	ScalingFilter failed_filter = ScalingFilter::Bilinear;
	std::string failed_text;
	while (presenter_->takeScalingFailure(&failed_filter, &failed_text)) {
		if (log_)
			log_("The scaling filter " + std::string(FilterInfo(failed_filter).name) +
			     " could not be built; Bilinear is used instead. " + failed_text);
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.onScalingFailed(failed_filter);
	}
	ScalingFilter timed_filter = ScalingFilter::Bilinear;
	double gpu_ms = 0.0;
	const bool timed = params.scaling_timing && presenter_->takeScalingTime(&timed_filter, &gpu_ms);
	std::lock_guard<std::mutex> lock(stats_mutex_);
	stats_.onScalingUsed(presenter_->scalingFilterUsed(), presenter_->scalingFellBack());
	// Not when the timing was switched off meanwhile: setScalingTiming(false) has forgotten the times already.
	if (timed && scaling_timing_)
		stats_.onScalingTime(timed_filter, gpu_ms);
}

void OutputStage::takeRowProbes()
{
	RowProbe probe;
	while (presenter_->takeRowProbe(&probe)) {
		std::lock_guard<std::mutex> lock(records_mutex_);
		if (probe.tag & kProbeFrameTag) {
			const uint64_t id = probe.tag & ~kProbeFrameTag;
			for (auto it = records_.frames.rbegin(); it != records_.frames.rend(); ++it)
				if (it->id == id) {
					it->probe_x = probe.edge_x;
					break;
				}
		} else {
			for (auto it = records_.presents.rbegin(); it != records_.presents.rend(); ++it)
				if (it->tag == probe.tag) {
					it->probe_x = probe.edge_x;
					break;
				}
		}
	}
}
```

  Remove the member `fg_wanted_` from any remaining use in the file (its uses were in the old `setFrameGeneration` and `run()`, both replaced).

- [ ] **Step 10: Build and run everything.** `.\build.bat`. Expected as in the Commands section; the unit tests pass (the four new `frame_stats_adaptive_*` tests among them); every older self-test line passes as before (the x2 frame generation section's lines included: its path did not change); the new section has `Adaptive was active N ms after it was asked for`, the four scenario lines with their figures, and these lines passing: for 20, 30 and the uneven 24 fps game the real rate (within 1), one frame per refresh, frames made, the bar within 1 pixel of its place; at 60 Hz the even steps of 8 and 12 pixels; the generator's time at most 8 ms; the hitch held and D grown by at least 30 ms. Paste every line of the section into the report, and the self-test's total time (the report's start and end, or the ctest time): **if it is above 100 s, report it** (the ctest limit stays 120 s; the controller decides). **If a judged line fails: stop and report its figures; do not change a limit or the timeline's rules.**

- [ ] **Step 11: Commit.**

```powershell
git add -A
git commit -m @'
Adaptive frame generation on the output thread: repeats set aside, the timeline late by D, one frame per refresh to the target

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

### Task 7: The window

**Files:**
- Create: `src/ui/target_frame_rate_dialog.h`, `src/ui/target_frame_rate_dialog.cpp`, `src/app/ui_check_adaptive.cpp`
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt` (add `ui/target_frame_rate_dialog.h ui/target_frame_rate_dialog.cpp` after `ui/scale_factor_dialog.h ui/scale_factor_dialog.cpp`; add `app/ui_check_adaptive.cpp` after `app/ui_check_scaling.cpp`)

**Interfaces:**
- Consumes: `FrameGenMode::Adaptive`, `Settings::framegen_target_fps`, `framegen_adaptive_notice_shown`, `AdaptiveMessage`, `TargetFrameRateMessage`, `AdaptiveNoticeText`, `AdaptiveGeneratorText`, `ValidTargetFps`, `kTargetFpsMin`, `kTargetFpsMax`, `AdaptiveAudioDelayMs` (Task 1); `GenerationKind`, `OutputStage::setGeneration`, `setGeneratorTiming`, `StatsSnapshot::adaptive_real_fps`, `adaptive_shown_fps`, `adaptive_delay_ms`, `generator_ms`, `generator_timed` (Task 6).
- Produces:
  - `class TargetFrameRateDialog : public QDialog` with `TargetFrameRateDialog(int target_fps, QWidget *parent)` and `int targetFps() const` (0: the monitor's refresh rate); object names `targetMonitor`, `targetCustom` (radio buttons), `targetFps` (spin box).
  - Menu object names: `frameGen3` (Adaptive), `targetFrameRate`.
  - `MainWindow`: `void applyTargetFpsForCheck(int target_fps)`, `void setGeneratorTimingForCheck(bool on)`; the status field reads `Frame gen: adaptive` while Adaptive runs; the Gen figure is `AdaptiveGeneratorText(...)` then.
  - UI check: `void uicheck::CheckAdaptive(MainWindow &window);`, `void uicheck::CheckAdaptiveRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);`.

- [ ] **Step 1: Write the failing UI check section.** `src/app/ui_check_adaptive.cpp` (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QActionGroup>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QWidget>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/adaptive.h"
#include "core/settings.h"
#include "core/status_text.h"
#include "ui/main_window.h"
#include "ui/target_frame_rate_dialog.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {

// The notices recorded from position `from` on that contain `text`.
int NoticesWith(const MainWindow &window, int from, const QString &text)
{
	const QStringList notices = window.noticesForCheck();
	int n = 0;
	for (int i = from; i < notices.size(); ++i)
		n += notices[i].contains(text) ? 1 : 0;
	return n;
}

double ScreenHz(const MainWindow &window)
{
	return window.screen() ? window.screen()->refreshRate() : 0.0;
}

// The advanced status bar's sixth text, the Gen figure; empty while the bar is off.
QString GenFigure(const MainWindow &window)
{
	const QStringList t = window.advancedStatusTexts();
	return t.size() == 12 ? t[5] : QString();
}

// The widgets of `visual` in the order Tab reaches them from the first one.
QList<QWidget *> TabChain(const QList<QWidget *> &visual)
{
	QList<QWidget *> chain;
	QWidget *w = visual.first();
	for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
		if (visual.contains(w) && !chain.contains(w))
			chain << w;
	return chain;
}

} // namespace

void CheckAdaptive(MainWindow &window)
{
	// The submenu: Off, Auto, Always x2, Adaptive, a separator, Target Frame Rate...
	QMenu *framegen = window.findChild<QMenu *>(QStringLiteral("frameGen"));
	Check(framegen != nullptr, "Video > Frame Generation exists");
	if (!framegen)
		return;
	const QStringList expected = {QStringLiteral("&Off"), QStringLiteral("&Auto (x2 when the capture is at most half the monitor rate)"),
				      QStringLiteral("Always &x2"), QStringLiteral("A&daptive (to the target frame rate)"),
				      QStringLiteral("&Target Frame Rate...")};
	const QStringList entries = EntryTexts(*framegen);
	Line(QStringLiteral("Frame Generation entries: %1").arg(WithoutAmpersand(entries).join(QStringLiteral(" | "))));
	Check(entries == expected, "Frame Generation holds Off, Auto, Always x2, Adaptive and Target Frame Rate..., with the design's "
				   "access keys");
	const QList<QAction *> actions = framegen->actions();
	Check(actions.size() == 6 && actions[4]->isSeparator(), "a separator stands between Adaptive and Target Frame Rate...");
	QStringList keys;
	Check(UniqueKeys(entries, &keys), "every Frame Generation entry has an access key and no two share one (D for Adaptive, T for "
					  "Target Frame Rate...)");
	Line(QStringLiteral("Frame Generation access keys: %1").arg(keys.join(QStringLiteral(", "))));
	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *adaptive = window.findChild<QAction *>(QStringLiteral("frameGen3"));
	QAction *target = window.findChild<QAction *>(QStringLiteral("targetFrameRate"));
	Check(off && adaptive && target && adaptive->isCheckable() && adaptive->actionGroup() &&
		      adaptive->actionGroup() == off->actionGroup() && adaptive->actionGroup()->isExclusive(),
	      "Adaptive (frameGen3) is a tick entry of the same exclusive group as Off, Auto and Always x2; Target Frame Rate... is "
	      "targetFrameRate");
	if (!off || !adaptive || !target)
		return;
	Check(window.settings().framegen_target_fps == 0 && !window.settings().framegen_adaptive_notice_shown,
	      "the target starts at the monitor's refresh rate and the Adaptive notice has not been shown");

	// Adaptive chosen: the message, the setting, the tick and the notice, recorded once (no box opens in a check's window).
	const int notices_before = (int)window.noticesForCheck().size();
	const QString notice = QString::fromStdString(AdaptiveNoticeText());
	window.clearMessagesForCheck();
	adaptive->trigger();
	const QString message = QString::fromStdString(AdaptiveMessage(0, ScreenHz(window)));
	Line(QStringLiteral("Adaptive chosen: messages \"%1\", Adaptive notices %2")
		     .arg(window.messagesForCheck().join(QStringLiteral(" | ")))
		     .arg(NoticesWith(window, notices_before, notice)));
	Check(window.messagesForCheck() == QStringList({message}), QStringLiteral("choosing Adaptive shows the message \"%1\"").arg(message));
	Check(window.settings().framegen_mode == FrameGenMode::Adaptive && adaptive->isChecked(),
	      "choosing Adaptive sets the setting and ticks the entry");
	Check(NoticesWith(window, notices_before, notice) == 1 && window.settings().framegen_adaptive_notice_shown,
	      "the first Adaptive records the notice \"Adaptive frame generation adds delay: ...\" once and sets its flag");

	// Running on the 30 fps test pattern (every picture new): the generator starts, the field and the Gen figure follow.
	int ready_ms = -1;
	for (int waited = 0; waited <= 8000; waited += 50) {
		if (window.frameGenerationActive()) {
			ready_ms = waited;
			break;
		}
		RunFor(50);
	}
	Line(QStringLiteral("Adaptive active %1 ms after it was chosen (-1: not within 8 s); error \"%2\"")
		     .arg(ready_ms)
		     .arg(window.frameGenerationError()));
	Check(ready_ms >= 0, "Adaptive frame generation starts on the test pattern (its shaders compiled ahead) within 8 seconds");
	QAction *advanced = window.findChild<QAction *>(QStringLiteral("advancedStatus"));
	Check(advanced != nullptr, "View > Advanced Status Bar exists");
	if (advanced)
		advanced->trigger();
	RunFor(3000);
	const QStringList status = window.statusTexts();
	const QString gen = GenFigure(window);
	Line(QStringLiteral("with Adaptive: status field \"%1\", Gen figure \"%2\"").arg(status.size() == 6 ? status[2] : QString(), gen));
	Check(status.size() == 6 && status[2] == QStringLiteral("Frame gen: adaptive"), "the frame generation field reads \"Frame gen: adaptive\"");
	const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("^Gen (\\d+) to (\\d+) fps (\\d+\\.\\d ms|--)$")).match(gen);
	Check(m.hasMatch() && m.captured(1).toInt() >= 28 && m.captured(1).toInt() <= 32,
	      "the Gen figure reads \"Gen <real> to <shown> fps <time>\", the real rate being the test pattern's 30 fps (within 2)");
	if (advanced)
		advanced->trigger(); // the bar off again, as the next section expects
	RunFor(200);

	// Off and Adaptive again: no second notice.
	off->trigger();
	RunFor(300);
	adaptive->trigger();
	RunFor(300);
	Check(NoticesWith(window, notices_before, notice) == 1, "the Adaptive notice is recorded once only");

	// The Target Frame Rate dialog, built as the window builds it and inspected without exec() or activation.
	{
		TargetFrameRateDialog dialog(0, &window);
		QRadioButton *monitor = dialog.findChild<QRadioButton *>(QStringLiteral("targetMonitor"));
		QRadioButton *custom = dialog.findChild<QRadioButton *>(QStringLiteral("targetCustom"));
		QSpinBox *fps = dialog.findChild<QSpinBox *>(QStringLiteral("targetFps"));
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		const bool found = monitor && custom && fps && ok && cancel;
		Check(found && dialog.windowTitle() == QStringLiteral("Target Frame Rate"),
		      "the Target Frame Rate dialog has its title, Monitor's refresh rate, Custom, the number field, OK and Cancel");
		if (found) {
			QLabel *label = nullptr;
			for (QLabel *l : dialog.findChildren<QLabel *>())
				if (l->buddy() == fps)
					label = l;
			Check(monitor->text() == QStringLiteral("Monitor's &refresh rate") && custom->text() == QStringLiteral("&Custom") && label &&
				      label->text() == QStringLiteral("&Frames per second:"),
			      "Monitor's refresh rate, Custom and Frames per second have their texts with access keys");
			Check(fps->accessibleName().contains(QStringLiteral("Frames per second")) &&
				      fps->accessibleDescription() == QStringLiteral("Enabled when Custom is chosen."),
			      "the number field's accessible name contains its label \"Frames per second\", its description says when it is enabled");
			QStringList dialog_keys;
			Check(label && UniqueKeys({monitor->text(), custom->text(), label->text()}, &dialog_keys),
			      "the Target Frame Rate dialog's access keys are unique");
			Line(QStringLiteral("Target Frame Rate dialog access keys: %1").arg(dialog_keys.join(QStringLiteral(", "))));
			Check(fps->minimum() == kTargetFpsMin && fps->maximum() == kTargetFpsMax && fps->singleStep() == 1 && fps->value() == 60,
			      "the number field ranges from 30 to 240 and shows 60 while the target is the monitor's rate");
			Check(monitor->isChecked() && !custom->isChecked() && !fps->isEnabled() && dialog.focusWidget() == monitor &&
				      dialog.targetFps() == 0,
			      "with the monitor's rate in effect, Monitor's refresh rate is chosen and has the focus, and the number field is "
			      "disabled");
			custom->setChecked(true);
			Check(fps->isEnabled() && dialog.targetFps() == 60, "choosing Custom enables the number field");
			fps->setValue(250);
			Check(fps->value() == 240, "the number field does not go above 240");
			Check(TabChain({monitor, custom, fps, ok, cancel}) == QList<QWidget *>({monitor, custom, fps, ok, cancel}),
			      "the Target Frame Rate dialog's tab order is Monitor's refresh rate, Custom, Frames per second, OK, Cancel");
			Check(ok->isDefault(), "OK is the Target Frame Rate dialog's default button (Enter accepts, Esc cancels)");
		}
		TargetFrameRateDialog custom_dialog(72, &window);
		QRadioButton *custom2 = custom_dialog.findChild<QRadioButton *>(QStringLiteral("targetCustom"));
		QSpinBox *fps2 = custom_dialog.findChild<QSpinBox *>(QStringLiteral("targetFps"));
		Check(custom2 && fps2 && custom2->isChecked() && fps2->isEnabled() && fps2->value() == 72 &&
			      custom_dialog.focusWidget() == custom2 && custom_dialog.targetFps() == 72,
		      "with a custom target of 72 in effect, Custom is chosen and has the focus, and the field shows 72");
	}

	// Applied through the window: the messages and the setting.
	window.clearMessagesForCheck();
	window.applyTargetFpsForCheck(72);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Target frame rate: 72 fps")}) &&
		      window.settings().framegen_target_fps == 72,
	      "a target of 72 shows the message \"Target frame rate: 72 fps\" and is in the settings");
	window.clearMessagesForCheck();
	window.applyTargetFpsForCheck(0);
	const QString monitor_message = QString::fromStdString(TargetFrameRateMessage(0, ScreenHz(window)));
	Check(window.messagesForCheck() == QStringList({monitor_message}) && window.settings().framegen_target_fps == 0,
	      QStringLiteral("the monitor's rate shows the message \"%1\" and is in the settings").arg(monitor_message));

	// The settings, with Adaptive, a target and the notice's flag, survive a save and a load unchanged. (A test-pattern window
	// does not write its settings file, so the round trip is made here.)
	window.applyTargetFpsForCheck(90);
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
		Settings loaded;
		const bool saved = dir.isValid() && SaveSettings(path, window.settings());
		const bool read = saved && LoadSettings(path, &loaded) == LoadResult::Loaded;
		Line(QStringLiteral("settings round trip: mode %1, target %2, Adaptive notice shown %3")
			     .arg(QString::fromLatin1(FrameGenModeName(loaded.framegen_mode)))
			     .arg(loaded.framegen_target_fps)
			     .arg(check::YesNo(loaded.framegen_adaptive_notice_shown)));
		Check(read && loaded == window.settings() && loaded.framegen_mode == FrameGenMode::Adaptive &&
			      loaded.framegen_target_fps == 90 && loaded.framegen_adaptive_notice_shown,
		      "the window's settings, Adaptive and its target included, survive a save and a load unchanged");
	}

	// Back to the defaults, so later sections are not affected.
	window.applyTargetFpsForCheck(0);
	off->trigger();
	RunFor(800);
	window.clearMessagesForCheck();
	Check(window.settings().framegen_mode == FrameGenMode::Off && window.settings().framegen_target_fps == 0 &&
		      !window.frameGenerationActive() && window.statusTexts().size() == 6 &&
		      window.statusTexts()[2] == QStringLiteral("Frame gen: off"),
	      "Off ends Adaptive: the settings end with frame generation off and the monitor's rate, the field reads \"Frame gen: off\"");
}

void CheckAdaptiveRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	// A window started with Adaptive and a target saved (as a saved yavcu.ini gives them) ticks Adaptive and keeps the target;
	// the notice, shown before, is not shown again.
	Settings with = settings;
	with.window_geometry.clear();
	with.framegen_mode = FrameGenMode::Adaptive;
	with.framegen_target_fps = 90;
	with.framegen_adaptive_notice_shown = true;
	MainWindow fifth(engine, with, QString(), folder, true, true);
	fifth.show();
	RunFor(800);
	QAction *adaptive = fifth.findChild<QAction *>(QStringLiteral("frameGen3"));
	Line(QStringLiteral("window started with Adaptive and a target of 90: entry ticked %1, target %2, notices %3")
		     .arg(check::YesNo(adaptive && adaptive->isChecked()))
		     .arg(fifth.settings().framegen_target_fps)
		     .arg(fifth.noticesForCheck().size()));
	Check(adaptive && adaptive->isChecked() && fifth.settings().framegen_mode == FrameGenMode::Adaptive &&
		      fifth.settings().framegen_target_fps == 90 && fifth.noticesForCheck().isEmpty(),
	      "a window started with Adaptive and a target of 90 saved ticks Adaptive, keeps the target and shows no notice");
	fifth.close();
}

} // namespace uicheck
```

  `src/app/ui_check_sections.h`, after `CheckScalingRestored`:

```cpp
// Video > Frame Generation > Adaptive and Target Frame Rate... on the test pattern (plan 8): the entries, their place and
// unique access keys; Adaptive's message, setting and tick; its notice recorded once; Adaptive running (the status field,
// the Gen figure); the dialog's controls, names, range and tab order; the target's messages; the settings' round trip.
// Leaves frame generation off, the monitor's rate as the target and the advanced bar off; the notice's flag stays set.
void CheckAdaptive(MainWindow &window);
// Test-pattern mode, after the check's window closed: a window started with Adaptive and a target ticks Adaptive and keeps
// the target.
void CheckAdaptiveRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);
```

  `src/app/ui_check.cpp`: after `uicheck::CheckScreenshots(engine, window);`: `uicheck::CheckAdaptive(window);` (after Screenshots, before the advanced status bar section: the Video section's count of one recorded notice comes earlier and stays one). After `uicheck::CheckScreenshotKeysRestored(engine, settings, temp.path());`: `uicheck::CheckAdaptiveRestored(engine, settings, temp.path());`. Directly after `window.close();`:

```cpp
	if (!options.live)
		Check(!QFile::exists(temp.filePath("yavcu.ini")),
		      "the check's window saved no settings file (nothing is saved from a check's window)");
```

  Add `app/ui_check_adaptive.cpp` to `src/CMakeLists.txt`. Build the program. Expected: `fatal error C1083: Cannot open include file: 'ui/target_frame_rate_dialog.h'`.

- [ ] **Step 2: The dialog.** `src/ui/target_frame_rate_dialog.h` (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>

class QRadioButton;
class QSpinBox;

// Video > Frame Generation > Target Frame Rate: "Monitor's refresh rate" (the default) or "Custom" with a number of frames
// per second, 30 to 240, enabled only with Custom. OK and Cancel. The pattern of Scale Factor....
class TargetFrameRateDialog : public QDialog {
	Q_OBJECT
public:
	TargetFrameRateDialog(int target_fps, QWidget *parent); // 0: the monitor's refresh rate
	int targetFps() const;                                   // 0 with Monitor's refresh rate, else the number

private:
	QRadioButton *monitor_;
	QRadioButton *custom_;
	QSpinBox *fps_;
};
```

  `src/ui/target_frame_rate_dialog.cpp` (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/target_frame_rate_dialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include "core/adaptive.h"

TargetFrameRateDialog::TargetFrameRateDialog(int target_fps, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Target Frame Rate"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	// The two choices are auto-exclusive radio buttons (same parent); their texts are their accessible names.
	monitor_ = new QRadioButton(tr("Monitor's &refresh rate"), this);
	monitor_->setObjectName(QStringLiteral("targetMonitor"));
	custom_ = new QRadioButton(tr("&Custom"), this);
	custom_->setObjectName(QStringLiteral("targetCustom"));
	layout->addWidget(monitor_);
	layout->addWidget(custom_);
	QFormLayout *form = new QFormLayout();
	fps_ = new QSpinBox(this);
	fps_->setObjectName(QStringLiteral("targetFps"));
	fps_->setRange(yavcu::kTargetFpsMin, yavcu::kTargetFpsMax);
	fps_->setSingleStep(1);
	fps_->setSuffix(tr(" fps"));
	const bool custom = yavcu::ValidTargetFps(target_fps) && target_fps > 0;
	fps_->setValue(custom ? target_fps : 60);
	// The name contains the visible label "Frames per second" (what a screen reader or a speech command goes by).
	fps_->setAccessibleName(tr("Frames per second, custom target frame rate"));
	// It is out of the Tab order while disabled; a screen reader reads why.
	fps_->setAccessibleDescription(tr("Enabled when Custom is chosen."));
	QLabel *label = new QLabel(tr("&Frames per second:"), this);
	label->setBuddy(fps_);
	form->addRow(label, fps_);
	layout->addLayout(form);
	monitor_->setChecked(!custom);
	custom_->setChecked(custom);
	fps_->setEnabled(custom);
	connect(custom_, &QRadioButton::toggled, fps_, &QSpinBox::setEnabled);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(monitor_, custom_);
	setTabOrder(custom_, fps_);
	setTabOrder(fps_, ok);
	setTabOrder(ok, cancel);
	// The first field is the choice in effect.
	(custom ? custom_ : monitor_)->setFocus();
}

int TargetFrameRateDialog::targetFps() const
{
	return custom_->isChecked() ? fps_->value() : 0;
}
```

  Add both files to `src/CMakeLists.txt` as listed above.

- [ ] **Step 3: The window — declarations.** `src/ui/main_window.h`, public, after `applyScaleFactorForCheck`:

```cpp
	// Video > Frame Generation > Target Frame Rate...: what the dialog's OK does (settings, output stage, status bar message,
	// save), for the checks. 0 is the monitor's refresh rate.
	void applyTargetFpsForCheck(int target_fps) { applyTargetFps(target_fps); }
```

  after `setRepeatFiguresForCheck` (Task 5):

```cpp
	// Checks: the program's own generator's graphics-card time (OutputStage::setGeneratorTiming). The window turns it on and
	// off with the advanced status bar, like the scaling timing.
	void setGeneratorTimingForCheck(bool on);
```

  private, replace `void updateFrameGeneration(); ...` and the two members after it with:

```cpp
	void updateFrameGeneration(); // decides, from the mode and the two rates, what frame generation runs; label and audio delay
	void applyAudioDelay(bool force);
	QString frameGenerationText() const;
	// A Frame Generation entry chosen: the setting, the output stage, the message, save, the notices.
	void applyFrameGenMode(yavcu::FrameGenMode mode);
	// Target Frame Rate...'s OK: 0 (the monitor's refresh rate) or 30 to 240.
	void applyTargetFps(int target_fps);
	double monitorHz() const; // the refresh rate of the window's screen; 0 when not known
	bool frame_gen_wanted_ = false;   // the output stage was last asked for frame generation (x2 or Adaptive)
	yavcu::GenerationKind requested_kind_ = yavcu::GenerationKind::Off; // what the output stage was last asked for
	int requested_target_ = 0;        // and Adaptive's target with it
	bool frame_gen_failed_ = false;   // the generator could not run: no new attempt until the mode is changed
```

  (the existing `int applied_audio_delay_ms_` and `bool audio_delay_has_auto_` stay). After `void showFrameGenVsyncNoticeOnce();`:

```cpp
	// Tells the owner once that Adaptive adds delay (Settings::framegen_adaptive_notice_shown). Called from the menu choice
	// only; posted and waiting like the frame generation and VSync notice. In a check's window the text is recorded.
	void showAdaptiveNoticeOnce();
	static QString adaptiveNoticeText();
```

  and after `bool save_failure_pending_ = false; ...`: `bool adaptive_notice_pending_ = false; // the Adaptive notice waits for a moment when it may open`.

- [ ] **Step 4: The window — the menu, the mode and the target.** `src/ui/main_window.cpp`: add `#include "ui/target_frame_rate_dialog.h"` after `#include "ui/sync_offset_dialog.h"` (or with the other dialog includes) and `#include "core/adaptive.h"` with the core includes. In `buildMenus()`, the body of the frame generation choice's lambda (from `settings_.framegen_mode = mode;` to `showFrameGenVsyncNoticeOnce();`) becomes `applyFrameGenMode(mode);`, so the `connect` reads:

```cpp
		connect(choice, &QAction::triggered, this, [this, mode] { applyFrameGenMode(mode); });
```

  and directly after that `for` loop (before `aspect_action_ = video->addAction(...)`):

```cpp
	QAction *adaptive = framegen_menu->addAction(tr("A&daptive (to the target frame rate)"));
	adaptive->setObjectName(QStringLiteral("frameGen3"));
	adaptive->setCheckable(true);
	framegen_group->addAction(adaptive);
	adaptive->setChecked(settings_.framegen_mode == FrameGenMode::Adaptive);
	adaptive->setStatusTip(tr("The program's own frame generator shows the game at the target frame rate, a game frame later."));
	connect(adaptive, &QAction::triggered, this, [this] { applyFrameGenMode(FrameGenMode::Adaptive); });
	framegen_menu->addSeparator();
	QAction *target = framegen_menu->addAction(tr("&Target Frame Rate..."));
	target->setObjectName(QStringLiteral("targetFrameRate"));
	target->setStatusTip(tr("Choose the frame rate Adaptive frame generation shows."));
	connect(target, &QAction::triggered, this, [this] {
		TargetFrameRateDialog dialog(settings_.framegen_target_fps, this);
		if (dialog.exec() != QDialog::Accepted || dialog.targetFps() == settings_.framegen_target_fps)
			return;
		applyTargetFps(dialog.targetFps());
	});
```

  Replace `MainWindow::frameGenerationText()` and `MainWindow::updateFrameGeneration()` with:

```cpp
// The text of the status bar's frame generation field.
QString MainWindow::frameGenerationText() const
{
	if (frame_gen_failed_)
		return QStringLiteral("Frame gen: failed");
	if (frame_gen_wanted_) {
		if (!stage_ || !stage_->frameGenerationActive())
			return QStringLiteral("Frame gen: starting");
		return requested_kind_ == GenerationKind::Adaptive ? QStringLiteral("Frame gen: adaptive") : QStringLiteral("Frame gen: x2");
	}
	return settings_.framegen_mode == FrameGenMode::Auto ? QStringLiteral("Frame gen: auto (idle)")
							     : QStringLiteral("Frame gen: off");
}

double MainWindow::monitorHz() const
{
	const QScreen *current = screen();
	return current ? current->refreshRate() : 0.0;
}

// Called at every poll and when the mode or the target changes: asks the output stage for frame generation when the mode
// and the two rates say so (the capture rate from the capture timestamps, the monitor rate of the screen the window is on):
// AMD's x2 for Auto and Always x2, the program's own generator for Adaptive (with its target). Tells the owner once when it
// could not start, and keeps the field and the audio delay in step.
void MainWindow::updateFrameGeneration()
{
	if (!stage_ || !stage_ok_)
		return;
	const uint64_t interval_ns = stage_->captureIntervalNs();
	const double capture_fps = interval_ns ? 1e9 / (double)interval_ns : 0.0;
	const bool want = !frame_gen_failed_ && FrameGenActive(settings_.framegen_mode, capture_fps, monitorHz());
	const GenerationKind kind = !want ? GenerationKind::Off
				    : settings_.framegen_mode == FrameGenMode::Adaptive ? GenerationKind::Adaptive
											: GenerationKind::AmdX2;
	const int target = kind == GenerationKind::Adaptive ? settings_.framegen_target_fps : 0;
	if (kind != requested_kind_ || target != requested_target_) {
		requested_kind_ = kind;
		requested_target_ = target;
		frame_gen_wanted_ = kind != GenerationKind::Off;
		stage_->setGeneration(kind, target);
	}
	// A generator that could not start (no AMD driver, a shader that does not compile) or stopped: say it once and stop
	// trying until the mode is changed; the picture keeps showing without it, and the saved setting stays.
	const QString error = QString::fromStdString(stage_->frameGenerationError());
	if (frame_gen_wanted_ && !error.isEmpty()) {
		frame_gen_failed_ = true;
		frame_gen_wanted_ = false;
		requested_kind_ = GenerationKind::Off;
		requested_target_ = 0;
		stage_->setGeneration(GenerationKind::Off, 0);
		feedback(tr("Frame generation could not run: %1").arg(error));
	}
	framegen_label_->setText(frameGenerationText());
	applyAudioDelay(false);
}

void MainWindow::applyFrameGenMode(FrameGenMode mode)
{
	settings_.framegen_mode = mode;
	frame_gen_failed_ = false; // a changed mode is a new attempt
	updateFrameGeneration();
	feedback(mode == FrameGenMode::Off      ? tr("Frame generation off")
		 : mode == FrameGenMode::Auto   ? tr("Frame generation automatic")
		 : mode == FrameGenMode::Always ? tr("Frame generation always x2")
						: QString::fromStdString(AdaptiveMessage(settings_.framegen_target_fps, monitorHz())));
	scheduleSave();
	if (mode != FrameGenMode::Off)
		showFrameGenVsyncNoticeOnce();
	if (mode == FrameGenMode::Adaptive)
		showAdaptiveNoticeOnce();
}

void MainWindow::applyTargetFps(int target_fps)
{
	settings_.framegen_target_fps = ValidTargetFps(target_fps) ? target_fps : 0;
	updateFrameGeneration();
	feedback(QString::fromStdString(TargetFrameRateMessage(settings_.framegen_target_fps, monitorHz())));
	scheduleSave();
}
```

  In `applyAudioDelay`, replace

```cpp
	if (generating) {
		const double hz = screen() ? screen()->refreshRate() : 0.0;
		automatic = AutomaticAudioDelayMs(hz);
	}
```

  with

```cpp
	if (generating) {
		// x2: one monitor refresh plus 3 ms. Adaptive (plan 8): its delay D plus half a refresh, following D as it changes
		// (core/adaptive.h; a starting rule that the controller's live measurement replaces).
		const double hz = monitorHz();
		automatic = requested_kind_ == GenerationKind::Adaptive ? AdaptiveAudioDelayMs(stage_->stats().adaptive_delay_ms, hz)
									: AutomaticAudioDelayMs(hz);
	}
```

  and add to the comment above `applyAudioDelay`, after its first sentence: "With Adaptive the automatic part is D plus half a refresh (AdaptiveAudioDelayMs), and it follows D in the same steps of at least 3 ms."

- [ ] **Step 5: The window — the Gen figure, the timing and the notice.** In `buildAdvancedStatusBar()`, the `adv_gen_` line becomes:

```cpp
	adv_gen_ = make(QStringLiteral("Gen off"), QStringLiteral("Gen 9999 to 9999 fps 9999.9 ms"),
			tr("Time the frame generator takes per frame; with Adaptive, the game's real rate and the rate shown first"));
```

  In `updateAdvancedStatus`, the `adv_gen_->setText(...)` line becomes:

```cpp
	// With Adaptive: the game's real rate, the rate shown and the generator's time ("Gen 20 to 60 fps 1.2 ms").
	const bool adaptive_on = generating && requested_kind_ == GenerationKind::Adaptive;
	adv_gen_->setText(QString::fromStdString(adaptive_on ? AdaptiveGeneratorText(s.adaptive_real_fps, s.adaptive_shown_fps,
										     s.generator_ms, s.generator_timed)
							   : GeneratorText(generating, s.generate_ms)));
```

  In `startAdvancedCycle()`, after `stage_->setScalingTiming(true); ...`: `stage_->setGeneratorTiming(true); // the Gen figure's time with Adaptive, measured only while the bar is shown`. In `stopAdvancedCycle()`, after `stage_->setScalingTiming(false);`: `stage_->setGeneratorTiming(false);`. In `closeEvent()`, after `stage_->setScalingTiming(false);`: `stage_->setGeneratorTiming(false);`.

  After `MainWindow::setRepeatFiguresForCheck` (Task 5):

```cpp
void MainWindow::setGeneratorTimingForCheck(bool on)
{
	if (stage_)
		stage_->setGeneratorTiming(on);
}
```

  In `poll()`, the line `if (framegen_notice_pending_ || save_failure_pending_)` becomes `if (framegen_notice_pending_ || save_failure_pending_ || adaptive_notice_pending_)`. In `queueOlderNotices()`, the condition becomes `if (older_notice_queued_ || (!framegen_notice_pending_ && !save_failure_pending_ && !adaptive_notice_pending_))`. In `showOlderNotice()`, after the `else if (framegen_notice_pending_) { ... }` branch:

```cpp
	} else if (adaptive_notice_pending_) {
		adaptive_notice_pending_ = false;
		settings_.framegen_adaptive_notice_shown = true;
		scheduleSave();
		QMessageBox::information(this, tr("Adaptive frame generation"), adaptiveNoticeText());
```

  (the closing `}` of the chain follows as before). After `MainWindow::showFrameGenVsyncNoticeOnce()`:

```cpp
QString MainWindow::adaptiveNoticeText()
{
	return tr("%1\n\nThis message is shown once.").arg(QString::fromStdString(AdaptiveNoticeText()));
}

void MainWindow::showAdaptiveNoticeOnce()
{
	if (settings_.framegen_adaptive_notice_shown || adaptive_notice_pending_)
		return;
	if (checks_only_) {
		settings_.framegen_adaptive_notice_shown = true;
		scheduleSave();
		notices_for_check_ << adaptiveNoticeText();
		return;
	}
	// Posted: the box runs its own event loop, which a menu action's slot must not start. The setting is set when the box
	// opens; it waits while a menu or another box is open, behind the frame generation and VSync notice when both wait.
	adaptive_notice_pending_ = true;
	queueOlderNotices();
}
```

- [ ] **Step 6: Build and run the UI check.** `.\build.bat`. Expected as in the Commands section; the UI check report has the `Frame Generation entries` line (Off | Auto ... | Always x2 | Adaptive (to the target frame rate) | Target Frame Rate...), the access keys (O, A, X, D, T), `Adaptive active N ms after it was chosen`, `with Adaptive: status field "Frame gen: adaptive", Gen figure "Gen 30 to 60 fps ..."` (at 60 Hz), every check of the section passing, `window started with Adaptive and a target of 90: entry ticked yes, target 90, notices 0`, `the check's window saved no settings file` passing, and the older sections passing as before (the Video section's "the notice that frame generation uses VSync was recorded once" too: the Adaptive section runs after it). If `ui` fails only on the known frame-tap line, run it again (up to four runs) and report every run. Paste the section's lines into the report.

- [ ] **Step 7: Commit.**

```powershell
git add -A
git commit -m @'
Video > Frame Generation: Adaptive and Target Frame Rate..., its dialog, messages, one-time notice, Gen figure; UI check

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

### Task 8: x2's catch-up under graphics-card load

**Files:**
- Modify: `src/core/pace_catch_up.h`, `src/core/pace_catch_up.cpp`, `tests/test_pace_catch_up.cpp`, `src/core/frame_stats.h`, `src/core/frame_stats.cpp`, `tests/test_frame_stats.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/app/selftest.cpp`, `src/app/ui_check.cpp`

**Interfaces:**
- Consumes: `PaceCatchUp` (plan 6).
- Produces: `PaceCatchUp::kRepeatWindowNs` (2.5 s), `kMaxBehindIntervalNs` (16 s), `uint64_t repeatedSkips() const`, `uint64_t intervalNs() const`; `FrameStats::setCatchUpRepeated(uint64_t)`, `StatsSnapshot::generation_skips_repeated`.

What was measured (HANDOFF.md, "Frame generation with late frame tap copies"): while other work loaded the graphics card, the 4 ms rule fired each time its one-second lock ended; the four lags after each skip held for a moment, so the look said "held"; the lag came back within the second. One in-between frame left out every second with no lasting gain, "did not hold" stayed at 0 or 1, the limit never rose, and the delay was 52 to 63 ms instead of about 46. The fix judges a skip over a longer stretch: a skip the look judged as held, followed by another small-lag skip within 2.5 s, did not hold after all. Then it counts as not held (in `wastedSkips()` and `repeatedSkips()`), the limit rises by 2 ms (up to 12 ms) for the frames after this skip, and the shortest time between two small-lag skips doubles (up to 16 s). This skip itself is made. `reset()` puts the time back to 1 s. The 12 ms rule and the display rule are unchanged. The self-test's median lag line keeps its meaning and stays as it is (the median lag below the rule's own current limit); an information line beside it prints the median against the starting 4 ms. The delay under load is measured again by the controller (Task 9).

Existing tests and the new rule: the only existing test with a held skip followed by another small-lag skip within 2.5 s is `catch_up_after_the_second_the_four_lags_must_still_be_in_a_row`; its last assertion (the skip is made) still holds, because the skip that judges its predecessor is made with the limit it was decided by. No existing test changes.

- [ ] **Step 1: The evidence: a failing test of the pattern, with today's interface.** Append to `tests/test_pace_catch_up.cpp`:

```cpp
TEST(catch_up_backs_off_when_its_skips_repeat_every_second)
{
	// Graphics-card load (2026-11-15): the lag stays above the limit (6 ms); a skip helps for one frame (2 ms), then the lag
	// comes back. The rule fired every 1.03 s with no lasting gain, and its look said "held" each time.
	Run r;
	bool just_skipped = false;
	int skips = 0;
	uint64_t last_skip_ns = 0;
	const uint64_t start = r.now;
	while (r.now < start + 10 * kSecond) {
		const uint64_t at = r.now;
		const bool skip = r.frame(just_skipped ? 2 * kMs : 6 * kMs);
		just_skipped = skip;
		if (skip) {
			++skips;
			last_skip_ns = at;
		}
	}
	std::printf("    the pattern: %d skips in 10 s, the last at %.2f s, %llu did not hold, limit %.0f ms\n", skips,
		    (double)(last_skip_ns - start) / 1e9, (unsigned long long)r.catch_up.wastedSkips(),
		    (double)r.catch_up.limitNs() / 1e6);
	CHECK(skips <= 3);
	CHECK(r.catch_up.wastedSkips() >= 2u);
	CHECK(r.catch_up.limitNs() > 6 * kMs);
	CHECK(last_skip_ns < start + 5 * kSecond); // it stopped leaving frames out
}
```

  (add `#include <cstdio>` after `#include "check.h"`). Fast unit loop with the filter `catch_up`. Expected: `[FAIL] catch_up_backs_off_when_its_skips_repeat_every_second` with the line `the pattern: 10 skips in 10 s, the last at 9.3... s, 0 did not hold, limit 4 ms` (about ten skips, a second apart; every other `catch_up_*` test `[PASS]`). Paste the line into the report: it is the evidence that the rule as it is fires once a second with no gain in this pattern.

- [ ] **Step 2: The rule.** `src/core/pace_catch_up.h`: after the comment block and constants of the small-lag rule (after `static constexpr uint64_t kBehindIntervalNs = 1'000'000'000;`):

```cpp
	// The longer look (plan 8). Under graphics-card load (2026-11-15) the small-lag rule fired about once a second, the four
	// lags after each skip held for a moment (so the look said "held"), and the lag came back within the second: one
	// in-between frame left out every second with no lasting gain, and the self-check did not see it. So a skip that the look
	// judged as held, followed by another small-lag skip within kRepeatWindowNs, did not hold after all: it counts in
	// wastedSkips() and repeatedSkips(), the limit rises by kLimitStepNs (up to kFarBehindNs) for the frames after the second
	// skip, and the shortest time between two small-lag skips doubles (from kBehindIntervalNs up to kMaxBehindIntervalNs).
	// The second skip itself is made. reset() puts the time back to kBehindIntervalNs.
	static constexpr uint64_t kRepeatWindowNs = 2'500'000'000;
	static constexpr uint64_t kMaxBehindIntervalNs = 16'000'000'000;
```

  after `uint64_t wastedSkips() const { return wasted_; }`:

```cpp
	// Skips that held by the look and were judged again as not held by the longer look (a running count, also in
	// wastedSkips(); not cleared by reset()), and the shortest time between two small-lag skips now.
	uint64_t repeatedSkips() const { return repeated_; }
	uint64_t intervalNs() const { return interval_ns_; }
```

  in the private part, after `uint32_t looked_ = 0; ...`:

```cpp
	bool last_held_ = false;                    // the small-lag rule's last skip was judged held by its look
	uint64_t interval_ns_ = kBehindIntervalNs;  // the shortest time between two small-lag skips now
	uint64_t repeated_ = 0;                     // running count of the longer look's judgements
```

  and in the comment of `onFrame`, replace "the small-lag rule returns true again only kBehindIntervalNs after its last true" with "the small-lag rule returns true again only intervalNs() after its last true (kBehindIntervalNs, doubled by the longer look)".

  `src/core/pace_catch_up.cpp`: replace `onFrameLag` with:

```cpp
PaceSkipReason PaceCatchUp::onFrameLag(uint64_t lag_ns, uint64_t now_ns)
{
	if (lag_ns >= kFarBehindNs) {
		behind_ = 0; // not part of a look either way
		return PaceSkipReason::LagAtOnce;
	}
	if (looking_) {
		if (lag_ns < limit_ns_) {
			looking_ = false; // the skip held, as far as the four lags show (the longer look may judge it again)
			last_held_ = true;
		} else if (++looked_ >= kBehindFrames) {
			looking_ = false; // four lags in a row at the limit or above: the skip did not hold
			++wasted_;
			limit_ns_ = std::min(limit_ns_ + kLimitStepNs, kFarBehindNs);
		}
	}
	if (lag_ns < limit_ns_) {
		behind_ = 0;
		return PaceSkipReason::None;
	}
	if (behind_ < kBehindFrames)
		++behind_;
	if (behind_ < kBehindFrames)
		return PaceSkipReason::None;
	if (have_true_ && (now_ns < last_true_ns_ || now_ns - last_true_ns_ < interval_ns_))
		return PaceSkipReason::None; // too soon after the last one: the lags stay remembered
	// The longer look: a skip that held, followed by this one within kRepeatWindowNs, did not hold after all.
	bool repeated = false;
	if (have_true_ && last_held_ && now_ns - last_true_ns_ < kRepeatWindowNs) {
		repeated = true;
		++wasted_;
		++repeated_;
		interval_ns_ = std::min(interval_ns_ * 2, kMaxBehindIntervalNs);
	}
	behind_ = 0;
	have_true_ = true;
	last_true_ns_ = now_ns;
	last_held_ = false;
	looking_ = true;
	looked_ = 0;
	if (repeated)
		limit_ns_ = std::min(limit_ns_ + kLimitStepNs, kFarBehindNs); // for the frames after this skip
	return PaceSkipReason::LagSteady;
}
```

  and in `reset()`, after `looked_ = 0;`:

```cpp
	last_held_ = false;
	interval_ns_ = kBehindIntervalNs;
```

- [ ] **Step 3: The new rule's own test.** Append to `tests/test_pace_catch_up.cpp`:

```cpp
TEST(catch_up_the_longer_look_counts_doubles_the_time_and_reset_undoes_it)
{
	Run r;
	const uint64_t first = Fire(r, 5 * kMs);
	CHECK(!r.frame(kMs)); // the look: held
	CHECK_EQ(r.catch_up.intervalNs(), kSecond);
	r.now = first + kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(7 * kMs));
	CHECK(r.frame(7 * kMs)); // made: and the held skip before it, 1.1 s ago, did not hold after all
	CHECK_EQ(r.catch_up.repeatedSkips(), 1u);
	CHECK_EQ(r.catch_up.wastedSkips(), 1u);
	CHECK_EQ(r.catch_up.limitNs(), 6 * kMs);
	CHECK_EQ(r.catch_up.intervalNs(), 2 * kSecond);
	// A skip that held and is not followed within 2.5 s stays held.
	CHECK(!r.frame(kMs));
	r.now += 3 * kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(7 * kMs));
	CHECK(r.frame(7 * kMs));
	CHECK_EQ(r.catch_up.repeatedSkips(), 1u);
	CHECK_EQ(r.catch_up.wastedSkips(), 1u);
	r.catch_up.reset();
	CHECK_EQ(r.catch_up.intervalNs(), kSecond);
	CHECK_EQ(r.catch_up.limitNs(), 4 * kMs);
	CHECK_EQ(r.catch_up.repeatedSkips(), 1u); // a running count
}
```

  Fast unit loop, filter `catch_up`. Expected: every `catch_up_*` and `display_rule_*` test `[PASS]` (the old ones unchanged), the pattern line now `the pattern: 3 skips in 10 s, the last at 3.1... s, 2 did not hold, limit 8 ms`. Paste it into the report.

- [ ] **Step 4: The count in the statistics.** Append to `tests/test_frame_stats.cpp`:

```cpp
TEST(frame_stats_carry_the_catch_ups_repeated_skips_across_a_display_restart)
{
	FrameStats stats;
	stats.setCatchUpRepeated(3);
	CHECK_EQ(stats.snapshot(1'000'000'000ull).generation_skips_repeated, 3u);
	stats.restartDisplay();
	CHECK_EQ(stats.snapshot(1'000'000'000ull).generation_skips_repeated, 3u);
}
```

  `src/core/frame_stats.h`: in `StatsSnapshot` after `uint64_t generation_skips_wasted = 0; ...`: `uint64_t generation_skips_repeated = 0; // of them, skips that held by the look and not over 2.5 s (PaceCatchUp::repeatedSkips)`; in `FrameStats` after `void setCatchUp(...)`: `void setCatchUpRepeated(uint64_t repeated); // PaceCatchUp::repeatedSkips; not changed by restartDisplay()`; private after `uint64_t generation_skips_wasted_ = 0;`: `uint64_t generation_skips_repeated_ = 0;`. `src/core/frame_stats.cpp`, after `setCatchUp`:

```cpp
void FrameStats::setCatchUpRepeated(uint64_t repeated)
{
	generation_skips_repeated_ = repeated;
}
```

  and in `snapshot()` after `s.generation_skips_wasted = generation_skips_wasted_;`: `s.generation_skips_repeated = generation_skips_repeated_;`.

  `src/output/output_stage.h`, after `uint64_t published_display_off_since_ns_ = 0;`: `uint64_t published_repeated_ = 0;`. `src/output/output_stage.cpp`, `publishCatchUp`: the early-return condition gets `&& catch_up_.repeatedSkips() == published_repeated_`, after `published_display_off_since_ns_ = catch_up_.displayOffSinceNs();` add `published_repeated_ = catch_up_.repeatedSkips();`, and after `stats_.setDisplayCatchUp(...)` add `stats_.setCatchUpRepeated(published_repeated_);`.

  Fast unit loop without a filter: every test `[PASS]`.

- [ ] **Step 5: The self-test's and the live check's information lines.** `src/app/selftest.cpp`, in the frame generation section, after `Line(line);` of the `catch-up: ...` line:

```cpp
			std::snprintf(line, sizeof(line),
				      "catch-up, the longer look: %llu skips that held were followed by another within 2.5 s and counted as "
				      "not held, since frame generation was switched on",
				      (unsigned long long)(fg_after.generation_skips_repeated - fg_before.generation_skips_repeated));
			Line(line);
```

  and after the `Check(pace.two.count > 0 && ...)` of the median lag line (the line itself and its check stay as they are):

```cpp
				std::snprintf(line, sizeof(line),
					      "backlog against the starting limit: the median lag %.2f ms, the starting small-lag limit %.2f ms "
					      "(printed, not judged: the line above judges against the rule's own limit, which rises when its "
					      "skips do not hold)",
					      lag_ms, (double)PaceCatchUp::kBehindNs / 1e6);
				Line(line);
```

  `src/app/ui_check.cpp`, after the live check's `catch-up: ...` line:

```cpp
				Line(QStringLiteral("catch-up, the longer look: %1 skips that held were followed by another within 2.5 s and "
						    "counted as not held, since the window was made")
					     .arg(after.generation_skips_repeated));
```

- [ ] **Step 6: Build and run everything.** `.\build.bat`. Expected as in the Commands section; the self-test's frame generation section prints the two new lines; its median lag line passes or fails as before (it fails now and then under load; that is what the controller measures in Task 9: run the self-test up to three times when it fails and report every run with its `catch-up` lines).

- [ ] **Step 7: Commit.**

```powershell
git add -A
git commit -m @'
x2 catch-up: a held skip followed by another within 2.5 s did not hold; the rule backs off (limit up, interval doubled)

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

### Task 9: Live check, live runs, HANDOFF

**Files:**
- Modify: `src/app/main.cpp`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `scripts/run-check.ps1`, `HANDOFF.md`

**Interfaces:**
- Consumes: `FrameGenMode::Adaptive`, `ValidTargetFps` (Task 1); `StatsSnapshot::adaptive_*`, `generator_*`, `generated` (Task 6); `MainWindow::setGeneratorTimingForCheck` (Task 7).
- Produces: `UiCheckOptions::target_fps` (0 or 30 to 240); the live check's tenth argument `[target fps]`; `run-check.ps1 -FrameGen adaptive` and `-Target <fps>` (needs `-FrameGen adaptive` and `-Display`; `bilinear` stands in for a missing `-Filter`); the live report's `adaptive:` line and its judged lines.

The live check's Adaptive lines and their limits (starting values; the controller's live runs replace them, and an implementer never loosens one):
- one frame shown per monitor refresh: the mean interval on the screen within 0.5 ms of one refresh, and at least 99 % of the presents' screen times seen;
- no frame dropped by the output in the measuring period (0);
- the added delay at most D plus one refresh: Off's path puts a real frame on the screen 1 to 2 refreshes plus 1 ms after its pickup (HANDOFF, "Pacing and display timing"), so the mean pickup to screen with Adaptive (the pickup of the moment each present shows) must be at most the mean D plus 3 refreshes plus 5 ms (the 5 ms for the time from the pickup to the output thread and the generator's own);
- the generator's graphics-card time at most 8 ms per made frame (as x2's), when frames were made.
The x2 lines of plan 6 are judged as before for Auto and Always.

- [ ] **Step 1: The program's argument.** In `src/app/main.cpp`:
  - `#include "core/adaptive.h"`.
  - `PrintUsage`: the live line becomes `"       yavcu --live-check <report> <seconds> [device text] [fps] [off|auto|always|adaptive] [display 0|1|2] [scaling filter] [target fps]\n"`.
  - `const bool live_check = mode == "--live-check" && argc >= 4 && argc <= 10;`
  - The frame generation mode's error text: `"The frame generation mode %s is not off, auto, always or adaptive.\n"`.
  - The scaling filter block's condition `if (live_check && argc == 9 && ...)` becomes `if (live_check && argc >= 9 && ...)`.
  - After the scaling filter block:
    ```cpp
    	// The check window's Adaptive target ([framegen] target_fps): 0 (the monitor's refresh rate) or 30 to 240.
    	int target_fps = 0;
    	if (live_check && argc == 10) {
    		const std::string text = argv[9];
    		const bool digits = !text.empty() && text.size() <= 3 &&
    				    std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
    		target_fps = digits ? std::stoi(text) : -1;
    		if (!yavcu::ValidTargetFps(target_fps)) {
    			std::fprintf(stderr, "The target frame rate %s is not 0 (the monitor's refresh rate) or a whole number from 30 to 240.\n",
    				     argv[9]);
    			PrintUsage();
    			return 2;
    		}
    	}
    ```
  - With the other options: `options.target_fps = target_fps;`.

- [ ] **Step 2: The live check.** `src/app/ui_check.h`, in `UiCheckOptions` after `scaling`:

```cpp
	// Live only: the window's Adaptive target (Settings::framegen_target_fps): 0, the monitor's refresh rate (the default), or
	// 30 to 240.
	int target_fps = 0;
```

  `src/app/ui_check.cpp`:
  - In the anonymous namespace, after `RepeatFiguresLine`:

```cpp
// The live check's Adaptive lines (plan 8). Judged: one frame shown per monitor refresh; no frame dropped by the output; the
// added delay at most D plus one refresh, judged against Off's path (a real frame on the screen 1 to 2 refreshes plus 1 ms
// after its pickup): the mean pickup to screen (the pickup of the moment each present shows) at most the mean D plus 3
// refreshes plus 5 ms, the 5 ms for the time from the pickup to the output thread and the generator's own. Starting limits:
// the controller's live runs replace them. The generator's time is judged as x2's is, when frames were made.
void JudgeAdaptive(const StatsSnapshot &before, const StatsSnapshot &after, double monitor_hz, quint64 stage_dropped)
{
	const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
	const quint64 made = after.generated - before.generated;
	Line(QStringLiteral("adaptive: the game's real rate %1 fps, shown %2 fps, D %3 ms (mean %4 ms over the period), generator %5 ms "
			    "per made frame (%6 measured), %7 frames made in the period, %8 frame times with a hitch, %9 repeats and "
			    "%10 new frames since Adaptive started")
		     .arg(after.adaptive_real_fps, 0, 'f', 1)
		     .arg(after.adaptive_shown_fps, 0, 'f', 1)
		     .arg(after.adaptive_delay_ms, 0, 'f', 1)
		     .arg(after.adaptive_delay_mean_ms, 0, 'f', 1)
		     .arg(after.generator_ms, 0, 'f', 3)
		     .arg(after.generator_timed)
		     .arg(made)
		     .arg(after.adaptive_hitches)
		     .arg(after.adaptive_repeats)
		     .arg(after.adaptive_new_frames));
	Check(refresh_ms > 0.0 && after.displayed > 0 && std::abs(after.display_interval_ms - refresh_ms) <= 0.5 &&
		      after.display_missed * 100 <= after.displayed,
	      QStringLiteral("with Adaptive one frame is shown per monitor refresh (the mean interval on the screen within 0.5 ms of "
			     "%1 ms; at least 99 % of the presents seen)")
		      .arg(refresh_ms, 0, 'f', 2));
	Check(stage_dropped == 0, "with Adaptive the output dropped no frame in the measuring period");
	const double limit_ms = after.adaptive_delay_mean_ms + 3.0 * refresh_ms + 5.0;
	Line(QStringLiteral("with Adaptive the mean pickup to screen is %1 ms; the limit is the mean D plus 3 monitor refreshes plus "
			    "5 ms, %2 ms")
		     .arg(after.display_delay_ms, 0, 'f', 2)
		     .arg(limit_ms, 0, 'f', 2));
	Check(after.display_delay_ms > 0.0 && after.display_delay_ms <= limit_ms,
	      "with Adaptive the added delay is at most D plus one monitor refresh (the mean pickup to screen at most the mean D "
	      "plus 3 refreshes plus 5 ms)");
	if (made > 0)
		Check(after.generator_timed > 0 && after.generator_ms <= 8.0,
		      "with Adaptive the generator took at most 8 ms of graphics-card time per made frame");
	else
		Line(QStringLiteral("with Adaptive no frame was made in the period (the game showed fewer than 10 new frames a second, "
				    "or a still picture): the generator's time is not judged"));
}
```

  - In `RunUiCheck`, the live settings block becomes:

```cpp
	if (options.live) {
		settings.preferred_display = options.display;
		settings.scaling = options.scaling;
		settings.framegen_target_fps = options.target_fps;
	}
```

  - After `window.setScalingTimingForCheck(true); ...`: `window.setGeneratorTimingForCheck(true); // the adaptive line prints and judges the generator's time`; after `window.setScalingTimingForCheck(false);` (after the period): `window.setGeneratorTimingForCheck(false);`.
  - `figures.output_drops_expected = ...` gets `options.framegen != yavcu::FrameGenMode::Adaptive &&` after `options.live &&` (Adaptive presents once per refresh; it never doubles the output).
  - The block `if (window.frameGenerationActive()) { ... } else { // Off, or Auto with the rates saying idle ... }` in the live branch becomes:

```cpp
		if (window.frameGenerationActive() && options.framegen == yavcu::FrameGenMode::Adaptive) {
			JudgeAdaptive(before, after, monitor_hz, stage_dropped);
		} else if (window.frameGenerationActive()) {
```

  followed by the existing x2 block unchanged, and its existing `} else { ... Check(after.delay_ms <= 25.0, ...); }` unchanged.

- [ ] **Step 3: `scripts/run-check.ps1`.**
  - Header comment: the `-FrameGen` lines name `off|auto|always|adaptive`, and after the `-Filter` lines:
    ```
    #   ... -Mode live ... -FrameGen adaptive -Display 0|1|2 [-Filter <filter>] [-Target <fps>]
    #       -Target: Adaptive's target frame rate, 0 (the monitor's refresh rate) or 30 to 240; needs -FrameGen adaptive and
    #       -Display; without -Filter, bilinear is passed in its place (the program takes the arguments in order).
    ```
  - `param(...)`: add `[int]$Target = 0,` before `[string]$Report = ''`.
  - The `-FrameGen` check: `if ($frameGenGiven -and (@('off', 'auto', 'always', 'adaptive') -notcontains $FrameGen.ToLower())) { Write-Host "-FrameGen must be off, auto, always or adaptive. The check was not started."; exit 4 }`.
  - After the `-Filter` checks:
    ```powershell
    $targetGiven = $PSBoundParameters.ContainsKey('Target')
    if ($targetGiven -and ($Mode -ne 'live' -or -not $displayGiven -or $FrameGen.ToLower() -ne 'adaptive')) {
        Write-Host "-Target applies to the live mode with -FrameGen adaptive only and needs -Fps and -Display as well (the program takes them in that order). The check was not started."
        exit 4
    }
    if ($targetGiven -and $Target -ne 0 -and ($Target -lt 30 -or $Target -gt 240)) {
        Write-Host "-Target must be 0 (the monitor's refresh rate) or a whole number from 30 to 240. The check was not started."
        exit 4
    }
    ```
  - In the `'live'` branch: `if ($filterGiven) { $arguments += $Filter.ToLower() } elseif ($targetGiven) { $arguments += 'bilinear' }` and then `if ($targetGiven) { $arguments += [string]$Target }`.
  - The self-test's duration: `'selftest' { $arguments = @('--selftest', $Report); $duration = 100 }`, and the comment above the switch says "the self-test about 80 (plan 8's generator, repeat and Adaptive sections included)".
  - Check the refusals without starting anything (they exit before the process starts):
    ```powershell
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Fps 60 -FrameGen adaptive -Target 40
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Fps 60 -FrameGen always -Display 1 -Target 40
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Fps 60 -FrameGen adaptive -Display 1 -Target 25
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Fps 60 -FrameGen sometimes
    ```
    Expected: each prints its refusal and `$LASTEXITCODE` is 4. (Argument checks only: do not run a live check with valid arguments.)

- [ ] **Step 4: Build and run everything.** `.\build.bat`; expected as in the Commands section (the live check's code is compiled; only the controller runs it).

- [ ] **Step 5: `HANDOFF.md`.** Make these changes (plain English, the file's style; claim only what the code does and what was measured, with the figures of the task reports):
  1. State header: replace "Next, asked for by the owner: plan 8, ..." with a paragraph: "Plan 8 (Adaptive frame generation and the program's own frame generator) is built on the branch `plan-8-adaptive-frame-generation`, not merged: Video > Frame Generation > Adaptive (to the target frame rate) and Target Frame Rate..., the program's own shader-based generator, repeat detection, compile ahead for the scaling filters, and x2's catch-up backing off under graphics-card load. Design `docs/superpowers/specs/2026-11-15-adaptive-frame-generation-design.md`, plan `docs/superpowers/plans/2026-11-15-yavcu-plan-8-adaptive-frame-generation.md`. The unit, selftest, ui and frc checks pass on the test pattern (the last build's figures below); the live runs are the controller's (section "Live runs of plan 8"). Next: plan 9, Fixed x3 and x4."
  2. A new paragraph under it with the last `.\build.bat` of Task 9: the unit test count, the self-test's checks passed and its time, the `ui` checks passed and its time (and every rerun of the frame-tap line), `engine` on its sound-device line, `frc`.
  3. "What exists", the yavcu.ini line: the `[framegen]` section has `mode` (off, auto, always, adaptive), `vsync_notice_shown`, `target_fps`, `adaptive_notice_shown`.
  4. "Menus and shortcuts", the Video > Frame Generation bullet: "Off, Auto (x2 when the capture is at most half the monitor rate), Always x2, A&daptive (to the target frame rate) (`frameGen3`), a separator, &Target Frame Rate... (`targetFrameRate`); messages "Frame generation off / automatic / always x2" and "Frame generation adaptive, target 60 fps" (the target in use)."
  5. A new bullet after "Scaling (plan 7)", "Adaptive frame generation (plan 8)", that says, from the code: the program's own generator (written for this program; no third-party code): one motion field per pair of real frames A and B (the brightness and three halvings, a full search of 8 pixels each way at the smallest level, at each larger level the parent's and its neighbours' doubled vectors and zero then one pixel each way, a cost of 4 per pixel away from the predicted vector, a 3 by 3 vector median), then the picture at any t (A's blocks splatted to t; per pixel the best agreeing of five cells' vectors and zero; samples within 24 levels mixed by t, otherwise the one that agrees with the motion; a scene cut, more than 7 tenths of the blocks worse than a mean of 20 levels, gives A as it is); compute shaders, shader model 5, compiled ahead on a worker thread when Adaptive starts; on the captured picture before the scaling; output as R8G8B8A8. Repeat detection: each captured picture against the one before in 8 by 8 blocks (the sum of brightness differences), a repeat when no block's mean is above 2 levels (the starting threshold; see Known limits). The timeline: the game's new frames with their capture times; for each frame time the moment "frame time minus D" mapped onto the capture clock by the smallest arrival-minus-capture time of the last 2 seconds (followed at once for 2 seconds, then at most 2 ms a second); the pair around the moment and its t (a moment within 1 ms of a real frame shows that frame); D is the longest wait of the last 2 seconds (from a new frame's moment to the next one's arrival) plus 4 ms, at most 150 ms, growing at once and shrinking by at most 10 ms a second; never back (after D grows the last picture is shown again), never beyond the newest real frame (a hitch); below 10 new frames a second (counted over the last second) only real frames. The target: 0 = the monitor's rate, or 30 to 240, held to the monitor's rate; at the monitor's rate (within 0.5 %) every refresh is a frame time, below it a grid of 1/target that shows unevenly when it does not divide. One present per monitor refresh (the output thread waits on the swap chain's frame-latency object), VSync always. The sound's delay: D plus half a refresh (in steps of at least 3 ms). The Gen figure: "Gen 20 to 60 fps 1.2 ms" (real rate, rate shown, the generator's graphics-card time per made frame; "--" without a time; "Gen --" before a real rate). Screenshots with Adaptive are taken at a present that shows a real frame. The Target Frame Rate dialog: Monitor's &refresh rate / &Custom / &Frames per second (30 to 240, enabled with Custom; its accessible name "Frames per second, custom target frame rate", description "Enabled when Custom is chosen."), OK, Cancel; messages "Target frame rate: monitor's refresh rate (60 fps)" and "Target frame rate: 72 fps". The one-time notice ("Adaptive frame generation adds delay: about one of the game's frames. It works best when the capture runs at the console's own rate, usually 60 fps (File > Capture Device)." + "This message is shown once.", title "Adaptive frame generation"; `[framegen] adaptive_notice_shown`), posted and waiting like the other notices; recorded in a check's window. Checks: the unit tests of `core/adaptive`, the settings keys and the texts; the self-test's generator bench, repeat bench and Adaptive on the output stage; the UI check's Adaptive section; the live check's `adaptive:` lines.
  6. A new section after "Scaling filters (plan 7): what the checks measured": "The program's own frame generator: what the bench measured", with every `generator bench` line of Task 4's report (the fixed setting and its figures), the four `repeat detection` lines of Task 5, and the Adaptive section's lines of the last build (Task 6), each with its date and build.
  7. "Scaling (plan 7)" bullet and Known limits "Scaling (plan 7)": the sentences that say a filter's shaders are compiled the first time it is used, inside a present, and that the picture stalls (and the HANDOFF owner step 35's "a pause the first time a filter is used") are replaced by: "Since plan 8 a filter's shaders are compiled ahead on a worker thread when the filter is chosen and after every rebuild of the output; until they are ready the picture is drawn with Bilinear (the Filter figure shows Bilinear for that moment). The self-test measures the first use of NVIDIA Image Scaling after a rebuild: the longest time between two presents was N ms (plan 7: about 470 ms)" with N from the Task 2 report.
  8. "Catching up (plan 6)": after the sentence about the second rule checking its own effect, add: "Since plan 8 the rule also judges a skip over a longer stretch: a skip that its look judged as held, followed by another small-lag skip within 2.5 s, did not hold after all: it counts as not held, the limit rises by 2 ms for the frames after the second skip, and the shortest time between two small-lag skips doubles (up to 16 s); reset() puts it back to 1 s. In the unit test of the measured pattern (lag 6 ms, one frame of 2 ms after each skip) the rule now leaves out 3 frames in 10 s and stops (it left out about 10, one a second, before). The delay under load has not been measured again by an implementer; see "Live runs of plan 8"." Update "Known limits", "Frame generation with late frame tap copies", the same way (the self-check now catches the once-a-second pattern in the unit test; under real load not yet measured).
  9. "Check modes": the live check's arguments end with `[display 0|1|2] [scaling filter] [target fps]`; the frame generation mode may be `adaptive`; the report's `adaptive:` line, the three judged Adaptive lines and the `repeat figures:` line (printed in runs with Off or Adaptive). `run-check.ps1 ... -FrameGen adaptive -Display 1 [-Target 40]`; the self-test's time limit in the script is 100 seconds plus 120.
  10. "Known limits", a new bullet "Adaptive frame generation (plan 8)": not in this piece: Fixed x3 and x4 (plan 9), quality or flow-scale settings, a choice of generator for x2, HDR. Limits of what is built: the repeat threshold (2 levels) is a starting value, to be set from the live check's distribution on the owner's console; D adds about one game frame plus up to the engine's tick of lateness (the measured mean is in the live runs); a game at the target's own rate (for example 60 fps on a 60 Hz monitor) is shown through the generator at a fixed point between its frames, not as its real frames; a flat-coloured object that moves more than about one block per in-between frame can leave a short trail at its back edge (the bench's checks use a bar on a flat background and a patterned pan); a scene cut between two pictures of similar brightness and texture may not be detected (the rule needs a mean difference above 20 levels in most blocks); motion beyond about 71 pixels per pair of frames at the captured size is not found; memory: the history of 8 frames and the generator's textures (about 100 MB at 1080p, four times that at 4K: an estimate from the textures, not a measurement); the repeat detection waits for its read-back once per picture on the output thread (its cost per picture is in the bench lines); a screenshot with Adaptive makes the timeline jump forward to the next real frame once; the Gen figure's shown rate counts presents of a new picture; nothing of the generator was judged by eye.
  11. "For the owner to check": new steps 42 to 47, each by keyboard and with what can be reported without sight:
      - 42. Adaptive with a slow game (for example a game known to run at 20 or 30 fps on the MiSTer's N64 or PlayStation core). First the capture at 60 fps: Ctrl+D, choose the GC573, 1920x1080, 60 fps, OK (the status bar shows "Capture device changed to ..."). Then Alt+D, G, D chooses Adaptive: the status bar shows "Frame generation adaptive, target 60 fps"; the first time a box titled "Adaptive frame generation" says once that it adds delay (Enter closes it; if this is the first frame generation at all, the box about VSync comes first). Turn the advanced status bar on (Alt+V, A, only if View > Advanced Status Bar is not ticked yet) and press NVDA+End: report the Gen figure (for example "Gen 20 to 60 fps 1.2 ms": the game's real rate, the rate shown, the generator's time), the Audio figure and To screen. Whether the motion looks smooth, and whether anything smears or ghosts, needs sight, or a sighted helper.
      - 43. Target Frame Rate: Alt+D, G, T opens the dialog titled "Target Frame Rate". Tab goes Monitor's refresh rate (or Custom, whichever is chosen), Frames per second (skipped while Monitor's refresh rate is chosen), OK, Cancel; Alt+R, Alt+C and Alt+F go to the three directly; the arrow keys move between the two choices. Choose Custom (Alt+C), Alt+F, type 40, Enter: the status bar shows "Target frame rate: 40 fps"; NVDA+End: the Gen figure says "to 40 fps". Then the dialog again, Monitor's refresh rate (Alt+R), Enter: "Target frame rate: monitor's refresh rate (60 fps)". Esc cancels. Report what the screen reader reads for the number field and whether Tab does what is written here.
      - 44. Lip sync with Adaptive: with speech in the game, say whether sound and picture fit; if not, Audio > Sync Offset... and say which value fits (the automatic part is D plus half a refresh; read the Audio figure with NVDA+End).
      - 45. A still picture or a menu with Adaptive: the Gen figure reads "Gen --" or a real rate below 10 with "--" as the time (no frame is made); when the game moves again it reads the real rate again.
      - 46. Scaling filters no longer pause at their first use: choose NVIDIA Image Scaling (Alt+D, S, V) with Scale Factor Custom 150 %: the Filter figure may read Bilinear for a moment, then NIS; say whether the picture paused (needs sight) and what the Filter figure read.
      - 47. Restart the viewer with Adaptive and a target of 40 chosen: both are kept (Alt+D, G: Adaptive is ticked; the dialog shows Custom 40), and the notice does not come back.
  12. A new section "Live runs of plan 8 (for the controller)", after "Live runs of plan 7": how to run them (the console on, `-Display 1`, each saved picture looked at), from PowerShell in the repository folder:
      ```
      scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Report build\plan8\live-off-60.txt
      scripts\run-check.ps1 -Mode live -Seconds 120 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Report build\plan8\live-adaptive-60.txt
      scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Target 40 -Report build\plan8\live-adaptive-40.txt
      scripts\run-check.ps1 -Mode live -Seconds 120 -Device GC573 -Fps 30 -FrameGen always -Display 1 -Report build\plan8\live-always-30.txt
      ```
      and the same x2 run once more while the self-test runs twice in another PowerShell window (`scripts\run-check.ps1 -Mode selftest`), as plan 6's run "with three self-tests running beside it" did, for the catch-up under load (report `build\plan8\live-always-30-load.txt`). The first run, with a 20 or 30 fps game in play, gives the `repeat figures:` distribution from which the threshold is set (repeats at 0 or near it, new frames above the threshold); the Adaptive runs give the `adaptive:` line, the judged lines (one frame per refresh, no frame dropped, the delay limit) and the `display:` and frame-count lines; the x2 runs give the plan 6 lines and the `catch-up` lines (how many in-between frames were left out, how many were judged again by the longer look). Then, as a marked place for the figures:
      ```
      <!-- CONTROLLER: plan 8 live-run figures. For each run: report name, RESULT, the real and shown rates, D (mean), the
      generator's time, pickup to screen, the delay limit line, frames dropped by the output, the catch-up lines, the repeat
      figures, the saved picture looked at (yes/no and what it shows). The threshold decided from the repeat figures. -->
      ```
      followed by "Not run by the implementers."
  13. "Next plans, in order": item 0 (the delay of frame generation) gets "Plan 8 made the catch-up back off when its skips repeat every second (unit-tested on the measured pattern); the delay under load is to be measured again (Live runs of plan 8)."; item 0b becomes: "The scaling filter chain is built (plan 7); Adaptive frame generation with a target frame rate and the program's own generator are built (plan 8). Next, plan 9: Fixed x3 and x4 with the program's generator. Left from the Lossless Scaling list after that: HDR, the preferred GPU, quality settings of the generator; LS1 and LSFG are not possible (proprietary)."

- [ ] **Step 6: Commit.**

```powershell
git add -A
git commit -m @'
Live check: Adaptive and its target; handoff: Adaptive, the generator, compile ahead, the catch-up, limits, owner steps

Co-Authored-By: Claude <model> <noreply@anthropic.com>
'@
```

---

## Decisions made in this plan

Each is a choice the design leaves open; the reason follows the dash.

1. **Compile ahead runs on a worker thread of each owner** (the scaling chain, the generator, the repeat detector), whose jobs only compile and make objects with the device (its creation calls are free-threaded), one job at a time; until a chosen filter is ready the present draws Bilinear and the Filter figure says so — the design says "compiled ahead, never inside a present"; compiling on the output thread outside a present would still stop the picture.
2. **A filter is compiled ahead when the output thread sees a new choice** (with Lanczos for a filter that only enlarges) **and after every build of the output**; `ScalingChain::prepare()` stays as a synchronous form that waits for the worker, for the self-test's bench — the bench needs a filter ready before it draws.
3. **The first-use gap is measured on NVIDIA Image Scaling after a rebuild, from the pacing trace, and judged at most 100 ms** (three frames of the 30 fps pattern) — plan 7 measured about 470 ms there; the design asks for a line that judges the gap gone.
4. **`CheckOnStage` counts a filter's presents from the moment it is in use** (it waits up to 5 s) — with compile ahead the presents during the compile are Bilinear's; every judged line stays.
5. **The motion field is A's** (one vector per 8 by 8 block of A), from a pyramid of 4 levels, a full search of 8 pixels each way at the smallest level, and at each larger level the doubled vectors of the parent and its four neighbours and zero, then one pixel each way — the design names the method, not the numbers.
6. **A vector's cost is its sum of brightness differences plus 4 per pixel away from the predicted vector** (the parent's doubled vector; zero at the smallest level) — a plain length cost gives the flat inside of a moving object zero motion (zero matches it perfectly) and smears its back edge.
7. **The smoothing pass is a 3 by 3 vector median** (the block's own vector on a tie), with the chosen vector's sum of differences measured again — "removes stray vectors" without blurring the edges of motion.
8. **A frame at t splats A's blocks to their places at t** (the best-matching block wins a cell) **and lets each pixel choose among five cells' vectors and zero by how well its two samples agree** — the design's "a sample of A moved back by t and a sample of B moved forward by 1 - t" needs the motion on t's grid.
9. **Samples agree within 24 levels** (red, green and blue in sum); otherwise A's sample wins when A's block there moves with the vector, B's when B's content there is newly visible (no block of A lands on it at t = 1) or moved with it, otherwise the nearer frame's — the design's "the sample that agrees better with the motion found wins".
10. **A scene cut: more than 7 tenths of the blocks worse than a mean of 20 levels; the frame at every t is then A as it is** (the cut appears at B's own moment) — "nothing is blended: the real frames are shown as they are".
11. **The generator writes R8G8B8A8** — a typed unordered-access store of B8G8R8A8 is optional in Direct3D 11 (plan 7's lesson with NIS).
12. **The generator's shaders are text in `frame_generator.cpp`** (pieces under 16 KB), not RCDATA resources — the program's own short code needs no resource step.
13. **The one fixed setting is `GeneratorSetting`'s starting values, kept as long as the bench passes**; the bench prints its figures, Task 4's report and Task 9's HANDOFF record them; changing a value is the controller's decision — "chosen from the measurements of the first task".
14. **The generator's limits at 1920x1080 on the bench: a motion field at most 3 ms, a motion field and one frame at most 4 ms**; on the output stage (1280x720) at most 8 ms per made frame, as x2's — starting values; the implementer reports the figures and never loosens a limit.
15. **A block's repeat figure is the sum of the absolute brightness differences (0.299 R + 0.587 G + 0.114 B, 0 to 255) of its 64 pixels; a repeat when the largest is at most 2 levels times 64; the first picture (nothing to compare) is new** — the design gives blocks and a threshold, not the measure.
16. **The repeat threshold starts at 2 levels** — a digital console's HDMI capture is normally exact, and a cursor of 2 by 2 pixels changing by 40 levels still makes a new frame; the controller sets it from the live distribution.
17. **The repeat comparison reads back at once** (a short wait per picture on the output thread) — the decision is needed when the picture is taken; its cost is printed.
18. **Repeat figures are a check-only switch, on in live runs with Off or Adaptive, never with x2** — the design asks for a distribution from the owner's console; x2's path must stay as it was.
19. **The capture clock is mapped onto the NowNs() clock by the smallest arrival-minus-capture time of the last 2 seconds, followed at once for 2 seconds, then by at most 2 ms a second** — the capture times are on the source's own clock; a jump of the offset would jerk the moment shown.
20. **D is the longest "wait" of the last 2 seconds** (how long after a new frame's moment the next new frame arrived: the gap plus its lateness) **plus a fixed 4 ms for the generator, at most 150 ms; a longer wait is a stall and does not count** — "at least the longest recent gap plus the generator's time"; the lateness keeps the later frame of the pair present; a fixed allowance keeps D the same whether the timing is on or not.
21. **D shrinks by at most 10 ms a second**, after its longest wait has left the 2 second window — "shrinks slowly (over a few seconds)".
22. **A moment within 1 ms of a real frame shows that frame** — "or the real frame when t falls on one".
23. **The moment never goes back; past the newest real frame the newest is shown and the moment held there** — "the last picture is shown again and D grows; nothing is drawn beyond the newest real frame".
24. **The real rate counts the new frames whose capture time lies in the last second of the newest picture's; below 10 the timeline still runs late by D and shows the real frame at or before the moment (never one before the last picture shown)** — transitions stay smooth and the sound's delay steady.
25. **Frame times: at the monitor's rate (within 0.5 %) every refresh is one; below it a grid of 1 / target starting half a refresh before the first wake** — a wake a little early or late still sees the same frame time.
26. **Adaptive presents once per refresh by waiting on the swap chain's frame-latency object together with the frame and wake events; pictures are acquired as they come; a refresh without a new frame time presents the same picture again** — "each is shown at the next monitor refresh", and no captured picture is dropped.
27. **Adaptive counts each captured picture once in `presented` and each present in the present window; the delay figures use the pickup time of the moment a present shows** — the frame-count rules and the delay figures keep their meaning.
28. **The history holds 8 new frames** — D is at most 150 ms and the pair is always among the newest frames.
29. **A waiting screenshot makes the next frame time show the next real frame (forward, then held) and is taken at that present, its raw picture that kept frame** — screenshots "always wait for a real frame" and the two of Both show one source frame.
30. **The sound's delay with Adaptive is D plus half a refresh, following D in steps of at least 3 ms** — "follows D as it follows the delay of x2"; the live runs measure what it should be.
31. **The Gen figure is "Gen R to S fps X ms"** (whole rates, one decimal; "--" for no time; "Gen --" before a real rate; the rate shown counts presents of a new picture), **the generator's time is graphics-card time with its own switch, on with the advanced status bar and in the checks** — "the game's real rate, the rate shown and the generator's time", and a timing query costs work per present.
32. **The status message's "target in use" is the custom target, or the monitor's rounded rate for 0** ("the monitor's refresh rate" while not known), not held to the monitor — the Gen figure shows what is really shown.
33. **`[framegen] target_fps` outside 0 and 30 to 240 (or not a number) reads as 0 with a warning naming the accepted values; the notice comes only from the menu choice, also when the saved mode is Adaptive** — as the other keys and the VSync notice.
34. **The dialog: radio buttons "Monitor's &refresh rate" and "&Custom", the label "&Frames per second:", a field 30 to 240 in steps of 1 with " fps" that shows 60 while the target is the monitor's rate; the field's accessible name "Frames per second, custom target frame rate", its description "Enabled when Custom is chosen."; the focus on the choice in effect; Target Frame Rate... enabled whatever the mode** — the pattern of Scale Factor....
35. **Status tips: Adaptive "The program's own frame generator shows the game at the target frame rate, a game frame later.", Target Frame Rate... "Choose the frame rate Adaptive frame generation shows."** — the design gives the entries only.
36. **The notice's box is titled "Adaptive frame generation", ends with "This message is shown once.", and waits in the older notices' queue behind the VSync notice** — as the existing notices.
37. **The UI check's Adaptive section runs after the Screenshots section** — the Video section counts exactly one recorded notice before it.
38. **The test pattern gets a step, repeated pictures and one hitch (`TestPatternMotion`); the scenarios use a 1280x720 pattern at 60 fps, a step of 24 pixels per game frame, and a probe that reads one row of every kept frame and shown picture without waiting** — the design's 20-in-60, 30-in-60, uneven and hitch scenarios need repeated pictures and every shown picture's bar.
39. **The scenarios judge positions against the bar's real positions mixed by t (within 1 pixel), even steps only on a 60 Hz monitor (within 3 %) and with D unchanged between the two presents, and D's growth at a 50 ms hitch as at least 30 ms** — an even third holds only where the target is 60.
40. **The catch-up's longer look: a skip held by its look and followed by another small-lag skip within 2.5 s did not hold; the limit rises by 2 ms after the second skip, which is made; the shortest time between two skips doubles up to 16 s; reset() undoes the time** — "judge over a longer stretch and back off when the leave-outs repeat every second"; making the second skip keeps the assertion of the one existing test whose skips repeat.
41. **The self-test's median lag line stays as it is; an information line prints the median against the starting 4 ms** — "the self-test's lag line must keep its meaning".
42. **`-Target` is the live check's tenth positional argument; `run-check.ps1 -Target` needs `-FrameGen adaptive` and `-Display` and passes `bilinear` for a missing `-Filter`** — the program takes its optional arguments in order.
43. **The live check's Adaptive limits: the mean interval on the screen within 0.5 ms of a refresh and 99 % of the screen times seen; 0 frames dropped by the output; the mean pickup to screen at most the mean D plus 3 refreshes plus 5 ms; the generator at most 8 ms when frames were made** — "the plan sets exact limits"; starting values that the controller's runs replace.
44. **`run-check.ps1`'s self-test time becomes 100 s; ctest's 120 s stays, and a self-test above 100 s is reported** — the three new sections add about 30 s.
45. **Adaptive's presents are not in the pacing trace** — the trace records source frames and their pairs.
46. **`GenerationKind` lives in `core/framegen.h`** — the window names it without including the output stage.

