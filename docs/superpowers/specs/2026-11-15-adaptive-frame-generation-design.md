# Adaptive frame generation and the program's own frame generator: design

Date: 2026-11-15. Asked for by the owner as plan 8: "more frame generation (adaptive and target frame rates,
multipliers above 2)", mapped to Lossless Scaling's frame generation options (reference:
`<owner's notes>\Lossless_Scaling_3.2.2_Options_Reference.docx`). In the brainstorm the owner chose all three goals
(Lossless Scaling's options as a set, x3 and x4 for a faster monitor, smoother games that run slower than the
signal), the program's own shader-based frame generator as the engine, and this order: **plan 8 = the generator and
Adaptive mode with a target frame rate; plan 9 = Fixed x3 and x4**.

Why a new generator: today frame generation uses AMD's frame rate conversion (AMF FRC, `FRC_x2_PRESENT`), which can
only make the one frame halfway between two real frames (its modes, `components/FRC.h`: off, on, only interpolated,
x2 present). AMD's open-source FSR 3 frame generation also makes one frame between two. x3, x4 and Adaptive need a
frame at any point in time between two real frames. Facts of the owner's PC: Radeon RX 7900 XTX; monitors at 60 Hz
and 42 Hz; the capture card GC573, used at 1080p30 so far and able to deliver 60 fps.

## What the owner gets
- **Video > Frame Generation** gets a fourth choice after `Always &x2`: `A&daptive (to the target frame rate)`.
  Off, Auto and Always x2 stay as they are and keep using AMD's generator; Adaptive uses the program's own generator.
- After a separator in the same submenu: `&Target Frame Rate...`, a dialog after the pattern of Scale Factor...: two
  choices, "Monitor's refresh rate" (the default) and "Custom", and a number field "Frames per second" from 30 to 240,
  enabled only with Custom. Labels with mnemonics, accessible names that contain the visible labels, tab order in
  visual order, Enter accepts, Esc cancels, both themes, as the existing dialogs.
- Status bar messages: choosing Adaptive shows "Frame generation adaptive, target 60 fps" (the target chosen: a custom value above a slower
  monitor's rate is held to that rate by the output, and only the Gen figure shows the rate in use); the
  dialog shows "Target frame rate: monitor's refresh rate (60 fps)" or "Target frame rate: 72 fps".
- The first time Adaptive is turned on, a message box says once: "Adaptive frame generation adds delay: about one of
  the game's frames. It works best when the capture runs at the console's own rate, usually 60 fps (File > Capture
  Device)." (`[framegen] adaptive_notice_shown` remembers it; in a check's window the text is recorded and no box
  opens; the box waits while a menu or another box is open, as the other notices do.)
- The advanced status bar's Gen figure, while Adaptive runs, shows the game's real rate, the rate shown and the
  generator's time, for example "Gen 20 to 60 fps 1.2 ms". With the other modes it is unchanged ("Gen 1.9 ms",
  "Gen off", "Gen --").
- Every new entry has an access key unique in its menu (D and T are free in the Frame Generation submenu).

## Mapping to Lossless Scaling
| Lossless Scaling | Here, after this piece |
|---|---|
| Frame generation > Mode: Adaptive, Target frame rate | Video > Frame Generation > Adaptive, Target Frame Rate... |
| Frame generation > Mode: Fixed, multiplier x2 | Always x2 and Auto (AMD's generator), as today |
| Frame generation > Mode: Fixed, multiplier x3, x4 and above | plan 9 |
| Flow scale, Performance mode, Queue target | not in this piece (one fixed setting, chosen from measurements) |
| LSFG (proprietary) | the program's own generator, written for this program |

## The frame generator
- **What it does**: from two real frames A (time 0.0) and B (time 1.0) of the captured size it draws the picture at
  any time t between them.
- **Motion**: one motion field per pair of real frames, reused for every frame made between them. Hierarchical block
  matching on the brightness of the two frames: a pyramid of smaller copies, the search starts at the smallest and is
  refined at each larger size, one vector per 8 by 8 pixel block at full size, with the neighbours' vectors and the
  coarser level's vector as candidates. A smoothing pass removes stray vectors.
- **A frame at time t**: each output pixel takes a sample of A moved back by t of its motion and a sample of B moved
  forward by (1 - t) of it, and mixes them by t. Where the two samples disagree (something appears or disappears), the
  sample that agrees better with the motion found wins. On a scene cut (almost no block of B matches A) nothing is
  blended: the real frames are shown as they are, so no ghost image appears.
- **Place in the picture path**: on the captured picture before the scaling filters (as AMD's generator today), so a
  made frame is scaled like a real one; on the output thread's Direct3D 11 device, as compute shaders compiled with the
  same tools as the scaling filters (FXC, shader model 5), in its own source files (`src/output/`), with the processor-
  independent parts (the decisions below) in `src/core/` and unit tested.
- **No first-use stall**: its shaders are compiled when frame generation starts, never inside a present. A small
  compile-ahead helper does this; it is also used for the scaling filters (below).
- **Delay**: frames between A and B can only be made once B has arrived, as with AMD's generator today.
- **One fixed setting** (block size, pyramid depth, search range, thresholds), chosen from the measurements of the
  first task; no quality or performance setting for the user in this piece.

## Adaptive: repeats, the timeline and the target
- **Repeats**: each captured picture is compared with the previous one on the graphics card in 8 by 8 pixel blocks.
  A picture in which no block changed by more than a threshold is a repeat and is set aside; the others are the game's
  new frames, each with its capture time. The threshold is set from a measurement of the capture card's noise on the
  owner's console. Comparing by blocks means a small change (a cursor) still makes a new frame.
- **The game's timeline, shown late by D**: for each frame to show, the program takes the moment "now minus D" on the
  capture clock, finds the two new frames around that moment and draws the picture at the matching t between them
  (or the real frame when t falls on one). The times come from the capture, so motion stays right when the game's
  rate is uneven (for example 40 to 50 fps).
- **The delay D**: at least the longest recent gap between new frames plus the generator's time, so that the later
  frame of the pair has always arrived. D grows at once when gaps grow and shrinks slowly (over a few seconds) when
  they get shorter. The audio delay follows D as it follows the delay of x2 today. About one game frame: about 50 ms
  for a 20 fps game, about 33 ms for 30 fps.
  *Note, 2026-11-16 (the owner's decision, chosen from three options: "Lower delay"):* the longest gap made D follow a
  scene's rare long gaps (in the first live run of a platform game with the character mostly standing, about 90 ms, so D
  was 95 ms and Adaptive added about 86 ms over Off). D is now taken from a typical gap: the wait within which 9 in 10 of
  the new frames of the last 2 seconds arrived (the smallest wait at or above 90 % of them by count; a wait is a new
  frame's gap since the previous one plus its lateness) plus the generator's time, at most 150 ms, with a wait above the
  cap left out as a stall. D still grows at once when that percentile rises and shrinks slowly. A wait longer than D is
  not covered: the newest real picture is held until the late frame arrives (a short stutter, mostly in idle or slow
  scenes), the shown moment never goes back, and the timeline then goes on from where the moment is. The text above is
  kept as it was written, except two sentences that no longer hold: "A hitch ... D grows" (the next bullet) and the Checks
  line "a hitch holds the last picture and D grows". A hitch now holds the last picture and the moment never goes back, and
  D stays within the regular wait's range; one hitch does not raise it to cover itself.
  *What the lower delay costs, recorded 2026-11-16 (Task 10's review and the final review):* (a) the sound runs ahead of the
  picture during a hold, by the hold's length, because the audio delay follows D and not the held picture; (b) D ratchets near
  the 90 % edge: it grows at once and shrinks by at most 10 ms a second, so a game with about one long wait in ten keeps D
  high, and each rise freezes the picture for the size of the rise; (c) after a hold the picture jumps forward by the held
  length, a visible jump and not only a stall; (d) none of it was measured live (no pacing trace with Adaptive). In the first
  live run under this rule (a game of about 19 new frames a second) Adaptive added about 70 ms over Off (116.86 against 46.74
  ms), with 158 frame times that held the picture since Adaptive started. The final runs of the pass (2026-11-16, the build of
  186f265) passed on both screens: 114.21 ms on the 60 Hz primary (real 21.0 fps, shown 60.0) and 128.85 ms on the 42 Hz screen
  composed at 60 Hz (real 15.0 fps, shown 41.7, the panel's rate), with new pairs costing about 4.3 to 4.8 ms of the 8 ms.
  Separately, the sound with Adaptive probably leads the picture
  by about 40 to 60 ms, because libobs's audio monitor applies the program's sync offset only beyond a 75 ms band (HANDOFF,
  Known limits); not measured.
  *Final fix pass, 2026-11-16:* the timeline restarts when the capture source's clock breaks (a source opened again at the
  same size starts its times from 0 again): a capture time more than 1 ms before the newest, or an arrival minus capture
  time more than 2 s from the offset in use. The catch-up's display rule (x2) judges its legs against 2.5 periods of the
  desktop's composition, the clock of DXGI's frame statistics. The generator's motion search starts from the previous pair's
  vector for the block (temporal prediction), so a periodic scroll that speeds up no longer settles on an alias.
- **A hitch** (a new frame later than D allows): the last picture is shown again and D grows. Nothing is drawn beyond
  the newest real frame.
- **The target**: frames are made for every 1/target of a second and each is shown at the next monitor refresh
  (frame generation always presents with VSync, as today). The default target, the monitor's rate, is always even; a
  target that does not divide the monitor's rate shows unevenly, as in Lossless Scaling; a target above the monitor's
  rate is held to the monitor's rate (the Gen figure shows the rate really shown).
- **Below 10 new frames per second, or a still picture**: only real frames are shown, no frame is made.

## Settings (`yavcu.ini`)
- `[framegen] mode`: `off`, `auto`, `always`, `adaptive`. An unknown value reads as the default, with the existing log
  warning (its text names the four values).
- `[framegen] target_fps`: 0 (the monitor's refresh rate, the default) or 30 to 240; another value reads as 0 with a
  log warning.
- `[framegen] adaptive_notice_shown`: true or false.
- The settings file's header comment names the new keys.

## Carried into this piece
- **x2's catch-up under graphics-card load** (found 2026-11-15, plan 7's live runs and lag comparison, on `master`
  before plan 7 too): plan 6's rule leaves an in-between frame out about once a second with no lasting gain while
  other work loads the graphics card, and its self-check says "held". The self-check judges over a longer stretch and
  the rule backs off when its leave-outs repeat every second; the delay under load was measured again on 2026-11-16 (54.83 ms
  with two self-tests beside the live run; plan 6's quiet-card figure of about 46 ms did not come back).
- **Compile ahead for the scaling filters**: a chosen scaling filter's shaders are compiled when it is chosen (and
  again after the output is rebuilt), through the same helper, not inside a present. This ends the first-use stall
  measured in plan 7 (about 14 frames, about 470 ms, for NVIDIA Image Scaling; about 100 ms for Anime4K).

## Not in this piece
Fixed x3 and x4 (plan 9); quality, flow scale or performance settings; a choice of generator for x2 (AMD stays);
HDR; "resize before scaling"; the remaining small items of plan 7's reviews.

## Checks
- **Unit** (written first and shown failing): repeat detection on block-difference figures; the timeline (which pair
  and which t for each shown frame, from capture times and D); D growing at once and shrinking slowly; frame times for
  a target, held to the monitor's rate; the below-10 rule; the settings keys (round trip, defaults, bad values); the
  status texts and the Gen figure.
- **Self-test, the generator on test pictures, built and passed before it is wired into the output** (like plan 1's
  probe of AMD's generator):
  - a bar moving at a known speed is at the right place at t = 1/3, 1/2 and 3/4, within 1 pixel;
  - a panning patterned background moves as a whole;
  - a still box stays where it is;
  - a scene cut gives no blended frame;
  - the generator's time at 1080p is printed and judged against limits the plan sets from the first measurement;
  - the same moving bar through AMD's generator at t = 1/2: both position errors printed side by side.
- **Self-test, Adaptive on test pictures**: a source at 60 fps carrying a 20 fps "game" (each picture three times):
  the real rate reads 20, one frame is shown per refresh, and the bar moves an even third of the game's step each
  time, within 1 pixel; the same at 30 in 60 (half steps) and with uneven repeats (2, 3, 2, 3: positions follow the
  capture times); a hitch holds the last picture and D grows; D, the generator's time and the shown rate are printed.
- **UI check**: the Adaptive entry (D) and Target Frame Rate... (T) with unique access keys; the dialog (the number
  field disabled until Custom, accessible names containing the labels, tab order, range); the messages; the notice
  recorded once; settings saved and restored; no announcement; nothing saved from a check's window.
- **Live check**: `-FrameGen adaptive` and `-Target <fps>`. With the console: one frame shown per refresh, no frame
  dropped by the output, the added delay at most D plus one monitor refresh (exact limits in the plan). The x2 lines
  of plan 6 still pass.
- **Owner steps**: a game known to run at 20 or 30 fps (for example on the MiSTer's N64 or PlayStation core), the
  capture at 60 fps, Adaptive chosen; report the Gen figure read by NVDA+End. Whether the motion looks smooth needs
  sight.
