# Fullscreen probe results

Date: 2026-11-21. `adapter 0: AMD Radeon RX 7900 XTX; primary display 1600x1200; tearing allowed: yes` (Windows 10 build 19045). Probe:
`tools/fullscreen_probe` (plan 18, task 1), run as `build\app\tools\fullscreen_probe\RelWithDebInfo\fullscreen_probe.exe` twice from a
quiet desktop. Both runs gave the same four summary lines. One figure was unsteady: setup 3's median Present to screen was 49.79 ms in
run 1 and 33.23 ms in run 2 (the rest were within 0.1 ms between runs); the setup stays "composed" either way.

## Summary
summary: child fullscreen straight to the screen: no
summary: top-level fullscreen straight to the screen: no
summary: exclusive on the top-level window: FAIL, straight to the screen: no
summary: exclusive on the child window: FAIL, straight to the screen: no

## What it means for plan 18
- `kChildFullscreenFlipsDirectly` = false (line 1: no). Today's fullscreen (the swap chain on the picture's child window) is composed:
  its median Present to screen is 33.2 ms, the same as the 640x360 window's (2 refreshes at 16.66 ms), and the media statistics say
  "composed".
- `kChildCanBeExclusive` = false (line 4: FAIL).
- Setup 3 (the swap chain on the borderless top-level window covering the display) is also composed (line 2: no), in both runs. A
  separate trial with that window activated and in the foreground gave the same: 33.23 ms median, "composed". So moving the output to a
  top-level window does not remove Windows' composition on this PC, with the swap chain as the program makes it (flip discard, 3 buffers,
  frame-latency waitable object at 1, tearing allowed).
- Exclusive fullscreen failed on both windows: `SetFullscreenState(TRUE)` itself returned 0x887a0001 (DXGI_ERROR_INVALID_CALL), on the
  top-level window as well as the child. A trial without the frame-latency waitable flag (`DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT`)
  let `SetFullscreenState(TRUE)` succeed on the top-level window (not on the child, which still returned 0x887a0001); the same
  trial with the flag and the tearing flag left out, or with the latency object fetched before the call, still failed. So on this PC
  an exclusive swap chain cannot carry the frame-latency waitable object. The trial's presents were not throttled, so it measured
  nothing useful, and its figures are not part of this note.
- Which path each type takes (decision 2): Borderless: `!kChildFullscreenFlipsDirectly` is true, so the output moves to the
  `FullscreenOutput` window. But setup 3 shows that window is composed too, so the move gains nothing here. Exclusive:
  `!kChildCanBeExclusive` is true, so it would also use the `FullscreenOutput` window, where exclusive fails with the program's
  swap chain (the waitable object); it would need a swap chain without that flag.
- Gate (task 1, step 7): neither line 1 nor line 2 says yes, so plan 18 stops after task 1 and the owner decides whether Driver mode
  alone is built.

## Composition modes seen
Every setup that was made reported "composed" (`IDXGISwapChainMedia`), in both runs: setups 1, 2 and 3. Setups 4 and 5 were not made.
Without composition the mode would be expected to differ; none did.

## Complete output, run 1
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

## Complete output, run 2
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
