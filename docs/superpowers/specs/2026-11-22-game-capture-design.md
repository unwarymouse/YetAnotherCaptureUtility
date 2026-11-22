# Game capture: design

Date: 2026-11-22. Plan 22, the second half of the owner's request of 2026-11-22 ("the same window capture function that OBS has ...
window capture another application or game capture a game running on my computer and have it filtered through the app"). Plan 21
(window and display capture, merged at af357fc) built the source choice this plan extends.

Decisions of the owner (2026-11-22):
- The hook: OBS Studio's installed, signed hook first (read-only, from `C:\ProgramData\obs-studio-hook`), this program's own unsigned
  hook as the fallback when OBS is not installed.
- Both capture modes: "Any fullscreen game" (the default) and "A specific window".
- The design below (approved).

Background: OBS's game capture lives in `win-capture`, never loaded by this program because its `obs_module_load` copies hooks into
`C:\ProgramData\obs-studio-hook`, registers a Vulkan layer and starts a compatibility-list download (`docs/notes/obs-build.md`). On the
owner's PC that folder holds OBS Studio 32.0.4's hooks, `graphics-hook32.dll` and `graphics-hook64.dll`, version 1.8.7.0, both with valid
signatures (checked 2026-11-22). `game-capture.c` takes the hook from `get_hook_path()` (`game-capture-file-init.c:150-164`): the
ProgramData copy when present, else the module's own data file; it refuses a hook of a newer major version (`game-capture.c:1652`). The
OBS build left unsigned 32- and 64-bit hooks, inject helpers and graphics-offset helpers in `dist\core\win-capture\data`.

## What the owner gets
- **File > Capture Source...** gains a fourth choice, `&Game` (its page `gamePage`):
  - `Any &fullscreen game` (default) and `A specific &window:` (radio buttons) with the window list (`gameWindowList`, accessible name
    `Game windows`, plan 21's rows) and `&Refresh` (shared rules with the Window page);
  - `Capture the mouse &pointer` (ticked), `Use the &anti-cheat compatibility hook` (ticked, OBS's default), `Include the game's &sound`
    (ticked);
  - a line `Hook: OBS Studio's signed hook (installed)` or `Hook: this program's own hook (unsigned; anti-cheat in online games may block
    it)` (object name `hookLine`), from whether the installed hook files exist.
  The other choices' access keys stay unique on every page (the dialog's existing check rule).
- Works for games in exclusive fullscreen as well as windowed and borderless: Direct3D 9, 10, 11, 12, OpenGL; Vulkan when OBS Studio is
  installed (its registered Vulkan layer).
- Until a game is hooked, the picture page says `Waiting for a game to go fullscreen.` (any fullscreen) or `Waiting for <title>.` (a
  window); capture starts when the hook reports in; when the game ends the page waits again. The capture field names the hooked game's
  window title.
- The game's sound: that game's program sound (application audio capture), set up once the game is hooked, with plan 21's once-only box
  (its text says "window", kept as it is).
- Everything after the source as for a window (filters, scaling, frame generation, preview, screenshots, renderers); only changed frames
  are handed on (plan 21's tap rule for sources that draw themselves).
- Settings: `[capture] kind=game` (the kind warning lists `card, window, display or game`), `game_mode=any|window` (warning
  `capture.game_mode=<value>: expected any or window; the default is used`), `game_anticheat` (true), and plan 21's `window_title`,
  `window_class`, `window_exe`, `cursor`, `window_sound` reused for the Game page's window and ticks.
- Limits (HANDOFF Known limits): OBS and this program cannot game-capture the same game at the same moment (the hook's shared objects are
  per process); a future OBS hook of a newer major version is refused (the log says why); without OBS installed, Vulkan games are not
  captured and the unsigned hook may be blocked by anti-cheat; nothing is written under `C:\ProgramData` or the registry by this program.

## How it works
- **`yavcu-game-capture.dll`**, a libobs plugin built in this tree (`src/game_capture/`, a CMake target like the test plugins):
  - compiled in place (nothing under `obs-studio/` changes): `plugins/win-capture/game-capture.c`, `load-graphics-offsets.c`,
    `app-helpers.c`, `audio-helpers.c`, `cursor-capture.c`, `nt-stuff.c`, `compat-helpers.c` (with a generated `compat-config.h` whose URLs
    are empty), and the libobs Windows helpers they use (`window-helpers`, linked from libobs);
  - `src/game_capture/plugin_main.c` (the program's own, GPL): `obs_module_load` registers only `game_capture_info` (OBS's struct,
    unchanged) after loading the graphics offsets (`load_graphics_offsets` with the module's config path), and starts nothing else;
  - `src/game_capture/hook_files.c` (the program's own, replacing `game-capture-file-init.c`): `get_hook_path(bool b64)` returns
    `C:\ProgramData\obs-studio-hook\graphics-hook<NN>.dll` when that file exists, else `obs_module_file("graphics-hook<NN>.dll")`, and
    no copy, permission change, registry write or download; plus whatever else `game-capture.c` links from the replaced file (stubs that
    do nothing where OBS's did file or registry work).
- **The engine** opens it with `obs_open_module(path, data_path)` + `obs_init_module`, the data path `dist\core\win-capture\data`
  (read-only; the prebuilt helpers, fallback hooks, locale), its config folder the engine's own module config folder; a failure is logged
  and the Game choice greyed with the reason.
- **The source**: `game_capture` with OBS's settings (`capture_mode` `any_fullscreen` or `window`, `window` = `ObsWindowText`,
  `priority`, `capture_cursor`, `anti_cheat_hook`); its `hooked` / `unhooked` signals (title, class, executable) update the engine's
  state: the waiting message, the capture field, and the sound source (`wasapi_process_output_capture` for the hooked window, made on
  `hooked` when sound is on, kept across an `unhooked` with "same executable" priority). The source draws itself, so plan 21's tap rule
  applies.
- **`core/window_match`**: `CaptureKind::Game` (`game`), `GameMode { Any, Window }`; the hook line text from a flag.
- **The dialog**: the Game page (radio buttons switching the window list on and off, the shared window list, the ticks, the hook line).
- **Live check**: `--game` (any fullscreen) and `--game <text>` (a window whose title contains the text), as plan 21's `--window`;
  `run-check.ps1 -Game [text]`.

## Checks
- **Unit tests**: the kind and mode values and parse; the settings round trip and warnings; the hook line texts.
- **Engine check**: `tests/game_capture_target.cpp`, a small Direct3D 11 program (a 320x200 window whose swap chain is cleared to RGB(255,
  128, 0) and presented 60 times a second) started by the check; game capture in window mode on it: within 10 s the source reports hooked
  and the frame tap's newest frame's centre pixel is that colour (within 8); with the installed hook (the log names its path); then again
  with a check-only switch that makes `get_hook_path` take the module's own hook; ending the program: unhooked and waiting within 5 s;
  before and after the section, `C:\ProgramData\obs-studio-hook`'s files (names, sizes, times) and the Vulkan layer keys under
  `HKCU\SOFTWARE\Khronos\Vulkan\ImplicitLayers` are unchanged.
- **ui check**: the Game page by keyboard (the four choices' access keys, the two modes, the list switching, the ticks, the hook line's
  text matching the PC, names, tab order); capturing the test program in window mode (its colour in the window, the capture field); the
  waiting message after it ends; back to the test pattern.
- **Live check**: the controller runs a game with `--game`.
- **Owner step 62**: a game in exclusive fullscreen with Any fullscreen game; once in an online game with anti-cheat, OBS's hook in use
  (the dialog's hook line), and that it is not blocked; the sound.

## Not in this plan
- Game capture's other OBS options (SLI/Crossfire compatibility, limit capture framerate, the hotkey mode, the "capture third-party
  overlays" option); the compatibility list download; installing or registering anything system-wide.
