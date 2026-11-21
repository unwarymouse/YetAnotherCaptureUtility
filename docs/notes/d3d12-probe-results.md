# Direct3D 12 (11-on-12) probe results

Date: 2026-11-21. GPU and driver: `adapter 0: AMD Radeon RX 7900 XTX, driver 32.0.31019.2002`. Probe: `tools/d3d12_probe` (plan 16,
task 1), run as `build\app\tools\d3d12_probe\RelWithDebInfo\d3d12_probe.exe`, twice; both runs gave the same results (only the measured
numbers differed: the compute dispatch took 0.008 ms in the first run and 0.007 ms in the second, and the frame statistics saw 117
presents with 116 intervals in the first run and 118 with 117 in the second, mean interval 16.659 ms in both).

## Summary
summary: frames way 1 read-only PASS, way 2 read-only PASS, way 1 read-write PASS, way 2 read-write PASS
summary: amf x2 on 11-on-12: PASS
summary: timing queries PASS, multithread protection yes
summary: frame-latency wait PASS, frame statistics PASS, resize PASS

## What it means for plan 16
- Opening the capture's frames: all four cases passed (way 1 and way 2, with read-only and with read-write handles). `D3D12OutputDevice::openShared`
  tries way 1, then way 2 (plan decision 1); on this card it will use way 1. The frame tap's read-only handles are enough; Task 4 step 8
  does not apply.
- AMD's x2 on the 11-on-12 device: PASS (the bar was between its neighbours in 10 of 11 in-between frames, 8 needed). Auto and Always x2
  run on Direct3D 12; Task 6's conditional steps do not apply.
- Timing queries: PASS (the scaling and generator timing figures need them); multithread protection: yes (AmfFrc needs it).
- Swap chain on the Direct3D 12 queue: frame-latency wait PASS, display times PASS, resize PASS.

## Complete output
First run:

```
adapter 0: AMD Radeon RX 7900 XTX, driver 32.0.31019.2002
11-on-12 device: feature level 11.1
frames, way 1 (OpenSharedResource1 on the 11-on-12 device), read-only handles: PASS (3 of 3 slots open and match; last: all pixels match)
frames, way 2 (OpenSharedHandle on Direct3D 12, wrapped), read-only handles: PASS (3 of 3 slots open and match; last: all pixels match)
frames, way 1 (OpenSharedResource1 on the 11-on-12 device), read-write handles: PASS (3 of 3 slots open and match; last: all pixels match)
frames, way 2 (OpenSharedHandle on Direct3D 12, wrapped), read-write handles: PASS (3 of 3 slots open and match; last: all pixels match)
amf x2 on the 11-on-12 device: PASS (bar between its neighbours in 10 of 11 in-between frames, need 8)
timing queries: PASS (came back yes, disjoint no, 0.008 ms on the graphics card)
frame-latency wait: PASS (120 of 120 presents succeeded, the wait signalled 120 times, timed out 0 times)
frame statistics: PASS (117 presents seen on the screen, mean interval 16.659 ms over 116)
resize: PASS (ResizeBuffers (0x00000000), 10 of 10 presents after it)
summary: frames way 1 read-only PASS, way 2 read-only PASS, way 1 read-write PASS, way 2 read-write PASS
summary: amf x2 on 11-on-12: PASS
summary: timing queries PASS, multithread protection yes
summary: frame-latency wait PASS, frame statistics PASS, resize PASS
RESULT: PASS
```

Second run (the same results; only the numbers named above differ):

```
adapter 0: AMD Radeon RX 7900 XTX, driver 32.0.31019.2002
11-on-12 device: feature level 11.1
frames, way 1 (OpenSharedResource1 on the 11-on-12 device), read-only handles: PASS (3 of 3 slots open and match; last: all pixels match)
frames, way 2 (OpenSharedHandle on Direct3D 12, wrapped), read-only handles: PASS (3 of 3 slots open and match; last: all pixels match)
frames, way 1 (OpenSharedResource1 on the 11-on-12 device), read-write handles: PASS (3 of 3 slots open and match; last: all pixels match)
frames, way 2 (OpenSharedHandle on Direct3D 12, wrapped), read-write handles: PASS (3 of 3 slots open and match; last: all pixels match)
amf x2 on the 11-on-12 device: PASS (bar between its neighbours in 10 of 11 in-between frames, need 8)
timing queries: PASS (came back yes, disjoint no, 0.007 ms on the graphics card)
frame-latency wait: PASS (120 of 120 presents succeeded, the wait signalled 120 times, timed out 0 times)
frame statistics: PASS (118 presents seen on the screen, mean interval 16.659 ms over 117)
resize: PASS (ResizeBuffers (0x00000000), 10 of 10 presents after it)
summary: frames way 1 read-only PASS, way 2 read-only PASS, way 1 read-write PASS, way 2 read-write PASS
summary: amf x2 on 11-on-12: PASS
summary: timing queries PASS, multithread protection yes
summary: frame-latency wait PASS, frame statistics PASS, resize PASS
RESULT: PASS
```
