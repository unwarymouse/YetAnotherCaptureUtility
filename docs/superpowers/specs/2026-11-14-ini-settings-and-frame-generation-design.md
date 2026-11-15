# Settings in an .ini, preferred display, and Built-in frame generation

Date: 2026-11-14. Extends `2026-11-14-yavcu-design.md` (section 5.5 sync, section 7 targets, plan 2 of
section "Plans"). Two pieces, each with its own plan, built and checked in this order.

## Piece A: settings in `yavcu.ini`, preferred display

### Settings file
- `yavcu.ini` sits in the same folder as `yavcu.exe` (`dist\bin\64bit`). It replaces
  `%APPDATA%\YetAnotherVideoCaptureUtility\settings.json` as the only settings store: theme
  (`view.dark_mode`), capture device, resolution, rate, volume, mute, window place and size, and the new
  settings below.
- The log (`yavcu.log`, `yavcu.previous.log`) stays in `%APPDATA%\YetAnotherVideoCaptureUtility`.
- Migration: when `yavcu.ini` does not exist and `settings.json` does, the values are read from the
  JSON once and written to the `.ini`. The JSON file is left in place and never read again once the
  `.ini` exists.
- Failure handling:
  - exe folder not writable: the program runs on defaults, shows one message (status message and
    announcement) that settings cannot be saved, and keeps running;
  - an unreadable or invalid line: that setting takes its default, the rest are kept; the log names
    the line;
  - the file is written to a temporary file and renamed, so a crash cannot leave half a file.
- Format: plain `key=value` lines in sections (`[view]`, `[window]`, `[capture]`, `[audio]`,
  `[display]`, `[framegen]`), readable and editable by hand.
- Check modes keep using temporary settings folders (the `.ini` goes in the check's temporary folder,
  never beside the exe), so a check never touches the owner's file.

### Preferred display
- Setting `display.preferred` = `auto` (default), `1` or `2`. Also a View menu item, "Preferred
  Display" with Auto, Display 1, Display 2 (radio items), saved at once.
- Display 1 is the primary monitor; Display 2 is the next monitor in Windows order. Display 3 and up
  are not offered.
- Rule at start: a set preference always wins over the remembered window place. The window keeps its
  saved size and the saved offset inside that display, clamped onto it; with no saved offset it is
  centred. If the chosen display is not connected, the primary monitor is used and the log says so.
  `auto` keeps today's behaviour (the remembered place).

### Tests
- Unit: ini read/write round trip, bad lines, migration from `settings.json`, atomic write, display
  choice (present, missing, clamped offset).
- First-run check: a step with `display.preferred` set, and a step with the folder unwritable.

## Piece B: Built-in frame generation on Direct3D 11 (plan 2)

### Modes
- Setting `framegen.mode` = `off` (default), `auto` or `always`; View menu item "Frame Generation"
  (Off, Auto, Always x2), saved at once, announced.
- `auto`: x2 only when the capture rate is at most half the monitor's refresh rate (30 fps on 60 Hz
  gives 60 fps). At a higher capture rate it does nothing (60 fps capture on 60 Hz shows as in Off).
- `always`: always x2, even when the result exceeds the monitor rate (the output then drops frames at
  the output, by design, and the status bar says so).
- The monitor rate is that of the display the window is on, re-read when the window moves.

### Generator
- AMD frame rate conversion (`FRC_x2_PRESENT`, profile high, fallback off) through the app's own
  device and textures, as in the probe (`docs/notes/frc-probe-results.md`).
- Submission: "submit twice" (each input twice). It adds no source frame of delay and costs about
  2.82 ms per input; the output surfaces' display times are set by the app, not taken from the pts.
- If AMF is missing or fails, the mode falls back to Off with a status message and an announcement;
  nothing else changes.

### Pacer
- With frame generation active, output is paced to the vertical blank: every real frame and every
  in-between frame is shown for one refresh, in order, none dropped.
- With frame generation Off, the output keeps the newest-frame-only behaviour.
- The late GPU copy (a frame whose copy misses the 5 ms on-time wait) keeps its rule; the pacer
  absorbs it with one queued frame and reports it.

### Audio sync
- When the mode changes, the audio delay is set to the video path's measured added delay.
- Audio > Sync Offset... opens a dialog (accessible, both themes) for a manual correction in
  milliseconds, on top of the automatic delay; saved as `audio.sync_offset_ms`.

### Measures and checks
- Output fps, present-interval jitter, capture-to-present delay, dropped and duplicated frames,
  generated frames, shown in the status bar fields and read by View > Announce Status.
- Live check on the GC573 at 30 fps on the 60 Hz monitor: delay against the 25 ms Off target and
  the section 7 Built-in figure (at most 33 ms on top, generator at most 8 ms per input), present
  interval jitter at most 2 ms standard deviation, no lost frames.
- Settle by running, before fixing numbers: the 48 px own-device timing repeated on an idle machine
  with a few hundred inputs (frame budget), the effect of GPU load from other programs on late
  copies, and "query only" against "submit twice" by eye on real video.

## Out of scope
Filters windows and plugin loading (plan 1 of the next list), Direct3D 12 and 10 presenters,
driver-assisted mode, NVIDIA NvOFFRUC, the Options dialog.
