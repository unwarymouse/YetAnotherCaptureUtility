# Fullscreen probe results

Date: 2026-11-21. Windows 10 build 19045, one Direct3D 11 device on DXGI adapter 0 (`AMD Radeon RX 7900 XTX`), tearing allowed. Probe:
`tools/fullscreen_probe` (plan 18, task 1), run as `build\app\tools\fullscreen_probe\RelWithDebInfo\fullscreen_probe.exe [display]`
(1 = the primary display, the default; 2 = the first display that is not the primary one, the program's rule for "display 2").
Both displays hang on adapter 0 (outputs 0 and 1 of it), so neither is an indirect or USB display. Their device strings (the monitor
strings are `Generic PnP Monitor`, hardware ids `DSC103C` and `RTK640E`):
- Display 1 (primary), `\\.\DISPLAY2`, 1600x1200 at 0,0: output 0 of adapter 0; display device string `AMD Radeon RX 7900 XTX`; monitor id `MONITOR\DSC103C`.
- Display 2, `\\.\DISPLAY1`, 1680x1260 at 1600,0: output 1 of adapter 0; display device string `AMD Radeon RX 7900 XTX`; monitor id `MONITOR\RTK640E`.

The probe was extended on the owner's request (display argument, the adapter/output diagnostics, setup 4b: exclusive on the top-level window
without the frame-latency waitable flag, and setup 4c: 4b also without the tearing flag, because DXGI does not take tearing presents in
exclusive fullscreen: with the tearing flag 4b's VSync-off presents were 0). Every earlier line and rule is unchanged. Two fixes of probe
mistakes were made: a failed exclusive attempt now flushes the context before the next setup, and an exclusive window is brought to the
foreground (an Alt tap makes Windows allow it; before that, setup 4b failed now and then with 0x887a0022, "not currently available", on a
window that was not the foreground one).

The rule for "straight to the screen" is plan 18 decision 1: the median Present-to-screen time with VSync at least 0.7 refresh below the
windowed baseline's (setup 1's). Note that on display 2 the exclusive mode is 42 Hz (one refresh 23.8 ms) while the windowed baseline
refresh is 16.65 ms, so compare in refreshes, not only milliseconds.

## Display 1 (the primary display, 1600x1200)

### Summary
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: no
summary: exclusive on the child window: FAIL, straight to the screen: no
summary: exclusive on the top-level window without the latency object: PASS, straight to the screen: no
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no

(The first four lines were identical in the three runs on this display: two with the first version of the probe, one, below, with the
extended one. One unsteady figure: setup 3's median was 49.79 ms in one run and 33.2 ms in the others.)

### What it means for plan 18 (display 1)
- `kChildFullscreenFlipsDirectly` = false (line 1: no). Today's fullscreen (the swap chain on the picture's child window) is composed:
  its median Present to screen is 33.2 ms (2 refreshes), the same as the 640x360 window's, and the media statistics say "composed".
- `kChildCanBeExclusive` = false (line 4: FAIL).
- Setup 3 (the swap chain on the borderless top-level window covering the display) is composed too (line 2: no); with that window
  activated and in the foreground the result was the same. Moving the output to a top-level window gains nothing here.
- Exclusive with the program's swap chain failed on both windows: `SetFullscreenState(TRUE)` returned 0x887a0001 (DXGI_ERROR_INVALID_CALL).
  Without the frame-latency waitable flag it succeeds on the top-level window (setups 4b and 4c: made, at 1600x1200 and 60 Hz; the child
  still fails), so an exclusive swap chain cannot carry the waitable object on this PC. But the exclusive presents were slow: only about
  22 presents a second (median Present to screen 99 ms, about 6 refreshes; refresh between presents 50 to 67 ms) although the mode is
  60 Hz. The cause was not found (not the latency count: the device's queue limit was 1). So exclusive is not "straight to the screen" in
  the probe's sense here, and its figures are not trustworthy as a latency measure.
- Which path each type takes (decision 2): Borderless moves to the `FullscreenOutput` window (`!kChildFullscreenFlipsDirectly`) but
  that gains nothing here. Exclusive would use the `FullscreenOutput` window (`!kChildCanBeExclusive`) with a swap chain without the
  waitable object (and without the tearing flag).
- Gate (task 1, step 7): neither line 1 nor line 2 says yes.

### Complete output (the extended probe, `fullscreen_probe.exe 1`)
```
adapter 0: AMD Radeon RX 7900 XTX; display 1 (\\.\DISPLAY2) 1600x1200; tearing allowed: yes
monitors (EnumDisplayMonitors order):
  1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260 (1680x1260)
      display device string: AMD Radeon RX 7900 XTX (state flags 0x08000001, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\RTK640E\{4d36e96e-e325-11ce-bfc1-08002be10318}\0002)
  2 (primary): \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200 (1600x1200)
      display device string: AMD Radeon RX 7900 XTX (state flags 0x00000005, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\DSC103C\{4d36e96e-e325-11ce-bfc1-08002be10318}\0007)
DXGI adapters:
  adapter 0: AMD Radeon RX 7900 XTX (vendor 0x1002, device 0x744c, flags 0x0)
    output 0: \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200, attached: yes
    output 1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260, attached: yes
  adapter 1: AMD Radeon(TM) Graphics (vendor 0x1002, device 0x13c0, flags 0x0)
  adapter 2: Microsoft Basic Render Driver (vendor 0x1414, device 0x008c, flags 0x2)
the chosen display (\\.\DISPLAY2) is output 0 of adapter 0
1 window: made; VSync on: Present to screen median 33.33 ms, mean 40.53 ms, 179 presents seen, refresh 16.657 ms; VSync off: median 33.35 ms over 9056 presents; composition mode composed
2 child fullscreen: made; VSync on: Present to screen median 33.23 ms, mean 33.17 ms, 178 presents seen, refresh 16.656 ms; VSync off: median 16.73 ms over 8951 presents; composition mode composed
3 top-level fullscreen: made; VSync on: Present to screen median 49.78 ms, mean 43.62 ms, 178 presents seen, refresh 16.657 ms; VSync off: median 33.43 ms over 6310 presents; composition mode composed
Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. Starting in 5 s.
4 exclusive top-level: FAIL (exclusive fullscreen failed (0x887a0001))
4b exclusive top-level without the latency object: made; VSync on: Present to screen median 99.43 ms, mean 93.53 ms, 72 presents seen, refresh 49.956 ms; VSync off: median -1.00 ms over 0 presents; composition mode composed; exclusive mode 1600x1200 at 60 Hz
4c exclusive top-level without the latency object and without tearing: made; VSync on: Present to screen median 99.53 ms, mean 96.79 ms, 66 presents seen, refresh 66.596 ms; VSync off: median 116.09 ms over 32 presents; composition mode composed; exclusive mode 1600x1200 at 60 Hz
5 exclusive child: FAIL (exclusive fullscreen failed (0x887a0001))
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: no
summary: exclusive on the child window: FAIL, straight to the screen: no
summary: exclusive on the top-level window without the latency object: PASS, straight to the screen: no
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no
RESULT: done
```

### Earlier outputs (the first version of the probe, no display argument; same display)
Run 1:
```
adapter 0: AMD Radeon RX 7900 XTX; primary display 1600x1200; tearing allowed: yes
1 window: made; VSync on: Present to screen median 33.23 ms, mean 33.18 ms, 180 presents seen, refresh 16.655 ms; VSync off: median 16.80 ms over 4133 presents; composition mode composed
2 child fullscreen: made; VSync on: Present to screen median 33.22 ms, mean 33.16 ms, 180 presents seen, refresh 16.659 ms; VSync off: median 16.72 ms over 7077 presents; composition mode composed
3 top-level fullscreen: made; VSync on: Present to screen median 49.79 ms, mean 49.74 ms, 179 presents seen, refresh 16.657 ms; VSync off: median 33.44 ms over 4665 presents; composition mode composed
Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. Starting in 5 s.
4 exclusive top-level: FAIL (exclusive fullscreen failed (0x887a0001))
5 exclusive child: FAIL (exclusive fullscreen failed (0x887a0001))
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: no
summary: exclusive on the child window: FAIL, straight to the screen: no
RESULT: done
```
Run 2:
```
adapter 0: AMD Radeon RX 7900 XTX; primary display 1600x1200; tearing allowed: yes
1 window: made; VSync on: Present to screen median 33.23 ms, mean 33.18 ms, 180 presents seen, refresh 16.657 ms; VSync off: median 16.78 ms over 5328 presents; composition mode composed
2 child fullscreen: made; VSync on: Present to screen median 33.23 ms, mean 33.22 ms, 180 presents seen, refresh 16.655 ms; VSync off: median 16.74 ms over 7207 presents; composition mode composed
3 top-level fullscreen: made; VSync on: Present to screen median 33.23 ms, mean 33.22 ms, 180 presents seen, refresh 16.656 ms; VSync off: median 16.73 ms over 7214 presents; composition mode composed
Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. Starting in 5 s.
4 exclusive top-level: FAIL (exclusive fullscreen failed (0x887a0001))
5 exclusive child: FAIL (exclusive fullscreen failed (0x887a0001))
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: no
summary: exclusive on the child window: FAIL, straight to the screen: no
RESULT: done
```

## Display 2 (the next display, 1680x1260)

### Summary (run 1, run 2: identical except where marked)
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: no
summary: exclusive on the child window: FAIL, straight to the screen: no
summary: exclusive on the top-level window without the latency object: FAIL, straight to the screen: no   (run 1; PASS in run 2)
summary: exclusive on the top-level window without the latency object: PASS, straight to the screen: no   (run 2)
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no

Unsteady: this display behaved very unevenly. In both runs the fullscreen setups 2 and 3 got only 14 to 74 presents in a second and
only 23 to 34 presents seen in 3 s (refresh between presents 83 to 117 ms, that is 9 to 12 presents a second), while the 640x400
window (setup 1) on the same display reached 180 presents; setup 1's own median was 33.25 ms in run 1 and 49.83 ms in run 2. Run 1's 4b lost
exclusive fullscreen during the measurement and its 4c saw no presents at all; in run 2 both worked. Exclusive worked at 1680x1260 and
42 Hz (one refresh 23.8 ms): median Present to screen 47.4 ms (2 refreshes), 122 presents in 3 s, so it ran at the display's rate; VSync-off presents in 4c ran at 6081 a second.

### What it means for plan 18 (display 2)
- `kChildFullscreenFlipsDirectly` = false (line 1: no): the child fullscreen is composed, and slow (83 ms between presents seen, about
  12 a second, in both runs) on this display. Setup 3 (top-level borderless) is composed and as slow (line 2: no). The slow rate is not
  the swap chain's make-up (the 640x400 window on the same display runs at 60 per second); it appears when the swap chain covers the whole
  display, which on this display is the path with the larger surface or the display's slower link. Not investigated further.
- `kChildCanBeExclusive` = false (line 4: FAIL): as on display 1, `SetFullscreenState(TRUE)` fails with 0x887a0001 with the
  waitable object (top-level and child), and succeeds without it (top-level only).
- Exclusive without the waitable object ran at the display's own mode (42 Hz) and its Present to screen was 2 refreshes of that mode
  (47.4 ms), which is not below the windowed baseline in the probe's sense (33.2 to 49.8 ms, depending on the run; "no" in both).
  So here too no setup is flipped straight to the screen.
- The paths (decision 2) are as on display 1.
- Gate (task 1, step 7): neither line 1 nor line 2 says yes on either display.

### Complete output, run 1 (`fullscreen_probe.exe 2`)
```
adapter 0: AMD Radeon RX 7900 XTX; display 2 (\\.\DISPLAY1) 1680x1260; tearing allowed: yes
monitors (EnumDisplayMonitors order):
  1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260 (1680x1260)
      display device string: AMD Radeon RX 7900 XTX (state flags 0x08000001, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\RTK640E\{4d36e96e-e325-11ce-bfc1-08002be10318}\0002)
  2 (primary): \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200 (1600x1200)
      display device string: AMD Radeon RX 7900 XTX (state flags 0x00000005, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\DSC103C\{4d36e96e-e325-11ce-bfc1-08002be10318}\0007)
DXGI adapters:
  adapter 0: AMD Radeon RX 7900 XTX (vendor 0x1002, device 0x744c, flags 0x0)
    output 0: \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200, attached: yes
    output 1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260, attached: yes
  adapter 1: AMD Radeon(TM) Graphics (vendor 0x1002, device 0x13c0, flags 0x0)
  adapter 2: Microsoft Basic Render Driver (vendor 0x1414, device 0x008c, flags 0x2)
the chosen display (\\.\DISPLAY1) is output 1 of adapter 0
1 window: made; VSync on: Present to screen median 33.25 ms, mean 33.16 ms, 180 presents seen, refresh 16.652 ms; VSync off: median 16.72 ms over 7683 presents; composition mode composed
2 child fullscreen: made; VSync on: Present to screen median 116.50 ms, mean 124.78 ms, 34 presents seen, refresh 83.252 ms; VSync off: median 69.10 ms over 74 presents; composition mode composed
3 top-level fullscreen: made; VSync on: Present to screen median 99.78 ms, mean 92.06 ms, 24 presents seen, refresh 116.640 ms; VSync off: median 68.96 ms over 29 presents; composition mode composed
Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. Starting in 5 s.
4 exclusive top-level: FAIL (exclusive fullscreen failed (0x887a0001))
4b exclusive top-level without the latency object: exclusive fullscreen was lost during the measurement; VSync on: Present to screen median 47.43 ms, mean 49.67 ms, 53 presents seen, refresh 23.842 ms; VSync off: median -1.00 ms over 0 presents; composition mode composed; exclusive mode 1680x1260 at 42 Hz
4c exclusive top-level without the latency object and without tearing: made; VSync on: Present to screen median -1.00 ms, mean -1.00 ms, 0 presents seen, refresh -1.000 ms; VSync off: median -1.00 ms over 1 presents; composition mode composed; exclusive mode 1680x1260 at 42 Hz
5 exclusive child: FAIL (exclusive fullscreen failed (0x887a0001))
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: no
summary: exclusive on the child window: FAIL, straight to the screen: no
summary: exclusive on the top-level window without the latency object: FAIL, straight to the screen: no
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no
RESULT: done
```

### Complete output, run 2 (`fullscreen_probe.exe 2`)
```
adapter 0: AMD Radeon RX 7900 XTX; display 2 (\\.\DISPLAY1) 1680x1260; tearing allowed: yes
monitors (EnumDisplayMonitors order):
  1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260 (1680x1260)
      display device string: AMD Radeon RX 7900 XTX (state flags 0x08000001, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\RTK640E\{4d36e96e-e325-11ce-bfc1-08002be10318}\0002)
  2 (primary): \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200 (1600x1200)
      display device string: AMD Radeon RX 7900 XTX (state flags 0x00000005, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\DSC103C\{4d36e96e-e325-11ce-bfc1-08002be10318}\0007)
DXGI adapters:
  adapter 0: AMD Radeon RX 7900 XTX (vendor 0x1002, device 0x744c, flags 0x0)
    output 0: \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200, attached: yes
    output 1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260, attached: yes
  adapter 1: AMD Radeon(TM) Graphics (vendor 0x1002, device 0x13c0, flags 0x0)
  adapter 2: Microsoft Basic Render Driver (vendor 0x1414, device 0x008c, flags 0x2)
the chosen display (\\.\DISPLAY1) is output 1 of adapter 0
1 window: made; VSync on: Present to screen median 49.83 ms, mean 49.79 ms, 179 presents seen, refresh 16.656 ms; VSync off: median 33.38 ms over 6228 presents; composition mode composed
2 child fullscreen: made; VSync on: Present to screen median 99.78 ms, mean 109.07 ms, 28 presents seen, refresh 83.297 ms; VSync off: median 104.48 ms over 16 presents; composition mode composed
3 top-level fullscreen: made; VSync on: Present to screen median 83.15 ms, mean 87.69 ms, 23 presents seen, refresh 83.309 ms; VSync off: median 116.41 ms over 14 presents; composition mode composed
Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. Starting in 5 s.
4 exclusive top-level: FAIL (exclusive fullscreen failed (0x887a0001))
4b exclusive top-level without the latency object: made; VSync on: Present to screen median 47.42 ms, mean 48.17 ms, 122 presents seen, refresh 23.825 ms; VSync off: median -1.00 ms over 0 presents; composition mode composed; exclusive mode 1680x1260 at 42 Hz
4c exclusive top-level without the latency object and without tearing: made; VSync on: Present to screen median 47.46 ms, mean 48.30 ms, 122 presents seen, refresh 23.826 ms; VSync off: median -11.48 ms over 6081 presents; composition mode composed; exclusive mode 1680x1260 at 42 Hz
5 exclusive child: FAIL (exclusive fullscreen failed (0x887a0001))
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: no
summary: exclusive on the child window: FAIL, straight to the screen: no
summary: exclusive on the top-level window without the latency object: PASS, straight to the screen: no
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no
RESULT: done
```
