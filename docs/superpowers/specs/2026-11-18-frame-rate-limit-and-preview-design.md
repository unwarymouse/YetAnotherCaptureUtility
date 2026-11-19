# Frame rate limit and preview window: design

Date: 2026-11-18. Two features the owner asked for on 2026-11-18. Plan 12 builds the frame rate limit; plan 13 builds the
preview window on top of it. Both of the owner's monitors are e-ink panels (the Paperlike103 primary at 60 Hz and the 42 Hz
panel): fewer picture changes a second means less ghosting.

## Plan 12: the frame rate limit

### What the owner gets
- Video > Frame Rate &Limit, a submenu of tick entries: &Off, 1&0, 1&5, &20, 2&4, &30 (fps), then &Custom... A dialog takes
  a value of 1 to 240 fps (a spin box with an accessible name, OK as the default button, Cancel; the tab order is the field,
  OK, Cancel; it starts with the kept value, or 20 when none was kept). Choosing Custom with a value that equals a preset
  ticks that preset. The choice is kept in `yavcu.ini` (`frame_rate_limit`, 0 = off, else 1 to 240) and applies at the next
  start.
- The limit and frame generation are exclusive (the owner's choice, 2026-11-18). Choosing a limit while frame generation is on
  turns frame generation Off; the status bar message reads "Frame rate limit 20 fps; frame generation off". Choosing any frame
  generation entry (Auto, Always x2, x3, x4, Adaptive) while a limit is on turns the limit Off; the message reads "Frame
  generation ...; frame rate limit off" (the entry's usual message with "; frame rate limit off" added). Target Frame Rate...
  changes only Adaptive's target and does not touch the limit. With no conflict, the messages are "Frame rate limit 20 fps" and
  "Frame rate limit off". A `yavcu.ini` that holds both (edited by hand) loads with frame generation Off.
- The status bar's frame generation field reads "Limit: 20 fps" while a limit is on (instead of "Frame gen: off"). The
  advanced status bar's "Out N fps" shows the rate of new pictures actually shown.
- A limit at or above the capture rate changes nothing (every frame is shown).

### How it works
- The rule is a pure function in `src/core/frame_limit.{h,cpp}` (unit-tested): `FrameLimiter` with `setLimit(int fps)` and
  `bool due(uint64_t capture_ts_ns, uint64_t frame_interval_ns)`. It keeps a due time on the source's own clock
  (`FrameMessage::capture_ts_ns`, evenly spaced, unaffected by pickup jitter). A frame is due when its capture time is at or
  after the due time minus a tolerance of a quarter of the capture's frame interval; the due time then advances by 1/limit
  from the previous due time, so the average rate is exact and uneven ratios drop frames (25 on a 60 fps capture shows frames
  in a 2, 3, 2, 3 pattern; the owner: "just drop frames if the fps is uneven"). When the due time falls more than one limit
  interval behind (a gap in the capture, a restart, a new limit), it is reset to the frame's time plus 1/limit. The first
  frame after a reset or a new limit is always due.
- The output stage (`src/output/output_stage.cpp`) asks the limiter for each popped frame before copying it. A frame that is
  not due is not copied, scaled or presented; nothing is presented until the next due frame, so the screen keeps its picture
  and the e-ink panel has nothing to redraw. Redraws (a resize, a requested redraw) present the last shown picture. A due
  frame is shown at once: the limit adds no delay.
- Frames held back by the limit are counted on their own (`limited`), not as dropped by the output and not as source loss.
- With a limit on, frame generation is off by the rule above, so the generator never sees a limited stream.
- Crop, Keep Aspect Ratio, scaling filters and VSync work as before, on the shown frames only. A processed screenshot takes
  the picture on the screen; a raw screenshot takes the newest captured frame as before.
- Plan 10's sync test needs its gray frame on the screen: while a sync test runs, the limiter treats the frame with
  `sync_mark` as due (and restarts its due time from it).

### Checks
- Unit (`tests/test_frame_limit.cpp`): 60 fps to 20: exactly every third frame; 60 to 25: 25 frames a second on average with
  gaps of two and three frames; 60 to 30: every other frame; a limit of 60 or more on a 60 fps capture: every frame; jitter
  of a fifth of an interval in the capture times does not change which frames are shown at 20; a gap of one second resets
  without a burst; a new limit takes effect at the next frame; the sync mark frame is due.
- Self-test (test pattern, 30 fps): a limit of 10 gives 10 presents a second (9 to 11 over 3 s), the presents' intervals
  are 100 ms within one refresh; a limit of 30 or 60 presents every frame; the `limited` count matches the frames held back;
  no frame is lost to the source or dropped by the output.
- `ui` check: the submenu's entries, order, access keys (unique) and tick behaviour; Custom's dialog (range, tab order,
  default button, accessible name, a preset value ticks the preset); the exclusion both ways with its messages; the status
  field text; the setting kept across a restart of the window; a hand-edited ini with both loads with frame generation Off.
- Live check: a new argument `-Limit <fps>` (run-check.ps1 and `--live-check`), exclusive with `-FrameGen` other than off;
  the report prints the shown rate and the `limited` count and judges the shown rate within 5 % of the limit (when the limit
  is below the capture rate) and no loss before or at the output.

## Plan 13: the preview window

### What the owner gets
- View > &Preview Window (a tick entry) opens or closes a second window that shows the same live capture as the main window
  with its own video settings, to compare looks side by side (the owner's choice: a separate view; nothing it does changes the
  main window). It can be resized, moved to either monitor and made fullscreen.
- Its menu bar: &Video, with the main window's entries and access keys for Frame &Generation (with Target Frame Rate...),
  &VSync, &Scaling (with Sharpness... and Scale Factor...) and Frame Rate &Limit, applied to the preview only (the limit and
  frame generation are exclusive here too), then Copy Settings from &Main Window; &View, with &Fullscreen (Alt+Enter while the
  preview has the focus, as in the main window; F11 stays Take Screenshot (Raw) there) and &Close Preview.
- Crop and Keep Aspect Ratio follow the main window (they are not in the preview's menus; a change in the main window applies
  to the preview at once).
- The first time it opens, it copies the main window's video settings; after that it keeps its own in `yavcu.ini` (a
  `[preview]` group: frame generation mode and target, VSync, scaling filter, scale mode and percentage, sharpness per filter,
  frame rate limit, the window's geometry, fullscreen, and whether it was open, so it reopens at the next start). Copy
  Settings from Main Window copies them again at any time.
- No sound, status bar, screenshots or sync test in the preview; those stay with the main window. One-time notices (frame
  generation uses VSync, Adaptive's notice, a filter's fallback) share the main window's "shown" flags.
- Its title: "Preview - Yet Another Video Capture Utility". It has no status bar; while the capture has no picture it shows a message
  page like the main window's ("No picture").

### How it works
- The frame tap (`src/engine/frame_tap.{h,cpp}`) gets subscribers: the main output stage is subscriber 0 as today; the preview
  adds one (`IFrameSource &FrameTap::subscribe()` returns a source with its own queue and auto-reset event; `unsubscribe`
  removes it). Each published message goes to every subscriber's queue. The ring's reuse rule (copy right after the pop) holds
  for each consumer on its own. A full preview queue drops the preview's oldest message and counts it for the preview only;
  the main stage's `SourceLoss` is unchanged by the preview.
- The preview runs a second `OutputStage` with its own `D3D11Presenter` on its window, its own scaling chain and generator;
  both use the shared shader cache and compile worker (plan 11), so its filters and generator usually start from the cache.
- The window class `PreviewWindow` (`src/ui/preview_window.{h,cpp}`) reuses the main window's menu builders where they can take
  a settings target (a small refactor: the Frame Generation, Scaling and Frame Rate Limit submenus are built by functions that
  take the settings they change and a callback, used by both windows).
- Closed, the preview unsubscribes and its output stage is destroyed; the main window then costs what it costs today.
- Cost: with frame generation on in both windows the graphics card does that work twice (the generator took about 4.5 ms a
  frame at 1080p 60 in plan 11's live runs).

### Checks
- Engine check: two subscribers on one tap each receive every published frame; unsubscribing one while frames flow loses none
  for the other; a stalled subscriber's full queue costs the other nothing.
- Self-test: two output stages on the test pattern present every frame each; opening and closing the preview while the main
  stage runs loses no main frame.
- `ui` check: the preview's menus, access keys, its dialogs' tab order and tick states; its settings independent from the main
  window's (changing one leaves the other); crop and aspect following the main window; Copy Settings from Main Window; the
  first open copying; geometry, settings and the open state kept across a restart; the main window's frame figures unchanged
  with the preview open.
- Live check: `-Preview` opens the preview with its kept settings; the report prints both windows' frame figures and judges
  the main window's (no loss before or at the output, as today).
