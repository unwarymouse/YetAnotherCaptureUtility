# Scaling filters and custom scale factor: design

Date: 2026-11-15. Asked for by the owner: the scaling filter chain of the Lossless Scaling list (reference: `<owner's notes>\Lossless_Scaling_3.2.2_Options_Reference.docx`), "include lanczos resampling too", every open-source filter of that list, one list with an automatic fallback when the picture is shrunk, one Sharpness dialog with fixed filter variants, and a custom scale factor. Today the picture is drawn by one pixel shader with a bilinear sampler (`src/output/d3d11_presenter.cpp`).

## What the owner gets
- **Video > Scaling** (`&Scaling`, a submenu after Crop...). One ticked choice, saved at once:
  1. `&Bilinear` (today's behaviour, the default)
  2. `&Nearest`
  3. `&Integer`
  4. `&Sharp Bilinear`
  5. `&Lanczos`
  6. `Bilinear + &CAS`
  7. `AMD &FSR 1`
  8. `N&VIDIA Image Scaling`
  9. `S&GSR`
  10. `&Anime4K`
  11. `&xBR`
  - a separator, then `S&harpness...` and `Scale Fac&tor...`
- **Sharpness...**: a dialog with one number field, 0 to 100, for the chosen filter; the value is remembered per filter. Enabled for Bilinear + CAS, AMD FSR 1, NVIDIA Image Scaling and SGSR; disabled for the others, with a status tip that says the chosen filter has no sharpness.
- **Scale Factor...**: a dialog with two choices, "Fit the window" (the default, today's behaviour) and "Custom", and a percentage field from 25 to 800 (step 5) that is enabled with Custom.
- Changing the filter shows "Scaling: <name>" on the status bar; the dialogs show "Sharpness N for <name>" and "Scale factor: fit the window" or "Scale factor N %".
- The advanced status bar gets a twelfth figure, **Filter**: the filter really in use and its graphics-card time per present, for example "Filter FSR 1 0.4 ms" (short names: Bilinear, Nearest, Integer, Sharp, Lanczos, CAS, FSR 1, NIS, SGSR, Anime4K, xBR). Like the other figures it is part of the status bar's accessible name while the bar is on.
- Every new entry has an access key that is unique in its menu, and both dialogs follow the existing ones (labels with mnemonics, accessible names, tab order in visual order, the first field focused, Enter accepts, Esc cancels, both themes).

## Mapping to Lossless Scaling
| Lossless Scaling | Here, after this piece |
|---|---|
| Scaling > Type: AMD FSR, NVIDIA Image Scaling, SGSR, BCAS, Anime4K, xBR, Sharp Bilinear, Integer, Nearest Neighbor | Video > Scaling, the same names (BCAS is "Bilinear + CAS") |
| Scaling > Type: LS1 | not possible (proprietary) |
| (not in Lossless Scaling) | Bilinear, Lanczos |
| Scaling > Mode: Auto, Custom scale factor | Video > Scaling > Scale Factor... |
| Per-filter sharpness | Video > Scaling > Sharpness... |
| Scaling > Resize before scaling; other variants of Anime4K and xBR | not in this piece |

## Sizes and the target
- **Source**: the captured picture after the crop.
- **Target**: the rectangle the picture is drawn in.
  - Fit the window: as today (`FitRect`: the largest rectangle of the source's aspect in the window's picture area, or the whole area with Keep Aspect Ratio off).
  - Custom: the source size times the percentage, rounded to whole pixels, centred in the picture area. Smaller than the area: black around it. Larger: the edges are cut off equally and the centre stays. Keep Aspect Ratio has no effect while Custom is on. View > Zoom is unchanged (it resizes the window to 50, 100 or 200 % of the source).
- **Shrinking**: the target is narrower or lower than the source.
- Only the visible part of a target that is larger than the picture area is computed, so no texture the passes make is wider or higher than the larger of the picture area and twice the source (the fixed results of Anime4K and xBR are twice the source; the first Lanczos pass keeps the source's height).

## What each filter does
| Filter | Passes | When shrinking |
|---|---|---|
| Bilinear | one, the existing shader, unchanged | the same |
| Nearest | one, point sampling | the same |
| Integer | one, point sampling, at the largest whole multiple n of the source that fits the picture area (Fit) or that does not exceed the custom factor (Custom), n at least 1; centred, black around it; Keep Aspect Ratio has no effect | Lanczos |
| Sharp Bilinear | one: hard pixel edges at the largest whole multiple not above the scale (per axis, at least 1), blended bilinearly for the rest | acts as Bilinear |
| Lanczos | two (horizontal, then vertical), 3 lobes; when shrinking the kernel is widened by the shrink factor, up to 4 times (beyond that the kernel stays at 4 times) | the same |
| Bilinear + CAS | bilinear to the target, then AMD CAS at the target size | the same |
| AMD FSR 1 | EASU to the target, then RCAS | Lanczos |
| NVIDIA Image Scaling | the NIS scaler to the target (its two coefficient textures) | Lanczos |
| SGSR | Qualcomm SGSR 1 to the target | Lanczos |
| Anime4K | Upscale CNN x2 (M): its passes at the source size give exactly twice the source; then Lanczos to the target | Lanczos |
| xBR | xBR level 2 at 2x: exactly twice the source; then Lanczos to the target | Lanczos |

- **Fallback**: the filter really used can differ from the chosen one (the "When shrinking" column). The menu keeps the chosen one ticked; the Filter figure shows the one in use. The first time a fallback happens, a message box says once: "This filter only enlarges the picture. While the picture is drawn smaller than the capture, Lanczos is used instead." (`[scaling] fallback_notice_shown` remembers it; in a check's window the text is recorded and no box opens.)
- **Sharpness**, 0 to 100, mapped to each filter's own parameter; the default is the author's default: Bilinear + CAS 0 to 1 (default 50); FSR 1 RCAS 2.0 to 0.0 stops, 100 the sharpest (default 90, the author's 0.2 stops); NVIDIA Image Scaling 0 to 1 (default 50); SGSR edge sharpness 1.0 to 2.0 (default 100).
- **Colour**: the filters work on the picture as captured (8-bit BGRA, sRGB encoded), as the bilinear path does today. No resampling in linear light.
- **Frame generation**: scaling happens at presentation, on the real and on the in-between frame alike, so the passes run twice per source frame while generating. The frame generator still sees the whole captured picture.
- **A filter that cannot be built** (a shader does not compile, a texture cannot be made): a message box says once per run which filter failed and that Bilinear is used; the log has the error; the setting is kept.

## Settings (`yavcu.ini`)
- `[video] scaling`: `bilinear` (default), `nearest`, `integer`, `sharp_bilinear`, `lanczos`, `bilinear_cas`, `fsr1`, `nis`, `sgsr`, `anime4k`, `xbr`. An unknown value reads as `bilinear`.
- `[video] scale_mode`: `fit` (default) or `custom`; `[video] scale_percent`: 25 to 800, default 100 (kept while the mode is `fit`).
- `[scaling] sharpness_bilinear_cas`, `sharpness_fsr1`, `sharpness_nis`, `sharpness_sgsr`: 0 to 100, defaults above. `[scaling] fallback_notice_shown`: true or false.

## Code
- `src/core/scaling.h/.cpp` (no Windows headers, unit tested): the filter list with its names, ini values and properties (can shrink, has sharpness, fixed factor); the sharpness mapping; and one planning function. From the source size, the picture area, Keep Aspect Ratio, the scale mode and percentage and the chosen filter it gives the filter really used, the target rectangle, the visible part of it with the matching part of the source, and the list of passes with their output sizes.
- `src/output/scaling_chain.h/.cpp`: runs a plan on the presenter's device. It builds a filter's shaders the first time the filter is used (compiled at run time, as the existing shader is), keeps the textures between passes and makes them again when sizes change, and measures the graphics-card time of the passes with timestamp queries.
- `src/output/d3d11_presenter.cpp`: `present()` hands the frame (or the in-between frame), the crop and the plan to the chain instead of its single draw. With Bilinear the existing shader and draw are used unchanged.
- `src/ui`: the submenu, the two dialogs (after the pattern of the Sync Offset and Crop dialogs), the Filter figure, the texts through `src/core/status_text`.
- Third-party shader code, each in its own folder under `third_party/` with the licence text and a note of the repository and commit it was taken from:
  - FSR 1 (`ffx_a.h`, `ffx_fsr1.h`) and CAS (`ffx_cas.h`): AMD, MIT.
  - NVIDIA Image Scaling (`NIS_Scaler.h`, `NIS_Config.h`): NVIDIA, MIT.
  - SGSR 1: Qualcomm, BSD 3-clause.
  - Anime4K (`Anime4K_Upscale_CNN_x2_M`): bloc97 and contributors, MIT; published as GLSL, ported by hand to HLSL with the weights copied unchanged.
  - xBR level 2: Hyllian, MIT; published for libretro, ported by hand to HLSL.
  - All are compatible with this project's GPL-2.0-or-later. No code is taken from Magpie or other GPL-3.0 projects. The plan checks the licence text of every file when it is fetched; a file whose licence is not as stated here is not used and the owner is told.

## Not in this piece
LS1; "resize before scaling"; other sizes and modes of Anime4K and other levels of xBR; settings per filter other than Sharpness; resampling in linear light; HDR; a loader for RetroArch or mpv shader presets.

## Checks
- Unit: the planning function (fit and custom targets, cut-off edges and the visible part, whole multiples for Integer and Sharp Bilinear, the fallback for every filter, pass sizes, the Lanczos kernel width), the sharpness mapping, the settings keys (round trip, defaults, bad values), the status texts.
- Self-test, a scaling section on the test pattern, for every filter, enlarging and shrinking:
  - the presented picture has the planned size and is not blank; the graphics-card time is printed and at most 8 ms per present;
  - Bilinear: the picture is identical to the one the old path gives;
  - Nearest and Integer: exact pixel values of the pattern at known places, and for Integer the black around it;
  - Lanczos: within a small tolerance of a reference computed on the processor;
  - Bilinear + CAS, FSR 1, NVIDIA Image Scaling, SGSR: Sharpness 0 and 100 give different pictures, and the edge contrast is higher at 100;
  - a filter that falls back gives the same picture as Lanczos chosen directly;
  - Custom at 50, 100 and 300 %: the target size, the black around it or the cut-off edges.
- UI check: the submenu's order, ticks and unique access keys; both dialogs' controls, names, tab order and ranges; Sharpness enabled only for the four filters; the settings are saved and restored; the fallback notice is recorded once; the Filter figure; no announcement is sent.
- Live check: prints the filter in use and its time; an optional argument chooses the filter. With frame generation and Anime4K: no frame dropped by the output and the delay lines of plan 6 still pass.
- The ports of Anime4K and xBR are checked by properties only (size, sharper edges than Bilinear, no wrong colours at the picture's borders, the same picture for the same input): the authors' own shaders cannot be run here to compare against.
