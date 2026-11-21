# Direct3D 12 Renderer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Renderer offers Direct3D 11 (the default) and Direct3D 12. On Direct3D 12 the picture is presented by a real Direct3D 12 device and swap chain, and every feature of today runs on it through Microsoft's 11-on-12 layer. If Direct3D 12 cannot be used, the output falls back to Direct3D 11 and says why, once per run.

**Architecture:** `D3D11Presenter` keeps all its work (ring copy, scaling chain, generator, repeat detection, Adaptive, AMD x2, screenshots). The code that makes the device and the swap chain moves behind a new interface, `IOutputDevice`, with two versions. `D3D11OutputDevice` is today's code, moved. `D3D12OutputDevice` makes a Direct3D 12 device, a queue and a swap chain on that queue, with a Direct3D 11 device on top through `D3D11On12CreateDevice`; its back buffers are wrapped Direct3D 11 textures. `OutputStage` passes the chosen renderer to the presenter before each build, counts builds and relays fallbacks to the windows. The main window gets the menu, the setting, the status message and the fallback box; the preview window follows the main window.

**Tech Stack:** C++20, MSVC `/W4`, Direct3D 11.1, Direct3D 12 (`d3d12.lib`), the 11-on-12 layer (`d3d11on12.h`, in `d3d11.lib`), DXGI 1.4 (`IDXGISwapChain3`), Qt 6 widgets, AMD AMF (`AmfFrc`), the repo's unit framework (`tests/check.h`), the app's own checks.

**Spec:** `docs/superpowers/specs/2026-11-21-direct3d-12-renderer-design.md`. Every statement in it is binding; read it before starting a task. The decisions below are added by this plan where the spec is silent, or adjust it after reading the code. They are binding too:

1. **Opening the capture's frames.** `D3D12OutputDevice::openShared` tries way 1 first (`ID3D11Device1::OpenSharedResource1` on the 11-on-12 device). If that fails, it tries way 2 (`ID3D12Device::OpenSharedHandle`, then `ID3D11On12Device::CreateWrappedResource`). The first way that works on a device is used for all of that device's frames. Way 2's textures are acquired and released around every use (`beginShared` / `endShared`). Task 1 says which way works on the owner's card. If only write access makes it work, Task 4 step 8 adds write access in the frame tap.
2. **Remembering a frames failure.** If the frames cannot be opened on Direct3D 12, the presenter remembers it. From then on it builds Direct3D 11 directly, until the renderer is chosen again (a new `OutputStage::setRenderer` call). Without this, a rebuild after a device loss would loop: Direct3D 12, the frames fail, rebuild, Direct3D 12 again. A failure to create the Direct3D 12 device is not remembered: every build tries Direct3D 12 first.
3. **The rebuild after a frames failure** is not done inside `openRing`, which runs under the frame producer's lock (`IFrameSource::withRing`). Building a device there would hold up libobs's graphics thread. Instead `openRing` returns false and `IPresenter::takeRebuildNeeded()` turns true; `OutputStage::openCurrentRing` then calls `rebuild()`, and the next pass of the output thread builds Direct3D 11.
4. **Choosing again.** `OutputStage::setRenderer` bumps a serial number. Before each build, the stage passes the choice to the presenter only when the serial changed. `D3D11Presenter::setRenderer` also forgets a remembered frames failure. This makes "choosing it again in Video > Renderer" retry Direct3D 12, while a rebuild after a device loss does not retry it.
5. **Logging fallbacks.** The stage logs each fallback as `Direct3D 12 could not be used; the output uses Direct3D 11. Reason: <reason>`. If the reason equals the one it logged last, the line is not repeated, the same rule `noteResult` follows for failures. It keeps at most 8 fallbacks the window has not taken yet, dropping the oldest.
6. **The status message** of a renderer choice ("Renderer: Direct3D 12") is shown once the main window's output has been built after the choice and its build count has then held still for one second. The extra second matters because a fallback at the frames builds a second time right after the first; the message names `stage_->apiName()` at that moment.
7. **The API name is read across threads.** `OutputStage::apiName()` is called on the window's thread while the output thread may be rebuilding. So `D3D11Presenter::apiName()` returns `RendererName(in_use_.load())`, where `in_use_` is a `std::atomic<Renderer>` set after each successful build.
8. **Window texts.** "The Direct3D 11 output could not start." and "The Direct3D 11 output stopped and is being restarted." become `The %1 output ...`, with `%1` the API name in use. The same applies to the preview's text. The rebuild failure text in the stage names the renderer asked for: `Could not build the <name> output again.`
9. **Back buffers on Direct3D 12** are wrapped with in-state and out-state `D3D12_RESOURCE_STATE_PRESENT`, because no Direct3D 12 command ever touches them. Before releasing a wrapped buffer, the device unbinds the render targets (`OMSetRenderTargets(0, nullptr, nullptr)`).
10. **Release order on Direct3D 12:** the wrapped buffers and their views, then `ClearState` and `Flush` on the Direct3D 11 context, then a fence wait on the queue (at most 2 s), then the swap chain and the devices. A new swap chain on the same window must then succeed. If it fails with `E_ACCESSDENIED`, the old one still exists, and this order is where to look.
11. **The self-test on Direct3D 12** is a second ctest entry, `selftest-d3d12`: `yavcu --selftest <report> --renderer d3d12`. It runs the whole self-test with every output stage it makes on Direct3D 12 (the main stage, the preview's, the recovery's). It leaves out the two benches that run on devices of their own: the scaling filters' still frames (`CheckScalingBench`) and the generator's bench (`CheckGeneratorBench`). The fallback section (Task 5) runs only in this entry.
12. **Command line.** `--renderer d3d11|d3d12` is a flag, not a positional argument. It goes after the report with `--selftest`, and after the positional arguments with `--live-check`, before `--limit`. The order on the command line is: positional arguments, `--renderer`, `--limit`, `--preview`, `--sync-test`. `scripts\run-check.ps1` gets `-Renderer d3d11|d3d12` for the `selftest` and `live` modes.
13. **AMD x2 on Direct3D 12.** If Task 1 finds that AMD's x2 does not work on the 11-on-12 device (results line `summary: amf x2 on 11-on-12: FAIL`), Task 6's steps marked **(only if AMD x2 failed)** apply. Otherwise they are skipped and the report says so. A `SKIPPED` (no AMF runtime) counts as passed.
14. **The fallback box** has the title `Direct3D 12 not used` and is a `QMessageBox::warning`. It is queued like the other notices (`queueOlderNotices`) and recorded instead of shown in a check's window. The main window's member `renderer_fallback_noted_` makes it once per run for both windows.

## Global Constraints

- Work on branch `plan-16-direct3d-12` (made from `master` in Task 1); never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20. LF line endings. Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Nothing under `obs-studio/` is touched.
- Implementers do not run the live or first-run check. Never run `run.bat` or the normal viewer. Never touch `%APPDATA%\YetAnotherVideoCaptureUtility`, `dist\bin\64bit\yavcu.ini`, `dist\bin\64bit\filters.json`, `dist\bin\64bit\filters.bad.json`, `dist\bin\64bit\filter_loading.txt`, `dist\bin\64bit\plugin_loading.txt`, `dist\bin\64bit\shader-cache` or `dist\bin\64bit\shader-cache-checks`. Nothing is built into `dist` except what is built there today (`yavcu.exe`, `yavcu_engine_check.exe`).
- Exact texts:
  - Menu: Video > `&Renderer` (object name `renderer`, status tip `Choose the graphics interface that draws the picture.`), with tick entries `Direct3D 1&1` (`renderer11`) and `Direct3D 1&2` (`renderer12`), right after `&VSync`. The preview window's menus get no Renderer entry.
  - Setting: `yavcu.ini` `[video] renderer=d3d11|d3d12`. Its warning: `video.renderer=<value>: expected d3d11 or d3d12; the default is used`. The header comment line for `[video]` gains `renderer: d3d11 or d3d12 (Video > Renderer).`
  - Status message: `Renderer: Direct3D 11` / `Renderer: Direct3D 12`. The Renderer status field: `Direct3D 11` / `Direct3D 12`.
  - Fallback box: title `Direct3D 12 not used`; text `Direct3D 12 could not be used, so the picture is drawn with Direct3D 11.\n\nReason: <reason>\n\nThe program tries Direct3D 12 again at the next start, or when you choose it again in Video > Renderer.`
  - Reasons: the Direct3D 12 device's own errors (`Could not create the Direct3D 12 device (0x........)` and the others in Task 4); `Direct3D 12 was made to fail by a check (0x80004005)`; `The capture's frames could not be opened on Direct3D 12 (0x........)`; `The capture's frames could not be opened on Direct3D 12: a check made it fail (0x80004005)`.
  - Log line: `Direct3D 12 could not be used; the output uses Direct3D 11. Reason: <reason>`.
  - AMD x2 refused (only if AMD x2 failed): `AMD's frame generation does not work on Direct3D 12 yet. Choose Direct3D 11 in Video > Renderer to use it.`
- The main window's behaviour, texts and checks stay as they are, except: the Renderer entry; the Video menu entry list in `CheckVideoMenu` gains `Renderer` after `VSync`; and the two output texts of decision 8. Do not weaken or remove an existing check or tolerance.
- Known results that are not the implementer's to fix:
  - The `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A` and on the loopback recorder line (the machine's sound state).
  - Some `selftest`, `selftest-d3d12` or `ui` lines depend on load or the desktop and may fail once: the generator shaders ready within 10 s, generator timing, the catch-up's median lag, "the frame tap skipped no frame" lines, "no window of the check took the keyboard focus", "... title bar is readable on screen", the menu keyboard focus, and the engine's "no upstream gap ... in the phases without a canvas or source change". Rerun that entry once and report both runs. Any other failing line is the implementer's.
- Commit messages end with `Co-Authored-By: Claude <model> <noreply@anthropic.com>` with the implementer's own model name.
- Comments in plain full sentences, tabs, the surrounding code's style. New files go into `src/CMakeLists.txt` / `tests/CMakeLists.txt` next to their neighbours.

### Commands (PowerShell, repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Reports: `build\app\selftest-report.txt`, `build\app\selftest-d3d12-report.txt` (from Task 4), `build\app\ui-check-report.txt`, `build\app\plugin-check-report.txt`, `build\app\filter-check-report.txt`.
- Build only: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`.
- Unit tests: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^unit$' --output-on-failure`. Running the test exe directly misses a DLL.
- One ctest entry: `& $CTest --test-dir build\app -C RelWithDebInfo -R '^(engine|selftest|selftest-d3d12|ui|plugins|filters|frc)$' --output-on-failure` (pick one).
- After a CMake file changes, the build step reconfigures by itself.

## File structure

| File | Task | Responsibility |
|---|---|---|
| `tools/d3d12_probe/{CMakeLists.txt,main.cpp}`, `CMakeLists.txt` | 1 | The 11-on-12 probe |
| `docs/notes/d3d12-probe-results.md` | 1 | The probe's results on the owner's card |
| `src/core/renderer.{h,cpp}`, `tests/test_renderer.cpp` | 2 | `Renderer`, `RendererFailPoint`, ini value, names, the fallback texts |
| `src/core/settings.{h,cpp}`, `tests/test_settings.cpp` | 2 | `[video] renderer` |
| `src/output/output_device.h` | 3 | `IOutputDevice`, `DeviceFail` |
| `src/output/d3d11_output_device.{h,cpp}` | 3 | Today's device and swap chain code |
| `src/output/d3d11_presenter.{h,cpp}` | 3, 4, 5 | Uses `IOutputDevice`; the renderer choice; the fallback |
| `src/output/d3d12_output_device.{h,cpp}` | 4 | Direct3D 12 + 11-on-12 |
| `src/output/presenter.h` | 4, 5 | The renderer calls on `IPresenter` |
| `src/output/output_stage.{h,cpp}` | 4, 5 | `setRenderer`, `rendererInUse`, `buildCount`; the fallback relay, `failRendererForCheck` |
| `src/app/selftest*.{h,cpp}`, `src/app/main.cpp`, `tests/CMakeLists.txt` | 4, 5 | `--renderer`, the `selftest-d3d12` entry, the fallback section |
| `src/ui/main_window*.{h,cpp}`, `src/ui/preview_window.{h,cpp}` | 6 | Menu, setting, message, box, preview following |
| `src/app/ui_check_renderer.cpp`, `ui_check_sections.h`, `ui_check.cpp`, `ui_check_video.cpp`, `first_run_check.cpp` | 6 | The ui check's section; the first-run check's renderer lines |
| `src/app/ui_check.{h,cpp}`, `src/app/main.cpp`, `scripts/run-check.ps1` | 7 | The live check's `--renderer` |
| `HANDOFF.md` | 7 | Plan 16 paragraph, owner step 57, live runs, next plans |

---

### Task 1: The 11-on-12 probe on the owner's card

**Files:**
- Create: `tools/d3d12_probe/CMakeLists.txt`, `tools/d3d12_probe/main.cpp`, `docs/notes/d3d12-probe-results.md`
- Modify: `CMakeLists.txt` (top level)

**Interfaces:**
- Consumes: `yavcu::AmfFrc` (`src/output/amf_frc.h`), unchanged.
- Produces: `docs/notes/d3d12-probe-results.md` with four `summary:` lines that later tasks read:
  - `summary: frames way 1 read-only <PASS|FAIL>, way 2 read-only <PASS|FAIL>, way 1 read-write <PASS|FAIL>, way 2 read-write <PASS|FAIL>`
  - `summary: amf x2 on 11-on-12: <PASS|FAIL|SKIPPED>`
  - `summary: timing queries <PASS|FAIL>, multithread protection <yes|no>`
  - `summary: frame-latency wait <PASS|FAIL>, frame statistics <PASS|FAIL>, resize <PASS|FAIL>`

The probe runs on this PC's graphics card. The implementer runs it; it opens a small window for about 3 seconds, without taking the keyboard focus. It does not need the capture card.

- [ ] **Step 1: Make the branch**

Run: `git switch -c plan-16-direct3d-12`
Expected: `Switched to a new branch 'plan-16-direct3d-12'`

- [ ] **Step 2: Add the probe's CMake file**

Create `tools/d3d12_probe/CMakeLists.txt`:

```cmake
# Plan 16, task 1: what Microsoft's 11-on-12 layer does on this PC. Run by hand (not a ctest entry); its results are in
# docs/notes/d3d12-probe-results.md. It links yavcu_output for AmfFrc only.
add_executable(d3d12_probe main.cpp)
target_link_libraries(d3d12_probe PRIVATE yavcu_output d3d11 d3d12 dxgi d3dcompiler)
yavcu_common(d3d12_probe)
```

In the top-level `CMakeLists.txt`, after `add_subdirectory(tests)`, add:

```cmake
add_subdirectory(tools/d3d12_probe)
```

- [ ] **Step 3: Write the probe**

Create `tools/d3d12_probe/main.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Plan 16, task 1: what Microsoft's 11-on-12 layer does on this PC, before the Direct3D 12 renderer is built on it. The probe
// makes frame textures with NT handles the way the frame tap does (on a Direct3D 11 device of its own, on adapter 0, as libobs's),
// builds a Direct3D 12 device on adapter 0 with a Direct3D 11 device on top through the layer, and tries: opening the frames two
// ways (read-only handles, then read and write); AMD's x2 (AmfFrc) on the layer's device; timing queries around a compute
// dispatch; and a swap chain on the Direct3D 12 queue in a window (the frame-latency wait, the display times, a resize). One line
// per case, then four summary lines. Exit 0: at least one way opened the frames; 1: none did, or the layer could not start.
#include <windows.h>
#include <d3d10.h>
#include <d3d11_1.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "output/amf_frc.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT kW = 640;
constexpr UINT kH = 360;
constexpr UINT kSlots = 3;

const char *Result(bool pass)
{
	return pass ? "PASS" : "FAIL";
}

std::string Hex(const char *what, HRESULT hr)
{
	char text[256];
	snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
	return text;
}

// The probe's frame pattern: pixel (x, y) of slot s is B = x mod 256, G = y mod 256, R = 0x80 + s, A = 255.
uint32_t PatternPixel(UINT x, UINT y, UINT slot)
{
	return 0xFF000000u | ((0x80u + slot) << 16) | ((y & 0xFFu) << 8) | (x & 0xFFu);
}

// Waits until the device's queued work is done (an event query), at most 2 s.
void WaitForDevice(ID3D11Device *device, ID3D11DeviceContext *context)
{
	D3D11_QUERY_DESC qd = {D3D11_QUERY_EVENT, 0};
	ComPtr<ID3D11Query> query;
	if (FAILED(device->CreateQuery(&qd, &query)))
		return;
	context->End(query.Get());
	context->Flush();
	BOOL done = FALSE;
	for (int i = 0; i < 2000 && context->GetData(query.Get(), &done, sizeof(done), 0) != S_OK; ++i)
		Sleep(1);
}

// The frame tap's side: a Direct3D 11 device on adapter 0 and BGRA textures shared with NT handles, as the ring is made.
struct Producer {
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	std::array<ComPtr<ID3D11Texture2D>, kSlots> textures;
	std::array<HANDLE, kSlots> handles{};
	~Producer()
	{
		for (HANDLE h : handles)
			if (h)
				CloseHandle(h);
	}
};

bool MakeProducer(IDXGIAdapter1 *adapter, DWORD access, Producer *p, std::string *why)
{
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	HRESULT hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
				       D3D11_SDK_VERSION, &p->device, nullptr, &p->context);
	if (FAILED(hr)) {
		*why = Hex("the producer's Direct3D 11 device", hr);
		return false;
	}
	std::vector<uint32_t> pixels((size_t)kW * kH);
	for (UINT slot = 0; slot < kSlots; ++slot) {
		for (UINT y = 0; y < kH; ++y)
			for (UINT x = 0; x < kW; ++x)
				pixels[(size_t)y * kW + x] = PatternPixel(x, y, slot);
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = kW;
		td.Height = kH;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
		td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED; // as frame_tap.cpp's ring
		const D3D11_SUBRESOURCE_DATA init = {pixels.data(), kW * 4, 0};
		hr = p->device->CreateTexture2D(&td, &init, &p->textures[slot]);
		ComPtr<IDXGIResource1> resource;
		if (SUCCEEDED(hr))
			hr = p->textures[slot].As(&resource);
		if (SUCCEEDED(hr))
			hr = resource->CreateSharedHandle(nullptr, access, nullptr, &p->handles[slot]);
		if (FAILED(hr)) {
			*why = Hex("a shared frame texture or its handle", hr);
			return false;
		}
	}
	// The frame tap publishes a slot only once its copy is done; here the initial pixels must be in place before the layer reads.
	WaitForDevice(p->device.Get(), p->context.Get());
	return true;
}

// The Direct3D 12 device, its queue and fence, and the Direct3D 11 device the 11-on-12 layer puts on top.
struct Layer {
	ComPtr<ID3D12Device> device12;
	ComPtr<ID3D12CommandQueue> queue;
	ComPtr<ID3D12Fence> fence;
	HANDLE fence_event = nullptr;
	UINT64 fence_value = 0;
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11Device1> device1;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<ID3D11On12Device> on12;
	bool multithread = false;
	~Layer()
	{
		if (fence_event)
			CloseHandle(fence_event);
	}
	// The Direct3D 11 work handed to the queue, and the queue done with it (at most 2 s).
	void waitIdle()
	{
		if (context)
			context->Flush();
		if (!queue || !fence || !fence_event)
			return;
		const UINT64 value = ++fence_value;
		if (FAILED(queue->Signal(fence.Get(), value)))
			return;
		if (fence->GetCompletedValue() < value && SUCCEEDED(fence->SetEventOnCompletion(value, fence_event)))
			WaitForSingleObject(fence_event, 2000);
	}
};

bool MakeLayer(IDXGIAdapter1 *adapter, Layer *l, std::string *why)
{
	HRESULT hr = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&l->device12));
	if (FAILED(hr)) {
		*why = Hex("Could not create the Direct3D 12 device", hr);
		return false;
	}
	D3D12_COMMAND_QUEUE_DESC qd = {};
	qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	hr = l->device12->CreateCommandQueue(&qd, IID_PPV_ARGS(&l->queue));
	if (SUCCEEDED(hr))
		hr = l->device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&l->fence));
	if (FAILED(hr)) {
		*why = Hex("Could not create the Direct3D 12 queue or fence", hr);
		return false;
	}
	l->fence_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	IUnknown *queues[] = {l->queue.Get()};
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	D3D_FEATURE_LEVEL chosen = D3D_FEATURE_LEVEL_11_0;
	hr = D3D11On12CreateDevice(l->device12.Get(), D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2, queues, 1, 0, &l->device,
				   &l->context, &chosen);
	if (FAILED(hr)) {
		*why = Hex("The 11-on-12 layer could not start", hr);
		return false;
	}
	if (FAILED(l->device.As(&l->device1)) || FAILED(l->device.As(&l->on12))) {
		*why = "The 11-on-12 device has no ID3D11Device1 or no ID3D11On12Device";
		return false;
	}
	ComPtr<ID3D10Multithread> multithread;
	l->multithread = SUCCEEDED(l->device.As(&multithread));
	if (l->multithread)
		multithread->SetMultithreadProtected(TRUE); // AmfFrc needs it, as on Direct3D 11
	std::printf("11-on-12 device: feature level %s\n", chosen == D3D_FEATURE_LEVEL_11_1 ? "11.1" : "11.0");
	return true;
}

// Copies `source` on the layer into a staging texture and compares it with the slot's pattern.
bool CopyMatches(Layer &l, ID3D11Texture2D *source, bool wrapped, UINT slot, std::string *detail)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = kW;
	td.Height = kH;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	HRESULT hr = l.device->CreateTexture2D(&td, nullptr, &staging);
	if (FAILED(hr)) {
		*detail = Hex("no staging texture", hr);
		return false;
	}
	ID3D11Resource *resource = source;
	if (wrapped)
		l.on12->AcquireWrappedResources(&resource, 1);
	l.context->CopyResource(staging.Get(), source);
	if (wrapped)
		l.on12->ReleaseWrappedResources(&resource, 1);
	l.context->Flush();
	D3D11_MAPPED_SUBRESOURCE mapped;
	hr = l.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
	if (FAILED(hr)) {
		*detail = Hex("the staging copy could not be read", hr);
		return false;
	}
	size_t wrong = 0;
	for (UINT y = 0; y < kH; ++y) {
		const uint32_t *row = reinterpret_cast<const uint32_t *>(static_cast<const uint8_t *>(mapped.pData) +
									 (size_t)mapped.RowPitch * y);
		for (UINT x = 0; x < kW; ++x)
			wrong += row[x] != PatternPixel(x, y, slot) ? 1 : 0;
	}
	l.context->Unmap(staging.Get(), 0);
	*detail = wrong == 0 ? std::string("all pixels match")
			     : std::to_string(wrong) + " of " + std::to_string(kW * kH) + " pixels differ";
	return wrong == 0;
}

// Opens every slot one way and compares it; true when all three open and match.
bool FramesCase(Layer &l, const Producer &p, int way, const char *access_name)
{
	int good = 0;
	std::string last;
	for (UINT slot = 0; slot < kSlots; ++slot) {
		ComPtr<ID3D11Texture2D> texture;
		HRESULT hr = E_FAIL;
		if (way == 1) {
			hr = l.device1->OpenSharedResource1(p.handles[slot], IID_PPV_ARGS(&texture));
		} else {
			ComPtr<ID3D12Resource> resource;
			hr = l.device12->OpenSharedHandle(p.handles[slot], IID_PPV_ARGS(&resource));
			if (SUCCEEDED(hr)) {
				const D3D11_RESOURCE_FLAGS flags = {D3D11_BIND_SHADER_RESOURCE, 0, 0, 0};
				hr = l.on12->CreateWrappedResource(resource.Get(), &flags, D3D12_RESOURCE_STATE_COMMON,
								   D3D12_RESOURCE_STATE_COMMON, IID_PPV_ARGS(&texture));
			}
		}
		if (FAILED(hr)) {
			last = Hex("did not open", hr);
			continue;
		}
		good += CopyMatches(l, texture.Get(), way == 2, slot, &last) ? 1 : 0;
	}
	const bool pass = good == (int)kSlots;
	std::printf("frames, way %d (%s), %s handles: %s (%d of %u slots open and match; last: %s)\n", way,
		    way == 1 ? "OpenSharedResource1 on the 11-on-12 device" : "OpenSharedHandle on Direct3D 12, wrapped",
		    access_name, Result(pass), good, kSlots, last.c_str());
	return pass;
}

// AMD's x2 on the layer's device: frc_check.cpp's moving bar (12 inputs, 48 px a step); at least 8 in-between frames with the
// bar between its neighbours pass.
constexpr int kFrcW = 1920;
constexpr int kFrcH = 1080;
constexpr int kBar = 64;
constexpr int kStep = 48;
constexpr int kFrcFrames = 12;

ComPtr<ID3D11Texture2D> MakeBarFrame(ID3D11Device *device, int frame)
{
	std::vector<uint8_t> pixels((size_t)kFrcW * kFrcH * 4, 0);
	const int left = 200 + kStep * frame;
	for (int y = 0; y < kFrcH; ++y)
		for (int x = left; x < left + kBar; ++x) {
			uint8_t *px = &pixels[((size_t)y * kFrcW + x) * 4];
			px[0] = px[1] = px[2] = px[3] = 255;
		}
	D3D11_TEXTURE2D_DESC d = {};
	d.Width = kFrcW;
	d.Height = kFrcH;
	d.MipLevels = 1;
	d.ArraySize = 1;
	d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	d.SampleDesc.Count = 1;
	d.Usage = D3D11_USAGE_DEFAULT;
	d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	const D3D11_SUBRESOURCE_DATA init = {pixels.data(), (UINT)kFrcW * 4, 0};
	ComPtr<ID3D11Texture2D> texture;
	device->CreateTexture2D(&d, &init, &texture);
	return texture;
}

// The centre of the bright pixels of the middle row (red above 128), the bright width (red above 200) and the mid pixels.
void ReadBar(Layer &l, ID3D11Texture2D *texture, double *centre, int *bright, int *mid)
{
	*centre = -1.0;
	*bright = *mid = 0;
	D3D11_TEXTURE2D_DESC d;
	texture->GetDesc(&d);
	d.ArraySize = 1;
	d.MipLevels = 1;
	d.Usage = D3D11_USAGE_STAGING;
	d.BindFlags = 0;
	d.MiscFlags = 0;
	d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(l.device->CreateTexture2D(&d, nullptr, &staging)))
		return;
	l.context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture, 0, nullptr);
	D3D11_MAPPED_SUBRESOURCE m;
	if (FAILED(l.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m)))
		return;
	const uint8_t *row = static_cast<const uint8_t *>(m.pData) + (size_t)m.RowPitch * (kFrcH / 2);
	double sum = 0.0;
	int count = 0;
	for (int x = 0; x < kFrcW; ++x) {
		const int red = row[x * 4 + 2];
		if (red > 128) {
			sum += x;
			++count;
		}
		*bright += red > 200 ? 1 : 0;
		*mid += red >= 64 && red <= 192 ? 1 : 0;
	}
	l.context->Unmap(staging.Get(), 0);
	*centre = count ? sum / count : -1.0;
}

// "PASS", "FAIL" or "SKIPPED" (no AMF runtime on this PC).
const char *AmfCase(Layer &l)
{
	yavcu::AmfFrc frc;
	std::string error;
	if (!frc.init(l.device.Get(), kFrcW, kFrcH, &error)) {
		const bool skipped = error.find("amfrt64.dll") != std::string::npos;
		std::printf("amf x2 on the 11-on-12 device: %s (init: %s)\n", skipped ? "SKIPPED" : "FAIL", error.c_str());
		return skipped ? "SKIPPED" : "FAIL";
	}
	std::vector<ComPtr<ID3D11Texture2D>> keep; // the inputs stay alive for the whole run, as AmfFrc asks
	int matched = 0;
	for (int i = 0; i < kFrcFrames; ++i) {
		ComPtr<ID3D11Texture2D> input = MakeBarFrame(l.device.Get(), i);
		if (!input) {
			std::printf("amf x2 on the 11-on-12 device: FAIL (input %d could not be made)\n", i);
			return "FAIL";
		}
		keep.push_back(input);
		ID3D11Texture2D *between = nullptr;
		if (!frc.process(input.Get(), (int64_t)i * 333333, 333333, &between, &error)) {
			std::printf("amf x2 on the 11-on-12 device: FAIL (process %d: %s)\n", i, error.c_str());
			return "FAIL";
		}
		if (i == 0 || !between)
			continue;
		double centre = 0.0;
		int bright = 0, mid = 0;
		ReadBar(l, between, &centre, &bright, &mid);
		const double expected = 200.0 + kStep * (i - 0.5) + kBar / 2.0 - 0.5;
		const bool ok = centre >= 0.0 && std::fabs(centre - expected) <= 12.0 && std::abs(bright - kBar) <= 12 && mid < 16;
		matched += ok ? 1 : 0;
	}
	frc.shutdown();
	const bool pass = matched >= 8;
	std::printf("amf x2 on the 11-on-12 device: %s (bar between its neighbours in %d of %d in-between frames, need 8)\n",
		    Result(pass), matched, kFrcFrames - 1);
	return pass ? "PASS" : "FAIL";
}

// A compute dispatch between two timestamps, read back without a wait longer than 1 s.
bool TimingCase(Layer &l)
{
	static const char kShader[] = "RWTexture2D<float4> output : register(u0);\n"
				      "[numthreads(8, 8, 1)]\n"
				      "void main(uint3 id : SV_DispatchThreadID)\n"
				      "{\n"
				      "\toutput[id.xy] = float4(id.x / 640.0, id.y / 360.0, 0.5, 1.0);\n"
				      "}\n";
	ComPtr<ID3DBlob> code, errors;
	HRESULT hr = D3DCompile(kShader, sizeof(kShader) - 1, "probe_cs", nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, &errors);
	ComPtr<ID3D11ComputeShader> shader;
	if (SUCCEEDED(hr))
		hr = l.device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = kW;
	td.Height = kH;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	ComPtr<ID3D11Texture2D> target;
	ComPtr<ID3D11UnorderedAccessView> uav;
	if (SUCCEEDED(hr))
		hr = l.device->CreateTexture2D(&td, nullptr, &target);
	if (SUCCEEDED(hr))
		hr = l.device->CreateUnorderedAccessView(target.Get(), nullptr, &uav);
	ComPtr<ID3D11Query> disjoint, start, end;
	const D3D11_QUERY_DESC dq = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, tq = {D3D11_QUERY_TIMESTAMP, 0};
	if (SUCCEEDED(hr))
		hr = l.device->CreateQuery(&dq, &disjoint);
	if (SUCCEEDED(hr))
		hr = l.device->CreateQuery(&tq, &start);
	if (SUCCEEDED(hr))
		hr = l.device->CreateQuery(&tq, &end);
	if (FAILED(hr)) {
		std::printf("timing queries: FAIL (%s)\n", Hex("the shader, its texture or a query could not be made", hr).c_str());
		return false;
	}
	l.context->Begin(disjoint.Get());
	l.context->End(start.Get());
	l.context->CSSetShader(shader.Get(), nullptr, 0);
	l.context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
	l.context->Dispatch(kW / 8, kH / 8, 1);
	ID3D11UnorderedAccessView *none = nullptr;
	l.context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
	l.context->End(end.Get());
	l.context->End(disjoint.Get());
	l.context->Flush();
	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj = {};
	UINT64 t0 = 0, t1 = 0;
	bool back = false;
	for (int i = 0; i < 1000 && !back; ++i) {
		back = l.context->GetData(disjoint.Get(), &dj, sizeof(dj), 0) == S_OK &&
		       l.context->GetData(start.Get(), &t0, sizeof(t0), 0) == S_OK &&
		       l.context->GetData(end.Get(), &t1, sizeof(t1), 0) == S_OK;
		if (!back)
			Sleep(1);
	}
	const bool pass = back && !dj.Disjoint && dj.Frequency > 0 && t1 >= t0;
	std::printf("timing queries: %s (came back %s, disjoint %s, %.3f ms on the graphics card)\n", Result(pass),
		    back ? "yes" : "no", dj.Disjoint ? "yes" : "no",
		    dj.Frequency ? (double)(t1 - t0) * 1000.0 / (double)dj.Frequency : 0.0);
	return pass;
}

LRESULT CALLBACK ProbeWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

void Pump()
{
	MSG msg;
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
}

struct WindowResult {
	bool wait_pass = false;
	bool statistics_pass = false;
	bool resize_pass = false;
};

// A swap chain on the Direct3D 12 queue, its back buffers wrapped for the 11-on-12 device, cleared and presented 120 times with
// VSync and the frame-latency wait; then a resize and 10 presents more.
WindowResult WindowCase(Layer &l, IDXGIFactory4 *factory)
{
	WindowResult r;
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSW wc = {};
	wc.lpfnWndProc = ProbeWindowProc;
	wc.hInstance = instance;
	wc.lpszClassName = L"YavcuD3D12Probe";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU Direct3D 12 probe", WS_POPUP, 60, 60, (int)kW,
				    (int)kH, nullptr, nullptr, instance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	Pump();
	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = kW;
	sd.Height = kH;
	sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = 3;
	sd.Scaling = DXGI_SCALING_STRETCH;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
	ComPtr<IDXGISwapChain1> swap1;
	ComPtr<IDXGISwapChain3> swap;
	HRESULT hr = factory->CreateSwapChainForHwnd(l.queue.Get(), hwnd, &sd, nullptr, nullptr, &swap1);
	if (SUCCEEDED(hr))
		hr = swap1.As(&swap);
	if (FAILED(hr)) {
		std::printf("swap chain on the Direct3D 12 queue: FAIL (%s)\n", Hex("not made", hr).c_str());
		DestroyWindow(hwnd);
		return r;
	}
	swap->SetMaximumFrameLatency(1);
	HANDLE waitable = swap->GetFrameLatencyWaitableObject();
	std::array<ComPtr<ID3D11Texture2D>, 3> wrapped;
	std::array<ComPtr<ID3D11RenderTargetView>, 3> views;
	auto wrap = [&]() {
		const D3D11_RESOURCE_FLAGS flags = {D3D11_BIND_RENDER_TARGET, 0, 0, 0};
		for (UINT i = 0; i < 3; ++i) {
			ComPtr<ID3D12Resource> buffer;
			if (FAILED(swap->GetBuffer(i, IID_PPV_ARGS(&buffer))) ||
			    FAILED(l.on12->CreateWrappedResource(buffer.Get(), &flags, D3D12_RESOURCE_STATE_PRESENT,
								 D3D12_RESOURCE_STATE_PRESENT, IID_PPV_ARGS(&wrapped[i]))) ||
			    FAILED(l.device->CreateRenderTargetView(wrapped[i].Get(), nullptr, &views[i])))
				return false;
		}
		return true;
	};
	auto unwrap = [&]() {
		l.context->OMSetRenderTargets(0, nullptr, nullptr);
		for (UINT i = 0; i < 3; ++i) {
			views[i].Reset();
			wrapped[i].Reset();
		}
		l.context->ClearState();
		l.waitIdle();
	};
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	int waits_ok = 0, waits_late = 0, presents_ok = 0, shown = 0, intervals = 0;
	UINT last_count = 0;
	LONGLONG last_qpc = 0, interval_sum = 0;
	auto presentFrames = [&](int count) {
		for (int i = 0; i < count; ++i) {
			Pump();
			if (waitable)
				(WaitForSingleObjectEx(waitable, 1000, FALSE) == WAIT_OBJECT_0 ? waits_ok : waits_late) += 1;
			const UINT index = swap->GetCurrentBackBufferIndex();
			ID3D11Resource *buffer = wrapped[index].Get();
			l.on12->AcquireWrappedResources(&buffer, 1);
			const float colour[4] = {0.1f, (float)(i % 60) / 60.0f, 0.3f, 1.0f};
			l.context->ClearRenderTargetView(views[index].Get(), colour);
			l.on12->ReleaseWrappedResources(&buffer, 1);
			l.context->Flush();
			presents_ok += SUCCEEDED(swap->Present(1, 0)) ? 1 : 0;
			DXGI_FRAME_STATISTICS fs = {};
			if (SUCCEEDED(swap->GetFrameStatistics(&fs)) && fs.SyncQPCTime.QuadPart > 0 && fs.PresentCount != last_count) {
				if (last_count != 0 && fs.PresentCount == last_count + 1) {
					interval_sum += fs.SyncQPCTime.QuadPart - last_qpc;
					++intervals;
				}
				last_count = fs.PresentCount;
				last_qpc = fs.SyncQPCTime.QuadPart;
				++shown;
			}
		}
	};
	if (!wrap()) {
		std::printf("wrapping the back buffers: FAIL\n");
	} else {
		presentFrames(120);
		r.wait_pass = presents_ok == 120 && waits_ok >= 110;
		r.statistics_pass = shown >= 60;
		std::printf("frame-latency wait: %s (%d of 120 presents succeeded, the wait signalled %d times, timed out %d times)\n",
			    Result(r.wait_pass), presents_ok, waits_ok, waits_late);
		std::printf("frame statistics: %s (%d presents seen on the screen, mean interval %.3f ms over %d)\n",
			    Result(r.statistics_pass), shown,
			    intervals ? (double)interval_sum * 1000.0 / (double)frequency.QuadPart / intervals : 0.0, intervals);
		unwrap();
		hr = swap->ResizeBuffers(0, kW / 2, kH / 2, DXGI_FORMAT_UNKNOWN, sd.Flags);
		bool resized = SUCCEEDED(hr) && wrap();
		if (resized) {
			if (waitable)
				CloseHandle(waitable);
			waitable = swap->GetFrameLatencyWaitableObject();
			presents_ok = 0;
			presentFrames(10);
			resized = presents_ok == 10;
		}
		r.resize_pass = resized;
		std::printf("resize: %s (%s, %d of 10 presents after it)\n", Result(resized), Hex("ResizeBuffers", hr).c_str(),
			    presents_ok);
	}
	unwrap();
	if (waitable)
		CloseHandle(waitable);
	swap.Reset();
	swap1.Reset();
	DestroyWindow(hwnd);
	Pump();
	return r;
}

} // namespace

int main()
{
	ComPtr<IDXGIFactory4> factory;
	ComPtr<IDXGIAdapter1> adapter;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters1(0, &adapter))) {
		std::printf("No DXGI factory or no adapter 0.\nRESULT: FAIL\n");
		return 1;
	}
	DXGI_ADAPTER_DESC1 desc = {};
	adapter->GetDesc1(&desc);
	LARGE_INTEGER umd = {};
	adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd);
	std::printf("adapter 0: %ls, driver %u.%u.%u.%u\n", desc.Description, (unsigned)HIWORD(umd.HighPart),
		    (unsigned)LOWORD(umd.HighPart), (unsigned)HIWORD(umd.LowPart), (unsigned)LOWORD(umd.LowPart));

	Layer layer;
	std::string why;
	if (!MakeLayer(adapter.Get(), &layer, &why)) {
		std::printf("%s\nsummary: the 11-on-12 layer could not start\nRESULT: FAIL\n", why.c_str());
		return 1;
	}

	bool frames[2][2] = {}; // [read-write][way - 1]
	const DWORD accesses[2] = {DXGI_SHARED_RESOURCE_READ, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE};
	const char *access_names[2] = {"read-only", "read-write"};
	for (int a = 0; a < 2; ++a) {
		Producer producer;
		if (!MakeProducer(adapter.Get(), accesses[a], &producer, &why)) {
			std::printf("frames, %s handles: FAIL (%s)\n", access_names[a], why.c_str());
			continue;
		}
		for (int way = 1; way <= 2; ++way)
			frames[a][way - 1] = FramesCase(layer, producer, way, access_names[a]);
	}
	const char *amf = AmfCase(layer);
	const bool timing = TimingCase(layer);
	const WindowResult window = WindowCase(layer, factory.Get());

	std::printf("summary: frames way 1 read-only %s, way 2 read-only %s, way 1 read-write %s, way 2 read-write %s\n",
		    Result(frames[0][0]), Result(frames[0][1]), Result(frames[1][0]), Result(frames[1][1]));
	std::printf("summary: amf x2 on 11-on-12: %s\n", amf);
	std::printf("summary: timing queries %s, multithread protection %s\n", Result(timing), layer.multithread ? "yes" : "no");
	std::printf("summary: frame-latency wait %s, frame statistics %s, resize %s\n", Result(window.wait_pass),
		    Result(window.statistics_pass), Result(window.resize_pass));
	const bool any_way = frames[0][0] || frames[0][1] || frames[1][0] || frames[1][1];
	std::printf("RESULT: %s\n", any_way ? "PASS" : "FAIL (no way opened the frames)");
	return any_way ? 0 : 1;
}
```

- [ ] **Step 4: Build it**

Run: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo --target d3d12_probe`
Expected: the build ends without a warning; `build\app\tools\d3d12_probe\RelWithDebInfo\d3d12_probe.exe` exists.

- [ ] **Step 5: Run it and keep its output**

Run: `& build\app\tools\d3d12_probe\RelWithDebInfo\d3d12_probe.exe | Tee-Object -FilePath build\d3d12-probe-output.txt`
Expected: an `adapter 0:` line, one line per case, the four `summary:` lines and `RESULT: PASS` or `RESULT: FAIL`. Run it twice and compare the two outputs. A case that differs between the runs is reported as unsteady, with both outputs.

- [ ] **Step 6: Write the results note**

Create `docs/notes/d3d12-probe-results.md`. Fill it from the real output; nothing is guessed:

```markdown
# Direct3D 12 (11-on-12) probe results

Date: <the run's date>. GPU and driver: <the `adapter 0:` line>. Probe: `tools/d3d12_probe` (plan 16, task 1), run as
`build\app\tools\d3d12_probe\RelWithDebInfo\d3d12_probe.exe`, twice; <"both runs gave the same results" or which lines differed>.

## Summary
<the four summary lines, verbatim>

## What it means for plan 16
- Opening the capture's frames: <which ways passed>. `D3D12OutputDevice::openShared` tries way 1, then way 2 (plan decision 1);
  on this card it will use way <1 or 2>. <If both read-only ways failed and a read-write way passed: "Task 4 step 8 applies: the
  frame tap's handles need write access." Otherwise: "The frame tap's read-only handles are enough; Task 4 step 8 does not apply.">
- AMD's x2 on the 11-on-12 device: <PASS, FAIL or SKIPPED>. <FAIL: "Task 6's steps marked (only if AMD x2 failed) apply; plan
  17 is needed." Otherwise: "Auto and Always x2 run on Direct3D 12; Task 6's conditional steps do not apply.">
- Timing queries: <PASS/FAIL> (the scaling and generator timing figures need them); multithread protection: <yes/no> (AmfFrc
  needs it).
- Swap chain on the Direct3D 12 queue: frame-latency wait <PASS/FAIL>, display times <PASS/FAIL>, resize <PASS/FAIL>.

## Complete output
<the first run's output, verbatim, in a fenced block; then the second run's, if it differed>
```

- [ ] **Step 7: The gate**

If the summary's frames line has no PASS at all, stop here. Commit the note and report back: per the spec, plan 16 stops and the design is looked at again. Otherwise go on.

- [ ] **Step 8: Commit**

```bash
git add CMakeLists.txt tools/d3d12_probe docs/notes/d3d12-probe-results.md
git commit -m "Plan 16 task 1: the 11-on-12 probe and its results on this card"
```

---

### Task 2: The renderer's names, texts and setting

**Files:**
- Create: `src/core/renderer.h`, `src/core/renderer.cpp`, `tests/test_renderer.cpp`
- Modify: `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`, `src/CMakeLists.txt`, `tests/CMakeLists.txt`

**Interfaces:**
- Produces (namespace `yavcu`, header `core/renderer.h`):
  - `enum class Renderer { D3D11, D3D12 };`
  - `enum class RendererFailPoint { None, Device, Frames };`
  - `const char *RendererIniValue(Renderer renderer);` gives `"d3d11"` / `"d3d12"`
  - `bool ParseRenderer(const std::string &text, Renderer *renderer);` accepts only those two exact texts
  - `const char *RendererName(Renderer renderer);` gives `"Direct3D 11"` / `"Direct3D 12"`
  - `std::string RendererFallbackNoticeText(const std::string &reason);`
  - `const char *RendererFallbackNoticeTitle();` gives `"Direct3D 12 not used"`
  - `Settings::renderer` (type `Renderer`, default `Renderer::D3D11`), saved as `[video] renderer`.

- [ ] **Step 1: Write the failing unit tests**

Create `tests/test_renderer.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/renderer.h"
#include <string>

using yavcu::ParseRenderer;
using yavcu::Renderer;
using yavcu::RendererFallbackNoticeText;
using yavcu::RendererFallbackNoticeTitle;
using yavcu::RendererIniValue;
using yavcu::RendererName;

TEST(renderer_ini_values_and_names)
{
	CHECK(std::string(RendererIniValue(Renderer::D3D11)) == "d3d11");
	CHECK(std::string(RendererIniValue(Renderer::D3D12)) == "d3d12");
	CHECK(std::string(RendererName(Renderer::D3D11)) == "Direct3D 11");
	CHECK(std::string(RendererName(Renderer::D3D12)) == "Direct3D 12");
}

TEST(renderer_parse_takes_only_the_two_values)
{
	Renderer r = Renderer::D3D11;
	CHECK(ParseRenderer("d3d12", &r) && r == Renderer::D3D12);
	CHECK(ParseRenderer("d3d11", &r) && r == Renderer::D3D11);
	for (const char *bad : {"D3D12", "d3d10", "12", "", " d3d12", "direct3d 12"}) {
		r = Renderer::D3D12;
		CHECK(!ParseRenderer(bad, &r));
		CHECK(r == Renderer::D3D12); // unchanged
	}
}

TEST(renderer_fallback_notice)
{
	CHECK(RendererFallbackNoticeText("Could not create the Direct3D 12 device (0x887a0004)") ==
	      "Direct3D 12 could not be used, so the picture is drawn with Direct3D 11.\n\n"
	      "Reason: Could not create the Direct3D 12 device (0x887a0004)\n\n"
	      "The program tries Direct3D 12 again at the next start, or when you choose it again in Video > Renderer.");
	CHECK(std::string(RendererFallbackNoticeTitle()) == "Direct3D 12 not used");
}
```

In `tests/test_settings.cpp`, in `TEST(settings_round_trip)`, add after `a.window_geometry = ...;`:

```cpp
	a.renderer = yavcu::Renderer::D3D12;
```

and add at the end of the file:

```cpp
TEST(settings_renderer_is_written_and_read)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings s;
	CHECK(s.renderer == yavcu::Renderer::D3D11); // the default
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("\nrenderer=d3d11\n"));
	s.renderer = yavcu::Renderer::D3D12;
	CHECK(SaveSettings(path, s));
	CHECK(ReadBytes(path).contains("\nrenderer=d3d12\n"));
	CHECK(ReadBytes(path).contains("renderer: d3d11 or d3d12 (Video > Renderer)."));
	Settings back;
	QStringList warnings;
	CHECK(LoadSettings(path, &back, &warnings) == LoadResult::Loaded);
	CHECK(back.renderer == yavcu::Renderer::D3D12);
	CHECK(warnings.isEmpty());
}

TEST(settings_bad_renderer_reads_as_d3d11_with_a_warning)
{
	for (const char *value : {"d3d10", "D3D12", "12", ""}) {
		QTemporaryDir dir;
		CHECK(dir.isValid());
		const QString path = dir.filePath("yavcu.ini");
		CHECK(WriteBytes(path, QByteArray("[video]\nrenderer=") + value + "\nvsync=false\n"));
		Settings s;
		QStringList warnings;
		CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
		CHECK(s.renderer == yavcu::Renderer::D3D11);
		CHECK_EQ(s.vsync, false); // the rest of the section is kept
		CHECK_EQ(warnings.size(), 1);
		CHECK(!warnings.isEmpty() && warnings.first() == QStringLiteral("video.renderer=%1: expected d3d11 or d3d12; the default is used")
									.arg(QString::fromLatin1(value)));
	}
}
```

In `tests/CMakeLists.txt`, add `test_renderer.cpp` after `test_filter_file.cpp` in the test list.

- [ ] **Step 2: Run the tests to see them fail**

Run: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`
Expected: the build fails: `core/renderer.h` is not found, and `Settings` has no member `renderer`.

- [ ] **Step 3: Write `core/renderer`**

Create `src/core/renderer.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Renderer (plan 16): the graphics interface that presents the picture, its yavcu.ini value and its name, and the texts
// of a fallback from Direct3D 12 to Direct3D 11.
#pragma once
#include <string>

namespace yavcu {

enum class Renderer { D3D11, D3D12 };

// Checks only: where Direct3D 12 is made to fail (OutputStage::failRendererForCheck): building its device, or opening the
// capture's frames on it.
enum class RendererFailPoint { None, Device, Frames };

// "d3d11", "d3d12": the value of [video] renderer.
const char *RendererIniValue(Renderer renderer);
// The ini value back; false, with *renderer unchanged, for any other text (exact, lower case).
bool ParseRenderer(const std::string &text, Renderer *renderer);
// "Direct3D 11", "Direct3D 12": the Renderer status field, the status message and the reports.
const char *RendererName(Renderer renderer);
// The box shown once per run after a fallback from Direct3D 12, with the reason the output gave.
std::string RendererFallbackNoticeText(const std::string &reason);
const char *RendererFallbackNoticeTitle();

} // namespace yavcu
```

Create `src/core/renderer.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/renderer.h"

namespace yavcu {

const char *RendererIniValue(Renderer renderer)
{
	return renderer == Renderer::D3D12 ? "d3d12" : "d3d11";
}

bool ParseRenderer(const std::string &text, Renderer *renderer)
{
	if (text == "d3d11") {
		*renderer = Renderer::D3D11;
		return true;
	}
	if (text == "d3d12") {
		*renderer = Renderer::D3D12;
		return true;
	}
	return false;
}

const char *RendererName(Renderer renderer)
{
	return renderer == Renderer::D3D12 ? "Direct3D 12" : "Direct3D 11";
}

std::string RendererFallbackNoticeText(const std::string &reason)
{
	return "Direct3D 12 could not be used, so the picture is drawn with Direct3D 11.\n\nReason: " + reason +
	       "\n\nThe program tries Direct3D 12 again at the next start, or when you choose it again in Video > Renderer.";
}

const char *RendererFallbackNoticeTitle()
{
	return "Direct3D 12 not used";
}

} // namespace yavcu
```

In `src/CMakeLists.txt`, in `add_library(yavcu_core STATIC ...)`, add after `core/filter_rules.h core/filter_rules.cpp`:

```cmake
  core/renderer.h core/renderer.cpp
```

(move the closing `)` after it).

- [ ] **Step 4: Add the setting**

In `src/core/settings.h`, add `#include "core/renderer.h"` beside the other `core/` includes. In `struct Settings`, after `bool vsync = true;`, add:

```cpp
	// Video > Renderer (plan 16): the graphics interface of both windows' outputs; the preview follows the main window.
	Renderer renderer = Renderer::D3D11;
```

In `src/core/settings.cpp`, `ToIni`:
- In the header comment, replace `"; [video] vsync: true or false. frame_rate_limit:` with `"; [video] vsync: true or false. renderer: d3d11 or d3d12 (Video > Renderer). frame_rate_limit:` (the rest of that line unchanged).
- After `put("vsync", yes(s.vsync));`, add:

```cpp
	put("renderer", QString::fromLatin1(RendererIniValue(s.renderer)));
```

In the reading function, after `s.vsync = r.flag(QStringLiteral("video.vsync"), s.vsync);`, add:

```cpp
	const QString renderer_text =
		r.text(QStringLiteral("video.renderer"), QString::fromLatin1(RendererIniValue(s.renderer)));
	if (!ParseRenderer(renderer_text.toStdString(), &s.renderer))
		warnings->append(QStringLiteral("video.renderer=%1: expected d3d11 or d3d12; the default is used").arg(renderer_text));
```

- [ ] **Step 5: Run the unit tests**

Run: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo; & $CTest --test-dir build\app -C RelWithDebInfo -R '^unit$' --output-on-failure`
Expected: no compiler warning; `unit` passes, including `renderer_ini_values_and_names`, `renderer_parse_takes_only_the_two_values`, `renderer_fallback_notice`, `settings_renderer_is_written_and_read` and `settings_bad_renderer_reads_as_d3d11_with_a_warning`.

- [ ] **Step 6: Commit**

```bash
git add src/core/renderer.h src/core/renderer.cpp src/core/settings.h src/core/settings.cpp src/CMakeLists.txt tests/test_renderer.cpp tests/test_settings.cpp tests/CMakeLists.txt
git commit -m "Plan 16 task 2: the renderer's names and texts, and [video] renderer"
```

---

### Task 3: The output device interface, with today's Direct3D 11 code behind it

There is no change in behaviour. The proof is the existing checks passing unchanged.

**Files:**
- Create: `src/output/output_device.h`, `src/output/d3d11_output_device.h`, `src/output/d3d11_output_device.cpp`
- Modify: `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/CMakeLists.txt`

**Interfaces:**
- Consumes: `Renderer` (Task 2).
- Produces (namespace `yavcu`):
  - `class IOutputDevice` in `output/output_device.h`, with exactly these members:
    - `bool create(HWND hwnd, std::string *error)`, `void release()`, `Renderer renderer() const`
    - `ID3D11Device *device() const`, `ID3D11Device1 *device1() const`, `ID3D11DeviceContext *context() const`
    - `bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error)`
    - `void beginShared(ID3D11Texture2D *texture)`, `void endShared(ID3D11Texture2D *texture)`
    - `bool beginFrame()`, `ID3D11Texture2D *backBuffer() const`, `ID3D11RenderTargetView *target() const`
    - `uint32_t width() const`, `uint32_t height() const`
    - `HRESULT present(UINT sync_interval, UINT flags)`, `bool resize(uint32_t width, uint32_t height)`
    - `IDXGISwapChain1 *swapChain() const`, `bool tearing() const`, `HANDLE waitable() const`
  - `inline bool DeviceFail(std::string *error, const char *what, HRESULT hr)` writes `"what (0x%08lx)"` and returns false.
  - `class D3D11OutputDevice final : public IOutputDevice` in `output/d3d11_output_device.h`.
  - `D3D11Presenter` gains the private member `std::unique_ptr<IOutputDevice> out_;` and the private method `bool adoptDevice(std::unique_ptr<IOutputDevice> device, std::string *error);`.

- [ ] **Step 1: The interface**

Create `src/output/output_device.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <string>
#include "core/renderer.h"

namespace yavcu {

// The device and the swap chain a presenter draws with (plan 16): D3D11OutputDevice, or D3D12OutputDevice with a Direct3D 11
// device on top through Microsoft's 11-on-12 layer. The presenter does all its drawing with the Direct3D 11 interfaces this gives;
// only making the device and the swap chain, opening the capture's frames, getting the back buffer and presenting differ.
// Output thread only, like the presenter.
class IOutputDevice {
public:
	virtual ~IOutputDevice() = default;
	// Creates the device and a flip-model swap chain of 3 BGRA buffers on hwnd at the window's client size (at least 8 by 8), with
	// the maximum frame latency 1 and its waitable object. A failure releases everything and sets *error.
	virtual bool create(HWND hwnd, std::string *error) = 0;
	// Releases everything; create may be called again. The presenter has released every object it made on the device before.
	virtual void release() = 0;
	virtual Renderer renderer() const = 0;
	virtual ID3D11Device *device() const = 0;
	virtual ID3D11Device1 *device1() const = 0;
	virtual ID3D11DeviceContext *context() const = 0;
	// Opens one of the frame tap's NT handles (RingInfo, core/frame_message.h) as a texture of this device.
	virtual bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error) = 0;
	// Around every use of a texture openShared made: Direct3D 12's second way acquires and releases it; otherwise nothing.
	virtual void beginShared(ID3D11Texture2D *texture) = 0;
	virtual void endShared(ID3D11Texture2D *texture) = 0;
	// Starts drawing the next present: backBuffer() and target() are the buffer it shows and its render target view until
	// present(). False when there is none.
	virtual bool beginFrame() = 0;
	virtual ID3D11Texture2D *backBuffer() const = 0;
	virtual ID3D11RenderTargetView *target() const = 0;
	virtual uint32_t width() const = 0; // the back buffer's size in pixels
	virtual uint32_t height() const = 0;
	// Ends the frame begun by beginFrame and presents it (IDXGISwapChain::Present's arguments).
	virtual HRESULT present(UINT sync_interval, UINT flags) = 0;
	// A new back buffer size in pixels (neither 0); never between beginFrame and present.
	virtual bool resize(uint32_t width, uint32_t height) = 0;
	virtual IDXGISwapChain1 *swapChain() const = 0; // the frame statistics and the last present count
	virtual bool tearing() const = 0;               // DXGI_PRESENT_ALLOW_TEARING may be used
	virtual HANDLE waitable() const = 0;            // the frame-latency object, owned by the device; null without one
};

// "what (0x8007000e)" into *error; returns false.
inline bool DeviceFail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

} // namespace yavcu
```

- [ ] **Step 2: The Direct3D 11 device**

Create `src/output/d3d11_output_device.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <dxgi1_3.h>
#include "output/output_device.h"

namespace yavcu {

// Direct3D 11 output (plan 1's device and swap chain, moved here in plan 16): a Direct3D 11.1 device on adapter 0 (libobs's;
// shared textures need the same adapter) and a flip-discard swap chain whose buffer 0 is always the one drawn.
class D3D11OutputDevice final : public IOutputDevice {
public:
	~D3D11OutputDevice() override { release(); }
	bool create(HWND hwnd, std::string *error) override;
	void release() override;
	Renderer renderer() const override { return Renderer::D3D11; }
	ID3D11Device *device() const override { return device_.Get(); }
	ID3D11Device1 *device1() const override { return device1_.Get(); }
	ID3D11DeviceContext *context() const override { return context_.Get(); }
	bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error) override;
	void beginShared(ID3D11Texture2D *) override {}
	void endShared(ID3D11Texture2D *) override {}
	bool beginFrame() override;
	ID3D11Texture2D *backBuffer() const override { return back_.Get(); }
	ID3D11RenderTargetView *target() const override { return target_.Get(); }
	uint32_t width() const override { return width_; }
	uint32_t height() const override { return height_; }
	HRESULT present(UINT sync_interval, UINT flags) override;
	bool resize(uint32_t width, uint32_t height) override;
	IDXGISwapChain1 *swapChain() const override { return swap_.Get(); }
	bool tearing() const override { return tearing_; }
	HANDLE waitable() const override { return waitable_; }

private:
	bool createTarget();
	void setupPacing(); // latency 1 and the waitable handle; after creating or resizing the swap chain

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_;
	Microsoft::WRL::ComPtr<IDXGISwapChain2> swap2_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> back_;
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
	HANDLE waitable_ = nullptr; // owned: closed in release
	bool tearing_ = false;
	UINT swap_flags_ = 0;
	uint32_t width_ = 0;
	uint32_t height_ = 0;
};

} // namespace yavcu
```

Create `src/output/d3d11_output_device.cpp`. The body of `create` is `D3D11Presenter::init`'s device and swap chain code (from `CreateDXGIFactory1` to `setupPacing()`), moved without change of behaviour:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d11_output_device.h"
#include <d3d10.h>
#include <dxgi1_5.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace yavcu {

bool D3D11OutputDevice::create(HWND hwnd, std::string *error)
{
	release();
	// Every failure releases what was built, so a failed create never leaves a device that presents.
	auto fail = [this, error](const char *what, HRESULT hr) {
		release();
		return DeviceFail(error, what, hr);
	};
	ComPtr<IDXGIFactory2> factory;
	HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
	if (FAILED(hr))
		return fail("Could not create the DXGI factory", hr);
	// libobs renders on adapter 0; shared textures need the same adapter.
	ComPtr<IDXGIAdapter1> adapter;
	hr = factory->EnumAdapters1(0, &adapter);
	if (FAILED(hr))
		return fail("No graphics adapter was found", hr);

	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
			       D3D11_SDK_VERSION, &device_, nullptr, &context_);
	if (FAILED(hr))
		return fail("Could not create the Direct3D 11 device", hr);
	hr = device_.As(&device1_);
	if (FAILED(hr))
		return fail("Direct3D 11.1 is not available", hr);
	// AMF works on this device from the output thread's calls and its own worker threads.
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(device_.As(&multithread)))
		multithread->SetMultithreadProtected(TRUE);

	ComPtr<IDXGIFactory5> factory5;
	BOOL allow_tearing = FALSE;
	if (SUCCEEDED(factory.As(&factory5)) &&
	    SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing, sizeof(allow_tearing))))
		tearing_ = allow_tearing != FALSE;
	swap_flags_ = (tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

	RECT rc = {};
	GetClientRect(hwnd, &rc);
	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = (UINT)std::max<LONG>(rc.right - rc.left, 8);
	sd.Height = (UINT)std::max<LONG>(rc.bottom - rc.top, 8);
	sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = 3;
	sd.Scaling = DXGI_SCALING_STRETCH;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	sd.Flags = swap_flags_;
	hr = factory->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd, nullptr, nullptr, &swap_);
	if (FAILED(hr))
		return fail("Could not create the swap chain", hr);
	factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
	setupPacing();
	if (!createTarget())
		return fail("Could not create the render target", E_FAIL);
	return true;
}

void D3D11OutputDevice::release()
{
	target_.Reset();
	back_.Reset();
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap2_.Reset();
	swap_.Reset();
	if (context_) {
		// ClearState drops the context's own references to the objects released above; Flush then destroys them now instead
		// of later, so a new swap chain can be created on the same window.
		context_->ClearState();
		context_->Flush();
	}
	context_.Reset();
	device1_.Reset();
	device_.Reset();
	width_ = height_ = 0;
	tearing_ = false;
	swap_flags_ = 0;
}

bool D3D11OutputDevice::createTarget()
{
	back_.Reset();
	target_.Reset();
	if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&back_))))
		return false;
	D3D11_TEXTURE2D_DESC desc;
	back_->GetDesc(&desc);
	width_ = desc.Width;
	height_ = desc.Height;
	return SUCCEEDED(device_->CreateRenderTargetView(back_.Get(), nullptr, &target_));
}

void D3D11OutputDevice::setupPacing()
{
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap2_.Reset();
	if (!swap_ || FAILED(swap_.As(&swap2_)))
		return; // no waitable object: the presenter's waitForPace does not wait
	swap2_->SetMaximumFrameLatency(1);
	waitable_ = swap2_->GetFrameLatencyWaitableObject();
}

bool D3D11OutputDevice::openShared(HANDLE handle, ComPtr<ID3D11Texture2D> *texture, std::string *error)
{
	if (!device1_)
		return DeviceFail(error, "The Direct3D 11 output is not built", E_FAIL);
	const HRESULT hr = device1_->OpenSharedResource1(handle, IID_PPV_ARGS(texture->ReleaseAndGetAddressOf()));
	if (FAILED(hr))
		return DeviceFail(error, "Could not open a shared frame texture", hr);
	return true;
}

bool D3D11OutputDevice::beginFrame()
{
	if (!swap_)
		return false;
	return target_ || createTarget();
}

HRESULT D3D11OutputDevice::present(UINT sync_interval, UINT flags)
{
	return swap_ ? swap_->Present(sync_interval, flags) : E_FAIL;
}

bool D3D11OutputDevice::resize(uint32_t width, uint32_t height)
{
	if (!swap_)
		return false;
	context_->OMSetRenderTargets(0, nullptr, nullptr);
	target_.Reset();
	back_.Reset();
	if (FAILED(swap_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_flags_)))
		return false;
	setupPacing();
	return createTarget();
}

} // namespace yavcu
```

In `src/CMakeLists.txt`, in `add_library(yavcu_output STATIC ...)`, after `output/presenter.h`, add:

```cmake
  output/output_device.h
  output/d3d11_output_device.h output/d3d11_output_device.cpp
```

- [ ] **Step 3: The presenter's header**

In `src/output/d3d11_presenter.h`:
- Replace the includes `#include <dxgi1_3.h>` and `#include <dxgi1_5.h>` with `#include "output/output_device.h"` (keep `<windows.h>`, `<d3d11_1.h>`, `<wrl/client.h>` and the others).
- Replace `void *paceHandle() const override { return waitable_; }` with:

```cpp
	void *paceHandle() const override { return out_ ? out_->waitable() : nullptr; }
```

- In `private:`, replace `bool createTarget();` with:

```cpp
	// Takes the new device's interfaces and builds what lives on it (the scaling chain, the compiles ahead). On failure
	// everything is released and *error says why.
	bool adoptDevice(std::unique_ptr<IOutputDevice> device, std::string *error);
```

- Replace the member block from `Microsoft::WRL::ComPtr<ID3D11Device> device_;` through `void setupPacing(); ...` and `Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;` with:

```cpp
	// The device and the swap chain (plan 16); the three interfaces below are the presenter's own references to its device.
	std::unique_ptr<IOutputDevice> out_;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	UINT last_displayed_count_ = 0; // PresentCount of the last reported display time
	UINT last_present_count_ = 0;   // the swap chain's count of the last successful present(); 0: unknown
```

- Remove the members `back_w_`, `back_h_`, `tearing_` and `swap_flags_` from the end of the class (keep `frame_w_`, `frame_h_`, `have_frame_`).

- [ ] **Step 4: The presenter's code**

In `src/output/d3d11_presenter.cpp`:
- Add `#include "output/d3d11_output_device.h"` after `#include "output/d3d11_presenter.h"`.
- In `releaseAll()`, replace everything from `target_.Reset();` to the end of the function with:

```cpp
	captured_.Reset();
	captured_raw_.Reset();
	frame_view_.Reset();
	frame_.Reset();
	for (auto &t : ring_)
		t.Reset();
	chain_.release();
	last_displayed_count_ = 0;
	last_present_count_ = 0;
	// The presenter's references go first, so the device's release destroys the device and the swap chain now.
	context_.Reset();
	device1_.Reset();
	device_.Reset();
	if (out_) {
		out_->release();
		out_.reset();
	}
	frame_w_ = frame_h_ = 0;
	have_frame_ = false;
```

(Corrected during execution: master reset `last_displayed_count_` here, and the first version of this block dropped it.)

- Replace `D3D11Presenter::init` and `D3D11Presenter::createTarget` with:

```cpp
bool D3D11Presenter::init(void *hwnd_ptr, std::string *error)
{
	releaseAll();
	auto device = std::make_unique<D3D11OutputDevice>();
	if (!device->create(static_cast<HWND>(hwnd_ptr), error)) {
		releaseAll();
		return false;
	}
	return adoptDevice(std::move(device), error);
}

bool D3D11Presenter::adoptDevice(std::unique_ptr<IOutputDevice> device, std::string *error)
{
	out_ = std::move(device);
	device_ = out_->device();
	device1_ = out_->device1();
	context_ = out_->context();
	std::string chain_error;
	if (!chain_.init(device_.Get(), context_.Get(), &chain_error)) {
		releaseAll();
		if (error)
			*error = chain_error;
		return false;
	}
	if (detectionWanted())
		startDetector(); // compiled ahead for the new device
	if (adaptive_wanted_)
		startGenerator(); // compiled ahead; the textures come with the first ring
	return true;
}
```

- In `openRing`, replace the guard and the opening loop:

```cpp
	if (!out_)
		return Fail(error, "The output is not built", E_FAIL);
	// Everything is opened into temporaries first: a ring that does not open leaves the current one.
	std::array<ComPtr<ID3D11Texture2D>, kRingSlots> opened;
	for (uint32_t i = 0; i < kRingSlots; ++i) {
		if (!ring.handles[i])
			return Fail(error, "The frame ring has no shared texture", E_INVALIDARG);
		if (!out_->openShared(static_cast<HANDLE>(ring.handles[i]), &opened[i], error))
			return false;
	}
```

- In `acquire`, replace `context_->CopyResource(frame_.Get(), ring_[slot].Get());` with:

```cpp
	out_->beginShared(ring_[slot].Get());
	context_->CopyResource(frame_.Get(), ring_[slot].Get());
	out_->endShared(ring_[slot].Get());
```

- In `present`:
  - Replace the opening lines (from `if (!swap_)` through `context_->ClearRenderTargetView(target_.Get(), black);`) with:

```cpp
	if (!out_ || !out_->beginFrame())
		return false;
	ID3D11RenderTargetView *target = out_->target();
	const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	context_->OMSetRenderTargets(1, &target, nullptr);
	context_->ClearRenderTargetView(target, black);
```

  - Replace `const Size back{(int)back_w_, (int)back_h_};` with `const Size back{(int)out_->width(), (int)out_->height()};`.
  - Replace both `chain_.draw(view, frame_size, plan, target_.Get(), &failure)` calls' `target_.Get()` with `target`.
  - Replace the capture block's back buffer lookup with:

```cpp
	if (params.capture) {
		// Before Present: a flip-model back buffer is undefined afterwards.
		ID3D11Texture2D *back = out_->backBuffer();
		D3D11_TEXTURE2D_DESC desc;
		back->GetDesc(&desc);
		desc.BindFlags = 0;
		desc.MiscFlags = 0;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, &captured_)))
			context_->CopyResource(captured_.Get(), back);
	}
```

  - Replace the present at the end with:

```cpp
	const bool tear = !params.vsync && out_->tearing();
	const HRESULT hr = out_->present(params.vsync ? 1 : 0, tear ? DXGI_PRESENT_ALLOW_TEARING : 0);
	UINT count = 0;
	last_present_count_ = SUCCEEDED(hr) && SUCCEEDED(out_->swapChain()->GetLastPresentCount(&count)) ? count : 0;
	return SUCCEEDED(hr);
```

- Replace `resize`, `setupPacing` (delete it), `waitForPace` and the first line of `pollDisplayed`:

```cpp
bool D3D11Presenter::resize(uint32_t width, uint32_t height)
{
	if (!out_)
		return false;
	if (!width || !height)
		return true;
	context_->OMSetRenderTargets(0, nullptr, nullptr);
	return out_->resize(width, height);
}

bool D3D11Presenter::waitForPace(uint32_t timeout_ms)
{
	const HANDLE waitable = out_ ? out_->waitable() : nullptr;
	if (waitable)
		return WaitForSingleObjectEx(waitable, timeout_ms, FALSE) != WAIT_TIMEOUT;
	return true;
}
```

  In `pollDisplayed`, replace `if (!swap_ || FAILED(swap_->GetFrameStatistics(&fs)) || ...` with:

```cpp
	IDXGISwapChain1 *swap = out_ ? out_->swapChain() : nullptr;
	if (!swap || FAILED(swap->GetFrameStatistics(&fs)) || fs.SyncQPCTime.QuadPart <= 0)
```

- Remove `#include <d3d10.h>` from `d3d11_presenter.cpp` if nothing else in it uses `ID3D10Multithread`. Search with `rg -n ID3D10 src/output/d3d11_presenter.cpp`; if there is no hit, remove the include.

- [ ] **Step 5: Build and run every check**

Run: `.\build.bat`
Expected: no compiler warning. `unit`, `selftest`, `ui`, `plugins`, `filters` and `frc` pass, with the same check counts as before the change (compare with `master`'s numbers in HANDOFF: `selftest` 729 checks, `ui` 635 checks); `engine` fails only on its known sound lines. Behaviour has not changed, so any other failing line is a fault of this task.

- [ ] **Step 6: Commit**

```bash
git add src/output/output_device.h src/output/d3d11_output_device.h src/output/d3d11_output_device.cpp src/output/d3d11_presenter.h src/output/d3d11_presenter.cpp src/CMakeLists.txt
git commit -m "Plan 16 task 3: the output device interface, with the Direct3D 11 device and swap chain behind it"
```

---

### Task 4: The Direct3D 12 device, the renderer choice and the self-test on Direct3D 12

**Files:**
- Create: `src/output/d3d12_output_device.h`, `src/output/d3d12_output_device.cpp`
- Modify: `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/CMakeLists.txt`, `src/app/selftest.h`, `src/app/selftest.cpp`, `src/app/selftest_scaling.h`, `src/app/selftest_scaling.cpp`, `src/app/selftest_preview.cpp`, `src/app/main.cpp`, `tests/CMakeLists.txt`; conditionally `src/engine/frame_tap.cpp` (step 8)

**Interfaces:**
- Consumes: `IOutputDevice`, `DeviceFail`, `D3D11OutputDevice` (Task 3); `Renderer`, `RendererName`, `ParseRenderer` (Task 2).
- Produces:
  - `class D3D12OutputDevice final : public IOutputDevice` (`output/d3d12_output_device.h`).
  - On `IPresenter`: `virtual void setRenderer(Renderer wanted)` (default does nothing) and `virtual Renderer rendererInUse() const` (default `Renderer::D3D11`).
  - On `OutputStage`: `void setRenderer(Renderer renderer)`, `Renderer rendererInUse() const`, `uint64_t buildCount() const`.
  - `int RunSelfTest(const std::string &report_path, Renderer renderer = Renderer::D3D11);`
  - `void CheckScaling(OutputStage &stage, bool bench = true);`
  - The ctest entry `selftest-d3d12` with report `build\app\selftest-d3d12-report.txt`.

- [ ] **Step 1: Write the failing check first: the self-test on Direct3D 12**

In `tests/CMakeLists.txt`, after the `selftest` entry's `set_tests_properties(...)`, add:

```cmake
# Plan 16: the self-test again with every output stage on Direct3D 12 (the benches on devices of their own are left out, and the
# renderer fallback section runs). About as long as the self-test less its two benches.
add_test(NAME selftest-d3d12
  COMMAND yavcu --selftest "${CMAKE_BINARY_DIR}/selftest-d3d12-report.txt" --renderer d3d12
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
set_tests_properties(selftest-d3d12 PROPERTIES TIMEOUT 240)
```

Run: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo; & $CTest --test-dir build\app -C RelWithDebInfo -R '^selftest-d3d12$' --output-on-failure`
Expected: FAIL: `yavcu.exe` prints its usage (it does not know `--renderer`) and returns 2.

- [ ] **Step 2: The presenter interface**

In `src/output/presenter.h`, add `#include "core/renderer.h"` after `#include "core/scaling.h"`. In `class IPresenter`, before `virtual const char *apiName() const = 0;`, add:

```cpp
	// Video > Renderer (plan 16). setRenderer: the renderer the next init builds, called by the output stage before an init (on
	// the thread that inits) when the choice was made anew. rendererInUse: the renderer of the last successful init, from any
	// thread. The defaults: Direct3D 11 only.
	virtual void setRenderer(Renderer wanted) { (void)wanted; }
	virtual Renderer rendererInUse() const { return Renderer::D3D11; }
```

- [ ] **Step 3: The Direct3D 12 device**

Create `src/output/d3d12_output_device.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <array>
#include "output/output_device.h"

namespace yavcu {

// Direct3D 12 output (plan 16): a Direct3D 12 device on adapter 0, its direct command queue and a flip-model swap chain on that
// queue, with a Direct3D 11 device on top through Microsoft's 11-on-12 layer, so the presenter's Direct3D 11 code draws into
// Direct3D 12 back buffers. Each back buffer is wrapped once; beginFrame acquires the current one, and present() releases it,
// hands the Direct3D 11 work to the queue (Flush) and presents. The capture's frames are opened one of two ways (plan decision 1).
// Output thread only, like the presenter.
class D3D12OutputDevice final : public IOutputDevice {
public:
	~D3D12OutputDevice() override { release(); }
	bool create(HWND hwnd, std::string *error) override;
	void release() override;
	Renderer renderer() const override { return Renderer::D3D12; }
	ID3D11Device *device() const override { return device_.Get(); }
	ID3D11Device1 *device1() const override { return device1_.Get(); }
	ID3D11DeviceContext *context() const override { return context_.Get(); }
	bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error) override;
	void beginShared(ID3D11Texture2D *texture) override;
	void endShared(ID3D11Texture2D *texture) override;
	bool beginFrame() override;
	ID3D11Texture2D *backBuffer() const override { return current_ < kBuffers ? wrapped_[current_].Get() : nullptr; }
	ID3D11RenderTargetView *target() const override { return current_ < kBuffers ? targets_[current_].Get() : nullptr; }
	uint32_t width() const override { return width_; }
	uint32_t height() const override { return height_; }
	HRESULT present(UINT sync_interval, UINT flags) override;
	bool resize(uint32_t width, uint32_t height) override;
	IDXGISwapChain1 *swapChain() const override { return swap_.Get(); }
	bool tearing() const override { return tearing_; }
	HANDLE waitable() const override { return waitable_; }

private:
	static constexpr UINT kBuffers = 3;
	bool wrapBuffers();    // wraps the swap chain's buffers and makes their views; takes the size
	void releaseBuffers(); // the wrapped buffers and their views (the render targets unbound first)
	void endFrame();       // releases the acquired buffer and hands the Direct3D 11 work to the queue
	void waitForQueue();   // the queue done with everything handed to it (at most 2 s)
	void setupPacing();

	Microsoft::WRL::ComPtr<ID3D12Device> device12_;
	Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
	Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
	HANDLE fence_event_ = nullptr; // owned
	UINT64 fence_value_ = 0;
	Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<ID3D11On12Device> on12_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, kBuffers> wrapped_;
	std::array<Microsoft::WRL::ComPtr<ID3D11RenderTargetView>, kBuffers> targets_;
	UINT current_ = kBuffers; // the buffer beginFrame acquired; kBuffers: none
	int shared_way_ = 0;      // 0 none opened yet; 1 OpenSharedResource1; 2 OpenSharedHandle and wrapped
	HANDLE waitable_ = nullptr; // owned
	bool tearing_ = false;
	UINT swap_flags_ = 0;
	uint32_t width_ = 0;
	uint32_t height_ = 0;
};

} // namespace yavcu
```

Create `src/output/d3d12_output_device.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d12_output_device.h"
#include <d3d10.h>
#include <dxgi1_5.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace yavcu {

bool D3D12OutputDevice::create(HWND hwnd, std::string *error)
{
	release();
	// Every failure releases what was built; the text is the fallback's reason (plan 16).
	auto fail = [this, error](const char *what, HRESULT hr) {
		release();
		return DeviceFail(error, what, hr);
	};
	ComPtr<IDXGIFactory4> factory;
	HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
	if (FAILED(hr))
		return fail("Could not create the DXGI factory", hr);
	// libobs renders on adapter 0; shared textures need the same adapter.
	ComPtr<IDXGIAdapter1> adapter;
	hr = factory->EnumAdapters1(0, &adapter);
	if (FAILED(hr))
		return fail("No graphics adapter was found", hr);
	hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device12_));
	if (FAILED(hr))
		return fail("Could not create the Direct3D 12 device", hr);
	D3D12_COMMAND_QUEUE_DESC qd = {};
	qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	hr = device12_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_));
	if (FAILED(hr))
		return fail("Could not create the Direct3D 12 command queue", hr);
	hr = device12_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
	if (FAILED(hr))
		return fail("Could not create the Direct3D 12 fence", hr);
	fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (!fence_event_)
		return fail("Could not create the Direct3D 12 fence's event", HRESULT_FROM_WIN32(GetLastError()));

	ComPtr<IDXGIFactory5> factory5;
	BOOL allow_tearing = FALSE;
	if (SUCCEEDED(factory.As(&factory5)) &&
	    SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing, sizeof(allow_tearing))))
		tearing_ = allow_tearing != FALSE;
	swap_flags_ = (tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
	// The same swap chain as Direct3D 11's, made on the queue.
	RECT rc = {};
	GetClientRect(hwnd, &rc);
	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = (UINT)std::max<LONG>(rc.right - rc.left, 8);
	sd.Height = (UINT)std::max<LONG>(rc.bottom - rc.top, 8);
	sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = kBuffers;
	sd.Scaling = DXGI_SCALING_STRETCH;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	sd.Flags = swap_flags_;
	ComPtr<IDXGISwapChain1> swap1;
	hr = factory->CreateSwapChainForHwnd(queue_.Get(), hwnd, &sd, nullptr, nullptr, &swap1);
	if (FAILED(hr))
		return fail("Could not create the Direct3D 12 swap chain", hr);
	hr = swap1.As(&swap_);
	if (FAILED(hr))
		return fail("The Direct3D 12 swap chain has no IDXGISwapChain3", hr);
	factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

	IUnknown *queues[] = {queue_.Get()};
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	hr = D3D11On12CreateDevice(device12_.Get(), D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2, queues, 1, 0, &device_, &context_,
				   nullptr);
	if (FAILED(hr))
		return fail("The 11-on-12 layer could not start", hr);
	hr = device_.As(&device1_);
	if (FAILED(hr))
		return fail("Direct3D 11.1 is not available on the 11-on-12 layer", hr);
	hr = device_.As(&on12_);
	if (FAILED(hr))
		return fail("The 11-on-12 layer has no ID3D11On12Device", hr);
	// AMF works on this device from the output thread's calls and its own worker threads, as on Direct3D 11.
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(device_.As(&multithread)))
		multithread->SetMultithreadProtected(TRUE);
	if (!wrapBuffers())
		return fail("Could not wrap the Direct3D 12 back buffers", E_FAIL);
	setupPacing();
	return true;
}

bool D3D12OutputDevice::wrapBuffers()
{
	DXGI_SWAP_CHAIN_DESC1 desc = {};
	if (FAILED(swap_->GetDesc1(&desc)))
		return false;
	width_ = desc.Width;
	height_ = desc.Height;
	const D3D11_RESOURCE_FLAGS flags = {D3D11_BIND_RENDER_TARGET, 0, 0, 0};
	for (UINT i = 0; i < kBuffers; ++i) {
		ComPtr<ID3D12Resource> buffer;
		if (FAILED(swap_->GetBuffer(i, IID_PPV_ARGS(&buffer))))
			return false;
		// No Direct3D 12 command touches the buffers: they stay in the present state between frames (plan decision 9).
		if (FAILED(on12_->CreateWrappedResource(buffer.Get(), &flags, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PRESENT,
							IID_PPV_ARGS(&wrapped_[i]))))
			return false;
		if (FAILED(device_->CreateRenderTargetView(wrapped_[i].Get(), nullptr, &targets_[i])))
			return false;
	}
	return true;
}

void D3D12OutputDevice::releaseBuffers()
{
	if (context_)
		context_->OMSetRenderTargets(0, nullptr, nullptr);
	for (UINT i = 0; i < kBuffers; ++i) {
		targets_[i].Reset();
		wrapped_[i].Reset();
	}
	current_ = kBuffers;
}

void D3D12OutputDevice::waitForQueue()
{
	if (!queue_ || !fence_ || !fence_event_)
		return;
	const UINT64 value = ++fence_value_;
	if (FAILED(queue_->Signal(fence_.Get(), value)))
		return;
	// A removed device reports UINT64_MAX as done, so this does not wait then; otherwise at most 2 s.
	if (fence_->GetCompletedValue() < value && SUCCEEDED(fence_->SetEventOnCompletion(value, fence_event_)))
		WaitForSingleObject(fence_event_, 2000);
}

void D3D12OutputDevice::setupPacing()
{
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	if (!swap_)
		return;
	swap_->SetMaximumFrameLatency(1);
	waitable_ = swap_->GetFrameLatencyWaitableObject();
}

void D3D12OutputDevice::release()
{
	if (context_ && current_ < kBuffers)
		endFrame();
	releaseBuffers();
	// Plan decision 10: the layer hands its work and its deferred releases to the queue, the queue finishes, then the swap chain
	// and the devices go, so a new swap chain can be made on the same window.
	if (context_) {
		context_->ClearState();
		context_->Flush();
	}
	waitForQueue();
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap_.Reset();
	on12_.Reset();
	device1_.Reset();
	context_.Reset();
	device_.Reset();
	fence_.Reset();
	queue_.Reset();
	device12_.Reset();
	if (fence_event_) {
		CloseHandle(fence_event_);
		fence_event_ = nullptr;
	}
	fence_value_ = 0;
	shared_way_ = 0;
	tearing_ = false;
	swap_flags_ = 0;
	width_ = height_ = 0;
}

bool D3D12OutputDevice::openShared(HANDLE handle, ComPtr<ID3D11Texture2D> *texture, std::string *error)
{
	if (!device1_)
		return DeviceFail(error, "The Direct3D 12 output is not built", E_FAIL);
	HRESULT hr = E_FAIL;
	if (shared_way_ != 2) {
		// Way 1: the 11-on-12 device opens the frame tap's handle itself, as Direct3D 11 does.
		hr = device1_->OpenSharedResource1(handle, IID_PPV_ARGS(texture->ReleaseAndGetAddressOf()));
		if (SUCCEEDED(hr)) {
			shared_way_ = 1;
			return true;
		}
		if (shared_way_ == 1)
			return DeviceFail(error, "The capture's frames could not be opened on Direct3D 12", hr);
	}
	// Way 2: Direct3D 12 opens it and the layer wraps it; each use is acquired and released (beginShared, endShared).
	ComPtr<ID3D12Resource> resource;
	hr = device12_->OpenSharedHandle(handle, IID_PPV_ARGS(&resource));
	if (FAILED(hr))
		return DeviceFail(error, "The capture's frames could not be opened on Direct3D 12", hr);
	const D3D11_RESOURCE_FLAGS flags = {D3D11_BIND_SHADER_RESOURCE, 0, 0, 0};
	hr = on12_->CreateWrappedResource(resource.Get(), &flags, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON,
					  IID_PPV_ARGS(texture->ReleaseAndGetAddressOf()));
	if (FAILED(hr))
		return DeviceFail(error, "The capture's frames could not be opened on Direct3D 12", hr);
	shared_way_ = 2;
	return true;
}

void D3D12OutputDevice::beginShared(ID3D11Texture2D *texture)
{
	if (shared_way_ != 2 || !texture)
		return;
	ID3D11Resource *resource = texture;
	on12_->AcquireWrappedResources(&resource, 1);
}

void D3D12OutputDevice::endShared(ID3D11Texture2D *texture)
{
	if (shared_way_ != 2 || !texture)
		return;
	ID3D11Resource *resource = texture;
	on12_->ReleaseWrappedResources(&resource, 1);
}

bool D3D12OutputDevice::beginFrame()
{
	if (!swap_)
		return false;
	if (current_ < kBuffers)
		return true; // begun and not presented yet
	const UINT index = swap_->GetCurrentBackBufferIndex();
	if (index >= kBuffers || !wrapped_[index])
		return false;
	ID3D11Resource *buffer = wrapped_[index].Get();
	on12_->AcquireWrappedResources(&buffer, 1);
	current_ = index;
	return true;
}

void D3D12OutputDevice::endFrame()
{
	if (current_ < kBuffers) {
		// The render targets are unbound before the buffer goes back to Direct3D 12 (plan decision 9).
		context_->OMSetRenderTargets(0, nullptr, nullptr);
		ID3D11Resource *buffer = wrapped_[current_].Get();
		on12_->ReleaseWrappedResources(&buffer, 1);
		current_ = kBuffers;
	}
	// The Direct3D 11 work goes to the queue before the present that shows it.
	context_->Flush();
}

HRESULT D3D12OutputDevice::present(UINT sync_interval, UINT flags)
{
	if (!swap_)
		return E_FAIL;
	endFrame();
	return swap_->Present(sync_interval, flags);
}

bool D3D12OutputDevice::resize(uint32_t width, uint32_t height)
{
	if (!swap_)
		return false;
	if (current_ < kBuffers)
		endFrame();
	releaseBuffers();
	// The wrapped buffers are gone only once the layer has handed its work to the queue and the queue has done it. No ClearState
	// here: the presenter's other bound state (the scaling chain's) must survive a resize, as on Direct3D 11.
	context_->Flush();
	waitForQueue();
	if (FAILED(swap_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_flags_)))
		return false;
	setupPacing();
	return wrapBuffers();
}

} // namespace yavcu
```

In `src/CMakeLists.txt`, in `yavcu_output`'s list, after `output/d3d11_output_device.h output/d3d11_output_device.cpp`, add `output/d3d12_output_device.h output/d3d12_output_device.cpp`. Change `target_link_libraries(yavcu_output PUBLIC yavcu_core PRIVATE d3d11 dxgi d3dcompiler version)` to:

```cmake
target_link_libraries(yavcu_output PUBLIC yavcu_core PRIVATE d3d11 d3d12 dxgi d3dcompiler version)
```

- [ ] **Step 4: The presenter builds the chosen renderer**

In `src/output/d3d11_presenter.h`, add `#include <atomic>`. Replace `const char *apiName() const override { return "Direct3D 11"; }` with:

```cpp
	const char *apiName() const override { return RendererName(in_use_.load()); }
	void setRenderer(Renderer wanted) override { wanted_ = wanted; }
	Renderer rendererInUse() const override { return in_use_.load(); }
```

In `private:`, after `std::unique_ptr<IOutputDevice> out_;`, add:

```cpp
	Renderer wanted_ = Renderer::D3D11;              // the renderer the next init builds (setRenderer)
	std::atomic<Renderer> in_use_{Renderer::D3D11}; // the last successful init's; read from any thread (plan decision 7)
```

In `src/output/d3d11_presenter.cpp`, add `#include "output/d3d12_output_device.h"`. In `init`, replace `auto device = std::make_unique<D3D11OutputDevice>();` with:

```cpp
	std::unique_ptr<IOutputDevice> device;
	if (wanted_ == Renderer::D3D12)
		device = std::make_unique<D3D12OutputDevice>();
	else
		device = std::make_unique<D3D11OutputDevice>();
```

In `adoptDevice`, after `out_ = std::move(device);`, add:

```cpp
	in_use_ = out_->renderer();
```

- [ ] **Step 5: The output stage passes the choice and counts builds**

In `src/output/output_stage.h`, add `#include "core/renderer.h"` beside the other `core/` includes. In `public:`, after `void rebuild();`, add:

```cpp
	// Video > Renderer (plan 16), from any thread. Before start() the choice is used by start()'s build; after it the output is
	// built again at once (rebuild()). Called again with the same renderer it builds again too, and the presenter forgets that
	// the capture's frames could not be opened on Direct3D 12 (plan decision 4).
	void setRenderer(Renderer renderer);
	// The renderer of the output now built (Direct3D 11 after a fallback), from any thread.
	Renderer rendererInUse() const { return renderer_in_use_.load(); }
	// Successful builds of the output (start() and every rebuild) since the stage was made, from any thread.
	uint64_t buildCount() const { return build_count_.load(); }
```

In `private:`, add:

```cpp
	// Plan 16: the renderer choice (any thread) and its serial; the serial last handed to the presenter (the thread that inits:
	// start()'s caller, then the output thread); the renderer in use and the builds.
	void applyRendererChoice();
	std::atomic<Renderer> renderer_wanted_{Renderer::D3D11};
	std::atomic<uint32_t> renderer_serial_{0};
	uint32_t renderer_serial_applied_ = 0;
	std::atomic<Renderer> renderer_in_use_{Renderer::D3D11};
	std::atomic<uint64_t> build_count_{0};
```

In `src/output/output_stage.cpp`, after `OutputStage::rebuild()`, add:

```cpp
void OutputStage::setRenderer(Renderer renderer)
{
	renderer_wanted_ = renderer;
	++renderer_serial_; // after the choice: a reader that sees the new serial sees the new choice
	rebuild();
}

void OutputStage::applyRendererChoice()
{
	const uint32_t serial = renderer_serial_.load();
	if (serial == renderer_serial_applied_)
		return;
	renderer_serial_applied_ = serial;
	presenter_->setRenderer(renderer_wanted_.load());
}
```

In `OutputStage::start`, replace `const bool ok = presenter_->init(hwnd, &init_error);` with:

```cpp
	applyRendererChoice();
	const bool ok = presenter_->init(hwnd, &init_error);
```

and after the `if (!ok) { ... return false; }` block, add:

```cpp
	renderer_in_use_ = presenter_->rendererInUse();
	++build_count_;
```

In `OutputStage::run`'s rebuild, replace:

```cpp
				const bool ok = presenter_->init(hwnd_, &error);
```

with:

```cpp
				applyRendererChoice();
				const bool ok = presenter_->init(hwnd_, &error);
```

Replace `std::string("Could not build the Direct3D 11 output again.")` with:

```cpp
std::string("Could not build the ") + RendererName(renderer_wanted_.load()) + " output again."
```

and inside `if (ok) {`, as its first two lines, add:

```cpp
					renderer_in_use_ = presenter_->rendererInUse();
					++build_count_;
```

- [ ] **Step 6: The self-test takes the renderer**

`src/app/selftest.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include "core/renderer.h"

namespace yavcu {

// Runs the engine, the frame tap and the output with a synthetic source. Writes one line per check to report_path and stdout.
// Returns 0 when every check passed. renderer (plan 16): the renderer of every output stage the self-test makes. The ctest entry
// selftest-d3d12 runs it with Direct3D 12; then the benches on devices of their own are left out and the renderer fallback
// section runs.
int RunSelfTest(const std::string &report_path, Renderer renderer = Renderer::D3D11);

} // namespace yavcu
```

`src/app/selftest_scaling.h`: replace `void CheckScaling(OutputStage &stage);` with:

```cpp
// bench false (the Direct3D 12 run, plan 16): the still frames on a device of their own are left out.
void CheckScaling(OutputStage &stage, bool bench = true);
```

`src/app/selftest_scaling.cpp`: replace the function's first lines:

```cpp
void CheckScaling(OutputStage &stage, bool bench)
{
	if (bench)
		CheckScalingBench();
	else
		Line("the scaling filters' still frames on a device of their own are left out of this run");
```

`src/app/selftest_preview.cpp`: after `OutputStage preview_stage(engine.previewFrames(), std::make_unique<D3D11Presenter>());`, add:

```cpp
		preview_stage.setRenderer(main_stage.rendererInUse()); // the preview follows the main window (plan 16)
```

`src/app/selftest.cpp`:
- Add `#include "core/renderer.h"`.
- In `class FlakyPresenter`, after `const char *apiName() const override { return inner_->apiName(); }`, add:

```cpp
	void setRenderer(Renderer wanted) override { inner_->setRenderer(wanted); }
	Renderer rendererInUse() const override { return inner_->rendererInUse(); }
```

- Change `void CheckRecovery(IFrameSource &frames, HINSTANCE instance)` to `void CheckRecovery(IFrameSource &frames, HINSTANCE instance, Renderer renderer)`. After `OutputStage stage(frames, std::move(flaky_owned));`, add `stage.setRenderer(renderer);`.
- Change `int RunSelfTest(const std::string &report_path)` to `int RunSelfTest(const std::string &report_path, Renderer renderer)`. After the line that prints the monitor refresh rate, add:

```cpp
	Line(std::string("renderer: ") + RendererName(renderer));
```

- After `OutputStage stage(engine.tap(), std::make_unique<D3D11Presenter>());`, add `stage.setRenderer(renderer);`. Replace `Check(stage_ok, "Direct3D 11 output starts");` with:

```cpp
	Check(stage_ok, std::string(RendererName(renderer)) + " output starts");
	Check(stage.rendererInUse() == renderer && std::string(stage.apiName()) == RendererName(renderer),
	      std::string("the output runs on ") + RendererName(renderer) + " (no fallback)");
```

- Replace `CheckScaling(stage);` with `CheckScaling(stage, renderer == Renderer::D3D11);`.
- Replace `CheckGeneratorBench();` with:

```cpp
	if (renderer == Renderer::D3D11)
		CheckGeneratorBench();
	else
		Line("the generator's bench on a device of its own is left out of this run");
```

- Replace `CheckRecovery(engine.frames(), wc.hInstance);` with `CheckRecovery(engine.frames(), wc.hInstance, renderer);`.

- [ ] **Step 7: The command line**

In `src/app/main.cpp`:
- Add `#include "core/renderer.h"`.
- In `PrintUsage`, replace `"       yavcu --selftest <report>\n"` with `"       yavcu --selftest <report> [--renderer d3d11|d3d12]\n"`.
- After the `--limit` block (after its `argc -= 2;` and closing brace), add:

```cpp
	// --renderer d3d11|d3d12 (plan 16): with --selftest after the report; taken off here, after --limit.
	yavcu::Renderer renderer = yavcu::Renderer::D3D11;
	if (argc >= 5 && std::string(argv[1]) == "--selftest" && std::string(argv[argc - 2]) == "--renderer") {
		if (!yavcu::ParseRenderer(argv[argc - 1], &renderer)) {
			std::fprintf(stderr, "The renderer %s is not d3d11 or d3d12.\n", argv[argc - 1]);
			PrintUsage();
			return 2;
		}
		argc -= 2;
	}
```

- Replace `return yavcu::RunSelfTest(report);` with `return yavcu::RunSelfTest(report, renderer);`.

- [ ] **Step 8: (only if Task 1's note says both read-only ways failed and a read-write way passed) Write access in the frame tap**

In `src/engine/frame_tap.cpp`, `ensureRing`, replace `resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr,` with:

```cpp
resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr,
```

and put this comment above the `for` loop: `// Read and write access: Direct3D 12 opens the handles only with both (plan 16, docs/notes/d3d12-probe-results.md).` If the note does not say this, skip the step and say in the report that it was skipped.

- [ ] **Step 9: Build and run the checks**

Run: `.\build.bat`
Expected: no compiler warning. `selftest-d3d12` passes; its report starts with `renderer: Direct3D 12`, and it has `[PASS] Direct3D 12 output starts` and `[PASS] the output runs on Direct3D 12 (no fallback)`. `selftest` passes as before, with one more check (`the output runs on Direct3D 11 (no fallback)`); its `Direct3D 11 output starts` line keeps its text. `unit`, `ui`, `plugins`, `filters` and `frc` pass; `engine` fails only on its known lines. Report the `selftest-d3d12` time and check count. If its lines fail where `selftest`'s pass, that is the 11-on-12 path's fault and this task's to fix, unless it is on the known list.

- [ ] **Step 10: Commit**

```bash
git add src/output src/CMakeLists.txt src/app/selftest.h src/app/selftest.cpp src/app/selftest_scaling.h src/app/selftest_scaling.cpp src/app/selftest_preview.cpp src/app/main.cpp tests/CMakeLists.txt
git commit -m "Plan 16 task 4: the Direct3D 12 output device, the renderer choice, and the self-test on Direct3D 12"
```

(Add `src/engine/frame_tap.cpp` if step 8 applied.)

---

### Task 5: The fallback to Direct3D 11

**Files:**
- Create: `src/app/selftest_renderer.h`, `src/app/selftest_renderer.cpp`
- Modify: `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/app/selftest.cpp`, `src/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 4's presenter and stage calls; `RendererFailPoint` (Task 2).
- Produces:
  - On `IPresenter`: `virtual bool takeRendererFallback(std::string *reason)` (default false), `virtual bool takeRebuildNeeded()` (default false), `virtual void failRendererForCheck(RendererFailPoint point)` (default does nothing).
  - On `OutputStage`: `bool takeRendererFallback(std::string *reason)` and `void failRendererForCheck(RendererFailPoint point)`.
  - `void CheckRendererFallback(IFrameSource &frames, HINSTANCE instance);` in `app/selftest_renderer.h`.

- [ ] **Step 1: Write the failing check: the self-test's fallback section**

Create `src/app/selftest_renderer.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>

namespace yavcu {
class IFrameSource;

// The fallback from Direct3D 12 to Direct3D 11 (plan 16), on an output stage and a window of its own, on the 30 fps pattern:
// Direct3D 12 made to fail at its device, then chosen again without the failure, then made to fail at the capture's frames,
// then a rebuild that stays on Direct3D 11; the renderer in use, the fallbacks taken with their reasons, the frames presented
// and the log. Only in the Direct3D 12 run (selftest-d3d12).
void CheckRendererFallback(IFrameSource &frames, HINSTANCE instance);

} // namespace yavcu
```

Create `src/app/selftest_renderer.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_renderer.h"
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/clock.h"
#include "core/renderer.h"
#include "output/d3d11_presenter.h"
#include "output/output_stage.h"

namespace yavcu {
namespace {

using selftest::Check;
using selftest::Line;
using selftest::PumpFor;

// Waits at most timeout_ms until the stage has built more than `builds` times.
bool WaitForBuilds(OutputStage &stage, uint64_t builds, unsigned long timeout_ms)
{
	const uint64_t start = NowNs();
	while (stage.buildCount() <= builds) {
		if (NowNs() - start >= (uint64_t)timeout_ms * 1'000'000ull)
			return false;
		PumpFor(20);
	}
	return true;
}

// Takes every fallback the stage holds; *last gets the last reason.
int TakeFallbacks(OutputStage &stage, std::string *last)
{
	int count = 0;
	std::string reason;
	while (stage.takeRendererFallback(&reason)) {
		++count;
		*last = reason;
	}
	return count;
}

uint64_t PresentedIn(OutputStage &stage, unsigned long ms)
{
	const uint64_t before = stage.stats().presented;
	PumpFor(ms);
	return stage.stats().presented - before;
}

bool InUse(OutputStage &stage, Renderer renderer)
{
	return stage.rendererInUse() == renderer && std::string(stage.apiName()) == RendererName(renderer);
}

} // namespace

void CheckRendererFallback(IFrameSource &frames, HINSTANCE instance)
{
	Line("renderer fallback (plan 16)");
	WNDCLASSW wc = {};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = instance;
	wc.lpszClassName = L"YavcuSelfTestRenderer";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU self-test renderer", WS_POPUP, 720, 460, 640, 360,
				    nullptr, nullptr, instance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	OutputStage stage(frames, std::make_unique<D3D11Presenter>());
	std::mutex texts_mutex;
	std::vector<std::string> texts;
	stage.setLog([&](const std::string &text) {
		{
			std::lock_guard<std::mutex> lock(texts_mutex);
			texts.push_back(text);
		}
		Line("renderer output log: " + text);
	});

	// 1. Direct3D 12 fails at its device: the output starts on Direct3D 11 and gives the reason once.
	stage.failRendererForCheck(RendererFailPoint::Device);
	stage.setRenderer(Renderer::D3D12);
	std::string error;
	const bool started = stage.start(hwnd, &error);
	Check(started, "the output starts while Direct3D 12 is made to fail at its device");
	if (!started) {
		Line("renderer output error: " + error);
		DestroyWindow(hwnd);
		return;
	}
	const uint64_t presented1 = PresentedIn(stage, 1000);
	std::string reason1;
	const int fallbacks1 = TakeFallbacks(stage, &reason1);
	Line("device failure: in use " + std::string(stage.apiName()) + ", fallbacks " + std::to_string(fallbacks1) + " (\"" +
	     reason1 + "\"), " + std::to_string(presented1) + " frames presented in 1 s");
	Check(InUse(stage, Renderer::D3D11), "device failure: the output runs on Direct3D 11");
	Check(fallbacks1 == 1 && reason1 == "Direct3D 12 was made to fail by a check (0x80004005)",
	      "device failure: one fallback, with the reason \"Direct3D 12 was made to fail by a check (0x80004005)\"");
	Check(presented1 >= 20, "device failure: frames are presented (at least 20 in 1 second)");

	// 2. Chosen again without the failure: Direct3D 12, and no fallback.
	stage.failRendererForCheck(RendererFailPoint::None);
	uint64_t builds = stage.buildCount();
	stage.setRenderer(Renderer::D3D12);
	const bool rebuilt2 = WaitForBuilds(stage, builds, 3000);
	const uint64_t presented2 = PresentedIn(stage, 1000);
	std::string reason2;
	const int fallbacks2 = TakeFallbacks(stage, &reason2);
	Line("chosen again: built " + std::string(rebuilt2 ? "yes" : "no") + ", in use " + stage.apiName() + ", fallbacks " +
	     std::to_string(fallbacks2) + ", " + std::to_string(presented2) + " frames presented in 1 s");
	Check(rebuilt2 && InUse(stage, Renderer::D3D12) && fallbacks2 == 0,
	      "chosen again without the failure: the output runs on Direct3D 12 and reports no fallback");
	Check(presented2 >= 20, "chosen again: frames are presented (at least 20 in 1 second)");

	// 3. Direct3D 12 builds but cannot open the frames: built again on Direct3D 11 at once (two builds), one fallback.
	stage.failRendererForCheck(RendererFailPoint::Frames);
	builds = stage.buildCount();
	stage.setRenderer(Renderer::D3D12);
	const bool rebuilt3 = WaitForBuilds(stage, builds + 1, 4000);
	const uint64_t presented3 = PresentedIn(stage, 1000);
	std::string reason3;
	const int fallbacks3 = TakeFallbacks(stage, &reason3);
	const std::string last_error = stage.lastError();
	Line("frames failure: built twice " + std::string(rebuilt3 ? "yes" : "no") + ", in use " + stage.apiName() +
	     ", fallbacks " + std::to_string(fallbacks3) + " (\"" + reason3 + "\"), " + std::to_string(presented3) +
	     " frames presented in 1 s, last error \"" + last_error + "\"");
	Check(rebuilt3 && InUse(stage, Renderer::D3D11), "frames failure: the output is built again on Direct3D 11");
	Check(fallbacks3 == 1 &&
		      reason3 == "The capture's frames could not be opened on Direct3D 12: a check made it fail (0x80004005)",
	      "frames failure: one fallback, with the reason about the capture's frames");
	Check(presented3 >= 20, "frames failure: frames are presented on Direct3D 11 (at least 20 in 1 second)");
	Check(last_error.empty(), "frames failure: no error remains once frames are presented on Direct3D 11");

	// 4. A rebuild, as after a device loss, stays on Direct3D 11: the frames are known not to open on Direct3D 12 (plan
	// decision 2).
	builds = stage.buildCount();
	stage.rebuild();
	const bool rebuilt4 = WaitForBuilds(stage, builds, 3000);
	PumpFor(500);
	std::string reason4;
	const int fallbacks4 = TakeFallbacks(stage, &reason4);
	Check(rebuilt4 && InUse(stage, Renderer::D3D11) && fallbacks4 == 0,
	      "a rebuild after the frames failure stays on Direct3D 11 and reports no new fallback");

	stage.failRendererForCheck(RendererFailPoint::None);
	stage.stop();
	int fallback_lines = 0;
	{
		std::lock_guard<std::mutex> lock(texts_mutex);
		for (const std::string &t : texts)
			fallback_lines += t.rfind("Direct3D 12 could not be used; the output uses Direct3D 11. Reason: ", 0) == 0 ? 1 : 0;
	}
	Check(fallback_lines == 2, "the log has one line for each of the two fallbacks, with its reason");
	DestroyWindow(hwnd);
}

} // namespace yavcu
```

In `src/CMakeLists.txt`, after `app/selftest_shader_cache.h app/selftest_shader_cache.cpp`, add `app/selftest_renderer.h app/selftest_renderer.cpp`.

In `src/app/selftest.cpp`, add `#include "app/selftest_renderer.h"`. Before the line `CheckRecovery(engine.frames(), wc.hInstance, renderer);`, add:

```cpp
	if (renderer == Renderer::D3D12)
		CheckRendererFallback(engine.frames(), wc.hInstance); // the fallback (plan 16), on the 30 fps pattern
```

Run: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`
Expected: the build fails: `OutputStage` has no member `failRendererForCheck` and no member `takeRendererFallback`.

- [ ] **Step 2: The presenter interface**

In `src/output/presenter.h`, after `virtual Renderer rendererInUse() const { ... }`, add:

```cpp
	// A fallback from Direct3D 12 to Direct3D 11 since the last call: true once per fallback, with its reason (plan 16).
	virtual bool takeRendererFallback(std::string *reason)
	{
		(void)reason;
		return false;
	}
	// True once after openRing failed in a way only a new init mends (the capture's frames would not open on Direct3D 12): the
	// stage builds the output again at once (plan decision 3).
	virtual bool takeRebuildNeeded() { return false; }
	// Checks: Direct3D 12 fails at that point at every init or ring opening until called with None.
	virtual void failRendererForCheck(RendererFailPoint point) { (void)point; }
```

In `src/app/selftest.cpp`'s `FlakyPresenter`, after the two pass-throughs of Task 4, add:

```cpp
	bool takeRendererFallback(std::string *reason) override { return inner_->takeRendererFallback(reason); }
	bool takeRebuildNeeded() override { return inner_->takeRebuildNeeded(); }
	void failRendererForCheck(RendererFailPoint point) override { inner_->failRendererForCheck(point); }
```

- [ ] **Step 3: The presenter falls back**

In `src/output/d3d11_presenter.h`, replace `void setRenderer(Renderer wanted) override { wanted_ = wanted; }` with:

```cpp
	void setRenderer(Renderer wanted) override
	{
		wanted_ = wanted;
		frames_failed_on_d3d12_ = false; // chosen anew: Direct3D 12 is tried again (plan decision 4)
	}
	bool takeRendererFallback(std::string *reason) override;
	bool takeRebuildNeeded() override;
	void failRendererForCheck(RendererFailPoint point) override { fail_point_ = point; }
```

and in `private:`, after `std::atomic<Renderer> in_use_...`, add:

```cpp
	// Plan 16: the fallback. The frames would not open on Direct3D 12: Direct3D 11 until the renderer is chosen again (plan
	// decision 2). A fallback waits here until the stage takes it.
	void noteRendererFallback(const std::string &reason);
	bool frames_failed_on_d3d12_ = false;
	bool rebuild_needed_ = false;
	bool fallback_pending_ = false;
	std::string fallback_reason_;
	RendererFailPoint fail_point_ = RendererFailPoint::None;
```

In `src/output/d3d11_presenter.cpp`, replace `init` with:

```cpp
bool D3D11Presenter::init(void *hwnd_ptr, std::string *error)
{
	releaseAll();
	const HWND hwnd = static_cast<HWND>(hwnd_ptr);
	std::unique_ptr<IOutputDevice> device;
	if (wanted_ == Renderer::D3D12 && !frames_failed_on_d3d12_) {
		auto d3d12 = std::make_unique<D3D12OutputDevice>();
		std::string reason;
		const bool made = fail_point_ == RendererFailPoint::Device
					  ? Fail(&reason, "Direct3D 12 was made to fail by a check", E_FAIL)
					  : d3d12->create(hwnd, &reason);
		if (made)
			device = std::move(d3d12);
		else
			noteRendererFallback(reason); // Direct3D 11 below
	}
	if (!device) {
		device = std::make_unique<D3D11OutputDevice>();
		if (!device->create(hwnd, error)) {
			releaseAll();
			return false;
		}
	}
	return adoptDevice(std::move(device), error);
}

void D3D11Presenter::noteRendererFallback(const std::string &reason)
{
	fallback_reason_ = reason;
	fallback_pending_ = true;
}

bool D3D11Presenter::takeRendererFallback(std::string *reason)
{
	if (!fallback_pending_)
		return false;
	fallback_pending_ = false;
	if (reason)
		*reason = fallback_reason_;
	return true;
}

bool D3D11Presenter::takeRebuildNeeded()
{
	const bool due = rebuild_needed_;
	rebuild_needed_ = false;
	return due;
}
```

In `openRing`, replace the loop's open line `if (!out_->openShared(static_cast<HANDLE>(ring.handles[i]), &opened[i], error)) return false;` with:

```cpp
		std::string text;
		const bool on_d3d12 = in_use_.load() == Renderer::D3D12;
		const bool opened_ok =
			on_d3d12 && fail_point_ == RendererFailPoint::Frames
				? Fail(&text, "The capture's frames could not be opened on Direct3D 12: a check made it fail", E_FAIL)
				: out_->openShared(static_cast<HANDLE>(ring.handles[i]), &opened[i], &text);
		if (!opened_ok) {
			if (on_d3d12) {
				// A new Direct3D 12 device cannot open them either: the output is built again on Direct3D 11 (plan decisions
				// 2 and 3).
				frames_failed_on_d3d12_ = true;
				rebuild_needed_ = true;
				noteRendererFallback(text);
			}
			if (error)
				*error = text;
			return false;
		}
```

- [ ] **Step 4: The stage relays the fallback**

In `src/output/output_stage.h`, add `#include <deque>` if the header does not include it. In `public:`, after `uint64_t buildCount() const ...`, add:

```cpp
	// A fallback from Direct3D 12 to Direct3D 11 (plan 16), oldest first, each once; the window's thread takes them. The stage
	// also logs each (plan decision 5).
	bool takeRendererFallback(std::string *reason);
	// Checks: Direct3D 12 fails at that point every time the output is built or opens the frames, until None. It applies from the
	// next build on (it builds nothing by itself).
	void failRendererForCheck(RendererFailPoint point) { renderer_fail_point_ = point; }
```

In `private:`, add:

```cpp
	void relayRendererFallback(); // the thread that inits, after init and after openRing
	std::atomic<RendererFailPoint> renderer_fail_point_{RendererFailPoint::None};
	std::mutex fallback_mutex_;
	std::deque<std::string> fallbacks_; // at most 8 not taken
	std::string last_fallback_logged_;   // the thread that inits
```

In `src/output/output_stage.cpp`:
- In `applyRendererChoice`, add as its first line:

```cpp
	presenter_->failRendererForCheck(renderer_fail_point_.load());
```

- Add:

```cpp
void OutputStage::relayRendererFallback()
{
	std::string reason;
	if (!presenter_->takeRendererFallback(&reason))
		return;
	{
		std::lock_guard<std::mutex> lock(fallback_mutex_);
		fallbacks_.push_back(reason);
		while (fallbacks_.size() > 8)
			fallbacks_.pop_front();
	}
	if (reason != last_fallback_logged_ && log_)
		log_("Direct3D 12 could not be used; the output uses Direct3D 11. Reason: " + reason);
	last_fallback_logged_ = reason;
}

bool OutputStage::takeRendererFallback(std::string *reason)
{
	std::lock_guard<std::mutex> lock(fallback_mutex_);
	if (fallbacks_.empty())
		return false;
	if (reason)
		*reason = fallbacks_.front();
	fallbacks_.pop_front();
	return true;
}
```

- In `start`, right after `const bool ok = presenter_->init(hwnd, &init_error);`, add `relayRendererFallback();`.
- In `run`'s rebuild, right after `const bool ok = presenter_->init(hwnd_, &error);`, add `relayRendererFallback();`.
- In `openCurrentRing`, replace the last two lines:

```cpp
	if (tried)
		noteResult(ok, error.empty() ? std::string("Could not open the shared frame textures.") : error);
```

with:

```cpp
	if (tried)
		noteResult(ok, error.empty() ? std::string("Could not open the shared frame textures.") : error);
	// Plan 16: frames that would not open on Direct3D 12 are a fallback, and the output is built again at once, on Direct3D 11.
	relayRendererFallback();
	if (tried && !ok && presenter_->takeRebuildNeeded())
		rebuild();
```

- [ ] **Step 5: Build and run the checks**

Run: `.\build.bat`
Expected: no compiler warning. `selftest-d3d12` passes, including the section `renderer fallback (plan 16)` with every line PASS. `selftest`, `unit`, `ui`, `plugins`, `filters` and `frc` pass; `engine` fails only on its known lines.

- [ ] **Step 6: Commit**

```bash
git add src/output src/app/selftest_renderer.h src/app/selftest_renderer.cpp src/app/selftest.cpp src/CMakeLists.txt
git commit -m "Plan 16 task 5: the fallback from Direct3D 12 to Direct3D 11, relayed and logged by the output stage"
```

---

### Task 6: Video > Renderer in the window, the preview following, the box, and the checks

**Files:**
- Create: `src/app/ui_check_renderer.cpp`
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/ui/main_window_menus.cpp`, `src/ui/main_window_video.cpp`, `src/ui/main_window_notices.cpp`, `src/ui/preview_window.h`, `src/ui/preview_window.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/app/ui_check_video.cpp`, `src/app/first_run_check.cpp`, `src/CMakeLists.txt`; conditionally `src/output/d3d11_presenter.cpp`, `src/core/renderer.{h,cpp}`, `tests/test_renderer.cpp` (step 9)

**Interfaces:**
- Consumes: `OutputStage::setRenderer`, `rendererInUse`, `buildCount`, `takeRendererFallback`, `failRendererForCheck`, `apiName` (Tasks 4 and 5); `Settings::renderer`, `RendererFallbackNoticeText`, `RendererFallbackNoticeTitle` (Task 2).
- Produces:
  - `MainWindow::failRendererForCheck(yavcu::RendererFailPoint point)` (public).
  - `PreviewWindow::followRenderer(yavcu::Renderer)`, `PreviewWindow::failRendererForCheck(yavcu::RendererFailPoint)`, `QString PreviewWindow::rendererForCheck() const` (public).
  - `void uicheck::CheckRenderer(MainWindow &window, const QString &settings_path);`

- [ ] **Step 1: Write the failing ui check section**

Create `src/app/ui_check_renderer.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// The ui check's Video > Renderer section (plan 16).
#include <QAction>
#include <QActionGroup>
#include <QElapsedTimer>
#include <QFile>
#include <QMenu>
#include <QString>
#include <QStringList>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/renderer.h"
#include "ui/main_window.h"
#include "ui/preview_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {
namespace {

// Waits at most timeout_ms for a status message that starts with "Renderer: "; returns the messages since the last clear.
QStringList WaitForRendererMessage(MainWindow &window, int timeout_ms)
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < timeout_ms) {
		RunFor(100);
		for (const QString &m : window.messagesForCheck())
			if (m.startsWith(QStringLiteral("Renderer: ")))
				return window.messagesForCheck();
	}
	return window.messagesForCheck();
}

QString RendererField(const MainWindow &window)
{
	const QStringList status = window.statusTexts();
	return status.size() == 6 ? status[3] : QString();
}

QString PreviewRenderer(MainWindow &window)
{
	PreviewWindow *preview = window.previewWindow();
	return preview ? preview->rendererForCheck() : QStringLiteral("(no preview)");
}

int FallbackNotices(const MainWindow &window)
{
	return NoticesWith(window, 0, QStringLiteral("Direct3D 12 could not be used"));
}

// Chooses an entry and waits for its message; one line with what followed.
QStringList Choose(MainWindow &window, QAction *entry, const QString &label)
{
	window.clearMessagesForCheck();
	entry->trigger();
	const QStringList messages = WaitForRendererMessage(window, 6000);
	Line(QStringLiteral("%1: messages \"%2\", field %3, preview %4, setting %5, fallback notices %6")
		     .arg(label, messages.join(QStringLiteral(" | ")), RendererField(window), PreviewRenderer(window),
			  QString::fromLatin1(RendererIniValue(window.settings().renderer)))
		     .arg(FallbackNotices(window)));
	return messages;
}

} // namespace

void CheckRenderer(MainWindow &window, const QString &settings_path)
{
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *menu = window.findChild<QMenu *>(QStringLiteral("renderer"));
	QAction *d3d11 = window.findChild<QAction *>(QStringLiteral("renderer11"));
	QAction *d3d12 = window.findChild<QAction *>(QStringLiteral("renderer12"));
	QAction *vsync = window.findChild<QAction *>(QStringLiteral("vsync"));
	if (!video || !menu || !d3d11 || !d3d12 || !vsync) {
		Check(false, "Video > Renderer (renderer) and its entries renderer11 and renderer12 exist");
		return;
	}
	const QList<QAction *> entries = video->actions();
	const int at = (int)entries.indexOf(menu->menuAction());
	Check(at > 0 && entries[at - 1] == vsync && menu->title() == QStringLiteral("&Renderer"),
	      "Video > &Renderer (renderer) comes right after VSync");
	Check(menu->statusTip() == QStringLiteral("Choose the graphics interface that draws the picture."),
	      "the Renderer submenu's status tip is \"Choose the graphics interface that draws the picture.\"");
	const QStringList texts = EntryTexts(*menu);
	QStringList keys;
	const bool unique = UniqueKeys(texts, &keys);
	Line(QStringLiteral("Renderer entries: %1; access keys: %2").arg(texts.join(QStringLiteral(" | ")), keys.join(QStringLiteral(", "))));
	Check(texts == QStringList({QStringLiteral("Direct3D 1&1"), QStringLiteral("Direct3D 1&2")}) && unique,
	      "Renderer holds Direct3D 1&1 and Direct3D 1&2, with the access keys 1 and 2");
	Check(d3d11->isCheckable() && d3d12->isCheckable() && d3d11->actionGroup() && d3d11->actionGroup() == d3d12->actionGroup() &&
		      d3d11->actionGroup()->isExclusive(),
	      "the two entries are exclusive tick entries");
	Check(d3d11->isChecked() && !d3d12->isChecked() && window.settings().renderer == Renderer::D3D11 &&
		      RendererField(window) == QStringLiteral("Direct3D 11"),
	      "Direct3D 11 is ticked at the start, as the settings' default, and the Renderer field reads \"Direct3D 11\"");

	// The preview: no entry of its own; it follows the main window.
	window.setPreviewOpen(true, false);
	RunFor(1500);
	PreviewWindow *preview = window.previewWindow();
	bool preview_entry = false;
	if (preview)
		preview_entry = preview->findChild<QMenu *>(QStringLiteral("renderer")) != nullptr;
	Check(preview && !preview_entry && PreviewRenderer(window) == QStringLiteral("Direct3D 11"),
	      "the preview opens on Direct3D 11 and its menus have no Renderer entry");

	// Direct3D 12.
	QStringList messages = Choose(window, d3d12, QStringLiteral("Direct3D 12"));
	const quint64 before = window.stats().presented;
	RunFor(1000);
	const quint64 grown = window.stats().presented - before;
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 12")) && d3d12->isChecked() &&
		      window.settings().renderer == Renderer::D3D12 && RendererField(window) == QStringLiteral("Direct3D 12"),
	      "Direct3D 12: the message \"Renderer: Direct3D 12\", the tick, the setting and the Renderer field");
	Check(PreviewRenderer(window) == QStringLiteral("Direct3D 12"), "the preview follows to Direct3D 12");
	Check(grown >= 20, QStringLiteral("frames flow on Direct3D 12 (%1 presented in 1 second, at least 20)").arg(grown));
	RunFor(700); // the save timer (500 ms)
	QFile file(settings_path);
	const QByteArray ini = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	Check(ini.contains("\nrenderer=d3d12\n"), "the check's yavcu.ini holds renderer=d3d12");
	Check(FallbackNotices(window) == 0, "no fallback notice was recorded on Direct3D 12");

	// The ticked entry chosen again while it is in use does nothing.
	window.clearMessagesForCheck();
	const quint64 presented_before = window.stats().presented;
	d3d12->trigger();
	RunFor(2000);
	Check(window.messagesForCheck().isEmpty() && RendererField(window) == QStringLiteral("Direct3D 12") &&
		      window.stats().presented > presented_before,
	      "Direct3D 12 chosen again while in use does nothing (no message, still Direct3D 12, frames flowing)");

	// A fallback: back to Direct3D 11, then Direct3D 12 made to fail at its device in both windows.
	messages = Choose(window, d3d11, QStringLiteral("Direct3D 11 again"));
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 11")) && RendererField(window) == QStringLiteral("Direct3D 11") &&
		      PreviewRenderer(window) == QStringLiteral("Direct3D 11"),
	      "Direct3D 11 again: its message, the Renderer field and the preview");
	window.failRendererForCheck(RendererFailPoint::Device);
	messages = Choose(window, d3d12, QStringLiteral("Direct3D 12 made to fail"));
	RunFor(1000); // the preview's fallback is taken at its own poll
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 11")) && d3d12->isChecked() &&
		      window.settings().renderer == Renderer::D3D12 && RendererField(window) == QStringLiteral("Direct3D 11") &&
		      PreviewRenderer(window) == QStringLiteral("Direct3D 11"),
	      "a fallback: the message names Direct3D 11, the tick and the setting stay Direct3D 12, the field and the preview read "
	      "Direct3D 11");
	const QString expected_notice =
		QString::fromStdString(RendererFallbackNoticeText("Direct3D 12 was made to fail by a check (0x80004005)"));
	Check(FallbackNotices(window) == 1 && window.noticesForCheck().contains(expected_notice),
	      "the fallback notice was recorded once for both windows, with its reason");

	// Chosen again without the failure: Direct3D 12 again (the ticked entry, the renderer in use differs).
	window.failRendererForCheck(RendererFailPoint::None);
	messages = Choose(window, d3d12, QStringLiteral("Direct3D 12 chosen again"));
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 12")) && RendererField(window) == QStringLiteral("Direct3D 12") &&
		      PreviewRenderer(window) == QStringLiteral("Direct3D 12"),
	      "the ticked Direct3D 12 chosen again after the fallback builds Direct3D 12 in both windows");

	// A second fallback in the same run is not shown again.
	Choose(window, d3d11, QStringLiteral("Direct3D 11 before the second fallback"));
	window.failRendererForCheck(RendererFailPoint::Device);
	Choose(window, d3d12, QStringLiteral("the second fallback"));
	RunFor(1000);
	Check(RendererField(window) == QStringLiteral("Direct3D 11") && FallbackNotices(window) == 1,
	      "a second fallback in the same run records no second notice");

	// Leaves Direct3D 11, no failure, the preview closed.
	window.failRendererForCheck(RendererFailPoint::None);
	Choose(window, d3d11, QStringLiteral("Direct3D 11 at the end"));
	window.setPreviewOpen(false);
	RunFor(300);
	Check(window.settings().renderer == Renderer::D3D11 && RendererField(window) == QStringLiteral("Direct3D 11") &&
		      d3d11->isChecked(),
	      "the section leaves Direct3D 11 ticked and in use");
}

} // namespace uicheck
```

In `src/app/ui_check_sections.h`, after the declaration of `CheckVideoMenu`, add:

```cpp
// Video > Renderer (plan 16) on the 30 fps test pattern: its place after VSync, entries, access keys, ticks and status tip; the
// preview without an entry, following the main window; Direct3D 12 (message, tick, setting, field, frames, renderer=d3d12 in
// `settings_path`); the ticked entry chosen again doing nothing; a fallback made by the check in both windows (the message, the
// tick kept, the field, one notice with its reason); chosen again; a second fallback with no second notice. Leaves Direct3D 11,
// no failure and the preview closed.
void CheckRenderer(MainWindow &window, const QString &settings_path);
```

In `src/app/ui_check.cpp`, after `uicheck::CheckVideoMenu(window);`, add:

```cpp
		uicheck::CheckRenderer(window, temp.filePath(QStringLiteral("yavcu.ini")));
```

In `src/app/ui_check_video.cpp`, `CheckVideoMenu`: add `QStringLiteral("Renderer"),` after `QStringLiteral("VSync"),` in the expected list. Change the check's text to `"Video holds Frame Generation, Frame Rate Limit, Keep Aspect Ratio, VSync, Renderer, Crop..., Scaling, Filters... and Filters Enabled, in this order"`.

In `src/CMakeLists.txt`, add `app/ui_check_renderer.cpp` after `app/ui_check_filters.cpp`.

Run: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`
Expected: the build fails: `MainWindow` has no `failRendererForCheck`, and `PreviewWindow` has no `rendererForCheck`.

- [ ] **Step 2: The menu**

In `src/ui/main_window_menus.cpp`, add `#include <QActionGroup>` and `#include "core/renderer.h"` if they are missing. After `AddVsyncAction(video, settings_, actions);`, add:

```cpp
	// Plan 16: Video > Renderer, the main window's only (the preview follows it).
	QMenu *renderer_menu = video->addMenu(tr("&Renderer"));
	renderer_menu->setObjectName(QStringLiteral("renderer"));
	renderer_menu->setStatusTip(tr("Choose the graphics interface that draws the picture."));
	QActionGroup *renderer_group = new QActionGroup(renderer_menu);
	renderer_group->setExclusive(true);
	const struct {
		Renderer renderer;
		const char *object;
		QString text;
	} renderer_entries[] = {
		{Renderer::D3D11, "renderer11", tr("Direct3D 1&1")},
		{Renderer::D3D12, "renderer12", tr("Direct3D 1&2")},
	};
	for (const auto &entry : renderer_entries) {
		QAction *choice = renderer_menu->addAction(entry.text);
		choice->setObjectName(QString::fromLatin1(entry.object));
		choice->setCheckable(true);
		choice->setChecked(settings_.renderer == entry.renderer);
		renderer_group->addAction(choice);
		const Renderer renderer = entry.renderer;
		connect(choice, &QAction::triggered, this, [this, renderer] { applyRenderer(renderer); });
	}
```

- [ ] **Step 3: The window applies it**

In `src/ui/main_window.h`:
- Add `#include "core/renderer.h"` beside the other `core/` includes.
- In `public:`, after `void failScalingFilterForCheck(int filter);`, add:

```cpp
	// Checks (plan 16): Direct3D 12 fails at that point in both windows' outputs from their next build on
	// (OutputStage::failRendererForCheck).
	void failRendererForCheck(yavcu::RendererFailPoint point);
```

- In `private:`, add:

```cpp
	// Video > Renderer (plan 16).
	void applyRenderer(yavcu::Renderer renderer);
	void updateRendererMessage(); // the poll: the message of a choice, once the build has held still for a second
	void noteRendererFallback(const QString &reason); // the box, once per run for both windows
	bool renderer_message_due_ = false;
	uint64_t renderer_builds_at_choice_ = 0;
	uint64_t renderer_builds_seen_ = 0;
	QElapsedTimer renderer_builds_clock_;
	bool renderer_fallback_noted_ = false;
	QString renderer_fallback_pending_; // the box's text while it waits for a moment when it may open
```

In `src/ui/main_window.cpp`:
- Before `stage_ok_ = stage_->start(reinterpret_cast<void *>(video_->winId()), &error);`, add:

```cpp
	stage_->setRenderer(settings_.renderer);
```

- Replace the two output texts (decision 8):

```cpp
		showPicture(false, tr("The %1 output could not start.\n%2").arg(QString::fromLatin1(stage_->apiName()), stage_error_));
	} else if (!output_error.empty() && !presented_recently) {
		showPicture(false, tr("The %1 output stopped and is being restarted.\n%2")
					   .arg(QString::fromLatin1(stage_->apiName()), QString::fromStdString(output_error)));
```

- In `MainWindow::poll()`, after `const StatsSnapshot s = stage_->stats();`, add:

```cpp
	// Plan 16: a fallback from Direct3D 12 (its box once per run, queued) and the message of a renderer choice.
	std::string fallback;
	while (stage_->takeRendererFallback(&fallback))
		noteRendererFallback(QString::fromStdString(fallback));
	updateRendererMessage();
```

In `src/ui/main_window_video.cpp`, add:

```cpp
// Video > Renderer (plan 16): a choice takes effect at once in both windows. The ticked entry chosen again builds the outputs again
// only while the renderer in use is not the one ticked (after a fallback).
void MainWindow::applyRenderer(Renderer renderer)
{
	if (settings_.renderer == renderer && stage_->rendererInUse() == renderer)
		return;
	if (settings_.renderer != renderer) {
		settings_.renderer = renderer;
		scheduleSave();
	}
	stage_->setRenderer(renderer);
	if (preview_)
		preview_->followRenderer(renderer);
	renderer_message_due_ = true;
	renderer_builds_at_choice_ = stage_->buildCount();
	renderer_builds_seen_ = renderer_builds_at_choice_;
	renderer_builds_clock_.start();
}

// Plan decision 6: the message names the renderer in use once the main window's output was built after the choice and no build
// has followed for a second (a fallback at the capture's frames builds once more right after the first).
void MainWindow::updateRendererMessage()
{
	if (!renderer_message_due_)
		return;
	const uint64_t builds = stage_->buildCount();
	if (builds != renderer_builds_seen_) {
		renderer_builds_seen_ = builds;
		renderer_builds_clock_.start();
		return;
	}
	if (builds > renderer_builds_at_choice_ && renderer_builds_clock_.elapsed() >= 1000) {
		renderer_message_due_ = false;
		feedback(tr("Renderer: %1").arg(QString::fromLatin1(stage_->apiName())));
	}
}

void MainWindow::failRendererForCheck(RendererFailPoint point)
{
	stage_->failRendererForCheck(point);
	if (preview_)
		preview_->failRendererForCheck(point);
}
```

In `src/ui/main_window_notices.cpp`:
- Add `#include "core/renderer.h"`. Add:

```cpp
void MainWindow::noteRendererFallback(const QString &reason)
{
	// Once per run for both windows (plan 16); a later fallback is only logged, by the output stage.
	if (renderer_fallback_noted_)
		return;
	renderer_fallback_noted_ = true;
	const QString text = QString::fromStdString(RendererFallbackNoticeText(reason.toStdString()));
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	renderer_fallback_pending_ = text;
	queueOlderNotices();
}
```

- In `queueOlderNotices`, add `&& renderer_fallback_pending_.isEmpty()` to the condition, after `plugin_crash_pending_.isEmpty()`.
- In `showOlderNotice`, before `} else if (!filter_notices_pending_.isEmpty()) {`, add:

```cpp
	} else if (!renderer_fallback_pending_.isEmpty()) {
		const QString text = renderer_fallback_pending_;
		renderer_fallback_pending_.clear();
		QMessageBox::warning(this, QString::fromLatin1(RendererFallbackNoticeTitle()), text);
```

- [ ] **Step 4: The preview follows**

In `src/ui/preview_window.h`, add `#include "core/renderer.h"`. In `public:`, after `void followKeepAspect(bool keep);`, add:

```cpp
	// Plan 16: the main window's renderer; checks: Direct3D 12 made to fail; the renderer in use ("Direct3D 11", "Direct3D 12").
	void followRenderer(yavcu::Renderer renderer);
	void failRendererForCheck(yavcu::RendererFailPoint point);
	QString rendererForCheck() const;
```

In `src/ui/preview_window.cpp`:
- Before `stage_ok_ = stage_->start(reinterpret_cast<void *>(video_->winId()), &error);`, add:

```cpp
	stage_->setRenderer(main.renderer); // the preview follows the main window (plan 16)
```

- Replace `message_->setText(tr("The Direct3D 11 output could not start.\n%1").arg(QString::fromStdString(error)));` with:

```cpp
		message_->setText(tr("The %1 output could not start.\n%2")
					  .arg(QString::fromLatin1(stage_->apiName()), QString::fromStdString(error)));
```

- After `PreviewWindow::followKeepAspect`, add:

```cpp
void PreviewWindow::followRenderer(Renderer renderer)
{
	stage_->setRenderer(renderer);
}

void PreviewWindow::failRendererForCheck(RendererFailPoint point)
{
	stage_->failRendererForCheck(point);
}

QString PreviewWindow::rendererForCheck() const
{
	return QString::fromLatin1(stage_->apiName());
}
```

- In `PreviewWindow::poll()`, after `if (closed_) return;`, add:

```cpp
	// A fallback of the preview's output: the main window shows the box, once per run for both windows (plan 16).
	std::string fallback;
	while (stage_->takeRendererFallback(&fallback))
		owner_.noteRendererFallback(QString::fromStdString(fallback));
```

- [ ] **Step 5: The first-run check remembers Direct3D 12**

In `src/app/first_run_check.cpp`, add `#include "core/renderer.h"`.
- In run 1's `options.before_close` lambda, after `check::CheckPresentedPicture(window, report_path + QStringLiteral(".run1.png"), QStringLiteral("run 1: "));`, add:

```cpp
		// Plan 16: run 2 must start on the Direct3D 12 chosen here.
		if (QAction *d3d12 = window.findChild<QAction *>(QStringLiteral("renderer12")))
			d3d12->trigger();
```

- In run 2's `before_close` lambda, record the field and the tick. Declare before the lambda: `QString run2_renderer_field; bool run2_d3d12_ticked = false;`. Inside the lambda, after its picture check, add:

```cpp
		const QStringList status = window.statusTexts();
		run2_renderer_field = status.size() == 6 ? status[3] : QString();
		const QAction *d3d12 = window.findChild<QAction *>(QStringLiteral("renderer12"));
		run2_d3d12_ticked = d3d12 && d3d12->isChecked();
```

- After the check `"run 2: the volume is the saved 90 and the mute equals the saved one"`, add:

```cpp
	Line(QStringLiteral("run 2: renderer setting %1, Direct3D 12 ticked %2, Renderer field %3")
		     .arg(QString::fromLatin1(RendererIniValue(second.settings_at_close.renderer)), YesNo(run2_d3d12_ticked),
			  run2_renderer_field));
	Check(saved.renderer == Renderer::D3D12 && second.settings_at_close.renderer == Renderer::D3D12 && run2_d3d12_ticked &&
		      run2_renderer_field == QStringLiteral("Direct3D 12"),
	      "run 2: the renderer is the saved Direct3D 12 (ticked, and the Renderer field reads it)");
```

(The implementer does not run the first-run check; it must compile. The controller runs it.)

- [ ] **Step 6: Build and run the checks**

Run: `.\build.bat`
Expected: no compiler warning. `ui` passes with the section's lines and the changed Video menu line. Report the `ui` time: it was about 209 s of 300 and grows by about 25 s. `selftest`, `selftest-d3d12`, `unit`, `plugins`, `filters` and `frc` pass; `engine` fails only on its known lines.

- [ ] **Step 7: Commit**

```bash
git add src/ui src/app/ui_check_renderer.cpp src/app/ui_check_sections.h src/app/ui_check.cpp src/app/ui_check_video.cpp src/app/first_run_check.cpp src/CMakeLists.txt
git commit -m "Plan 16 task 6: Video > Renderer, the preview following, the fallback box, and their checks"
```

- [ ] **Step 8: (only if AMD x2 failed) Check that the conditional steps apply**

Read the `summary: amf x2 on 11-on-12:` line of `docs/notes/d3d12-probe-results.md`. If it is `PASS` or `SKIPPED`, skip steps 9 and 10 and write "AMD x2 conditional steps skipped: the probe passed it" (or "skipped it") in the report.

- [ ] **Step 9: (only if AMD x2 failed) Refuse AMD x2 on Direct3D 12 and grey its entries**

In `src/core/renderer.h`, add:

```cpp
// Why AMD's x2 is refused while Direct3D 12 is in use (plan 16, docs/notes/d3d12-probe-results.md): the status tip of Auto and
// Always x2 and the generator's failure text.
const char *AmdX2NotOnD3D12Text();
```

In `src/core/renderer.cpp`:

```cpp
const char *AmdX2NotOnD3D12Text()
{
	return "AMD's frame generation does not work on Direct3D 12 yet. Choose Direct3D 11 in Video > Renderer to use it.";
}
```

In `tests/test_renderer.cpp`, add:

```cpp
TEST(renderer_amd_x2_refusal_text)
{
	CHECK(std::string(yavcu::AmdX2NotOnD3D12Text()) ==
	      "AMD's frame generation does not work on Direct3D 12 yet. Choose Direct3D 11 in Video > Renderer to use it.");
}
```

In `src/output/d3d11_presenter.cpp`, `buildGeneration`, add at its start (after `stopGeneration();`):

```cpp
	if (in_use_.load() == Renderer::D3D12) {
		// AMD's engine does not take the 11-on-12 device (docs/notes/d3d12-probe-results.md); plan 17 adds its Direct3D 12 engine.
		if (error)
			*error = AmdX2NotOnD3D12Text();
		return false;
	}
```

In `src/ui/video_menu.h`, add:

```cpp
// Plan 16: Auto and Always x2 (frameGen1, frameGen2) enabled only while AMD's x2 can run on the renderer in use; while greyed,
// their status tip says why. The normal status tip is kept in the entry's property "normalTip".
void UpdateAmdX2Entries(QObject *root, yavcu::Renderer in_use);
```

and in `src/ui/video_menu.cpp`:

```cpp
void UpdateAmdX2Entries(QObject *root, yavcu::Renderer in_use)
{
	const bool allowed = in_use != yavcu::Renderer::D3D12;
	for (const char *name : {"frameGen1", "frameGen2"}) {
		QAction *action = root->findChild<QAction *>(QString::fromLatin1(name));
		if (!action)
			continue;
		if (!action->property("normalTip").isValid())
			action->setProperty("normalTip", action->statusTip());
		action->setEnabled(allowed);
		action->setStatusTip(allowed ? action->property("normalTip").toString()
					     : QString::fromLatin1(yavcu::AmdX2NotOnD3D12Text()));
	}
}
```

Call `UpdateAmdX2Entries(this, stage_->rendererInUse());` at the end of `MainWindow::poll()` and `UpdateAmdX2Entries(this, stage_->rendererInUse());` at the end of `PreviewWindow::poll()` (inside its `if (stage_ok_)`), and once after each window builds its menus.

In `src/app/ui_check_renderer.cpp`, after the check `"Direct3D 12: the message ..."`, add:

```cpp
	QAction *gen_auto = window.findChild<QAction *>(QStringLiteral("frameGen1"));
	QAction *gen_x2 = window.findChild<QAction *>(QStringLiteral("frameGen2"));
	Check(gen_auto && gen_x2 && !gen_auto->isEnabled() && !gen_x2->isEnabled() &&
		      gen_auto->statusTip() == QString::fromLatin1(AmdX2NotOnD3D12Text()),
	      "on Direct3D 12, Auto and Always x2 are greyed and their status tip says why");
```

and after the check `"Direct3D 11 again: ..."`, add:

```cpp
	Check(gen_auto && gen_x2 && gen_auto->isEnabled() && gen_x2->isEnabled() &&
		      gen_auto->statusTip() != QString::fromLatin1(AmdX2NotOnD3D12Text()),
	      "on Direct3D 11, Auto and Always x2 are enabled again with their own status tips");
```

- [ ] **Step 10: (only if AMD x2 failed) Build, check and commit**

Run: `.\build.bat`
Expected: as in step 6, plus `renderer_amd_x2_refusal_text` and the two new ui lines passing.

```bash
git add src/core/renderer.h src/core/renderer.cpp tests/test_renderer.cpp src/output/d3d11_presenter.cpp src/ui src/app/ui_check_renderer.cpp
git commit -m "Plan 16 task 6: AMD x2 refused and greyed on Direct3D 12 (the probe found it does not work there)"
```

---

### Task 7: The live check's renderer, run-check.ps1, and HANDOFF

**Files:**
- Modify: `src/app/ui_check.h`, `src/app/ui_check.cpp`, `src/app/main.cpp`, `scripts/run-check.ps1`, `HANDOFF.md`

**Interfaces:**
- Consumes: `Settings::renderer`, `RendererName`, `ParseRenderer` (Task 2); the window's Renderer field (Task 6).
- Produces: `UiCheckOptions::renderer` (live only); `--renderer` with `--live-check`; `-Renderer` in `run-check.ps1` for `selftest` and `live`.

- [ ] **Step 1: The option and the window's setting**

In `src/app/ui_check.h`, add `#include "core/renderer.h"`. In `struct UiCheckOptions`, after `int frame_rate_limit = 0;` and its comment, add:

```cpp
	// Live only: the window's renderer (Settings::renderer, plan 16); Direct3D 11, the default, when not given.
	yavcu::Renderer renderer = yavcu::Renderer::D3D11;
```

In `src/app/ui_check.cpp`:
- In the `if (options.live) { ... }` block that sets `settings.preferred_display` and the others, add `settings.renderer = options.renderer;`.
- Replace `Check(status[3] == QStringLiteral("Direct3D 11"), "the renderer field reads \"Direct3D 11\"");` with:

```cpp
		const yavcu::Renderer asked = options.live ? options.renderer : yavcu::Renderer::D3D11;
		const QString asked_name = QString::fromLatin1(yavcu::RendererName(asked));
		if (options.live)
			Line(QStringLiteral("renderer: asked %1, in use %2").arg(asked_name, status[3]));
		Check(status[3] == asked_name,
		      QStringLiteral("the renderer field reads \"%1\" (the renderer asked for, no fallback)").arg(asked_name));
```

- [ ] **Step 2: The command line**

In `src/app/main.cpp`:
- Widen the `--renderer` condition from Task 4 to both modes:

```cpp
	// --renderer d3d11|d3d12 (plan 16): with --selftest after the report, with --live-check after the positional arguments and
	// before --limit; taken off here, after --limit.
	yavcu::Renderer renderer = yavcu::Renderer::D3D11;
	if (argc >= 5 && (std::string(argv[1]) == "--selftest" || std::string(argv[1]) == "--live-check") &&
	    std::string(argv[argc - 2]) == "--renderer") {
```

  (the body stays as in Task 4).
- In `PrintUsage`, in the `--live-check` line, replace `[target fps] [--limit <fps>]` with `[target fps] [--renderer d3d11|d3d12] [--limit <fps>]`.
- After `options.frame_rate_limit = frame_rate_limit;`, add `options.renderer = renderer;`.

- [ ] **Step 3: run-check.ps1**

In `scripts/run-check.ps1`:
- In the header comment, after the `-Limit` line, add:

```powershell
#   ... -Mode selftest|live ... [-Renderer d3d11|d3d12]: the output's renderer (plan 16); the self-test on Direct3D 12 is also the
#       ctest entry selftest-d3d12. On the program's command line it comes after the positional arguments, before --limit.
```

- In the exit-code comment, add `-Renderer` to the list of wrong values.
- In `param(...)`, after `[int]$Limit = 0,`, add `[string]$Renderer = '',`.
- After the `-Limit` validation, add:

```powershell
$rendererGiven = $PSBoundParameters.ContainsKey('Renderer')
if ($rendererGiven -and (($Mode -ne 'live' -and $Mode -ne 'selftest') -or @('d3d11', 'd3d12') -notcontains $Renderer.ToLower())) {
    Write-Host "-Renderer applies to the selftest and live modes only and takes d3d11 or d3d12. The check was not started."
    exit 4
}
```

- In the `switch ($Mode)`:
  - `'selftest'` becomes:

```powershell
    'selftest' {
        $arguments = @('--selftest', $Report); $duration = 240
        if ($rendererGiven) { $arguments += '--renderer'; $arguments += $Renderer.ToLower() }
    }
```

  - In `'live'`, before `if ($limitGiven) { ... }`, add:

```powershell
        if ($rendererGiven) { $arguments += '--renderer'; $arguments += $Renderer.ToLower() }
```

- [ ] **Step 4: Check the argument plumbing without a capture card**

Run: `.\scripts\run-check.ps1 -Mode ui -Renderer d3d12`
Expected: `-Renderer applies to the selftest and live modes only and takes d3d11 or d3d12. The check was not started.` and exit code 4.

Run: `.\scripts\run-check.ps1 -Mode selftest -Renderer d3d13`
Expected: the same refusal, exit code 4.

Run: `.\scripts\run-check.ps1 -Mode selftest -Renderer d3d12 -Report build\plan16\selftest-d3d12.txt`
Expected: the self-test runs on Direct3D 12; its report starts with `renderer: Direct3D 12` and ends with `RESULT: PASS` (known-list lines aside). The live check is not run by the implementer.

- [ ] **Step 5: HANDOFF**

In `HANDOFF.md`:
1. Before the paragraph that starts `Plan 15 (filter windows) was built on the branch`, add a paragraph `Plan 16 (Direct3D 12 renderer)`. It records:
   - built on `plan-16-direct3d-12`, not merged yet;
   - the spec and plan paths;
   - what the owner gets: Video > Renderer after VSync with its two entries, `[video] renderer`, switching at once with the message, the preview following, the fallback and its box once per run, the Renderer field showing what is in use;
   - how it works: `IOutputDevice`, `D3D11OutputDevice`, `D3D12OutputDevice` (11-on-12, wrapped back buffers, the two ways of opening the frames, the release order), the presenter's choice and fallback, the stage's `setRenderer`/`buildCount`/fallback relay;
   - the probe: its four summary lines from `docs/notes/d3d12-probe-results.md`, which way opens the frames on this card, and whether AMD x2 works on Direct3D 12 (and so whether Task 6's conditional steps were applied and plan 17 is needed);
   - the checks: the `selftest-d3d12` entry and its fallback section, the ui section, the first-run lines, the live check's `--renderer`;
   - the final `.\build.bat` figures of this branch: time, each entry's result, time and check count. Take them from the real run; nothing is guessed.
2. In "What exists", the check modes list: `--selftest` gains `[--renderer d3d11|d3d12]` and the entry `selftest-d3d12`. The `--live-check` line gains `--renderer` before `--limit`.
3. In "For the owner to check", after step 56, add step 57:

```markdown
57. Direct3D 12 on the console (plan 16): Video > Renderer > Direct3D 12. The picture pauses about a second, then the status bar
    says "Renderer: Direct3D 12" and the Renderer field (the fourth field of the status bar) reads Direct3D 12. Play for a while:
    the picture and the delay should feel as on Direct3D 11. Try Video > Frame Generation > Adaptive and Always x3 (and Auto, if
    the probe found AMD's x2 working on Direct3D 12; otherwise Auto and Always x2 are greyed there and say why). Open View >
    Preview Window: it follows to Direct3D 12. Choose Direct3D 11 again and compare. Close the program with Direct3D 12 chosen
    and start it: it starts on Direct3D 12. No box should appear; if "Direct3D 12 not used" appears, note its reason.
```

4. Add a section `## Live runs of plan 16 (for the controller)` after "Live runs of plan 13", with the console on and a game in motion, the GC573 at 1080p 60, `-Display 1`, saved pictures looked at:
   - `scripts\run-check.ps1 -Mode live -Seconds 30 -Device GC573 -Fps 60 -FrameGen off -Display 1 -Renderer d3d12 -Report build\plan16\live-d3d12-off.txt`
   - the same with `-FrameGen adaptive` (`live-d3d12-adaptive.txt`), and with `-FrameGen auto` (`live-d3d12-auto.txt`) only if the probe passed AMD x2;
   - the same runs with `-Renderer d3d11` the same day (`live-d3d11-*.txt`) for the comparison. Printed, not judged: "To screen", the pickup-to-screen delay and the generator's time on both renderers. Judged: the existing limits (plan 8's decision 43 for Adaptive), and the renderer line (a fallback fails the run);
   - `scripts\run-check.ps1 -Mode first-run -Device GC573 -Report build\plan16\first-run.txt` (run 2 must restore Direct3D 12).
5. In "Next plans, in order", record that plan 16 is built, and give the order that follows: plan 17, AMD's Direct3D 12 engine (only if the probe found AMD x2 failing on the 11-on-12 device; otherwise dropped); plan 18, driver-assisted fullscreen on Direct3D 11 and 12; plan 19, Direct3D 10 presenting what Direct3D 11 drew. Write the owner's order decision of 2026-11-20: Direct3D 12 first.

Edit with the Edit tool; do not rewrite the file.

- [ ] **Step 6: Build and run every check**

Run: `.\build.bat`
Expected: no compiler warning; every entry passes except `engine`'s known lines (and the known flaky lines, rerun once). Put the figures in the HANDOFF paragraph (step 5.1) and in the report.

- [ ] **Step 7: Commit**

```bash
git add src/app/ui_check.h src/app/ui_check.cpp src/app/main.cpp scripts/run-check.ps1 HANDOFF.md
git commit -m "Plan 16 task 7: the live check's renderer, run-check.ps1 -Renderer, and HANDOFF"
```
