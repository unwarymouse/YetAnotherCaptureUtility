# Fullscreen probe results

Date: 2026-11-21. Windows 10 build 19045, one Direct3D 11 device on DXGI adapter 0 (`AMD Radeon RX 7900 XTX`), tearing allowed. Probe:
`tools/fullscreen_probe` (plan 18, task 1), run as `build\app\tools\fullscreen_probe\RelWithDebInfo\fullscreen_probe.exe [display]`
(1 = the primary display, the default; 2 = the first display that is not the primary one, the program's rule for "display 2"). The
outputs below are from the final version of the probe: one run on display 1 and two runs on display 2. Outputs of two earlier versions of
the probe (without the activated setups) are in the git history of this file (commits 3b5ac0d and 3b65297); they are not used below.

What the probe measures: for each setup a swap chain as the program makes it (flip discard, 3 BGRA buffers, frame-latency object at
latency 1, tearing allowed) presents for 3 s with VSync, then 1 s with VSync off. "Straight to the screen" is plan 18 decision 1's rule:
the median Present-to-screen time with VSync at least 0.7 refresh (of setup 1) below setup 1's. A line says "not measurable" when the
setup was not made or fewer than 60 presents were seen (in it or in setup 1). The media statistics (`IDXGISwapChainMedia`) are printed for
information only; no verdict uses them.

Setups: 1 a 640x400 window on the display (the baseline); 2 a borderless window covering the display with a child covering it, the swap
chain on the child (today's fullscreen), not activated; 2b the same with the window activated and in the foreground (the probe prints
whether it was); 3 a borderless window covering the display, the swap chain on it, not activated; 3b the same, activated; 3c 3b with
`DXGI_SCALING_NONE`; 4 exclusive fullscreen on that window; 4b 4 without the frame-latency object; 4c 4b without the tearing flag; 5
exclusive fullscreen on a child window.

Where the displays are (from the probe's diagnostics; both are outputs of adapter 0, so neither is an indirect display):
- Display 1 (primary), `\\.\DISPLAY2`, 1600x1200 at 60 Hz, at 0,0: output 0 of adapter 0; monitor id `DSC103C`.
- Display 2, `\\.\DISPLAY1`, 1680x1260 at 42 Hz, at 1600,0: output 1 of adapter 0; monitor id `RTK640E`.

## Display 1 (the primary display)

### Summary (one run)
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: not measurable
summary: exclusive on the child window: FAIL, straight to the screen: not measurable
summary: exclusive on the top-level window without the latency object: FAIL, straight to the screen: not measurable
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: not measurable
summary: child fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, scaling none, straight to the screen: no

### What it means for plan 18 (display 1; from this run's lines only)
- Borderless fullscreen is not straight to the screen on this display in any variant measured: setup 2 (today's), 2b (activated), 3
  (top-level), 3b (activated top-level) and 3c (activated, scaling none) all have a median Present to screen of 33.2 ms (2 refreshes of
  16.65 ms), the same as the window's 33.24 ms, except 3c with 49.7 ms. Activating the window and bringing it to the foreground
  changed nothing (the probe reported the window in the foreground each time), so with this evidence the taskbar overlapping a
  never-activated window is not what keeps them from being flipped straight to the screen on this display.
- `kChildFullscreenFlipsDirectly` = false (line 1: no). `kChildCanBeExclusive` = false (line 4: FAIL).
- Exclusive: with the program's swap chain (the latency object) the exclusive request failed on both the top-level and the child window,
  with 0x887a0001 (DXGI_ERROR_INVALID_CALL; the probe's one error line does not say whether SetFullscreenState or ResizeBuffers returned
  it). Without the latency object the result in this run was indeterminate: 4b was made but exclusive fullscreen was lost during
  the measurement (29 presents seen), and 4c was made with 0 presents seen. So whether exclusive fullscreen would be straight to
  the screen on this display is not answered by this run; both lines say "not measurable".
- Which path each type takes (decision 2): Borderless: `!kChildFullscreenFlipsDirectly` is true, so the output moves to the
  `FullscreenOutput` window, but 3 and 3b show that window is not straight to the screen either, so the move gains nothing on this
  display. Exclusive: `!kChildCanBeExclusive` is true, so it would use the `FullscreenOutput` window; with the program's swap chain the
  request fails here, and what an exclusive chain without the latency object would give is indeterminate here.
- Media statistics (informational): every made setup reported composition mode 0 (composed); the exclusive 4b and 4c reported PresentCount 0.
- Gate (task 1, step 7): neither line 1 nor line 2 says yes.

### Complete output (`fullscreen_probe.exe 1`)
```
adapter 0: AMD Radeon RX 7900 XTX; display 1 (\\.\DISPLAY2) 1600x1200; tearing allowed: yes
monitors (EnumDisplayMonitors order):
  1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260 (1680x1260)
      current desktop mode: 1680x1260 at 42 Hz
      display device string: AMD Radeon RX 7900 XTX (state flags 0x08000001, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\RTK640E\{4d36e96e-e325-11ce-bfc1-08002be10318}\0002)
  2 (primary): \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200 (1600x1200)
      current desktop mode (the chosen display): 1600x1200 at 60 Hz
      display device string: AMD Radeon RX 7900 XTX (state flags 0x00000005, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\DSC103C\{4d36e96e-e325-11ce-bfc1-08002be10318}\0007)
DXGI adapters:
  adapter 0: AMD Radeon RX 7900 XTX (vendor 0x1002, device 0x744c, flags 0x0)
    output 0: \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200, attached: yes
    output 1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260, attached: yes
  adapter 1: AMD Radeon(TM) Graphics (vendor 0x1002, device 0x13c0, flags 0x0)
  adapter 2: Microsoft Basic Render Driver (vendor 0x1414, device 0x008c, flags 0x2)
the chosen display (\\.\DISPLAY2) is output 0 of adapter 0
1 window: made; VSync on: Present to screen median 33.24 ms, mean 33.18 ms, 180 presents seen, refresh 16.653 ms; VSync off: median 16.74 ms over 6628 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 180, GetFrameStatisticsMedia 0x00000000
2 child fullscreen: made; VSync on: Present to screen median 33.24 ms, mean 33.22 ms, 180 presents seen, refresh 16.649 ms; VSync off: median 16.69 ms over 9710 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 180, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
2b child fullscreen, activated: made; VSync on: Present to screen median 33.24 ms, mean 33.24 ms, 179 presents seen, refresh 16.659 ms; VSync off: median 16.71 ms over 8080 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 179, GetFrameStatisticsMedia 0x00000000
3 top-level fullscreen: made; VSync on: Present to screen median 33.24 ms, mean 33.18 ms, 180 presents seen, refresh 16.657 ms; VSync off: median 16.69 ms over 8962 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 180, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
3b top-level fullscreen, activated: made; VSync on: Present to screen median 33.24 ms, mean 33.16 ms, 180 presents seen, refresh 16.653 ms; VSync off: median 16.72 ms over 8352 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 180, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
3c top-level fullscreen, activated, scaling none: made; VSync on: Present to screen median 49.71 ms, mean 43.66 ms, 175 presents seen, refresh 16.665 ms; VSync off: median 33.37 ms over 7665 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 175, GetFrameStatisticsMedia 0x00000000
Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. Starting in 5 s.
  (the window is activated; in the foreground: yes)
4 exclusive top-level: FAIL (exclusive fullscreen failed (0x887a0001))
  (the window is activated; in the foreground: yes)
4b exclusive top-level without the latency object: exclusive fullscreen was lost during the measurement; VSync on: Present to screen median 81.24 ms, mean 80.74 ms, 29 presents seen, refresh 33.324 ms; VSync off: median -1.00 ms over 0 presents; exclusive mode 1600x1200 at 60 Hz; media statistics (informational): CompositionMode 0 (composed), PresentCount 0, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
4c exclusive top-level without the latency object and without tearing: made; VSync on: Present to screen median -1.00 ms, mean -1.00 ms, 0 presents seen, refresh -1.000 ms; VSync off: median -1.00 ms over 1 presents; exclusive mode 1600x1200 at 60 Hz; media statistics (informational): CompositionMode 0 (composed), PresentCount 0, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
5 exclusive child: FAIL (exclusive fullscreen failed (0x887a0001))
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: not measurable
summary: exclusive on the child window: FAIL, straight to the screen: not measurable
summary: exclusive on the top-level window without the latency object: FAIL, straight to the screen: not measurable
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: not measurable
summary: child fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, scaling none, straight to the screen: no
RESULT: done
```

## Display 2 (the next display)

### Summary, run 1
summary: child fullscreen straight to the screen: not measurable
summary: top-level fullscreen straight to the screen: not measurable
summary: exclusive on the top-level window: FAIL, straight to the screen: not measurable
summary: exclusive on the child window: FAIL, straight to the screen: not measurable
summary: exclusive on the top-level window without the latency object: PASS, straight to the screen: no
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no
summary: child fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, scaling none, straight to the screen: no

### Summary, run 2
summary: child fullscreen straight to the screen: not measurable
summary: top-level fullscreen straight to the screen: not measurable
summary: exclusive on the top-level window: FAIL, straight to the screen: not measurable
summary: exclusive on the child window: FAIL, straight to the screen: not measurable
summary: exclusive on the top-level window without the latency object: PASS, straight to the screen: no
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no
summary: child fullscreen, activated, straight to the screen: not measurable
summary: top-level fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, scaling none, straight to the screen: not measurable

Unsteady: the activated lines differ between the runs (2b: no in run 1 and not measurable in run 2; 3c the same), and the baseline's
median was 49.83 ms in run 1 and 33.24 ms in run 2.

### Indeterminate results on display 2
On this display the swap chains covering the whole display got very few presents seen in 3 s: setup 2 had 35 and 27, setup 3 had 24 and
24 (below the 60 needed), against 180 for the 640x400 window. The activated setups got more but still fewer than 180: 2b 88 and 34, 3b 85
and 67, 3c 69 and 36. Wherever fewer than 60 were seen the line says "not measurable", and those results say nothing about whether the
setup is straight to the screen: setup 2 and 3 in both runs, 2b and 3c in run 2. The cause of the low present rate was not found; the
window of 640x400 on the same display runs at 60 presents a second. The results that are measurable are all "no".

### What it means for plan 18 (display 2; from these runs' lines only)
- `kChildFullscreenFlipsDirectly`: line 1 is "not measurable" in both runs, so this display does not give a yes or a no for today's
  fullscreen. The activated child (2b) is "no" in run 1 and "not measurable" in run 2. No measured setup is straight to the screen. The
  taskbar-overlap suspect is not answered on this display, because the unactivated setups were not measurable here.
- `kChildCanBeExclusive` = false (line 4: FAIL, not measurable): with the latency object the exclusive request failed on both windows
  with 0x887a0001 in both runs.
- Exclusive without the latency object (4b, 4c) was made in both runs, at 1680x1260 and 42 Hz, with 113 to 123 presents seen and a
  median Present to screen of 47.4 ms (2 refreshes of that mode's 23.8 ms). The verdict is "no" in both runs: 47.4 ms is not below the
  baseline's 33.24 ms or 49.83 ms minus 0.7 of its 16.66 ms refresh. The baseline's refresh and the exclusive mode's differ, so the
  comparison in milliseconds is only as good as the baseline; in refreshes the exclusive run is 2.
- Which path each type takes (decision 2) is as on display 1.
- Media statistics (informational): every setup reported composition mode 0 (composed).
- Gate (task 1, step 7): neither line 1 nor line 2 says yes on this display (both are "not measurable"), and no activated or exclusive
  variant says yes.

### Complete output, run 1 (`fullscreen_probe.exe 2`)
```
adapter 0: AMD Radeon RX 7900 XTX; display 2 (\\.\DISPLAY1) 1680x1260; tearing allowed: yes
monitors (EnumDisplayMonitors order):
  1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260 (1680x1260)
      current desktop mode (the chosen display): 1680x1260 at 42 Hz
      display device string: AMD Radeon RX 7900 XTX (state flags 0x08000001, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\RTK640E\{4d36e96e-e325-11ce-bfc1-08002be10318}\0002)
  2 (primary): \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200 (1600x1200)
      current desktop mode: 1600x1200 at 60 Hz
      display device string: AMD Radeon RX 7900 XTX (state flags 0x00000005, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\DSC103C\{4d36e96e-e325-11ce-bfc1-08002be10318}\0007)
DXGI adapters:
  adapter 0: AMD Radeon RX 7900 XTX (vendor 0x1002, device 0x744c, flags 0x0)
    output 0: \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200, attached: yes
    output 1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260, attached: yes
  adapter 1: AMD Radeon(TM) Graphics (vendor 0x1002, device 0x13c0, flags 0x0)
  adapter 2: Microsoft Basic Render Driver (vendor 0x1414, device 0x008c, flags 0x2)
the chosen display (\\.\DISPLAY1) is output 1 of adapter 0
1 window: made; VSync on: Present to screen median 49.83 ms, mean 49.78 ms, 179 presents seen, refresh 16.660 ms; VSync off: median 33.39 ms over 7188 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 179, GetFrameStatisticsMedia 0x00000000
2 child fullscreen: made; VSync on: Present to screen median 116.50 ms, mean 129.75 ms, 35 presents seen, refresh 83.269 ms; VSync off: median 69.19 ms over 103 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 39, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
2b child fullscreen, activated: made; VSync on: Present to screen median 49.88 ms, mean 56.13 ms, 88 presents seen, refresh 16.834 ms; VSync off: median 66.34 ms over 51 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 107, GetFrameStatisticsMedia 0x00000000
3 top-level fullscreen: made; VSync on: Present to screen median 83.12 ms, mean 86.77 ms, 24 presents seen, refresh 116.628 ms; VSync off: median 104.63 ms over 16 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 45, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
3b top-level fullscreen, activated: made; VSync on: Present to screen median 49.87 ms, mean 60.52 ms, 85 presents seen, refresh 16.871 ms; VSync off: median 75.63 ms over 36 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 102, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
3c top-level fullscreen, activated, scaling none: made; VSync on: Present to screen median 66.45 ms, mean 70.26 ms, 69 presents seen, refresh 33.446 ms; VSync off: median 79.74 ms over 22 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 99, GetFrameStatisticsMedia 0x00000000
Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. Starting in 5 s.
  (the window is activated; in the foreground: yes)
4 exclusive top-level: FAIL (exclusive fullscreen failed (0x887a0001))
  (the window is activated; in the foreground: yes)
4b exclusive top-level without the latency object: made; VSync on: Present to screen median 47.43 ms, mean 48.41 ms, 122 presents seen, refresh 23.820 ms; VSync off: median -1.00 ms over 0 presents; exclusive mode 1680x1260 at 42 Hz; media statistics (informational): CompositionMode 0 (composed), PresentCount 124, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
4c exclusive top-level without the latency object and without tearing: made; VSync on: Present to screen median 47.44 ms, mean 52.61 ms, 113 presents seen, refresh 23.825 ms; VSync off: median -11.69 ms over 5767 presents; exclusive mode 1680x1260 at 42 Hz; media statistics (informational): CompositionMode 0 (composed), PresentCount 114, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
5 exclusive child: FAIL (exclusive fullscreen failed (0x887a0001))
summary: child fullscreen straight to the screen: not measurable
summary: top-level fullscreen straight to the screen: not measurable
summary: exclusive on the top-level window: FAIL, straight to the screen: not measurable
summary: exclusive on the child window: FAIL, straight to the screen: not measurable
summary: exclusive on the top-level window without the latency object: PASS, straight to the screen: no
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no
summary: child fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, scaling none, straight to the screen: no
RESULT: done
```

### Complete output, run 2 (`fullscreen_probe.exe 2`)
```
adapter 0: AMD Radeon RX 7900 XTX; display 2 (\\.\DISPLAY1) 1680x1260; tearing allowed: yes
monitors (EnumDisplayMonitors order):
  1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260 (1680x1260)
      current desktop mode (the chosen display): 1680x1260 at 42 Hz
      display device string: AMD Radeon RX 7900 XTX (state flags 0x08000001, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\RTK640E\{4d36e96e-e325-11ce-bfc1-08002be10318}\0002)
  2 (primary): \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200 (1600x1200)
      current desktop mode: 1600x1200 at 60 Hz
      display device string: AMD Radeon RX 7900 XTX (state flags 0x00000005, id PCI\VEN_1002&DEV_744C&SUBSYS_79011EAE&REV_C8)
      monitor string: Generic PnP Monitor (id MONITOR\DSC103C\{4d36e96e-e325-11ce-bfc1-08002be10318}\0007)
DXGI adapters:
  adapter 0: AMD Radeon RX 7900 XTX (vendor 0x1002, device 0x744c, flags 0x0)
    output 0: \\.\DISPLAY2, desktop rectangle 0,0 to 1600,1200, attached: yes
    output 1: \\.\DISPLAY1, desktop rectangle 1600,0 to 3280,1260, attached: yes
  adapter 1: AMD Radeon(TM) Graphics (vendor 0x1002, device 0x13c0, flags 0x0)
  adapter 2: Microsoft Basic Render Driver (vendor 0x1414, device 0x008c, flags 0x2)
the chosen display (\\.\DISPLAY1) is output 1 of adapter 0
1 window: made; VSync on: Present to screen median 33.24 ms, mean 33.18 ms, 180 presents seen, refresh 16.655 ms; VSync off: median 16.72 ms over 8117 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 180, GetFrameStatisticsMedia 0x00000000
2 child fullscreen: made; VSync on: Present to screen median 99.78 ms, mean 105.14 ms, 27 presents seen, refresh 133.211 ms; VSync off: median 109.37 ms over 14 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 43, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
2b child fullscreen, activated: made; VSync on: Present to screen median 74.96 ms, mean 83.87 ms, 34 presents seen, refresh 49.970 ms; VSync off: median 96.21 ms over 16 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 57, GetFrameStatisticsMedia 0x00000000
3 top-level fullscreen: made; VSync on: Present to screen median 83.15 ms, mean 87.45 ms, 24 presents seen, refresh 133.231 ms; VSync off: median 95.66 ms over 16 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 45, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
3b top-level fullscreen, activated: made; VSync on: Present to screen median 49.88 ms, mean 55.26 ms, 67 presents seen, refresh 16.829 ms; VSync off: median 104.43 ms over 16 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 76, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
3c top-level fullscreen, activated, scaling none: made; VSync on: Present to screen median 83.19 ms, mean 88.08 ms, 36 presents seen, refresh 66.538 ms; VSync off: median 68.16 ms over 80 presents; media statistics (informational): CompositionMode 0 (composed), PresentCount 58, GetFrameStatisticsMedia 0x00000000
Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. Starting in 5 s.
  (the window is activated; in the foreground: yes)
4 exclusive top-level: FAIL (exclusive fullscreen failed (0x887a0001))
  (the window is activated; in the foreground: yes)
4b exclusive top-level without the latency object: made; VSync on: Present to screen median 47.43 ms, mean 48.21 ms, 122 presents seen, refresh 23.835 ms; VSync off: median -1.00 ms over 0 presents; exclusive mode 1680x1260 at 42 Hz; media statistics (informational): CompositionMode 0 (composed), PresentCount 124, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
4c exclusive top-level without the latency object and without tearing: made; VSync on: Present to screen median 47.41 ms, mean 48.28 ms, 123 presents seen, refresh 23.831 ms; VSync off: median -11.37 ms over 2895 presents; exclusive mode 1680x1260 at 42 Hz; media statistics (informational): CompositionMode 0 (composed), PresentCount 125, GetFrameStatisticsMedia 0x00000000
  (the window is activated; in the foreground: yes)
5 exclusive child: FAIL (exclusive fullscreen failed (0x887a0001))
summary: child fullscreen straight to the screen: not measurable
summary: top-level fullscreen straight to the screen: not measurable
summary: exclusive on the top-level window: FAIL, straight to the screen: not measurable
summary: exclusive on the child window: FAIL, straight to the screen: not measurable
summary: exclusive on the top-level window without the latency object: PASS, straight to the screen: no
summary: exclusive on the top-level window without the latency object and without tearing: PASS, straight to the screen: no
summary: child fullscreen, activated, straight to the screen: not measurable
summary: top-level fullscreen, activated, straight to the screen: no
summary: top-level fullscreen, activated, scaling none, straight to the screen: not measurable
RESULT: done
```

## Notes on the probe itself
- Two mistakes of the probe were fixed on the way, without changing what is measured or the rule: a failed exclusive attempt now resets the
  swap chain and flushes the context before the next setup, and a window that is meant to be activated is brought to the foreground with
  a tap of the Alt key (Windows refuses `SetForegroundWindow` otherwise now and then); the probe reports whether the window got the
  foreground. Tried by hand, not recorded in any output kept here: before the foreground fix, 4b failed now and then with 0x887a0022; in
  one hand run with a debug print, the 0x887a0001 of the exclusive request came from `SetFullscreenState` itself (on the top-level
  window as well as the child), and without the latency object `SetFullscreenState` succeeded on the top-level window.
- 4b with the tearing flag showed 0 VSync-off presents (display 2's outputs; display 1's earlier outputs are in the git history), which
  is why 4c exists; the reason (tearing presents not accepted in exclusive fullscreen) is a guess, not measured.
