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
  - exe folder or file not writable: the program runs on what it read (or the defaults) and keeps
    running. The first save happens about 500 ms after the start (the debounced save at the end of the
    window's constructor), and a failed save shows one message then ("The settings could not be
    saved.", status message and announcement), not at the very first instant;
  - `settings.json` exists, there is no `yavcu.ini` and the JSON cannot be read: the log says so, the
    program runs on defaults, saves nothing in that session and shows a message to fix or delete the
    file;
  - a `yavcu.ini` that loads with unusable lines: a copy is kept as `yavcu.ini.bad` before the first
    save, and the log says so;
  - an unreadable or invalid line: that setting takes its default, the rest are kept; the log names
    the line;
  - the file is written to a temporary file and renamed, so a crash cannot leave half a file.
- Format: plain `key=value` lines in sections, readable and editable by hand. The file begins with
  three `;` comment lines (what it is, edit only while the program is closed, what
  `[display] preferred` means). Piece A writes `[capture]`, `[audio]`, `[view]` (the window geometry is
  the key `window_geometry` in `[view]`, there is no `[window]` section) and `[display]`;
  `[framegen]` comes with piece B.
- Check modes keep using temporary settings folders (the `.ini` goes in the check's temporary folder,
  never beside the exe), so a check never touches the owner's file.

### Preferred display
- Setting `[display] preferred` = `0` (automatic, default), `1` or `2`. Also a View menu item,
  "Preferred Display" with Automatic, Display 1, Display 2 (radio items), saved by the normal save
  about 500 ms after the choice. The choice announces "Preferred display 2, used at the next start"
  (or "Preferred display automatic"); it does not move the open window.
- Display 1 is the primary monitor; Display 2 is the first screen in Qt's screen order that is not the
  primary. Display 3 and up are not offered.
- Rule at start, applied before the window is shown: a set preference always wins over the remembered
  window place. A saved window geometry is restored, then the window is moved onto the preferred
  display once its native window exists (`MainWindow::moveToScreen`): the frame is placed
  absolutely, its size clamped to that display's available area, its offset kept inside the display
  it was saved on and clamped onto the target. With no saved geometry the default size is centred on
  that display. If Display 2 is not connected, the primary monitor is used. `0` keeps today's
  behaviour (the remembered place). A window saved maximized is moved by its saved frame; what
  un-maximizing gives afterwards is not verified (owner's step 21).

### Tests
- Unit: ini read/write round trip, bad lines, migration from `settings.json`, atomic write, display
  choice (present, missing, clamped offset).
- First-run check: a step with `display.preferred` set, and a step with a read-only settings file.

## Piece B: Built-in frame generation on Direct3D 11 (plan 2)

### Modes
- Setting `framegen.mode` = `off` (default), `auto` or `always`; Video menu item "Frame Generation" (under View until plan 4)
  (Off, "Auto (x2 when the capture is at most half the monitor rate)", Always x2), saved at once,
  announced ("Frame generation off", "... automatic", "... always x2"). Status bar field `Frame gen:`
  `off`, `x2`, `auto (idle)`, `starting` or `failed`.
- `auto`: x2 only when the capture rate is at most half the monitor's refresh rate (30 fps on 60 Hz
  gives 60 fps). At a higher capture rate it does nothing (60 fps capture on 60 Hz shows as in Off).
- `always`: always x2, even when the result exceeds the monitor rate (the output then drops frames at
  the output, by design; the status bar shows `Frame gen: x2` and the output rate, and the live check
  reports its output figures as information).
- The monitor rate is that of the display the window is on, re-read when the window moves.

### Generator
- AMD frame rate conversion (`FRC_x2_PRESENT`, profile high, fallback off) through the app's own
  device and textures, as in the probe (`docs/notes/frc-probe-results.md`).
- Submission: "submit twice" (each input twice). It adds no source frame of delay and costs about
  2.82 ms per input; the output surfaces' display times are set by the app, not taken from the pts.
- If AMF is missing or fails, the mode falls back to Off with a status message and an announcement;
  nothing else changes.

### Pacer
- Built: with frame generation active each new source frame is presented twice, the in-between frame
  and then the real frame, each with Present(1), in order. With frame generation Off, the output keeps
  the newest-frame-only behaviour.
- Built (plan 3): the swap chain is flip-model with three buffers and the frame-latency waitable
  object, maximum latency 1; the output thread waits on it before every present (at most 100 ms). On
  the screen the presents are one refresh apart (measured with the swap chain's frame statistics:
  16.67 ms, jitter 0.02 to 0.48 ms in the live runs at 60 Hz).
- Not at the target: the added delay. A real frame reaches the screen 32 to 55 ms later than without
  generation (target 33 ms); see the HANDOFF's known limits and next plans. Not built: the late-copy
  absorption with one queued frame (a late copy is published one engine tick later and reported).
- Known limits: the converter keeps its history across a capture restart at the same size (the first
  in-between frame after a restart can blend with the old stream); Auto reacts slowly after a capture
  rate change (the rate is the median of 256 intervals).

### Audio sync
- While generation is active, the audio delay is 2.5 monitor refreshes (the mean added delay measured
  on the screen in plan 3; see the HANDOFF) plus the Sync Offset; it is updated in steps of at least 3 ms and
  at once when generation starts or stops.
- Audio > Sync Offset... opens a dialog (accessible, both themes; -1000 to 1000 ms in steps of 5) for
  a manual correction in milliseconds, on top of the automatic delay; saved as `audio.sync_offset_ms`.

### Measures and checks
- Output fps, present-interval jitter, capture-to-present delay, dropped and duplicated frames,
  generated frames, shown in the status bar fields and read by View > Announce Status.
- Live check (`--live-check <report> <seconds> [device] [fps] [off|auto|always] [display 0|1|2]`, through
  `run-check.ps1 -Mode live -Fps 30 -FrameGen ...`) on the GC573 at 30 fps on the 60 Hz monitor; on a
  monitor that cannot show twice the capture rate the output rules are information, not judged: delay against the 25 ms Off target and
  the section 7 Built-in figure (generator at most 8 ms per input), no lost frames; on the screen, the
  mean interval within 0.5 ms of half a capture interval, and the interval jitter at most 2 ms standard
  deviation on a monitor at twice the capture rate; the pickup-to-screen delay is printed against the
  58 ms target (25 ms plus 33 ms), not judged yet.
- Settle by running, before fixing numbers: the 48 px own-device timing repeated on an idle machine
  with a few hundred inputs (frame budget), the effect of GPU load from other programs on late
  copies, and "query only" against "submit twice" by eye on real video.

## Out of scope
Filters windows and plugin loading (plan 1 of the next list), Direct3D 12 and 10 presenters,
driver-assisted mode, NVIDIA NvOFFRUC, the Options dialog.
