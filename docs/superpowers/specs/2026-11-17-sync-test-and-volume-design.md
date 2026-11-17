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
  - "Sync test: the frame was not shown" when the gray frame is dropped or its time on the screen was not measured within
    2.5 s.
  - "Sync test: the source has no sound" when no sound came from the source within 2.5 s (no beep could be added).
  - "Sync test: no picture" when no capture runs (the test does not run).
  - A second F8 while a test runs is ignored.
- The advanced status bar gets a figure "Sync -12 ms" (sound minus picture: negative = sound early; "Sync --" before the
  first test of the run), the last figure of the bar (after Filter, so the checks that read the figures by position keep
  their places).
- F8 can be changed or cleared in File > Settings..., with the screenshot keys (`yavcu.ini` `[keys] sync_test`, default
  `F8`); a key already used by another of these actions is refused as the screenshot keys are now.
- **Status bar volume control**, on the right of the bottom row, just before the five permanent fields (Out, Frame gen,
  renderer, Delay, Dropped). It is a normal status bar widget, not a permanent one: while a 3-second message shows, it
  gives its room to the message as the capture field does (a permanent control would leave no room for messages on the
  800 logical pixel screen). It never hides while it has the keyboard focus: a message asked for then (Ctrl+Up, Ctrl+M) is
  not shown on the status bar, because the focused control shows the change itself.
  - A mute button (a speaker icon; a crossed-out speaker when muted): clicking toggles mute, as Ctrl+M and Audio > Mute do.
    Accessible name "Mute", a toggle button (pressed when muted).
  - A slider about 100 logical pixels wide, 0 to 100 %: arrow keys 1, Page Up/Down 5, Home/End 0 and 100. Accessible name
    "Volume", its value 0 to 100.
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
- F8 arms a mark. Libobs filters a source's sound when it arrives but its video only when a frame is chosen for the screen
  (later), so the beep is placed first, ahead: the next sound packet the filter sees (timestamp A) sets the beep's time
  B = A + 150 ms. The first video frame whose timestamp T is at least B is replaced by a solid gray frame (48, 48, 48) of
  the same size (the tap clears its ring slot instead of copying the canvas) and carries a mark flag
  (`FrameMessage::sync_mark`) to the output stage. T - B is 0 to one frame interval and is taken out of the gap (below). A full-frame change is a scene cut for the program's generator, so it does
  not blend the gray into the frames it makes; where it is not one (a scene that is already near that gray), only what is
  seen differs: the seen time comes from the flag, not from the pixels.
- The beep: a 2 kHz sine, 50 ms, 5 ms fade in and out, at -6 dBFS, added to the source's audio from the sample whose time
  is B (in libobs's timestamps, before the sync offset; the video and sound timestamps of one source share a clock). With the test pattern's own audio source the same filter adds it.
- The beep therefore passes through the program's volume and mute, libobs's sync offset and the WASAPI monitor exactly as
  the game's sound does. With AMD's x2 and the program's generator alike, the gray frame passes the generator as a real
  frame.

### The seen time
- The output stage, at the first present that shows the marked frame or a moment after it (in every mode: the present's
  pickup time is at least the marked frame's), records that present's count and then its screen time from the screen timing it
  already keeps for "pickup to screen" (`SyncQPCTime` of the present's frame statistics; QPC). While a test waits, the stage
  asks for the screen times every 2 ms even when display timing is off; only an exact match of the present count counts.

### The heard time
- From F8 for 2.5 s, a WASAPI loopback capture of the monitoring device chosen in Audio > Output Device (the default
  device when none is chosen) records what the program and every other program play.
- The beep's start is found with a 2 kHz detector (Goertzel over 2 ms windows every 1 ms): the tone counts when its 2 kHz
  amplitude stays above 3 times the largest 2 kHz amplitude of the recording's first 100 ms (and above 0.005) for at least
  30 ms; its start is the centre of the first window, going back from there, whose amplitude is at least half the tone's
  peak, minus 2.5 ms (half the fade). Accurate to 1 ms. The heard time is the QPC time of that sample, from the loopback buffer's QPC
  position plus the sample's offset.
- The gap is (heard time - seen time) + (T - B): positive means the sound is late.

### Limit
- Both times are taken before the hardware: the screen time is when the frame is scanned out, the heard time when the
  sound is mixed for the device. The monitor's processing and the speakers' or receiver's latency are not in the figure;
  a TV in a slow picture mode makes the real picture later than measured.

### The live check
- `run-check.ps1 -Mode live ... -SyncTest` (the program's argument `--sync-test`, the last argument): after the
  measuring period (so the judged lines are not touched), the check unmutes at 50 % volume (the checks are muted
  otherwise), makes 5 marks 3 s apart, mutes again, and writes each gap and their median on `sync:` lines (printed, not
  judged). Runs in every `-FrameGen` mode. The owner hears 5 beeps.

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
- Unit: the detector finds the beep's start within 1 ms alone, mixed with loud noise, mixed with music that has
  2 kHz in it, and split across two buffers; it finds nothing when the beep is absent; the gap and the messages (early,
  late, in step, no beep, muted, no picture, not shown); the volume and mute state shared by the slider, button, menu and
  `yavcu.ini`; the `[keys] sync_test` value (default, cleared, a clash with a screenshot key).
- Engine check: a mark on the test pattern with sound sets B and T (T - B from 0 to one frame interval) and publishes one
  message with `sync_mark`; a second arm while one is pending is ignored.
- Self-test (test pattern with sound): with frame generation off the marked frame's picture is gray (48 within 3); the
  marked frame's screen time is recorded in Off, x2, Adaptive and x3, with T - B from 0 to one frame interval. (The heard
  time is not measured in the self-test: its sound device may not open on this PC; the live check measures it.)
- UI check: both controls exist with their names and roles; Tab reaches them and Escape returns to the picture; the
  slider, menu and Ctrl+Up/Down keep in step and the slider shows no message; the button and Ctrl+M agree; Sync Test is in
  the Audio menu with T and F8; "fits the room" passes on the 800x600 primary with the controls present; the Sync figure
  is on the advanced bar.
- Live (the controller's, GC573, console on, `-Display 1`): `-SyncTest` with Off, Always x2, Adaptive and x3; the medians
  go in HANDOFF and decide the follow-up.
- The owner: F8 in a game with each mode, reading the message (owner steps in HANDOFF).
