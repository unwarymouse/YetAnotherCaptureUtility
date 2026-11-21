# Fullscreen straight to the screen, and driver frame generation: design

Date: 2026-11-21. Plan 18 of the order the owner chose on 2026-11-20 (plan 16 Direct3D 12, merged 2026-11-21; plan 17 dropped, AMD
x2 works on Direct3D 12; plan 18 this; plan 19 Direct3D 10). From the original design (`2026-11-14-yavcu-design.md`, section 5.4:
the Driver-assisted mode, "takes effect only while the window is fullscreen ... In a window it behaves like Off and the status bar
says 'fullscreen needed'. The fullscreen type, borderless (default) or exclusive") and HANDOFF's "Next plans" item 3.

Decisions of the owner (2026-11-21):
- Both: fullscreen that presents straight to the screen (no composition by Windows, about one refresh less delay in every mode),
  and a Driver frame generation entry for AMD Fluid Motion Frames (AFMF).
- Driver in a window behaves like Off; fullscreen turns it on.
- The fullscreen type is chosen in Video > Fullscreen Type.
- A test run on the owner's card first decides how fullscreen reaches the screen (child window as today, or a separate top-level
  window).

Scope change (owner, 2026-11-21, after the probe): no setup went straight to the screen on either display (docs/notes/fullscreen-probe-results.md), so only the Driver frame generation entry is built; the fullscreen type, exclusive fullscreen and the fullscreen output window are dropped.

Background (researched 2026-11-20): AFMF works with Direct3D 11 and 12, only in borderless or exclusive fullscreen with VSync off.
In a window Windows composes every present (one refresh more on the screen; HANDOFF Known limits, plan 6's "compositor adds one
refresh to every present of a window"). A flip-model swap chain that covers the whole screen can be flipped by the driver directly
("independent flip"); whether a swap chain on a child window qualifies is not known, and DXGI's exclusive fullscreen
(`SetFullscreenState`) may refuse a child window. The app cannot see AFMF's frames (the driver adds them after the present).

## What the owner gets
- **Video > Frame Generation > D&river (Fluid Motion Frames)**, after Adaptive (object name `frameGen6`; access key R, because A&daptive has D), saved as
  `[framegen] mode=driver`. Status tip: "Show real frames in fullscreen with VSync off, for AMD Fluid Motion Frames turned on in
  AMD Software."
  - In fullscreen: real frames are presented as they arrive, VSync off, tearing allowed (when the system allows it). The Frame
    generation status field says "Driver: on".
  - In a window: as Off (with the VSync setting); the field says "Driver: fullscreen needed". Entering fullscreen turns it on,
    leaving turns it off; the choice stays saved.
  - It is a frame generation mode for the frame rate limit's exclusion (choosing it turns a limit off, and the other way round, with
    the existing notices).
  - The first time it is chosen, a box says once: "Driver frame generation shows real frames in fullscreen with VSync off, so that
    AMD Fluid Motion Frames can add frames. Turn Fluid Motion Frames on for yavcu.exe (or for all games) in AMD Software: Adrenalin
    Edition. The program cannot tell whether the driver is adding frames.\n\nThis message is shown once." (title "Driver frame
    generation"; flag `[framegen] driver_notice_shown`; recorded instead of shown in a check's window).
  - The preview window's Frame Generation menu has the same entry with the same rules (its own `[preview] framegen_mode`).
- **Video > Fullscreen &Type**, after Renderer (object name `fullscreenType`), entries `&Borderless` (`fullscreenBorderless`, the
  default) and `&Exclusive` (`fullscreenExclusive`), saved as `[video] fullscreen_type=borderless|exclusive`. Status tip: "Choose how
  fullscreen shows the picture. Takes effect the next time fullscreen is entered." The choice takes effect the next time fullscreen is
  entered; the status message says "Fullscreen type: Borderless" / "Fullscreen type: Exclusive". The preview follows the main window's
  type; it has no entry of its own.
- **Fullscreen presents straight to the screen** in every mode (Off, Auto, Always x2, x3, x4, Adaptive, Driver), on Direct3D 11 and
  12, by the way task 1 finds.
- **Exclusive:** when exclusive fullscreen is lost (Alt+Tab, another window taking the screen), the picture keeps running
  borderless and the status bar says once per fullscreen "Exclusive fullscreen was lost; the picture continues borderless."; the next
  time fullscreen is entered it is exclusive again. If exclusive cannot be entered at all, fullscreen is borderless and the status
  bar says "Exclusive fullscreen is not available; borderless is used." (the reason is logged).

## How it works

### Task 1: the test run
`tools/fullscreen_probe` (built like `tools/d3d12_probe`, run by hand, Direct3D 11) on the owner's main display, each setup about 3
s of presents at the monitor's rate with VSync, then 1 s with VSync off and `DXGI_PRESENT_ALLOW_TEARING`:
1. a 640x360 top-level window (the composed baseline);
2. a borderless top-level window covering the monitor with a child window covering it, the swap chain on the child (today's
   fullscreen);
3. a borderless top-level window covering the monitor, the swap chain on it;
4. setup 3 with `SetFullscreenState(TRUE)` (exclusive);
5. `SetFullscreenState(TRUE)` tried on setup 2's child swap chain.
Per setup it prints the mean and median time from `Present` to the screen (the present's QPC against `DXGI_FRAME_STATISTICS`'
`SyncQPCTime` for its `PresentCount`), the presents seen, `IDXGISwapChainMedia::GetFrameStatisticsMedia`'s composition mode where
available, and with VSync off the present intervals (shorter than a refresh means tearing went through). A setup is "straight to
the screen" when its median is at least 0.7 refresh below the baseline's and tearing presents go through. The probe's windows do not
take the keyboard focus except setup 4/5's exclusive, which needs it (the owner is told before the run). Results:
`docs/notes/fullscreen-probe-results.md`.

### The way, by the result
- **A (setup 2 straight to the screen):** Borderless stays today's fullscreen. Exclusive uses setup 5 if it worked; otherwise the
  separate window of B, for Exclusive only.
- **B (setup 2 composed):** `src/ui/fullscreen_output.{h,cpp}`: a top-level, frameless, native Qt window covering the window's
  screen, owned by the main window (and one by the preview window for its own fullscreen). Entering fullscreen shows it and moves the
  output onto its handle (`OutputStage::setWindow(void *hwnd)`, which rebuilds on the new window through the existing rebuild);
  leaving moves the output back to the picture and hides it. It holds the owner window's actions (`addActions`), so every shortcut
  (Alt+Enter, Escape, the screenshot keys including F11, F7/F8/F9, volume) works as in today's fullscreen; double-click leaves fullscreen; its
  accessible name is "Picture". It is shown without activation in a check's window, as today's fullscreen.
- If neither setup 2 nor setup 3 is straight to the screen, plan 18 stops after task 1 and the design is looked at again (Driver mode
  alone could still be built; the owner decides).

### Exclusive
`IOutputDevice::setExclusive(bool on, std::string *error)`: `SetFullscreenState(on, nullptr)` then `ResizeBuffers` to the
output's size, on D3D11OutputDevice and D3D12OutputDevice (Direct3D 12: on the queue's swap chain, the wrapped buffers released and
wrapped again as in a resize). `OutputStage::setExclusive(bool)` (any thread) applies it after each build and when asked; the stage
checks `GetFullscreenState` after presents that return `DXGI_STATUS_OCCLUDED` or fail, and reports a loss once (`takeExclusiveLost`)
for the window's message. Leaving fullscreen or stopping turns it off first (DXGI requires windowed state before release).

### Driver presents
- `core/framegen`: `FrameGenMode::Driver = 6` ("driver"); `FrameGenMultiplier` 0; `UsesOwnGenerator` false; the stage's
  `GenerationKind` stays Off for it.
- `OutputStage::setDriverPresent(bool)` (any thread): while on, each new frame is presented at once with sync interval 0 and
  `DXGI_PRESENT_ALLOW_TEARING` when the device allows tearing (otherwise sync interval 0 alone), the frame-latency wait kept (it
  keeps at most one frame queued). The window turns it on while Driver is chosen and the window is fullscreen, off otherwise.
- `core/status_text`: the field texts "Driver: on" and "Driver: fullscreen needed".

### Settings and names
`core/fullscreen.{h,cpp}` (pure, unit-tested): `enum class FullscreenType { Borderless, Exclusive }`, the ini values, the menu
names, the messages. `Settings::fullscreen_type`, `Settings::framegen_driver_notice_shown`; `[framegen] mode` takes `driver` (the
warning text lists it); `[preview] framegen_mode` takes `driver`. Copy Settings from Main Window copies the mode as today.

## Checks
- **Unit tests:** `core/fullscreen`; `driver` in `ParseFrameGenMode`/`FrameGenModeName`, `UsesOwnGenerator`, the multiplier; the
  field texts; `[video] fullscreen_type` and `[framegen] driver_notice_shown` round trips and bad-value warnings.
- **Self-test (both entries):** the stage with driver presents on presents every frame of the 30 fps pattern with sync interval 0
  and the tearing flag when the device allows it (a check hook reports the last present's sync interval and flags), and back to the
  VSync setting when off.
- **ui check:** the Frame Generation entry (place, text, object name, tick), the once notice, Driver in a window ("Driver: fullscreen
  needed", driver presents off), Driver in borderless fullscreen ("Driver: on", driver presents on), leaving fullscreen; the limit's
  exclusion with Driver; the Fullscreen Type submenu (place after Renderer, entries, access keys, ticks, messages, setting); with way
  B, the output moving to the fullscreen window and back (frames presented in both) and a shortcut working there. Exclusive is not
  entered in the ui check (it would take the owner's screen and focus).
- **First-run check:** run 2 restores `fullscreen_type=exclusive` and `mode=driver` chosen in run 1 (ticks), without entering
  fullscreen.
- **Live check:** `--fullscreen borderless|exclusive` (after `--renderer`, before `--limit`; `run-check.ps1 -Fullscreen`): the
  window enters fullscreen of that type for the warm-up and the measuring period; the report prints the type and whether exclusive
  held. The controller compares "To screen" and the pickup-to-screen delay with windowed runs the same day (printed, not judged), on
  both renderers, with Off and Adaptive; and runs Driver in fullscreen with AFMF on (the frames the program presents are judged as
  for Off; AFMF's own frames are not visible to it).
- **Owner step 58:** AFMF on for yavcu.exe in AMD Software; Video > Frame Generation > Driver; fullscreen (Alt+Enter, or a double-click): the game should look
  smoother, as with AFMF in games; Borderless against Exclusive; Alt+Tab out and back with Exclusive; the delay feel against
  windowed.

## Not in this plan
- Detecting whether AFMF is on (AMD's ADLX SDK), NVIDIA Smooth Motion, HDR, a refresh-rate change in exclusive mode (exclusive keeps
  the desktop's mode).
- Direct3D 10 (plan 19).
