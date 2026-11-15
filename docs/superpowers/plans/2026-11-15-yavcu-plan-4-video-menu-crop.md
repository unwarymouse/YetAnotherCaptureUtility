# Video Menu, Crop and VSync Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A top-level Video menu that holds Frame Generation and Keep Aspect Ratio (moved from View) and two new options, VSync and Crop.

**Architecture:** The crop arithmetic is a pure unit in `core/crop.*`. The presenter draws the cropped sub-rectangle of its frame through a shader constant (UV scale and offset) and fits the cropped size into the window; the output stage carries the crop and the VSync choice to the output thread. The window owns the menu, a small Crop dialog and the settings.

**Tech Stack:** C++17, Qt 6 Widgets, Direct3D 11, the repo's unit framework (`tests/check.h`: `TEST`, `CHECK_EQ`, `CHECK_NEAR`), the app's own checks (`--selftest`, `--ui-check`).

**Spec:** `docs/superpowers/specs/2026-11-15-video-menu-and-crop-design.md`. Read it before starting a task.

## Global Constraints

- The owner uses a screen reader. Every new menu entry and dialog control has a text with an access key (`&`) that is unique inside its menu or dialog, an accessible name, and keyboard access; a change the user makes is announced through `MainWindow::feedback(...)` as the existing entries do.
- Menu bar order: File, View, Video, Audio, Help. The Video menu's title is `Vi&deo`. Order inside Video: Frame &Generation (submenu), &Keep Aspect Ratio, &VSync, &Crop...
- Object names: the Video menu `videoMenu`; the existing `frameGen`, `frameGen0..2` stay; Keep Aspect Ratio gets `keepAspect`; VSync `vsync`; Crop `crop`.
- Settings keys, section `[video]`: `vsync` (yes/no, default yes), `crop_top`, `crop_bottom`, `crop_left`, `crop_right` (0 to 8192, default 0). `view.keep_aspect` and `framegen.mode` keep their keys.
- Crop clamp: at least 16 x 16 pixels remain (see the spec, "Crop").
- Announcements, exactly: "VSync on", "VSync off", "Crop top %1, bottom %2, left %3, right %4", "Crop off" (all four 0).
- No compiler warnings. Build and test with `build.bat` (repo root). ctest `unit`, `selftest`, `ui`, `frc` must pass; `engine` fails on this machine only with `audio_monitor_init_wasapi: Failed to initialize: 8889000A` (known). The `ui` check has a known rare flake ("no window of the check took the keyboard focus"): run it once more and report both runs.
- Never run `run.bat` or the normal viewer, never run the live or first-run checks, never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or `dist\bin\64bit\yavcu.ini`, never close OBS Studio.
- Commits end with `Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>`.
- Comments in plain full sentences, tabs, the surrounding code's style. New source files go into `src/CMakeLists.txt` (and `tests/CMakeLists.txt` for tests) next to their neighbours.

---

### Task 1: Crop arithmetic and the settings keys

**Files:**
- Create: `src/core/crop.h`, `src/core/crop.cpp`, `tests/test_crop.cpp`
- Modify: `src/CMakeLists.txt`, `tests/CMakeLists.txt`, `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`

**Interfaces (produced):**

```cpp
// src/core/crop.h
namespace yavcu {

// Pixels trimmed from each edge of the captured picture before it is shown.
struct Crop {
	int left = 0, top = 0, right = 0, bottom = 0;
	bool operator==(const Crop &) const = default;
	bool none() const { return !left && !top && !right && !bottom; }
};

constexpr int kCropMax = 8192;      // the largest value a setting may hold
constexpr int kCropMinPicture = 16; // what a crop always leaves, in each direction

// The crop as it applies to a src_w x src_h picture: negative values become 0, each value is at most
// (size - kCropMinPicture), and when two opposite values together leave less than kCropMinPicture, the
// second one (right, bottom) is reduced. A picture smaller than kCropMinPicture in a direction is not
// cropped in that direction.
Crop ClampCrop(const Crop &crop, int src_w, int src_h);

// The size left by ClampCrop(crop, src_w, src_h).
Size CroppedSize(const Crop &crop, int src_w, int src_h);

// The cropped area in texture coordinates: scale and offset for a coordinate that runs 0..1 over the
// whole picture (u' = u * scale_u + offset_u). No crop gives 1, 1, 0, 0.
struct UvTransform {
	float scale_u = 1.0f, scale_v = 1.0f, offset_u = 0.0f, offset_v = 0.0f;
};
UvTransform CropUv(const Crop &crop, int src_w, int src_h);

} // namespace yavcu
```

`Settings` gains, after `audio_sync_offset_ms`:

```cpp
	// Video: presenting with VSync (off: at once, may tear), and the pixels trimmed from each edge of the
	// captured picture (core/crop.h), 0 to 8192 each.
	bool vsync = true;
	int crop_top = 0;
	int crop_bottom = 0;
	int crop_left = 0;
	int crop_right = 0;
```

- [ ] **Step 1: Write the failing unit tests** in `tests/test_crop.cpp` (include `check.h`, `core/crop.h`, `core/geometry.h`), one `TEST` each:
  - `crop_none_leaves_the_picture`: `ClampCrop({}, 1920, 1080) == Crop{}`, `CroppedSize({}, 1920, 1080) == Size{1920, 1080}`, `CropUv` gives 1, 1, 0, 0.
  - `crop_trims_each_edge`: `Crop{10, 20, 30, 40}` on 1920x1080 stays as is; size `{1880, 1020}`; uv scale `1880/1920`, `1020/1080`, offset `10/1920`, `20/1080` (`CHECK_NEAR`, 1e-6).
  - `crop_negative_values_are_zero`: `Crop{-5, -1, -100, -2}` clamps to `Crop{}`.
  - `crop_one_value_is_limited_to_the_size_minus_sixteen`: `Crop{5000, 0, 0, 0}` on 1920x1080 gives left 1904, size width 16.
  - `crop_opposite_values_reduce_the_second_one`: `Crop{1000, 600, 1000, 600}` on 1920x1080 gives left 1000, right 904, top 600, bottom 464; size `{16, 16}`.
  - `crop_a_picture_smaller_than_the_minimum_is_not_cropped`: `Crop{4, 4, 4, 4}` on 12x12 gives `Crop{}` and size `{12, 12}`.
  - `crop_zero_size_gives_no_crop_and_identity_uv`: sizes 0x0: `ClampCrop` gives `Crop{}`, `CroppedSize` `{0, 0}`, `CropUv` identity (no division by zero).
  Add to `tests/test_settings.cpp`: defaults (`vsync` true, four crops 0); a round trip through `SaveSettings`/`LoadSettings` with `vsync` false and crops 140, 150, 8, 12; a file with `crop_top=9000`, `crop_left=-3` and `vsync=maybe` loads the defaults for those and adds a warning each (follow the existing bad-value tests of this file for how warnings are checked).
- [ ] **Step 2: Add the files to the CMake lists, build, see the tests fail** (compile error: the unit does not exist). Run: `build.bat`.
- [ ] **Step 3: Implement** `core/crop.cpp` and the settings code: the writer emits a `[video]` section (after `[framegen]`, with a comment line in the file header like the other keys have), the reader uses the same helpers as `audio.sync_offset_ms` (integer with range 0..`kCropMax`) and `view.keep_aspect` (flag). The legacy JSON loader does not know these keys: they keep their defaults.
- [ ] **Step 4: Build, all unit tests pass.** Run: `build.bat`; expected: `unit` passes with the new tests, the other entries as in the Global Constraints.
- [ ] **Step 5: Commit** `git add src/core src/CMakeLists.txt tests && git commit -m "Crop arithmetic and the [video] settings (vsync, crop)"`.

---

### Task 2: The presenter and the output stage crop and present without VSync

**Files:**
- Modify: `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/app/selftest.cpp`

**Interfaces:**
- Consumes: `yavcu::Crop`, `ClampCrop`, `CroppedSize`, `CropUv` (Task 1).
- Produces:
  - `PresentParams` gains `Crop crop;` (the crop as set by the user, unclamped; the presenter clamps it against its frame size). `PresentParams::vsync` exists already and is now set by the stage.
  - `void OutputStage::setCrop(const Crop &crop);` and `void OutputStage::setVsync(bool on);`: callable from any thread, applied by the output thread with the next present, and both ask for a redraw (as `setKeepAspect` does).

- [ ] **Step 1: Presenter.** In `D3D11Presenter::present`: clamp `params.crop` with the frame size; `FitRect` takes `CroppedSize(...)` instead of the frame size; the pixel shader input coordinate is transformed by `CropUv(...)`. Implement the transform with a constant buffer: add `cbuffer Crop : register(b0) { float4 uv_scale_offset; };` to the shader, compute `o.uv = base_uv * uv_scale_offset.xy + uv_scale_offset.zw` in the vertex shader while `o.pos` keeps using the untransformed base coordinate; create one 16-byte dynamic constant buffer in `init` (released in `releaseAll` before the device), update it each present with `Map(D3D11_MAP_WRITE_DISCARD)` and bind it with `VSSetConstantBuffers(0, 1, ...)`. A failure to create it fails `init` through the existing `fail` lambda ("Could not create the crop buffer"). The same transform applies when the in-between frame is drawn. `readPixel` (the uncropped own texture) does not change.
- [ ] **Step 2: Output stage.** Hold the crop under a small mutex (`crop_mutex_`, a `Crop crop_` member) and the VSync choice in `std::atomic<bool> vsync_{true}`; `run()` copies both into `PresentParams` for each present. With frame generation active for this present (the pair is being shown: `shown > 1`) `params.vsync` is true whatever the setting. `waitForPace(100)` is called before every present, whatever `params.vsync` says: the frame-latency object is a semaphore, and a present without a wait leaves a signal behind that makes every later wait return at once. With VSync off the wait returns at once when the previous frame has been taken.
- [ ] **Step 3: Self-test section** in `src/app/selftest.cpp`, placed after the existing presented-picture checks (`CheckPresentedPicture`) and before the frame generation section; it must leave the stage as it found it (crop none, VSync on) and it runs inside the "clean run" (it must cause no output log call). The test pattern is 640x360 with its background colour (B 64, G 128, R 192) and a white bar in the lower half (the existing checks find it in the row at 75 % of the height). Reuse the file's existing capture helper and pixel tests:
  - Crop the lower half: `stage.setCrop(Crop{0, 0, 0, 180})`, wait for a new captured frame: the presented picture still has the back buffer's size; its row at 75 % of the height has no white pixel and has the background colour at 10 % of the width; with keep-aspect on in a 640x360 window the 640x180 picture is fitted as 640x180 centred, so the top row of the back buffer is black. Check lines: "with the lower half cropped away, the presented picture has no white bar", "with the lower half cropped away and keep-aspect on, black bars are above and below".
  - Crop the left 600 and right 600 pixels (`Crop{600, 0, 600, 0}`): clamped to 16 pixels of width, the output still presents (a frame is captured within 2 seconds) and logs nothing: "a crop larger than the picture leaves a picture and no error".
  - Back to `Crop{}`: the white bar is found again: "without a crop the white bar is back".
  - VSync off for 1.5 seconds on the 30 fps pattern: at least 40 frames presented, 0 dropped, then VSync on again: "with VSync off the frames keep flowing and none is dropped".
- [ ] **Step 4: Build and run the checks.** Run: `build.bat`; expected as in the Global Constraints, with the new self-test lines PASS. Run the self-test three more times (`ctest --test-dir build\app -C RelWithDebInfo -R selftest`, through `scripts\env.ps1`'s `$CTest`) and report each result.
- [ ] **Step 5: Commit** `git add src/output src/app/selftest.cpp && git commit -m "Crop the presented picture and present without VSync on request"`.

---

### Task 3: The Video menu, the Crop dialog and the window's wiring

**Files:**
- Create: `src/ui/crop_dialog.h`, `src/ui/crop_dialog.cpp`
- Modify: `src/CMakeLists.txt`, `src/ui/main_window.h`, `src/ui/main_window.cpp`

**Interfaces:**
- Consumes: `OutputStage::setCrop`, `OutputStage::setVsync` (Task 2); `Settings::vsync`, `crop_*` (Task 1).
- Produces:

```cpp
// src/ui/crop_dialog.h
// Video > Crop: the pixels trimmed from each edge of the captured picture. Four number fields (Top,
// Bottom, Left, Right), Reset (all four to 0), OK and Cancel.
class CropDialog : public QDialog {
	Q_OBJECT
public:
	CropDialog(const yavcu::Crop &current, QSize source, QWidget *parent);
	yavcu::Crop crop() const;
};
```

  Object names for the checks: the spin boxes `cropTop`, `cropBottom`, `cropLeft`, `cropRight`, the Reset button `cropReset`, the hint label `cropHint`. `MainWindow` gains `yavcu::Crop crop() const` (from the settings) and `void applyCropForCheck(const yavcu::Crop &crop)` (what the dialog's OK does: settings, stage, announcement, save).

- [ ] **Step 1: The dialog.** Follow `src/ui/sync_offset_dialog.cpp` for the construction, theme and accessibility pattern. A form with four `QSpinBox` rows in the order Top, Bottom, Left, Right; labels `&Top:`, `&Bottom:`, `&Left:`, `&Right:` as buddies; range 0 to `kCropMax`, single step 2, suffix ` px`; accessible names "Crop top in pixels" (and bottom, left, right). Below them a hint label that reads "The captured picture is %1 x %2." with the source size, or "No picture yet; the values are kept for the next one." when the size is 0 x 0. A button row: `Re&set` (S, because R is the Right field's key; sets the four fields to 0, does not close), OK (default) and Cancel from a `QDialogButtonBox`. Window title "Crop". Tab order: Top, Bottom, Left, Right, Reset, OK, Cancel; Top has the focus when the dialog opens.
- [ ] **Step 2: The menu.** In `MainWindow::buildMenus`: create `QMenu *video = menuBar()->addMenu(tr("Vi&deo"))` after the View menu's last entry and before Audio; object name `videoMenu`. Move the Frame Generation submenu block and the Keep Aspect Ratio action from View to Video unchanged (texts, object names, behaviour); give `aspect_action_` the object name `keepAspect`. The View menu keeps its separators tidy (no double or trailing separator). Add:
  - `&VSync`: checkable, checked from `settings_.vsync`, object name `vsync`, status tip "Present with the monitor's refresh. Frame generation always uses it."; on toggle: `settings_.vsync`, `stage_->setVsync(on)`, `feedback(on ? tr("VSync on") : tr("VSync off"))`, `scheduleSave()`.
  - `&Crop...`: object name `crop`; opens `CropDialog` with the current crop and `sourceSize()`; on Accepted with a changed value calls the same private function `applyCrop(const yavcu::Crop &)` that `applyCropForCheck` calls.
  - `applyCrop`: stores the four values in the settings, `stage_->setCrop(crop)`, announces through `feedback` ("Crop off" when all four are 0, otherwise "Crop top %1, bottom %2, left %3, right %4"), `scheduleSave()`.
  At construction, where `stage_->setKeepAspect(settings_.keep_aspect)` is called, also pass the saved VSync and crop to the stage. `MainWindow::menus_` / `menuTitles()` must include Video in bar order (look at how `menus_` is filled).
- [ ] **Step 3: Zoom uses the cropped picture.** In `MainWindow::setZoom`, `ZoomedSize` takes `CroppedSize(crop(), source_w_, source_h_)` instead of the source size. Leave `sourceSize()` as the uncropped size.
- [ ] **Step 4: Build and run the checks.** Run: `build.bat`. The UI check will fail on the menu list (`File, View, Audio, Help`) and possibly where it looks for Keep Aspect Ratio in View: that is expected in this task, Task 4 updates the check. Every other entry must pass; report the UI check's FAIL lines in full.
- [ ] **Step 5: Commit** `git add src/ui src/CMakeLists.txt && git commit -m "Video menu with Frame Generation, Keep Aspect Ratio, VSync and Crop"`.

---

### Task 4: The UI check, the documents

**Files:**
- Create: `src/app/ui_check_video.cpp`
- Modify: `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/app/ui_check_window.cpp`, `src/app/ui_check_framegen.cpp`, `src/CMakeLists.txt`, `HANDOFF.md`, `docs/superpowers/specs/2026-11-14-ini-settings-and-frame-generation-design.md` (only where it says the Frame Generation menu is under View)

**Interfaces:**
- Consumes: object names and `MainWindow::crop()`, `applyCropForCheck` (Task 3); `check::` helpers (`src/app/check_harness.h`).
- Produces: `void uicheck::CheckVideoMenu(MainWindow &window);` declared in `ui_check_sections.h`, called from `RunUiCheck` in the test-pattern run only (`!options.live`), after the frame generation section.

- [ ] **Step 1: Fix what moved.** `ui_check.cpp`: the menu list is `File, View, Video, Audio, Help` (also the check's text). `ui_check_framegen.cpp`: the text "View > Frame Generation" becomes "Video > Frame Generation". `ui_check_window.cpp`: wherever Keep Aspect Ratio is looked up through the View menu, look it up by its object name `keepAspect`.
- [ ] **Step 2: The new section** `ui_check_video.cpp` (follow `ui_check_framegen.cpp` and `ui_check_dialog.cpp` for style and for how a modal dialog is driven from a check without taking the keyboard focus from the owner: read how the Capture Device dialog section opens its dialog and do the same). Checks, each with a plain sentence:
  - The Video menu exists (`videoMenu`), its title without `&` is "Video", and its entries are, in order, Frame Generation, Keep Aspect Ratio, VSync, Crop... (separators ignored).
  - Every entry of Video has an access key and no two share one; the same for the menu bar's five titles (print the keys).
  - Frame Generation's submenu is reachable from Video (the `frameGen` menu's parent action is in Video) and View no longer has an entry named Frame Generation or Keep Aspect Ratio.
  - VSync: the action is checkable and ticked at the start (the check's settings are the defaults); triggering it announces "VSync off", `window.settings().vsync` is false, and after 1 second frames still flow (presented count grows by at least 20); triggering again announces "VSync on". Use `check::Announcements()`.
  - Crop dialog: construct `CropDialog` as the window does; it has the four spin boxes, Reset, OK and Cancel; every control has an accessible name; each label is a buddy with a mnemonic; the tab order is Top, Bottom, Left, Right, Reset, OK, Cancel; the range is 0 to 8192; Reset sets all four to 0 and leaves the dialog open; the hint names the source size "640 x 360".
  - Crop applied: `window.applyCropForCheck(Crop{0, 0, 0, 180})`: the announcement is "Crop top 0, bottom 180, left 0, right 0"; `window.settings()` holds the values; after Zoom 100 % (the `zoom100` action) the picture widget is 640x180 in device-independent size terms the same way the existing zoom check judges 640x360 (read that check and mirror it); the presented picture (use `check::CheckPictureSize` and the capture helper) has no white pixel in its lower quarter. Then `applyCropForCheck(Crop{})`: the announcement is "Crop off" and Zoom 100 % gives 640x360 again.
  - The settings file the window saved (the check's temporary `yavcu.ini`; read how other sections read it back, or use `window.settings()` if none does) has VSync on and no crop at the end, so later sections are not affected.
- [ ] **Step 3: Documents.** `HANDOFF.md`: in the built-features list add a bullet for the Video menu (entries, access key Alt+D, the `[video]` keys, the announcements, crop at presentation with the 16-pixel rule, VSync off = present at once, frame generation always uses VSync); correct every place that says the Frame Generation menu or Keep Aspect Ratio is under View; add owner's steps at the end of the owner's list: open Video with Alt+D and hear its four entries; turn VSync off and on and hear the announcements; Video > Crop: set Bottom to a value that removes a visible bar, hear "Crop top 0, bottom N, left 0, right 0", see the bar gone, restart the viewer and find the crop kept, then Reset and OK and hear "Crop off"; in the State header name plan 4. In "Next plans" add after item 0 a line that the next pieces towards the Lossless Scaling list are: the scaling filter chain (Nearest, Integer, Sharp Bilinear first, then FSR and others), adaptive/target frame generation and higher multipliers, HDR, preferred GPU; keep the existing items. The older spec: only the menu location.
- [ ] **Step 4: Build and run everything.** Run: `build.bat`; expected: `unit`, `selftest`, `ui`, `frc` pass, `engine` only the known line. Paste the UI check's Video section lines into the report.
- [ ] **Step 5: Commit** `git add -A && git commit -m "Check the Video menu, the Crop dialog and VSync; record them in the handoff"`.
