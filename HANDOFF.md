# YAVCU handoff

State: plan 1 is merged into `master` (2026-11-14, program at c7d7f90, real-card runs recorded in
`docs/notes/live-check.md`). Plan 2a (settings in `yavcu.ini`, preferred display) is built on the
branch `plan-2a-ini-display`, not merged: its first-run check passed on 2026-11-14 with runs 1 to 5
and 2 screens connected (`build\plan2a\first-run-final2.txt`, 46 checks, 0 failed). Open: the
owner's steps 20 and 21, and the `engine` ctest entry, which fails (see "Build and run").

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
  - File / View / Audio / Help menus, a status bar of six fields, the Capture Device dialog;
  - screen reader announcements (UIA notifications) and View > Announce Status (F10);
  - a dark theme, on by default, for the whole program (main window, menus, status bar, message
    page, Capture Device dialog, message boxes, tooltips, title bars): Qt's Fusion style through a
    proxy style with the program's own dark and light palettes; the picture area and its bars stay
    black in both themes; applied before the first window appears;
  - Windows high contrast decides the colours when it is on: the program then uses the system's
    colours, leaves the title bar to Windows, disables View > Dark Mode (the saved setting is kept)
    and announces "Windows high contrast is on" / "off" on a change;
  - one instance at a time (a second start shows an "already running" box);
  - settings in `yavcu.ini` beside `yavcu.exe` (sections [capture], [audio], [view], [display]; a bad
    line takes its default and the log names it; an old
    `%APPDATA%\YetAnotherVideoCaptureUtility\settings.json` is read once when there is no
    `yavcu.ini`); `yavcu.log` (the previous one kept as `yavcu.previous.log`) stays in
    `%APPDATA%\YetAnotherVideoCaptureUtility`.
- Menus and shortcuts:
  - File: Capture Device (Ctrl+D), Exit (Ctrl+Q).
  - View: Fullscreen (F11, Alt+Enter; also double-click on the picture, Escape leaves), Always on
    Top, Zoom 50 % / 100 % / 200 % (Alt+1 / Alt+2 / Alt+3), Keep Aspect Ratio, Show Status Bar,
    Dark Mode (Ctrl+Shift+D), Announce Status (F10), Preferred Display (Automatic, Display 1,
    Display 2).
  - Audio: Output Device, Volume Up (Ctrl+Up), Volume Down (Ctrl+Down), Mute (Ctrl+M).
  - Help: About.
- Check modes of `yavcu.exe` (each writes a report; started through `scripts\run-check.ps1`):
  - `--selftest`: output stage on a synthetic source (frames, picture, recovery, stop).
  - `--ui-check`: the window on the test pattern (menus, status bar, announcements, restarts,
    dialog, audio, theme, high contrast, focus).
  - `--live-check`: the window on a real capture card (seconds to measure, part of the device
    name, optionally an fps).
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
  `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\make-dist.ps1`.
  `scripts\env.ps1` picks the Visual Studio 2026 installation with the C++ ATL component.
- `build.bat` runs `scripts\build.ps1`: configures and builds into `build\app`, then runs the four
  ctest entries (from a PowerShell prompt, `.\build.bat`). On the plan 2a branch (2026-11-14,
  `build\plan2a\build-final2.txt`): no compiler warnings at /W4, 3 of 4 entries pass:
  - `unit`: 100 tests, 0 failures;
  - `engine`: FAILS on "the log has no failed sound device change and no audio monitor warning or
    error" (`audio_monitor_init_wasapi: Failed to initialize: 8889000A`; a VB-Audio CABLE device is
    present). Not caused by plan 2a: it also failed on `master` before this work. Cause not yet
    investigated;
  - `selftest`: 36 checks passed, `build\app\selftest-report.txt` (15.98 s);
  - `ui`: 163 checks passed, `build\app\ui-check-report.txt` (81.02 s).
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
  [-Report path]` starts a check, waits for it (yavcu.exe is a GUI program and returns at once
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

## Spec targets (section 7, frame generation Off)
| Target | Measured | Verdict |
|---|---|---|
| Added delay, pickup to present, at most 25 ms on the 60 Hz monitor | 1.15 ms mean (10 minutes, 30 fps) on the 42 Hz primary monitor; 33.19 ms at 60 fps on the 42 Hz monitor | met at 30 fps on the 42 Hz monitor; not measured on the 60 Hz monitor |
| No dropped capture frames in a 10 minute run | 0 of 18000 lost (`live-600-final.txt`) | met |

The delay counter runs from the engine picking a frame up to the present call returning: it
excludes the card's own delay and the wait of up to 8.3 ms for the engine's next tick, includes a
present that waits for the monitor, and is a mean, not a maximum. The jitter target applies to
Built-in frame generation only (not built yet).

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
- Not measured: the delay target on the 60 Hz monitor; every card run's window opened on the 42 Hz
  primary monitor and was not moved.
- A 60 fps capture on a monitor slower than 60 Hz drops frames at the output by design (30 % on the
  42 Hz monitor); the output takes only the newest frame until the pacing work of the next plan.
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
  menu items expose no description); the reason is spoken only in the change announcement. The
  light theme's disabled rate list in the Capture Device dialog is 4.32 to 1 (disabled controls are
  exempt; printed only). The dark push button's focus outline on its body is 3.29 to 1 (passes 3 to
  1 narrowly). The active window's title bar after a theme switch is checked only by the owner's
  sight.
- Not exercised on the real card: sound (the checks stay muted and never switch the sound device),
  signal loss and recovery, fullscreen, zoom, always on top, the 60 Hz monitor, the theme switch,
  motion (the console's game was paused during the final runs), and the screen reader actually
  speaking (the checks record the announcements). `yavcu.exe` was never started without arguments
  (the owner's first start), and the Capture Device dialog's OK was never pressed on the card by a
  check (the restart path it uses was).
- Proven by reading only: the popup branch of the menu focus rule.
- AMD frame rate conversion: the motion limit and the frame quality on real video are not
  determined (synthetic bar only); which adapter AMF picked for its own devices is not determined.

## For the owner to check
In this order; each line names the keys. Have NVDA running.
1. First start: `run.bat`. It creates `yavcu.ini` beside `yavcu.exe` (the log, `yavcu.log`, stays in
   `%APPDATA%\YetAnotherVideoCaptureUtility`), chooses the first capture device (the GC573) at 1920x1080 and 30 fps, plays the
   card's sound at once at volume 100 (not muted), opens dark, about 864x559 (logical) near the
   top left of the primary monitor, and announces "Starting the capture...", then "Picture shown".
2. With the console off or asleep the picture is the card's own "No Signal" screen: a picture the
   card sends, shown like any picture; the status bar's "no signal" appears only when the card stops
   delivering frames.
3. NVDA speaks each announcement once; note any message spoken twice (a message takes the focus and
   is also announced).
4. F10 (Announce Status) in a window, then F11 and F10 again in fullscreen: six fields read, and
   the menu bar does not open.
5. F11, Escape; Alt+Enter, Alt+Enter; double-click the picture, Escape.
6. Alt+1, Alt+2, Alt+3: the window size follows and stays on the screen.
7. Ctrl+D on the real card: both devices listed, change resolution and rate on the GC573, "Device
   default", Cancel changes nothing, OK applies and announces the result.
8. Ctrl+Up, Ctrl+Down, Ctrl+M with real sound, and Audio > Output Device (Alt+A, O): the sound
   follows; a status message such as "Muted" or "Volume 95 %" shows in full at the left of the status
   bar for 2 seconds, then the capture field returns, and F10 still reads six fields.
9. Ctrl+Shift+D twice with the picture focused: one announcement each ("Dark mode off", "Dark mode
   on"), focus unchanged, Ctrl+M still works. Alt+V, arrow to Dark Mode, Enter. Open the View menu
   and press Ctrl+Shift+D while it is open. F11, then Ctrl+Shift+D. Ctrl+D, then Ctrl+Shift+D inside
   the dialog (expected to do nothing); Tab through the dialog and open a list with Alt+Down, in
   both themes. Alt+Tab away and back after a switch.
10. Needs sight or a magnifier: the active window's title bar after a theme switch, the Capture
    Device dialog's title bar, the menu highlight and the focus outline on OK, Cancel and the lists
    in the light theme.
11. Close in light mode and start again: light; switch back and close: dark next time.
12. Ctrl+Q; start again: window place, device, volume, mute and theme restored.
13. Move the window to the second monitor (Windows+Shift+Left): the picture stays sharp; close
    there and start again: it opens there.
14. Maximize, F11, F11: the window is maximized again.
15. F11, Ctrl+Q, start again: say whether it opens in a window at the place it had before
    fullscreen (not proven by any check).
16. Start again right after closing: no "already running" box. Start a second copy while one runs:
    the "already running" box after about 3 seconds.
17. Alt during "Starting the capture..." (start or Ctrl+D), wait for "Picture shown", Escape: say
    where the focus is.
18. Switch the console off and on (or unplug HDMI): "Capture signal lost" and "Picture restored"
    are announced; the card's own "No Signal" screen may be shown meanwhile.
19. If they can be produced: "No sound output device" (all output devices disabled) and "No capture
    device" (card disabled in Device Manager).
20. First start after this version: run.bat creates yavcu.ini beside yavcu.exe and carries the old
    settings over (device, volume, theme, window place); settings.json in %APPDATA% stays untouched.
    Alt+V, arrow to Preferred Display: Display 2, Enter ("Preferred display 2, used at the next
    start" is announced); close and start again: the window opens on the second monitor, at the
    place it had. Choose Display 1: it opens on the primary monitor as Windows and Qt report it (the
    checks saw RTK UHD at 42 Hz as primary; confirm which monitor is the primary and its refresh
    rate before relying on "Display 1 = 60 Hz"). Choose Automatic: it opens where it was closed. With one monitor connected, Display 2 opens on the primary.
21. A window saved maximized, with Display 2 chosen: say whether it opens maximized on Display 2
    (not proven by any check).

## Next plans, in order
1. Filters windows for video and audio, third-party plugin loading (`%ProgramData%\obs-studio\plugins`
   and the legacy `obs-plugins\64bit` layout), the source saved in OBS's own format. Settle first:
   how the plugins that need the OBS main window are kept out (the safe list) without losing
   third-party ones.
2. Built-in frame generation on Direct3D 11 (AMF FRC), the pacer, audio delay, Sync Offset. Settle
   first: the pacing of the output (it now takes only the newest frame, so a 60 fps capture on a
   slower monitor drops frames by design); the late GPU copies (one tick later) under GPU load from
   other programs; repeat the 48 px own-device timing on an idle machine with a few hundred inputs
   before setting a frame budget, and compare "query only" with "submit twice" by eye on real
   video; the delay target on the 60 Hz monitor.
3. Direct3D 12 and Direct3D 10 presenters, the Renderer menu, FRC on Direct3D 12. Settle first:
   probe a shared fence for the Direct3D 11 to 12 synchronisation (it would also remove FrameTap's
   on-time wait).
4. Driver-assisted fullscreen mode, Options dialog (VSync, fullscreen type), NVIDIA NvOFFRUC.
Also open for the next plan that touches the checks: a picture rule that tells the card's "No
Signal" screen from a console picture (for example recognising that picture, or asking the capture
plugin for the signal state; "two pictures some seconds apart must differ" would fail on a still
menu), and ending a live check when its window is closed.
