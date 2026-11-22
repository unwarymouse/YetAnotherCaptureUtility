# Generator quality settings (Flow Scale, Performance Mode): design

Date: 2026-11-22. Plan 20, the first of option C (the rest of Lossless Scaling's options; the owner chose on 2026-11-22 to do the
generator settings and the preferred GPU, and to skip HDR, which the owner's e-ink displays cannot show). Lossless Scaling's names
(Flow Scale, Performance Mode), so its advice carries over (`<owner's notes>\Lossless_Scaling_3.2.2_Options_Reference.docx`).

Background: the program's own generator (`FrameGenerator`, plans 8 and 9; Adaptive, x3, x4) costs about 2 to 3 ms per made frame at
1080p on the owner's RX 7900 XTX, so the settings matter most on a weaker card (the integrated graphics, once the preferred GPU is
built) and at higher resolutions. AMD's x2 (Auto, Always x2) has its own engine and does not use them.

## What the owner gets
- **Video > Frame Generation**, after `&Target Frame Rate...` and a separator:
  - `Flow &Scale` (object name `flowScale`), entries `1&00 %` (`flowScale100`, the default and today's behaviour), `&50 %`
    (`flowScale50`), `&25 %` (`flowScale25`), exclusive ticks. Status tip of the submenu: `The resolution the program's own frame
    generator measures motion at. Lower is faster and misses small moving details. Used by Adaptive, x3 and x4.`
  - `&Performance Mode` (`performanceMode`), a tick entry. Status tip: `Fewer refinement passes in the program's own frame generator:
    faster, slightly rougher. Used by Adaptive, x3 and x4.`
- They take effect at once. With Off, Auto, Always x2 or Driver they are kept and unused (the status tips say where they apply).
- Messages: `Flow scale 100 %`, `Flow scale 50 %`, `Flow scale 25 %`, `Performance mode on`, `Performance mode off`.
- Settings: `[framegen] flow_scale=100|50|25` (warning `framegen.flow_scale=<value>: expected 100, 50 or 25; the default is used`) and
  `[framegen] performance=true|false`; the preview's own `[preview] flow_scale` and `[preview] performance`, copied by the first open
  and by Copy Settings from Main Window, as its frame generation mode is.
- The preview window's Frame Generation menu has the same entries for its own settings (the menu builder is shared).

## How it works
- `core/framegen` (or a new `core/generator_quality.{h,cpp}`, pure, unit-tested): `struct GeneratorQuality { int flow_scale = 100; bool
  performance = false; }`, the parse of `flow_scale` (exactly 100, 50, 25), the menu names, the messages.
- `FrameGenerator::setQuality(const GeneratorQuality &)`, output thread: applied at the next pair (a change forgets the cached pair, as
  `forgetPair()` does). Flow scale picks the level the motion search stops at: 100 % refines down to level 0 (today), 50 % stops at
  level 1, 25 % at level 2; the stopping level's smoothed field is then expanded to the frame's block grid by the existing level
  doubling step, without a search at the skipped levels; the in-between frame is still made at full size from that field. Performance
  mode runs one smoothing pass at the smaller levels instead of `kSmallLevelPasses` (2), and skips the half-pixel refinement. Both are
  runtime values (the pass count becomes a member; the shaders do not change unless the half-pixel skip needs a constant, which then
  goes into the existing constant buffer).
- `IPresenter::setGeneratorQuality(const GeneratorQuality &)` (default does nothing), `D3D11Presenter` forwards to its generator;
  `OutputStage::setGeneratorQuality(const GeneratorQuality &)` (any thread; the output thread applies it, as `setGeneration`).
- The windows: the menu entries (shared builder `AddFrameGenMenu`, ticks from the window's settings), `applyFlowScale`,
  `applyPerformanceMode` (setting, stage, message, save) in both windows; the stage gets the setting at start.

## Checks
- **Unit tests:** the quality values, parse, names, messages; the settings' round trip (main and preview) and the bad-value warning.
- **Self-test:** the generator bench runs its moving-bar and panning-background cases at 100 %, 50 % and 25 % flow scale, each with and
  without performance mode; it prints the generator's time per made frame for each, and judges that the moving bar is placed within
  2 pixels at 50 % and within 4 pixels at 25 % (100 % keeps today's limits), and that each lower setting's time is below 100 % without
  performance mode (printed with the figures; a setting slower than full quality fails).
- **ui check:** the entries (place after Target Frame Rate..., object names, access keys unique in the submenu, ticks, status tips),
  the messages, the settings, the preview's own entries, Copy Settings from Main Window copying them.
- **Live check:** `--flow-scale 100|50|25` and `--performance` (after `--fullscreen`, before `--limit`; `run-check.ps1 -FlowScale`,
  `-Performance`); the report prints them beside the generator's time. The controller compares Adaptive's generator time and look at
  each setting on the console.
- **Owner step 60:** Adaptive (or x3) on the console; Flow Scale 50 % and 25 %, Performance Mode on and off: does the picture still look
  right in motion (small moving things, text)?

## Not in this plan
- A finer flow scale (75 %): the pyramid halves, so only 100, 50 and 25 % fit without a resample.
- Settings for AMD's x2 engine.
