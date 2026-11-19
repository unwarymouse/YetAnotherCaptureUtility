# Preview Window Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** View > Preview Window opens a second window that shows the same live capture with its own video settings (frame generation, VSync, scaling, frame rate limit), to compare looks side by side; crop and Keep Aspect Ratio follow the main window.

**Architecture:** The frame tap gets one more consumer, a preview source with its own queue and event, fed only while the preview is open; a second `OutputStage` with its own `D3D11Presenter` draws into the preview window. The preview's video settings live in `Settings::preview` (the `[preview]` group of `yavcu.ini`); the window works on a "view" (a copy of the main settings with the preview's video fields), so the existing helpers (`ScalingChoiceOf`, `SharpnessOf`, the exclusion rules) apply unchanged. The Video menu's shared entries are built by functions both windows call, and the decision and exclusion rules move to pure core functions both windows call.

**Tech Stack:** C++20, MSVC `/W4`, Qt 6 widgets, libobs (frame tap only), Direct3D 11, the repo's unit framework (`tests/check.h`), the engine check, the app's own checks.

**Spec:** `docs/superpowers/specs/2026-11-18-frame-rate-limit-and-preview-design.md`, section "Plan 13: the preview window". Every statement in it is binding; read it before starting a task. Decisions this plan adds where the spec is silent (binding too):
- The preview's status messages go to the main window's status bar, prefixed `Preview: ` (the preview has no status bar). Its one-time notices are the main window's (shared flags; spec).
- The preview's frame generation does not change the sound's delay: the sound follows the main window.
- A full preview queue: the tap does not push into it (counted as `skipped` for the preview only) and marks it overflowed; the preview's next pop discards everything queued and waits for the next fresh frame, so it never copies a slot the tap may be rewriting.
- Closing the preview window (its close button, View > Close Preview, or View > Preview Window unticked) sets `preview.open` false; closing the main window closes the preview but keeps `preview.open` as it was, so it reopens at the next start.

## Global Constraints

- Work on branch `plan-13-preview-window`; never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20. LF line endings. Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Nothing under `obs-studio/` is touched; OBS headers only under `src/engine/`.
- Implementers do not run the live or first-run check. Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility`, `dist\bin\64bit\yavcu.ini`, `dist\bin\64bit\shader-cache` or `dist\bin\64bit\shader-cache-checks`.
- Texts, exactly: View menu entry `Pre&view Window` (access key V; P is Take Screenshot (Processed)) (a tick entry, after Advanced Status Bar's group, object name `previewWindow`); the preview's title `Preview - Yet Another Video Capture Utility`; its menu bar `Vi&deo` (as the main window's) then `&View`; Video holds `Frame &Generation` (with `&Target Frame Rate...`), `Frame Rate &Limit`, `&VSync`, `&Scaling` (with `S&harpness...` and `Scale Fac&tor...`), separator, `Copy Settings from &Main Window`; View holds `&Fullscreen` (Alt+Enter) and `&Close Preview`. Entries shared with the main window keep the main window's texts, access keys and object names.
- Messages of the preview: the main window's message for the same action, prefixed `Preview: ` (for example `Preview: Frame rate limit 20 fps; frame generation off`); `Preview: settings copied from the main window`; `Preview window open`, `Preview window closed` (no prefix).
- `[preview]` keys: `open`, `initialized` (the first open has copied the main window's settings), `window_geometry` (base64 like `[view] window_geometry`), `fullscreen`, `framegen_mode`, `target_fps`, `vsync`, `frame_rate_limit`, `scaling`, `scale_mode`, `scale_percent`, `sharpness_bilinear_cas`, `sharpness_fsr1`, `sharpness_nis`, `sharpness_sgsr`; same value rules as their main-window keys; a limit with frame generation loads with frame generation Off.
- The main window's behaviour, texts and checks stay as they are; the refactor of Task 3 changes no line of any existing check's expectation.
- The program sends no announcement to a screen reader. Do not weaken or remove an existing check or tolerance; where this plan changes one, the step says why and what stays judged.
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A`; load- or desktop-dependent `selftest`/`ui` lines (the generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, "no window of the check took the keyboard focus", "... title bar is readable on screen") may fail once: rerun that entry once and report both runs. Any other failing line is the implementer's.
- Commit messages end with `Co-Authored-By: Claude <model> <noreply@anthropic.com>` with the implementer's own model name.
- Comments in plain full sentences, tabs, the surrounding code's style. New files go into `src/CMakeLists.txt` / `tests/CMakeLists.txt` next to their neighbours.

### Commands (PowerShell, repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Reports: `build\app\selftest-report.txt`, `build\app\ui-check-report.txt`.
- Build only: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`.
- Unit tests: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^unit$' --output-on-failure` (the test exe run directly misses a DLL).
- One ctest entry: `& $CTest --test-dir build\app -C RelWithDebInfo -R '^(engine|selftest|ui)$' --output-on-failure` (pick one).

---

## File structure

| File | Task | Responsibility |
| --- | --- | --- |
| `src/core/settings.h`, `.cpp`, `tests/test_settings.cpp` | 1 | `PreviewSettings`, the `[preview]` group, `PreviewView`, `StorePreviewVideo`, `CopyMainVideoToPreview`, `ChooseFrameRateLimit`, `ChooseFrameGenMode`. |
| `src/core/framegen.h`, `.cpp`, `tests/test_framegen.cpp` | 1 | `GenerationRequest`, `DecideGeneration`. |
| `src/core/status_text.h`, `.cpp`, `tests/test_status_text.cpp` | 1 | `FrameGenModeMessage`. |
| `src/engine/frame_tap.h`, `.cpp`, `src/engine/engine.h`, `.cpp`, `tests/engine_check.cpp` | 2 | The preview source; `Engine::previewFrames()`, `Engine::setPreviewFrames(bool)`. |
| `src/app/selftest_preview.h`, `.cpp` (new), `src/app/selftest.cpp` | 2 | Two output stages on one tap. |
| `src/ui/video_menu.h`, `.cpp` (new) | 3 | The shared Video menu entries, their ticks, the four dialogs' runs. |
| `src/ui/main_window*.cpp`, `main_window.h` | 3, 4 | Uses the shared builders and core rules (3); the preview's entry, crop/aspect following, start-up reopening (4). |
| `src/ui/preview_window.h`, `.cpp` (new) | 4 | The preview window. |
| `src/app/ui_check_preview.cpp` (new), `ui_check_sections.h`, `ui_check.cpp` | 4 | The `ui` section. |
| `src/app/main.cpp`, `ui_check.h`, `ui_check.cpp`, `scripts/run-check.ps1`, `HANDOFF.md` | 5 | `--preview` / `-Preview`; HANDOFF. |

---

### Task 1: The preview's settings and the shared rules (core)

**Files:** `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/core/framegen.h`, `src/core/framegen.cpp`, `tests/test_framegen.cpp`, `src/core/status_text.h`, `src/core/status_text.cpp`, `tests/test_status_text.cpp`.

**Interfaces (produces):**
```cpp
// settings.h, before struct Settings:
// The preview window's own settings (plan 13): its video settings (the main window's keys of the same names) and its window.
struct PreviewSettings {
	bool open = false;        // it was open when the program ended: it reopens at the next start
	bool initialized = false; // its first open copied the main window's video settings
	QByteArray window_geometry;
	bool fullscreen = false;
	FrameGenMode framegen_mode = FrameGenMode::Off;
	int framegen_target_fps = 0;
	bool vsync = true;
	int frame_rate_limit = 0;
	ScalingFilter scaling = ScalingFilter::Bilinear;
	ScaleMode scale_mode = ScaleMode::Fit;
	int scale_percent = kScalePercentDefault;
	int sharpness_bilinear_cas = kDefaultSharpnessCas;
	int sharpness_fsr1 = kDefaultSharpnessFsr1;
	int sharpness_nis = kDefaultSharpnessNis;
	int sharpness_sgsr = kDefaultSharpnessSgsr;
	bool operator==(const PreviewSettings &) const = default;
};
// In struct Settings, after key_sync_test:
PreviewSettings preview;
// After the existing free functions:
// The settings the preview window works with: the main settings with the preview's video fields in place of the main
// window's (crop, Keep Aspect Ratio and every other field stay the main window's).
Settings PreviewView(const Settings &main);
// Writes the video fields of a view back into main.preview (and nothing else).
void StorePreviewVideo(Settings *main, const Settings &view);
// main.preview's video fields become the main window's; initialized becomes true.
void CopyMainVideoToPreview(Settings *main);
// The exclusion of plan 12 as rules on a Settings value: sets the limit (0 off) and, when it is above 0, frame generation
// Off; true when frame generation was on and is now off. Invalid values read as 0.
bool ChooseFrameRateLimit(Settings *s, int fps);
// Sets the mode and, for any mode but Off, the limit 0; true when a limit was on and is now off.
bool ChooseFrameGenMode(Settings *s, FrameGenMode mode);

// framegen.h:
// What the output stage is asked to run (MainWindow::updateFrameGeneration's decision, plan 13 makes it shared).
struct GenerationRequest {
	GenerationKind kind = GenerationKind::Off;
	int target_fps = 0; // Adaptive without a multiplier only
	int multiplier = 0; // x3 and x4 only
	bool operator==(const GenerationRequest &) const = default;
};
// From the mode, Adaptive's target, the two rates (0 = not known) and whether frame generation failed since the mode was
// chosen (a failed one asks for Off).
GenerationRequest DecideGeneration(FrameGenMode mode, int target_fps, double capture_fps, double monitor_hz, bool failed);

// status_text.h:
// The message of a Frame Generation entry, as the main window shows it: "Frame generation off", "Frame generation automatic",
// "Frame generation always x2", MultiplierMessage(3 or 4), or AdaptiveMessage(target_fps, monitor_hz).
std::string FrameGenModeMessage(FrameGenMode mode, int target_fps, double monitor_hz);
```

- [ ] **Step 1: Failing tests**

`tests/test_settings.cpp` (append):
```cpp
TEST(settings_preview_defaults_round_trip_and_exclusion)
{
	const Settings defaults;
	CHECK(!defaults.preview.open && !defaults.preview.initialized && defaults.preview.vsync);
	CHECK(defaults.preview.framegen_mode == yavcu::FrameGenMode::Off && defaults.preview.frame_rate_limit == 0);
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	s.preview.open = true;
	s.preview.initialized = true;
	s.preview.window_geometry = QByteArray("\x01\x02geometry", 10);
	s.preview.fullscreen = true;
	s.preview.framegen_mode = yavcu::FrameGenMode::X3;
	s.preview.framegen_target_fps = 90;
	s.preview.vsync = false;
	s.preview.scaling = yavcu::ScalingFilter::Fsr1;
	s.preview.scale_mode = yavcu::ScaleMode::Custom;
	s.preview.scale_percent = 150;
	s.preview.sharpness_fsr1 = 33;
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("[preview]\nopen=true\ninitialized=true\n"));
	Settings loaded;
	CHECK(LoadSettings(path, &loaded) == LoadResult::Loaded);
	CHECK(loaded.preview == s.preview);
	CHECK(WriteBytes(path, "[preview]\nframegen_mode=adaptive\nframe_rate_limit=20\ntarget_fps=7\n"));
	QStringList warnings;
	CHECK(LoadSettings(path, &loaded, &warnings) == LoadResult::Loaded);
	CHECK(loaded.preview.framegen_mode == yavcu::FrameGenMode::Off && loaded.preview.frame_rate_limit == 20);
	CHECK_EQ(loaded.preview.framegen_target_fps, 0);
	CHECK_EQ(warnings.size(), 2); // the bad target and the exclusion
}

TEST(settings_preview_view_store_and_copy)
{
	Settings main;
	main.framegen_mode = yavcu::FrameGenMode::Adaptive;
	main.vsync = false;
	main.scaling = yavcu::ScalingFilter::Nis;
	main.crop_top = 12;
	main.keep_aspect = false;
	main.preview.scaling = yavcu::ScalingFilter::Xbr;
	main.preview.frame_rate_limit = 15;
	Settings view = PreviewView(main);
	CHECK(view.scaling == yavcu::ScalingFilter::Xbr && view.frame_rate_limit == 15);
	CHECK(view.framegen_mode == yavcu::FrameGenMode::Off && view.vsync);
	CHECK(view.crop_top == 12 && !view.keep_aspect); // crop and aspect stay the main window's
	view.scale_percent = 300;
	view.scale_mode = yavcu::ScaleMode::Custom;
	view.crop_top = 99; // not a preview field: not stored
	StorePreviewVideo(&main, view);
	CHECK(main.preview.scale_percent == 300 && main.preview.scale_mode == yavcu::ScaleMode::Custom);
	CHECK_EQ(main.crop_top, 12);
	CHECK(main.scaling == yavcu::ScalingFilter::Nis); // the main window's own fields are untouched
	CopyMainVideoToPreview(&main);
	CHECK(main.preview.initialized && main.preview.framegen_mode == yavcu::FrameGenMode::Adaptive);
	CHECK(main.preview.scaling == yavcu::ScalingFilter::Nis && !main.preview.vsync && main.preview.frame_rate_limit == 0);
}

TEST(settings_choose_limit_and_mode_keep_them_exclusive)
{
	Settings s;
	s.framegen_mode = yavcu::FrameGenMode::Always;
	CHECK(yavcu::ChooseFrameRateLimit(&s, 20));
	CHECK(s.frame_rate_limit == 20 && s.framegen_mode == yavcu::FrameGenMode::Off);
	CHECK(!yavcu::ChooseFrameRateLimit(&s, 10)); // frame generation was off already
	CHECK(yavcu::ChooseFrameGenMode(&s, yavcu::FrameGenMode::X4));
	CHECK(s.frame_rate_limit == 0 && s.framegen_mode == yavcu::FrameGenMode::X4);
	CHECK(!yavcu::ChooseFrameGenMode(&s, yavcu::FrameGenMode::Off));
	s.frame_rate_limit = 30;
	CHECK(!yavcu::ChooseFrameGenMode(&s, yavcu::FrameGenMode::Off)); // Off leaves the limit alone
	CHECK_EQ(s.frame_rate_limit, 30);
	CHECK(!yavcu::ChooseFrameRateLimit(&s, 500));
	CHECK_EQ(s.frame_rate_limit, 0); // an invalid value reads as 0
}
```
(`PreviewView`, `StorePreviewVideo`, `CopyMainVideoToPreview` need `using` lines or the `yavcu::` prefix, as the file's other tests do.)

`tests/test_framegen.cpp` (append):
```cpp
TEST(framegen_decide_generation)
{
	using yavcu::DecideGeneration;
	using yavcu::GenerationKind;
	using yavcu::FrameGenMode;
	CHECK(DecideGeneration(FrameGenMode::Off, 0, 30, 60, false).kind == GenerationKind::Off);
	CHECK(DecideGeneration(FrameGenMode::Auto, 0, 30, 60, false).kind == GenerationKind::AmdX2);
	CHECK(DecideGeneration(FrameGenMode::Auto, 0, 60, 60, false).kind == GenerationKind::Off);
	CHECK(DecideGeneration(FrameGenMode::Always, 0, 60, 60, false).kind == GenerationKind::AmdX2);
	const yavcu::GenerationRequest adaptive = DecideGeneration(FrameGenMode::Adaptive, 90, 30, 60, false);
	CHECK(adaptive.kind == GenerationKind::Adaptive && adaptive.target_fps == 90 && adaptive.multiplier == 0);
	const yavcu::GenerationRequest x3 = DecideGeneration(FrameGenMode::X3, 90, 30, 60, false);
	CHECK(x3.kind == GenerationKind::Adaptive && x3.target_fps == 0 && x3.multiplier == 3);
	CHECK(DecideGeneration(FrameGenMode::X4, 0, 0, 0, false).multiplier == 4);
	CHECK(DecideGeneration(FrameGenMode::Always, 0, 30, 60, true) == yavcu::GenerationRequest{});
}
```

`tests/test_status_text.cpp` (append):
```cpp
TEST(status_text_frame_gen_mode_message)
{
	using yavcu::FrameGenMode;
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::Off, 0, 60), std::string("Frame generation off"));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::Auto, 0, 60), std::string("Frame generation automatic"));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::Always, 0, 60), std::string("Frame generation always x2"));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::X3, 0, 60), yavcu::MultiplierMessage(3));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::X4, 0, 60), yavcu::MultiplierMessage(4));
	CHECK_EQ(yavcu::FrameGenModeMessage(FrameGenMode::Adaptive, 90, 60), yavcu::AdaptiveMessage(90, 60));
}
```
(Find where `MultiplierMessage` and `AdaptiveMessage` are declared — `core/adaptive.h` or `core/status_text.h` — and include that header.)

- [ ] **Step 2: Build; expect compile failures** (the new names do not exist).

- [ ] **Step 3: Implement**

`DecideGeneration` (framegen.cpp) is `MainWindow::updateFrameGeneration`'s decision moved verbatim:
```cpp
GenerationRequest DecideGeneration(FrameGenMode mode, int target_fps, double capture_fps, double monitor_hz, bool failed)
{
	GenerationRequest r;
	if (failed || !FrameGenActive(mode, capture_fps, monitor_hz))
		return r;
	const int multiplier = FrameGenMultiplier(mode);
	r.kind = UsesOwnGenerator(mode) ? GenerationKind::Adaptive : GenerationKind::AmdX2;
	r.target_fps = r.kind == GenerationKind::Adaptive && !multiplier ? target_fps : 0;
	r.multiplier = r.kind == GenerationKind::Adaptive ? multiplier : 0;
	return r;
}
```
`FrameGenModeMessage` (status_text.cpp) returns the strings above (the main window's current `tr()` texts are the same English words).

`ChooseFrameRateLimit` / `ChooseFrameGenMode` (settings.cpp):
```cpp
bool ChooseFrameRateLimit(Settings *s, int fps)
{
	fps = ValidFrameRateLimit(fps) ? fps : 0;
	const bool gen_turned_off = fps > 0 && s->framegen_mode != FrameGenMode::Off;
	s->frame_rate_limit = fps;
	if (gen_turned_off)
		s->framegen_mode = FrameGenMode::Off;
	return gen_turned_off;
}

bool ChooseFrameGenMode(Settings *s, FrameGenMode mode)
{
	const bool limit_turned_off = mode != FrameGenMode::Off && s->frame_rate_limit > 0;
	if (limit_turned_off)
		s->frame_rate_limit = 0;
	s->framegen_mode = mode;
	return limit_turned_off;
}
```
`PreviewView`, `StorePreviewVideo`, `CopyMainVideoToPreview`: field-by-field copies of the eleven video fields (framegen_mode, framegen_target_fps, vsync, frame_rate_limit, scaling, scale_mode, scale_percent and the four sharpness values) between `Settings` and `PreviewSettings`; `CopyMainVideoToPreview` also sets `initialized = true`. Write one private helper for each direction and use it in all three, so the field list exists twice at most (one per direction).

The `[preview]` group: save after `[keys]` with the keys of Global Constraints in that order (`open`, `initialized`, `window_geometry`, `fullscreen`, then the video keys in the order of `PreviewSettings`); load each with the same reader call and rule as its main-window key (`framegen.mode` → `preview.framegen_mode` parsed with `ParseFrameGenMode` and the same warning text with `preview.` in the key name; `target_fps` with `ValidTargetFps`; `frame_rate_limit` with `r.integer(..., 0, kFrameLimitMax)`; `scaling`/`scale_mode` parsed; `scale_percent` and sharpness with `r.integer`), then the exclusion rule for the preview with the warning `preview.frame_rate_limit=%1 and preview.framegen_mode=%2: they are exclusive; frame generation is off`. Add the `[preview]` keys to the file's header comment in one line. The legacy JSON loader does not know `[preview]` (defaults).

- [ ] **Step 4: Run the unit tests** — all pass (the existing ones too; `settings_video_round_trips` checks a `[video]` substring and is not affected by a new group at the end).

- [ ] **Step 5: Commit** — `git commit -m "Preview settings and the shared generation and exclusion rules (core)"`.

---

### Task 2: The preview source in the frame tap, the engine check and the self-test

**Files:** `src/engine/frame_tap.h`, `.cpp`, `src/engine/engine.h`, `.cpp`, `tests/engine_check.cpp`; create `src/app/selftest_preview.h`, `.cpp`; modify `src/app/selftest.cpp`, `src/CMakeLists.txt`.

**Interfaces (produces):**
```cpp
// frame_tap.h, FrameTap public:
// The preview window's frames (plan 13): a second consumer with its own queue and event. Fed only while on; the main
// consumer (pop, frameEvent) is never held back by it. A full preview queue skips the preview only (counted in the preview
// source's loss().skipped) and makes its next pop discard everything queued, so it never takes a slot the tap may be
// rewriting. withRing is the tap's own. Turning it on also discards what an earlier subscription left queued.
IFrameSource &previewSource();
void setPreviewOn(bool on); // any thread
// engine.h, Engine public:
IFrameSource &previewFrames();     // FrameTap::previewSource()
void setPreviewFrames(bool on);    // FrameTap::setPreviewOn
// selftest_preview.h
namespace yavcu::selftest { void CheckPreviewStage(Engine &engine, OutputStage &main_stage); }
```

- [ ] **Step 1: The engine check first** (`tests/engine_check.cpp`, a new section after the "frames are published again once consuming resumes" part, while the 30 fps pattern runs):

```cpp
	// The preview source (plan 13): a second consumer gets every published frame while on, and the main consumer loses
	// nothing to it, also while the preview does not consume.
	{
		yavcu::IFrameSource &preview = engine.previewFrames();
		engine.setPreviewFrames(true);
		while (tap.pop(&message)) {
		}
		yavcu::FrameMessage pm;
		while (preview.pop(&pm)) {
		}
		const uint64_t before_handoffs = tap.handoffs();
		int main_popped = 0, preview_popped = 0;
		uint64_t last_main = 0, last_preview = 0;
		bool same_order = true;
		const DWORD start = GetTickCount();
		while (GetTickCount() - start < 2000) {
			while (tap.pop(&message)) {
				++main_popped;
				last_main = message.serial;
			}
			while (preview.pop(&pm)) {
				++preview_popped;
				same_order = same_order && pm.serial > last_preview;
				last_preview = pm.serial;
			}
			Sleep(5);
		}
		const uint64_t published = tap.handoffs() - before_handoffs;
		std::printf("preview source, 2 s: %llu published, main received %d, preview received %d\n",
			    (unsigned long long)published, main_popped, preview_popped);
		Check(main_popped >= 50 && std::abs(main_popped - preview_popped) <= 2 && same_order,
		      "with the preview on, the main and the preview consumer each receive every published frame");
		Check(WaitForSingleObject(preview.frameEvent(), 1000) == WAIT_OBJECT_0, "the preview's frame event is signalled");

		// The preview stalls for 1 second: the main consumer keeps receiving every frame, the tap skips nothing for it.
		const uint64_t main_skipped_before = tap.skipped();
		const uint64_t preview_skipped_before = preview.loss().skipped;
		int stalled_main = 0;
		const DWORD stall_start = GetTickCount();
		while (GetTickCount() - stall_start < 1000) {
			while (tap.pop(&message))
				++stalled_main;
			Sleep(5);
		}
		const uint64_t preview_skipped = preview.loss().skipped - preview_skipped_before;
		std::printf("preview stalled 1 s: main received %d, main skipped %llu, preview skipped %llu\n", stalled_main,
			    (unsigned long long)(tap.skipped() - main_skipped_before), (unsigned long long)preview_skipped);
		Check(stalled_main >= 25 && tap.skipped() == main_skipped_before,
		      "a stalled preview costs the main consumer nothing (every frame received, none skipped)");
		Check(preview_skipped >= 5, "the stalled preview's own queue overflows and counts its skips");
		// After an overflow the first pop discards the stale queue; fresh frames follow.
		int after_overflow = 0;
		const DWORD resume_start = GetTickCount();
		while (GetTickCount() - resume_start < 500) {
			while (tap.pop(&message)) {
			}
			while (preview.pop(&pm))
				++after_overflow;
			Sleep(5);
		}
		Check(after_overflow >= 10, "after the overflow the preview receives fresh frames again");

		// Off: nothing more reaches the preview; the main consumer keeps receiving.
		engine.setPreviewFrames(false);
		Sleep(100);
		while (preview.pop(&pm)) {
		}
		int off_preview = 0, off_main = 0;
		const DWORD off_start = GetTickCount();
		while (GetTickCount() - off_start < 500) {
			while (tap.pop(&message))
				++off_main;
			while (preview.pop(&pm))
				++off_preview;
			Sleep(5);
		}
		Check(off_preview == 0 && off_main >= 10, "with the preview off nothing reaches it and the main consumer keeps receiving");
	}
```
Expected first: does not compile (`previewFrames` missing).

- [ ] **Step 2: Implement the preview source**

In `frame_tap.cpp`'s `Impl`, next to `queue` and `event`:
```cpp
	// The preview's consumer (plan 13). The graphics thread pushes into it only while on; the preview's output thread pops.
	struct PreviewSource final : IFrameSource {
		Impl *tap = nullptr;
		FrameQueue queue;
		HANDLE event = nullptr;
		std::atomic<bool> on{false};
		std::atomic<bool> overflowed{false}; // set by the graphics thread, taken by pop
		std::atomic<uint64_t> skipped{0};
		bool pop(FrameMessage *message) override
		{
			if (overflowed.exchange(false)) {
				// Everything queued may name slots the tap has written again since: drop it, wait for a fresh frame.
				FrameMessage stale;
				while (queue.pop(stale)) {
				}
				return false;
			}
			return queue.pop(*message);
		}
		void *frameEvent() const override { return event; }
		void withRing(const std::function<void(const RingInfo &)> &fn) override;
		SourceLoss loss() const override;
	} preview;
```
(`withRing` locks `tap->ring_mutex` and calls `fn(tap->ring)`; `loss()` is the tap's loss with `skipped` replaced by the tap's `skipped` plus this source's `skipped`. Define both out of line after `Impl`.) Create `preview.event` with `CreateEventW(nullptr, FALSE, FALSE, nullptr)` where `event` is created and close it where `event` is closed; set `preview.tap = this` in `Impl`'s construction.

In `publish`, after `SetEvent(event);`:
```cpp
		if (preview.on.load(std::memory_order_acquire)) {
			if (preview.queue.push(message)) {
				SetEvent(preview.event);
			} else {
				++preview.skipped;
				preview.overflowed = true;
			}
		}
```
`FrameTap::previewSource()` returns `d->preview`; `FrameTap::setPreviewOn(bool on)`: when turning on, `d->preview.overflowed = true` first (the next pop discards leftovers of an earlier subscription), then `d->preview.on = on`. `Engine::previewFrames()` / `setPreviewFrames(bool)` forward to the tap.

Build and run the `engine` entry: the new lines pass (the known sound-device line still fails).

- [ ] **Step 3: The self-test section** (`src/app/selftest_preview.h`, `.cpp`), called from `selftest.cpp` right after `CheckFrameRateLimit(stage, engine.tap());` (the 30 fps pattern runs, the main stage presents into its window):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class Engine;
class OutputStage;
namespace selftest {
// The preview (plan 13) on the 30 fps test pattern: a second output stage on the preview source, in a window of its own,
// presents every frame as the main stage does; opening and closing it costs the main stage no frame.
void CheckPreviewStage(Engine &engine, OutputStage &main_stage);
} // namespace selftest
} // namespace yavcu
```
The section creates a second popup window like the self-test's own (the same window class, `WS_EX_NOACTIVATE`, `WS_POPUP`, 320x180 at (720, 60), shown with `SW_SHOWNOACTIVATE`), turns the preview source on, starts an `OutputStage(engine.previewFrames(), std::make_unique<D3D11Presenter>())` on it, waits 500 ms, then over 3 s reads both stages' `stats()` and the tap's handoffs:
- `Check(preview presented >= 85 % of handoffs, "the preview stage presents the frames of the preview source (at least 85 % in 3 s)")`;
- `Check(main presented + main dropped + main limited is within 2 of handoffs and main dropped <= 1, "with the preview open the main stage still takes every frame")`;
- then `stop()`s and destroys the preview stage, turns the source off, and over the next 2 s checks the main stage still presents (at least 55) and the tap skipped nothing more: `"closing the preview costs the main stage no frame"`. Destroys its window. Print each period's figures as a line. Add the files to the executable's sources next to `app/selftest_limit.*`.

Run the self-test entry: PASS, its total time printed (it was about 178 s of its 240 s limit; this section adds about 7 s).

- [ ] **Step 4: Commit** — `git commit -m "Frame tap: a preview source; engine check and self-test with two output stages"`.

---

### Task 3: The shared Video menu entries and rules in the main window (refactor, no change of behaviour)

**Files:** create `src/ui/video_menu.h`, `.cpp`; modify `src/ui/main_window.h`, `main_window_menus.cpp`, `main_window_video.cpp`, `src/CMakeLists.txt`.

**Interfaces (produces):**
```cpp
// ui/video_menu.h
// The Video menu's entries the main window and the preview window share (plan 13): the same texts, access keys, object names
// and tick behaviour. Each builder takes the settings the ticks start from and what each entry does.
struct VideoMenuActions {
	std::function<void(yavcu::FrameGenMode)> frame_gen; // an entry of Frame Generation
	std::function<void()> target_fps;                   // Target Frame Rate...
	std::function<void(int)> frame_limit;               // an entry of Frame Rate Limit; 0 is Off
	std::function<void()> frame_limit_custom;           // Custom...
	std::function<void(bool)> vsync;                    // VSync toggled
	std::function<void(yavcu::ScalingFilter)> scaling;  // a filter of Scaling
	std::function<void()> sharpness;                    // Sharpness...
	std::function<void()> scale_factor;                 // Scale Factor...
};
QMenu *AddFrameGenMenu(QMenu *video, const yavcu::Settings &s, const VideoMenuActions &a);
QMenu *AddFrameLimitMenu(QMenu *video, const yavcu::Settings &s, const VideoMenuActions &a);
QAction *AddVsyncAction(QMenu *video, const yavcu::Settings &s, const VideoMenuActions &a);
QMenu *AddScalingMenu(QMenu *video, const yavcu::Settings &s, const VideoMenuActions &a, QAction **sharpness_action);
// The ticks after a change made elsewhere (the exclusion): entries are found by object name under root.
void TickFrameGen(QObject *root, yavcu::FrameGenMode mode);
void TickFrameLimit(QObject *root, int fps);
// Enables Sharpness... for a filter that has one and sets its status tip.
void UpdateSharpnessAction(QAction *sharpness, yavcu::ScalingFilter filter);
// The four dialogs: false (nothing to apply) on Cancel or an unchanged value.
bool AskTargetFps(QWidget *parent, int current, int *chosen);
bool AskFrameLimit(QWidget *parent, int current, int *chosen);
bool AskSharpness(QWidget *parent, const yavcu::Settings &s, int *chosen);
bool AskScaleFactor(QWidget *parent, const yavcu::Settings &s, yavcu::ScaleMode *mode, int *percent);
```

- [ ] **Step 1: Move the code.** Each builder is the main window's current code for that part, moved verbatim from `main_window_menus.cpp` with `settings_` → `s` and the `connect(... this, [this ...] { applyX(...); })` calls → `QObject::connect(action, &QAction::triggered, video, [a ...] { a.x(...); })` (the menu as context object). Specifically:
- `AddFrameGenMenu`: the Frame Generation submenu with its three plain entries, Always x3/x4 (with their status tips), Adaptive (with its status tip), separator and Target Frame Rate... (status tip), object names `frameGen`, `frameGen0`..`frameGen5`, `targetFrameRate`.
- `AddFrameLimitMenu`: plan 12's submenu (object names `frameRateLimit`, `frameLimit0`, `frameLimit10`.. `frameLimitCustom`, status tips) — its Custom... lambda calls `a.frame_limit_custom()` and the caller re-ticks on Cancel (`TickFrameLimit`).
- `AddVsyncAction`: `&VSync` (object name `vsync`, checkable, status tip), `toggled` → `a.vsync(on)`.
- `AddScalingMenu`: the filters (`scaling0`..), separator, `S&harpness...` (`sharpness`), `Scale Fac&tor...` (`scaleFactor`); `*sharpness_action` receives the Sharpness... action.
- `TickFrameGen` / `TickFrameLimit`: plan 12's `syncFrameGenActions` / `syncFrameLimitActions` bodies with `findChild` on `root`.
- `UpdateSharpnessAction`: `MainWindow::updateSharpnessAction`'s body.
- The four `Ask...`: the dialog code of the four current lambdas (TargetFrameRateDialog, FrameRateLimitDialog, SharpnessDialog with the filter's name, ScaleFactorDialog with its "same" rule).

- [ ] **Step 2: The main window uses them.** In `buildMenus`, the Video menu becomes (order and every other entry unchanged):
```cpp
	const VideoMenuActions actions = mainVideoActions(); // a private helper filling the eight functions with this window's apply calls
	AddFrameGenMenu(video, settings_, actions);
	AddFrameLimitMenu(video, settings_, actions);
	aspect_action_ = ... (unchanged)
	AddVsyncAction(video, settings_, actions);
	... Crop... (unchanged)
	AddScalingMenu(video, settings_, actions, &sharpness_action_);
	updateSharpnessAction();
```
`mainVideoActions()`'s `vsync` function is the current VSync `toggled` body; `target_fps` calls `AskTargetFps` then `applyTargetFps`; `frame_limit_custom` calls `AskFrameLimit` then `applyFrameRateLimit`, else `TickFrameLimit(this, settings_.frame_rate_limit)`; `sharpness`/`scale_factor` likewise. `syncFrameLimitActions()`/`syncFrameGenActions()` become calls of `TickFrameLimit(this, ...)`/`TickFrameGen(this, ...)` (remove the two members); `updateSharpnessAction()` calls `UpdateSharpnessAction(sharpness_action_, settings_.scaling)`.

`applyFrameRateLimit` and `applyFrameGenMode` use `ChooseFrameRateLimit(&settings_, fps)` / `ChooseFrameGenMode(&settings_, mode)` for the setting changes (the rest of each function stays: ticks, stage, `frame_gen_failed_`, field, message, notices, save). `applyFrameGenMode`'s message is `QString::fromStdString(FrameGenModeMessage(mode, settings_.framegen_target_fps, monitorHz()))` plus the suffix. `updateFrameGeneration` uses `DecideGeneration(settings_.framegen_mode, settings_.framegen_target_fps, capture_fps, monitorHz(), frame_gen_failed_)` and compares the result with a new member `GenerationRequest requested_` that replaces `requested_kind_`, `requested_target_`, `requested_multiplier_` (every use of the three reads the member's fields; `frame_gen_wanted_` stays).

- [ ] **Step 3: Build and run the `ui` check** (and `unit`). Expected: no warning, `ui` PASS with no change to any line's expectation. Compare the new report's Video-menu, Frame Generation, Frame Rate Limit, Scaling and x3/x4 lines with the previous run's (`git stash` is not needed: the line texts are fixed; report any line whose printed figures changed beyond timing).

- [ ] **Step 4: Commit** — `git commit -m "Video menu: shared builders and rules; the main window uses them (no change of behaviour)"`.

---

### Task 4: The preview window

**Files:** create `src/ui/preview_window.h`, `.cpp`, `src/app/ui_check_preview.cpp`; modify `src/ui/main_window.h`, `main_window.cpp`, `main_window_menus.cpp`, `main_window_video.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt`.

**Interfaces:**
- Consumes: Task 1 (`PreviewView`, `StorePreviewVideo`, `CopyMainVideoToPreview`, `ChooseFrameRateLimit`, `ChooseFrameGenMode`, `DecideGeneration`, `FrameGenModeMessage`), Task 2 (`Engine::previewFrames`, `setPreviewFrames`), Task 3 (`video_menu.h`).
- Produces:
```cpp
// preview_window.h
class PreviewWindow : public QMainWindow {
	Q_OBJECT
public:
	// Made and owned by the main window; draws the preview source into its picture widget with an output stage of its own.
	PreviewWindow(MainWindow &owner, yavcu::Engine &engine, bool show_without_activating);
	~PreviewWindow() override;
	// The main window's crop or Keep Aspect Ratio changed: applied to the preview's output at once.
	void followCrop(const yavcu::Crop &crop);
	void followKeepAspect(bool keep);
	// Copy Settings from Main Window: the preview's video settings become the main window's.
	void copyFromMain();
	yavcu::StatsSnapshot stats() const;   // the preview stage's (checks)
	// Checks: a copy of the next new frame as the preview presents it (OutputStage::captureFrame).
	bool captureFrameForCheck(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height, uint32_t timeout_ms);
	bool frameGenerationActive() const;   // the preview stage's
	// The main window closes: stop without changing Settings::preview.open.
	void shutDown();
signals:
	void closedByUser(); // its close button or View > Close Preview
protected:
	void closeEvent(QCloseEvent *event) override;
};
// main_window.h, public:
// View > Preview Window (plan 13): opens or closes the preview; the window, if open, for the checks.
void setPreviewOpen(bool open);
PreviewWindow *previewWindow() const { return preview_.get(); }
```

- [ ] **Step 1: Write the `ui` section first** (`src/app/ui_check_preview.cpp`, `void CheckPreviewWindow(MainWindow &window)`, declared in `ui_check_sections.h`, called in the test-pattern part of `ui_check.cpp` right after `CheckFrameRateLimit(window)`). It must check, each as its own line:
1. View > Preview Window exists after Advanced Status Bar's entries with the access key P and unique keys in the View menu; it starts unticked and no preview exists.
2. Triggering it opens the preview: the window exists, is visible, its title is `Preview - Yet Another Video Capture Utility`, its menu titles are Video and View, the message `Preview window open` appeared, and the entry is ticked.
3. The first open copied the main window's video settings: `window.settings().preview.initialized` and its video fields equal the main window's (compare through `PreviewView(window.settings())` against the main settings' fields).
4. Its Video menu entries are `Frame &Generation`, `Frame Rate &Limit`, `&VSync`, `&Scaling`, `Copy Settings from &Main Window` (in this order, unique keys); its View menu `&Fullscreen`, `&Close Preview`.
5. Frames flow in both windows for 2 s: the preview stage presents at least 50 frames of the 30 fps pattern and the main window's presented count rises by at least 50 with at most 1 dropped.
6. Independence: choosing the preview's `frameLimit10` (find it under the preview window) gives the preview about 10 presents a second (27 to 33 in 3 s) while the main window keeps about 30 (at least 80 in 3 s); the main window's setting stays 0; the message `Preview: Frame rate limit 10 fps` appeared. Then the main window's `frameLimit15` leaves the preview's limit at 10 (`window.settings().preview.frame_rate_limit`). Set both back to Off.
7. The exclusion in the preview: the preview's Always x2 then its `frameLimit20` turns the preview's frame generation off with the message `Preview: Frame rate limit 20 fps; frame generation off`; the main window's frame generation mode is unchanged. Back to Off.
8. Crop and aspect follow: the main window's `applyCropForCheck` with top 90 (of the 640x360 pattern) makes the preview's next captured picture (`PreviewWindow::captureFrameForCheck`, the stage's `captureFrame`) show no row of the pattern's top 90 rows: compare its top row with the main window's own capture after the same crop (`window.captureFrameForCheck`): the two top rows are equal within 3 levels per channel. Then crop off, and the same comparison without crop.
9. Copy Settings from Main Window: set the preview's Scaling to Nearest, then trigger Copy: the preview's scaling equals the main window's again and the message `Preview: settings copied from the main window` appeared.
10. Closing by the preview's View > Close Preview: the preview is gone, the main entry unticked, `preview.open` false, the message `Preview window closed`, and the main window still presents (at least 25 frames in the next second).
11. Reopening keeps the preview's own settings (it does not copy again: `initialized` stays true; set its limit to 24 before closing and see 24 after reopening). Close it again.
12. Settings round trip of `[preview]` (SaveSettings/LoadSettings into a temporary folder, as the scaling section does): `loaded.preview == window.settings().preview`.
The section ends with the preview closed, both limits Off, frame generation Off.

- [ ] **Step 2: Build; expect compile failures.**

- [ ] **Step 3: `PreviewWindow`.** A `QMainWindow` with a `QStackedWidget` central widget holding a `VideoWidget` page and a "No picture" `QLabel` page (the label's object name `previewMessage`), a menu bar built with Task 3's builders on its own view of the settings, and its own `OutputStage`:

```cpp
PreviewWindow::PreviewWindow(MainWindow &owner, Engine &engine, bool show_without_activating)
	: owner_(owner), engine_(engine)
{
	setWindowTitle(tr("Preview - Yet Another Video Capture Utility"));
	if (show_without_activating)
		setAttribute(Qt::WA_ShowWithoutActivating);
	Settings &main = owner_.settings_; // MainWindow declares `friend class PreviewWindow;`
	if (!main.preview.initialized)
		CopyMainVideoToPreview(&main);
	view_ = PreviewView(main);
	// The stacked pages (picture and "No picture"), the menus (Task 3's builders on view_ with this window's apply functions,
	// then Copy Settings from Main Window; View: Fullscreen, Close Preview), the geometry (main.preview.window_geometry when
	// it lies on a screen, by the main window's SavedFrame/MostlyOffScreen rules; else a 640x360 picture area at the main
	// window's top-left plus 40 pixels), then the stage:
	engine_.setPreviewFrames(true);
	stage_ = std::make_unique<OutputStage>(engine_.previewFrames(), std::make_unique<D3D11Presenter>());
	stage_->setLog([this](const std::string &text) { engine_.log("preview: " + text); });
	std::string error;
	stage_ok_ = stage_->start(reinterpret_cast<void *>(video_->winId()), &error);
	stage_->setKeepAspect(view_.keep_aspect);
	stage_->setVsync(view_.vsync);
	stage_->setFrameRateLimit(view_.frame_rate_limit);
	stage_->setCrop(owner_.crop());
	stage_->setScaling(ScalingChoiceOf(view_));
	connect(video_, &VideoWidget::pixelSizeChanged, this, [this](int w, int h) { stage_->resize((uint32_t)w, (uint32_t)h); });
	connect(video_, &VideoWidget::repaintNeeded, this, [this] { stage_->requestRedraw(); });
	connect(video_, &VideoWidget::doubleClicked, this, &PreviewWindow::toggleFullscreen);
	poll_timer_.setInterval(250); // updateFrameGeneration and the "No picture" page, as the main window's poll
	connect(&poll_timer_, &QTimer::timeout, this, &PreviewWindow::poll);
	poll_timer_.start();
	updateFrameGeneration();
}
```
Its apply functions mirror the main window's with the shared rules and send messages through `owner_.feedback(QStringLiteral("Preview: ") + text, false, ms)` (10 s for the two exclusion messages, as plan 12's follow-up does) and the main window's one-time notices (`owner_.showFrameGenVsyncNoticeOnce()`, `showAdaptiveNoticeOnce()`, `showLimitTurnedFrameGenOffNoticeOnce()`, `showFrameGenTurnedLimitOffNoticeOnce()`): after every change it calls `StorePreviewVideo(&owner_.settings_, view_)` and `owner_.scheduleSave()`. Its `updateFrameGeneration()` uses `DecideGeneration(view_.framegen_mode, view_.framegen_target_fps, capture fps from its stage's captureIntervalNs(), MonitorRefreshHz(video_ handle), gen_failed_)`, sends `setGeneration` on a change, and on a generator error sets `gen_failed_`, asks for Off and sends `Preview: Frame generation could not run: ...`. It does not touch the sound. "No picture" shows while its stage presented nothing in the last second (the main window's `presented_recently` rule including `limited`, plan 12); the picture page otherwise. Fullscreen: Alt+Enter toggles (menu bar hidden in fullscreen, Esc leaves it, as the main window); the state is kept in `preview.fullscreen` and restored on open. `closeEvent`: unless shutting down, `preview.open = false`, geometry saved, `emit closedByUser()`; then `stage_->stop()` and `engine_.setPreviewFrames(false)`. `~PreviewWindow` stops the stage if it still runs.

- [ ] **Step 4: The main window's part.** `View > &Preview Window` (checkable, object name `previewWindow`, status tip "Show the capture in a second window with video settings of its own.") after the Advanced Status Bar entry; toggling it calls `setPreviewOpen(on)`. `setPreviewOpen(true)` makes `preview_ = std::make_unique<PreviewWindow>(*this, engine_, checks_only_)`, connects `closedByUser` to a slot that resets `preview_` (deferred with `QTimer::singleShot(0, ...)`, never inside the preview's own event), unticks the entry and says `Preview window closed`; shows it (without activating in a check's window); sets `preview.open = true`; says `Preview window open`; saves. `setPreviewOpen(false)` closes it (the same path as its own close). `applyCrop` and the Keep Aspect Ratio toggle also call `preview_->followCrop(...)` / `followKeepAspect(...)` when it exists. At the end of the constructor: `if (settings_.preview.open && !checks_only_) setPreviewOpen(true);` (a check's window never reopens it from settings). `closeEvent`: before the main stage stops, `preview_->shutDown()` (keeps `preview.open`) and `preview_.reset()`; its settings are part of `settings_` and saved with them. `feedback`, `scheduleSave`, `crop()` and the four `show...NoticeOnce` functions stay as they are; `friend class PreviewWindow;` gives the preview access.

- [ ] **Step 5: Build, then the `ui` check and the self-test.** Expected: both PASS; the new section's twelve lines in the report. The `ui` check must stay within its 300 s ctest limit (it was about 175 s; the section adds about 20 s).

- [ ] **Step 6: Commit** — `git commit -m "Preview window: View > Preview Window, its own video settings, crop and aspect from the main window; ui section"`.

---

### Task 5: The live check's preview and HANDOFF

**Files:** `src/app/main.cpp`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `scripts/run-check.ps1`, `HANDOFF.md`.

- [ ] **Step 1: `--preview`.** In `main.cpp`, right after `--sync-test` is taken off the end (and before `--limit`), take `--preview` off the end the same way (`bool preview = false; ... --argc;`); the command line order is `... [target fps] [--limit <fps>] [--preview] [--sync-test]`. `options.preview = preview;`, `UiCheckOptions::preview` (bool, live only, comment). Update `PrintUsage`. `scripts\run-check.ps1`: a switch `-Preview` (live only; refusal text "-Preview applies to the live mode only. The check was not started." exit 4), added as `--preview` after `--limit` and before `--sync-test`; header usage line.

- [ ] **Step 2: The live check.** With `options.preview`, the check window opens the preview (`window.setPreviewOpen(true)`) right after the window is shown and before the warm-up, so the measuring period runs with both windows. After the period print `preview: <N> presented, <M> dropped, <K> held back, <fps> fps, delay <ms> ms` from `window.previewWindow()->stats()` differences over the same period, and judge `Check(preview presented >= 50 % of the main window's presented, "the preview showed the capture during the measuring period")` (the preview may have its own limit; 50 % only proves it ran). The main window's judgements stay exactly as they are (spec: "judges the main window's"). Close the preview before the window closes.

- [ ] **Step 3: Build** (`.\build.bat`): no warning; `unit`, `selftest`, `ui`, `frc` pass; `engine` only its known line. Refusal test of the script: `scripts\run-check.ps1 -Mode ui -Preview` prints the refusal and exits 4. Do not run a live check.

- [ ] **Step 4: HANDOFF.md.** A plan 13 paragraph after the plan 12 paragraph at the top (what the owner gets, from the spec; the decisions this plan added; the files; the figures the engine check, the self-test and the `ui` section printed in this build; "not merged"). Owner step 53 at the end of "For the owner to check": "View > Preview Window (Alt+V, V): a second window opens with the same picture. Move it to the other e-ink monitor. In its Video menu choose Frame Rate Limit 20 while the main window stays without a limit: compare the ghosting side by side. Try a scaling filter in the preview only. Change the main window's crop: the preview follows. Close the program with the preview open and start it again: the preview reopens with its settings. Report what you saw." A section "Live runs of plan 13 (for the controller)" before "Next plans, in order": `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Preview -Report build\plan13\live-preview.txt` and the same with `-FrameGen x3` (`live-preview-x3.txt`); what to read: the main window's lines as usual and the `preview:` line. In "Next plans, in order": plan 13 done, remove its line.

- [ ] **Step 5: Commit** — `git commit -m "Live check: --preview / -Preview; HANDOFF for plan 13"`.
