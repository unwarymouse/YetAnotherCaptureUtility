# Live checks on the GC573 (final runs, 2026-11-14)

The runs that are the evidence for plan 1 were made on 2026-11-14 on the final build c7d7f90 (dark
theme on by default), started through `scripts\run-check.ps1`. Every report and its companion
files (`.png`, `.log`, `.run1.*`, `.run2.*`, `.settings.json`) are kept in `build\final-runs\`
(ignored build output). Times are the reports' write times.

## Setup and machine state
- Device: "AVerMedia HD Capture GC573 1" (the engine also lists "AVerMedia U3 Video Capture").
  Source: a Nintendo Switch, on and showing a game (see "Pictures").
- Requested and delivered at 30 fps: 1920x1080, interval 333333 (the first-start choice);
  status field "1080p 30", "Out 30 fps"; 18000 frames handed off in 600 s. At 60 fps (`-Fps 60`):
  interval 166666, status "1080p 60"; 3599 handed off in 60 s, so the card delivered 60 fps.
- Monitors: `\\.\DISPLAY1` 1680x1260, 42 Hz, primary ("RTK UHD (primary)" in the reports, scale
  1.75, 960x720 in Qt's scaled units); `\\.\DISPLAY2` 1920x1080, 59 Hz. Every window of every run
  opened on the primary 42 Hz monitor and was not moved; the 60 Hz monitor was not measured.
- GPUs: AMD Radeon RX 7900 XTX (driver 32.0.31019.2002, used by libobs) and AMD Radeon(TM)
  Graphics. GPU load before the runs (`build\final-runs\gpu-before-final.txt`): 3D engines 0.5 %,
  top processes csrss 0.3 %, dwm 0.2 %. During the 10 minute run (`gpu-load-final.txt`, one
  sample a minute): 3D engines 5.4 to 6.4 %, of which yavcu 5.3 to 6.3 %, dwm 1.1 to 1.5 %, except
  one sample at 15:14:51 with 11.8 % (uzdoom 4.9 % running beside it).
- OBS Studio was not running. `%APPDATA%\YetAnotherVideoCaptureUtility` did not exist before or
  after the runs. `C:\ProgramData\obs-studio-hook` and `C:\ProgramData\obs-studio\shader-cache`
  were identical before and after (`folders-before-final.txt`, `folders-after-final.txt`).
- Build: `scripts\build.ps1` on c7d7f90: no compiler warnings, ctest 4 of 4 (unit 87 tests 0.08 s,
  engine 10.21 s, selftest 16.25 s, ui 78.71 s), `build-output-final.txt`.

## What the delay figure measures
The delay counter runs from the engine picking a frame up to the present call returning. It
excludes the capture card's own delay and the wait of up to 8.3 ms for the engine's next tick (120
fps), because the capture plugin's timestamps are not on a system clock. It includes a present
call that waits for the monitor: at 60 fps on the 42 Hz monitor the present waits for a free
vertical blank, which is why the 60 fps figure is 33 ms. It is a mean over the last 256 frames when
the report was taken, not a maximum, and not a glass-to-glass figure.

## The runs

| Run (report) | Time | Exit, RESULT | First picture | Loss line | Jitter | Delay |
|---|---|---|---|---|---|---|
| First-run check (`first-run-final.txt`) | 15:11:14 | 0, PASS | 0.24 s / 0.22 s | run 1: 237 handed off, 237 presented, 0 dropped by the output, 0 skipped, 0 late, 0 upstream gaps; run 2: 238, 238, 0, 0, 0, 0 | not reported | not reported |
| Live 600 s at 30 fps (`live-600-final.txt`) | 15:21:48 | 0, PASS | 0.23 s | 18000 handed off, 18000 presented, 0 dropped by the output, 0 skipped, 17 late, 0 upstream gaps | 0.20 ms | 1.15 ms |
| Live 60 s at 60 fps (`live-60fps-final.txt`) | 15:23:25 | 1, FAIL | 0.27 s | 3599 handed off, 2518 presented, 1081 dropped by the output, 0 skipped, 0 late, 0 upstream gaps | 0.20 ms | 33.19 ms |
| Live 30 s at 30 fps (`live-30-final.txt`) | 15:24:14 | 0, PASS | 0.21 s | 900 handed off, 900 presented, 0 dropped by the output, 0 skipped, 1 late, 0 upstream gaps | 1.47 ms | 1.30 ms |

"Late" frames are not lost: their GPU copy missed the on-time wait (5 ms) and they were published
on a later engine tick.

10 minute run, spec verdict line: `spec target (no lost frames in 10 minutes): met`.

60 fps run: it failed two of its own lines, both expected on a 42 Hz monitor: "the mean delay from
pickup to present is at most 25 ms" (33.19 ms) and "frames kept flowing during the enumerations (at
least 80 % of the expected count)" (15 presented, 22 expected: the expected count is taken at the
capture rate, while a 42 Hz monitor can show about 16 frames in those 377 ms). The report itself
says `the monitor (42 Hz) cannot show every frame of a 60 fps capture: output drops are expected and
not judged`. The card delivered 60 fps and nothing was lost before the output (0 skipped, 0 late,
0 upstream gaps); the output took the newest frame at each vertical blank and dropped the rest
(1081 of 3599, 30 %).

### First-run check (`first-run-final.txt`), every line of both runs in summary
- An empty temporary data folder was used (`%TEMP%\Yet Another Video Capture Utility-WOulSV`).
- Run 1 (first start): settings file did not exist (Missing); the first-start choice ran and the
  default size was used: window frame 864x559 at (48,80), inside the available 960x720; device
  "AVerMedia HD Capture GC573 1", 1920x1080, interval 333333; the window was moved and resized to
  804x499 at (88,120) and closed; 237 frames presented, 237 of 235 expected; settings.json then
  loaded as Loaded with that device, resolution and rate and volume 90 (two Volume Down steps from
  100); yavcu.log 6787 bytes. Presented picture 1512x851 equal to the picture widget; saved as
  `first-run-final.txt.run1.png`.
- Run 2 (restore): Loaded; no first-start choice ran; the saved geometry was applied (frame
  804x499 at (88,120), not the default); device, resolution and rate equal the saved ones; volume
  the saved 90 and mute the saved one (muted: the check mutes); 238 frames presented, 238 of 236
  expected; yavcu.previous.log kept and equal to run 1's log. Presented picture 1407x746 equal to
  the picture widget, picture area 1326x746 at (40,0); saved as `first-run-final.txt.run2.png`.
- `windows of the check that took the keyboard focus: none`. RESULT: PASS.

### Restart and enumeration lines (live runs)

| Run | Restart blocked the UI thread | Picture at the chosen size after | Capture field after | Enumeration per call |
|---|---|---|---|---|
| 600 s, 30 fps (1920x1080 at 30 <-> 1280x720 at 50) | 100 to 106 ms | 150 to 202 ms | 610 to 758 ms | 36.3 to 44.1 ms (10 calls in 394.2 ms; 12 presented, 11 expected) |
| 60 s, 60 fps (1920x1080 at 60 <-> 1280x720 at 60) | 96 to 110 ms | 150 to 252 ms | 606 to 662 ms | 35.6 to 40.6 ms (10 calls in 377.1 ms; 15 presented, 22 expected) |
| 30 s, 30 fps | 100 to 105 ms | 150 to 202 ms | 605 to 660 ms | 39.6 to 47.6 ms (10 calls in 440.5 ms; 13 presented, 13 expected) |

Every restart showed frames at the chosen size and the capture field showed the chosen mode
within 5 seconds; none ended in "No picture". The UI thread is blocked about 100 ms per restart,
including the wait for libobs to destroy the old source. The capture field lags the picture by
about 0.4 to 0.6 s (it reads "starting" meanwhile). On the GC573, 1280x720 offers 50 fps but not
30 fps. Task 11 measured 131 to 139 ms per enumeration call; the final runs measured 29 to 48 ms
(why it is faster now is not determined).

### Frame tap (from the kept logs)

| Run | Totals line (main source) | Late lines |
|---|---|---|
| First-run run 1 / run 2 | 237 taken, 237 published on time, 0 late, 0 skipped, 0 cancelled; longest on-time wait 2.42 ms; 236 under 1 ms, 0 1-2 ms, 1 2-3 ms / 238 taken, 238 on time; longest 1.66 ms; 236 under 1 ms, 2 1-2 ms | none |
| 600 s (`live-600-final.txt.log`, 15:21:43) | 18099 taken, 18082 published on time, 16 late by one tick, 1 late by more, 0 skipped, 0 cancelled; longest on-time wait 4.86 ms; on-time waits 18019 under 1 ms, 34 1-2 ms, 11 2-3 ms, 10 3-4 ms, 8 4-5 ms | 7 lines at 15:12:01, 15:13:59, 15:16:26, 15:16:27 (7 frames), 15:18:27 (4), 15:19:21, 15:19:30; most late 7.9 to 16.1 ms |
| 60 s at 60 fps (15:23:20) | 3801 taken, 3801 on time, 0 late, 0 skipped, 0 cancelled; longest on-time wait 3.40 ms; 3774 under 1 ms, 24 1-2 ms, 2 2-3 ms, 1 3-4 ms | none |
| 30 s (15:24:09) | 1002 taken, 999 published on time, 3 late by one tick, 0 late by more, 0 skipped, 0 cancelled; longest on-time wait 2.97 ms; 993 under 1 ms, 3 1-2 ms, 3 2-3 ms (the report counts 1 late inside its 30 s) | 15:23:37 (9.8 ms), 15:24:04 (14.6 ms), 15:24:08 (7.7 ms) |

The totals line counts every frame of the source's life, including the steps after the measuring
period. No libobs lagged-frames line appeared in any kept log.

## Spec section 7 targets for frame generation Off

| Target | Measured | Verdict |
|---|---|---|
| Added delay from pickup to present at most 25 ms on the 60 Hz monitor | 1.15 ms mean (600 s, 30 fps), 1.30 ms (30 s), on the 42 Hz primary monitor; 33.19 ms at 60 fps on the 42 Hz monitor, where the present waits for the slower monitor. 60 Hz monitor (display 1), GC573 1080p60, 30 s, 2026-12-07: 30.7 ms before "pace first" (the output took the frame, then waited a whole refresh for the swap chain), 12.2 ms after it (no wait before the present; pickup to screen 63.6 ms to 44.9 ms; the rest to the screen, 33 ms, is the compositor's two refreshes). That composition came from CareUEyes, a screen-wide eye-care filter that was running: with it closed, PresentMon shows "Hardware Composed: Independent Flip" and present to screen is 16.3 ms in a window and in fullscreen (pickup to screen 27.4 ms and 25.4 ms); plan 18's fullscreen probe now finds every borderless setup on the overlay plane, while exclusive fullscreen stays composed (33 ms) | met at 30 fps on the 42 Hz monitor and at 60 fps on the 60 Hz monitor |
| No dropped capture frames in a 10 minute run | 0 lost of 18000 (0 dropped by the output, 0 skipped, 0 upstream gaps; 17 published one tick late) | met (`live-600-final.txt`) |

Jitter (0.20 ms over 600 s) has a target only for Built-in frame generation (at most 2 ms); there
is none for Off.

## Pictures (each saved PNG looked at)
- `first-run-final.txt.run1.png` (1512x851): the console's picture, a game's dark pause menu (the
  game's own dimmed menu screen); sharp at the stated size, colours plausible, no stretching, no
  bars needed (the picture fills the widget).
- `first-run-final.txt.run2.png` (1407x746): the same menu, with black bars of about 40 pixels at
  the left and right, as expected for a 16:9 picture in a wider widget; sharp, correct proportions.
- `live-600-final.txt.png`, `live-60fps-final.txt.png`, `live-30-final.txt.png` (1512x851): the same
  paused menu (the selection frame's corners differ between them, so the picture was live); sharp,
  correct proportions.
What cannot be judged from these: motion smoothness, tearing and colour accuracy against the
console's own screen; the menu was nearly still during these runs.

## Earlier runs, kept for the record (not the evidence)
- On 7aebd6b (before the dark theme), 2026-11-14 13:25 to 13:27: first-run check PASS
  (`first-run.txt`, 241 and 239 frames, 0 lost) and live 30 s PASS on the second try (`live-30.txt`:
  900 handed off, 900 presented, 0 dropped, 0 skipped, 0 late, 0 upstream gaps, jitter 0.38 ms, delay
  1.24 ms); the first try (`live-30-a.txt`) failed only because a check window took the keyboard
  focus while the owner was using the machine. Their pictures show a game title menu, sharp.
- Two 10 minute runs on 7aebd6b were interrupted by the owner and are not evidence:
  `live-600-closed-by-owner.*` (the owner switched to 60 fps at 13:30:00 and closed the window
  about 13:31:05) and `live-600-rate-changed-by-owner.*` (the owner used the Capture Device dialog:
  60 fps from 13:46:02 to 13:46:32; its "missed: 540 lost" verdict is 538 output drops of that 30 s
  at 60 fps on the 42 Hz monitor plus 2 upstream gaps of undetermined origin). Its 7.5 minutes at
  30 fps before the change (13:38:29 to 13:46:02) showed 13,571 frames, 0 skipped, 0 dropped and
  203 late (published 7.4 to 7.9 ms later), while the owner was playing and using the PC: late
  copies become frequent under GPU load from other programs.
- A live check whose window is closed does not end: in `live-600-closed-by-owner` it kept running
  without a window, ran its later steps, ended by itself within the time limit with exit 1, and
  reported failures that follow from the missing window.
- `build\final-runs\no-signal-attempt\first-run.txt` (10:21): the first-run check PASSED while the
  console was off; both pictures show the GC573's own "No Signal" screen. The checks' "not blank"
  rule (not one colour) accepts that screen.

## History
Before the final wave the live runs (Task 11, 2026-11-14 06:12 to 06:25: 30 s with 901 presented,
10 minutes with 17,992 presented and 8 skipped) were made without looking at the picture, and the
same check passes on the card's "No Signal" screen, so they very probably captured that screen:
their frame counts and delay describe the pipeline, not a console picture. The final runs above
replace them as the evidence.

That first 10 minute run lost 8 of 18,000 frames because the frame tap discarded a frame whose GPU
copy was not finished by its deadline, and the picture was drawn into a 280x158 back buffer and
stretched to the window, until a check that read the presented picture found it. Both were fixed in
the final wave: a late copy is now published on a later engine tick (17 such frames in the final 10
minute run, none lost), and the back buffer is sized from the picture's native window (the
presented picture equals the widget's size in every final run).

## Not exercised by these runs
- Sound: the checks stay muted and do not switch the sound device.
- The 60 Hz monitor, fullscreen, zoom, always on top, the theme switch on the card, and a screen
  reader speaking (the checks record the announcements instead of passing them to the platform).
- Signal loss and recovery on the real card; motion (the game was paused).
