# Fullscreen Straight to the Screen and Driver Frame Generation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fullscreen presents straight to the screen (no composition, about one refresh less delay) in every mode, with a fullscreen type (Borderless or Exclusive) in Video > Fullscreen Type; and Video > Frame Generation > Driver shows real frames in fullscreen with VSync off for AMD Fluid Motion Frames.

**Architecture:** A probe first measures which swap chain setups Windows flips straight to the screen on the owner's card. The result sets two constants (`kChildFullscreenFlipsDirectly`, `kChildCanBeExclusive`); where today's child window does not qualify, fullscreen moves the output onto a top-level `FullscreenOutput` window covering the screen (the output stage rebuilds onto a new window handle). Exclusive goes through `IOutputDevice::setExclusive` on both renderers. Driver mode is a frame generation mode with no generator: while it is chosen and the window is fullscreen, the stage presents with VSync off and tearing allowed.

**Tech Stack:** C++20, MSVC `/W4`, Direct3D 11 and 12 (through `IOutputDevice`), DXGI flip model (`SetFullscreenState`, `GetFrameStatistics`, `IDXGISwapChainMedia`), Qt 6 widgets, the repo's unit framework (`tests/check.h`), the app's own checks.

**Spec:** `docs/superpowers/specs/2026-11-21-fullscreen-and-driver-frame-generation-design.md`. Every statement in it is binding; read it before starting a task. Decisions this plan adds or adjusts (binding too):

1. **The probe's rule.** A setup is "straight to the screen" when its median present-to-screen time with VSync is at least 0.7 refresh below the windowed baseline's. The spec's second condition ("tearing presents go through") is dropped: with the flip model and sync interval 0, a composed window also accepts presents faster than the refresh (they are dropped, not torn), so the present rate cannot tell. The probe still prints the VSync-off figures and `IDXGISwapChainMedia`'s composition mode, for information.
2. **Two constants decide the fullscreen path** (`src/ui/fullscreen_output.h`, set in Task 5 from the probe's note): `kChildFullscreenFlipsDirectly` (setup 2 straight to the screen) and `kChildCanBeExclusive` (setup 5 passed). The output moves to the `FullscreenOutput` window when `(type == Borderless && !kChildFullscreenFlipsDirectly) || (type == Exclusive && !kChildCanBeExclusive)`; otherwise fullscreen is today's (the picture's child window) and Exclusive is applied to that swap chain.
3. **The fullscreen key is Alt+Enter** (`fullscreen_action_`, both windows); F11 is Take Screenshot (Raw). Escape leaves fullscreen.
4. **Driver presents** need no presenter change: the stage presents with `params.vsync = false` while driver presents are on (the presenter already adds `DXGI_PRESENT_ALLOW_TEARING` when VSync is off and the device allows tearing). Generated frames never occur in Driver mode (its generation request is Off). A check hook reports the last present's VSync and whether the device allows tearing.
5. **Notices with Driver.** Choosing Driver does not show the frame generation VSync notice ("Frame generation always presents with VSync") nor Adaptive's; it shows its own once (spec text). The limit exclusion is as for the other modes.
6. **Exclusive and release.** `IOutputDevice::release()` leaves exclusive first (DXGI requires the windowed state before a swap chain goes). Exclusive is asked for by the window through `OutputStage::setExclusive(bool)` and applied by the output thread after each build and on a change.
7. **The `FullscreenOutput` window** is a `VideoWidget` (the picture's class) made top-level and frameless, so its size signal, redraw signal and double-click work as the picture's. It holds every `QAction` of its owner window (`addActions`), so all shortcuts work in it; an event filter in the owner sends Escape to the owner's fullscreen toggle. In a check's window it is shown without activation.

**Scope change (owner, 2026-11-21, after Task 1):** the probe found that no setup goes straight to the screen on either of the owner's displays (`docs/notes/fullscreen-probe-results.md`), so plan 18 builds **Driver mode only**:
- Task 1: done (the probe and its note stay).
- Task 2: only the Driver parts: `FrameGenMode::Driver`, its texts, `[framegen] driver_notice_shown` and the mode warnings. No `core/fullscreen`, no `FullscreenType`, no `[video] fullscreen_type`, no `tests/test_fullscreen.cpp`, no fullscreen-type settings tests.
- Tasks 3 and 4: as written.
- Task 5: dropped (no exclusive, no `FullscreenOutput`, no Video > Fullscreen Type; `CheckVideoMenu` is unchanged).
- Task 6: `--fullscreen` is a flag without a type (`run-check.ps1 -Fullscreen` a switch): the live window enters today's fullscreen for the warm-up and the measuring period; the report prints `fullscreen: yes`. The first-run lines cover `mode=driver` only. HANDOFF records the probe's findings, the scope change, and that the fullscreen delay saving is not available on this PC (cause unknown); owner step 58 without the fullscreen type.
The Global Constraints' texts for the fullscreen type and exclusive no longer apply.

## Global Constraints

- Work on branch `plan-18-fullscreen` (made from `master` in Task 1); never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20. LF line endings. Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Nothing under `obs-studio/` is touched.
- Implementers do not run the live or first-run check. Never run `run.bat` or the normal viewer. Never touch `%APPDATA%\YetAnotherVideoCaptureUtility`, `dist\bin\64bit\yavcu.ini`, `dist\bin\64bit\filters.json`, `dist\bin\64bit\filters.bad.json`, `dist\bin\64bit\filter_loading.txt`, `dist\bin\64bit\plugin_loading.txt`, `dist\bin\64bit\shader-cache` or `dist\bin\64bit\shader-cache-checks`. Nothing is built into `dist` except what is built there today.
- Exact texts:
  - Frame Generation entry `D&river (Fluid Motion Frames)` (object name `frameGen6`), after `A&daptive (to the target frame rate)`, before the separator and `&Target Frame Rate...`. Status tip `Show real frames in fullscreen with VSync off, for AMD Fluid Motion Frames turned on in AMD Software.`
  - `[framegen] mode=driver`; `[preview] framegen_mode=driver`; the mode warnings list `off, auto, always, adaptive, x3, x4 or driver`.
  - Field texts `Driver: on`, `Driver: fullscreen needed`. Mode message `Frame generation driver`.
  - Driver notice: title `Driver frame generation`, text `Driver frame generation shows real frames in fullscreen with VSync off, so that AMD Fluid Motion Frames can add frames. Turn Fluid Motion Frames on for yavcu.exe (or for all games) in AMD Software: Adrenalin Edition. The program cannot tell whether the driver is adding frames.\n\nThis message is shown once.`; flag `[framegen] driver_notice_shown`.
  - Video > `Fullscreen &Type` (object name `fullscreenType`), after `&Renderer`, entries `&Borderless` (`fullscreenBorderless`, default) and `&Exclusive` (`fullscreenExclusive`); status tip `Choose how fullscreen shows the picture. Takes effect the next time fullscreen is entered.`; messages `Fullscreen type: Borderless` / `Fullscreen type: Exclusive`; `[video] fullscreen_type=borderless|exclusive`, warning `video.fullscreen_type=<value>: expected borderless or exclusive; the default is used`.
  - Exclusive messages: `Exclusive fullscreen was lost; the picture continues borderless.` (once per fullscreen) and `Exclusive fullscreen is not available; borderless is used.`
  - `FullscreenOutput`'s accessible name `Picture`, object name `fullscreenOutput`.
- The main window's behaviour, texts and checks stay as they are except: the new entries, the Video menu entry list in `CheckVideoMenu` gaining `Fullscreen Type` after `Renderer`, and the Frame Generation entry lists gaining Driver. Do not weaken or remove an existing check or tolerance.
- Known results that are not the implementer's to fix (rerun the entry once, report both runs): `engine`'s two sound lines (`audio_monitor_init_wasapi ... 8889000A`, the loopback recorder); load-dependent lines in `selftest`, `selftest-d3d12` or `ui`: generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, "no window of the check took the keyboard focus", "... title bar is readable on screen", the menu keyboard focus, the x3/x4 "rate shown ... (within 1)" lines, "at least 30 frames are presented in the 1.5 seconds after a rebuild", the engine's upstream-gap line.
- Commit messages end with `Co-Authored-By: Claude <model> <noreply@anthropic.com>` with the implementer's own model name.
- Comments in plain full sentences, tabs, the surrounding code's style. New files go into the CMake lists next to their neighbours.

### Commands (PowerShell, repository root `<repo>`)
- Full build and all checks: `.\build.bat`.
- Build only: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo`.
- Unit tests: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^unit$' --output-on-failure`.
- One entry: `& $CTest --test-dir build\app -C RelWithDebInfo -R '^(selftest|selftest-d3d12|ui)$' --output-on-failure`.

## File structure

| File | Task | Responsibility |
|---|---|---|
| `tools/fullscreen_probe/{CMakeLists.txt,main.cpp}`, `CMakeLists.txt` | 1 | The probe |
| `docs/notes/fullscreen-probe-results.md` | 1 | Its results |
| `src/core/fullscreen.{h,cpp}`, `tests/test_fullscreen.cpp` | 2 | `FullscreenType`, ini values, names, messages |
| `src/core/framegen.{h,cpp}`, `src/core/status_text.{h,cpp}`, `src/core/settings.{h,cpp}`, `tests/test_framegen.cpp`, `tests/test_status_text.cpp`, `tests/test_settings.cpp` | 2 | `FrameGenMode::Driver`, texts, settings |
| `src/output/output_stage.{h,cpp}`, `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/app/selftest_driver.{h,cpp}`, `src/app/selftest.cpp` | 3 | Driver presents and their self-test section |
| `src/ui/video_menu.{h,cpp}`, `src/ui/main_window*.{h,cpp}`, `src/ui/preview_window.{h,cpp}`, `src/app/ui_check_driver.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp` (+ the check that lists Frame Generation's entries) | 4 | Driver in the windows and its ui section |
| `src/output/output_device.h`, `src/output/d3d11_output_device.{h,cpp}`, `src/output/d3d12_output_device.{h,cpp}`, `src/output/d3d11_presenter.{h,cpp}`, `src/output/output_stage.{h,cpp}`, `src/ui/fullscreen_output.{h,cpp}`, `src/ui/main_window*`, `src/ui/preview_window.*`, `src/app/ui_check_fullscreen.cpp`, `src/app/ui_check_video.cpp` | 5 | Exclusive, the fullscreen path, Video > Fullscreen Type |
| `src/app/ui_check.{h,cpp}`, `src/app/main.cpp`, `scripts/run-check.ps1`, `src/app/first_run_check.cpp`, `HANDOFF.md` | 6 | `--fullscreen`, first-run lines, HANDOFF |

---

### Task 1: The fullscreen probe

**Files:** Create `tools/fullscreen_probe/CMakeLists.txt`, `tools/fullscreen_probe/main.cpp`, `docs/notes/fullscreen-probe-results.md`. Modify `CMakeLists.txt`.

**Produces:** the note with four summary lines later tasks read:
- `summary: child fullscreen straight to the screen: <yes|no>`
- `summary: top-level fullscreen straight to the screen: <yes|no>`
- `summary: exclusive on the top-level window: <PASS|FAIL>, straight to the screen: <yes|no>`
- `summary: exclusive on the child window: <PASS|FAIL>, straight to the screen: <yes|no>`

The probe covers the primary display. Setups 4 and 5 (exclusive) take the screen and the keyboard focus for about 4 s each; the probe prints a warning and waits 5 s first. The implementer runs it (the owner was told).

- [ ] **Step 1: Make the branch**: `git switch -c plan-18-fullscreen`.
- [ ] **Step 2: CMake.** `tools/fullscreen_probe/CMakeLists.txt`:

```cmake
# Plan 18, task 1: which swap chain setups Windows flips straight to the screen on this PC. Run by hand (not a ctest entry); its
# results are in docs/notes/fullscreen-probe-results.md.
add_executable(fullscreen_probe main.cpp)
target_link_libraries(fullscreen_probe PRIVATE d3d11 dxgi)
yavcu_common(fullscreen_probe)
```

In the top-level `CMakeLists.txt`, after `add_subdirectory(tools/d3d12_probe)`, add `add_subdirectory(tools/fullscreen_probe)`.

- [ ] **Step 3: The probe.** `tools/fullscreen_probe/main.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Plan 18, task 1: which swap chain setups Windows flips straight to the screen on this PC (no composition: about one refresh less
// from Present to the screen). On the primary display, with a Direct3D 11 device on adapter 0 and the program's swap chain (flip
// discard, 3 BGRA buffers, the frame-latency object at latency 1, tearing allowed when the system allows it), each setup presents
// for 3 s with VSync and 1 s with VSync off. Setups: 1 a 640x360 window (the composed baseline); 2 a borderless window covering the
// display with a child window covering it, the swap chain on the child (the program's fullscreen today); 3 a borderless window
// covering the display, the swap chain on it; 4 setup 3 in exclusive fullscreen; 5 exclusive fullscreen tried on setup 2's child.
// Straight to the screen: the median Present-to-screen time with VSync at least 0.7 refresh below setup 1's (plan 18 decision 1).
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

LARGE_INTEGER g_freq;

double QpcMs(LONGLONG ticks)
{
	return (double)ticks * 1000.0 / (double)g_freq.QuadPart;
}

LONGLONG Now()
{
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart;
}

void Pump()
{
	MSG msg;
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
}

LRESULT CALLBACK ProbeProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

double Median(std::vector<double> v)
{
	if (v.empty())
		return -1.0;
	std::sort(v.begin(), v.end());
	return v[v.size() / 2];
}

struct Figures {
	bool made = false;
	std::string error;
	double median_ms = -1.0;  // Present to screen, VSync on
	double mean_ms = -1.0;
	int seen = 0;              // presents whose screen time was seen
	double refresh_ms = -1.0;  // median interval between consecutive screen times
	double off_median_ms = -1.0; // Present to screen, VSync off
	int off_presents = 0;
	std::string composition;   // IDXGISwapChainMedia's mode of the last present, or "not available"
};

const char *CompositionName(DXGI_FRAME_PRESENTATION_MODE mode)
{
	switch (mode) {
	case DXGI_FRAME_PRESENTATION_MODE_COMPOSED:
		return "composed";
	case DXGI_FRAME_PRESENTATION_MODE_OVERLAY:
		return "overlay";
	case DXGI_FRAME_PRESENTATION_MODE_NONE:
		return "none";
	case DXGI_FRAME_PRESENTATION_MODE_COMPOSITION_FAILURE:
		return "composition failure";
	}
	return "?";
}

// Presents for `ms` milliseconds (VSync on or off) and collects the Present-to-screen times.
void Measure(ID3D11Device *device, ID3D11DeviceContext *context, IDXGISwapChain1 *swap, HANDLE waitable, bool tearing,
	     bool vsync, int ms, std::vector<double> *latencies, std::vector<double> *intervals, int *presents,
	     std::string *composition)
{
	ComPtr<ID3D11Texture2D> back;
	ComPtr<ID3D11RenderTargetView> target;
	std::map<UINT, LONGLONG> sent; // present count -> QPC just before Present
	UINT last_seen = 0;
	LONGLONG last_sync = 0;
	const LONGLONG end = Now() + (LONGLONG)ms * g_freq.QuadPart / 1000;
	int frame = 0;
	while (Now() < end) {
		Pump();
		if (waitable)
			WaitForSingleObjectEx(waitable, 1000, FALSE);
		if (!target) {
			if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&back))) ||
			    FAILED(device->CreateRenderTargetView(back.Get(), nullptr, &target)))
				return;
		}
		const float colour[4] = {0.1f, (float)(frame % 60) / 60.0f, 0.3f, 1.0f};
		context->ClearRenderTargetView(target.Get(), colour);
		const LONGLONG before = Now();
		const HRESULT hr = swap->Present(vsync ? 1 : 0, !vsync && tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
		++frame;
		UINT count = 0;
		if (SUCCEEDED(hr) && SUCCEEDED(swap->GetLastPresentCount(&count))) {
			sent[count] = before;
			++*presents;
		}
		DXGI_FRAME_STATISTICS fs = {};
		if (SUCCEEDED(swap->GetFrameStatistics(&fs)) && fs.SyncQPCTime.QuadPart > 0 && fs.PresentCount != last_seen) {
			const auto it = sent.find(fs.PresentCount);
			if (it != sent.end())
				latencies->push_back(QpcMs(fs.SyncQPCTime.QuadPart - it->second));
			if (last_seen != 0 && fs.PresentCount == last_seen + 1 && intervals)
				intervals->push_back(QpcMs(fs.SyncQPCTime.QuadPart - last_sync));
			last_seen = fs.PresentCount;
			last_sync = fs.SyncQPCTime.QuadPart;
		}
	}
	ComPtr<IDXGISwapChainMedia> media;
	DXGI_FRAME_STATISTICS_MEDIA stats = {};
	if (SUCCEEDED(swap->QueryInterface(IID_PPV_ARGS(&media))) && SUCCEEDED(media->GetFrameStatisticsMedia(&stats)))
		*composition = CompositionName(stats.CompositionMode);
	else
		*composition = "not available";
}

// One setup: a swap chain on `target_window`; exclusive asks for SetFullscreenState(TRUE) first.
Figures RunSetup(ID3D11Device *device, ID3D11DeviceContext *context, IDXGIFactory2 *factory, HWND target_window, bool exclusive,
		 bool tearing)
{
	Figures f;
	RECT rc = {};
	GetClientRect(target_window, &rc);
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
	sd.Flags = (tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
	ComPtr<IDXGISwapChain1> swap;
	HRESULT hr = factory->CreateSwapChainForHwnd(device, target_window, &sd, nullptr, nullptr, &swap);
	if (FAILED(hr)) {
		char text[96];
		snprintf(text, sizeof(text), "the swap chain was not made (0x%08lx)", (unsigned long)hr);
		f.error = text;
		return f;
	}
	factory->MakeWindowAssociation(target_window, DXGI_MWA_NO_ALT_ENTER);
	if (exclusive) {
		hr = swap->SetFullscreenState(TRUE, nullptr);
		if (SUCCEEDED(hr))
			hr = swap->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, sd.Flags);
		if (FAILED(hr)) {
			char text[96];
			snprintf(text, sizeof(text), "exclusive fullscreen failed (0x%08lx)", (unsigned long)hr);
			f.error = text;
			swap->SetFullscreenState(FALSE, nullptr);
			return f;
		}
		Sleep(1000); // the mode switch settles
	}
	ComPtr<IDXGISwapChain2> swap2;
	HANDLE waitable = nullptr;
	if (SUCCEEDED(swap.As(&swap2))) {
		swap2->SetMaximumFrameLatency(1);
		waitable = swap2->GetFrameLatencyWaitableObject();
	}
	std::vector<double> latencies, intervals, off;
	int presents = 0, off_presents = 0;
	std::string ignored;
	Measure(device, context, swap.Get(), waitable, tearing, true, 3000, &latencies, &intervals, &presents, &ignored);
	Measure(device, context, swap.Get(), waitable, tearing, false, 1000, &off, nullptr, &off_presents, &f.composition);
	if (exclusive) {
		BOOL still = FALSE;
		swap->GetFullscreenState(&still, nullptr);
		if (!still)
			f.error = "exclusive fullscreen was lost during the measurement";
		swap->SetFullscreenState(FALSE, nullptr);
	}
	if (waitable)
		CloseHandle(waitable);
	context->ClearState();
	context->Flush();
	f.made = f.error.empty();
	f.median_ms = Median(latencies);
	double sum = 0.0;
	for (double v : latencies)
		sum += v;
	f.mean_ms = latencies.empty() ? -1.0 : sum / (double)latencies.size();
	f.seen = (int)latencies.size();
	f.refresh_ms = Median(intervals);
	f.off_median_ms = Median(off);
	f.off_presents = off_presents;
	return f;
}

void Print(const char *name, const Figures &f)
{
	if (!f.error.empty() && f.seen == 0) {
		std::printf("%s: FAIL (%s)\n", name, f.error.c_str());
		return;
	}
	std::printf("%s: %s; VSync on: Present to screen median %.2f ms, mean %.2f ms, %d presents seen, refresh %.3f ms; VSync off: "
		    "median %.2f ms over %d presents; composition mode %s\n",
		    name, f.error.empty() ? "made" : f.error.c_str(), f.median_ms, f.mean_ms, f.seen, f.refresh_ms, f.off_median_ms,
		    f.off_presents, f.composition.c_str());
}

bool Straight(const Figures &f, const Figures &baseline)
{
	const double refresh = baseline.refresh_ms > 0.0 ? baseline.refresh_ms : 16.667;
	return f.made && f.seen >= 60 && baseline.seen >= 60 && f.median_ms <= baseline.median_ms - 0.7 * refresh;
}

} // namespace

int main()
{
	QueryPerformanceFrequency(&g_freq);
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	ComPtr<IDXGIFactory2> factory;
	ComPtr<IDXGIAdapter1> adapter;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters1(0, &adapter))) {
		std::printf("No DXGI factory or adapter.\nRESULT: FAIL\n");
		return 1;
	}
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
				     D3D11_SDK_VERSION, &device, nullptr, &context))) {
		std::printf("No Direct3D 11 device.\nRESULT: FAIL\n");
		return 1;
	}
	ComPtr<IDXGIFactory5> factory5;
	BOOL allow = FALSE;
	const bool tearing = SUCCEEDED(factory.As(&factory5)) &&
			     SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow))) && allow;
	DXGI_ADAPTER_DESC1 desc = {};
	adapter->GetDesc1(&desc);
	MONITORINFO mi = {sizeof(mi)};
	GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
	const RECT screen = mi.rcMonitor;
	const int sw = screen.right - screen.left, sh = screen.bottom - screen.top;
	std::printf("adapter 0: %ls; primary display %dx%d; tearing allowed: %s\n", desc.Description, sw, sh, tearing ? "yes" : "no");

	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSW wc = {};
	wc.lpfnWndProc = ProbeProc;
	wc.hInstance = instance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.lpszClassName = L"YavcuFullscreenProbe";
	RegisterClassW(&wc);
	auto popup = [&](bool activate) {
		HWND w = CreateWindowExW(0, wc.lpszClassName, L"YAVCU fullscreen probe", WS_POPUP, screen.left, screen.top, sw, sh,
					 nullptr, nullptr, instance, nullptr);
		ShowWindow(w, activate ? SW_SHOW : SW_SHOWNOACTIVATE);
		if (activate)
			SetForegroundWindow(w);
		Pump();
		Sleep(500);
		Pump();
		return w;
	};

	// 1. The composed baseline.
	HWND window = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU fullscreen probe", WS_OVERLAPPEDWINDOW, 100, 100, 640,
				      400, nullptr, nullptr, instance, nullptr);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	Pump();
	const Figures baseline = RunSetup(device.Get(), context.Get(), factory.Get(), window, false, tearing);
	DestroyWindow(window);
	Print("1 window", baseline);

	// 2. Today's fullscreen: the swap chain on a child covering a borderless window that covers the display.
	HWND parent = popup(false);
	HWND child = CreateWindowExW(0, wc.lpszClassName, L"child", WS_CHILD | WS_VISIBLE, 0, 0, sw, sh, parent, nullptr, instance,
				     nullptr);
	Pump();
	const Figures child_full = RunSetup(device.Get(), context.Get(), factory.Get(), child, false, tearing);
	Print("2 child fullscreen", child_full);

	// 3. The swap chain on the borderless window itself.
	HWND top = popup(false);
	const Figures top_full = RunSetup(device.Get(), context.Get(), factory.Get(), top, false, tearing);
	Print("3 top-level fullscreen", top_full);
	DestroyWindow(top);

	std::printf("Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. "
		    "Starting in 5 s.\n");
	std::fflush(stdout);
	Sleep(5000);
	// 4. Exclusive on a top-level window.
	HWND top_ex = popup(true);
	const Figures top_exclusive = RunSetup(device.Get(), context.Get(), factory.Get(), top_ex, true, tearing);
	Print("4 exclusive top-level", top_exclusive);
	DestroyWindow(top_ex);
	// 5. Exclusive on setup 2's child.
	ShowWindow(parent, SW_SHOW);
	SetForegroundWindow(parent);
	Pump();
	const Figures child_exclusive = RunSetup(device.Get(), context.Get(), factory.Get(), child, true, tearing);
	Print("5 exclusive child", child_exclusive);
	DestroyWindow(parent);
	Pump();

	auto yes = [](bool b) { return b ? "yes" : "no"; };
	std::printf("summary: child fullscreen straight to the screen: %s\n", yes(Straight(child_full, baseline)));
	std::printf("summary: top-level fullscreen straight to the screen: %s\n", yes(Straight(top_full, baseline)));
	std::printf("summary: exclusive on the top-level window: %s, straight to the screen: %s\n",
		    top_exclusive.made ? "PASS" : "FAIL", yes(Straight(top_exclusive, baseline)));
	std::printf("summary: exclusive on the child window: %s, straight to the screen: %s\n", child_exclusive.made ? "PASS" : "FAIL",
		    yes(Straight(child_exclusive, baseline)));
	std::printf("RESULT: done\n");
	return 0;
}
```

- [ ] **Step 4: Build it**: `. .\scripts\env.ps1; & $CMake --build build\app --config RelWithDebInfo --target fullscreen_probe` — no warning.
- [ ] **Step 5: Run it twice** from a quiet desktop (no other fullscreen app): `& build\app\tools\fullscreen_probe\RelWithDebInfo\fullscreen_probe.exe | Tee-Object build\fullscreen-probe-output.txt`. Report any summary line that differs between the runs as unsteady, with both outputs.
- [ ] **Step 6: The note.** `docs/notes/fullscreen-probe-results.md`, from the real output only: date, adapter and display line; the four summary lines verbatim; "What it means for plan 18": the values of `kChildFullscreenFlipsDirectly` (summary line 1) and `kChildCanBeExclusive` (line 4 PASS and straight), and which path each type takes (decision 2); the composition modes seen; the complete output of both runs.
- [ ] **Step 7: The gate.** If neither line 1 nor line 2 says yes, commit the note and stop: report back (the spec: plan 18 stops after task 1; the owner decides whether Driver mode alone is built).
- [ ] **Step 8: Commit**: `git add CMakeLists.txt tools/fullscreen_probe docs/notes/fullscreen-probe-results.md; git commit -m "Plan 18 task 1: the fullscreen probe and its results on this card"`.

---

### Task 2: The names, texts and settings

**Files:** Create `src/core/fullscreen.{h,cpp}`, `tests/test_fullscreen.cpp`. Modify `src/core/framegen.{h,cpp}`, `src/core/status_text.{h,cpp}`, `src/core/settings.{h,cpp}`, `tests/test_framegen.cpp`, `tests/test_status_text.cpp`, `tests/test_settings.cpp`, `src/CMakeLists.txt`, `tests/CMakeLists.txt`.

**Produces:** `enum class FullscreenType { Borderless, Exclusive }`; `const char *FullscreenTypeIniValue(FullscreenType)`; `bool ParseFullscreenType(const std::string &, FullscreenType *)`; `const char *FullscreenTypeName(FullscreenType)` ("Borderless", "Exclusive"); `std::string FullscreenTypeMessage(FullscreenType)`; `const char *ExclusiveLostMessage()`; `const char *ExclusiveUnavailableMessage()`; `FrameGenMode::Driver = 6`; `std::string DriverFieldText(bool fullscreen)`; `std::string DriverNoticeText()`; `const char *DriverNoticeTitle()`; `Settings::fullscreen_type`, `Settings::framegen_driver_notice_shown`.

- [ ] **Step 1: Failing tests.** `tests/test_fullscreen.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/fullscreen.h"
#include <string>

using yavcu::FullscreenType;

TEST(fullscreen_type_values_names_and_messages)
{
	CHECK(std::string(yavcu::FullscreenTypeIniValue(FullscreenType::Borderless)) == "borderless");
	CHECK(std::string(yavcu::FullscreenTypeIniValue(FullscreenType::Exclusive)) == "exclusive");
	CHECK(std::string(yavcu::FullscreenTypeName(FullscreenType::Borderless)) == "Borderless");
	CHECK(std::string(yavcu::FullscreenTypeName(FullscreenType::Exclusive)) == "Exclusive");
	CHECK(yavcu::FullscreenTypeMessage(FullscreenType::Exclusive) == "Fullscreen type: Exclusive");
	CHECK(std::string(yavcu::ExclusiveLostMessage()) == "Exclusive fullscreen was lost; the picture continues borderless.");
	CHECK(std::string(yavcu::ExclusiveUnavailableMessage()) == "Exclusive fullscreen is not available; borderless is used.");
}

TEST(fullscreen_type_parse_takes_only_the_two_values)
{
	FullscreenType t = FullscreenType::Borderless;
	CHECK(yavcu::ParseFullscreenType("exclusive", &t) && t == FullscreenType::Exclusive);
	CHECK(yavcu::ParseFullscreenType("borderless", &t) && t == FullscreenType::Borderless);
	for (const char *bad : {"Exclusive", "windowed", "", "fullscreen"}) {
		t = FullscreenType::Exclusive;
		CHECK(!yavcu::ParseFullscreenType(bad, &t) && t == FullscreenType::Exclusive);
	}
}
```

In `tests/test_framegen.cpp` add:

```cpp
TEST(framegen_driver_mode)
{
	yavcu::FrameGenMode m = yavcu::FrameGenMode::Off;
	CHECK(yavcu::ParseFrameGenMode("driver", &m) && m == yavcu::FrameGenMode::Driver);
	CHECK(yavcu::ParseFrameGenMode("DRIVER", &m) && m == yavcu::FrameGenMode::Driver);
	CHECK(std::string(yavcu::FrameGenModeName(yavcu::FrameGenMode::Driver)) == "driver");
	CHECK(yavcu::FrameGenMultiplier(yavcu::FrameGenMode::Driver) == 0);
	CHECK(!yavcu::UsesOwnGenerator(yavcu::FrameGenMode::Driver));
	CHECK(!yavcu::FrameGenActive(yavcu::FrameGenMode::Driver, 30.0, 60.0)); // no generator of the program's runs
	CHECK(yavcu::DecideGeneration(yavcu::FrameGenMode::Driver, 0, 30.0, 60.0, false) == yavcu::GenerationRequest{});
}
```

In `tests/test_status_text.cpp` add:

```cpp
TEST(status_text_driver)
{
	CHECK(yavcu::DriverFieldText(true) == "Driver: on");
	CHECK(yavcu::DriverFieldText(false) == "Driver: fullscreen needed");
	CHECK(yavcu::FrameGenModeMessage(yavcu::FrameGenMode::Driver, 0, 60.0) == "Frame generation driver");
	CHECK(std::string(yavcu::DriverNoticeTitle()) == "Driver frame generation");
	CHECK(yavcu::DriverNoticeText() ==
	      "Driver frame generation shows real frames in fullscreen with VSync off, so that AMD Fluid Motion Frames can add frames. "
	      "Turn Fluid Motion Frames on for yavcu.exe (or for all games) in AMD Software: Adrenalin Edition. The program cannot tell "
	      "whether the driver is adding frames.\n\nThis message is shown once.");
}
```

In `tests/test_settings.cpp`: in `settings_round_trip` add `a.fullscreen_type = yavcu::FullscreenType::Exclusive; a.framegen_mode = yavcu::FrameGenMode::Driver; a.framegen_driver_notice_shown = true;`; change `settings_bad_framegen_mode_warning_names_the_six_modes`' expected text to `"expected off, auto, always, adaptive, x3, x4 or driver"` (rename the test `..._names_the_seven_modes`); add a bad-value test for `[video] fullscreen_type` like plan 16's `settings_bad_renderer_reads_as_d3d11_with_a_warning` (values `"Exclusive"`, `"windowed"`, `""`; expect Borderless, one warning equal to `video.fullscreen_type=<value>: expected borderless or exclusive; the default is used`). If another test pins the exact `[video]` or `[framegen]` text (as `settings_video_round_trips` does), add the new keys to its expected text at the place step 3 writes them. Add `test_fullscreen.cpp` to `tests/CMakeLists.txt`.

Run the build; expected: it fails (no `core/fullscreen.h`, no `FrameGenMode::Driver`).

- [ ] **Step 2: `core/fullscreen`.** `src/core/fullscreen.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Fullscreen Type (plan 18): how fullscreen shows the picture, its yavcu.ini value, its name and its messages.
#pragma once
#include <string>

namespace yavcu {

enum class FullscreenType { Borderless, Exclusive };

const char *FullscreenTypeIniValue(FullscreenType type); // "borderless", "exclusive": [video] fullscreen_type
bool ParseFullscreenType(const std::string &text, FullscreenType *type); // exact; false, unchanged, otherwise
const char *FullscreenTypeName(FullscreenType type);    // "Borderless", "Exclusive"
std::string FullscreenTypeMessage(FullscreenType type); // "Fullscreen type: Borderless"
const char *ExclusiveLostMessage();
const char *ExclusiveUnavailableMessage();

} // namespace yavcu
```

`src/core/fullscreen.cpp` implements them with the texts of the Global Constraints (pattern: `src/core/renderer.cpp`). Add both files to `yavcu_core` after `core/renderer.h core/renderer.cpp`.

- [ ] **Step 3: Driver mode and settings.**
  - `framegen.h`: `enum class FrameGenMode { Off = 0, Auto = 1, Always = 2, Adaptive = 3, X3 = 4, X4 = 5, Driver = 6 };` and the comment of `FrameGenModeName` lists `"driver"`. `framegen.cpp`: `case FrameGenMode::Driver: return "driver";`; add `FrameGenMode::Driver` to `ParseFrameGenMode`'s candidate list; `FrameGenActive`: `case FrameGenMode::Driver: return false;` (comment: "no generator of the program's runs; the stage's driver presents do it (plan 18)"). Fix every `switch` on `FrameGenMode` the compiler flags.
  - `status_text.h/.cpp`: `FrameGenModeMessage`: `case FrameGenMode::Driver: return "Frame generation driver";`; add `DriverFieldText(bool fullscreen)`, `DriverNoticeText()`, `DriverNoticeTitle()` with the exact texts.
  - `settings.h`: `#include "core/fullscreen.h"`; after `Renderer renderer = ...;` add `FullscreenType fullscreen_type = FullscreenType::Borderless; // Video > Fullscreen Type (plan 18)`; after `framegen_adaptive_notice_shown` add `bool framegen_driver_notice_shown = false; // the one-time notice of Driver (plan 18)`.
  - `settings.cpp`: write `put("driver_notice_shown", yes(s.framegen_driver_notice_shown));` after `adaptive_notice_shown` in `[framegen]`, and `put("fullscreen_type", QString::fromLatin1(FullscreenTypeIniValue(s.fullscreen_type)));` after `renderer` in `[video]`; read them back (the flag like `adaptive_notice_shown`; the type like `renderer`, with the warning text); change both mode warnings' lists to `off, auto, always, adaptive, x3, x4 or driver`; the header comment: `[framegen] mode` lists `driver (real frames in fullscreen with VSync off, for AMD Fluid Motion Frames)` and `driver_notice_shown`; `[video]` lists `fullscreen_type: borderless or exclusive (Video > Fullscreen Type).`
- [ ] **Step 4: Unit tests pass** (all of `unit`; no warning).
- [ ] **Step 5: Commit**: "Plan 18 task 2: Driver mode, the fullscreen type, their texts and settings".

---

### Task 3: Driver presents in the output stage

**Files:** Modify `src/output/output_stage.{h,cpp}`, `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/app/selftest.cpp`, `src/CMakeLists.txt`. Create `src/app/selftest_driver.{h,cpp}`.

**Produces:** `void OutputStage::setDriverPresent(bool on)` (any thread); `bool OutputStage::driverPresentForCheck() const`; `bool OutputStage::lastPresentVsyncForCheck() const`; `virtual bool IPresenter::tearingAllowed() const` (default false); `OutputStage::tearingAllowedForCheck()`; `void CheckDriverPresents(OutputStage &stage)`.

- [ ] **Step 1: The failing self-test section.** `src/app/selftest_driver.h` declares `void CheckDriverPresents(OutputStage &stage);` (namespace `yavcu`, comment: "Driver presents (plan 18) on the 30 fps pattern: with them on, every frame is presented with VSync off (and the tearing flag when the device allows tearing), about 30 a second; off again, with the VSync setting."). `src/app/selftest_driver.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_driver.h"
#include <string>
#include "app/selftest_common.h"
#include "output/output_stage.h"

namespace yavcu {

using selftest::Check;
using selftest::Line;
using selftest::PumpFor;

void CheckDriverPresents(OutputStage &stage)
{
	Line("driver presents (plan 18)");
	stage.setVsync(true);
	stage.setDriverPresent(true);
	PumpFor(300);
	const uint64_t before = stage.stats().presented;
	PumpFor(2000);
	const uint64_t on_presents = stage.stats().presented - before;
	const bool on_vsync = stage.lastPresentVsyncForCheck();
	Line("driver presents on: " + std::to_string(on_presents) + " presented in 2 s, last present VSync " +
	     (on_vsync ? "on" : "off") + ", tearing allowed by the device " + (stage.tearingAllowedForCheck() ? "yes" : "no"));
	Check(stage.driverPresentForCheck(), "the stage reports driver presents on");
	Check(!on_vsync, "with driver presents on, frames are presented with VSync off (the tearing flag when the device allows it)");
	Check(on_presents >= 50 && on_presents <= 70, "with driver presents on, about 60 frames are presented in 2 s (the 30 fps pattern)");
	stage.setDriverPresent(false);
	PumpFor(500);
	Check(!stage.driverPresentForCheck() && stage.lastPresentVsyncForCheck(),
	      "driver presents off: the next presents use the VSync setting again (on)");
}

} // namespace yavcu
```

In `src/app/selftest.cpp`, include it and call `CheckDriverPresents(stage);` right after `CheckFrameRateLimit(stage, engine.tap());`. Add the files to `src/CMakeLists.txt` after `app/selftest_renderer.h app/selftest_renderer.cpp`. The build fails (no `setDriverPresent`).

- [ ] **Step 2: The stage.**
  - `output_stage.h` public, after `setVsync`: 

```cpp
	// Driver frame generation (plan 18), any thread: while on, every present uses VSync off, whatever the VSync choice; the
	// presenter adds DXGI_PRESENT_ALLOW_TEARING when the device allows tearing. The window turns it on while Driver is chosen and
	// the window is fullscreen. The frame-latency wait stays (at most one frame queued).
	void setDriverPresent(bool on);
	// Checks: driver presents on; the VSync of the last present; whether the presenter's device allows tearing.
	bool driverPresentForCheck() const { return driver_present_.load(); }
	bool lastPresentVsyncForCheck() const { return last_present_vsync_.load(); }
	bool tearingAllowedForCheck() const { return presenter_->tearingAllowed(); }
```

  private: `std::atomic<bool> driver_present_{false}; std::atomic<bool> last_present_vsync_{true};`.
  - `output_stage.cpp`: `void OutputStage::setDriverPresent(bool on) { driver_present_ = on; requestRedraw(); }` (use the existing redraw call of `setVsync` if it has one; follow `setVsync`). In the present loop replace `const bool vsync = vsync_ || shown > 1;` with `const bool vsync = (vsync_ && !driver_present_) || shown > 1;` and after `params.vsync = vsync;` add `last_present_vsync_ = vsync;`. At the Adaptive present (`params.vsync = true; // frame generation always presents with VSync`) add `last_present_vsync_ = true;`.
  - `presenter.h`: `virtual bool tearingAllowed() const { return false; } // DXGI_PRESENT_ALLOW_TEARING may be used (plan 18); any thread after a build`. `d3d11_presenter.h`: `bool tearingAllowed() const override { return tearing_allowed_.load(); }` with `std::atomic<bool> tearing_allowed_{false};` set in `adoptDevice` (`tearing_allowed_ = out_->tearing();`) and cleared in `releaseAll`. `FlakyPresenter` in `selftest.cpp` passes it through.
- [ ] **Step 3: Build and run** `selftest` and `selftest-d3d12` (both must pass, with the section). Then the full `.\build.bat`.
- [ ] **Step 4: Commit**: "Plan 18 task 3: driver presents in the output stage".

---

### Task 4: Driver in the windows

**Files:** Modify `src/ui/video_menu.{h,cpp}`, `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/ui/main_window_video.cpp`, `src/ui/main_window_notices.cpp`, `src/ui/preview_window.{h,cpp}`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt`, and the existing ui check(s) that list Frame Generation's entries (search `src/app/ui_check_*.cpp` for `frameGen5` and for the list of entry texts). Create `src/app/ui_check_driver.cpp`.

**Consumes:** Task 2's names and texts; Task 3's `setDriverPresent`, `driverPresentForCheck`.
**Produces:** `void uicheck::CheckDriverMode(MainWindow &window);`; `MainWindow::updateDriverPresent()` (private); `PreviewWindow::updateDriverPresent()` (private).

- [ ] **Step 1: The failing ui section** `src/app/ui_check_driver.cpp`, `void CheckDriverMode(MainWindow &window)`, run after `CheckMultipliers(window)` in `ui_check.cpp`, declared in `ui_check_sections.h` with a comment of what it checks. It checks, each as one `Check` with a `Line` of the figures (style of `ui_check_renderer.cpp`):
  1. `frameGen6` exists in the `frameGen` submenu right after `frameGen3` (Adaptive), text `D&river (Fluid Motion Frames)`, checkable, in the same exclusive group, the exact status tip; the submenu's access keys stay unique (`UniqueKeys` over its entry texts).
  2. Triggering it: message `Frame generation driver`, `settings().framegen_mode == FrameGenMode::Driver`, the notice recorded once (`NoticesWith(window, 0, "Driver frame generation shows real frames")` == 1, flag set), and no new VSync notice and no Adaptive notice recorded by this choice (count them before and after).
  3. In the window: the frame generation field (`statusTexts()[2]`) reads `Driver: fullscreen needed` and `window.stageForCheck()`'s `driverPresentForCheck()` is false (add `OutputStage *MainWindow::stageForCheck()` if there is no such accessor; check `main_window.h` first).
  4. Fullscreen on (trigger `fullscreen` action, `RunFor(800)`): `driverPresentForCheck()` true, frames flow (at least 20 presented in 1 s); the field text is checked after leaving (the status bar is hidden in fullscreen): check `window.frameGenerationTextForCheck()` (add a public accessor returning `frameGenerationText()`) reads `Driver: on` while fullscreen.
  5. Fullscreen off: `driverPresentForCheck()` false, field `Driver: fullscreen needed`.
  6. The limit exclusion: `applyFrameRateLimitForCheck(10)` turns Driver off (mode Off, the existing message), then triggering Driver turns the limit off (the existing message); the notices of the exclusion are the existing ones.
  7. Choosing Driver again records no second notice; leaves frame generation Off and no limit.
  Update the existing checks that list Frame Generation's entries or count its object names to include `D&river (Fluid Motion Frames)` after Adaptive (append; do not loosen). The build fails (no `frameGen6`).
- [ ] **Step 2: The menu.** `video_menu.cpp`, `AddFrameGenMenu`: after the Adaptive action, add:

```cpp
	QAction *driver = framegen_menu->addAction(tr("D&river (Fluid Motion Frames)"));
	driver->setObjectName(QStringLiteral("frameGen6"));
	driver->setCheckable(true);
	framegen_group->addAction(driver);
	driver->setChecked(s.framegen_mode == FrameGenMode::Driver);
	driver->setStatusTip(tr("Show real frames in fullscreen with VSync off, for AMD Fluid Motion Frames turned on in AMD Software."));
	QObject::connect(driver, &QAction::triggered, video, [a] { a.frame_gen(FrameGenMode::Driver); });
```

  (follow the Adaptive entry's code for the exact group and connect pattern). `TickFrameGen`'s name table gains `"frameGen6"` (7 names; its comment lists Driver 6). This menu builder is shared, so the preview gets the entry too.
- [ ] **Step 3: The main window.**
  - `showFrameGenModeNotices`: `if (mode != FrameGenMode::Off && mode != FrameGenMode::Driver) showFrameGenVsyncNoticeOnce();` and add `if (mode == FrameGenMode::Driver) showDriverNoticeOnce();`. `showDriverNoticeOnce()` in `main_window_notices.cpp` follows `showAdaptiveNoticeOnce()` exactly (flag `settings_.framegen_driver_notice_shown`, pending flag `driver_notice_pending_`, recorded in a check's window, queued otherwise; `queueOlderNotices` and `showOlderNotice` gain its branch, title `DriverNoticeTitle()`, `QMessageBox::information`).
  - `frameGenerationText()`: before the `frame_gen_wanted_` block, `if (settings_.framegen_mode == FrameGenMode::Driver && settings_.frame_rate_limit == 0) return QString::fromStdString(DriverFieldText(isFullScreen()));`.
  - `updateDriverPresent()`: `stage_->setDriverPresent(settings_.framegen_mode == FrameGenMode::Driver && isFullScreen());` called at the end of `updateFrameGeneration()` (which every mode change and every poll already calls) and at the end of `toggleFullscreen()` (then `framegen_label_->setText(frameGenerationText())`).
  - Public check accessors: `QString frameGenerationTextForCheck() const { return frameGenerationText(); }` and, if missing, `yavcu::OutputStage *stageForCheck() const`.
- [ ] **Step 4: The preview.** The preview's frame generation update (its counterpart of `updateFrameGeneration`) calls its own `updateDriverPresent()` (`view_.framegen_mode == FrameGenMode::Driver && isFullScreen()`), also at the end of its `toggleFullscreen()`; its frame generation field (if it has one) uses `DriverFieldText`. Its menu choice shows the main window's Driver notice through the owner (as its other notices go through `owner_`).
- [ ] **Step 5: Build and run** `unit`, `ui` (the section passes), then the full `.\build.bat`.
- [ ] **Step 6: Commit**: "Plan 18 task 4: Video > Frame Generation > Driver in both windows".

---

### Task 5: Exclusive, the fullscreen path and Video > Fullscreen Type

**Files:** Modify `src/output/output_device.h`, `src/output/d3d11_output_device.{h,cpp}`, `src/output/d3d12_output_device.{h,cpp}`, `src/output/presenter.h`, `src/output/d3d11_presenter.{h,cpp}`, `src/output/output_stage.{h,cpp}`, `src/app/selftest.cpp` (FlakyPresenter), `src/ui/main_window*.{h,cpp}`, `src/ui/preview_window.{h,cpp}`, `src/app/ui_check_video.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/CMakeLists.txt`. Create `src/ui/fullscreen_output.{h,cpp}`, `src/app/ui_check_fullscreen.cpp`.

**Consumes:** `docs/notes/fullscreen-probe-results.md` (the two constants); Task 2's `FullscreenType` and messages.
**Produces:** `IOutputDevice::setExclusive(bool on, std::string *error)`, `IOutputDevice::exclusiveHeld() const`; `IPresenter::setExclusive(bool on, std::string *error)` (default: false, "not supported"), `IPresenter::takeExclusiveLost()` (default false); `OutputStage::setExclusive(bool)`, `OutputStage::setWindow(void *hwnd)`, `OutputStage::takeExclusiveLost()`, `OutputStage::takeExclusiveFailed(std::string *reason)`, `OutputStage::exclusiveForCheck()`; `class FullscreenOutput`; `kChildFullscreenFlipsDirectly`, `kChildCanBeExclusive`; `void uicheck::CheckFullscreenType(MainWindow &window);`.

- [ ] **Step 1: The failing ui section** `src/app/ui_check_fullscreen.cpp`, `CheckFullscreenType(MainWindow &)`, after `CheckRenderer` in `ui_check.cpp`:
  1. `fullscreenType` submenu right after `renderer` in Video; entries `&Borderless` / `&Exclusive`, object names, exclusive group, unique access keys, `fullscreenBorderless` ticked at the start (`settings().fullscreen_type == Borderless`), the exact status tip.
  2. Triggering Exclusive: message `Fullscreen type: Exclusive`, setting Exclusive, tick; then Borderless back: its message and setting. Exclusive is not entered (no fullscreen with Exclusive in the ui check).
  3. Borderless fullscreen (trigger `fullscreen`, `RunFor(1500)`): frames flow (at least 20 presented in 1 s, `window.stats()`); when the output window is used (`UsesFullscreenOutput(FullscreenType::Borderless)` true), `findChild`/`window.fullscreenOutputForCheck()` exists, is visible, has the accessible name `Picture`, covers the window's screen, and `stageForCheck()->windowForCheck()` equals its `winId()`; a shortcut works there: sending a key event for the volume-down shortcut (or the screenshot raw key into a temporary folder, as the screenshot section does) to it changes the volume (check `settings().volume_percent` and put it back); Escape sent to it leaves fullscreen. After leaving: the output is back on the picture (`windowForCheck()` equals the picture's `winId()`), frames flow (at least 20 in 1 s). When the output window is not used, check the stage's window stayed the picture's in fullscreen.
  4. `CheckVideoMenu`'s expected list gains `Fullscreen Type` after `Renderer` (text of the check updated).
  The build fails.
- [ ] **Step 2: The constants.** `src/ui/fullscreen_output.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/fullscreen.h"
#include "ui/video_widget.h"

class QScreen;

// Plan 18, from docs/notes/fullscreen-probe-results.md: whether Windows flips today's fullscreen (the swap chain on the picture's
// child window) straight to the screen, and whether exclusive fullscreen works on that child window.
constexpr bool kChildFullscreenFlipsDirectly = <true or false: summary line 1>;
constexpr bool kChildCanBeExclusive = <true or false: summary line 4 PASS and straight to the screen>;

// Whether fullscreen of this type moves the output onto a FullscreenOutput window (plan 18 decision 2).
constexpr bool UsesFullscreenOutput(yavcu::FullscreenType type)
{
	return type == yavcu::FullscreenType::Borderless ? !kChildFullscreenFlipsDirectly : !kChildCanBeExclusive;
}

// A top-level, frameless picture window covering a screen (plan 18 decision 7): the output presents into it in fullscreen so
// that Windows can flip it straight to the screen. It is a VideoWidget (size, redraw and double-click signals as the picture's).
class FullscreenOutput : public VideoWidget {
	Q_OBJECT
public:
	explicit FullscreenOutput(bool show_without_activating);
	void cover(QScreen *screen); // geometry of that screen, shown (activated unless made for a check's window)
};
```

  Replace the two `<...>` with the literal values the note gives; write the probe's line in a comment above each.
  `fullscreen_output.cpp`: the constructor sets `Qt::Window | Qt::FramelessWindowHint`, `setAttribute(Qt::WA_NativeWindow)`, `setAttribute(Qt::WA_ShowWithoutActivating, show_without_activating)`, object name `fullscreenOutput`, accessible name `Picture`, `setFocusPolicy(Qt::StrongFocus)`; `cover` does `setGeometry(screen->geometry()); show();` and, unless made for a check, `activateWindow(); setFocus();`. Add both files to the `yavcu` sources next to `ui/video_widget`.
- [ ] **Step 3: Exclusive in the devices.** `output_device.h`, in `IOutputDevice`:

```cpp
	// Exclusive fullscreen (plan 18): SetFullscreenState(on) and the buffers resized to the window's size. False, with *error,
	// when it cannot be entered; the swap chain stays windowed then. release() leaves exclusive first.
	virtual bool setExclusive(bool on, std::string *error) = 0;
	virtual bool exclusiveHeld() const = 0; // GetFullscreenState
```

  `D3D11OutputDevice`:

```cpp
bool D3D11OutputDevice::setExclusive(bool on, std::string *error)
{
	if (!swap_)
		return DeviceFail(error, "The output is not built", E_FAIL);
	context_->OMSetRenderTargets(0, nullptr, nullptr);
	target_.Reset();
	back_.Reset();
	HRESULT hr = swap_->SetFullscreenState(on ? TRUE : FALSE, nullptr);
	if (FAILED(hr)) {
		swap_->SetFullscreenState(FALSE, nullptr);
		createTarget();
		return DeviceFail(error, on ? "Exclusive fullscreen could not be entered" : "Exclusive fullscreen could not be left", hr);
	}
	hr = swap_->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, swap_flags_); // 0 x 0: the window's client size
	if (FAILED(hr))
		return DeviceFail(error, "The buffers could not be resized for fullscreen", hr);
	setupPacing();
	return createTarget() || DeviceFail(error, "Could not create the render target", E_FAIL);
}

bool D3D11OutputDevice::exclusiveHeld() const
{
	BOOL on = FALSE;
	return swap_ && SUCCEEDED(swap_->GetFullscreenState(&on, nullptr)) && on;
}
```

  and in `release()`, first: `if (swap_) swap_->SetFullscreenState(FALSE, nullptr);`. `D3D12OutputDevice`: the same, with the resize sequence of its `resize()` (end the frame, release the wrapped buffers, `Flush`, `waitForQueue`, `SetFullscreenState`, `ResizeBuffers(0, 0, 0, ...)`, `setupPacing`, `wrapBuffers`); `release()` leaves exclusive first, before releasing the buffers.
- [ ] **Step 4: The presenter and the stage.**
  - `IPresenter`: `virtual bool setExclusive(bool on, std::string *error)` (default: `*error = "This renderer does not support exclusive fullscreen."; return !on;`) and `virtual bool takeExclusiveLost() { return false; }`. `D3D11Presenter`: `setExclusive` forwards to `out_` and keeps `exclusive_ = on && ok`; after each successful `out_->present`, `if (exclusive_ && !out_->exclusiveHeld()) { exclusive_ = false; exclusive_lost_ = true; }`; `takeExclusiveLost` returns and clears `exclusive_lost_`; `releaseAll` clears `exclusive_`. `FlakyPresenter` passes both through.
  - `OutputStage`: `setExclusive(bool on)` stores an atomic wanted flag and wakes the thread; the output thread applies it (`presenter_->setExclusive`) after `start()`'s init, after every rebuild, and when the flag changed; a failure stores the reason for `takeExclusiveFailed(std::string *)` (taken by the window) and logs it once; after presents it moves `presenter_->takeExclusiveLost()` into an atomic for `takeExclusiveLost()`, and treats the wanted flag as off until `setExclusive(true)` is called again. `setWindow(void *hwnd)`: `hwnd_` becomes `std::atomic<void *>` (read with `.load()` where it is read today), and `setWindow` stores the new handle and calls `rebuild()`; `windowForCheck()` returns it; `exclusiveForCheck()` returns whether exclusive is applied now.
- [ ] **Step 5: The windows.**
  - Menu: after the Renderer submenu in `main_window_menus.cpp`, a `Fullscreen &Type` submenu with the two entries (pattern: the Renderer submenu), each calling `applyFullscreenType(type)`: set `settings_.fullscreen_type`, `scheduleSave()`, `feedback(FullscreenTypeMessage(type))`. Nothing else happens until the next fullscreen entry.
  - `toggleFullscreen()` (main window), entering, after today's steps: if `UsesFullscreenOutput(settings_.fullscreen_type)`: create (once) `fullscreen_output_ = std::make_unique<FullscreenOutput>(checks_only_)`, `addActions` every `QAction` the window holds (`findChildren<QAction *>()`), install the window as its event filter (Escape there calls `toggleFullscreen()`), connect its `pixelSizeChanged`, `repaintNeeded` and `doubleClicked` as the picture's are connected, `cover(screen())`, and `stage_->setWindow(winId of it)`. Then, if the type is Exclusive, `stage_->setExclusive(true)`. Leaving, before today's steps: `stage_->setExclusive(false)`; if the output window is in use, `stage_->setWindow(picture's winId)` and hide it. `poll()`: take `takeExclusiveLost()` → `feedback(ExclusiveLostMessage())` (once per fullscreen: a member flag reset on entering) and `takeExclusiveFailed()` → `feedback(ExclusiveUnavailableMessage())`. Public check accessor `FullscreenOutput *fullscreenOutputForCheck() const`.
  - The preview: the same in its `toggleFullscreen()`, with the owner's `settings_.fullscreen_type`; no Fullscreen Type entry of its own.
- [ ] **Step 6: Build and run** `unit`, `selftest`, `selftest-d3d12`, `ui`; then the full `.\build.bat`. The implementer does not enter Exclusive fullscreen (it would take the screen); exclusive is exercised by the live check and the owner.
- [ ] **Step 7: Commit**: "Plan 18 task 5: exclusive fullscreen, the fullscreen output window and Video > Fullscreen Type".

---

### Task 6: The live check's fullscreen, the first-run lines, HANDOFF

**Files:** Modify `src/app/ui_check.{h,cpp}`, `src/app/main.cpp`, `scripts/run-check.ps1`, `src/app/first_run_check.cpp`, `HANDOFF.md`.

- [ ] **Step 1: `--fullscreen borderless|exclusive`** with `--live-check`, after `--renderer` and before `--limit` (order on the command line: positional, `--renderer`, `--fullscreen`, `--limit`, `--preview`, `--sync-test`; taken off in `main.cpp` after `--limit` and before `--renderer`, error text `The fullscreen type %s is not borderless or exclusive.`, usage line updated). `UiCheckOptions`: `bool fullscreen = false; yavcu::FullscreenType fullscreen_type = yavcu::FullscreenType::Borderless;`. In the live run: `settings.fullscreen_type = options.fullscreen_type;` and, after the window is shown and before the warm-up, trigger the `fullscreen` action; leave fullscreen after the measuring period, before the checks that read the status bar. Print `fullscreen: <Borderless|Exclusive>, exclusive held during the period: <yes|no|not asked>` (`stageForCheck()->exclusiveForCheck()` sampled at the end of the period). Judged: nothing new (printed).
- [ ] **Step 2: `run-check.ps1`**: `-Fullscreen borderless|exclusive` for the live mode only (refused otherwise, exit 4, message `-Fullscreen applies to the live mode only and takes borderless or exclusive. The check was not started.`), passed after `--renderer`, before `--limit`; header comments updated.
- [ ] **Step 3: First-run check:** run 1's `before_close` also triggers `fullscreenExclusive` and `frameGen6` (after its renderer line); run 2 checks the saved `fullscreen_type == Exclusive` and `framegen_mode == Driver` and that both entries are ticked (one Check, with a Line), without entering fullscreen. (Compiled, not run by the implementer.)
- [ ] **Step 4: HANDOFF** (Edit tool; after editing, check the added lines contain no control characters): a "Plan 18 (fullscreen and driver frame generation)" paragraph before plan 16's (branch, spec, plan, what the owner gets, how it works, the probe's four summary lines and which path each type takes, the checks, the final build figures from the real run); check modes (`--fullscreen`); owner step 58 (spec text, with Alt+Enter for fullscreen); "## Live runs of plan 18 (for the controller)": with the console on and a game in motion, `-Display 1`, `-Renderer d3d11` and `d3d12`: `-FrameGen off` windowed and `-Fullscreen borderless`, the same with `-Fullscreen exclusive`, and `-FrameGen adaptive -Fullscreen borderless`; compare "To screen" and the pickup-to-screen delay windowed against fullscreen (printed; the expected saving is about one refresh); `-FrameGen driver -Fullscreen borderless` with AFMF on (judged as Off); and the first-run check; Known limits: what the probe found, and that the program cannot see AFMF's frames; "Next plans": plan 18 built, plan 19 (Direct3D 10) next.
- [ ] **Step 5: Full `.\build.bat`**, figures into HANDOFF and the report.
- [ ] **Step 6: Commit**: "Plan 18 task 6: the live check's fullscreen, the first-run lines, and HANDOFF".
