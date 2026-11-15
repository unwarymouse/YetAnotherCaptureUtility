# YAVCU handoff

State: plan 1 is merged into `master` (2026-11-14, program at c7d7f90, real-card runs recorded in
`docs/notes/live-check.md`). Plan 2a (settings in `yavcu.ini`, preferred display) is built on the
branch `plan-2a-ini-display`, not merged: its first-run check passed on 2026-11-14 with runs 1 to 5
and 2 screens connected (`build\plan2a\first-run-final2.txt`, 46 checks, 0 failed). Open: the
owner's steps 20 and 21, and the `engine` ctest entry, which fails (see "Build and run").

Plan 2b (built-in frame generation, AMD AMF x2) is built on the branch `plan-2b-frame-generation`
(not merged). Measured on 2026-11-15 on the GC573 at 30 fps, console on, every saved picture looked at
(reports `build\plan2b\live-*.txt`; details under "Spec targets"): on the 42 Hz layout (RTK UHD
primary) Off passed (1800 of 1800, delay 1.0 ms) and Always/Auto ran generation (generator 1.9 to 2.1
ms) but that monitor cannot show 60 fps; on the 60 Hz layout (Paperlike103 primary) Auto met every
generation figure (60.03 fps, jitter 0.08 ms, generator 2.20 ms, 0 dropped). Plan 3 (pacing and
display timing) is built on the branch `plan-3-pacing`: on the screen the frames are one refresh
apart. The added delay it left open (32 to 55 ms against a target of 33) is the subject of plan 6.

Plan 6 (the delay of frame generation) is built on the branch `plan-6-frame-generation-delay`. The
cause was a standing backlog in the output thread that only the drift between the card's and the
monitor's clocks removed; the output now leaves an in-between frame out when a source frame is
behind. Measured on 2026-11-15 on the GC573 at 1080p30 on the 60 Hz monitor (reports and traces in
`build\plan6\`), with the console on (a MiSTer game's title screen; two saved pictures were looked at, the others
have the same mean brightness): pickup to screen
45.8 to 47.4 ms with generation in nine runs (Always and Auto, 45 to 240 s; the last two on the
final build b564da0), 26.1 to 26.5 ms without: about 20 ms added, target 33. Before the fix a console-off run measured 86.5 ms. Not settled: in
the first two console-on runs (before the display rule was built) the compositor held one frame
more (60.5 and 63.2 ms, both runs FAIL); the display rule made for that state has not fired in any
run since, because the state has not come back, so that rule is tested by unit tests only. The owner
checked step 33 on 2026-11-15 after the merge: the lip sync with generation is good and the To
screen figure is good (no Sync Offset value was needed), and no stutter was noticed.

Plan 4 (Video menu, crop, VSync) is built on the branch `plan-4-video-menu`, not merged: a top-level
Video menu with Frame Generation and Keep Aspect Ratio (moved from View), VSync and Crop.... The
unit, selftest, ui and frc checks pass on the test pattern. The live check was run on the real card
with plan 4's build (frame generation off, always and auto, on a MiSTer picture), but the crop and VSync
off were not tried on the card (owner's steps 27 to 30).

No announcements (owner's decision of 2026-11-15, plan 5): the program sends nothing to a screen
reader, no text-to-speech support. A message appears on the status bar for 3 seconds (not visible in
fullscreen, where the status bar is hidden); messages already on the capture message page are not
repeated anywhere. The check harness only counts announcement events, and the UI check requires 0.
A caveat the user must know is shown once as a message box instead: "The settings could not be saved."
(once per run, when yavcu.ini cannot be written) and the frame generation and VSync notice. In a check's
window the text is recorded (`noticesForCheck()`) and no box opens. The first-run check's line for the
first of these (run 5, read-only `yavcu.ini`) passed on build da62c0d (2026-11-15, 49 checks, 0 failed, 0
announcement events; the console was off, so the pictures of that run are the card's "No Signal"
screen). The real message box, and its wait while another box of the program is open, have not been
seen by anyone: the checks only record the text.

Known weakness of the checks: the line "no window of the check took the keyboard focus" fails in
some runs of `selftest` and `ui` (a check window is activated although it is shown without
activation; seen right after the merge, when the run was started from the program that had the
foreground, and passing on the next run). When it fails, the menu-focus lines of the UI check can
fail with it. Find the cause before the next plan relies on these checks.

## What exists
- `yavcu.exe` in `dist\bin\64bit`: a live viewer for a capture card on the OBS engine (libobs
  33.0.1 from `obs-studio/` at fe1ed79, loading only the core plugins `win-dshow`, `win-wasapi`,
  `obs-filters`, `obs-vst` and `nv-filters`), with:
  - Direct3D 11 output, its back buffer sized from the picture's native window;
  - sound through OBS monitoring (Audio > Output Device, Volume Up and Down, Mute);
  - File / View / Video / Audio / Help menus, a status bar of six fields, the Capture Device dialog;
  - no announcements: messages go to the status bar for 3 seconds (not in fullscreen); keyboard access,
    access keys and accessible names stay;
  - a dark theme, on by default, for the whole program (main window, menus, status bar, message
    page, Capture Device dialog, message boxes, tooltips, title bars): Qt's Fusion style through a
    proxy style with the program's own dark and light palettes; the picture area and its bars stay
    black in both themes; applied before the first window appears;
  - Windows high contrast decides the colours when it is on: the program then uses the system's
    colours, leaves the title bar to Windows, disables View > Dark Mode (the saved setting is kept)
    and shows "Windows high contrast is on" / "off" on the status bar on a change;
  - one instance at a time (a second start shows an "already running" box);
  - settings in `yavcu.ini` beside `yavcu.exe` (sections [capture], [audio], [view], [display], [framegen], [video], [keys]; a bad
    line takes its default and the log names it; an old
    `%APPDATA%\YetAnotherVideoCaptureUtility\settings.json` is read once when there is no
    `yavcu.ini`); `yavcu.log` (the previous one kept as `yavcu.previous.log`) stays in
    `%APPDATA%\YetAnotherVideoCaptureUtility`.
- Menus and shortcuts:
  - File: Capture Device (Ctrl+D), Settings... (Alt+F, T), Exit (Ctrl+Q).
  - View: Fullscreen (Alt+Enter; also double-click on the picture, Escape leaves; it had F11 too until
    the screenshots took that key), Always on
    Top, Zoom 50 % / 100 % / 200 % (Alt+1 / Alt+2 / Alt+3), Show Status Bar, Advanced Status Bar, Dark Mode
    (Ctrl+Shift+D), Preferred Display (Automatic, Display 1, Display 2), and after a separator the three
    screenshots: Take Screenshot (Raw) (F11, Alt+V, R), Take Screenshot (Processed) (F12, Alt+V, P) and Take
    Screenshot (Both) (F10, Alt+V, B).
  - Screenshots (asked for by the owner on 2026-11-15; design `docs/superpowers/specs/2026-11-15-screenshots-design.md`):
    each saves JPEG files (quality 95, written by Qt's own JPEG plugin) into the folder `screenshots` beside `yavcu.exe`, made
    the first time one is taken. Raw is the frame as the capture source delivered it, at the capture's full size, before the
    crop, the scaling and frame generation; Processed is the picture as drawn in the picture area (after the crop and the scaling
    filter, at the size shown, with the black around it if there is any); Both gives the two of one source frame. A screenshot
    always waits for a real frame (never an in-between one), at most 2 seconds. File names are the local date and time and the
    kind, `2026-11-15_14-30-05_raw.jpg` and `2026-11-15_14-30-05_processed.jpg`; a name that exists gets `_2`, `_3`, ... before
    `.jpg`. The status bar says "Screenshot saved: <name>" ("Screenshots saved: <raw> and <processed>"), or "There is no picture
    to take a screenshot of." with no picture. A file that cannot be written (the folder, the encoder or the disk) is said in a
    message box titled "Screenshot", every time (in fullscreen the status bar is hidden); the box waits while another box or a
    menu is open. The keys work in fullscreen and do not repeat while held. The folder is the one exception to the rule that a
    run of the program writes nothing into its own folder (the settings file apart); a check's window never writes there.
  - File > Settings... (Alt+F, T): the dialog "Settings" with the group "Screenshot keys": for each of the three actions its
    name, the key it has now (a read-only field, "Key for <action>"), and a Change... button; below, Reset to Defaults, OK and
    Cancel. Change... opens a small box, "Press the new key for <action>. Esc cancels."; the next key press, with its Ctrl,
    Shift and Alt, becomes the key. Esc, Tab, Enter and Space alone (and Ctrl, Shift, Alt alone) are ignored by the box (Esc
    closes it); a key that another entry of the window has (a shortcut, a menu's Alt+letter, another row) is refused with "<key>
    is already used by <entry>." and the box stays open. OK applies and saves at once, with the status bar message "Key for
    <action>: <key>"; Cancel changes nothing. The keys are in `yavcu.ini` under `[keys]` (`screenshot_raw`,
    `screenshot_processed`, `screenshot_both`; Qt's key text such as `F11` or `Ctrl+Shift+F5`; empty means no key; a value that
    is not one usable key reads as the default and the log says so).
  - F10: the program used it for an action before plan 5, and it is Take Screenshot (Both) now. The UI check shows through Qt's
    events that pressing it triggers the action once and leaves no menu active; what Windows itself does with a real F10 press
    (it activates the menu bar of a window that has a native one) is for the owner to say (step 34).
  - Advanced status bar (View > Advanced Status Bar, Alt+V, A; setting `[view] advanced_status_bar`, off by
    default): a second bar above the status bar with eleven figures: To screen (mean ms from pickup to the
    monitor), Jitter (spread of the time between frames on the monitor), In (the source's rate from the
    capture timestamps), Monitor (Hz), Scale (drawn picture width against the cropped captured width), Gen
    (generator ms per frame, or off), Audio (the delay applied to the sound, signed), VSync (on, off, or "on
    (frame gen)" when frame generation forces it), Crop, Late (late copies since the capture started) and
    Unseen (presents whose screen time could not be measured). To screen, Jitter and Unseen are figures of
    the last 2 seconds (shown "--" until the first of them is ready, at most 2 seconds); the others
    update every poll. The display polling of the output stage runs while the setting is on and the bar is
    shown: it is paused in fullscreen, where the bar is hidden (the setting stays on), and starts again when
    fullscreen ends. The bar wraps onto more lines in a narrow window and takes its height from the picture
    area; each field has the width of its widest text, so the figures do not move. Hidden in fullscreen,
    like the status bar; messages "Advanced status bar on" / "off". For a screen reader the figures are
    part of the status bar's accessible name (after the current message, separated by commas, in the
    order of the bar), so the "read status bar" command should read them before the six fields; the bar's
    own frame is named "Advanced status bar". Not tested with a screen reader here (see owner step 32).
    With View > Show Status Bar off there is no status bar for that command to find, so the figures can
    then be reached only by object navigation.
  - Video (Alt+D): Frame Generation (submenu), Keep Aspect Ratio, VSync, Crop... (see the next
    section).
  - Audio: Output Device, Volume Up (Ctrl+Up), Volume Down (Ctrl+Down), Mute (Ctrl+M).
  - Help: About.
  - Video > Frame Generation (submenu, radio group; it was under View before plan 4): Off, "Auto (x2 when the capture is at most half
    the monitor rate)", Always x2; saved at once and shown on the status bar ("Frame generation off / automatic /
    always x2"). Audio > Sync Offset... (dialog, -1000 to 1000 ms in steps of 5; shows "Sync
    offset N ms").
- Video menu, crop and VSync (plan 4): the menu bar reads File, View, Video, Audio, Help; the Video
  menu's title is `Vi&deo` (Alt+D; Alt+V stays View) and holds, in order, Frame &Generation (submenu,
  `frameGen`), &Keep Aspect Ratio (`keepAspect`), &VSync (`vsync`, ticked by default) and &Crop...
  (`crop`); the menu is `videoMenu`. Keys in `yavcu.ini` section `[video]`: `vsync` (true or false,
  default true; the reader also takes yes and no) and `crop_top`, `crop_bottom`, `crop_left`, `crop_right` (0 to 8192, default 0);
  `view.keep_aspect` and `framegen.mode` keep their keys. Status bar messages: "VSync on", "VSync off",
  "Crop top N, bottom N, left N, right N" and "Crop off" (all four 0). Crop is applied at
  presentation: the presenter draws the sub-rectangle of the frame (and of the in-between frame),
  the fit into the window and View > Zoom use the cropped size, and the frame generator still sees the
  whole picture. The values are kept as entered; when applied at least 16 x 16 pixels remain (each
  value at most size - 16, and for two opposite values that leave less, bottom or right is reduced),
  so a saved crop survives a change of resolution. The Crop dialog (Top, Bottom, Left, Right in
  steps of 2 with " px", Reset (access key S), OK, Cancel; the hint names the captured size and is
  the dialog's description) is built like the Capture Device dialog. VSync off presents at once
  (`Present(0)`, with the tearing flag when the system allows it) and may tear; the wait on the
  frame-latency object before each present stays (it returns at once when the previous frame was
  taken), because skipping it leaves signals behind and every later wait then returns at once; frame generation always
  uses VSync, whatever the entry says (the entry keeps its state; its status tip says so). The first time frame generation is
  turned on in the menu (or VSync is turned off while it is on) a message box titled "Frame generation and
  VSync" says so once; `[framegen] vsync_notice_shown` (true or false) remembers it, and the window made
  for a check records the text (`noticesForCheck()`) instead of opening the box. Checks:
  unit tests for the crop arithmetic and the settings keys; the self-test's crop and VSync section
  (crop of the lower half leaves no white bar in the presented picture, VSync off keeps frames
  flowing with none dropped); the Video section of `--ui-check` (menu order and entries, unique
  access keys of Video, the menu bar and the Crop dialog, VSync off and on, the dialog's controls,
  names, tab order and Reset, a crop applied through the window and the picture's size at Zoom
  100 %). The UI check does not run `exec()` on the dialog, so OK, Cancel and Enter in it are not
  covered by it, and tearing with VSync off cannot be seen by any check here.
- Built-in frame generation (plan 2b): AMD frame rate conversion (`FRC_x2_PRESENT`, profile high,
  fallback off, submit twice) on the app's own Direct3D 11 device. Status bar field `Frame gen:` with
  the values `off`, `x2`, `auto (idle)` (Auto, capture rate too high for the monitor), `starting`,
  `failed` (AMF missing or an error: a message, mode off for the session). While active, each real
  and in-between frame is shown for one refresh (plan 3, measured on the screen); the sound is delayed
  by one monitor refresh plus 3 ms (20 ms at 60 Hz; plan 6) plus the Sync Offset (the delay changes in steps of at least 3 ms). `yavcu.ini` keys `[framegen]
  mode` (off, auto, always) and `[audio] sync_offset_ms`. Checks: ctest entry `frc`
  (`yavcu_frc_check`, the generator on a moving bar), the frame generation section of `--ui-check`
  (Always, then Off, on the test pattern) and the live check's argument: `--live-check <report>
  <seconds> [device] [fps] [off|auto|always] [display 0|1|2]`, through `run-check.ps1 -Mode live
  -Fps 30 -FrameGen off|auto|always -Display 1` (-FrameGen needs -Fps, -Display needs -FrameGen;
  display 1 is the primary monitor, 0 lets Windows choose, which differs from run to run).
- Pacing and display timing (plan 3): the swap chain has three buffers and the frame-latency
  waitable object with a maximum latency of 1; the output thread waits on it before every present
  (at most 100 ms). `OutputStage::setDisplayTiming(true)` (checks only, off in the viewer) makes
  the output thread ask the swap chain's frame statistics every 2 ms and around each wait and
  present; `StatsSnapshot::display_*` then holds, since it was turned on: the presents timed on the
  screen, those missed, the mean interval and its jitter on the screen, and the mean time from
  pickup to the screen for real frames. The checks print it as the `display:` line, which ends
  with the number of waits that timed out; the self-test has a frame generation section that prints
  it too. A rebuild of the output or a present that takes a second or more is written to the log.
  The live check judges the display jitter on a monitor at twice the capture rate.
- Catching up (plan 6): two presents per source frame use every refresh of a monitor at twice the
  capture rate, so a frame that starts late keeps every later frame late. The output thread
  measures each source frame's lag (how long it waited before its first present, apart from its own
  processing) and leaves that frame's in-between frame out when the lag is 12 ms or more, or 4 ms
  or more four frames in a row (this second rule at most once a second): each time wins one refresh
  back (`PaceCatchUp` in `src/core`). 4 ms is a figure of this PC: here waits of up to 2.9 ms (lags
  up to 3.55 ms) before the in-between frame cost nothing, and leaving a frame out at lags of 2.1
  to 3.0 ms did not hold. So the second rule checks its own effect: if the 4 lags after it fired
  are still at or above the limit, the limit rises by 2 ms (up to the 12 ms of the first rule) until
  generation is switched, the output is rebuilt, or a frame comes without an in-between frame. Without a backlog a real frame is on the screen
  2 refreshes plus 4 ms to 3 refreshes plus 5 ms after pickup (37 to 55 ms at 60 Hz), moving through
  that range as the two clocks drift (a cycle of about 30 s on the GC573 and Paperlike103); without
  generation it is 1 to 2 refreshes plus 1 ms.
- The display rule (plan 6, the third rule of the same class): the time from a real present's end
  to the screen is 2 refreshes (33.0 ms at 60 Hz in every run without a backlog). In two console-on
  runs it became 3 refreshes and stayed (the compositor held one frame more; nothing differed on the
  program's side, and why the compositor fell behind is not known). When 4 such times in a row are at
  or above 2.5 refreshes, one in-between frame is left out, at most once a second. Only real presents
  that followed their own in-between frame are counted (a real present in the in-between frame's
  place always reads lower). If the next 4 are still as high, the skip did not hold and the display
  rule switches itself off for 5 minutes (a generation switch does not switch it back on), so a
  state it cannot mend costs one left-out frame per 5 minutes. For this the output thread asks for
  the shown present around every wait and present whenever frames are generated (the refresh rate
  comes from `MonitorRefreshHz`, read once a second after the presents). NOT confirmed on the real
  state: it has not come back since the rule was built (9 console-on runs, one with three self-tests
  running beside the live check), so whether one refresh without a present drains the compositor is
  unknown; the traces cannot tell a backlog from a pipeline that is one frame longer for another
  reason.
- `StatsSnapshot::generation_skips` counts the frames left out (with counts per rule and of skips
  that did not hold); the live check and the self-test print them as the `catch-up:` line. Judged:
  the live check's mean pickup to screen (at most 58 ms, and at most 3 refreshes plus 5 ms over at
  least one drift cycle), the self-test's median lag (below the catch-up limit), and in both the
  median time from a real present's end to the screen (below 2.5 refreshes). That last line can
  fail from the compositor's side with no defect in the program (the state above, if a skip does
  not mend it); the delay is then really too high.
- Pacing trace (plan 6): while display timing is on, the output thread keeps a record per source
  frame (pickup, popped, acquired, and for each present the wait, its end, its count and its screen
  time). The live check writes it as `<report>.pace.csv` and prints `pace:` summary lines; the
  self-test prints the summary.
- Check modes of `yavcu.exe` (each writes a report; started through `scripts\run-check.ps1`):
  - `--selftest`: output stage on a synthetic source (frames, picture, recovery, stop).
  - `--ui-check`: the window on the test pattern (menus, status bar messages, restarts,
    dialog, audio, frame generation, the Video menu, theme, high contrast, focus).
  - `--live-check`: the window on a real capture card (seconds to measure, part of the device
    name, optionally an fps and a frame generation mode).
  - `--first-run-check`: the normal start (`RunViewer`) twice against an empty temporary folder:
    run 1 is a first start, run 2 must restore what run 1 saved; runs 3 to 5 check the preferred
    display (from the file, and from the menu action) and a read-only `yavcu.ini`.
  The check modes use temporary settings folders, stay muted and must not take the keyboard focus.
- Spec: `docs/superpowers/specs/2026-11-14-yavcu-design.md`. Plan 1:
  `docs/superpowers/plans/2026-11-14-yavcu-plan-1-foundations-viewer.md`.
- Notes: `docs/notes/obs-build.md` (engine build, plugin rules, the folders shared with the
  installed OBS), `docs/notes/frc-probe-results.md` (AMD frame rate conversion probe),
  `docs/notes/live-check.md` (the runs on the GC573).

## Build and run
- First time only, the OBS engine and the runtime tree (10 to 30 minutes, about 1 GB download):
  `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-obs.ps1`, then
  `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\make-dist.ps1`, and
  `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-amf.ps1` (the AMF headers go
  into the git-ignored `third_party\amf`; `src/CMakeLists.txt` stops with an error without them).
  `scripts\env.ps1` picks the Visual Studio 2026 installation with the C++ ATL component.
- `build.bat` runs `scripts\build.ps1`: configures and builds into `build\app`, then runs the four
  ctest entries (from a PowerShell prompt, `.\build.bat`). On the plan 2b branch (2026-11-15,
  `build\plan2b\build-final.txt`): no compiler warnings at /W4; 5 entries (`unit`, `engine`,
  `selftest`, `ui`, `frc`), 3 passed and 2 failed in that run: `engine` (known) and `ui` on one line
  that is environmental (see below); `ui` passed on an immediate rerun
  (`build\plan2b\ui-final-rerun.txt`). Plan 2a's figures, before plan 2b:
  - `unit`: 100 tests, 0 failures (plan 2b added tests; the runner prints no count, ctest: passed);
  - `engine`: FAILS on "the log has no failed sound device change and no audio monitor warning or
    error" (`audio_monitor_init_wasapi: Failed to initialize: 8889000A`; a VB-Audio CABLE device is
    present). Not caused by plan 2a: it also failed on `master` before this work. Cause not yet
    investigated;
  - `selftest`: 36 checks passed, `build\app\selftest-report.txt` (15.98 s; plan 2b: 36, 16.05 s);
  - `ui`: 163 checks passed (81.02 s); plan 2b rerun: 171 passed, 0 failed, with the frame generation
    section (`frame generation: 89 generated, 90 presented in 3 s, generator 1.33 ms`);
  - `frc`: passes (plan 2b). In the plan 2b build run, `ui` failed once on "a saved geometry entirely
    off screen gives a window inside its screen at the default size" (the section ran on the 960x720
    RTK screen while the Paperlike103, 731x585 available, is primary: the multi-screen layout) and on
    "no window of the check took the keyboard focus" in several live runs (the known flake).
  The first-run check (`scripts\run-check.ps1 -Mode first-run -Report
  build\plan2a\first-run-final2.txt`): PASS, 46 checks, 2 screens connected (RTK UHD primary,
  Paperlike103 at x=-1280, 731x585 available). Run 3 (preferred=1 from the file, then Display 2
  chosen through the menu action) opened on the primary; run 4 (preferred=2 from the file) opened on
  Paperlike103 with the frame inside it; run 5 (read-only `yavcu.ini`) said the settings could not
  be saved and left the file unchanged. The check cannot exercise Display 2 on a one-screen machine.
  The settings file is read at the start; the first save comes about 500 ms later, so an
  unwritable folder is reported then.
- `run.bat` starts the viewer (`dist\bin\64bit\yavcu.exe`); arguments are passed on.
- `scripts\run-check.ps1 -Mode <selftest|ui|live|first-run> [-Seconds n] [-Device text] [-Fps n]
  [-FrameGen off|auto|always] [-Display 0|1|2] [-Report path]` starts a check, waits for it (yavcu.exe is a GUI program and returns at once
  otherwise), prints the report and returns its exit code (0 passed, 1 failed, 2 wrong arguments,
  3 a stop() watchdog fired, 4 refused, 5 time limit). It refuses the card modes while OBS Studio
  runs and keeps the report's companion files (`.png`, `.log`, `.run1.*`, `.run2.*`,
  `.settings.ini`). Example: `scripts\run-check.ps1 -Mode live -Seconds 600 -Device GC573
  -Report build\final-runs\live-600-final.txt`.

## Verified
From the reports of 2026-11-14 in `build\final-runs\` (ignored build output; figures copied into
`docs/notes/live-check.md`). All on the primary monitor RTK UHD at 42 Hz, scale 1.75.
- First-run check (`first-run-final.txt`, 15:11): PASS. Run 1 is a first start in an empty folder
  (the first-start choice: GC573, 1920x1080, 30 fps; default frame 864x559 inside the 960x720
  screen; first picture 0.24 s; 237 handed off, 237 presented, 0 lost); run 2 restores device,
  resolution, rate, volume 90, mute and the window frame, without a first-start choice (first
  picture 0.22 s; 238 of 238, 0 lost). No window took the keyboard focus.
- Live check, 10 minutes at 30 fps (`live-600-final.txt`, 15:21): PASS. 18000 handed off, 18000
  presented, 0 dropped by the output, 0 skipped, 17 late (published one tick later), 0 upstream
  gaps; jitter 0.20 ms, mean delay 1.15 ms; first picture 0.23 s; spec verdict line
  `spec target (no lost frames in 10 minutes): met`.
- Live check, 30 s at 30 fps (`live-30-final.txt`, 15:24): PASS. 900 of 900 presented, 0 lost, 1
  late; jitter 1.47 ms, delay 1.30 ms.
- Live check, 60 s at 60 fps (`live-60fps-final.txt`, 15:23), information only: the card delivered
  60 fps (3599 handed off); 2518 presented and 1081 dropped by the output on the 42 Hz monitor (by
  design: the output shows the newest frame at each vertical blank); 0 skipped, 0 late, 0 upstream
  gaps; delay 33.19 ms. RESULT FAIL on two lines that a 42 Hz monitor cannot meet (delay at most
  25 ms; frames during enumeration counted at the capture rate).
- Restarts on the same device (1920x1080 <-> 1280x720, three times each way, in every live run):
  frames at the chosen size after 150 to 252 ms; the UI thread blocked 96 to 110 ms per restart.
- Enumeration while streaming: 29 to 48 ms per `captureOptions` call; frames kept flowing.
- Every saved picture (PNG beside each report) is the console's picture at the widget's size,
  sharp and in proportion (a paused game menu; descriptions in `docs/notes/live-check.md`).
- The pre-theme build 7aebd6b passed the first-run check and the 30 s live check the same way
  (`first-run.txt`, `live-30.txt`).
- `%APPDATA%\YetAnotherVideoCaptureUtility` was not created by any check;
  `C:\ProgramData\obs-studio-hook` and `C:\ProgramData\obs-studio\shader-cache` were unchanged.

## Spec targets (section 7)
Generation Off (plan 1):
| Target | Measured | Verdict |
|---|---|---|
| Added delay, pickup to present, at most 25 ms | 1.15 ms mean (10 minutes, 30 fps) on the 42 Hz primary monitor; 33.19 ms at 60 fps on the 42 Hz monitor; 2026-11-15 30 fps 60 s: 1.0 ms (42 Hz monitor) | met; the 60 Hz monitor: only the contaminated run below (3.7 ms, generation was on) |
| No dropped capture frames in a 10 minute run | 0 of 18000 lost (`live-600-final.txt`) | met |

Built-in frame generation (plan 2b), live runs 2026-11-15, GC573 1080p 30 fps, 60 s, console on (every
saved picture is the game's picture, none is "No Signal"). Machine layout A: RTK UHD 42 Hz primary
(Off: `live-off.txt`; Always and Auto were run on it too, but those reports are gone or partly overwritten, so only the older Always report is quoted); layout B: Paperlike103 1872x1404 60 Hz
primary (reports `live-60hz-*.txt`), RTK UHD 42 Hz secondary. A report's `window on monitor:` line
says where the window opened; the window did not always open on the primary.
| Run | Monitor (Hz) | RESULT | presented / generated | output fps | jitter | mean delay | added delay | generator |
|---|---|---|---|---|---|---|---|---|
| off, 42 Hz layout (`live-off.txt`) | RTK UHD, primary, 42 | PASS | 1800 / 0 | 30.00 | 0.18 ms | 1.02 ms | 0 | none |
| always, 42 Hz layout (older, `live-always-task7.txt`) | RTK UHD 42 | FAIL, informational | 419 / 420 (20 s) | 41.97 | not judged | 65.5 ms | 23.8 ms | 1.97 ms |
| off, 60 Hz layout, 3rd attempt (`live-60hz-off.txt`) | RTK UHD, secondary, 42 (window opened there) | FAIL on the focus flake only | 1800 / 0 | 29.99 | 0.18 ms | 0.98 ms | 0 | none |
| off, 60 Hz layout, attempts 1 and 2 (`live-60hz-off-run1/2.txt`) | Paperlike103 60 (run 2) | FAIL, invalid | 1800 / 1626 | 61.05 | 15.21 ms | 3.7 ms | 0.88 ms | 1.52 ms |
| always, 60 Hz layout (`live-60hz-always.txt`; run 1 in `-run1`) | Paperlike103 (primary), 60 | FAIL | 1801 / 1801 | 60.73 (60.88) | 9.95 ms (12.81) | 9.10 ms (6.49) | 6.13 ms (3.23) | 1.50 ms (1.83) |
| auto, 60 Hz layout (`live-60hz-auto.txt`) | Paperlike103 (primary), 60 | FAIL on the focus flake only | 1799 / 1800 | 60.03 | 0.08 ms | 47.92 ms | 16.65 ms | 2.20 ms |
FAIL lines: always (both runs): "the present interval jitter is at most 2 ms standard deviation"
(12.81 and 9.95 ms) and "no window of the check took the keyboard focus"; run 2 also "with no saved
geometry the window's frame fits inside the available geometry of its screen". The two off runs on the
Paperlike and BOTH Always runs were contaminated by the owner's menu actions: the reports show
"Preferred display 1" and mode changes ("Frame generation always x2") that no check code issues
(run 2's frame sat at (0,-7)); in the off runs the window ran with generation on in mode off (the
status field read `Frame gen: x2`). Treat all 60 Hz figures as indicative, not clean. The jitter and
delay lines of a live report cover the last 256 presents (about 4 s with generation on, about 8.5 s
with Off) and are CPU-side Present() return times, not display times; "generator 1.5 to 2.2 ms" is
CPU wall time around submit and query, not GPU time. Two timing states explain the runs (not two
modes; which one a run reaches depends on the timing at its start). State A (the Always runs): the
in-between Present(1) returns at once and the real one returns at the next vblank, so present jitter
= 16.67 - phi ms, phi being the time from the frame's arrival to the next vblank, set by the phase
between the capture card's clock and the monitor's; measured 12.81 and 9.95 ms (predicted 13.4 and
10.5), reported delay small (6.5 to 9 ms). State B (Auto, and every run where the monitor cannot show
2x): both presents block on a vblank, intervals exactly 16.67 ms, the output thread just keeps up
(each pair takes two refreshes = one source period), every frame waits about one source period, mean
delay about 31 + 16.7 = 47.9 ms, one frame lost in 1800. The owner's own reading on screen (Out 60
fps, Frame gen: x2, Delay 33.0 ms, Dropped 0) is a third, intermediate state. The auto run's
mean delay of 47.9 ms is within the 58 ms rule but far above the 3 to 6 ms of the always runs.
Plan 3 found that these states describe when the Present() calls return, not what the screen shows.
Verdicts on a 60 Hz monitor: generator at most 8 ms per input: met (1.5 to 2.2 ms); output about 60
fps (twice 30): met in both modes; no lost frames: met (0 or 1 to 2 dropped, none before the output);
added delay at most 33 ms: NOT demonstrated (the "added delay" figure is a CPU-side Present() timing;
Auto's mean delay of 47.9 ms against 1.0 ms with Off means about 47 ms of picture delay, over the
33 ms target, and the live check judged only the combined 58 ms limit); jitter at most 2 ms: met by
Auto (0.08 ms, state B), NOT met by Always (10 to 13 ms, state A, explained below and in Known limits);
Off target at 60 Hz: not cleanly measured (the valid Off runs were on the 42 Hz monitor). On the 42
Hz monitor Always cannot show 60 fps (output 42 fps, about 30 % dropped at the output, delay 65 ms:
informational), and Auto stays idle.

The delay counter runs from the engine picking a frame up to the present call returning: it
excludes the card's own delay and the wait of up to 8.3 ms for the engine's next tick, includes a
present that waits for the monitor, and is a mean, not a maximum. The jitter target applies to
Built-in frame generation only (figures above).

## AMD frame rate conversion
From `docs/notes/frc-probe-results.md` (AMF runtime 1.5.2.0, RX 7900 XTX, synthetic 1920x1080 bar,
`FRC_x2_PRESENT`, profile high, fallback off). Verdict: the gate passed in all three cases.

| Case | Result |
|---|---|
| DX11 engine | PASS |
| DX12 engine | PASS |
| DX11 engine with the app's own device and textures | PASS |

How frames are returned:
- "Query only" (one `SubmitInput` per input, as AMD's sample does): submission n returns the
  in-between of inputs n-2 and n-1, then input n-1: one source frame (33.3 ms at 30 fps) of delay,
  and the output pts run one input ahead of the content.
- "Submit twice" (each input submitted twice, as AMD's `AMF_FRC_API.md` describes): the second
  submission of input n returns the in-between of n-1 and n, then input n: no source frame of delay.
  The first submission's two surfaces (input n-1 again) are discarded, and both useful surfaces carry
  pts n x 333333, so the caller sets the in-between frame's display time.
- At 48 px of motion per frame every in-between frame was a moved bar, not a blend. From 64 px on
  some pairs repeat or blend although fallback is off; the limit on real video is not determined.
- Cost per input with the app's own device, calls plus GPU wait (median): 1.82 ms query only,
  2.82 ms submit twice.

## Known limits
- Settings protections: a `settings.json` that exists, with no `yavcu.ini`, but cannot be read: the
  log says so, nothing is saved in that session and a message says to fix or delete it. A
  `yavcu.ini` that loads with unusable lines: a copy is kept as `yavcu.ini.bad` before the first
  save (the log says so).
- Preferred display: Display 2 is the first screen in Qt's screen order that is not the primary one;
  with three or more monitors which one that is was not checked. A window saved maximized and moved
  by the preference was not checked (owner's step 21).
- Frame generation: Direct3D 11 only; AMD only (no AMF runtime: a status message and mode off for the
  session); the in-between frame uses `FRC_x2_PRESENT`, profile high. The audio delay moves in steps
  of 3 ms. Behaviour under
  GPU load from other programs is not measured; frame quality on real video is not judged by a check.
- Frame generation on the 60 Hz monitor, measured on the screen (plan 3, 2026-11-15, GC573 at
  1080p30, window on Paperlike103 at 60 Hz, reports in `build\plan3\`). The card showed its "No
  Signal" screen in every run (the console was off): the timing of the path is measured, the
  generator's work on moving video is not.
  - Pacing: 60 s Always: 3598 presents timed, 0 missed, interval 16.67 ms, jitter 0.39 ms. 60 s
    Auto: 3601 timed, 0 missed, 16.66 ms, jitter 0.28 ms. Two 20 s Always runs: jitter 0.02 and 0.48
    ms. The self-test's section (test pattern, 8 runs): 16.66 ms, jitter 0.01 to 0.03 ms. The
    Present() calls return unevenly all the while (present jitter 6 to 13 ms in the self-test); the
    earlier "two timing states" explanation was about those calls, not the screen.
  - Off for comparison (60 s): interval 33.33 ms, jitter 2.54 ms on the screen, pickup to screen
    26.3 ms. The jitter is single frames shown one refresh late and the next one early (about 20
    times a minute): an unsynchronised 30 fps source on a 60 Hz monitor, nothing is paced in Off.
    With generation the wait before each present evens this out.
  - On a real moving picture (2026-11-15, after plan 4's build; a MiSTer FPGA game, 4:3 inside
    1920 x 1080, captured at 30 fps; reports and pictures in `build\plan4\live-mister-*`): Off:
    interval 33.33 ms, jitter 4.51 ms on the screen, pickup to screen 26.7 ms, 0 dropped, 38 late
    copies. Always: 3601 presents timed, 0 missed, 16.66 ms, jitter 0.28 ms, pickup to screen 67.9
    ms, generator 1.5 ms. Auto: 3595 timed, 0 missed, 16.68 ms, jitter 0.62 ms, pickup to screen
    89.3 ms, 1 frame dropped. After plan 4's final fixes, Always again: 3597 timed, 2 missed, 16.67
    ms, jitter 0.39 ms, pickup to screen 80.7 ms. So the pacing holds on moving video and the delay
    does not: 41 to 63 ms added. How the in-between frames look was not judged (the saved pictures are real frames).
  - Delay, plan 6 (2026-11-15, `build\plan6\`). Console off (`live-*`): 60 s Always: pickup to
    screen 46.3 ms, 0 in-between frames left out in the 60 s (3 at the start), jitter 0.39 ms on
    the screen, 0 dropped; 60 s Auto: 46.4 ms, 1 left out; 30 s Off: 26.2 ms. Console on, a MiSTer
    game (`mister-*`, final rules): Always 60 s 46.0 ms, 240 s 45.98 ms, 150 s with three self-tests
    running beside it 46.09 ms, 45 s 46.7 and 47.0 ms; Auto 60 s 46.08 ms, 45 s 47.4 ms; on the final
    build (`final-*`) Always 60 s 45.83 ms, Auto 60 s 45.85 ms, Off 60 s 26.13 ms; all PASS,
    0 dropped, 0 or 1 frames left out in the measured time; Off 60 s 26.47 ms before. About 20 ms added
    (target: at most 33). The two console-on runs before the display rule (`mister-always-1`,
    `mister-auto-1`): 60.5 and 63.2 ms, FAIL: the compositor held one frame more (see the display
    rule above; not seen again, the rule not confirmed). `mister-always-1` also failed "the
    presented picture is not blank": its saved picture is black, probably the game between two
    screens (not confirmed). Not measured: another monitor or capture card, Always on a monitor
    below twice the capture rate (the 12 ms rule will leave out most in-between frames there), GPU
    load from other programs beyond the self-tests. Where the source is faster than half the
    monitor's rate, an in-between frame has to be left out regularly (not seen here: this card is
    slower by 0.57 ms per second). With the console on, the engine picks single frames up 8.3 ms
    off its rhythm now and then (pickup intervals of 25.0 and 41.7 ms in pairs; the card's own
    timestamps stay 33.3 ms apart); in `mister-always-1` one such pair was followed by waits of 9.6 to 9.9 ms and one frame
    left out, which brought the delay back. The history before the fix follows.
  - Delay before plan 6, NOT at the spec's target: pickup to screen for real frames was 58.6, 67.6, 68.6 and 81.5
    ms with generation, 26.3 ms without: 32 to 55 ms added (target: at most 33). The state differs
    from run to run and stays: twice the capture rate equals the monitor's rate, so a slot lost once
    (a late frame) is never won back (an explanation that fits the figures, not verified in the code; the display line now counts the waits that timed out, which is the first thing to look at). Seen as the pickup-to-present delay: 17 ms (not behind), 30 ms,
    49 ms. An experiment with a maximum latency of 2 and no wait between the two presents was worse
    (75 and 101 ms) and is not built. See next plans, 0.
- The automatic audio delay while generating is one monitor refresh plus 3 ms (20 ms at 60 Hz;
  `AutomaticAudioDelayMs`): the difference measured in plan 6 between the means with and without
  generation (console off 46.3 - 26.2 = 20.1 ms, console on 46.0 - 26.5 = 19.5 ms). The
  picture's own delay moves by one refresh with the phase between the capture and the monitor, with
  and without generation, and the sound does not follow that. Measured at 60 Hz only; for other monitors the one refresh
  follows from how the pair is presented and the 3 ms is the remainder measured at 60 Hz. Judged
  good by ear by the owner on 2026-11-15 (step 33, 60 Hz monitor). The converter keeps its history across a capture
  restart at the same size (the first in-between frame after a restart can blend with the old
  stream); Auto reacts slowly after a capture-rate change (the rate is the median of 256 intervals).
- The live check's window does not always open on the primary monitor unless `-Display 1` is given
  (plan 3); on 2026-11-15 two Off runs
  on the 60 Hz layout were contaminated by menu actions (Frame Generation Always, Preferred Display 1)
  that the check's code never issues, and a third opened on the 42 Hz secondary. Layout changes (the
  primary swapped from RTK UHD to Paperlike103) were made while checks were running.
- A 60 fps capture on a monitor slower than 60 Hz still drops frames at the output with generation
  off (30 % on the 42 Hz monitor): the output takes only the newest frame.
- Late GPU copies: a frame whose copy misses the 5 ms on-time wait is published one engine tick
  later (about 8 ms, at most 16.1 ms seen), not lost: 17 in the final 10 minute run on a quiet
  machine, 203 in 7.5 minutes while the owner was playing. They become frequent under GPU load from
  other programs (input for the pacing plan).
- The checks' "not blank" rule accepts the capture card's own "No Signal" screen
  (`build\final-runs\no-signal-attempt\first-run.txt` passed with the console off), so a first-run
  or live check passes with the console off: the saved PNG must be looked at. The live runs made
  before the final wave (Task 11) were made without looking at the picture and very probably
  captured that screen; they are not evidence of the console's picture, and the final runs replace
  them. The right rule is open: "two pictures some seconds apart must differ" would fail on a still
  menu; recognising the card's no-signal picture or asking the capture plugin for the signal state
  are candidates.
- A live check keeps running after its window is closed: it runs its remaining steps without a
  window, ends at its normal end with exit 1 and failures that follow from the missing window.
- Two 10 minute runs on 7aebd6b were interrupted by the owner and are not evidence
  (`build\final-runs\live-600-closed-by-owner.*`: window closed; `live-600-rate-changed-by-owner.*`:
  60 fps chosen in the dialog for 30 s). The second still showed 7.5 minutes at 30 fps with 13,571
  frames, 0 skipped, 0 dropped and 203 late.
- The check line "no window of the check took the keyboard focus" fails at random from other
  activity on the desktop (seen in UI-check runs and in one live 30 s run while the owner used the
  machine); a rerun passes.
- The engine cannot recover from a graphics device loss: libobs rebuilds only through a libobs
  display, which the app does not use. The Direct3D 11 output rebuilds (proven by the self-test's
  forced rebuild only); the app shows "The graphics device was reset. Close and restart the
  program."
- Each selection in the Capture Device dialog asks the engine on first use (an enumeration call:
  about 135 ms in Task 11, 29 to 48 ms in the final runs); the dialog keeps the answers. A restart
  blocks the window about 100 ms (95 ms in Task 11).
- After a restart the capture field reads "starting" for about 0.4 to 0.6 s while frames already
  flow.
- On the GC573, 1280x720 offers 50 fps but not 30 fps.
- The upstream gap estimate (frames libobs discarded before the tap saw them) is judged from the
  capture timestamps: it learns the interval from the stream, cannot see a stream that steadily
  loses half or more of its frames (it learns the slower rate), counts a bounded burst after a
  rate drop without an interruption, and counts nothing across an interruption (more than 10
  intervals or 250 ms).
- The delay figure excludes the capture card's own delay and the engine's tick wait; it is a mean.
- Shared machine-wide folder: libobs's Direct3D 11 renderer reads, writes and may delete entries in
  `C:\ProgramData\obs-studio\shader-cache`, which the installed OBS Studio also uses (entries keyed
  by shader text, additive; cannot be redirected without changing `obs-studio`). The final runs
  left it unchanged (161 files, newest 2025-12-23 05:11:38). See `docs/notes/obs-build.md`.
- Plugins not loaded in plan 1: every core plugin except `win-dshow`, `win-wasapi`, `obs-filters`,
  `obs-vst` and `nv-filters` (the safe list), in particular `win-capture` (it rewrites
  `C:\ProgramData\obs-studio-hook`) and `rtmp-services` (it contacts obsproject.com); no third-party
  plugins. The hook folder was restored on 2026-11-14 and is hash-identical to the installed OBS's.
- Theme: under Windows high contrast NVDA reads "Dark Mode, unavailable" without the reason (Qt 6.11
  menu items expose no description); the reason is shown in the status bar message of the change and as
  the tooltip of the disabled View > Dark Mode entry. The
  light theme's disabled rate list in the Capture Device dialog is 4.32 to 1 (disabled controls are
  exempt; printed only). The dark push button's focus outline on its body is 3.29 to 1 (passes 3 to
  1 narrowly). The active window's title bar after a theme switch is checked only by the owner's
  sight.
- Not exercised on the real card: sound (the checks stay muted and never switch the sound device),
  signal loss and recovery, fullscreen, zoom, always on top, the theme switch,
  motion (the console's game was paused during the final runs), and nothing was tried with a screen
  reader (the program sends no announcements; accessible names and keyboard access remain). `yavcu.exe` was never started without arguments
  (the owner's first start), and the Capture Device dialog's OK was never pressed on the card by a
  check (the restart path it uses was).
- Proven by reading only: the popup branch of the menu focus rule.
- The hint "Fullscreen on. Escape leaves fullscreen." is shown on the status bar, which is hidden in
  fullscreen, so nobody sees it any more (it used to be spoken). Escape and Alt+Enter still leave
  fullscreen (F11 is Take Screenshot (Raw) now); an on-picture display is a later piece.
- AMD frame rate conversion: the motion limit and the frame quality on real video are not
  determined (synthetic bar only); which adapter AMF picked for its own devices is not determined.

## For the owner to check
In this order; each line names the keys. Messages appear on the status bar (3 seconds) and are not
spoken; in fullscreen the status bar is hidden.
1. First start: `run.bat`. It creates `yavcu.ini` beside `yavcu.exe` (the log, `yavcu.log`, stays in
   `%APPDATA%\YetAnotherVideoCaptureUtility`), chooses the first capture device (the GC573) at 1920x1080 and 30 fps, plays the
   card's sound at once at volume 100 (not muted), opens dark, about 864x559 (logical) near the
   top left of the primary monitor; the message page reads "Starting the capture...", then the picture
   appears and the status bar shows "Picture shown".
2. With the console off or asleep the picture is the card's own "No Signal" screen: a picture the
   card sends, shown like any picture; the status bar's "no signal" appears only when the card stops
   delivering frames.
3. (removed: the program no longer speaks.)
4. View has no Announce Status. F10 is Take Screenshot (Both) now (see step 34 for what it does).
5. Alt+Enter, Escape; Alt+Enter, Alt+Enter; double-click the picture, Escape. F11 does not go fullscreen
   any more: it takes a raw screenshot (step 34).
6. Alt+1, Alt+2, Alt+3: the window size follows and stays on the screen.
7. Ctrl+D on the real card: both devices listed, change resolution and rate on the GC573, "Device
   default", Cancel changes nothing, OK applies and the status bar shows the result ("Capture device changed to ...").
8. Ctrl+Up, Ctrl+Down, Ctrl+M with real sound, and Audio > Output Device (Alt+A, O): the sound
   follows; a status message such as "Muted" or "Volume 95 %" shows in full at the left of the status
   bar for 3 seconds, then the capture field returns.
9. Ctrl+Shift+D twice with the picture focused: the status bar shows "Dark mode off", then "Dark mode
   on", focus unchanged, Ctrl+M still works. Alt+V, arrow to Dark Mode, Enter. Open the View menu
   and press Ctrl+Shift+D while it is open. Alt+Enter, then Ctrl+Shift+D. Ctrl+D, then Ctrl+Shift+D inside
   the dialog (expected to do nothing); Tab through the dialog and open a list with Alt+Down, in
   both themes. Alt+Tab away and back after a switch.
10. Needs sight or a magnifier: the active window's title bar after a theme switch, the Capture
    Device dialog's title bar, the menu highlight and the focus outline on OK, Cancel and the lists
    in the light theme.
11. Close in light mode and start again: light; switch back and close: dark next time.
12. Ctrl+Q; start again: window place, device, volume, mute and theme restored.
13. Move the window to the second monitor (Windows+Shift+Left): the picture stays sharp; close
    there and start again: it opens there.
14. Maximize, Alt+Enter, Alt+Enter: the window is maximized again.
15. Alt+Enter, Ctrl+Q, start again: say whether it opens in a window at the place it had before
    fullscreen (not proven by any check).
16. Start again right after closing: no "already running" box. Start a second copy while one runs:
    the "already running" box after about 3 seconds.
17. Alt during "Starting the capture..." (start or Ctrl+D), wait for "Picture shown", Escape: say
    where the focus is.
18. Switch the console off and on (or unplug HDMI): the status bar shows "Capture signal lost" and "Picture restored"; the card's own "No Signal" screen may be shown meanwhile.
19. If they can be produced: "No sound output device" (all output devices disabled) and "No capture
    device" (card disabled in Device Manager).
20. First start after this version: run.bat creates yavcu.ini beside yavcu.exe and carries the old
    settings over (device, volume, theme, window place); settings.json in %APPDATA% stays untouched.
    Alt+V, arrow to Preferred Display: Display 2, Enter (the status bar shows "Preferred display 2, used at the next
    start"); close and start again: the window opens on the second monitor, at the
    place it had. Choose Display 1: it opens on the primary monitor as Windows and Qt report it (the
    checks saw RTK UHD at 42 Hz as primary; confirm which monitor is the primary and its refresh
    rate before relying on "Display 1 = 60 Hz"). Choose Automatic: it opens where it was closed. With one monitor connected, Display 2 opens on the primary.
21. A window saved maximized, with Display 2 chosen: say whether it opens maximized on Display 2
    (not proven by any check).
22. Video > Frame Generation > Always x2 with the console picture moving (at 30 fps, on the 60 Hz
    monitor): smoother, with no doubled or smeared edges (by eye). Say whether the motion looks even
    (the live check measured the frames one refresh apart on the screen (jitter under 0.5 ms) in Always and Auto).
23. Auto on the 60 Hz monitor at 30 fps shows `Frame gen: x2`; on a monitor too slow for it (the 42 Hz
    one) `Frame gen: auto (idle)`.
24. Audio > Sync Offset...: change the value while the sound plays: the lip sync follows; close and
    start again: the value is kept.
25. Compare sound and picture with generation on and off: the sound should not run ahead of the
    picture.
26. With AMD's driver absent, or if the generator fails: a message and `Frame gen: failed` (cannot be
    produced here, not tested).

27. Plan 4: press Alt+D: the Video menu opens on Frame Generation; arrow down through its four
    entries (Frame Generation, Keep Aspect Ratio, VSync, Crop...). Alt+V still opens View, which no longer has Frame Generation
    or Keep Aspect Ratio.
28. VSync: first Alt+D, G, O (Frame Generation Off). Then Alt+D, V: the status bar shows "VSync off"; the same
    keys again: "VSync on". With it off
    the picture still flows; say whether tearing is seen on the console picture (not provable by a
    check).
29. Crop: press Alt+D, then C: the Crop dialog opens and shows the picture's
    size. Press Alt+L and type a value, Alt+R and type a value, then Enter: the status bar shows "Crop top 0,
    bottom 0, left N, right N" and the bars are gone. (The MiSTer game captured on 2026-11-15 had black bars of about 255 pixels left
    and right in its 1920 x 1080 picture, measured in the live check's saved picture: 256 and 256
    should remove them; an exact 4:3 picture would have 240.) Close
    the viewer and start it again: the crop is kept. Alt+D, C again, then Alt+S (Reset) and Enter:
    the status bar shows "Crop off".
30. In the Crop dialog: Tab goes Top, Bottom, Left, Right, Reset, OK, Cancel; the access keys Alt+T,
    Alt+B, Alt+L, Alt+R, Alt+S work; the dialog shows the picture size; Esc cancels. Both themes.
31. Choosing Video > Frame Generation > Auto or Always x2 for the first time opens a message box titled
    "Frame generation and VSync" once; press Enter to close it; it does not come back (if your
    yavcu.ini already has frame generation on, it appears the first time you turn VSync off instead).
32. Advanced status bar: press Alt+V, then A: the message "Advanced status bar on" shows and a second bar
    with eleven figures appears above the status bar; after 2 seconds To screen and Jitter have numbers.
    Compare To screen with Video > Frame Generation Off and Always x2 (earlier measurements gave a real
    frame 32 to 63 ms later on the screen with generation than without; see Known limits). Crop and
    VSync change in the bar when you change them. Alt+Enter hides both bars, leaving fullscreen brings them
    back. Alt+V, A again hides it; the choice is kept after a restart.
    With a screen reader: use its "read status bar" command (NVDA+End in NVDA). It should read the
    current message if there is one, then the eleven figures in the bar's order, then the six fields.
    This was not tried with a screen reader here: the checks only show that the status bar's accessible
    name holds the figures. Please report whether the figures are read, in what order, and whether
    anything is read twice or missing.
33. Frame generation delay and lip sync (plan 6), with the console on: Video > Frame Generation >
    Always x2, sound playing. Judge whether speech and picture fit; if not, Audio > Sync Offset...
    and say which value fits (the automatic part is now 20 ms at 60 Hz, it was 42). With the
    advanced status bar on, To screen should read about 38 to 55 ms with generation and about 17
    to 33 ms without, moving slowly; say if it stays higher. Say also whether you notice a short
    stutter now and then (an in-between frame left out).
34. Screenshots (asked for on 2026-11-15), with the picture shown: press F11, then F12, then F10, each once. The status
    bar shows "Screenshot saved: ..._raw.jpg", "Screenshot saved: ..._processed.jpg" and "Screenshots saved: ... and ...". Open the
    folder `screenshots` beside `yavcu.exe`: four files named with the date, the time and `raw` or `processed` (the F10 pair has
    the same date and time); the raw ones are the capture's full size, the processed ones the picture area's; open one of each.
    Press F11 twice within a second: the second file ends `_raw_2.jpg`. Switch Video > Crop on and take both with F10: the raw
    one is uncropped, the processed one cropped. Say what F10 does besides taking the two files: whether any menu is
    highlighted or opened (with a screen reader running, whether it says anything about the menu bar). Then File > Settings...
    (Alt+F, T): the dialog reads "Settings", the group "Screenshot keys", and the first field has the focus; Tab goes
    through each row's field and Change... button, then Reset to Defaults, OK, Cancel. Change... on the first row, press
    Tab, Enter and Space (nothing happens), then F6; OK; F6 now takes the raw screenshot and the status bar said "Key for
    Take Screenshot (Raw): F6". Open the dialog again, Change... and press Ctrl+D: the box says "Ctrl+D is already used by
    Capture Device." and stays; Esc closes it; Reset to Defaults, OK: F11 is the raw key again. Restart the program: the
    keys are kept. Try a screenshot in fullscreen (Alt+Enter, F12, Alt+Enter): the file is there; nothing is said, the
    status bar is hidden. Make the folder fail (make a file named `screenshots` beside `yavcu.exe`) and press F11: a box
    titled "Screenshot" says which file could not be saved and why; press Enter; press F11 again: the box comes again.
    With a screen reader, say whether the box and the Settings dialog read sensibly.

## Next plans, in order
Plan 4 was the first piece towards the video options of Lossless Scaling (the reference is
`<owner's notes>\Lossless_Scaling_3.2.2_Options_Reference.docx`).
0. The delay of frame generation: done in plan 6 (about 20 ms added with the console on, target 33;
   see Known limits). Left: the display rule is unconfirmed, so if "To screen" in the advanced
   status bar stays near 60 ms with generation, run a live check and read its `catch-up:` line and
   `.pace.csv` (the "end to the screen" figure of the `pace:` line shows the state: 33 ms good, 50
   ms the compositor's extra frame); the owner's step 33; the same on another monitor. What would lower it
   further: the real frame waits one refresh behind its in-between frame by design, and the
   compositor adds one refresh to every present of a window; a fullscreen mode the driver can flip
   directly (plan 3 below) would take that one off with and without generation. A faster generator
   setting (compare Lossless Scaling's flow scale and performance mode) would win at most the
   generator's 2 ms. Also: one unexplained self-test failure in the rebuild section during
   plan 3 (0 frames in 1.5 s after a rebuild, a stop of 7.8 s), not seen again in 39 runs.
0b. The next pieces towards the Lossless Scaling list: the scaling filter chain (Nearest, Integer and
   Sharp Bilinear first, then FSR and others), adaptive and target frame generation and multipliers
   above 2, HDR, the preferred GPU.
1. Filters windows for video and audio, third-party plugin loading (`%ProgramData%\obs-studio\plugins`
   and the legacy `obs-plugins\64bit` layout), the source saved in OBS's own format. Settle first:
   how the plugins that need the OBS main window are kept out (the safe list) without losing
   third-party ones.
2. Direct3D 12 and Direct3D 10 presenters, the Renderer menu, FRC on Direct3D 12. Settle first:
   probe a shared fence for the Direct3D 11 to 12 synchronisation (it would also remove FrameTap's
   on-time wait).
3. Driver-assisted fullscreen mode, Options dialog (fullscreen type; VSync is in the Video menu now), NVIDIA NvOFFRUC.
Also open for the next plan that touches the checks: a picture rule that tells the card's "No
Signal" screen from a console picture (for example recognising that picture, or asking the capture
plugin for the signal state; "two pictures some seconds apart must differ" would fail on a still
menu), and ending a live check when its window is closed.
