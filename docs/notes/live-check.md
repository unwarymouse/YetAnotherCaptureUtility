# Live check on the GC573 (Task 11, 2026-11-14)

## Setup
- Device: "AVerMedia HD Capture GC573 1" (the engine also lists "AVerMedia U3 Video Capture").
  Source: a Nintendo Switch, which sends 1080p at 60 Hz.
- Requested: 1920x1080, interval 333333 (30 fps), video format "any", the first-start choice
  (`PickDefaultResolution` / `PickDefaultInterval`).
- Delivered: 1920x1080 (the engine's source size; status field "1080p 30"). The rate was 30 fps:
  900 frames presented in 30 s, 17992 in 600 s, and the status bar read "Out 30 fps". So the card
  delivered the requested mode, converting the Switch's 60 Hz signal to 30 fps itself.
- Command: `dist\bin\64bit\yavcu.exe --live-check build\live-30.txt 30 GC573` (and
  `build\live-600.txt 600` for the long run), with full paths, started with `Start-Process`. OBS Studio was not running before either run. The check stayed muted, used
  `%TEMP%\yavcu-check` for its settings and log, and did not change the volume or the sound device.
- Monitor: the window opened where Windows placed it and was not moved. The report's line for both
  runs: `window on monitor: RTK UHD (primary), 960x720 at (0,0), refresh rate 42.00 Hz, scale 1.75`.
  That is the primary monitor at 42 Hz with display scaling (the 960x720 is in Qt's scaled units).
  The 60 Hz monitor ("DP", 59 Hz in the OBS adapter list) was not used.
- Build: `build.bat` before the runs, 4 of 4 ctest entries passed, no compiler warnings.

## What the delay figure measures
The delay counter runs from the engine picking a frame up to the present call returning. It
therefore excludes the capture card's own delay and the wait of up to 8.3 ms for the engine's next
tick (120 fps), because the capture plugin's timestamps are not on a system clock. It is not a
glass-to-glass figure.

## Results

| Run | Presented | Dropped (output stage + frame tap) | Jitter | Mean delay | Result |
|---|---|---|---|---|---|
| 30 s (`build\live-30.txt`, 06:14:29) | 901 | 0 (0 + 0) | 1.39 ms | 1.40 ms | PASS, exit 0 |
| 600 s (`build\live-600.txt`, 06:15:24 to 06:25:39) | 17992 | 8 (0 + 8) | 1.54 ms | 1.41 ms | PASS, exit 0 |

An earlier 30 s run (06:12, before the restart check also waited for the capture field and before
the monitor line was added) gave 900 presented, 0 dropped, jitter 1.80 ms, delay 1.48 ms, PASS.

The 8 frames of the 10 minute run were skipped by the frame tap, not dropped by the output stage.
The check log (`%TEMP%\yavcu-check\yavcu-check.log`) has nine warnings of the form
`YAVCU frame tap: 1 frame(s) not published since the last warning: 0 because the queue was full,
1 because the GPU copy did not finish in time`, at 06:15:40, 06:19:11, 06:21:11, 06:22:32, 06:23:40,
06:23:59, 06:24:44, 06:24:54 and 06:25:29. The first eight fall in the measuring period (06:15:27 to
06:25:27); the last came after it. So each skip was a single frame whose GPU copy on the engine's
graphics thread missed its deadline, spread over the run. The owner may have been using the machine
during the run; whether other GPU work caused the late copies is not determined.

## The three checks added in Task 11 (lines of the 10 minute run; the 30 s run is alike)

Restart on the same device, through the Capture Device dialog's path (settings changed, then the
window's restart). The card lists 1280x720 with 50 fps but not 30 fps enabled, so the check
switched to 1280x720 at 50 fps (the enabled rate closest to 30) and back to 1920x1080 at 30:

```
restart check: switching between 1920x1080 and 1280x720 at 50 fps
restart 1: to 1280x720 blocked 95 ms, picture at the chosen size after 302 ms, capture field after 959 ms, size 1280x720, capture field "AVerMedia HD Capture GC573 1, 720p 50"; back to 1920x1080 blocked 93 ms, picture at the chosen size after 455 ms, capture field after 656 ms, size 1920x1080, capture field "AVerMedia HD Capture GC573 1, 1080p 30"
restart 2: to 1280x720 blocked 93 ms, picture at the chosen size after 252 ms, capture field after 1061 ms, size 1280x720, capture field "AVerMedia HD Capture GC573 1, 720p 50"; back to 1920x1080 blocked 94 ms, picture at the chosen size after 252 ms, capture field after 1162 ms, size 1920x1080, capture field "AVerMedia HD Capture GC573 1, 1080p 30"
restart 3: to 1280x720 blocked 94 ms, picture at the chosen size after 252 ms, capture field after 1161 ms, size 1280x720, capture field "AVerMedia HD Capture GC573 1, 720p 50"; back to 1920x1080 blocked 94 ms, picture at the chosen size after 455 ms, capture field after 618 ms, size 1920x1080, capture field "AVerMedia HD Capture GC573 1, 1080p 30"
```

All three passed. Each restart blocked the UI thread for 93 to 95 ms (in the 30 s run, 91 to 95 ms),
a time that includes the wait for libobs to destroy the old source (not measured separately). No switch ended in "No picture".

- "blocked": how long the restart call took on the UI thread.
- "picture at the chosen size": when the engine first reported the chosen size; the check then
  also waits for 10 more presented frames.
- "capture field": when the window's status field showed the chosen mode. It lags the picture by
  0.2 to 0.9 s, because the window takes its counters' baseline at a poll (every 250 ms) at least
  250 ms after the canvas size change, and until then the field reads "no signal". The first version
  of the check read the field 300 ms after the frames and caught it reading "no signal" in rounds 2
  and 3 (`build\live-30-first.txt`). That is the status field only; frames were flowing.

Enumeration while streaming (`Engine::captureOptions` for the current device and resolution, ten
times on the UI thread):

```
enumeration while streaming: 10 calls in 1347.6 ms, 131.7 ms to 138.7 ms per call; 41 presented, 40 expected
```

The 30 s run: 10 calls in 1347.7 ms, 131.2 ms to 139.1 ms per call; 40 presented, 40 expected.
Frames kept flowing during the calls, so presenting did not wait for the blocked UI thread. Each call
holds the UI thread for about 135 ms; the Capture Device dialog makes one call per selection change.

Counting: `dropped in the 600 seconds: 0 by the output stage, 8 skipped by the frame tap`
(30 s run: 0 and 0). The "at most 0.5 %" check counts both.

## Spec section 7 targets for frame generation Off

| Target | Measured | Verdict |
|---|---|---|
| Added delay from pickup to present at most 25 ms on the 60 Hz monitor | 1.41 ms mean (600 s), 1.40 ms (30 s), on the 42 Hz primary monitor | met on the 42 Hz monitor; not measured on the 60 Hz monitor |
| No dropped capture frames in a 10 minute run | 8 skipped by the frame tap (GPU copy late), 0 dropped by the output stage, of 18000 | missed |

Jitter (1.54 ms over 600 s) has a target only for Built-in frame generation (at most 2 ms); there is
none for Off. The delay figure is a mean over the last 256 frames when the report was taken, not a
maximum.

The live check's own thresholds (at least 90 % of the expected frames, at most 0.5 % dropped, mean
delay at most 25 ms) passed in both runs; they are looser than the spec's "no dropped frames".

## Not exercised by these runs
- Sound: the check stays muted and does not switch the sound device.
- The 60 Hz monitor, fullscreen, zoom, always on top, and the screen reader speaking the
  announcements (the check records them instead of passing them to the platform).
- Signal loss and recovery on the real card (the console stayed on).
