# OBS engine build (Task 2, 2026-11-14)

Source: `obs-studio\` at fe1ed7955f300efd17fc59f65938388e43d8bb06 (libobs reports `33.0.1-33-gfe1ed7955`).
`git -C obs-studio status --short` printed nothing after the build.

## Toolchain

- Two Visual Studio 2026 installations are present: Build Tools (18.5, MSVC 14.50) and Community
  (18.7, default MSVC 14.51). Only Community has the C++ ATL component
  (`Microsoft.VisualStudio.Component.VC.ATL`), which OBS needs (`obs-virtualcam-module` in
  win-dshow, `obs-qsv11`, and `frontend-tools` through the SDK's `sphelper.h`).
- `scripts\env.ps1` chooses the one toolchain for every build. It asks vswhere
  (`-products * -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.ATL`) for the
  installations, takes the first one whose bundled `cmake.exe`
  (`Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`) exists, and defines `$Root`,
  `$Generator` (`Visual Studio 18 2026`), `$Config` (`RelWithDebInfo`), `$CMake` (that `cmake.exe`,
  4.3.1-msvc1), `$CTest` (the `ctest.exe` beside it) and `$VsInstance`
  (`C:\Program Files\Microsoft Visual Studio\18\Community`). Without such an installation it stops
  with "Visual Studio 2026 with the C++ ATL component (Microsoft.VisualStudio.Component.VC.ATL) is
  required."
- The first OBS build attempt used the Build Tools `cmake.exe` (4.2.3-msvc3), which an earlier
  `env.ps1` picked: configure passed and the build failed with `atlbase.h`, `atlcomcli.h` and
  `atlstr.h` not found.
- `scripts\build-obs.ps1` uses `$CMake` and passes `-DCMAKE_GENERATOR_INSTANCE=$VsInstance`. OBS
  configures `build_x86` itself without passing the instance on, so it is the choice of `cmake.exe`
  that makes the Win32 tree use Community too. A build folder configured with another installation
  must be deleted before it is configured again (a VS generator instance cannot change in an existing
  tree); this was done for `build_x64` and `build_x86` after the failed attempt, and for
  `build\frc_probe` and `build\obs_smoke` when `env.ps1` changed.
- OBS was compiled with MSVC 19.51.36248.0, Windows SDK 10.0.26100.0. OBS itself was not rebuilt
  after the `env.ps1` change.
- `obs_smoke` in the final run (fix round 1): `build\obs_smoke\CMakeCache.txt` names
  `CMAKE_GENERATOR_INSTANCE=C:/Program Files/Microsoft Visual Studio/18/Community`; the compiler that
  CMake recorded for that tree (`build\obs_smoke\CMakeFiles\4.3.1-msvc1\CMakeCXXCompiler.cmake`) is
  `C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/MSVC/14.51.36231/bin/Hostx64/x64/cl.exe`,
  version 19.51.36248.0, the same compiler as OBS. Built at `/W4` without warnings.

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

These are exactly the 28 names compiled into libobs's core module list. That list lives in
`obs-studio\build_x64\libobs\obs-core-modules.c`, a file generated at configure time; the source
tree has only the template `obs-studio\libobs\obs-core-modules.c.in`
(filled in by `obs-studio\libobs\cmake\obs-core-modules.cmake`).

## Loading the core plugins outside OBS Studio

- With the plan's `main.cpp`, `obs_load_core_modules()` crashed the process (exit code
  -1073740791, 0xC0000409) while initialising `frontend-tools`, after logging
  `Tried to call obs_frontend_get_main_window with no callbacks!`.
- Seven core plugins import `obs-frontend-api.dll` and expect the OBS Studio main window:
  frontend-tools, aja-output-ui, asio-output-ui, decklink-output-ui, decklink-captions, obs-vst3,
  win-asio.
- Leaving them out of `dist` does not work, and `obs_add_disabled_module` does not apply to core
  plugins; the safe list does (details and source references in the next section). `obs_smoke`
  puts exactly `win-dshow`, `win-wasapi` and `obs-filters` on the safe list.

## What the bundled plugins do when they load

All references are to `obs-studio\` at fe1ed7955.

- **The module config path resolves against the working directory when `obs_startup` gets null.**
  `obs_init` stores the path only when one is given (`libobs/obs.c:1267-1268`).
  `obs_module_get_config_path` (`libobs/obs-module.c:394-406`) copies that path (empty when null,
  line 398), adds `/` only when it is not empty (399-400) and appends `<module name>/<file>`
  (401-403), so with null the result is the relative path `<module name>/...` and plugins create
  their folders in the working directory, which is `dist\bin\64bit`. Earlier `obs_smoke` runs left
  `rtmp-services\`, `text-freetype2\` and `win-capture\` there (removed in fix round 1).
- **`rtmp-services` starts its service updater at load and contacts obsproject.com.**
  `obs_module_load` (`plugins/rtmp-services/rtmp-services-main.c:93`) builds the update URL from
  `RTMP_SERVICES_URL` (line 111) and calls `update_info_create` (line 114) when
  `ENABLE_SERVICE_UPDATES` is defined (line 107). The URL defaults to
  `https://obsproject.com/obs2_update/rtmp-services` (`plugins/rtmp-services/CMakeLists.txt:6-7`), and
  this build has `ENABLE_SERVICE_UPDATES:BOOL=ON` in `build_x64\CMakeCache.txt`.
- **`win-capture` updates `C:\ProgramData\obs-studio-hook` at load.** `obs_module_load`
  (`plugins/win-capture/plugin-main.c:104`) calls `init_hook_files()` (line 149), which runs
  `update_hook_file` for 64 and 32 bit (`plugins/win-capture/game-capture-file-init.c:338-348`).
  `update_hook_file` (lines 174-274) copies `graphics-hook<NN>.dll` and `obs-vulkan<NN>.json` from
  `..\..\core\win-capture\data` into the ProgramData folder when they are missing (212-231) or when
  the bundled hook has a higher version (250-264). When the process is elevated it also changes that
  folder's permissions: `add_aap_perms` (lines 44-102, `SetNamedSecurityInfoW` at 84) grants
  ALL_APP_PACKAGES read/execute and BUILTIN\Users read/write/execute (called at 220-221 and 233-234).
  After each successful update `init_vulkan_registry` (lines 280-336) registers the json as a Vulkan
  implicit layer under `SOFTWARE\Khronos\Vulkan\ImplicitLayers` (line 169): in HKLM when elevated,
  otherwise in HKCU (318-328), and when elevated it deletes an existing HKCU entry first (300-307).
  It also starts its own compatibility-list updater from `https://obsproject.com/obs2_update/win-capture`
  (`plugin-main.c:112-124`, URL in `plugins/win-capture/CMakeLists.txt:13`).
- **The loader stops at the first core plugin missing on disk.** `load_core_modules`
  (`libobs/obs-core-modules-loader-win.c:30-66`) walks the 28 names in order and, when one is not
  found, logs `Failed to load core module <name>` and `break`s (lines 58-61); the plugins after it
  are never tried, and `obs_load_core_modules()` still returns true. Removing a plugin from `dist`
  is therefore not a way to skip it.
- **The safe list is the way to skip core plugins.** `load_all_callback`
  (`libobs/obs-module.c:481`) checks `is_safe_module` first (lines 496-500): with a non-empty safe
  list (`is_safe_module`, 445-456) any plugin not on it is logged as
  `Skipping module '<name>', not on safe list` and recorded as disabled without being loaded. The
  disabled list is ignored for core plugins (`info->type != OBS_MODULE_TYPE_CORE`, line 502). Call
  `obs_add_safe_module(name)` for each wanted plugin after `obs_startup` and before
  `obs_load_core_modules()`.

**Rule for the app:** pass a module config folder outside `dist` to `obs_startup`, put only the
plugins the app needs on the safe list, and never load `win-capture`.

## Side effect on the owner's installed OBS Studio during this task

One intermediate `obs_smoke` run of the first Task 2 attempt (before commit 71ee914; `win-capture`
was on the safe list and the process ran elevated) let `win-capture`'s `update_hook_file` change
`C:\ProgramData\obs-studio-hook`, the folder the installed OBS Studio 32.0.4 uses:

- `graphics-hook32.dll` was replaced by this build's unsigned 1.8.8.0 instead of the installed
  OBS's signed 1.8.7.0 (write time 2026-11-14 04:10:51).
- `obs-vulkan32.json` and `obs-vulkan64.json` were rewritten with identical content (same write
  time).
- `graphics-hook64.dll` was in use (error 32) and stayed 1.8.7.0.

Every later run left the folder unchanged (listings in the Task 2 report). The replaced dev build of
`graphics-hook32.dll` is kept at `build\hook-folder-backup\` (ignored).

The folder was restored on 2026-11-14 on the owner's instruction. State checked on 2026-11-14 in
final wave part C with `Get-FileHash` (SHA-256) against
`C:\Program Files\obs-studio\data\obs-plugins\win-capture` (installed OBS Studio 32.0.4): all four
files are hash-identical to the installed OBS's.

| File in `C:\ProgramData\obs-studio-hook` | SHA-256 | Same as the installed OBS's |
|---|---|---|
| `graphics-hook32.dll` (1.8.7.0, signature valid) | `64F1DC6B6562D838A240D1C21E74D4159D8E56D2A773B91D144E53DA6C31530E` | yes |
| `graphics-hook64.dll` (1.8.7.0, signature valid) | `DB8D7EA45C7D29D02740EF5CA8EC3D957DCBF8A0D4082C0E051F8165AC392E56` | yes |
| `obs-vulkan32.json` | `C16E0707AE66AD71E8A0720AEB6E6997A1017F19762333452AEF692115A9AB41` | yes |
| `obs-vulkan64.json` | `7B6B0813FB58B276847A8583EB5C3F94AEE7D7AD0AE3A1EF6133D5D8771F20F4` | yes |

The two json files still carry the write time 2026-11-14 04:10:51 of the rewrite; their content is
the installed OBS's. The part C runs left the folder's listing (names, sizes, write times)
unchanged.

## Machine-wide folders libobs shares with the installed OBS

- **Shader cache, `C:\ProgramData\obs-studio\shader-cache`.** libobs's Direct3D 11 renderer
  (`libobs-d3d11`) reads compiled shaders from this folder, writes the ones it compiles, and can
  delete an entry it finds corrupt. Entries are keyed by the shader text, so the app and the
  installed OBS share the entries of identical shaders and add their own; the cache is additive.
  The folder cannot be redirected without changing `obs-studio`, which this project does not do.
- State on 2026-11-14: 161 files (334,056 bytes), newest write time 2025-12-23 05:11:38. The
  listings (names, sizes, write times) taken before the final wave's real-card runs of 2026-11-14
  and after them (`build\final-runs\folders-before.txt` and `build\final-runs\folders-after.txt`,
  ignored build output) were identical: those runs neither added nor changed nor deleted an entry.
  The same holds for the final runs on c7d7f90 (`folders-before-final.txt`,
  `folders-after-final.txt`, 15:10 to 15:24): still 161 files, newest 2025-12-23 05:11:38.

## obs_smoke output (final run of fix round 1, `dist\bin\64bit\obs_smoke.exe`)

Complete and verbatim; the process exit code was 0.

```
module config path: %USERPROFILE%/AppData/Local/Temp/yavcu-obs-smoke/plugin_config
info: CPU Name: AMD Ryzen 9 9950X3D 16-Core Processor          
info: CPU Speed: 4300MHz
info: Physical Cores: 16, Logical Cores: 32
info: Physical Memory: 63062MB Total, 32990MB Free
info: Windows Version: 10.0 Build 19045 (release: 22H2; revision: 6466; 64-bit)
info: Running as administrator: true
info: Windows 10/11 Gaming Features:
info: 	Game DVR: On
info: 	Game Mode: Probably On (no reg key set)
info: Sec. Software Status:
info: 	Microsoft Defender Antivirus: enabled (AV)
info: 	Windows Firewall: enabled (FW)
debug: canvas 'Main' (6c69626f-6273-4c00-9d88-c5136d61696e) created
[PASS] obs_startup
libobs 33.0.1-33-gfe1ed7955
info: ---------------------------------
info: audio settings reset:
	samples per sec: 48000
	speakers:        2
	max buffering:   960 milliseconds
	buffering type:  dynamically increasing
[PASS] obs_reset_audio2
info: ---------------------------------
info: Initializing D3D11...
info: Available Video Adapters: 
info: 	Adapter 0: AMD Radeon RX 7900 XTX
info: 	  Dedicated VRAM: 25707913216 (23.9 GiB)
info: 	  Shared VRAM:    33062834176 (30.8 GiB)
info: 	  PCI ID:         1002:744c
info: 	  HAGS Status:    Disabled (Default: No, Driver status: Unsupported)
info: 	  Driver Version: 32.0.31019.2002
info: 	  output 0:
	    name=RTK UHD
	    pos={0, 0}
	    size={960, 720}
	    attached=true
	    refresh=42
	    bits_per_color=8
	    space=RGB_FULL_G22_NONE_P709
	    primaries=[r=(0.639648, 0.330078), g=(0.299805, 0.599609), b=(0.150391, 0.059570), wp=(0.312500, 0.329102)]
	    relative_gamut_area=[709=0.998664, P3=0.736186, 2020=0.528164]
	    sdr_white_nits=80
	    nit_range=[min=0.500000, max=270.000000, max_full_frame=270.000000]
	    dpi=96 (100%)
	    id=\\?\DISPLAY#RTK640E#7&1a33d6cf&0&UID260#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}
	    alt_id=\\.\DISPLAY1
info: 	  output 1:
	    name=DP
	    pos={-1097, 0}
	    size={1097, 617}
	    attached=true
	    refresh=59
	    bits_per_color=8
	    space=RGB_FULL_G22_NONE_P709
	    primaries=[r=(0.638672, 0.338867), g=(0.314453, 0.626953), b=(0.156250, 0.056641), wp=(0.313477, 0.329102)]
	    relative_gamut_area=[709=1.028479, P3=0.758165, 2020=0.543932]
	    sdr_white_nits=80
	    nit_range=[min=0.500000, max=270.000000, max_full_frame=270.000000]
	    dpi=96 (100%)
	    id=\\?\DISPLAY#JRY2150#7&1a33d6cf&0&UID256#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}
	    alt_id=\\.\DISPLAY2
info: 	Adapter 1: AMD Radeon(TM) Graphics
info: 	  Dedicated VRAM: 2119966720 (2.0 GiB)
info: 	  Shared VRAM:    33062834176 (30.8 GiB)
info: 	  PCI ID:         1002:13c0
info: 	  HAGS Status:    Disabled (Default: No, Driver status: Unsupported)
info: 	  Driver Version: 32.0.21043.12001
info: Loading up D3D11 on adapter AMD Radeon RX 7900 XTX (0)
info: D3D11 loaded successfully, feature level used: b000
info: DXGI increase maximum frame latency success
info: ---------------------------------
info: video settings reset:
	base resolution:   1920x1080
	output resolution: 1920x1080
	downscale filter:  Bilinear
	fps:               120/1
	format:            BGRA
	YUV mode:          None
info: GPU conversion not available for format: 7
info: NV12 texture support not available
obs_reset_video returned 0
[PASS] obs_reset_video with libobs-d3d11 at 120 fps
warning: Skipping module 'aja', not on safe list
warning: Skipping module 'aja-output-ui', not on safe list
warning: Skipping module 'asio-output-ui', not on safe list
warning: Skipping module 'coreaudio-encoder', not on safe list
warning: Skipping module 'decklink', not on safe list
warning: Skipping module 'decklink-captions', not on safe list
warning: Skipping module 'decklink-output-ui', not on safe list
warning: Skipping module 'frontend-tools', not on safe list
warning: Skipping module 'image-source', not on safe list
warning: Skipping module 'nv-filters', not on safe list
warning: Skipping module 'obs-ffmpeg', not on safe list
debug: ---------------------------------
debug: Loading module: obs-filters.dll
warning: Skipping module 'obs-nvenc', not on safe list
warning: Skipping module 'obs-outputs', not on safe list
warning: Skipping module 'obs-qsv11', not on safe list
warning: Skipping module 'obs-text', not on safe list
warning: Skipping module 'obs-transitions', not on safe list
warning: Skipping module 'obs-vst', not on safe list
warning: Skipping module 'obs-vst3', not on safe list
warning: Skipping module 'obs-webrtc', not on safe list
warning: Skipping module 'obs-x264', not on safe list
warning: Skipping module 'rtmp-services', not on safe list
warning: Skipping module 'text-freetype2', not on safe list
warning: Skipping module 'vlc-video', not on safe list
warning: Skipping module 'win-asio', not on safe list
warning: Skipping module 'win-capture', not on safe list
debug: ---------------------------------
debug: Loading module: win-dshow.dll
debug: ---------------------------------
debug: Loading module: win-wasapi.dll
[PASS] obs_load_core_modules
[PASS] wasapi_input_capture is registered (win-wasapi loaded)
[PASS] gain_filter is registered (obs-filters loaded)
[PASS] dshow_input is registered (win-dshow loaded)
capture devices: 2
  AVerMedia HD Capture GC573 1
  AVerMedia U3 Video Capture
info: Freeing OBS context data
debug: canvas 'Main' (6c69626f-6273-4c00-9d88-c5136d61696e) destroyed
memory leaks: 0
[PASS] no memory leaks after obs_shutdown
RESULT: PASS
```
