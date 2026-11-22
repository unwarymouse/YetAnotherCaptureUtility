# Window and display capture: design

Date: 2026-11-22. Plan 21. The owner asked (2026-11-22) for OBS's window capture and game capture, so that another program or a game
on this PC can be shown and filtered through the program. Two plans: plan 21 (this) window and display capture with Windows Graphics
Capture and the window's application audio, and the choice of source; plan 22 game capture (the hook) on top of it. Plan 20
(generator quality settings) and the preferred GPU are on hold.

Decisions of the owner (2026-11-22):
- Window, display and game capture; window and display first (this plan), game capture next (plan 22).
- One dialog, File > Capture Source..., with three choices.
- A window's sound is that program's sound only; a display has no sound by default.
- The design below (both parts approved).

Background: OBS's window and game capture live in `win-capture`, which the program never loads: loading it rewrites
`C:\ProgramData\obs-studio-hook`, the folder the installed OBS Studio uses (`docs/notes/obs-build.md`; in plan 1 it replaced OBS's
signed graphics-hook32.dll with this build's unsigned one). OBS ships its Windows Graphics Capture code separately as
`libobs-winrt.dll` (in `dist\bin\64bit`; exports `winrt_capture_supported`, `winrt_capture_init_window`, `winrt_capture_init_monitor`,
`winrt_capture_free`, `winrt_capture_active`, `winrt_capture_show_cursor`, `winrt_capture_render`, `winrt_capture_width`,
`winrt_capture_height`, `winrt_capture_get_color_space`; `obs-studio/libobs-winrt/winrt-capture.h`). `win-wasapi` (loaded) provides
`wasapi_process_output_capture`, a program's own sound (Windows 10 2004 or later).

## What the owner gets
- **File > Capture &Source...** (object name `captureSource`, the shortcut of today's `captureDevice` entry) replaces File > Capture
  Device.... One dialog (title `Capture Source`) with three choices (radio buttons, `&Capture card`, `&Window`, `&Display`):
  - **Capture card**: today's device, resolution, frame rate, video format and audio settings, unchanged.
  - **Window**: a list of open windows, each `<title> – <program>.exe` (object name `windowList`, accessible name `Windows`), `&Refresh`,
    `Capture the mouse &pointer` (ticked by default), `Include the window's &sound` (ticked by default).
  - **Display**: a list of displays (`Display 1 (1600x1200)`, ...; `displayList`), `Capture the mouse &pointer`, `Sound &from a program:`
    a list of programs that play sound (`(none)` first, the default).
  - OK applies, Cancel discards; keyboard only works (Tab through every control; the lists' current row is read by a screen reader).
  - When Windows Graphics Capture is not available, Window and Display are greyed and a line under them says `Window and display capture
    need Windows 10 version 1903 or later.` (from `winrt_capture_supported()`).
- **The choice is saved** (`yavcu.ini [capture]`) and comes back at the next start. A saved window is found again by its program and
  title, else by its program alone (the first such window).
- **Everything after the source is unchanged**: Video and Audio filters, scaling, frame generation (Driver too), the preview window,
  screenshots, crop, the three renderers. The status bar's capture field names the source: the window's title, or `Display N`.
- **A window that closes or is not open**: the picture page says `The window <title> is not open; waiting for it.`; capture resumes by
  itself when it opens again (checked every second). A minimized window shows its last picture.
- **The window's sound**: only that program's sound (OBS's application audio capture), through the Audio filters and Audio > Output
  Device; the volume, mute, sync offset and sync test as for the card. The first time a window is captured with its sound, a box says once
  (title `Window sound`): `The captured program also plays its own sound, so on the same output device it is heard twice. To hear it once,
  choose another output device for that program in Windows' App volume and device preferences, or untick "Include the window's sound" in
  File > Capture Source.\n\nThis message is shown once.` (flag `[capture] window_sound_notice_shown`; recorded in a check's window).
- **Limits** (HANDOFF Known limits): a game in exclusive fullscreen is not captured by window capture (black or nothing; plan 22's game
  capture is for it); protected windows (DRM video, a UAC prompt) show black; Windows draws a yellow border around a captured window on
  Windows 10 (OBS's code asks for none where Windows allows it).

## How it works
- **`src/engine/window_capture.{h,cpp}`**: the source `yavcu_window_capture` (OBS_SOURCE_VIDEO, OBS_SOURCE_CUSTOM_DRAW, private, never
  listed). It loads `libobs-winrt.dll` with `LoadLibraryW` and `GetProcAddress` once (missing: not available). Settings: `kind`
  (`window`, `display`), the window's `hwnd` (as a number, set by the engine after matching), the display's `monitor` index, `cursor`.
  `video_tick` (graphics thread): when there is no capture, or `winrt_capture_active` is false, start one (`winrt_capture_init_window`
  with `client_area` true and `force_sdr` true, or `winrt_capture_init_monitor`), at most once a second; `video_render` calls
  `winrt_capture_render`; `get_width`/`get_height` from the capture (0 without one). The engine is told (a callback) when the window is
  gone, so it can look for it again.
- **`src/core/window_match.{h,cpp}`** (pure, unit-tested): `struct WindowInfo { std::string title, window_class, exe; uint64_t handle; }`,
  `int BestWindow(const std::vector<WindowInfo> &, const WindowTarget &)` (same exe and title, else same exe; -1 none), OBS's window text
  `title:class:exe` with `:` written as `#3A` (as OBS's `window-helpers.c` encodes it), the dialog's row text.
- **`src/engine/window_list.{h,cpp}`**: the visible top-level windows with a title, not tool windows, not this program's own, with their
  class and exe (`QueryFullProcessImageNameW`), in z-order; the displays (`EnumDisplayMonitors`, in the program's display order of
  `core/display_choice`); the programs with an audio session (for the display's sound list; from `win-wasapi`'s own enumeration through
  `obs_get_source_properties("wasapi_process_output_capture")`'s `window` list).
- **The engine**: `CaptureConfig` gains `kind` (`Card`, `Window`, `Display`), the window target (`title`, `window_class`, `exe`), `display`,
  `cursor`, `window_sound`, `display_sound_window` (OBS's window text of the program chosen for a display, empty none). `startCapture`
  makes the card source as today, or `yavcu_window_capture` (and, with sound, a `wasapi_process_output_capture` source with `window` set
  to the window's text and `priority` "same executable"). The frame tap and the Video filters attach to the video source; the Audio filters,
  the sync beep and the monitoring to the source that carries the sound (the card's own, or the application audio source). The capture
  field's name and the waiting message come from the engine's state (`windowWaiting()`, the source's name). Every second the engine
  checks a window capture's window (`IsWindow`, the source's callback) and, when it is gone, matches the saved target again against the
  window list; a match sets the source's `hwnd`.
- **Settings**: `[capture] kind=card|window|display` (default `card`; a bad value warns and uses `card`), `window_title`, `window_class`,
  `window_exe`, `display` (1 or 2), `cursor` (true), `window_sound` (true), `display_sound_window` (empty), `window_sound_notice_shown`.
  Today's card keys are unchanged.
- **The dialog** `src/ui/capture_source_dialog.{h,cpp}` grows from today's capture device dialog (its card part kept as it is), in the
  same keyboard style.

## Checks
- **Unit tests**: `core/window_match` (the matching rule with several candidates, the `#3A` encoding both ways, row texts); the settings
  round trip and bad values.
- **Engine check**: the check makes a Win32 window and fills it with a known colour; a window capture of it delivers frames of that colour
  to the frame tap within 3 s, at the window's client size; closing the window makes the engine report waiting; a new window of the same
  class and title is found again and frames resume; a display capture of display 1 delivers frames at its size; with sound, the
  application audio source exists with the window's text (its sound itself is not judged).
- **ui check**: File > Capture Source... (place, key, object name); the dialog by keyboard (the three choices, the lists, Refresh, the
  ticks, OK and Cancel, names, tab order); choosing the check's own test window shows its picture in the window (a pixel of the known
  colour); its closing shows the waiting message and its reopening resumes; the sound notice recorded once; the setting saved; back to the
  test pattern at the end (the check's source is the engine's test pattern today: the dialog's card part is checked as today's device
  dialog checks are).
- **First-run check**: unchanged.
- **Live check**: `--window <part of a title>` (instead of a device; mutually exclusive with the device text): the window's program is
  captured; the report prints the window found and the figures as for a card.
- **Owner step 61**: capture a game running windowed or borderless with a Video filter on; Include the window's sound on and off; the
  waiting message when the game closes, and the resume.

## Not in this plan
- Game capture (plan 22), BitBlt capture (the older method; Windows Graphics Capture covers the owner's Windows 10 19045), capturing a
  region, HDR window capture (`force_sdr` true).
