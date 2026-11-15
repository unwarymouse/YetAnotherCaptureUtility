# Pacing of Frame Generation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the two presents of a generated pair (in-between frame, real frame) reach the screen one vertical blank apart, and measure that on display times instead of on `Present()` returns.

**Architecture:** The Direct3D 11 swap chain gets three buffers and the frame-latency waitable object with a maximum latency of 1. The output thread waits on that object before each present, so a present never queues behind another one. After each present the presenter reads `IDXGISwapChain::GetFrameStatistics` and passes new display times to `FrameStats`, which reports the jitter of the display intervals next to the present jitter.

**Tech Stack:** C++17, Direct3D 11 / DXGI 1.3 (`IDXGISwapChain2`), Qt 6 UI, the repo's own `tests/check.h` unit framework, `scripts/run-check.ps1` for live checks.

## Global Constraints

- Keep the existing `Present(1)` / `DXGI_PRESENT_ALLOW_TEARING` logic in `D3D11Presenter::present` as it is; only the swap chain description, the wait and the statistics poll are new.
- `swap_flags_` must contain `DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT` (together with `ALLOW_TEARING` when supported) in `init` and in every `ResizeBuffers` call.
- The wait has a timeout of 100 ms and a timeout is not an error: the present goes ahead (a stopped compositor must not freeze the output thread or `stop()`).
- No change to the user-visible menus or settings in this plan.
- Build with `build.bat` (no compiler warnings allowed); verify with `ctest` entries `unit`, `selftest`, `ui`, `frc`. `engine` fails on `audio_monitor_init_wasapi 8889000A` on this machine, which is known and not part of this work.
- Automated checks never start `run.bat`, never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or `dist\bin\64bit\yavcu.ini`, and never close OBS Studio.
- Commits end with `Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>`.

---

### Task 1: Waitable swap chain and the wait before each present

**Files:**
- Modify: `src/output/presenter.h` (new virtual)
- Modify: `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`
- Modify: `src/output/output_stage.cpp` (call the wait; fix the comment at ~line 389), `src/output/output_stage.h` (comment at ~line 41)
- Modify: `src/app/selftest.cpp` only if its fake presenter needs the new virtual (it has a default, so normally not)

**Interfaces:**
- Produces: `virtual void IPresenter::waitForPace(uint32_t timeout_ms) {}` — blocks until the swap chain can take another frame or the timeout passes; the default does nothing.

- [ ] **Step 1: Add the virtual to `IPresenter`**

In `src/output/presenter.h`, after `virtual uint32_t displayFrames() const { return 1; }`:

```cpp
	// Blocks until the swap chain can take another frame without queueing it behind one still waiting, or
	// until timeout_ms has passed (a timeout is not an error). Called by the output thread before every
	// present(); the default does not wait.
	virtual void waitForPace(uint32_t timeout_ms) { (void)timeout_ms; }
```

- [ ] **Step 2: Create the waitable swap chain**

In `src/output/d3d11_presenter.h` add `#include <dxgi1_3.h>`, the override `void waitForPace(uint32_t timeout_ms) override;`, and members:

```cpp
	Microsoft::WRL::ComPtr<IDXGISwapChain2> swap2_;
	HANDLE waitable_ = nullptr; // owned: closed in releaseAll
	void setupPacing();         // latency 1 and the waitable handle; after creating or resizing the swap chain
```

In `src/output/d3d11_presenter.cpp`:

- `releaseAll()`: before the swap chain is released, `if (waitable_) { CloseHandle(waitable_); waitable_ = nullptr; }` and `swap2_.Reset();` (look at the top of `releaseAll` and put these next to where `swap_` is reset).
- `init()`: replace `swap_flags_ = tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;` with

```cpp
	swap_flags_ = (tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
```

  and `sd.BufferCount = 2;` with `sd.BufferCount = 3;`. After `CreateSwapChainForHwnd` succeeded and `MakeWindowAssociation` ran, call `setupPacing();`.
- New function:

```cpp
void D3D11Presenter::setupPacing()
{
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap2_.Reset();
	if (!swap_ || FAILED(swap_.As(&swap2_)))
		return; // no waitable object: waitForPace does not wait
	swap2_->SetMaximumFrameLatency(1);
	waitable_ = swap2_->GetFrameLatencyWaitableObject();
}

void D3D11Presenter::waitForPace(uint32_t timeout_ms)
{
	if (waitable_)
		WaitForSingleObjectEx(waitable_, timeout_ms, FALSE);
}
```

- In `resize()`, after `ResizeBuffers` succeeded and before `createTarget()`: `setupPacing();` (`ResizeBuffers` keeps the flag because it passes `swap_flags_`; the latency setting and handle are asked for again so they cannot be stale).

- [ ] **Step 3: Wait before each present**

In `src/output/output_stage.cpp`, in the `for (uint32_t index = 0; ...)` loop, as the first statement of the body:

```cpp
			presenter_->waitForPace(100);
```

Replace the comment above `const uint32_t shown` with:

```cpp
		// With frame generation a new source frame is presented twice: the in-between frame, then the frame
		// itself. The swap chain has three buffers and a maximum frame latency of 1, and waitForPace blocks
		// before each present until the previous one has been taken, so the two presents reach the screen
		// one vertical blank apart instead of queueing back to back.
```

Update the matching comment in `src/output/output_stage.h` (the `setFrameGeneration` comment) to say the same in one sentence instead of "known limit".

The redraw path (a present without a new frame) also goes through this loop, so it waits too; that is intended.

- [ ] **Step 4: Build and run the checks**

Run: `build.bat` — expected: no warnings; ctest `unit`, `selftest`, `ui`, `frc` pass (`engine` fails only on the known WASAPI line). Read the last 40 lines of the build log to confirm.

- [ ] **Step 5: Commit**

```bash
git add src/output src/app/selftest.cpp
git commit -m "Pace presents with a three-buffer swap chain and its frame-latency waitable object"
```

(Include the attribution line from the global constraints.)

---

### Task 2: Display-time statistics

**Files:**
- Modify: `src/core/clock.h` (QPC conversion), `src/core/frame_stats.h`, `src/core/frame_stats.cpp`
- Modify: `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.cpp`
- Test: `tests/test_frame_stats.cpp`

**Interfaces:**
- Consumes: Task 1's `waitForPace` (call order only).
- Produces:
  - `inline uint64_t QpcToNs(int64_t ticks)` in `clock.h`, the same arithmetic as `NowNs`.
  - `void FrameStats::onDisplayed(uint64_t display_ns)`; `StatsSnapshot::display_jitter_ms` (standard deviation of the intervals between the last up to 256 display times; 0 with fewer than three) and `StatsSnapshot::display_interval_ms` (their mean; 0 with fewer than two).
  - `virtual bool IPresenter::pollDisplayTime(uint64_t *display_ns) { return false; }` — true and the display time in the `NowNs()` clock when a present not reported before has reached the screen since the last call.

- [ ] **Step 1: Failing unit tests**

Add to `tests/test_frame_stats.cpp`:

```cpp
TEST(display_figures_are_zero_without_display_times)
{
	FrameStats stats;
	const StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.display_jitter_ms, 0.0);
	CHECK_EQ(s.display_interval_ms, 0.0);
}

TEST(display_intervals_of_even_frames_have_no_jitter)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (int i = 0; i < 40; ++i) {
		stats.onDisplayed(t);
		t += 16'666'667ull;
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001);
	CHECK_NEAR(s.display_jitter_ms, 0.0, 0.001);
}

TEST(display_jitter_is_the_spread_of_uneven_display_intervals)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (int i = 0; i < 40; ++i) { // 10 ms and 23.33 ms alternate: the mean stays 16.67
		stats.onDisplayed(t);
		t += (i % 2) ? 23'333'333ull : 10'000'000ull;
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.01);
	CHECK_NEAR(s.display_jitter_ms, 6.666667, 0.05);
}

TEST(display_times_that_are_not_increasing_are_ignored)
{
	FrameStats stats;
	stats.onDisplayed(5'000'000'000ull);
	stats.onDisplayed(5'000'000'000ull); // same time again
	stats.onDisplayed(4'000'000'000ull); // earlier
	stats.onDisplayed(5'016'666'667ull);
	stats.onDisplayed(5'033'333'334ull);
	const StatsSnapshot s = stats.snapshot(6'000'000'000ull);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001);
}
```

Run: `build.bat` — expected: compile error (members missing). That is the failing state.

- [ ] **Step 2: Implement in `FrameStats`**

`frame_stats.h`: in `StatsSnapshot` add

```cpp
	double display_jitter_ms = 0.0;   // standard deviation of the intervals between display times (screen), not presents
	double display_interval_ms = 0.0; // their mean
```

in `FrameStats` add `void onDisplayed(uint64_t display_ns); // a present reached the screen at this time (increasing times only)` and members

```cpp
	std::array<uint64_t, kWindow> displayed_{};
	std::size_t displayed_count_ = 0;
	std::size_t displayed_next_ = 0;
```

`frame_stats.cpp`:

```cpp
void FrameStats::onDisplayed(uint64_t display_ns)
{
	if (displayed_count_) {
		const std::size_t last = (displayed_next_ + kWindow - 1) % kWindow;
		if (display_ns <= displayed_[last])
			return;
	}
	displayed_[displayed_next_] = display_ns;
	displayed_next_ = (displayed_next_ + 1) % kWindow;
	if (displayed_count_ < kWindow)
		++displayed_count_;
}
```

and in `snapshot`, before the `if (!count_) return s;` early return:

```cpp
	if (displayed_count_ >= 2) {
		const std::size_t first = (displayed_next_ + kWindow - displayed_count_) % kWindow;
		double sum = 0.0, sq = 0.0;
		for (std::size_t i = 1; i < displayed_count_; ++i) {
			const double ms = (double)(displayed_[(first + i) % kWindow] - displayed_[(first + i - 1) % kWindow]) / 1e6;
			sum += ms;
			sq += ms * ms;
		}
		const double n = (double)(displayed_count_ - 1);
		s.display_interval_ms = sum / n;
		if (displayed_count_ >= 3) {
			const double variance = sq / n - s.display_interval_ms * s.display_interval_ms;
			s.display_jitter_ms = variance > 0.0 ? std::sqrt(variance) : 0.0;
		}
	}
```

- [ ] **Step 3: Run the unit tests**

Run: `build.bat` — expected: the four new tests and all earlier tests pass.

- [ ] **Step 4: Presenter poll**

`clock.h`: add below `NowNs`:

```cpp
// A performance-counter tick count as NowNs() nanoseconds.
inline uint64_t QpcToNs(int64_t ticks)
{
	static const uint64_t freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return (uint64_t)f.QuadPart;
	}();
	const uint64_t t = (uint64_t)ticks;
	return (t / freq) * 1'000'000'000ull + (t % freq) * 1'000'000'000ull / freq;
}
```

`presenter.h`: after `waitForPace`:

```cpp
	// Display times of presents, for statistics: true and *display_ns (NowNs() clock) when a present that was
	// not reported before has reached the screen since the last call. Called by the output thread after each
	// present(); the default reports none.
	virtual bool pollDisplayTime(uint64_t *display_ns) { (void)display_ns; return false; }
```

`d3d11_presenter.h`: override and member `UINT last_displayed_count_ = 0;` (reset to 0 in `releaseAll` and after `init`).

`d3d11_presenter.cpp`:

```cpp
bool D3D11Presenter::pollDisplayTime(uint64_t *display_ns)
{
	DXGI_FRAME_STATISTICS fs = {};
	if (!swap_ || FAILED(swap_->GetFrameStatistics(&fs)) || fs.SyncQPCTime.QuadPart == 0)
		return false;
	if (fs.PresentCount == last_displayed_count_)
		return false;
	last_displayed_count_ = fs.PresentCount;
	*display_ns = QpcToNs(fs.SyncQPCTime.QuadPart);
	return true;
}
```

(`GetFrameStatistics` returns `DXGI_ERROR_FRAME_STATISTICS_DISJOINT` or `…_NOT_AVAILABLE` at times; `FAILED` then means "no new time", which is right. `#include "core/clock.h"` if not present.)

`output_stage.cpp`: after `noteResult(ok, ...)` inside the loop, when `ok`:

```cpp
				uint64_t display_ns = 0;
				if (ok && presenter_->pollDisplayTime(&display_ns)) {
					std::lock_guard<std::mutex> lock(stats_mutex_);
					stats_.onDisplayed(display_ns);
				}
```

- [ ] **Step 5: Show it in the checks' output**

In `src/app/ui_check.cpp` near line 140 (where `after.jitter_ms` is logged) and in the live-check report of `src/app/ui_check_framegen.cpp` (look for where its figures are written), add `display_jitter_ms` and `display_interval_ms` to the printed figures, labelled "display jitter" and "display interval". Do not change any pass/fail rule in this task: figures only.

- [ ] **Step 6: Build, run the checks, commit**

Run: `build.bat` — expected: no warnings, `unit`, `selftest`, `ui`, `frc` pass.

```bash
git add src tests
git commit -m "Report display-time jitter and interval from the swap chain's frame statistics"
```

---

### Task 2, as built (amendment of 2026-11-15)

The first cut of Task 2 (commit c26bc41, the steps above) measured wrongly: it asked for the statistics once after each present, and `GetFrameStatistics` knows only the newest shown present, so with frame generation every second present was never seen (display interval 22 ms, jitter 8 ms on the test pattern). A probe of the raw statistics showed: `PresentCount` and `SyncQPCTime` change together, once per shown present; `SyncRefreshCount` equals `PresentRefreshCount`; `SyncQPCTime` is the vertical blank that present was shown at; the count is the one `GetLastPresentCount` gave after `Present`. The timer resolution in the process is about 1 ms.

What is built instead:

- `IPresenter::pollDisplayed(DisplayedPresent *)` (count and display time of the newest shown present, once per present) and `IPresenter::lastPresentCount()`; `pollDisplayTime` is gone.
- `OutputStage::setDisplayTiming(bool)`, off by default. While on, the output thread wakes every 2 ms and polls; it keeps the count and pickup time of the last 16 real frames to find a shown present's pickup time. Turning it on starts the display figures again. Off, nothing is polled and the thread wakes as before.
- `FrameStats::onDisplayed(present_count, display_ns, pickup_ns)` and `restartDisplay()`. An interval counts only between presents whose counts follow each other; a gap adds to `display_missed`; a count that goes back starts again. The figures are running sums since the restart, not a rolling window: `display_interval_ms`, `display_jitter_ms`, `display_delay_ms` (pickup to screen, real frames), `displayed`, `display_missed`.
- The checks turn it on for their measuring periods and print one line (`check::DisplayLine`; `DisplayLine` in the self-test); `MainWindow::setDisplayTimingForCheck`. No pass/fail rule changed.

Measured on the test pattern (60 Hz monitor): Off at 30 fps: interval 33.31 ms, jitter 0.01 ms, pickup to screen 28.90 ms. Always x2: 151 presents timed in 2.5 s, 0 missed, interval 16.66 ms, jitter 0.01 ms, pickup to screen 45.72 ms (one refresh more than Off). 60 fps without generation: interval 16.66 ms, jitter 0.01 ms.

---

### Task 3: Measure on the real monitor, settle the judging and the audio delay, update the docs

**Files:**
- Modify: `src/app/ui_check_framegen.cpp`, `src/app/ui_check.cpp` (judging rules, only if the measurement supports it)
- Modify: `src/ui/main_window.cpp` (the automatic audio delay, only if the measurement supports it; comment at ~line 525)
- Modify: `HANDOFF.md`, `docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md` (Pacer section)

This task needs the real capture card; it is the controller's, not a fresh subagent's: the viewer and checks cannot share the card, and the owner's hands must be off the keyboard. Preconditions: OBS Studio is not running (the script refuses with exit 4 otherwise), the owner's viewer is closed, the console is on and shows a picture (not the card's "No Signal" screen).

- [ ] **Step 1: Runs.** From `scripts/run-check.ps1` (read its parameter list first): 60 s live runs at 30 fps for `off`, `auto` and `always` with the window on the 60 Hz primary monitor. Keep each report under `build\plan3\`.
- [ ] **Step 2: Read the figures.** For each run note present jitter, display jitter, display interval, generated frames, added delay, mean delay, dropped. The pass condition for this plan is: in `always` the display interval is within 0.5 ms of 16.67 ms and the display jitter is at most 2 ms (the owner's 60 Hz monitor); in `off` the same display interval holds with the 30 fps source at about 33.3 ms intervals of real frames. If a figure fails, report it with the numbers instead of moving the target: then try `IDXGIDevice1::SetMaximumFrameLatency(1)` as the HANDOFF's smaller step, rebuild and measure again; if it still fails, stop and report.
- [ ] **Step 3: Judging.** Switch the live check's jitter rule for frame generation from present jitter to display jitter (keep the 2 ms limit and the slow-monitor rule `output_drops_expected`), only if Step 2 passed; present jitter stays as a printed figure.
- [ ] **Step 4: Audio delay.** The automatic audio delay while generating is one monitor refresh. Compare the added delay measured now with that value. If the measured added delay (mean wait of a real frame behind its in-between frame) is within 3 ms of one refresh, keep the code and replace the "revisit" notes with the measurement; otherwise change the automatic delay to the measured added delay rounded to the nearest millisecond and say so in the commit message.
- [ ] **Step 5: Docs.** In `HANDOFF.md` replace "Next plans" item 0 by the result (figures, date, what was changed), and move the remaining items up. Replace the spec's Pacer section text that says the pacing is a known limit with what is built.
- [ ] **Step 6: Final check and commit.** `build.bat`, then ctest `unit`, `selftest`, `ui`, `frc` (all pass), then:

```bash
git add -A
git commit -m "Judge frame generation on display times; record the pacing measurements"
```
