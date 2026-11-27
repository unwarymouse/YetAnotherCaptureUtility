# ReShade Effects as a Filter Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A video filter type `ReShade effect` in Video > Filters...: the program compiles a ReShade `.fx` file itself with ReShade's own open-source effect compiler and runs one of its techniques on the captured picture at the source's size, before the frame tap, scaling and frame generation; its settings (one per uniform, from the effect's UI annotations) are OBS properties in the filter window, reachable and named for the keyboard and the screen reader; it is added, ordered, switched off and on, removed and saved like any filter.

**Architecture:** ReShade 6.8.0's preprocessor, lexer, parser, symbol table and HLSL code generator are vendored unchanged into `third_party/reshadefx/` and built as their own static library. `src/reshade/` holds the program's code: `effect_compiler` (preprocess with ReShade's standard macros and the filter's definitions, parse, HLSL per entry point, no device), `effect_settings` (pure: uniforms and annotations to setting descriptions, setting values and special uniforms to the uniform buffer's bytes), `effect_runtime` (D3DCompile to shader model 5, the effect's textures, samplers and uniform buffer on a given `ID3D11Device`, one technique's passes from an input texture into an output texture), all three in the new library `yavcu_reshade` (no libobs); and `reshade_filter` (the libobs filter `yavcu_reshade_filter`, compiled into `yavcu_engine` and registered by the engine as its own types are). In `video_render` the filter draws its parent into its own `gs_texrender` at the source's size, takes libobs's `ID3D11Device` (`gs_get_device_obj`) and the textures (`gs_texture_get_obj`), swaps in a private `ID3DDeviceContextState` (`ID3D11DeviceContext1::SwapDeviceContextState`), recompiles when a setting that needs it changed (cached per preprocessed text), runs the technique, swaps libobs's state back and draws the output with libobs's default effect; without a compiled effect it passes the picture through (`obs_source_skip_video_filter`). The filter panel (plan 15's `FilterPanel`) gets the effect's defaults through the filter and two keyboard fixes (info texts and multi-line texts). `[reshade] last_folder` keeps the folder last used.

**Tech Stack:** C++20 (the program), C++17 (ReShade's files, as `ReShadeFX.vcxproj` builds them), MSVC, Direct3D 11 / 11.1, `D3DCompile`, libobs 33.0.1 (`obs_source_info`, `gs_texrender_*`, `gs_get_device_obj`, `gs_texture_get_obj`), OBS's properties panel (plan 15), Qt 6 (`QImageReader`), `tests/check.h`, the engine check, the ui check.

**Spec:** `docs/superpowers/specs/2026-11-26-reshade-filter-design.md` (binding; approved by the owner on 2026-11-26). Decisions this plan adds:

1. **The pinned compiler.** Tag `v6.8.0` of `crosire/reshade` (the newest tag, committed 2026-08-02, commit `18deaa52de0c425a78b329e9cb3c497281cd00ec`; the repository has no GitHub releases, only tags). The files, all from `source/` at that tag, are the preprocessor, lexer, parser, symbol table, expression and HLSL generator: `effect_codegen.hpp`, `effect_codegen_hlsl.cpp`, `effect_expression.cpp`, `effect_expression.hpp`, `effect_lexer.cpp`, `effect_lexer.hpp`, `effect_module.hpp`, `effect_parser.hpp`, `effect_parser_exp.cpp`, `effect_parser_stmt.cpp`, `effect_preprocessor.cpp`, `effect_preprocessor.hpp`, `effect_symbol_table.cpp`, `effect_symbol_table.hpp`, `effect_symbol_table_intrinsics.inl`, `effect_token.hpp`, and `LICENSE.md` from the repository's root. Left out: `effect_codegen_dxbc.cpp` and `effect_codegen_dxil.cpp` (they need ReShade's `com_ptr.hpp` and DXC; the program runs `D3DCompile` itself, as the spec says), `effect_codegen_glsl.cpp` and `effect_codegen_spirv.cpp` (other targets; SPIR-V headers). The implementer downloads them in Task 1 (not at plan time) and checks each file's SHA-256 against the list in Task 1; a file that differs stops the task. The files are untrusted data until they pass the check: downloaded into a new empty folder outside the repository, passed by path, never run (they are only compiled, as the owner asked).
2. **Where the code lives.** `yavcu_reshade` (new static library: `reshade/effect_compiler`, `reshade/effect_settings`, `reshade/effect_runtime`; links `reshadefx`, `yavcu_core`, `Qt6::Gui`, `d3d11`, `d3dcompiler`) has no libobs, so the unit tests use it. `reshade/reshade_filter.{h,cpp}` is compiled into `yavcu_engine` (which has libobs) and the engine registers it; `yavcu_engine` links `yavcu_reshade` publicly. The test shaders are the program's own, in `tests/reshade/` (written in Task 1 and Task 3 of this plan; no third-party shader is ever copied into the repository); the checks find them through the compile definition `YAVCU_RESHADE_TESTS="${CMAKE_SOURCE_DIR}/tests/reshade"` given to the unit tests, the engine check and the ui check's file only.
3. **Setting keys.** `shaders_folder`, `effect` (the path relative to the folder as listed, such as `SweetFX\CAS.fx`; empty: no effect), `technique` (a technique's name; empty: the first), `definitions`. A uniform's setting is `<effect>|<uniform name>`, a vector's component `<effect>|<uniform name>.x` (`.y`, `.z`, `.w`), a category's group `<effect>|category:<category>`: values stay with their effect, so choosing another effect and back keeps them, and filters.json (and later profiles) carries them. The Status text is not a setting: it is the `status` property's long description, which OBS's panel shows as the row's text.
4. **Which uniforms become settings, and how.** Every uniform without a `source` annotation that is a numeric scalar or vector (not a matrix, not an array; not `hidden = true`, not `noedit = true`, not `ui_type = "hidden"`), in the file's order: a `bool` is a tick (whatever its `ui_type`, as ReShade's overlay does; Deband's `bool ... ui_type = "radio"` is one); `combo`, `list` or `radio` with `ui_items` on a scalar is a list of the items (value 0, 1, ...); `color` on a `float3` or `float4` is a colour picker (OBS's colour, or colour with alpha for `float4`); any other scalar is a slider for `slider` or `drag` with both `ui_min` and `ui_max` (an int slider for `int` and `uint`), else a number field; a vector without a colour type gives one control per component labelled `<label> X`, `<label> Y`, ..., each by the scalar rule (the spec's "one number field per component", with a slider where the annotations give one; flagged). Without `ui_step` a float slider steps a hundredth of its range, a float number field 0.01, int ones 1; a number field without `ui_min`/`ui_max` runs from -1000000 to 1000000. A `ui_category` group sits where its first uniform is and holds its uniforms in the file's order.
5. **The Effect list's first entry.** `None` (value empty), so that "No effect chosen" has an entry to choose; the `.fx` files follow (also in subfolders), sorted case-insensitively by their relative paths with backslashes. A text the spec does not give; flagged.
6. **The compile cache.** The key is the preprocessor's output (it holds every included file, the definitions and the size, so it is the spec's "file contents, definitions, size"); an entry holds the parsed module and the entry points' bytecode; at most 8 entries per filter (the oldest goes). The preprocessor runs at every recompile (it is fast); a cache hit skips the parser and `D3DCompile`. A change of the technique alone makes the runtime again from the cached entry.
7. **Definitions wait for the typing.** OBS's multi-line text sends every keystroke; a changed `definitions` text recompiles once it has stayed the same for 500 ms (the folder, the effect and the technique recompile at the next render).
8. **The macros.** ReShade's standard macros first, so a definition cannot change them (ReShade's preprocessor keeps a name's first definition): `__RESHADE__` 60800, `__RESHADE_PERMUTATION__` 0, `__RESHADE_PERFORMANCE_MODE__` 0, `__VENDOR__` 0, `__DEVICE__` 0, `__RENDERER__` 45056 (0xb000, Direct3D 11), `__APPLICATION__` 0, `BUFFER_WIDTH`, `BUFFER_HEIGHT` (the source's size), `BUFFER_RCP_WIDTH` `(1.0 / BUFFER_WIDTH)`, `BUFFER_RCP_HEIGHT` `(1.0 / BUFFER_HEIGHT)`, `BUFFER_COLOR_SPACE` 1 (sRGB), `BUFFER_COLOR_FORMAT` 28 (RGBA8), `BUFFER_COLOR_BIT_DEPTH` 8; then the filter's definitions; then ReShade's own default depth definitions, which a definition may change: `RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN` 0, `RESHADE_DEPTH_INPUT_IS_REVERSED` 1, `RESHADE_DEPTH_INPUT_IS_LOGARITHMIC` 0, `RESHADE_DEPTH_LINEARIZATION_FAR_PLANE` 1000.0; then ReShade's compatibility macros (`tex2Doffset` and the others of `runtime.cpp`'s `load_effect`). Include paths: the effect's folder, then the shaders folder.
9. **The Status texts.** `Compiled: <technique>, <n> passes` with `<technique>` the technique list's text (its `ui_label`, else its name) and `1 pass` for one pass (the spec's `passes` for any other count; flagged); `Could not compile: <first error>` with the first line of the messages that holds `error`, its file named relative to the shaders folder (as `SweetFX\CAS.fx(12, 3): error X3004: ...`); `No effect chosen` when the effect is empty (or the folder holds no such file). Before the first compile of a filter its Status is `No effect chosen`; afterwards it is the last compile's, until the next one ends.
10. **The defaults in the panel.** libobs's copies keep user values only (`obs_data_apply`), and an effect's defaults are the effect's, not the type's, so `FilterPanel` asks the filter to put them into its copy (`ApplyReshadeDefaults`, called in `FillCopy`). The filter reads a setting's value only where the filter holds one of its own (`obs_data_has_user_value`) and takes the uniform's initial value otherwise, so Defaults (plan 15, `obs_data_clear`) gives every uniform its initial value (and, as for every OBS filter, the folder's default and no effect).
11. **Two keyboard fixes in the panel** (`ui/filter_panel.cpp`, for every filter): OBS's info text (`OBS_TEXT_INFO`, a label in a row's field) becomes a tab stop, selectable by keyboard, named `<row label>: <text>` (so the Status is reached by Tab and read); a multi-line text field (`QPlainTextEdit`, the Preprocessor definitions) moves the focus on Tab (`setTabChangesFocus(true)`) instead of typing a tab character.
12. **Drawing on libobs's device.** The parent is drawn into the filter's own `gs_texrender` (`GS_RGBA`, `GS_ZS_NONE`) exactly as `obs_source_process_filter_begin_with_color_space` does (`obs-source.c`: blend `SRCALPHA, INVSRCALPHA, ONE, INVSRCALPHA`, clear to 0, `gs_ortho`, `obs_source_default_render` for a plain parent, else `obs_source_video_render`). libobs's Direct3D 11 renderer caches what it bound (`gs_device::curRenderTarget`, `curTextures[]`, `curSamplers[]`, `curVertexShader`, `curPixelShader`, `curBlendState`, `curRasterState`, `curDepthStencilState`, `curToplogy`, viewport) and skips calls that look unchanged, so raw calls must leave its context exactly as they found it: the filter creates one `ID3DDeviceContextState` per device (`ID3D11Device1::CreateDeviceContextState(0, &feature_level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, &state)`) and runs every raw call (runtime creation, uploads, the passes) between `SwapDeviceContextState(state, &previous)` and `SwapDeviceContextState(previous, nullptr)`, which saves and restores the whole pipeline at once. The output is a libobs texture (`gs_texture_create(cx, cy, GS_RGBA, 1, nullptr, GS_RENDER_TARGET)`), drawn with `obs_get_base_effect(OBS_EFFECT_DEFAULT)`'s `Draw` and `gs_draw_sprite`. The runtime writes the output with alpha 1 (a game's back buffer is opaque on the screen; an effect's own alpha would otherwise blend the canvas). The filter does not declare `OBS_SOURCE_SRGB`, so libobs draws it with linear sRGB off and the effect sees the 8-bit sRGB-encoded picture, as ReShade's back buffer. When `gs_get_device_obj()` changes (a rebuilt device) the filter makes its state, runtime and textures again.
13. **`[reshade] last_folder`.** A process-wide value in `reshade_filter.cpp` (under a mutex): `MainWindow` sets it from its settings when it is made (`SetReshadeLastFolder`); the filter updates it in `update` and in the folder's modified callback; `MainWindow::filtersChanged` copies it into `settings_.reshade_last_folder` when it differs (and saves). The type's default for `shaders_folder` is that value (`get_defaults`); a filter created while its folder has no value of its own takes the default as its own value (`create`), so a saved filter keeps its folder when the last folder changes later.
14. **Textures.** The textures folder is `<shaders folder>\..\Textures` when it exists, else the shaders folder (the spec). A `source=` file is looked for in it, then in its subfolders (sorted; ReShade's default search path is `Textures\**`, and the owner's `SMAA.fx` finds `SweetFX\AreaTex.png` so); not found or unreadable: the compile fails (`Could not compile: <texture>: <file> was not found in <folder>`). The image is read with `QImageReader`, converted to RGBA8888 and scaled to the texture's size; RGBA8, R8 and RG8 textures are filled, any other format with a `source` is an error. `COLOR` is the picture (a copy, sampled while the pass writes the back buffer); `DEPTH` is a 1 by 1 `R32_FLOAT` texture of 0; any other semantic is an error.
15. **Special uniforms.** `timer` (milliseconds since the runtime was made), `frametime` (milliseconds since the last render), `framecount` (renders so far, from 1), `random` (an integer in `min`..`max`, defaults 0 and 32767, each frame), `pingpong` (`float2`: the value moving between `min` and `max` at `step.x` per second, and its direction 1 or -1), `date` (year, month, day, seconds since midnight); every other source (`mousepoint`, `mousedelta`, `mousebutton`, `mousewheel`, `key`, `overlay_open`, `overlay_active`, `overlay_hovered`, `screenshot`, unknown ones) is 0. Each is written in the uniform's own type (float, int, uint).
16. **The owner's folder.** The engine check compiles each `.fx` of `C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED\reshade-shaders\Shaders` (or of the folder in the environment variable `YAVCU_RESHADE_SHADERS` when it is set) at 1920x1080, through the preprocessor, the parser and `D3DCompile` (no device, no textures), on worker threads (at most `std::thread::hardware_concurrency()`), and prints one line per file in sorted order; nothing about them is judged, and the folder is only read.
17. **The engine check's files.** The engine check's `Check` and `WaitFor` lose their `static` and are declared in a new `tests/engine_check_common.h`; the ReShade sections are in a new `tests/engine_check_reshade.cpp` (`engine_check.cpp` is 1780 lines).
18. **The ui check's file.** The ReShade section is a new `src/app/ui_check_reshade.cpp`; the tab-order helpers of `ui_check_filters.cpp` (`IsTabStop`, `NextTabStop`, `ExpectedTabStops`, `TabOrderIs`) move out of its anonymous namespace into `namespace uicheck`, declared in a new `src/app/ui_check_filter_helpers.h`, so both files use them (no copy).

## Global Constraints

- Branch `plan-24-reshade-filter` from `master` (created in Task 1); never commit to or switch to `master`.
- Windows 10, MSVC, no warnings (`/W4` on the program's code; ReShade's files at `/W3` in their own library and included through a `SYSTEM` include path, so their headers raise no `/W4` warning in the program's files), LF, SPDX header (`GPL-2.0-or-later`) on new files of the program (C++, CMake lines, test shaders); comments in full sentences. Nothing under `obs-studio/` is touched. The files in `third_party/reshadefx/` are byte for byte the downloaded ones (only `README.txt` is the program's); a vendored file that needs a header it does not include gets it through the library's compile options (`/FI<header>`), never by an edit.
- Never copy a third-party shader (`.fx`, `.fxh`) or texture into the repository; the owner's folder is only read, by the engine check's printed lines.
- Implementers never run the live or first-run check, never `run.bat` or the normal viewer, and never touch the user's settings (`yavcu.ini` beside the program), filters (`filters.json` beside the program), markers or shader caches (`shader-cache`, `shader-cache-checks`). The checks use their own temporary folders and files.
- The checks are silent by default (plan 22: `YAVCU_CHECK_SOUND=1` for real sound) and stay so; the new sections play no sound (the engine check's test pattern runs under the existing `SilenceChecks`).
- Exact texts and ids (the spec's): the type `ReShade effect`, id `yavcu_reshade_filter`, `OBS_SOURCE_VIDEO`; the properties in this order: `Shaders folder` (a folder path, `OBS_PATH_DIRECTORY`), `Effect`, `Technique` (shown only when the effect has more than one; default the first), the effect's settings, `Preprocessor definitions` (multi-line, `NAME=value` per line; long description `One NAME=value per line, applied before compiling.`), `Status` (read-only); the statuses `Compiled: <technique>, <n> passes` (decision 9), `Could not compile: <first error with file and line>`, `No effect chosen`; a vector's components `<label> X`, `<label> Y`, `<label> Z`, `<label> W`; the label is `ui_label` (else the uniform's name) and `ui_tooltip` the long description; the textures folder `<shaders folder>\..\Textures` when it exists, else the shaders folder; the setting `[reshade] last_folder` (empty at first). The Effect list's `None` (decision 5).
- Do not weaken or remove a check. A list of expected entries that grows by the new type is an update. Known flaky lines as in plans 16 to 23 (rerun once, report both): `engine`'s sound line ("the log has no failed sound device change and no audio monitor warning or error": `audio_monitor_init_wasapi: Failed to initialize: 8889000A`); in `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`: generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, keyboard focus and title bar lines, the menu keyboard focus, the x3/x4 "rate shown ... (within 1)" lines, "at least 30 frames are presented in the 1.5 seconds after a rebuild", the engine's upstream-gap line.
- Time: `engine` takes about 52 s against ctest's 120 s, the ui check about 279 s against 360 s, `unit` 0.3 s against 60 s. Each new section prints its own duration; the engine check's new sections may add at most 25 s together (the owner's folder's lines included; report the figure), the ui check's at most 20 s, the unit tests at most 5 s.
- Commit trailer `Co-Authored-By: Claude <model> <noreply@anthropic.com>` (the implementer's model).
- Commands: `.\build.bat` (configure, build, the nine entries); build only `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`; one entry `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^<entry>$' --output-on-failure` with the entries `unit`, `engine`, `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`, `plugins`, `filters`, `frc`. A changed `CMakeLists.txt` needs the configure step: run `.\build.bat` once, or `. .\scripts\env.ps1; & $CMake -S . -B build\app` before the build-only command.

---

### Task 1: The vendored compiler, the effect compiler and its unit tests

**Files:** Create `third_party/reshadefx/` (the 16 files and `LICENSE.md` of decision 1, and `README.txt`), `src/reshade/effect_compiler.h`, `src/reshade/effect_compiler.cpp`, `tests/test_effect_compiler.cpp`, `tests/reshade/YavcuCommon.fxh`, `tests/reshade/YavcuCheck.fx`, `tests/reshade/YavcuSettings.fx`, `tests/reshade/YavcuDefines.fx`, `tests/reshade/YavcuBroken.fx`, `tests/reshade/Sub/YavcuIncluded.fx`, `tests/reshade/Sub/YavcuBeside.fxh`. Modify `src/CMakeLists.txt`, `tests/CMakeLists.txt`.

**Produces:** the library targets `reshadefx` and `yavcu_reshade`; `kReshadeVersion`, `struct EffectSource`, `struct PreprocessedEffect`, `struct CompiledEffect`, `ParseDefinitions`, `FirstError`, `PreprocessEffect`, `CompileEffect` (both overloads), `EffectFiles`, `TexturesFolderOf`; the test shaders.

- [ ] **Step 1:** `git switch -c plan-24-reshade-filter`.
- [ ] **Step 2: Download and check the files.** In PowerShell, into a new empty folder outside the repository:

```powershell
$dl = Join-Path $env:TEMP ('yavcu-p24-reshadefx-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $dl | Out-Null
$base = 'https://raw.githubusercontent.com/crosire/reshade/v6.8.0'
$files = [ordered]@{
  'source/effect_codegen.hpp' = '5eab66de38d61b8cf8ef036085e2914a0d20c81691bd9691229d95532e3bc532'
  'source/effect_codegen_hlsl.cpp' = '294b2f9961dec5034065979bd7100eb77465b2f8c54140bc82b957719a498c73'
  'source/effect_expression.cpp' = 'e41ac27190d9eb30e2227f5ae2d205e6b32708e08d0044e44937e4c757435662'
  'source/effect_expression.hpp' = '7f652ce4af688ef7c1a16bfda251a855ad8c0b9dbea5e85047a28bedf50d2c34'
  'source/effect_lexer.cpp' = '03612358eb582d77b185bb3c5379e9cb54deaf076a6d0ec6d797d2b018b9427b'
  'source/effect_lexer.hpp' = '80d464c306678c8029c4185a593f2d7d6261f135dbb5f892554b29625e896f10'
  'source/effect_module.hpp' = '383e91286d8351ebb62ed7b500aced349fbbfba205cb65917473842ced6a01c7'
  'source/effect_parser.hpp' = 'c708941973667946c89de3e0f4f257badfc1e79f297edc5494de88b2729cabcd'
  'source/effect_parser_exp.cpp' = '8bea9ec2b0abb1982fe561cadae3b8c04e5d46fe8712684144301fc74206709c'
  'source/effect_parser_stmt.cpp' = '5ebfa9ed1784ad6bd3f8eaeac88e0d6308d0777ba3ad3841e720a8f7fb86cfb3'
  'source/effect_preprocessor.cpp' = '9137b441bd7b111fa6067f0a2eef510193d2f45441e2588965ea09596565a863'
  'source/effect_preprocessor.hpp' = '265a25de71e6ed96db4fd1c8fc2831c588969dc5a57a8305a869b5dc85465357'
  'source/effect_symbol_table.cpp' = 'd94dfbef056dad76043288f2e8894efc9b9c3bce3010720ccf6dada558442a49'
  'source/effect_symbol_table.hpp' = 'ab1e4eaed12469b2aa3669375044f82c16efc5257b1e27d03b3796eb915e94ce'
  'source/effect_symbol_table_intrinsics.inl' = '5e49a5e74f0b9ee68ccb1d0dc92ba8d330bb378946e46cb3c22a7d83755846b3'
  'source/effect_token.hpp' = '2635a1f013eda6a49cb5e87a28a3dad1f0ee1870ef6645a59c4c69ecbb028666'
  'LICENSE.md' = '237ded5b8344f820113efab1e65e91e1f159d9202c5b4856606a0590d3ffdab0'
}
foreach ($f in $files.Keys) {
  $out = Join-Path $dl (Split-Path $f -Leaf)
  curl.exe -sSfL -o $out "$base/$f"
  $hash = (Get-FileHash -Algorithm SHA256 $out).Hash.ToLower()
  if ($hash -ne $files[$f]) { throw "$f differs: $hash" }
}
```

  Every hash matches (they were taken from the tag on 2026-11-26; a mismatch stops the task and is reported). Copy the 17 files into `third_party/reshadefx/` unchanged (`Copy-Item`, no line ending change: they are LF, as `.gitattributes` keeps them; check with `git diff --stat` after `git add` that git reports no line ending warning). `third_party/reshadefx/README.txt`, in the style of the other `NOTE.txt` files:

```text
Taken from: https://github.com/crosire/reshade (ReShade by Patrick Mours)
Tag: v6.8.0 (commit 18deaa52de0c425a78b329e9cb3c497281cd00ec, 2026-08-02)
Fetched: <date> with curl.exe from https://raw.githubusercontent.com/crosire/reshade/v6.8.0/<path>, each file checked against
the SHA-256 in docs/superpowers/plans/2026-11-26-yavcu-plan-24-reshade-filter.md (Task 1).
Files (path in the repository -> name here, SHA-256):
  source/effect_codegen.hpp -> effect_codegen.hpp  sha256 5eab66de38d61b8cf8ef036085e2914a0d20c81691bd9691229d95532e3bc532
  ... (one line per file, the 17 of the list above)
Licence: BSD-3-Clause (LICENSE.md; each source file names it in its SPDX line). Compatible with YAVCU's GPL-2.0-or-later.
Changes: none. ReShade's effect compiler: the preprocessor, lexer, parser, symbol table, expressions and the HLSL code generator.
The program builds them as the static library reshadefx (src/CMakeLists.txt) and runs them in src/reshade/effect_compiler.cpp; it
compiles the HLSL itself with D3DCompile (src/reshade/effect_runtime.cpp). Not taken: the DXBC, DXIL, GLSL and SPIR-V generators.
```

- [ ] **Step 3: The libraries.** `src/CMakeLists.txt`, after `yavcu_engine`'s `yavcu_common(yavcu_engine)` line:

```cmake
# ReShade's effect compiler (plan 24): third_party/reshadefx, ReShade v6.8.0's preprocessor, lexer, parser, symbol table and HLSL
# code generator, compiled as they are (BSD-3-Clause) with ReShade's own language standard (C++17, as ReShadeFX.vcxproj builds
# them) at warning level 3 (the program's /W4 is for its own code). SYSTEM: their headers raise no warning in the program's files.
set(RESHADEFX_ROOT "${CMAKE_SOURCE_DIR}/third_party/reshadefx")
add_library(reshadefx STATIC
  "${RESHADEFX_ROOT}/effect_codegen_hlsl.cpp"
  "${RESHADEFX_ROOT}/effect_expression.cpp"
  "${RESHADEFX_ROOT}/effect_lexer.cpp"
  "${RESHADEFX_ROOT}/effect_parser_exp.cpp"
  "${RESHADEFX_ROOT}/effect_parser_stmt.cpp"
  "${RESHADEFX_ROOT}/effect_preprocessor.cpp"
  "${RESHADEFX_ROOT}/effect_symbol_table.cpp")
target_include_directories(reshadefx SYSTEM PUBLIC "${RESHADEFX_ROOT}")
target_compile_options(reshadefx PRIVATE /W3 /utf-8)
target_compile_definitions(reshadefx PRIVATE NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
set_target_properties(reshadefx PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
# The program's ReShade code (plan 24) without libobs: the effect compiler, the settings mapping and the runtime on a Direct3D 11
# device. The libobs filter (reshade/reshade_filter.cpp) is in yavcu_engine.
add_library(yavcu_reshade STATIC
  reshade/effect_compiler.h reshade/effect_compiler.cpp)
target_link_libraries(yavcu_reshade PUBLIC yavcu_core reshadefx Qt6::Gui PRIVATE d3d11 d3dcompiler dxgi)
yavcu_common(yavcu_reshade)
```

  and `yavcu_engine`'s link line gains `yavcu_reshade` in its PUBLIC part: `target_link_libraries(yavcu_engine PUBLIC yavcu_core yavcu_reshade PRIVATE OBS::libobs ...)` (the rest unchanged). The licence beside the program: a new `add_custom_command(TARGET yavcu POST_BUILD ...)` after the xbr one copying `${CMAKE_SOURCE_DIR}/third_party/reshadefx/LICENSE.md` to `${YAVCU_DIST}/bin/64bit/third-party-licences/reshadefx.txt` (`copy_if_different`, `VERBATIM`). `tests/CMakeLists.txt`: `test_effect_compiler.cpp` after `test_filter_file.cpp`, and after `yavcu_common(yavcu_tests)`:

```cmake
# Plan 24: the program's own ReShade test shaders (tests/reshade), compiled by the unit tests.
target_compile_definitions(yavcu_tests PRIVATE YAVCU_RESHADE_TESTS="${CMAKE_SOURCE_DIR}/tests/reshade")
```

- [ ] **Step 4: The test shaders** (the program's own; exactly these texts; each line ends in LF). `tests/reshade/YavcuCommon.fxh`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The test shaders' shared vertex shader (plan 24): one triangle over the whole picture.
#pragma once

void YavcuFullscreenVS(in uint id : SV_VertexID, out float4 position : SV_Position, out float2 texcoord : TEXCOORD)
{
	texcoord.x = (id == 2) ? 2.0 : 0.0;
	texcoord.y = (id == 1) ? 2.0 : 0.0;
	position = float4(texcoord * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
```

  `tests/reshade/YavcuCheck.fx`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The check's test effect (plan 24): two passes, a render target of half the picture's size, a uniform from a setting and a
// texture loaded from the textures folder (source=). The picture's colour is mixed with the texture's by Strength.
#include "YavcuCommon.fxh"

uniform float Strength < ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_label = "Strength"; ui_tooltip = "How much of the texture's colour is mixed in."; > = 0.5;

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };
texture YavcuTintTex < source = "yavcu_check_tint.png"; > { Width = 4; Height = 4; Format = RGBA8; };
sampler YavcuTint { Texture = YavcuTintTex; };
texture YavcuHalfTex { Width = BUFFER_WIDTH / 2; Height = BUFFER_HEIGHT / 2; Format = RGBA8; };
sampler YavcuHalf { Texture = YavcuHalfTex; };

float4 MixPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return lerp(tex2D(YavcuBackBuffer, texcoord), tex2D(YavcuTint, float2(0.5, 0.5)), Strength);
}

float4 BackPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuHalf, texcoord);
}

technique YavcuCheck
{
	pass Mix { VertexShader = YavcuFullscreenVS; PixelShader = MixPS; RenderTarget = YavcuHalfTex; }
	pass Back { VertexShader = YavcuFullscreenVS; PixelShader = BackPS; }
}
```

  `tests/reshade/YavcuSettings.fx`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The settings test effect (plan 24): one uniform of each kind the filter turns into a setting, in a known order, three special
// uniforms and two techniques.
#include "YavcuCommon.fxh"

uniform float Amount < ui_type = "slider"; ui_min = 0.0; ui_max = 2.0; ui_step = 0.05; ui_label = "Amount"; ui_tooltip = "How strong the effect is."; ui_category = "Look"; > = 1.25;
uniform int Steps < ui_type = "drag"; ui_min = 1; ui_max = 16; ui_label = "Steps"; > = 4;
uniform float Free < ui_label = "Free number"; > = 0.5;
uniform int Mode < ui_type = "combo"; ui_items = "Soft\0Hard\0Off\0"; ui_label = "Mode"; ui_tooltip = "Which curve is used."; > = 1;
uniform int Pick < ui_type = "radio"; ui_items = "Left\0Right\0"; > = 0;
uniform bool Invert < ui_label = "Invert"; ui_category = "Look"; > = true;
uniform float3 Tint < ui_type = "color"; ui_label = "Tint"; > = float3(1.0, 0.5, 0.0);
uniform float4 Glow < ui_type = "color"; ui_label = "Glow"; > = float4(0.0, 0.0, 1.0, 0.5);
uniform float2 Offset < ui_type = "slider"; ui_min = -1.0; ui_max = 1.0; ui_label = "Offset"; > = float2(0.25, -0.5);
uniform float Timer < source = "timer"; >;
uniform int Frames < source = "framecount"; >;
uniform float2 Mouse < source = "mousepoint"; >;

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };

float4 FirstPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	float3 c = tex2D(YavcuBackBuffer, texcoord + Offset * 0.0).rgb * Amount;
	if (Invert)
		c = 1.0 - c;
	return float4(c * Tint + Glow.rgb * Glow.a + Free * Steps * 0.0 + (Mode + Pick) * 0.0 + (Timer + Frames + Mouse.x) * 0.0, 1.0);
}

float4 SecondPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuBackBuffer, texcoord);
}

technique First < ui_label = "First look"; >
{
	pass { VertexShader = YavcuFullscreenVS; PixelShader = FirstPS; }
}

technique Second
{
	pass One { VertexShader = YavcuFullscreenVS; PixelShader = SecondPS; }
	pass Two { VertexShader = YavcuFullscreenVS; PixelShader = SecondPS; }
}
```

  `tests/reshade/YavcuDefines.fx`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The preprocessor test effect (plan 24): ReShade's standard macros, and definitions from the filter's settings choose the
// technique.
#if __RESHADE__ != 60800 || BUFFER_COLOR_BIT_DEPTH != 8 || RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN != 0 || BUFFER_COLOR_SPACE != 1
	#error "the standard macros are not ReShade 6.8.0's"
#endif
#ifndef YAVCU_LEVEL
	#define YAVCU_LEVEL 1
#endif
#include "YavcuCommon.fxh"

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };

float4 ShowPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuBackBuffer, texcoord) * float4(BUFFER_RCP_WIDTH * BUFFER_WIDTH, BUFFER_RCP_HEIGHT * BUFFER_HEIGHT, 1.0, 1.0);
}

#if YAVCU_LEVEL == 2 && RESHADE_DEPTH_INPUT_IS_REVERSED == 0
technique LevelTwoNotReversed
#elif YAVCU_LEVEL == 2
technique LevelTwo
#else
technique LevelOne
#endif
{
	pass { VertexShader = YavcuFullscreenVS; PixelShader = ShowPS; }
}
```

  `tests/reshade/YavcuBroken.fx` (the error is on line 6; keep the line numbers):

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The broken test effect (plan 24): a syntax error on line 6, for the "Could not compile:" status.
#include "YavcuCommon.fxh"
float4 BrokenPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return float4(1.0, 0.0, 0.0, 1.0) +;
}
technique YavcuBroken { pass { VertexShader = YavcuFullscreenVS; PixelShader = BrokenPS; } }
```

  `tests/reshade/Sub/YavcuIncluded.fx`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The include test effect (plan 24): YavcuCommon.fxh comes from the shaders folder, YavcuBeside.fxh from this effect's own folder.
#include "YavcuCommon.fxh"
#include "YavcuBeside.fxh"

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };

float4 IncludedPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuBackBuffer, texcoord) * YAVCU_BESIDE_FACTOR;
}

technique YavcuIncluded { pass { VertexShader = YavcuFullscreenVS; PixelShader = IncludedPS; } }
```

  `tests/reshade/Sub/YavcuBeside.fxh`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// Beside Sub/YavcuIncluded.fx (plan 24): found through the effect's own folder.
#pragma once
#define YAVCU_BESIDE_FACTOR 1.0
```

- [ ] **Step 5: Failing unit tests.** `tests/test_effect_compiler.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): the effect compiler on the program's own test shaders (tests/reshade), without a device.
#include "check.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>
#include "reshade/effect_compiler.h"

using namespace yavcu;

namespace {

std::filesystem::path Tests()
{
	return std::filesystem::path(YAVCU_RESHADE_TESTS);
}

CompiledEffect Compile(const char *file, const std::string &definitions = std::string(), uint32_t w = 640, uint32_t h = 360)
{
	EffectSource source;
	source.file = Tests() / file;
	source.shaders_folder = Tests();
	source.definitions = definitions;
	source.width = w;
	source.height = h;
	return CompileEffect(source);
}

const reshadefx::texture *TextureNamed(const reshadefx::effect_module &m, const std::string &name)
{
	for (const reshadefx::texture &t : m.textures)
		if (t.name == name)
			return &t;
	return nullptr;
}

} // namespace

TEST(effect_compiler_compiles_the_check_effect)
{
	const CompiledEffect e = Compile("YavcuCheck.fx");
	CHECK(e.ok);
	CHECK(e.first_error.empty());
	CHECK_EQ(e.module.techniques.size(), (size_t)1);
	if (e.module.techniques.size() != 1)
		return;
	const reshadefx::technique &t = e.module.techniques[0];
	CHECK(t.name == "YavcuCheck");
	CHECK_EQ(t.passes.size(), (size_t)2);
	const reshadefx::texture *half = TextureNamed(e.module, "YavcuHalfTex");
	const reshadefx::texture *colour = TextureNamed(e.module, "YavcuBackBufferTex");
	const reshadefx::texture *tint = TextureNamed(e.module, "YavcuTintTex");
	CHECK(half && half->width == 320 && half->height == 180); // BUFFER_WIDTH / 2 at 640x360
	CHECK(colour && colour->semantic == "COLOR");
	CHECK(tint && !tint->annotations.empty() && tint->annotations[0].name == "source" &&
	      tint->annotations[0].value.string_data == "yavcu_check_tint.png");
	if (half && t.passes.size() == 2) {
		CHECK(t.passes[0].render_target_names[0] == half->unique_name);
		CHECK(t.passes[1].render_target_names[0].empty()); // the back buffer
	}
	CHECK_EQ(e.module.uniforms.size(), (size_t)1);
	CHECK(!e.module.uniforms.empty() && e.module.uniforms[0].name == "Strength");
	// One HLSL text per entry point, for shader model 5 (a constant buffer and Texture2D objects, not SM3 samplers).
	CHECK_EQ(e.hlsl.size(), e.module.entry_points.size());
	CHECK_EQ(e.hlsl.size(), (size_t)3);
	for (const auto &[name, code] : e.hlsl)
		CHECK(!code.empty() && (name == "YavcuFullscreenVS" || code.find("Texture2D") != std::string::npos));
	bool cbuffer = false;
	for (const auto &[name, code] : e.hlsl)
		cbuffer = cbuffer || code.find("cbuffer _Globals") != std::string::npos;
	CHECK(cbuffer);
}

TEST(effect_compiler_takes_definitions_and_keeps_the_standard_macros)
{
	auto technique = [](const CompiledEffect &e) {
		return e.ok && e.module.techniques.size() == 1 ? e.module.techniques[0].name : std::string("(not compiled: ") + e.first_error + ")";
	};
	CHECK(technique(Compile("YavcuDefines.fx")) == "LevelOne");
	CHECK(technique(Compile("YavcuDefines.fx", "YAVCU_LEVEL=2")) == "LevelTwo");
	CHECK(technique(Compile("YavcuDefines.fx", "YAVCU_LEVEL = 2\nRESHADE_DEPTH_INPUT_IS_REVERSED=0\n")) == "LevelTwoNotReversed");
	// A definition cannot change ReShade's own macros (the file's #error would stop it).
	CHECK(technique(Compile("YavcuDefines.fx", "__RESHADE__=1\nBUFFER_COLOR_BIT_DEPTH=10")) == "LevelOne");
}

TEST(effect_compiler_finds_includes_in_the_effects_folder_and_the_shaders_folder)
{
	const CompiledEffect e = Compile("Sub/YavcuIncluded.fx");
	CHECK(e.ok);
	CHECK(e.ok && e.module.techniques.size() == 1 && e.module.techniques[0].name == "YavcuIncluded");
}

TEST(effect_compiler_names_the_first_error_with_its_file_and_line)
{
	const CompiledEffect e = Compile("YavcuBroken.fx");
	CHECK(!e.ok);
	CHECK(e.first_error.rfind("YavcuBroken.fx(6, ", 0) == 0);
	CHECK(e.first_error.find("error") != std::string::npos);
	CHECK(e.first_error.find('\n') == std::string::npos);
	const CompiledEffect missing = Compile("NoSuchEffect.fx");
	CHECK(!missing.ok && !missing.first_error.empty());
}

TEST(effect_compiler_parses_definitions)
{
	const auto d = ParseDefinitions(" A=1\n B = two \n\nC\r\n=bad\n9X=1\nD=\n");
	const std::vector<std::pair<std::string, std::string>> want = {{"A", "1"}, {"B", "two"}, {"C", "1"}, {"D", "1"}};
	CHECK(d == want);
	CHECK(ParseDefinitions("").empty());
}

TEST(effect_compiler_first_error_is_relative_to_the_shaders_folder)
{
	const std::string errors = "Q:\\fx\\Shaders\\SweetFX\\CAS.fx(3, 1): warning X3206: something\n"
				   "Q:\\fx\\Shaders\\SweetFX\\CAS.fx(12, 3): error X3004: undeclared identifier 'x'\n"
				   "Q:\\fx\\Shaders\\Other.fx(1, 1): error X3000: later\n";
	CHECK(FirstError(errors, "Q:\\fx\\Shaders") == "SweetFX\\CAS.fx(12, 3): error X3004: undeclared identifier 'x'");
	CHECK(FirstError(errors, "q:/fx/shaders/") == "SweetFX\\CAS.fx(12, 3): error X3004: undeclared identifier 'x'");
	CHECK(FirstError("C:\\elsewhere\\A.fx(1, 1): error X1: e\n", "Q:\\fx\\Shaders") == "C:\\elsewhere\\A.fx(1, 1): error X1: e");
	CHECK(FirstError("warning only\n", "Q:\\fx").empty());
}

TEST(effect_compiler_lists_the_effects_and_the_textures_folder)
{
	const std::vector<std::string> files = EffectFiles(Tests());
	// Only .fx files (not .fxh), subfolders included, relative with backslashes, sorted case-insensitively.
	CHECK(!files.empty() && files[0] == "Sub\\YavcuIncluded.fx");
	CHECK(std::find(files.begin(), files.end(), "YavcuCheck.fx") != files.end());
	CHECK(std::find(files.begin(), files.end(), "YavcuCommon.fxh") == files.end());
	CHECK(std::is_sorted(files.begin(), files.end(), [](const std::string &a, const std::string &b) {
		return _stricmp(a.c_str(), b.c_str()) < 0;
	}));
	CHECK(EffectFiles(Tests() / "no such folder").empty());
	QTemporaryDir dir;
	const std::filesystem::path root = dir.path().toStdWString();
	std::filesystem::create_directories(root / "Shaders");
	CHECK(TexturesFolderOf(root / "Shaders") == root / "Shaders"); // no Textures beside it
	std::filesystem::create_directories(root / "Textures");
	CHECK(TexturesFolderOf(root / "Shaders") == root / "Textures");
}
```

  (`CHECK_EQ` and `CHECK` are `tests/check.h`'s; `_stricmp` from `<cstring>`, add the include.) Build only: fails (no header).
- [ ] **Step 6: The compiler.** `src/reshade/effect_compiler.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): ReShade's own effect compiler (third_party/reshadefx, v6.8.0) run on one .fx file: the preprocessor
// with ReShade's standard macros and the filter's definitions, the parser and the HLSL code generator for shader model 5. No
// graphics device is needed; effect_runtime.h compiles the HLSL to bytecode and runs it.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>
#include <effect_module.hpp>

namespace yavcu {

// __RESHADE__ of the pinned compiler: ReShade 6.8.0 (plan decision 1).
constexpr int kReshadeVersion = 60800;

struct EffectSource {
	std::filesystem::path file;           // the .fx file
	std::filesystem::path shaders_folder; // the filter's Shaders folder: an include path; errors are named relative to it
	std::string definitions;              // the filter's Preprocessor definitions: NAME=value per line
	uint32_t width = 0;                   // BUFFER_WIDTH and BUFFER_HEIGHT: the source's size
	uint32_t height = 0;
};

struct PreprocessedEffect {
	bool ok = false;
	std::string text;   // the preprocessor's output: what the parser reads, and the filter's cache key (plan decision 6)
	std::string errors; // the preprocessor's messages, one per line
	std::filesystem::path shaders_folder;
};

struct CompiledEffect {
	bool ok = false;
	std::string errors;      // every message of the preprocessor and the parser, one per line, as ReShade writes them
	std::string first_error; // FirstError of errors; empty when ok
	reshadefx::effect_module module;
	// The HLSL of each entry point of module.entry_points, in its order (only what that entry point uses, its registers numbered
	// as its passes' texture_bindings, sampler_bindings and storage_bindings say).
	std::vector<std::pair<std::string, std::string>> hlsl;
};

// NAME=value per line, the spaces around both taken off; "NAME" or "NAME=" alone is NAME=1. Empty lines and lines whose name is not
// an identifier are left out.
std::vector<std::pair<std::string, std::string>> ParseDefinitions(const std::string &text);
// The first line of errors that holds "error", with the shaders folder (compared without case, / and \ alike) taken off the front
// of its file name; empty when no line holds "error".
std::string FirstError(const std::string &errors, const std::filesystem::path &shaders_folder);

// The preprocessor with plan decision 8's macros and include paths.
PreprocessedEffect PreprocessEffect(const EffectSource &source);
// The parser and the HLSL generator (shader model 5, with #line directives so errors name the .fx files). A preprocessed effect
// that is not ok gives its errors.
CompiledEffect CompileEffect(const PreprocessedEffect &preprocessed);
CompiledEffect CompileEffect(const EffectSource &source);

// The .fx files under the folder and its subfolders, relative to it with backslashes, sorted case-insensitively; empty when the
// folder does not exist.
std::vector<std::string> EffectFiles(const std::filesystem::path &shaders_folder);
// <shaders folder>\..\Textures when it exists, else the shaders folder itself (the spec).
std::filesystem::path TexturesFolderOf(const std::filesystem::path &shaders_folder);

} // namespace yavcu
```

  `src/reshade/effect_compiler.cpp` (includes `<effect_codegen.hpp>`, `<effect_parser.hpp>`, `<effect_preprocessor.hpp>`, `<algorithm>`, `<cctype>`, `<memory>`, `<system_error>`):

```cpp
PreprocessedEffect PreprocessEffect(const EffectSource &source)
{
	reshadefx::preprocessor pp;
	// ReShade's standard macros first: the preprocessor keeps the first definition of a name, so a definition cannot change them.
	pp.add_macro_definition("__RESHADE__", std::to_string(kReshadeVersion));
	pp.add_macro_definition("__RESHADE_PERMUTATION__", "0");
	pp.add_macro_definition("__RESHADE_PERFORMANCE_MODE__", "0");
	pp.add_macro_definition("__VENDOR__", "0");
	pp.add_macro_definition("__DEVICE__", "0");
	pp.add_macro_definition("__RENDERER__", "45056"); // 0xb000: Direct3D 11
	pp.add_macro_definition("__APPLICATION__", "0");
	pp.add_macro_definition("BUFFER_WIDTH", std::to_string(source.width));
	pp.add_macro_definition("BUFFER_HEIGHT", std::to_string(source.height));
	pp.add_macro_definition("BUFFER_RCP_WIDTH", "(1.0 / BUFFER_WIDTH)");
	pp.add_macro_definition("BUFFER_RCP_HEIGHT", "(1.0 / BUFFER_HEIGHT)");
	pp.add_macro_definition("BUFFER_COLOR_SPACE", "1"); // sRGB
	pp.add_macro_definition("BUFFER_COLOR_FORMAT", std::to_string((uint32_t)reshadefx::texture_format::rgba8));
	pp.add_macro_definition("BUFFER_COLOR_BIT_DEPTH", "8");
	// The filter's definitions, then the depth definitions ReShade's own settings start with, which a definition may change.
	for (const auto &[name, value] : ParseDefinitions(source.definitions))
		pp.add_macro_definition(name, value);
	pp.add_macro_definition("RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN", "0");
	pp.add_macro_definition("RESHADE_DEPTH_INPUT_IS_REVERSED", "1");
	pp.add_macro_definition("RESHADE_DEPTH_INPUT_IS_LOGARITHMIC", "0");
	pp.add_macro_definition("RESHADE_DEPTH_LINEARIZATION_FAR_PLANE", "1000.0");
	pp.add_include_path(source.file.parent_path());
	pp.add_include_path(source.shaders_folder);
	// ReShade's conversion macros for effects written for its older versions (runtime.cpp, load_effect).
	pp.append_string("#define tex2Doffset(s, coords, offset) tex2D(s, coords, offset)\n"
			 "#define tex2Dlodoffset(s, coords, offset) tex2Dlod(s, coords, offset)\n"
			 "#define tex2Dgather(s, t, c) tex2Dgather##c(s, t)\n"
			 "#define tex2Dgatheroffset(s, t, o, c) tex2Dgather##c(s, t, o)\n"
			 "#define tex2Dgather0 tex2DgatherR\n"
			 "#define tex2Dgather1 tex2DgatherG\n"
			 "#define tex2Dgather2 tex2DgatherB\n"
			 "#define tex2Dgather3 tex2DgatherA\n");
	PreprocessedEffect out;
	out.shaders_folder = source.shaders_folder;
	std::error_code ec;
	if (!std::filesystem::is_regular_file(source.file, ec)) {
		out.errors = source.file.u8string() + "(1, 1): error: the effect file was not found\n";
		return out;
	}
	out.ok = pp.append_file(source.file);
	out.errors = pp.errors();
	if (out.ok)
		out.text = pp.output();
	return out;
}

CompiledEffect CompileEffect(const PreprocessedEffect &preprocessed)
{
	CompiledEffect out;
	out.errors = preprocessed.errors;
	if (preprocessed.ok) {
		// Shader model 5.0, #line directives (debug_info) so D3DCompile's errors name the .fx files too, uniforms in a buffer.
		std::unique_ptr<reshadefx::codegen> codegen(reshadefx::create_codegen_hlsl(50, true, false));
		reshadefx::parser parser;
		out.ok = parser.parse(preprocessed.text, codegen.get());
		out.errors += parser.errors();
		if (out.ok) {
			out.module = codegen->module();
			for (const auto &entry : out.module.entry_points) {
				std::string code, assembly, messages;
				if (!codegen->assemble_code_for_entry_point(entry.first, code, assembly, messages)) {
					out.errors += "error: " + entry.first + ": the code generator made no code for this entry point\n";
					out.ok = false;
					break;
				}
				out.hlsl.emplace_back(entry.first, std::move(code));
			}
		}
	}
	if (!out.ok) {
		out.first_error = FirstError(out.errors, preprocessed.shaders_folder);
		if (out.first_error.empty())
			out.first_error = "the effect could not be compiled, and the compiler gave no error";
		out.hlsl.clear();
	}
	return out;
}

CompiledEffect CompileEffect(const EffectSource &source)
{
	return CompileEffect(PreprocessEffect(source));
}
```

  `ParseDefinitions` (split on `\n`, drop `\r`, trim spaces and tabs, split at the first `=`, the name `[A-Za-z_][A-Za-z0-9_]*`, an empty value is `1`), `FirstError` (for each line: when it holds `error`, trim it; compare the folder's `generic_u8string()` with every `\` made `/` and a trailing `/` added, case-insensitively, against the line's start with `\` made `/`; when it matches, cut that many characters off the original line; return the line), `EffectFiles` (`std::filesystem::recursive_directory_iterator` with `std::filesystem::directory_options::skip_permission_denied` and an `std::error_code`, regular files whose extension is `.fx` without case, `lexically_relative` to the folder, `make_preferred()` then `u8string()`, sorted with `_stricmp`) and `TexturesFolderOf` (`(shaders_folder / ".." / "Textures").lexically_normal()` when `is_directory`, else the shaders folder; a trailing separator of the folder taken off first) as their comments say.
- [ ] **Step 7:** `unit` passes (the new tests in it; its time printed by ctest); full `.\build.bat` (every entry as before; known flaky lines rerun once). Put in the report: that the 17 hashes matched, the `reshadefx` library's warnings at `/W3` (there should be none; list any), and the unit time. **Commit**: "Plan 24 task 1: ReShade's effect compiler and the program's compile step".

---

### Task 2: The settings mapping and the uniform bytes

**Files:** Create `src/reshade/effect_settings.h`, `src/reshade/effect_settings.cpp`, `tests/test_effect_settings.cpp`. Modify `src/CMakeLists.txt` (`yavcu_reshade`'s list, after `reshade/effect_compiler.h reshade/effect_compiler.cpp`), `tests/CMakeLists.txt` (after `test_effect_compiler.cpp`).

**Consumes:** `CompileEffect`, the test shaders (Task 1).
**Produces:** `enum class SettingKind`, `struct EffectSetting`, `EffectSettings`, `SettingKey`, `using SettingValues`, `UniformBytes`, `enum class SpecialSource`, `SpecialOf`, `struct FrameValues`, `struct SpecialState`, `WriteSpecialUniforms`, `ColourInt`, `ColourComponents`, `kNumberRange`.

- [ ] **Step 1: Failing unit tests.** `tests/test_effect_settings.cpp` compiles `YavcuSettings.fx` at 640x360 (as Task 1's `Compile` helper; effect key `"YavcuSettings.fx"`) and checks:
  - `effect_settings_follow_the_file_with_categories_as_groups`: `EffectSettings(module, "YavcuSettings.fx")` has exactly 9 top-level entries, in this order and with these fields (kind, key, label, tooltip, integer, min, max, step, items, default):
    1. `Group`, `YavcuSettings.fx|category:Look`, `Look`, two children: `Slider` `YavcuSettings.fx|Amount` `Amount` `How strong the effect is.` float 0 2 0.05 default 1.25; `Tick` `YavcuSettings.fx|Invert` `Invert` default 1.
    2. `Slider` `YavcuSettings.fx|Steps` `Steps` int 1 16 1 default 4 (a drag with both limits is a slider).
    3. `Number` `YavcuSettings.fx|Free` `Free number` float -1000000 1000000 0.01 default 0.5.
    4. `List` `YavcuSettings.fx|Mode` `Mode` `Which curve is used.` items `Soft`, `Hard`, `Off` default 1.
    5. `List` `YavcuSettings.fx|Pick` `Pick` (no `ui_label`: the name) items `Left`, `Right` default 0.
    6. `Colour` `YavcuSettings.fx|Tint` `Tint` default `0xFF0080FF` (R 255, G 128, B 0, A 255 in OBS's ABGR).
    7. `ColourAlpha` `YavcuSettings.fx|Glow` `Glow` default `0x80FF0000` (R 0, G 0, B 255, A 128).
    8. `Slider` `YavcuSettings.fx|Offset.x` `Offset X` float -1 1 0.02 default 0.25.
    9. `Slider` `YavcuSettings.fx|Offset.y` `Offset Y` float -1 1 0.02 default -0.5.
    No entry for `Timer`, `Frames` or `Mouse` (doubles compared within 1e-6).
  - `effect_settings_of_the_check_effect`: `EffectSettings` of `YavcuCheck.fx` is one `Slider` `YavcuCheck.fx|Strength` `Strength` with the tooltip `How much of the texture's colour is mixed in.`, 0 to 1, step 0.01, default 0.5.
  - `uniform_bytes_hold_the_initial_values`: `UniformBytes(module, "YavcuSettings.fx", {})`: its size is `(module.total_uniform_size + 15) & ~15` and a multiple of 16; read at each uniform's `offset` (found by name in `module.uniforms`): `Amount` float 1.25, `Steps` int 4, `Free` float 0.5, `Mode` int 1, `Pick` int 0, `Invert` uint 1, `Tint` floats 1, 0.5, 0, `Glow` floats 0, 0, 1, 0.5, `Offset` floats 0.25, -0.5, `Timer` 0, `Frames` 0, `Mouse` 0, 0.
  - `uniform_bytes_take_the_filters_values`: values `{"YavcuSettings.fx|Amount": 0.5, "YavcuSettings.fx|Steps": 7, "YavcuSettings.fx|Mode": 2, "YavcuSettings.fx|Invert": 0, "YavcuSettings.fx|Tint": (double)0xFF00FF00, "YavcuSettings.fx|Offset.y": 0.75, "OtherEffect.fx|Amount": 9}`: `Amount` 0.5, `Steps` 7, `Mode` 2, `Invert` 0, `Tint` 0, 1, 0, `Offset` 0.25, 0.75 (x keeps its initial value), every other uniform as in the test before (the other effect's key changes nothing).
  - `special_uniforms_are_found_and_written`: `SpecialOf` gives `Timer` for `Timer`, `FrameCount` for `Frames`, `Zero` for `Mouse`, `None` for `Amount`; `WriteSpecialUniforms(module, frame, &state, &bytes)` with `frame.timer_ms = 1234.5`, `frame.frame_count = 42` writes float 1234.5 at `Timer` and int 42 at `Frames`, leaves `Mouse` 0, 0 and every setting's bytes unchanged.
  - `colour_ints_round_trip`: `ColourInt({1, 0.5f, 0, 1}) == 0xFF0080FF`; `ColourComponents(0x80FF0000)` gives 0, 0, 1, 128/255 (within 1e-6); values outside 0..1 are clamped.
  Build only: fails (no header).
- [ ] **Step 2: The header.** `src/reshade/effect_settings.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): an effect's uniforms as the filter's settings (one per uniform with UI annotations, plan decision 4),
// and the uniform buffer's bytes from the uniforms' initial values, the filter's values and the special uniforms. Pure: no libobs,
// no device. reshade_filter.cpp turns the settings into OBS properties.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <vector>
#include <effect_module.hpp>

namespace yavcu {

// The range of a number field without ui_min and ui_max.
constexpr double kNumberRange = 1000000.0;

enum class SettingKind { Slider, Number, List, Tick, Colour, ColourAlpha, Group };

struct EffectSetting {
	SettingKind kind = SettingKind::Number;
	std::string key;      // SettingKey: "<effect>|<uniform>", a component "<effect>|<uniform>.x"; a group "<effect>|category:<name>"
	std::string label;    // ui_label, else the uniform's name; a component "<label> X" (Y, Z, W); a group its category
	std::string tooltip;  // ui_tooltip: the property's long description; empty: none
	bool integer = false; // Slider and Number: an int property (an int or uint uniform), else a float one
	double min = 0;
	double max = 0;
	double step = 0;
	std::vector<std::string> items; // List: ui_items, in order (value 0, 1, ...)
	double default_value = 0;       // the uniform's initial value: a tick 0 or 1, a list its index, a colour its ABGR int
	std::vector<EffectSetting> children; // Group: its settings in the file's order
};

// "<effect key>|<uniform>", with ".<component>" when component is not 0.
std::string SettingKey(const std::string &effect_key, const std::string &uniform, char component = 0);
// The settings of a compiled effect in the file's order, a category's group where its first uniform is.
std::vector<EffectSetting> EffectSettings(const reshadefx::effect_module &module, const std::string &effect_key);

// The filter's own values by setting key: a number, a tick 0 or 1, a list's index, a colour's ABGR int.
using SettingValues = std::map<std::string, double>;
// The uniform buffer, (total_uniform_size + 15) & ~15 bytes: every uniform's initial value (HLSL's constant buffer packing: 16-byte
// rows for matrices and array elements), then the filter's values for the effect's settings; special uniforms stay 0 here.
std::vector<uint8_t> UniformBytes(const reshadefx::effect_module &module, const std::string &effect_key, const SettingValues &values);

// A uniform's source annotation (plan decision 15). None: no source (a setting or a plain uniform); Zero: a source the program
// leaves at 0 (mouse, keys, overlay and unknown ones).
enum class SpecialSource { None, Timer, FrameTime, FrameCount, Random, PingPong, Date, Zero };
SpecialSource SpecialOf(const reshadefx::uniform &uniform);

struct FrameValues {
	double timer_ms = 0;      // since the runtime was made
	double frame_time_ms = 0; // since the last render
	uint32_t frame_count = 0; // renders so far, from 1
	int32_t date[4] = {};     // year, month, day, seconds since midnight
};
// What the special uniforms keep from frame to frame.
struct SpecialState {
	std::mt19937 random{1u};
	std::map<std::string, std::array<float, 2>> pingpong; // by uniform name: the value and its direction
};
// Writes every special uniform of the module into bytes (UniformBytes's layout), each in its uniform's own type.
void WriteSpecialUniforms(const reshadefx::effect_module &module, const FrameValues &frame, SpecialState *state,
			  std::vector<uint8_t> *bytes);

// OBS's colour int (0xAABBGGRR) from components 0..1 (clamped), and back.
int64_t ColourInt(const std::array<float, 4> &rgba);
std::array<float, 4> ColourComponents(int64_t abgr);

} // namespace yavcu
```

  (The test's `ColourInt({1, 0.5f, 0, 1})` and `ColourComponents` use the `std::array` forms.)
- [ ] **Step 3: The mapping.** `src/reshade/effect_settings.cpp`, the anonymous namespace:

```cpp
using reshadefx::annotation;
using reshadefx::type;

const annotation *Find(const std::vector<annotation> &list, const char *name)
{
	for (const annotation &a : list)
		if (a.name == name)
			return &a;
	return nullptr;
}

std::string Text(const std::vector<annotation> &list, const char *name)
{
	const annotation *a = Find(list, name);
	return a && a->type.base == type::t_string ? a->value.string_data : std::string();
}

bool Number(const std::vector<annotation> &list, const char *name, double *out)
{
	const annotation *a = Find(list, name);
	if (!a || !a->type.is_numeric())
		return false;
	*out = a->type.is_floating_point() ? (double)a->value.as_float[0]
	       : a->type.is_signed()       ? (double)a->value.as_int[0]
					   : (double)a->value.as_uint[0];
	return true;
}

bool Flag(const std::vector<annotation> &list, const char *name)
{
	double value = 0;
	return Number(list, name, &value) && value != 0;
}

// Component i of a constant, read as the type's own kind.
double Component(const type &t, const reshadefx::constant &c, unsigned i)
{
	return t.is_floating_point() ? (double)c.as_float[i] : t.is_signed() ? (double)c.as_int[i] : (double)c.as_uint[i];
}

// ui_items: entries separated by NUL characters (the effect writes "\0"); a trailing empty entry is left out.
std::vector<std::string> Items(const std::string &packed)
{
	std::vector<std::string> items;
	std::string item;
	for (const char c : packed) {
		if (c == '\0') {
			items.push_back(item);
			item.clear();
		} else {
			item += c;
		}
	}
	if (!item.empty())
		items.push_back(item);
	return items;
}

constexpr const char *kComponentNames[4] = {"X", "Y", "Z", "W"};
constexpr char kComponentKeys[4] = {'x', 'y', 'z', 'w'};

bool IsList(const std::string &ui_type)
{
	return ui_type == "combo" || ui_type == "list" || ui_type == "radio";
}

// A numeric scalar's control, also one component of a vector (plan decision 4).
EffectSetting Scalar(const reshadefx::uniform &u, std::string key, std::string label, const std::string &ui_type, double initial)
{
	EffectSetting s;
	s.key = std::move(key);
	s.label = std::move(label);
	s.tooltip = Text(u.annotations, "ui_tooltip");
	s.integer = !u.type.is_floating_point();
	s.default_value = initial;
	double min = 0, max = 0, step = 0;
	const bool has_min = Number(u.annotations, "ui_min", &min);
	const bool has_max = Number(u.annotations, "ui_max", &max);
	const bool has_step = Number(u.annotations, "ui_step", &step) && step > 0;
	if ((ui_type == "slider" || ui_type == "drag") && has_min && has_max && max > min) {
		s.kind = SettingKind::Slider;
		s.min = min;
		s.max = max;
		s.step = has_step ? step : s.integer ? 1.0 : (max - min) / 100.0;
	} else {
		s.kind = SettingKind::Number;
		s.min = has_min ? min : -kNumberRange;
		s.max = has_max && max > s.min ? max : kNumberRange;
		s.step = has_step ? step : s.integer ? 1.0 : 0.01;
	}
	if (s.integer)
		s.step = std::max(1.0, std::round(s.step));
	return s;
}
```

  `EffectSettings`: for each `u` of `module.uniforms`: skip when `!Text(u.annotations, "source").empty()`, `!u.type.is_numeric()`, `u.type.is_array()`, `u.type.is_matrix()`, `Flag(..., "hidden")`, `Flag(..., "noedit")` or `ui_type == "hidden"`; the label `ui_label` else `u.name`; `initial(i)` is `Component(u.type, u.initializer_value, i)` when `u.has_initializer_value`, else 0; then, in this order: a `bool` scalar is a `Tick` (default 0 or 1); a scalar with `IsList(ui_type)` and items is a `List` (min 0, max items - 1, step 1, integer, default the initial value rounded); `ui_type == "color"` on a float `float3`/`float4` is a `Colour`/`ColourAlpha` (default `ColourInt` of the initial components, alpha 1 for `float3`); any other scalar is `Scalar(u, SettingKey(key, u.name), label, ui_type, initial(0))`; a vector gives `Scalar(u, SettingKey(key, u.name, kComponentKeys[i]), label + " " + kComponentNames[i], ui_type, initial(i))` for each component. Every setting of a uniform has the uniform's tooltip. With `ui_category` non-empty, the made settings go into the group `<effect>|category:<category>` (created at the end of the list when it is not there yet, label the category), else to the end of the list.
  `UniformBytes` and `WriteSpecialUniforms` share:

```cpp
// Writes one 32-bit component in the uniform's own type; nothing outside the buffer.
void Put(std::vector<uint8_t> *bytes, size_t at, const type &t, double value)
{
	if (at + 4 > bytes->size())
		return;
	uint8_t *p = bytes->data() + at;
	if (t.is_floating_point()) {
		const float f = (float)value;
		std::memcpy(p, &f, 4);
	} else if (t.is_boolean()) {
		const uint32_t b = value != 0 ? 1u : 0u;
		std::memcpy(p, &b, 4);
	} else if (t.is_signed()) {
		const int32_t i = (int32_t)std::lround(value);
		std::memcpy(p, &i, 4);
	} else {
		const uint32_t v = value <= 0 ? 0u : (uint32_t)std::llround(value);
		std::memcpy(p, &v, 4);
	}
}

// Where component i (row by row for a matrix) of array element e lies: HLSL's constant buffer packing gives a matrix's rows and an
// array's elements 16-byte registers each (ReShade writes matrices row_major).
size_t Place(const reshadefx::uniform &u, unsigned e, unsigned i)
{
	if (u.type.is_matrix())
		return u.offset + (size_t)e * u.type.rows * 16 + (i / u.type.cols) * 16 + (i % u.type.cols) * 4;
	if (u.type.is_array())
		return u.offset + (size_t)e * 16 + (size_t)i * 4;
	return u.offset + (size_t)i * 4;
}
```

  `UniformBytes`: the zeroed buffer; for each uniform with an initializer, each element (`array_data[e]` for an array, while it has one) and each component (at most 16) `Put` at `Place`; then, for a scalar or vector without a `source`: a value under `SettingKey(key, u.name)` is a colour's ABGR int (`ui_type == "color"`, float, 3 or 4 components: `ColourComponents`, the first `n` written) or, for a scalar, its value; for a vector the values under the component keys. `WriteSpecialUniforms`: for each uniform with `SpecialOf != None` (scalars and vectors only): `Timer` component 0 `frame.timer_ms`; `FrameTime` `frame.frame_time_ms`; `FrameCount` `frame.frame_count`; `Random` an integer `min + state->random() % (max - min + 1)` (annotations `min` default 0, `max` default 32767) in every component; `PingPong` (annotations `min` default 0, `max` default 1, `step` `float2` default 1, 0): the state's value moves by `step.x * frame.frame_time_ms / 1000` in its direction (1 at first) and turns at `min` and `max`; components 0 and 1 the value and the direction; `Date` the four `frame.date` values; `Zero` 0 in every component. `ColourInt` and `ColourComponents`: R in bits 0 to 7, G 8 to 15, B 16 to 23, A 24 to 31, each `std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)` and back `/ 255.0f`.
- [ ] **Step 4:** `unit` passes; full `.\build.bat`. **Commit**: "Plan 24 task 2: the effect's settings and its uniform bytes".

---

### Task 3: The runtime on a Direct3D 11 device, and its check on the check's own device

**Files:** Create `src/reshade/effect_runtime.h`, `src/reshade/effect_runtime.cpp`, `tests/engine_check_common.h`, `tests/engine_check_reshade.h`, `tests/engine_check_reshade.cpp`, `tests/reshade/YavcuCompute.fx`, `tests/reshade/YavcuStates.fx`, `tests/reshade/YavcuFrames.fx`. Modify `src/CMakeLists.txt` (`yavcu_reshade`'s list), `tests/CMakeLists.txt` (`yavcu_engine_check`'s sources and links), `tests/engine_check.cpp`.

**Consumes:** `CompiledEffect`, `CompileEffect`, `TexturesFolderOf` (Task 1); `UniformBytes`, `FrameValues`, `SpecialState`, `WriteSpecialUniforms`, `SettingValues` (Task 2).
**Produces:** `struct EffectBytecode`, `CompileEntryPoints`, `class EffectRuntime` (`create`, `setUniforms`, `render`, `device`, `techniqueName`, `passCount`); `CheckReshadeRuntime(const std::string &temp)`, `WriteTintTexture(const std::string &folder)`, `CopyTestShaders(const std::string &to)`; `Check` and `WaitFor` declared in `engine_check_common.h`.

- [ ] **Step 1: The other test shaders.** `tests/reshade/YavcuCompute.fx`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The compute test effect (plan 24): a compute pass fills a storage texture, a pixel pass shows it.
#include "YavcuCommon.fxh"

texture YavcuComputeTex { Width = 8; Height = 8; Format = RGBA8; };
sampler YavcuComputeSampler { Texture = YavcuComputeTex; };
storage YavcuComputeStore { Texture = YavcuComputeTex; };

void FillCS(uint3 id : SV_DispatchThreadID)
{
	tex2Dstore(YavcuComputeStore, int2(id.xy), float4(0.25, 0.5, 0.75, 1.0));
}

float4 ShowPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuComputeSampler, float2(0.5, 0.5));
}

technique YavcuCompute
{
	pass Fill { ComputeShader = FillCS<8, 8>; DispatchSizeX = 1; DispatchSizeY = 1; }
	pass Show { VertexShader = YavcuFullscreenVS; PixelShader = ShowPS; }
}
```

  `tests/reshade/YavcuStates.fx`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The pass state test effect (plan 24): a cleared render target with two mip levels, its mipmaps, and additive blending onto the
// picture.
#include "YavcuCommon.fxh"

texture YavcuSmallTex { Width = 16; Height = 16; Format = RGBA8; MipLevels = 2; };
sampler YavcuSmall { Texture = YavcuSmallTex; };

float4 GreyPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return float4(0.25, 0.25, 0.25, 1.0);
}

float4 AddPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return float4(tex2Dlod(YavcuSmall, float4(texcoord, 0.0, 1.0)).rgb, 0.0);
}

technique YavcuStates
{
	pass Grey { VertexShader = YavcuFullscreenVS; PixelShader = GreyPS; RenderTarget = YavcuSmallTex; ClearRenderTargets = true; }
	pass Add { VertexShader = YavcuFullscreenVS; PixelShader = AddPS; BlendEnable = true; SrcBlend = ONE; DestBlend = ONE; }
}
```

  `tests/reshade/YavcuFrames.fx`:

```hlsl
// SPDX-License-Identifier: GPL-2.0-or-later
// The special uniform test effect (plan 24): the frame count in the red channel.
#include "YavcuCommon.fxh"

uniform int Frames < source = "framecount"; >;

float4 FramesPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return float4((Frames % 256) / 255.0, 0.0, 0.0, 1.0);
}

technique YavcuFrames { pass { VertexShader = YavcuFullscreenVS; PixelShader = FramesPS; } }
```

- [ ] **Step 2: The shared check helpers.** `tests/engine_check_common.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// What the engine check's files share (plan 24 put its ReShade sections in engine_check_reshade.cpp).
#pragma once
#include <functional>

void Check(bool ok, const char *what);
// Runs done until it is true or timeout_ms passed; true when it became true.
bool WaitFor(const std::function<bool()> &done, unsigned long timeout_ms);
```

  `engine_check.cpp`: `Check` and `WaitFor` lose `static` (their bodies unchanged; `WaitFor`'s second parameter `DWORD`, the same type as `unsigned long`) and the file includes `"engine_check_common.h"` and `"engine_check_reshade.h"`. `tests/CMakeLists.txt`: `add_executable(yavcu_engine_check engine_check.cpp engine_check_common.h engine_check_reshade.h engine_check_reshade.cpp)`, `target_link_libraries(yavcu_engine_check PRIVATE yavcu_engine Qt6::Gui d3d11 dxgi)`, and `target_compile_definitions(yavcu_engine_check PRIVATE YAVCU_RESHADE_TESTS="${CMAKE_SOURCE_DIR}/tests/reshade")`.
- [ ] **Step 3: Failing engine check lines.** `tests/engine_check_reshade.h` declares `void CheckReshadeRuntime(const std::string &temp);`, `bool CopyTestShaders(const std::string &to);` (copies `YAVCU_RESHADE_TESTS` recursively into `<to>\Shaders`, true when every file was copied) and `bool WriteTintTexture(const std::string &folder);` (writes `<folder>\Textures\yavcu_check_tint.png`, 4 by 4 pixels of R 0, G 128, B 255, A 255, with `QImage(4, 4, QImage::Format_RGBA8888)` and `save(..., "PNG")`; a texture of the program's own, written at run time). `CheckReshadeRuntime(temp)` is called in `main` after `engine.stop()` and the leak line, before `CheckEngineOnEachAdapter(temp)`; it prints `reshade runtime (plan 24)` and works in `<temp>\yavcu-engine-check-reshade` (removed at its end):
  - Its own device: `D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level_11_0, 1, D3D11_SDK_VERSION, ...)` and the immediate context; an input texture 64 by 32 `DXGI_FORMAT_R8G8B8A8_TYPELESS` (`D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET`) filled with R 192, G 128, B 64, A 255 (the test pattern's colour), an output texture of the same kind, and a staging texture to read pixel (8, 8) back (`CopyResource`, `Map` with `D3D11_MAP_READ`). A helper `Run(file, values, frame_count, out[4])`: `CompileEffect` at 64 by 32 (shaders folder `<work>\Shaders`), `CompileEntryPoints`, `EffectRuntime::create` (technique empty, textures folder `TexturesFolderOf`), `setUniforms(UniformBytes(...))`, `render`, the pixel; it prints `  <file>: <first error, or "compiled, <technique>, <n> passes">, (8,8) R=.. G=.. B=.. A=..`.
  - `CopyTestShaders` and `WriteTintTexture` succeed: `"the check's shaders and its texture are written to a temporary folder"`.
  - `YavcuCheck.fx` at its default: R 96, G 128, B 160 within 2, A 255: `"the runtime runs two passes through a half-size render target with a texture from the textures folder (Strength 0.5: halfway to the texture's colour)"`; with `{"YavcuCheck.fx|Strength": 1.0}`: R 0, G 128, B 255 within 2: `"a uniform's value from the settings reaches the passes"`.
  - `YavcuCompute.fx`: R 64, G 128, B 191 within 2: `"a compute pass writes a storage texture that a pixel pass then reads"`.
  - `YavcuStates.fx`: R 255, G 192, B 128 within 2: `"a cleared render target, its generated mip level and additive blending give the expected sum"`.
  - `YavcuFrames.fx` rendered with `frame_count` 1 and then 2 on the same runtime: R 1 and then R 2 exactly: `"the framecount uniform is written each frame"`.
  - Without the texture (the PNG removed): `create` of `YavcuCheck.fx` fails with an error that holds `yavcu_check_tint.png` and `was not found`: `"a missing source= texture is an error that names the file"`.
  - `CompileEntryPoints` of every test effect but `YavcuBroken.fx` succeeds, and one line prints the total `D3DCompile` time (printed, not judged).
  - The section's duration on its last line.
  Build: fails.
- [ ] **Step 4: The runtime's header.** `src/reshade/effect_runtime.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): a compiled effect run on a Direct3D 11 device. The HLSL of effect_compiler.h compiled with D3DCompile
// (shader model 5), the effect's textures, samplers and uniform buffer, and one technique's passes from an input picture into an
// output picture (alpha 1). It runs on the device it is given: libobs's in the filter (reshade_filter.h, between two
// SwapDeviceContextState calls), the engine check's own in its check.
#pragma once
#include <d3d11.h>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace yavcu {

struct CompiledEffect;
struct FrameValues;

// The bytecode of each entry point (vs_5_0, ps_5_0 or cs_5_0), in the order of CompiledEffect::hlsl.
struct EffectBytecode {
	std::vector<std::pair<std::string, std::string>> code;
};
// D3DCompile of every entry point (D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1, as ReShade's own default). False
// with *error: FirstError of D3DCompile's messages (relative to the shaders folder); no device is needed.
bool CompileEntryPoints(const CompiledEffect &effect, const std::filesystem::path &shaders_folder, EffectBytecode *out,
			std::string *error);

class EffectRuntime {
public:
	EffectRuntime();
	~EffectRuntime();
	EffectRuntime(const EffectRuntime &) = delete;
	EffectRuntime &operator=(const EffectRuntime &) = delete;

	// Makes everything for the technique named `technique` (empty or not found: the first) at width x height: the shaders, the
	// back buffer and its copy for COLOR, a 1x1 DEPTH of 0, the effect's textures (source= ones read from textures_folder or its
	// subfolders), samplers, states and the uniform buffer. False with *error (the Status's text after "Could not compile: ").
	bool create(ID3D11Device *device, const CompiledEffect &effect, const EffectBytecode &code, const std::string &technique,
		    uint32_t width, uint32_t height, const std::filesystem::path &textures_folder, std::string *error);
	// The uniform buffer's bytes (UniformBytes); the special uniforms are written over a copy at each render.
	void setUniforms(const std::vector<uint8_t> &bytes);
	// Runs the technique: input (width x height, R8G8B8A8 TYPELESS or UNORM) into output (the same). Ends with the context's
	// ClearState: a caller that shares the context swaps its own state around this (the filter does).
	bool render(ID3D11DeviceContext *context, ID3D11Texture2D *input, ID3D11Texture2D *output, const FrameValues &frame);

	ID3D11Device *device() const;
	const std::string &techniqueName() const; // the technique run: its ui_label, else its name (the Status's)
	size_t passCount() const;

private:
	struct Impl;
	std::unique_ptr<Impl> d;
};

} // namespace yavcu
```

- [ ] **Step 5: The runtime.** `src/reshade/effect_runtime.cpp`, as ReShade's own `runtime::render_technique` does it (decision 14 for textures, 15 for special uniforms):
  - **Formats.** `reshadefx::texture_format`'s values are DXGI's (`rgba8` = 28 = `DXGI_FORMAT_R8G8B8A8_UNORM`, `r16f` = 54, ...); the resource format is that value, except `rgba8`, whose resource is `DXGI_FORMAT_R8G8B8A8_TYPELESS` with `R8G8B8A8_UNORM` and `R8G8B8A8_UNORM_SRGB` views; `unknown` is an error (`<texture>: the texture has no format`). The back buffer and its `COLOR` copy are `R8G8B8A8_TYPELESS`, `D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE`, the input's size; every view on them names `R8G8B8A8_UNORM` (or `_SRGB`), never the typeless format.
  - **Textures** by `unique_name`: `semantic == "COLOR"` is the copy, `"DEPTH"` the 1x1 `R32_FLOAT` of 0, any other semantic an error (`<texture>: the semantic <semantic> is not one the program has`); a render target gets `D3D11_BIND_RENDER_TARGET`, a storage target `D3D11_BIND_UNORDERED_ACCESS` (UAVs per mip level, `R8G8B8A8_UNORM` for `rgba8`), `levels > 1` with `D3D11_RESOURCE_MISC_GENERATE_MIPS` (and `D3D11_BIND_RENDER_TARGET`); a `source` annotation: the file found by decision 14, `QImageReader` (`read()`; a null image is an error with `reader.errorString()`), `convertToFormat(QImage::Format_RGBA8888)`, `scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)` when the size differs, uploaded with `UpdateSubresource` into level 0 (RGBA8: as is; R8: the red bytes; RG8: red and green; another format: `<texture>: <file> cannot be loaded into a texture of format <n>`), then `GenerateMips` when `levels > 1`. Not found: `<texture>: <file> was not found in <textures folder>`.
  - **Shaders.** `CreateVertexShader`, `CreatePixelShader`, `CreateComputeShader` from `EffectBytecode` by entry point name; a compute pass on a device below feature level 11.0 is an error (`the effect has compute passes, which need a Direct3D 11.0 graphics card`). The program's own output pass (alpha 1, decision 12), compiled once at `create` with `D3DCompile` from:

```cpp
// The runtime's last pass (plan decision 12): the back buffer into the output with alpha 1.
const char kOutputShader[] = R"(
Texture2D<float4> back_buffer : register(t0);
void vs_main(uint id : SV_VertexID, out float4 position : SV_Position)
{
	const float2 t = float2(id == 2 ? 2.0 : 0.0, id == 1 ? 2.0 : 0.0);
	position = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float4 ps_main(float4 position : SV_Position) : SV_Target
{
	return float4(back_buffer.Load(int3(position.xy, 0)).rgb, 1.0);
}
)";
```

  - **Samplers.** For each pass's `sampler_bindings`, one `ID3D11SamplerState` per `entry_point_binding` from `module.samplers[index]`: `Filter` = `(D3D11_FILTER)filter` (ReShade's values are D3D11's), `AddressU/V/W` = `(D3D11_TEXTURE_ADDRESS_MODE)address_*` (the same values), `MipLODBias`, `MinLOD`, `MaxLOD`, `MaxAnisotropy` 16, `ComparisonFunc` `NEVER`.
  - **Pass states.** A blend state per pass: `IndependentBlendEnable` TRUE, for each of the 8 targets `BlendEnable`, `SrcBlend`/`DestBlend` mapped (`zero` ZERO, `one` ONE, `source_color` SRC_COLOR, `one_minus_source_color` INV_SRC_COLOR, `dest_color` DEST_COLOR, `one_minus_dest_color` INV_DEST_COLOR, `source_alpha` SRC_ALPHA, `one_minus_source_alpha` INV_SRC_ALPHA, `dest_alpha` DEST_ALPHA, `one_minus_dest_alpha` INV_DEST_ALPHA; for the alpha factors a colour factor becomes its alpha one, as D3D11 requires), `BlendOp`/`BlendOpAlpha` = `(D3D11_BLEND_OP)op` (the same values), `RenderTargetWriteMask`; a depth-stencil state (depth off; `StencilEnable`, the masks, `StencilFunc` = `(D3D11_COMPARISON_FUNC)(func + 1)`, the ops `zero` ZERO, `keep` KEEP, `replace` REPLACE, `increment_saturate` INCR_SAT, `decrement_saturate` DECR_SAT, `invert` INVERT, `increment` INCR, `decrement` DECR, for both faces); one rasterizer state (solid, no culling, no scissor); a `D24_UNORM_S8_UINT` stencil buffer of the picture's size when a pass enables stencil.
  - **render**: the bytes of `setUniforms` copied, `WriteSpecialUniforms` over them, `Map(WRITE_DISCARD)` into the uniform buffer (when the module has uniforms); `CopyResource(back_buffer, input)` and `CopyResource(colour, input)`; then per pass, as `runtime::render_technique`: before a pass, when the previous pass wrote the back buffer, `CopyResource(colour, back_buffer)`. A compute pass: `CSSetShader`, the buffer at `b0`, its samplers at their `entry_point_binding`, its textures' views (the sRGB view when `texture_binding::srgb`) at theirs, its storages' UAVs (`module.storages[index]`'s texture at its `level`) at theirs, `Dispatch(viewport_width, viewport_height, viewport_dispatch_z)`, then those bindings cleared and the mipmaps of written textures with `levels > 1` generated. A draw pass: every pixel shader view cleared first; the targets are the back buffer (`render_target_names[0]` empty; the sRGB view with `srgb_write_enable`) or the named textures' views (sRGB views for `rgba8` with `srgb_write_enable`); `ClearRenderTargetView` with zeros when `clear_render_targets`; the stencil buffer when `stencil_enable` and the pass's viewport is the picture's size, cleared at its first use in this render; `OMSetRenderTargets`, the blend state (factor null, mask all), the depth-stencil state with `stencil_reference_value`, the rasterizer state, the viewport (`viewport_width` and `viewport_height`, or the first target's size when they are 0), `IASetInputLayout(nullptr)`, `IASetPrimitiveTopology((D3D11_PRIMITIVE_TOPOLOGY)topology)` (the same values), `VSSetShader`, `PSSetShader` (none when the pass has no pixel shader), the buffer at `b0` of both, the samplers and the views, `Draw(num_vertices, 0)`; then the targets unbound and, with `generate_mipmaps`, `GenerateMips` of each target with `levels > 1`. Last, the output pass into an `R8G8B8A8_UNORM` view of `output` (cached by texture pointer) with the back buffer's view at `t0`, and `ClearState()`.
  - `CompileEntryPoints`: per `CompiledEffect::hlsl` entry, the profile from `module.entry_points` (`vs_5_0`, `ps_5_0`, `cs_5_0`), `D3DCompile(code, size, nullptr, nullptr, nullptr, name, profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &messages)`; a failure gives `FirstError(messages, shaders_folder)` (or `<entry point>: D3DCompile failed (0x<hr>)` when it is empty).
  `src/CMakeLists.txt`: `yavcu_reshade` gains `reshade/effect_settings.h reshade/effect_settings.cpp` (Task 2 added them) and `reshade/effect_runtime.h reshade/effect_runtime.cpp`.
- [ ] **Step 6:** `engine` (the new section; every existing line as before; the sound line is the known flaky one), `unit`; full `.\build.bat`. Put the section's lines and duration in the report. **Commit**: "Plan 24 task 3: the effect runtime on a Direct3D 11 device".

---

### Task 4: The libobs filter, its properties and status, and the engine check

**Files:** Create `src/reshade/reshade_filter.h`, `src/reshade/reshade_filter.cpp`. Modify `src/CMakeLists.txt` (`yavcu_engine`'s list, after `engine/window_capture.h engine/window_capture.cpp`), `src/engine/engine.cpp`, `tests/engine_check_reshade.h`, `tests/engine_check_reshade.cpp`, `tests/engine_check.cpp`.

**Consumes:** Tasks 1 to 3.
**Produces:** `kReshadeFilterId`, `RegisterReshadeFilter`, `SetReshadeLastFolder`, `ReshadeLastFolder`, `ApplyReshadeDefaults`, `ReshadeFilterStatus`, `ReshadeFilterCompilesForCheck`; `CheckReshadeFilter(yavcu::Engine &engine, yavcu::FrameTap &tap, const std::string &temp)` and `PrintOwnerShaders()` in the engine check.

- [ ] **Step 1: Failing engine check lines.** `CheckReshadeFilter(engine, tap, temp)` is called in `main` right after the plan 15 block's last line ("removing every filter leaves the program's own filters only") and before the plan 21 window capture block (the source there is the 640x360 test pattern with sound; the section waits up to 3 s for `engine.sourceSize` to be 640x360 first); it prints `reshade filter (plan 24)`, copies the test shaders and writes the tint texture into `<temp>\yavcu-engine-check-reshade-filter` (removed at its end), and uses a `pixel` reading as plan 15's block does (300 ms of taking the published frames, then `engine.canvasPixelForCheck(8, 8, out)`, BGRA) and `status = [&] { return yavcu::ReshadeFilterStatus(engine.filterSource(id)); }`:
  1. `engine.hasSourceType("yavcu_reshade_filter")`, its display name `ReShade effect` (`yavcu::FilterChain::typeName`) and that `engine.filterTypes(FilterKind::Video)` (the Add menu's list, sorted) holds it: `"the ReShade effect filter type is registered and listed among the video filter types"`.
  2. The plain pixel; `addFilter(Video, "yavcu_reshade_filter")`; within 2 s the status is `No effect chosen` and the pixel equals the plain one within 3: `"a ReShade filter without an effect passes the picture through unchanged"`.
  3. `changeFilterSettings(id, {"shaders_folder": "<shaders>", "effect": "YavcuCheck.fx"})` (the JSON built with the folder's backslashes escaped); within 10 s the status starts with `Compiled:`; it is exactly `Compiled: YavcuCheck, 2 passes`; the pixel is B 160, G 128, R 96 within 3: `"with YavcuCheck.fx at its default Strength the picture is mixed halfway with the texture's colour"`.
  4. `{"YavcuCheck.fx|Strength": 1.0}`: the pixel is B 255, G 128, R 0 within 3 after 300 ms, and `ReshadeFilterCompilesForCheck` did not grow: `"a changed setting takes effect at the next frame, without a recompile"`.
  5. A Color Correction filter added after it with gamma 1.0: the pixel differs from step 4's by more than 8 and 30 frames arrive in order within 1.5 s (popping the tap, serials rising): `"libobs draws on after the ReShade filter: a filter after it still changes the picture and frames keep coming in order"`; Color Correction removed.
  6. F7: `setFiltersOn(Video, false)`: the plain pixel within 3; on again: step 4's pixel within 3: `"Filters Enabled turns the ReShade filter off and on with the others"`.
  7. Saved and loaded: `saveFilters(<work>\filters.json)`; the file holds `yavcu_reshade_filter` and `YavcuCheck.fx|Strength`; `loadFilters` of it; within 10 s the loaded filter's status is `Compiled: YavcuCheck, 2 passes`, its settings JSON equals the saved one and the pixel is step 4's within 3: `"the ReShade filter is saved and loaded like any filter, its effect and settings with it"`.
  8. `{"effect": "YavcuBroken.fx"}`: within 10 s the status starts with `Could not compile: YavcuBroken.fx(6, ` and holds `error`; the pixel is the plain one within 3: `"a broken effect gives the Could not compile: status and leaves the picture unchanged"`; the status printed.
  9. `{"effect": "YavcuDefines.fx", "definitions": "YAVCU_LEVEL=2"}`: within 10 s (the definitions' 500 ms wait included) the status is `Compiled: LevelTwo, 1 pass`: `"the filter's definitions reach the preprocessor"`.
  10. The cache: the compile count `c`; `{"effect": "YavcuCheck.fx", "definitions": ""}`: compiled within 10 s with the count still `c`: `"an effect compiled before in the filter's life comes from its cache"`.
  11. All filters removed: the source's filters are the program's own only: `"removing the ReShade filter leaves the program's own filters only"`.
  12. `PrintOwnerShaders()` (decision 16): `owner's shaders (printed, not judged): <folder>` then one line per file `  <relative path>: compiled, <technique> (<n> passes)[, <technique> (<n> passes)...] in <ms> ms` or `  <relative path>: could not compile: <first error>`, then `  <compiled> of <files> compiled in <ms> ms`; a missing folder prints `owner's shaders: <folder> is not on this PC (printed only)`.
  13. The section's duration on its last line.
  The engine's stop and its leak line follow unchanged (the filter's libobs objects must be freed: the existing `": 0"` leak check covers them). Build: fails.
- [ ] **Step 2: The header.** `src/reshade/reshade_filter.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Filters...'s ReShade effect (plan 24): the libobs filter yavcu_reshade_filter, which runs one technique of a ReShade .fx
// file (effect_compiler.h, effect_settings.h, effect_runtime.h) on the source's picture at its own size, on libobs's Direct3D 11
// device. The engine registers it at every start, as its other own types.
#pragma once
#include <cstdint>
#include <string>

struct obs_data;
struct obs_source;

namespace yavcu {

constexpr const char *kReshadeFilterId = "yavcu_reshade_filter";

void RegisterReshadeFilter();
// [reshade] last_folder (plan decision 13): the folder last used in any ReShade filter, the Shaders folder's default for a new one.
void SetReshadeLastFolder(const std::string &folder);
std::string ReshadeLastFolder();
// Puts the defaults of a ReShade filter's effect settings (and its first technique) into the panel's copy of its settings (plan
// decision 10). Nothing for another filter.
void ApplyReshadeDefaults(obs_source *filter, obs_data *copy);
// A ReShade filter's Status text, and how many times it compiled an effect that was not in its cache (checks). Another filter: empty
// and 0.
std::string ReshadeFilterStatus(obs_source *filter);
uint64_t ReshadeFilterCompilesForCheck(obs_source *filter);

} // namespace yavcu
```

- [ ] **Step 3: The filter.** `src/reshade/reshade_filter.cpp` (includes `<windows.h>`, `<d3d11_1.h>`, `<wrl/client.h>`, `<obs.h>`, `<graphics/graphics.h>`, `<util/platform.h>`, the three `reshade/` headers, `"core/clock.h"`):
  - The keys `kFolderKey = "shaders_folder"`, `kEffectKey = "effect"`, `kTechniqueKey = "technique"`, `kDefinitionsKey = "definitions"`, `kStatusKey = "status"`; the texts `kStatusNone = "No effect chosen"`, `kStatusCompiled = "Compiled: "`, `kStatusFailed = "Could not compile: "`; `PassesText(n)`: `"1 pass"` or `"<n> passes"` (decision 9).
  - The last folder: a `std::mutex` and a `std::string` in the anonymous namespace; `SetReshadeLastFolder` and `ReshadeLastFolder` lock it; `NoteFolder(folder)` sets it when the folder is not empty.
  - `struct Description` (made on the graphics thread, read by `get_properties` on the window's thread): `folder`, `effect`, `definitions` it was made for, `std::vector<std::string> technique_names`, `technique_labels`, `std::vector<EffectSetting> settings`, `std::string status`. `struct ReshadeFilter`: `obs_source_t *source`; under `mutex`: `std::string settings_json` (the newest `update`'s), `uint64_t generation`, `std::shared_ptr<const Description> description` (a first one with `status = kStatusNone`), `std::atomic<uint64_t> compiles`; graphics thread only: the applied folder, effect, technique and definitions, `definitions_seen` and `definitions_since_ns` (decision 7), the size, `ID3D11Device *device`, `ComPtr<ID3DDeviceContextState> state`, `gs_texrender_t *input`, `gs_texture_t *output`, `std::unique_ptr<EffectRuntime> runtime`, `std::shared_ptr<CompiledEffect> compiled`, the cache (a `std::deque` of at most 8 `{std::string key; std::shared_ptr<CompiledEffect> effect; EffectBytecode code;}`), `SettingValues values`, `uint64_t applied_generation`, `uint64_t start_ns`, `uint64_t last_ns`, `uint32_t frame_count`.
  - `obs_source_info`: `id = kReshadeFilterId`, `type = OBS_SOURCE_TYPE_FILTER`, `output_flags = OBS_SOURCE_VIDEO`, `get_name` → `"ReShade effect"`, `create`, `destroy`, `update`, `get_defaults`, `get_properties`, `video_render`; `RegisterReshadeFilter()` calls `obs_register_source(&info)`; `engine.cpp` calls it right after `RegisterWindowCapture(); // plan 21` as `RegisterReshadeFilter(); // plan 24: Video > Filters...'s ReShade effect`.
  - `get_defaults(settings)`: `shaders_folder` the last folder, `effect`, `technique`, `definitions` empty. `create(settings, source)`: a new `ReshadeFilter`; when `shaders_folder` has no value of its own and the last folder is not empty, `obs_data_set_string(settings, kFolderKey, last)` (decision 13); then `update`. `update(data, settings)`: under the mutex, `settings_json = obs_data_get_json(settings)` and `++generation`; `NoteFolder(folder)`. `destroy`: `obs_enter_graphics()`, the runtime, the state, `gs_texrender_destroy(input)`, `gs_texture_destroy(output)`, `obs_leave_graphics()`, `delete`.
  - `get_properties(data)` (the window's thread): the description under the mutex and the filter's settings (`obs_source_get_settings`) for the folder and effect:

```cpp
	obs_properties_t *props = obs_properties_create();
	obs_property_t *folder = obs_properties_add_path(props, kFolderKey, "Shaders folder", OBS_PATH_DIRECTORY, nullptr,
							 folder_text.empty() ? ReshadeLastFolder().c_str() : folder_text.c_str());
	obs_property_set_modified_callback2(folder, FolderModified, f);
	obs_property_t *effect = obs_properties_add_list(props, kEffectKey, "Effect", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	FillEffects(effect, folder_text); // "None" (""), then EffectFiles(folder)
	obs_property_t *technique = obs_properties_add_list(props, kTechniqueKey, "Technique", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	const bool current = description->folder == folder_text && description->effect == effect_text;
	if (current)
		for (size_t i = 0; i < description->technique_names.size(); ++i)
			obs_property_list_add_string(technique, description->technique_labels[i].c_str(), description->technique_names[i].c_str());
	obs_property_set_visible(technique, current && description->technique_names.size() > 1);
	if (current)
		AddSettings(props, description->settings); // Group: obs_properties_add_group(props, key, label, OBS_GROUP_NORMAL, inner)
	obs_property_t *definitions = obs_properties_add_text(props, kDefinitionsKey, "Preprocessor definitions", OBS_TEXT_MULTILINE);
	obs_property_set_long_description(definitions, "One NAME=value per line, applied before compiling.");
	obs_property_t *status = obs_properties_add_text(props, kStatusKey, "Status", OBS_TEXT_INFO);
	obs_property_set_long_description(status, description->status.c_str()); // shown as the row's text (decision 3)
	return props;
```

    `AddSettings`: `Slider` → `obs_properties_add_int_slider(props, key, label, (int)min, (int)max, (int)step)` or `obs_properties_add_float_slider(..., min, max, step)`; `Number` → `obs_properties_add_int` or `obs_properties_add_float`; `List` → `obs_properties_add_list(..., OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT)` with `obs_property_list_add_int(p, item, index)`; `Tick` → `obs_properties_add_bool`; `Colour` → `obs_properties_add_color`; `ColourAlpha` → `obs_properties_add_color_alpha`; each with `obs_property_set_long_description(p, tooltip)` when the tooltip is not empty. `FolderModified(priv, props, property, settings)` (the panel's copy): `NoteFolder`, `obs_property_list_clear` of `effect` and fill it again from the copy's folder, return true (OBS refreshes the panel).
  - `ApplyReshadeDefaults(filter, copy)`: nothing unless `obs_source_get_unversioned_id(filter)` is `yavcu_reshade_filter`; else, under the mutex, for each setting of the description (children of groups too): `obs_data_set_default_double` (Slider and Number floats), `obs_data_set_default_int` (int Slider and Number, List, Colour, ColourAlpha: the value), `obs_data_set_default_bool` (Tick); and `obs_data_set_default_string(copy, kTechniqueKey, technique_names[0])` when there is one.
  - `video_render(data, effect)`, on the graphics thread inside the graphics context:

```cpp
	ReshadeFilter *f = static_cast<ReshadeFilter *>(data);
	obs_source_t *target = obs_filter_get_target(f->source);
	obs_source_t *parent = obs_filter_get_parent(f->source);
	const uint32_t cx = target ? obs_source_get_base_width(target) : 0;
	const uint32_t cy = target ? obs_source_get_base_height(target) : 0;
	ID3D11Device *device = static_cast<ID3D11Device *>(gs_get_device_obj());
	if (!target || !parent || !cx || !cy || !device || !f->prepare(device, cx, cy)) {
		obs_source_skip_video_filter(f->source); // not compiled: the picture passes through unchanged (the spec)
		return;
	}
	// The parent into the filter's own texture, as obs_source_process_filter_begin_with_color_space draws it (plan decision 12).
	gs_texrender_reset(f->input);
	if (!gs_texrender_begin(f->input, cx, cy)) {
		obs_source_skip_video_filter(f->source);
		return;
	}
	gs_blend_state_push();
	gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	struct vec4 clear_color;
	vec4_zero(&clear_color);
	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_ortho(0.0f, (float)cx, 0.0f, (float)cy, -100.0f, 100.0f);
	const uint32_t parent_flags = obs_source_get_output_flags(parent);
	if (target == parent && !(parent_flags & OBS_SOURCE_CUSTOM_DRAW) && !(parent_flags & OBS_SOURCE_ASYNC))
		obs_source_default_render(target);
	else
		obs_source_video_render(target);
	gs_blend_state_pop();
	gs_texrender_end(f->input);
	// The effect, with libobs's context state saved and restored at once around every raw call.
	ID3D11Texture2D *in = static_cast<ID3D11Texture2D *>(gs_texture_get_obj(gs_texrender_get_texture(f->input)));
	ID3D11Texture2D *out = static_cast<ID3D11Texture2D *>(gs_texture_get_obj(f->output));
	bool drawn = false;
	if (in && out) {
		ComPtr<ID3D11DeviceContext> context;
		device->GetImmediateContext(&context);
		ComPtr<ID3D11DeviceContext1> context1;
		ComPtr<ID3DDeviceContextState> previous;
		if (SUCCEEDED(context.As(&context1))) {
			context1->SwapDeviceContextState(f->state.Get(), &previous);
			drawn = f->runtime->render(context.Get(), in, out, f->nextFrame());
			context1->SwapDeviceContextState(previous.Get(), nullptr);
		}
	}
	if (!drawn) {
		obs_source_skip_video_filter(f->source);
		return;
	}
	gs_effect_t *draw = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_effect_set_texture(gs_effect_get_param_by_name(draw, "image"), f->output);
	while (gs_effect_loop(draw, "Draw"))
		gs_draw_sprite(f->output, 0, cx, cy);
```

    (`obs_source_skip_video_filter` after `gs_texrender_begin` failed is safe: nothing was drawn.) `prepare(device, cx, cy)` (graphics thread): a changed device makes `state` again (`ID3D11Device1::CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, &state)` with `level = device->GetFeatureLevel()`; a failure: status `Could not compile: the graphics card cannot keep libobs's drawing state apart (<hr>)`) and drops the runtime; `input` (`gs_texrender_create(GS_RGBA, GS_ZS_NONE)`) and `output` (`gs_texture_create(cx, cy, GS_RGBA, 1, nullptr, GS_RENDER_TARGET)`, made again at a new size); then, when the generation changed, the newest JSON is read (`obs_data_create_from_json`): the folder, effect, technique, definitions (a changed definitions text starts decision 7's 500 ms) and `values` (every key of the description's settings for which `obs_data_has_user_value`: `obs_data_get_double` for floats, `obs_data_get_int` for ints, lists and colours, `obs_data_get_bool` for ticks); a recompile is due when the folder, the effect or (after its wait) the definitions differ from the applied ones, or the size, or the device changed; the technique alone makes the runtime again from `compiled`. A recompile: no effect, or no such file in the folder → `runtime.reset()` and status `No effect chosen`; else `PreprocessEffect` (the source's size), the cache looked up by its text (a hit is moved to the back), else `CompileEffect` and `CompileEntryPoints` (`++compiles`; pushed, the oldest dropped beyond 8); a failure: status `Could not compile: <first error>`, no runtime; else a new `EffectRuntime::create(device, ..., TexturesFolderOf(folder))` between the two `SwapDeviceContextState` calls (as in `video_render`), status `Compiled: <techniqueName()>, <PassesText(passCount())>` or `Could not compile: <error>`. After each recompile or technique change a new `Description` (the module's `EffectSettings` with the effect key, the techniques' names and labels: `ui_label`, else the name) is published under the mutex and `obs_source_update_properties(f->source)` asks the panel to rebuild (OBS's panel reloads on its thread). Whenever the values, the module or the runtime changed, `runtime->setUniforms(UniformBytes(module, effect, values))`. True when there is a runtime. `nextFrame()`: `FrameValues` with `timer_ms` since `start_ns` (set when the runtime is made), `frame_time_ms` since `last_ns`, `++frame_count`, and the local date (`GetLocalTime`: year, month, day, seconds since midnight).
  - `ReshadeFilterStatus` and `ReshadeFilterCompilesForCheck`: for a source whose unversioned id is `yavcu_reshade_filter`, `obs_obj_get_data(source)`'s description's status and `compiles`.
- [ ] **Step 4:** `engine` (the new section; every existing line as before; the leak line `": 0"`; the sound line is the known flaky one), `unit`, `filters`, `plugins`; full `.\build.bat`. Put the section's lines, the owner's folder's lines (how many of the files compiled, which did not and why) and the section's duration in the report. **Commit**: "Plan 24 task 4: the ReShade effect filter".

---

### Task 5: The filter window, the panel's fixes, `[reshade] last_folder` and the ui check

**Files:** Create `src/app/ui_check_reshade.cpp`, `src/app/ui_check_filter_helpers.h`. Modify `src/ui/filter_panel.cpp`, `src/ui/main_window.cpp`, `src/ui/main_window_menus.cpp`, `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/app/ui_check_filters.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt` (the ui check list, after `app/ui_check_gpu.cpp`, and the compile definition of `app/ui_check_reshade.cpp`).

**Consumes:** `ApplyReshadeDefaults`, `SetReshadeLastFolder`, `ReshadeLastFolder`, `ReshadeFilterStatus` (Task 4); the test shaders.
**Produces:** `Settings::reshade_last_folder` (`QString`, `[reshade] last_folder`); `uicheck::CheckReshadeFilter(yavcu::Engine &, MainWindow &, const QString &folder)`; `uicheck::IsTabStop`, `NextTabStop`, `ExpectedTabStops`, `TabOrderIs` in `ui_check_filter_helpers.h`.

- [ ] **Step 1: Failing unit test of the setting.** `tests/test_settings.cpp`, in the file's style: `settings_reshade_last_folder_default_and_round_trip`: `Settings{}.reshade_last_folder.isEmpty()`; a saved file with `s.reshade_last_folder = "Q:\\Games\\reshade-shaders\\Shaders"` holds `"[reshade]\nlast_folder=Q:\\Games\\reshade-shaders\\Shaders\n"` and reads back equal with no warning; a file without a `[reshade]` section reads it empty with no warning. And the header comment test: the saved default file has a line starting `; [reshade] last_folder:`. Build only: fails.
- [ ] **Step 2: The setting.** `settings.h`, in `Settings` after `FilterSettings filters;`:

```cpp
	// Video > Filters...'s ReShade effect (plan 24): the Shaders folder last used in any ReShade filter, the default of a new one.
	QString reshade_last_folder;
```

  `settings.cpp`: save, after the `[filters]` section: `section("reshade"); put("last_folder", s.reshade_last_folder);`; load: `s.reshade_last_folder = r.text(QStringLiteral("reshade.last_folder"), s.reshade_last_folder); // plan 24: any text, kept as it is`; the header's comment gains, after the `[filters]` line: `"; [reshade] last_folder: the Shaders folder last used in a ReShade effect filter (Video > Filters...); the default of a new one.\n"`.
- [ ] **Step 3: Failing ui lines.** `ui_check_filter_helpers.h` declares, in `namespace uicheck`, `bool IsTabStop(QWidget *widget, QWidget *window)`, `QWidget *NextTabStop(QWidget *from)`, `QList<QWidget *> ExpectedTabStops(FiltersWindow &window)`, `bool TabOrderIs(const QList<QWidget *> &stops, QString *where)`; their bodies move unchanged from `ui_check_filters.cpp`'s anonymous namespace into `namespace uicheck` there (its uses unchanged). `ui_check_reshade.cpp` (declared in `ui_check_sections.h`; called in `ui_check.cpp` right after `uicheck::CheckFilterToggles(engine, window);`; it prints `reshade filter (plan 24):` and its duration last): the shaders copied recursively from `YAVCU_RESHADE_TESTS` into `<folder>\reshade\Shaders` and the tint PNG written into `<folder>\reshade\Textures` (as the engine check's helpers, written again here with Qt: `QDirIterator`, `QFile::copy`, `QImage::save`); the Video filters window opened as `CheckFilters` opens it; then:
  1. The Add menu holds `ReShade effect`, its action `addFilterType_yavcu_reshade_filter`, sorted with the others: `"the Add menu lists ReShade effect"`.
  2. That action triggered: a row `ReShade effect`, selected; the panel's controls (printed as `CheckFilterPanel` prints them) in this order and with these accessible names: `Shaders folder` (a read-only line edit), `Shaders folder: Browse` (a button), `Effect` (a combo box whose items are `None` and the test effects' relative paths in sorted order: `Sub\YavcuIncluded.fx`, `YavcuBroken.fx`, `YavcuCheck.fx`, `YavcuCompute.fx`, `YavcuDefines.fx`, `YavcuFrames.fx`, `YavcuSettings.fx`, `YavcuStates.fx`, once the folder is set), `Preprocessor definitions` (a plain text edit with the description `One NAME=value per line, applied before compiling.` and `tabChangesFocus()`), `Status: No effect chosen` (a label that is a tab stop); no Technique control is visible: `"a new ReShade filter's panel shows the folder, the effect list, the definitions and its status, each named"`.
  3. The folder: `engine.changeFilterSettings(id, {"shaders_folder": "<folder>\reshade\Shaders"})` then the panel reloaded (`fw->panel()->reload()`, as `CheckFilterPanel` does after a reset) and `window.filtersChanged()`: the Effect list as in 2; `window.settings().reshade_last_folder` is that folder: `"the folder lists its effects and becomes [reshade] last_folder"`.
  4. `YavcuSettings.fx` chosen in the Effect combo (`setCurrentIndex` of its item, as a keyboard choice ends): within 10 s the Status reads `Status: Compiled: First look, 1 pass`; then the controls: a group box `Look` holding `Amount` (a slider and a spin box, both named `Amount`, the description `How strong the effect is.`, the spin box at 1.25) and `Invert` (a ticked check box), then `Steps` (spin box 4), `Free number` (spin box 0.5), `Mode` (combo box `Soft`, `Hard`, `Off` on `Hard`, the description `Which curve is used.`), `Pick` (combo box `Left`, `Right` on `Left`), `Tint: Select color`, `Glow: Select color`, `Offset X` (0.25), `Offset Y` (-0.5), the Technique combo box visible with `First look` and `Second` between Effect and the settings: `"the effect's settings are shown in the file's order with their labels, descriptions, groups and initial values"`.
  5. Every control has an accessible name, and `TabOrderIs(ExpectedTabStops(*fw), &where)`: `"the ReShade filter's settings are reached by Tab in order, as other filters' are"` (`where` printed on failure).
  6. An edit: the Amount spin box set to 0.5: within 1 s the filter's settings JSON holds `"YavcuSettings.fx|Amount":0.5` (compacted as `CheckFilterPanel` does): `"a setting changed in the panel reaches the filter"`.
  7. The Technique combo set to `Second`: within 10 s `Status: Compiled: Second, 2 passes`: `"the technique list switches the technique"`.
  8. `YavcuBroken.fx` chosen: within 10 s the Status's name starts with `Status: Could not compile: YavcuBroken.fx(6, `: `"a broken effect's status names its file and line"`.
  9. A second ReShade filter added through the Add menu: its settings JSON's `shaders_folder` is the folder of 3: `"a new ReShade filter starts in the folder last used"`.
  10. `window.saveNow()`: the check's filters file holds two entries with the id `yavcu_reshade_filter`, the first with `YavcuBroken.fx`: `"the ReShade filters are saved to filters.json"`.
  11. Both removed (the engine's `removeFilter`), the window closed: the source's filters are the program's own only (`engine.sourceFilterNamesForCheck()` equal to the list before the section).
  Build: fails.
- [ ] **Step 4: The panel's fixes.** `filter_panel.cpp` (includes `"reshade/reshade_filter.h"`, `<QPlainTextEdit>`, `<QTextDocumentFragment>`): `FillCopy` gains, after `obs_data_apply(copy, live);`: `yavcu::ApplyReshadeDefaults(source, copy); // plan 24: an effect's settings default to the effect's values`. In the anonymous namespace:

```cpp
// OBS's info text (OBS_TEXT_INFO) is a label in a row's field. Plan 24: a tab stop, selectable by keyboard and named
// "<row label>: <text>", so Tab reaches it and a screen reader reads it there (the ReShade filter's Status).
void FixInfoTexts(QFormLayout *form)
{
	for (int row = 0; row < form->rowCount(); ++row) {
		QLayoutItem *field = form->itemAt(row, QFormLayout::FieldRole);
		if (QLabel *info = field ? qobject_cast<QLabel *>(field->widget()) : nullptr) {
			info->setFocusPolicy(Qt::TabFocus);
			info->setTextInteractionFlags(info->textInteractionFlags() | Qt::TextSelectableByKeyboard);
			const QString label = LabelText(form->itemAt(row, QFormLayout::LabelRole));
			const QString text = QTextDocumentFragment::fromHtml(info->text()).toPlainText().trimmed();
			info->setAccessibleName(label.isEmpty() ? text : label + QStringLiteral(": ") + text);
		}
		QLayoutItem *span = form->itemAt(row, QFormLayout::SpanningRole);
		if (QGroupBox *group = span ? qobject_cast<QGroupBox *>(span->widget()) : nullptr)
			if (QFormLayout *inner = qobject_cast<QFormLayout *>(group->layout()))
				FixInfoTexts(inner);
	}
}
```

  `fixControls` calls `FixInfoTexts(form);` right before `NameRows(form);`, and in its loop over `controls()`: `if (QPlainTextEdit *edit = qobject_cast<QPlainTextEdit *>(control)) edit->setTabChangesFocus(true); // plan 24: Tab leaves a multi-line field`.
- [ ] **Step 5: The last folder in the window.** `main_window.cpp`, in the constructor after the settings are taken: `yavcu::SetReshadeLastFolder(settings_.reshade_last_folder.toStdString()); // plan 24`. `main_window_menus.cpp`'s `filtersChanged()`:

```cpp
void MainWindow::filtersChanged()
{
	filters_dirty_ = true;
	// Plan 24: the Shaders folder last used in a ReShade filter is kept in the settings ([reshade] last_folder).
	const QString last = QString::fromStdString(yavcu::ReshadeLastFolder());
	if (!last.isEmpty() && last != settings_.reshade_last_folder)
		settings_.reshade_last_folder = last;
	scheduleSave();
}
```

  `src/CMakeLists.txt`: `app/ui_check_reshade.cpp app/ui_check_filter_helpers.h` in the ui check list, and

```cmake
# Plan 24: the ui check's ReShade section copies the program's own test shaders from the source tree.
set_source_files_properties(app/ui_check_reshade.cpp PROPERTIES
  COMPILE_DEFINITIONS "YAVCU_RESHADE_TESTS=\"${CMAKE_SOURCE_DIR}/tests/reshade\"")
```

- [ ] **Step 6:** `ui` (the new section; every existing line as before, `CheckFilterPanel` and `CheckFilters` included; known flaky lines rerun once), `unit`, `engine`; full `.\build.bat`. Put the section's lines and duration in the report. **Commit**: "Plan 24 task 5: the ReShade filter in the filter window, its keyboard fixes and the last folder".

---

### Task 6: HANDOFF

**Files:** Modify `HANDOFF.md`.

- [ ] **Step 1: HANDOFF** (Edit tool; then a `python -I` byte check of the changed lines: LF only, no stray byte):
  - The state lines at the top: plan 24 built on `plan-24-reshade-filter`, not merged.
  - A "Plan 24 (ReShade effects)" paragraph before plan 23's: branch, spec, plan, the commits; what the owner gets (the type `ReShade effect` in Video > Filters...'s Add list; its properties in order with their texts; how uniforms become settings, decision 4, and the Effect list's `None`, decision 5; the statuses, decision 9; F7, saving in filters.json; `[reshade] last_folder`, decision 13); how it works (ReShade 6.8.0's compiler vendored unchanged with its licence and `README.txt`; the macros, decision 8; the runtime's passes, textures and special uniforms, decisions 14 and 15; the filter's own texrender, the private `ID3DDeviceContextState` around every raw call and why (libobs's cached bindings), output alpha 1, decision 12; the compile cache keyed by the preprocessed text, decision 6; the definitions' 500 ms wait, decision 7; the panel's defaults and its two keyboard fixes, decisions 10 and 11); the checks (unit: the compiler and the settings mapping on the program's own test shaders; the engine check's runtime section on its own device and its filter section on the test pattern, with their figures; the owner's folder's printed lines: how many compiled and which did not; the ui section); the final build figures from the real run.
  - "For the owner to check", owner step 64 (the spec's words): "ReShade effects (plan 24): `SweetFX\CAS.fx` and `Deband.fx` on the console through Video > Filters...: settings reachable and read by the screen reader, the picture changed as expected; F7 on and off." with how: Video > Filters... (Alt+D, then the Filters entry), Add, `ReShade effect`; Shaders folder: Browse to `C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED\reshade-shaders\Shaders`; Effect: `SweetFX\CAS.fx`, then the Status (Tab to it) should read `Compiled: ...`; try Contrast and Sharpening; then another filter with `Deband.fx` (its Banding analysis group, Weber ratio and the others); F7 off and on. Listen for: each setting's name and its description (the effect's tooltip) read by the screen reader, the Status read where Tab reaches it, the Preprocessor definitions field leaving with Tab. Report the picture with and without, any effect that did not compile (its Status), and anything the screen reader did not read.
  - "## Live runs of plan 24 (for the controller)": the live check has no ReShade filter of its own (it never uses the owner's filters.json), so the controller's part is: read the engine check's `owner's shaders` lines in the final `.\build.bat` log (which of the owner's effects compile with the pinned compiler, and the first error of each that does not), and one regression run with the console on and its picture moving, the sound on: `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen adaptive -Display 1 -Report build\plan24\live-adaptive.txt`, compared with plan 23's `live-gpu0-adaptive.txt` figures (the delay to the screen, the generator's time, the sound's offset; nothing should change: the program draws no ReShade filter there). Look at the saved picture beside the report. The owner's step 64 is the ReShade filter's first run on the console.
  - Known limits (the spec's four and this plan's): (1) no depth buffer: effects that use depth (`DisplayDepth`, depth of field, ambient occlusion) show nothing useful (`DEPTH` is a 1x1 texture of 0); (2) mouse and key uniforms are 0; effects that follow the mouse do not move; (3) the effects run at the source's size (the console's resolution), before scaling, so an effect meant for the screen's size sees the smaller picture; (4) effects written for a newer ReShade than 6.8.0 may not compile. This plan's: (5) a recompile (a new effect, folder or definitions, or a new source size) runs on libobs's graphics thread, so the picture holds for its time (the engine check prints the owner's effects' compile times); (6) Defaults in the filter window resets the folder to the last folder and the effect to None, as OBS's Defaults resets every setting of a filter; (7) a vector's components with `slider`/`drag` and both limits are sliders, not number fields (decision 4); (8) the Effect list's `None` and the singular `1 pass` are this plan's texts (decisions 5 and 9); (9) a `source=` texture of a format other than RGBA8, R8 or RG8 is not loaded (the effect does not compile); (10) ReShade presets (`ReShadePreset.ini`), add-ons, and effects after scaling or after frame generation are not built (the spec's "Not in this plan").
  - "Next plans": plan 24 built (branch, awaiting merge, its controller lines and owner step 64); next, profiles (the owner's other request: named sets of the settings and filters, which will carry the ReShade filters through `filters.json`, as the spec says); then the open follow-ups, carried over: the live runs and owner steps of plans 16 (57), 18 (58), 19 (59), 20 (60), 21 (61), 22 (62), 23 (63) and 24 (64); the access key of Preferred GPU if the owner wants G; a keyboard check of the whole menu bar; a picture rule that tells the card's "No Signal" screen from a console picture and ending a live check when its window is closed; a shared fence for Direct3D 11 to 12 and FRC on a native Direct3D 12 device; a fullscreen that presents straight to the screen; the plan 8 follow-ups list as it stands; for ReShade: effects after scaling or frame generation, presets, a depth buffer from game capture.
- [ ] **Step 2: Full `.\build.bat`**, figures into HANDOFF. **Commit**: "Plan 24 task 6: HANDOFF".

---

## Self-review against the spec

- **Decisions (owner):** built in with ReShade's own compiler, no injection or overlay (Tasks 1 and 3); a filter in Video > Filters..., OBS's panel with the program's keyboard fixes (Tasks 4 and 5), on the captured picture at the source's size before the frame tap, scaling and frame generation (the filter runs in libobs's source drawing; the frame tap takes the canvas after it, `OnMainRendered`; Task 4's engine check reads the tap's picture); filters.json carries it (Task 4 step 7, Task 5 step 10), so profiles can later.
- **What the owner gets:** the type `ReShade effect`, `yavcu_reshade_filter`, in the Add list, added, ordered, switched, removed, saved like any filter, F7 included (Task 4 steps 1, 6, 7; Task 5 steps 1, 9 to 11); the properties in the spec's order with its labels (Task 4 step 3): the folder with its default from `[reshade] last_folder` (decision 13, Task 5 steps 2, 3, 9), the textures folder rule (decision 14, Task 1 test), the Effect list of `.fx` files in subfolders with relative paths, sorted, refilled when the folder changes (`FolderModified`; decision 5 adds `None`), the Technique list shown only with more than one, default the first (Task 4 step 3, `ApplyReshadeDefaults`), each uniform's setting by `ui_type` with `ui_min`/`ui_max`/`ui_step`, `ui_items`, bool ticks, colours, components `<label> X`..., labels, tooltips as long descriptions, categories as groups, defaults the initial values (Task 2, decision 4; the components' sliders flagged), the definitions (Task 1, decisions 7 and 8), the Status's three texts and the pass-through when not compiled (Task 4, decision 9; `1 pass` flagged); a setting at the next frame, a recompile of folder, effect, technique or definitions on the graphics thread at its next render (Task 4 `prepare`; the window never waits for a compile).
- **How it works:** `third_party/reshadefx/` at one pinned tag with its licence, unchanged, its own library and options, a README with the tag and the way the files were taken (Task 1, decision 1); `effect_compiler` with the include paths, the definitions and the standard macros, SM5 HLSL per entry point, errors as text (Task 1, decision 8); `effect_settings` pure and unit-tested both ways (Task 2); `effect_runtime` with `D3DCompile`, the back buffer as `COLOR`, an empty `DEPTH`, render targets with formats and mip levels, `source=` textures through Qt's image reader, samplers, the uniform buffer, passes with render targets, clear, blend, stencil, viewport, primitive and vertex count, `GenerateMipMaps`, the special uniforms and compute passes (Task 3, decisions 14 and 15); `reshade_filter` with `video_render`, its own texrender at the source's size, `gs_get_device_obj` and `gs_texture_get_obj`, the context state saved and restored (decision 12: `SwapDeviceContextState`, chosen over saving single bindings because libobs caches what it bound), the default effect's draw, registered by the engine as its own types (Task 4); the compile cached per contents, definitions and size for the filter's life (decision 6).
- **Checks:** unit tests of the mapping and the bytes on the program's own test shaders in `tests/reshade/` (Tasks 1 and 2); the engine check's section with a two-pass effect with a render target, a uniform from a setting and a `source=` texture on the test pattern, the expected colour in the frame tap's picture, the broken shader's status with the picture unchanged, and libobs's next draw unaffected (Task 4 steps 1.3 to 1.8; Task 3's own-device runtime lines besides); the printed-only line per `.fx` of the owner's folder when it exists (decision 16, Task 4 step 1.12); the ui check's section in the filter window: the folder, the effect list, the technique list, the settings with labels and descriptions, the status, by keyboard (Task 5); owner step 64 in the spec's words (Task 6).
- **Known limits and Not in this plan:** the spec's four and three, in HANDOFF's Known limits (Task 6).
- **Names:** `yavcu_reshade_filter`, `kReshadeFilterId`, `shaders_folder`, `effect`, `technique`, `definitions`, `status`, `<effect>|<uniform>`, `EffectSource`, `PreprocessedEffect`, `CompiledEffect`, `EffectBytecode`, `EffectSetting`, `SettingKind`, `SettingValues`, `FrameValues`, `SpecialState`, `EffectRuntime`, `RegisterReshadeFilter`, `SetReshadeLastFolder`, `ReshadeLastFolder`, `ApplyReshadeDefaults`, `ReshadeFilterStatus`, `ReshadeFilterCompilesForCheck`, `Settings::reshade_last_folder`, `CheckReshadeRuntime`, `CheckReshadeFilter`, `PrintOwnerShaders`, `CopyTestShaders`, `WriteTintTexture` are used the same way in every task.
