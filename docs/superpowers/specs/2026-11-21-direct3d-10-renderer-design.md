# Direct3D 10 renderer: design

Date: 2026-11-21. Plan 19, the last of the renderer order the owner chose on 2026-11-20 (plan 16 Direct3D 12, merged; plan 17
dropped; plan 18 Driver frame generation, merged). From the original design (`2026-11-14-yavcu-design.md`: "a choice of Direct3D 10,
11 or 12") and plan 16's design (`2026-11-21-direct3d-12-renderer-design.md`: approach B, "Direct3D 10 output: today's code draws the
finished frame, and a Direct3D 10 swap chain presents it").

Decisions of the owner (2026-11-21): the design below (both parts approved); no separate probe (the self-test entry on Direct3D 10
exercises the device on the owner's card).

## What the owner gets
- **Video > Renderer** gains `Direct3D 1&0` (object name `renderer10`) as its first entry, above `Direct3D 1&1` and `Direct3D 1&2`
  (access keys 0, 1, 2). `[video] renderer=d3d10`; the warning for a bad value lists `d3d10, d3d11 or d3d12`. The Renderer status
  field reads `Direct3D 10`; the switch message `Renderer: Direct3D 10`.
- **Everything works on Direct3D 10**: scaling filters, AMD x2, x3, x4, Adaptive, crop, Keep Aspect Ratio, VSync and tearing,
  the frame rate limit, screenshots, the display figures. The processing stays on a Direct3D 11 device; Direct3D 10 only presents the
  finished picture, at the cost of one copy of it per present.
- **Driver mode on Direct3D 10**: AMD Fluid Motion Frames does not support Direct3D 10. While Direct3D 10 is in use, driver presents
  are not turned on, the frame generation field reads `Driver: not on Direct3D 10`, and the Driver entry's status tip reads `AMD
  Fluid Motion Frames does not work with Direct3D 10. Choose Direct3D 11 or 12 in Video > Renderer to use it.`
- **Fallback**: if Direct3D 10 cannot start, Direct3D 11 is used, with the once-per-run box worded for the renderer that failed:
  `Direct3D 10 could not be used, so the picture is drawn with Direct3D 11.\n\nReason: <reason>\n\nThe program tries Direct3D 10 again
  at the next start, or when you choose it again in Video > Renderer.` (Direct3D 12's text unchanged.) The box title becomes
  `Direct3D 10 not used` / `Direct3D 12 not used`. The log line: `Direct3D 10 could not be used; the output uses Direct3D 11. Reason:
  <reason>` (and the same for 12).
- **Switching** as with Direct3D 12: at once, the message names the renderer in use, the preview follows.

## How it works
- `src/output/d3d10_output_device.{h,cpp}`: `D3D10OutputDevice : IOutputDevice`.
  - `create`: the Direct3D 11 device exactly as `D3D11OutputDevice` makes it (adapter 0, 11.1/11.0, BGRA, multithread protection);
    a Direct3D 10.1 device on the same adapter (`D3D10CreateDevice1`, feature level 10.1, BGRA support); the flip-model swap chain
    created on the Direct3D 10.1 device with the same description as the others (flip discard, 3 BGRA buffers, the tearing and
    frame-latency flags, latency 1, Alt+Enter off); a Direct3D 11 texture of the back buffer's size (BGRA, render target and shader
    resource, `D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX`) with its render target view, opened on the Direct3D 10.1 device through its
    shared handle (`IDXGIResource::GetSharedHandle`, `ID3D10Device1::OpenSharedResource`), with both keyed mutexes.
  - `beginFrame`: the Direct3D 11 side takes key 0 (`AcquireSync(0, INFINITE)` is not used: a timeout of 1000 ms, a failure ends the
    frame); `backBuffer()` / `target()` are the shared texture and its view.
  - `present(sync, flags)`: Direct3D 11 `ReleaseSync(1)` and `Flush`; Direct3D 10 `AcquireSync(1, 1000)`, `CopyResource` into the
    swap chain's buffer 0, `ReleaseSync(0)`; `swap->Present(sync, flags)`.
  - `resize`: the shared texture and its views are released and made again at the new size, and the swap chain's buffers resized.
  - `release`: the Direct3D 10 side (its opened texture, the swap chain, ClearState and Flush, the device) before the Direct3D 11 side.
  - `openShared`, `beginShared`, `endShared`: as `D3D11OutputDevice` (the capture's frames open on the Direct3D 11 device).
  - `renderer()`: `Renderer::D3D10`.
- `core/renderer`: `Renderer { D3D11, D3D12, D3D10 }` (D3D10 added last, so the existing values keep their numbers), `d3d10`, `Direct3D 10`; `RendererFallbackNoticeText(Renderer,
  reason)` and `RendererFallbackNoticeTitle(Renderer)` take the renderer that failed; the parse warning text in settings lists the
  three values.
- The presenter: `wanted_ == D3D10` makes a `D3D10OutputDevice`, with the same fallback path as Direct3D 12 (its failure at create,
  or at adopt, falls back to Direct3D 11; `failRendererForCheck(Device)` applies to it too). The frames-failure rule of plan 16
  (decision 2) applies only to Direct3D 12 (Direct3D 10 opens the frames on Direct3D 11). The stage's fallback relay and log line name
  the renderer that was asked for.
- The windows: the Renderer submenu's third entry; `updateDriverPresent` requires the renderer in use to be Direct3D 11 or 12; the
  field text and the Driver entry's status tip on Direct3D 10.

## Checks
- **Unit tests**: `Renderer::D3D10` value, name, parse; the box text and title for Direct3D 10 and 12; the settings warning text.
- **Self-test**: a ctest entry `selftest-d3d10` (`yavcu --selftest <report> --renderer d3d10`, timeout 240), the whole self-test on
  Direct3D 10 less the two own-device benches (as `selftest-d3d12`); the fallback section runs in it with a Direct3D 10 device case
  (made to fail at its device: the output on Direct3D 11, one fallback with the reason `Direct3D 10 was made to fail by a check
  (0x80004005)`, the log line naming Direct3D 10). Driver presents on Direct3D 10 are checked to present with VSync off when on
  (the stage does not know the renderer rule; the window does).
- **ui check**: the Renderer submenu's three entries (order, access keys 0/1/2, ticks); Direct3D 10 chosen (message, field, preview
  following, frames flowing) and back to Direct3D 11; Driver chosen on Direct3D 10: the field `Driver: not on Direct3D 10`, the
  status tip, driver presents off in fullscreen; back to Direct3D 11. The restored-window check covers a window started on Direct3D 10.
- **First-run check**: unchanged (it restores Direct3D 12; enough for the setting path).
- **Live check**: `--renderer d3d10` (and `run-check.ps1 -Renderer d3d10`); the controller compares Off and Adaptive on Direct3D 10
  with Direct3D 11 the same day.
- **Owner step 59**: choose Video > Renderer > Direct3D 10, watch the picture, try Adaptive and x3, then Direct3D 11 again.

## Not in this plan
- Native Direct3D 10 drawing (no compute shaders on Direct3D 10).
- Driver frame generation on Direct3D 10 (AFMF does not support it).
