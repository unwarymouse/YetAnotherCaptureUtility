# YAVCU handoff

State: `master` holds plans 1 to 16, 18, 19 and 21 (plan 1 was merged on 2026-11-14, program at c7d7f90, real-card runs recorded
in `docs/notes/live-check.md`; plans 2a, 2b, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 19 and 21 are merged too, and their branches are gone; plan 7
was merged on 2026-11-15 at 2c607b6, plan 8 on 2026-11-16 at d69076b, plan 9 on 2026-11-16 at 5a3cf75, plan 10 on
2026-11-17 at 133c97e, plan 11 on 2026-11-18 at 4007cef, plan 12 on 2026-11-19 at a967c64, plan 13 on 2026-11-19 at 785d56a
plan 14 (third-party OBS plugin loading; see the paragraph "Plan 14 (plugins)" below) on 2026-11-20 at 053086d and plan 15 (the
Video and Audio filter windows; see the paragraph "Plan 15 (filter windows)" below) on 2026-11-20 at 3e744de, and plan 16 (the
Direct3D 12 renderer; see the paragraph "Plan 16 (Direct3D 12 renderer)" below) on 2026-11-21 at 41a2d7c, all by the owner's
choice, as fast-forwards). The build figures of plans 14, 15 and 16 further down are their branches'; `master` at each merge is the
same commit. Plan 16's live runs and the owner's step 57 are not done yet. Plan 18 (Driver frame generation) was merged on
2026-11-21 at 287d8eb (fast-forward; plan 17 was dropped); its live runs and the owner's step 58 are not done. Plan 19 (the Direct3D
10 renderer; see the paragraph "Plan 19 (Direct3D 10 renderer)" below) was merged on 2026-11-21 at cb8f1b7 (fast-forward); its
live runs and the owner's step 59 are not done. Plan 21 (window and display capture; see the paragraph "Plan 21 (window and display
capture)" below) was merged on 2026-11-22 at af357fc (fast-forward); its live runs and the owner's step 61 are not done.
Plan 22 (game capture; see the paragraph "Plan 22 (game capture)" below) was merged on 2026-11-26 at cb40e25 (fast-forward;
spec `docs/superpowers/specs/2026-11-22-game-capture-design.md`, plan `docs/superpowers/plans/2026-11-22-yavcu-plan-22-game-capture.md`);
its live runs and the owner's step 62 are not done.
Plan 20 (the generator's Flow Scale and Performance Mode; see the paragraph "Plan 20 (generator quality)" below) was merged into
`master` on 2026-11-26 at f396788 (fast-forward; built on `plan-20-generator-quality` from 227132a; spec
`docs/superpowers/specs/2026-11-22-generator-quality-settings-design.md`, approved by the owner on 2026-11-26); its live runs and the
owner's step 60 are not done. Plan 23 (the preferred GPU; see the paragraph "Plan 23 (preferred GPU)" below) was merged into
`master` on 2026-11-26 at dd3bbd7 (fast-forward; built on `plan-23-preferred-gpu` from c9dae36); its live runs and the owner's step 63 are not done. With it the
Lossless Scaling list the owner chose is done apart from HDR (skipped: the owner's e-ink displays cannot show it) and what is impossible.
Plan 24 (ReShade effects as a video filter; see the paragraph "Plan 24 (ReShade effects)" below) was built on the branch
`plan-24-reshade-filter` (from `master` at 58e8921) and merged into `master` on 2026-11-27; its live runs are not done, and the owner's
step 64 is done: the owner reported on 2026-11-27 that the ReShade shaders work, and put a copy of the shaders at
`dist\bin\64bit\shaders` (git-ignored; the repository's `.gitignore` also ignores a `/shaders/` folder at its root, ecf617f, so
third-party shaders are never committed).
Plan 25 (profiles; see the paragraph "Plan 25 (profiles)" below) was built on the branch `plan-25-profiles` (from `master`
at c073da0) and merged into `master` on 2026-11-27; its owner step 65 is done (the owner
reported on 2026-11-27 that profiles seem good).
Plan 27 (recording; see the paragraph "Plan 27 (recording)" below) was built on the branch `plan-27-recording` (from `master` at
09170c1) and is not merged; its live runs and the owner's step 68 are not done.
A bug sweep (2026-11-28; four read-only reviews of `src/`, reports in the git-ignored `.superpowers/sweep/`) was fixed on the
branch `bug-sweep` and merged into `master` at 78d41fb by the owner's choice (99efd90 and 78d41fb):
- plugin names in `[plugins] off` and `crashed` are encoded as the filter names are (a comma in a folder name made a crashed
  plugin load again every other start);
- a capture or sound source whose type is not loaded gives null instead of libobs's empty placeholder (Game with the plugin
  missing waited forever instead of showing the plugin's error);
- the frame tap sends the next window or display frame uncompared after a pending frame was lost, when later frames had compared
  with it (a changed picture was held back up to the 400 ms keep-alive);
- a new frame size's history and generators are built after the capture's ring lock is released (`IPresenter::finishRingOpen`);
- Adaptive does not hand out the slot of the real frame still shown (one more history slot);
- the shader cache's write probe is named per process;
- the poll queues every waiting notice again (the profile and GPU notices were left out);
- `[reshade] last_folder` is taken again before each save;
- a ReShade effect whose file is missing says `Could not compile: <effect> was not found in the Shaders folder`.
The final `.\build.bat`: 8 of 9 test suites passed, `engine` failed only on its known audio monitor line (8889000A). Not fixed:
leading and trailing spaces of free-text settings (window titles, plugin names) are trimmed when saved; `capture.display` is
1 to 9 by design. Fixes 3 to 5 have not been seen in a live run.
A second bug sweep (2026-12-01; four read-only reviews, reports in `.superpowers/sweep2/`) was fixed on the branch
`bug-sweep-2` (from `master` at dabc102) and fast-forward merged into `master` on 2026-12-02 by the owner's choice:
- a profile name with a no-break or ideographic space at either end is refused (the folder kept it, `[profiles] current` was
  saved trimmed, so the profile was lost at the next start);
- the check modes read their report and test plugin paths in the system code page (a non-ASCII path was mangled);
- the foreground guard names a window with `InternalGetWindowText` (`GetWindowTextW` on the program's own window could hang
  the check at its end);
- Adaptive: no frame-latency signal for 100 ms from the wait's start counts as the signal (Direct3D 10's keyed mutex timeout
  presented nothing and froze the picture until a rebuild); Adaptive does not wait on the pace while the output waits to be
  built again (the output thread spun);
- the GPU fallback's second engine start appends to `yavcu.log` (it moved the failed try's log over `yavcu.previous.log`);
- a ReShade effect whose file is missing is looked for again about once a second (it stayed "not found" until the effect was
  chosen again);
- `[reshade] last_folder` is cleared when the last folder is the program's own shaders folder (an older folder stayed saved),
  and a profile load takes it first.
Dropped: the review's filter name clash (libobs makes every filter private itself, obs-source.c). A first try that counted any
timed-out pace wait as the signal broke the Adaptive self-tests (a 1 ms wait while a repeat comparison is pending); found by
building with master's output_stage.cpp, fixed. The final `.\build.bat` (`build\sweep2-build3.log`): 8 of 9 suites passed,
`engine` failed only on its known audio monitor line. One earlier run of `engine` crashed once in libobs
(`obs_source_video_render`, an access violation in obs.dll+0x6ff12, a freed source rendered) and did not crash in six runs
after; the cause is not known and nothing in this sweep is known to touch it.
A third bug sweep (2026-12-02; three read-only Opus reviews of output, engine and core/app, and a spot check of ui and
reshade; reports in `.superpowers/sweep3/`) was fixed on the branch `bug-sweep-3` and fast-forward merged into `master` on
2026-12-02 by the owner's choice:
- a filter taken out of a chain is released only after the frame libobs is drawing ends (`obs_enter_graphics` and
  `obs_leave_graphics` between the removal and `obs_source_release`; `clear` waits once for all): `obs_source_release` frees the
  filter's control block at once while the graphics thread may still reach it through a raw `filter_target`. This is the likely
  cause of sweep 2's one engine crash (`obs_source_video_render`), not proven;
- the ReShade filter and the timing filter do not call `obs_source_skip_video_filter` without a parent (libobs reads it unchecked,
  and a removal clears it outside any lock);
- a filter or plugin name's first and last character are percent-encoded when a space or not ASCII (`[filters] crashed` and
  `[plugins]` lost a trailing no-break or ideographic space to the settings file's trim, so a crashed filter was held back only
  every other start);
- Adaptive takes 100 ms without a frame-latency signal as the signal only when the last present queued nothing (sweep 2's rule
  also fired after a GPU stall and left the semaphore one signal ahead for good);
- a panel whose composition rate is within 1 Hz of the display settings' whole number takes the composition's exact period
  (a 59.94 Hz mode read as 59 made Adaptive repeat a picture about once a second).
Not fixed: Off and x2 present after a `waitForPace(100)` timeout as before (the same one-signal-ahead case after a long GPU
stall; by design so far). Final `.\build.bat` (`build\sweep3-build.log`): 8 of 9 suites passed, `engine` failed only on its
known audio monitor line. Not seen in a live run: all of this sweep.
A fourth bug sweep (2026-12-02; three read-only Opus reviews of output, engine and ReShade, and ui, and a review of core and the
app's start, restart and crash markers, which found nothing new; reports in `.superpowers/sweep4/`) was fixed on the branch
`bug-sweep-4` and fast-forward merged into `master` on 2026-12-02 by the owner's choice:
- a lost capture signal is noticed with Adaptive, x3 and x4 (`StatsSnapshot::last_frame_ns`: the last real present or Adaptive
  picture; `OutputFlow::presentedRecently` read the last present, which Adaptive makes at every refresh, so "Capture signal
  lost", "no signal" and the preview's "No picture" never came);
- Adaptive presents only every 50 ms while its last present found the window occluded (`IPresenter::occluded`,
  DXGI_STATUS_OCCLUDED: a minimized window or a locked PC made it present and make frames as fast as the thread ran);
- the output's monitor rate is the exact one of the window's display path (`MonitorExactRefreshHz`, QueryDisplayConfig; the
  UI's MonitorRefreshHz is unchanged), so a 59.94 Hz panel that is not the composition's is not taken as 59;
- the ReShade compile stops between entry points and textures when it is no longer wanted (Destroy joined a whole compile, so a
  source change or exit could wait seconds); the missing effect file is looked for again on the compile worker, not on the
  graphics thread; a Technique change while the filter is not drawn sets the Status; a technique whose runtime could not be made
  keeps the Technique list (no setting rows, as before);
- `WindowTitle` uses `InternalGetWindowText` (the graphics thread logged a refused window's title with a message to the UI thread,
  which may be waiting for it in a canvas change); the checks' `settingsJson` reads a copy (`obs_data_get_json` is not safe
  against the ReShade update's call on the same settings);
- the main window's close hides the preview and leaves its deletion to `~MainWindow` (at a session end Qt closes the windows
  from inside an open dialog's loop, and deleting the preview deleted its dialog in that loop); a cancelled logoff
  (WM_ENDSESSION with FALSE) ends `session_ending_` instead of a 10 s timer; the one-time notices and the screenshot failure
  belong to the program's active window, so the focus goes back to the preview or a Filters window after OK; unticking View >
  Show Status Bar takes the focus off the volume control first.
Not changed, the owner's call: a saved sound output device that is missing at the start is saved as Default (plan 1's rule,
checked by the ui check; an unplugged USB headset loses its choice, and `[audio] monitor_id` is a profile key). Notes only: the
release barrier is skipped for a filter F7 had already detached; Adaptive notices a removed device only through a failed
present. Final `.\build.bat` (`build\sweep4-build.log`): 8 of 9 suites passed, `engine` failed only on its known audio
monitor line. Not seen in a live run: all of this sweep.
A fifth bug sweep (2026-12-02; four read-only Opus reviews of the frame tap and deinterlacing end to end, output, ui, and engine,
ReShade and the checks; reports in `.superpowers/sweep5/`) was fixed on the branch `bug-sweep-5` (from `master` at 2a3b7e3) and
fast-forward merged into `master` on 2026-12-03 by the owner's choice:
- with a two-field mode, the output measured the capture rate from the pictures it was handed, so the rate followed the picture's
  motion (a second field goes out only when it differs) and Auto switched AMD's x2 and the sound delay on and off; the rate is
  now measured from the source's own frames (`FrameMessage::second_field` skipped) and halved with two fields
  (`FrameMessage::two_fields`);
- the frame tap: no second field while one of the same frame is pending (with an animated filter a late one went out twice),
  none for a frame whose time did not move on, two fields switched off before libobs's mode and on after it, and a lost second
  field counts as skipped (it was "compare dropped", missing from the lost-frame count); plan 26's five Minor follow-ups are done;
- the ReShade Status after a Technique change names the current effect's technique (sweep 4's fix could show the old effect's,
  and stay wrong after a technique was chosen back);
- the Video menu's submenus (Deinterlacing, Renderer, Preferred GPU, Flow Scale, Frame Rate Limit) show their status tips (they
  were set on the menu, not on its entry);
- the checks: lines that could not fail made to (the loopback recorder with no packet, the ReShade Status in place, the second
  fields' times now judged on the tap's pickups, the Deinterlacing texts now the spec's written out, the preview's filtered
  pixel); NIS's first use after a rebuild compiled cold (the warm cache met it); the white bar judged whole; each sync-mark mode
  started from Off, and Adaptive or x3 not starting fails; the stage's exact monitor rate; the Audio figure read with a steady D;
  early returns leave the filters, preview and scaling clean; OK is not clicked without the check's game in the list; a PC
  without amfrt64.dll skips the frame generation lines (`CheckFrameGeneration`'s own skip never fired: the stage's error is
  cleared when the window turns generation off); new lines: Retro with the animated filter at 25 fps, two ReShade Status lines;
- two known flaky lines' causes fixed: the generator's kernels are warmed before "generator shaders ready within 10 s" (a cold
  build took 6 to 15 s on this PC), and the rebuild line counts from the build ("the output is built again within 3 s of a
  rebuild, and at least 25 frames are presented in the second after it");
- after an independent Opus review of the production changes (`production-review.md`, two Low findings, nothing else): a frame
  is marked two-field only when its second field is looked for (an interval under 100 ms and the comparison made on the device;
  a 30 fps source without the comparison read 60 and Auto kept x2 off), and the ReShade filter forgets the effect whose runtime
  it tried when that effect is let go (a later effect made at its address could take its old Status).
Notes only: an occluded Adaptive present relies on the driver releasing its frame-latency signal (sweep 4's design; a driver that
held it would freeze the picture after a restore). The self-test prints "took 180.4 s, more than 150 s (the time limits are
180 s)" while its ctest limit is 240 s. Final `.\build.bat` after the review's fixes (`build\sweep5-build2.log`): no warning,
`engine` failed only on its known audio monitor line, and `ui` on the known flaky "title bar is readable on screen" lines (three,
"covered by another always-on-top window, or the desktop could not be read"); its rerun passed (302 s of its 360 s,
`build\sweep5-ui-rerun.log`); the other seven passed. Not seen in a live run: all of this sweep.
Clicks on the picture with Always on Top (2026-12-03; built on the branch `picture-click-through` from `master` at df993c0 and
fast-forward merged into `master` at 94c38ce on 2026-12-03 by the owner's choice; the branch is gone). The
owner's report: with this window on top of a game (UZDoom, captured as a window) and the game focused, a click went to this window,
which took the focus; the game kept the mouse for turning but left the pointer free under this window, so the pointer showed over the
picture too. (UZDoom's source, `<UZDoom source>\src\common\platform\win32\i_mouse.cpp`, holds the mouse with raw input,
`RIDEV_CAPTUREMOUSE | RIDEV_NOLEGACY`, which should keep other windows from getting clicks; the report shows this one got them
anyway, so the program does not rely on the game.) The owner chose "Pass through": while Always on Top is on and another program has
the focus, a click on the picture goes to that program's window under it (the window is made `WS_EX_LAYERED`, opaque, and
`WS_EX_TRANSPARENT` while the pointer is there, so the game also sets the pointer), and where that program's window is not under the
picture the click is dropped (`WM_MOUSEACTIVATE` on the picture answered `MA_NOACTIVATEANDEAT`); either way that program keeps the
focus. The title bar, the menus and the status bar take clicks as before (the way back, with Alt+Tab; in fullscreen only Alt+Tab or
the taskbar), and so does the message page (no picture). The rule is `src/core/picture_click.h`; the window
(`src/ui/main_window_click.cpp`) reads the pointer every 15 ms while Always on Top is on and the window is shown and not active, and
at once when the pointer moves over the picture (`VideoWidget::pointerOver`, `WM_SETCURSOR`); a check's window never starts that
timer. The window a click would reach is the first one below this window in the Z order that is shown, not cloaked, not itself
click-through and holds the point; it counts when it is the focused program's (same process). A one-time notice `Always on Top`
opens the first time Always on Top is turned on from the View menu (`[view] on_top_click_notice_shown`, this PC's own key, not in a
profile); View > Always on Top now has the object name `alwaysOnTop`. Before the change a probe (`<scratch>\layered_probe`,
outside the repository) showed that a flip-model swap chain in a child window goes on showing with both styles on its top-level
window, that Windows' hit test passes through it, and that removing them restores both. Checks: `tests/test_picture_click.cpp` (the
rule's every case, the names, the notice) and a settings round trip; the `ui` section `CheckPictureClicks` (after High Contrast): a
popup of the check's own under the picture stands for the focused program's window and is counted as another program's
(`setFocusedWindowForCheck`); passing through with both styles and `WindowFromPoint` giving the stand-in; the menu bar normal;
dropped where the stand-in is not under the pointer; this program focused normal; Always on Top off clearing the styles and the
watch; the notice once; the picture read from the screen twice 300 ms apart moving, normally and while passing through (a strip
three quarters down, where the pattern's bar moves: the section's first run read the middle line, which the bar crosses only part
of the time, and failed there). Final `.\build.bat` (`build\full_click1.txt`): no compiler warning; `unit`, `selftest`,
`selftest-d3d12`, `ui` (305.1 s; every picture click line passed, `mean change 13.6, spread 108` both ways), `plugins`, `filters`
and `frc` passed; `engine` failed only on its known audio monitor line (8889000A); `selftest-d3d10` failed on the known
load-dependent Adaptive lines ("uneven repeats (2, 3, 2, 3)", "a 20 fps game after the source was opened again", and "x3, a 20 fps
game ...: the rate shown is 60 fps", 59.0) and passed on a rerun (167.4 s, `build\click-d3d10-rerun.txt`). The owner tried it on 2026-12-03 (owner step 67, done): it works, and it does not seem to add
any delay.
The program's icon (branch `program-icon`, fast-forward merged into `master` on 2026-12-02 by the owner's choice): `src/app/yavcu.ico` (16 to 256 px; 256 as PNG, the others 32-bit
bitmaps), drawn by `tools/icon/make_icon.py` (Python with Pillow and numpy; `python tools/icon/make_icon.py <preview.png>`
writes a preview sheet too), built into yavcu.exe as `IDI_ICON1` by `src/app/yavcu.rc.in`, which Qt also takes as every
window's default icon. A violet-to-cyan rounded square with faint scanlines, a viewfinder's corner brackets and a play
triangle with two fading copies (frame generation); less detail at the small sizes. Only yavcu.exe was built
(`--target yavcu`); the test suites were not run for it.
Plan 27 (recording) was built on the branch `plan-27-recording` (from `master` at 09170c1; the spec commit 5ef9d1e and the plan
commit 0834eb3 are on it) and is not merged. The owner asked for it on 2026-12-05: a Record option with OBS's encoders (x264, AMD,
NVIDIA, Intel) and OBS's presets. Spec `docs/superpowers/specs/2026-12-05-recording-design.md` (approved by the owner on
2026-12-05; its section "Built" has the figures), plan `docs/superpowers/plans/2026-12-05-yavcu-plan-27-recording.md` (one report
per task in `.superpowers\sdd\p27-task-N-report.md`; the plan's own decisions 1 to 10 are in `p27-constraints.md`). Commits: 38a2426
(task 1: the presets, texts and settings), 633e206 and b9f4c94 (task 2: OBS's encoder plugins and the recording canvas), 7a586b2 and
c3dbc3c (task 3: the recorder, the sound forwarder and the `record` check), f8ff314 (task 4: the Recording Settings dialog),
2f5f5ff and c40611c (task 5: the window), 1b7c198 and 095583e (task 6: the self-test's recording section and the live check's
`--record`) and the commit "HANDOFF: plan 27 recording built on plan-27-recording" (task 7). Each task had its own review; no
whole-branch review is done yet. What the owner gets:
- File > `Start &Recording` (object name `record`; `Stop &Recording` while recording; default key Ctrl+R, `[keys] record`) and
  `Recordin&g Settings...` (`recordSettings`), after `Capture &Source...` and before `Se&ttings...` (the access keys R and G,
  because S, T, P and X are taken). A recording is named `YYYY-MM-DD hh-mm-ss.<ext>` (a ` (2)` is added when that name exists) in
  the chosen folder (default: the Videos folder). While it runs the status bar has a field `REC h:mm:ss` (`recordField`, once a
  second) and Recording Settings... is grey. Stop shows `Recording saved: <file name>`. Exit also finishes the file, with no message: the window closes right after `finishRecording()`.
- Boxes, all titled `Recording`: the notice, once (`[view] record_notice_shown`, this PC's own key): `Recordings hold the capture
  with its filters, at its own size and frame rate. Frame generation and scaling are not recorded. This message is shown once.`
  and the folder refusal `The folder <folder> cannot be written to. Choose another in File > Recording Settings....` An encoder
  that is not there gives the status message `The encoder <name> is not available; Software (x264) is used.` A recording that
  libobs ends (disk full, encoder error) gives `Recording stopped: <reason>` and a box with the same text.
- The program stops a recording itself, with `Recording stopped: <reason>` and the file finished, when the capture source
  changes (`the capture source changed`), the picture size changes (`the picture size changed`), or a profile switch restarts the
  program (`the program is restarting`, after the profile's own question); `the program is closing` is `Engine::stop`'s reason (the
  window's own Stop shows `Recording saved`; Exit shows nothing). A Preferred GPU restart stops the recording only when the close
  goes ahead, after the close question, so cancelling that question leaves the recording running.
  Changing the Renderer, the scaling, frame generation or the filters does not stop it.
- Recording Settings (title `Recording Settings - Yet Another Video Capture Utility`): `&Folder:` with `&Browse...`, `F&ormat:`
  (MKV, MP4, Hybrid MP4), `&Encoder:` (only the encoders libobs lists, OBS's Simple mode names; x264 always), `&Quality:` (High,
  Indistinguishable, Lossless, Advanced) and `&Defaults`. With Lossless, Format is grey and the note `Lossless recordings are AVI
  files (UT Video and PCM sound), as OBS makes them.` is a tab stop. With Advanced the encoder's own OBS settings panel shows,
  with plan 15's keyboard fixes (moved to `src/ui/properties_keyboard.{h,cpp}` and shared by the filter panel and this dialog).
- The settings: `[record] folder`, `format` (`mkv|mp4|hybrid_mp4`), `encoder` (`x264|x264_lowcpu|amd|amd_hevc|amd_av1|nvenc|
  nvenc_hevc|nvenc_av1|qsv|qsv_av1`), `quality` (`high|indistinguishable|lossless|advanced`; not `hq`, which OBS's ini uses for
  Indistinguishable) and `advanced_<encoder>` (the panel's JSON); a profile keeps the section, not the notice flag.
How it works:
- The recording holds libobs's canvas: the capture with its Video Filters and deinterlacing, at its own size and frame rate;
  frame generation and scaling are not recorded. While recording, `Engine::startRecording` puts libobs on a recording canvas
  (NV12, Rec. 709, partial range, so the hardware encoders take their texture path) at the source's rate times k, k the smallest
  whole number that gives 100 fps or more (60 gives 120 with k 2, 30 gives 120 with k 4), and the video encoder takes every k-th
  frame (`obs_encoder_set_frame_rate_divisor`). The frame tap still reads the same picture there (task 2's spike). Afterwards
  the live canvas (120/1 fps, BGRA) comes back. Lossless (`ffmpeg_output`, which has no divisor) runs the canvas at the source's
  own rate (k 1). The source's rate is the output stage's measured one (`MainWindow::recordSourceRate`).
- Simple mode is ported from OBS 33.0.1's `frontend/utility/SimpleOutput.cpp` into `src/core/record_presets.{h,cpp}` (no libobs
  dependency, unit-tested for every encoder and quality, `CalcCRF` included). The recorder (`src/engine/recorder.{h,cpp}`) owns
  the two encoders and the output (`ffmpeg_muxer` for MKV and MP4, `mp4_output` for Hybrid MP4, `ffmpeg_output` for Lossless);
  `ffmpeg_aac` at 192 kb/s (OBS 33's Simple mode recording).
- The sound forwarder (`src/engine/record_audio.{h,cpp}`): a private source of the program's own type `yavcu_record_audio`
  (`OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED`, so no list shows it) in output channel 2. An audio capture callback on the
  engine's sound source sends each packet on with `obs_source_output_audio`, with the owner's sync offset added, and libobs's own
  timing rule: a timestamp on libobs's clock (the test pattern, WASAPI) goes as it is, a source clock's (a capture card's) goes
  with the video's timing adjust, which the frame tap reads when it selects a frame (`FrameTap::sourceTimingAdjust`).
- The engine owns the stop rule: `setCapture`, `setTestPattern`, `clearCapture`, a `setCanvasSize` that would change the size,
  and `stop` finish the recording first (`stopRecordingFor(reason)`, a queued `RecordEnd{path, reason, failed}`); libobs's own stop
  with an error queues a failed end. The window takes the ends at every poll (`takeRecordingEnd`). The window's own Stop and Exit
  call `stopRecording()`; Stop shows `Recording saved` and Exit shows nothing (the window closes).
- The start-up cost (decision 8): the five encoder plugins (obs-x264, obs-ffmpeg, obs-nvenc, obs-qsv11, obs-outputs) load at
  start-up, and `Engine::start` takes 227 ms longer (median of five starts each way: 137 ms without, 364 ms with; a later run
  119 and 325 ms), under the 300 ms line, so there is no lazy loading.
The checks and their figures (full `.\build.bat`, log `build\full_p27t7.txt`, not kept in git): no compiler warning; 8 of 10 entries passed on the first run and 9 of 10 after one rerun. `unit` (535 tests) 0.7 s; `engine` 92.2 s failed only on its known sound line (`the log has no failed sound device change and no audio monitor warning or error`, `audio_monitor_init_wasapi: 8889000A`); `record` 55.5 s (the new entry, 0 failures, limit 120 s); `selftest` 187.4 s, `selftest-d3d12` 175.8 s, `selftest-d3d10` 174.6 s; `ui` failed on its first run (313.4 s) on three known menu keyboard focus lines ("after Alt, a page switch to the picture and Escape, the picture widget has the keyboard focus and the menu bar has no active action", twice, and "while the menu bar is still in keyboard mode after a menu item, the focus move stays held") and passed on its rerun (316.8 s of its 360 s); `plugins` 3.6 s, `filters` 5.2 s and `frc` 0.3 s passed. No SEGFAULT, no new crash dump. The `record` check's figures: x264 to MKV, Hybrid MP4 and MP4, 5 s at 30 fps: 149, 148 and 149 frames with one AAC stream; AMD H.264 3 s: 90 frames, and 90 with an Advanced `bf` of 3; Lossless 58 of 60 frames; AMD AV1 640x362; the start-up cost 111 ms without the encoder plugins and 320 ms with them (+209 ms; task 2's own run: 137 and 364, +227 ms); the sound of a source clock: all 89 to 90 packets lined up with the video, none dropped, each 4.1 to 7.2 ms from its time (bound 58.3 ms; task 3); section times 0.8, 6.4, 2.9, 33.3, 0.0, 3.9, 4.3, 0.9 and 2.9 s. The self-test's recording section (all three renderers): 90 frames handed off and 90 presented in 3 s with and without a recording, the same 400x300 picture with 25 white pixels in its row, the recording started in 14 ms and stopped in 867 ms, 6.9 to 7.0 s of the 15 s allowed. The `ui` check's recording section (menu entries and order, access keys, Ctrl+R, the REC field, the notice once, the dialog's widgets and tab orders, a source change stopping the recording, the missing encoder and folder, the Settings dialog's key row) 7.8 s of the 20 s allowed.
Known limits (also in "Known limits" below):
- The live view's wait is longer during a Lossless recording: the canvas runs at the source's rate (k 1), so the view waits up to
  one source frame instead of about 8 ms.
- NVENC and QSV are untried: this PC has no such hardware. They are covered by the mapping test only.
- The obs-nvenc plugin shows `failed to load` in Help > Plugins on a PC with no NVIDIA card, and the log says `One or more OBS
  plugins failed to load.` at each start. The engine check does not judge that line without an NVIDIA adapter.
- The test pattern's recordings have a silent audio track (libobs mixes channel 2 with nothing in it).
- Window, display and game capture record at 60 fps (their measured rate means nothing).
- AMD AV1 records 640x362 for a 640x360 picture (AMD's padding).
- AMD H.264 has its B-frames turned off whenever the encoder takes every k-th frame (k above 1): OBS 33's texture AMF encoder
  (`texture-amf.cpp`) shifts decode times by a fixed number of timestamp units, which assumes one per frame, so with a divisor
  the B-frames get a decode time after their display time and the muxer drops them (31 of 91 frames in the first try). The owner
  chose this on 2026-12-06 (`RecordNeedsNoBFrames`). Advanced settings that pass B-frames through the encoder's own ffmpeg options
  are not caught.
- GV-USB2 devices: libobs times their sound by arrival, and the forwarder uses the video's timing for a source clock's packets,
  so the recording's sound timing rule differs there. This is rare.
- The recording's sound is at full level: the program's mute and volume change only what is heard (libobs calls the capture
  callback before the volume).
- Paths no check reaches: the engine stopping a recording for a capture card's `setCapture`, `clearCapture` or `Engine::stop`;
  the sound moving to a new source during a recording; libobs's own failed stop and its box; a non-zero sync offset; Exit during a
  recording; a stop by a profile restart.
- The live check's `-Record` was never run. The controller's live runs (below) do that.
- A Preferred GPU restart stops the recording only when the close goes ahead; a profile switch stops it after its own question.
- Recording with two-field deinterlacing (plan 26's 2x modes) is untried. With 480i the source's rate doubles to 59.94, and that is
  the rate recorded.
- In Recording Settings, on a PC that lacks the saved encoder (for example a profile from an NVIDIA PC), the dialog shows x264,
  and OK saves x264.
The owner's step 68 (below): record a minute of a game with AMD and with x264, play both back, and listen for sync.
Plan 26 (deinterlacing) was built on the branch `plan-26-deinterlacing` (from `master` at 1601b23, the plan's own commit) and
fast-forward merged into `master` on 2026-12-02 by the owner's choice (after the final re-review: ready to merge). The five Minor
follow-ups the re-review left (a late second field handed on twice with an animated filter, a field timed after a source clock
that went back, the order of switching two fields off, the duplicated `JsonText`, the animated-filter line at 30 fps only) were
fixed by the fifth bug sweep (above). The owner asked for it on 2026-12-02 for old consoles such as the NES and the SNES, whose 240p picture reaches the PC through
a capture device as 480i over composite or S-Video. Spec `docs/superpowers/specs/2026-12-02-deinterlacing-design.md` (approved by the
owner on 2026-12-02: approach A, libobs's own deinterlacers with a frame tap that knows about fields), plan
`docs/superpowers/plans/2026-12-02-yavcu-plan-26-deinterlacing.md` (one report per task in `.superpowers\sdd\p26-task-N-report.md`).
Commits: 58b9651 (task 1: the deinterlacing modes, field orders, texts and settings), da881da (task 2: the engine applies the
deinterlacing; the interlaced test pattern; the previous picture is no pickup), 5da029d (task 3: the frame tap hands on the second
field of a two-field mode at its own time), 4ee048f (task 4: Video > Deinterlacing) and 2718279 (task 5: HANDOFF); then the final
whole-branch review's fix pass (list `.superpowers\sdd\p26-final-fixes.md`, report `p26-final-fixes-report.md`): f8f4860 (the second
field is looked for only from the moment libobs shows it; a check of the previous-picture skip), 2b93d26 (the copy window, the
comparison's log texts, a new source's field timing, no copy for a field that cannot be compared), 6f1d19a (the first frame after
two fields come on looks for no second field) and the commit "Plan 26 final fixes: spec and HANDOFF". What the owner gets:
- Video > `&Deinterlacing` (object name `deinterlaceMenu`), after Preferred GPU and before `&Crop...`. One exclusive group of nine
  modes: `&Off`, `&Discard`, `&Retro`, `&Blend`, `Blend &2x`, `&Linear`, `Li&near 2x`, `&Yadif` and `Yadi&f 2x` (OBS's eight
  deinterlacers and Off), a separator, then a second exclusive group, `&Top Field First` and `Botto&m Field First`. The defaults are
  Off and Top Field First; the ticks show the saved choice; a choice shows `Deinterlacing: <mode>` (for example `Deinterlacing:
  Retro`) or `Field order: top first` / `Field order: bottom first` on the status bar. The submenu is disabled while the capture is a
  window, a display or a game (the setting is kept and applies again when a capture device is chosen); the test pattern counts as a
  capture device. The first time a mode other than Off is chosen, a message box titled `Deinterlacing` says that deinterlacing is for
  a capture device that sends an interlaced picture (480i or 576i), that on a progressive picture it lowers the detail, that the 2x
  modes show each field as its own picture so that 30 frames a second become 60, and that the message is shown once. It follows the
  other notices (it waits while a menu or a box is open, belongs to the program's active window, and a check's window records it
  instead of opening it). No announcement was added.
- The settings: `[capture] deinterlace` (`off`, `discard`, `retro`, `blend`, `blend_2x`, `linear`, `linear_2x`, `yadif`, `yadif_2x`;
  default `off`), `[capture] deinterlace_field_order` (`top` or `bottom`; default `top`) and `[capture] deinterlace_notice_shown`
  (default `false`). An unknown value reads as the default with a warning. The first two are a profile's keys (a profile for a console
  keeps its own choice); the notice key is this PC's own, through the `_notice_shown` suffix rule, so a profile does not hold it. The
  header comment of `yavcu.ini` lists the keys.
- `core/deinterlace` (`src/core/deinterlace.h` and `.cpp`, no libobs dependency): `DeinterlaceMode`, `FieldOrder`, their ini values
  and parsers, `IsTwoFieldMode` (Retro, Blend 2x, Linear 2x and Yadif 2x) and the texts. `Engine::setDeinterlace(DeinterlaceMode,
  FieldOrder)` stores the choice and gives it to the current source and to every later source with `obs_source_set_deinterlace_mode`
  and `obs_source_set_deinterlace_field_order`, only when the source is a capture device or the test pattern (`Impl::applyDeinterlace`;
  window, display and game sources never get a mode); it also tells the frame tap whether the mode has two fields
  (`FrameTap::setTwoFields`). `Engine::deinterlaceForCheck()` reads the source's libobs mode back.
- The frame tap: (1) `TapFilterVideo` hands a frame with `obs_source_frame::prev_frame` on without a pickup (with deinterlacing on,
  libobs also passes the async filter the previous picture of a pair), so it is not counted and the gap estimator sees the gaps it saw
  before; its time is kept in `previous_picture_ts`. (2) In a two-field mode, from the moment libobs shows a source frame's second
  field until the next source frame (for at most one frame interval), the rendered callback makes a pickup at each canvas frame,
  compares it on the graphics card with the newest frame handed on or on its way (the comparison of plan 21), and publishes only a
  changed one: that change is the second field. The moment is predicted in `pickup()` as libobs computes `frame2` in
  `deinterlace_render` for an unbuffered source: the canvas frame time of the frame's selection (`obs_get_video_frame_time()` during
  `async_tick`) plus half the frame's interval, less libobs's `TWOX_TOLERANCE` of 1 ms (`kFrame2ToleranceNs`; its comment works it
  through for 25, 29.97, 30, 50 and 59.94 fps on the 120 Hz canvas, and why a larger margin would open a canvas frame too early at
  50 fps). Amended after the final review (owner's decision 2026-12-02): the first design looked from the canvas frame right after
  the source frame, and an animated video filter (a ReShade effect with timer, framecount or random, OBS's Scroll filter) made the
  canvas differ at every canvas frame, so the first field went out again as the second and Retro gave 30 fps with every picture
  doubled. The first frame picked up after two fields come on looks for no second field (libobs times it from a stale
  `deinterlace_frame_ts`; measured on the engine check's pattern with sound: a half duration of 3.3 s). A field pickup's reference is
  chosen before its copy (no copy when it cannot be compared), the field pickups need a comparison that works on the device, and a
  new source's first frame takes nothing of the old source's times. Its capture time is the source frame's time plus half the
  interval between the last two source frames (`source_frame_ts`; the learned interval when that is not known; a gap of 100 ms or
  more or a clock that went back falls back to the learned interval). No keep-alive applies to these pickups.
  `FrameTap::secondFieldsForCheck()` counts the second fields and `FrameTap::previousPicturesForCheck()` the previous pictures libobs
  passed. A still picture, or equal fields, gives no second field.
- The test pattern's `interlaced` setting (`TestPatternMotion::interlaced`, checks only): the even lines show the moving bar at its
  place for the frame's time and the odd lines show it `step / 2` further on, so a correct two-field mode shows two different
  pictures per frame with the bar moving forward in each, and the wrong field order shows it stepping back and forth. The final fix
  pass added `TestPatternMotion::clock_percent` (checks only): the pictures' capture times advance at that percentage of the real
  time, as a device whose clock runs slow (the sound's times are not changed).
- The checks: `unit` (515 tests, 0.4 s: `tests/test_deinterlace.cpp` with five tests, two in `test_settings.cpp`, one in
  `test_profiles.cpp`); the `engine` check's sections `CheckDeinterlaceOneField` and `CheckDeinterlaceTwoFields`
  (`tests/engine_check_deinterlace.h` and `.cpp`) on the interlaced pattern at 30 fps, with two lines from the final fix pass: Yadif
  on the pattern at 240 fps with its clock at 90 % (libobs's unbuffered branch pairs frames only when the newer one is due by the
  source's clock: at 240 fps on the real time no pair at all, at 90 % one per canvas frame), at least 60 previous pictures in 1 s and
  nothing cancelled (120 cancelled with the `prev_frame` skip taken out); and Retro with the top field first under the program's own
  animated ReShade test effect `tests/reshade/YavcuFrameCount.fx` (a 16 by 16 block in the top-left corner coloured by the frame
  count), at least 60 steps forward, back at most 5 % and at least 36 second fields in 1.5 s (before the fix: 44 forward, the first
  field repeated); the `ui` check's section
  `src/app/ui_check_deinterlace.cpp` (the submenu's place, object names, entries, access keys, exclusive groups, ticks, saving, the
  engine's mode read back, the notice recorded once, the submenu greyed with display capture, the Video menu's expected list gained
  Deinterlacing; the ReShade section's list of test effects gained `YavcuFrameCount.fx`). The checks are silent and stay in the
  background.

The final `.\build.bat` (after the final review's fix pass, log `build\full_p26ff.txt`, not kept in git): no compiler warning; 8 of
9 entries passed; `engine` (88.0 s, limit 100 s of ctest's 120 s) failed only on its known sound line (`the log has no failed sound
device change and no audio monitor warning or error`, `audio_monitor_init_wasapi: 8889000A`). `unit` 0.5 s, `selftest` 184.1 s,
`selftest-d3d12` 173.2 s, `selftest-d3d10` 172.2 s, `ui` 300.9 s (limit 360 s), `plugins`, `filters` and `frc` passed; no flaky line
failed. The engine check's figures (this PC): "deinterlacing, one field" 11.0 s: Off, Discard, Blend, Linear and Yadif each 45
frames in 1.5 s, 0 second fields, 0 skipped, 0 cancelled, 0 upstream gaps; Yadif at 240 fps with the pattern's clock at 90 %: 119
frames in 1 s, 120 taken, 120 previous pictures, 0 cancelled, 0 second fields. "deinterlacing, two fields" 14.3 s: Retro, Blend 2x,
Linear 2x and Yadif 2x each 89 to 90 pictures and 44 to 45 second fields in 1.5 s, every step half a frame interval, 0 skipped, 0
cancelled; Retro with the top field first 89 steps forward and 0 back, with the bottom field first 44 forward and 44 back (the wrong
order steps back once a frame, as the design says); with the animated filter 89 forward and 0 back, 45 second fields; the sync mark
with Retro: frame minus beep 16.9 ms, marked once. Each field pickup is now the second field itself (the tap's totals in the check's
log show no unchanged pickup for any deinterlacing source; before the fix each source frame also cost one unchanged pickup). The
`ui` section: with Retro on the 30 fps interlaced pattern the output presents 60.0 pictures a second (the line needs 54 or more).
(Before the fix pass, task 4's `build\full_p26t4.txt`: the same 8 of 9, `engine` 84.5 s, `ui` 301.0 s.)

Deviations from the plan's text, named in the task reports: `GapEstimator::interval()` was private and the tap needs it, so it is
public now (`src/core/gap_estimator.h`, behaviour unchanged); the profiles test in `test_profiles.cpp` asserts that a profile has no
line `deinterlace_notice_shown=` (`"\ndeinterlace_notice_shown="`), not that its text lacks the key's name, because a profile keeps
the ini's header comment, which names the key; `src/ui/main_window_deinterlace.cpp` also includes `engine/engine.h` (`main_window.h` only forward-declares
`Engine`); `field_pickup` is also cleared at the end of `pickup()` and in `cancelPickups()` (a field pickup left unhandled must not
make the next source frame's pickup a second field). The final whole-branch review (opus, "With fixes") named the second-field flaw
above and the smaller points the task reports had raised (no check showed the `prev_frame` skip working; the copy-window paragraph
in `src/core/frame_message.h` said at most one frame per source frame; `source_frame_ts` was not reset for a new source); all are
fixed in the fix pass. Not seen in a live run: all of this plan (no console was used; owner step 66).

Branch `plan-21-window-capture`, 2026-11-22, the final fix pass (from the whole-branch review; list
`.superpowers\sdd\p21-final-fixes.md`, report `p21-final-fixes-report.md`): the window capture source frees its libobs-winrt capture
on the graphics thread (`obs_queue_task(OBS_TASK_GRAPHICS, ..., false)` from `destroy`, a task not waited for, as OBS does), so it no longer races the
capture's FrameArrived handler; the `ui` window capture section prints the frame tap's counts before and after it and the skip
reasons; a compared frame of a window or display that is displaced or never completes is counted on its own
(`FrameTap::compareDroppedForCheck`), not as skipped; the capture field's accessible description is `Capture source and format`;
`--window` reads its text from the wide command line; the live check passes over console windows; `run-check.ps1` refuses a card run
only while OBS Studio runs; `[capture] display` takes 1 to 9; the dialog keeps a saved window that is not open (`<row> (not open)`)
and a display that is not connected (`Display N (not connected)`) as its first row, chosen; a captured window's new size is applied
once it has held for 500 ms. Full `.\build.bat` (log `build\p21-ff-build.log`, the rerun `build\p21-ff-rerun.log`, not kept in
git; the nine entries 904.8 s): no compiler warning; `unit` (444 tests), `selftest-d3d10`, `plugins`, `filters` and `frc` passed;
`engine` failed on its sound line only (`audio_monitor_init_wasapi: 8889000A`); `selftest` (two Adaptive timing lines; the rerun
the median lag line), `selftest-d3d12` (one Adaptive line; passed in the rerun) and `ui` ("the frame tap skipped no frame during
the check" only, 17 skipped in both runs) failed on known load-dependent lines (WSL's `vmmem` held 4.9 GB); the new line showed
0 skipped in the window capture section in both runs, so those skips are elsewhere.

Branch `plan-18-fullscreen`, 2026-11-21, the final fix pass (full `.\build.bat` twice, logs `build\p18-final-build.log` and
`build\p18-final-build2.log`, not kept in git): no compiler warning; `unit`, `selftest` (193.4 s and 185.2 s, 736 checks),
`selftest-d3d12` (180.9 s and 179.8 s, 316), `ui` (239.8 s and 240.0 s, 703), `plugins`, `filters` and `frc` passed both times;
`engine` failed only on its two known sound lines. The live and first-run checks of plan 18 are not run.

Branch `plan-15-filter-windows`, 2026-11-20, the final fix pass (full `.\build.bat`, log `build\p15-final-build.log`, not kept
in git; 432.3 s, the seven entries 428.7 s in all): no compiler warning; `unit` (0.3 s), `selftest` (179.7 s, 729 checks passed),
`plugins` (0.9 s), `filters` (1.8 s) and `frc` (0.3 s) passed; `engine` (36.9 s) failed on its two sound lines only (the loopback
recorder line, and `audio_monitor_init_wasapi` 8889000A), the same in a rerun (36.8 s); `ui` (208.7 s, 635 checks passed) failed on
"the frame tap skipped no frame during the check" only (22 skipped, 31 late over the whole check), and a rerun (208.6 s, 635
passed) failed the same single line (21 skipped, 42 late); WSL's `vmmem` was running (Known limits). The self-test's filter
section printed: 90 frames handed off, 90 presented, 0 dropped, 0 held back, 0 skipped by the tap; drawing the capture with its
three filters took 0.043 ms per frame on the graphics card (360 frames timed); without the filters 0.010 ms (180 frames timed);
the three filters added about 0.034 ms. "Frames timed" are the graphics thread's draws of the capture (about 120 a second, so 360
in the 3 s), not the 30 fps pattern's frames, so 360 timed beside 90 handed off is expected. The live and first-run checks of
plan 15 are not run.

Branch `plan-15-filter-windows`, 2026-11-20 (Task 6, full `.\build.bat`, log `build\task6-build.log`, not kept in git; the seven
entries took 429.9 s in all): no compiler warning; `unit` (0.3 s), `selftest` (181.4 s, 728 checks passed), `plugins` (1.0 s),
`filters` (1.8 s) and `frc` (0.3 s) passed; `engine` (36.7 s) failed on its two sound lines only (the loopback recorder line, and
"the log has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi` 8889000A); `ui`
(208.4 s, 632 checks passed) failed on "the frame tap skipped no frame during the check" only (22 skipped, 36 late over the whole
check), and a rerun of the entry (208.7 s, 632 passed) failed the same single line (21 skipped, 24 late); the line is known to fail
on this PC while WSL runs a load (`vmmem` is running), see Known limits. The self-test's filter section printed: three video
filters (Color Correction with gamma 0.4, Sharpen, Crop/Pad) on the 30 fps pattern for 3 s: 90 frames handed off, 90 presented, 0
dropped, 0 held back, 0 skipped by the tap; drawing the capture with its filters took 0.030 ms per frame on the graphics card (360
frames timed); without the filters 0.006 ms per frame (181 frames timed); the three filters added about 0.024 ms (an earlier run
of the same code: 0.030 and 0.008 ms, 0.021 ms added). The section itself takes about 6 s; the whole self-test took 180.4 s in a
run on its own and 181.4 s in the build, against its 240 s limit (about 175 to 190 s before the section). The live and first-run
checks of plan 15 are not run.

Branch `plan-14-plugins`, 2026-11-20, the final fix pass (full `.\build.bat`, 403 s, log not kept in git): no compiler warning;
`unit` (0.3 s), `selftest` (172.7 s), `plugins` (0.8 s) and `frc` (0.3 s) passed; `engine` (35.4 s) failed on its two sound lines
only (`audio_monitor_init_wasapi` 8889000A, and the loopback recorder line); `ui` (191.0 s, 557 checks) failed on "the frame tap
skipped no frame during the check" only (25 skipped over the whole check; the same single line in two earlier runs of the pass, 191.9
s and 191.1 s; the line is known to fail on this PC under load, see Known limits). The engine entry's line "no upstream gap is
estimated for the 30 fps test pattern in the phases without a canvas or source change" passed in 12 runs of this pass (7 as the
branch is, this build's among them, and 5 with `obs-vst3` taken out of the used list); see "Known limits" for the two earlier
failures. The
live and first-run checks of plan 14 are not run.

Branch `plan-14-plugins`, 2026-11-20 (Task 4, full `.\build.bat`, log `build\task4-build.log`, not kept in git): no compiler
warning; `unit` (0.5 s), `selftest` (188.4 s), `ui` (191.9 s), `plugins` (1.2 s) and `frc` (0.4 s) passed; `engine` (35.6 s)
failed on its two sound lines (`audio_monitor_init_wasapi` 8889000A, and the loopback recorder line) and, in that one run, on "no
upstream gap is estimated for the 30 fps test pattern in the phases without a canvas or source change" (3 gaps in the first
steady phase); a rerun of the entry (35.5 s) had 0 gaps and failed the two sound lines only. The first `ui` run of the day
failed "no window of the check took the keyboard focus" only (the viewer took the focus from the owner's trainer window, the known
flake, before any section ran) and passed on a rerun (552 checks). The live and first-run checks of plan 14 are not run.

Merged `master`, 2026-11-19 (785d56a, plan 13, full `.\build.bat`, log `.superpowers\sdd\plan-13-merged-master-build.log`): no
compiler warning; `unit`, `selftest` (165.1 s), `ui` (186.4 s) and `frc` passed; `engine` failed on its two sound lines only
(`audio_monitor_init_wasapi` 8889000A, and the loopback recorder line, which also failed before plan 13 on this PC). The live
runs of plan 13 are in the section "Live runs of plan 13".

Merged `master`, 2026-11-19 (a967c64, full `.\build.bat`, log `.superpowers\sdd\plan-12-merged-master-build.log`): no compiler
warning; `unit`, `selftest` (177.7 s) and `frc` passed; `engine` failed on its sound-device line only; `ui` failed only its three
lines "the main window title bar is readable on screen" ("title bar not readable (covered by another always-on-top window, or
the desktop could not be read)", the dark-mode section, not plan 12's code) and passed on a rerun of the entry (170.7 s). The live
runs of plan 12 are in the section "Live runs of plan 12".

Merged `master`, 2026-11-18 (4007cef, full `.\build.bat`, log `.superpowers\sdd\plan-11-merged-master-build.log`): no compiler
warning; `unit`, `selftest` (163.6 s), `ui` (155.7 s) and `frc` passed; `engine` failed on its sound-device line only
(`audio_monitor_init_wasapi` 8889000A). The live and first-run runs of plan 11 are in the section "Live runs of plan 11".

Merged `master`, 2026-11-17 (133c97e, full `.\build.bat`, log `.superpowers\sdd\plan-10-merged-master-build.log` in an
ignored folder): no compiler warning; `unit`, `selftest` (152.7 s), `ui` (193.0 s) and `frc` passed; `engine` failed on its
sound-device line only. The live runs of plan 10 are not run yet (section "Live runs of plan 10").
The paragraphs below about those plans were written before the merge and say "built on the branch ... not merged"; read
that as "merged into `master` since".

Plan 11 (a disk cache for compiled shaders) was built on the branch `plan-11-shader-cache` (from `master`) and merged into `master`
on 2026-11-18 at 4007cef (the text below up to the live runs was written before the merge). Design
`docs/superpowers/specs/2026-11-17-shader-cache-design.md`, plan `docs/superpowers/plans/2026-11-17-yavcu-plan-11-shader-cache.md`.
The measurement behind it (2026-11-17, this PC): D3DCompile took about 6.0 s for the frame generator's 14 kernels, the driver's
CreateComputeShader step 12 ms. What the owner gets: Adaptive, Always x3 and x4 start from the cache instead of after about 7 s (measured: the self-test builds the generator from the cache in
about 5 ms; the `ui` check's Always x3 was active 25 to 50 ms after it was chosen) after
turning frame generation off and on, after an output rebuild and after a restart of the program; the first start after an update
compiles once in the background as the viewer starts (`MainWindow::warmShaders()`, about 7 s), so Adaptive is usually ready when
it is chosen; an output rebuild or the program's end no longer waits for a running compile (the shared worker stops between
kernels; the presenter's deferred release of the generator is gone; with the cache off, a build the generator let go of stops at its next kernel). The folder is `shader-cache` beside `yavcu.exe` (451728 bytes, about 0.43 MiB, for the
generator's 14 entries, as the self-test's cold line prints it); deleting it is safe, the next start compiles again; entries unused for 90 days are removed at start. The
checks use folders of their own, never the owner's: the self-test and the test-pattern `ui` check a temporary folder, the live
and first-run checks `shader-cache-checks` beside `yavcu.exe`, the frc and engine checks no cache. The last full build
(`.\build.bat`, with the last change of Task 4, 2026-11-18): no compiler warning; `unit` passed; `engine` failed on its
sound-device line only; `selftest` passed (704 checks, 152.4 s); `ui` passed (474 checks, 159.6 s, and 159.9 s in a rerun of the
entry); `frc` passed. The self-test's new lines (times on this PC): generator with an empty cache built in 6841 ms with 14 entries
saved; after a release, from the cache, in 5.5 ms; a frame from a cached generator equals one from a compiled generator (0 bytes
differ); a release 300 ms into a cold compile returns in 0.00 ms and the abandoned compile still saves its 14 entries; warming on
an empty cache ended in 6734 ms with 14 entries, then the generator was built in 4.6 ms; with the cache off, a generator started
and released twice 300 ms into a compile and then started was built in 8982 ms against 8922 ms for the cold build measured in the same
section (limit 1.6 times; added in the final fix pass, run on a slower moment of this PC: the cold line then read "built in 8922 ms,
14 entries saved, 451728 bytes in the folder"); a compile worker that ends 120 ms into a
job of 14 steps of 15 ms waits only for the running step (2 to 3 ms, 8 of 14 steps done, the queued job does not start); and a
closing line, "136 hits, 37 misses, 0 damaged entries, 37 saved, 0 not saved" over the rest of the run. The self-test takes about
15 to 20 s longer than after Task 2 (three cold generator compiles by design; 150 to 153 s against the 180 s limit). The `ui`
check's two lines: "Adaptive turned off 1 s into its first compile: longest time without a present in the next 1.5 s 52 ms" (limit
250 ms) and "Always x3 active 50 ms after it was chosen" (25 ms in the rerun; limit 2000 ms), with Adaptive's cold start at about
4.2 s. The live and first-run checks were not run by the implementers (their `shader-cache-checks` folder is not exercised yet);
owner step 51 is below. The final fix pass's full build (2026-11-18): no compiler warning; `unit` and `frc` passed; `engine` failed on its
sound-device line only; `selftest` passed (705 checks, 173.9 s); `ui` failed on "the frame tap skipped no frame during the check"
only, in the build's run (21 skipped) and in a rerun of the entry (21 skipped), 161 to 164 s. A third rerun by the controller
(2026-11-18) failed the same line (26 skipped, 42 late); every other `ui` line passed. Judged load, not plan 11, but not proved:
`vmmem` (WSL, where the owner is training a Piper voice) used about 4.2 cores during these runs, the same load that failed this
line in plan 10 until it ended; the final fix's code cannot reach that line (its early return needs the cache off, and the `ui`
check runs with it on); the Task 4 commit (d3d02b5) passed `ui` twice; the cold compile was 8.9 s against about 6.8 s, and the
self-test's 173.9 s is near its 180 s limit for the same reason. Every task and the final whole-branch review are done (ledger
`.superpowers\sdd\progress.md`; the per-task minor findings, none required before merge, in `p11-minor-findings.md`).
Rerun with WSL idle (2026-11-18 evening, the training ended, `vmmem` 0.05 cores; logs
`.superpowers\sdd\plan-11-idle-rerun*.log`): `selftest` passed (164.3 s); `ui` passed the frame-tap line (0 skipped) but failed
"no window of the check took the keyboard focus" only (the viewer took the focus from the owner's trainer window 31 ms after real
input, the known flake); a rerun of `ui` passed (474 checks, 157.5 s; at the end 0 skipped, 2 late; no window took the focus;
Adaptive off 1 s into its compile: 53 ms without a present; Always x3 active 25 ms after it was chosen). So the frame-tap failures
were the WSL load. Next: the owner chooses how to finish the branch (merge, keep, ...); after a
merge, the controller's live and first-run checks (first use of `shader-cache-checks`) and owner step 51. One spec deviation for
the owner to know: the spec's `ui` line "with the cache warmed first, choosing Adaptive is active within 2 s" is checked as
"Always x3 starts from the cache within 2 s" (same coverage: Adaptive's build saved the kernels and Off released it, so x3 builds
anew from the cache); warming itself is checked by the self-test.

Plan 25 (profiles) was built on the branch `plan-25-profiles` (from `master` at c073da0; merged into `master` on 2026-11-27). Spec
`docs/superpowers/specs/2026-11-27-profiles-design.md` (approved by the owner on 2026-11-27), plan
`docs/superpowers/plans/2026-11-27-yavcu-plan-25-profiles.md` (decisions and constraints in `.superpowers\sdd\p25-constraints.md`, one
report per task in `.superpowers\sdd\task-N-report.md`). Commits: ecf617f (the repository's `.gitignore` also ignores a `/shaders/`
folder at its root), 60604e9 (task 1: the settings as text and the profile rules), 914b311 and 3c2ec21 (task 2: the profiles' folders and
the filters as text; the guard of the folder names), d486b1d and f48705a (task 3: File > Profile, Save, Save As, Rename, Delete and the
closing question; a refused name is read out), ed5024c (task 4: loading a profile and the restart), fe84b57 (task 5: a new ReShade
filter starts at the program's shaders folder), d5b9313 (task 6: HANDOFF) and the commit "Plan 25: final review fixes" (the final
review `.superpowers\sdd\final-review-plan-25.md`, report `.superpowers\sdd\final-fix-report-p25.md`: the owner's decision on its I1,
the question before a load with no profile in use; a failed `yavcu.ini` write after a load's `filters.json` schedules a save; File >
Exit's close is posted; a Save whose filters give no text writes nothing; a profile write stores the preview's window first). What the
owner gets:
- File > `&Profile` (object name `profileMenu`, status tip `Named sets of all the settings and filters. Loading a profile starts the
  program again.`), after `Se&ttings...` and before the separator above `E&xit`, with no shortcut keys. One entry for each profile, sorted
  by name ignoring capitals, exclusive ticks on the one in use: `&1 <name>` to `&9 <name>`, then `10 <name>` and on, with no access key (a `&` in a
  name is doubled), object names `profile1`, `profile2`, ...; ` *` after the entry with unsaved changes; with no profiles one disabled
  entry `No profiles` (`profileNone`). Then a separator and `&Save` (`profileSave`; with no profile in use it works as Save As),
  `Save &As...` (`profileSaveAs`), `&Rename...` (`profileRename`) and `&Delete...` (`profileDelete`), the last two disabled with no
  profile in use. A profile is `<settings folder>\profiles\<name>\yavcu.ini` and `filters.json` (the settings folder is the folder of
  yavcu.ini, so the program's folder); a folder without a yavcu.ini is not listed. `[profiles] current=<name>` in `yavcu.ini` names the
  profile in use (empty or missing: none; a name that no longer exists: none).
- The window title is `Yet Another Video Capture Utility - <name>`, with ` *` after the name when the profile has unsaved changes;
  without a profile it is as before.
- Save As: a dialog titled `Save Profile As` (Rename: `Rename Profile`), the field labelled `Profile &name:` (Alt+N; accessible name
  `Profile name`), OK and Cancel. Its text starts as the name in use, or empty. A bad name keeps the dialog open and gives one of five
  reasons, shown under the field as a label that is the field's accessible description: `Enter a name.`, `A name cannot contain \ / : * ?
  " < > |.`, `<name> is a name Windows keeps for itself.` (CON, PRN, AUX, NUL, COM1 to COM9, LPT1 to LPT9, with or without an
  extension), `A name cannot end with a dot or a space.` and `A profile named <name> already exists.` (capitals do not count). Because
  NVDA does not read a description change on the field that has the focus, a refused name also opens a warning box with the reason,
  titled as the dialog; afterwards the focus goes back to the field with its text selected (in a check's window the box is not opened:
  the dialog records `<title>: <reason>` and the check reads it). The typed name loses its leading spaces and tabs (the settings file
  trims its values, so `current= PS5` would never be found again). Rename keeps the profile in use (a change of capitals alone is a
  rename; the same name exactly changes nothing). Delete asks `Delete Profile`, `Delete the profile <name>? Its saved settings and
  filters are removed.` with Yes and No (No the default); only the profile in use can be deleted, and after it no profile is in use and
  the working state stays.
- The unsaved-changes question `Profile`, `Save the changes to profile <name>?` with the buttons `&Save` (the default), `Do&n't Save`
  and `&Cancel` (decision 11), asked when switching to another profile, when closing the program and when choosing Save As (Save As
  first asks the question; Save writes the profile in use, and the new profile then gets the same state). At closing: Save saves and closes; Don't Save closes
  with the working state kept for the next start as before and the profile left as it is; Cancel keeps the program open (and cancels a
  Preferred GPU restart that asked for the close). A close from Windows ending the session does not ask.
- Loading a profile (choosing an entry that is not ticked), in order: its files are read (a failure: the notice `The profile <name> could
  not be loaded: <reason>.` in a box titled `Profile`, nothing asked, nothing changed); the question above if the profile in use has
  unsaved changes (Cancel puts the tick back), or, with no profile in use (also after Delete; the working state is stored nowhere),
  the question `Profile`, `Replace the current settings and filters with profile <name>?` with `Save &As...`, `&Replace` and `&Cancel`
  (Cancel the default and Escape; the owner's decision on the final review's I1, 2026-11-27, in the spec's Loading): Save As... opens
  the Save As dialog, so the working state is kept as a new profile first (the dialog cancelled: the load stops; OK: the load goes on to
  the chosen profile), Replace loads and Cancel stops; then the profile's settings are written over `yavcu.ini` keeping the PC's own keys, with
  `[profiles] current` the chosen name and the windows' places as the program stores them, and its filters over `filters.json`; then the
  program starts itself again with the same command line, as Preferred GPU's restart does. The PC's own keys (never in a profile, never
  replaced by a load, the spec's list): `[view] window_geometry`, `[preview] window_geometry`, `[filters] video_window_geometry` and
  `audio_window_geometry`, every `*_notice_shown` key, `[preview] initialized`, `[plugins] crashed`, `[filters] crashed`, `[plugins] off`,
  `[reshade] last_folder` and the `[profiles]` section; every other key, a key added later too, is the profile's, and a profile's
  yavcu.ini holds only those.
- The ReShade start folder (decision 13): with `[reshade] last_folder` empty and `<settings folder>\shaders` existing (the program's
  folder, `dist\bin\64bit\shaders` here), a new ReShade filter's Shaders folder starts there; that folder is not written to
  `[reshade] last_folder` (it would be the default again at the next start), any other folder is, as before.

How it works: `Settings::profile` (`[profiles] current`) and `SettingsText` / `SettingsFromText` in `core/settings` (the old file-local
`ToIni` made public, and the reading of text bytes: everything a profile does is on the text, so a key added later is the profile's
without a change; the header comment has a line for `[profiles] current`). `core/profiles` is pure: `IsPcKey`, `ProfileText` (the
header comment as it is, then each section that keeps a key; a section left with none is left out, so a profile has no `[plugins]`,
`[reshade]` or `[profiles]`), `MergeProfile` (the working text's header, the profile's keys, then the working text's PC keys; a profile
key the file lacks reads as its default), `SameFilters` (JSON values, key order does not count), `ProfileDiffers`, `CheckProfileName`,
`ProfileNameFromText`, `SortProfileNames`, `ProfileAnswer` and the texts. `core/profile_files` lists, reads, writes (each file with
`QSaveFile`, filters.json first, so a folder is listed once its yavcu.ini exists; the pair is not atomic), renames (`MoveFileExW`, so a
change of capitals works) and deletes (`QDir::removeRecursively`) the folders; a name that is empty, `.`, `..`, has a `/`, `\` or `:`, or
whose folder is not directly in the profiles folder gives an empty path and every function refuses it. `FilterChain::text` and
`Engine::filtersText()` give the running filters' filters.json text without a file. The window's part is `ui/main_window_profiles.cpp`
and the dialog `ui/profile_name_dialog`. The unsaved check (decision 4) is in memory: `ProfileDiffers(settings_, engine_.filtersText(),
<the profile's yavcu.ini>, <its filters.json>)`, the profile's files read from the disk each time; the settings side is
`SettingsText(SettingsFromText(...))` of the working text against that of the merged text, so the PC's keys do not count; it runs at
the end of every `saveNow` (a check's window too), on opening the File menu and after every profile action, and it changes the ticked
entry and the title in place (the entries are made again only on `aboutToShow` and after an action, never while the submenu may be
open). Every entry's slot is posted (`postProfileAction`: at once in a check's window, else `QTimer::singleShot(0, ...)`) so that a
question's box does not start its event loop inside a menu action's slot (File > Exit's `close()` is posted the same way, since it may
ask the closing question; the replace question's Save As... goes on to the load once the dialog's OK has run, posted too); the Save As dialog is opened with `open()`, and in a check's
window never modal and never activated. The load's order is above; from the moment the files are written `profile_loaded_` stops every
later write of the window (`writeSettingsAndFilters` returns false, so the debounced save, the filter windows, the preview, the
session-end save, the screenshots' `saveNow` and the closing save all do nothing; and no closing question), so nothing writes over the
loaded files. A profile load and a Preferred GPU restart cannot both run: `requestRestart` returns at once after a load, and
`chooseProfile` returns when a load or a restart is under way (and checks again after its question, whose box runs an event loop). The
restart is plan 23's path in `src/app/main.cpp`: `RunViewer` takes `QString *restart_failure_text`, set from the window after `exec`,
and `main` shows it, or Preferred GPU's text when it is empty (`The program could not be started again. Start it again yourself to use
the profile <name>.`). A check's window with the check-only switch only counts the restart (`restartRequestsForCheck()`) and the check
reads the written files. `RunViewer` calls `setNoClosingQuestion()` for timed and report runs, so the closing question never blocks
them. A profile without a filters.json (made by hand) loads as no filters and compares as `{"filters": []}`; a filters.json that is not
an object with a `filters` array cannot be loaded.

The checks: `unit` (`tests/test_profiles.cpp`: the PC keys out of `ProfileText` and kept by `MergeProfile`, unknown and later keys, every
name rule and its reason, capitals, `SameFilters` with keys in another order, `ProfileDiffers`, the texts with ` *`, `&1` and the tenth
entry; `tests/test_profile_files.cpp`: the folders, the guard of the names, rename onto a name differing in capitals; `tests/test_settings.cpp`:
the `[profiles] current` round trip, the header line, `SettingsText` is what `SaveSettings` writes); the `engine` check's two `plan 25`
lines (the filters as text are the saved file's filters; after a load they are the loaded file's, so a loaded profile has no unsaved
change); the `ui` check's section `ui_check_profiles.cpp`, in `<the check's temporary folder>\profiles-check` only (the check's windows
get that folder's `yavcu.ini`, `filters.json` and settings folder; no other check window has a settings folder, so they show `No
profiles` with the four entries disabled), silent and in the background, printing `profiles section: <s> s`: the submenu's place, texts,
object names, access keys and status tip; Save As with each bad name (the reason, the warning's text and the focus back in the field with
its text selected), a good name, the capitals clash; the mark in the entry and the title after a settings change and a filter change,
cleared by Save; the mark found on opening the File menu; Save As with unsaved changes; Rename; Delete answered No and Yes; the load
with the question answered Cancel (nothing changes), Don't Save and Save (the files written, the restart stopped by the switch and
counted, the PC's keys kept, `[profiles] current` the chosen name); a section "After the restart" that loads the written files as
the program's start does (`Engine::loadFilters`, `LoadSettings`) and finds no mark, with a Color Correction and a Gain filter; the
ReShade start folder (five lines); the closing question answered Cancel, Don't Save and Save; a profile named in the settings that
no longer exists is none; a load with no profile in use asks the replace question, answered Cancel (nothing changes), Replace (the
files written, the restart counted), Save As with the dialog cancelled (the load stops) and Save As with a name (that profile made
from the working state, then the chosen profile loaded); nothing outside the profile section's own folder was written.

Texts this plan added, flagged for the owner (decision 11 and others): the buttons `&Save`, `Do&n't Save` and `&Cancel` (Qt's Discard
button reads `Discard` on Windows); the status bar messages `Profile <name> saved`, `Profile renamed to <name>` and `Profile <name>
deleted`; the notices `The profile <name> could not be saved: its folder could not be written.`, `The profile <from> could not be
renamed to <to>.` and `The profile <name> could not be deleted.`; the restart failure text above; the load reasons `its yavcu.ini
could not be read`, `its filters.json could not be read`, `its filters.json is not a list of filters`, `the settings cannot be saved in
this run`, `the filters cannot be saved in this run` and `the program's settings or filters could not be written`; the save reason
`the filters could not be written` (the running filters gave no text); the replace question and its buttons `Save &As...`,
`&Replace` and `&Cancel` (the final fix pass); the object names
`profileNone`, `profileNameDialog`, `profileName` and `profileNameReason`; the leading spaces of a name taken off (decision 6); a
missing filters.json read as no filters (decision 8); the warning box for a refused name (the fix of d486b1d); a Preferred GPU restart
cancelled with the closing question (decision 9).

Known limits of plan 25: (1) loading a profile always restarts the program, which takes a few seconds; (2) a profile's capture device
that is missing at the start behaves as a missing device does today (the first-start choice may then mark the profile unsaved); (3)
profiles are kept next to the program, like yavcu.ini, so copying the program's folder copies them; (4) a profile holds `[preview]
open` and the preview's video settings (the spec's "everything"), so the preview opens or stays closed with the profile; (5) a Windows
logoff or shutdown closes without the question and keeps the working state (the spec), not checked by the `ui` check (it cannot end a
session); the flag that skips the question ends 10 s after Windows asked (main_window.cpp), so if Windows' "an app is preventing
shutdown" screen holds the end of the session for longer, the closing question can open during the shutdown (nothing is lost: the
working state was saved by `commitDataRequest`); (6) the unsaved check reads the profile's files at every save (small files), and a profile edited by hand while the program
runs counts as changed; (7) the ` *` can light up after a load when this PC cannot reproduce the profile exactly: the capture device is
missing or renamed, a filter cannot be set up (the plugin is off, the crash guard, an unknown type), a hand-edited value is corrected on
reading, or another filter type fills its defaults differently than the Color Correction and Gain filters the check tried; the
`ui` check could not do a real restart, so this is covered by owner step 65; also, a filter whose own saved settings change while it
runs keeps the ` *` lit; (8) in a check's window the title keeps the old profile's
name after a load (the window's settings are left as they were; a real run closes at once). Watch item for the owner's step 65: NVDA
reading of the refused name (the warning box is there because NVDA does not read a description change on the focused field).

Final build figures: the last `.\build.bat` (2026-11-27, the final fix pass, log `build\p25-fix-build.log`, not kept in git; 898.9 s of tests): no compiler warning; `unit` (505 tests, 0.42 s), `selftest` (185.6 s), `selftest-d3d10` (173.1 s), `ui` (295.9 s; in the pass's own `unit` and `ui` run, log `build\p25-fix-ui.log`, the section printed `profiles section: 11.5 s`; the foreground guard line, the keyboard focus line and the no-announcement line passed), `plugins` (2.04 s), `filters` (3.06 s) and `frc` (0.32 s) passed; `selftest-d3d12` (175.6 s) failed on two known timing lines only ("x4, a 15 fps game in the 60 fps pattern: the rate shown is 60 fps (within 1)", 58.0 shown, and the x3 line of the same game; see the flaky lines in Known limits) and passed on a rerun (174.5 s, log `build\p25-fix-d3d12-rerun.log`); in task 5's run `selftest-d3d10` failed once on its "Adaptive 20 fps frame-times" line and passed on a rerun; `engine` (62.8 s) failed on its one known line only ("the log has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi: Failed to initialize: 8889000A`, which fails on every run on this PC); its two `plan 25` lines passed. The live and first-run checks of plan 25 were not run, and neither were `run.bat` and the viewer; the user's settings, filters and profiles were not touched.

Plan 24 (ReShade effects) was built on the branch `plan-24-reshade-filter` (from `master` at 58e8921; merged into `master` on 2026-11-27). Spec
`docs/superpowers/specs/2026-11-26-reshade-filter-design.md` (approved by the owner on 2026-11-26), plan
`docs/superpowers/plans/2026-11-26-yavcu-plan-24-reshade-filter.md` (decisions and constraints in `.superpowers\sdd\p24-constraints.md`,
one report per task in `.superpowers\sdd\task-N-report.md`). Commits: ea5155e (task 1: ReShade's effect compiler and the program's
compile step), d380f07 (task 2: the effect's settings and its uniform bytes), cef7dff (checks stay in the background, see below),
5141508 (task 3: the runtime on a Direct3D 11 device), 8e6915d (task 4: the ReShade filter), c272ef1 (task 4: fewer panel rebuilds),
57583b3 (task 5: the filter window, the panel and the ui check), 8af7bde (task 5: focus after OBS's refresh) and the commit "Plan 24 task
6: HANDOFF" (this file). What the owner gets: the filter type `ReShade effect` (id `yavcu_reshade_filter`) in the Add list of Video >
Filters..., added, ordered, switched off and on (F7 included), removed and saved in `filters.json` like any filter. Its properties, in
order: `Shaders folder` (a folder path with Browse; a new filter starts in the folder last used), `Effect` (`None`, then the `.fx` files
of the folder and its subfolders, sorted by their relative paths with backslashes, such as `SweetFX\CAS.fx`; refilled when the folder
changes), `Technique` (shown only when the effect has more than one; the first by default), one setting for each uniform of the effect,
`Preprocessor definitions` (one `NAME=value` per line; long description `One NAME=value per line, applied before compiling.`) and
`Status` (read-only; Tab reaches it and the screen reader reads it as `Status: <text>`). The settings (decision 4): a `bool` is a tick; a
scalar with `combo`, `list` or `radio` and `ui_items` is a list; a `float3` or `float4` with `ui_type = "color"` is a colour picker
(with alpha for `float4`); any other numeric scalar is a slider when its `ui_type` is `slider` or `drag` and it has both `ui_min` and
`ui_max` (an int slider for `int` and `uint`), else a number field (from -1000000 to 1000000 when it has no limits; `ui_step` or, for a
slider, a hundredth of the range); a vector without a colour type gives one control per component, labelled `<label> X`, `<label> Y`,
..., each by the scalar rule (so a vector with `slider` or `drag` and both limits gives sliders, not number fields); the label is
`ui_label` (else the uniform's name), `ui_tooltip` is the long description (the screen reader reads it), a `ui_category` is a group
box named by the category (OBS's group boxes are named by their title), each setting starts at the uniform's initial value (Defaults in
the window gives every uniform its initial value; as for every OBS filter it also resets the folder to the last folder and the effect
to `None`); matrices, arrays, uniforms with a `source` annotation, `hidden`, `noedit` and `ui_type = "hidden"` have no setting. The
setting's key is `<effect>|<uniform>` (`.x`, `.y`, `.z`, `.w` for a component), so the values stay with their effect when another
effect is chosen and back, and `filters.json` carries them. The Status (decision 9): `No effect chosen`, `Compiling...` while a compile
runs, `Compiled: <technique>, <n> passes` (`1 pass` for one; the technique is its `ui_label`, else its name) and `Could not compile:
<first error>` (its file relative to the shaders folder, such as `SweetFX\CAS.fx(12, 3): error X3004: ...`). `[reshade] last_folder` in
`yavcu.ini` keeps the folder last used (empty at first; `Settings::reshade_last_folder`, set by `MainWindow` at start and copied back
in `filtersChanged`; decision 13). How it works: ReShade 6.8.0's preprocessor, lexer, parser, symbol table and HLSL generator are
vendored unchanged in `third_party/reshadefx/` (17 files with their SHA-256 values and the way they were taken in its `README.txt`;
the licence is copied to `third-party-licences/reshadefx.txt` by the build; the DXBC, DXIL, GLSL and SPIR-V back ends are left out,
since the program runs `D3DCompile` itself) and built as their own static library `reshadefx`; `src/reshade/` is the program's
library `yavcu_reshade` (no libobs): `effect_compiler` (the preprocessor with ReShade's standard macros first, so a definition cannot
change them, then the filter's definitions, then the default depth definitions and the compatibility macros: decision 8; include paths
the effect's folder, then the shaders folder; HLSL for shader model 5 per entry point; errors as text), `effect_settings` (pure: the
uniforms to settings and the settings to the uniform buffer's bytes, with the special uniforms `timer`, `frametime`, `framecount`,
`random`, `pingpong` and `date`; every other source, such as the mouse and the keys, is 0: decision 15) and `effect_runtime` (the
effect's textures with their formats and mip levels, `source=` pictures, samplers, the uniform buffer, each pass with its render
targets, clear, blend, stencil, viewport, primitive and vertex count, `GenerateMipMaps` and compute passes, on a given
`ID3D11Device`; `COLOR` is a copy of the picture and `DEPTH` a 1x1 texture of 0: decisions 14 and 15). `reshade_filter` (compiled into
`yavcu_engine`, registered by the engine as its own types are) draws the parent into its own `gs_texrender` at the source's size, takes
libobs's device and textures (`gs_get_device_obj`, `gs_texture_get_obj`), runs the technique, and draws the output with libobs's default
effect, with alpha 1; without a compiled effect it passes the picture through. Every raw Direct3D call runs between
`SwapDeviceContextState(private state, &previous)` and `SwapDeviceContextState(previous)`: libobs's Direct3D 11 renderer caches what it
bound and skips calls that look unchanged, so saving single bindings would not do (decision 12). The compile cache is keyed by the
preprocessed text (it holds the included files, the definitions and the size; 8 entries per filter, on the worker; decision 6), a
changed definitions text waits 500 ms for the typing (decision 7), a setting takes effect at the next frame without a recompile. The
panel (decisions 10 and 11): `FilterPanel` asks the filter for the effect's defaults in `FillCopy` (`ApplyReshadeDefaults`), and for
every filter the info text (`OBS_TEXT_INFO`, the Status) is a tab stop named `<row label>: <text>` (`FixInfoTexts`) and a multi-line text
field moves the focus on Tab. Work moved off the graphics thread (the controller's decision, after the plan): the preprocessor, the
parser, the HLSL generation and `D3DCompile` run on a worker thread of each filter, and so does the decoding of the `source=` pictures
(`PrepareEffectData`); the output shader is compiled once per process; only the creation of the Direct3D objects and the swap happen on
libobs's graphics thread. The previous effect keeps drawing until the new one is ready (or the picture passes through when there is
none), the Status reads `Compiling...`, a result for settings that have changed since is dropped, and a failed compile or a failed
`create` leaves no effect: the picture is plain, with the `Could not compile:` status. The final review's fixes: the worker sets the
Status of its result itself and the filter's update asks for the compile at the last size it was drawn at, so the Status is right
while the filter is not drawn (unticked, F7 off); the definitions' 500 ms wait is the worker's; plan 15's crash guard keeps its marker
after a step on a ReShade filter until the filter has no compile or creation pending (`ReshadeFilterBusy`, polled by a holder thread
in `FilterChain`, at most 5 s, so the window never waits for a compile); after Defaults the folder is today's last folder, as the
panel shows; the Status label is plain text. During a recompile for a new
source size the old effect refuses to draw at the new size, so the picture passes through until it is ready. More panel work found by
the checks: the panel is rebuilt only when its rows change (the rows, not the Status), the Status is updated in place by a 200 ms
timer while a ReShade filter is shown (so `Compiling...` and the result show without a rebuild, on the same label, with the focus on
it), the keyboard focus and the cursor of a text field are kept through a rebuild and through OBS's own refresh of the rows (the
folder's Browse), and a fault of plan 15's panel was fixed: the controls of an OBS group were collected twice (`QFormLayout::itemAt`
also returns a row's spanning item), which broke the tab order and named the group's controls before their own rows; no filter before
this one had a group. The checks stay in the background (cef7dff, owner's request; the paragraph is under "Build and run"): the check
windows are shown without activation (`src/app/background_windows.*`), `core/foreground_guard` prints `no window of the check became
the foreground window` in every entry, and the fullscreen sections go to the last display, except the fullscreen-from-maximized one;
the owner saw trouble with Alt+Tab while the checks ran, and the old check windows taking the foreground is the likely cause (not
proven). The checks: unit (`tests/test_effect_compiler.cpp` and `tests/test_effect_settings.cpp` on the program's own test shaders in
`tests/reshade/`, with the `Sub` folder: the compiler, its macros, definitions, includes and errors, and the settings mapping and the
uniform bytes both ways; `tests/test_settings.cpp`'s `[reshade] last_folder` round trip and header line); the engine check's section
`reshade runtime` on its own Direct3D 11 device (two passes through a half-size render target with a texture from the textures folder,
a uniform's value from the settings, a compute pass into a storage texture, a cleared target with a generated mip level and additive
blending, `framecount`, a missing `source=` texture named, and every test effect but `YavcuBroken.fx` through `D3DCompile`; 0.1 s) and
its section `reshade filter` on the test pattern through the frame tap (the type listed, pass-through with no effect, the colour
halfway to the texture's, a changed setting without a recompile, libobs's next filter still drawing, Filters Enabled, saved and loaded
with its settings, a broken effect's status with the picture unchanged, the definitions reaching the preprocessor, the cache, a panel
not rebuilt by a recompile with the same rows, the crash marker kept until a delayed compile and its runtime are done while the step
returns at once, a change compiled while the filter is unticked, Defaults keeping the last folder, removal; 10.4 s), and
`PrintOwnerShaders` (see below); the `ui` check's section
`ui_check_reshade.cpp` in the real filter window (the type in the Add menu, the controls named, the folder's list and
`[reshade] last_folder`, the settings in the file's order with labels, descriptions, groups and initial values, Tab order, a changed
setting reaching the filter, the technique list, the Status in place and its focus, a broken effect's status, the focus and the cursor
through a rebuild and through OBS's refresh, filters.json, removal; about 4 s). The owner's shaders are printed by the engine check,
not judged: in the task 4 run all 32 effects of `C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED\reshade-shaders\Shaders`
compiled (SweetFX, Deband, DisplayDepth, LUT, Daltonize, UIMask; 122 ms for all of them on the threads); the final run's
figures are below. Limits found while building: 1D and 3D textures are refused with an error (a LUT effect
that uses a 3D texture will not compile); images load through `QImageReader`, so PNG works, JPEG or other formats would need Qt's
imageformats plugins next to the program (not tried), and DDS is not supported. Watch item: a libobs crash in
`obs_source_video_tick` (a null filters array: a libobs race between a filter's add or remove and its show and activate loops) was seen
once in a `ui` run while the plan was built; it has not happened again in the runs of the entries since. The live check and the first-run
check were not run by the implementers (the live check has no ReShade filter of its own; "Live runs of plan 24" below), and neither
were `run.bat` and the viewer; the user's settings and filters were not touched. Final build figures: the final review fix
pass's last `.\build.bat` (2026-11-27, log `build\p24-last-build.log`, not kept in git; 881.0 s of tests): no compiler warning;
`unit` (0.59 s), `selftest` (184.1 s), `selftest-d3d12` (173.1 s), `selftest-d3d10` (172.0 s), `ui` (283.5 s), `plugins` (1.9 s),
`filters` (2.8 s) and `frc` (0.3 s) passed; `engine` (62.6 s) failed on its one known line only ("the log
has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi: Failed to initialize: 8889000A`,
the VB-Cable monitor device on this PC, which fails on every run here; not from this branch); no other line of the engine check
failed, the leak lines and the foreground guard line passed. The engine check's `owner's shaders` lines: 32 of 32 effects of the
owner's folder compiled (through the preprocessor, the parser and `D3DCompile`, 108 ms for all of them on the threads), so no first
error to report; the `reshade runtime` section took 0.1 s and the `reshade filter` section 10.4 s (the change on the guarded filter
returned after 16 ms, with the worker held up 1.5 s by the check). The libobs crash in
`obs_source_video_tick` did not show up.

Plan 23 (preferred GPU) was built on the branch `plan-23-preferred-gpu` (from `master` at c9dae36; not merged). Spec
`docs/superpowers/specs/2026-11-26-preferred-gpu-design.md` (approved by the owner on 2026-11-26), plan
`docs/superpowers/plans/2026-11-26-yavcu-plan-23-preferred-gpu.md` (decisions and constraints in `.superpowers\sdd\p23-constraints.md`,
one report per task in `.superpowers\sdd\task-N-report.md`). Commits: c2ec55b (task 1: the GPU names, texts and setting), 32423e6 (task 2:
the adapter list, the start decision, the engine on a chosen adapter with its retry; it also releases `libobs-winrt.dll` after
`obs_shutdown`, because a second libobs start in one process crashed while plan 21's window capture kept it loaded), 97f3a60 (task 3: the
output devices follow the engine's adapter, the start decision in `RunViewer`, the self-test's second run on the other adapter), 8e90bd9
(task 4: the menu, the restart, the notice, the renderer field), 8ed27f6 (task 5: the live check's `--gpu`, `run-check.ps1 -Gpu`, this
file) and the final review fix commit "Plan 23: final review fixes" (Automatic for a missing saved name, no restart when the settings
cannot be saved, the ui check's exact Renderer description, the game capture plugin keeps its compatibility list until exit, this
file). What the owner gets: Video > `&Preferred GPU` (object name `preferredGpu`) after Renderer, with `&Automatic` (the first
adapter, today's behaviour, the default) and one entry per adapter, `&1 <name>`, `&2 <name>`, ... (`gpuAutomatic`, `gpu1`, `gpu2`, exclusive
ticks on the saved choice, Automatic when the saved adapter is missing) and the status tip `The graphics card the whole program uses:
capture, scaling, frame generation and presenting. Takes effect when the program starts again.` The access key is P, not the spec's G
(Frame Generation has G and the ui check's line that no two Video entries share a key may not be weakened; decision 2, flagged to the
owner). Choosing another entry than the ticked one saves it and asks `Restart now to use <name>?` (Automatic: `Restart now to use the first
GPU?`; title `Preferred GPU`, Yes default): Yes saves the settings, closes the window and starts the program again with the same command
line once the instance lock is released; No shows `The preferred GPU is used at the next start.`; the same entry again does nothing,
except Automatic while it is ticked only because the saved name is missing: that clears the name, asks nothing and shows `The preferred
GPU is set to Automatic.` When the settings cannot be saved in this run (saving off or a failed write), Yes restarts nothing and both
answers show a box (title `Preferred GPU`) `The settings cannot be saved in this run, so the preferred GPU cannot be kept. Start the
program again to try once more.` (the save-failure notice may also appear). The
notices, once per start as a pop-up and not saved: `The preferred GPU <name> was not found; the first GPU is used.` (the setting is kept)
and `The preferred GPU <name> could not start (<reason>); the first GPU is used.` The status bar's renderer field (object name
`rendererField`; the advanced status bar has no GPU field) has the tooltip `GPU: <name>` and the accessible description `Renderer, on the
GPU <name>`, its text stays the renderer. The setting is `[video] gpu=<name>` (empty or missing: Automatic; unknown values kept; a second
adapter of the same name is written `<name> #2`). How it works (the plan's decisions 3 to 8): the adapter is decided once in `RunViewer`
after the settings are loaded and before the engine starts (`ChooseGpu`, `StartEngineOnGpu`; the windows decide nothing and take
`engine_.adapterIndex()`); Automatic is DXGI adapter 0 and so is the fallback; when libobs cannot start its graphics on the chosen
adapter the engine starts again on DXGI 0 in the same run, before any window (`Engine::videoErrorReason`); the engine reads the adapter of
libobs's Direct3D 11 device back (its LUID, found in `ListAdapters()`), so the checks prove where libobs really runs; the three output
devices call `EnumAdapters1(index, ...)` with the engine's index, and the frame tap, the scaling chain, the generator, AMF FRC and the
preview follow the devices they are given; `MainWindow::requestRestart()` saves and closes only when `saveNow()` (now `bool`, true only when the settings were written) wrote the
settings, `RunViewer` reports `restart`, and `main`
starts the program again after the block that holds the `InstanceLock`. The checks: `unit` (`tests/test_gpu_choice.cpp` and the settings'
round trip); the engine check's section starts the engine on each adapter (both on this PC, 3.0 s: the name, the DXGI index, 30 frames in
order through the frame tap, a device on that adapter opens the shared texture) and the failed start on the second adapter
(`failAdapterForCheck`: started again on DXGI 0 with the notice); the self-test's run on the other adapter (`selftest_gpu.cpp`, Direct3D 11
only; 6.9 s): on the integrated AMD Radeon(TM) Graphics 90 of 90 frames presented, 0 dropped, display 91 timed 0 missed, pickup to screen
25.95 ms, the presented picture right, and the program's own generator 67.9 ms per made frame at 1080p (printed, not judged; 1.7 ms on
the RX 7900 XTX); the `ui` sections `ui_check_gpu.cpp` (the place, texts, keys, ticks, the field, No and Yes answers by the check's own hooks
so a check never restarts anything, the missing-name notice once) and the restored window; the live check's `--gpu` and `run-check.ps1
-Gpu` (the `gpu:` line and two checks in every live run: the engine's adapter is the asked entry's written name, the first row's for 0,
and the window's `preferredGpu` tick is the asked entry). The live and first-run checks were not run by the implementers; the controller's
runs are asked for in "Live runs of plan 23" and owner step 63 is below. Not tried live: `--gpu` itself (a live run needs the console), only
the script's refusals (`-Mode ui -Gpu 2`, `-Mode selftest -Gpu 1`, `-Mode live -Gpu ''`: all exit 4, nothing started); the restart's Yes
path was run by no check, by rule. Final build figures: the task 5 `.\build.bat` (2026-11-26, log `build\p23-t5-build.log`, not kept in git;
the nine entries 862.8 s of tests): no compiler warning; `unit` (0.35 s), `selftest` (183.2 s), `selftest-d3d12` (172.3 s),
`selftest-d3d10` (171.5 s), `ui` (278.4 s), `plugins` (1.9 s), `filters` (2.8 s) and `frc` (0.3 s) passed; `engine` (52.1 s) failed on its
one known line only ("the log has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi: Failed
to initialize: 8889000A`, the VB-Cable monitor device on this PC, not from this branch). The final review fixes' `.\build.bat`
(2026-11-26, log `build\p23-ff-build.log`, not kept in git; 862.5 s of tests): no compiler warning; `unit` (0.31 s), `selftest` (182.7 s;
the other adapter's run 6.9 s, 91 timed, pickup to screen 20.42 ms), `selftest-d3d12` (172.4 s), `selftest-d3d10` (171.0 s), `ui`
(279.2 s), `plugins` (1.9 s), `filters` (2.8 s) and `frc` (0.3 s) passed; `engine` (51.8 s) failed on the same known line only.

Plan 20 (generator quality) was built on the branch `plan-20-generator-quality` (from `master` at 227132a; not merged). Spec
`docs/superpowers/specs/2026-11-22-generator-quality-settings-design.md` (approved by the owner on 2026-11-26), plan
`docs/superpowers/plans/2026-11-26-yavcu-plan-20-generator-quality.md` (decisions and constraints in `.superpowers\sdd\p20-constraints.md`,
one report per task in `.superpowers\sdd\task-N-report.md`). Commits: 24e7c82 (task 1: the values and the settings), b32ee7e (task 2:
the generator and the bench), a75fe2a (task 2b: the pan line for Performance Mode at 100 % is printed, the owner's decision), 9c4c977
(task 3: the menus in both windows) and the task 4 commit (the live check's flags, this file). What the owner gets: in Video > Frame
Generation, after Target Frame Rate... and a separator, `Flow Scale` (100 %, 50 %, 25 %, exclusive ticks, 100 % the default) and a
`Performance Mode` tick, with the status tips that say the settings are the program's own generator's (Adaptive, x3 and x4) and are kept
and unused with Off, Auto, Always x2 and Driver; the messages `Flow scale 50 %` and `Performance mode on` (the preview's with the
prefix `Preview: `); the settings `[framegen] flow_scale` and `performance` with the warning `framegen.flow_scale=<value>: expected 100,
50 or 25; the default is used`; the preview window's own entries and `[preview] flow_scale` and `performance`, copied at the first open and
by Copy Settings from Main Window. They take effect at once. How it works (the plan's decisions 2 to 7): `core/generator_quality.{h,cpp}`
holds the values; `FrameGenerator::setQuality` keeps them across `release()` and `resize()` and on a change forgets the pair and its
fields. The motion search stops at level 0, 1 or 2 for 100, 50 and 25 %; each level below the stopping level is an expansion, one
`cs_refine` dispatch with `refine_expand = 1` that takes the parent's doubled vector as it is and stores its mean-removed sum and
brightness change (no candidates), so level 0's field, the noise measurement, the forward-backward check, the layers, the warp and
`readField` run at the frame's size unchanged (level 1 skipped at 25 % is written straight to the smoothed field and not smoothed; level
0 gets the frame-size smoothing once). The constant buffer grew from 144 to 160 bytes by two constants, `half_pixel` (0 in Performance
Mode) and `refine_expand`. Performance Mode runs one smoothing pass at the smaller levels (`small_level_passes_`, 1 instead of 2) and the
half-pixel step skipped is that of `cs_layers`' window match (only the plain offset is tried); the noise measurement's `HalfPixelCost`
is not skipped, since it sets which blocks match badly. In Performance Mode the level-3 scene-cut counts come from a field smoothed once
instead of twice (a slight change to the cut judgement). `IPresenter::setGeneratorQuality` reaches the generator through
`D3D11Presenter` (all three renderers); `OutputStage::setGeneratorQuality` is asked from any thread and applied by the output thread
(`generatorQuality()` gives the last asked value). The checks: `unit` (the values, parse, names, messages, the settings' round trip and
warnings); the generator bench's `CheckQualitySettings` (the bench's six settings: the bar placed exactly at every one, 615.00 and 679.00,
within 1, 2 and 4 pixels at 100, 50 and 25 %; times in "The program's own frame generator: what the bench measured": the bar 1.71 to
1.73 ms at 100 %, 1.62 to 1.63 with Performance Mode, 1.44 to 1.46 at 50 %, 1.33 to 1.35 at 25 %; the pan 1.72 at 100 %, 1.53 to 1.57 at 50 %,
1.48 to 1.51 at 25 %; Performance Mode at 100 % judged faster on the moving bar only, by the owner's decision of 2026-11-26, and its pan
time printed); the `ui` section `src/app/ui_check_quality.cpp` (the entries, messages, settings, ticks, the stage's value, Adaptive with 25 %
and Performance Mode running, the preview's entries and Copy Settings, the restored window; `CheckAdaptive`'s list of the Frame Generation
entries has 12 entries now); the live check's `--flow-scale` and `--performance` (`run-check.ps1 -FlowScale`, `-Performance`) and its
`generator quality:` line. The live and first-run checks were not run by the implementers; the controller's runs are asked for in "Live
runs of plan 20" and owner step 60 is below. Not tried live: `--flow-scale` and `--performance` themselves (a live run needs the console),
only the script's refusals (`-Mode ui -FlowScale 50`, `-Mode live -FlowScale 75`, `-Mode selftest -Performance`: all exit 4, nothing
started). Final build figures: the task 4 `.\build.bat` (2026-11-26, log `build\p20-t4-build.log`, not kept in git; the nine entries 855.5 s of
tests): no compiler warning; `unit` (0.4 s), `selftest` (177.5 s), `selftest-d3d12` (174.0 s), `ui` (275.5 s), `plugins` (2.0 s), `filters`
(2.9 s) and `frc` (0.3 s) passed; `selftest-d3d10` (173.6 s) failed on known load-dependent Adaptive lines only ("uneven repeats (2, 3, 2, 3)
in the 60 fps pattern": the real rate read within 1, one frame shown per monitor refresh, the thread woke at most 4 ms late) and passed on
its rerun (173.9 s); `engine` (49.2 s) failed on its one known flaky line only ("the log has no failed sound device change and no audio
monitor warning or error": `audio_monitor_init_wasapi: Failed to initialize: 8889000A`, the VB-Cable monitor device on this PC, not from
this branch).

Plan 22 (game capture) was built on the branch `plan-22-game-capture` (from `master` at a88789b; not merged). Design
`docs/superpowers/specs/2026-11-22-game-capture-design.md`, plan `docs/superpowers/plans/2026-11-22-yavcu-plan-22-game-capture.md`
(constraints and decisions in `.superpowers\sdd\p22-constraints.md`, one report per task in `.superpowers\sdd\task-N-report.md`: tasks 1,
2 with its fixes 2b and 2c, 3 and 4). Commits: ed52a47 (task 1: the plugin, the names and the settings), b01f567 and ca35040 (task 2:
the game source, its signals and sound, the test program and the engine check; fixes), 2a7cbec (the checks are silent by default,
asked for by the owner on 2026-11-25; see "Check modes" below), 516facd (task 3: the Game page), 5f46ac8 (task 3b: the Game page by keyboard), c084e09 (task 4: the live
check's game, this file), 26ef2ae (HANDOFF fixes) and the commit "Plan 22: final review fixes" (the hook wait per module load, the
reason on the message page when the plugin did not load, these notes). What the owner gets: File > Capture Source... has a fourth choice, `&Game` (access keys of the choices C, W,
D, G), whose page has `Any &fullscreen game` (default) and `A specific w&indow:` (the spec's `A specific &window:` clashed with the
Window choice's W, so its key is I), the window list (`gameWindowList`, accessible name `Game windows`, rows as the Window page's,
off while Any is chosen) with `&Refresh`, `Capture the mouse &pointer`, `Use the &anti-cheat compatibility hook` (ticked, OBS's
default) and `Include the game's &sound`, and a line (`hookLine`) `Hook: OBS Studio's signed hook (installed)` or `Hook: this
program's own hook (unsigned; anti-cheat in online games may block it)`. A game in exclusive fullscreen, windowed or borderless is
captured (Direct3D 9, 10, 11, 12 and OpenGL; Vulkan only with OBS Studio installed). Until a game is hooked the picture page says
`Waiting for a game to go fullscreen.` or `Waiting for <title>.`; when the game ends it waits again. The capture field names the
hooked game's window title; before the first hook in Any mode it reads `Game capture`. The game's sound is that program's sound
(`wasapi_process_output_capture`, "same executable" priority), made when the hook reports in and kept when the game ends (a new
hook of another program replaces it); plan 21's once-only sound box (its text says "window") is shown for a game too. Settings:
`[capture] kind=game`, `game_mode=any|window`, `game_anticheat`, and plan 21's `window_title`, `window_class`, `window_exe`, `cursor`
and `window_sound` for the Game page's window and ticks (a bad `game_mode` warns `capture.game_mode=<value>: expected any or window;
the default is used`; the kind warning lists `card, window, display or game`). If the plugin did not load the Game choice is greyed
with the reason. How it works: OBS's `win-capture` is still never loaded. The program builds `yavcu-game-capture.dll`
(`src/game_capture/`, in `dist\bin\64bit` beside `yavcu.exe`), a libobs plugin that compiles OBS's `game-capture.c`,
`load-graphics-offsets.c`, `app-helpers.c`, `audio-helpers.c`, `cursor-capture.c`, `nt-stuff.c`, `compat-helpers.c`, the ipc-util pipe
code, the inject library and `obfuscate.c` in place (OBS's options, `/W3`; nothing under `obs-studio/` changed) with two files of the
program's own (`/W4`): `plugin_main.c` (registers only `game_capture`, loads the graphics offsets) and `hook_files.c` (replaces
`game-capture-file-init.c`; no copy, registry write or download). The engine opens it from the exe's folder with the data path
`dist\core\win-capture\data` (read only: the helpers, the fallback hooks, `compatibility.json`), creates `game_capture` for the Game
kind (`capture_mode` `any_fullscreen` or `window`, `window` = the window text, `priority` 2, `capture_cursor`, `anti_cheat_hook`) and
follows its `hooked` and `unhooked` signals (the handlers only set fields under a mutex; the sound source is made on the owner
thread in `updateWindowCapture`, which for a game acts at every call). `game_capture` draws itself, so plan 21's tap rule applies
unchanged (pickup in the rendered callback, changed frames only, 400 ms keep-alive). The hook choice and why: OBS Studio's installed,
signed hook first, read only from `C:\ProgramData\obs-studio-hook` (`get_hook_path` takes `graphics-hook32.dll` or
`graphics-hook64.dll` there when the file exists; the dialog's line says which, and counts the hook as installed when both files
exist); the build's own unsigned hook from the data folder is the fallback when OBS Studio is not installed. Why: anti-cheat in
online games trusts OBS's signed hook and may block an unsigned one, and the program must not replace the signed files OBS Studio
uses (in plan 1 loading `win-capture` did exactly that). A hook of a newer major version than the build's is refused by
`game-capture.c` (the log says why). What is never written: nothing under `C:\ProgramData\obs-studio-hook`, no Vulkan layer key under
`HKCU` or `HKLM\SOFTWARE\Khronos`, no compatibility-list download; the engine check snapshots both (names, sizes and times of the
hook folder's files, the layer keys' values) before and after its game section and fails if they differ. The plugin creates its own
config folder `<plugin config>\yavcu-game-capture` as OBS's win-capture does for its own. Timings: with the check's game already
running, the hook reports in about 2 s after `setCapture` (2046 to 2062 ms in the runs); a game started after the capture takes about
8 s (OBS's own: the window search runs every 2 s, a new process is waited 3 s, and the anti-cheat helper's first look finds the hook
not loaded yet and retries 3 to 4 s later). Check modes: the unit tests (the kind and mode values and parse, the settings round trip
and warnings, the hook line texts); `tests/game_capture_target.cpp`, the check's own program `yavcu_game_target` (a 320x200
`WS_EX_NOACTIVATE` window, class `YavcuGameTarget`, title `YAVCU game target`, a Direct3D 11 flip swap chain cleared to
RGB(255,128,0) and presented 60 times a second; built into `build\app\tests\RelWithDebInfo`, never into `dist`); the engine check's
"game capture plugin" and "game capture" sections (the plugin is available, `game_capture` registered, the installed-hook test
matches the folder; the game started twice with game capture already set up in window mode and sound on: waiting text before it,
hooked within 10 s of `setCapture`, the tap's newest frame's centre pixel within 8 of the colour, the name, the sound source and its
window text, the log's `[yavcu-game-capture] hook:` line naming the installed hook first and, after
`Engine::forceOwnHookForCheck(true)` (the plugin's exported `yavcu_game_capture_force_own_hook`), the data folder's own hook; the
game ended: not hooked and waiting within 5 s, the sound kept; the snapshot unchanged); the `ui` check's section "game capture source
(plan 22)" (`ui_check_game_capture.cpp`: the Game page by keyboard and in its texts, names, tab order and access keys unique
over the four pages, the modes and the list switching, the hook line against the PC, `apply` for Any and a window, the greyed choice
through `Engine::forceGameUnavailableForCheck`, then the check's game captured in window mode: its colour in the window within 10 s,
the capture field `YAVCU game target, 200p`, the settings, the sound source, the waiting message after it ends, the saved game as a
`(not open)` first row, back to the test pattern; Any fullscreen game is never captured in the check, since it could hook a real
program. The keyboard part walks the Game page with real key events: the dialog is made Qt's active window with
`QApplication::setActiveWindow` (Windows is never asked to activate it, which the foreground watch confirms) and each key is sent to
the application's focus widget; it checks the access keys Alt+G, C, W and D (each chooses its page with the focus on its choice), Alt+I,
Alt+F and Alt+R from another control, Tab and Shift+Tab chains (from the Game choice into the chosen mode and on to OK and back, the
other mode and the disabled list skipped), Down and Up between the two modes (the key moves the focus and chooses the mode), and that
the two modes are one exclusive group. Also a saved Game choice with the plugin not
loaded: `Engine::forceGameUnavailableForCheck` then makes no game source, and the message page says the engine's reason and `Choose
File > Capture Source.`); `ui` takes the game from ctest's `--ui-check <report> [plugin folder] --game-target <path>`. The checks are silent by default (plan 22 task 2c, owner request
2026-11-25; the paragraph under "Check modes" in "What exists"): `YAVCU_CHECK_SOUND=1` or `run-check.ps1 -Mode selftest|ui -Sound`
gives real sound. The `engine` entry's `audio_monitor_init_wasapi 8889000A` line fails in every run on this PC (the 16-channel
VB-Cable monitor device), so `engine` keeps showing it; it is environmental, not from this branch. The live check's game (task 4): `yavcu --live-check <report> <seconds> --game [title text] [fps] ...`
(`run-check.ps1 -Mode live -Game <text>`, live only, exclusive with `-Device` and `-Window`; refusals exit 4: "-Game applies to the
live mode only and cannot be used with -Device or -Window. The check was not started.") takes the device text's place and is taken
off in `main.cpp` after `--window`'s: without text (the next argument is another option, or none) or with an empty text any
fullscreen game is captured; with text, the first window whose title contains it (case-insensitive, topmost first, console windows
skipped, read from the wide command line) by game capture, with the game's sound. Because the text is the argument after `--game`
unless it begins with `--`, the positional arguments that follow need it before them; `run-check.ps1` always passes it, empty for
any: `-Game ''` is any fullscreen game (PowerShell gives no value-less `-Game`). The report prints `game: any fullscreen` or
`game: <row text>` (`game: none matches "<text>"` fails the check), waits up to 30 s after the warm-up for the hook (`the game was
hooked N s after the warm-up (hooked: yes|no)`, then 1 s more) so the measuring period covers the game, and prints at the end `game
hooked at the end of the period: yes|no, title: <the capture field's name>`, a check line ("a game was hooked during the measuring
period") that fails when none was. The frame figures are judged as for a window (the capture's own timestamps give the rate); `-Fps`
is not used by a game but is still needed with `-FrameGen`. The first-run check is unchanged. The live and first-run checks of plan
22 were not run by the implementers; the controller's runs are asked for in "Live runs of plan 22" and owner step 62 is below. Not
tried: `--game` itself (a live run needs a game), only the script's refusals (`-Game` outside the live mode, with `-Window`, with
`-Device`: all exit 4) and that the program builds. Findings: a game window with `WS_EX_NOACTIVATE` hooked and drew (the test program
has the style); OBS's hook took 8 s on a game started after the capture (the check's timer was changed to start when `setCapture`
is called, with the window already shown); the dialog's access-key clash above. Final build figures: the task 4 `.\build.bat` (2026-11-26, log `build\p22-t4-build.log`, not kept in git; the nine entries 826.9 s of tests): no compiler warning; `unit` (0.4 s), `selftest` (174.1 s), `selftest-d3d12` (170.5 s), `selftest-d3d10` (170.3 s), `ui` (257.5 s), `plugins` (1.9 s), `filters` (2.8 s) and `frc` (0.3 s) passed; `engine` (49.1 s) failed on its one known flaky line only ("the log has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi: Failed to initialize: 8889000A`, from the test-pattern part of the check, not the game sections) and failed the same way on two reruns (49.1 s each); every game capture line passed in all three runs, the game hooked 2047 to 2062 ms after `setCapture` (installed hook first, then the own hook), and the snapshot of `C:\ProgramData\obs-studio-hook` and the Vulkan layer keys was unchanged.

Plan 21 (window and display capture) was built on the branch `plan-21-window-capture` and merged into `master` on 2026-11-22 at af357fc. Design
`docs/superpowers/specs/2026-11-22-window-and-display-capture-design.md`, plan
`docs/superpowers/plans/2026-11-22-yavcu-plan-21-window-and-display-capture.md`; the decisions the plan added to the spec are in
`.superpowers\sdd\p21-decisions.md` (the constraints in `p21-constraints.md`, one report per task in `p21-task-N-report.md`; the
tasks are 1, 2, 3, 2b, which came after task 3's review, and 4). What the owner gets: File > Capture Device... became File > Capture
&Source... (object name `captureSource`, Ctrl+D, still the first File entry), one dialog (title `Capture Source`) with three choices:
`&Capture card` (today's page, unchanged apart from the Device label, now `D&evice:`, access key E, because D is the Display choice's),
`&Window` (a list of the open windows, rows `<title> – <program>.exe`, `windowList`, accessible name `Windows`; `&Refresh`; `Capture the
mouse &pointer`; `Include the window's &sound`) and `&Display` (`displayList`, rows `Display 1 (1600x1200)`; the pointer tick; `Sound
&from a program:` with `(none)` first). Both new choices are greyed with `Window and display capture need Windows 10 version 1903 or
later.` where Windows Graphics Capture is missing. The choice is saved (`[capture] kind=card|window|display`, `window_title`,
`window_class`, `window_exe`, `display`, `cursor`, `window_sound`, `display_sound_window`, `window_sound_notice_shown`; a bad `kind`
warns `capture.kind=<value>: expected card, window or display; the default is used`); a saved window is found again by its program and
title, else by its program alone (the first such window, the program's file name compared without regard to the case of ASCII letters).
A window that is not open shows `The window <title> is not open; waiting for it.` and capture resumes by itself (checked once a
second); a minimized window keeps its last picture. The window's sound is that program's own sound (OBS's application audio capture,
`wasapi_process_output_capture`, priority "same executable" = 2) through the Audio filters and Audio > Output Device; the first time it
is captured with its sound a box says once (title `Window sound`, flag `window_sound_notice_shown`). The status bar's capture field
names the source (the window's title, followed when the window is renamed, or `Display N`) and shows no frame rate for them. Video
filters, scaling, frame generation, the preview, screenshots, crop and the renderers work as for the card. How it works: OBS's
`win-capture` is never loaded (loading it rewrites `C:\ProgramData\obs-studio-hook`, the folder the installed OBS Studio uses, and in
plan 1 replaced OBS's signed graphics-hook32.dll with this build's unsigned one); the program has its own source
`yavcu_window_capture` (`src/engine/window_capture.{h,cpp}`, OBS_SOURCE_VIDEO with custom draw, private, never listed) which loads
`libobs-winrt.dll` (OBS's Windows Graphics Capture code, beside obs.dll) and calls `winrt_capture_init_window`/`_monitor` from
`video_tick` inside the graphics context (at most once a second; a window that Windows refuses, for example an elevated one, is tried
again with a back-off that doubles up to 16 s and logs one warning of its own), `winrt_capture_render` from `video_render`, and frees the
capture when `winrt_capture_active` is false; the source never applies `window_normal`, so a minimized window shows the last texture.
`src/engine/window_list.{h,cpp}` lists the windows (visible, uncloaked, titled, unowned, not tool windows, not this program's own, in
z-order, with class and exe) and the displays (primary first, as `core/display_choice` counts them); `core/window_match.{h,cpp}` holds
`BestWindow`, OBS's window text `title:class:exe` with `:` as `#3A` and `#` as `#22`, and the row text. The engine's `CaptureConfig` has
a kind (`Card`, `Window`, `Display`); `Engine::updateWindowCapture()` (the main window's poll calls it; it acts once a second) matches a
gone window again, `windowWaiting()` and `captureName()` feed the window; the window's sound source sits in output channel 1 (decision 2;
channel 0 stays the video) out of the output mix, and `FrameTap::attachTo(video, audio)` and `FilterChain::attachTo(video, audio)` put
the tap and the video filters on the video source, and the sync beep and the Audio filters on the sound source. The frame tap's filter
is an asynchronous video filter, which libobs calls only for a source's own frames, so for a source that draws itself (task 2b) the tap
picks a frame up in its own rendered callback, once per canvas frame, copies it into a slot as before, compares that copy with the
newest frame handed on or on its way in a compute shader (16-byte result) and hands on only changed frames, with a keep-alive of 400
ms: a still window sends about 2.5 frames a second (the engine check in the final fix pass's build, log `build\p21-ff-build.log`: 5 published and 235 unchanged in 2 s; the task 4
build had 237) and the status bar's "In"
figure reads that, and Adaptive and the AMD generators see real changes only. Check modes: the unit tests (`window_match`, the
settings), the engine check's window capture section (a window of the check's own filled with a known colour: frames of that colour at
its size within 3 s; the window destroyed: waiting within 3 s; a new window of the same class and title found again; display 1 at its
size; the application audio source with the window's text; a still window and a repainted one; the name following the title; the
filters with the sound), the `ui` check's `CheckWindowCaptureSource` (36 lines: the dialog by keyboard on the three pages, the
display list, choosing the check's test window and its picture, the notice once, the waiting message and the resume, back to the test
pattern), and `yavcu --live-check <report> <seconds> --window <title text> [fps] ...` (`run-check.ps1 -Mode live -Window <text>`,
live only, exclusive with `-Device`; refusals exit 4, "-Window applies to the live mode only and cannot be used with -Device. The
check was not started."): `--window` takes the device text's place, is taken off in `main.cpp` with the other flags (after `--limit`,
before `--fullscreen`), and the first window whose title contains the text (case-insensitive, topmost first) is captured with its
sound; the report prints `window: <row text>`, or `window: none matches "<text>"` and the check fails; the frame figures are judged as
for a card (a window has no chosen size or rate: the capture's own timestamps give the rate, the restart section skips itself,
and the enumeration section still runs its queries and skips only its frame-count judgement); `-Fps` is not used by a window but is still needed with `-FrameGen`, which the program reads after it. The
first-run check is unchanged. The live and first-run checks of plan 21 were not run by the implementers; the controller's runs are
asked for in "Live runs of plan 21" and owner step 61 is below. Findings: the frame tap could not take a window capture as first
built (the cause is above; the first fix, a second hidden filter, was replaced in task 2b by the pickup in the rendered callback); a
window with the `WS_EX_NOACTIVATE` style gave no frames in the ui check's test (Known limits); the 216 DPI of this PC needed
per-monitor awareness in the engine check so the check window's client size is in pixels. The final `.\build.bat` of the branch
(2026-11-22, task 4, log `build\p21-t4-build.log`, the rerun `build\p21-t4-rerun.log`, not kept in git; the nine entries
1004.8 s in all): no compiler warning; `unit` (0.7 s), `plugins` (1.8 s), `filters` (3.0 s) and `frc` (0.5 s)
passed; `engine` (45.6 s) failed on its sound line only (`audio_monitor_init_wasapi: 8889000A`; every window capture line
passed, including the still window and the changing one). The rest failed on timing lines under load (WSL's `vmmem` held 4.4 GB
and the machine's CPU was busy through both runs, as in plans 19 and 21's earlier tasks): `selftest` (220.6 s) on the generator's
10 s line ("the frame generator's shaders are compiled ahead ..."), and in the rerun (220.1 s) on the same line; `selftest-d3d12`
(232.4 s) on "every gap between presents is within one 60 Hz refresh of 100 ms" and "a limit of 60 presents every frame of a 30 fps
capture" (the frame rate limit scenario) and two Adaptive "presents' frame times are the refreshes' own" lines, and in the rerun
(229.5 s) on "x4, a 20 fps game in the 60 fps pattern: the rate shown is 60 fps (within 1)"; `selftest-d3d10` (228.5 s) on the
median lag line ("with frame generation the median lag of the source frames is below the catch-up's own current small-lag limit"),
and in the rerun (226.0 s) on "Adaptive, a 30 fps game in the 60 fps pattern: the output thread woke for each refresh at most 4 ms
late"; `ui` (271.7 s) on "the frame tap skipped no frame during the check" only (17 skipped, 95 late, 8 upstream
gaps), and in the rerun (270.0 s) on the same line only (17 skipped, 66 late, 9 upstream gaps). Why the `ui` line failed (from the
whole-branch review of the run): the 17 skips were all "because the queue had no room", in a test-pattern section about 3 minutes
after the window capture section; the window and display parts of the run had 0 skipped and 0 late. The final fix pass added a
line to `CheckWindowCaptureSource` with the frame tap's counts before and after the section and its skip reasons, so a later run
says where its skips were. Every failing self-test line differs
between a run and its rerun, and the self-test uses the test pattern only (the window capture path is not in it), so these are the
known load-dependent lines, not plan 21's; a quiet machine should confirm them. The new live option was not run (refusals of
`run-check.ps1 -Window` were: outside the live mode and with `-Device`, both exit 4, and an empty text, exit 4).

Plan 19 (Direct3D 10 renderer) was built on the branch `plan-19-direct3d-10` and merged into `master` on 2026-11-21 at cb8f1b7. Design
`docs/superpowers/specs/2026-11-21-direct3d-10-renderer-design.md`, plan
`docs/superpowers/plans/2026-11-21-yavcu-plan-19-direct3d-10-renderer.md`; the decisions the plan added to the spec are in
`.superpowers\sdd\p19-decisions.md` (the constraints in `p19-constraints.md`, one report per task in `p19-task-N-report.md`). What the
owner gets: Video > Renderer gains `Direct3D 1&0` (object name `renderer10`) as its first entry, above Direct3D 11 and 12 (access keys
0, 1, 2); `[video] renderer=d3d10` (the warning for a bad value lists `d3d10, d3d11 or d3d12`); the Renderer status field reads
`Direct3D 10` and the switch message `Renderer: Direct3D 10`. Everything works on it (scaling filters, AMD x2, x3, x4, Adaptive,
crop, VSync and tearing, the limit, screenshots); the processing stays on a Direct3D 11 device and a Direct3D 10.1 swap chain only
presents the finished picture, at the cost of one copy per present. Driver does not work on Direct3D 10: no driver presents, the
frame generation field reads `Driver: not on Direct3D 10` and the Driver entry's status tip reads `AMD Fluid Motion Frames does not
work with Direct3D 10. Choose Direct3D 11 or 12 in Video > Renderer to use it.`. If Direct3D 10 cannot start, Direct3D 11 is used with
the once-per-run box worded for the renderer that failed (title `Direct3D 10 not used` or `Direct3D 12 not used`; the text "Direct3D <N>
could not be used, so the picture is drawn with Direct3D 11. ..."), and the log line `Direct3D <N> could not be used; the output uses
Direct3D 11. Reason: <reason>`. How it works: `Renderer::D3D10` is added last (`{D3D11, D3D12, D3D10}`, the older values keep their
numbers); `MakeD3D11Device` (`d3d11_output_device.{h,cpp}`) makes the Direct3D 11 device for both devices; `D3D10OutputDevice`
(`src/output/d3d10_output_device.{h,cpp}`) renders into a Direct3D 11 texture shared with the Direct3D 10.1 device through a keyed mutex
(Direct3D 11 takes key 0 in `beginFrame`, `present()` hands over with key 1, copies into the swap chain's buffer and presents; a wait
of 1000 ms that runs out skips one frame); the presenter records the renderer that failed, `takeRendererFallback(reason, &failed)`
returns it and the stage's fallback queue carries it; both windows' `updateDriverPresent()` turn driver presents off on Direct3D 10 and set the Driver entry's tip through
`UpdateDriverTip` (the normal tip is kept in the action's property `normalTip`). The checks: unit tests (the renderer's value, name
and parse, both box texts and titles, the settings warning, `DriverNotOnD3D10FieldText` and `DriverNotOnD3D10Tip`); the ctest entry
`selftest-d3d10` (the whole self-test on Direct3D 10 less the two own-device benches, with the fallback section's device case and
"chosen again" case); the `ui` Renderer section (three entries, order, access keys 0/1/2, ticks; Direct3D 10 chosen: message, tick,
setting, field, preview, 20 frames in a second, no notice; a window started on Direct3D 10) and Driver section (on Direct3D 10: the
field, the entry's status tip, no driver presents in fullscreen; back on Direct3D 11 the normal field and tip). Check modes:
`yavcu --selftest <report> --renderer d3d10` (ctest `selftest-d3d10`) and `--live-check ... --renderer d3d10` (`run-check.ps1
-Renderer d3d10`, which accepts `d3d10`, `d3d11` or `d3d12`). The live and first-run checks of plan 19 were not run by the implementers;
the controller's runs are asked for in "Live runs of plan 19" and owner step 59 is below. The final `.\build.bat` of the branch
(2026-11-21, task 3, log `build\p19-t3-build.log`, not kept in git; 926.7 s with the build, the nine entries 896.8 s in all): no compiler
warning; `unit` (0.7 s), `selftest-d3d10` (201.6 s), `plugins` (1.1 s), `filters` (2.1 s) and `frc` (0.3 s) passed. `engine` (38.1 s)
failed on its sound line only (`audio_monitor_init_wasapi: 8889000A`). `selftest` (195.7 s) failed on the generator's 10 s line only
(441 passed, the bench's dependent lines not printed), and again in a rerun (202.9 s, the same line; the machine was loaded). `selftest-d3d12`
(203.1 s) failed on "every gap between presents is within one 60 Hz refresh of 100 ms" in the frame rate limit scenario (the largest gap
121.6 ms; 315 passed, 1 failed) and passed in a rerun (203.3 s). `ui` (253.8 s; the entry's limit is 360 s) failed on the frame tap's skipped
line (known) and, in that first run, on a line of the new check itself (the Renderer entries' access keys, compared with the wrong format
of `UniqueKeys`' list; fixed, not a program fault: 709 passed, 2 failed); after the fix it passed in a rerun (255.5 s). One more
finding, in Known limits: on Direct3D 10 Adaptive missed a few more refreshes than on Direct3D 12 in the self-test's 30-in-60 scenario.

Plan 18 (Driver frame generation) was built on the branch `plan-18-fullscreen` and merged into `master` on 2026-11-21 at 287d8eb. Design
`docs/superpowers/specs/2026-11-21-fullscreen-and-driver-frame-generation-design.md`, plan
`docs/superpowers/plans/2026-11-21-yavcu-plan-18-fullscreen-and-driver-frame-generation.md`; the decisions the plan added to the spec,
with the owner's scope change, are in `.superpowers\sdd\p18-decisions.md` (the constraints in `p18-constraints.md`, one report per task
in `p18-task-N-report.md`). The scope change (owner, 2026-11-21, after Task 1): the plan was to present fullscreen straight to the
screen (the fullscreen type Borderless or Exclusive, a separate fullscreen output window, Video > Fullscreen Type) and to add a Driver
frame generation entry for AMD Fluid Motion Frames (AFMF). The fullscreen probe (`tools/fullscreen_probe`, results in
`docs/notes/fullscreen-probe-results.md`, RX 7900 XTX, display 1 1600x1200 at 60 Hz, display 2 1680x1260 at 42 Hz, both outputs of
adapter 0) found no setup that goes straight to the screen on either display: every setup that could be measured is composed (median
Present to screen the same as the window's, 2 refreshes on display 1; the media statistics say composition mode 0 in every setup),
today's fullscreen (a child window), a top-level borderless window, and both of them activated and in the foreground, and with
`DXGI_SCALING_NONE`; the rest are "not measurable" (fewer than 60 presents seen). Exclusive fullscreen fails with the program's swap
chain (the frame-latency object): `SetFullscreenState` returns 0x887a0001 on the top-level and the child window; without the latency
object it was made on display 2 (1680x1260 at 42 Hz) and measured 2 refreshes, not faster than the window, and on display 1 it was
lost during the measurement or not measurable. Display 2 is unsteady in fullscreen: the swap chains covering it got 24 to 35 presents in
3 s instead of 180 and the activated lines differ between the runs. The cause of all this is unknown (it is not the taskbar's overlap:
activating the window changed nothing). So the fullscreen type, exclusive fullscreen, the `FullscreenOutput` window, Video > Fullscreen
Type and `core/fullscreen` were dropped (Tasks 2 and 5 were cut to the Driver parts, Task 5 dropped), and plan 18 builds Driver mode
only; the delay saving of a fullscreen flip is not available on this PC. What the owner gets: Video > Frame Generation > D&river
(Fluid Motion Frames) after Adaptive (object name `frameGen6`, access key R, status tip "Show real frames in fullscreen with VSync
off, for AMD Fluid Motion Frames turned on in AMD Software."), saved as `[framegen] mode=driver` (the preview's
`[preview] framegen_mode=driver`; the mode warnings list `off, auto, always, adaptive, x3, x4 or driver`), in the main and the preview
window; the status bar's frame generation field reads "Driver: on" in fullscreen and "Driver: fullscreen needed" in a window (the
message "Frame generation driver"); in a window Driver behaves as Off; in fullscreen the picture is presented with VSync off (and the
tearing flag when the device allows it), a real frame at a time, as the game sends them, so that AFMF can add frames; choosing Driver
turns a frame rate limit off and choosing a limit turns Driver off (it is a frame generation mode for the exclusion); the first time
it is chosen a box "Driver frame generation" says once: "Driver frame generation shows real frames in fullscreen with VSync off, so
that AMD Fluid Motion Frames can add frames. Turn Fluid Motion Frames on for yavcu.exe (or for all games) in AMD Software: Adrenalin
Edition. The program cannot tell whether the driver is adding frames." (flag `[framegen] driver_notice_shown`; the frame generation
and VSync notice is not shown for Driver; a check's window records the notice instead of showing it); the preview window has the same
entry and rules. How it works: `FrameGenMode::Driver = 6` (multiplier 0, no own generator, the generation request is Off, so no
generated frame occurs in Driver mode); `OutputStage::setDriverPresent(bool)` makes the output thread present with `vsync = (vsync_
&& !driver_present_) || shown > 1` (the presenter already adds `DXGI_PRESENT_ALLOW_TEARING` when VSync is off and the device allows
tearing), and the window's rule turns it on while Driver is chosen and the window is fullscreen, off otherwise
(`MainWindow::updateDriverPresent()`, called at the end of `updateFrameGeneration()` and of `toggleFullscreen()`; the preview's
the same); check hooks `driverPresentForCheck()`, `lastPresentVsyncForCheck()` and `tearingAllowedForCheck()` on the stage.
The checks: unit tests for the mode, the texts and the settings; the self-test section "driver presents (plan 18)" in both entries
(`selftest` and `selftest-d3d12`: driver presents on, 60 frames of the 30 fps pattern presented in 2 s, the last present with VSync
off and tearing allowed by the device, then back to the VSync setting); the `ui` section `CheckDriverMode` (`src/app/ui_check_driver.cpp`:
the entry, its place, text, access key and status tip, the notice once, the field in a window and in fullscreen, frames flowing in
fullscreen with the last present's VSync off, leaving fullscreen, VSync off and on with Driver chosen recording no notice, the limit's
exclusion in both directions) and the Frame Generation entry lists of the Adaptive section gain Driver; the first-run check's run 1
chooses Driver and its run 2 checks the saved mode and the tick; and the live check takes `--fullscreen` (a flag without a type; `run-check.ps1
-Fullscreen`, a switch for the live mode only, refused with exit 4 elsewhere): the window enters today's fullscreen for the
warm-up and the measuring period and leaves it before the checks that read the status bar, and the report prints `fullscreen: yes`
(the order on the command line: positional, `--renderer`, `--fullscreen`, `--limit`, `--preview`, `--sync-test`). The live and
first-run checks were not run by the implementers; the controller's runs are asked for in "Live runs of plan 18" and owner step 58
is below. The program cannot see AFMF's frames (the driver adds them after the present), so what is judged is the frames the
program presents, as for Off. The final `.\build.bat` of the branch (2026-11-21, task 6, log `build\task6-build.log`, not kept in git;
665.7 s with the build, the eight entries 662.3 s in all): no compiler warning; `unit` (0.4 s), `selftest` (194.9 s, 735 checks
passed), `selftest-d3d12` (188.3 s, 315 checks passed), `ui` (237.1 s, 700 checks passed), `plugins` (1.2 s), `filters` (2.1 s) and
`frc` (0.3 s) passed; `engine` (37.9 s) failed on its two sound lines and, in that one run, on "no upstream gap is estimated for the
30 fps test pattern in the phases without a canvas or source change"; a rerun of the entry (37.8 s) failed the two sound lines only
(the loopback recorder line, and `audio_monitor_init_wasapi` 8889000A). The self-test's new section printed: driver presents on: 60
presented in 2 s, last present VSync off, tearing allowed by the device yes; the `ui` section's fullscreen line: fullscreen yes,
driver presents yes, last present with VSync no, field "Driver: on", 25 frames presented in 1 second (the window's own fullscreen,
composed by Windows on this PC). The refusals of `run-check.ps1 -Fullscreen` outside the live mode (`-Mode ui` and `-Mode selftest`)
exit with 4. The whole-branch review's fixes (the final fix pass, after that build; its figures are in the commit that made it):
`setDriverPresent` asks for a redraw only when the setting changes (both windows call it from every poll; a self-test line counts the
swap chain's presents, redraws included, over 1 s with ten calls and wants 27 to 33), the poll queues the Driver and the renderer
fallback notices again, the `ui` section has the limit's exclusion in fullscreen and clears the Adaptive notice's flag around the
Driver choice, the live check judges `--fullscreen` (and the Driver presents with VSync off at the end of the period), and the
first-run check judges the Driver notice (once in run 1, its flag saved). With `--fullscreen` the live check's sync tests and its
saved picture are taken after leaving fullscreen, in the window; `--fullscreen --preview` puts the fullscreen main window over the
preview. Next plans are under "Next plans, in order".

Plan 16 (Direct3D 12 renderer) was built on the branch `plan-16-direct3d-12` and merged into `master` on 2026-11-21 at 41a2d7c. Design
`docs/superpowers/specs/2026-11-21-direct3d-12-renderer-design.md`, plan
`docs/superpowers/plans/2026-11-21-yavcu-plan-16-direct3d-12-renderer.md`; the decisions the plan added to the spec are in
`.superpowers\sdd\p16-decisions.md` (the constraints in `p16-constraints.md`, one report per task in `p16-task-N-report.md`). The
owner chose on 2026-11-20 that Direct3D 12 comes first, before the fullscreen mode and Direct3D 10. What the owner gets: Video >
Renderer, right after VSync, with two tick entries, Direct3D 11 and Direct3D 12 (object names `renderer`, `renderer11` and
`renderer12`); the setting `[video] renderer=d3d11|d3d12` in `yavcu.ini` (a bad value reads as Direct3D 11 with a warning);
choosing a renderer switches the output at once, with the status message "Renderer: Direct3D 12" or "Renderer: Direct3D 11" once the
new output runs; the preview window follows the main window's renderer; if Direct3D 12 cannot be used, the output uses Direct3D 11
and a box "Direct3D 12 not used" gives the reason once per run (the menu's tick and the saved setting stay Direct3D 12, so the next
start tries it again, as does choosing it again); and the Renderer field (the fourth field of the status bar) shows the renderer in
use, not the one asked for. How it works: the Direct3D 11 presenter keeps its drawing code and puts the device and the swap chain
behind the interface `IOutputDevice` (`src/output/output_device.h`). `D3D11OutputDevice` is the old swap chain, moved. `D3D12OutputDevice`
makes a Direct3D 12 device, a direct queue, a fence and a flip-discard swap chain of three buffers on that queue, and runs the
Direct3D 11 drawing on the 11-on-12 device above it: the back buffers are wrapped once with the PRESENT state in and out (no Direct3D 12
command touches them), acquired in `beginFrame` and released, flushed and presented in `present`. The capture's frames are opened in
two ways, the first that works on the device being used for all of its frames: way 1, `OpenSharedResource1` on the 11-on-12 device;
way 2, `OpenSharedHandle` on the Direct3D 12 device and a wrapped resource, acquired and released around every use. The release order
is: the wrapped buffers and their views, `ClearState` and `Flush`, a fence wait of at most 2 s, then the swap chain and the devices (a
new swap chain on the same window succeeds after it). The presenter chooses the device (`setRenderer`) and falls back to Direct3D 11
on a device failure, and also when the frames cannot be opened (it remembers that until the renderer is chosen again, and asks the
stage for a rebuild instead of rebuilding under the frame producer's lock). The `OutputStage` has `setRenderer` (a choice with a serial
number), `buildCount` and the fallback relay (at most 8 kept for the window, one log line `Direct3D 12 could not be used; the output
uses Direct3D 11. Reason: ...` for each distinct reason); the window shows the status message once the build count has held still for
a second. The probe (`tools/d3d12_probe`, results in `docs/notes/d3d12-probe-results.md`, on the RX 7900 XTX) printed four summary lines,
all passing: `frames way 1 read-only PASS, way 2 read-only PASS, way 1 read-write PASS, way 2 read-write PASS`; `amf x2 on 11-on-12:
PASS`; `timing queries PASS, multithread protection yes`; `frame-latency wait PASS, frame statistics PASS, resize PASS`. So this card
opens the frames with way 1, read-only handles are enough (the frame tap was not changed), and AMD's x2 works on the 11-on-12 device,
so Task 6's conditional steps (refusing x2 on Direct3D 12) were skipped and plan 17, AMD's Direct3D 12 engine, is not needed. The
checks: the ctest entry `selftest-d3d12` (`yavcu --selftest <report> --renderer d3d12`) runs the whole self-test with every output
stage on Direct3D 12 (the main, the preview's and the recovery's), without the two benches that use devices of their own (the scaling
filters' still frames and the generator's bench, which have 432 checks between them; the section below adds 12, so `selftest-d3d12`
has 420 checks fewer than `selftest`), and has a section "renderer fallback" (12 checks:
Direct3D 12 made to fail at its device, chosen again, the frames made to fail, the rebuild after it, the log lines); the `ui` check has
a section for Video > Renderer (the menu, the message, the field, the preview following, the fallback notice once for both windows,
a window started with Direct3D 12) and its Video menu line lists Renderer after VSync; the first-run check's run 1 chooses Direct3D 12
and its run 2 must restore it; and the live check takes `--renderer d3d11|d3d12` (`run-check.ps1 -Renderer`, for the `selftest` and
`live` modes), prints `renderer: asked ..., in use ...` and fails when the renderer in use is not the one asked for. The live and
first-run checks were not run by the implementers; the controller's runs are asked for in "Live runs of plan 16" and owner step 57 is
below. The final `.\build.bat` of the branch (2026-11-21, task 7, log `build\task7-build.log`, not kept in git; 635.6 s with the
build, the eight entries 632.8 s in all): no compiler warning; `unit` (0.5 s, 429 tests, 0 failures), `selftest` (182.0 s, 730
checks passed), `selftest-d3d12` (175.7 s, 310 checks passed), `plugins` (1.4 s, 23), `filters` (2.1 s, 27) and `frc` (0.3 s) passed;
`engine` (37.9 s) failed on its two sound lines only (the loopback recorder line, and `audio_monitor_init_wasapi` 8889000A); `ui`
(232.8 s, 676 checks passed) failed on "the frame tap skipped no frame during the check" only, and a rerun of the entry passed
(234.6 s, 677 checks). The final fix pass (the whole-branch and Task 7 reviews' items, `.superpowers\sdd\p16-final-fixes.md`, report
`p16-final-fixes-report.md`) ran the full `.\build.bat` again on 2026-11-21 (ctest 638.5 s): no compiler warning; `unit` (429 tests),
`selftest-d3d12` (178.8 s, 311 checks: both self-test entries gained the check that the preview runs on the main window's renderer),
`ui` (229.5 s, 677 checks), `plugins`, `filters` and `frc` passed; `engine` failed on its two sound lines only; `selftest` failed on
the generator-shaders-ready line only (the generator's bench stops there), and a rerun of the entry passed (180.5 s, 731 checks).
Lines seen to fail once under load during the work are under Known limits. Spec deviation to know: the `ui`
check cannot see `renderer=d3d12` in its `yavcu.ini` (a check's window never saves in test-pattern mode), so it checks the setting in
the window and in a restored window instead; the file round trip is covered by the unit tests and the first-run check's run 2. Next
plans are under "Next plans, in order".

Plan 15 (filter windows) was built on the branch `plan-15-filter-windows` and merged into `master` on 2026-11-20 at 3e744de (the paragraphs for the older plans
follow, newest first). Design `docs/superpowers/specs/2026-11-19-filters-and-plugins-design.md` (section "Plan 15: filter windows"),
plan `docs/superpowers/plans/2026-11-20-yavcu-plan-15-filter-windows.md`; the decisions the plan added to the spec are in
`.superpowers\sdd\p15-constraints.md`. What the owner gets: filters on the capture, as OBS has them, in two windows. Video >
&Filters... (Alt+D, F; object name `videoFilters`) and Audio > &Filters... (Alt+A, F; `audioFilters`; the Audio menu's object name
is now `audioMenu`) are the last entry of each menu, after a separator; the preview's menus do not have them. Each opens a window
of its own, "Video Filters - Yet Another Video Capture Utility" or "Audio Filters - Yet Another Video Capture Utility", a top-level
window owned by the main window; it is made when opened and deleted when closed (its geometry stored first), and opening it again
while it is open (even minimized) brings it to the front. The window: a list (label `&Filters:`, object name `filterList`,
accessible name "Video filters" or "Audio filters") where each row has a tick (the filter is on) and its name; the buttons `&Add`
(a menu of the filter types, sorted by display name without case, object names `addFilterMenu` and `addFilterType_<type id>`),
`&Remove`, `Move &Up`, `Move Do&wn`, `Try A&gain` (shown only for a row that closed the program; its key is G because the spec's
`Try &Again` would clash with `&Add`), then the settings panel (object name `filterSettings`, accessible name "Filter settings"),
`&Defaults` and `Close`. Keys: Space ticks or unticks the current row, F2 renames it, Delete removes it after a box "Remove the
filter <name>?" with Yes and No (No is the default; the Remove button asks the same box), Ctrl+Up and Ctrl+Down move it, Escape
closes the window. The Tab order is the list, Add, Remove, Move Up, Move Down, Try Again (when shown), the panel's controls top to
bottom (or the panel's note, when it shows instead), Defaults, Close; when a button that has the keyboard focus goes grey or is
hidden, the focus goes to the list. After Add the new row is current and the focus is in the list. A new filter is named after its type ("Color Correction"), and when that is taken "Color Correction 2", "Color Correction 3" and so on. A name is
trimmed, an empty name is refused without a message, and a name another filter has is refused with "A filter named <name> is
already in the list." (box title "Rename Filter"). The types listed in the Add menu are those libobs lists as filter types with
video output (the Video window) or audio output (the Audio window), without the disabled and the deprecated ones and never the
program's own (`yavcu_frame_tap`, `yavcu_sync_beep`, `yavcu_filter_timer`); a type with both flags is listed in both windows. A row
whose type is not registered (its plugin is turned off or missing) reads "<name> (not available)", and one that closed the program
while it was set up reads "<name> (closed the program while starting)"; such rows can be selected, moved and removed, not ticked
or renamed, and the panel, beside the list, says why in a note that Tab reaches (a tab stop after the list's buttons, its text
selectable by keyboard: "This filter's plugin is not loaded, so its settings cannot be shown here. They are kept, and the filter
works again once its plugin loads.", or "This filter closed the program while it was being set up, so it is not used. Its settings
are kept. Try Again sets it up again."; with no row, "No filter is selected."). Try Again sets the filter up again under the crash
guard; if it fails without crashing, a box in the filter window (title "Filters") says "The filter <name> could not be set up.",
and when Add fails without a crash it says "The filter type <type> could not be added." (both also on the main window's status
bar). Defaults has no confirmation box (OBS asks;
the spec does not): every value goes back to the filter's default at once. The two windows keep their size and place in
`yavcu.ini` `[filters]` (`video_window_geometry`, `audio_window_geometry`, base64 like the preview's), also at logoff when they are
open. The panel is OBS's own properties view (`obs-studio/shared/properties-view` and the six helpers it needs from
`shared/qt`), compiled in place, without copying or changing anything under `obs-studio/`, into the static library
`obs_properties_view` with OBS's compiler options (the program's `/W4` is for its own code). It works on a copy of the filter's
settings: each change is sent at once as JSON to `Engine::changeFilterSettings`, which runs `obs_source_update` under the guard
(deferred updates are off, OBS's 500 ms undo callback is not used), so the picture and sound change as the control moves and the
filter's own settings, and so `filters.json`, change only inside the guarded update. Every panel control has an accessible name
from its property's description (the long description is also its tooltip and accessible description; OBS's help icons are not
shipped), the mouse wheel never changes a value (a filter on every spin box, slider and combo box; the wheel scrolls the panel
instead, because OBS's own ignore-wheel widgets still take it while they have the focus), reloads keep the scroll position and
the focus, the 20 texts the panel asks Qt for (`Basic.PropertiesWindow...` and others) are answered with the English texts of OBS's
`en-US.ini` by a translator the program installs, the editable list's buttons say Add, Remove, Edit, Move Up and Move Down (OBS
draws icons the program has not), the frontend API's line "Tried to call obs_frontend_is_theme_dark with no callbacks!" is
dropped from the log (the same line for any other `obs_frontend_` call, which comes from a third-party plugin, stays), OBS's licence is copied to
`third-party-licences\obs-studio.txt`, and Help > About names OBS's properties panel. The chain in the engine
(`src/engine/filter_chain.{h,cpp}`): the filters are attached to every capture source after the program's own frame tap and sync
beep, the video list first, then the audio list, each in its list's order, and they stay when the source changes (they are
detached before the old source goes and attached to the new one, with their state); a move or a tick takes effect at once. An
audio filter is not attached to a source without sound (libobs refuses it silently); it stays in the list and is attached to the
next source with sound. `filters.json` (in the settings folder, where `yavcu.ini` is) is OBS's own format, `{"filters": [ ... ]}`,
each entry what `obs_save_source` writes, the video list first, then the audio list; the kind of an entry is in its
`private_settings` as `yavcu_kind` ("video" or "audio"); an entry whose type is not registered, or is registered but is not a
filter type, is kept as read and written back unchanged, and never created (libobs would make an input source of it and attach
a capture device); an entry's own `"filters"` list (which `obs_load_source` would create, of any type, as filters of the filter;
OBS writes it for sources only) is dropped before the filter is set up; names are trimmed as they are read, and the trimmed name
goes into the entry (so the crash guard's marker and `[filters] crashed`, which are trimmed, match it); the file is written by the settings' save timer (500 ms after the last change) and when the main window closes,
and a failed `yavcu.ini` does not stop it. A file that cannot be read (not JSON, no `"filters"` list, an entry without a name,
or with one that is empty after trimming, or without a type) is renamed to `filters.bad.json` (replacing an older one) and the program starts without filters, with one box (title
"Filters not loaded"): "The file filters.json could not be read, so the program starts without filters. It is kept as
filters.bad.json." (or, when the rename failed, "... so the program starts without filters, and filter changes are not saved in
this session."). The crash guard is plan 14's, for filters: before every step that runs a filter's own code the program writes
`filter_loading.txt` in the settings folder, four lines (the step, the kind, the name with `%`, `,`, CR and LF written as `%25`,
`%2C`, `%0D` and `%0A`, the type id), and deletes it when the step is over. The steps are "set up" (every load at start and every
attach of a filter to a source), "add" (Add) and "change" (a change from the panel, Defaults, a rename or a tick). For a video
filter, the steps that create or update it, the set-up at load and at Try Again, Add, a settings change and Defaults, end only
after the graphics thread has ticked twice (at most 250 ms), because libobs runs a video filter's `update` at its next tick (most
filters call it from `create`); the attach, a rename and a tick, and every step of an audio filter, end when the call returns. The
marker is written with
`WriteFile` (the program's crash cannot lose it), and "set up" and "add" also call `FlushFileBuffers`; "change" does not, because
a slider sends a change many times a second. At the next start (`src/app/filter_start.{h,cpp}`) a marker with the step "set up"
puts `video:<name>` or `audio:<name>` into `yavcu.ini` `[filters] crashed` (comma-separated, items trimmed, empty ones dropped;
`yavcu.ini` is saved at once), the filter is held back (listed, not created, its entry kept), and one box tells the owner; "add"
and "change" hold nothing back (the new filter was never saved; `filters.json` holds the settings from before the change). The
boxes' titles and texts: "Filter not used", "The filter <name> closed the program while it was being set up, so it is not used.
Its settings are kept. Video > Filters... can try it again." (Audio > Filters... for an audio filter); "Filter not added", "The
filter type <type> closed the program while it was added."; "Filter settings not changed", "The filter <name> closed the
program when its settings were changed. The settings from before the change are kept."; and the file notice above. Removing a held
back row also removes its `[filters] crashed` item; Try Again that works clears it. What is not caught: a filter's crash while it
draws or processes sound after its set-up (except within the two ticks a video step waits), and a crash in a filter's `destroy`
or `filter_remove` (Remove, a change of source). The checks. Unit: `filter_rules` (names, listed types, moves, the chain index,
crashed items, the marker, the decision at start, the texts), the `[filters]` keys in `test_settings`, and `filter_file`
(`tests/test_filter_file.cpp`, linked with `yavcu_engine` for libobs's `obs_data`, no engine start; names read trimmed, a name of
spaces only unreadable). The `engine` check's lines (Color Correction changes a pixel of the newest frame the tap published, off
restores it, the order of the filters on the source, moves, a saved file loaded again with the same settings and order, an unknown
type and the program's own type kept and not created, Try Again on a held-back entry of the program's own type refused, an entry's
own `"filters"` dropped, an audio Noise Suppression in its own list). The ctest entry `filters` (`yavcu.exe --filter-check <report>
<test plugin folder>`, report `build\app\filter-check-report.txt`; the program as a child, mode `--filter-child`, seven runs with a
temporary settings folder, about 1 to 2 s in all, using the test plugin's `yavcu_test_crash_filter`, which ends the process with
`TerminateProcess` in its `create` and in its `update` while its `crash` setting is true). Each child loads `filters.json`, attaches
the filters to a test pattern and saves `filters.json` again, as the window's save timer would; it prints the notice texts a normal
start would show (it does not run the main window's notices, which the `ui` check covers). Run 1 dies in the crash filter's set-up
and leaves the marker; run 2 takes it, holds the crash filter back, sets up the other two, prints the set-up notice text once, and
its save writes the held-back entry back unchanged (the entry is compared with the one first written; Color Correction's entry is
then what libobs saves); run 3 (Try Again with `crash` still true) dies again; run 4 holds it back again and its save again writes
the entry back unchanged; run 5 (`crash` false) sets it up with Try Again and replays the window's clearing of the `[filters]
crashed` item (the child's own copy of that logic); run 6 first makes a change that returns (`crash` false, `x` 1) and saves it,
then changes `crash` to true and dies in the update, leaving the marker "change", and `filters.json` still holds `crash` false and
`x` 1; run 7 takes the marker, holds nothing back, prints the change notice text once and the crash filter is set up (its state is
checked, not its settings). The self-test's section (`src/app/selftest_filters.cpp`, run after the preview section): Color
Correction (gamma 0.4, checked as taken), Sharpen and Crop/Pad on the 30 fps pattern for 3 s: about 90 frames are handed off,
presented + dropped + held back equal them within 2, the tap skips none, and the graphics-card time of drawing the capture with
the filters is printed (a hidden filter, `yavcu_filter_timer`, is attached outermost while timing is on and wraps what is below it
in `gs_timer` queries read back eight frames later; at least 180 draws must be timed), then the same without the filters
(printed, not judged); libobs gives no per-filter time, so the figures include the capture's own drawing. The `ui` check's
sections "filter panel:" (OBS's panel with the program's fixes: accessible names, the wheel, reloads) and "filter windows:" (both
windows by keyboard: open from the menus, Add, including `yavcu_test_filter` from the test plugin, the focus in the list after
Add, the tick, rename and a refused clash, Move Up and Down, Remove with its box, Defaults, the panel's names, the Tab order, the
panel's note as a tab stop on a greyed row, Escape, the file written, the preview showing the filtered picture), and the Video menu's line, which
now ends with Filters.... The live and first-run checks of plan 15 are not run. Known limits: see "Known limits" (the filter
windows). Files: `src/core/filter_rules.{h,cpp}`, `src/core/settings.{h,cpp}` (`FilterSettings`), `src/engine/filter_chain.{h,cpp}`,
`src/engine/filter_file.{h,cpp}`, `src/engine/win_file.{h,cpp}`, `src/engine/engine.{h,cpp}`, `src/engine/frame_tap.{h,cpp}`
(`pixelForCheck`), `src/ui/filter_panel.{h,cpp}`, `src/ui/filters_window.{h,cpp}`, `src/ui/main_window*.cpp`,
`src/app/filter_start.{h,cpp}`, `src/app/filter_check.{h,cpp}`, `src/app/selftest_filters.{h,cpp}`,
`src/app/ui_check_filters.cpp`, `tests/test_plugins/`. Owner step 55 is below.

Filter toggles (branch `filter-toggle-keys`, from `master` 52fe5e4, merged into `master` on 2026-11-20 at 9831f7c). The owner's request, 2026-11-20: "Add F7 as a toggle for
video filters, and add F8 as a toggle for audio filters."; the owner chose that each key turns all filters of its kind off and on
at once (a quick before and after), and that Sync Test's default key moves from F8 to F9. What the owner gets: Video > Filters
&Enabled (object name `videoFiltersEnabled`, right after Video > Filters..., key F7) and Audio > Filters &Enabled
(`audioFiltersEnabled`, right after Audio > Filters..., key F8), tick entries ticked at every start; they are added to the main
window (so the keys work in fullscreen) and to both filter windows (so the keys work there too), and do not repeat while held.
Unticking takes every user filter of that kind off the picture or the sound at once; ticking puts them back exactly as they were
(each filter's own tick, the order, the settings and held-back rows unchanged). The status bar says "Video filters off", "Video
filters on", "Audio filters off" or "Audio filters on". The choice is for the session only: it is not saved and never changes
`filters.json` (a save while a kind is off writes each filter's own enabled flag). Adding, removing, moving, renaming, ticking or
changing a filter while its kind is off works as usual and shows when the kind is on again (a new filter stays off the picture
until then); a source change keeps a kind off. A filter window whose kind is off shows a line above the list (object name
`filtersOffNote`, a tab stop before the list, its text selectable by keyboard, like the panel's note): "All video filters are off
(F7 or Video > Filters Enabled turns them on)." or "All audio filters are off (F8 or Audio > Filters Enabled turns them on).", with
the key the settings hold (without one, the "F7 or " part is left out); when the line goes while it has the keyboard focus, the
list takes the focus. The preview shows the same (one filter chain). How it works (`FilterChain::setKindOn`): off detaches the
kind's filters from the capture source with `obs_source_filter_remove`, the same unguarded call as a source change (it runs a
filter's `filter_remove` hook, which only Video Delay of OBS's own has, to free its frames); on attaches them again with the
chain's own attach, each `obs_source_filter_add` (which runs a filter's `filter_add` hook) a guarded "set up" step as at every
attach, in the list's order behind the program's own filters (`ChainIndex` places each). While a kind is off, Add creates the
filter without attaching it, and Try Again, a load and a new source attach none of its filters. The filter's own enabled flag is
never touched. Checks: unit (`test_settings`: the two keys' defaults and round trip, Sync Test's F9 default, the migration both
ways, values that are not keys kept as written for the window to judge, the header comment); `engine` (Color Correction ticked
with gamma 1.0, Sharpen unticked and Noise Suppression: video off leaves only the program's own filters and the audio filter on
the source and the unfiltered pixel, the lists, ticks and settings unchanged, a save while off writes the real enabled flags, on
again gives the same order and the graded picture; audio off alone; an Add, a move and a tick while off attach nothing, also
across a source change, and show on again in the new order); `ui` (the section "filter toggles (F7, F8):": the entries' place,
text, access key E, object names, tick, key and that the window has them; untick and tick through the actions with the four
messages, the filter leaving and coming back on the source, the line with and without a key, as a tab stop before the list, and
the focus going to the list; the Video menu's line, the Filters... lines and the Settings dialog's lines updated for the new
entries, rows and keys; the key refusals with F7, F8 and F9 in all rows; the filter keys read from a start's settings as the
other keys are). Files: `src/core/screenshot.h`, `src/core/settings.{h,cpp}`, `src/engine/filter_chain.{h,cpp}`,
`src/engine/engine.{h,cpp}`, `src/ui/settings_dialog.{h,cpp}`, `src/ui/filters_window.{h,cpp}`, `src/ui/main_window.{h,cpp}`,
`src/ui/main_window_menus.cpp`, `src/ui/main_window_audio.cpp`, `src/ui/main_window_screenshots.cpp`,
`src/app/ui_check_filters.cpp`, `src/app/ui_check_screenshots.cpp`, `src/app/ui_check_video.cpp`, `src/app/ui_check_volume.cpp`,
`tests/test_settings.cpp`, `tests/engine_check.cpp`. Owner step 56 is below.

Plan 14 (plugins) was built on the branch `plan-14-plugins` and merged into `master` on 2026-11-20 at 053086d (the paragraphs for the older plans follow,
newest first). Design `docs/superpowers/specs/2026-11-19-filters-and-plugins-design.md` (section "Plan 14"), plan
`docs/superpowers/plans/2026-11-19-yavcu-plan-14-plugins.md`. What the owner gets: third-party OBS plugins load at start, from two
folders: `%ProgramData%\obs-studio\plugins\<name>\bin\64bit\<name>.dll` (data in `<name>\data`), and the legacy layout of an
installed OBS, `<install>\obs-plugins\64bit\<name>.dll` with its data in `<install>\data\obs-plugins\<name>`, where `<install>`
is the default value of the registry key `HKLM\SOFTWARE\OBS Studio` (no key, no legacy folder). OBS's own plugins that the
program loads are `win-dshow`, `win-wasapi`, `obs-filters`, `obs-vst`, `obs-vst3` (new: the VST 3 filter; its scanner
`obs-vst3-scanner.exe` was already beside the program) and `nv-filters`; the others of OBS stay unloaded for the reasons in
`engine.cpp`. The rules (`src/core/plugin_list.{h,cpp}`, unit-tested): a plugin whose name is one of OBS's own is never loaded
from either folder, and OBS's own plugins found in an installed OBS's `obs-plugins\64bit` are not listed (nor are DLLs there that
are not OBS plugins, such as `libcef.dll`); the first candidate of a name takes the name, whatever its state, and later ones are
listed as "not loaded: another plugin has the same name" (the spec's wording "... is loaded" is wrong when the first one is
turned off). The third-party plugins load one at a time after OBS's own, each with `obs_open_module` (given slash paths) and
`obs_init_module`; a plugin that fails without crashing (a missing DLL it needs, built for a newer OBS, `obs_module_load` false)
is logged and listed as "failed to load: <reason>" and the rest load. The crash guard: before each third-party plugin the program
writes its name and DLL path to `plugin_loading.txt` in the settings folder (where `yavcu.ini` is) and flushes it, and deletes the
file after the plugin's `obs_init_module` returned. At the next start (`src/app/plugin_start.{h,cpp}`, before the engine starts)
a file left there names the plugin that closed the program: it is added to `[plugins] crashed` and `yavcu.ini` is saved at once,
the file is deleted, the plugin is held back, and one box tells the owner (title "Plugin not loaded", text "The plugin <name>
closed the program while it was loading, so it is not loaded any more. Help > Plugins... can try it again."; posted like the other
notices, recorded instead in a check's window; no "This message is shown once." line, because it is shown once per crash). Help >
&Plugins... (Alt+H, P; object name `plugins`) opens a dialog, "Plugins", with a table (object name `pluginTable`, accessible name
"Plugins") of every plugin found, OBS's own once (from the folders of `dist\core`) and the third-party ones, in the columns Load,
Name, Folder and State. The states: loaded, turned off, closed the program while loading, not loaded: another plugin has the same
name, OBS's own, not used by this program, failed to load (with its reason). Third-party rows that are not duplicates have a Load
tick (accessible text "Load <name>"); OBS's own rows have none. Space toggles the tick of the current row whichever column is
current; Tab leaves the table for OK and Cancel; a line under the table says "Changes apply when the program starts again." OK with
a change stores the lists and puts "Plugin changes apply when the program starts again." on the status bar; Cancel changes nothing.
A row's Load box shows the stored lists (ticked unless its name is in `off` or `crashed`, compared without case), not this run's
state, so reopening the dialog in the same session shows the choice made before; the State column keeps describing this run.
After owner step 54 (2026-11-20: "spacebar seems to do nothing", on a machine with only OBS's own plugins), rows without a box say
"always" (the six OBS plugins the program loads) or "never" (the rest of OBS's own, a duplicate) in the Load column; Space on such
a row puts "OBS's own plugins cannot be turned off here." (or, on a duplicate, "This plugin cannot be loaded: another plugin has
the same name.") on a line under the table, cleared when another row becomes current; and when no third-party plugin was found a
line says "No third-party plugins were found in %ProgramData%\obs-studio\plugins or the installed OBS's plugin folder." The ui
check's Plugins section checks all three (branch `plugins-dialog-notes`, merged into `master` on 2026-11-20 at 43bfb4e). Then (the owner, 2026-11-20) a tick box "&Show all
plugins" (object name `showAllPlugins`) under the table, not ticked at each opening (not saved): rows without a Load box (those
that can never be turned off: OBS's own, duplicates) are hidden unless it is ticked. The current row stays while it is shown,
else the first shown row becomes current (none when no row is shown). Tab order: the table, Show all plugins, OK, Cancel. The ui
check covers the default, ticking and unticking it, the current row, the Tab order, and a list of only OBS's own rows.
Ticking a crashed plugin removes it from `crashed` (and `off`), so it is tried again at the next start (and caught again if it
still crashes). `yavcu.ini` has a new group `[plugins]` with the keys `off` (names turned off) and `crashed` (names that closed the
program), comma-separated, items trimmed, empty items dropped, in the order kept, names compared without case; unknown names are
kept. The checks: unit (`plugin_list` and the `[plugins]` keys), the `engine` check (every used OBS plugin loads and its types
exist), the ctest entry `plugins` (`yavcu.exe --plugin-check <report> <test plugin folder>`; it runs the program as a child, mode
`--plugin-child`, five times with a temporary settings folder: run 1 dies inside `yavcu-test-crash` and leaves the marker; run 2
lists it as closed the program, `yavcu-test-fail` as failed to load, loads `yavcu-test-ok` and leaves no marker; run 3 with
`off=yavcu-test-ok` does not load it; run 4 applies the dialog's rule for ticking both plugins to the saved lists, so the crashed
plugin is tried again and the guard catches it again; run 5 holds it back again and loads `yavcu-test-ok` again; the five runs take
about 1 to 2 s in all), and the `ui` section "plugins:" (the Help menu's entries, OBS's own rows, the test plugins' rows, the
dialog's controls, names, ticks and Space, Cancel and OK through the menu, the dialog reopened after an OK showing the stored
boxes and an unchanged OK storing nothing and saying nothing, the crash notice recorded once). The test plugins are built with the
program into `build\app\test-plugins` (never into `dist`): `yavcu-test-ok` (registers a pass-through video filter,
`yavcu_test_filter`, for plan 15), `yavcu-test-fail` (its load function returns false) and `yavcu-test-crash` (it ends the
process with `TerminateProcess(GetCurrentProcess(), 3)`, not `abort()`: the same sudden end without Windows Error Reporting's
window, which would block an unattended check). `--ui-check` takes a new third argument (after the mode and the report), the test plugin folder, and its engine
loads them with `yavcu-test-crash` already in its crashed list (it would end the check; the check's window gets the same
`[plugins] crashed=yavcu-test-crash` in its settings, as a normal start would); the live and first-run checks load no
third-party plugin. The Help menu's object name is `helpMenu`; its entries are About, Plugins... and Open Log Folder (the one `ui`
line that read the Help menu is the new line in the plugins section; no other check changed). Files: `src/core/plugin_list.{h,cpp}`,
`src/core/settings.{h,cpp}` (`PluginSettings`), `src/engine/plugin_loader.{h,cpp}`, `src/engine/engine.{h,cpp}`
(`PluginLoadOptions`, `Engine::plugins()`), `src/app/plugin_start.{h,cpp}`, `src/app/plugin_check.{h,cpp}`, `src/app/viewer.cpp`,
`src/app/main.cpp`, `src/ui/plugins_dialog.{h,cpp}`, `src/ui/main_window*.cpp`, `src/app/ui_check_plugins.cpp`, `tests/test_plugins/`.
Known limits: a plugin whose start-up failed stays in libobs's module list (libobs frees only the modules it loads itself), so
libobs still calls its `obs_module_post_load` if it has one; a crash after the plugin loaded is not caught (it cannot be tied to
a plugin); Qt and the OBS frontend API are the program's, so a plugin built for another Qt fails to load, and one that needs OBS's
main window gets empty answers from the frontend API (`obs-frontend-api.dll` has no frontend behind it); when `yavcu.ini` cannot
be saved (it is unreadable, so the program saves nothing that session), the crash record is lost, so a plugin that closes the
program does so at every other start until the file is fixed; on a machine with VST 3 plugins installed, `obs-vst3` runs its
scanner (`obs-vst3-scanner.exe`) at every engine start, the checks included. Owner step 54 is below.

Plan 13 (a preview window) was built on the branch `plan-13-preview-window` (from `master`) and merged into `master` on
2026-11-19 at 785d56a (the text below was written before the merge). Design
`docs/superpowers/specs/2026-11-18-frame-rate-limit-and-preview-design.md` (section "Plan 13"), plan
`docs/superpowers/plans/2026-11-19-yavcu-plan-13-preview-window.md`. What the owner gets: View > Pre&view Window (Alt+V, then V; a tick
entry after Advanced Status Bar's group) opens a second window, titled "Preview - Yet Another Video Capture Utility", that shows
the same live capture with its own video settings, to compare looks side by side (for example the main window without a limit
and the preview at 20 fps on a second e-ink monitor). It can be resized, moved to either monitor and made fullscreen. Its menu
bar is Vi&deo (Frame &Generation with &Target Frame Rate..., Frame Rate &Limit, &VSync, &Scaling with S&harpness... and Scale
Fac&tor..., then Copy Settings from &Main Window) and &View (&Fullscreen, Alt+Enter; &Close Preview). Crop and Keep Aspect Ratio
follow the main window at once. The first open copies the main window's video settings; after that the preview keeps its own in
`yavcu.ini` (the `[preview]` group: `open`, `initialized`, `window_geometry`, `fullscreen`, `framegen_mode`, `target_fps`, `vsync`,
`frame_rate_limit`, `scaling`, `scale_mode`, `scale_percent` and the four `sharpness_*` keys), and it reopens at the next start
if it was open. It has no sound, status bar, screenshots or sync test. The decisions this plan added where the spec was silent:
the preview's messages go to the main window's status bar with the prefix "Preview: " (for example "Preview: Frame rate limit 20
fps; frame generation off", "Preview: settings copied from the main window"; "Preview window open" and "Preview window closed"
have no prefix), and its one-time notices are the main window's (shared flags); the sound follows the main window (the preview's
frame generation does not change the sound's delay); the preview only takes the newest published frame: its queue in the frame
tap, when full, takes no more frames (counted as skipped for the preview only), and a pop checks the frame's serial against the
newest published one, so a frame that is older than that, or that the tap has refused, is never copied and is counted in the
preview source's skipped (so it never copies a slot the tap may be rewriting); closing the preview window (its
close button, View > Close Preview, or unticking View > Preview Window) sets `preview.open` false, while closing the main window
closes the preview but keeps `preview.open` as it was, so the preview reopens at the next start (a logoff or shutdown too: the
session's handler destroys nothing, because a dialog of the preview may be open in its own loop; it stores the preview's window
state, keeps `preview.open` and writes the settings, and `session_ending_` makes the preview's closeEvent that Qt may send later keep
`preview.open` as well; no automated check can log off). A preview reopened at start-up is shown without taking the keyboard focus,
and a notice of the main window waits while the preview's menu is open. The main window's behaviour,
texts and checks did not change. The access keys: the main window's View entry is Pre&view Window because P is Take Screenshot
(Processed), and the preview's menu bar is Vi&deo then &View, so no key is shared inside one menu bar; entries shared with the
main window keep its texts, access keys and object names. Files: `src/ui/preview_window.{h,cpp}`, `src/ui/video_menu.{h,cpp}` (the
Video menu's shared builders and rules, used by both windows), `src/ui/window_shared.{h,cpp}`, `src/engine/frame_tap.{h,cpp}` (the
preview source), `src/engine/engine.{h,cpp}`, `src/core/settings.{h,cpp}` (`PreviewSettings`), `src/core/framegen.{h,cpp}` and
`src/core/status_text.{h,cpp}` (the shared generation and exclusion rules), `src/app/selftest_preview.{h,cpp}`,
`src/app/ui_check_preview.cpp`, `tests/test_settings.cpp`, `tests/engine_check.cpp`, `src/app/main.cpp`, `src/app/ui_check.{h,cpp}`
and `scripts/run-check.ps1` for the live check. The live check takes the preview as `--live-check <report> <seconds> [device] [fps]
[mode] [display] [filter] [target] [--limit <fps>] [--preview] [--sync-test]` and `scripts\run-check.ps1 -Mode live ... -Preview`
(refused with exit 4 outside the live mode): the preview opens right after the window is shown and before the warm-up, the
measuring period runs with both windows, and the report prints `preview: N presented, M dropped, K held back, X fps, delay Y ms, S skipped before the preview's output`
(N, M, K and S are differences over the period: M is the preview's output stage only, S what its source refused or replaced before
that, from `engine.previewFrames().loss().skipped`; X fps and Y ms are the figures at the end of the period) and judges that the preview presented at least 50 % of the main window's; the main window's lines and
judgements are as they were, and the preview closes at the end of the period, after the main window's recordings are read. The last full build (`.\build.bat`, 2026-11-19, with
the live check's `--preview`): no compiler warning; `unit` and `frc` passed; `engine` failed on `audio_monitor_init_wasapi ...
8889000A` (the known sound-device line) and on "the loopback recorder records the default output device with rising packet times on
the program's clock, and stops" (the machine's sound state; it was reproduced before this plan), 35.6 s; `selftest` passed (722
checks, 186.3 s of its 240 s limit); `ui` failed on one line, "the frame tap skipped no frame during the check" (25 skipped over the whole check; 193.2 s), again in the rerun (25 skipped, 192.4 s) and in a third run (20 skipped); the same line failed with the code of the commit before this pass (26 skipped), so it is the machine's load (the known load-dependent line) and not this pass; every other line passed. The engine check's new lines
(this build): with the preview on for 2 s, 60 frames published, the main consumer received 60 and the preview 60; with the preview
stalled for 1 s the main consumer received 30 with 0 skipped and the preview skipped 15 (its own queue overflowed); after the overflow
the preview received 15 fresh frames, the first with serial 212 against the main consumer's newest during the stall, 211; 30 pops
right after a publish, after a 600 ms stall: 0 returned, 30 refused, 0 stale; with the preview off nothing reaches it. The
self-test's new section (the main stage's counts run from before the preview stage starts, and from before it stops to after it is
destroyed): the preview open on the 30 fps pattern: in the 2 s the preview stage is judged on, 60 frames handed off by the tap and
60 presented by the preview stage (0 dropped); from before its start to after those 2 s, 76 handed off, the main stage presented 76,
held back 0, dropped 0, 0 skipped by the tap; from before the preview's stop to 1.5 s after it is destroyed, 46 handed off, the
main stage presented 46, dropped 0, 0 skipped by the tap (the section takes about 4 s plus the stage's start and stop; it was 5.5 s). The `ui` section's lines: View > Preview Window
follows Advanced Status Bar and is the only View entry with the access key V; opening it shows the window titled "Preview - Yet
Another Video Capture Utility" with the menus Vi&deo | &View and the message "Preview window open"; the first open copied the main
window's settings (Scaling Nearest, VSync off); the preview's menus carry the access keys G, L, V, S, M (Video) and F, C (View);
frames flow in both windows for 2 s (60 presented in the preview, 60 in the main window, 0 dropped); the preview's 10 fps limit is its
own (30 presented in 3 s in the preview, 90 in the main window, the message "Preview: Frame rate limit 10 fps"; the main window's
15 fps leaves the preview's at 10); Always x2 then 20 fps in the preview turns its frame generation off ("Preview: Frame rate limit 20
fps; frame generation off") and the main window's mode stays Off; with a crop top of 90 the pictures are 961x405 (main window) and
1120x473 (preview), their top rows within 0 levels, and with Keep Aspect Ratio off the preview's picture fills its area;
Lanczos made to fail in the preview draws with Bilinear and the main window's notice is recorded once; Copy Settings from Main Window
makes the preview's settings equal the main window's again ("Preview: settings copied from the main window"); View > Close
Preview deletes the preview, unticks the entry, sets `preview.open` false ("Preview window closed") and the main window presented 31
frames in the next second; reopening keeps the preview's own settings (its limit of 24); the `[preview]` settings are kept in the settings file and read back
(a round trip of the settings; reopening at start-up and closing the main window with the preview open are covered by owner step
53 only). The live runs are not made yet (section "Live runs of plan 13"); owner step 53 is below.

Plan 12 (a frame rate limit) was built on the branch `plan-12-frame-rate-limit` (from `master`) and merged into `master` on
2026-11-19 at a967c64 (the text below was written before the merge). Design
`docs/superpowers/specs/2026-11-18-frame-rate-limit-and-preview-design.md` (it also holds plan 13, the preview window), plan
`docs/superpowers/plans/2026-11-18-yavcu-plan-12-frame-rate-limit.md`. What the owner gets: Video > Frame Rate Limit (Alt+D, L), a
submenu with Off, 10, 15, 20, 24, 30 fps and Custom... (a dialog for 1 to 240 fps, starting at the kept value or 20); the choice
is kept in `yavcu.ini` (`frame_rate_limit`, 0 = off) and a limit shows the picture at that many new pictures a second, which
may ghost less on an e-ink monitor. The rule is `FrameLimiter` in `src/core/frame_limit.{h,cpp}` (due times on the capture's own
clock, so 25 on a 60 fps capture shows frames in a 2, 3, 2, 3 pattern; a limit at or above the capture rate shows every frame);
the output stage (`src/output/output_stage.cpp`) holds frames back before the copy and counts them as `limited`, neither presented nor
dropped nor lost. The limit and frame generation are exclusive: choosing a limit turns frame generation off ("Frame rate limit
20 fps; frame generation off") and choosing a generation mode turns the limit off ("...; frame rate limit off"); a `yavcu.ini`
that holds both loads with frame generation off. The status bar's frame generation field reads "Limit: 20 fps" while a limit is
on. The frame-count rule (`core/check_rules.cpp`) counts held-back frames as reached, and the loss rule at the output uses
presented plus dropped only. At limits of 1 and 2 fps the advanced bar's Out figure reads 0: it needs three presents within a second. New files: `src/core/frame_limit.{h,cpp}`, `src/ui/frame_rate_limit_dialog.{h,cpp}`,
`src/app/selftest_limit.{h,cpp}`, `src/app/ui_check_limit.cpp`, `tests/test_frame_limit.cpp`. The live check takes the limit as
`--live-check <report> <seconds> [device] [fps] [mode] [display] [filter] [target] [--limit <fps>] [--sync-test]` and
`scripts\run-check.ps1 -Mode live ... -Limit <fps>` (frame generation off; refused with exit 4 outside the live mode, outside 1
to 240 or with a frame generation mode); it prints "frame rate limit: N fps; shown X fps of a Y fps capture; Z frames held back",
judges the shown rate within 5 % of the limit when the limit is below 97 % of the capture rate, and expects the field to read
"Limit: N fps". The last full build (`.\build.bat`, with the final-review fixes, 2026-11-18): no compiler warning; `unit` passed; `engine` failed
on its sound-device line only (`audio_monitor_init_wasapi` 8889000A); `selftest` passed (717 checks, 184.0 s); `ui` passed (501
checks, 170.1 s); `frc` passed. The self-test's new section (times and counts on this PC): a limit of 10 on the 30 fps pattern for
3 s: 30 presented, 60 held back, 0 dropped, 10.0 fps, mean gap 100.0 ms (smallest 99.8, largest 100.2 ms, jitter 0.09 ms); the
tap handed off 90 = 30 presented + 60 held back + 0 dropped, 0 skipped by the tap, 0 upstream gaps; limits of 30 and 60 on the
30 fps pattern presented every frame (60 in 2 s, none held back). The `ui` section's lines: Video > Frame Rate Limit follows
Frame Generation, with the access key L; its entries read "Off | 10 fps | 15 fps | 20 fps | 24 fps | 30 fps | Custom..."; a limit
of 10 on the 30 fps pattern presented 30 and held back 60 in 3 s with the field "Limit: 10 fps"; choosing Always x2 with a
limit on turns the limit off ("Frame generation always x2; frame rate limit off"); choosing 20 fps with Always x2 on turns frame
generation off ("Frame rate limit 20 fps; frame generation off"); the Custom dialog has the field (1 to 240, accessible name from
"Frames per second"), OK as the default button and the tab order field, OK, Cancel; a custom 25 ticks Custom... and a custom 15
ticks the preset; the limit is kept across a restart; a limit of 1 fps shows no "Capture signal lost" and no "no signal" over 3 s and answers a screenshot request in 10 ms. The live runs are not made yet (section "Live runs of plan 12"); owner step 52
is below. The `selftest` took 184.0 s of its 240 s limit on this run (the Plan 11 note about its time applies).

Plan 10 (the sync test and the status bar's volume control) was built on the branch `plan-10-sync-test-volume` (from `master`) and
merged into `master` on 2026-11-17 at 133c97e. Design `docs/superpowers/specs/2026-11-17-sync-test-and-volume-design.md`, plan
`docs/superpowers/plans/2026-11-17-yavcu-plan-10-sync-test-and-volume.md`. What the owner gets: Audio > Sync Test (F8): one gray
frame is shown and a short beep is mixed in at its time, and the status bar says "Sound N ms early", "Sound N ms late" or "Sound and
picture in step" about 2.5 seconds later (or why no test was made: "Sync test: unmute the sound first", "... no picture", "... the
source has no sound", "... no beep heard (muted, volume 0, or another sound device)", "... the frame was not shown"); the advanced
status bar's last figure "Sync" keeps the number; File > Settings... has the key (`[keys] sync_test`, default F8; F9 since the
filter toggles of 2026-11-20, see the plan 15 paragraph). The status bar has
a mute button and a volume slider just before the permanent fields; the control gives its room to a 3-second message, and no message
is shown while it has the keyboard focus. How it works: the beep's time B is the first sound packet's time after F8 plus 150 ms, the
first video frame at or after B is made gray (48, 48, 48) and the gap has T minus B (T the gray frame's time) taken out; the
frame's screen time is the screen time of the first present that shows it (the output stage's present statistics); the sound's
time is found in a WASAPI loopback recording of the monitoring device with the 2 kHz detector (its rule is in the design). The
last full build of this branch (`.\build.bat`, with the last change of Task 9, 2026-11-17): no compiler warning; `unit` passed (360
tests, 0 failures); `engine` failed on its sound-device line only (`audio_monitor_init_wasapi` 8889000A; 49 checks passed, that one
failed); `selftest` passed (693 checks, 150.0 s); `ui` passed (471 checks, 200.4 s, the window opened on the 60 Hz primary);
`frc` passed; every entry passed on the first run. The self-test's four lines: `sync mark, off: ... frame - beep 16.9 ms ... display
- pickup 27.5 ms ... gray level 48`, `sync mark, x2: ... display - pickup 43.4 ms`, `sync mark, Adaptive: ... display - pickup 88.5
ms` and `sync mark, x3: ... display - pickup 87.8 ms` (every one with present and screen time measured, nothing missed; the
heard time is not measured there). The engine check's lines: `loopback: rate 48000, 28800 samples, 60 packets, first packet 12.1 ms,
last packet 602.2 ms from the start` and `sync mark: beep ... ns, frame ... ns, frame - beep 16.9 ms, beep done yes, marked messages
1`. The limit: the heard time is when Windows mixes the sound for the device (the recording's packet time), so the device's own
playback delay (often 10 to 30 ms; the logged device period and stream latency show its size) is not in it, while the screen time
is the start of the scan-out; the figure leans toward "sound early" by about that much. The monitor's own delay and the speakers'
are not in the figure either. The controller's live runs are not run yet (see "Live runs of plan 10").
Decisions made during the build: (1) the beep is mixed by a second, sound-only libobs filter (`yavcu_sync_beep`) attached only to
sources that have sound, because libobs refuses a filter with both video and audio flags on a video-only source (the test pattern
without sound lost its tap); a source without sound gives "Sync test: the source has no sound". (2) The output stage compares on
the capture clock (the shown moment's capture time, at least the gray frame's) and keeps a gray frame that arrived together with a
newer one. (3) The status bar has no size grip any more (the window resizes from its edges); the capture field shrinks first and is
cut with "…"; the slider is 40 to 100 px; the volume control is a normal status bar widget just before "Out", so it gives way to a
3-second message, and no message is shown while it has the keyboard focus. "The message fits the room ..." now passes on the
800x600 primary too (a 110 px message, 128 px of room at a 480 px bar); it was the known failure of plans 5, 8 and 9. (4) The
self-test now takes about 148 to 159 s (its sync section adds about 14 s; ctest's limit is 240 s since the final fix pass of plan 10,
180 s before it; the notice is still above 150 s). (5) In the
build of Task 8 the self-test's sync section on the test pattern measured the gray frame from pickup to the screen as Off 33.5
ms, x2 49.4 ms, Adaptive 78.1 ms and x3 77.4 ms (this build: 27.5, 43.4, 88.5, 87.8; they move from run to run; the heard time is
not measured there, the live check does it). Owner steps 49 (F8) and 50 (the volume control) are below.

Merged `master`, 2026-11-16 (5a3cf75, full `.\build.bat`, log `.superpowers\sdd\plan-9-merged-master-build.log` in an
ignored folder): no compiler warning; `unit`, `selftest` (132 s) and `frc` passed; `engine` failed on its sound-device line
only; `ui` failed in all three runs (the build's and two reruns of the entry alone, logs `plan-9-merged-master-ui-rerun.log`
and `-rerun2.log` in the same folder; 450, 449 and 448 checks passed, 187 to 196 s) on "fits the room" every time (the
check's window opened on the 800x600 primary each time, the known limit of plan 5's status bar; fixed in plan 10: no size grip). The other lines that failed
each passed in the other runs: "no window of the check took the keyboard focus" in runs 1 and 3 (run 1: a program that was
not responding gave the focus up; run 3: the PC was in use, the last input 31 to 78 ms before, and two menu-focus lines failed
with it); in run 2 Adaptive's Gen figure read "Gen 30 to 55 fps 3.0 ms" (shown 55 against 60, the generator at 3.0 ms against
its usual 0.6 to 1.3 ms) and its Audio figure 52 ms against the rule's 56 (both probably load on the graphics card; not
confirmed). The x3 and x4 lines passed in all three runs; the window opened on the 60 Hz primary each time, so x3 was held
(Gen 30 x3, held to 60 fps); the branch that is not held is still not exercised in the UI check.

Plan 9 (Fixed x3 and x4 frame generation) was built on the branch `plan-9-fixed-x3-x4` (from `master` f79f6d8) and merged
into `master` on 2026-11-16 at 5a3cf75.
Design `docs/superpowers/specs/2026-11-16-fixed-x3-x4-design.md`, plan
`docs/superpowers/plans/2026-11-16-yavcu-plan-9-fixed-x3-x4.md`. The owner's choices of 2026-11-16: the owner has no screen
faster than 60 Hz and plans none, and chose to build x3 and x4 anyway, for parity with Lossless Scaling's fixed multipliers;
frames the screen cannot show are not made ("make only what shows"); Always x2 stays on AMD's generator. What the owner gets:
Video > Frame Generation > `Always x&3` and `Always x&4` (after Always x2; access keys 3 and 4); the status messages "Frame
generation always x3" and "... x4"; the status bar's field "Frame gen: x3" or "Frame gen: x4"; the advanced status bar's Gen
figure ("Gen 20 x3 to 60 fps 2.1 ms", or "Gen 30 x3, held to 60 fps 2.1 ms" while 3 times the game's rate is above the
monitor's); the Adaptive notice once across Adaptive, x3 and x4; Target Frame Rate... answering that the target is used with
Adaptive while x3 or x4 runs (its value is kept for Adaptive); `yavcu.ini`'s `[framegen] mode` takes `x3` and `x4`; the live
check and `scripts\run-check.ps1 -FrameGen` take `x3` and `x4`. How it works: they run on Adaptive's path (the same generator,
timeline and output stage, `setGeneration(GenerationKind::Adaptive, 0, multiplier)`) with the target set to N times the game's
real rate, as a whole number that changes only when the real rate is 0.75 fps or more away (`MultipliedTarget`,
`core/adaptive.h`), held to the panel's refresh rate (held means more than 0.5 % above it); below 10 fps, or before the real
rate is known, the target is the monitor's rate, as Adaptive's rule is. The stage reports the target and the hold
(`StatsSnapshot::adaptive_target_fps`, `adaptive_held`), and the window's Gen figure and the checks read them. Files split in
Tasks 1 and 2 before they were added to (no change in behaviour): `src/ui/main_window.cpp` (947 lines) with
`main_window_menus.cpp` (340), `main_window_status.cpp` (199), `main_window_video.cpp` (294), `main_window_screenshots.cpp`
(246), `main_window_checks.cpp` (86) and `main_window_notices.cpp` (99); `src/app/selftest_scaling.cpp` (238) with
`selftest_scaling_bench.cpp` (1215); Adaptive's stage section moved from `selftest_framegen.cpp` (now 2499 lines) to
`selftest_adaptive.cpp` (514, with the x3 and x4 scenarios). The last full `.\build.bat` (Task 7, 2026-11-16, log
`.superpowers\sdd\plan-9-build.log` in an ignored folder; the self-test and UI check reports are kept as
`.superpowers\sdd\p9-task-7-selftest.txt` and `p9-task-7-ui.txt`): no compiler warning at /W4; 5 entries, 4 passed and 1
failed: `unit` passed (345 tests), `frc` passed, `engine` FAILED on its sound-device line only (`audio_monitor_init_wasapi:
Failed to initialize: 8889000A`), `selftest` PASSED (680 checks passed, 0 failed, 136.4 s; ctest limit 180 s), `ui` PASSED (452
checks passed, 0 failed, 204.8 s of its 300 s; the check's window opened on the 42 Hz RTK UHD, where both x3 and x4 are held
to 42 fps: the UI check's "Gen 30 x3, held to 42 fps 0.8 ms" line; the branch that is not held was not exercised in it). The
self-test's x3 and x4 section (the test pattern at 60 fps and 1280x720 carrying a slower game, four scenarios, each with the
target, hold and rate-shown lines and, for the three that reach the screen's rate, Adaptive's judged scenario lines): x3 of a 20 fps game: target 60.00 fps (3 times 20 is 60,
not held), shown 60.0, D 55.0 ms, 150 presents all made; x4 of a 20 fps game: target 60.00 (4 times 20 is 80, held), shown 60.0,
D 55.4 ms; x4 of a 15 fps game: target 60.00 (not held), shown 60.0, D 72.5 ms; x3 of a 15 fps game: target 45.00 fps, shown 45.3
fps, D 72.1 ms, frames made between the game's, the bar's largest distance from its place 0.07 pixel over 104 presents
(printed, not judged); the 33 `[PASS]` lines whose text begins with x3, x4 or "Adaptive, x3" or "Adaptive, x4" all passed, none failed. Earlier runs on this branch (Tasks 5 and 6, reports kept
as `.superpowers\sdd\p9-task-5-*` and `p9-task-6-*`): `selftest` 680 PASS in full runs, 137 to 146 s; `ui` 452 PASS, 218 s.
Lines that depend on the load of this PC, which failed in some runs on this branch and passed on rerun: "the frame generator's
shaders are compiled ahead and its textures made for 1920x1080" (not ready within 10 s: the generator bench then returns early
and its other 294 checks are skipped, so such a run counts about 385 passed), and in the same runs Adaptive's own scenario lines
"the presents' frame times are the refreshes' own" and "the output thread woke for each refresh at most 4 ms late"; also "no
window of the check took the keyboard focus" when another program's window (a download manager, Copilot) took the focus. The
live runs were made by the controller on 2026-11-16 (section "Live runs of plan 9": 3 of 4 passed, the failed one passed on rerun); the first-run check was not run. The owner checked step 48 on 2026-11-17 with Super Mario 64: "framegen made it nice and smooth"; the owner noticed the delay rise to about 40 ms with x3 and x4, as expected (which figure was not said).

Merged `master`, 2026-11-16 (d69076b, full `.\build.bat`, log `.superpowers\sdd\plan-8-merged-master-build.log` in an
ignored folder): `unit`, `selftest` (114 s), `ui` (211 s of its 240 s limit; the check window opened on the larger screen
this time, so "fits the room" passed) and `frc` passed; `engine` failed on its sound-device line only.

Plan 8 (Adaptive frame generation and the program's own frame generator) was built on the branch
`plan-8-adaptive-frame-generation` and merged into `master` on 2026-11-16: Video > Frame Generation > Adaptive (to the target frame rate) and Target
Frame Rate..., the program's own shader-based generator, repeat detection, compile ahead for the scaling filters, and x2's
catch-up backing off under graphics-card load. Design `docs/superpowers/specs/2026-11-15-adaptive-frame-generation-design.md`,
plan `docs/superpowers/plans/2026-11-15-yavcu-plan-8-adaptive-frame-generation.md`. The unit, selftest, ui and frc checks pass
on the test pattern (the last build's figures in the next paragraph) except the known lines; the live runs are the
controller's (section "Live runs of plan 8"): the controller's final runs of 2026-11-16 (the build of 186f265, console on, a
16-bit platform game with the character mostly standing) passed on both screens: on the 60 Hz primary a real rate of 21.0 fps
shown at 60.0, 114.21 ms pickup to screen (limit 132.46; Off gave 46.74 ms), D 71.8 ms, 0 of 7204 screen intervals off one
composition refresh, 153 frame times that held the picture since Adaptive started; on the owner's 42 Hz screen (composed at 60
Hz) a real rate of 15.0 fps shown at 41.7 (the panel's rate), 128.85 ms (limit 135.33), D 72.2 ms, 0 of 7204 off. Both saved
pictures were looked at: the game, clean. Nobody has looked at the moving picture the generator makes, and nothing was heard
with Adaptive (the sound probably leads the picture by 40 to 60 ms: Known limits). The final fix pass (parts A, B and C,
2026-11-16) restarts the timeline when the capture source's clock breaks, adds temporal prediction against periodic aliases,
and brought HANDOFF and the design note up to date. Next: plan 9, Fixed x3 and x4.

Plan 8's last full `.\build.bat` (the final fix pass, part C, 2026-11-16, log `.superpowers\sdd\final-fix-8-C-build.log` in an
ignored folder; this pass's build is the one the part C commit holds, on top of 186f265): no compiler warning at /W4; 5 entries,
3 passed and 2 failed. `unit` passed (333 tests, 0 failures) and `frc` passed. `engine` FAILED on its sound-device line only
("the log has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi: Failed to
initialize: 8889000A`). `selftest` PASSED (647 checks passed, 0 failed, 115.1 s; the report is kept as
`.superpowers\sdd\final-fix-8-C-selftest-1.txt`, and two more runs, `-2` and `-3`, passed as well; run 1's figures: the shaders
compiled ahead in 7062 ms; both motion fields min 1.679 ms of 7 runs, limit 3; both fields and one frame min 2.126 ms, limit 4;
the edge-dense scene min 2.471 ms, limit 8; one frame from fields already made min 0.530 ms (0.537 and 0.540 in runs 2 and 3),
limit 1; the scenarios' D 55.5 ms (20 fps), 39.0 ms (30 fps); the hitch scenario: wait 105.4 ms against a regular 53.6 ms, D
62.5 ms before it and up to 62.6 ms after, 3 frame times with a hitch, 2 held presents; the source opened again at the same
size: real 20.0 fps, shown 60.0, D 55.5 ms, 150 presents all made, 0 hitches; the stage's screen interval count equals the
records' own in all four scenarios in all three runs: 177 or 178, 147, 147, 147). `ui` FAILED on one line only, "the message fits
the room the five permanent fields leave, and the capture field gives way to it" (428 checks passed, 1 failed, 283 s for the
whole ctest run; the check's window opened on the 800x600 primary: that line needs the window on the larger screen, a limit
of plan 5's status bar, not plan 8's; this time the frame-tap line passed, 0 skipped, 0 late; the report is kept as
`.superpowers\sdd\final-fix-8-C-ui.txt`). The `ui` check does not run the live check's Adaptive lines (`JudgeAdaptive`), so
those are judged only in the controller's live runs. The self-test and `ui` take long (about 115 s and 155 s). Known results
that are not plan 8's: the sound-device line; the frame-tap line (also on the commit before plan 8; it failed in part B's runs
and passed in this one); "fits the room" whenever the check window opens on the 800x600 primary (fixed in plan 10: no size grip). Plan 8's own lines that can
fail under load from other programs: the self-test's generator bench lines (judged on the minimum of 7 runs), "the frame
generator's shaders were not ready within 10 s" and Adaptive starting within 10 s; the self-test's median-lag line (see
"Catching up"). Rerun the self-test up to three times before looking further.

Merged `master`, 2026-11-15 (2c607b6, full `.\build.bat`, log `.superpowers\sdd\plan-7-merged-master-build.log` in an
ignored folder): `unit` (265 tests) and `frc` pass; `engine` fails on its sound-device line; `ui` fails on the
frame-tap line only; `selftest` fails on the frame generation median lag line only (the SGSR line passes, 0.032
against 0.027). The self-test was run twice more: one run failed the same lag line, one passed in full. So the lag
line failed in 2 of 3 runs on the merged build, other programs possibly using the graphics card at the time (a guess, not
confirmed, as in "Live runs of plan 7"); it failed on `master` before plan 7 as well (1 of 6 runs); a follow-up for plan 8.

Plan 2a (settings in `yavcu.ini`, preferred display) was built on the
branch `plan-2a-ini-display`: its first-run check passed on 2026-11-14 with runs 1 to 5
and 2 screens connected (`build\plan2a\first-run-final2.txt`, 46 checks, 0 failed). Open: the
owner's steps 20 and 21, and the `engine` ctest entry, which fails (see "Build and run").

Plan 2b (built-in frame generation, AMD AMF x2) was built on the branch `plan-2b-frame-generation`.
Measured on 2026-11-15 on the GC573 at 30 fps, console on, every saved picture looked at
(reports `build\plan2b\live-*.txt`; details under "Spec targets"): on the 42 Hz layout (RTK UHD
primary) Off passed (1800 of 1800, delay 1.0 ms) and Always/Auto ran generation (generator 1.9 to 2.1
ms) but that monitor cannot show 60 fps; on the 60 Hz layout (Paperlike103 primary) Auto met every
generation figure (60.03 fps, jitter 0.08 ms, generator 2.20 ms, 0 dropped). Plan 3 (pacing and
display timing) was built on the branch `plan-3-pacing`: on the screen the frames are one refresh
apart. The added delay it left open (32 to 55 ms against a target of 33) is the subject of plan 6.

Plan 6 (the delay of frame generation) was built on the branch `plan-6-frame-generation-delay`. The
cause was a standing backlog in the output thread that only the drift between the card's and the
monitor's clocks removed; the output now leaves an in-between frame out when a source frame is
behind. Measured on the morning of 2026-11-15 on the GC573 at 1080p30 on the 60 Hz monitor (reports and traces in
`build\plan6\`), with the console on (a MiSTer game's title screen; two saved pictures were looked at, the others
have the same mean brightness): pickup to screen
45.8 to 47.4 ms with generation in nine runs (Always and Auto, 45 to 240 s; the last two on the
final build b564da0), 26.1 to 26.5 ms without: about 20 ms added, target 33. On the evening of the same day
generation measured 52 to 63 ms (seven runs: `master` 52.88 and 53.01 ms, the plan 7 branch 52.12 to 62.89 ms; see "Live
runs of plan 7"), with the frame tap's copies late in every run; the cause is not established: the 46 ms is the
morning's figure, not a general one. Before the fix a console-off run measured 86.5 ms. Not settled: in
the first two console-on runs (before the display rule was built) the compositor held one frame
more (60.5 and 63.2 ms, both runs FAIL). The state came back in the self-test on 2026-11-15 (two runs
in a row and several later ones: a real present's end to the screen 49.5 ms instead of 33): the display
rule left one in-between frame out, that did not help, and the rule switched itself off for 5 minutes,
as designed. So the state is a longer pipeline, not a backlog the program can drain; its cause is
unknown. The owner
checked step 33 on 2026-11-15 after the merge: the lip sync with generation is good and the To
screen figure is good (no Sync Offset value was needed), and no stutter was noticed.

Plan 4 (Video menu, crop, VSync) was built on the branch `plan-4-video-menu`: a top-level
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
window the text is recorded (`noticesForCheck()`) and no box opens. Both boxes are posted, never opened from inside a
slot, and wait while a menu of the window or another box is open, as the scaling and screenshot boxes do (changed in
the final-review fix pass of plan 7; the texts and the once-only rules are as before; when the window closes, a waiting
"settings not saved" box opens at once only if the save made at close fails too (and no other box is open; if that save
works, the waiting box is dropped), and a waiting frame generation notice is dropped; the real boxes have not been seen by
anyone; one helper, `MainWindow::openSaveFailureBox`, opens the settings-not-saved box and sets its once-only flags). The
first-run check's line for the
first of these (run 5, read-only `yavcu.ini`) passed on build da62c0d (2026-11-15, 49 checks, 0 failed, 0
announcement events; the console was off, so the pictures of that run are the card's "No Signal"
screen). The real message box, and its wait while another box of the program is open, have not been
seen by anyone: the checks only record the text.

Plan 7 (scaling filters and the custom scale factor) was built on the branch `plan-7-scaling-filters` and merged
into `master` on 2026-11-15: Video > Scaling with eleven filters, Sharpness... and Scale Factor..., and the advanced status
bar's twelfth figure Filter. The same branch holds the screenshots (View > Take Screenshot, File >
Settings...). On the last build (2026-11-15, the SGSR measure commit, log `.superpowers\sdd\sgsr-measure-build.log` in an
ignored folder; older figures, such as the 288 self-test checks of the Task 9 build, are out of date): no compiler warning
(only the self-test file changed since the final-review fix pass; it was compiled, without a warning, by the two incremental
builds before this full run, so the log shows no compile lines);
265 unit tests and `frc` pass; `selftest` passes (300 checks passed, 0 failed in the build's run, 50 s);
`ui` passes except the known frame-tap line (392 passed, 1 failed in the build's run);
`engine` fails on its sound-device line as before.
The implementers did not run the live runs with filters or the first-run check; the controller made the live runs on
the evening of 2026-11-15 (section "Live runs of plan 7": only Anime4K and xBR were run live with a filter that only
enlarges, and both fell back to Lanczos in every run; Integer, AMD FSR 1, NVIDIA Image Scaling and SGSR were not run
live at all). The design's live-check requirement "with frame generation and Anime4K: no frame dropped by the output and
the delay lines of plan 6 still pass" was NOT met: the two live runs with Anime4K and xBR chosen ran Lanczos (on this
PC's screens the picture of a 1080p capture is always shrunk in "Fit the window"; see Known limits, "Scaling (plan 7)").
The checks are numeric and no person has judged how any filter looks. SGSR's measure was decided by the owner on
2026-11-15 ("Differs more from Bilinear"): on the soft-edge frame, the mean absolute difference (red, green and blue
of every output pixel at 1280x720) of SGSR's picture from plain Bilinear's must be larger at Sharpness 100 than at 0;
in the build of that commit it is 0.032 against 0.027 of 255, and the line passes. SGSR's steepest step (17 at 100
against 18 at 0) is only printed. The frame generation line "the median lag of the source frames is below the catch-up's
own current small-lag limit" also fails in some runs, on `master` as well: on 2026-11-15 it failed in 2 of 5 runs
on the branch (lag medians 8.01 and 5.60 ms) and in 1 of 6 on `master` (7.88 ms); too few runs to call a
difference; see "Catching up". What is not verified is listed under Known limits, "Scaling (plan 7)".

Environment notes of plan 8 (2026-11-16): the `ui` line "the message fits the room the five permanent fields leave" fails
whenever the check's window opens on the primary screen, which Qt reports as 800x600 (1600x1200 at 200 %): the message
"Volume 95 %, muted" is 110 px wide against 104 px of room; it is a limit of the status bar from plan 5, not plan 8's, and a
follow-up (fixed in plan 10: no size grip). The self-test's generator timing lines have failed once each under heavy load from other programs; rerun it.

Known weakness of the checks: the line "the frame tap skipped no frame during the check" of `ui` fails in
most runs of 2026-11-15 on this PC (14 to 25 frames skipped). It also failed once on the commit before this
plan's first task, and it failed in most runs of the day on this branch; whether the branch's later changes
matter was not compared for this line. The live runs of that evening show the frame tap's copies late on
`master` too (22 to 39 late per run; those are late copies, not skipped frames: no live run skipped one). `ui`
takes about 159 s (ctest limit 240 s since the final fix pass of plan 8, 180 s before it; about 130 s before plan 8). The line "no
window of the check took the keyboard focus" fails in
some runs of `selftest` and `ui` (a check window is activated although it is shown without
activation; seen right after the merge, when the run was started from the program that had the
foreground, and passing on the next run). When it fails, the menu-focus lines of the UI check can
fail with it. Find the cause before the next plan relies on these checks.

## What exists
- `yavcu.exe` in `dist\bin\64bit`: a live viewer for a capture card on the OBS engine (libobs
  33.0.1 from `obs-studio/` at fe1ed79, loading only the core plugins `win-dshow`, `win-wasapi`,
  `obs-filters`, `obs-vst`, `obs-vst3` and `nv-filters` (plan 14 added `obs-vst3`), and the third-party OBS plugins found in
  `%ProgramData%\obs-studio\plugins` and an installed OBS's `obs-plugins\64bit` (plan 14)), with:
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
  - settings in `yavcu.ini` beside `yavcu.exe` (sections [capture], [audio], [view], [display], [framegen], [video], [scaling], [keys]; a bad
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
    closes it; Alt+F4 closes it too); a key that another entry of the window has (a shortcut, a menu's Alt+letter, another row)
    is refused with "<key> is already used by <entry>." and the box stays open. OK applies and saves at once, with the status
    bar message "Key for <action>: <key>"; when OK or Reset to Defaults changes more than one key, one message names all
    three ("Screenshot keys: Raw F11, Processed F12, Both F10"; "None" for no key). Cancel changes nothing. The keys are in
    `yavcu.ini` under `[keys]` (`screenshot_raw`, `screenshot_processed`, `screenshot_both`; Qt's key text such as `F11` or
    `Ctrl+Shift+F5`; empty means no key; a value that is not one usable key reads as the default and the log says so; the
    file's own header comment names the section and its keys). Since then the group is "Keys" and has six rows: plan 10 added
    "&Sync Test:" (`[keys] sync_test`), and the filter toggles (2026-11-20) "&Video filters on/off:" and "&Audio filters
    on/off:" (`keyVideoFilters`/`changeKeyVideoFilters`, `keyAudioFilters`/`changeKeyAudioFilters`; `[keys] video_filters`,
    default F7, and `[keys] audio_filters`, default F8, validated like the others; the refusal of a taken key covers all six
    rows). Sync Test's default moved from F8 to F9 then (`kDefaultKeySyncTest`); a `yavcu.ini` with `sync_test=F8` and no
    `audio_filters` line (written before the change) reads Sync Test as F9, a file with an `audio_filters` line keeps whatever
    `sync_test` holds. An older `yavcu.ini` whose screenshot or Sync Test key was F7 or F8 starts the matching filter toggle
    with no key (a log warning says so); set one in File > Settings. F2 (Rename in the Filters windows) is refused as a key for
    all six actions like any key another entry has. When OK changes several keys, the one message names the three screenshot keys and each changed one of
    the other three ("..., Both F10, Video filters on/off Ctrl+F7").
  - Keys that are never accepted (the rule is `ShortcutAccepted` in `src/core/screenshot.cpp`, with unit tests; the box and
    a value from `yavcu.ini` both use it; design `docs/superpowers/specs/2026-11-15-screenshots-design.md`). Added in the
    final-review fix pass of plan 7: without Ctrl or Alt (Shift alone does not count) no letter, digit, arrow key, Home,
    End, Page Up, Page Down, Insert, Delete or Backspace (they move through the menu bar and the window; with the menu bar
    in its keyboard mode they would fire the screenshot instead of moving across the menus); never the Applications
    (context menu) key; never Shift+F10; never Ctrl+Esc or Ctrl+Shift+Esc (Windows takes them first). Added by the
    re-review fixes: never Shift+Tab (it moves the focus backwards; Ctrl+Tab and Ctrl+Shift+Tab stay allowed), and a letter
    or digit of any alphabet counts like A to Z and 0 to 9 (any key Qt reports below 0x01000000 that `QChar` calls a letter
    or a number, so Cyrillic or Greek letters alone are refused too; this mapping is in `key_capture_dialog.cpp` and no unit
    test reaches it, so the UI check's sample has a Cyrillic letter). Before that pass: Alt+F4, Alt+Space, Alt+Tab, Alt+Esc
    and any key with the Windows key held. Function keys alone stay allowed (F10, F11 and F12 are the defaults). The
    shifted digit keys of a US keyboard (! @ # $ % ^ & * ( )) count as digits (listed by name); on other layouts the shifted
    symbols differ and are not all caught. The UI check has one line for a sample of these keys in the Change... box, one
    for Ctrl+Left taken, and one for a `yavcu.ini` with "Right", "Shift+F10" and "Ctrl+Esc" (each reads as its default, with
    a log warning).
  - F10: the program used it for an action before plan 5, and it is Take Screenshot (Both) now. The UI check shows through Qt's
    events that pressing it triggers the action once and leaves no menu active; what Windows itself does with a real F10 press
    (it activates the menu bar of a window that has a native one) is for the owner to say (step 34).
  - Advanced status bar (View > Advanced Status Bar, Alt+V, A; setting `[view] advanced_status_bar`, off by
    default): a second bar above the status bar with twelve figures: To screen (mean ms from pickup to the
    monitor), Jitter (spread of the time between frames on the monitor), In (the source's rate from the
    capture timestamps), Monitor (Hz), Scale (drawn picture width against the cropped captured width), Gen
    (generator ms per frame, or off), Audio (the delay applied to the sound, signed), VSync (on, off, or "on
    (frame gen)" when frame generation forces it), Crop, Late (late copies since the capture started),
    Unseen (presents whose screen time could not be measured) and Filter (the scaling filter in use and its
    graphics-card time per present, for example "Filter FSR 1 0.4 ms": the mean of its last 64 measured
    presents; "Filter FSR 1 --" until the first measurement; see "Scaling (plan 7)"). To screen, Jitter and Unseen are figures of
    the last 2 seconds (shown "--" until the first of them is ready, at most 2 seconds); the others
    update every poll. The display polling of the output stage runs while the setting is on and the bar is
    shown: it is paused in fullscreen, where the bar is hidden (the setting stays on), and starts again when
    fullscreen ends. The scaling timing (the graphics-card time of the scaling draws, `OutputStage::setScalingTiming`) is
    switched on and off the same way, with the bar: it is off by default and in fullscreen, and while it is off no timing
    query is begun, ended or polled, nothing is allocated for it and the Filter figure shows "--" for the time (the
    filter in use, the fallback flag and the failed filters are reported either way). It was always on before the
    final-review fix pass, also with plain Bilinear. The checks that print or judge the time switch it on themselves (the
    self-test's scaling section, the live check's `scaling:` line, the UI check's Filter figure lines); the unit test and the
    self-test lines for it are `frame_stats_scaling_restart_forgets_the_time_and_keeps_the_filter` and the self-test's
    "scaling timing off / on" lines. Changing it starts the measured figures again, and a time that a present measured
    just before the switch went off is not added afterwards (the output thread checks the switch under the statistics
    lock; the race itself is too short to catch with a check, so there is no test for it).
    The bar wraps onto more lines in a narrow window and takes its height from the picture
    area; each field has the width of its widest text, so the figures do not move. Hidden in fullscreen,
    like the status bar; messages "Advanced status bar on" / "off". For a screen reader the figures are
    part of the status bar's accessible name (after the current message, separated by commas, in the
    order of the bar), so the "read status bar" command should read them before the six fields; the bar's
    own frame is named "Advanced status bar". Not tested with a screen reader here (see owner step 32).
    With View > Show Status Bar off there is no status bar for that command to find, so the figures can
    then be reached only by object navigation.
  - Video (Alt+D): Frame Generation (submenu), Keep Aspect Ratio, VSync, Crop..., Scaling (submenu) (see
    the next sections).
  - Audio: Output Device, Volume Up (Ctrl+Up), Volume Down (Ctrl+Down), Mute (Ctrl+M).
  - Help: About. The box names the program and its licence (GPL-2.0-or-later) and, from the final-review fix pass of
    plan 7, the third-party code: "Contains code from AMD FidelityFX FSR 1 and CAS (MIT licence), NVIDIA Image Scaling (MIT
    licence), Qualcomm Snapdragon Game Super Resolution (BSD 3-clause licence), Anime4K by bloc97 (MIT licence) and xBR by
    Hyllian (MIT licence). Their licence texts are in the folder third-party-licences beside the program." (Plain text
    in the same message box; nothing else about it changed.)
  - Video > Frame Generation (submenu, radio group; it was under View before plan 4): Off, "Auto (x2 when the capture is at most half
    the monitor rate)", Always x2, A&daptive (to the target frame rate) (`frameGen3`), a separator, &Target Frame Rate...
    (`targetFrameRate`, enabled whatever the mode); saved at once and shown on the status bar ("Frame generation off /
    automatic / always x2" and "Frame generation adaptive, target 60 fps", the target chosen: the message names a custom value even when the output holds
    it to a slower panel's rate, and only the Gen figure shows the rate in use). Audio > Sync Offset... (dialog,
    -1000 to 1000 ms in steps of 5; shows "Sync offset N ms").
- Video menu, crop and VSync (plan 4): the menu bar reads File, View, Video, Audio, Help; the Video
  menu's title is `Vi&deo` (Alt+D; Alt+V stays View) and holds, in order, Frame &Generation (submenu,
  `frameGen`), &Keep Aspect Ratio (`keepAspect`), &VSync (`vsync`, ticked by default) and &Crop...
  (`crop`); the menu is `videoMenu` (plan 7 added Scaling after Crop...). Keys in `yavcu.ini` section `[video]`: `vsync` (true or false,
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
- Scaling (plan 7; design `docs/superpowers/specs/2026-11-15-scaling-filters-design.md`, plan
  `docs/superpowers/plans/2026-11-15-yavcu-plan-7-scaling-filters.md`; asked for by the owner as the scaling part of
  the Lossless Scaling list):
  - Menu: Video > &Scaling (`scaling`), after Crop..., holds in order &Bilinear (the default: the shader of before
    plan 7, unchanged), &Nearest, &Integer, &Sharp Bilinear, &Lanczos, Bilinear + &CAS, AMD &FSR 1, N&VIDIA Image
    Scaling, S&GSR, &Anime4K, &xBR, a separator, S&harpness... and Scale Fac&tor... (object names `scaling0` to
    `scaling10`, `sharpness`, `scaleFactor`). One ticked choice, saved at once; the status bar shows "Scaling: <name>".
  - Sharpness... (0 to 100 in steps of 5, remembered for each filter): enabled for Bilinear + CAS, AMD FSR 1, NVIDIA
    Image Scaling and SGSR; disabled for the others, with the status tip "The chosen filter has no sharpness setting."
    (enabled: "Set the sharpness of the chosen filter."). It shows "Sharpness N for <name>". The mapping to each
    filter's own parameter: CAS 0 to 1 (default 50); FSR 1's RCAS 2.0 to 0.0 stops, 100 the sharpest (default 90, the
    author's 0.2 stops); NIS 0 to 1 (default 50); SGSR's edge sharpness 1.0 to 2.0 (default 100).
  - Scale Factor... ("Fit the window", the default, or "Custom" with 25 to 800 % in steps of 5): shows "Scale factor:
    fit the window" or "Scale factor N %". Custom draws the cropped size times the percentage, centred: black around
    a smaller picture, the edges cut off equally around a larger one. Keep Aspect Ratio has no effect while Custom is
    on; View > Zoom is unchanged. The Percentage field's accessible name is "Percentage, custom scale factor in percent
    of the captured size" (it contains the visible label; before the final-review fix pass it did not) and its description
    "Enabled when Custom is chosen."
  - Integer draws the largest whole multiple of the cropped size that fits the picture area (Fit) or does not exceed
    the factor (Custom), centred, black around it. While the picture is drawn smaller than the cropped capture,
    Integer, FSR 1, NIS, SGSR, Anime4K and xBR use Lanczos instead (its kernel widened by the shrink factor, at most
    4 times). The menu keeps the chosen filter ticked and the Filter figure shows Lanczos. The first time this
    happens a message box titled "Scaling filter" says once: "This filter only enlarges the picture. While the
    picture is drawn smaller than the capture, Lanczos is used instead. This message is shown once."
    (`[scaling] fallback_notice_shown`; the box comes once for the whole program, not once per filter). Sharp Bilinear
    while shrinking stays Sharp Bilinear (no fallback).
  - On this PC's screens (as the reports record them: Paperlike103 731x585 available at scale 1.75, about 1280x1024
    pixels; RTK UHD 960x720 at scale 1.75, about 1680x1260 pixels) both are smaller than a 1920x1080 capture. So in "Fit the
    window" the picture of a 1080p capture is always shrunk here, also in fullscreen and at Zoom 200 % (the program keeps
    the window on its screen), and Integer, AMD FSR 1, NVIDIA Image Scaling, SGSR, Anime4K and xBR always fall back to
    Lanczos. They run with Video > Scaling > Scale Factor... > Custom at 100 % or more (the target is the cropped size
    times the percentage whatever the window, so nothing is shrunk; above 100 % the picture is cut off at the edges) or with
    a smaller capture resolution (for example 1280x720 in File > Capture Device).
  - A filter that cannot be built (a shader that does not compile, a texture that cannot be made): a message box
    titled "Scaling filter not available" says once per run and filter "The scaling filter <name> could not be
    started, so the picture is drawn with Bilinear instead. The log has the details. The setting is kept."; the log
    has the error ("The scaling filter <name> could not be built; Bilinear is used instead. <details>"). Both boxes
    wait while another box or a menu is open. In a check's window the text is recorded (`noticesForCheck()`) and no
    box opens: the real boxes have not been seen by anyone. A draw or a build that fails because the graphics device was
    removed or reset does not raise this box (the present's own failure leads to the rebuild of the output). Every
    successful build of the output (the chain's `init()`) forgets which filters failed, so the chosen filter is tried
    again after a rebuild; the window's once-per-run rule for the box stays. The check hook
    `failScalingFilterForCheck(-1)` only stops failing filters that are chosen later: a filter that has already failed
    stays on Bilinear until the output is built again (the self-test shows it: a filter made to fail, the hook cleared,
    still Bilinear, then after a rebuild Sharp Bilinear again).
  - Keys in `yavcu.ini`: `[video] scaling` (bilinear, nearest, integer, sharp_bilinear, lanczos, bilinear_cas, fsr1,
    nis, sgsr, anime4k, xbr; any case; an unknown value reads as bilinear and the log names it), `[video]
    scale_mode` (fit or custom), `[video] scale_percent` (25 to 800, default 100, kept while the mode is fit; a value
    outside the range reads as 100 and the log says so; any whole percentage in range is accepted), `[scaling]
    sharpness_bilinear_cas`, `sharpness_fsr1`, `sharpness_nis`, `sharpness_sgsr` (0 to 100), `[scaling]
    fallback_notice_shown` (true or false).
  - Scaling happens at presentation, on real and in-between frames alike (one present path); the frame generator
    still sees the whole captured picture. Only the visible part of a target larger than the picture area is
    computed. The filters work on the 8-bit sRGB picture as captured (no resampling in linear light). Since plan 8 a
    filter's shaders are compiled ahead on a worker thread when the filter is chosen and after every rebuild of the
    output; until they are ready the picture is drawn with Bilinear (the Filter figure shows Bilinear for that moment).
    The self-test measures the first use of NVIDIA Image Scaling after a rebuild: the longest time between two presents
    was 46.9 ms (plan 7: about 470 ms).
  - What each filter does: Nearest, point sampling. Sharp Bilinear: hard pixel edges at the largest whole multiple
    not above the scale (per axis), blended bilinearly for the rest. Lanczos: two passes, 3 lobes. Bilinear + CAS:
    bilinear to the target, then AMD CAS. AMD FSR 1: EASU to the target, then RCAS. NVIDIA Image Scaling: the NIS
    scaler (a compute shader). SGSR: Qualcomm SGSR 1 (the mobile variant of the vendor's header). Anime4K: Upscale
    CNN x2 (M), nine passes that give exactly twice the source, then Lanczos to the target. xBR: level
    2 at 2x, then Lanczos to the target; the port leaves out the original's `* 1.0001` on the sampling position
    (see "Third-party code" below). The vendor filters and the two ports first copy the visible source part
    into a texture with a margin, so only the visible part is computed.
  - Third-party code, each in its own folder under `third_party/` with its licence and a `NOTE.txt` (repository,
    pinned commit, SHA-256 of every file, licence): `fidelityfx-fsr` and `fidelityfx-cas` (AMD, MIT; commits
    a21ffb8f6c13 and 9fabcc9a2c45), `nvidia-image-scaling` (NVIDIA, MIT; 35e13ba316c9), `snapdragon-gsr`
    (Qualcomm, BSD 3-clause; d926f074bcb9), `anime4k` (bloc97, MIT; 7684e9586f8d) and `xbr` (Hyllian, MIT, from
    libretro's slang-shaders; 259ff81f4b8d). Anime4K and xBR are hand ports to HLSL that sit beside the original
    (`Anime4K_Upscale_CNN_x2_M.hlsl`, `xbr_lv2_2x.hlsl`, under the original's licence); the Anime4K weights and
    biases and the xBR constants are copied unchanged. The xBR port has one deliberate difference from the
    original: it leaves out the original's `* 1.0001` on the sampling position (commit 0c2b56b). With the factor
    the position drifts with the source width and, from a source about 2500 pixels wide on, a pixel of the wrong
    source column was read (a 3840-wide check failed with it and passes without it); at exactly 2x the factor is
    not needed. The original's text in `third_party\xbr` is unchanged (its hash is the same). The shader files are built into `yavcu.exe` as resources
    (`src/app/scaling_shaders.rc.in`; under the Visual Studio generator MSBuild's own tracking of what the resource
    compiler reads rebuilds them when a shader file changes, not the CMake property, as the comment in
    `src/CMakeLists.txt` says) and the licence texts are copied to `dist\bin\64bit\third-party-licences\`
    after every build (SGSR's licence asks for its notice with binary copies). The two `ffx_a.h` headers of AMD's sets are
    copied there too, as they are, as `fidelityfx-fsr-ffx_a-header.txt` and `fidelityfx-cas-ffx_a-header.txt`, because each
    carries a second copyright notice (Michal Drobot, MIT) that AMD's licence files do not; no licence text was written
    by hand. Help > About names the third-party code and the folder. No code of Magpie or any other
    GPL-3.0 project is used. `scripts\fetch-scaling-shaders.ps1 -Set fsr|cas|nis|sgsr|anime4k|xbr` fetches a set at
    its pinned commit and verifies each file's SHA-256 and licence text again (run it from PowerShell; the files
    are committed, so it is needed only to check them again; exit code 1 means a file was not as expected and must
    not be used, 2 an unknown set).
  - Checks: unit tests of the planning function, the sharpness mapping, the settings keys and the texts; the
    self-test's scaling section (a bench with a still frame of the pattern on a device of its own, then every
    filter on the real output stage, enlarging and shrinking); the UI check's Scaling section. What they judged and
    the figures are under "Scaling filters (plan 7): what the checks measured".
- Adaptive frame generation (plan 8): Video > Frame Generation > Adaptive shows the game at a target frame rate with the
  program's own frame generator (written for this program; no third-party code and no code of Lossless Scaling, Magpie, SVP,
  RIFE or FSR 3). Design `docs/superpowers/specs/2026-11-15-adaptive-frame-generation-design.md`. Everything below is from
  the code and from the checks on the test pattern; nothing of it was run on the capture card by an implementer
  ("Live runs of plan 8" is the controller's).
  - The generator (`src/output/frame_generator.cpp`, compute shaders, shader model 5, compiled ahead on a worker thread
    when Adaptive starts, about 6.8 to 7 s on this PC in the bench and the UI check (4.6 s on the output stage in the self-test;
    the live checks print "adaptive started N s after the warm-up", 5.3 s and 7.8 s, and their warm-up is 2 s, so about 7.3 and
    9.8 s after Adaptive was chosen: the compile time varies with the load on the graphics card and the processor); real
    frames are shown meanwhile and the UI check judges that no gap above 250 ms occurs (`ui_check_adaptive.cpp`); it works on the captured picture before the scaling and writes R8G8B8A8). Per pair of real
    frames A and B: a motion field in both directions (A to B and B to A), found on a pyramid of 4 levels with block sums
    from which each block's mean is removed (so a brightness change between the frames does not hide a match), checked
    against each other; where they disagree the pixel is uncovered (B's sample only) or covered (A's only); a noise figure N
    per pair (the half-pixel costs of the flattest blocks that have some variation; black bars are left out) that scales
    what counts as "matches badly" and the agreement test of two samples; a local fill vector (the most common consistent
    vector, clustered, in a 9 by 9 window of positions 4 blocks apart) instead of any global background; per-pixel vectors in
    blocks that straddle the edge of a motion (objects off the 8 pixel grid); smoothing at every level, a block keeping its
    own vector when it is clearly better; scene cuts decided at the smallest level in both fields (then A is shown as it
    is); fades blend. Then a picture at any t between A and B from the fields. The first plan's text (a 3 by 3 median,
    one field, a fixed 24 level agreement and one cost per pixel, plan decisions 5 to 10) was replaced by this during the
    task's six fix rounds (last commit 6b98095); decision 7 (smoothing) was replaced too, decision 13 now reads "setting
    values change only by the controller" (the bench's `generator setting` line prints the values in use) and decision 14's
    timing lines judge the minimum of 7 back-to-back runs, with the median and the maximum printed. Five more plan
    decisions changed later and the plan's text no longer holds for them: 20 and 21 (the owner's decision of 2026-11-16,
    "Lower delay": D is the wait within which 9 in 10 of the last 2 seconds' new frames arrived, plus 4 ms, not the longest
    wait; see "The timeline" below), 28 (the history holds 16 new frames, not 8, so the
    pair of a moment D late is kept for games up to about 100 new frames a second), 39 (the scenarios judge each step of the
    bar against the step its two moments call for, the real frames' bar by capture time, within 1 pixel, not even steps within 3 %; the screen intervals and missed refreshes are printed, not judged, because they depend on the
    compositor; the hitch is judged by the rule of 2026-11-16: the last picture held, the moment never back and D within
    the regular wait's range, instead of D's growth of at least 30 ms, and for a while D at least the hitch's wait) and 40 (the longer look: the window for the next repeat is 2.5 times the
    current interval between skips, not a fixed 2.5 s, and the back-off is released after 30 s without a skip; see "Catching
    up"). Decision 22 (a moment within 1 ms of a real frame shows that frame) is kept.
  - Repeat detection (`src/output/repeat_detector`): each captured picture is compared with the one before on the graphics
    card, in blocks of 8 by 8 pixels (the sum of the absolute brightness differences); it is a repeat when no block's mean
    difference is above 2 levels of 255 (`kRepeatThresholdLevels`, kept after the live run, see Known limits). It costs about 0.2 ms
    per picture (the bench: 0.167 ms at best, 0.188 ms median at 1080p; the live run under load: `acquire()` 0.09 ms median,
    0.25 ms at most) and is polled without waiting (provisional history slots, at most 3 pending); `acquire()` took 0.15 to 0.30
    ms in the scenarios (up to 13 ms when it waited). The live check prints the distribution (`repeat figures:`) in runs
    with Off or Adaptive.
  - The timeline (`src/core/adaptive.h`, `AdaptiveTimeline`): the game's new frames with their capture times (the newest 16
    are kept); for each frame time the moment "frame time minus D" is mapped onto the capture clock by the smallest
    arrival-minus-capture time of the last 2 seconds (followed at once for 2 seconds, then at most 2 ms a second); the pair
    around the moment and its t are shown (a moment within 1 ms of a real frame shows that frame). D (decisions 20 and 21 as
    the owner changed them on 2026-11-16, choosing "Lower delay") is the wait within which 9 in 10 of the new frames of the
    last 2 seconds arrived (a wait is the time from a new frame's moment to the next one's arrival; the smallest wait at or
    above 90 % of them by count) plus 4 ms for the generator, at most 150 ms (a wait above the cap is a stall and is left
    out); it grows at once when that percentile rises and shrinks by at most 10 ms a second. A wait longer than D is not
    covered: when the moment reaches the newest real frame before the next one has arrived (a hitch) that frame is shown
    again, the moment never goes back, and when the late frame arrives the timeline goes on from where the moment is (the
    moments in between are not shown). One long wait does not raise D; a tenth of the waits being long does (a game that
    slows from 30 to 20 fps gets its new D within about 0.3 s, with a few held frame times meanwhile). Before 2026-11-16 D
    was the longest wait of the last 2 seconds; the figures of `live-adaptive-60` and `-40` below were taken with that
    rule. The moment also never goes back after D grows. Below 10 new frames a second (counted over the last second) only
    real frames are shown.
  - The target: 0 is the monitor's rate, or 30 to 240, held to the panel's rate (`EffectiveTargetFps`). At the monitor's
    rate (within 0.5 %) every refresh is a frame time; below it the frame times lie on a grid of 1 / target that shows
    unevenly when it does not divide the monitor's rate. The output presents once per monitor refresh (the output thread waits
    on the swap chain's frame-latency object), VSync always, and a refresh without a new frame time shows the same picture
    again. Frame times are kept on the refresh grid (`RefreshTime`: a wake up to 1 ms before a grid point counts as that
    refresh); the thread's own lateness is judged at most 4 ms in the self-test and a stall within about -1 to +4.25 ms of a
    whole refresh cannot be seen by it. The live check judges the mean interval on the screen, the share of screen times seen
    and, since fix 1 of Task 9, that at most 1 % of the screen intervals (of the whole period since the final fix pass; the first
    4096 presents before it) are more than 0.5 ms from one refresh (a refresh shown twice or missed), all against the composition period (see the next bullet).
  - Two monitor rates (found in the UI check on 2026-11-16): on this PC the primary, DISPLAY2, is 1600x1200 at 60 Hz and
    DISPLAY1 (RTK UHD) a custom 1680x1260 mode at 42 Hz. The desktop is composed at 60 Hz, so on DISPLAY1 about 18 of every
    60 composed frames never reach the panel. Everything the owner reads (the Gen figure's rates, the status messages), the
    Auto rule and both audio delays use the panel's rate (`MonitorRefreshHz`); Adaptive's refresh grid uses the desktop's
    composition period (`CompositionRefreshHz`) and its target is held to the panel's rate. Adaptive shows about the panel's
    number of new frames a second on its faster composition grid, so the motion has the unevenness of one composition period
    that a windowed present cannot avoid (only a fullscreen present at the panel's own vblank would remove it). The output's
    display figures (To screen, the screen interval, Jitter, Unseen) come from the composition's statistics and describe when
    a frame was composed, not when the panel scanned it out, so on such a monitor they read the composition rate and not the
    panel's; the live check therefore judges its screen lines against the composition rate and prints both. The x2 catch-up's
    display rule uses the composition period since the final fix pass of plan 8 (its legs are frame statistics in composition
    time; its lag rules are absolute times), and x2's audio delay stays on the panel's rate. Open: whether x2's audio delay should
    use the composition period instead of the panel's rate on such a screen (a difference of about 7 ms in x2's audio delay
    there); the live runs on Display 2 (below) do not settle it.
  - The sound's delay with Adaptive: D plus half a refresh, following D in steps of at least 3 ms (a starting rule; it probably does not
    reach the ear as meant, see Known limits, "The sound with Adaptive"). The Gen figure of the advanced status bar reads "Gen 20 to 60 fps 1.2 ms" (the game's
    real rate, the rate shown, the generator's graphics-card time per made frame; "--" without a time; "Gen --" before a real
    rate). The time is measured only while the advanced status bar is on (a timing query costs work per present). Screenshots
    with Adaptive are taken at a present that shows a real frame.
  - Memory: a history of 16 new frames and a pool of 20 frame-size textures (20 times 8.29 MB: about 166 MB at 1080p and 660 MB
    at 4K), plus the previous picture and the generator's own textures (two R32F luma pyramids, four R8 full-size maps and the
    RGBA output), in all about 210 MB at 1080p and about 850 MB at 4K (an estimate from the textures, not a measurement; the
    first figure of this note left the second part out); every captured picture, repeats included, is copied into one. The scaling
    chain keeps one copy texture per format, so no texture is made per present under Adaptive.
  - The Target Frame Rate dialog: Monitor's &refresh rate and &Custom (radio buttons), &Frames per second (30 to 240; enabled
    with Custom; its accessible name "Frames per second, custom target frame rate", its description "Enabled when Custom is
    chosen."), OK, Cancel; it opens on the choice in effect. Messages "Target frame rate: monitor's refresh rate (60 fps)"
    and "Target frame rate: 72 fps". The one-time notice, titled "Adaptive frame generation": "Adaptive frame generation adds
    delay: about one of the game's frames. It works best when the capture runs at the console's own rate, usually 60 fps (File
    > Capture Device)." and "This message is shown once." (`[framegen] adaptive_notice_shown`); it comes only from choosing
    Adaptive in the menu (not when the saved mode is Adaptive), is posted and waits like the other notices behind the VSync
    notice, and a check's window records it instead of opening it.
  - Checks: the unit tests of `core/adaptive`, the settings keys and the texts; the self-test's generator bench, repeat bench and
    Adaptive scenarios on the output stage (a test pattern with repeated pictures and a hitch); the UI check's Adaptive
    section; the live check's `adaptive:` lines (below). What they measured is under "The program's own frame generator: what
    the bench measured". The self-test's screen intervals and missed refreshes depend on the compositor and are printed, not
    judged (the owner's rule from plan 7); the hitch is judged by the rule of 2026-11-16 (the last picture held, the moment never
    back, and D within the regular wait's range: one hitch does not raise it to cover itself).
- Built-in frame generation (plan 2b): AMD frame rate conversion (`FRC_x2_PRESENT`, profile high,
  fallback off, submit twice) on the app's own Direct3D 11 device. Status bar field `Frame gen:` with
  the values `off`, `x2`, `auto (idle)` (Auto, capture rate too high for the monitor), `adaptive`
  (Adaptive running), `starting`,
  `failed` (AMF missing or an error: a message, mode off for the session). While active, each real
  and in-between frame is shown for one refresh (plan 3, measured on the screen); the sound is delayed
  by one monitor refresh plus 3 ms (20 ms at 60 Hz; plan 6) plus the Sync Offset (the delay changes in steps of at least 3 ms). `yavcu.ini` keys: `[framegen]`
  `mode` (off, auto, always, adaptive), `vsync_notice_shown`, `target_fps` (0, the monitor's refresh rate, or 30 to 240; any
  other value reads as 0 and the log names the accepted values) and `adaptive_notice_shown`; `[audio] sync_offset_ms`. Checks:
  ctest entry `frc`
  (`yavcu_frc_check`, the generator on a moving bar), the frame generation section of `--ui-check`
  (Always, then Off, on the test pattern) and the live check's argument: `--live-check <report>
  <seconds> [device] [fps] [off|auto|always|adaptive] [display 0|1|2] [scaling filter] [target fps]`, through `run-check.ps1 -Mode live
  -Fps 30 -FrameGen off|auto|always|adaptive -Display 1 [-Filter fsr1] [-Target 40]` (-FrameGen needs -Fps, -Display needs
  -FrameGen, -Filter needs -Display, -Target needs -FrameGen adaptive and -Display, and passes `bilinear` when -Filter is
  missing; display 1 is the primary monitor, 0 lets Windows choose, which differs from run to run;
  the filter is a `yavcu.ini` value, see "Scaling (plan 7)").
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
  generation is switched, the output is rebuilt, or a frame comes without an in-between frame. Since plan 8 the rule also
  judges a skip over a longer stretch: a skip that its look judged as held, followed by another small-lag skip within 2.5
  times the current shortest time between two such skips (2.5 s at the start), did not hold after all: it counts as not
  held, the limit rises by 2 ms for the frames after the second skip (up to 12 ms), and the shortest time between two
  small-lag skips doubles (up to 16 s, the window for the next repeat growing with it); after 30 s without a skip of either
  lag rule the limit and the time step back toward 4 ms and 1 s, and `reset()` puts them back at once. In the unit test of
  the measured pattern (lag 6 ms, one frame of 2 ms after each skip) the rule now leaves out 3 frames in 10 s and stops
  (it left out 10, one a second, before); with a lag of 11 ms it leaves out 5 in 40 s (the last at 15.18 s, the first release of the back-off at 45.18 s) and 9 in 100 s (the
  last at 91.48 s, 6 repeats, ending at 16 s and 12 ms: a unit test pins the cycle). Under real load it was seen once, in
  a self-test run of Task 8's fix (2026-11-16): 2 skips, 2 that did not hold, the limit
  at 8 ms, a median lag of 6.92 ms that passes the lag line only because the limit rose (the line also prints the median
  against the starting 4 ms). The controller measured it under load on 2026-11-16: x2 at 30 fps with two self-tests beside it, pickup to screen 54.83 ms
  (92 frames left out in 2 minutes, 3 did not hold; "Live runs of plan 8"); the delay did not come back to plan 6's 46 ms.
  Without a backlog a real frame is on the screen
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
  comes from `MonitorRefreshHz`, read once a second after the presents; since plan 8 also at once after a rebuild or resize,
  and after two late wakes in a row, but not more often than every 250 ms). The rule does not mend the
  state when it comes back: it came back in the self-test on 2026-11-15 (two runs in a row and several
  later ones: a real present's end to the screen 49.5 ms), the rule left one in-between frame out, the
  next times were as high, so the skip did not hold and the rule switched itself off for 5 minutes. So
  the state is a longer pipeline, not a backlog the program can drain; its cause is unknown (the traces
  cannot tell). In the nine console-on live runs of the morning made after the rule was built the state did not come
  up (one run had three self-tests running beside it). In the evening it came up in one live run on the
  branch (Always with Bilinear + CAS: a present's end to the screen 49.3 ms; the display rule left one frame out,
  it did not hold, the rule switched itself off) and in run 4 of the lag comparison on the branch (lag median 5.60 ms); the
  rule did not mend it there either. An idea not tried: PresentMon's presentation mode while the state lasts.
- `StatsSnapshot::generation_skips` counts the frames left out (with counts per rule and of skips
  that did not hold); the live check and the self-test print them as the `catch-up:` line. Judged:
  the live check's mean pickup to screen (at most 58 ms, and at most 3 refreshes plus 5 ms over at
  least one drift cycle), the self-test's median lag (below the catch-up's own current small-lag limit),
  and in the live check the median time from a real present's end to the screen (below 2.5 refreshes).
  The self-test prints that last figure ("present end to screen: the compositor holds one frame more (not
  judged in the self-test ...)") without judging it, by the owner's decision of 2026-11-15; the live check
  still judges it and fails in that state, with no defect in the program that was found (the delay is then
  really too high). The self-test's median lag line (comparison of 2026-11-15, reports `build\plan7\lag-branch-*`
  and `lag-master-*`): on the branch (0c2b56b) it failed in 2 of 5 runs (lag medians 8.01 and 5.60 ms; the others
  0.35, 0.42 and 0.69 ms), on `master` (0d4a59a) in 1 of 6 (7.88 ms, with a pickup to screen of 54.24 ms and 3
  in-between frames left out in 3 s; the others 0.38, 0.43, 0.36, 2.42 and 0.98 ms). That is too few runs to call a
  difference, and the same failure exists on `master`, so it is not shown to be caused by plan 7. In the failing
  runs the wait before the in-between frame blocked about 5 to 6.5 ms in most pairs, the 4 ms rule fired once a
  second (3 skips in the 3 s window), the lag came back, and "did not hold" stayed 0, so the self-check did not
  catch it and the limit was not raised: about 6 ms more delay and one left-out frame a second in that state.
  Earlier the same day, in builds of the plan's tasks, the line also failed in 3 of 6 self-test runs (4.46 ms
  against 4.00 ms) and in 3 of 4 runs of the xBR task, while other programs were probably using the graphics card
  (not confirmed; that count was not compared with `master`). Not investigated further; see "Frame generation with late
  frame tap copies" under Known limits and "Next plans", item 0.
- Pacing trace (plan 6): while display timing is on, the output thread keeps a record per source
  frame (pickup, popped, acquired, and for each present the wait, its end, its count and its screen
  time). The live check writes it as `<report>.pace.csv` and prints `pace:` summary lines; the
  self-test prints the summary.
- Check modes of `yavcu.exe` (each writes a report; started through `scripts\run-check.ps1`):
  - `--selftest <report> [--renderer d3d11|d3d12]`: output stage on a synthetic source (frames, picture, recovery, stop). With
    `--renderer d3d12` (the ctest entry `selftest-d3d12`, plan 16) every output stage it makes runs on Direct3D 12, the two benches that
    use devices of their own are left out, and a section checks the fallback to Direct3D 11.
  - `--ui-check`: the window on the test pattern (menus, status bar messages, restarts,
    dialog, audio, frame generation, the Video menu, Video > Scaling, screenshots, Adaptive, theme, high contrast,
    focus).
  - `--live-check`: the window on a real capture card (seconds to measure, part of the device
    name, optionally an fps, a frame generation mode (off, auto, always, adaptive, x3, x4 or driver), a display, a scaling filter by its
    `yavcu.ini` value and an Adaptive target frame rate, 0 or 30 to 240, in that order; then `--renderer d3d11|d3d12` (plan 16: the
    window's renderer, printed as `renderer: asked ..., in use ...`, and a fallback fails the run), `--gpu <number|name>` (plan 23:
    the GPU the whole program uses, the menu's number, 0 Automatic, or a GPU's written name; first of the trailing flags, before
    `--renderer`; an unknown one ends the program with exit code 2 before the engine starts, listing the adapters; every live run
    prints `gpu: <name> (DXGI adapter <n>; asked: <the text or automatic>)` and judges that the engine runs on the GPU asked for and
    that the window's Video > Preferred GPU has that entry ticked; `run-check.ps1 -Gpu <number|name>`), `--fullscreen` (plan 18: a flag
    without a type; the window is fullscreen for the warm-up and the measuring period and leaves it before the checks that read the
    status bar; `fullscreen: yes` is printed and judged, and with `-FrameGen driver` the Driver presents (VSync off) at the end of the
    period are judged too; the sync tests and the saved picture are taken after leaving fullscreen, in the window, and
    `--fullscreen --preview` puts the fullscreen main window over the preview), `--flow-scale 100|50|25` and `--performance` (plan 20:
    the window's Flow Scale and Performance Mode, after `--fullscreen` and before `--limit`, so the order on the command line is
    `--gpu`, `--renderer`, `--fullscreen`, `--flow-scale`, `--performance`, `--limit`, `--preview`, `--sync-test`; every live run prints
    `generator quality: flow scale N %, performance mode on|off (the stage's: ...)` and judges that the output stage has the quality
    asked for; `run-check.ps1 -FlowScale 100|50|25` and `-Performance`), `--limit`, `--preview`,
    `--sync-test`). It prints a `scaling:` line (the filter chosen,
    the one in use, whether it was Lanczos standing in for a filter that only enlarges, its graphics-card time per present
    and the number of presents measured, the filters that could not be built); the line is printed, not judged. It prints
    the `repeat figures:` line in runs with frame generation Off or Adaptive (the distribution of the block figures of each
    picture against the one before, repeats and new frames apart; with x2 the comparison would change the timing, so it is
    not made). With Adaptive the check first waits for the generator to run (at most 30 s; it prints "adaptive started N
    s after the warm-up"), then 2 s more, and the measuring period follows. It then prints the `adaptive:` line (the target,
    the game's real rate, the rate shown, D now and its mean over the period, the generator's graphics-card time (with the flow scale and
    Performance Mode of the run beside it) and the
    frames made, the frame times with a hitch, the repeats and new frames, the monitor's rate and the composition rate) and
    judges, with a refresh meaning one period of the desktop's composition (the panel's rate where the two agree; both are
    printed): one frame shown per refresh (the mean interval on the screen within 0.5 ms of one refresh, at least 99 %
    of the presents seen, and at most 1 % of the screen intervals of the whole measuring period more than 0.5 ms off one
    refresh, counted as the screen times arrive and printed as "N of M screen intervals"; until the final fix pass of plan 8 it
    counted the first 4096 presents only); the output dropped no frame in the period; the mean pickup to screen at most the mean D plus 3
    refreshes plus 5 ms (printed beside it); the generator at most 8 ms of graphics-card time per made frame, when frames
    were made. These are the plan's decision 43's limits; the controller's live runs (2026-11-16, Display 1) kept every one, and
    nobody loosens one without a measured reason.
  - `--first-run-check`: the normal start (`RunViewer`) twice against an empty temporary folder:
    run 1 is a first start, run 2 must restore what run 1 saved; runs 3 to 5 check the preferred
    display (from the file, and from the menu action) and a read-only `yavcu.ini`.
  The check modes use temporary settings folders, stay muted and must not take the keyboard focus.
  The checks are silent by default (plan 22, task 2c): the engine check, the self-tests, the ui, plugin and filter checks (and
  their child processes) mark every render buffer of their own process silent (`src/engine/check_silence.{h,cpp}`: the
  ReleaseBuffer entry of AudioSes.dll's render client, in that process's memory only), so their monitor and the sync beep are
  played but nothing is heard; nothing is muted, no volume is changed and nothing persists, so a crash leaves nothing behind.
  Each prints a `check sound:` line before its result (the engine check also judges that the beep reached the silent buffers).
  For real sound set `YAVCU_CHECK_SOUND=1` before `.\build.bat` or ctest, or give `scripts\run-check.ps1 -Mode selftest|ui
  -Sound`. The live check, the first-run check and the viewer are never silenced. No check line is skipped: no entry of
  build.bat records the played sound back (the engine check's loopback line judges packet times, which still come).
  The checks stay in the background (owner's request, 2026-11-26): no entry of build.bat makes one of its windows the foreground
  window, also when one of them closes or goes fullscreen. In the ui, plugin and filter checks `src/app/background_windows.{h,cpp}`
  makes every top-level window of the program non-activating as it is shown (`Qt::WindowDoesNotAcceptFocus` on its native window,
  which also makes Qt refuse `requestActivate()` and so `SetForegroundWindow`; `WS_EX_NOACTIVATE`, so a click does not activate it
  and Windows never picks it when the foreground window closes; shown without activation; `SWP_NOACTIVATE` added to every move,
  size or show of it; a click of the owner's mouse on it or its picture answers `MA_NOACTIVATE` and is not passed on, since a
  click on the title bar starts a move that activates even a `WS_EX_NOACTIVATE` window) and prints a `background windows:` line
  (how many, the activations Windows still reported inside the program, the popups shown while no window had Qt's focus, for
  which Qt itself calls `SetForegroundWindow`, none today, and the owner's clicks kept from them). The
  self-test's windows and the game target already had `WS_EX_NOACTIVATE`; the window-capture test windows of the ui and engine
  checks are `WS_DISABLED` instead (Windows Graphics Capture delivers no frame of a `WS_EX_NOACTIVATE` window). Every entry (unit,
  engine, the three self-tests, ui, plugins, filters, frc) has a foreground guard (`src/core/foreground_guard.{h,cpp}`: a thread
  of its own with an out-of-context `EVENT_SYSTEM_FOREGROUND` hook and a 20 ms poll of `GetForegroundWindow`, counting windows
  of the check's process and of the processes it started) that prints `foreground guard: ...` (the foreground window at the
  start and any window of the check that became the foreground window) and judges `no window of the check became the
  foreground window`; the ui check and the self-test keep their `no window of the check took the keyboard focus` line. The
  fullscreen display rule: with more than one display the ui check moves a window that goes fullscreen to the last display in
  Qt's list that is not the primary one first (`SetCheckFullscreenScreen`, `src/ui/window_shared.h`) and back where it was when it
  leaves; a maximized window stays on its own display (one section, "a maximized window that goes fullscreen is maximized again
  ...", about half a second: moved off and back, its return to maximized made Windows activate it); it prints
  `fullscreen display of the check: ...` at the start and `fullscreen: "<title>" went fullscreen on
  \\.\DISPLAYn (the primary | not the primary), <geometry>` for each fullscreen section. With one display fullscreen stays where
  it is. The live check, the first-run check and the viewer keep their behaviour.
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
- `build.bat` runs `scripts\build.ps1`: configures and builds into `build\app`, then runs the five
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
- Plan 7 branch, an earlier `.\build.bat` (the re-review fixes on top of e59350e, 2026-11-15; log
  `.superpowers\sdd\final-fix-plan-7-build3.log`, in an ignored folder): no compiler warning at /W4 (this build compiled the
  files changed since e59350e); 5 entries, 2 passed and 3 failed: `unit` passed (265 tests) and `frc` passed; `engine` FAILED on its sound-device line, as before; `selftest` FAILED on the SGSR soft-edge line only (299 checks passed, 49 s); `ui` FAILED on the frame-tap line only (392 passed, 132 s).
- Plan 7 branch, the build of e59350e (the final-review fix pass, 2026-11-15; log
  `.superpowers\sdd\final-fix-plan-7-build2.log`, in an ignored folder; that log compiled no file, because
  `final-fix-plan-7-build1.log` had compiled the same code: 45 compile lines, no warning): 5 entries, 2 passed and
  3 failed. `unit` passed (264 tests) and `frc` passed. `engine` FAILED on its sound-device line, as before. `selftest`
  FAILED (53 s in that run) on the SGSR soft-edge line, on the frame generation median lag line and on "about 180 frames
  are handed off in 3 seconds at 60 fps" (165 handed off; that run had 31 late copies and 27 upstream gaps and a generator
  time of 3.30 ms; the frame tap's copies were late, and other programs using this PC is a guess, not confirmed); three reruns of `selftest` (`.superpowers\sdd\final-fix-plan-7-selftest-rerun1..3.txt`)
  failed only on the SGSR line (299 checks passed, 1 failed, each time). `ui` FAILED (133 s) on one line only, "the frame
  tap skipped no frame during the check" (392 checks passed). The ui reruns are listed in the report of the pass,
  `.superpowers\sdd\final-fix-plan-7-report.md`.
- Plan 7 branch, the last `.\build.bat` of its Task 9, the older build (2026-11-15; log `.superpowers\sdd\task-9-build.log`, in an
  ignored folder; the head 0c2b56b had 291 self-test checks passed, `plan-7-ctl-build3.log`): no compiler warning at /W4; 5 entries, 2 passed and 3 failed. `unit` passed (258 tests) and `frc`
  passed. `engine` FAILED on its sound-device line ("the log has no failed sound device change and no audio monitor
  warning or error": `audio_monitor_init_wasapi: Failed to initialize: 8889000A`, as before). `selftest` FAILED on
  one line only, the SGSR soft-edge line (288 checks passed, 44 s in that run; the self-test takes about 44 to 47 s;
  ctest limit 120 s). `ui` FAILED on one line only, "the frame tap skipped no frame during the check" (388 checks
  passed, 132 s, ctest limit 180 s, raised from 120 s in plan 7; 25 frames skipped): it fails in most runs of that
  day on this PC; it also failed once on the commit before this plan's first task, and whether the branch's later
  changes matter was not compared for this line. The self-test's frame generation median lag line passed in this
  run; it fails in some runs on the branch and on `master` alike (2 of 5 on the branch, 1 of 6 on `master` on
  2026-11-15; see "Catching up"). The first-run check was not run for this branch (not recorded as run); the live
  check was run by the controller (section "Live runs of plan 7").
- `run.bat` starts the viewer (`dist\bin\64bit\yavcu.exe`); arguments are passed on.
- `scripts\run-check.ps1 -Mode <selftest|ui|live|first-run> [-Seconds n] [-Device text] [-Fps n]
  [-FrameGen off|auto|always|adaptive|x3|x4] [-Display 0|1|2] [-Filter <filter>] [-Target <fps>] [-Renderer d3d11|d3d12] [-Sound] [-Report path]` starts a check, waits for it (yavcu.exe is a GUI program and returns at once
  otherwise), prints the report and returns its exit code (0 passed, 1 failed, 2 wrong arguments,
  3 a stop() watchdog fired, 4 refused, 5 time limit). It refuses the card modes while OBS Studio
  runs and keeps the report's companion files (`.png`, `.log`, `.run1.*`, `.run2.*`,
  `.settings.ini`). Example: `scripts\run-check.ps1 -Mode live -Seconds 600 -Device GC573
  -Report build\final-runs\live-600-final.txt`. `-Filter` (a `yavcu.ini` value: bilinear, nearest, integer,
  sharp_bilinear, lanczos, bilinear_cas, fsr1, nis, sgsr, anime4k or xbr) needs `-Display` (and so `-Fps` and
  `-FrameGen`: the program takes them in order); anything else is refused with exit code 4 before the program
  starts. `-Target` (0, the monitor's refresh rate, or 30 to 240) needs `-FrameGen adaptive` (x3 and x4 have no target: `-FrameGen x3 -Target 40` is refused with exit code 4) and `-Display`, and the script passes
  `bilinear` in place of a missing `-Filter` (the program takes its arguments in order); `-Mode live ... -FrameGen adaptive
  -Display 1 [-Target 40]`. The self-test's ctest limit is 240 s (180 s before the final fix pass of plan 10, plan 10's sync section having added about 14 s; 150 s before plan 9; plan 8's generator and Adaptive sections had made the self-test take
  about 109 s, plan 9's x3 and x4 scenarios about 22 s more: 136.4 s in the last full build, 137 to 146 s in earlier runs on the
  branch; it prints a line when it takes more than 150 s; the scaling section alone had made it about 44 to 47 s); the script's
  duration for it is 240 s plus the 120 s it adds to every limit. The `ui` check's ctest limit is 360 s since plan 16's final fix
  pass, and the script's ui duration 240 s plus the 120 s (plan 16's Renderer section made the check take about 233 s; before it the
  limit was 300 s and the script's duration 180 s). The limit was 300 s from plan 9 (240 s before plan 9, 180 s
  before plan 8's final fix pass); it took 204.8 s in plan 9's last full build (218 s in Task 6's; 211 s on plan 8's merged
  `master`), with plan 9's section in it (the generator started once more, two more windows). Plan 9's last full build: see the
  plan 9 paragraph at the top.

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
(Off: `live-off.txt`; Always and Auto were run on it too, but those reports are gone or partly overwritten, so only the older Always report is quoted); layout B: Paperlike103 60 Hz
primary (reports `live-60hz-*.txt`; they say 731x585 available at scale 1.75, about 1280x1024 pixels; an earlier version of this
line said 1872x1404, which no report says, so it may be the panel's native size and not the mode in use), RTK UHD 42 Hz
secondary (960x720 at scale 1.75). A report's `window on monitor:` line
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

## Scaling filters (plan 7): what the checks measured
All on this PC on 2026-11-15, on the test pattern (a 640x360 still frame: a flat background with a white bar; and a
second frame with a soft edge) on a Direct3D 11 device of the self-test's own, no capture card. The figures come
from the task reports in `.superpowers\sdd` (an ignored folder) and the final build's reports. No person has judged
how any filter looks.
- Plan decisions that changed (also noted at the decisions in
  `docs/superpowers/plans/2026-11-15-yavcu-plan-7-scaling-filters.md`). Decision 18, the sharpness measure ("higher at
  Sharpness 100"): the sum of squared steps along row 540 on the hard-edged pattern (the hard-edge energy) for Bilinear +
  CAS and AMD FSR 1; the steepest step of the green channel across a soft edge (a second still frame, 50 to 205 over
  about 5 source pixels, larger at 100 than at 0 by at least 2 levels) for NVIDIA Image Scaling, whose own code switches
  its sharpening off at a hard step; SGSR's measure was decided by the owner on 2026-11-15: the mean difference of its soft-edge picture from Bilinear's, larger at 100 than at 0 (see below). Decision 26,
  the xBR source: `xbr-lv2-standalone.slang` as planned, but the port leaves out the original's `* 1.0001` on the sampling
  position (commit 0c2b56b, reasons under "Third-party code" above).
- Self-test, the scaling section (the self-test takes about 44 to 47 s now; after the final-review fix pass it also has
  the lines "scaling timing off / on" and "a filter made to fail ... after a rebuild"):
  - Bilinear: 0 of 3686400 bytes differ from a verbatim copy of the old path at 1280x720, also at 400x300 and with
    a crop.
  - Nearest, Integer (twice the source in 1600x900, black around it) and Custom 50, 100 and 300 %: exact pixel
    values of the pattern at known places and the planned target sizes. Sharp Bilinear at 2.5 times: more edge
    contrast than Bilinear, white inside the bar.
  - Lanczos against a reference computed on the processor: the largest difference 1 of 255 (1280x720, 320x180, 300 %
    in 640x360 and with a crop), 0 at 128x72; the limit is 2 of 255 per channel.
  - Fallback: Integer, AMD FSR 1, NVIDIA Image Scaling, SGSR, Anime4K and xBR drawn smaller than the capture
    (320x180, and 50 % in 640x360) equal Lanczos chosen directly (0 bytes differ).
  - Sharpness 0 and 100: Bilinear + CAS and AMD FSR 1 are judged on the hard-edged pattern (the sum of squared
    steps along row 540 is larger at 100: 12740 to 14680 and 15014 to 16764). On the soft-edge frame (the steepest
    step of the green channel across the edge, at 100 against 0) NVIDIA Image Scaling is judged: 24 against 15,
    pass; its sharpening is reduced at a hard step by the vendor's own code (read in it), so on the hard-edged
    pattern its row is the same at 0 and 100 (15522 both; 36 bytes differ), and the owner decided on 2026-11-15
    to judge it on the soft edge. Bilinear + CAS (16 against 15) and AMD FSR 1 (30 against 19) are also printed
    on the soft edge, not judged. SGSR's steepest step does not grow (17 at 100 against 18 at 0), so it is printed and
    not judged; on the hard-edged pattern its sum of squared steps falls (14290 to 12834). Its parameter does reach
    the shader (1.0 at 0, 2.0 at 100; 4800 bytes differ; steps differ by up to 5 levels) but scales only the
    sharpened term inside the correction SGSR adds to the bilinear sample (the correction is not zero at 0, so most
    of SGSR's difference from Bilinear at 0 is its own reconstruction), and does not make the steepest step larger.
    The owner decided
    on 2026-11-15 ("Differs more from Bilinear") that SGSR is judged on the soft-edge frame (Fit, 100 %, 1280x720) by
    the mean absolute difference of the red, green and blue channels over every output pixel between SGSR's picture
    and plain Bilinear's: larger at sharpness 100 than at 0. In the build of that commit: 0.032 at 100 against 0.027
    at 0 of 255, pass (with both SGSR pictures drawn at sharpness 0 the line failed, 0.027 against 0.027). That both
    pictures differ is the existing line "SGSR: sharpness 0 and 100 give different pictures" (4800 bytes differ).
  - Cut-off edges (Custom above the window, the picture compared with the same part of a whole picture): at 400 %
    and 350 % within 1 of 255, judged, for AMD FSR 1, Bilinear + CAS, SGSR, Anime4K and xBR. At 300 % printed, not
    judged: AMD FSR 1 differs by 32 and SGSR by 93 of 255 at a few pixels of one sharp corner (at a scale of
    exactly 1/3 some output pixels sit on a source texel boundary; attributed to the rounding of positions, not
    isolated); Bilinear + CAS 0, Anime4K 1, xBR 0. NVIDIA Image Scaling is printed at every factor: 12, 84 and 57 of
    255 at 400, 350 and 300 %.
  - Anime4K and xBR at 2x: the size is exactly twice the source, then Lanczos to the target; the edge energy of
    row 540 is 23876 and 32258 against Bilinear's 12034; the colour along the top, left and right borders is the
    background's (difference 0, limit 12); two draws of the same input are byte equal. Compared with the originals
    construct by construct: all 131 matrices and 8 biases of Anime4K are identical (and the 131 multiplied
    operands); the twelve constants of xBR are identical, both sample 21 texels, and the helper functions and the
    body, reduced mechanically to the original's notation, gave the same text (3472 characters) on commit e39767c,
    before the `* 1.0001` factor was removed (below); the character count was not recorded again for 0c2b56b, whose
    re-review approved the change.
  - xBR after the factor was removed (commit 0c2b56b): the 3840-wide periodic check failed on the old shader (a difference of 176 of 255, the first break at output column
    4961) and passes now (0). A second check with a diagonal staircase edge tells xBR from point doubling: 2160 bytes
    differ from Nearest and 720 pixels are neither of the two flat colours; for comparison the same check printed
    34557 bytes and 5046 pixels for Anime4K. The bench timing lines now name the right filter (0.087 ms Anime4K and
    0.092 ms xBR on the bench).
  - NVIDIA Image Scaling at 3x: the picture has the planned size, 29859 bytes differ from Bilinear and the centre
    has the pattern's own colour; quality not judged.
  - Graphics-card time per present on the output stage, 640x360 pattern to 1280x720, the lowest and highest of
    four self-test runs (ms): Bilinear 0.03 to 0.11, Nearest 0.02 to 0.08, Integer 0.01 to 0.16, Sharp Bilinear
    0.03 to 0.09, Lanczos 0.07 to 0.40, Bilinear + CAS 0.09 to 0.30, AMD FSR 1 0.12 to 0.39, NVIDIA Image
    Scaling 0.07 to 0.32, SGSR 0.11 to 0.28, Anime4K 0.17 to 0.90, xBR 0.21 to 0.66. The limit of the check is
    8 ms. The figures vary a lot between runs on this PC (other programs use the graphics card), and they are
    not the cost at a 1080p capture.
- UI check, the Scaling section (about 11 s of the check): the submenu's entries, order and unique access keys
  (B, N, I, S, L, C, F, V, G, A, X, H, T); one tick; the messages "Scaling: <name>"; Sharpness... enabled for
  exactly the four filters, with its status tips; both dialogs' controls, labels, accessible names, ranges, tab
  order and default buttons; a custom factor of 300 % cuts the edges off and 50 % leaves black around; the
  settings survive a save and a load, and a window started with saved scaling settings ticks them; Integer
  shrunk shows Lanczos in the Filter figure while the menu keeps Integer; the fallback notice is recorded once;
  a filter made to fail (a check hook, on Sharp Bilinear) records one box that names it, Bilinear is in use, the
  setting is kept and the box does not come back; no "Capture signal lost" while a notice is recorded; the
  Filter figure is the last part of the status bar's accessible name; the program sent no announcement.
- Unit tests (258 in all, 0 failures): the planning function (fit and custom targets, cut-off edges and the visible
  part, whole multiples for Integer and Sharp Bilinear, the fallback for every filter, pass sizes, the Lanczos kernel
  width), the sharpness mapping, the settings keys (round trip, defaults, bad values) and the status texts.

## The program's own frame generator: what the bench measured
From the self-test of the build of Task 9's commit (2026-11-16, 1920x1080 on a device of its own, `RESULT: PASS`, 614 checks
passed, 0 failed, 109.0 s; the complete report is kept as `.superpowers\sdd\task-9-selftest-report.txt`, in an ignored
folder, with every line below in full). All the pictures are synthetic (the test pattern's bar, a pan, boxes, grain); no
person has judged how the generator's pictures look, and it was never run on the capture card. The earlier runs of the
plan's tasks measured the same things within the ranges named in the paragraphs (Task 4's report and its fix rounds).
- The fixed setting (`GeneratorSetting`'s values; the bench's `generator bench, the fixed setting` line prints them all):
  blocks of 8 by 8 pixels, 4 levels, a full search of 8 pixels each way at the smallest level (motion up to 71 pixels per
  pair at the frame's size), two fields per pair (A to B and B to A), a match's cost its mean-removed sum plus 4 per pixel
  away from the predicted vector, a block matching badly above a mean-removed sum of 1280 or above 64 (1.25 times the
  pair's noise cost when that is more) and above 0.50 of its own variation, a scene cut when more than 7 tenths of the
  smallest level's blocks match badly in both fields, two samples agreeing within 24 levels (and "agreeing well" within 8,
  or 8 times the pair's noise cost per pixel when that is more, at most 24). Only the controller changes these values
  (plan decision 13). The shaders compiled ahead in 6953 ms in this run.
- Motion found (judged): the bar (24 pixels right per pair) 343 of 343 blocks inside it have (24, 0); the pan (24, 12)
  26656 of 26656 blocks away from the edges; a still box on the pan, 476 of 476 blocks (0, 0) and 25939 of 25939 blocks around
  it (24, 12); a 16 by 16 and a 24 by 24 object, 4 of 4 blocks wholly inside each have (24, 0); the sub-pixel pan (12.5, 6.5)
  26656 of 26656 blocks within 1 pixel; a 1600x900 frame whose last block row is 4 pixels high, the last row's 184 blocks
  away from the sides (24, 0) and (-24, 0) in both fields; a noisy flat patch (levels 100 to 104), 240 of 256 blocks inside it
  have the pan's vector after the smoothing (99 as matched).
- Pictures made (judged): the bar at t = 1/3, 1/2 and 3/4 has its edges at 611.00 and 675.00, 615.00 and 679.00, 621.00 and
  685.00, exactly where they belong, with 0 mixed pixels; the pan at the three t differs from the background moved by (8, 4),
  (12, 6) and (18, 9) by a mean of 0.000 (largest 0 of 255); the still box and the background around it by 0.000; the 16 by
  16 object at t = 0.5 has its edges at 612.08 and 627.88 for 612 and 628, the 24 by 24 one at 616.11 and 639.88 for 616 and
  640; the bar at t = 0.5 is at 615.00 to 679.00 with the program's generator and with AMD's (errors +0.00 and +0.00 pixels
  both); the sub-pixel pan at t = 0.5 differs from the canvas moved by (6.25, 3.25) by a mean of 0.356 (largest 3.1); a fade
  (B 8 levels brighter, nothing moving) gives A plus 2.67, 4.00 and 6.00 levels to within a mean of 0.333 and a largest of
  0.3 of 255; scene cuts (a cut, flat to textured, textured to flat) are detected (510 of 510 blocks bad in both fields for
  the cut) and give A as it is at every t (0 pixels different); grain and dark grain are not scene cuts (0 of 510 blocks bad)
  and every block keeps (0, 0).
- Occlusions (judged by bounds, the figures printed): a box that moves over a still background (brightened in B), on the grid
  and at (+4, +4), (+3, +5), (+1, +7), (+7, +1) off it, and the same boxes over a moving background (whole and sub-pixel
  motion (-16.5, 8.5)), at t = 1/3, 1/2 and 3/4. Clean pictures: inside the box a mean of 0.25 to 0.32 of 255 (the largest
  single pixel up to 72, at its edge), the strips it leaves and covers 0.000 to 0.372 in the mean at t = 1/2 and 1.431 at most
  (the covered strip at t = 3/4 off the grid at (+4, +4), its largest pixel 14); the object over a moving background 0.25 inside and 0.000 to 1.31 in the strips.
  With grain the grain's own difference is in the mean (about 0.9 to 1.2 inside the box and 2.2 to 2.6 in the strips), with single
  pixels up to 108 (inside the box) and 100 (a strip, off the grid at (+1, +7)). Also judged: parallax with a flip check (two
  consecutive pairs' band and strip means within 0.100 of each other), a 320 by 240 box over the moving background, and the
  letterboxed grain scene (the same figures as without the bars).
- Timing at 1080p on the RX 7900 XTX (judged on the minimum of 7 back-to-back runs; the median and the maximum are
  printed). This run: both motion fields 1.643 ms (median 1.675, max 2.566; limit 3), with the background moving (-16.5, 8.5)
  2.105 ms (median 2.577, max 3.980); both fields and one frame 3.901 ms (median 8.610, max 14.520; limit 4, so close to
  its limit in this run; the cause was not looked for); one more frame from existing fields 0.633 ms (median 0.694; limit
  1); the generator's own timing 0.470 ms at its first use, 7 of 7 times back (limit 8). The runs of Task 4's fix rounds gave
  both fields 1.5 to 2.2 ms, fields plus one frame 1.9 to 2.9 ms and one more frame 0.45 to 0.58 ms; on the output stage at
  1280x720 1.2 to 2.1 ms per made frame (limit 8; this run 1.187, 2.130 and 1.534 ms in its three Adaptive scenarios).
- Repeat detection (1920x1080, 32400 blocks, the threshold 2 levels of 255): the same picture, 0 (a repeat); one 4 by 4 patch
  brighter by 100, the largest block a mean of 25.00 levels, 1 changed block (a new frame); a cursor of 2 by 2 pixels
  brighter by 40, 2.50 levels, 1 changed block (a new frame); one level of noise on every pixel, 0.81 levels, 0 changed
  blocks (a repeat). At 1366x768 (171 by 96 blocks, the last column 6 pixels wide): identical pictures are a repeat, a 2 by
  2 patch brighter by 40 at x 1362 a new frame. One comparison with its read-back 0.167 ms (median 0.188, max 0.225 of 7).
  On the output stage, 1.5 s of the moving 30 fps pattern: 44 pictures compared, 0 repeats, 44 new frames; `acquire()` 0.112
  ms median (max 0.197) with the comparison on, 0.002 ms off.
- Adaptive on the output stage (a 1280x720 test pattern at 60 fps carrying a slower game; the check's window on the 60 Hz
  primary): Adaptive was active 4600 ms after it was asked for. A 20 fps game: real 20.0 fps, shown 60.0 fps, D 71.4 ms
  (mean 73.3), generator 1.187 ms, 180 presents all made, 0 hitches, the mean interval on the screen 16.66 ms (one refresh
  16.67 ms), 0 missed of 181. A 30 fps game: real 30.0, shown 60.0, D 58.3 ms (mean 70.8), generator 2.130 ms, 136 of 150
  presents made (14 real), 0 missed of 151. Uneven repeats (2, 3, 2, 3), a 24 fps game: real 24.0, shown 59.0, D 71.1 ms
  (mean 71.7), generator 1.534 ms, 1 missed refresh in 146 intervals (printed, not judged), `acquire()` at most 0.177 ms. In
  all three the bar's position in the presents is within 1 pixel of its real frames' positions mixed by t (judged), and the
  thread woke at most 4 ms late for each refresh (judged; the largest difference from whole refreshes was 0.26, 0.07 and
  0.08 ms). The figures above (D 71.4, 58.3 and 71.1 ms) are of the old rule, D from the longest wait; under the owner's rule of
  2026-11-16 (D from the wait 9 in 10 new frames arrive within; Task 10's full build, `.superpowers\sdd\task-10-report.md`)
  the same scenarios gave: 20 fps D 56.7 ms (mean 59.4), 30 fps D 41.5 ms (mean 44.2), uneven repeats D 58.5 ms (mean 60.7),
  0 hitches in each, all their lines passed. A hitch of 50 ms in a 20 fps game: 3 frame times with a hitch (all showing the
  real frame), 2 held presents, 0 moments back; the hitch's wait 106.2 ms against a regular wait of 51.3 ms, D 55.8 ms before it
  and up to 61.6 ms after it (limit 70.3 ms); a second run: wait 103.7 ms, regular 53.1 ms, D 61.5 ms before and up to 61.6
  ms after (limit 72.1 ms). (The old rule: the wait 100.8 ms, D 58.4 ms before it and up to 104.8 ms after it.) Adaptive with AMD FSR 1 drawing larger:
  106 presents (93 made), 4 screenshots, 0 textures made by the scaling chain in the 2 seconds.
- Flow Scale and Performance Mode (plan 20; the bench's `CheckQualitySettings` section, about 266 ms; Task 2's three self-test runs,
  least ms of graphics-card time per made frame that computes its pair's fields, the 1080p test scenes on the owner's RX 7900 XTX, the
  best and worst of the runs): the moving bar at 100 % 1.71 to 1.73, at 100 % with Performance Mode 1.62 to 1.63, at 50 % 1.44 to 1.46, at 50 %
  with Performance Mode 1.44, at 25 % 1.33 to 1.35, at 25 % with Performance Mode 1.32 to 1.36; the pan at 100 % 1.72, at 100 % with
  Performance Mode 1.71 to 1.76, at 50 % 1.53 to 1.57, at 50 % with Performance Mode 1.52 to 1.54, at 25 % 1.48 to 1.51, at 25 % with
  Performance Mode 1.45 to 1.49. The bar is placed exactly (615.00 and 679.00 for 615 and 679) at every one of the six settings, within
  the limit of its flow scale (1 pixel at 100 %, 2 at 50 %, 4 at 25 %); the pan's difference is a mean of 0.000 (largest 0) at all six
  (printed; judged at 100 % without Performance Mode by the older lines); a change of the setting makes the next frame compute its
  pair's fields anew (the change-rule line). Each of the five other settings is judged below 100 % without Performance Mode in both
  scenes, except 100 % with Performance Mode on the pan: by the owner's decision of 2026-11-26 Performance Mode at 100 % is judged
  faster on the moving bar only, and on the pan its time is printed, not judged (on a uniform pan there are almost no edge blocks, so
  the half-pixel skip never runs and the dropped small-level passes save only microseconds; the line failed by 0.03 to 0.04 ms in 2 of
  4 runs before it was changed). The gain is small at 1080p on this card (at most about 0.4 ms of 1.7); a weaker card gains more.
- Not measured, and not run: the generator at 4K; any of this by eye. (Adaptive on the 42 Hz panel was run live by the
  controller at the end of the final fix pass: see "Live runs of plan 8", `live-adaptive-60-d2.txt`.)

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
- ReShade effects (plan 24), as seen by the implementers, not yet in a live run or by the owner. The spec's four: (1) no depth buffer:
  effects that use depth (`DisplayDepth`, depth of field, ambient occlusion) show nothing useful (`DEPTH` is a 1x1 texture of 0); (2)
  mouse and key uniforms are 0, so effects that follow the mouse do not move, and pingpong ignores its step's second value; (3)
  the effects run at the source's size (the console's resolution), before scaling, so an effect meant for the screen's size sees
  the smaller picture; (4) effects written for a newer ReShade than 6.8.0 may not compile. This plan's: (5) a recompile (a new effect, folder or definitions, or a new source size) runs on
  the filter's worker thread, not on libobs's graphics thread (the controller's decision after the plan was written), so the picture
  does not hold for it: the previous effect keeps drawing and the Status reads `Compiling...`; only the creation of the Direct3D objects
  from the compiled effect and the swap are on the graphics thread, and the picture passes through while a recompile for a new source
  size runs (the engine check prints the owner's effects' compile times); (6) Defaults in the filter window resets the folder to the last
  folder and the effect to `None`, as OBS's Defaults resets every setting of a filter; (7) a vector's components with `slider` or
  `drag` and both limits are sliders, not number fields (decision 4); (8) the Effect list's `None` and the singular `1 pass` are this
  plan's texts (decisions 5 and 9); (9) a `source=` texture of a format other than RGBA8, R8 or RG8 is not loaded (the effect does not
  compile); (10) ReShade presets (`ReShadePreset.ini`), add-ons, and effects after scaling or after frame generation are not built
  (the spec's "Not in this plan"). Found while building: (11) 1D and 3D textures are refused with an error, so a LUT effect with a 3D
  texture does not compile; (12) images load through `QImageReader`: PNG works, JPEG and other formats need Qt's imageformats plugins
  next to the program (not tried), DDS is not supported; (13) a libobs crash in `obs_source_video_tick` (a null filters array, a libobs
  race between a filter's add or remove and its show and activate loops) was seen once in a `ui` run and not again; (14) after Browse
  picks a folder the focus returns to the folder row through OBS's own refresh (a check does it with its own signal; the real folder
  dialog was not run), and whether a screen reader reads every change of the Status (`Compiling...` and the result change the focused
  label's name in place) was not tested with a real screen reader. From the final review: (15) a definition of a standard macro
  such as BUFFER_WIDTH is ignored; (16) a filter that has never been drawn (added or loaded while F7 is off, or unticked since it
  was made) knows no size yet, so it compiles nothing and its Status stays `No effect chosen` until it is first drawn; once drawn,
  a change made while it is not drawn compiles at the last size and sets the Status (a change of the Technique alone shows when it
  is next drawn); (17) the Effect list is found by scanning the shaders folder on the window's thread at
  each panel build, and the graphics thread checks that the effect file exists at each new request: fine on a local disk, a slow or
  network folder would stall the panel or the picture; (18) a long compile holds up the filter's removal and the program's exit by up
  to one compile (the worker ends the step it is in before it stops); (19) a failed creation of the Direct3D objects passes the
  picture through, as a failed compile does (the Status reads `Could not compile:` and the panel shows the new effect with no
  setting rows); (20) the crash guard keeps its marker after a step on a ReShade filter while the filter compiles or makes its
  runtime, for at most 5 s after the step (the window does not wait; the log tells when the 5 s ran out); a compile started by a
  source's new size, with no step, is not guarded, and neither is a filter's first compile when its source had no picture at the
  step (a capture with no signal yet); the marker names only the filter whose step came last, so while two ReShade filters compile
  at once a crash of the earlier one holds back the later one first, and that innocent filter needs Try Again once.
- Preferred GPU (plan 23), as seen by the implementers, not yet in a live run or by the owner. The spec's three: (1) with the display
  connected to the other adapter, Windows copies each presented frame across adapters (some delay), and Driver frame generation (AFMF)
  and the driver's own fullscreen belong to the display's adapter. (2) Game capture of a game drawing on the other adapter uses OBS's
  slower shared-memory capture. (3) AMD's frame rate conversion needs an AMD adapter (both are AMD on the owner's PC). This plan's:
  (4) on the integrated AMD Radeon(TM) Graphics the program's own generator takes about 68 ms per made frame at 1080p (min 67.9 ms of 14
  in the self-test's run on it; 1.7 ms on the RX 7900 XTX), so Adaptive, x3 and x4 cannot keep up on that card at 1080p; capture,
  scaling and presenting work (the self-test's run: 90 of 90 frames presented, 0 dropped). Owner step 63 asks about it. (5) Entries from
  10 on have no access key (`10 <name>`; no PC of the owner's has more than two). (6) The failed start's log is kept as
  `yavcu.previous.log` (the run's own log replaces the previous run's). (7) Separate adapters for capture and for scaling and
  generation (frames copied between adapters) and a change without a restart are not built. (8) The restart's Yes path (save, close,
  start the program again after the instance lock is released) was run by no check, by rule (a check never restarts or closes anything
  but its own window); owner step 63 is its first real run. (9) The menu entry is `&Preferred GPU` (key P), not the spec's `Preferred
  &GPU`, because G belongs to Frame Generation (decision 2); if the owner wants G, Frame Generation's key moves in a later change.
  (10) The advanced status bar has no GPU field, so the renderer field carries it (tooltip `GPU: <name>`, accessible description
  `Renderer, on the GPU <name>`). (11) The game capture plugin keeps its compatibility list until the process exits: obs-studio's
  `compat_json_free()` (`compat-helpers.c`) only `json_decref`s the static `compat_entries` without clearing it, and libobs never
  unloads a module's library (`obs-module.c:873`), so freeing it at unload would let a later libobs start in the same process read freed
  memory. `plugin_main.c`'s `obs_module_unload` no longer calls it (at most one small allocation kept until exit); no longer a latent
  use-after-free. (12) A second libobs start in one process (the retry after a
  failed start, the engine and self-test checks) needs `libobs-winrt.dll` unloaded between the starts: plan 21's window capture kept it
  loaded, and C++/WinRT's cached factory from the first graphics thread's apartment crashed the second; `ReleaseWindowCapture()` now
  drops the reference after `obs_shutdown`. Third-party plugins are never unloaded by libobs, so their statics persist; in the program
  the second start happens only after a start that failed at its graphics, before any plugin loaded. (13) The engine entry's
  `audio_monitor_init_wasapi: Failed to initialize: 8889000A` line fails every run on this PC; it is not from this branch.
- Flow Scale and Performance Mode (plan 20), as seen by the implementers, not yet in a live run or by eye. (1) There is no 75 %: the
  pyramid halves, so only 100, 50 and 25 % fit without a resample (a finer scale would need one). (2) There are no settings for AMD's
  x2 engine (Always x2 and Driver keep the values and do not use them). (3) Performance Mode's half-pixel skip only touches blocks that
  straddle two motions (the pixels' layer choice in `cs_layers` tries only the plain offset), and the noise measurement keeps its
  half-pixel offsets, so the pair's noise cost, and with it which blocks match badly, is the same as without it. (4) At 50 % and 25 % a
  moving object's edge is placed from blocks of motion measured at 16 or 32 pixels of the frame before the frame-size check, so its
  place can be off by a few pixels (the bench's limits: 2 pixels at 50 % and 4 at 25 %); a thing smaller than 16 or 32 pixels that
  moves differently from its surroundings is easily missed (the status tip says so). (5) Performance Mode at 100 % is judged faster on
  the moving bar only (the owner's decision of 2026-11-26): on the pan its time is printed, not judged, because on a uniform pan there
  are almost no edge blocks, so the half-pixel skip never runs and the dropped small-level passes save only microseconds. (6) In
  Performance Mode the level-3 scene-cut counts come from a field smoothed once instead of twice, a slight change to the cut judgement
  (the bench's cut, textured and grain scenes still pass). (7) A change of either setting makes the next made frame compute its
  pair's fields anew and forgets the cached pair, so the first frame after it costs what a first frame costs.
- Fullscreen and Driver (plan 18). The fullscreen probe (`docs/notes/fullscreen-probe-results.md`, 2026-11-21, one run on display 1
  and two on display 2) found no setup that presents straight to the screen on this PC: today's fullscreen (a child window), a
  top-level borderless window, both activated, and with `DXGI_SCALING_NONE` are all composed (the same median Present to screen as a
  window, 2 refreshes on display 1; composition mode 0), or not measurable. Exclusive fullscreen fails with the program's swap chain
  (`SetFullscreenState` 0x887a0001, also on a top-level window; it succeeds without the frame-latency object, which the program
  needs), and without the object it was no faster than the window (display 2: 2 refreshes of 42 Hz) or was lost during the
  measurement (display 1). Display 2 (1680x1260 at 42 Hz) is unsteady in fullscreen: the full-display swap chains got 24 to 35
  presents in 3 s (a 640x400 window on it gets 180) and the activated lines changed between runs. The cause is not known, so
  the fullscreen delay saving (about one refresh) is not available and Driver may not engage AFMF on these displays (Windows composes the picture, and AFMF
  works in borderless or exclusive fullscreen only); the program cannot see AFMF's frames, so neither the checks nor the status bar
  can say whether the driver adds any. Driver in a window is Off. The preview window's Driver follows the same rule but has no
  check line of its own. The Driver notice is shown once (`[framegen] driver_notice_shown`).
- Window and display capture (plan 21), as seen by the implementers, not yet in a live run. (1) Exclusive fullscreen games are not
  captured by Windows Graphics Capture (black or nothing); that is what plan 22's game capture is for. Protected windows (DRM video,
  a UAC prompt) show black. (2) A window with the `WS_EX_NOACTIVATE` style gave no frames in the ui check's test (the source size
  stayed 0x0; the same window without the style, shown with `SW_SHOWNOACTIVATE`, delivered at once), so programs that use the style
  (some overlays and launchers) may show nothing; the cause is not known (`winrt_capture_init_window` is given the window as it is);
  owner step 61 asks about it. (3) Windows 10 draws a yellow border around a captured window or display and it cannot be turned off
  (`IsBorderRequired` needs Windows 11; OBS has the same border). (4) A window or display that Windows refuses (an elevated window, for
  example) is tried again with a back-off that doubles up to 16 s, so it is found up to 16 s after it becomes capturable; one warning
  per target is logged. (5) A window or display capture hands on only the frames that changed, with a keep-alive of 400 ms, so a
  still window shows about 2.5 frames a second in the status bar and a repeat-free source cannot be told from a stalled one by the
  rate alone; the compare reads a bit-exact copy of the canvas, and a frame dropped as unchanged that was the reference of a newer
  equal frame is bounded by the keep-alive. (6) The Device access key on the card page moved from D to E (the Display choice
  needs D); the dialog's first control (the device list, the window list, the display list) has the focus, not the radio button.
  (7) If a saved window or display capture is started where Windows Graphics Capture is missing, the dialog falls back to the card
  but the start still asks for the window source (no picture; the "No picture from ..." text shows); not handled. (8) The window's
  sound is the program's sound: on the same output device it is heard twice (the notice says so once). Its timing against the picture
  is not measured (the card's sound sync figures, Known limits, do not apply). (9) Capturing the display that shows YAVCU itself
  makes a recursive picture (the program's window shows itself, smaller each time), as in OBS; choose the other display or a window.
- Game capture (plan 22), as seen by the implementers, not yet in a live run. (1) OBS Studio and this program cannot game-capture
  the same game at the same moment (the hook's shared objects are per process; not tried live). (2) A future OBS Studio whose installed hook has a newer major version than the
  one this build's `game-capture.c` knows is refused (the log says why; the dialog's hook line still says "installed"); rebuilding
  the program from a newer OBS would be needed. (3) Without OBS Studio installed, Vulkan games are not captured (OBS Studio
  registers the Vulkan layer, and this program never writes the registry) and the build's own unsigned hook may be blocked by
  anti-cheat in online games. (4) Nothing is written under `C:\ProgramData` or the registry by the program or its checks (the engine
  check proves it for the hook folder and the Vulkan layer keys). (5) Hooking takes about 2 s for a game whose window already exists
  and about 8 s for one started after the capture (OBS's own timings: a window search every 2 s, a 3 s wait for a new process, the
  anti-cheat helper's retry); until then the picture page says it is waiting. (6) Before the first hook in Any mode the capture field
  reads `Game capture`. (7) A short gap in the frames after the hook reports in: the game's sound source is attached then (the tap
  and the filters are detached and attached once). (8) With sound off the game's source itself is the audio carrier and the monitor is
  switched on for a source that never has sound; harmless in the runs. (9) The check's `ui` section cannot capture "any fullscreen game"
  (it could hook a real program). The Game page's keys (access keys, Tab, Shift+Tab and the arrow keys between the modes) are walked
  by the check with key events sent to Qt's focus widget while the dialog is Qt's active window; a real Windows activation of the
  dialog is not part of it. (10) The access key of `A specific w&indow:` is I because W is the Window choice's. (11) Store (UWP,
  sandboxed) games likely cannot load this build's own hook: OBS grants them access to the hook files only in the
  `game-capture-file-init.c` this build replaces. With OBS Studio installed its installed hook is used; whether that works for a
  UWP game depends on OBS's own install having set the access.
- Direct3D 10 (plan 19), as seen by the implementers, not yet on the live card. (1) Adaptive paces a little worse than on Direct3D 12:
  in the self-test's scenario "Adaptive, a 30 fps game in the 60 fps pattern: one frame is shown per monitor refresh" Direct3D 10 had 6,
  2 and 1 intervals of two refreshes or more over three runs (53.9, 59.0 and 60.0 fps shown; the line failed once and passed twice),
  Direct3D 12 had 0 and Direct3D 11 had 1 in its one Adaptive run of that session; the per-present hand-over (Flush, two keyed-mutex
  acquires, one copy) is the likely cost, and the machine was loaded then (a python process and WSL's vmmem), so part of it may be the
  load; to be watched in the live runs of plan 19. (2) Each present copies the finished picture once (the Direct3D 11 texture into the
  swap chain's buffer on the Direct3D 10.1 device), so the delay and the graphics card's time rise slightly against Direct3D 11. (3) A
  keyed-mutex wait that runs out skips one frame: when the Direct3D 10 side cannot take key 1 within 1000 ms, `present()` returns
  `S_FALSE` (nothing presented; the presenter then sets its present count to 0, so the stage records no second entry) and the
  Direct3D 11 side takes key 1 next (`key11_`) instead of key 0, so the next frame goes through; never seen in the runs. A failed keyed-mutex
  call (an error, or an abandoned mutex) is returned as a failure and the stage rebuilds the output at once (a new shared texture); a
  shared texture that could not be made (at the first build or a resize) leaves the device unbuilt in the same way, so no frame is drawn
  into it. (4) Driver does not work on Direct3D 10 (no driver
  presents; the field and the entry's status tip say so). The preview window's Driver rule on Direct3D 10 has no check line of its own,
  and no check switches the renderer from Direct3D 10 directly to Direct3D 12 (the `ui` Renderer section goes through Direct3D 11).
  `selftest-d3d10` took 201.6 s of its 240 s limit under load (the machine was loaded then); there is little room left.
- Direct3D 12 (plan 16), lines that depend on the machine's load, none fixed and no check changed. In both self-test entries,
  `selftest` and `selftest-d3d12`: the x3 and x4 lines "...: the rate shown is N fps (within 1)" and "at least 30 frames are presented
  in the 1.5 seconds after a rebuild". Seen to fail once, each passing on a rerun: in `selftest-d3d12`, "x3, a 15 fps game in the 60
  fps pattern: the rate shown is 45 fps (within 1)" (43.8 fps with 149 presents instead of 150: one missed vertical blank in the last
  second the reading covers; the Direct3D 11 run shows such misses as often) and the rebuild line (21 frames once, while the machine
  was loaded; the final review measured about 2 frames of extra rebuild cost on Direct3D 12, against the line's slack of 0.5 s, so that
  failure was the load; since the fifth bug sweep the line is "the output is built again within 3 s of a rebuild, and at least 25
  frames are presented in the second after it", counted from the build itself); in `selftest`, the generator-shaders-ready line
  (already known; it failed in two of three runs on one day, also on the commit before the plan's fallback task; since the fifth bug
  sweep the self-test warms the generator's kernels before it, as the program does at its start); in `ui`, "the frame tap skipped no frame during the check" (already known; it failed in about 8 runs of Task 6
  and also on the unmodified branch head, so it is the machine's load). The `ui` check cannot see `renderer=d3d12` in its
  `yavcu.ini`, because a check's window never saves in test-pattern mode; the section checks the setting in the window and in a
  restored window (`CheckRendererRestored`) instead, and the file round trip is covered by the unit tests and the first-run check's
  run 2. The `ui` entry takes about 233 s since this plan (about 209 s before; the Renderer section added about 22 s), so the final
  fix pass raised its ctest limit from 300 s to 360 s and the ui mode's duration in `scripts\run-check.ps1` from 180 s to 240 s (its
  limit is that plus 120 s, 360 s). The self-test's closing line still says "the time limits are 180 s" while the ctest limit is
  240 s (older text, not changed). The Direct3D 12 way 2 of opening the capture's frames (`OpenSharedHandle` on the Direct3D 12
  device and a wrapped resource, acquired and released around each copy) is built but never run by a check on this card, where way 1
  works: no check makes way 1 fail, so way 2 is untested.
- Direct3D 12 after a graphics driver reset (TDR, plan 16; the owner chose on 2026-11-21 to document it): the output's recovery can
  meet the capture's old ring before libobs makes a new one. That counts as "the capture's frames could not be opened on Direct3D
  12", so the output stays on Direct3D 11 for the rest of the run, and the box "Direct3D 12 not used" (if it is the run's first
  fallback) blames the capture's frames. Choosing Direct3D 12 again in Video > Renderer, or a restart, brings Direct3D 12 back. Plan
  decision 2 remembers any frames failure; narrowing it is left for a later plan. A live run with a forced reset is asked for in
  "Live runs of plan 16".
- Settings protections: a `settings.json` that exists, with no `yavcu.ini`, but cannot be read: the
  log says so, nothing is saved in that session and a message says to fix or delete it. A
  `yavcu.ini` that loads with unusable lines: a copy is kept as `yavcu.ini.bad` before the first
  save (the log says so).
- Preferred display: Display 2 is the first screen in Qt's screen order that is not the primary one;
  with three or more monitors which one that is was not checked. A window saved maximized and moved
  by the preference was not checked (owner's step 21).
- Frame generation: runs on the Direct3D 11 device, or on the Direct3D 11 device that sits on the Direct3D 12 one (plan 16: AMD's x2 passed the probe there); AMD only (no AMF runtime: a status message and mode off for the
  session); the in-between frame uses `FRC_x2_PRESENT`, profile high. The audio delay moves in steps
  of 3 ms. Behaviour with late frame tap copies (possibly graphics-card load from other programs, not confirmed) was seen
  once, by accident, on the evening of 2026-11-15 (next bullet but one); it was not measured on purpose; frame quality on real video is not judged by a check.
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
    (target: at most 33). All of these runs are from the morning of 2026-11-15, with the frame tap's copies
    not late; the figures of the evening are in the next bullet. The two console-on runs before the display rule (`mister-always-1`,
    `mister-auto-1`): 60.5 and 63.2 ms, FAIL: the compositor held one frame more (see the display
    rule above; the state came back in the self-test on 2026-11-15 and the rule could not mend it). `mister-always-1` also failed "the
    presented picture is not blank": its saved picture is black, probably the game between two
    screens (not confirmed). Not measured: another monitor or capture card, Always on a monitor
    below twice the capture rate (the 12 ms rule will leave out most in-between frames there), GPU
    load from other programs beyond the self-tests (the evening of 2026-11-15 may have had it, by accident: next bullet but
    one; not confirmed). Where the source is faster than half the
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
- Frame generation with late frame tap copies (2026-11-15, evening; section "Live runs of plan 7" has the runs; the
  cause is not established, see "What the runs show", (c), there; graphics-card load from other programs is a guess).
  With the frame tap's copies late (22 to 39 per run, 0 in the morning) plan 6's catch-up works badly: about a third to
  nearly a half of the waits
  before the in-between frame (32 to 46 % in the seven runs with generation) blocked 1 ms or more, the left-out
  frames had waited a median of 8 to 12 ms (lag 10 to 14 ms), and the frames are left out about 1.03 s apart: the 4
  ms rule fires each time its one-second lock ends, the lag comes back within the second, and the self-check says
  "held" (0 or 1 "did not hold"), so the limit is not raised. In that state one in-between frame is left out about
  every second with no lasting gain, the self-check does not catch it, and the delay is 52 to 63 ms instead of about
  46 (62.89 ms in the one run that also had the compositor's extra refresh). This is the weakness the first plan-6
  review predicted ("on a heavier setup the rule could fire once a second with no gain"). Plan 8 changed the rule (see
  "Catching up": it judges a skip over a longer stretch and backs off when skips repeat): in the unit test of the measured
  pattern the self-check now catches the once-a-second behaviour (3 frames left out in 10 s instead of 10). Under real load
  the controller measured it on 2026-11-16 (x2 with two self-tests beside it: 54.83 ms, 92 frames left out in 2 minutes, "Live
  runs of plan 8"); how it looks or sounds was not measured.
- The automatic audio delay while generating is one monitor refresh plus 3 ms (20 ms at 60 Hz;
  `AutomaticAudioDelayMs`): the difference measured in plan 6 between the means with and without
  generation (console off 46.3 - 26.2 = 20.1 ms, console on 46.0 - 26.5 = 19.5 ms). The
  picture's own delay moves by one refresh with the phase between the capture and the monitor, with
  and without generation, and the sound does not follow that. Measured at 60 Hz only; for other monitors the one refresh
  follows from how the pair is presented and the 3 ms is the remainder measured at 60 Hz. Judged
  good by ear by the owner on 2026-11-15 (step 33, 60 Hz monitor); that judgement was not repeated in the
  evening's state (late frame tap copies), when generation measured 52 to 63 ms against 26.8 to 27.0 ms without (previous
  bullet). The converter keeps its history across a capture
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
- The `engine` line "no upstream gap is estimated for the 30 fps test pattern in the phases without a canvas or source change"
  failed in 2 of about 5 runs early in plan 14 (the one run kept: 3 gaps in the first steady phase and 1 in the sound block) and
  passed on rerun; 117 saved engine logs from before the branch show 0 gaps. Measured in the final fix pass with the machine as usual (the
  WSL VM `vmmem` holding about 5 GB and the most CPU time, then `System`, `MsMpEng` and `RadeonSoftware`): 5 back-to-back runs as
  the branch is, and 5 with `obs-vst3` removed from `UsedObsPlugins()` (not committed), all had 0 gaps in all phases (35.4 to
  35.6 s each; the second set also failed the "vst3_filter is registered" line, as it must without the plugin), and so did the full build's run. The failures did not reproduce and nothing ties them to `obs-vst3` (it
  starts no scanner here, there being no VST 3 folder); treat the line as load-dependent, like the generator timing lines
  below, and rerun the entry once when it fails.
- The delay figure excludes the capture card's own delay and the engine's tick wait; it is a mean.
- Shared machine-wide folder: libobs's Direct3D 11 renderer reads, writes and may delete entries in
  `C:\ProgramData\obs-studio\shader-cache`, which the installed OBS Studio also uses (entries keyed
  by shader text, additive; cannot be redirected without changing `obs-studio`). The final runs
  left it unchanged (161 files, newest 2025-12-23 05:11:38). See `docs/notes/obs-build.md`.
- Plugins not loaded (plan 1, with plan 14's changes): every core plugin except `win-dshow`, `win-wasapi`, `obs-filters`,
  `obs-vst`, `obs-vst3` and `nv-filters` (the safe list; `obs-vst3` was added in plan 14), in particular `win-capture` (it
  rewrites `C:\ProgramData\obs-studio-hook`) and `rtmp-services` (it contacts obsproject.com). Plan 1 loaded no third-party
  plugin; since plan 14 they load from the two folders named under "What exists" (see the plan 14 paragraph at the top). The hook
  folder was restored on 2026-11-14 and is hash-identical to the installed OBS's.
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
- Scaling (plan 7). Not in this piece: LS1 (proprietary), "resize before scaling", other sizes and modes of
  Anime4K and other levels of xBR, settings per filter other than Sharpness, resampling in linear light, HDR, a
  loader for RetroArch or mpv shader presets. Limits of what is built:
  - NVIDIA Image Scaling is documented by NVIDIA for 1x to 2x. Above 2x it is used anyway (its setup sets every
    value and only reports the range, and its tiles only get smaller); the picture has the right size and differs
    from Bilinear at 3x, its quality there was not judged.
  - At cut-off edges (Custom above the window) NVIDIA Image Scaling starts from whole source pixels, so its picture
    can sit up to half a source pixel off the same part of the whole picture (12, 84 and 57 of 255 at 400, 350
    and 300 % in the self-test, printed, not judged).
  - SGSR's edge sharpness is a fixed line in its header (`#define EdgeSharpness 2.0`); it is replaced while the
    shader is compiled, so that Sharpness... can set it. The file in `third_party` is unchanged.
  - The Anime4K and xBR ports are checked by properties only (size, sharper edges than Bilinear, no wrong colours
    at the borders, the same picture twice; for xBR also a staircase edge that tells it from point doubling and a
    3840-wide periodic check) and by comparing them construct by construct with the originals (the
    weights, biases and constants are identical; the xBR port leaves out the original's `* 1.0001` on the
    sampling position, its one deliberate difference); the authors' own shaders cannot be run here, so the ports were
    never compared with their output, and a flipped vertical direction would not be caught by any check. Anime4K
    also runs between 1x and 1.2x, where its mpv version would not.
  - The cost of the two filters with a fixed "twice the source" result (Anime4K and xBR) grows with the capture's
    size, because their passes run on the whole source. It was measured only from a 640x360 source in the
    self-test (about 0.2 to 0.9 ms on the output stage). At a 1080p capture about nine times that is expected, and
    at a 4K capture xBR's pass alone is about 14 ms by extrapolation (the review of the xBR task: about 3.4 ms at
    1080p and about 14 ms at 4K), above the 8 ms the self-test allows. Both are estimates, not measurements.
  - The filters that only enlarge (Integer, AMD FSR 1, NVIDIA Image Scaling, SGSR, Anime4K, xBR) always fall back to
    Lanczos on this PC in "Fit the window", with a 1080p capture. The live check's window has a picture area of 1148x646,
    but that is not only the live check's window: both of the owner's screens, as the reports record them (Paperlike103
    731x585 available at scale 1.75, about 1280x1024 pixels; RTK UHD 960x720 at scale 1.75, about 1680x1260 pixels), are
    smaller than a 1920x1080 capture, so the picture of a 1080p capture is always shrunk, also in fullscreen and at Zoom
    200 %. They run with Scale Factor > Custom at 100 % or more (the picture is then cut off at the edges) or with a
    smaller capture resolution (for example 1280x720 in File > Capture Device). Of them only Anime4K and xBR were run
    live (2026-11-15) and both fell back to Lanczos in every live run; Integer, AMD FSR 1, NVIDIA Image Scaling and SGSR
    were not run live at all. So the design's live-check requirement "with frame generation and Anime4K: no frame dropped
    by the output and the delay lines of plan 6 still pass" was NOT met: the two live runs with Anime4K and xBR chosen
    ran Lanczos. Their cost at a 1080p capture is not measured (owner step 41 asks for it with Scale Factor Custom 200 %;
    only the visible part of the picture is computed, so that figure is for the part the window shows).
  - Since plan 8 a filter's shaders are compiled ahead on a worker thread (see "Scaling (plan 7)" above), so the first use
    of a filter no longer stalls the picture. In plan 7 the compile ran inside a present: while NVIDIA Image Scaling's
    shaders compiled for the first time, about 14 real frames (about 470 ms at 30 fps) were not presented; Anime4K, nine
    shaders, about 3 frames (about 100 ms). What is left: until a chosen filter is ready the picture is drawn with
    Bilinear, and NVIDIA Image Scaling needed about 520 ms to be in use in the first run after the change (Task 2, at
    1280x720 on the output stage; the later figures are in the self-test's per-filter lines). The filters work on the
    8-bit sRGB picture.
  - Bilinear + CAS and AMD FSR 1's sharpening pass (RCAS) treat a cut-off edge as the picture's edge: at a cut-off edge
    (Custom above the window) one row or column has slightly different sharpening. The self-test's cut-off check cannot see
    it, because on its test pattern every cut edge crosses content that does not change across it (it would pass with all
    margins 0).
  - Lanczos shrinking by more than 4 times aliases (the kernel stops widening at 4): for example a 1080p capture in a
    window under 480 pixels wide.
  - Anime4K at 100 % with a 4K capture would need about 860 MB of video memory (an estimate from the textures it makes,
    not a measurement).
  - A screenshot waits up to 2 seconds for a real frame and encodes and writes the files on the window's thread, so the
    window does not answer meanwhile; with no signal every press waits the 2 seconds. (Its read-back also waits for the
    graphics card and copies the whole picture on the output thread.)
  - A value typed into a dialog's field outside its range is put back to the old value without a message.
  - Running an older build (master before this plan) rewrites `yavcu.ini` without the new keys (`[video]` scaling keys,
    `[scaling]`, `[keys]`).
  - Accessible names (rule: the name contains the visible label). The Scale Factor dialog's Percentage field was
    brought into line in the final-review fix pass. Found and left as they are: the Sharpness dialog's field is named
    "Sharpness for <filter>, 0 to 100" while its label reads "Sharpness for <filter> (0 to 100, higher is sharper):" (the
    name holds the label's first words, not the whole text); the Settings dialog's fields are named "Key for <action>" and
    their labels read "<action>:", so those contain the label; the Change... buttons are named "Change the key for
    <action>" and read "Change...", so the name contains the word but not the three dots.
  - With frame generation the passes run twice per source frame (real and in-between). The generator is
    not affected by the filter (it sees the whole captured picture).
  - Not verified, each of these: NVIDIA Image Scaling above 2x (above); the ports of Anime4K and xBR against
    their authors' own output (above); how any filter looks (no person has judged how any filter looks; the checks are
    numeric); the cost of the filters that only enlarge at a 1080p capture (the live runs printed only Bilinear, Bilinear + CAS
    and the Lanczos that stood in for the others; the self-test times a 640x360 picture); other graphics cards (the checks ran on
    this PC's card only); the real message boxes of the two scaling notices (the checks only record the
    text, and the queued opening from a timer was not exercised by any check); a screen reader on the Scaling
    submenu, on the two dialogs and on the disabled Sharpness entry.
  - Decided by the owner on 2026-11-15: SGSR's sharpness is judged by "Differs more from Bilinear". The self-test's
    line "SGSR on a soft edge: the picture differs more from Bilinear at sharpness 100 than at 0" passes (mean
    difference 0.032 against 0.027 of 255); the steepest-step line for SGSR (17 against 18 of 255) is printed, not
    judged. The figures are small (about a thirtieth of a level of 255 over the whole picture, most of which is flat);
    whether the setting looks right needs sight (owner step 36).
- Adaptive frame generation (plan 8). Not in this piece: Fixed x3 and x4 (plan 9), quality or flow-scale settings, a choice
  of generator for x2, HDR. Limits of what is built:
  - What ran on the capture card: the controller's live runs (2026-11-16, Display 1, the 60 Hz primary, one 16-bit platform
    game; "Live runs of plan 8"). No person has judged how the generator's pictures look (the bench's checks are numeric, on a
    bar, a pan, boxes, grain, tiles and a pixel-art scene). Adaptive ran once on the owner's 42 Hz screen (the final runs). No pacing trace
    was taken with Adaptive (the live check keeps none: 0 records), so neither D over time nor the length of the holds was
    measured live.
  - The repeat threshold (2 levels of 255) is kept: on the owner's console and card the repeats were byte-identical (largest
    block figure exactly 0 in 2545 of 2545 and in 5044 of 5044) and the new frames far above it (the live check's `repeat
    figures:`). Another console, card or a noisy source may need another value; it is a constant (`kRepeatThresholdLevels`).
  - D adds about a typical wait between the game's new frames (the wait 9 in 10 of them arrive within) plus 4 ms. Measured:
    the self-test's scenarios give D 56.7 ms (20 fps), 41.5 (30 fps) and 58.5 (uneven repeats) on the test pattern; the live run
    under this rule (`live-adaptive-60-p90.txt`) gave D 72.4 ms at the end (mean 80.5), 116.86 ms pickup to screen against 46.74
    ms with Off, 158 frame times with a hitch since Adaptive started, with a game that made 19.3 new frames a second (the
    old rule, a game of 28.4 new frames a second: D 94.2 ms, 132.83 ms, 109 hitches; two runs, not one game moment). When the
    game pauses for longer than D (a wait above that percentile: in an idle or slow scene, or after a long gap) the last picture
    is held until the next new frame arrives: the owner chose this over a higher delay on 2026-11-16.
  - What the lower delay costs (the owner's decision of 2026-11-16, from Task 10's review; none of it measured live):
    (a) the sound runs ahead of the picture during a hold, by the hold's length: the audio delay follows D
    (`applyAudioDelay`, `AdaptiveAudioDelayMs`), not the picture that is held; (b) D ratchets near the 90 % edge: it grows at
    once and shrinks by 10 ms a second at most, so a game with about one long wait in ten keeps D high, and each rise freezes
    the picture for the size of the rise; (c) after a hold the picture jumps forward by the held length, a visible jump and not
    only a stall; (d) with Adaptive the live check keeps no pacing trace, so none of this was measured live. Owner step 44 asks
    for lip sync while the game moves.
  - The sound with Adaptive probably leads the picture by about 40 to 60 ms (a reading of the code and of the live run's
    figures, not a measurement). The window sets the sound's delay (D plus half a refresh) through libobs's sync offset
    (`main_window.cpp` `applyAudioDelay`, `engine.cpp:133`). The owner hears the source through libobs's WASAPI monitor (the
    audio mixers are 0). The monitor gets the audio with its unshifted timestamp (`obs-source.c:1708` passes `data`, not the
    offset), adds the sync offset in `process_audio_delay` (`audio-monitoring/win32/wasapi-output.c:68`) and holds the sound only
    while that is more than 75 ms ahead of libobs's own last video frame time (`:88-101`; the GC573 is not "decoupled",
    `win-dshow.cpp:864-866, 883`). So an offset S delays the heard sound by roughly max(0, S - 75 ms + the audio's lead over the
    last frame time, a few to about 30 ms), not by S. For x2's small delay (about 20 ms) that is about nothing and harmless (it
    fits the owner's "lip sync good" of step 33). For Adaptive (S about 88 ms in the live run, D 72 to 80 ms) the heard delay
    would be about 13 to 40 ms against a picture about 70 ms later than Off's, so the sound leads by roughly 40 to 60 ms (a lead
    above about 45 ms is noticeable). D's changes move the offset in steps of at least 3 ms, up to about 3 times a second; each
    change above the 75 ms band shifts how long the monitor holds, a rise can leave the device buffer briefly empty (a gap), and
    after a fall the extra latency stays in the buffer until the "dragging" cut at -75 ms. The ui check compares the Audio
    figure with the rule only, not what is heard. The fix needs a measurement first (options: offset the automatic part by the
    75 ms band, which would change x2 too; delay the monitored sound in the program; change the offset in larger, rarer
    steps). Owner step 44 has a Sync Offset sweep for it.
  - A game at the target's own rate (for example 60 fps on a 60 Hz monitor) is shown through the generator at a fixed point
    between its frames, not as its real frames.
  - Periodic textures: the search can pick one alias everywhere. Plan 8's final fix pass added temporal prediction (a block's
    search starts from its vector in the previous pair's finished field, held to the search range, unless that pair was a
    scene cut) and the bench's periodic scenes: tiles of four flat colours at 4x (a 32 px period, a scroll of 8, 16, 24 and 24
    px per pair) ran backwards on the old shader (pairs 3 and 4: all 26656 blocks on the alias (-8, 0), frame mean 69.430
    levels, largest 216) and are right now (26656 of 26656 blocks, frame mean 0.000 in all four pairs); the same tiles at 4.5x (a
    36 px period, 24 px per pair), the first scene tried, passed on the old shader too. A scroll that is already fast in a
    scene's first pair keeps the first pair's alias (the prediction keeps whatever the previous pair found): the prediction helps
    a scroll that speeds up, not one that starts fast. A pixel-art scene (five flat colours drawn at 4.5x, 9 px a pair) is
    printed, not judged: 18902 of 26656 blocks (9, 0), the frame at t = 0.5 mean 0.000, largest 92.0.
  - The motion search does not find a moving object that is itself low-contrast on a grainy picture (a printed bench line:
    in this run inside the box a mean of 2.4 to 2.6 levels and the covered strip up to 8.3, largest single pixels up to 27 in
    the strips and 22.9 inside, in the low-contrast scene; the earlier runs of the task printed up to 3.0 inside and 10.7 in
    the covering strip). Untested: zoom or forward motion at the picture's edges, large flat objects, non-white grain, CRT
    masks, non-rigid sprites, palette cycling. A flat-coloured object that moves more than about one block per
    in-between frame can leave a short trail at its back edge (the bench uses a bar on a flat background and a patterned pan).
    A scene cut between two pictures of similar brightness and texture may not be detected (it needs most blocks badly
    matched). Motion beyond about 71 pixels per pair of frames at the captured size is not found.
  - The generator's real cost: the bench's scene dense with motion edges (a square of 12 to 16 px with its own vector in every 32
    by 32 cell, 11630 of 32400 blocks straddling two motions) costs a minimum of about 2.4 to 2.5 ms of the 8 ms limit for both
    fields and a frame at 1080p (2.401 / 2.784 / 4.167 ms min / median / max in part A's bench run, 2.538 / 3.179 / 4.497 in part A's final
    self-test; 2.428 ms min in part B's final one); the old shader measured 2.470 / 2.864 / 4.366 there, so the pass's change to `cs_layers` gained no clear time on
    that scene. On the stage (1280x720) the frames that compute their pair's fields cost a median of about 2.7 ms and at most
    2.9 to 3.5 ms (4.1 and 4.7 ms in a run under more load) against a mean of 1.2 to 1.6 ms over all made frames: review A's
    inference that the real cost is about twice the bench's holds, and the mean hides it. The stage's and the live check's lines
    print these new-pair frame times since the final fix pass (printed, not judged); live: the `adaptive:` line's second line, which
    in the controller's final runs read a median of 4.327 ms and at most 4.757 ms (60 Hz screen), 4.321 and 4.593 ms (42 Hz
    screen): 2 to 3 times the bench's fields plus one frame, and under the 8 ms limit.
  - The self-test line "one frame at t from fields already made" (limit 1 ms) ran at 0.955 to 0.991 ms in part A's runs (earlier
    0.45 to 0.63 ms), most likely because the card was idle before it and clocked down (an inference: the warm-up below brought
    it back to the earlier figures). Since part A2 the card is first given eight pairs with their
    fields (about 20 ms of the generator's work) and the line reads 0.52 to 0.58 ms (six runs of A2 and C: 0.517 to 0.580, 0.530,
    0.537, 0.540). It stays a known risk of a failing self-test line on a loaded card (rerun it; do not loosen the limit).
  - One noise figure for the whole frame (bars with weaker noise pull it down); the noise figure may run high on a mostly flat
    clean picture moving by a fraction other than a half (unmeasured); a 2-pixel band at a moving object's edges is not
    measured by the bench.
  - A capture source opened again at the same size (for example the capture rate changed from 30 to 60 fps at 1080p) restarts
    its clock: since the final fix pass the timeline restarts when a capture time falls more than 1 ms behind the newest or the
    arrival minus the capture time moves more than 2 s from the offset in use (`AdaptiveTimeline::onPicture` returns true; the
    stage clears its own state). Before it, Adaptive stayed stuck on the oldest kept frame, 16 new frames late. Tested in the
    unit tests and the self-test's scenario "a 20 fps game after the source was opened again at the same size": the run
    without the restart showed 0 frames made, 151 real, 151 hitches; with it, in part A's run, real 20.0 fps, shown 60.0, D 55.8 ms (mean 59.1),
    150 presents, 145 made, 5 real, 0 held, 0 hitches (part B's final run: D 55.4 ms, 149 presents, all made, 0 hitches). The live confirmation (changing the capture rate at the same size with
    Adaptive on) was not made.
  - If frame times stop for a long time (a window with no frame-latency signal: minimised, the display asleep) the next
    decision's shrink of D used an unclamped gap and overflowed 64 bits for a gap above about 922 s; the gap is clamped to a minute
    since the final fix pass (a unit test of 1000 s and a day).
  - Memory: the history of 16 frames and the generator's textures, about 210 MB at 1080p and about 850 MB at 4K (an estimate from
    the textures, not a measurement; 166 MB and 660 MB are the 20 pooled frames alone, the figure this note first gave).
  - The repeat detection costs about 0.2 ms per picture on the graphics card (same figures as in What exists) and is polled
    without waiting (plan 8's first version waited and took up to 13 ms).
  - The thread's lateness for each refresh is judged at most 4 ms; it cannot see a stall within about -1 to +4.25 ms of a whole
    refresh; the live check judges the mean screen interval, the share of screen times seen and the share of intervals off one
    refresh (at most 1 %, over the whole measuring period since the final fix pass), and those figures are the composition's
    (see "Two monitor rates"). In the self-test the screen intervals and missed refreshes depend on the compositor and are
    printed, not judged. The refresh grid: a wake within 1 ms before a grid point (two or more periods on) is that grid point;
    a wake two or more periods on with a remainder above 4 ms is a refresh time of its own (re-anchored). With a stale period and
    no gap it re-anchors only every 3 to 4 refreshes (a unit test); on the owner's PC the composition period does not change
    when the window moves to the 42 Hz screen, so that case needs a mode change of the primary.
  - Two monitor rates (see "Adaptive frame generation (plan 8)" in What exists): on the 42 Hz screen about 18 of 60 composed
    frames never reach the panel. Since the final fix pass x2's display rule (the catch-up's) judges its legs against 2.5
    composition periods (they are DXGI frame statistics in composition time; the panel's 2.5 periods, 59.5 ms at 42 Hz, were
    never reachable: the unit tests cover the rule with any period, and the choice of period is the core function
    `GridPeriodNs` with its own unit test; only reading the two rates on the output thread needs the window and DXGI and has
    no test). x2's audio delay stays on the panel's rate (open: about 7 ms of it; the live run's added 33.6 ms is nearer
    the panel's rule).
  - Choosing Adaptive starts the generator after its shaders compile, about 7 seconds (the Frame gen field reads "Frame gen:
    starting" and the Gen figure "Gen off" until then, and real frames are shown meanwhile). Turning Adaptive off and on again
    compiles for about 7 seconds each time (leaving Adaptive releases the generator's shaders: switching between x2 and Adaptive to
    compare them costs the compile every time, and so does every device rebuild); keeping the compiled bytecode for the
    program's lifetime is a plan 9 candidate. Releasing the generator while it compiles blocks up to about 7 seconds (a rebuild or
    the program's shutdown: `releaseAll` waits in `cancelAndWait`, which has no time limit; the 0.5 s of the filters' wait is
    the other figure) - a device loss in the first 7 seconds after choosing Adaptive freezes the output thread for the rest of the
    compile, and closing the program then holds the window's thread in the presenter's destructor.
  - The Gen figure's shown rate counts the presents of a new picture in the last second only, a snapshot: a hold or a rise of D in
    that second lowers it ("shown 33.1 fps at target 40" in the old-rule live run is most likely that, not a fault: the 60 Hz
    grid gives exactly 40 new frame times a second); the live line prints the value at the end of the period.
  - A decision whose frames left the history shows the newest picture (`prepareAdaptive` falls back to the frame view): for one
    present the screen jumps D ahead and back. It needs more than 16 new frames within D, above about 100 new frames a second with
    D near its cap.
  - A screenshot with Adaptive makes the timeline jump forward to the next real frame once.
  - The live check's old `frame generation:` line still prints x2's figures with Adaptive ("added delay 0.00 ms, generator 0.00
    ms per frame"); the `adaptive:` line has Adaptive's. The `adaptive:` line's "frame times with a hitch" counts since Adaptive
    started, not only the measuring period (its text says so since the final fix pass).
  - The `ui` line "the frame tap skipped no frame during the check" and the `engine` sound-device line fail as before; the
    self-test's new generator lines (the bench timing, judged on the minimum of 7 runs, "the frame generator's shaders were
    ready within 10 s", Adaptive starting within 10 s) can fail under load from other programs: Task 10's three self-test
    runs, two failed on those (a generator timing line, the shaders within 10 s) and one passed. Rerun up to three times.
- Fixed x3 and x4 (plan 9). They run on Adaptive's machinery (the same generator, timeline and output stage) with the target
  set to 3 or 4 times the game's rate, so Adaptive's limits above (the seven-second start, the sound, the holds) apply to them
  by the code's path; none was measured for x3 or x4. On the owner's screens (60 Hz, and 42 Hz composed at 60) x3 of a game above 20 fps and x4 of a game above 15 fps are
  held to the screen's rate and look the same as Adaptive at its default target. Below the monitor's rate (for example x3 of a
  15 fps game on a 60 Hz screen: 45 fps) the self-test judges the target, the hold, the rate shown and that frames are made,
  not the bar's positions (printed). The program makes nothing above the screen's rate ("make only what shows", the owner's
  choice of 2026-11-16). The target is 3 or 4 times the game's
  real rate as a whole number that changes only when the real rate is 0.75 fps or more away (a steadier grid of frame times; it
  follows a changed game rate within about a second), and below 10 fps, or before the real rate is known, the monitor's rate
  (Adaptive's default target). "Held" means the multiplied rate is more than 0.5 % above the monitor's. Target Frame Rate...
  keeps its value for Adaptive and says so while x3 or x4 runs. Never seen by anyone: how x3 and x4 look or sound, and a screen
  faster than 60 Hz (the owner has none, so a target below the screen's rate ran only in the self-test's 45 fps scenario).
  The live runs are not made yet ("Live runs of plan 9"). The live check judges x3 and x4 with Adaptive's lines (`JudgeAdaptive`)
  and prints the multiplier's target and hold (not judged).
- The filter windows (plan 15). A filter's crash while it draws or processes sound after its set-up is not caught (except within
  the two graphics ticks a video filter's step waits, at most 250 ms), and neither is a crash in a filter's `destroy` or
  `filter_remove` (Remove, a change of source). When `yavcu.ini` cannot be saved the crashed item is lost, as in plan 14: the
  filter closes the program at every other start until the file is fixed. OBS's help icons are not shown, and the panel's tooltips
  are OBS's long descriptions. A filter that needs the OBS main window gets the frontend API's empty answers
  (`obs-frontend-api.dll` has no frontend behind it). The graphics-card figure of the self-test includes the capture's own
  drawing (libobs gives no per-filter time), so it is printed with and without the three filters. Checks that fail on this PC
  under load, as before: the `ui` line "the frame tap skipped no frame during the check" fails on this PC while WSL runs a load
  (it failed in the final build of plan 15 as in plan 14); the self-test's "shaders compiled ahead within 10 s" line and the
  Adaptive `ui` line "Audio figure ... within 3 ms" fail occasionally under load; rerun the entry once. Decision 18 of the plan (an
  audio filter on a source without sound is not attached, and is attached to the next source with sound) is covered only for its
  attach: the checks' source has sound (`ui` and `engine`), so Noise Suppression is attached there; the refusal on a source without
  sound is never run (`src/app/ui_check_filters.cpp` has the branch for it, which no run takes). No check crashes in `filter_add`
  (the attach) or during Add: both run under the guard (the steps "set up" and "add"), which is checked by reading the code only.
  A multi-line text field in the panel (OBS's `OBSPlainTextEdit`; no built-in filter has one, shader plugins do) keeps Tab for
  itself: Ctrl+Tab leaves it. A `[filters] crashed` item whose filter is no longer in `filters.json` (a hand-edited or replaced
  file, or a held-back row removed in a session where `yavcu.ini` could not be saved) stays, and a later filter of that name and
  kind (Add, a rename) is held back at the next start, as "closed the program while starting", until Try Again.
- Deinterlacing (plan 26; not seen on a console yet, owner step 66). (1) The second field's time is computed from the source's own
  frame times (the source frame's time plus half the interval between the last two source frames), not read from libobs. The moment
  the tap starts looking for it follows libobs's own `frame2` rule for an unbuffered source (the final fix pass), except after a gap
  of 100 ms or more in the source's frames, where the tap takes the learned interval and libobs the gap: the tap may then look while
  libobs still shows the first field, and with an animated video filter that frame's first field goes out again as its second, once.
  A frame whose time did not move on from the frame before (a source clock that went back) looks for no second field (fifth bug
  sweep). The rule assumes an unbuffered source (the program's capture devices have buffering off); a buffered one would move libobs's
  moment by up to half a canvas frame. (2) A two-field mode on a still picture hands on no second fields (equal fields are a repeated
  frame). The output measures the capture rate from the source's own frames, halved with two fields (fifth bug sweep), so the status
  bar's "In" rate and Auto frame generation see twice the source's rate whether the picture moves or not. (3)
  Deinterlacing a progressive picture lowers its detail: the program cannot tell an interlaced signal from a progressive one, so the
  one-time notice says so. (4) The first frame after a two-field mode comes on gets no second field (libobs times it from a stale
  time).
- Clicks on the picture with Always on Top (2026-12-03; owner step 67 done: it works, no added delay seen). (1) A click passes through to the
  focused program's window where it is under the pointer, not to the spot the picture shows: for mouse look that does not matter;
  for clicking a game's menus this window must sit exactly over the game's window. (2) While clicks pass through, the window is
  layered (opaque); the owner saw no added delay, but whether that changes presenting (Driver mode's VSync off in fullscreen,
  tearing, latency) was not measured.
  (3) A click within 15 ms of the pointer coming to rest over the picture, before the window read it there, is dropped, not passed.
  (4) Another program's window between this one and the focused program's, under the pointer, is the one a click would reach, so the
  click is dropped. (5) No check sends a real click: a check window's clicks are kept by the checks' own filter
  (`BackgroundWindows`) before the picture sees them, so `CheckPictureClicks` asks the window's click filter directly.
- Recording (plan 27; not tried on a console yet, owner step 68; the full list with its reasons is in the plan 27 paragraph at the
  top). The live view waits up to one source frame longer during a Lossless recording (the canvas runs at the source's rate, k 1);
  NVENC and QSV are untried (no such hardware here); obs-nvenc shows `failed to load` in Help > Plugins on a PC with no NVIDIA card
  and the log says `One or more OBS plugins failed to load.` at each start; the test pattern's recordings have a silent audio
  track; window, display and game capture record at 60 fps; AMD AV1 records 640x362 for a 640x360 picture; AMD H.264 has its
  B-frames off whenever the divisor k is above 1 (OBS 33's texture AMF encoder misplaces them; the owner's choice on 2026-12-06),
  and Advanced settings that pass B-frames through the encoder's own ffmpeg options are not caught; GV-USB2 devices: libobs times
  their sound by arrival, so the sound timing rule differs there (rare); the recording's sound is at full level (the program's mute
  and volume change only what is heard); a Preferred GPU restart stops the recording only when the close goes ahead, and a profile
  switch after its own question; recording with two-field deinterlacing (plan 26's 2x modes) is untried (480i records at 59.94);
  Recording Settings on a PC without the saved encoder shows and saves x264; no check reaches Exit during a recording, the engine
  stopping a recording for a card's `setCapture`, `clearCapture` or `Engine::stop`, the sound moving to a new source during a
  recording, libobs's own failed stop and its box, a non-zero sync offset, or a stop by a profile restart; the live check's `-Record` was never run.

## For the owner to check
In this order; each line names the keys. Messages appear on the status bar (3 seconds) and are not
spoken; in fullscreen the status bar is hidden. Steps 1 to 33 are older. Every step that is not marked done is open;
only step 33 is marked done (the owner did it on 2026-11-15). The state paragraphs at the top name older steps that were
still open (20, 21 and 27 to 30), and step 32 (the advanced status bar read with NVDA+End) was never tried with a screen
reader, which the new steps rely on, so it is open too. New: steps 34 to 41 (the screenshots and the scaling filters of
plan 7) and steps 42 to 47 (Adaptive frame generation and the compile ahead of plan 8). Where a step needs a judgement by eye it says "needs
sight"; what can be reported without sight is named in the step (the status bar message, and the advanced status bar read
with NVDA+End: the Filter figure names the filter in use and its time).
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

27. Plan 4: press Alt+D: the Video menu opens on Frame Generation; arrow down through its five
    entries (Frame Generation, Keep Aspect Ratio, VSync, Crop..., Scaling). Alt+V still opens View, which no longer has Frame Generation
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
    with twelve figures appears above the status bar; after 2 seconds To screen and Jitter have numbers.
    Compare To screen with Video > Frame Generation Off and Always x2 (earlier measurements gave a real
    frame 32 to 63 ms later on the screen with generation than without; see Known limits). Crop and
    VSync change in the bar when you change them. Alt+Enter hides both bars, leaving fullscreen brings them
    back. Alt+V, A again hides it; the choice is kept after a restart.
    With a screen reader: use its "read status bar" command (NVDA+End in NVDA). It should read the
    current message if there is one, then the twelve figures in the bar's order, then the six fields.
    This was not tried with a screen reader here: the checks only show that the status bar's accessible
    name holds the figures. Please report whether the figures are read, in what order, and whether
    anything is read twice or missing.
33. Frame generation delay and lip sync (plan 6), with the console on: Video > Frame Generation >
    Always x2, sound playing. Judge whether speech and picture fit; if not, Audio > Sync Offset...
    and say which value fits (the automatic part is now 20 ms at 60 Hz, it was 42). With the
    advanced status bar on, To screen should read about 38 to 55 ms with generation and about 17
    to 33 ms without, moving slowly (the morning's measurements; on the evening of 2026-11-15, with the frame tap's
    copies late, 52 to 63 ms was measured with generation: say what you see, what the Late figure reads and whether other
    programs are using the graphics card); say if it stays higher. (Done by the owner on 2026-11-15: see the state
    paragraph at the top of this file.) Say also whether you notice a short
    stutter now and then (an in-between frame left out).
34. Screenshots (asked for on 2026-11-15), with the picture shown: press F11, then F12, then F10, each once. The status
    bar shows "Screenshot saved: ..._raw.jpg", "Screenshot saved: ..._processed.jpg" and "Screenshots saved: ... and ..."
    (NVDA+End reads it while it shows, 3 seconds). Open the folder `screenshots` beside `yavcu.exe` in Explorer: four
    files named with the date, the time and `raw` or `processed` (the F10 pair has the same date and time). The size of
    a screenshot can be read without sight: select the file, press Alt+Enter (Properties), open the Details tab and read
    Width and Height. Report the size of one raw and one processed file: the raw ones are the capture's full size (1920 x
    1080 for a 1080p capture), the processed ones the picture area's size as the window drew it. Press F11 twice within a
    second: the second file ends `_raw_2.jpg`. Switch a crop on: Alt+D, C opens the Crop dialog; Alt+L, type 256, Alt+R,
    type 256, Enter (the status bar shows "Crop top 0, bottom 0, left 256, right 256"); take both with F10: the raw one
    keeps the full size (read it from Details); the processed one is the picture area's size and shows the crop in the
    picture. Then reset the crop: Alt+D, C, Alt+S, Enter ("Crop off"). How a
    screenshot looks (whether the crop is right, the picture sharp) needs sight, or a sighted helper. Say what F10 does
    besides taking the two files: whether any menu is highlighted or opened; with a screen reader running, report
    whatever it says about the menu bar when F10 is pressed. Then File > Settings... (Alt+F, T): the dialog reads
    "Settings", the group "Screenshot keys", and the first field has the focus; Tab goes through each row's field and
    Change... button, then Reset to Defaults, OK, Cancel. Change... on the first row, press Tab, Enter and Space (nothing
    happens), then F6; OK; F6 now takes the raw screenshot and the status bar said "Key for Take Screenshot (Raw): F6".
    Open the dialog again, Change... and press Ctrl+D: the box says "Ctrl+D is already used by Capture Device." and stays;
    Esc closes it. Keys that are never taken: in Change..., press a letter, then a digit, then an arrow key, then
    Delete, then the Applications key (the context menu key), then Shift+F10, then Shift+Tab (and, if your keyboard has
    another alphabet, a letter of it): each is ignored, the box stays open and says nothing, and the field keeps its key;
    then press Ctrl+Left: it is taken ("Ctrl+Left"). Report what each of these did, and what the screen reader said. (Do
    not press Ctrl+Esc here: Windows opens the Start menu.) Now change a second key: Change... on the second row
    (Processed), press F7, then OK: two keys changed at once, so the status bar shows one message that names all three,
    "Screenshot keys: Raw Ctrl+Left, Processed F7, Both F10". Open the dialog again, Reset to Defaults, OK: again two keys
    change, and the status bar shows "Screenshot keys: Raw F11, Processed F12, Both F10" (a single changed key shows
    "Key for <action>: <key>" instead, as after the first OK). Report both messages. Restart the program: the keys are kept. Try a screenshot in fullscreen (Alt+Enter, F12,
    Alt+Enter): the file is there; nothing is said, the status bar is hidden. Make the folder fail: close the program,
    rename the folder (in a command prompt in the folder of `yavcu.exe`: `ren screenshots screenshots-old`), make an empty
    file with the folder's name (`type nul > screenshots`), start the program and press F11: a box titled "Screenshot"
    says which file could not be saved and why; press Enter; press F11 again: the box comes again. Afterwards close the
    program, delete the empty file `screenshots` (`del screenshots`) and rename the folder back (`ren screenshots-old
    screenshots`). With a screen reader, say whether the box and the Settings dialog read sensibly.
35. Scaling filters (plan 7), with the console on (1080p). On this PC's screens the picture of a 1080p capture is
    always shrunk in "Fit the window" (both screens are smaller than 1920x1080), so the six filters that only enlarge
    would fall back to Lanczos. So first enlarge with a custom factor: Video > Scaling > Scale Factor... (Alt+D, S, T),
    Alt+C for Custom, Alt+P, type 150, Enter; the status bar shows "Scale factor 150 %" and the picture is cut off at the
    edges. Do NOT shrink the picture in this step: the fallback box of step 38 appears only once for the whole program, and
    step 38 is the step that expects it. Now Alt+D, S opens Scaling; arrow through the eleven filters, then Sharpness...
    and Scale Factor... (the arrow keys skip the separator); the letters B, N, I, S, L, C, F, V, G, A, X choose a filter
    directly, and H and T open the two dialogs (Sharpness... and Scale Factor...). Choose each filter in turn; the status bar
    shows "Scaling: <name>" (for example "Scaling: AMD FSR 1"). Turn the advanced status bar on (Alt+V, A, but only if View > Advanced
    Status Bar is not ticked yet: the key toggles it; the status bar says "Advanced status bar on" when it turns on) and press
    NVDA+End: the Filter figure reads the filter in use and its time, for example "Filter FSR 1 0.4 ms"; for Integer, AMD
    FSR 1, NVIDIA Image Scaling, SGSR, Anime4K and xBR it must name the chosen filter, not Lanczos. Report, for each
    filter, the Filter figure's text and any message box. Which filters look best, and what looks wrong (blur, ringing,
    blocks, a shifted or flipped picture, colour changes) needs sight, or a sighted helper. Nobody has judged how any filter
    looks yet. (Since plan 8 the first use of a filter should not pause the picture: step 46.)
36. Sharpness: with AMD FSR 1 chosen (Scale Factor still Custom 150 %), Alt+D, S, H opens Sharpness; its field is named
    "Sharpness for AMD FSR 1, 0 to 100"; Tab goes field, OK, Cancel; select the text (Ctrl+A), type 100 and Enter: the
    status bar shows "Sharpness 100 for AMD FSR 1"; Esc cancels. Do the same for 0 and 50, and for each of the four
    filters that have the setting (Bilinear + CAS, AMD FSR 1, NVIDIA Image Scaling, SGSR). Without sight, report the
    status bar message each time and the Filter figure (NVDA+End). Whether the picture changes the way the number says
    needs sight, or a sighted helper; for SGSR especially, whose self-test line only shows that the picture moves further from Bilinear's at 100 than at 0. Choose Nearest: Sharpness... is
    disabled (the arrow keys skip it or a screen reader says it is unavailable: report which, and whether anything says why).
    Both themes need sight.
37. Scale Factor: first choose Bilinear (Alt+D, S, B), so that the 50 % below does not use up the box of step 38. Alt+D, S,
    T opens the dialog. The dialog opens on the choice in effect. "Fit the window" and "Custom" are
    two radio buttons, so Tab is expected to reach only the chosen one, and the arrow keys to move between them. The
    Percentage field is expected to be skipped while "Fit the window" is chosen (it is disabled and its description says
    "Enabled when Custom is chosen."; its accessible name is "Percentage, custom scale factor in percent of the captured
    size"). Alt+F, Alt+C and Alt+P go to the three directly; after them come OK and Cancel. Nobody
    has tried the Tab order: please say what Tab and the arrow keys actually do, and what the screen reader reads for the
    field. Choose Custom (Alt+C), Alt+P, type 300, Enter: the status bar shows "Scale factor 300 %" (with the advanced
    status bar on, the Scale figure, the drawn picture's width against the cropped captured width, shows it: report what it
    reads; the picture's edges being cut off needs sight); 50: "Scale factor 50 %" and the Scale figure (a smaller picture
    with black around it needs sight); 100: the cropped picture at its own size (the capture's size minus any crop);
    Fit the window: "Scale factor: fit the window". View > Zoom still works as before.
38. Integer shrunk (Alt+D, S, I). Step 37 left Scale Factor at "Fit the window", and on this PC's screens "Fit the window"
    already shrinks a 1080p picture, so the box below appears as soon as Integer is chosen (within a second); on a screen
    larger than the capture, use Scale Factor Custom 50 % to get it. The first time, and only once for the whole
    program, a message box titled "Scaling filter" says that the filter only enlarges and Lanczos is used; Enter closes
    it; it does not come back (if it appeared earlier, in steps 35 to 37, say so: that would be a fault of those steps, not
    of the box). The Filter figure (NVDA+End, advanced status bar on) shows Lanczos while the menu keeps Integer ticked
    (Alt+D, S: report whether the screen reader says Integer is checked). Restart the viewer: filter, factor and
    sharpness are kept. To shrink without the factor, make the window small instead; a crop never shrinks the picture.
39. With the console on: Video > Frame Generation > Always x2, Scale Factor Custom 150 % (without it Anime4K falls back to
    Lanczos on this PC's screens, and this step is the design's live check of generation with Anime4K) and Anime4K
    (Alt+D, S, A). Without sight: press NVDA+End and report To screen (it should read as without Anime4K: about 38 to 55
    ms in the morning's measurements, 52 to 63 ms in the evening's, when the frame tap's copies were late) and the Filter
    figure ("Filter Anime4K" and a time; if it says Lanczos, say so); say whether the status bar's Dropped figure
    stays at 0. Judging the picture and whether the motion stays smooth needs sight, or a sighted helper.
40. With a screen reader: the Scaling submenu (does it say which filter is ticked, and does the disabled
    Sharpness... entry say why it is disabled), both dialogs (labels, the percentage field's state), and whether the
    Filter figure is read with the status bar (step 32).
41. The cost of the filters that only enlarge, at a 1080p capture (not measured yet: in "Fit the window" every one of them
    falls back to Lanczos on this PC's screens, and the live runs ran Lanczos). With the console on: turn the advanced
    status bar on first (Alt+V, A, but only if View > Advanced Status Bar is not ticked yet: the key toggles it; the status
    bar says "Advanced status bar on" when it turns on; it is hidden in fullscreen, so do not use Alt+Enter for this step). Set Video > Scaling >
    Scale Factor... > Custom 200 % (Alt+D, S, T, Alt+C, Alt+P, type 200, Enter); the picture is then larger than the
    capture whatever the window's size, and cut off at the edges. Choose each of Anime4K (Alt+D, S, A), xBR (X), AMD FSR 1
    (F), NVIDIA Image Scaling (V) and SGSR (G), wait a few seconds, press NVDA+End and report the Filter figure: it must
    name the chosen filter, not Lanczos, and it gives its time. Only the visible part of the picture is computed, so the
    time is for the part the window shows. Report the five texts. Anime4K and xBR are the ones expected to cost most (see
    Known limits, Scaling). This step needs no sight.

42. Adaptive with a slow game (for example a game known to run at 20 or 30 fps on the MiSTer's N64 or PlayStation core). First
    the capture at 60 fps: Ctrl+D, choose the GC573, 1920x1080, 60 fps, OK (the status bar shows "Capture device changed
    to ..."). Then Alt+D, G, D chooses Adaptive: the status bar shows "Frame generation adaptive, target 60 fps" (the
    monitor's rate; the message lasts 3 seconds and the first notice box is open during them, so choose Off and then Adaptive
    again to read it); the first time a box titled "Adaptive frame generation" says once that it adds delay (Enter closes it;
    if this is the first frame generation at all, the box about VSync comes first). Generation starts about 7 seconds
    later: until then the status bar's Frame gen field reads "Frame gen: starting" and the Gen figure "Gen off", and
    "Frame gen: adaptive" once the generator runs. Turn the advanced status bar on (Alt+V, A, only if View > Advanced
    Status Bar is not ticked yet) and press NVDA+End: report the Gen figure (for example "Gen 20 to 60 fps 1.2 ms": the
    game's real rate, the rate shown, the generator's time), the Audio figure and To screen. Whether the motion looks smooth,
    and whether anything smears or ghosts, needs sight, or a sighted helper. Nobody has judged how the generator's pictures
    look.
43. Target Frame Rate: Alt+D, G, T opens the dialog titled "Target Frame Rate". Tab is expected to go to Monitor's refresh
    rate (or Custom, whichever is chosen), then Frames per second (skipped while Monitor's refresh rate is chosen), OK,
    Cancel; Alt+R and Alt+C go to the two choices directly, and Alt+F to the number field only after Custom is chosen (while
    Monitor's refresh rate is chosen the field is disabled and Alt+F does nothing); the arrow keys move between the two choices.
    Choose Custom (Alt+C), Alt+F, type 40, Enter: the status bar shows "Target frame rate: 40 fps"; NVDA+End: the Gen figure's
    shown rate is expected to follow (for example "Gen 20 to 40 fps 1.2 ms"; report what it reads: the old-rule live run read
    "shown 33.1 fps" at a target of 40, most likely a one-second snapshot, cause not established, so read it more than once). Then the dialog again, Monitor's
    refresh rate (Alt+R), Enter: "Target frame rate: monitor's refresh rate (60 fps)". Esc cancels. On the 42 Hz screen (View > Preferred
    Display > Display 2) the monitor's rate reads 42 fps and the Gen figure should read "... to 42 fps"; a custom target above
    42 is held to 42, and the status message names the custom value you typed, not the 42 in use (only the Gen figure shows it). Report what the screen reader reads for the
    number field and whether Tab does what is written here.
44. Lip sync with Adaptive. First turn the advanced status bar on (Alt+V, A, if View > Advanced Status Bar is not ticked
    yet): its Audio figure is read below. Judge the lip sync while the game moves, with speech in the game (during a pause of the game the picture is
    held and the sound leads it by the hold's length, briefly: that is expected, see Known limits). The sound probably leads the
    picture by about 40 to 60 ms with Adaptive, because libobs's audio monitor applies the program's sync offset only beyond a
    75 ms band (Known limits, "The sound with Adaptive"). Say whether sound and picture fit. Then sweep Audio > Sync Offset... (read the value it has now first and keep it)
    (Alt+A, S; the dialog's field takes -1000 to 1000 ms in steps of 5): try +40, then +60, then +80 ms (set it, close the
    dialog, play for about 10 seconds each) and report the value at which the lip sync is right, whether it changes while
    the game runs (D moves, and with it the automatic part: read the Audio figure with NVDA+End each time and report it), and
    whether a click, a gap or a drift in the sound is heard when D changes. Put the offset back to the value you read at the start
    afterwards.
45. A still picture or a menu with Adaptive: the Gen figure is expected to read "Gen --" (no new frames) or a real rate below
    10 (no frame is made below 10 new frames a second); when the game moves again it reads the real rate again. Report what
    it reads in both states.
46. Scaling filters no longer pause at their first use: choose NVIDIA Image Scaling (Alt+D, S, V) with Scale Factor Custom
    150 %: the Filter figure may read Bilinear for a moment, then NIS; say whether the picture paused (needs sight) and what
    the Filter figure read.
47. Restart the viewer with Adaptive and a target of 40 chosen: both are kept (Alt+D, G: Adaptive is ticked; the dialog shows
    Custom 40), and the notice does not come back.
48. Fixed x3 and x4 (plan 9), with a game above 20 fps (the Gen figure for x4 is expected the same above 15 fps) and the capture
    at 60 fps. Turn the advanced status bar on (Alt+V, A, if it is not ticked yet). Alt+D, G, 3 chooses Always x3: the status
    bar shows "Frame generation always x3"; the Adaptive notice box comes the first time only (once across Adaptive, x3 and x4:
    if it came for Adaptive before, it does not come again); the Frame gen field reads "Frame gen: starting" for about 7
    seconds and then "Frame gen: x3". NVDA+End: the Gen figure is expected to read "Gen <the game's rate> x3, held to 60 fps
    ..." for a game above 20 fps (for a game of exactly 20 fps "Gen 20 x3 to 60 fps ..."; the generator's time follows). The
    picture is expected to move as smoothly as with Adaptive (needs sight). Then Alt+D, G, 4 chooses Always x4 and the same is
    expected with "x4". Alt+D, G, T (Target Frame Rate...) while x3 or x4 runs, choose a different value and press OK (an unchanged
    value or Cancel shows no message, as with Adaptive): a message on the status bar says the target is used with Adaptive and that x3 and x4 follow the game's rate; the dialog's value is kept for Adaptive. Choose Adaptive
    again: the Gen figure goes back to its own text. Restart the viewer with Always x3 chosen: it is kept (Alt+D, G: Always x3
    is ticked). Report what the Gen figure reads and the messages' wording as the screen reader gives them.
49. Sync test (F8), with a game and sound on (not muted, volume at a level you can hear): press F8 once in each frame generation
    mode you use (Off, Always x2, Adaptive, x3). One gray frame flashes and a short beep plays; after about 2.5 seconds the
    status bar says "Sound N ms early", "Sound N ms late" or "Sound and picture in step" (NVDA+End reads it; with the advanced
    status bar on, its last figure "Sync" keeps the number). Report the message for each mode and whether the beep and the flash
    seemed together to you. The number leaves out your monitor's own delay and your speakers' (or receiver's): a TV in a slow
    picture mode shows the picture later than measured. The heard time is when Windows mixes the sound for the device, so the
    device's own playback delay (often 10 to 30 ms; the log's device period and stream latency show its size) is not in it,
    while the screen time is the start of the scan-out: the figure leans toward "sound early" by about that much. File > Settings... has its key (Sync Test, F8).
    Since 2026-11-20 Sync Test's key is F9 (F8 is Audio > Filters Enabled; owner step 56).
50. The volume control on the status bar (just before "Out 60 fps"): Tab from the picture reaches the mute button ("Mute, toggle
    button") and then the slider ("Volume, slider, 100"); the arrow keys move it by 1, Page Up and Down by 5, Home and End to 0
    and 100, and the sound follows; Escape returns to the picture. Ctrl+Up while the slider has the focus moves it with no status
    message; Ctrl+Up from the picture shows "Volume N %" and the slider follows. Space on the mute button mutes (the icon changes,
    Audio > Mute is ticked, no message). The status bar has no resize grip any more (the window resizes from its edges). Report
    what NVDA reads for both controls.
51. After this update, the first start of the viewer warms the generator's shaders in the background (about 7 s). Choose Adaptive
    (Alt+D, G, D): "Frame gen: starting" then "Frame gen: adaptive"; note how long. Off, then Adaptive again: it should start at
    once. Close the viewer, start it again, choose Adaptive: at once. Report the times. The folder shader-cache beside yavcu.exe
    can be deleted at any time; the next start compiles again.
52. Video > Frame Rate Limit (Alt+D, L): choose 20 fps with a game on the console: the picture changes about 20 times a second, the
    status bar reads "Limit: 20 fps". Try 10, 15, 24, 30 and Custom... (for example 12): which one ghosts least on each e-ink
    monitor? Choose a frame generation mode: the limit turns off (the message says so); choose a limit again: frame generation
    turns off. Report what you saw.
    The owner, 2026-11-19: "works as intended", but the status bar should say when frame generation is turned off by a limit
    and when a limit is turned off by frame generation. The messages existed but stayed only 3 seconds. Since then (branch
    `limit-notices`): those two messages stay 10 seconds, and each direction is also told once in a message box ("Frame
    generation was turned off, because the frame rate limit and frame generation cannot be used together. ..." and "The frame
    rate limit was turned off, because ..."; flags `limit_framegen_off_notice_shown` and `framegen_limit_off_notice_shown` in
    `[video]`). Checked by the `ui` section (the message still shown 4.5 s later; each notice recorded once, none on a second
    round). For the owner to see once: choose a limit while frame generation is on, and a frame generation mode while a limit
    is on: a box each time, the first time only.

53. View > Preview Window (Alt+V, V): a second window opens with the same picture. Move it to the other e-ink monitor. In its Video
    menu choose Frame Rate Limit 20 while the main window stays without a limit: compare the ghosting side by side. Try a scaling
    filter in the preview only. Change the main window's crop: the preview follows. Close the program with the preview open and
    start it again: the preview reopens with its settings. Report what you saw.

54. Help > Plugins... (Alt+H, P): read the list by keyboard. The focus starts in the table; the arrow keys move between plugins
    (the screen reader's reading of a row is not checked by any program check; tell me what it says). Space on a third-party row
    (any column) ticks or unticks its Load box; Tab goes to OK, then Cancel. OBS's own rows (win-dshow, win-wasapi, obs-filters, obs-vst, obs-vst3, nv-filters
    loaded; the rest "OBS's own, not used by this program") have no Load box. If a third-party OBS plugin is installed (in
    `%ProgramData%\obs-studio\plugins` or an installed OBS's `obs-plugins\64bit`), its row says loaded. Optionally install one (for
    example a filter plugin) into `%ProgramData%\obs-studio\plugins\<name>\bin\64bit`, start the program again, and it is listed as
    loaded. Untick it, press OK: the status bar says "Plugin changes apply when the program starts again."; after a restart it
    says "turned off". Report what you heard and saw.
    Done on 2026-11-20 with only OBS's own plugins installed: "spacebar seems to do nothing" (as designed: those rows have no
    box, but nothing said so). Since then the Load column says always or never, Space says why, and a note says none were
    found. Then OBS's own rows were hidden behind "Show all plugins". Repeat the step: with no third-party plugin the list is
    empty and the note says none were found; Tab to Show all plugins, Space ticks it and the rows appear; Shift+Tab back to the
    list, Space on win-dshow shows the line under the table.

55. Video > Filters... (Alt+D, F) on the console: the window "Video Filters" opens with the focus in the list. Add > Color
    Correction (Alt+A, then the arrow keys and Enter). Tab into the panel and change Gamma with the arrow keys: the picture changes
    at once in the main window (and in the preview if it is open); the mouse wheel over a control must not change it. Space on the
    row turns the filter off and on; F2 renames it; Ctrl+Down and Ctrl+Up move it; Delete asks "Remove the filter <name>?" (No is
    the default). Then Audio > Filters... (Alt+A, F), Add > Noise Suppression: the sound changes. If a VST 2.x or VST 3 plug-in is
    installed, Add > VST 2.x Plug-in or VST3 Plugin (the names the Add menu shows) and choose the plug-in in the panel. Close the program and start it again:
    both windows list the filters as they were, and the picture and sound have them. Report what the screen reader said in the
    list and in the panel (the reading of a row and of a control is not checked by any program check), and whether Tab leaves
    nothing out: the list, the buttons, the panel top to bottom, Defaults, Close.

56. F7 and F8 on the console (2026-11-20): with Color Correction in Video > Filters... (a Gamma you can see) and Noise Suppression
    in Audio > Filters..., press F7 in the main window: the picture is as without filters and the status bar says "Video filters
    off" (Alt+D: Filters Enabled is unticked); F7 again: "Video filters on" and the picture is graded again. The same with F8 for
    the sound ("Audio filters off", "Audio filters on"). Open Video > Filters... while video filters are off: Tab from the last
    control reaches the line "All video filters are off (F7 or Video > Filters Enabled turns them on)." before the list; F7 there
    turns them on and the line goes. Close the program while a kind is off and start it again: the filters are on, with their own
    ticks. Then Audio > Sync Test with F9 (no longer F8): the gray frame and the beep, and the status bar's figure as in step 49.
    Report what the screen reader said for the entries, the messages and the line.

57. Direct3D 12 on the console (plan 16): Video > Renderer > Direct3D 12. The picture pauses about a second, then the status bar
    says "Renderer: Direct3D 12" and the Renderer field (the fourth field of the status bar) reads Direct3D 12. Play for a while:
    the picture and the delay should feel as on Direct3D 11. Try Video > Frame Generation > Adaptive, Always x3 and Auto (the
    probe found AMD's x2 working on Direct3D 12, so Auto and Always x2 are not greyed there). Open View >
    Preview Window: it follows to Direct3D 12. Choose Direct3D 11 again and compare. Close the program with Direct3D 12 chosen
    and start it: it starts on Direct3D 12. No box should appear; if "Direct3D 12 not used" appears, note its reason.

58. Driver frame generation with AMD Fluid Motion Frames on the console (plan 18): in AMD Software: Adrenalin Edition turn
    Fluid Motion Frames (AFMF) on for yavcu.exe (or for all games). In the program choose Video > Frame Generation > Driver: a
    box "Driver frame generation" appears once; the status bar says "Frame generation driver" and the frame generation field reads
    "Driver: fullscreen needed". Go fullscreen with Alt+Enter (or a double-click on the picture): the field reads "Driver: on"
    (the status bar is hidden in fullscreen, so look when you leave) and the program presents with VSync off. See whether the
    picture looks smoother than with Off, as AFMF does in games, and note any tearing. On these displays Windows composes
    fullscreen (the probe found no setup that goes straight to the screen), so AFMF may not engage here: if the picture looks the
    same, say so; AMD's own overlay (Alt+R, the performance monitor) may show whether AFMF runs. Escape leaves fullscreen (the field
    reads "Driver: fullscreen needed" again). Close the program with Driver chosen and start it: it starts on Driver and no box
    appears again. Report what you saw, which display it was, and what the screen reader said for the entry and the field.

59. Direct3D 10 on the console (plan 19): choose Video > Renderer > Direct3D 10 (the first entry, access key 0). The picture
    pauses about a second, then the status bar says "Renderer: Direct3D 10" and the Renderer field reads Direct3D 10. Watch the
    picture, then try Video > Frame Generation > Adaptive and Always x3, and open View > Preview Window (it follows to Direct3D 10).
    Choose Driver: the frame generation field reads "Driver: not on Direct3D 10" and the Driver entry's status tip says AMD Fluid
    Motion Frames does not work with Direct3D 10. Then choose Direct3D 11 again and compare the picture and the delay. Close the
    program with Direct3D 10 chosen and start it: it starts on Direct3D 10 and no box "Direct3D 10 not used" appears; if one does,
    note its reason.

61. Window capture on a game or a video player (plan 21): start a game in a window or in borderless fullscreen (not exclusive
    fullscreen) and choose File > Capture Source... (Ctrl+D), then Window (access key W); the game's row reads `<title> – <program>.exe`.
    Choose OK: the picture of the game appears in the program, with a yellow border around the game's window (Windows 10 draws it
    and it cannot be turned off), and the status bar's capture field names the window. A box `Window sound` appears once.
    Try a Video filter (Video > Filters...) on it, Video > Frame Generation > Adaptive, and Audio > Output Device; the game's
    sound should come through the program. Then open File > Capture Source..., untick `Include the window's sound`, choose OK, and hear
    that the program no longer plays it; tick it again. Close the game: the picture page says `The window <title> is not open;
    waiting for it.`; start the game again and the picture returns within a few seconds. Close and restart YAVCU: it reopens on the window. Choose Display (access key D) and Display 1:
    the whole display is shown. Report which game or program and how it was shown (windowed, borderless), whether any window gave
    no picture at all (programs with an overlay or launcher style, which may be the `WS_EX_NOACTIVATE` window style: say which
    program), the pointer tick, and what the screen reader said for the dialog's lists.

60. Generator quality (plan 20): with Adaptive (or x3) on the console, choose Video > Frame Generation > Flow Scale > 50 % and 25 %, and
    Performance Mode on and off (the status bar says `Flow scale 50 %` and so on): does the picture still look right in motion (small
    moving things, text)? The settings are kept and unused with Off, Auto, Always x2 and Driver (the status tips say so). Report which
    settings looked right, what broke up at 50 % and 25 % (the thin things that move), and what the screen reader said for the entries.

62. Game capture (plan 22): start a game in exclusive fullscreen and choose File > Capture Source... (Ctrl+D), then Game (access key
    G) with `Any fullscreen game`; the hook line reads `Hook: OBS Studio's signed hook (installed)` on this PC. Choose OK: the picture
    page says `Waiting for a game to go fullscreen.`, and when the game's picture is hooked it shows in the program and the status bar's
    capture field names the game's window. Try a Video filter and Video > Frame Generation > Adaptive, and listen to the game's sound
    through the program (a box `Window sound` appears once). Close the game: the page waits again; start it again and the picture
    returns (a game started after the capture takes about 8 s to hook). Then choose `A specific window:` (access key I), pick the
    game's row and choose OK: the same with a game in a window or in borderless fullscreen. Once in an online game with anti-cheat:
    check that OBS's hook is the one in use (the dialog's hook line) and that the game is not blocked or kicked. Report which games
    and which Direct3D, OpenGL or Vulkan version each used, whether any showed nothing (and whether `Use the anti-cheat
    compatibility hook` changed it), the pointer tick, the sound, and what the screen reader said for the page.

63. Preferred GPU (plan 23): choose the integrated card (Video > Preferred GPU > 2 AMD Radeon(TM) Graphics, Alt+D, P, 2), restart, check
    the picture, the sound and frame generation; then choose Automatic (Alt+D, P, A) and restart. Listen for: the question box
    `Restart now to use AMD Radeon(TM) Graphics?` (Yes restarts the program at once with the same command line, and this is the first
    real run of that path; No gives the message `The preferred GPU is used at the next start.`), and, with the program on the integrated
    card, the status bar's renderer field read by the screen reader with its description `Renderer, on the GPU AMD Radeon(TM) Graphics`
    (the tooltip reads `GPU: AMD Radeon(TM) Graphics`). Expect on the integrated card at 1080p: the picture, the scaling and the
    presenting work, but the program's own generator (Adaptive, x3, x4) takes about 68 ms per made frame there (1.7 ms on the RX 7900
    XTX), so it cannot keep up; try Always x2 (AMD's engine) and say whether it works. Report whether the program restarted by
    itself, the picture, the sound, the delay against Automatic, whether the display is connected to the other card (Known limits 1),
    and whether the access key P is acceptable or you would rather have G (Frame Generation would then change its key).

64. ReShade effects (plan 24): `SweetFX\CAS.fx` and `Deband.fx` on the console through Video > Filters...: settings reachable and read
    by the screen reader, the picture changed as expected; F7 on and off. How: Video > Filters... (Alt+D, then the Filters entry), Add,
    `ReShade effect`; Shaders folder: Browse to `C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED\reshade-shaders\Shaders`; Effect:
    open the list with Alt+Down before choosing (arrowing through the closed list compiles each effect on the way and rebuilds the
    rows each time), choose `SweetFX\CAS.fx`, then the Status (Tab to it) should read `Compiled: ...`; try `Contrast Adaptation` and
    `Sharpening intensity`; then add another filter with
    `Deband.fx` (its Banding analysis group, Weber ratio and the others); F7 off and on. Listen for: each setting's name and its
    description (the effect's tooltip) read by the screen reader, the Status read where Tab reaches it, the Preprocessor definitions
    field leaving with Tab. Report the picture with and without, any effect that did not compile (its Status), and anything the screen
    reader did not read.
    Done 2026-11-27: the owner reported that the ReShade shaders work; a copy of the shaders is at `dist\bin\64bit\shaders`
    (git-ignored), which plan 25's start folder uses for a new ReShade filter when no folder was used before.

65. Profiles (plan 25): 1. Make two profiles, for example two consoles with different devices and filters. 2. Switch between them: the
    question, the restart, and each profile coming back right. 3. Check that the window position stays. 4. Check the screen reader's
    reading of the dialogs. How: File > Profile (Alt+F, P); Save As (A), type a name, Enter; try a bad name (for example `con` or a name
    ending with a dot) and listen for the reason: it is read out in a warning box titled as the dialog, then the focus goes back to the
    field with its text selected (NVDA does not read a description change on the focused field, so this is the first try of that with the
    screen reader); change the capture device and a filter, Alt+F, P, A again for the second profile; switch with Alt+F, P, 1 or 2: the
    question `Save the changes to profile <name>?` (S, N or Escape), then the program starts again by itself with the other profile;
    check the window's place and the preview's, the filters (Video > Filters...), the device; Rename (R) and Delete (D, its question with
    No as the default). After Delete (no profile in use), choose a profile's entry: the question `Replace the current settings and
    filters with profile <name>?` (A for Save As..., R for Replace, C or Escape for Cancel, Cancel the default); try Cancel (nothing
    changes), then Save As... with a new name (that profile is made, then the chosen one loads and the program starts again). With a
    ` *` showing, try File > Exit (Alt+F, X, also Ctrl+Q) and Alt+F4: the closing question opens once the menu has closed, and Cancel
    keeps the program open. Listen for: the entries' numbers and names and the ` *`, the title read with the profile's name, the dialog's
    field label and description, the question's buttons. Report whether the program restarted by itself each time, what came back wrong
    (in particular a ` *` showing right after a restart: Known limits of plan 25, 7), and whether the texts this plan added read well
    (decision 11).

66. Deinterlacing (plan 26), with the NES or SNES on the capture device (a picture that arrives as 480i over composite or S-Video).
    How: Video > Deinterlacing (Alt+D, then D; the entries are Off O, Discard D, Retro R, Blend B, Blend 2x 2, Linear L, Linear 2x N,
    Yadif Y, Yadif 2x F, Top Field First T, Bottom Field First M). Choose Off, look at a scene with motion (a scrolling game); choose
    Retro; choose Yadif 2x. The first time a mode other than Off is chosen, the message box `Deinterlacing` opens once: say whether
    it opened exactly once (not again for the second mode, nor after a restart) and whether it read well. If the motion judders or
    steps back and forth in a 2x mode, choose Bottom Field First (Alt+D, D, M) and look again. Listen for: the menu entries and their
    ticks read by the screen reader, `Deinterlacing: Retro` on the status bar (3 seconds, not read aloud: the program makes no
    announcements). With Retro or Yadif 2x the Out figure of the status bar should show about 60 fps from a 30 fps picture (turn on
    the advanced status bar with Alt+V, A to see it); with Adaptive or Always x2 on top, the picture should still run smoothly. Also
    try File > Capture Source... with a window or a display: the submenu is greyed, and back on the capture device the choice is
    still ticked. Report which mode looks right on the console and with which field order, whether the picture is smoother with a 2x
    mode, whether the one-time box appeared once, and anything that judders or flickers. Say whether any video filter was on during
    the try (Video > Filters...; an animated one, such as a ReShade effect that uses the time or the frame count, is the case the
    final fix pass changed).

67. Clicks on the picture with Always on Top (2026-12-03). How: capture the game's window (File > Capture Source...), turn on
    View > Always on Top (Alt+V, T; the box `Always on Top` opens once: say whether it read well), put this window over the game's
    window, give the game the focus (click its window where it shows, or Alt+Tab) and play. A click over the picture should fire in
    the game and leave the focus with it, and the pointer should no longer show over the picture while the game holds the mouse.
    Then click this window's title bar or a menu: it takes the focus as before. Try this window in fullscreen over the game too
    (Alt+Enter; Alt+Tab to come back). Report whether a click on the picture ever took the focus, whether the pointer still showed,
    whether the game's own menus worked by mouse (only where the game's window is under the pointer: a click lands on the game's
    window at the pointer, not at the spot the picture shows), and whether the picture stuttered or looked different while you
    played.
    Done 2026-12-03: the owner reported that it works and does not seem to add any delay.

68. Recording (plan 27), with a game on the console. How: File > Recording Settings... (Alt+F, then G): choose a folder, the encoder
    Hardware (AMD, H.264) and High Quality, OK. Start a recording with Ctrl+R (or File > Start Recording, Alt+F, R): the box `Recording`
    opens once with the notice (say whether it opened exactly once, not again for the second start or after a restart, and whether it
    read well); the status bar gets the field `REC 0:00:00` and counts up. Play the game for a minute. Stop with Ctrl+R: the status
    message reads `Recording saved: <file name>`. Play the file back in a player and listen for sync: the sound should be in step
    with the picture (try the Sync Test key, F9, during a second recording and compare the flash and the beep in the file). Then
    the same with the encoder Software (x264), and, if you want, with Lossless. Report: whether the live view stuttered or lagged
    while recording (with Lossless the view waits up to one source frame longer: that is known), whether the file's sound is in step
    with its picture for AMD and for x264 and by how much if not, whether the AMD file plays smoothly (its B-frames are off), the file
    sizes, whether the file of the capture matches what the live view shows (its filters, its deinterlacing), the REC field and the
    messages as the screen reader reads them, and that File > Recording Settings... is grey while recording. Also try a window or
    display capture (the file is 60 fps), and changing the capture source during a recording (`Recording stopped: the capture source
    changed`, the file is finished and plays).

## Live runs of plan 7 (2026-11-15, evening)
Made by the controller (not the implementer) on the GC573 at 1080p30 with the console on, `-Display 1` (the window
opened on Paperlike103, the primary monitor, 60.00 Hz; the picture area was 1148x646, smaller than the 1080p
capture). Reports, pace traces and saved pictures are in `build\plan7\` (ignored build output): `live-*.txt` for the
branch (0c2b56b) and `live-master-*.txt` for `master` (0d4a59a, built and run right after, same conditions), each with
its `.pace.csv`, `.log` and `.png`. Each run's saved picture has a mean brightness of 45.3 to 45.6 of 255 (the morning's
had 63.1). The saved picture of one run was looked at by the controller: `build\plan7\live-always-bilinear.txt.png`,
a game in play on the console, a real picture; the others were not looked at. Pickup to screen is the live check's figure for the mean from the
engine's pickup to the monitor; "left out" is the number of in-between frames the catch-up left out in the run (runs
of 30, 45 or 60 s); "late" is the number of the frame tap's late copies.

| Run | Result | Pickup to screen | Left out | Filter in use, time per present | Late |
|---|---|---|---|---|---|
| Branch, Always, Bilinear, 60 s (`live-always-bilinear.txt`) | FAIL: pickup to screen above 58 ms and above 3 refreshes plus 5 ms (55 ms) | 59.82 ms | 41 | Bilinear, 0.150 ms | 31 |
| Branch, Always, Anime4K, 60 s (`live-always-anime4k.txt`) | PASS | 54.17 ms | 37 | Lanczos (fallback), 0.228 ms | 32 |
| Branch, Always, xBR, 45 s (`live-always-xbr.txt`) | PASS | 52.12 ms | 31 | Lanczos (fallback), 0.218 ms | 31 |
| Branch, Off, Bilinear, 30 s (`live-off-bilinear-b.txt`) | PASS | 26.96 ms | none | Bilinear, 0.026 ms | 26 |
| Branch, Always, Bilinear + CAS, 45 s (`live-always-bilinear_cas-b.txt`) | FAIL: pickup to screen above 58 ms and above 55 ms, present end to screen not below 2.5 refreshes, jitter on the screen 2.24 ms against 2 | 62.89 ms | 47 | Bilinear + CAS, 0.076 ms | 36 |
| Branch, Always, Bilinear, 60 s again (`live-always-bilinear-b.txt`) | FAIL on the jitter line only (2.08 ms on the screen against 2) | 52.57 ms | 54 | Bilinear, 0.171 ms | 31 |
| Master, Always, 60 s (`live-master-always-202701.txt`) | PASS | 53.01 ms | 41 | not printed (no filter setting) | 39 |
| Master, Off, 30 s (`live-master-off-202809.txt`) | PASS | 26.77 ms | none | not printed | 22 |
| Master, Always, 60 s (`live-master-always-202848.txt`) | FAIL on the jitter line only (2.08 ms on the screen against 2) | 52.88 ms | 53 | not printed | 32 |

Details of single runs. The first Bilinear run: the display rule fired once and did not hold, and 21 presents could not
be timed on the screen. The Bilinear + CAS run was in the compositor's 3-refresh state: a present's end to the screen
49.3 ms (33 ms is the normal figure); in that run too the display rule fired once and did not hold, and switched itself
off. "Frame tap 0 skipped" and "0 dropped by the output" in every run.

What the runs show (the figures are from the reports; the last range, 52 to 63 ms, is the one range for the evening used
everywhere in this file: it covers the seven runs with generation, 52.12 to 62.89 ms):
- (a) What was measured with generation on: `master`, 2 runs (53.01 and 52.88 ms; 41 and 53 in-between frames left
  out); the branch, 5 runs (52.12 to 62.89 ms; 31 to 54 left out). The two runs above 55 ms, 59.82 and 62.89 ms, are both
  on the branch, the 62.89 ms one with the compositor's extra refresh. The runs were not interleaved (`master` was run
  after the branch), and two of the branch's runs had Lanczos standing in for Anime4K and xBR. So the slowdown is not shown
  to be caused by plan 7, and it is not shown that the branch is equal to `master` either. What would settle it:
  interleaved Always runs with Bilinear, at least five on each build.
- (b) The capture's timing is not the cause: the pickup intervals are even (0 to 14 odd ones per run), the source is
  33.333 ms and two refreshes 33.314 ms, as in the morning.
- (c) Observations, not causes. The frame tap's copies were late in every evening run on both builds (22 to 39 per run;
  0 in the morning's runs of the same `master` code, which measured 45.8 to 47.4 ms with 0 or 1 left out). The console
  showed a game in play in the evening (mean brightness 45.3 to 45.6) and a title screen in the morning (63.1), so the
  picture and its motion differed. The generator's time per frame (the `frame generation:` line of each report) was
  1.79 to 2.28 ms in the seven evening runs with generation (1.79 and 1.87 on `master`; 1.92 to 2.28 on the branch) against
  1.41 to 1.70 ms in the morning's console-on runs of plan 6 (2.06 ms in `mister-auto-1`; that run and `mister-always-1`, 1.57 ms, were made before the display rule
  was built). Whether other programs were using the graphics card is a guess, not confirmed (other Claude sessions were
  running on this PC); the late copies, the content and the generator time all differ, and which of them matters, if any,
  is not known. What the catch-up does in that state is described under Known limits, "Frame generation with late
  frame tap copies": one in-between frame left out about every second with no lasting gain, the self-check does not
  catch it, the delay is 52 to 63 ms instead of about 46. Plan 8 made the catch-up back off when its skips repeat and the controller
  measured it again (54.4 and 54.8 ms, 44 and 92 frames left out in 2 minutes: "Live runs of plan 8" and Known limits).
- (d) None of the filters that only enlarge could be measured through the live check: the live check's window and,
  as the reports record them, both of the owner's screens are smaller than a 1080p capture (see Known limits, "Scaling
  (plan 7)"), so in "Fit the window" Anime4K and xBR fell back to Lanczos in every live run (the others were not run
  live). The design's live-check requirement "with frame generation and Anime4K: no frame dropped and the delay lines
  pass" was therefore NOT met: the two runs with Anime4K and xBR chosen ran Lanczos (both passed, which says nothing about
  Anime4K or xBR). Their cost at a
  1080p capture is not measured; owner step 41 asks for it with Scale Factor Custom 200 %. The times above are Bilinear
  (0.026 to 0.171 ms), Bilinear + CAS (0.076 ms) and Lanczos standing in for the two (0.218 and 0.228 ms), all in a
  1148x646 picture area.

Not measured, and not run: AMD FSR 1, NVIDIA Image Scaling, SGSR, Lanczos chosen directly, Integer, Nearest and Sharp
Bilinear in a live run; the filters' time at a 1080p capture; how any filter looks; the first-run check on this branch.

How to run the live check with a filter (the console on, `-Display 1`, and look at each saved picture), from
PowerShell in the repository folder:

    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 30 -FrameGen always -Display 1 -Filter anime4k -Report build\plan7\live-anime4k.txt

The report's `scaling:` line says the filter chosen, the one in use ("fallback to Lanczos: yes" when a filter that
only enlarges was replaced because the picture is drawn smaller than the capture), its graphics-card time per present
and how many presents were measured, and the filters that could not be built. It is printed, not judged. A slow run
with the end to screen near 50 ms is the compositor's 3-refresh state, or the evening's state with late frame tap copies
described above (cause not established); read the `catch-up:` and `pace:` lines and the frame tap's late copies before
blaming the filter. On this PC's screens a filter that only enlarges runs only with Scale Factor Custom at 100 % or more
or with a smaller capture resolution; the live check's argument list has no scale factor, so a live run with such a
filter still falls back to Lanczos (see Known limits, "Scaling (plan 7)").

## Live runs of plan 8 (for the controller)
The implementers did not run these; the controller did, on 2026-11-16 (figures below). They run on the GC573 with the console
on (a 20 or 30 fps game in play for the first run) and `-Display 1` (the primary), every saved picture is looked at.
From PowerShell in the repository folder:

    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Report build\plan8\live-off-60.txt
    scripts\run-check.ps1 -Mode live -Seconds 120 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Report build\plan8\live-adaptive-60.txt
    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Target 40 -Report build\plan8\live-adaptive-40.txt
    scripts\run-check.ps1 -Mode live -Seconds 120 -Device GC573 -Fps 30 -FrameGen always -Display 1 -Report build\plan8\live-always-30.txt

and the x2 run once more while the self-test runs twice in another PowerShell window (`scripts\run-check.ps1 -Mode
selftest`), as plan 6's run "with three self-tests running beside it" did, for the catch-up under load (report
`build\plan8\live-always-30-load.txt`). The Adaptive run was made again after the owner's decision of 2026-11-16 (the lower
delay), with the second command above and `-Report build\plan8\live-adaptive-60-p90.txt`. The final runs, after the final fix pass (the
build of 186f265), were the Adaptive run on the primary (`-Report build\plan8\live-adaptive-60-final.txt`) and the first
Adaptive run on the owner's 42 Hz screen:

    scripts\run-check.ps1 -Mode live -Seconds 120 -Device GC573 -Fps 60 -FrameGen adaptive -Display 2 -Report build\plan8\live-adaptive-60-d2.txt

The first run, with a 20 or 30 fps game in play, gave the `repeat figures:` distribution from which the repeat threshold was
checked (repeats at 0 or near it, new frames above the threshold). The Adaptive runs give the `adaptive:` line and, since the
final fix pass, the line after it (the frames that computed their pair's motion fields: median and largest time), the judged
lines (one frame per refresh, no frame dropped, the delay limit) and the `display:` and frame-count lines; they wait for the
generator first (about 7 s; the report says "adaptive started N s after the warm-up"). The x2 runs give the plan 6 lines and the
`catch-up` lines (how many in-between frames were left out, how many were judged again by the longer look). A slow x2 run with
the end to screen near 50 ms is the compositor's 3-refresh state or the late frame tap copies described under Known limits (read
the `catch-up:` and `pace:` lines before blaming x2). An Adaptive run prints no catch-up lines and its pacing trace has 0
records, so the report says nothing about D over time or the length of the holds: judge an Adaptive run by its `adaptive:` and
`display:` lines.

Decisions of these runs (the controller's, 2026-11-16): the Adaptive limits of the live check (plan decision 43: the mean
interval on the screen within 0.5 ms of a refresh, at least 99 % of the screen times seen, at most 1 % of the screen intervals
off one refresh, 0 frames dropped by the output, the mean pickup to screen at most the mean D plus 3 refreshes plus 5 ms, the
generator at most 8 ms) are kept: every run passed them. The repeat threshold of 2.0 levels is kept (below). Still open: the
sound's delay rule with Adaptive (D plus half a refresh; Known limits says why it probably does not reach the ear as meant), and
whether x2's audio delay should follow the composition period on the 42 Hz screen. The check judges the screen lines against
the composition rate (`CompositionRefreshHz`, which equals the panel's rate on the 60 Hz primary) and prints both rates; the
catch-up's display rule has used the composition period since the final fix pass (x2's audio delay stays on the panel's).

Figures of the controller's runs (2026-11-16, reports under `build\plan8\`, GC573, console on: a 16-bit platform game in
play, the character mostly standing on a branch, pillarboxed 4:3; the controller looked at every saved picture: each is the
game's picture, with no visible fault in the still frames; no moving picture was judged by eye). The first two Adaptive runs
were made with the live check as committed in ceb7f99 (the screen lines judged against the panel's rate; on the 60 Hz primary
they are the same as the composition rate) and, as `live-adaptive-60.txt` and `-40`, under the old rule for D (the longest
wait); the p90 run is under the owner's rule.
- `live-off-60.txt` (Display 1, the 60 Hz primary, 1080p60, Off, 60 s): PASS; screen interval 16.66 ms; pickup to screen
  46.74 ms; repeat figures: 3598 pictures compared, 2545 repeats all with a largest block figure of exactly 0, 1053 new frames
  (1052 above 32 levels, 1 between 16 and 32). The repeat threshold of 2.0 levels is kept: on this card and console the
  repeats are byte-identical and the new frames are far above it (the p90 run's figures agree: 5044 repeats all at 0, 3 new
  frames between 16 and 32 and 2153 above 32).
- `live-adaptive-60.txt` (Adaptive, default target, 120 s, the old rule): PASS; Adaptive started 5.3 s after the warm-up; the
  game's real rate 28.4 fps, shown 60.0 fps; D 94.2 ms at the end (mean 96.8 ms over the period); generator 2.846 ms per made
  frame; 6909 frames made; 109 frame times with a hitch; screen interval 16.70 ms, 0 missed; pickup to screen 132.83 ms (limit
  151.81 ms); 0 dropped by the output.
- `live-adaptive-60-p90.txt` (Adaptive, default target, 120 s, Display 1, under the owner's rule, made after 51f113b): PASS;
  Adaptive started 7.8 s after the warm-up; the game's real rate 19.3 fps, shown 60.0 fps; D 72.4 ms at the end (mean 80.5 ms
  over the period; the status bar's delay 79.99 ms); generator 2.595 ms per made frame (mean of 6731 measured; 6738 frames
  made); 158 frame times with a hitch since Adaptive started (the line's figure counts since Adaptive started, not only the
  period; 5133 repeats and 2192 new frames since it started); screen interval 16.66 ms, jitter 0.02 ms, 0 of 7205 missed; 0 of
  4095 screen intervals more than 0.5 ms off one refresh (the first live run of that line, and it counted the first 4096
  presents only: the final fix pass made it count the whole period); pickup to screen 116.86 ms against a limit of 135.53 ms
  (the mean D 80.5 plus 3 refreshes plus 5 ms); 0 dropped by the output; the frame tap 0 skipped, 163 late. Off gave 46.74
  ms in `live-off-60.txt`, so Adaptive added about 70 ms with this game; the old rule's run gave 132.83 ms, about 16 ms
  more. That is a comparison of two runs, not of one game moment: the game made 28.4 new frames a second in the old run and
  19.3 in this one, and D follows the waits between them. There are more holds than under the old rule (158 hitched frame
  times in the run against 109), as the owner's choice of a lower delay implies (Known limits, "What the lower delay costs").
- `live-adaptive-60-final.txt` (Display 1, the 60 Hz primary, 1080p60, Adaptive, default target, 120 s; the final fix pass's
  build, 186f265; the same game, the character mostly standing; the saved picture is the game's, clean): PASS; Adaptive
  started 5.0 s after the warm-up; the game's real rate 21.0 fps, shown 60.0; D 71.8 ms at the end (mean 77.5 ms); generator
  1.971 ms per made frame (mean); the frames that computed their pair's fields (the line the final fix pass added; the last 64
  of 2061, printed): median 4.327 ms, at most 4.757 ms; 153 frame times with a hitch since Adaptive started; screen interval
  16.66 ms, jitter 0.02 ms, 0 of 7204 intervals off one composition refresh (the first live run of the whole-period count);
  pickup to screen 114.21 ms against a limit of 132.46 ms.
- `live-adaptive-60-d2.txt` (Display 2, the RTK UHD, a 42 Hz panel composed at 60 Hz, 1080p60, Adaptive, default target, 120 s;
  the first Adaptive run on that screen; the saved picture is the game's, clean): PASS; Adaptive started 4.9 s after the
  warm-up; real rate 15.0 fps, shown 41.7 fps (the panel's rate, as intended: the target follows the panel); D 72.2 ms at the
  end (mean 80.3 ms); generator 2.236 ms per made frame (mean); new-pair frame times median 4.321 ms, at most 4.593 ms; 99 frame
  times with a hitch since Adaptive started; screen interval 16.66 ms (the composition's, not the panel's 23.8 ms), 0 of 7204
  off; pickup to screen 128.85 ms against a limit of 135.33 ms.
- The new-pair frame times (about 4.3 to 4.8 ms, in both runs) confirm the final review's estimate that a new pair costs 2 to 3
  times the bench's "fields plus one frame" (2.4 to 2.8 ms): they are well over the 2 ms mean over all made frames, and stay
  under the 8 ms per made frame the live check judges.
- `live-adaptive-40.txt` (Adaptive, target 40, 60 s, the old rule): PASS; real rate 25.9 fps, shown 33.1 fps against the
  target of 40; D 79.6 ms (mean 95.1 ms); generator 2.882 ms; 25 frame times with a hitch; pickup to screen 142.90 ms. The
  33.1 is most likely a snapshot (the final review's reading, not a measurement): the line prints the presents of a new
  picture in the last second only (`adaptive_shown_fps`, `frame_stats.cpp`), so one hold or one rise of D in that second lowers
  it, while `TargetFrameTimes` on a 60 Hz grid gives exactly 40 new frame times a second. Not run again under the new rule:
  owner step 43 asks for what the Gen figure reads at a target of 40.
- `live-always-30.txt` (x2, 1080p30, 120 s): PASS; pickup to screen 54.41 ms (target at most 58 ms); generator 1.79 ms;
  catch-up: 44 in-between frames left out, 3 did not hold, limit now 10 ms; 2 counted by the longer look; 67 late frame tap
  copies (the state of plan 7's evening).
- `live-always-30-load.txt` (x2 while two self-tests ran beside it, 120 s): PASS; pickup to screen 54.83 ms; 92 left out, 3
  did not hold, limit 10 ms; the display rule left 1 out and switched itself off; both self-tests passed
  (`load-selftest-1.txt`, `-2.txt`; repeat detection's `acquire()` median about 0.09 ms, at most 0.25 ms, under load). x2's
  delay did not come back to plan 6's 46 ms: 54.4 and 54.8 ms, against plan 7's evening 52 to 63 ms; the catch-up only
  leaves out fewer frames than before (44 and 92 in 2 minutes, against one a second).
- On Display 2 (the RTK UHD, 42 Hz panel, desktop composed at 60 Hz): `live-off-30-d2.txt` (Off, 1080p30, 30 s) PASS, pickup
  to screen 27.06 ms; `live-always-30-d2.txt` (x2, 60 s) PASS (x2's lines are not judged on a monitor that cannot show 60
  fps), pickup to screen 60.62 ms, screen interval 16.82 ms (the composition rate). The added 33.6 ms (in composition time)
  is nearer the panel's rule for x2's audio delay (26.8 ms) than the composition rule (19.7 ms): it stays on the panel's rate,
  open. The catch-up's display rule was on 2.5 panel periods (59.5 ms at 42 Hz, which the compositor's "one frame more"
  state of about 50 ms never reaches) and is on 2.5 composition periods since the final fix pass (not run on this screen since).
- Findings: with this game Adaptive adds about 70 ms over Off under the owner's rule (116.86 against 46.74 ms at a 60 fps
  capture; 132.83 ms under the old rule, at a different new frame rate), because D follows the wait 9 in 10 new frames arrive
  within, plus 4 ms (the standing character's picture changes irregularly, and the game made only about 19 new frames a
  second); a still or slowly changing scene raised D toward its 150 ms cap under the old rule and now holds the last picture
  instead. Nobody has judged how Adaptive looks, and no pacing trace was taken with Adaptive.

## Live runs of plan 9 (for the controller)
Run by the controller on 2026-11-16 after the merge (build of 5a3cf75, console on, a 16-bit platform game with the
character mostly standing; the owner confirmed the console was on; reports `build\plan9\live-*.txt`; every saved picture was
looked at: the game, clean, in all four):
- x3, `-Display 1` (`live-x3.txt`): FAILED on the delay line only: mean pickup to screen 140.54 ms against a limit of 134.56
  (mean D 79.6 ms; D 105.1 ms at the end). The game's real rate was 12.2 fps at the end, so the target was 36 fps, not held
  (the first live run of the branch that is not held; shown 45.5 fps, Gen "Gen 12 x3 to 46 fps 1.9 ms"); 5 of 3594 screen
  intervals off one refresh; 0 dropped; generator 1.876 ms. Cause not looked into; it passed on rerun (below), where the
  game's rate was higher and x3 was held.
- x3, `-Display 1`, rerun (`live-x3-run2.txt`): PASSED: real rate 34.0 fps, target 60.00 held, shown 59.0, Gen "Gen 34 x3,
  held to 59 fps 3.5 ms", pickup to screen 135.23 ms (limit 139.94), mean D 84.9 ms, 3 of 3596 off, 0 dropped.
- x4, `-Display 1` (`live-x4.txt`): PASSED: real rate 14.7 fps, target 60.00 not held (4 times 15), shown 60.0, Gen "Gen 15 x4
  to 60 fps 2.3 ms", pickup to screen 114.17 ms (limit 132.99), mean D 78.0 ms, 1 of 3598 off, 0 dropped; generator started
  7.6 s after the warm-up.
- x3, `-Display 2` (`live-x3-42.txt`, the 42 Hz panel composed at 60 Hz): PASSED: real rate 15.0 fps, target 42.00 held, shown
  41.7, Gen "Gen 15 x3, held to 42 fps 3.2 ms", pickup to screen 125.67 ms (limit 130.93), mean D 75.9 ms, 3 of 3596 off, 0
  dropped.
Open from these runs: the delay line with a slow game whose x3 target is not held (one failure, 6 ms over; one run only), and
the game's real rate read at the end of a run moves a lot with a mostly standing character (12.2 to 34.0 fps in the two x3
runs of the same scene). The owner checked step 48 on 2026-11-17 with Super Mario 64: "framegen made it nice and smooth"; the owner noticed the delay rise to about 40 ms with x3 and x4, as expected (which figure was not said).

What was asked of the run: the implementers do not run them; the controller does, on the GC573 with the console on (a game with motion
above 20 fps, so that x3 and x4 are held to the screen's rate; the saved picture of every run is looked at), `-Display 1`
(the owner's 60 Hz primary) and `-Display 2` (the 42 Hz panel, composed at 60 Hz). From PowerShell in the repository folder:

    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen x3 -Display 1 -Report build\plan9\live-x3.txt
    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen x4 -Display 1 -Report build\plan9\live-x4.txt
    scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 60 -FrameGen x3 -Display 2 -Report build\plan9\live-x3-42.txt

What to read: the judged lines are Adaptive's (`JudgeAdaptive`: one frame shown per refresh of the desktop's composition, at most
1 % of the screen intervals off one refresh, 0 frames dropped by the output, the mean pickup to screen at most the mean D plus 3
refreshes plus 5 ms, the generator at most 8 ms per made frame), with the `adaptive:` line's target reading "x3 (3 times the
game's rate, held to the monitor's rate)" (or x4), and, for x3 and x4 only, the `x3:` (or `x4:`) line: the target the frames
were made for (in fps), whether it was held to the monitor's rate, and the Gen figure's text (printed, not judged). The report
says "the program's own generator started N s after the warm-up" (about 7 s). `-Target` is not for x3 and x4. Read the Gen
figure against the game's real rate on the `adaptive:` line: on the 60 Hz primary the target is expected to read 60.00 and the
hold "yes" for a game above 20 fps with x3, and above 15 fps with x4; on the 42 Hz panel the shown rate is expected near 41.7
(the panel's rate), as Adaptive's was in plan 8's run.

## Live runs of plan 10 (for the controller)
Run by the controller on 2026-11-17 after the merge (the build of 133c97e, the GC573 at 1080p 60, console on, Super Mario 64
with Mario asleep, so the game's own sound is quiet; `-Display 1`, the 60 Hz primary; reports `build\plan10\live-sync-*.txt`;
every saved picture was looked at: the game). Gaps are the sound's time minus the picture's (positive: the sound late), five
tests each, 5.5 s apart; the sound device's period was 10.0 ms and its stream latency 0.0 ms in every test:
- Off (`live-sync-off.txt`, PASS): 42.3, 45.6, 48.9, 52.3, 39.9 ms; median 45.6 ms late (pickup to screen of the period: not
  printed for Off; the program's sound delay 0 ms).
- Always x2 (`live-sync-x2.txt`, FAIL on "in-between frames were presented for at least 90 % of the real frames" only: forced
  x2 of a 60 fps capture on a 60 Hz monitor cannot show the in-between frames, not plan 10's): 30.3, 33.7, 37.0, 40.3, 26.9 ms;
  median 33.7 ms late (pickup to screen 55.54 ms; the program's sound delay is x2's one refresh plus 3 ms).
- Adaptive (`live-sync-adaptive.txt`, PASS): -10.7, -7.0, -4.1, -0.6, -14.2 ms; median 7.0 ms early (D 38.5 ms, pickup to
  screen 88.91 ms).
- x3 (`live-sync-x3.txt`, PASS): 17.1, 20.7, 7.0, 10.7, 13.6 ms; median 13.6 ms late (D 39.0 ms, pickup to screen 73.76 ms).
What it says: the code reading of plan 8 (Known limits, "The sound with Adaptive": the sound 40 to 60 ms early with Adaptive)
is wrong: with Adaptive and x3 the sound is within about 15 ms of the picture. The largest gap is with frame generation off: the
sound is about 46 ms late before the device's own playback delay (a lag of the capture source's sound against its picture in
libobs, or the card's; not established). The owner's F8 on 2026-11-17 read "around 60 to 70 ms late" (mode not said; the capture
at 1080p 30 then) and the owner did not find it "terribly off sync". In every mode the five gaps climb by about 3.3 ms per test
and drop back (40, 46, 49, 52, 40 with Off): the sound's offset against the picture drifts by about 0.6 ms a second and is reset
now and then (probably libobs's sound timestamp smoothing; not established). Follow-up (1) becomes: decide with the owner whether
the program should delay the picture less or move the sound earlier with frame generation off and x2 (Audio > Sync Offset takes
negative values; whether libobs's monitor honours a negative offset was not measured), then measure again with -SyncTest.

Where the late sound came from (investigation of 2026-11-17, side branch `sync-lag-investigation`, not merged: diagnostics that
split each gap into the sound's path from the program's filter to the device's mix, the picture's path from pickup to the screen,
and how much later the card delivers a moment's sound than its picture; reports `build\plan10\diag-*.txt`): the card delivers
the sound 4 to 14 ms EARLIER than the picture, in steady 10 ms packets; libobs's monitor holds nothing at offset 0 (it holds only
above its 75 ms band: a +200 ms offset lengthened the sound's path by about 145 ms, -60 ms changed nothing, a restarted monitor
measured the same); the sound's path to the mix was 101 to 111 ms, and a plain WASAPI stream of the program's own (a diagnostic
tool, no libobs) measured the same 92 to 102 ms from writing to the loopback recording. So the lag was Windows' sound path for
the owner's output device. The PC runs Nahimic (Nahimic3, its APO and services). The owner turned the device's audio
enhancements off and Nahimic's effects off: the own stream then measured 77 to 85 ms, and the sync test with frame generation off
19, 22, 25, 28, 31 ms (median 25.3 ms late, against 45.6 before); the owner's own F8 then read "5 to 15 ms late" ("improved!").
Re-measured the same evening without enhancements (the card then delivered 30 fps although 60 was asked, so the frame-count line
failed in both runs, not plan 10's): Adaptive -9.1, -5.5, -18.8, -16.9, -13.8 ms (median 13.8 ms early), x3 -28.9, -25.8, -22.9,
-19.7, -16.8 ms (median 22.9 ms early); not like for like with the runs above (30 fps against 60). About 80 ms of Windows' path is
left with effects off; how much of it is real delay at the speakers and how much is how the loopback recording is timed is not
known without a microphone. The owner has no Razer audio device (Synapse shows no sound options). Advice for the owner and for
HANDOFF's readers: sound effects in Windows' audio chain (enhancements, Nahimic, similar) add delay that no program setting
removes; turn them off for the device used with the viewer. No program change was made for this.

What was asked of the runs (kept for the next ones): the controller runs them on the GC573 with the console on and sound playing; the PC beeps five times per run at half
volume (the run is muted otherwise, and unmutes only for the five tests). From PowerShell in the repository folder:

    scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -SyncTest -Report build\plan10\live-sync-off.txt
    scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen always -Display 1 -SyncTest -Report build\plan10\live-sync-x2.txt
    scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -SyncTest -Report build\plan10\live-sync-adaptive.txt
    scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen x3 -Display 1 -SyncTest -Report build\plan10\live-sync-x3.txt

What to read: the five `sync k:` lines (the message and the times) and the `sync:` line's median; the saved picture is the game.
Record each run's five gaps (the spread), not only the median. The heard time is when Windows mixes the sound for the device, so the
device's own playback delay (often 10 to 30 ms; the logged device period and stream latency show its size) is not in it, while the
screen time is the start of the scan-out: the figure leans toward "sound early" by about that much. If the log shows the audio monitor
failing to start (`audio_monitor_init_wasapi`), all five tests read "no beep heard": check the log before reading anything into that.
The medians go into this file; they decide plan 8's follow-up (1) (Known limits, "The sound with Adaptive": the code reading expects the
sound about 40 to 60 ms early with Adaptive and x3, and near 0 with Off and x2).

## Live runs of plan 11 (for the controller)
Run by the controller on 2026-11-18 after the merge (the build of 4007cef, the GC573 at 1080p 60, console on, `-Display 1`;
reports `build\plan11\*.txt`). The console showed its Manage Queue page (a game installing), a still menu whose picture changed
about 2 times a second (the saved picture was looked at: that menu, clean), not a game in motion as plan 9's runs asked.
- Adaptive, `shader-cache-checks` empty before the run (`live-adaptive-cold.txt`): "the program's own generator started 4.2 s
  after the warm-up" (the compile, as expected on an empty folder). FAIL on Adaptive's delay line only (mean pickup to screen
  304.86 ms; the game's real rate 2.4 fps, 0 frames made, as owner step 45 expects below 10 new frames a second).
- Adaptive again, the folder warm (`live-adaptive-warm.txt`): "started 0.0 s after the warm-up" (the spec expected near 0.1 s:
  plan 11 works on the real card). FAIL on the same delay line only (pickup to screen 381.76 ms against a limit of 81.69 ms; real
  rate 1.7 fps).
- Off (`live-off.txt`): PASS, delay 1.02 ms, pickup to screen 55.46 ms.
- First-run check (`first-run.txt`): PASS (50 checks).
- `shader-cache-checks` beside `yavcu.exe` afterwards: 18 entries, 456252 bytes; the owner's `shader-cache` (20 entries, last used
  2026-11-18 20:01 by the owner's own viewer) was not touched by the checks.
Reading of the delay failures (not proved): on a still menu Adaptive keeps showing the last new frame, and the pickup-to-screen
figure seems to count from that frame's pickup, so it grows with the time between new frames: half of 1/2.4 s (208 ms) and of
1/1.7 s (294 ms) plus Off's 55 ms give about 263 and 349 ms against 305 and 382 measured. Not plan 11's (the cache changes only
when the generator's shaders are ready). Settled by two more warm Adaptive runs with Ninja Gaiden in motion (the owner put it
on; the saved picture was looked at: the game, clean):
- `live-adaptive-warm-game.txt`: started 0.0 s after the warm-up; the delay line passed (81.01 ms, limit 84.44; real 60.0 fps,
  1621 frames made, generator 4.75 ms); FAIL on "no window of the check took the keyboard focus" only (real input 31 and 47 ms
  before; the known flake).
- `live-adaptive-warm-game2.txt`: PASS. Started 0.0 s after the warm-up; pickup to screen 62.48 ms (limit 81.90; mean D 26.9 ms),
  real 60.0 fps, shown 60.0, 1578 frames made, generator 4.54 ms; no window took the focus.
So the delay line fails on a still menu because of how the figure counts held pictures, not because of plan 11 (a check limit:
the live check's Adaptive runs need a game in motion, as plan 9's instructions already say).
Owner step 51, 2026-11-18: "seems pretty fast" (no noticeable delay choosing Adaptive; the owner's `shader-cache` was warm
from the owner's own run at about 20:00, so the cold first start was not what the owner saw).

## Live runs of plan 12 (for the controller)
Run by the controller on 2026-11-19 after the merge (the build of a967c64, the GC573 at 1080p 60, console on; the console
showed a game's still brightness menu, not a game in motion: the limit counts the captured frames, which arrive at 59.94 fps
whatever the picture does, so the rate and the counts are measured all the same; the saved pictures were looked at: that
menu, clean). Reports `build\plan12\live-limit-*.txt`. All three PASS:
- `-Display 1 -Limit 20` (`live-limit-20.txt`): shown 20.00 fps of a 59.94 fps capture; 600 presented, 1198 held back, 0
  dropped by the output, 0 skipped by the tap, 0 upstream gaps; "frames kept flowing during the enumerations" judged at the
  limit's 20 fps; no window took the focus.
- `-Display 1 -Limit 25` (`live-limit-25.txt`): shown 25.00 fps; 750 presented, 1048 held back, 0 dropped, 0 lost; present
  jitter 8.29 ms (the 2, 3, 2, 3 frame pattern of 25 on a 59.94 fps capture).
- `-Display 2 -Limit 20` (`live-limit-20-42.txt`, the 42 Hz panel): shown 20.00 fps of 59.93; 600 presented, 1198 held back,
  0 dropped; "loss at the output" judged (the limit is below the panel's 42 Hz) and passed.
What was asked of the runs (kept for the next ones): the console on, a game in motion if possible:
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Limit 20 -Report build\plan12\live-limit-20.txt`
- the same with `-Limit 25` (`build\plan12\live-limit-25.txt`; 25 on a 60 fps capture shows frames in a 2, 3, 2, 3 pattern)
- the same with `-Display 2 -Limit 20` (`build\plan12\live-limit-20-42.txt`, the 42 Hz panel).
What to read: the `frame rate limit:` line (the shown rate is within 5 % of the limit, and the check judges that); the frame-count
lines (no loss before the output or at it; the frames held back are counted as reached); the saved picture beside the report (the
game, clean). The status field must read "Limit: N fps". The check does not judge the unevenness of the gaps on the real card;
the `.pace.csv` beside the report has them.

## Live runs of plan 13 (for the controller)
First runs by the controller on 2026-11-19 after the merge (785d56a), the GC573 at 1080p 60, `-Display 1`; the card showed its
own "No Signal" picture (the console was off), a still picture (saved pictures looked at):
- `-FrameGen off -Preview` (`live-preview.txt`): PASS. Main window 1801 presented, 0 dropped, delay 8.03 ms, 0 skipped by the
  tap; preview 1801 presented, 0 dropped, 0 held back, 60.03 fps, delay 8.02 ms, 0 skipped before its output.
- `-FrameGen x3 -Preview` (`live-preview-x3.txt`): FAIL on the main window's Adaptive delay line only (mean pickup to screen
  675.52 ms against 139.77 ms): the still-picture limit of that figure (see "Live runs of plan 11": on a still picture it
  counts from the last new frame), not the preview's. The generator started 0.0 s after the warm-up (cache); main 1800
  presented, 0 dropped; preview 1800 presented, 0 dropped. To redo with a game in motion.
What is asked of the runs: the console on, a game in motion if possible, the GC573 at 1080p 60:
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Preview -Report build\plan13\live-preview.txt`
- the same with `-FrameGen x3` (`build\plan13\live-preview-x3.txt`; the graphics card makes the generator's work twice, once for each
  window, about 4.5 ms a frame each at 1080p 60 (plan 11's live runs)).
What to read: the main window's lines as usual (the frame-count lines, no loss before or at the output, the delay and, with x3, the
generator lines; they are judged as without a preview, but the second output costs the graphics card something, so compare them with
a run without `-Preview`) and the `preview:` line (`N presented, M dropped, K held back, X fps, delay Y ms, S skipped before the preview's output`: the preview presented at
least half of the main window's frames, and the check judges that; its own delay and drops are printed, not judged). The saved
picture beside the report is the main window's. The preview opens with the settings the check's window has (the first open
copies them) and closes at the end of the measuring period.

## Live runs of plan 16 (for the controller)
With the console on and a game in motion, the GC573 at 1080p 60, `-Display 1`, the saved pictures looked at. Plan 16 is built on the
branch `plan-16-direct3d-12`; the implementers did not run the live or first-run check.
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Renderer d3d12 -Report build\plan16\live-d3d12-off.txt`
- the same with `-FrameGen adaptive` (`live-d3d12-adaptive.txt`), and with `-FrameGen auto` (`live-d3d12-auto.txt`; the probe passed AMD's x2 on the
  11-on-12 device, so this run is asked for);
- the same runs with `-Renderer d3d11` the same day (`live-d3d11-off.txt`, `live-d3d11-adaptive.txt`, `live-d3d11-auto.txt`) for the comparison.
  Printed, not judged: "To screen", the pickup-to-screen delay and the generator's time on both renderers. Judged: the existing limits
  (plan 8's decision 43 for Adaptive), and the renderer line (`renderer: asked Direct3D 12, in use ...`: a fallback fails the run);
- `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan16\first-run.txt` (run 2 must restore Direct3D 12);
- on Direct3D 12, a forced graphics driver reset (`dxcap -forcetdr`, from the Windows Graphics Tools) during a live check or the
  viewer: note whether the output comes back on Direct3D 12 or stays on Direct3D 11, and the text of the box "Direct3D 12 not used"
  if it appears (Known limits says why it may stay on Direct3D 11 and blame the capture's frames; a live check then fails its
  renderer line, which is this run's finding, not a new fault).

## Live runs of plan 18 (for the controller)
With the console on and a game in motion, the GC573 at 1080p 60, `-Display 1`, the saved pictures looked at. Plan 18 is built on the
branch `plan-18-fullscreen`; the implementers did not run the live or first-run check. AFMF is turned on for yavcu.exe in AMD
Software for the Driver runs (the program cannot see whether it runs; the check judges the frames the program presents, as for Off).
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen driver -Display 1 -Renderer d3d11 -Fullscreen -Report build\plan18\live-driver-d3d11.txt`
  and the same with `-Renderer d3d12` (`live-driver-d3d12.txt`). Judged as Off: no loss before or at the output, the delay lines'
  existing limits; the report prints `fullscreen: yes`. Look at the saved picture beside the report and at AMD's overlay for AFMF.
- `-FrameGen off` windowed (`live-off-window.txt`) against `-FrameGen off -Fullscreen` (`live-off-fullscreen.txt`), both on
  `-Renderer d3d11`, and the same pair on `-Renderer d3d12` (`live-off-window-d3d12.txt`, `live-off-fullscreen-d3d12.txt`), for the
  record of "To screen" and the pickup-to-screen delay (printed, not judged; the probe says Windows composes fullscreen on these
  displays, so no saving of about one refresh is expected; if one shows, the probe's finding is wrong for the program's own swap
  chain and the fullscreen type work is worth taking up again).
- `-FrameGen adaptive -Fullscreen` (`-Renderer d3d11`, `live-adaptive-fullscreen.txt`): Adaptive in today's fullscreen, judged as
  Adaptive is in a window (its own lines); the delay and the screen intervals are printed for the record.
- With `-Fullscreen` the sync tests and the saved picture are taken after leaving fullscreen (in the window), and `-Fullscreen
  -Preview` puts the fullscreen main window over the preview.
- `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan18\first-run.txt` (run 1 chooses Direct3D 12 and Driver;
  run 2 must restore both: the line "run 2: frame generation setting driver, Driver ticked yes").

## Live runs of plan 19 (for the controller)
With the console on and a game in motion, the GC573 at 1080p 60, `-Display 1`, the saved pictures looked at. Plan 19 is built on the
branch `plan-19-direct3d-10`; the implementers did not run the live or first-run check.
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Renderer d3d10 -Report build\plan19\live-d3d10-off.txt`
  and the same with `-FrameGen adaptive` (`live-d3d10-adaptive.txt`), and the same two runs with `-Renderer d3d11` the same day
  (`live-d3d11-off.txt`, `live-d3d11-adaptive.txt`) for the comparison. Printed, not judged: "To screen", the pickup-to-screen
  delay and the generator's time on both renderers (Direct3D 10 copies the finished picture once per present, so a small rise of
  the delay and of "To screen" is expected; note its size). Judged: the existing limits (plan 8's decision 43 for Adaptive) and the
  renderer line (`renderer: asked Direct3D 10, in use ...`: a fallback fails the run).
- Watch Adaptive on Direct3D 10 above all: in the self-test's scenario "a 30 fps game in the 60 fps pattern" Direct3D 10 showed 6, 2
  and 1 intervals of two refreshes or more over three runs (53.9, 59.0 and 60.0 fps shown), where Direct3D 12 had 0 (Known limits). If the
  live Adaptive run on Direct3D 10 shows missed refreshes the Direct3D 11 run does not, that is the same effect on the real card.
- Choose Video > Renderer > Direct3D 10 in the viewer with Driver chosen: the field must read `Driver: not on Direct3D 10`.
- `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan19\first-run.txt` (unchanged by plan 19; it restores Direct3D 12).

## Live runs of plan 21 (for the controller)
A game or a video player in a window (windowed or borderless, not exclusive fullscreen) with its picture moving, a Video filter on, the
sound on, the saved pictures looked at. Plan 21 is merged (af357fc); the implementers did not run the live
or first-run check. The window's text is part of its title.
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Window <title text> -Fps 60 -FrameGen off -Display 1 -Report build\plan21\live-window-off.txt`
  and the same with `-FrameGen adaptive` (`live-window-adaptive.txt`). `-Fps` is needed with `-FrameGen` and is not used by a window.
  The report prints `window: <row text>`; the frame figures are judged as for a card, with the rate taken from the capture's
  timestamps. A window drawn at the game's own rate (a video player at 24 or 30 fps, a game at 60) gives about that many frames a
  second; a still window gives about 2.5 (the keep-alives), which the frame-count rule may judge as loss: for the record, read the
  "In" figure, the handoffs, the skipped and late counts and the saved picture, and say so if a moving window is judged short.
- A Video filter on: the check's window starts with its own temporary filters file (no filter), so a run cannot have one on by
  itself; the filter on a window capture is tried in the viewer (owner step 61) and, for the record, in a run if the controller
  has a way to preload one (none is built). Run the sync test (`-SyncTest`) with the sound on: the beep goes on the window's
  sound source, so the medians are the window's sound sync (compare Off and Adaptive; the card's figures are in "Live runs of plan
  10").
- Look at the saved picture beside each report: the window's picture at the window's client size (the yellow border Windows 10
  draws should not be in it; say if it is). A window of a program that uses `WS_EX_NOACTIVATE` may give nothing: note which.
- `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan21\first-run.txt` (unchanged by plan 21).

## Live runs of plan 23 (for the controller)
With the console on and its picture moving, the sound on, `-Display 1`. The plan's implementers did not run the live or first-run checks;
only the script's refusals were tried (`-Mode ui -Gpu 2`, `-Mode selftest -Gpu 1`, `-Mode live -Gpu ''`: all exit 4, nothing started).
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Gpu 2 -Report build\plan23\live-gpu2-adaptive.txt`
  and the same with `-Gpu 1` (`live-gpu1-adaptive.txt`) and `-Gpu 0` (`live-gpu0-adaptive.txt`): compare the `gpu:` line, the delay
  to the screen, the generator time per made frame and the sound's offset across the three. Expect `-Gpu 2` to fail the generator's time
  line (about 68 ms per made frame at 1080p on the integrated card against the 8 ms limit; Known limits 4): that is the card, report the
  figures.
- `-Gpu 2` with `-FrameGen always` (AMD's x2 on the integrated card, `live-gpu2-x2.txt`), with `-FrameGen off -Renderer d3d12` and
  `-Renderer d3d10` (`live-gpu2-d3d12.txt`, `live-gpu2-d3d10.txt`), and once by name, `-Gpu 'AMD Radeon(TM) Graphics' -FrameGen off`
  (`live-gpu-name.txt`); each with the same `-Mode live -Seconds 30 -Device GC573 -Fps 60 -Display 1` as above (the script needs `-Fps`
  and `-Display` with `-FrameGen`).
- Look at the saved picture beside each report.
- `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan23\first-run.txt` (its windows start on Automatic: no GPU notice
  expected).

## Live runs of plan 22 (for the controller)
A game in exclusive fullscreen with its picture moving (and, if possible, one in a window), the sound on, the saved pictures looked
at. Plan 22 is merged (cb40e25); the owner ran the live check with a game on 2026-11-26 and reported it good. The game is started before
the check (hooking takes about 2 s for a window that exists; at most 30 s are waited). OBS Studio must not be capturing the same game
at that moment (Known limits).
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Game '' -Fps 60 -FrameGen off -Display 1 -Report build\plan22\live-game-off.txt` and
  the same with `-FrameGen adaptive` (`live-game-adaptive.txt`). `-Game ''` is any fullscreen game; `-Game <title text>` takes the first
  window whose title contains the text. `-Fps` is needed with `-FrameGen` and is not used by a game. The report prints `game: any
  fullscreen` (or `game: <row text>`), `the game was hooked N s after the warm-up`, and at the end `game hooked at the end of the
  period: yes, title: <the game's window title>`; the frame figures are judged as for a window, with the rate taken from the
  capture's timestamps. A game drawn at its own rate gives about that many frames a second.
- Read the log's hook path: the check's log (`<report>.log`) holds `[yavcu-game-capture] hook: C:/ProgramData/obs-studio-hook/graphics-hook64.dll`
  (OBS Studio's signed hook, as installed on this PC) for a 64-bit game, and then the compatibility-hook lines of OBS's
  game-capture (`using helper (compatibility hook)`, then the capture type, for example `d3d11 shared texture capture successful`);
  say which Direct3D, OpenGL or Vulkan path the game used and whether the hook was refused (a newer major version) or the helper failed.
- Look at the saved picture beside each report: the game's picture at the window's size; and run the sync test (`-SyncTest`) with the
  sound on, as in "Live runs of plan 21" (the beep goes on the game's sound source once it is hooked; compare Off and Adaptive).
- A run of the same check with a game in a window, `-Game <title text>`, for the window mode.
- `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan22\first-run.txt` (unchanged by plan 22).

## Live runs of plan 20 (for the controller)
With the console on and its picture moving, the sound on, `-Display 1`. The plan's implementers did not run the live or first-run checks.
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Report build\plan20\live-adaptive-100.txt`,
  then the same with `-FlowScale 50` (`live-adaptive-50.txt`), `-FlowScale 25` (`live-adaptive-25.txt`) and each with `-Performance`
  (`live-adaptive-100-perf.txt`, `live-adaptive-50-perf.txt`, `live-adaptive-25-perf.txt`): compare the `adaptive:` line's generator time
  per made frame and the made frames with their pair's fields (the line that follows it) across the six; the line carries the flow scale
  and Performance Mode of the run, and `generator quality:` shows the stage has them.
- Look at the saved picture beside each report (small moving things, text) at each setting.
- One run with `-FrameGen x3 -FlowScale 25 -Performance` (`live-x3-25-perf.txt`; its `-Fps` is the card's rate).
- `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan20\first-run.txt` (unchanged by plan 20).

## Live runs of plan 24 (for the controller)
The live check has no ReShade filter of its own (it never uses the owner's `filters.json`), so the controller's part is small. The
plan's implementers did not run the live or first-run checks.
- Read the engine check's `owner's shaders` lines in the final `.\build.bat` log: which of the owner's effects compile with the pinned
  compiler, and the first error of each that does not (the figures of the last run are in the plan 24 paragraph at the top).
- One regression run with the console on and its picture moving, the sound on:
  `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Report build\plan24\live-adaptive.txt`,
  compared with plan 23's `live-gpu0-adaptive.txt` figures (the delay to the screen, the generator's time, the sound's offset): nothing
  should change, since the program draws no ReShade filter there. Look at the saved picture beside the report.
- The owner's step 64 is the ReShade filter's first run on the console (done 2026-11-27: the owner reported that the shaders work).

## Live runs of plan 25 (for the controller)
The live check does not use profiles, so the controller's part is the final `.\build.bat` log's `profiles section` lines and owner step
65; no live run is needed for this plan (nothing on the picture path changed).

## Live runs of plan 27 (for the controller)
With the console on and its picture moving, the sound on, `-Display 1` (which the script takes only with `-Fps` and `-FrameGen`). The
plan's implementers did not run the live or first-run checks, so `-Record` has never run. OBS Studio must not be running.
- `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -SyncTest -Record amd -Report build\plan27\live-record-amd.txt`,
  then the same with `-Record x264` (`live-record-x264.txt`). Read the `record:` line (the file, its frames and bytes, the encoder,
  the canvas's rate and divisor), the judged line "the recording has the capture's rate times the seconds it ran frames (within 5 %)",
  the `pace:` lines (judged as without a recording), and that no line says `record: a box was not shown:`. With `-SyncTest` the
  five sync tests run during the recording; the check does not compare the file's flash and beep (owner step 68). Look at the saved
  picture beside each report. The file is deleted after ffprobe has read it.
- One run without `-Record` for the same options (`live-no-record.txt`), to compare the `pace:` lines and the delay with the two above.
- If `record:` says `not probed, ffprobe was not found`, the program did not find `obs-studio\.deps\obs-deps-*-x64\bin\ffprobe.exe`
  above its folder (`FindFfprobe` looks up to five folders up from `dist\bin\64bit`).
- `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan27\first-run.txt` (unchanged by plan 27).

## Next plans, in order
Plan 4 was the first piece towards the video options of Lossless Scaling (the reference is
`<owner's notes>\Lossless_Scaling_3.2.2_Options_Reference.docx`).
0. The delay of frame generation: done in plan 6 for a quiet graphics card (about 20 ms added with the console on,
   target 33, measured in the morning of 2026-11-15; see Known limits). Plan 8 made the catch-up back off when its skips
   repeat every second (unit-tested on the measured pattern); the controller measured the delay under load (54.83 ms, "Live
   runs of plan 8"). Left from plan 6:
   with the frame tap's copies late (seen on the evening of the same day on `master` and on the
   branch alike; cause not established) the 4 ms rule leaves out one in-between frame about every second with no lasting
   gain, the self-check
   did not catch it ("did not hold" stayed 0 or 1) and the delay was 52 to 63 ms instead of about 46. The self-check is fixed
   in plan 8 (it judges over a longer stretch and backs off when skips repeat); left: a live
   trace taken while it happens (the plan 8 live run with two self-tests beside it measured 54.83 ms, with no trace); the self-test's median lag line fails in some runs for the same reason
   (2 of 5 on the branch, 1 of 6 on `master`). Also left: the compositor's 3-refresh state (the display rule cannot mend it; cause unknown), so if "To screen" in the advanced
   status bar stays near 60 ms with generation, run a live check and read its `catch-up:` line and
   `.pace.csv` (the "end to the screen" figure of the `pace:` line shows the state: 33 ms good, 50
   ms the compositor's extra frame); the owner's step 33; the same on another monitor. What would lower it
   further: the real frame waits one refresh behind its in-between frame by design, and the
   compositor adds one refresh to every present of a window; a fullscreen mode the driver can flip
   directly (plan 3 below) would take that one off with and without generation. A faster generator
   setting (compare Lossless Scaling's flow scale and performance mode) would win at most the
   generator's 2 ms. Also: one unexplained self-test failure in the rebuild section during
   plan 3 (0 frames in 1.5 s after a rebuild, a stop of 7.8 s), not seen again in 39 runs.
0b. The scaling filter chain is built (plan 7); Adaptive frame generation with a target frame rate and the program's own
   generator are built (plan 8). Plan 9, Fixed x3 and x4 with the program's generator, is built and merged
   into `master` (2026-11-16, 5a3cf75; see the plan 9 paragraph at the top of this file; its live runs and the owner's step 48
   are done); `main_window.cpp` and `selftest_scaling.cpp` were split in it. Next, the follow-ups below and then the next roadmap
   item. Left from the Lossless Scaling list after that: HDR, the
   preferred GPU, quality settings of the generator; LS1 and LSFG are not possible (proprietary).
   The follow-ups plan 8 leaves, in the order they matter: (1) the audio with Adaptive: measure with plan 10's sync test (live runs of plan 10), then fix the delay rule if the medians say so
   (Known limits, "The sound with Adaptive"); (2) (done in plan 11, built on `plan-11-shader-cache`, not merged: a disk cache of the compiled shaders, and a release no longer
   waits for a running compile) keep the compiled shaders across Adaptive off and on and across a rebuild (about 7 s each time before),
   and let a release abandon a running compile instead of waiting for it; (3) (done in plan 10: the line passes on the 800x600 primary) the status bar's "fits the room" line on an 800
   logical pixel screen (the `ui` line "the message fits the room the five permanent fields leave": a limit of plan 5's status
   bar, not plan 8's); (4) a frame-tap line for the `ui` check that does not fail on late copies (the known "the frame tap
   skipped no frame during the check" line); (5) a fake-presenter harness for the rebuild race of the compile-ahead and the
   generator; (6) the bench's missing content types: pixel art (printed only), CRT masks, non-rigid sprites, palette cycling;
   (7) an Adaptive pacing trace in the live check (D over time, the length of the holds, which the lower delay needs); (8) whether x2's audio delay should follow the panel's or the composition rate.
1. Third-party plugin loading (`%ProgramData%\obs-studio\plugins` and the legacy `obs-plugins\64bit` layout) is done in plan 14,
   merged into `master` on 2026-11-20 (see the plan 14 paragraph at the top). Plan 15, the filter windows for
   video and audio (Video > Filters... and Audio > Filters..., with OBS's own properties panel for each filter), is done on the
   branch `plan-15-filter-windows`, merged into `master` on 2026-11-20 (see its paragraph at the top; owner step 55). Next is the next roadmap item, the source
   saved in OBS's own format. The plugins that need the OBS main window are not kept out: they load, and the frontend API gives
   them empty answers; one that crashes on that is caught by plan 14's guard.
2. Plan 16, the Direct3D 12 renderer, is merged into `master` (2026-11-21, 41a2d7c; see its paragraph at the top and
   owner step 57). The owner decided on 2026-11-20 that Direct3D 12 comes first, before Direct3D 10 and the fullscreen mode. The
   order that follows: plan 17, AMD's Direct3D 12 engine, only if the probe had found AMD's x2 failing on the 11-on-12 device (it
   passed on the owner's card, so plan 17 is dropped unless a live run or the owner's step 57 shows otherwise); plan 18,
   Driver frame generation, is merged into `master` (2026-11-21, 287d8eb; Driver only; owner step 58; the fullscreen
   type, exclusive fullscreen and a fullscreen output window were dropped after the probe found no setup that goes straight to the
   screen on either display, cause unknown; see its paragraph at the top and `docs/notes/fullscreen-probe-results.md`); plan 19,
   Direct3D 10 presenting what Direct3D 11 drew, is merged into `master` (2026-11-21, cb8f1b7; owner step 59; see its
   paragraph at the top), which completes the renderer order the owner chose on 2026-11-20. Still open from the old
   list: a shared fence for the Direct3D 11 to 12 synchronisation (it would also remove FrameTap's on-time wait), FRC on a native
   Direct3D 12 device.
3. The driver-assisted mode is built as plan 18's Driver entry. Left: a fullscreen that presents straight to the screen with a
   fullscreen type (Borderless or Exclusive in Video > Fullscreen Type; dropped in plan 18, its design is in the plan 18 spec and
   would need a cause for the probe's findings first), an Options dialog (VSync is in the Video menu now), NVIDIA NvOFFRUC and
   detecting AFMF (AMD's ADLX SDK).
4. Plan 21, window and display capture with Windows Graphics Capture and the window's application audio, is merged into `master`
   (2026-11-22, af357fc; see its paragraph at the top; owner step 61; live runs asked for in "Live runs of plan 21"). Plan 22, game
   capture (OBS's own game capture with the installed signed hook first and the build's own as the fallback, Any fullscreen game and
   A specific window), is merged into `master` (2026-11-26, cb40e25; see its paragraph at the top; owner step 62); the owner ran the live
   check with a game on 2026-11-26 and reported it good. Plan 20 (the generator's Flow Scale and Performance Mode: spec
   `docs/superpowers/specs/2026-11-22-generator-quality-settings-design.md`) is merged into `master`
   (2026-11-26, f396788; its live runs in "Live runs of plan 20" and owner step 60 are open). Plan 23, the preferred GPU, is merged into
   `master` (2026-11-26, dd3bbd7; see its paragraph at the top; its live runs in "Live runs of plan 23" and owner step 63);
   with it the Lossless Scaling list the owner chose is done apart from HDR (skipped: the owner's e-ink displays cannot show it) and
   what is impossible (LS1 and LSFG, proprietary). Plan 24, ReShade effects as a video filter (spec
   `docs/superpowers/specs/2026-11-26-reshade-filter-design.md`), was merged into `master` on 2026-11-27 (see its
   paragraph at the top; its controller lines in "Live runs of plan 24"; owner step 64 is done, the owner reported on 2026-11-27 that
   the shaders work). Plan 25, profiles (spec `docs/superpowers/specs/2026-11-27-profiles-design.md`: named sets of the settings and
   filters, ReShade filters included through `filters.json`), was merged into `master` on 2026-11-27 (see its
   paragraph at the top; owner step 65; "Live runs of plan 25"). Open from its spec's "Not in this plan": shortcut keys for profiles and
   a profile on the command line; import, export and sharing parts of profiles; a profile applied without a restart. Live runs and
   owner steps still open: plans 16 (57), 18 (58), 19 (59), 20 (60), 21 (61), 22 (62) and 23 (63); the live runs of plan 25. Also open: the access
   key of Preferred GPU if the owner wants G (decision 2); a keyboard check of the whole menu bar (raised in plan 20's review); a
   shared fence for Direct3D 11 to 12 and FRC on a native Direct3D 12 device; a fullscreen that presents straight to the screen; the
   plan 8 follow-ups list as it stands; for ReShade: effects after scaling or frame generation, presets, a depth buffer from game
   capture.
5. Plan 26, deinterlacing for capture devices (spec `docs/superpowers/specs/2026-12-02-deinterlacing-design.md`: Video >
   Deinterlacing with OBS's eight modes and the field order, libobs's own deinterlacers on the device's source, a frame tap that
   hands on the second field of a two-field mode), is built on the branch `plan-26-deinterlacing` (from `master` at 1601b23, tasks 1
   to 5 and the final review's fix pass committed) and was fast-forward merged into `master` on 2026-12-02 (see its paragraph at
   the top; owner step 66; no live run was made, so nothing is seen on a console yet). Open
   from its spec's "Not in this plan": telling interlaced from progressive signals automatically; deinterlacing for window, display
   or game capture; inverse telecine (24 fps film inside 60i video); a separate setting per window; a live-check option.
6. Plan 27, recording (spec `docs/superpowers/specs/2026-12-05-recording-design.md`: File > Start Recording and Recording Settings
   with OBS's Simple mode encoders, formats and qualities, an Advanced quality with the encoder's own panel, the capture with its
   filters recorded at its own size and frame rate, the sound forwarded to the recording), is built on the branch `plan-27-recording`
   (from `master` at 09170c1, tasks 1 to 7 committed; see its paragraph at the top; owner step 68; the controller's live runs in
   "Live runs of plan 27"); not merged. Recording is done. Streaming and the replay buffer are not planned. Open from its spec's "Not
   included": pause, split files, more audio tracks, recording the shown picture, OBS's settings import.
Also open for the next plan that touches the checks: a picture rule that tells the card's "No
Signal" screen from a console picture (for example recognising that picture, or asking the capture
plugin for the signal state; "two pictures some seconds apart must differ" would fail on a still
menu), and ending a live check when its window is closed.
