# AMF FRC probe results

Date: 2026-11-14. GPU and driver: AMD Radeon RX 7900 XTX (adapter line of the own-device case), driver 32.0.31019.2002 (`Win32_VideoController`). The machine also has an integrated AMD Radeon(TM) Graphics (driver 32.0.21043.12001); which adapter AMF picked for its own devices in the "AMF device" cases is not determined (the probe prints the adapter only for the own-device case).
AMF runtime and header versions: `AMF runtime 1.5.2.0, headers 1.5.3.0`. `AMFInit` with the header version succeeded (the retry line was not printed).

Probe: `tools/frc_probe`, 12 BGRA 1920x1080 inputs, a 64 px white bar moving 48 px per input (bar centre of input i = 231.5 + 48 i), input pts = i x 333333 (30 fps, 100 ns units), `FRC_x2_PRESENT`, profile high, native MV search, fallback, indicator and future frame off.

## Verdict
| Case | Result |
|---|---|
| DX11 engine | PASS |
| DX12 engine | PASS |
| DX11 engine with the app's own device and textures | PASS |

All three passed with the "resubmit on AMF_REPEAT" call pattern (11 interpolated outputs each). Exit code 0.

## How FRC_x2_PRESENT returns frames
- Call pattern that works: "resubmit on AMF_REPEAT", on both engines (DX11: 11 interpolated; DX12: 11 interpolated; DX11 own device: 11 interpolated). "Query only" scored 0 interpolated on both engines and fails the probe's test; its output is described below.
- Resubmit pattern, for each input i after the first (identical rows on DX11, DX12 and DX11 own device): `SubmitInput(in)` then `QueryOutput` returns, in order:
  1. pass 0, call 0: `AMF_REPEAT` with a surface, class "previous" (bar at input i-1's position), pts (2i-1) x 166666;
  2. pass 0, call 1: `AMF_OK` with a surface, class "previous" (input i-1 again), pts 2i x 166666;
  3. pass 0, call 2: `AMF_REPEAT` with no surface;
  then the same input is submitted again (`SubmitInput` returns `AMF_OK`) and `QueryOutput` returns:
  4. pass 1, call 0: `AMF_REPEAT` with a surface, class "interpolated" (bar exactly midway between inputs i-1 and i, e.g. 255.5 for i = 1), pts i x 333333;
  5. pass 1, call 1: `AMF_OK` with a surface, class "original" (bar at input i), pts i x 333333;
  6. pass 1, call 2: `AMF_REPEAT` with no surface.
  So per input after the first: previous, previous, interpolated, original. Four surfaces per input, of which the two from the first submission repeat the previous input.
- What the first input returns: pass 0 call 0 `AMF_OK` with the original (pts 0), call 1 `AMF_REPEAT` without a surface. With resubmit, the second submission returns `AMF_REPEAT` with the original (pts 0), `AMF_OK` with the original (pts 0), then `AMF_REPEAT` without a surface (three originals for input 0 in total).
- Query only (one `SubmitInput` per input, then `QueryOutput` until no surface), both engines identical: each input from the second on gives `AMF_REPEAT` with a surface, `AMF_OK` with a surface, `AMF_REPEAT` without a surface. The content lags one input: input 1 returns input 0 twice; input 2 returns input 0 (231.5), then input 1 (279.5); from input 3 on it returns the midpoint of inputs i-2 and i-1 (e.g. 303.5 for input 3) then input i-1 (e.g. 327.5). The probe's classifier, which compares against the current and previous input, labels these "other" and "previous", so 0 interpolated.
- What SubmitInput and QueryOutput return in each call: `SubmitInput` returned `AMF_OK` every time, including the second submission of the same input. `QueryOutput` returned only `AMF_OK` and `AMF_REPEAT`; `AMF_REPEAT` came both with a surface and without one (the last call of each burst is `AMF_REPEAT` without a surface). No other result names were printed.
- Output pts compared with the input pts: with resubmit, the pass-1 outputs (interpolated and original) both carry the input's own pts (i x 333333); the pass-0 outputs carry half-step pts (2i-1) x 166666 and 2i x 166666, the second of which equals the input's pts although its content is the previous input. In query only, the pts are the same half-step values but the content is one input behind them (e.g. pts 999999 = input 3's pts shows input 2's bar).
- Whether the returned original is the input texture itself or a copy: the one output texture the probe described (the first output read, input 0's original, own-device case) has bind flags 0xa8 and misc flags 0x2, whereas the probe's input textures were created with bind 0x28 and misc 0, so that output is a different texture from the input. For the other outputs it is not determined.

## Cost
Milliseconds per input, averaged over inputs 2 to 11, as printed by the probe:

| Case | Calls only | With readback |
|---|---|---|
| DX11 engine, AMF device, query only | 1.24 | 8.17 |
| DX11 engine, AMF device, resubmit | 1.96 | 8.50 |
| DX12 engine, AMF device, query only | 31.52 | 36.51 |
| DX12 engine, AMF device, resubmit | 2.49 | 12.38 |
| DX11 engine, own device, resubmit | 1.66 | 6.38 |

The readback figures include the probe's own CPU copy and are not a cost of FRC. Why the DX12 query-only run took 31.52 ms per input is not determined.

## Output texture (own-device case)
`output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3`
- Size 1920x1080, DXGI format 87 (`DXGI_FORMAT_B8G8R8A8_UNORM`), array size 1.
- Bind 0xa8 = `D3D11_BIND_SHADER_RESOURCE` (0x8) | `D3D11_BIND_RENDER_TARGET` (0x20) | `D3D11_BIND_UNORDERED_ACCESS` (0x80).
- Misc 0x2 = `D3D11_RESOURCE_MISC_SHARED`.
- Memory type 3 = `AMF_MEMORY_DX11`.
- This line describes only the first output read (input 0's original); the other outputs' textures are not determined.

## Raw output

```text
AMF runtime 1.5.2.0, headers 1.5.3.0

== DX11 engine, AMF device ==
  device init: AMF_OK

-- DX11 engine, AMF device, query only --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  in pass call submit              query               pts       centre  class
   0    0    0 AMF_OK              AMF_OK              0           231.5 original
   0    0    1 AMF_OK              AMF_REPEAT          -1           -1.0 -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5 previous
   1    0    1 AMF_OK              AMF_OK              333333      231.5 previous
   1    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   2    0    0 AMF_OK              AMF_REPEAT          499999      231.5 other
   2    0    1 AMF_OK              AMF_OK              666666      279.5 previous
   2    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   3    0    0 AMF_OK              AMF_REPEAT          833332      303.5 other
   3    0    1 AMF_OK              AMF_OK              999999      327.5 previous
   3    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     351.5 other
   4    0    1 AMF_OK              AMF_OK              1333332     375.5 previous
   4    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     399.5 other
   5    0    1 AMF_OK              AMF_OK              1666665     423.5 previous
   5    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     447.5 other
   6    0    1 AMF_OK              AMF_OK              1999998     471.5 previous
   6    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     495.5 other
   7    0    1 AMF_OK              AMF_OK              2333331     519.5 previous
   7    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     543.5 other
   8    0    1 AMF_OK              AMF_OK              2666664     567.5 previous
   8    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     591.5 other
   9    0    1 AMF_OK              AMF_OK              2999997     615.5 previous
   9    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     639.5 other
  10    0    1 AMF_OK              AMF_OK              3333330     663.5 previous
  10    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     687.5 other
  11    0    1 AMF_OK              AMF_OK              3666663     711.5 previous
  11    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  outputs 23: originals 1, interpolated 0, other 22; 1.24 ms per input (calls only), 8.17 ms (with readback)

== DX11 engine, AMF device ==
  device init: AMF_OK

-- DX11 engine, AMF device, resubmit on AMF_REPEAT --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  in pass call submit              query               pts       centre  class
   0    0    0 AMF_OK              AMF_OK              0           231.5 original
   0    0    1 AMF_OK              AMF_REPEAT          -1           -1.0 -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5 original
   0    1    1 AMF_OK              AMF_OK              0           231.5 original
   0    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5 previous
   1    0    1 AMF_OK              AMF_OK              333333      231.5 previous
   1    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   1    1    0 AMF_OK              AMF_REPEAT          333333      255.5 interpolated
   1    1    1 AMF_OK              AMF_OK              333333      279.5 original
   1    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   2    0    0 AMF_OK              AMF_REPEAT          499999      279.5 previous
   2    0    1 AMF_OK              AMF_OK              666666      279.5 previous
   2    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   2    1    0 AMF_OK              AMF_REPEAT          666666      303.5 interpolated
   2    1    1 AMF_OK              AMF_OK              666666      327.5 original
   2    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   3    0    0 AMF_OK              AMF_REPEAT          833332      327.5 previous
   3    0    1 AMF_OK              AMF_OK              999999      327.5 previous
   3    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   3    1    0 AMF_OK              AMF_REPEAT          999999      351.5 interpolated
   3    1    1 AMF_OK              AMF_OK              999999      375.5 original
   3    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     375.5 previous
   4    0    1 AMF_OK              AMF_OK              1333332     375.5 previous
   4    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     399.5 interpolated
   4    1    1 AMF_OK              AMF_OK              1333332     423.5 original
   4    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     423.5 previous
   5    0    1 AMF_OK              AMF_OK              1666665     423.5 previous
   5    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     447.5 interpolated
   5    1    1 AMF_OK              AMF_OK              1666665     471.5 original
   5    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     471.5 previous
   6    0    1 AMF_OK              AMF_OK              1999998     471.5 previous
   6    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     495.5 interpolated
   6    1    1 AMF_OK              AMF_OK              1999998     519.5 original
   6    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     519.5 previous
   7    0    1 AMF_OK              AMF_OK              2333331     519.5 previous
   7    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     543.5 interpolated
   7    1    1 AMF_OK              AMF_OK              2333331     567.5 original
   7    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     567.5 previous
   8    0    1 AMF_OK              AMF_OK              2666664     567.5 previous
   8    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     591.5 interpolated
   8    1    1 AMF_OK              AMF_OK              2666664     615.5 original
   8    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     615.5 previous
   9    0    1 AMF_OK              AMF_OK              2999997     615.5 previous
   9    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   9    1    0 AMF_OK              AMF_REPEAT          2999997     639.5 interpolated
   9    1    1 AMF_OK              AMF_OK              2999997     663.5 original
   9    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     663.5 previous
  10    0    1 AMF_OK              AMF_OK              3333330     663.5 previous
  10    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  10    1    0 AMF_OK              AMF_REPEAT          3333330     687.5 interpolated
  10    1    1 AMF_OK              AMF_OK              3333330     711.5 original
  10    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     711.5 previous
  11    0    1 AMF_OK              AMF_OK              3666663     711.5 previous
  11    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  11    1    0 AMF_OK              AMF_REPEAT          3666663     735.5 interpolated
  11    1    1 AMF_OK              AMF_OK              3666663     759.5 original
  11    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  outputs 47: originals 14, interpolated 11, other 22; 1.96 ms per input (calls only), 8.50 ms (with readback)

== DX12 engine, AMF device ==
  device init: AMF_OK

-- DX12 engine, AMF device, query only --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  in pass call submit              query               pts       centre  class
   0    0    0 AMF_OK              AMF_OK              0           231.5 original
   0    0    1 AMF_OK              AMF_REPEAT          -1           -1.0 -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5 previous
   1    0    1 AMF_OK              AMF_OK              333333      231.5 previous
   1    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   2    0    0 AMF_OK              AMF_REPEAT          499999      231.5 other
   2    0    1 AMF_OK              AMF_OK              666666      279.5 previous
   2    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   3    0    0 AMF_OK              AMF_REPEAT          833332      303.5 other
   3    0    1 AMF_OK              AMF_OK              999999      327.5 previous
   3    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     351.5 other
   4    0    1 AMF_OK              AMF_OK              1333332     375.5 previous
   4    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     399.5 other
   5    0    1 AMF_OK              AMF_OK              1666665     423.5 previous
   5    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     447.5 other
   6    0    1 AMF_OK              AMF_OK              1999998     471.5 previous
   6    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     495.5 other
   7    0    1 AMF_OK              AMF_OK              2333331     519.5 previous
   7    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     543.5 other
   8    0    1 AMF_OK              AMF_OK              2666664     567.5 previous
   8    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     591.5 other
   9    0    1 AMF_OK              AMF_OK              2999997     615.5 previous
   9    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     639.5 other
  10    0    1 AMF_OK              AMF_OK              3333330     663.5 previous
  10    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     687.5 other
  11    0    1 AMF_OK              AMF_OK              3666663     711.5 previous
  11    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  outputs 23: originals 1, interpolated 0, other 22; 31.52 ms per input (calls only), 36.51 ms (with readback)

== DX12 engine, AMF device ==
  device init: AMF_OK

-- DX12 engine, AMF device, resubmit on AMF_REPEAT --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  in pass call submit              query               pts       centre  class
   0    0    0 AMF_OK              AMF_OK              0           231.5 original
   0    0    1 AMF_OK              AMF_REPEAT          -1           -1.0 -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5 original
   0    1    1 AMF_OK              AMF_OK              0           231.5 original
   0    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5 previous
   1    0    1 AMF_OK              AMF_OK              333333      231.5 previous
   1    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   1    1    0 AMF_OK              AMF_REPEAT          333333      255.5 interpolated
   1    1    1 AMF_OK              AMF_OK              333333      279.5 original
   1    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   2    0    0 AMF_OK              AMF_REPEAT          499999      279.5 previous
   2    0    1 AMF_OK              AMF_OK              666666      279.5 previous
   2    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   2    1    0 AMF_OK              AMF_REPEAT          666666      303.5 interpolated
   2    1    1 AMF_OK              AMF_OK              666666      327.5 original
   2    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   3    0    0 AMF_OK              AMF_REPEAT          833332      327.5 previous
   3    0    1 AMF_OK              AMF_OK              999999      327.5 previous
   3    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   3    1    0 AMF_OK              AMF_REPEAT          999999      351.5 interpolated
   3    1    1 AMF_OK              AMF_OK              999999      375.5 original
   3    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     375.5 previous
   4    0    1 AMF_OK              AMF_OK              1333332     375.5 previous
   4    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     399.5 interpolated
   4    1    1 AMF_OK              AMF_OK              1333332     423.5 original
   4    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     423.5 previous
   5    0    1 AMF_OK              AMF_OK              1666665     423.5 previous
   5    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     447.5 interpolated
   5    1    1 AMF_OK              AMF_OK              1666665     471.5 original
   5    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     471.5 previous
   6    0    1 AMF_OK              AMF_OK              1999998     471.5 previous
   6    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     495.5 interpolated
   6    1    1 AMF_OK              AMF_OK              1999998     519.5 original
   6    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     519.5 previous
   7    0    1 AMF_OK              AMF_OK              2333331     519.5 previous
   7    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     543.5 interpolated
   7    1    1 AMF_OK              AMF_OK              2333331     567.5 original
   7    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     567.5 previous
   8    0    1 AMF_OK              AMF_OK              2666664     567.5 previous
   8    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     591.5 interpolated
   8    1    1 AMF_OK              AMF_OK              2666664     615.5 original
   8    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     615.5 previous
   9    0    1 AMF_OK              AMF_OK              2999997     615.5 previous
   9    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   9    1    0 AMF_OK              AMF_REPEAT          2999997     639.5 interpolated
   9    1    1 AMF_OK              AMF_OK              2999997     663.5 original
   9    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     663.5 previous
  10    0    1 AMF_OK              AMF_OK              3333330     663.5 previous
  10    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  10    1    0 AMF_OK              AMF_REPEAT          3333330     687.5 interpolated
  10    1    1 AMF_OK              AMF_OK              3333330     711.5 original
  10    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     711.5 previous
  11    0    1 AMF_OK              AMF_OK              3666663     711.5 previous
  11    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  11    1    0 AMF_OK              AMF_REPEAT          3666663     735.5 interpolated
  11    1    1 AMF_OK              AMF_OK              3666663     759.5 original
  11    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  outputs 47: originals 14, interpolated 11, other 22; 2.49 ms per input (calls only), 12.38 ms (with readback)

== DX11 engine, own device, native textures ==
  adapter: AMD Radeon RX 7900 XTX
  device init: AMF_OK

-- DX11 engine, own device, resubmit on AMF_REPEAT --
  CreateComponent(AMFFRC): AMF_OK
  Init(BGRA 1920x1080): AMF_OK
  in pass call submit              query               pts       centre  class
  output texture: 1920x1080, DXGI format 87, array size 1, bind 0xa8, misc 0x2, memory type 3
   0    0    0 AMF_OK              AMF_OK              0           231.5 original
   0    0    1 AMF_OK              AMF_REPEAT          -1           -1.0 -
   0    1    0 AMF_OK              AMF_REPEAT          0           231.5 original
   0    1    1 AMF_OK              AMF_OK              0           231.5 original
   0    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   1    0    0 AMF_OK              AMF_REPEAT          166666      231.5 previous
   1    0    1 AMF_OK              AMF_OK              333333      231.5 previous
   1    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   1    1    0 AMF_OK              AMF_REPEAT          333333      255.5 interpolated
   1    1    1 AMF_OK              AMF_OK              333333      279.5 original
   1    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   2    0    0 AMF_OK              AMF_REPEAT          499999      279.5 previous
   2    0    1 AMF_OK              AMF_OK              666666      279.5 previous
   2    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   2    1    0 AMF_OK              AMF_REPEAT          666666      303.5 interpolated
   2    1    1 AMF_OK              AMF_OK              666666      327.5 original
   2    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   3    0    0 AMF_OK              AMF_REPEAT          833332      327.5 previous
   3    0    1 AMF_OK              AMF_OK              999999      327.5 previous
   3    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   3    1    0 AMF_OK              AMF_REPEAT          999999      351.5 interpolated
   3    1    1 AMF_OK              AMF_OK              999999      375.5 original
   3    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   4    0    0 AMF_OK              AMF_REPEAT          1166665     375.5 previous
   4    0    1 AMF_OK              AMF_OK              1333332     375.5 previous
   4    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   4    1    0 AMF_OK              AMF_REPEAT          1333332     399.5 interpolated
   4    1    1 AMF_OK              AMF_OK              1333332     423.5 original
   4    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   5    0    0 AMF_OK              AMF_REPEAT          1499998     423.5 previous
   5    0    1 AMF_OK              AMF_OK              1666665     423.5 previous
   5    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   5    1    0 AMF_OK              AMF_REPEAT          1666665     447.5 interpolated
   5    1    1 AMF_OK              AMF_OK              1666665     471.5 original
   5    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   6    0    0 AMF_OK              AMF_REPEAT          1833331     471.5 previous
   6    0    1 AMF_OK              AMF_OK              1999998     471.5 previous
   6    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   6    1    0 AMF_OK              AMF_REPEAT          1999998     495.5 interpolated
   6    1    1 AMF_OK              AMF_OK              1999998     519.5 original
   6    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   7    0    0 AMF_OK              AMF_REPEAT          2166664     519.5 previous
   7    0    1 AMF_OK              AMF_OK              2333331     519.5 previous
   7    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   7    1    0 AMF_OK              AMF_REPEAT          2333331     543.5 interpolated
   7    1    1 AMF_OK              AMF_OK              2333331     567.5 original
   7    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   8    0    0 AMF_OK              AMF_REPEAT          2499997     567.5 previous
   8    0    1 AMF_OK              AMF_OK              2666664     567.5 previous
   8    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   8    1    0 AMF_OK              AMF_REPEAT          2666664     591.5 interpolated
   8    1    1 AMF_OK              AMF_OK              2666664     615.5 original
   8    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   9    0    0 AMF_OK              AMF_REPEAT          2833330     615.5 previous
   9    0    1 AMF_OK              AMF_OK              2999997     615.5 previous
   9    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
   9    1    0 AMF_OK              AMF_REPEAT          2999997     639.5 interpolated
   9    1    1 AMF_OK              AMF_OK              2999997     663.5 original
   9    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  10    0    0 AMF_OK              AMF_REPEAT          3166663     663.5 previous
  10    0    1 AMF_OK              AMF_OK              3333330     663.5 previous
  10    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  10    1    0 AMF_OK              AMF_REPEAT          3333330     687.5 interpolated
  10    1    1 AMF_OK              AMF_OK              3333330     711.5 original
  10    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  11    0    0 AMF_OK              AMF_REPEAT          3499996     711.5 previous
  11    0    1 AMF_OK              AMF_OK              3666663     711.5 previous
  11    0    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  11    1    0 AMF_OK              AMF_REPEAT          3666663     735.5 interpolated
  11    1    1 AMF_OK              AMF_OK              3666663     759.5 original
  11    1    2 AMF_OK              AMF_REPEAT          -1           -1.0 -
  outputs 47: originals 14, interpolated 11, other 22; 1.66 ms per input (calls only), 6.38 ms (with readback)

RESULT DX11: PASS
RESULT DX12: PASS
RESULT DX11-native: PASS
exit code: 0
```
