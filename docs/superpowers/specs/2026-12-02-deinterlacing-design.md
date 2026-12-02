# Deinterlacing: design

Date: 2026-12-02. Plan 26. The owner asked for deinterlacing for old consoles such as the NES and the SNES. Their 240p picture
usually reaches the PC through a capture device as 480i over composite or S-Video. Design approved by the owner on
2026-12-02 (approach A: libobs's own deinterlacers, with a frame tap that knows about fields).

## Decisions (owner, 2026-12-02)
1. All eight of OBS's modes (Discard, Retro, Blend, Blend 2x, Linear, Linear 2x, Yadif, Yadif 2x), plus Off, and the field
   order (top or bottom field first).
2. libobs's own deinterlacing on the capture device's source (approach A). Not the window capture comparison alone (approach B:
   canvas times, keep-alives) and not the program's own deinterlacer in the output stage (approach C).
3. In the main window's Video menu only: deinterlacing belongs to the source, so the preview shows the same picture.

## What the owner gets
- **Video > `&Deinterlacing`** (object name `deinterlaceMenu`), directly before `&Crop...`. Its status tip:
  `Turn an interlaced picture (480i, 576i) into whole pictures, as old consoles send over composite or S-Video. Capture
  devices only.`
  - One exclusive group of modes. Each entry is followed by its object name and its status tip:
    - `&Off` (`deinterlaceOff`): `No deinterlacing: the picture as the device sends it.`
    - `&Discard` (`deinterlaceDiscard`): `One field of each frame, its lines doubled: sharp, half the vertical detail.`
    - `&Retro` (`deinterlaceRetro`): `Each field as its own sharp picture, twice the frame rate: for old consoles.`
    - `&Blend` (`deinterlaceBlend`): `The two fields of each frame blended into one picture.`
    - `Blend &2x` (`deinterlaceBlend2x`): `Each field blended with the one before it, twice the frame rate.`
    - `&Linear` (`deinterlaceLinear`): `One field of each frame, the missing lines filled in between its own.`
    - `Li&near 2x` (`deinterlaceLinear2x`): `Each field with its missing lines filled in, twice the frame rate.`
    - `&Yadif` (`deinterlaceYadif`): `The missing lines filled in from both fields and their motion: smooth, for real
      interlaced video.`
    - `Yadi&f 2x` (`deinterlaceYadif2x`): `Yadif with each field as its own picture, twice the frame rate.`
  - A separator, then a second exclusive group:
    - `&Top Field First` (`fieldOrderTop`): `The field with the first line comes first in time, as with most capture
      devices.`
    - `Botto&m Field First` (`fieldOrderBottom`): `The other field comes first in time: try it when motion judders.`
  - The ticks show the saved choice. The defaults are Off and Top Field First.
- **Capture devices only.** With window, display or game capture the submenu is disabled; the setting is kept and applies again
  when a capture device is chosen. The test pattern counts as a capture device.
- **Feedback:** a choice shows the usual status bar message, `Deinterlacing: <mode>` (for example `Deinterlacing: Retro`) or
  `Field order: top first` and `Field order: bottom first`.
- **The one-time notice** (the owner's rule for caveats): the first time a mode other than Off is chosen, a message box titled
  `Deinterlacing` says: `Deinterlacing is for a capture device that sends an interlaced picture (480i or 576i), as old consoles
  do over composite or S-Video. On a progressive picture it lowers the detail. The 2x modes show each field as its own picture,
  so 30 frames a second become 60. This message is shown once.` It follows the other notices: it waits while a menu or a box
  is open, it belongs to the program's active window, and a check's window records it instead of opening it.
- **With frame generation:** a 2x mode gives a 60 fps picture, and Adaptive, x2, x3 and x4 work from it as from any 60 fps
  source.

## Settings
- `[capture] deinterlace`: `off`, `discard`, `retro`, `blend`, `blend_2x`, `linear`, `linear_2x`, `yadif` or `yadif_2x`;
  default `off`. An unknown value reads as `off` with a warning, as other keys do.
- `[capture] deinterlace_field_order`: `top` or `bottom`; default `top`. An unknown value reads as `top` with a warning.
- `[capture] deinterlace_notice_shown`: `true` or `false`; default `false`. Like every `*_notice_shown` key it is this PC's own, so it
  is not in a profile.
- `deinterlace` and `deinterlace_field_order` are profile keys: a profile for a console keeps its own choice.
- The header comment of `yavcu.ini` lists the two keys with their values.

## How it works
- **core/deinterlace** (new, `src/core/deinterlace.h` and `.cpp`): `enum class DeinterlaceMode` (Off, Discard, Retro, Blend,
  Blend2x, Linear, Linear2x, Yadif, Yadif2x) and `enum class FieldOrder` (Top, Bottom). It also has their `yavcu.ini` values and
  parsers, their names for the status bar messages, and `IsTwoFieldMode(mode)` (true for Retro, Blend 2x, Linear 2x and Yadif
  2x). It has no libobs dependency.
- **Settings:** `Settings::deinterlace` and `Settings::field_order`, read, written and checked like the other `[capture]` keys,
  plus `Settings::deinterlace_notice_shown`.
- **Engine:** `Engine::setDeinterlace(DeinterlaceMode, FieldOrder)` stores the choice. It applies the choice to the current
  source when that source is a capture device or the test pattern (`obs_source_set_deinterlace_mode` and
  `obs_source_set_deinterlace_field_order`, the libobs values mapped one to one). Every capture device or test pattern source
  the engine makes later gets it as soon as it is made. Window, display and game capture sources are never given a mode. The
  engine also tells the frame tap whether the mode is a two-field mode (`FrameTap::setTwoFields(bool)`, any thread).
- **The frame tap.** It is written today on the assumption that deinterlacing is never on (`frame_tap.cpp`, the comment above
  `TapFilterVideo`). Two changes:
  1. *No double counting.* With deinterlacing on, libobs also passes the async filter the frame it keeps as the previous
     picture of a pair (`async_tick` in `obs-source.c` filters `prev_async_frame` before `cur_async_frame`). libobs marks that
     frame itself: `obs_source_frame::prev_frame` is true for it. `TapFilterVideo` hands such a frame on without a pickup. It is
     then not counted as a frame, and the gap estimator sees the same gaps it sees today.
  2. *The second field (two-field modes).* libobs shows a frame's second field about half a frame interval after its first
     (`deinterlace_render`: `frame2` from `deinterlace_frame_ts + deinterlace_offset + deinterlace_half_duration`). The exact
     moment is not exposed, so the tap watches for it instead of predicting it. While two fields are on and a frame of the
     source has been picked up, the rendered callback makes a pickup at each frame of the canvas (120 a second) until the next
     frame of the source. Each such pickup is compared on the graphics card with the newest frame handed on or on its way (the
     comparison of Task 2b, plan 21). Only a changed one is published: that change is the second field. Its capture time is the
     source frame's own time plus half the interval between the last two source frames (the learned interval when that is not
     known yet). No keep-alive applies to these pickups: the source's own frames go out uncompared as today. When both fields
     are equal (a still scene, or a game that draws at 30 fps), nothing more goes out, as with any repeated frame.
  - One-field modes (Discard, Blend, Linear, Yadif) still give one picture per source frame, so only change 1 applies to them.
  - The sync test's gray frame still replaces the first field of the frame at the beep. The second field that follows is the
    canvas again, which is how the test sees the next frame today.
- **The window:** `MainWindow` builds the submenu, keeps its ticks in step with the settings, disables it while the capture
  kind is not a capture device, calls `Engine::setDeinterlace` at the start and on each choice, saves, shows the status bar
  message and queues the one-time notice.

## Checks
- **Unit tests** (`tests/test_deinterlace.cpp`, and `tests/test_settings.cpp`): every mode's and field order's `yavcu.ini`
  value reads back; unknown values give Off and Top with a warning; the defaults; `IsTwoFieldMode`; the three keys round-trip
  through `SettingsText` and `SettingsFromText`; the notice key is a PC key and the other two are profile keys (`IsPcKey`).
- **The test pattern** gets an `interlaced` setting (checks only). Each frame weaves two fields, the even lines with the moving
  bar at its place for the frame's time and the odd lines with it half a step further. A correct two-field mode therefore
  shows two different pictures per frame, with the bar moving forward in each. The wrong field order shows it stepping back
  and forth.
- **The engine check** (with the interlaced test pattern at 30 fps):
  - Off: one published frame per source frame, as today.
  - Each one-field mode: one published frame per source frame (within one), no frame with `prev_frame` counted, and no more
    cancellations or upstream gaps than with Off.
  - Each two-field mode: published frames about twice the source frames (at least 1.8 times). Each second field's capture
    time is half an interval after its frame's, within 2 ms. A first and a second field differ.
  - Retro with the top field first: the bar's place, read from the published frames, moves forward in every step. With the
    bottom field first it does not.
  - The sync mark still lands on the first frame at or after the beep with Retro.
- **The ui check:**
  - The submenu, its object names, entries, access keys, exclusive groups and status tips.
  - A choice ticks itself, is saved and reaches the engine (a check accessor reads the source's libobs mode back).
  - The submenu is disabled with window capture and enabled again with the test pattern.
  - (That the two keys are a profile's and the notice key is the PC's is checked by the unit tests: `IsPcKey` and `ProfileText`.)
  - The one-time notice is recorded once (not opened in a check) and its flag is saved.
  - With Retro on the 30 fps interlaced pattern, the output presents about 60 frames a second (at least 54).
- The checks are silent and stay in the background, as all of them do.

## Known limits
- The second field's time is computed from the source's own frame times, not read from libobs. libobs's own switch moment can
  differ by up to half a canvas frame, which only shifts when the comparison sees it, not the time given to the frame.
- A two-field mode on a still picture hands on no second fields. The rate the status bar shows is then the source's own until
  the picture moves, as with a game that repeats frames today.
- Deinterlacing a progressive picture lowers its detail. The program cannot tell an interlaced signal from a progressive one,
  so the one-time notice says it.

## Not in this plan
- Telling interlaced from progressive signals automatically.
- Deinterlacing for window, display or game capture.
- Inverse telecine (24 fps film inside 60i video).
- A separate setting per window.
- A live-check option; the owner's step tries the modes on a real console instead.

## The owner's step afterwards
With the NES or SNES on the capture device: Video > Deinterlacing > Off, then Retro, then Yadif 2x. If motion judders, try
Bottom Field First. Say which looks right.
