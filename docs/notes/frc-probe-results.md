# AMF FRC probe results

Date: 2026-11-14. GPU and driver: AMD Radeon RX 7900 XTX (the `adapter:` line of the own-device
cases), driver 32.0.31019.2002 (`Win32_VideoController`). The machine also has an integrated AMD
Radeon(TM) Graphics (driver 32.0.21043.12001). Which adapter AMF picked for its own devices in the
"AMF device" cases is not determined: the probe prints the adapter only for the own-device cases.
AMF runtime and header versions: `AMF runtime 1.5.2.0, headers 1.5.3.0`. `AMFInit` with the header
version succeeded (the retry line was not printed).

Probe: `tools/frc_probe`. 12 BGRA 1920x1080 inputs showing a 64 px white bar on dark grey that moves
by a fixed step per input; bar centre of input i = 231.5 + step x i; input pts = i x 333333 (30 fps,
100 ns units). Every case runs at steps 48, 64, 80 and 96 px. `FRC_x2_PRESENT`, profile high, native
MV search, fallback, indicator and future frame off. The probe reads the middle row of every output:
the centre of the bright pixels (green above 200), the bright count and the mid count (green 80 to
200). The run was made with about 17 % background CPU load from other programs and no other GPU-heavy
work; the timing figures carry that.

Terms used below:
- **In-between slot**: the output position where the in-between frame of two inputs a and b is
  expected (defined per pattern in the next section). The probe classifies each slot as
  **moved** (bright count 48 to 80, mid count at most 8, bright centre more than 3 px inside the two
  input centres), **blend** (mid count above 32), **repeat** (a whole bar at input a or input b) or
  **other**.
- The gate uses the 48 px runs only: a case passes when its 48 px run has at least 8 (`kFrames - 4`)
  moved slots, with either pattern.

## Verdict
| Case | Result |
|---|---|
| DX11 engine | PASS |
| DX12 engine | PASS |
| DX11 engine with the app's own device and textures | PASS |

At 48 px every case and both patterns produced only moved slots (query only 9 of 9, submit twice 11
of 11). The exit code of the run was 0 (printed by PowerShell after the probe; see the end of this file).

## Configuration
All seven properties were set and read back after `Init` in every run. The table is the same in
every run except for the engine value (3 = `FRC_ENGINE_DX11`, 1 = `FRC_ENGINE_DX12`):

| Property | Requested | Set result | Read-back result | Read-back value |
|---|---|---|---|---|
| `FRCEngineType` | 3 (DX11 cases) / 1 (DX12 case) | AMF_OK | AMF_OK | 3 / 1 |
| `FRCMode` | 3 (`FRC_x2_PRESENT`) | AMF_OK | AMF_OK | 3 |
| `FRCEnableFallback` | false | AMF_OK | AMF_OK | false |
| `FRCIndicator` | false | AMF_OK | AMF_OK | false |
| `FRCProfile` | 1 (`FRC_PROFILE_HIGH`) | AMF_OK | AMF_OK | 1 |
| `FRCMVSEARCHMODE` | 0 (`FRC_MV_SEARCH_NATIVE`) | AMF_OK | AMF_OK | 0 |
| `FRCUseFutureFrame` | false | AMF_OK | AMF_OK | false |

The runs without a full table print `properties applied (set OK, read back equal): 7 of 7`. Every
property was applied, so the results below were obtained with exactly this configuration. A read-back
shows what the component stores; whether the engine acts on every stored value is not determined
beyond what the outputs show.

## How FRC_x2_PRESENT returns frames
Rows quoted are from the 48 px runs. The rows of DX11 AMF device, DX12 AMF device and DX11 own device
are identical in result names, pts, centres and counts.

Results: `SubmitInput` returned `AMF_OK` on every call, including the second submission of the same
input. `QueryOutput` returned only `AMF_OK` and `AMF_REPEAT`; each burst ends with `AMF_REPEAT`
without a surface, and `AMF_REPEAT` also comes with a surface.

**Input 0** (both patterns): `AMF_OK` with input 0 (pts 0), then `AMF_REPEAT` without a surface.
"Submit twice" then submits input 0 again: `AMF_REPEAT` with input 0 (pts 0), `AMF_OK` with input 0
(pts 0), `AMF_REPEAT` without a surface.

**Query only** (one `SubmitInput` per input, then `QueryOutput` until no surface; AMD's sample
`SimpleFRC.cpp` calls FRC this way). Each submission n from input 1 on returns two surfaces:
1. `AMF_REPEAT` with a surface, pts n x 333333 - 166667: for n >= 3 the in-between frame of inputs
   n-2 and n-1 (a moved bar exactly midway, for example 303.5 for n = 3); for n = 1 and n = 2 input 0
   (231.5); the assumed reason, FRC filling its history, is not shown by the output.
2. `AMF_OK` with a surface, pts n x 333333: input n-1 (for example 327.5 = input 2 for n = 3).

So submission n delivers content up to input n-1: one input (one source frame, 33.3 ms at 30 fps)
later than it could be shown, and the output pts are one input duration ahead of the content's own
time (the frame labelled n x 333333 shows input n-1, whose pts is (n-1) x 333333). In-between slot:
the first surface of submission n, n >= 3, pair (n-2, n-1); 9 slots per run.

**Submit twice** (every input is submitted twice unconditionally; AMD's document
`AMF_FRC_API.md` says for `FRC_x2_PRESENT` that `AMF_REPEAT` is returned with each source frame and
that the caller needs to call the component with the same source frame again). For each input n from
1 on:
1. First submission: `AMF_REPEAT` with input n-1 (pts n x 333333 - 166667), `AMF_OK` with input n-1
   (pts n x 333333), `AMF_REPEAT` without a surface.
2. Second submission: `AMF_REPEAT` with the in-between frame of inputs n-1 and n (pts n x 333333; for
   example 255.5 for n = 1), `AMF_OK` with input n (pts n x 333333), `AMF_REPEAT` without a surface.

So the second submission of input n delivers the in-between of n-1 and n and input n itself: no
source frame of delay. The price: FRC is called twice per input, four surfaces come back per input,
and the two surfaces of the first submission (input n-1 again) are discarded. The pattern also
changes what FRC returns once it stops moving the bar cleanly: at 80 and 96 px the two patterns
give different in-between frames for most failing pairs (see "Motion limit"). Both useful surfaces
carry the input's own pts n x 333333, so the in-between frame's display time has to be set by the
caller (it is not halfway in the pts). In-between slot: the first surface of the second submission,
n >= 1, pair (n-1, n); 11 slots per run.

The earlier description given in the fix instructions (query only: interpolation of n-2 and n-1,
then n-1; submit twice: interpolation of n-1 and n, then n, with the first submission's two surfaces
discarded) is confirmed by these rows.

### Exact pts
For input i (i >= 1), the pts of the outputs, in order:

| Pattern | Output | pts |
|---|---|---|
| query only | 1st surface | i x 333333 - 166667 |
| query only | 2nd surface | i x 333333 |
| submit twice | 1st submission, 1st surface | i x 333333 - 166667 |
| submit twice | 1st submission, 2nd surface | i x 333333 |
| submit twice | 2nd submission, both surfaces | i x 333333 |

Input 0: every surface has pts 0. Checks against the 48 px rows:
- i = 1: 333333 - 166667 = 166666 (row `1 0 0 ... 166666`); 1 x 333333 = 333333 (rows `1 0 1` and
  submit twice `1 1 0`, `1 1 1`).
- i = 2: 666666 - 166667 = 499999 (row `2 0 0 ... 499999`); 666666 (rows `2 0 1`, `2 1 0`, `2 1 1`).
- i = 11: 3666663 - 166667 = 3499996 (row `11 0 0 ... 3499996`); 3666663 (rows `11 0 1`, `11 1 0`,
  `11 1 1`).

### Interpolation or blend
At 48 px every in-between slot of every case shows 64 bright and 0 mid pixels, centred exactly
midway between the two inputs (for example 303.5 between 279.5 and 327.5). A 50/50 blend of two
48 px-apart bars would show 16 bright and about 96 mid pixels. The in-between frames at 48 px are
moved bars, not blends. At larger steps some are blends; see "Motion limit".

### Original: input texture or a copy
In the own-device cases the first output read (input 0, `AMF_OK`) is described by the `output
texture` line: bind 0xa8, misc 0x2, whereas the probe's input textures were created with bind 0x28
and misc 0. That output is therefore a different texture from the input. For the other outputs it is
not determined.

## Motion limit
In-between slots per run as moved/blend/repeat/other (identical for DX11 AMF device, DX12 AMF
device and DX11 own device):

| Case, pattern | 48 px | 64 px | 80 px | 96 px |
|---|---|---|---|---|
| DX11 engine, AMF device, query only | 9/0/0/0 | 8/0/1/0 | 7/2/0/0 | 5/2/1/1 |
| DX11 engine, AMF device, submit twice | 11/0/0/0 | 10/0/1/0 | 9/2/0/0 | 7/3/1/0 |
| DX12 engine, AMF device, query only | 9/0/0/0 | 8/0/1/0 | 7/2/0/0 | 5/2/1/1 |
| DX12 engine, AMF device, submit twice | 11/0/0/0 | 10/0/1/0 | 9/2/0/0 | 7/3/1/0 |
| DX11 engine, own device, query only | 9/0/0/0 | 8/0/1/0 | 7/2/0/0 | 5/2/1/1 |
| DX11 engine, own device, submit twice | 11/0/0/0 | 10/0/1/0 | 9/2/0/0 | 7/3/1/0 |

With fallback requested off and read back as off, FRC still blends or repeats some frame pairs once
the motion per frame grows. The details below are from the own-device rows (the AMF-device runs at
64, 80 and 96 px print only their counts, which are equal). In this test it started at 64 px per
frame (one repeat: the slot of
inputs 6 and 7 shows input 7, 679.5); at 80 px two slots are blends (24 bright, 48 to 72 mid; pairs
2-3 and 5-6). At 80 px the slot of inputs 1 and 2 has 64 bright and 8 mid pixels in both patterns,
exactly on the "mid at most 8" limit of the moved class, so the 80 px counts depend on that limit.
At 96 px:
- query only: 2 blends (pair 1-2: 16 bright, 75 mid; pair 7-8: 16 bright, 72 mid), 1 repeat
  (pair 4-5 shows input 5, 711.5) and 1 "other" (pair 9-10: 56 bright, 22 mid, centre 1147.5);
- submit twice: 3 blends (pair 1-2: 16 bright, 74 mid; pair 7-8: 16 bright, 40 mid; pair 9-10:
  16 bright, 74 mid) and 1 repeat (pair 4-5 shows input 5, 711.5).

The same pairs fail in both patterns (query only shows them one input later). At 48 px nothing
failed. Below 48 px was not measured.

The two patterns do not return the same in-between frame for the same failing pair. Of the seven
failing pairs (one at 64 px, two at 80 px, four at 96 px), five differ in their counts between the
patterns: 80 px pair 2-3 (24 bright, 64 mid in query only against 24 bright, 48 mid in submit twice),
80 px pair 5-6 (24/72 against 24/56), 96 px pair 1-2 (16/75 against 16/74), 96 px pair 7-8 (16/72
against 16/40) and 96 px pair 9-10 ("other", 56/22, against a blend, 16/74). The two repeats (64 px
pair 6-7 and 96 px pair 4-5) are equal in both patterns. At 48 px the two patterns give identical
in-between frames (every shared pair 64 bright, 0 mid, at the same centre). Which pattern gives
better frames on real video is not determined.

"Blend" is the probe's class for a mid count above 32; it does not mean these frames are plain
50/50 blends. At 80 and 96 px the bars of two inputs do not overlap, so a plain 50/50 blend would
show 0 bright and about 128 mid pixels; the blend slots show 16 to 24 bright plus 40 to 75 mid. What
these frames are exactly is not determined.

This was measured on a synthetic bar (a flat white bar on a flat background; the assumption, not
shown by the output, is that this gives the motion search little texture). The limit on real video
is not determined.

## Cost
Milliseconds per input over inputs 1 to 11 of the 48 px runs (min / median / max):

| Case, pattern | Calls only | Calls + GPU wait | Calls (+ GPU wait) + readback |
|---|---|---|---|
| DX11 engine, AMF device, query only | 0.83 / 0.97 / 1.95 | not measured | 4.13 / 4.82 / 9.95 |
| DX11 engine, AMF device, submit twice | 1.23 / 1.64 / 4.85 | not measured | 7.87 / 8.69 / 15.03 |
| DX12 engine, AMF device, query only | 0.89 / 1.07 / 15.78 | not measured | 24.58 / 29.39 / 44.72 |
| DX12 engine, AMF device, submit twice | 0.86 / 1.21 / 15.88 | not measured | 9.28 / 47.34 / 74.54 |
| DX11 engine, own device, query only | 0.83 / 1.24 / 2.48 | 1.09 / 1.82 / 8.41 | 3.67 / 4.64 / 15.42 |
| DX11 engine, own device, submit twice | 1.29 / 1.59 / 3.42 | 1.67 / 2.82 / 16.01 | 6.60 / 8.06 / 23.07 |

What each figure includes:
- **Calls only**: elapsed time inside the `SubmitInput` and `QueryOutput` calls of one input (two
  submissions for submit twice). It may exclude GPU work that the calls only queue.
- **Calls + GPU wait** (own device only): the same, plus a `D3D11_QUERY_EVENT` ended on the device's
  immediate context after the last `QueryOutput` of the input, `Flush`, and a spin on `GetData` until
  it reports done; measured before any readback. This is the figure that bounds the real cost of FRC
  per input, as far as FRC's work goes through that immediate context; whether AMF queues work
  elsewhere is not determined.
- **Readback** column: adds the probe's own copy of every output to the CPU (staging copy and map,
  or AMF `Convert` to host memory). It is a cost of the probe, not of FRC. In the AMF-device cases it
  is the only figure that includes waiting for the GPU, so the FRC GPU cost in those cases is not
  determined separately.

Within this run, submit twice cost more than query only with GPU wait (median 2.82 against 1.82 ms
in the own-device case). Why the DX12 readback figures are much higher and spread wider is not
determined. One run of 11 inputs per case: the maxima are single samples.

## Output texture (own-device case)
`output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3`
(printed once per own-device run, the same in all eight).
- Size 1920x1080, DXGI format 87 (`DXGI_FORMAT_B8G8R8A8_UNORM`), array size 1.
- Bind 0xa8 = `D3D11_BIND_SHADER_RESOURCE` (0x8) | `D3D11_BIND_RENDER_TARGET` (0x20) |
  `D3D11_BIND_UNORDERED_ACCESS` (0x80).
- Misc 0x2 = `D3D11_RESOURCE_MISC_SHARED`.
- Memory type 3 = `AMF_MEMORY_DX11`.
- This line describes only the first output read in each run (input 0); the other outputs' textures
  are not determined.

## Raw output
Complete output of `build\frc_probe\RelWithDebInfo\frc_probe.exe` (saved as
`build\frc_probe\output.txt`):

```text
AMF runtime 1.5.2.0, headers 1.5.3.0
Inputs: 12 BGRA 1920x1080 frames, 64 px bar, bar centre of input i = 231.5 + step x i, input pts = i x 333333; steps 48, 64, 80, 96 px; gate: the 48 px run has at least 8 moved-bar interpolations

== DX11 engine, AMF device ==
  device init: AMF_OK

-- DX11 engine, AMF device, query only, step 48 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      231.5     64    0 input i-2
   2    0    1 AMF_OK              AMF_OK              666666      279.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      303.5     64    0 slot(1,2): moved
   3    0    1 AMF_OK              AMF_OK              999999      327.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     351.5     64    0 slot(2,3): moved
   4    0    1 AMF_OK              AMF_OK              1333332     375.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     399.5     64    0 slot(3,4): moved
   5    0    1 AMF_OK              AMF_OK              1666665     423.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     447.5     64    0 slot(4,5): moved
   6    0    1 AMF_OK              AMF_OK              1999998     471.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     495.5     64    0 slot(5,6): moved
   7    0    1 AMF_OK              AMF_OK              2333331     519.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     543.5     64    0 slot(6,7): moved
   8    0    1 AMF_OK              AMF_OK              2666664     567.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     591.5     64    0 slot(7,8): moved
   9    0    1 AMF_OK              AMF_OK              2999997     615.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     639.5     64    0 slot(8,9): moved
  10    0    1 AMF_OK              AMF_OK              3333330     663.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     687.5     64    0 slot(9,10): moved
  11    0    1 AMF_OK              AMF_OK              3666663     711.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 23, in-between slots 9: moved 9, blend 0, repeat 0, other 0
  ms per input, inputs 1-11, calls only:      min 0.83, median 0.97, max 1.95
  ms per input, inputs 1-11, calls + readback: min 4.13, median 4.82, max 9.95

-- DX11 engine, AMF device, query only, step 64 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 23, in-between slots 9: moved 8, blend 0, repeat 1, other 0

-- DX11 engine, AMF device, query only, step 80 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 23, in-between slots 9: moved 7, blend 2, repeat 0, other 0

-- DX11 engine, AMF device, query only, step 96 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 23, in-between slots 9: moved 5, blend 2, repeat 1, other 1

== DX11 engine, AMF device ==
  device init: AMF_OK

-- DX11 engine, AMF device, submit twice, step 48 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5     64    0 input i
   0    1    1 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    1    0 AMF_OK              AMF_REPEAT          333333      255.5     64    0 slot(0,1): moved
   1    1    1 AMF_OK              AMF_OK              333333      279.5     64    0 input i
   1    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      279.5     64    0 input i-1
   2    0    1 AMF_OK              AMF_OK              666666      279.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    1    0 AMF_OK              AMF_REPEAT          666666      303.5     64    0 slot(1,2): moved
   2    1    1 AMF_OK              AMF_OK              666666      327.5     64    0 input i
   2    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      327.5     64    0 input i-1
   3    0    1 AMF_OK              AMF_OK              999999      327.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    1    0 AMF_OK              AMF_REPEAT          999999      351.5     64    0 slot(2,3): moved
   3    1    1 AMF_OK              AMF_OK              999999      375.5     64    0 input i
   3    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     375.5     64    0 input i-1
   4    0    1 AMF_OK              AMF_OK              1333332     375.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     399.5     64    0 slot(3,4): moved
   4    1    1 AMF_OK              AMF_OK              1333332     423.5     64    0 input i
   4    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     423.5     64    0 input i-1
   5    0    1 AMF_OK              AMF_OK              1666665     423.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     447.5     64    0 slot(4,5): moved
   5    1    1 AMF_OK              AMF_OK              1666665     471.5     64    0 input i
   5    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     471.5     64    0 input i-1
   6    0    1 AMF_OK              AMF_OK              1999998     471.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     495.5     64    0 slot(5,6): moved
   6    1    1 AMF_OK              AMF_OK              1999998     519.5     64    0 input i
   6    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     519.5     64    0 input i-1
   7    0    1 AMF_OK              AMF_OK              2333331     519.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     543.5     64    0 slot(6,7): moved
   7    1    1 AMF_OK              AMF_OK              2333331     567.5     64    0 input i
   7    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     567.5     64    0 input i-1
   8    0    1 AMF_OK              AMF_OK              2666664     567.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     591.5     64    0 slot(7,8): moved
   8    1    1 AMF_OK              AMF_OK              2666664     615.5     64    0 input i
   8    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     615.5     64    0 input i-1
   9    0    1 AMF_OK              AMF_OK              2999997     615.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    1    0 AMF_OK              AMF_REPEAT          2999997     639.5     64    0 slot(8,9): moved
   9    1    1 AMF_OK              AMF_OK              2999997     663.5     64    0 input i
   9    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     663.5     64    0 input i-1
  10    0    1 AMF_OK              AMF_OK              3333330     663.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    1    0 AMF_OK              AMF_REPEAT          3333330     687.5     64    0 slot(9,10): moved
  10    1    1 AMF_OK              AMF_OK              3333330     711.5     64    0 input i
  10    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     711.5     64    0 input i-1
  11    0    1 AMF_OK              AMF_OK              3666663     711.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    1    0 AMF_OK              AMF_REPEAT          3666663     735.5     64    0 slot(10,11): moved
  11    1    1 AMF_OK              AMF_OK              3666663     759.5     64    0 input i
  11    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 47, in-between slots 11: moved 11, blend 0, repeat 0, other 0
  ms per input, inputs 1-11, calls only:      min 1.23, median 1.64, max 4.85
  ms per input, inputs 1-11, calls + readback: min 7.87, median 8.69, max 15.03

-- DX11 engine, AMF device, submit twice, step 64 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 47, in-between slots 11: moved 10, blend 0, repeat 1, other 0

-- DX11 engine, AMF device, submit twice, step 80 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 47, in-between slots 11: moved 9, blend 2, repeat 0, other 0

-- DX11 engine, AMF device, submit twice, step 96 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 47, in-between slots 11: moved 7, blend 3, repeat 1, other 0

== DX12 engine, AMF device ==
  device init: AMF_OK

-- DX12 engine, AMF device, query only, step 48 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            1          AMF_OK              AMF_OK              1
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      231.5     64    0 input i-2
   2    0    1 AMF_OK              AMF_OK              666666      279.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      303.5     64    0 slot(1,2): moved
   3    0    1 AMF_OK              AMF_OK              999999      327.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     351.5     64    0 slot(2,3): moved
   4    0    1 AMF_OK              AMF_OK              1333332     375.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     399.5     64    0 slot(3,4): moved
   5    0    1 AMF_OK              AMF_OK              1666665     423.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     447.5     64    0 slot(4,5): moved
   6    0    1 AMF_OK              AMF_OK              1999998     471.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     495.5     64    0 slot(5,6): moved
   7    0    1 AMF_OK              AMF_OK              2333331     519.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     543.5     64    0 slot(6,7): moved
   8    0    1 AMF_OK              AMF_OK              2666664     567.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     591.5     64    0 slot(7,8): moved
   9    0    1 AMF_OK              AMF_OK              2999997     615.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     639.5     64    0 slot(8,9): moved
  10    0    1 AMF_OK              AMF_OK              3333330     663.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     687.5     64    0 slot(9,10): moved
  11    0    1 AMF_OK              AMF_OK              3666663     711.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 23, in-between slots 9: moved 9, blend 0, repeat 0, other 0
  ms per input, inputs 1-11, calls only:      min 0.89, median 1.07, max 15.78
  ms per input, inputs 1-11, calls + readback: min 24.58, median 29.39, max 44.72

-- DX12 engine, AMF device, query only, step 64 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 23, in-between slots 9: moved 8, blend 0, repeat 1, other 0

-- DX12 engine, AMF device, query only, step 80 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 23, in-between slots 9: moved 7, blend 2, repeat 0, other 0

-- DX12 engine, AMF device, query only, step 96 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 23, in-between slots 9: moved 5, blend 2, repeat 1, other 1

== DX12 engine, AMF device ==
  device init: AMF_OK

-- DX12 engine, AMF device, submit twice, step 48 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            1          AMF_OK              AMF_OK              1
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5     64    0 input i
   0    1    1 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    1    0 AMF_OK              AMF_REPEAT          333333      255.5     64    0 slot(0,1): moved
   1    1    1 AMF_OK              AMF_OK              333333      279.5     64    0 input i
   1    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      279.5     64    0 input i-1
   2    0    1 AMF_OK              AMF_OK              666666      279.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    1    0 AMF_OK              AMF_REPEAT          666666      303.5     64    0 slot(1,2): moved
   2    1    1 AMF_OK              AMF_OK              666666      327.5     64    0 input i
   2    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      327.5     64    0 input i-1
   3    0    1 AMF_OK              AMF_OK              999999      327.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    1    0 AMF_OK              AMF_REPEAT          999999      351.5     64    0 slot(2,3): moved
   3    1    1 AMF_OK              AMF_OK              999999      375.5     64    0 input i
   3    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     375.5     64    0 input i-1
   4    0    1 AMF_OK              AMF_OK              1333332     375.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     399.5     64    0 slot(3,4): moved
   4    1    1 AMF_OK              AMF_OK              1333332     423.5     64    0 input i
   4    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     423.5     64    0 input i-1
   5    0    1 AMF_OK              AMF_OK              1666665     423.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     447.5     64    0 slot(4,5): moved
   5    1    1 AMF_OK              AMF_OK              1666665     471.5     64    0 input i
   5    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     471.5     64    0 input i-1
   6    0    1 AMF_OK              AMF_OK              1999998     471.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     495.5     64    0 slot(5,6): moved
   6    1    1 AMF_OK              AMF_OK              1999998     519.5     64    0 input i
   6    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     519.5     64    0 input i-1
   7    0    1 AMF_OK              AMF_OK              2333331     519.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     543.5     64    0 slot(6,7): moved
   7    1    1 AMF_OK              AMF_OK              2333331     567.5     64    0 input i
   7    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     567.5     64    0 input i-1
   8    0    1 AMF_OK              AMF_OK              2666664     567.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     591.5     64    0 slot(7,8): moved
   8    1    1 AMF_OK              AMF_OK              2666664     615.5     64    0 input i
   8    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     615.5     64    0 input i-1
   9    0    1 AMF_OK              AMF_OK              2999997     615.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    1    0 AMF_OK              AMF_REPEAT          2999997     639.5     64    0 slot(8,9): moved
   9    1    1 AMF_OK              AMF_OK              2999997     663.5     64    0 input i
   9    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     663.5     64    0 input i-1
  10    0    1 AMF_OK              AMF_OK              3333330     663.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    1    0 AMF_OK              AMF_REPEAT          3333330     687.5     64    0 slot(9,10): moved
  10    1    1 AMF_OK              AMF_OK              3333330     711.5     64    0 input i
  10    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     711.5     64    0 input i-1
  11    0    1 AMF_OK              AMF_OK              3666663     711.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    1    0 AMF_OK              AMF_REPEAT          3666663     735.5     64    0 slot(10,11): moved
  11    1    1 AMF_OK              AMF_OK              3666663     759.5     64    0 input i
  11    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 47, in-between slots 11: moved 11, blend 0, repeat 0, other 0
  ms per input, inputs 1-11, calls only:      min 0.86, median 1.21, max 15.88
  ms per input, inputs 1-11, calls + readback: min 9.28, median 47.34, max 74.54

-- DX12 engine, AMF device, submit twice, step 64 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 47, in-between slots 11: moved 10, blend 0, repeat 1, other 0

-- DX12 engine, AMF device, submit twice, step 80 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 47, in-between slots 11: moved 9, blend 2, repeat 0, other 0

-- DX12 engine, AMF device, submit twice, step 96 px --
  properties applied (set OK, read back equal): 7 of 7
  outputs 47, in-between slots 11: moved 7, blend 3, repeat 1, other 0

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, query only, step 48 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      231.5     64    0 input i-2
   2    0    1 AMF_OK              AMF_OK              666666      279.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      303.5     64    0 slot(1,2): moved
   3    0    1 AMF_OK              AMF_OK              999999      327.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     351.5     64    0 slot(2,3): moved
   4    0    1 AMF_OK              AMF_OK              1333332     375.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     399.5     64    0 slot(3,4): moved
   5    0    1 AMF_OK              AMF_OK              1666665     423.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     447.5     64    0 slot(4,5): moved
   6    0    1 AMF_OK              AMF_OK              1999998     471.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     495.5     64    0 slot(5,6): moved
   7    0    1 AMF_OK              AMF_OK              2333331     519.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     543.5     64    0 slot(6,7): moved
   8    0    1 AMF_OK              AMF_OK              2666664     567.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     591.5     64    0 slot(7,8): moved
   9    0    1 AMF_OK              AMF_OK              2999997     615.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     639.5     64    0 slot(8,9): moved
  10    0    1 AMF_OK              AMF_OK              3333330     663.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     687.5     64    0 slot(9,10): moved
  11    0    1 AMF_OK              AMF_OK              3666663     711.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 23, in-between slots 9: moved 9, blend 0, repeat 0, other 0
  ms per input, inputs 1-11, calls only:      min 0.83, median 1.24, max 2.48
  ms per input, inputs 1-11, calls + GPU wait: min 1.09, median 1.82, max 8.41
  ms per input, inputs 1-11, calls + GPU wait + readback: min 3.67, median 4.64, max 15.42

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, query only, step 64 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      231.5     64    0 input i-2
   2    0    1 AMF_OK              AMF_OK              666666      295.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      327.5     64    0 slot(1,2): moved
   3    0    1 AMF_OK              AMF_OK              999999      359.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     391.5     64    0 slot(2,3): moved
   4    0    1 AMF_OK              AMF_OK              1333332     423.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     455.5     64    0 slot(3,4): moved
   5    0    1 AMF_OK              AMF_OK              1666665     487.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     519.5     64    0 slot(4,5): moved
   6    0    1 AMF_OK              AMF_OK              1999998     551.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     583.5     64    0 slot(5,6): moved
   7    0    1 AMF_OK              AMF_OK              2333331     615.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     679.5     64    0 slot(6,7): repeat
   8    0    1 AMF_OK              AMF_OK              2666664     679.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     711.5     64    0 slot(7,8): moved
   9    0    1 AMF_OK              AMF_OK              2999997     743.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     775.5     64    0 slot(8,9): moved
  10    0    1 AMF_OK              AMF_OK              3333330     807.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     839.5     64    0 slot(9,10): moved
  11    0    1 AMF_OK              AMF_OK              3666663     871.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 23, in-between slots 9: moved 8, blend 0, repeat 1, other 0

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, query only, step 80 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      231.5     64    0 input i-2
   2    0    1 AMF_OK              AMF_OK              666666      311.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      351.5     64    8 slot(1,2): moved
   3    0    1 AMF_OK              AMF_OK              999999      391.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     451.5     24   64 slot(2,3): blend
   4    0    1 AMF_OK              AMF_OK              1333332     471.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     511.5     64    0 slot(3,4): moved
   5    0    1 AMF_OK              AMF_OK              1666665     551.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     591.5     64    0 slot(4,5): moved
   6    0    1 AMF_OK              AMF_OK              1999998     631.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     691.5     24   72 slot(5,6): blend
   7    0    1 AMF_OK              AMF_OK              2333331     711.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     751.5     64    0 slot(6,7): moved
   8    0    1 AMF_OK              AMF_OK              2666664     791.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     831.5     64    0 slot(7,8): moved
   9    0    1 AMF_OK              AMF_OK              2999997     871.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     911.5     64    0 slot(8,9): moved
  10    0    1 AMF_OK              AMF_OK              3333330     951.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     991.5     64    0 slot(9,10): moved
  11    0    1 AMF_OK              AMF_OK              3666663    1031.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 23, in-between slots 9: moved 7, blend 2, repeat 0, other 0

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, query only, step 96 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      231.5     64    0 input i-2
   2    0    1 AMF_OK              AMF_OK              666666      327.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      399.5     16   75 slot(1,2): blend
   3    0    1 AMF_OK              AMF_OK              999999      423.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     471.5     64    0 slot(2,3): moved
   4    0    1 AMF_OK              AMF_OK              1333332     519.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     567.5     64    0 slot(3,4): moved
   5    0    1 AMF_OK              AMF_OK              1666665     615.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     711.5     64    0 slot(4,5): repeat
   6    0    1 AMF_OK              AMF_OK              1999998     711.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     759.5     64    0 slot(5,6): moved
   7    0    1 AMF_OK              AMF_OK              2333331     807.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     855.5     64    0 slot(6,7): moved
   8    0    1 AMF_OK              AMF_OK              2666664     903.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     975.5     16   72 slot(7,8): blend
   9    0    1 AMF_OK              AMF_OK              2999997     999.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663    1047.5     64    0 slot(8,9): moved
  10    0    1 AMF_OK              AMF_OK              3333330    1095.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996    1147.5     56   22 slot(9,10): other
  11    0    1 AMF_OK              AMF_OK              3666663    1191.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 23, in-between slots 9: moved 5, blend 2, repeat 1, other 1

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, submit twice, step 48 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5     64    0 input i
   0    1    1 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    1    0 AMF_OK              AMF_REPEAT          333333      255.5     64    0 slot(0,1): moved
   1    1    1 AMF_OK              AMF_OK              333333      279.5     64    0 input i
   1    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      279.5     64    0 input i-1
   2    0    1 AMF_OK              AMF_OK              666666      279.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    1    0 AMF_OK              AMF_REPEAT          666666      303.5     64    0 slot(1,2): moved
   2    1    1 AMF_OK              AMF_OK              666666      327.5     64    0 input i
   2    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      327.5     64    0 input i-1
   3    0    1 AMF_OK              AMF_OK              999999      327.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    1    0 AMF_OK              AMF_REPEAT          999999      351.5     64    0 slot(2,3): moved
   3    1    1 AMF_OK              AMF_OK              999999      375.5     64    0 input i
   3    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     375.5     64    0 input i-1
   4    0    1 AMF_OK              AMF_OK              1333332     375.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     399.5     64    0 slot(3,4): moved
   4    1    1 AMF_OK              AMF_OK              1333332     423.5     64    0 input i
   4    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     423.5     64    0 input i-1
   5    0    1 AMF_OK              AMF_OK              1666665     423.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     447.5     64    0 slot(4,5): moved
   5    1    1 AMF_OK              AMF_OK              1666665     471.5     64    0 input i
   5    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     471.5     64    0 input i-1
   6    0    1 AMF_OK              AMF_OK              1999998     471.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     495.5     64    0 slot(5,6): moved
   6    1    1 AMF_OK              AMF_OK              1999998     519.5     64    0 input i
   6    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     519.5     64    0 input i-1
   7    0    1 AMF_OK              AMF_OK              2333331     519.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     543.5     64    0 slot(6,7): moved
   7    1    1 AMF_OK              AMF_OK              2333331     567.5     64    0 input i
   7    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     567.5     64    0 input i-1
   8    0    1 AMF_OK              AMF_OK              2666664     567.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     591.5     64    0 slot(7,8): moved
   8    1    1 AMF_OK              AMF_OK              2666664     615.5     64    0 input i
   8    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     615.5     64    0 input i-1
   9    0    1 AMF_OK              AMF_OK              2999997     615.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    1    0 AMF_OK              AMF_REPEAT          2999997     639.5     64    0 slot(8,9): moved
   9    1    1 AMF_OK              AMF_OK              2999997     663.5     64    0 input i
   9    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     663.5     64    0 input i-1
  10    0    1 AMF_OK              AMF_OK              3333330     663.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    1    0 AMF_OK              AMF_REPEAT          3333330     687.5     64    0 slot(9,10): moved
  10    1    1 AMF_OK              AMF_OK              3333330     711.5     64    0 input i
  10    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     711.5     64    0 input i-1
  11    0    1 AMF_OK              AMF_OK              3666663     711.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    1    0 AMF_OK              AMF_REPEAT          3666663     735.5     64    0 slot(10,11): moved
  11    1    1 AMF_OK              AMF_OK              3666663     759.5     64    0 input i
  11    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 47, in-between slots 11: moved 11, blend 0, repeat 0, other 0
  ms per input, inputs 1-11, calls only:      min 1.29, median 1.59, max 3.42
  ms per input, inputs 1-11, calls + GPU wait: min 1.67, median 2.82, max 16.01
  ms per input, inputs 1-11, calls + GPU wait + readback: min 6.60, median 8.06, max 23.07

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, submit twice, step 64 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5     64    0 input i
   0    1    1 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    1    0 AMF_OK              AMF_REPEAT          333333      263.5     64    0 slot(0,1): moved
   1    1    1 AMF_OK              AMF_OK              333333      295.5     64    0 input i
   1    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      295.5     64    0 input i-1
   2    0    1 AMF_OK              AMF_OK              666666      295.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    1    0 AMF_OK              AMF_REPEAT          666666      327.5     64    0 slot(1,2): moved
   2    1    1 AMF_OK              AMF_OK              666666      359.5     64    0 input i
   2    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      359.5     64    0 input i-1
   3    0    1 AMF_OK              AMF_OK              999999      359.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    1    0 AMF_OK              AMF_REPEAT          999999      391.5     64    0 slot(2,3): moved
   3    1    1 AMF_OK              AMF_OK              999999      423.5     64    0 input i
   3    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     423.5     64    0 input i-1
   4    0    1 AMF_OK              AMF_OK              1333332     423.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     455.5     64    0 slot(3,4): moved
   4    1    1 AMF_OK              AMF_OK              1333332     487.5     64    0 input i
   4    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     487.5     64    0 input i-1
   5    0    1 AMF_OK              AMF_OK              1666665     487.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     519.5     64    0 slot(4,5): moved
   5    1    1 AMF_OK              AMF_OK              1666665     551.5     64    0 input i
   5    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     551.5     64    0 input i-1
   6    0    1 AMF_OK              AMF_OK              1999998     551.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     583.5     64    0 slot(5,6): moved
   6    1    1 AMF_OK              AMF_OK              1999998     615.5     64    0 input i
   6    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     615.5     64    0 input i-1
   7    0    1 AMF_OK              AMF_OK              2333331     615.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     679.5     64    0 slot(6,7): repeat
   7    1    1 AMF_OK              AMF_OK              2333331     679.5     64    0 input i
   7    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     679.5     64    0 input i-1
   8    0    1 AMF_OK              AMF_OK              2666664     679.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     711.5     64    0 slot(7,8): moved
   8    1    1 AMF_OK              AMF_OK              2666664     743.5     64    0 input i
   8    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     743.5     64    0 input i-1
   9    0    1 AMF_OK              AMF_OK              2999997     743.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    1    0 AMF_OK              AMF_REPEAT          2999997     775.5     64    0 slot(8,9): moved
   9    1    1 AMF_OK              AMF_OK              2999997     807.5     64    0 input i
   9    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     807.5     64    0 input i-1
  10    0    1 AMF_OK              AMF_OK              3333330     807.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    1    0 AMF_OK              AMF_REPEAT          3333330     839.5     64    0 slot(9,10): moved
  10    1    1 AMF_OK              AMF_OK              3333330     871.5     64    0 input i
  10    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     871.5     64    0 input i-1
  11    0    1 AMF_OK              AMF_OK              3666663     871.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    1    0 AMF_OK              AMF_REPEAT          3666663     903.5     64    0 slot(10,11): moved
  11    1    1 AMF_OK              AMF_OK              3666663     935.5     64    0 input i
  11    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 47, in-between slots 11: moved 10, blend 0, repeat 1, other 0

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, submit twice, step 80 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5     64    0 input i
   0    1    1 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    1    0 AMF_OK              AMF_REPEAT          333333      271.5     64    0 slot(0,1): moved
   1    1    1 AMF_OK              AMF_OK              333333      311.5     64    0 input i
   1    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      311.5     64    0 input i-1
   2    0    1 AMF_OK              AMF_OK              666666      311.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    1    0 AMF_OK              AMF_REPEAT          666666      351.5     64    8 slot(1,2): moved
   2    1    1 AMF_OK              AMF_OK              666666      391.5     64    0 input i
   2    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      391.5     64    0 input i-1
   3    0    1 AMF_OK              AMF_OK              999999      391.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    1    0 AMF_OK              AMF_REPEAT          999999      451.5     24   48 slot(2,3): blend
   3    1    1 AMF_OK              AMF_OK              999999      471.5     64    0 input i
   3    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     471.5     64    0 input i-1
   4    0    1 AMF_OK              AMF_OK              1333332     471.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     511.5     64    0 slot(3,4): moved
   4    1    1 AMF_OK              AMF_OK              1333332     551.5     64    0 input i
   4    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     551.5     64    0 input i-1
   5    0    1 AMF_OK              AMF_OK              1666665     551.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     591.5     64    0 slot(4,5): moved
   5    1    1 AMF_OK              AMF_OK              1666665     631.5     64    0 input i
   5    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     631.5     64    0 input i-1
   6    0    1 AMF_OK              AMF_OK              1999998     631.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     691.5     24   56 slot(5,6): blend
   6    1    1 AMF_OK              AMF_OK              1999998     711.5     64    0 input i
   6    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     711.5     64    0 input i-1
   7    0    1 AMF_OK              AMF_OK              2333331     711.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     751.5     64    0 slot(6,7): moved
   7    1    1 AMF_OK              AMF_OK              2333331     791.5     64    0 input i
   7    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     791.5     64    0 input i-1
   8    0    1 AMF_OK              AMF_OK              2666664     791.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     831.5     64    0 slot(7,8): moved
   8    1    1 AMF_OK              AMF_OK              2666664     871.5     64    0 input i
   8    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     871.5     64    0 input i-1
   9    0    1 AMF_OK              AMF_OK              2999997     871.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    1    0 AMF_OK              AMF_REPEAT          2999997     911.5     64    0 slot(8,9): moved
   9    1    1 AMF_OK              AMF_OK              2999997     951.5     64    0 input i
   9    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     951.5     64    0 input i-1
  10    0    1 AMF_OK              AMF_OK              3333330     951.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    1    0 AMF_OK              AMF_REPEAT          3333330     991.5     64    0 slot(9,10): moved
  10    1    1 AMF_OK              AMF_OK              3333330    1031.5     64    0 input i
  10    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996    1031.5     64    0 input i-1
  11    0    1 AMF_OK              AMF_OK              3666663    1031.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    1    0 AMF_OK              AMF_REPEAT          3666663    1071.5     64    0 slot(10,11): moved
  11    1    1 AMF_OK              AMF_OK              3666663    1111.5     64    0 input i
  11    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 47, in-between slots 11: moved 9, blend 2, repeat 0, other 0

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, submit twice, step 96 px --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  property                 requested  set result          read-back result    read-back value
  FRCEngineType            3          AMF_OK              AMF_OK              3
  FRCMode                  3          AMF_OK              AMF_OK              3
  FRCEnableFallback        false      AMF_OK              AMF_OK              false
  FRCIndicator             false      AMF_OK              AMF_OK              false
  FRCProfile               1          AMF_OK              AMF_OK              1
  FRCMVSEARCHMODE          0          AMF_OK              AMF_OK              0
  FRCUseFutureFrame        false      AMF_OK              AMF_OK              false
  in pass call submit              query               pts        centre bright  mid class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    0    1 AMF_OK              AMF_REPEAT          -               -      -    - -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5     64    0 input i
   0    1    1 AMF_OK              AMF_OK              0           231.5     64    0 input i
   0    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5     64    0 input i-1
   1    0    1 AMF_OK              AMF_OK              333333      231.5     64    0 input i-1
   1    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   1    1    0 AMF_OK              AMF_REPEAT          333333      279.5     64    0 slot(0,1): moved
   1    1    1 AMF_OK              AMF_OK              333333      327.5     64    0 input i
   1    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    0    0 AMF_OK              AMF_REPEAT          499999      327.5     64    0 input i-1
   2    0    1 AMF_OK              AMF_OK              666666      327.5     64    0 input i-1
   2    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   2    1    0 AMF_OK              AMF_REPEAT          666666      399.5     16   74 slot(1,2): blend
   2    1    1 AMF_OK              AMF_OK              666666      423.5     64    0 input i
   2    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    0    0 AMF_OK              AMF_REPEAT          833332      423.5     64    0 input i-1
   3    0    1 AMF_OK              AMF_OK              999999      423.5     64    0 input i-1
   3    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   3    1    0 AMF_OK              AMF_REPEAT          999999      471.5     64    0 slot(2,3): moved
   3    1    1 AMF_OK              AMF_OK              999999      519.5     64    0 input i
   3    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     519.5     64    0 input i-1
   4    0    1 AMF_OK              AMF_OK              1333332     519.5     64    0 input i-1
   4    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     567.5     64    0 slot(3,4): moved
   4    1    1 AMF_OK              AMF_OK              1333332     615.5     64    0 input i
   4    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     615.5     64    0 input i-1
   5    0    1 AMF_OK              AMF_OK              1666665     615.5     64    0 input i-1
   5    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     711.5     64    0 slot(4,5): repeat
   5    1    1 AMF_OK              AMF_OK              1666665     711.5     64    0 input i
   5    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     711.5     64    0 input i-1
   6    0    1 AMF_OK              AMF_OK              1999998     711.5     64    0 input i-1
   6    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     759.5     64    0 slot(5,6): moved
   6    1    1 AMF_OK              AMF_OK              1999998     807.5     64    0 input i
   6    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     807.5     64    0 input i-1
   7    0    1 AMF_OK              AMF_OK              2333331     807.5     64    0 input i-1
   7    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     855.5     64    0 slot(6,7): moved
   7    1    1 AMF_OK              AMF_OK              2333331     903.5     64    0 input i
   7    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     903.5     64    0 input i-1
   8    0    1 AMF_OK              AMF_OK              2666664     903.5     64    0 input i-1
   8    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     975.5     16   40 slot(7,8): blend
   8    1    1 AMF_OK              AMF_OK              2666664     999.5     64    0 input i
   8    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     999.5     64    0 input i-1
   9    0    1 AMF_OK              AMF_OK              2999997     999.5     64    0 input i-1
   9    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
   9    1    0 AMF_OK              AMF_REPEAT          2999997    1047.5     64    0 slot(8,9): moved
   9    1    1 AMF_OK              AMF_OK              2999997    1095.5     64    0 input i
   9    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    0    0 AMF_OK              AMF_REPEAT          3166663    1095.5     64    0 input i-1
  10    0    1 AMF_OK              AMF_OK              3333330    1095.5     64    0 input i-1
  10    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  10    1    0 AMF_OK              AMF_REPEAT          3333330    1167.5     16   74 slot(9,10): blend
  10    1    1 AMF_OK              AMF_OK              3333330    1191.5     64    0 input i
  10    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    0    0 AMF_OK              AMF_REPEAT          3499996    1191.5     64    0 input i-1
  11    0    1 AMF_OK              AMF_OK              3666663    1191.5     64    0 input i-1
  11    0    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  11    1    0 AMF_OK              AMF_REPEAT          3666663    1239.5     64    0 slot(10,11): moved
  11    1    1 AMF_OK              AMF_OK              3666663    1287.5     64    0 input i
  11    1    2 AMF_OK              AMF_REPEAT          -               -      -    - -
  outputs 47, in-between slots 11: moved 7, blend 3, repeat 1, other 0

RESULT DX11: PASS
RESULT DX12: PASS
RESULT DX11-native: PASS

Motion sweep: in-between slots as moved/blend/repeat/other, per step in px
  case, pattern                                    48         64         80         96
  DX11 engine, AMF device, query only         9/0/0/0    8/0/1/0    7/2/0/0    5/2/1/1
  DX11 engine, AMF device, submit twice      11/0/0/0   10/0/1/0    9/2/0/0    7/3/1/0
  DX12 engine, AMF device, query only         9/0/0/0    8/0/1/0    7/2/0/0    5/2/1/1
  DX12 engine, AMF device, submit twice      11/0/0/0   10/0/1/0    9/2/0/0    7/3/1/0
  DX11 engine, own device, query only         9/0/0/0    8/0/1/0    7/2/0/0    5/2/1/1
  DX11 engine, own device, submit twice      11/0/0/0   10/0/1/0    9/2/0/0    7/3/1/0
```

Printed by PowerShell after the run, not by the probe: `exit code: 0`.
