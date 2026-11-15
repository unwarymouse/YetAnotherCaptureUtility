# No Announcements and an Advanced Status Bar Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Remove every screen reader announcement from the program (status bar messages take their place), and add View > Advanced Status Bar, a second bar with eleven more figures.

**Architecture:** `MainWindow::feedback` becomes the single way to tell the user something and writes to the status bar only; the checks read the window's own list of shown messages instead of recording accessibility events. The advanced bar is a bottom tool bar of labels whose texts come from pure functions in `core/status_text.*`; while it is on, the window cycles the output stage's display timing every 2 seconds to get recent on-screen figures.

**Built differently:** the advanced bar was built as a `QFrame` in the central widget with a wrapping `FlowLayout` (`src/ui/flow_layout.*`), not as a `QToolBar`. A tool bar hid the fields it had no room for behind an extension button in a narrow window, and the owner wants every figure visible. The spec describes the built bar.

**Tech Stack:** C++17, Qt 6 Widgets, the repo's unit framework (`tests/check.h`), the app's own checks (`--selftest`, `--ui-check`).

**Spec:** `docs/superpowers/specs/2026-11-15-no-announcements-advanced-status-bar-design.md`. Read it before starting a task; it lists every field, text and rule.

## Global Constraints

- After Task 1 no `QAccessibleAnnouncementEvent` and no `QAccessible::updateAccessibility` call for an announcement is left anywhere under `src/`. Accessible names and descriptions on controls stay.
- `MainWindow::feedback(const QString &text)` shows `text` on the status bar for 3000 ms and, when the window runs inside a check (`checks_only_`), appends it to the list behind `messagesForCheck()`.
- Message texts keep their exact wording from before (for example "VSync off", "Crop top %1, bottom %2, left %3, right %4", "Muted", "Zoom 100 %"), so the checks compare the same strings.
- The six existing status bar fields and `statusTexts()` do not change.
- Advanced bar: object name `advancedStatusBar`; menu entry `&Advanced Status Bar` in View, object name `advancedStatus`, placed directly after Show Status Bar; setting `[view] advanced_status_bar` (true/false, default false); messages "Advanced status bar on" / "Advanced status bar off"; the eleven fields and their exact text forms are in the spec's table.
- No compiler warnings. Build and test with `.\build.bat` in the repo root (through cmd from the bash tool). ctest `unit`, `selftest`, `ui`, `frc` must pass; `engine` fails on this machine only with `audio_monitor_init_wasapi: Failed to initialize: 8889000A` (known). The `ui` check can fail with "no window of the check took the keyboard focus" while the owner uses the PC: if a run fails ONLY with that line, run it again (up to four runs) and report every run.
- Never run `run.bat` or the normal viewer, never run the live or first-run checks, never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or `dist\bin\64bit\yavcu.ini`, never close OBS Studio.
- Commits end with `Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>`.
- Comments in plain full sentences, tabs, the surrounding code's style. New source files go into `src/CMakeLists.txt` (and `tests/CMakeLists.txt` for tests).

---

### Task 1: Remove the announcements

**Files:**
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/ui/device_dialog.h`, `src/ui/device_dialog.cpp`, `src/app/check_harness.h`, `src/app/check_harness.cpp`, every `src/app/ui_check*.cpp` and `src/app/first_run_check.cpp` that uses `Announcements()` or an announced text, `HANDOFF.md`, `docs/superpowers/specs/2026-11-15-video-menu-and-crop-design.md` (its sentences about announcing)

**Interfaces (produced):**
- `MainWindow`: `QStringList messagesForCheck() const;` and `void clearMessagesForCheck();` (checks only). Removed: `announce`, `announceAlways`, `statusAnnouncement()`, `last_announcement_`, the action `announceStatus`.
- `check::` harness: removed `Announcements()` and the recorder; added `int AnnouncementEvents();` (the number of `QAccessible::Announcement` events seen since `Open`, counted by an update handler that records nothing else).

- [ ] **Step 1: The window.** In `src/ui/main_window.cpp`:
  - `feedback(text)`: `statusBar()->showMessage(text, 3000);` and, when `checks_only_`, `messages_for_check_ << text;`.
  - Go through every call of `announce(...)` and `announceAlways(...)` (search the file) and decide by this rule: if the same text is shown on the capture message page by a `showMessage(...)` call next to it (the starting, no-picture and signal-lost messages), delete the announce call; otherwise replace it with `feedback(...)` with the same text. "Picture shown" (the first picture) and "Picture restored" become `feedback(...)` too. Where a call site already calls `feedback` and an announce for the same text, keep one `feedback`.
  - Remove `announce`, `announceAlways`, `last_announcement_` and every use; remove View > Announce Status (the action, its F10 shortcut, `statusAnnouncement()`); the View menu must not end with a separator or have two in a row.
  - `src/ui/device_dialog.cpp`: remove the announcement event sent when there is no capture device (and `showEvent` if nothing else is left in it); the visible label and the dialog's accessible description stay.
  - Comments that speak of announcing are rewritten to say what happens now.
- [ ] **Step 2: The harness.** `src/app/check_harness.cpp/.h`: remove the recorder of announcement texts and `Announcements()`; keep an update handler installed between `Open` and `Finish` that counts announcement events and passes every event on to the previous handler; `AnnouncementEvents()` returns the count.
- [ ] **Step 3: The checks.** Every use of `Announcements()` becomes a read of `window.messagesForCheck()` (and `clear()` becomes `window.clearMessagesForCheck()`); where a helper has no window at hand, pass it one. Check sentences are reworded from "is announced" / "announces" to "shows the message". Checks on things that no longer exist are replaced, not just deleted:
  - "the first picture is announced as "Picture shown"" becomes "the first picture shows the message "Picture shown"" (it is a `feedback` now).
  - The View > Announce Status checks (the F10 shortcut, the status text, "names Direct3D 11 and the frame generation field") are replaced by: View has no action with the object name `announceStatus`, and no action of the window has F10 as a shortcut.
  - The message-page checks that relied on an announcement of the page's text check the visible label's text instead.
  - At the end of `RunUiCheck`, before the foreground check: a line `announcement events during the check: N` and `Check(check::AnnouncementEvents() == 0, "the program sent no announcement to a screen reader")`. Add the same check to the first-run check if it uses the harness.
- [ ] **Step 4: Documents.** `HANDOFF.md`: say in the State header and the features list that the program sends no announcements (owner's decision of 2026-11-15) and that messages appear on the status bar for 3 seconds, not in fullscreen; remove Announce Status and F10 wherever they are described; rewrite the owner's steps so that none says "you hear" or "is announced": each says what the status bar shows instead (same texts), or what is visible; remove the first bullet of "Owner's requests of 2026-11-15" under "Next plans" (built) and keep the Advanced Status Bar bullet for Task 2. The plan-4 spec named above: its announcement sentences say "shown on the status bar".
- [ ] **Step 5: Build and run the checks** (`.\build.bat`). Expected as in the Global Constraints. Search to prove the removal: `grep -rn "QAccessibleAnnouncementEvent\|announceAlways\|Announcements()" src` must print nothing.
- [ ] **Step 6: Commit** `git add -A && git commit -m "Remove the screen reader announcements; messages go to the status bar"`.

---

### Task 2: View > Advanced Status Bar

**Files:**
- Create: `src/core/status_text.h`, `src/core/status_text.cpp`, `tests/test_status_text.cpp`, `src/app/ui_check_status.cpp`
- Modify: `src/CMakeLists.txt`, `tests/CMakeLists.txt`, `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `HANDOFF.md`

**Interfaces:**
- Consumes: `feedback`, `messagesForCheck` (Task 1); `OutputStage::setDisplayTiming`, `StatsSnapshot::display_*`, `captureIntervalNs()`; `yavcu::Crop`, `CroppedSize`.
- Produces, in `src/core/status_text.h` (namespace `yavcu`, `std::string` results, no Qt):

```cpp
std::string ToScreenText(double display_delay_ms, uint64_t displayed);  // "To screen 67 ms" (rounded); "To screen --" when displayed == 0 or the delay is 0
std::string ScreenJitterText(double jitter_ms, uint64_t displayed);     // "Jitter 0.3 ms" (one decimal); "Jitter --" when displayed < 3
std::string CaptureRateText(uint64_t capture_interval_ns);              // "In 30.00 fps" (two decimals); "In --" when 0
std::string MonitorText(double refresh_hz);                             // "Monitor 60 Hz" (rounded); "Monitor --" when <= 0
std::string ScaleText(int shown_width, int cropped_source_width);       // "Scale 60 %" (rounded); "Scale --" when either is <= 0
std::string GeneratorText(bool generating, double generate_ms);         // "Gen 1.5 ms" (one decimal); "Gen off" when not generating
std::string AudioDelayText(int delay_ms);                               // "Audio +42 ms", "Audio -20 ms", "Audio 0 ms"
std::string VsyncText(bool vsync_setting, bool generating);             // "VSync on", "VSync off", "VSync on (frame gen)" (setting off, generating)
std::string CropText(int top, int bottom, int left, int right);         // "Crop off" (all 0) or "Crop T0 B0 L256 R256"
std::string LateText(uint64_t late);                                    // "Late 35"
std::string UnseenText(uint64_t display_missed);                        // "Unseen 2"
```

  `Settings::advanced_status_bar` (bool, default false), key `[view] advanced_status_bar`. `MainWindow`: `QStringList advancedStatusTexts() const;` (the eleven texts in the spec's order; empty list while the bar is off) and `bool advancedStatusBarVisibleForCheck() const;`.

- [ ] **Step 1: Failing unit tests** in `tests/test_status_text.cpp`: for each function its normal form and every special case named in the comments above (for example `ToScreenText(67.4, 100)` is "To screen 67 ms", `ToScreenText(0.0, 0)` is "To screen --", `ScreenJitterText(0.26, 2)` is "Jitter --", `ScreenJitterText(0.26, 50)` is "Jitter 0.3 ms", `CaptureRateText(33333333)` is "In 30.00 fps", `ScaleText(1150, 1920)` is "Scale 60 %", `AudioDelayText(42)` is "Audio +42 ms", `AudioDelayText(-20)` is "Audio -20 ms", `AudioDelayText(0)` is "Audio 0 ms", `VsyncText(false, true)` is "VSync on (frame gen)", `CropText(0, 0, 256, 256)` is "Crop T0 B0 L256 R256"). Add the settings key to `tests/test_settings.cpp` (default false, round trip true). Build: it fails because the unit does not exist.
- [ ] **Step 2: Implement** `core/status_text.cpp` and the settings key (writer in `[view]`, reader with the flag helper). All unit tests pass.
- [ ] **Step 3: The bar.** In `MainWindow`: a `QToolBar` (object name `advancedStatusBar`, not movable, not floatable, `toggleViewAction()` not offered: set `setContextMenuPolicy(Qt::PreventContextMenu)` on it and exclude it from the window's own context menu) added with `addToolBar(Qt::BottomToolBarArea, ...)`, holding eleven `QLabel`s in the spec's order, each with an accessible description (the "Meaning" column, shortened) and a small left and right margin so the texts do not touch. Visible only when the setting is on and the window is not fullscreen (follow exactly how the status bar's visibility is handled when fullscreen is entered and left).
  - **Built differently:** this step was done with a `QFrame` named `advancedStatusBar` and a `FlowLayout` (not a `QToolBar` and `addToolBar`), for the reason in the Architecture note: a tool bar hides fields in a narrow window. The frame is hidden and shown as the status bar is in fullscreen; its context menu is prevented.
  - The View entry `&Advanced Status Bar` (object name `advancedStatus`, checkable, directly after Show Status Bar): on toggle the setting, the bar's visibility, `feedback(on ? tr("Advanced status bar on") : tr("Advanced status bar off"))`, `scheduleSave()`, and the display timing as below.
  - Filling: in `poll()` after the six fields are set, when the bar is on, set the cheap fields every poll (capture rate, monitor, scale, generator, audio delay, VSync, crop, late). Late is the count of late copies since the capture started (the frame source's loss counters: read how `poll()` gets `loss` and its `late` member and its baseline). Scale uses the picture widget's width in device pixels against `CroppedSize(crop(), source_w_, source_h_).w`.
  - Display figures: when the bar is turned on (and at construction if the setting is on) call `stage_->setDisplayTiming(true)` and start a 2-second cycle (a `QTimer` or a counter in `poll()`): at each cycle read `stage_->stats()`, set To screen, Jitter and Unseen from `display_delay_ms`, `display_jitter_ms`, `displayed`, `display_missed`, then call `stage_->setDisplayTiming(true)` again to start the figures afresh. When the bar is turned off: `stage_->setDisplayTiming(false)` and stop the cycle. `setDisplayTimingForCheck` keeps working for the checks: it must not be undone by the cycle while the bar is off.
- [ ] **Step 4: The UI check section** `src/app/ui_check_status.cpp`, `void uicheck::CheckAdvancedStatusBar(MainWindow &window);`, called in the test-pattern run after the Video section: the entry exists with the access key A, unique in View, directly after Show Status Bar; the bar is hidden at the start and `advancedStatusTexts()` is empty; triggering the entry shows the message "Advanced status bar on", sets the setting and shows the bar (`advancedStatusBarVisibleForCheck()`); after 3 seconds the list has eleven texts: the first matches `To screen <number> ms`, the second `Jitter <number> ms`, the third is `In <rate> fps` with the rate within 0.5 of 30, the fourth starts with "Monitor ", the fifth with "Scale ", then "Gen off", an "Audio " text, "VSync on", "Crop off", a "Late <number>" text and an "Unseen <number>" text (use `QRegularExpression`); none is empty; the six ordinary fields are still six and unchanged in form; triggering the entry again shows "Advanced status bar off" and hides the bar. Leave the bar off and the display timing off at the end.
- [ ] **Step 5: Documents.** `HANDOFF.md`: a features bullet for the advanced status bar (the fields, the 2-second figures, the setting, that it turns the display polling on while it is shown), the owner's steps to try it (Alt+V, A; what to look for; compare To screen with and without frame generation), and remove the remaining "Owner's requests" bullet under "Next plans" (built).
- [ ] **Step 6: Build and run everything** (`.\build.bat`); paste the section's lines and one full set of the eleven texts into the report.
- [ ] **Step 7: Commit** `git add -A && git commit -m "View > Advanced Status Bar: eleven more figures, measured on the screen"`.
