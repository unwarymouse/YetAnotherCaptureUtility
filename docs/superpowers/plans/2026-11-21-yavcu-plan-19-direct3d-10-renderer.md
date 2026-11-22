# Direct3D 10 Renderer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Renderer gains Direct3D 10: the processing stays on a Direct3D 11 device, and a Direct3D 10.1 swap chain presents the finished picture (one copy per present), with a fallback to Direct3D 11 and Driver mode refused on Direct3D 10.

**Architecture:** A third `IOutputDevice`, `D3D10OutputDevice`, makes a Direct3D 11 device (as `D3D11OutputDevice` does, through a shared helper) and a Direct3D 10.1 device with the swap chain. The presenter draws into a shared keyed-mutex Direct3D 11 texture; `present()` hands it to Direct3D 10, which copies it into its back buffer and presents. The fallback texts and the stage's relay name the renderer that failed.

**Tech Stack:** C++20, MSVC `/W4`, Direct3D 11.1, Direct3D 10.1 (`d3d10_1.h`, `d3d10_1.lib`), DXGI 1.2 flip model, keyed mutexes, Qt 6, `tests/check.h`, the app's checks.

**Spec:** `docs/superpowers/specs/2026-11-21-direct3d-10-renderer-design.md` (binding). Decisions this plan adds:

1. **`Renderer::D3D10` is added last** (`enum class Renderer { D3D11, D3D12, D3D10 }`), so the existing values keep their numbers. The menu shows it first.
2. **The fallback carries the renderer.** `OutputStage::takeRendererFallback(std::string *reason, Renderer *failed = nullptr)`: the stage queues pairs (the renderer asked for when the fallback happened, the reason) and its log line names that renderer. The window's box uses `RendererFallbackNoticeText(failed, reason)` and `RendererFallbackNoticeTitle(failed)`. The once-per-run rule stays one box per run for both windows, whichever renderer failed.
3. **One helper makes the Direct3D 11 device** for both `D3D11OutputDevice` and `D3D10OutputDevice`: `bool MakeD3D11Device(IDXGIAdapter1 *adapter, ComPtr<ID3D11Device> *device, ComPtr<ID3D11Device1> *device1, ComPtr<ID3D11DeviceContext> *context, std::string *error)` in `d3d11_output_device.{h,cpp}` (adapter, levels 11.1/11.0, BGRA support, 11.1 query, multithread protection; the texts of today's failures).
4. **A keyed-mutex wait that runs out skips the frame:** `beginFrame` returns false when the Direct3D 11 side cannot take key 0 within 1000 ms; `present()` returns `S_FALSE` (success, nothing presented) when the Direct3D 10 side cannot take key 1 within 1000 ms. Both log nothing themselves (the stage sees an unpresented frame).
5. **The fallback section** of the self-test (`src/app/selftest_renderer.cpp`, `CheckRendererFallback`) takes the renderer under test: with Direct3D 10 it runs the device case and the "chosen again" case (the frames case is Direct3D 12's only: Direct3D 10 opens the capture's frames on its Direct3D 11 device); with Direct3D 12 it runs as today. Its log-line count becomes the renderer's own line (`Direct3D 10 could not be used; ...` or `Direct3D 12 ...`): 1 on Direct3D 10, 2 on Direct3D 12.

## Global Constraints

- Work on branch `plan-19-direct3d-10` (made from `master` in Task 1); never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20, LF, SPDX header on every C++ file. Nothing under `obs-studio/` is touched.
- Implementers do not run the live or first-run check; never `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or `dist\bin\64bit\` settings, filters, markers or shader caches.
- Exact texts: menu `Direct3D 1&0` (object name `renderer10`) first in Video > Renderer, then `Direct3D 1&1`, `Direct3D 1&2`; `[video] renderer=d3d10`; warning `video.renderer=<value>: expected d3d10, d3d11 or d3d12; the default is used`; field `Direct3D 10`; message `Renderer: Direct3D 10`; box title `Direct3D 10 not used` / `Direct3D 12 not used`; box text `Direct3D <N> could not be used, so the picture is drawn with Direct3D 11.\n\nReason: <reason>\n\nThe program tries Direct3D <N> again at the next start, or when you choose it again in Video > Renderer.`; log `Direct3D <N> could not be used; the output uses Direct3D 11. Reason: <reason>`; reason of the check hook on Direct3D 10 `Direct3D 10 was made to fail by a check (0x80004005)`; Driver on Direct3D 10: field `Driver: not on Direct3D 10`, entry status tip `AMD Fluid Motion Frames does not work with Direct3D 10. Choose Direct3D 11 or 12 in Video > Renderer to use it.`
- Do not weaken or remove an existing check; existing checks that pin a renderer list or a box text are updated to the new exact texts (Direct3D 12's wording is unchanged).
- Known flaky lines (rerun once, report both): `engine`'s two sound lines; in `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`: generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, keyboard focus and title bar lines, the menu keyboard focus, the x3/x4 "rate shown ... (within 1)" lines, "at least 30 frames are presented in the 1.5 seconds after a rebuild", the engine's upstream-gap line.
- Commit trailer `Co-Authored-By: Claude <model> <noreply@anthropic.com>`. Comments in full sentences, tabs, the surrounding style.
- Commands: full `.\build.bat`; build only `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`; one entry `& $CTest --test-dir build\app -C RelWithDebInfo -R '^unit$' --output-on-failure` (or `selftest`, `selftest-d3d12`, `selftest-d3d10`, `ui`).

---

### Task 1: Direct3D 10 in the names, texts and fallback relay

**Files:** Modify `src/core/renderer.{h,cpp}`, `src/core/settings.cpp`, `tests/test_renderer.cpp`, `tests/test_settings.cpp`, `src/output/output_stage.{h,cpp}`, `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/ui/main_window_notices.cpp`, `src/ui/preview_window.cpp`, `src/app/selftest_renderer.cpp`, `src/app/ui_check_renderer.cpp`.

**Produces:** `Renderer::D3D10`; `std::string RendererFallbackNoticeText(Renderer failed, const std::string &reason)`; `std::string RendererFallbackNoticeTitle(Renderer failed)`; `bool OutputStage::takeRendererFallback(std::string *reason, Renderer *failed = nullptr)`; `void MainWindow::noteRendererFallback(Renderer failed, const QString &reason)`.

- [ ] **Step 1: Branch**: `git switch -c plan-19-direct3d-10`.
- [ ] **Step 2: Failing tests.** In `tests/test_renderer.cpp`: `RendererIniValue(Renderer::D3D10) == "d3d10"`, `RendererName(Renderer::D3D10) == "Direct3D 10"`, `ParseRenderer("d3d10")` gives D3D10 (and `"D3D10"` is refused); replace the notice test with both renderers: `RendererFallbackNoticeText(Renderer::D3D10, "X (0x1)")` equals `"Direct3D 10 could not be used, so the picture is drawn with Direct3D 11.\n\nReason: X (0x1)\n\nThe program tries Direct3D 10 again at the next start, or when you choose it again in Video > Renderer."`, the same with 12 equals plan 16's text, `RendererFallbackNoticeTitle(Renderer::D3D10) == "Direct3D 10 not used"` and 12's `"Direct3D 12 not used"`. In `tests/test_settings.cpp`: the bad-renderer test's expected warning lists `d3d10, d3d11 or d3d12`, and `"d3d10"` moves from the bad values to a round trip (`renderer=d3d10` reads as D3D10, no warning). Build: fails.
- [ ] **Step 3: `core/renderer`.** `enum class Renderer { D3D11, D3D12, D3D10 };` (comment: D3D10 added last in plan 19, so the values of plan 16 keep their numbers); the three functions handle D3D10; the two fallback functions take `Renderer failed` and format with `RendererName(failed)` (for D3D11 itself, which never falls back, they format the same way). `settings.cpp`: the warning lists the three values; the header comment `renderer: d3d10, d3d11 or d3d12 (Video > Renderer).`.
- [ ] **Step 4: The relay carries the renderer.** `OutputStage`: `fallbacks_` becomes `std::deque<std::pair<Renderer, std::string>>`; `relayRendererFallback()` pushes `{renderer_wanted_.load(), reason}` and logs `std::string(RendererName(renderer_wanted_.load())) + " could not be used; the output uses Direct3D 11. Reason: " + reason` (the "same reason as last logged" rule unchanged); `takeRendererFallback(std::string *reason, Renderer *failed = nullptr)` fills both. `MainWindow::noteRendererFallback(Renderer failed, const QString &reason)` (both callers: the main window's poll and the preview's poll pass the renderer) builds the text with `RendererFallbackNoticeText(failed, ...)` and keeps the failed renderer for the box's title (`renderer_fallback_failed_`); `showOlderNotice` uses `RendererFallbackNoticeTitle(renderer_fallback_failed_)`.
- [ ] **Step 5: The checks that pin the old texts.** `src/app/selftest_renderer.cpp` and `src/app/ui_check_renderer.cpp` call the two-argument functions with `Renderer::D3D12` (their expectations are Direct3D 12's and do not change). Build; `unit`, `selftest-d3d12` and `ui` pass.
- [ ] **Step 6: Commit**: "Plan 19 task 1: Direct3D 10 in the names and texts; the fallback names the renderer that failed".

---

### Task 2: The Direct3D 10 output device and the self-test on it

**Files:** Create `src/output/d3d10_output_device.{h,cpp}`. Modify `src/output/d3d11_output_device.{h,cpp}`, `src/output/d3d11_presenter.cpp`, `src/CMakeLists.txt`, `tests/CMakeLists.txt`, `src/app/selftest.cpp`, `src/app/selftest_renderer.{h,cpp}`.

**Consumes:** Task 1. **Produces:** `class D3D10OutputDevice final : public IOutputDevice`; `MakeD3D11Device(...)` (decision 3); the ctest entry `selftest-d3d10`; `CheckRendererFallback(IFrameSource &, HINSTANCE, Renderer)`.

- [ ] **Step 1: The failing entry.** `tests/CMakeLists.txt`, after `selftest-d3d12`:

```cmake
# Plan 19: the self-test with every output stage on Direct3D 10 (the benches on devices of their own left out; the fallback
# section's device case runs).
add_test(NAME selftest-d3d10
  COMMAND yavcu --selftest "${CMAKE_BINARY_DIR}/selftest-d3d10-report.txt" --renderer d3d10
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
set_tests_properties(selftest-d3d10 PROPERTIES TIMEOUT 240)
```

  In `src/app/selftest.cpp`, every `renderer == Renderer::D3D11` that leaves out the benches stays (D3D10 leaves them out too: they run on devices of their own); the call `if (renderer == Renderer::D3D12) CheckRendererFallback(...)` becomes `if (renderer != Renderer::D3D11) CheckRendererFallback(engine.frames(), wc.hInstance, renderer);`. Run the entry: it fails (the presenter has no Direct3D 10 device yet: `the output runs on Direct3D 10 (no fallback)` fails).
- [ ] **Step 2: The shared Direct3D 11 device helper** (decision 3): move the device part of `D3D11OutputDevice::create` (from `D3D11CreateDevice` through the multithread protection) into `MakeD3D11Device`, declared in `d3d11_output_device.h`; `D3D11OutputDevice::create` calls it. No change in behaviour.
- [ ] **Step 3: The device.** `src/output/d3d10_output_device.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <d3d10_1.h>
#include <dxgi1_2.h>
#include "output/output_device.h"

namespace yavcu {

// Direct3D 10 output (plan 19): the presenter draws with a Direct3D 11 device (made as D3D11OutputDevice makes it) into a shared
// keyed-mutex texture of the back buffer's size; present() hands it to a Direct3D 10.1 device on the same adapter, which copies it
// into its flip-model swap chain's buffer and presents. One copy per present; everything the presenter does runs on Direct3D 11.
class D3D10OutputDevice final : public IOutputDevice {
public:
	~D3D10OutputDevice() override { release(); }
	bool create(HWND hwnd, std::string *error) override;
	void release() override;
	Renderer renderer() const override { return Renderer::D3D10; }
	ID3D11Device *device() const override { return device_.Get(); }
	ID3D11Device1 *device1() const override { return device1_.Get(); }
	ID3D11DeviceContext *context() const override { return context_.Get(); }
	bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error) override;
	void beginShared(ID3D11Texture2D *) override {}
	void endShared(ID3D11Texture2D *) override {}
	bool beginFrame() override;
	ID3D11Texture2D *backBuffer() const override { return shared11_.Get(); }
	ID3D11RenderTargetView *target() const override { return target_.Get(); }
	uint32_t width() const override { return width_; }
	uint32_t height() const override { return height_; }
	HRESULT present(UINT sync_interval, UINT flags) override;
	bool resize(uint32_t width, uint32_t height) override;
	IDXGISwapChain1 *swapChain() const override { return swap_.Get(); }
	bool tearing() const override { return tearing_; }
	HANDLE waitable() const override { return waitable_; }

private:
	bool makeShared(uint32_t width, uint32_t height); // the shared texture, its view, the Direct3D 10 view of it, both mutexes
	void releaseShared();
	void setupPacing();

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<ID3D10Device1> device10_;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_;
	Microsoft::WRL::ComPtr<ID3D10Texture2D> back10_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> shared11_;
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
	Microsoft::WRL::ComPtr<IDXGIKeyedMutex> mutex11_;
	Microsoft::WRL::ComPtr<ID3D10Texture2D> shared10_;
	Microsoft::WRL::ComPtr<IDXGIKeyedMutex> mutex10_;
	bool frame_open_ = false; // the Direct3D 11 side holds key 0 (beginFrame to present)
	HANDLE waitable_ = nullptr;
	bool tearing_ = false;
	UINT swap_flags_ = 0;
	uint32_t width_ = 0;
	uint32_t height_ = 0;
};

} // namespace yavcu
```

  `src/output/d3d10_output_device.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d10_output_device.h"
#include <dxgi1_5.h>
#include <algorithm>
#include "output/d3d11_output_device.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

bool D3D10OutputDevice::create(HWND hwnd, std::string *error)
{
	release();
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
	if (!MakeD3D11Device(adapter.Get(), &device_, &device1_, &context_, error)) {
		release();
		return false;
	}
	hr = D3D10CreateDevice1(adapter.Get(), D3D10_DRIVER_TYPE_HARDWARE, nullptr, D3D10_CREATE_DEVICE_BGRA_SUPPORT,
				D3D10_FEATURE_LEVEL_10_1, D3D10_1_SDK_VERSION, &device10_);
	if (FAILED(hr))
		return fail("Could not create the Direct3D 10.1 device", hr);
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
	hr = factory->CreateSwapChainForHwnd(device10_.Get(), hwnd, &sd, nullptr, nullptr, &swap_);
	if (FAILED(hr))
		return fail("Could not create the Direct3D 10 swap chain", hr);
	factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
	setupPacing();
	if (!makeShared(sd.Width, sd.Height))
		return fail("Could not create the texture shared between Direct3D 11 and 10", E_FAIL);
	return true;
}

bool D3D10OutputDevice::makeShared(uint32_t width, uint32_t height)
{
	releaseShared();
	if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&back10_))))
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = width;
	td.Height = height;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
	ComPtr<IDXGIResource> resource;
	HANDLE handle = nullptr;
	if (FAILED(device_->CreateTexture2D(&td, nullptr, &shared11_)) ||
	    FAILED(device_->CreateRenderTargetView(shared11_.Get(), nullptr, &target_)) || FAILED(shared11_.As(&mutex11_)) ||
	    FAILED(shared11_.As(&resource)) || FAILED(resource->GetSharedHandle(&handle)) ||
	    FAILED(device10_->OpenSharedResource(handle, IID_PPV_ARGS(&shared10_))) || FAILED(shared10_.As(&mutex10_)))
		return false;
	width_ = width;
	height_ = height;
	return true;
}

void D3D10OutputDevice::releaseShared()
{
	if (frame_open_ && mutex11_)
		mutex11_->ReleaseSync(0);
	frame_open_ = false;
	if (context_)
		context_->OMSetRenderTargets(0, nullptr, nullptr);
	mutex10_.Reset();
	shared10_.Reset();
	back10_.Reset();
	target_.Reset();
	mutex11_.Reset();
	shared11_.Reset();
	if (device10_)
		device10_->ClearState();
}

void D3D10OutputDevice::setupPacing()
{
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	ComPtr<IDXGISwapChain2> swap2;
	if (!swap_ || FAILED(swap_.As(&swap2)))
		return;
	swap2->SetMaximumFrameLatency(1);
	waitable_ = swap2->GetFrameLatencyWaitableObject();
}

void D3D10OutputDevice::release()
{
	releaseShared();
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap_.Reset();
	if (device10_) {
		device10_->ClearState();
		device10_->Flush();
	}
	device10_.Reset();
	if (context_) {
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

bool D3D10OutputDevice::openShared(HANDLE handle, ComPtr<ID3D11Texture2D> *texture, std::string *error)
{
	if (!device1_)
		return DeviceFail(error, "The Direct3D 10 output is not built", E_FAIL);
	const HRESULT hr = device1_->OpenSharedResource1(handle, IID_PPV_ARGS(texture->ReleaseAndGetAddressOf()));
	if (FAILED(hr))
		return DeviceFail(error, "Could not open a shared frame texture", hr);
	return true;
}

bool D3D10OutputDevice::beginFrame()
{
	if (!swap_ || !mutex11_)
		return false;
	if (frame_open_)
		return true;
	// Plan 19 decision 4: a wait that runs out skips the frame.
	if (mutex11_->AcquireSync(0, 1000) != S_OK)
		return false;
	frame_open_ = true;
	return true;
}

HRESULT D3D10OutputDevice::present(UINT sync_interval, UINT flags)
{
	if (!swap_ || !mutex11_)
		return E_FAIL;
	if (frame_open_) {
		context_->OMSetRenderTargets(0, nullptr, nullptr);
		mutex11_->ReleaseSync(1);
		frame_open_ = false;
	}
	context_->Flush();
	if (mutex10_->AcquireSync(1, 1000) != S_OK)
		return S_FALSE; // decision 4: nothing presented, not a failure
	device10_->CopyResource(back10_.Get(), shared10_.Get());
	mutex10_->ReleaseSync(0);
	return swap_->Present(sync_interval, flags);
}

bool D3D10OutputDevice::resize(uint32_t width, uint32_t height)
{
	if (!swap_)
		return false;
	releaseShared();
	if (FAILED(swap_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_flags_)))
		return false;
	setupPacing();
	return makeShared(width, height);
}

} // namespace yavcu
```

  Note: `present()` returning `S_FALSE` leaves `last_present_count_` at the swap chain's last count (the presenter reads `GetLastPresentCount` after a success); acceptable. Add the files to `yavcu_output` next to the Direct3D 12 device and `d3d10_1` to its link libraries.
- [ ] **Step 4: The presenter.** In `D3D11Presenter::init`, generalise the Direct3D 12 block: for `wanted_ == Renderer::D3D10` make a `D3D10OutputDevice` (the fail-point text `Direct3D 10 was made to fail by a check`); for D3D12 as today (with `!frames_failed_on_d3d12_`); the rest of the fallback (adopt, `fell_back`, Direct3D 11, note after it runs) is shared. `#include "output/d3d10_output_device.h"`.
- [ ] **Step 5: The fallback section takes the renderer** (decision 5). `CheckRendererFallback(IFrameSource &frames, HINSTANCE instance, Renderer renderer)`: cases 1 and 2 with `renderer` in place of `Renderer::D3D12` (texts from `RendererName(renderer)`, the device reason `"<Direct3D N> was made to fail by a check (0x80004005)"`); cases 3 and 4 only when `renderer == Renderer::D3D12`; the log count: lines starting with `RendererName(renderer) + " could not be used; the output uses Direct3D 11. Reason: "`, expected 2 on Direct3D 12 and 1 on Direct3D 10.
- [ ] **Step 6: Build and run** `selftest-d3d10` (passes; report its time and count), `selftest-d3d12`, `selftest`; then the full `.\build.bat`.
- [ ] **Step 7: Commit**: "Plan 19 task 2: the Direct3D 10 output device and the self-test on it".

---

### Task 3: Direct3D 10 in the windows, the checks, the live check, HANDOFF

**Files:** Modify `src/ui/main_window_menus.cpp`, `src/ui/main_window_video.cpp`, `src/ui/preview_window.cpp`, `src/ui/video_menu.{h,cpp}` (if the Driver status tip is set there), `src/app/ui_check_renderer.cpp`, `src/app/ui_check_driver.cpp`, `src/app/main.cpp` (usage text), `scripts/run-check.ps1`, `HANDOFF.md`.

- [ ] **Step 1: Failing ui checks.**
  - `ui_check_renderer.cpp`: the entry list becomes `Direct3D 1&0`, `Direct3D 1&1`, `Direct3D 1&2` (keys 0, 1, 2; object names `renderer10`, `renderer11`, `renderer12`); a Direct3D 10 step after the Direct3D 12 step: choose `renderer10`, message `Renderer: Direct3D 10`, field `Direct3D 10`, preview `Direct3D 10`, frames flowing (at least 20 in 1 s), then back to Direct3D 11 (as the section's later steps expect). The restored-window check gains a Direct3D 10 case (a window started with `renderer = D3D10` ticks `renderer10` and builds Direct3D 10, no notice).
  - `ui_check_driver.cpp`: a step with Direct3D 10 in use (choose `renderer10`, wait for its message): choose Driver: field `Driver: not on Direct3D 10`, the Driver entry's status tip is the Direct3D 10 text; fullscreen on: `driverPresentForCheck()` false; leave fullscreen; back to Direct3D 11: the field `Driver: fullscreen needed` and the entry's normal status tip; mode Off at the end.
  Build: fails or the lines fail.
- [ ] **Step 2: The menu.** `main_window_menus.cpp`'s `renderer_entries[]` gains `{Renderer::D3D10, "renderer10", tr("Direct3D 1&0")}` as its first element.
- [ ] **Step 3: Driver on Direct3D 10.** Both windows' `updateDriverPresent()`: `... && isFullScreen() && stage_->rendererInUse() != Renderer::D3D10`. The main window's `frameGenerationText()` Driver branch: `stage_->rendererInUse() == Renderer::D3D10 ? "Driver: not on Direct3D 10" : DriverFieldText(isFullScreen())` (add `DriverNotOnD3D10FieldText()` and `DriverNotOnD3D10Tip()` to `core/status_text` with unit tests, exact texts). The Driver entry's status tip follows the renderer in use (set at each poll in both windows, keeping the normal tip in the action's property `normalTip` as `UpdateAmdX2Entries` was specified in plan 16).
- [ ] **Step 4: Live check and script.** `run-check.ps1`: `-Renderer` accepts `d3d10` (the refusal message lists `d3d10, d3d11 or d3d12`); `main.cpp`'s usage lines list `d3d10|d3d11|d3d12` (the parse already uses `ParseRenderer`).
- [ ] **Step 5: HANDOFF** (Edit tool; check the added lines for control characters): a "Plan 19 (Direct3D 10 renderer)" paragraph before plan 18's (branch, spec, plan, what the owner gets, how it works, checks, final build figures from the real run); check modes (`selftest-d3d10`, `--renderer d3d10`); owner step 59 (spec text); "## Live runs of plan 19 (for the controller)": `-Renderer d3d10` with `-FrameGen off` and `-FrameGen adaptive` against `-Renderer d3d11` the same day, `-Display 1`, the console on; "Next plans": plan 19 built, the renderer order done.
- [ ] **Step 6: Full `.\build.bat`** (report the time: three self-test entries now), figures into HANDOFF.
- [ ] **Step 7: Commit**: "Plan 19 task 3: Direct3D 10 in the windows, the checks, the live check, and HANDOFF".
