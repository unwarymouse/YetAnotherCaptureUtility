# Direct3D 12 renderer: design

Date: 2026-11-21. Item D of the roadmap list offered on 2026-11-20 ("Direct3D 12 and 10 output"), from the original design
(`2026-11-14-yavcu-design.md`: section 1, "a choice of Direct3D 10, 11 or 12"; 5.3, one presenter per API; the Video menu's
Renderer entry; the failure table's "Chosen renderer cannot start: falls back to Direct3D 11; reason shown"). The owner chose
it on 2026-11-20.

Decisions of the owner (2026-11-20 and 2026-11-21):
- Approach B: Direct3D 12 output is a real Direct3D 12 device and swap chain, with today's Direct3D 11 code running on top
  of it through Microsoft's 11-on-12 layer. (Rejected: A, native ports of the scaling filters, the generator and AMD x2,
  the most work and risk; C, present-only, an extra copy and sync on every present.) Direct3D 10, in a later plan, presents
  what Direct3D 11 drew.
- Order: plan 16 the Direct3D 12 renderer and the Renderer menu (this design); plan 17 AMD x2 on Direct3D 12 (only if task
  1 below finds that AMD's Direct3D 11 engine does not accept the 11-on-12 device); plan 18 driver-assisted fullscreen on
  Direct3D 11 and 12; plan 19 Direct3D 10.
- The preview window follows the main window's renderer; it has no Renderer entry of its own.
- No new status field: the main status bar's Renderer field (there since plan 1) shows the renderer in use.

Background (researched 2026-11-20): AMD's driver frame generation (AFMF) works with Direct3D 11 and 12 (and Vulkan and
OpenGL), not Direct3D 10, and only in exclusive or borderless fullscreen with VSync off. Direct3D 12 alone does not turn it
on in a window; that is plan 18's work. Direct3D 10 has no compute shaders, so the program's generator and some scaling
filters cannot run natively on it.

## What the owner gets
- **Menu:** Video > &Renderer comes right after VSync (before Crop...), object name `renderer`, with two exclusive tick
  entries: Direct3D 1&1 (object name `renderer11`, the default) and Direct3D 1&2 (`renderer12`). Status tip of the submenu:
  "Choose the graphics interface that draws the picture." The preview window's Video menu has no Renderer entry.
- **Setting:** `yavcu.ini`, `[video] renderer`, `d3d11` or `d3d12`. A missing key reads as `d3d11`; any other value is a
  settings warning ("video.renderer=<value>: expected d3d11 or d3d12; the default is used"), like `video.scaling`'s, and
  Direct3D 11 is used. The file's header comment lists the key with its values.
- **Switching:** a choice takes effect at once, in the main window and the preview window alike. The picture pauses for
  about a second while each output is built again, then the status bar message says "Renderer: Direct3D 12" (or "Renderer:
  Direct3D 11"), naming the renderer actually in use. Choosing the ticked entry again builds the output again when the
  renderer in use is not the one ticked (after a fallback); otherwise it does nothing.
- **Features on Direct3D 12:** everything that runs on Direct3D 11 today: the scaling filters and their compile ahead and
  cache, x3, x4 and Adaptive with the program's generator, repeat detection, crop, Keep Aspect Ratio, VSync and tearing
  with VSync off, the frame rate limit, screenshots (raw and processed), the display timing figures and the checks'
  read-backs.
- **AMD x2 (Auto and Always x2):** works on Direct3D 12 only if AMD's Direct3D 11 engine accepts the 11-on-12 device, which
  task 1 tests. If it does not, while Direct3D 12 is in use those two entries are greyed, with the status tip "AMD's frame
  generation does not work on Direct3D 12 yet. Choose Direct3D 11 in Video > Renderer to use it.", and a saved Auto or
  Always x2 stays saved but generation stays off (the Frame generation field says so, through the generator's existing
  failure path, with the same text). Plan 17 then adds AMD's Direct3D 12 engine.
- **Fallback:** if Direct3D 12 cannot start (no Direct3D 12 driver, the layer fails, or the capture's frames cannot be
  opened on it), the output is built on Direct3D 11. A box says so once per run, with the reason:
  "Direct3D 12 could not be used, so the picture is drawn with Direct3D 11.\n\nReason: <reason>\n\nThe program tries
  Direct3D 12 again at the next start, or when you choose it again in Video > Renderer." (posted like the other notices;
  recorded instead of shown in a check's window). The choice stays Direct3D 12 and the tick stays on it. The box is shown
  once per run for both windows together; a later fallback in the same run is logged with its reason but shows no box.
- **Which renderer is running:** the main status bar's Renderer field already shows the presenter's API name, "Direct3D
  11" today. It shows "Direct3D 12", or "Direct3D 11" after a fallback. This matters after a fallback, because the menu
  tick shows the choice, not what is in use.

## How it works

### One presenter, two kinds of device
`D3D11Presenter` keeps all its work: the ring copy, the scaling chain, the program's generator, repeat detection, Adaptive,
AMD x2 (`AmfFrc`), screenshots and the checks' read-backs. It keeps its name, because all of its drawing stays Direct3D 11
calls. Only the code that makes the device and the swap chain (today in `init`, `createTarget`, `resize`, `releaseAll`,
`setupPacing`, the `Present` call and the ring's `OpenSharedResource1`) moves behind a small interface:

- `src/output/output_device.h`: `IOutputDevice`. It creates the device and the swap chain on a window, gives the
  presenter its `ID3D11Device` / `ID3D11Device1` / `ID3D11DeviceContext`, opens a shared frame texture as an
  `ID3D11Texture2D` (with begin and end calls around each use of it, empty on Direct3D 11), gives the back buffer and its
  render target view for the present being drawn (begin and end calls around the drawing), presents, resizes, gives the
  swap chain for the frame-latency object and the frame statistics, says whether tearing is allowed, releases everything,
  and names itself ("Direct3D 11", "Direct3D 12").
- `src/output/d3d11_output_device.{h,cpp}`: today's code, moved over unchanged in behaviour (adapter 0, feature level 11.1
  or 11.0, BGRA support, multithread protection for AMF, flip-discard swap chain of 3 buffers with the tearing and
  frame-latency flags, maximum frame latency 1).
- `src/output/d3d12_output_device.{h,cpp}`: new.
  - A Direct3D 12 device on adapter 0 (libobs's; shared textures need the same adapter), feature level 11.0, and a
    direct command queue with a fence.
  - The swap chain is created on that queue with the same description as Direct3D 11's (flip-discard, 3 buffers, BGRA,
    the tearing and frame-latency flags; maximum frame latency 1; Alt+Enter off).
  - `D3D11On12CreateDevice` on that device and queue (BGRA support, feature levels 11.1 and 11.0) gives the Direct3D 11
    device and context; multithread protection is turned on as on Direct3D 11.
  - Each of the 3 back buffers is wrapped once (`ID3D11On12Device::CreateWrappedResource`, render target, in state render
    target, out state present) with its own render target view. A present takes the current back buffer
    (`IDXGISwapChain3::GetCurrentBackBufferIndex`), acquires the wrapped buffer, lets the presenter draw (and copy for the
    checks or screenshots), releases it, flushes the Direct3D 11 context, and presents.
  - Resize and release: the views and the wrapped buffers are released, the Direct3D 11 context is flushed, the queue is
    waited out on its fence, then the buffers are resized (or everything is released).
  - The capture's frames: the frame tap's NT handles are opened one of two ways, chosen by task 1: (1) `OpenSharedResource1`
    on the 11-on-12 device, as today; (2) `ID3D12Device::OpenSharedHandle`, then `CreateWrappedResource`, acquired and
    released around the copy in `acquire()`. If neither opens today's read-only handles, the frame tap
    (`src/engine/frame_tap.cpp`) also asks for write access when it makes them (`DXGI_SHARED_RESOURCE_READ |
    DXGI_SHARED_RESOURCE_WRITE`).
- Plans 18 (driver-assisted fullscreen) and 19 (Direct3D 10) plug in at the same interface.
- `IPresenter::apiName()` returns the device's name, so the Renderer field and the check reports need no change.
- New on `IPresenter` (defaults for presenters without a choice, such as the self-test's wrappers, which pass them
  through): `setRenderer(Renderer wanted)` (output thread, before `init`), `rendererInUse()`, and
  `takeRendererFallback(std::string *reason)` (true once per fallback, with its reason). Checks only: `failRendererForCheck`
  makes Direct3D 12 fail at device creation or at the opening of the frames, so both fallback points can be tested on any
  machine.

### Settings and text
`src/core/renderer.{h,cpp}` (pure, unit-tested): `enum class Renderer { D3D11, D3D12 }`, the `yavcu.ini` value of each and
its parse (anything else is Direct3D 11), the menu name, and the fallback box's text from a reason. `Settings` gets
`renderer`; `settings.cpp` reads and writes `[video] renderer`. `PreviewSettings` gets nothing; Copy Settings from Main
Window has nothing to copy.

### Switching
`OutputStage::setRenderer(Renderer)` stores the choice and asks for the existing rebuild (`rebuild()`); the output thread
passes the choice to the presenter before the rebuild's `init`. The rebuild already resets what a new device needs (the
ring is opened again, the chosen filter compiled again, the present count, the frame-latency object, Adaptive and the
catch-up start afresh). The main window calls it on its own stage and, through `PreviewWindow::followRenderer`, on the
preview's (as Keep Aspect Ratio is followed today). The rebuild failure text names the renderer asked for instead of
always "Direct3D 11".

### Fallback
- At `init`, with Direct3D 12 wanted: if the Direct3D 12 device cannot be built, the reason is kept ("Could not create
  the Direct3D 12 device", "The 11-on-12 layer could not start", with the error code as today's failures give it) and the
  Direct3D 11 device is built instead. If that fails too, `init` fails as today and the output thread keeps trying.
- At the opening of the frames (`openRing`), on Direct3D 12: if a frame texture cannot be opened, the presenter keeps the
  reason ("The capture's frames could not be opened on Direct3D 12 (error ...)"), builds itself again on Direct3D 11 on
  the same window, and opens the ring there.
- After a device loss during a run, the existing recovery calls `init` again, which tries Direct3D 12 first.
- `OutputStage` takes the fallback from the presenter after each `init` and `openRing` and passes it on with the other
  output reports (`setLog` and the status the window polls). The main window shows the box once per run; the preview
  window hands its fallback to the main window. Every fallback is logged with its reason.

### Task 1: the test run on the owner's card
Before anything else is built, `tools/d3d12_probe` (like `tools/frc_probe`) runs on the owner's machine: it makes frame
textures with NT handles the way the frame tap does (on its own Direct3D 11 device, read-only handles first, then read and
write), builds the 11-on-12 device, and tries:
1. opening the frames both ways, and copying one (its pixels read back and compared);
2. AMD's x2 engine (`AmfFrc` on the 11-on-12 device, the moving-bar pattern of `tools/frc_probe` at 48 px, the same pass
   rule);
3. the timing queries (timestamp and disjoint) and a compute dispatch;
4. the frame-latency object on a window's swap chain;
5. the frame statistics (display times) after some presents.
The results go in `docs/notes/d3d12-probe-results.md`. If no way opens the frames, plan 16 stops there and the design is
looked at again. If AMD's x2 engine fails, plan 16 carries on with the greyed entries above and plan 17 is needed.

## Checks
- **Unit tests:** `core/renderer` (values, parse, names, the box text); the `[video] renderer` key read and written by the
  settings tests, an unknown value giving the warning and Direct3D 11.
- **Self-test:** the output stage's sections run again on Direct3D 12: frames, picture, rebuild, stop, the scaling filters,
  x3 and Adaptive. Two more cases make Direct3D 12 fail on purpose, at device creation and at the opening of the frames,
  and check that the output runs on Direct3D 11 with the reason taken once.
- **ui check:** the Renderer menu (ticks, object names, the saved choice in the temporary `yavcu.ini`); a switch to
  Direct3D 12 shows "Direct3D 12" in the Renderer field and the status message; a forced fallback records the box once,
  leaves the tick on Direct3D 12 and shows "Direct3D 11"; choosing Direct3D 12 again builds again; the preview window
  follows a switch. If task 1 found AMD x2 failing: Auto and Always x2 greyed on Direct3D 12, enabled on Direct3D 11.
- **First-run check:** run 2 restores a Direct3D 12 choice made in run 1.
- **Live check:** a new last argument, the renderer by its `yavcu.ini` value (default `d3d11`). The report prints the
  renderer asked for and the renderer in use, and a run that asked for Direct3D 12 and fell back fails. The controller
  runs Off, Adaptive and (if task 1 passed it) Auto on Direct3D 12 against the same limits as on Direct3D 11 (plan 8's
  decision 43 for Adaptive), and compares "To screen", the pickup-to-screen delay and the generator's time with
  Direct3D 11 runs made the same day. The comparison is printed, not judged.
- **Owner step:** on the console, choose Video > Renderer > Direct3D 12, watch the picture and the Renderer field, try
  Adaptive and x3 (and Auto if it works), then choose Direct3D 11 again and compare.

## Not in this plan
- Native Direct3D 12 ports of the scaling filters, the generator or the repeat detector (only if measurements later show
  the layer costs too much).
- AMD's Direct3D 12 frame rate conversion (plan 17, if needed), driver-assisted fullscreen (plan 18), Direct3D 10 (plan 19).
- A separate renderer for the preview window.
