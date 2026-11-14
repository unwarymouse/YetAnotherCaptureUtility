# YAVCU handoff

State at the end of plan 1 (branch `plan-1-foundations-viewer`, 2026-11-14).

## What exists
- `yavcu.exe` in `dist\bin\64bit`: a live viewer for a capture card on the OBS engine
  (libobs 33.0.1 from `obs-studio/` at fe1ed79, loading only the core plugins `win-dshow`,
  `win-wasapi`, `obs-filters`, `obs-vst` and `nv-filters`), Direct3D 11 output, sound through OBS
  monitoring, File / View / Audio / Help menus, status bar, Capture Device dialog, screen reader
  announcements, settings in `%APPDATA%\YetAnotherVideoCaptureUtility` (`settings.json`, `yavcu.log`).
- Three check modes of `yavcu.exe`, each given a report file path: `--selftest`, `--ui-check`
  (test pattern) and `--live-check` (a real capture card; also the seconds to measure and,
  optionally, part of the device name). The two UI modes use a
  temporary settings folder (`%TEMP%\yavcu-check`, log `yavcu-check.log`) and stay muted.
- Spec: `docs/superpowers/specs/2026-11-14-yavcu-design.md`.
- Plan 1 (this state): `docs/superpowers/plans/2026-11-14-yavcu-plan-1-foundations-viewer.md`.
- Notes: `docs/notes/obs-build.md` (engine build, plugin rules), `docs/notes/frc-probe-results.md`
  (AMD frame rate conversion probe), `docs/notes/live-check.md` (the runs on the GC573).

## Build and run
- First time only, the OBS engine and the runtime tree (10 to 30 minutes, about 1 GB download):
  `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-obs.ps1`, then
  `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\make-dist.ps1`.
  `scripts\env.ps1` picks the Visual Studio 2026 installation with the C++ ATL component
  (Community on this machine); `scripts\fetch-amf.ps1` fetches the AMF headers for the FRC probe.
- `build.bat` runs `scripts\build.ps1`: configures and builds the app into `build\app` and runs the
  four ctest entries `unit`, `engine`, `selftest` and `ui`. The self-test and UI check write
  `build\app\selftest-report.txt` and `build\app\ui-check-report.txt`.
- `run.bat` starts the viewer (`dist\bin\64bit\yavcu.exe`); arguments are passed on.
- Live check on the card (OBS Studio must be closed):
  `dist\bin\64bit\yavcu.exe --live-check C:\full\path\live-30.txt 30 GC573`.

## Verified
All from the runs of 2026-11-14 (`build\app\*.txt`, `build\live-*.txt`, `docs/notes/*.md`).
- Build: `build.bat`, 4 of 4 ctest entries passed, no compiler warnings at /W4.
- Unit tests (`unit`): 42 tests, 0 failures.
- Engine check (`engine`): 22 checks passed on the test pattern (60 of 60 frames published and
  received in 2 s; the GC573 and the U3 listed; no folders created in the program folder).
- Self-test (`selftest`, `build\app\selftest-report.txt`): 13 checks passed; 90 of 90 frames
  presented in 3 s, 0 dropped, jitter 1.38 ms, delay 1.13 ms; output rebuild and stop during a
  resize work (longest stop 49 ms); monitor refresh rate 42 Hz.
- UI check (`ui`, `build\app\ui-check-report.txt`, test pattern): 67 checks passed; 118 presented
  and 1 dropped in 4 s; menus, status bar, announcements, restarts and device changes, Audio menu and Output
  Device submenu, Capture Device dialog (with the real devices listed).
- Live check, 30 s on the GC573 (`docs/notes/live-check.md`): PASS; 1920x1080 at 30 fps delivered;
  901 presented, 0 dropped, jitter 1.39 ms, mean delay 1.40 ms.
- Live check, 10 minutes on the GC573: PASS of the check's own thresholds; 17992 presented,
  8 dropped (0 by the output stage, 8 skipped by the frame tap), jitter 1.54 ms, mean delay 1.41 ms.
- Restart on the same device (1920x1080 at 30 and 1280x720 at 50, three times each way): every
  switch showed frames at the chosen size; each restart blocked the UI thread 91 to 95 ms.
- Enumeration while streaming: 131 to 139 ms per `captureOptions` call; frames kept flowing.
- Spec targets for frame generation Off: delay at most 25 ms met (1.41 ms) but measured on the
  42 Hz primary monitor, not the 60 Hz one; no dropped frames in 10 minutes missed (8).

## AMD frame rate conversion
From `docs/notes/frc-probe-results.md` (AMF runtime 1.5.2.0, RX 7900 XTX, synthetic 1920x1080 bar,
`FRC_x2_PRESENT`, profile high, fallback off):

| Case | Result |
|---|---|
| DX11 engine | PASS |
| DX12 engine | PASS |
| DX11 engine with the app's own device and textures | PASS |

How frames are returned:
- "Query only" (one `SubmitInput` per input, as AMD's sample does): submission n returns the
  in-between of inputs n-2 and n-1, then input n-1. That is one source frame (33.3 ms at 30 fps) of
  delay, and the output pts run one input ahead of the content.
- "Submit twice" (each input submitted twice, as AMD's `AMF_FRC_API.md` describes): the second
  submission of input n returns the in-between of n-1 and n, then input n: no source frame of delay.
  The first submission's two surfaces (input n-1 again) are discarded, and both useful surfaces carry
  pts n x 333333, so the caller sets the in-between frame's display time.
- At 48 px of motion per frame every in-between frame was a moved bar, not a blend. From 64 px on
  some pairs repeat or blend although fallback is off; the limit on real video is not determined.
- Cost per input with the app's own device, calls plus GPU wait (median): 1.82 ms query only,
  2.82 ms submit twice.

## Not done yet (later plans, in order)
1. Filters windows for video and audio, third-party plugin loading (`%ProgramData%\obs-studio\plugins`
   and the legacy `obs-plugins\64bit` layout), the source saved in OBS's own format.
2. Built-in frame generation on Direct3D 11 (AMF FRC), the pacer, audio delay, Sync Offset.
3. Direct3D 12 and Direct3D 10 presenters, the Renderer menu, FRC on Direct3D 12.
4. Driver-assisted fullscreen mode, Options dialog (VSync, fullscreen type), NVIDIA NvOFFRUC.

## For the owner to check
- [ ] The first run (`run.bat`) creates `%APPDATA%\YetAnotherVideoCaptureUtility\settings.json` and
      `yavcu.log`.
- [ ] Picture from the Switch looks right (colours, sharpness, no tearing).
- [ ] Sound is heard, in sync with the picture, and follows Audio > Output Device, Volume Up and
      Down, and Mute.
- [ ] Fullscreen (F11, double-click, Esc), zoom (Alt+1, Alt+2, Alt+3), always on top.
- [ ] Closing and reopening restores the window, the device, the volume and the mute state.
- [ ] The menus, the dialog and the status bar read correctly with the screen reader.
- [ ] NVDA speaks the announcements: "Starting the capture...", "Picture shown", "Capture signal
      lost", "Picture restored", "No picture from ...", the volume and mute texts, "Sound output:
      ...", and the device change after the Capture Device dialog.
- [ ] F10 (View > Announce Status) speaks the status line, in a window and in fullscreen, and does
      not open the menu bar instead.
- [ ] The Capture Device dialog with the real card: both devices listed, changing resolution and
      rate on the GC573, "Device default", Cancel changes nothing.

## Known limits
- Missed: the spec's "no dropped capture frames in a 10 minute run". The 10 minute run skipped 8 of
  18000 frames in the frame tap, each one a GPU copy on the engine's graphics thread that did not
  finish in time (log warnings at irregular times; never a full queue). The cause of the late
  copies is not determined; the owner may have been using the machine.
- Not measured: the delay target on the 60 Hz monitor. The live check window opened on the 42 Hz
  primary monitor (scale 1.75) and was left there.
- The delay figure is pickup to present call returning: it excludes the capture card's own delay
  and the wait of up to 8.3 ms for the engine's next tick, and it is a mean, not a maximum.
- Not exercised on the real card: sound (the checks stay muted and never switch the sound device),
  signal loss and recovery, fullscreen, zoom, always on top, the 60 Hz monitor, and the screen
  reader actually speaking (the checks record the announcements instead). The volume, mute and
  Output Device behaviour is proven on the test pattern only, which has no sound.
- Device-loss rebuild of the Direct3D 11 output is proven by the self-test's forced rebuild only.
- After a restart the status bar's capture field reads "no signal" for 0.2 to 0.9 s while frames
  already flow (the window's counter baseline waits at least 250 ms after the canvas size change).
- The Capture Device dialog's list query takes about 135 ms on the UI thread per selection change
  with the GC573.
- On the GC573, 1280x720 offers 50 fps but not 30 fps.
- AMD frame rate conversion: the motion limit and the frame quality on real video are not
  determined (measured on a synthetic bar only); which adapter AMF picked for its own devices is
  not determined.
- The plugin behaviour behind the allow-list (`win-capture` rewriting `C:\ProgramData\obs-studio-hook`,
  `rtmp-services` contacting obsproject.com) is documented from reading the OBS source; those
  plugins are never loaded. The hook folder was restored on 2026-11-14 (`docs/notes/obs-build.md`).
