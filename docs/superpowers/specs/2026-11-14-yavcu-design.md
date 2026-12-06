# Yet Another Video Capture Utility (YAVCU): design

Date: 2026-11-14
Status: approved in conversation, awaiting the owner's read of this file

## 1. Purpose

A small Windows program that shows the live picture and sound of a capture
card (first target: AVerMedia Live Gamer 4K, GC573) in a plain window, with:

- every video and audio filter OBS Studio can load, third-party OBS filter
  plugins included;
- frame generation, so a 30 fps source (Nintendo Switch 1) is shown at 60 fps;
- a choice of Direct3D 10, 11 or 12 for the on-screen output;
- a Media Player Classic style window: menu bar on top, picture in the
  middle, status bar at the bottom.

Speed comes first: low delay from capture to screen, even frame pacing.

## 2. Decisions taken with the owner

| Topic | Decision |
|---|---|
| Scope | Live view only. No recording, no streaming. Recording was added by plan 27 (2026-12-05-recording-design.md). |
| Filters | Everything OBS can load, so the app is built on the OBS engine (libobs). |
| Direct3D switch | Applies to the output stage. Wanted for frame generation compatibility and to compare speed. |
| Frame generation | Both kinds, selectable: built into the app, and a mode that suits driver-level frame generation. |
| Display | The window may sit on either monitor (1920x1080 at 60 Hz, 1680x1260 at 42 Hz); the app adapts to the one it is on. |
| Approach | A: OBS engine inside, own window, own output stage. |
| Name | Program `yavcu.exe`, window title "Yet Another Video Capture Utility". |
| Filter presets | None in version 1. One filter set is remembered. |

## 3. Out of scope for version 1

- Streaming, screenshots.
- HDR. The whole path is 8-bit SDR, which matches the Switch 1.
- More than one capture source at a time, scenes, overlays.
- Named filter presets.
- OBS scripting, the OBS browser source, the OBS websocket server.
- Installer. The result is a folder that runs in place.

## 4. Facts the design rests on

Found on the owner's machine on 2026-11-14:

- Windows 10 Pro 22H2; AMD Radeon RX 7900 XTX, driver 32.0.31019.2002.
- Capture devices: "AVerMedia Live Gamer 4K" (GC573), "AVerMedia ExtremeCap U3".
- Visual Studio 2026 (Community and Build Tools), CMake inside Visual
  Studio, Ninja, Qt 6.10.3 (msvc2022_64), Windows SDK 10.0.26100.
- OBS source at `obs-studio/`, version 33.0.1 plus 33 commits, commit
  `fe1ed7955f300efd17fc59f65938388e43d8bb06`. Its Windows renderer is
  Direct3D 11 only (`libobs-d3d11`). It has no frame generation.
- OBS Studio 32.0.4 is installed; the owner's capture source there runs
  1920x1080 at 60 fps with no filters.

From research on 2026-11-14 (sources in section 14):

- AMD AMF has a video frame rate conversion component, "AMFFRC"
  (`amf/public/include/components/FRC.h`, MIT licence). It takes plain
  video frames, with no game motion vectors or depth. Engines: Direct3D 12,
  Direct3D 11 (AMF 1.4.34 or newer, driver 24.6.1 or newer), OpenCL, Vulkan.
  Formats include NV12, RGBA, BGRA. A sample exists: `SimpleFRC`.
- NVIDIA has NvOFFRUC in the Optical Flow SDK: Direct3D 11 or CUDA only,
  NV12 or ARGB input, RTX 20 series or newer. The SDK download needs an
  NVIDIA developer login.
- AMD Fluid Motion Frames 2 (driver-level) supports Direct3D 11 and 12,
  Vulkan and OpenGL, on Windows 10 and 11. It needs exclusive or borderless
  fullscreen with VSync off.
- NVIDIA Smooth Motion (driver-level) supports Direct3D 11 and 12 and
  Vulkan on RTX 40 and 50 series.
- FSR 3 and DLSS frame generation need game motion vectors and depth and
  are not usable on video.
- Nothing offers frame generation on Direct3D 10.

Not confirmed anywhere, so tested first (section 12, step 1):

- that AMFFRC runs on an RX 7900 XTX under Windows 10;
- that Fluid Motion Frames engages on this app's window.

## 5. Architecture

```
capture card
   |
   v
Engine (libobs, Direct3D 11) -- capture, video filters, audio filters
   |                                              |
   | FrameTap: copy to shared texture             | AudioPath: delay, play
   v                                              v
OutputStage (own thread, Direct3D 10 / 11 / 12)   sound device
   Presenter + FrameGenerator + Pacer
   |
   v
window
```

The program is one process, `yavcu.exe`. Units and their one job each:

### 5.1 Engine

Wraps libobs. Nothing outside this unit includes OBS headers except the
filters window, which uses the OBS properties panel.

- Starts and stops OBS (`obs_startup`, `obs_reset_video`, `obs_reset_audio`).
- Loads the bundled OBS plugins (OBS 33 keeps them in `core\<name>\`) and
  third-party plugins from `%ProgramData%\obs-studio\plugins` and the
  legacy `obs-plugins\64bit` layout. A plugin that fails to load is logged
  and reported; the rest carry on.
- Owns exactly one capture source (`dshow_input`), set as OBS output
  channel 0. The source runs unbuffered, so the newest frame is always the
  one shown.
- The OBS canvas size equals the capture resolution. Changing the capture
  format resets OBS video.
- OBS renders at 120 fps. A new capture frame therefore waits at most about
  8 ms for the next engine tick.
- Lists capture devices and their formats; applies device settings.
- Adds, removes, reorders, enables and disables filters on the source;
  lists the filter types available for video and for audio.
- Saves and restores the source with its filters in OBS's own save format.

### 5.2 FrameTap

Moves each new, filtered frame from the engine to the output stage on the
GPU. No CPU readback.

- New-frame detection: the app registers a private pass-through OBS filter.
  libobs calls an async source's filters on its graphics thread during the
  tick, exactly once for each newly selected frame, just before that frame
  is rendered (`async_tick`, `libobs/obs-source.c`). The filter counts the
  frame and keeps its timestamp; the handoff later in the same tick copies
  the picture only when the count has changed. Detection is therefore
  exact: no duplicates, no lost frames.
- The private filter is hidden: not offered in Add, not shown in the list,
  not saved.
- Handoff: in OBS's "main rendered" callback, on the OBS graphics thread,
  the finished main texture is copied into the next free slot of a small
  ring of shared textures (6 slots, 8-bit BGRA, capture resolution). The
  ring is created on OBS's Direct3D 11 device by FrameTap. Each slot has
  its own copy-completion query; the copy is flushed and the slot is
  published only once its query reports the copy complete. The handoff
  waits up to 5 ms for that in the same tick; a copy that is late is kept
  pending (its slot is not written) and published on a later engine tick
  instead of being discarded. A pending copy is cancelled when the ring,
  the source or the device goes away.
- The handoff counts what it could not publish on time: skipped (no queue
  room, displaced by newer frames, failed, or still incomplete after one
  second), late (published on a later tick), cancelled (ring, source or
  device gone), and an estimate of upstream gaps (frames libobs discarded
  before the tap saw them, judged from the capture timestamps).
- Sharing type depends on the active presenter: a legacy shared handle for
  Direct3D 10, an NT shared handle for Direct3D 11 and 12. Switching the
  presenter rebuilds the ring.
- Published message, through a single-producer single-consumer queue:
  slot index, capture timestamp, frame counter, width, height.

### 5.3 OutputStage

Runs on its own thread with its own graphics device, so its timing does not
depend on OBS's graphics lock. Three parts behind small interfaces:

**Presenter** (one implementation each for Direct3D 10, 11, 12)

- Creates the device and a flip-model swap chain on the picture widget's
  window handle.
- Opens the ring textures. On each published frame it copies the slot into
  a texture of its own at once, so ring slots are never held.
- Draws a frame to the back buffer scaled to the window, keeping the aspect
  ratio (black bars) unless Keep Aspect Ratio is off. Bilinear scaling;
  finer scaling is available as an OBS filter.
- Presents. Handles resize, fullscreen, move to another monitor, and device
  loss (rebuilds itself).
- Reports the refresh rate of the monitor the window is on.

**FrameGenerator**

- `None`: passes frames through.
- `AmfFrc`: AMD AMFFRC. Works with the Direct3D 11 and Direct3D 12
  presenters, using the matching AMF engine on the presenter's device.
  Output is the interpolated frame followed by the real frame.
- `NvFruc`: NVIDIA NvOFFRUC on the Direct3D 11 presenter. Compiled only
  when the NVIDIA Optical Flow SDK is present at configure time. Untested
  on this machine; marked "untested" in the menu.
- Each generator reports whether it can run on the current GPU and
  presenter, and why not if it cannot.

**Pacer**

- Decides the output rate: twice the capture rate when a generator is
  active, capped at the monitor's refresh rate; otherwise the capture rate.
- If doubling does not fit (42 Hz monitor, or 60 fps capture on a 60 Hz
  monitor), the generator is bypassed and the status bar gives the reason.
- Schedules presents on evenly spaced deadlines aligned to the monitor's
  refresh. With a generator active and a 30 fps source: the interpolated
  frame goes out on the first deadline after it is ready, the real frame
  one output period later.
- VSync on (default) in Off and Built-in modes. VSync off with tearing
  allowed in Driver-assisted mode, as the drivers require.
- Measures and publishes: output fps, present-interval jitter, delay from
  capture timestamp to present, dropped and duplicated frames.

### 5.4 Frame generation modes

| Mode | What the app does | What the owner does |
|---|---|---|
| Off | Shows real frames. | Nothing. |
| Built-in | Runs `AmfFrc` or `NvFruc`, shows doubled frames. | Nothing. |
| Driver-assisted | Shows real frames in borderless or exclusive fullscreen, VSync off. | Enables Fluid Motion Frames or Smooth Motion for `yavcu.exe` in the driver software. |

Capabilities by output API:

| Output API | Plain picture | Built-in AMD | Built-in NVIDIA | Driver-assisted |
|---|---|---|---|---|
| Direct3D 10 | yes | no | no | unknown, to be tried |
| Direct3D 11 | yes | yes | yes, untested | yes |
| Direct3D 12 | yes | yes | no | yes |

A menu entry that cannot work in the current combination is disabled and
its tooltip and accessible description say why.

Driver-assisted mode takes effect only while the window is fullscreen. In a
window it behaves like Off and the status bar says "fullscreen needed". The
fullscreen type, borderless (default) or exclusive, is set in Options.

Built-in generation adds about one source frame of delay (33 ms at 30 fps)
plus processing time, because the in-between frame needs the next real
frame.

### 5.5 AudioPath

- The capture source's audio goes through OBS's audio filters and OBS's
  monitoring output to the chosen sound device (default: the Windows
  default device). The source is taken out of OBS's output mix, so the
  sound device is the only place it plays.
- Volume acts on the source. OBS's monitor ignores the source's mute flag,
  so Mute switches monitoring off.
- Sync: a delay equal to the video path's measured added delay is applied
  to the audio automatically when the frame generation mode changes; the
  Sync Offset setting adds a manual correction in milliseconds on top.

### 5.6 User interface (Qt 6 Widgets)

Main window: menu bar, picture widget (a native child window that the swap
chain draws into), status bar.

Menus:

- **File**: Capture Device..., Options..., Exit.
- **View**: Fullscreen (double-click, Alt+Enter, F11; Esc leaves), Always
  on Top, Zoom 50 % / 100 % / 200 %, Keep Aspect Ratio, Show Status Bar,
  Dark Mode (Ctrl+Shift+D; default on: the whole program, title bars
  included, uses Qt's Fusion style with the dark colour scheme; off gives
  the same style with the light scheme). The theme installs the program's
  own dark and light palettes through a proxy style around Fusion, because
  the system palette's highlight could not be told from its background.
  Windows high contrast overrides the theme: while it is on, the system's
  colours are used and Dark Mode is disabled.
- **Video**: Filters..., Frame Generation (Off / Built-in / Driver-assisted),
  Renderer (Direct3D 10 / Direct3D 11 / Direct3D 12).
- **Audio**: Filters..., Output Device, Volume, Mute, Sync Offset...
- **Help**: About, Open Log Folder.

Right-clicking the picture opens the same menus as a context menu.

Status bar fields, left to right: capture device and format
("GC573 1080p 30"), output rate, frame generation state, output API,
measured capture-to-screen delay, dropped frames. Problems replace the
normal text of the field they concern.

Dialogs:

- **Capture Device**: device, resolution, frame rate, video format, audio
  input. Lists come from the engine.
- **Filters** (one for video, one for audio): filter list with an enable
  check box per row, Add, Remove, Move Up, Move Down, Defaults; the
  selected filter's settings on the right, drawn by OBS's own properties
  panel (`shared/properties-view`), so every filter and plugin shows the
  controls it shows in OBS. Changes apply live.
- **Options**: VSync (default on), fullscreen type (borderless or
  exclusive), start in fullscreen, log level.

All functions are standard menus and controls with accessible names, and
all are reachable from the keyboard.

In fullscreen the menu bar and status bar are hidden; the context menu and
the shortcuts remain.

### 5.7 Settings

`%APPDATA%\YetAnotherVideoCaptureUtility\settings.json` holds: capture
device and format, audio input, the source with its filters (OBS save
format), renderer, frame generation mode, generator choice, sound device,
volume, mute, sync offset, VSync, window position and size, view options
(among them `dark_mode` in the `view` object, default `true`; a file
without it gets the dark theme; Windows high contrast overrides it without
changing the saved value).

Saved on change (debounced) and on exit. A missing or unreadable file means
defaults: first capture device found, 1920x1080 if the device offers it
(otherwise its largest size), the rate closest to 30 fps, Direct3D 11,
frame generation Off.

The log is `yavcu.log` in the same folder; OBS's own log lines go into it.

## 6. Error handling

Nothing here closes the program. Each failure falls back and reports in the
status bar and the log.

| Failure | Behaviour |
|---|---|
| No capture device, or the device is held by another program | Message in the picture area; File > Capture Device retries. |
| Capture signal lost | Last picture stays; status bar shows "no signal"; resumes by itself. |
| A plugin fails to load | Logged; listed in Help > About; the rest load. |
| A filter fails to create | The filter is left out; message names it. |
| Frame generator cannot start or fails while running | Mode falls back to Off; reason shown. |
| Chosen renderer cannot start | Falls back to Direct3D 11; reason shown. |
| Graphics device lost (driver reset) | Output stage rebuilds. The engine cannot rebuild libobs's device: libobs rebuilds only through a libobs display, which the app does not use. FrameTap detects the loss and the app tells the user to close and restart the program. |
| Sound device removed | Falls back to the default device. |
| Settings file unreadable | Defaults; the bad file is kept as `settings.bad.json`. |

## 7. Performance targets

Measured by the app's own counters, on the owner's machine, 1080p source.
The delay counter runs from the engine picking a frame up to the present
call returning. It cannot see the capture card's own delay, and it excludes
the wait of up to 8.3 ms for the engine's next tick, because the capture
plugin's timestamps are not on a system clock.

- Frame generation Off: added delay from capture timestamp to present no
  more than 25 ms on the 60 Hz monitor.
- Built-in at 30 to 60 fps: no more than 33 ms on top of the Off figure,
  plus generator time of at most 8 ms per frame.
- Present-interval jitter: at most 2 ms standard deviation in Built-in mode.
- No dropped capture frames in a 10 minute run.

If a target is missed, the measured figure is reported to the owner rather
than the target being moved.

## 8. Build

- Language C++20. Build system CMake with the Visual Studio 2026 generator.
- `obs-studio/` is the owner's clone and stays untouched at commit
  `fe1ed79`. It is ignored by the project's git repository.
- OBS is built once from that tree with its `windows-x64` preset, with the
  browser, websocket and scripting parts switched off. The OBS frontend is
  built too: several plugins need Qt regardless, and only the frontend
  build copies the runtime libraries into the output tree. `obs64.exe`
  itself is left out of `dist/`. OBS's build script downloads its
  dependency packs (prebuilt libraries and Qt, about 1 GB) from OBS's
  GitHub releases and checks each file's SHA-256.
- AMF headers (MIT) are fetched from
  `GPUOpen-LibrariesAndSDKs/AMF` at a pinned tag into `third_party/amf`.
  The AMF runtime is part of the AMD driver.
- The app uses Qt 6 Widgets from OBS's dependency pack, so the app, OBS's
  own Qt-using plugins and third-party plugins share one Qt.
- Licence: the app links libobs and compiles in OBS's properties panel, so
  it is GPL v2 or later.
- `build.bat` configures and builds everything; `run.bat` starts the app.
- Result: `dist/` with `yavcu.exe`, the OBS libraries, plugins and data,
  and Qt.

Project layout:

```
obs-studio/            owner's OBS clone (ignored by git)
third_party/amf/       AMF headers
src/engine/            Engine, FrameTap, AudioPath
src/output/            OutputStage, Presenter (d3d10, d3d11, d3d12),
                       FrameGenerator (none, amf_frc, nv_fruc), Pacer
src/ui/                MainWindow, dialogs, status bar
src/app/               main, Settings, logging
tests/                 unit tests and the self-test
tools/frc_probe/       the AMF FRC probe
docs/                  this spec, the plan, HANDOFF.md
```

## 9. Testing

- **Unit tests, no hardware**: Pacer (rate choice, capping, deadlines),
  new-frame detection logic, the capability table, Settings round trip and
  bad-file handling.
- **Self-test**, `yavcu --selftest`, exit code 0 or 1, prints one line per
  check. It uses a synthetic moving pattern instead of the capture card:
  engine starts and loads plugins; a filter chain applies; each presenter
  (10, 11, 12) presents frames; each available generator doubles the frame
  count; present-interval jitter is within the target.
- **Live checks with the GC573**, run on the owner's machine: picture and
  sound arrive; measured delay against section 7; a 10 minute run without
  dropped frames.
- **Owner's checks**: smoothness, lip sync, whether Fluid Motion Frames
  engages in Driver-assisted mode, filters behaving as they do in OBS.

## 10. Risks

| Risk | Handling |
|---|---|
| AMFFRC does not run on the 7900 XTX under Windows 10 | Step 1 probe. On failure, work stops and the alternatives go to the owner (driver-assisted only; RIFE through ncnn/Vulkan; FSR optical flow with an own warp pass on Direct3D 12). |
| Fluid Motion Frames ignores the app | Reported as found. Built-in mode does not depend on it. |
| Cross-API texture sharing (11 to 12, 11 to 10) misbehaves | Each presenter is proven by the self-test before the next is built. Direct3D 11 is the fallback. |
| Third-party plugins expect the OBS frontend | The OBS frontend API library is shipped without a frontend behind it, so such plugins load and get empty answers. Plugins that cannot live with that are reported as failed. |
| OBS's own NVIDIA filters and VST support need extra SDKs or build options | Built where the OBS preset allows; otherwise listed as not available in HANDOFF.md. |
| NVIDIA path cannot be tested here | Marked untested in the UI and in HANDOFF.md. |

## 11. Accessibility

Standard Qt menus, dialogs and controls only; every control has an
accessible name; the status bar fields are readable by a screen reader;
every function has a menu entry and can be reached from the keyboard.

## 12. Build order

Each step ends in something that runs and is checked before the next.

1. AMF FRC probe (`tools/frc_probe`): interpolates a synthetic pattern on
   this GPU with the Direct3D 11 and Direct3D 12 engines and prints the
   result and per-frame time. Then the OBS engine build.
2. Viewer: window, capture, sound, Direct3D 11 presenter, status bar,
   Capture Device dialog, saved settings.
3. Filters windows for video and audio, with plugin loading.
4. Built-in frame generation on Direct3D 11: `AmfFrc`, Pacer, audio delay.
5. Direct3D 12 and Direct3D 10 presenters, the runtime switch, `AmfFrc` on
   Direct3D 12.
6. Driver-assisted fullscreen mode, `NvFruc`, HANDOFF.md.

## 13. Open points for the implementation plan

Settled on 2026-11-14 (see the plan for steps 1 and 2):

- Qt: the build in OBS's dependency pack (section 8).
- Monitoring: `obs_source_set_monitoring_enabled` plus
  `obs_source_set_audio_mixers(source, 0)` (section 5.5).

Still open, for the later plans:

- Whether the flush-and-confirm sync in FrameTap is enough for the
  Direct3D 12 presenter or a shared fence is needed. A shared fence
  (signalled on libobs's Direct3D 11 device, waited on by the Direct3D 12
  queue) is the candidate for the Direct3D 11 to 12 synchronisation; it
  would also remove FrameTap's on-time wait. It must be probed first, at
  the start of the Direct3D 12 plan.
- How AMF's FRC returns its frames in doubling mode; the probe in step 1
  records it.

## 14. Sources

- AMF FRC header: https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/AMF/master/amf/public/include/components/FRC.h
- AMF FRC API document: https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/AMF/master/amf/doc/AMF_FRC_API.md
- AMF SimpleFRC sample: https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/AMF/master/amf/public/samples/CPPSamples/SimpleFRC/SimpleFRC.cpp
- AMF release history: https://gpuopen.com/advanced-media-framework/
- FidelityFX frame interpolation: https://gpuopen.com/manuals/fidelityfx_sdk/fidelityfx_sdk-page_techniques_frame-interpolation/
- AMD Fluid Motion Frames: https://www.amd.com/en/products/software/adrenalin/afmf.html
- AFMF 2 release note: https://www.amd.com/en/resources/support-articles/release-notes/RN-RAD-WIN-AFMF2-TECH-Preview.html
- NVIDIA NvOFFRUC guide: https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvfruc-programming-guide/index.html
- NVIDIA Smooth Motion: https://www.nvidia.com/en-us/geforce/news/nvidia-app-global-dlss-overrides-rtx-40-series-smooth-motion/
- Streamline DLSS-G guide: https://github.com/NVIDIAGameWorks/Streamline/blob/main/docs/ProgrammingGuideDLSS_G.md
