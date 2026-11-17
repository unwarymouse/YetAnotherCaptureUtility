# Sync test (F8) and the status bar's volume control: design

Date: 2026-11-17. Plan 10. Two owner requests of 2026-11-17:

1. Plan 8's first follow-up, the sound with Adaptive. A reading of the code (HANDOFF, Known limits, "The sound with
   Adaptive") says libobs's audio monitor applies the program's sync offset only beyond a 75 ms band, so the sound would
   lead the picture by about 40 to 60 ms with Adaptive, x3 and x4. The owner played Super Mario 64 with x3 and x4 on
   2026-11-17 and said the sound "fit" (screenshot: Delay 44.1 ms, Audio +98 ms, Gen 28 x4, held to 60 fps). The owner
   chose to measure it, with the test on F8 "so I can manually test it later"; no fix of the sound delay in this plan:
   the numbers decide whether a fix plan follows.
2. "A volume slider in the status bar": the owner chose a mute button followed by a slider.

## What the owner gets
- **F8, Audio > Sync &Test**: the next captured frame is shown as a solid dark gray frame and a short beep is mixed into
  the captured sound at that frame's time; both go the normal way (the output stage, frame generation in every mode, the
  program's sound delay and libobs's audio monitor). The program measures when the gray frame reached the screen and when
  the beep left the sound device, and shows the gap on the status bar:
  - "Sound 12 ms early" (the beep left before the frame reached the screen), "Sound 8 ms late", "Sound and picture in
    step" (within 2 ms).
  - "Sync test: no beep heard (muted, volume 0, or another sound device)" when the beep is not found within 1 s.
  - "Sync test: unmute the sound first" when muted (the test does not run).
  - "Sync test: the frame was not shown" when the gray frame is dropped or does not reach the screen within 1 s.
  - "Sync test: no picture" when no capture runs (the test does not run).
  - A second F8 while a test runs is ignored.
- The advanced status bar gets a figure "Sync -12 ms" (sound minus picture: negative = sound early; "Sync --" before the
  first test of the run), after the Audio figure.
- F8 can be changed or cleared in File > Settings..., with the screenshot keys (`yavcu.ini` `[keys] sync_test`, default
  `F8`); a key already used by another of these actions is refused as the screenshot keys are now.
- **Status bar volume control**, at the right end of the bottom row, after the permanent fields:
  - A mute button (a speaker icon; a crossed-out speaker when muted): clicking toggles mute, as Ctrl+M and Audio > Mute do.
    Accessible name "Mute", a toggle button (pressed when muted).
  - A slider about 100 logical pixels wide, 0 to 100 %: arrow keys 1, Page Up/Down 5, Home/End 0 and 100. Accessible name
    "Volume", its value read as a percentage.
  - Both are reachable with Tab from the picture; Escape on either returns the focus to the picture.
  - Moving the slider shows no status message (the slider shows its value); Ctrl+Up/Down and the menu keep their
    "Volume 95 %" message and move the slider. The button, Ctrl+M and the menu's tick always agree.
  - The value is the existing `[audio] volume` and `muted` of `yavcu.ini`; nothing new is saved.
  - In fullscreen they are hidden with the status bar.
  - On a narrow window the capture field gives up its room first (cut with "…"), as it does for messages now. The UI
    check's line "the message fits the room the five permanent fields leave" (which fails when the check's window opens on
    the 800x600 primary) is made to pass there with the controls present.

## How it works
### The mark (frame tap filter)
- The frame tap (`src/engine/frame_tap.cpp`, a hidden libobs filter on the capture source) also becomes an audio filter
  (`filter_audio`, `OBS_SOURCE_AUDIO`); audio passes through unchanged except while a beep is due.
- F8 arms a mark. The tap's next video frame (timestamp T) is replaced by a solid gray frame (48, 48, 48) of the same size
  and carries a mark flag to the output stage. A full-frame change is a scene cut for the program's generator, so it does
  not blend the gray into the frames it makes; where it is not one (a scene that is already near that gray), only what is
  seen differs: the seen time comes from the flag, not from the pixels.
- The beep: a 2 kHz sine, 50 ms, 5 ms fade in and out, at -6 dBFS, added to the source's audio from the sample whose time
  is T (in libobs's timestamps, before the sync offset). With the test pattern's own audio source the same filter adds it.
- The beep therefore passes through the program's volume and mute, libobs's sync offset and the WASAPI monitor exactly as
  the game's sound does. With AMD's x2 and the program's generator alike, the gray frame passes the generator as a real
  frame.

### The seen time
- The output stage, when it presents the marked real frame, records that present's screen time from the screen timing it
  already keeps for "pickup to screen" (`SyncQPCTime` of the present's frame statistics; QPC). If the marked frame is
  dropped or never reaches the screen within 1 s, the test reports "Sync test: the frame was not shown".

### The heard time
- From F8 for 1 s, a WASAPI loopback capture of the monitoring device chosen in Audio > Output Device (the default
  device when none is chosen) records what the program and every other program play.
- The beep's start is found with a 2 kHz detector (Goertzel over 2 ms windows, the start refined to the sample where the
  2 kHz level first crosses half its peak): the tone counts when its level stays above 8 times the level of 2 kHz in the
  200 ms before F8, for at least 30 ms. The heard time is the QPC time of that sample, from the loopback buffer's QPC
  position plus the sample's offset.
- The gap is heard time minus seen time.

### Limit
- Both times are taken before the hardware: the screen time is when the frame is scanned out, the heard time when the
  sound is mixed for the device. The monitor's processing and the speakers' or receiver's latency are not in the figure;
  a TV in a slow picture mode makes the real picture later than measured.

### The live check
- `run-check.ps1 -Mode live ... -SyncTest` (the program's argument `--sync-test`, after the existing ones): during the
  measuring period the check makes 5 marks, 8 s apart, and writes each gap and their median on a `sync:` line (printed,
  not judged). Runs in every `-FrameGen` mode.

## Code layout
- `src/core/tone_detect.{h,cpp}`: the beep's samples and the detector (pure functions; unit-tested).
- `src/core/sync_test.{h,cpp}`: the gap and the message texts; the state of a test (armed, frame seen, beep heard,
  timed out).
- `src/engine/loopback_capture.{h,cpp}`: the WASAPI loopback recording for 1 s with QPC times.
- `src/engine/frame_tap.cpp`: the mark (gray frame, flag) and the beep (audio filter).
- `src/output/output_stage.{h,cpp}`: the marked frame's screen time.
- `src/ui/main_window_audio.cpp` (new; the Audio menu's actions move here from `main_window_menus.cpp`, which is 340
  lines): Sync Test, the volume controls and their sync with the menu.
- `src/ui/volume_control.{h,cpp}`: the button and the slider as one widget.

## Testing
- Unit: the detector finds the beep's start within 0.5 ms alone, mixed with loud noise, mixed with music that has
  2 kHz in it, and split across two buffers; it finds nothing when the beep is absent; the gap and the messages (early,
  late, in step, no beep, muted, no picture, not shown); the volume and mute state shared by the slider, button, menu and
  `yavcu.ini`; the `[keys] sync_test` value (default, cleared, a clash with a screenshot key).
- Self-test (test pattern): F8 marks exactly one frame and it is gray; the beep is in the source's audio at that frame's
  timestamp (read from the filter's output, not the speakers: 0 ms apart within one sample); the marked frame's screen
  time is recorded in Off, x2, Adaptive and x3; a second F8 during a test is ignored.
- UI check: both controls exist with their names and roles; Tab reaches them and Escape returns to the picture; the
  slider, menu and Ctrl+Up/Down keep in step and the slider shows no message; the button and Ctrl+M agree; Sync Test is in
  the Audio menu with T and F8; "fits the room" passes on the 800x600 primary with the controls present; the Sync figure
  is on the advanced bar.
- Live (the controller's, GC573, console on, `-Display 1`): `-SyncTest` with Off, Always x2, Adaptive and x3; the medians
  go in HANDOFF and decide the follow-up.
- The owner: F8 in a game with each mode, reading the message (owner steps in HANDOFF).
