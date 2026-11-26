# Preferred GPU: design

Date: 2026-11-26. Plan 23, the last of Lossless Scaling's options the owner chose (option C, 2026-11-22; HDR skipped). Lossless
Scaling's name (Preferred GPU), so its advice carries over (`<owner's notes>\Lossless_Scaling_3.2.2_Options_Reference.docx`). Design
approved by the owner on 2026-11-26.

Background: today the whole program uses the first adapter DXGI lists: libobs (`ovi.adapter = 0` in `src/engine/engine.cpp`), and
the Direct3D 11, 12 and 10 output devices (`EnumAdapters1(0, ...)` in `src/output/d3d1x_output_device.cpp`). The frame tap shares its
textures from libobs's device to the output stage's device by NT handle, which needs both on the same adapter. The owner's PC has an
AMD Radeon RX 7900 XTX and the processor's AMD Radeon(TM) Graphics.

## Decisions (owner, 2026-11-26)
- One choice moves the whole program (capture, OBS's canvas, scaling, frame generation, presenting) to the chosen adapter; frames
  never cross between adapters inside the program.
- In the Video menu; it takes effect at the next start, with an offer to restart now.

## What the owner gets
- **Video > `Preferred &GPU`** (object name `preferredGpu`), after `Rendere&r` if that submenu exists, else at the end of the Video
  menu before its last separator group: `&Automatic` (object name `gpuAutomatic`; the first adapter, today's behaviour, the default),
  then one entry per adapter, `&1 <adapter name>`, `&2 <adapter name>`, ... (object names `gpu1`, `gpu2`, ...), exclusive ticks;
  the tick is on the saved choice (Automatic when the saved adapter is missing). Status tip of the submenu: `The graphics card the
  whole program uses: capture, scaling, frame generation and presenting. Takes effect when the program starts again.`
- Choosing an entry other than the ticked one saves it and shows a question box: title `Preferred GPU`, text `Restart now to use
  <entry name without its number>?` (Automatic: `Restart now to use the first GPU?`), buttons Yes (default) and No. Yes: the program
  saves its settings, starts itself again with the same command line and quits. No: the message `The preferred GPU is used at the
  next start.`
- The advanced status bar's GPU field (or, if there is none, the existing renderer field's tooltip and accessible description)
  names the adapter in use.
- Settings: `[video] gpu=<adapter name>` (empty or missing: Automatic). Two adapters with the same name: the second and later are
  written `<name> #2`, `#3`, ... in list order. Unknown values are kept as they are (the adapter may come back).
- A saved adapter that is not found at start: the program uses the first adapter and shows once per start, as a pop-up (the
  program's notice style), `The preferred GPU <name> was not found; the first GPU is used.` The setting is kept.
- A chosen adapter on which libobs cannot start its graphics: the program starts again on the first adapter (in the same run, before
  any window is shown, as libobs's start is retried) and shows `The preferred GPU <name> could not start (<reason>); the first GPU is
  used.` once. The renderers' existing fallback to Direct3D 11 applies on the chosen adapter as on any.

## How it works
- `core/gpu_choice.{h,cpp}` (pure, unit-tested): `struct AdapterRow { std::string name; }` lists in DXGI order; `AdapterNames(rows)`
  gives the written names with `#2`...; `FindAdapter(names, saved)` returns the index or -1; the menu texts and messages.
- `engine/adapters.{h,cpp}`: enumerates with `IDXGIFactory1::EnumAdapters1`, leaving out software adapters
  (`DXGI_ADAPTER_FLAG_SOFTWARE`); returns rows and the DXGI index of each.
- The chosen DXGI index is decided once at start (main window start-up) and given to the engine (`ovi.adapter`) and to the output
  stage, whose three output devices use `EnumAdapters1(index, ...)` instead of 0; the frame tap, presenters, the generator and AMF
  FRC use the devices they are given, so they follow. The preview window uses the same stage settings and so the same adapter.
- The status bar reads the adapter name from the engine (libobs's `gs_get_adapter_name` or the DXGI row).

## Checks
- **Unit tests:** names with `#2`, find by name, missing, empty (Automatic), the settings round trip, the menu texts and messages.
- **Engine check:** a section that starts the engine on each adapter in the list (both on the owner's PC; one on a one-adapter PC,
  printed): the engine reports that adapter's name, the test pattern's frames arrive through the frame tap.
- **Selftest:** when a second adapter exists, a short run on it: the presenters' basic lines and one generator bench case (printed
  figures; judged as on the first adapter's lines that are not about speed).
- **ui check:** the submenu (place, object names, texts, unique access keys, ticks, status tip), choosing an entry saves it and shows
  the question (answered No by the check: the message), the missing-adapter notice through a check-only override.
- **Live check:** `--gpu <number|name>` (number as in the menu, 0 = Automatic) and `run-check.ps1 -Gpu`; the report prints the
  adapter used.
- **Owner step 63:** choose the integrated card, restart, check the picture, the sound and frame generation; then choose Automatic.

## Known limits
- With the display connected to the other adapter, Windows copies each presented frame across adapters (some delay), and Driver frame
  generation (AFMF) and the driver's own fullscreen belong to the display's adapter.
- Game capture of a game drawing on the other adapter uses OBS's slower shared-memory capture.
- AMD's frame rate conversion needs an AMD adapter (both are AMD on the owner's PC).

## Not in this plan
- Separate adapters for capture and for scaling/generation (frames copied between adapters).
- Changing the adapter without a restart.
