# OBS engine build (Task 2, 2026-11-14)

Source: `obs-studio\` at fe1ed7955f300efd17fc59f65938388e43d8bb06 (libobs reports `33.0.1-33-gfe1ed7955`).
`git -C obs-studio status --short` printed nothing after the build.

## Toolchain

- Two Visual Studio 2026 instances are installed: Build Tools (18.5, MSVC 14.50) and Community
  (18.7, default MSVC 14.51). Only Community has the C++ ATL component
  (`Microsoft.VisualStudio.Component.VC.ATL`).
- The first OBS build used the Build Tools `cmake.exe` (4.2.3-msvc3), which the original `env.ps1`
  picked. With it the generator used the Build Tools instance and the build failed: `atlbase.h`,
  `atlcomcli.h` and `atlstr.h` not found in `obs-virtualcam-module` (libdshowcapture), `obs-qsv11`
  and `frontend-tools` (via the SDK's `sphelper.h`). Configure itself had passed.
- `scripts\env.ps1` now chooses the toolchain for every build: it asks vswhere for a Visual Studio
  2026 installation (`-version '[18.0,19.0)'`) with `Microsoft.VisualStudio.Component.VC.ATL`, takes
  the first one that has its bundled `cmake.exe`, and defines `$CMake` (that `cmake.exe`, 4.3.1-msvc1),
  `$CTest` and `$VsInstance` (`C:\Program Files\Microsoft Visual Studio\18\Community`). Without such an
  installation it stops with "Visual Studio 2026 with the C++ ATL component ... is required."
- `scripts\build-obs.ps1` uses `$CMake` and passes `-DCMAKE_GENERATOR_INSTANCE=$VsInstance`. OBS
  configures `build_x86` itself without passing the instance on, so it is the choice of `cmake.exe`
  that makes the Win32 tree use Community too. A build folder configured with another instance must
  be deleted before it is configured again (a VS generator instance cannot change in an existing
  tree); this was done for `build_x64` and `build_x86` after the failed attempt, and for
  `build\frc_probe` and `build\obs_smoke` when `env.ps1` changed.
- OBS was compiled with MSVC 19.51.36248.0, Windows SDK 10.0.26100.0. `obs_smoke` is now built with
  the same Community toolchain (MSVC 19.51.36248.0); after the rebuild `dist\bin\64bit\obs_smoke.exe`
  printed `RESULT: PASS`. OBS itself was not rebuilt after the `env.ps1` change.

## Configure options

`cmake --preset windows-x64 -DENABLE_BROWSER=OFF -DENABLE_WEBSOCKET=OFF -DENABLE_SCRIPTING=OFF
-DCMAKE_GENERATOR_INSTANCE=C:/Program Files/Microsoft Visual Studio/18/Community`

No other option was switched off. Configure printed CMake dev warnings only (no version found for
Detours, LibAJANTV2, Libspeexdsp, Librnnoise).

## Timing

- Attempt 1 (dependency download, configure, build up to the ATL errors): 1.0 minute.
- Attempt 2 (fresh trees, configure, full build, development install): 1.7 minutes, exit 0,
  last line `OBS build complete.`

## Dependency packs (`obs-studio\.deps`)

- `obs-deps-2026-10-23-x64`
- `obs-deps-2026-10-23-x86`
- `obs-deps-qt6-2026-10-23-x64`
- Qt version: 6.11.1 (`PACKAGE_VERSION` is set in `Qt6ConfigVersionImpl.cmake`, which
  `Qt6ConfigVersion.cmake` includes; the plan's `Select-String` on `Qt6ConfigVersion.cmake` finds no
  version line).

## Paths

All ten paths of the plan's Step 3 exist as written; no path differed.

## CMake prefix list for consumers

The plan's list works unchanged: `obs-studio/build_x64/install-dev` plus the glob
`obs-studio/.deps/obs-deps-20*-x64` (SIMDe 0.8.2 is found in `obs-deps-2026-10-23-x64/include`;
the glob does not match the `obs-deps-qt6-...` folder).

## dist\core

aja, aja-output-ui, asio-output-ui, coreaudio-encoder, decklink, decklink-captions,
decklink-output-ui, frontend-tools, image-source, nv-filters, obs-ffmpeg, obs-filters, obs-nvenc,
obs-outputs, obs-qsv11, obs-text, obs-transitions, obs-vst, obs-vst3, obs-webrtc, obs-x264,
rtmp-services, text-freetype2, vlc-video, win-asio, win-capture, win-dshow, win-wasapi

These are exactly the 28 names compiled into libobs's core module list (`obs-core-modules.c`).

## Loading the core plugins outside OBS Studio

- With the plan's `main.cpp`, `obs_load_core_modules()` crashed the process (exit code
  -1073740791, 0xC0000409) while initialising `frontend-tools`, after logging
  `Tried to call obs_frontend_get_main_window with no callbacks!`.
- Seven core plugins import `obs-frontend-api.dll` and expect the OBS Studio main window:
  frontend-tools, aja-output-ui, asio-output-ui, decklink-output-ui, decklink-captions, obs-vst3,
  win-asio.
- Leaving them out of `dist` does not work: `load_core_modules`
  (`libobs/obs-core-modules-loader-win.c`) stops at the first core plugin missing from disk
  (`Failed to load core module aja-output-ui`) yet `obs_load_core_modules()` still returns true,
  and win-dshow was never loaded. `dist` therefore keeps all 28.
- `obs_add_disabled_module` does not apply to core plugins (`load_all_callback` in
  `libobs/obs-module.c` skips the disabled list for `OBS_MODULE_TYPE_CORE`). The safe list does:
  after `obs_add_safe_module(name)` for each wanted plugin, every other core plugin is logged as
  `Skipping module '...', not on safe list` and not opened. `obs_smoke` uses this.
- `win-capture` copies its game-capture hook into the machine-wide `C:\ProgramData\obs-studio-hook`
  when it loads (`update_hook_file`, upgrade only). One `obs_smoke` run with win-capture on the safe
  list replaced `graphics-hook32.dll` (1.8.7.0 from the installed OBS Studio 32.0.4, now 1.8.8.0 from
  this build) and `obs-vulkan32.json` / `obs-vulkan64.json`; `graphics-hook64.dll` was in use
  (error 32) and stayed 1.8.7.0. `obs_smoke` now leaves win-capture off its safe list; the run after
  that left the folder untouched.

## obs_smoke output (final run, `dist\bin\64bit\obs_smoke.exe`)

The display description lines that libobs prints for each monitor are shortened to `...` here.

```
info: CPU Name: AMD Ryzen 9 9950X3D 16-Core Processor
info: Physical Cores: 16, Logical Cores: 32
info: Windows Version: 10.0 Build 19045 (release: 22H2; revision: 6466; 64-bit)
info: Running as administrator: true
debug: canvas 'Main' (6c69626f-6273-4c00-9d88-c5136d61696e) created
[PASS] obs_startup
libobs 33.0.1-33-gfe1ed7955
info: audio settings reset: samples per sec: 48000, speakers: 2
[PASS] obs_reset_audio2
info: Initializing D3D11...
info: 	Adapter 0: AMD Radeon RX 7900 XTX ...
info: 	Adapter 1: AMD Radeon(TM) Graphics ...
info: Loading up D3D11 on adapter AMD Radeon RX 7900 XTX (0)
info: D3D11 loaded successfully, feature level used: b000
info: video settings reset: base 1920x1080, output 1920x1080, Bilinear, fps 120/1, BGRA
info: GPU conversion not available for format: 7
info: NV12 texture support not available
obs_reset_video returned 0
[PASS] obs_reset_video with libobs-d3d11 at 120 fps
warning: No AJA devices found, skipping loading AJA plugin
warning: Failed to initialize module 'aja.dll'
warning: Skipping module 'aja-output-ui', not on safe list
warning: Skipping module 'asio-output-ui', not on safe list
warning: [CoreAudio encoder]: CoreAudio AAC encoder not installed on the system or couldn't be loaded
warning: A DeckLink iterator could not be created.  The DeckLink drivers may not be installed
warning: Failed to initialize module 'decklink.dll'
warning: Skipping module 'decklink-captions', not on safe list
warning: Skipping module 'decklink-output-ui', not on safe list
warning: Skipping module 'frontend-tools', not on safe list
info: [NVIDIA Audio Effects:] NVIDIA denoiser disabled, redistributable not found or could not be loaded.
info: [NVIDIA VIDEO FX]: FX disabled, redistributable not found or could not be loaded.
info: LoadLibrary failed for 'nvEncodeAPI64.dll': The specified module could not be found.
warning: Failed to initialize module 'obs-nvenc.dll'
warning: Skipping module 'obs-vst3', not on safe list
info: [vlc-video]: VLC 3.0.21 Vetinari found, VLC video source enabled
warning: Skipping module 'win-asio', not on safe list
warning: Skipping module 'win-capture', not on safe list
[PASS] obs_load_core_modules
[PASS] dshow_input is registered (win-dshow loaded)
capture devices: 2
  AVerMedia HD Capture GC573 1
  AVerMedia U3 Video Capture
info: Freeing OBS context data
memory leaks: 0
RESULT: PASS
exit code: 0
```

(Some log lines are condensed onto one line above; the module loading lines without a message and
two `Failed to get ... NVIDIA ... version info size` errors from nv-filters are omitted. The full
output of the run is in the Task 2 report.)
