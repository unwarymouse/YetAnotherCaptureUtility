# Fixed x3 and x4 frame generation: design

Date: 2026-11-16. Plan 9, the second half of the owner's "more frame generation" request (plan 8 built the program's own
frame generator and Adaptive). The owner has no screen faster than 60 Hz and plans none (their screens: 60 Hz primary, a
42 Hz panel composed at 60 Hz); they chose to build x3 and x4 anyway, for parity with Lossless Scaling's fixed
multipliers, and chose that frames the screen cannot show are not made ("make only what shows").

## What the owner gets
- **Video > Frame Generation** gets two entries after `Always &x2`: `Always x&3` and `Always x&4` (access keys 3 and 4,
  unique in the submenu: O, A, X, 3, 4, D, T). Off, Auto, Always x2 (AMD's generator), Adaptive and Target Frame Rate... are
  unchanged. x3 and x4 use the program's own generator (plan 8).
- Status bar messages: "Frame generation always x3", "Frame generation always x4".
- The advanced status bar's Gen figure while x3 or x4 runs: the game's real rate, the multiplier, the shown rate and the
  generator's time, for example "Gen 20 x3 to 60 fps 2.1 ms"; when held to the screen's rate, "Gen 30 x3, held to 60 fps
  2.1 ms". With the other modes it is unchanged.
- The first time x3 or x4 is chosen, Adaptive's one-time notice is shown if it has not been shown yet (same text and the
  same `[framegen] adaptive_notice_shown` flag: the caveat is the same: about one game frame of delay; works best at the
  console's own rate).
- Target Frame Rate... has no effect while x3 or x4 runs; choosing it then still opens the dialog and saves the value, and
  the status bar says "The target frame rate is used with Adaptive; x3 and x4 follow the game's rate."
- `yavcu.ini`: `[framegen] mode` accepts `x3` and `x4` (the header comment names them; an unknown value reads as the
  default with the existing warning, which names the six values).
- The live check accepts `-FrameGen x3` and `-FrameGen x4`.

## How it works
- x3 and x4 run on Adaptive's machinery unchanged: repeat detection, the timeline shown late by D (D from the 90th
  percentile of the waits, the owner's decision of 2026-11-16), holds, the below-10-new-frames rule, the audio delay that
  follows D, the two monitor rates (the panel's for the owner and the cap, the composition period for the grid).
- The only difference from Adaptive is the target: while x3 or x4 runs, the target frame rate is N times the game's real
  rate (the rate Adaptive already measures from the new frames of the last second), held to the panel's refresh rate. When
  the game's rate changes the target follows within about a second; motion stays right meanwhile because frame times come
  from the capture.
- Nothing above the screen's rate is made. On the owner's screens, x3 of a game above 20 fps and x4 of a game above 15 fps
  are held to the screen's rate and look the same as Adaptive at its default target.

## Not in this piece
Multipliers above 4; a choice of generator for x2 (AMD stays); making frames the screen cannot show; a setting for the
multiplier other than the two menu entries.

## Checks
- **Unit** (written first): the target for x3 and x4 (N times the real rate, held to the panel's rate, below-10 unchanged),
  the settings keys (round trip, defaults, bad values), the status texts and the Gen figure (unheld and held).
- **Self-test**, on the test pattern (Adaptive's scenarios): a 20 fps game in a 60 fps capture at x3 shows 60 frames a
  second unheld; at x4 it is held to 60; a 15 fps game at x4 shows 60 unheld; one frame per refresh, the bar's steps against
  the moments shown within 1 pixel, as Adaptive's scenarios judge.
- **UI check**: the two entries, their access keys and order, the messages, the saved and restored setting, the notice
  shown once across Adaptive, x3 and x4, the Target Frame Rate... message while x3 or x4 runs, no announcement.
- **Live check**: `-FrameGen x3` on the owner's console: the same judged lines as Adaptive (one frame per composition
  refresh, no frame dropped by the output, the delay limit), and the Gen figure's multiplier and hold printed.
- **HANDOFF** records the known limit: on the owner's screens x3 and x4 of games above 20 or 15 fps look the same as
  Adaptive.
