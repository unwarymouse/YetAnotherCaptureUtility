# ReShade effects as a filter: design

Date: 2026-11-26. Plan 24. The owner asked for support of ReShade's `.fx` shaders (their installed copy:
`C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED\reshade-shaders\Shaders`, with `Deband.fx`, `LUT.fx`, `Daltonize.fx`,
`UIMask.fx`, `DisplayDepth.fx` and the SweetFX folder: `CAS.fx`, `LumaSharpen.fx`, `CRT.fx`, `Levels.fx`, `Curves.fx`, `Vibrance.fx`,
`Tonemap.fx`, `SMAA.fx` and others; textures in `reshade-shaders\Textures`). Design approved by the owner on 2026-11-26.

## Decisions (owner, 2026-11-26)
- Built in: the program compiles the `.fx` files itself with ReShade's open-source effect compiler and runs them; no ReShade
  injection, no ReShade overlay.
- As a filter in Video > Filters... (plan 15's filter window and OBS's properties panel with the program's keyboard fixes), on the
  captured picture at the source's size, before the frame tap, scaling and frame generation.
- Profiles (a later plan) will carry these filters through `filters.json`.

## What the owner gets
- A video filter type `ReShade effect` (source id `yavcu_reshade_filter`) in Video > Filters...'s Add list. It is added, ordered,
  switched on and off, removed and saved like any filter; F7 (Filters Enabled) includes it.
- Its properties (OBS's properties panel), in this order:
  - `Shaders folder` (a folder path; default: the folder last used in any ReShade filter, kept in the program's settings as
    `[reshade] last_folder`; empty at first). The textures folder is `<shaders folder>\..\Textures` when it exists, else the shaders
    folder itself.
  - `Effect` (a list of the `.fx` files in the folder and its subfolders, relative paths such as `SweetFX\CAS.fx`, sorted; refilled
    when the folder changes).
  - `Technique` (a list of the effect's techniques; shown only when there is more than one; default the first).
  - The effect's own settings, one per uniform with UI annotations, in the file's order: `ui_type` `slider` or `drag` gives a slider
    (float or int, with `ui_min`, `ui_max`, `ui_step`; without min and max a number field), `combo`, `list` or `radio` gives a list from
    `ui_items`, a `bool` gives a tick, `color` (float3 or float4) gives a colour picker, a vector without a colour type gives one number
    field per component (`<label> X`, `Y`, `Z`, `W`). The label is `ui_label` (else the uniform's name); `ui_tooltip` becomes the
    property's long description (the screen reader's description). `ui_category` becomes a group. The default is the uniform's initial
    value.
  - `Preprocessor definitions` (multi-line text, `NAME=value` per line, applied before compiling).
  - `Status` (read-only text): `Compiled: <technique>, <n> passes` or `Could not compile: <first error with file and line>` or `No
    effect chosen`. A filter that is not compiled passes the picture through unchanged.
- A changed setting takes effect at the next frame; a changed folder, effect, technique or definition recompiles (on the graphics
  thread's next render, not blocking the window).

## How it works
- `third_party/reshadefx/`: ReShade's effect compiler (preprocessor, lexer, parser, symbol table, HLSL code generator) at one pinned
  release tag of `crosire/reshade`, with its licence file (BSD-3-Clause), unchanged; built as a static library with its own compile
  options; a README naming the tag and how the files were taken.
- `src/reshade/` (the program's code):
  - `effect_compiler.{h,cpp}`: runs the preprocessor (include paths: the effect's folder and the shaders folder; the definitions;
    ReShade's standard macros `__RESHADE__` (the pinned version), `BUFFER_WIDTH`, `BUFFER_HEIGHT`, `BUFFER_RCP_WIDTH`,
    `BUFFER_RCP_HEIGHT`, `BUFFER_COLOR_BIT_DEPTH` 8, `RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN` 0 and the other `RESHADE_DEPTH_*` at their
    defaults), parses, generates HLSL for shader model 5, and returns the effect's module: techniques, passes, textures, samplers,
    uniforms with annotations, and the HLSL per entry point; errors as text.
  - `effect_settings.{h,cpp}` (pure, unit-tested): maps uniforms and annotations to the property descriptions above and back to the
    uniform buffer's bytes.
  - `effect_runtime.{h,cpp}`: on a given `ID3D11Device`, compiles the HLSL with `D3DCompile`, creates the textures (the back buffer,
    `COLOR` semantic; an empty `DEPTH`; the effect's render targets with their formats and mip levels; `source=` textures loaded from
    the textures folder with Qt's image reader), samplers, the uniform buffer, and runs a technique's passes (render targets, clear,
    blend, stencil, viewport, primitive and vertex count, `GenerateMipMaps`), writing the result into an output texture. Special
    uniforms: `timer`, `frametime`, `framecount`, `random`, `pingpong`, `date`; `mousepoint`, `mousedelta`, `mousebutton`, `key` and
    `overlay_open` are 0. Compute passes are run when the generated code has them (shader model 5).
  - `reshade_filter.{h,cpp}`: the libobs filter (`obs_source_info`, `OBS_SOURCE_VIDEO`): in `video_render` it renders its parent into a
    `gs_texrender` at the source's size, takes the D3D11 device and texture from libobs (`gs_get_device_obj`, `gs_texture_get_obj`),
    saves the immediate context's state, runs the effect, restores the state, and draws the output texture with libobs's default
    effect. The filter is registered by the engine as the program's own source type (as the frame tap and sync filters are).
- Recompiles happen on the graphics thread when a setting that needs one changed; the compile result is cached per (file contents,
  definitions, size) for the filter's life.

## Checks
- Unit tests: the settings mapping (each `ui_type`, labels, tooltips, categories, defaults, vectors, colours, combo items) and the
  uniform bytes, on modules compiled from the program's own small test shaders in `tests/reshade/` (written for this plan, no copies of
  third-party shaders).
- Engine check: a section that adds a `ReShade effect` filter with a test shader (two passes and a render target, a uniform from a
  setting, a `source=` texture) to the test pattern and finds the expected colour change in the frame tap's picture; a broken test
  shader gives the `Could not compile:` status and leaves the picture unchanged; the state after the filter (the next libobs draw) is
  unaffected (the test pattern's other lines still pass).
- A printed-only line per `.fx` file in the owner's shaders folder when it exists (compiled or the first error), so the checks still
  pass on a PC without that folder.
- ui check: in the filter window, the ReShade filter's properties for a test shader (the folder, the effect list, the technique list,
  the settings with labels and descriptions, the status line), reachable by keyboard as the other filters' properties are.
- Owner step 64: `SweetFX\CAS.fx` and `Deband.fx` on the console through Video > Filters...: settings reachable and read by the screen
  reader, the picture changed as expected; F7 on and off.

## Known limits
- No depth buffer: effects that use depth (`DisplayDepth`, depth of field, ambient occlusion) show nothing useful.
- Mouse and key uniforms are 0; effects that follow the mouse do not move.
- The effects run at the source's size (the console's resolution), before scaling; an effect meant for the screen's size sees the
  smaller picture.
- Effects written for a newer ReShade than the pinned compiler may not compile.

## Not in this plan
- Running effects after scaling or after frame generation.
- ReShade presets (`ReShadePreset.ini`) import.
- ReShade add-ons.
