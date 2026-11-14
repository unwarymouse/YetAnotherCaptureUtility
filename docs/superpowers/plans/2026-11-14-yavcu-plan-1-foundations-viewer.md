# YAVCU Plan 1: Foundations and Viewer

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Prove AMD frame rate conversion on this GPU, build the OBS engine, and deliver a working capture card viewer (`yavcu.exe`) with picture, sound, a Direct3D 11 output stage, status bar, Capture Device dialog and saved settings.

**Architecture:** libobs (built from `obs-studio/`) captures and renders on its own Direct3D 11 device. A private pass-through filter marks each new frame; a "main rendered" callback copies the finished frame into a ring of shared textures. An output thread with its own Direct3D 11 device opens the ring, copies each frame and presents it to a native child window of a Qt 6 main window.

**Tech Stack:** C++20, CMake 4 with the Visual Studio 18 2026 generator, libobs 33.0.1 (commit fe1ed79), Qt 6 Widgets from OBS's dependency pack, Direct3D 11, DXGI, AMD AMF 1.5.3 headers.

**Spec:** `docs/superpowers/specs/2026-11-14-yavcu-design.md`. This plan covers spec section 12 steps 1 and 2. Steps 3 to 6 (filters windows, built-in frame generation, Direct3D 12 and 10 presenters, driver-assisted mode, NVIDIA) get their own plans after this one, because they depend on what Tasks 1 and 2 show.

## Global Constraints

- Project root: `<repo>`. All paths below are relative to it.
- Windows 10 22H2 x64 only. Compiler: Visual Studio 2026 (MSVC). Generator: `Visual Studio 18 2026`, platform `x64`. One build configuration: `RelWithDebInfo`.
- Use the `cmake.exe` inside Visual Studio; `scripts/env.ps1` finds it. There is no `cmake` on PATH.
- Scripts are Windows PowerShell 5.1 compatible: no `&&`, no ternary operator.
- Language C++20, warning level `/W4`, `/utf-8`, `/permissive-`.
- `obs-studio/` is the owner's clone and stays untouched at commit `fe1ed7955f300efd17fc59f65938388e43d8bb06`. After every task `git -C obs-studio status --short` must print nothing. Build output may only appear in `obs-studio/.deps`, `obs-studio/build_x64` and `obs-studio/build_x86`, which OBS's own `.gitignore` covers.
- Qt is the one in `obs-studio/.deps/obs-deps-qt6-*-x64`. Do not use `C:\Qt`.
- Licence GPL-2.0-or-later. Every source file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Program name `yavcu.exe`. Window title `Yet Another Video Capture Utility`. Settings folder `%APPDATA%\YetAnotherVideoCaptureUtility`, files `settings.json` and `yavcu.log`.
- OBS headers are included only by files under `src/engine/` and `tools/obs_smoke/`. `src/engine/engine.h` and `src/engine/frame_tap.h` themselves include no OBS header.
- libobs resolves `../../core` and `../../data/libobs` from the process working directory, so every program that starts libobs first sets its working directory to `dist\bin\64bit`.
- Never start, stop or kill OBS Studio (`obs64.exe`); it is the owner's program. If the capture card is busy, report it.
- If a libobs or AMF call named in this plan does not exist with the stated signature, use the declaration found in `obs-studio/libobs` or `third_party/amf` and say so in the task report. Do not guess.
- All user-visible text is plain English. Every control has an accessible name (a label buddy or `setAccessibleName`). Every function is reachable from the keyboard.
- Commit at the end of every task, on branch `master`, with the attribution line your session specifies.

## Facts established before this plan (2026-11-14)

- OBS 33 plugin layout: `core/<name>/<name>.dll` with data in `core/<name>/data`, loaded by `obs_load_core_modules()`. `obs_load_all_modules()` is an empty stub in 33.
- OBS's Windows build needs a Visual Studio generator, downloads its dependency packs at configure time into `obs-studio/.deps` (SHA-256 checked), and also configures a Win32 helper tree in `obs-studio/build_x86`.
- OBS exports a development package only through `cmake --install ... --component Development`.
- In libobs, an async source's filter chain (`filter_video`) runs on the graphics thread during the tick, exactly once for each newly selected frame, just before that frame is rendered (`async_tick` in `libobs/obs-source.c:1377`). Callbacks added with `obs_add_main_rendered_callback` run later in the same loop iteration, inside the graphics context.
- `obs_get_main_texture()` returns a `GS_BGRA` texture of the base canvas size; in Direct3D 11 it is `B8G8R8A8_TYPELESS` holding sRGB-encoded bytes. `gs_texture_get_obj` returns its `ID3D11Texture2D*`; `gs_get_device_obj` returns libobs's `ID3D11Device*`, which has no multithread protection and may only be used inside the graphics context.
- Audio monitoring: `obs_source_set_monitoring_enabled(source, true)` plays the source on the monitoring device and also feeds the output mix; `obs_source_set_audio_mixers(source, 0)` removes it from the mix. The monitor applies the source volume but ignores the source's mute flag.
- `dshow_input` settings: `frame_interval` is in 100 ns units; `buffering` 2 means off; `obs_get_source_properties("dshow_input")` works without a source instance.
- AMF FRC: documentation does not say in which order `FRC_x2_PRESENT` returns frames or how to tell an interpolated frame from a real one. Task 1 finds out.

## Facts established while executing Tasks 1 and 2 (they override the task text where they differ)

- **Toolchain.** OBS needs the ATL component. Of the two Visual Studio 2026 installations on this machine only Community has it. `scripts/env.ps1` selects that installation and defines `$VsInstance` beside `$CMake` and `$CTest`; every build uses it. A build folder configured with the other installation must be deleted and configured again.
- **Core plugins need an allow-list.** `obs_load_core_modules()` tries all 28 bundled plugins. `frontend-tools` crashes the process without the OBS main window, and six more (`aja-output-ui`, `asio-output-ui`, `decklink-output-ui`, `decklink-captions`, `obs-vst3`, `win-asio`) link the OBS frontend API. `obs_add_disabled_module` does not apply to core plugins, and removing a plugin's folder stops the loader at that plugin. The only supported way is `obs_add_safe_module(name)` for each wanted plugin, after `obs_startup` and before `obs_load_core_modules()`: core plugins not on a non-empty safe list are skipped unopened.
- **Never load `win-capture`.** At load it rewrites the machine-wide folder `C:\ProgramData\obs-studio-hook`, which the owner's installed OBS Studio shares, and when elevated it can also change that folder's permissions and the Vulkan layer registry entries.
- **Plugins write to the module config path.** With a null second argument to `obs_startup`, that path resolves against the working directory, so plugins create folders inside `dist\bin\64bit`. Always pass a config folder outside `dist`.
- **`rtmp-services` contacts obsproject.com at load** (its service list updater). The viewer does not need it; it is not loaded.
- **Plan 1 loads exactly these core plugins:** `win-dshow`, `win-wasapi`, `obs-filters`, `obs-vst`, `nv-filters`. The filters plan decides how the rest (including `obs-vst3` and third-party plugins) are loaded.

## File Structure

```
scripts/env.ps1                 locate cmake, common variables
scripts/fetch-amf.ps1           fetch AMF headers at tag v1.5.3
scripts/build-obs.ps1           configure, build and dev-install OBS
scripts/make-dist.ps1           copy the OBS runtime tree into dist/
scripts/build.ps1               configure, build and test the app
build.bat, run.bat              owner-facing entry points
tools/frc_probe/                Task 1: AMF FRC probe (standalone CMake project)
tools/obs_smoke/                Task 2: libobs consumer check (standalone CMake project)
CMakeLists.txt                  the app's top-level build
src/CMakeLists.txt
src/core/                       pure logic; QtCore allowed; no OBS, no Direct3D, no widgets
  spsc_queue.h                  single-producer single-consumer queue
  frame_message.h               FrameMessage, RingInfo, IFrameSource
  geometry.h/.cpp               FitRect, ZoomedSize
  frame_stats.h/.cpp            output rate, jitter, delay, dropped
  capture_text.h/.cpp           status bar text for the capture format
  capture_defaults.h/.cpp       first-start resolution and rate choice
  settings.h/.cpp               Settings struct, load, save
src/engine/                     everything that touches libobs
  obs_log.h/.cpp                log file and libobs log handler
  engine.h/.cpp                 Engine: libobs lifecycle, capture source, audio
  test_pattern.h/.cpp           synthetic async source for tests
  frame_tap.h/.cpp              FrameTap: new-frame detection, shared texture ring
src/output/
  presenter.h                   IPresenter interface
  d3d11_presenter.h/.cpp        Direct3D 11 presenter
  monitor.h/.cpp                refresh rate of the monitor a window is on
  output_stage.h/.cpp           output thread
src/app/
  main.cpp                      entry point
  selftest.h/.cpp               `yavcu --selftest`
src/ui/
  video_widget.h/.cpp           native child window for the picture
  main_window.h/.cpp            menus, status bar, wiring
  device_dialog.h/.cpp          Capture Device dialog
tests/check.h, tests/main.cpp   test harness (no external dependency)
tests/test_*.cpp                unit tests
tests/engine_check.cpp          engine and frame tap check (needs dist/, no capture card)
docs/notes/frc-probe-results.md Task 1 findings
docs/notes/obs-build.md         Task 2 findings
HANDOFF.md
```

---

### Task 1: AMD FRC probe

Proves that AMF's frame rate conversion component runs on this machine with the Direct3D 11 and Direct3D 12 engines, and records how it returns frames. Nothing else in the project depends on its code; later plans depend on its findings.

**Files:**
- Create: `scripts/env.ps1`
- Create: `scripts/fetch-amf.ps1`
- Create: `tools/frc_probe/CMakeLists.txt`
- Create: `tools/frc_probe/main.cpp`
- Create: `docs/notes/frc-probe-results.md`

**Interfaces:**
- Consumes: nothing.
- Produces: `scripts/env.ps1`, which defines `$Root`, `$CMake`, `$CTest`, `$Generator`, `$Config` for every later script. `docs/notes/frc-probe-results.md` for later plans.

- [ ] **Step 1: Write `scripts/env.ps1`**

```powershell
# Dot-source this file:  . "$PSScriptRoot\env.ps1"
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Generator = 'Visual Studio 18 2026'
$Config = 'RelWithDebInfo'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found. Visual Studio 2026 is required.' }
$CMake = $null
foreach ($vs in (& $vswhere -all -products * -property installationPath)) {
    $candidate = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (Test-Path $candidate) { $CMake = $candidate; break }
}
if (-not $CMake) { throw 'cmake.exe was not found in any Visual Studio installation.' }
$CTest = Join-Path (Split-Path $CMake) 'ctest.exe'
```

- [ ] **Step 2: Write `scripts/fetch-amf.ps1`**

The headers may already be present from the planning session; the script is idempotent.

```powershell
. "$PSScriptRoot\env.ps1"
$dst = Join-Path $Root 'third_party\amf'
if (Test-Path (Join-Path $dst 'amf\public\include\components\FRC.h')) {
    Write-Host 'AMF headers already present.'
    return
}
New-Item -ItemType Directory -Force (Join-Path $Root 'third_party') | Out-Null
git clone --quiet --depth 1 --branch v1.5.3 --filter=blob:none --sparse https://github.com/GPUOpen-LibrariesAndSDKs/AMF.git $dst
if ($LASTEXITCODE) { throw 'Cloning AMF failed.' }
git -C $dst sparse-checkout set amf/public/include amf/public/common amf/public/samples/CPPSamples/SimpleFRC amf/doc
if ($LASTEXITCODE) { throw 'AMF sparse checkout failed.' }
Write-Host 'AMF headers fetched.'
```

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-amf.ps1`
Expected: `AMF headers already present.` or `AMF headers fetched.`, and `third_party\amf\amf\public\include\components\FRC.h` exists.

- [ ] **Step 3: Write `tools/frc_probe/CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.28)
project(frc_probe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(AMF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/amf/amf" CACHE PATH "The 'amf' folder of the AMF SDK")
if(NOT EXISTS "${AMF_ROOT}/public/include/components/FRC.h")
  message(FATAL_ERROR "AMF headers not found under ${AMF_ROOT}. Run scripts/fetch-amf.ps1 first.")
endif()

add_executable(frc_probe main.cpp)
target_include_directories(frc_probe PRIVATE "${AMF_ROOT}")
target_compile_options(frc_probe PRIVATE /W4 /utf-8 /permissive-)
target_compile_definitions(frc_probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(frc_probe PRIVATE d3d11 dxgi)
```

- [ ] **Step 4: Write `tools/frc_probe/main.cpp`**

The probe feeds 12 frames of a white bar that moves 48 pixels per frame. Reading back where the bar is in each output tells a real frame (bar at the input position) from an interpolated one (bar between two input positions). It runs each engine twice, because the AMF document's wording for `FRC_x2_PRESENT` can be read two ways: query only, or submit the same input again after `AMF_REPEAT`.

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// frc_probe: proves that AMD AMF frame rate conversion (AMFFRC) runs on this
// GPU and records how it hands frames back.
#include <windows.h>
#include <d3d10.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

#include "public/include/core/Factory.h"
#include "public/include/core/Context.h"
#include "public/include/core/Surface.h"
#include "public/include/core/Trace.h"
#include "public/include/core/Version.h"
#include "public/include/components/Component.h"
#include "public/include/components/FRC.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kWidth = 1920;
constexpr int kHeight = 1080;
constexpr int kBarWidth = 64;
constexpr int kStep = 48;
constexpr int kFrames = 12;
constexpr amf_pts kFrameDuration = 333333; // 30 fps in 100 ns units

amf::AMFFactory *g_factory = nullptr;
amf::AMFTrace *g_trace = nullptr;

const wchar_t *ResultText(AMF_RESULT r)
{
	return g_trace ? g_trace->GetResultText(r) : L"?";
}

double NowMs()
{
	static LARGE_INTEGER freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f;
	}();
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

int BarLeft(int frame)
{
	return 200 + frame * kStep;
}

// BGRA: dark grey background, white vertical bar.
void FillPattern(uint8_t *dst, int pitch, int frame)
{
	const int left = BarLeft(frame);
	for (int y = 0; y < kHeight; ++y) {
		uint8_t *row = dst + (size_t)y * (size_t)pitch;
		for (int x = 0; x < kWidth; ++x) {
			const uint8_t v = (x >= left && x < left + kBarWidth) ? 255 : 32;
			row[x * 4 + 0] = v;
			row[x * 4 + 1] = v;
			row[x * 4 + 2] = v;
			row[x * 4 + 3] = 255;
		}
	}
}

// Centre x of the bright bar on the middle row, or -1 when there is none.
double BarCentre(const uint8_t *src, int pitch)
{
	const uint8_t *row = src + (size_t)(kHeight / 2) * (size_t)pitch;
	long long sum = 0;
	long long count = 0;
	for (int x = 0; x < kWidth; ++x) {
		if (row[x * 4 + 1] > 144) {
			sum += x;
			++count;
		}
	}
	return count ? (double)sum / (double)count : -1.0;
}

struct Io {
	std::function<amf::AMFSurfacePtr(int frame)> make_input;
	std::function<double(amf::AMFSurface *surface)> read_centre;
};

struct Summary {
	bool started = false;
	int outputs = 0;
	int originals = 0;
	int interpolated = 0;
	int other = 0;
	double submit_ms = 0.0;   // SubmitInput + QueryOutput calls, per input
	double readback_ms = 0.0; // the same plus reading every output back, per input
	bool pass() const { return started && interpolated >= kFrames - 3; }
};

Summary RunFrc(const char *label, amf::AMFContext *context, AMF_FRC_ENGINE engine, bool resubmit, const Io &io)
{
	Summary s;
	printf("\n-- %s, %s --\n", label, resubmit ? "resubmit on AMF_REPEAT" : "query only");

	amf::AMFComponentPtr frc;
	AMF_RESULT res = g_factory->CreateComponent(context, AMFFRC, &frc);
	printf("  CreateComponent(AMFFRC): %ls\n", ResultText(res));
	if (res != AMF_OK || frc == NULL)
		return s;

	frc->SetProperty(AMF_FRC_ENGINE_TYPE, (amf_int64)engine);
	frc->SetProperty(AMF_FRC_MODE, (amf_int64)FRC_x2_PRESENT);
	frc->SetProperty(AMF_FRC_ENABLE_FALLBACK, false);
	frc->SetProperty(AMF_FRC_INDICATOR, false);
	frc->SetProperty(AMF_FRC_PROFILE, (amf_int64)FRC_PROFILE_HIGH);
	frc->SetProperty(AMF_FRC_MV_SEARCH_MODE, (amf_int64)FRC_MV_SEARCH_NATIVE);
	frc->SetProperty(AMF_FRC_USE_FUTURE_FRAME, false);

	res = frc->Init(amf::AMF_SURFACE_BGRA, kWidth, kHeight);
	printf("  Init(BGRA %dx%d): %ls\n", kWidth, kHeight, ResultText(res));
	if (res != AMF_OK) {
		frc->Terminate();
		return s;
	}
	s.started = true;

	struct Row {
		int pass;
		int call;
		AMF_RESULT submit;
		AMF_RESULT query;
		bool surface;
		amf_pts pts;
	};

	printf("  in pass call submit              query               pts       centre  class\n");
	double prev_centre = -1.0;
	int timed = 0;
	for (int i = 0; i < kFrames; ++i) {
		amf::AMFSurfacePtr in = io.make_input(i);
		if (in == NULL) {
			printf("  input %d could not be created\n", i);
			break;
		}
		in->SetPts(i * kFrameDuration);
		in->SetDuration(kFrameDuration);
		const double this_centre = BarLeft(i) + kBarWidth / 2.0 - 0.5;

		std::vector<Row> rows;
		std::vector<amf::AMFSurfacePtr> outs;
		bool saw_repeat = false;
		const double t0 = NowMs();
		for (int pass = 0; pass < (resubmit ? 2 : 1); ++pass) {
			if (pass == 1 && !saw_repeat)
				break;
			const AMF_RESULT submit = frc->SubmitInput(in);
			for (int call = 0; call < 4; ++call) {
				amf::AMFDataPtr data;
				const AMF_RESULT query = frc->QueryOutput(&data);
				const bool has = data != NULL;
				rows.push_back({pass, call, submit, query, has, has ? data->GetPts() : -1});
				if (query == AMF_REPEAT)
					saw_repeat = true;
				if (!has)
					break;
				outs.push_back(amf::AMFSurfacePtr(data));
			}
		}
		const double t1 = NowMs();
		std::vector<double> centres;
		for (amf::AMFSurfacePtr &o : outs)
			centres.push_back(io.read_centre(o));
		const double t2 = NowMs();
		if (i >= 2) {
			s.submit_ms += t1 - t0;
			s.readback_ms += t2 - t0;
			++timed;
		}

		size_t out_index = 0;
		for (const Row &r : rows) {
			const char *cls = "-";
			double centre = -1.0;
			if (r.surface) {
				centre = centres[out_index++];
				++s.outputs;
				if (std::fabs(centre - this_centre) < 3.0) {
					cls = "original";
					++s.originals;
				} else if (prev_centre >= 0 && centre > prev_centre + 3.0 && centre < this_centre - 3.0) {
					cls = "interpolated";
					++s.interpolated;
				} else if (prev_centre >= 0 && std::fabs(centre - prev_centre) < 3.0) {
					cls = "previous";
					++s.other;
				} else {
					cls = "other";
					++s.other;
				}
			}
			printf("  %2d %4d %4d %-19ls %-19ls %-9lld %7.1f %s\n", i, r.pass, r.call, ResultText(r.submit),
			       ResultText(r.query), (long long)r.pts, centre, cls);
		}
		prev_centre = this_centre;
	}
	if (timed) {
		s.submit_ms /= timed;
		s.readback_ms /= timed;
	}
	frc->Terminate();
	printf("  outputs %d: originals %d, interpolated %d, other %d; %.2f ms per input (calls only), %.2f ms (with readback)\n",
	       s.outputs, s.originals, s.interpolated, s.other, s.submit_ms, s.readback_ms);
	return s;
}

// Frames allocated by AMF in system memory and converted to the GPU memory type.
Io HostIo(amf::AMFContext *context, amf::AMF_MEMORY_TYPE memory)
{
	Io io;
	io.make_input = [context, memory](int frame) -> amf::AMFSurfacePtr {
		amf::AMFSurfacePtr s;
		if (context->AllocSurface(amf::AMF_MEMORY_HOST, amf::AMF_SURFACE_BGRA, kWidth, kHeight, &s) != AMF_OK)
			return amf::AMFSurfacePtr();
		amf::AMFPlane *p = s->GetPlaneAt(0);
		FillPattern(static_cast<uint8_t *>(p->GetNative()), p->GetHPitch(), frame);
		if (s->Convert(memory) != AMF_OK)
			return amf::AMFSurfacePtr();
		return s;
	};
	io.read_centre = [](amf::AMFSurface *s) -> double {
		if (s->Convert(amf::AMF_MEMORY_HOST) != AMF_OK)
			return -1.0;
		amf::AMFPlane *p = s->GetPlaneAt(0);
		return BarCentre(static_cast<const uint8_t *>(p->GetNative()), p->GetHPitch());
	};
	return io;
}

// Frames that are the caller's own Direct3D 11 textures, as the app will supply them.
Io NativeDx11Io(amf::AMFContext *context, ID3D11Device *device, std::vector<ComPtr<ID3D11Texture2D>> *keep)
{
	Io io;
	io.make_input = [context, device, keep](int frame) -> amf::AMFSurfacePtr {
		std::vector<uint8_t> pixels((size_t)kWidth * kHeight * 4);
		FillPattern(pixels.data(), kWidth * 4, frame);
		D3D11_TEXTURE2D_DESC d = {};
		d.Width = kWidth;
		d.Height = kHeight;
		d.MipLevels = 1;
		d.ArraySize = 1;
		d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		d.SampleDesc.Count = 1;
		d.Usage = D3D11_USAGE_DEFAULT;
		d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
		D3D11_SUBRESOURCE_DATA init = {pixels.data(), (UINT)kWidth * 4, 0};
		ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&d, &init, &tex)))
			return amf::AMFSurfacePtr();
		keep->push_back(tex);
		amf::AMFSurfacePtr s;
		if (context->CreateSurfaceFromDX11Native(tex.Get(), &s, nullptr) != AMF_OK)
			return amf::AMFSurfacePtr();
		return s;
	};
	io.read_centre = [device](amf::AMFSurface *s) -> double {
		ID3D11Texture2D *tex = static_cast<ID3D11Texture2D *>(s->GetPlaneAt(0)->GetNative());
		if (!tex)
			return -1.0;
		D3D11_TEXTURE2D_DESC d;
		tex->GetDesc(&d);
		static bool printed = false;
		if (!printed) {
			printf("  output texture: %ux%u, DXGI format %d, array size %u, bind 0x%x, misc 0x%x, memory type %d\n",
			       d.Width, d.Height, (int)d.Format, d.ArraySize, d.BindFlags, d.MiscFlags,
			       (int)s->GetMemoryType());
			printed = true;
		}
		D3D11_TEXTURE2D_DESC sd = d;
		sd.ArraySize = 1;
		sd.MipLevels = 1;
		sd.Usage = D3D11_USAGE_STAGING;
		sd.BindFlags = 0;
		sd.MiscFlags = 0;
		sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		ComPtr<ID3D11Texture2D> staging;
		if (FAILED(device->CreateTexture2D(&sd, nullptr, &staging)))
			return -1.0;
		ComPtr<ID3D11DeviceContext> ctx;
		device->GetImmediateContext(&ctx);
		ctx->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, tex, 0, nullptr);
		D3D11_MAPPED_SUBRESOURCE m;
		if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m)))
			return -1.0;
		const double centre = BarCentre(static_cast<const uint8_t *>(m.pData), (int)m.RowPitch);
		ctx->Unmap(staging.Get(), 0);
		return centre;
	};
	return io;
}

amf::AMFContextPtr MakeContext(amf::AMF_MEMORY_TYPE memory, ID3D11Device *own_device)
{
	amf::AMFContextPtr context;
	AMF_RESULT res = g_factory->CreateContext(&context);
	if (res != AMF_OK) {
		printf("  CreateContext: %ls\n", ResultText(res));
		return amf::AMFContextPtr();
	}
	if (memory == amf::AMF_MEMORY_DX11) {
		res = context->InitDX11(own_device);
	} else {
		amf::AMFContext2Ptr context2(context);
		res = context2 != NULL ? context2->InitDX12(nullptr) : AMF_NOT_SUPPORTED;
	}
	printf("  device init: %ls\n", ResultText(res));
	if (res != AMF_OK)
		return amf::AMFContextPtr();
	return context;
}

} // namespace

int main()
{
	HMODULE dll = LoadLibraryW(AMF_DLL_NAME);
	if (!dll) {
		printf("RESULT: FAIL (amfrt64.dll not found; the AMD driver's AMF runtime is missing)\n");
		return 2;
	}
	AMFInit_Fn init = (AMFInit_Fn)GetProcAddress(dll, AMF_INIT_FUNCTION_NAME);
	AMFQueryVersion_Fn query_version = (AMFQueryVersion_Fn)GetProcAddress(dll, AMF_QUERY_VERSION_FUNCTION_NAME);
	if (!init || !query_version) {
		printf("RESULT: FAIL (AMFInit or AMFQueryVersion missing from amfrt64.dll)\n");
		return 2;
	}
	amf_uint64 runtime = 0;
	query_version(&runtime);
	printf("AMF runtime %llu.%llu.%llu.%llu, headers %d.%d.%d.%d\n", (runtime >> 48) & 0xffff,
	       (runtime >> 32) & 0xffff, (runtime >> 16) & 0xffff, runtime & 0xffff, AMF_VERSION_MAJOR,
	       AMF_VERSION_MINOR, AMF_VERSION_RELEASE, AMF_VERSION_BUILD_NUM);

	AMF_RESULT res = init(AMF_FULL_VERSION, &g_factory);
	if (res != AMF_OK || !g_factory) {
		printf("AMFInit with the header version failed (%d); retrying with the runtime's own version\n", (int)res);
		res = init(runtime, &g_factory);
	}
	if (res != AMF_OK || !g_factory) {
		printf("RESULT: FAIL (AMFInit failed, result %d)\n", (int)res);
		return 2;
	}
	g_factory->GetTrace(&g_trace);

	// Phase A: AMF's own devices, both engines, both call patterns.
	struct EngineCase {
		const char *label;
		amf::AMF_MEMORY_TYPE memory;
		AMF_FRC_ENGINE engine;
	};
	const EngineCase cases[] = {
		{"DX11 engine, AMF device", amf::AMF_MEMORY_DX11, FRC_ENGINE_DX11},
		{"DX12 engine, AMF device", amf::AMF_MEMORY_DX12, FRC_ENGINE_DX12},
	};
	bool engine_pass[2] = {false, false};
	bool dx11_resubmit_better = false;
	for (int c = 0; c < 2; ++c) {
		for (int variant = 0; variant < 2; ++variant) {
			printf("\n== %s ==\n", cases[c].label);
			amf::AMFContextPtr context = MakeContext(cases[c].memory, nullptr);
			if (context == NULL)
				continue;
			const Summary s = RunFrc(cases[c].label, context, cases[c].engine, variant == 1,
						 HostIo(context, cases[c].memory));
			if (s.pass()) {
				if (c == 0 && variant == 1 && !engine_pass[0])
					dx11_resubmit_better = true;
				engine_pass[c] = true;
			}
			context->Terminate();
		}
	}

	// Phase B: the caller's own Direct3D 11 device and textures.
	bool native_pass = false;
	{
		printf("\n== DX11 engine, own device, native textures ==\n");
		ComPtr<ID3D11Device> device;
		ComPtr<ID3D11DeviceContext> ctx;
		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
		HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
					       levels, 2, D3D11_SDK_VERSION, &device, nullptr, &ctx);
		if (FAILED(hr)) {
			printf("  D3D11CreateDevice failed: 0x%08lx\n", (unsigned long)hr);
		} else {
			ComPtr<ID3D10Multithread> mt;
			if (SUCCEEDED(device.As(&mt)))
				mt->SetMultithreadProtected(TRUE);
			ComPtr<IDXGIDevice> dxgi_device;
			ComPtr<IDXGIAdapter> adapter;
			DXGI_ADAPTER_DESC desc = {};
			if (SUCCEEDED(device.As(&dxgi_device)) && SUCCEEDED(dxgi_device->GetAdapter(&adapter)))
				adapter->GetDesc(&desc);
			printf("  adapter: %ls\n", desc.Description);
			amf::AMFContextPtr context = MakeContext(amf::AMF_MEMORY_DX11, device.Get());
			if (context != NULL) {
				std::vector<ComPtr<ID3D11Texture2D>> keep;
				const Summary s = RunFrc("DX11 engine, own device", context, FRC_ENGINE_DX11,
							 dx11_resubmit_better,
							 NativeDx11Io(context, device.Get(), &keep));
				native_pass = s.pass();
				keep.clear();
				context->Terminate();
			}
		}
	}

	printf("\nRESULT DX11: %s\n", engine_pass[0] ? "PASS" : "FAIL");
	printf("RESULT DX12: %s\n", engine_pass[1] ? "PASS" : "FAIL");
	printf("RESULT DX11-native: %s\n", native_pass ? "PASS" : "FAIL");
	return (engine_pass[0] || engine_pass[1]) ? 0 : 1;
}
```

- [ ] **Step 5: Build the probe**

Run (PowerShell):
```powershell
. .\scripts\env.ps1
& $CMake -S tools\frc_probe -B build\frc_probe -G $Generator -A x64
& $CMake --build build\frc_probe --config $Config
```
Expected: `frc_probe.vcxproj -> ...\build\frc_probe\RelWithDebInfo\frc_probe.exe` and no errors. If an AMF smart-pointer conversion does not compile as written, fix it against `third_party\amf\amf\public\include\core\Interface.h` and note the change.

- [ ] **Step 6: Run the probe and save its output**

Run:
```powershell
New-Item -ItemType Directory -Force docs\notes | Out-Null
& .\build\frc_probe\RelWithDebInfo\frc_probe.exe | Tee-Object -FilePath build\frc_probe\output.txt
"exit code: $LASTEXITCODE"
```
Expected: three `RESULT` lines and `exit code: 0`, with `RESULT DX11: PASS` or `RESULT DX12: PASS` (ideally both, and `RESULT DX11-native: PASS`).

**Gate.** If the exit code is not 0, or both engines print FAIL: STOP. Do not continue with any other task. Report the full output to the owner; the spec's alternatives (driver-assisted only, RIFE through ncnn/Vulkan, FSR optical flow on Direct3D 12) are the owner's decision. A FAIL only for `DX11-native` or only for one engine is not a stop: record it and continue.

- [ ] **Step 7: Write `docs/notes/frc-probe-results.md`**

Write the file with these sections, filled from `build\frc_probe\output.txt` (paste the raw output into the last section):

```markdown
# AMF FRC probe results

Date: <date of the run>. GPU and driver: <adapter line from the output, driver version from `(Get-CimInstance Win32_VideoController).DriverVersion`>.
AMF runtime and header versions: <first line of the output>.

## Verdict
| Case | Result |
|---|---|
| DX11 engine | PASS or FAIL |
| DX12 engine | PASS or FAIL |
| DX11 engine with the app's own device and textures | PASS or FAIL |

## How FRC_x2_PRESENT returns frames
- Call pattern that works: <"query only" or "resubmit on AMF_REPEAT">, per engine.
- For each input after the first: the outputs in order, with their class (for example "interpolated, then original").
- What the first input returns.
- What SubmitInput and QueryOutput return in each call (result names).
- Output pts values compared with the input pts.
- Whether the returned original is the input texture itself or a copy (compare nothing else than what the output shows; say "not determined" if it does not show).

## Cost
- Milliseconds per input, calls only and with readback, per engine.

## Output texture (own-device case)
- The "output texture" line: size, DXGI format, array size, bind flags.

## Raw output
<the complete output>
```

- [ ] **Step 8: Commit**

```bash
git add scripts/env.ps1 scripts/fetch-amf.ps1 tools/frc_probe docs/notes/frc-probe-results.md
git commit -m "Add the AMF FRC probe and its results"
```

---

### Task 2: OBS engine build, runtime tree and consumer check

Builds OBS from the owner's clone, produces the development package and the runtime tree in `dist/`, and proves both with a small program that starts libobs and lists the capture devices.

**Files:**
- Create: `scripts/build-obs.ps1`
- Create: `scripts/make-dist.ps1`
- Create: `tools/obs_smoke/CMakeLists.txt`
- Create: `tools/obs_smoke/main.cpp`
- Create: `docs/notes/obs-build.md`

**Interfaces:**
- Consumes: `scripts/env.ps1` (`$Root`, `$CMake`, `$Generator`, `$Config`).
- Produces:
  - `obs-studio/build_x64/install-dev/` with `cmake/libobsConfig.cmake`, `include/obs.h`, `lib/obs.lib` (CMake package `libobs`, target `OBS::libobs`).
  - `obs-studio/.deps/obs-deps-<date>-x64` and `obs-studio/.deps/obs-deps-qt6-<date>-x64`.
  - `dist/` with `bin/64bit/obs.dll`, `bin/64bit/libobs-d3d11.dll`, Qt DLLs, `data/libobs/*.effect`, `core/<plugin>/<plugin>.dll`.

- [ ] **Step 1: Write `scripts/build-obs.ps1`**

```powershell
# Configures, builds and dev-installs OBS from the owner's clone. Takes 10 to 30 minutes
# the first time and downloads about 1 GB of dependency packs into obs-studio\.deps.
param([string[]]$ExtraOptions = @())
. "$PSScriptRoot\env.ps1"
$obs = Join-Path $Root 'obs-studio'
$options = @('-DENABLE_BROWSER=OFF', '-DENABLE_WEBSOCKET=OFF', '-DENABLE_SCRIPTING=OFF') + $ExtraOptions

Push-Location $obs
try {
    & $CMake --preset windows-x64 @options
    if ($LASTEXITCODE) { throw "OBS configure failed (exit code $LASTEXITCODE)." }
    & $CMake --build --preset windows-x64 --parallel
    if ($LASTEXITCODE) { throw "OBS build failed (exit code $LASTEXITCODE)." }
    & $CMake --install build_x64 --config $Config --component Development --prefix (Join-Path $obs 'build_x64\install-dev')
    if ($LASTEXITCODE) { throw "OBS development install failed (exit code $LASTEXITCODE)." }
}
finally { Pop-Location }
Write-Host 'OBS build complete.'
```

- [ ] **Step 2: Run the OBS build**

Run in the background (it is long): `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-obs.ps1`
Expected last line: `OBS build complete.`

If **configure** fails because an optional plugin's dependency is missing, rerun with that plugin switched off, for example `-ExtraOptions '-DENABLE_VST3=OFF'`. Only these options may be switched off: `ENABLE_VST3`, `ENABLE_AJA`, `ENABLE_DECKLINK`, `ENABLE_WEBRTC`, `ENABLE_NVENC`, `ENABLE_QSV11`, `ENABLE_VLC`, `ENABLE_VIRTUALCAM`. Record each one and the error that caused it in `docs/notes/obs-build.md`. If anything else fails (libobs, win-dshow, win-wasapi, obs-filters, the frontend, the compiler), STOP and report the error; do not edit files under `obs-studio/`.

- [ ] **Step 3: Verify the build outputs**

Run:
```powershell
$paths = @(
 'obs-studio\build_x64\install-dev\cmake\libobsConfig.cmake',
 'obs-studio\build_x64\install-dev\include\obs.h',
 'obs-studio\build_x64\install-dev\lib\obs.lib',
 'obs-studio\build_x64\rundir\RelWithDebInfo\bin\64bit\obs.dll',
 'obs-studio\build_x64\rundir\RelWithDebInfo\bin\64bit\libobs-d3d11.dll',
 'obs-studio\build_x64\rundir\RelWithDebInfo\bin\64bit\Qt6Widgets.dll',
 'obs-studio\build_x64\rundir\RelWithDebInfo\data\libobs\default.effect',
 'obs-studio\build_x64\rundir\RelWithDebInfo\core\win-dshow\win-dshow.dll',
 'obs-studio\build_x64\rundir\RelWithDebInfo\core\win-wasapi\win-wasapi.dll',
 'obs-studio\build_x64\rundir\RelWithDebInfo\core\obs-filters\obs-filters.dll')
foreach ($p in $paths) { "{0}  {1}" -f (Test-Path $p), $p }
git -C obs-studio status --short
```
Expected: `True` on every line, and no output from `git status`. If a path is `False`, find where the file actually is (`Get-ChildItem obs-studio\build_x64 -Recurse -Filter <name>`), use the real location consistently in Steps 4 to 8, and record the difference in `docs/notes/obs-build.md`.

- [ ] **Step 4: Write `scripts/make-dist.ps1`**

```powershell
# Copies the OBS runtime tree into dist\ (without OBS's own program and without debug symbols).
. "$PSScriptRoot\env.ps1"
$run = Join-Path $Root "obs-studio\build_x64\rundir\$Config"
$dist = Join-Path $Root 'dist'
if (-not (Test-Path (Join-Path $run 'bin\64bit\obs.dll'))) {
    throw "OBS build output not found at $run. Run scripts\build-obs.ps1 first."
}
robocopy $run $dist /E /NFL /NDL /NJH /NJS /NP /XF obs64.exe *.pdb | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy failed (exit code $LASTEXITCODE)." }
$global:LASTEXITCODE = 0
Write-Host "dist is up to date: $dist"
```

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\make-dist.ps1`
Expected: `dist is up to date: ...\dist`, and `dist\bin\64bit\obs.dll` exists.

- [ ] **Step 5: Write `tools/obs_smoke/CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.28)
project(obs_smoke LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(YAVCU_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(OBS_ROOT "${YAVCU_ROOT}/obs-studio")
file(GLOB _obs_deps "${OBS_ROOT}/.deps/obs-deps-20*-x64")
list(PREPEND CMAKE_PREFIX_PATH "${OBS_ROOT}/build_x64/install-dev" ${_obs_deps})

find_package(libobs REQUIRED CONFIG)

add_executable(obs_smoke main.cpp)
target_link_libraries(obs_smoke PRIVATE OBS::libobs)
target_compile_options(obs_smoke PRIVATE /W4 /utf-8 /permissive-)
target_compile_definitions(obs_smoke PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
add_custom_command(TARGET obs_smoke POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:obs_smoke>" "${YAVCU_ROOT}/dist/bin/64bit/")
```

- [ ] **Step 6: Write `tools/obs_smoke/main.cpp`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// obs_smoke: starts libobs from dist\bin\64bit, loads the core plugins and lists
// the capture devices. Proves the development package and the runtime tree.
#include <windows.h>
#include <cstdio>
#include <string>

#include <obs.h>
#include <util/bmem.h>

static int g_failures = 0;

static void Check(bool ok, const char *what)
{
	printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		++g_failures;
}

int main()
{
	// libobs resolves ../../core and ../../data/libobs from the working directory.
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());

	const bool started = obs_startup("en-US", nullptr, nullptr);
	Check(started, "obs_startup");
	if (!started)
		return 1;
	printf("libobs %s\n", obs_get_version_string());

	obs_audio_info2 ai = {};
	ai.samples_per_sec = 48000;
	ai.speakers = SPEAKERS_STEREO;
	Check(obs_reset_audio2(&ai), "obs_reset_audio2");

	obs_video_info ovi = {};
	ovi.graphics_module = "libobs-d3d11";
	ovi.fps_num = 120;
	ovi.fps_den = 1;
	ovi.base_width = 1920;
	ovi.base_height = 1080;
	ovi.output_width = 1920;
	ovi.output_height = 1080;
	ovi.output_format = VIDEO_FORMAT_BGRA;
	ovi.adapter = 0;
	ovi.gpu_conversion = true;
	ovi.colorspace = VIDEO_CS_SRGB;
	ovi.range = VIDEO_RANGE_FULL;
	ovi.scale_type = OBS_SCALE_BILINEAR;
	const int video = obs_reset_video(&ovi);
	printf("obs_reset_video returned %d\n", video);
	Check(video == OBS_VIDEO_SUCCESS, "obs_reset_video with libobs-d3d11 at 120 fps");

	Check(obs_load_core_modules(), "obs_load_core_modules");
	obs_post_load_modules();

	obs_properties_t *props = obs_get_source_properties("dshow_input");
	Check(props != nullptr, "dshow_input is registered (win-dshow loaded)");
	if (props) {
		obs_property_t *devices = obs_properties_get(props, "video_device_id");
		const size_t count = devices ? obs_property_list_item_count(devices) : 0;
		printf("capture devices: %zu\n", count);
		for (size_t i = 0; i < count; ++i)
			printf("  %s\n", obs_property_list_item_name(devices, i));
		obs_properties_destroy(props);
	}

	obs_shutdown();
	printf("memory leaks: %ld\n", bnum_allocs());
	printf(g_failures ? "RESULT: FAIL\n" : "RESULT: PASS\n");
	return g_failures ? 1 : 0;
}
```

- [ ] **Step 7: Build and run the consumer check**

Run:
```powershell
. .\scripts\env.ps1
& $CMake -S tools\obs_smoke -B build\obs_smoke -G $Generator -A x64
& $CMake --build build\obs_smoke --config $Config
& .\dist\bin\64bit\obs_smoke.exe
"exit code: $LASTEXITCODE"
```
Expected: four or five `[PASS]` lines, a `libobs 33.0.1...` line, the capture device list including a name containing `GC573`, `RESULT: PASS`, `exit code: 0`.

If `find_package(libobs)` fails on a dependency (`w32-pthreads`, `SIMDe`), check that `obs-studio\build_x64\install-dev\cmake` holds the matching `*Config.cmake` and that `obs-studio\.deps\obs-deps-20*-x64\include\simde` exists; fix the prefix paths in `tools/obs_smoke/CMakeLists.txt` accordingly and record the working prefix list in `docs/notes/obs-build.md`, because Task 3 uses the same list.

- [ ] **Step 8: Write `docs/notes/obs-build.md`**

Record, as plain facts: the exact configure options used; any option switched off and why; the dependency pack folder names under `obs-studio\.deps`; the Qt version (`Get-ChildItem obs-studio\.deps\obs-deps-qt6-*-x64\lib\cmake\Qt6\Qt6ConfigVersion.cmake | Select-String PACKAGE_VERSION`); the list of plugin folders under `dist\core`; any path that differed from this plan; the output of `obs_smoke.exe`.

- [ ] **Step 9: Commit**

```bash
git add scripts/build-obs.ps1 scripts/make-dist.ps1 tools/obs_smoke docs/notes/obs-build.md
git commit -m "Build the OBS engine, the runtime tree and a libobs consumer check"
```

---
### Task 3: Project skeleton and core logic

The app's CMake project, a dependency-free test harness, and the pure-logic units: queue, frame message types, clock, geometry, frame statistics, capture text, capture defaults.

**Files:**
- Create: `CMakeLists.txt`, `src/CMakeLists.txt`, `tests/CMakeLists.txt`
- Create: `scripts/build.ps1`
- Create: `tests/check.h`, `tests/main.cpp`
- Create: `src/core/spsc_queue.h`, `src/core/frame_message.h`, `src/core/clock.h`
- Create: `src/core/geometry.h`, `src/core/geometry.cpp`
- Create: `src/core/frame_stats.h`, `src/core/frame_stats.cpp`
- Create: `src/core/capture_text.h`, `src/core/capture_text.cpp`
- Create: `src/core/capture_defaults.h`, `src/core/capture_defaults.cpp`
- Test: `tests/test_spsc_queue.cpp`, `tests/test_geometry.cpp`, `tests/test_frame_stats.cpp`, `tests/test_capture_text.cpp`, `tests/test_capture_defaults.cpp`

**Interfaces:**
- Consumes: `scripts/env.ps1`; the OBS development package and `dist/` from Task 2.
- Produces (all in namespace `yavcu`, include as `"core/<file>"`):
  - `template <class T, std::size_t N> class SpscQueue { bool push(const T &); bool pop(T &); }` (holds at most N - 1 items).
  - `constexpr uint32_t kRingSlots = 4;`
  - `struct FrameMessage { uint32_t ring_generation, slot, width, height; uint64_t serial, capture_ts_ns, pickup_ns; }`
  - `struct RingInfo { uint32_t generation, width, height; std::array<void *, kRingSlots> handles; }`
  - `class IFrameSource { virtual bool pop(FrameMessage *); virtual void *frameEvent() const; virtual void withRing(const std::function<void(const RingInfo &)> &); }`
  - `uint64_t NowNs();`
  - `struct Rect { int x, y, w, h; }`, `struct Size { int w, h; }`, `Rect FitRect(int src_w, int src_h, int dst_w, int dst_h, bool keep_aspect);`, `Size ZoomedSize(int src_w, int src_h, int percent);`
  - `struct StatsSnapshot { double fps, jitter_ms, delay_ms; uint64_t presented, dropped, last_present_ns; }`
  - `class FrameStats { void onPresent(uint64_t pickup_ns, uint64_t present_ns); void onDropped(uint64_t count); StatsSnapshot snapshot(uint64_t now_ns) const; }`
  - `std::string FpsText(int64_t frame_interval_100ns);`, `std::string CaptureLabel(const std::string &device, int width, int height, int64_t frame_interval_100ns);`
  - `bool ParseResolution(const std::string &text, int *w, int *h);`, `std::string PickDefaultResolution(const std::vector<std::string> &resolutions);`, `int64_t PickDefaultInterval(const std::vector<int64_t> &intervals);`
  - CMake: function `yavcu_common(<target>)`, variable `YAVCU_DIST`, library target `yavcu_core`, test executable `yavcu_tests` (ctest name `unit`).

- [ ] **Step 1: Write the build files**

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.28)
project(yavcu VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(OBS_ROOT "${CMAKE_SOURCE_DIR}/obs-studio")
set(OBS_DEV "${OBS_ROOT}/build_x64/install-dev")
set(YAVCU_DIST "${CMAKE_SOURCE_DIR}/dist")
file(GLOB _obs_deps "${OBS_ROOT}/.deps/obs-deps-20*-x64")
file(GLOB _obs_qt "${OBS_ROOT}/.deps/obs-deps-qt6-*-x64")
if(NOT EXISTS "${OBS_DEV}/cmake/libobsConfig.cmake" OR NOT _obs_deps OR NOT _obs_qt)
  message(FATAL_ERROR "The OBS build is missing. Run scripts/build-obs.ps1 first.")
endif()
if(NOT EXISTS "${YAVCU_DIST}/bin/64bit/obs.dll")
  message(FATAL_ERROR "dist/ is missing. Run scripts/make-dist.ps1 first.")
endif()
list(PREPEND CMAKE_PREFIX_PATH "${OBS_DEV}" ${_obs_deps} ${_obs_qt})

find_package(libobs REQUIRED CONFIG)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

function(yavcu_common target)
  target_compile_options(${target} PRIVATE /W4 /utf-8 /permissive-)
  target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endfunction()

enable_testing()
add_subdirectory(src)
add_subdirectory(tests)
```

If Task 2 recorded a different working prefix list in `docs/notes/obs-build.md`, use that list here.

`src/CMakeLists.txt`:

```cmake
add_library(yavcu_core STATIC
  core/spsc_queue.h
  core/frame_message.h
  core/clock.h
  core/geometry.h core/geometry.cpp
  core/frame_stats.h core/frame_stats.cpp
  core/capture_text.h core/capture_text.cpp
  core/capture_defaults.h core/capture_defaults.cpp)
target_include_directories(yavcu_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(yavcu_core PUBLIC Qt6::Core)
yavcu_common(yavcu_core)
```

`tests/CMakeLists.txt`:

```cmake
add_executable(yavcu_tests
  main.cpp check.h
  test_spsc_queue.cpp
  test_geometry.cpp
  test_frame_stats.cpp
  test_capture_text.cpp
  test_capture_defaults.cpp)
target_link_libraries(yavcu_tests PRIVATE yavcu_core)
yavcu_common(yavcu_tests)
add_test(NAME unit COMMAND yavcu_tests)
set_tests_properties(unit PROPERTIES
  ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${YAVCU_DIST}/bin/64bit")
```

`scripts/build.ps1`:

```powershell
# Configures, builds and tests the app. Needs the OBS build and dist\ (Task 2).
. "$PSScriptRoot\env.ps1"
$build = Join-Path $Root 'build\app'
& $CMake -S $Root -B $build -G $Generator -A x64
if ($LASTEXITCODE) { throw 'Configure failed.' }
& $CMake --build $build --config $Config --parallel
if ($LASTEXITCODE) { throw 'Build failed.' }
& $CTest --test-dir $build -C $Config --output-on-failure
if ($LASTEXITCODE) { throw 'Tests failed.' }
Write-Host 'Build and tests complete.'
```

- [ ] **Step 2: Write the test harness**

`tests/check.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdio>
#include <functional>
#include <vector>

namespace check {
struct Case {
	const char *name;
	std::function<void()> fn;
};
inline std::vector<Case> &cases()
{
	static std::vector<Case> c;
	return c;
}
inline int &failures()
{
	static int f = 0;
	return f;
}
struct Reg {
	Reg(const char *name, std::function<void()> fn) { cases().push_back({name, std::move(fn)}); }
};
} // namespace check

#define TEST(name)                                         \
	static void name();                                \
	static const check::Reg reg_##name(#name, name);   \
	static void name()

#define CHECK(cond)                                                                  \
	do {                                                                         \
		if (!(cond)) {                                                       \
			std::printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			++check::failures();                                         \
		}                                                                    \
	} while (0)

#define CHECK_EQ(a, b) CHECK((a) == (b))
#define CHECK_NEAR(a, b, eps) CHECK(((a) - (b)) < (eps) && ((b) - (a)) < (eps))
```

`tests/main.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <cstring>

int main(int argc, char **argv)
{
	const char *filter = argc > 1 ? argv[1] : nullptr;
	int run = 0;
	for (const check::Case &c : check::cases()) {
		if (filter && !std::strstr(c.name, filter))
			continue;
		const int before = check::failures();
		c.fn();
		std::printf("[%s] %s\n", check::failures() == before ? "PASS" : "FAIL", c.name);
		++run;
	}
	std::printf("%d tests, %d failures\n", run, check::failures());
	return check::failures() ? 1 : 0;
}
```

- [ ] **Step 3: Write the failing tests**

`tests/test_spsc_queue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/spsc_queue.h"
#include <thread>

TEST(queue_is_empty_at_start)
{
	yavcu::SpscQueue<int, 4> q;
	int v = 0;
	CHECK(!q.pop(v));
}

TEST(queue_keeps_order_and_reports_full)
{
	yavcu::SpscQueue<int, 4> q;
	CHECK(q.push(1));
	CHECK(q.push(2));
	CHECK(q.push(3));
	CHECK(!q.push(4)); // capacity is N - 1
	int v = 0;
	CHECK(q.pop(v));
	CHECK_EQ(v, 1);
	CHECK(q.push(4));
	CHECK(q.pop(v));
	CHECK_EQ(v, 2);
	CHECK(q.pop(v));
	CHECK_EQ(v, 3);
	CHECK(q.pop(v));
	CHECK_EQ(v, 4);
	CHECK(!q.pop(v));
}

TEST(queue_passes_every_item_between_two_threads)
{
	yavcu::SpscQueue<int, 64> q;
	const int total = 100000;
	std::thread producer([&] {
		for (int i = 0; i < total;) {
			if (q.push(i))
				++i;
		}
	});
	int expected = 0;
	while (expected < total) {
		int v = 0;
		if (q.pop(v)) {
			CHECK_EQ(v, expected);
			++expected;
		}
	}
	producer.join();
}
```

`tests/test_geometry.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/geometry.h"

using yavcu::FitRect;
using yavcu::Rect;
using yavcu::Size;
using yavcu::ZoomedSize;

TEST(fit_same_size_fills)
{
	CHECK(FitRect(1920, 1080, 1920, 1080, true) == (Rect{0, 0, 1920, 1080}));
}

TEST(fit_wide_picture_in_taller_window_adds_top_and_bottom_bars)
{
	// 16:9 picture on the 1680x1260 monitor: 1680 wide, 945 high, centred.
	CHECK(FitRect(1920, 1080, 1680, 1260, true) == (Rect{0, 157, 1680, 945}));
}

TEST(fit_narrow_picture_in_wide_window_adds_side_bars)
{
	CHECK(FitRect(640, 480, 1920, 1080, true) == (Rect{240, 0, 1440, 1080}));
}

TEST(fit_without_aspect_stretches)
{
	CHECK(FitRect(640, 480, 1920, 1080, false) == (Rect{0, 0, 1920, 1080}));
}

TEST(fit_with_a_zero_size_is_empty)
{
	CHECK(FitRect(0, 1080, 1920, 1080, true) == (Rect{0, 0, 0, 0}));
	CHECK(FitRect(1920, 1080, 0, 0, true) == (Rect{0, 0, 0, 0}));
}

TEST(zoom_scales_by_percent)
{
	CHECK(ZoomedSize(1920, 1080, 50) == (Size{960, 540}));
	CHECK(ZoomedSize(1920, 1080, 100) == (Size{1920, 1080}));
	CHECK(ZoomedSize(1920, 1080, 200) == (Size{3840, 2160}));
}
```

`tests/test_frame_stats.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/frame_stats.h"

using yavcu::FrameStats;
using yavcu::StatsSnapshot;

TEST(stats_are_zero_without_frames)
{
	FrameStats stats;
	const StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.fps, 0.0);
	CHECK_EQ(s.jitter_ms, 0.0);
	CHECK_EQ(s.delay_ms, 0.0);
	CHECK_EQ(s.presented, 0ull);
	CHECK_EQ(s.dropped, 0ull);
	CHECK_EQ(s.last_present_ns, 0ull);
}

TEST(stats_report_sixty_even_frames)
{
	FrameStats stats;
	const uint64_t start = 5'000'000'000ull;
	const uint64_t interval = 16'666'667ull;
	uint64_t t = start;
	for (int i = 0; i < 60; ++i) {
		stats.onPresent(t - 5'000'000ull, t); // each frame waited 5 ms
		t += interval;
	}
	const uint64_t last = t - interval;
	const StatsSnapshot s = stats.snapshot(last);
	CHECK_EQ(s.fps, 60.0);
	CHECK_NEAR(s.jitter_ms, 0.0, 0.001);
	CHECK_NEAR(s.delay_ms, 5.0, 0.001);
	CHECK_EQ(s.presented, 60ull);
	CHECK_EQ(s.last_present_ns, last);
}

TEST(stats_jitter_is_the_spread_of_the_intervals)
{
	FrameStats stats;
	uint64_t t = 1'000'000'000ull;
	for (int i = 0; i < 41; ++i) {
		stats.onPresent(t, t);
		t += (i % 2 == 0) ? 10'000'000ull : 20'000'000ull; // 10 ms, 20 ms, 10 ms, ...
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_NEAR(s.jitter_ms, 5.0, 0.01);
}

TEST(stats_only_count_the_last_second_for_the_rate)
{
	FrameStats stats;
	stats.onPresent(0, 1'000'000'000ull);
	stats.onPresent(0, 1'500'000'000ull);
	stats.onPresent(0, 3'000'000'000ull);
	CHECK_EQ(stats.snapshot(3'200'000'000ull).fps, 1.0);
}

TEST(stats_add_up_dropped_frames)
{
	FrameStats stats;
	stats.onDropped(2);
	stats.onDropped(3);
	CHECK_EQ(stats.snapshot(0).dropped, 5ull);
}
```

`tests/test_capture_text.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/capture_text.h"

using yavcu::CaptureLabel;
using yavcu::FpsText;

TEST(fps_text_rounds_whole_rates)
{
	CHECK_EQ(FpsText(333333), std::string("30"));
	CHECK_EQ(FpsText(166666), std::string("60"));
	CHECK_EQ(FpsText(400000), std::string("25"));
}

TEST(fps_text_keeps_ntsc_rates)
{
	CHECK_EQ(FpsText(333667), std::string("29.97"));
	CHECK_EQ(FpsText(166833), std::string("59.94"));
}

TEST(fps_text_is_empty_for_no_interval)
{
	CHECK_EQ(FpsText(0), std::string(""));
	CHECK_EQ(FpsText(-1), std::string(""));
}

TEST(capture_label_names_device_height_and_rate)
{
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", 1920, 1080, 333333),
		 std::string("AVerMedia HD Capture GC573 1, 1080p 30"));
}

TEST(capture_label_says_when_there_is_no_picture)
{
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", 0, 0, 333333),
		 std::string("AVerMedia HD Capture GC573 1, no signal"));
}

TEST(capture_label_says_when_there_is_no_device)
{
	CHECK_EQ(CaptureLabel("", 0, 0, 333333), std::string("No capture device"));
}
```

`tests/test_capture_defaults.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/capture_defaults.h"

using yavcu::ParseResolution;
using yavcu::PickDefaultInterval;
using yavcu::PickDefaultResolution;

TEST(resolution_text_parses)
{
	int w = 0, h = 0;
	CHECK(ParseResolution("1920x1080", &w, &h));
	CHECK_EQ(w, 1920);
	CHECK_EQ(h, 1080);
	CHECK(!ParseResolution("abc", &w, &h));
	CHECK(!ParseResolution("1920x", &w, &h));
	CHECK(!ParseResolution("0x1080", &w, &h));
}

TEST(default_resolution_prefers_1080p)
{
	CHECK_EQ(PickDefaultResolution({"640x480", "3840x2160", "1920x1080", "1280x720"}), std::string("1920x1080"));
}

TEST(default_resolution_is_the_largest_without_1080p)
{
	CHECK_EQ(PickDefaultResolution({"640x480", "1280x720", "720x480"}), std::string("1280x720"));
}

TEST(default_resolution_is_empty_without_usable_entries)
{
	CHECK_EQ(PickDefaultResolution({}), std::string(""));
	CHECK_EQ(PickDefaultResolution({"abc"}), std::string(""));
}

TEST(default_interval_prefers_30_fps)
{
	CHECK_EQ(PickDefaultInterval({166666, 333333, 400000}), 333333ll);
}

TEST(default_interval_is_the_closest_to_30_fps)
{
	CHECK_EQ(PickDefaultInterval({166666, 200000}), 200000ll);
}

TEST(default_interval_is_30_fps_for_an_empty_list)
{
	CHECK_EQ(PickDefaultInterval({}), 333333ll);
}
```

- [ ] **Step 4: Run the build to verify it fails**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: FAIL at configure or compile, because the `src/core` files do not exist yet (for example `Cannot find source file: core/spsc_queue.h`).

- [ ] **Step 5: Write the core headers without logic files**

`src/core/spsc_queue.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace yavcu {

// Lock-free queue for exactly one producer thread and one consumer thread.
// Holds at most N - 1 items.
template <class T, std::size_t N> class SpscQueue {
public:
	bool push(const T &value)
	{
		const std::size_t head = head_.load(std::memory_order_relaxed);
		const std::size_t next = (head + 1) % N;
		if (next == tail_.load(std::memory_order_acquire))
			return false;
		items_[head] = value;
		head_.store(next, std::memory_order_release);
		return true;
	}

	bool pop(T &out)
	{
		const std::size_t tail = tail_.load(std::memory_order_relaxed);
		if (tail == head_.load(std::memory_order_acquire))
			return false;
		out = items_[tail];
		tail_.store((tail + 1) % N, std::memory_order_release);
		return true;
	}

private:
	std::array<T, N> items_{};
	std::atomic<std::size_t> head_{0};
	std::atomic<std::size_t> tail_{0};
};

} // namespace yavcu
```

`src/core/frame_message.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>

namespace yavcu {

constexpr uint32_t kRingSlots = 4;

// One finished frame, published by the engine side for the output stage.
struct FrameMessage {
	uint32_t ring_generation = 0; // which ring the slot belongs to
	uint32_t slot = 0;            // index into the ring
	uint32_t width = 0;
	uint32_t height = 0;
	uint64_t serial = 0;        // counts frames picked up from the capture source
	uint64_t capture_ts_ns = 0; // the source's own timestamp (not a system clock)
	uint64_t pickup_ns = 0;     // NowNs() when the engine picked the frame up
};

// The ring of shared textures a FrameMessage refers to. The handles are NT
// shared handles of 8-bit BGRA Direct3D 11 textures and stay owned by the producer.
struct RingInfo {
	uint32_t generation = 0; // 0 means "no ring yet"
	uint32_t width = 0;
	uint32_t height = 0;
	std::array<void *, kRingSlots> handles{};
};

// What the output stage needs from the frame producer.
class IFrameSource {
public:
	virtual ~IFrameSource() = default;
	virtual bool pop(FrameMessage *message) = 0;
	// Win32 auto-reset event that is set after every published frame.
	virtual void *frameEvent() const = 0;
	// Calls fn with the current ring while the ring cannot be replaced.
	virtual void withRing(const std::function<void(const RingInfo &)> &fn) = 0;
};

} // namespace yavcu
```

`src/core/clock.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <cstdint>

namespace yavcu {

// Monotonic time in nanoseconds from the performance counter.
inline uint64_t NowNs()
{
	static const uint64_t freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return (uint64_t)f.QuadPart;
	}();
	LARGE_INTEGER c;
	QueryPerformanceCounter(&c);
	const uint64_t ticks = (uint64_t)c.QuadPart;
	return (ticks / freq) * 1'000'000'000ull + (ticks % freq) * 1'000'000'000ull / freq;
}

} // namespace yavcu
```

- [ ] **Step 6: Write the logic files**

`src/core/geometry.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

struct Rect {
	int x = 0, y = 0, w = 0, h = 0;
	bool operator==(const Rect &) const = default;
};

struct Size {
	int w = 0, h = 0;
	bool operator==(const Size &) const = default;
};

// Where a src_w x src_h picture goes inside a dst_w x dst_h area. With
// keep_aspect the picture is as large as fits and centred; without it the
// picture fills the area. Any size of zero or less gives an empty Rect.
Rect FitRect(int src_w, int src_h, int dst_w, int dst_h, bool keep_aspect);

// The picture size at a zoom of 50, 100 or 200 percent.
Size ZoomedSize(int src_w, int src_h, int percent);

} // namespace yavcu
```

`src/core/geometry.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/geometry.h"
#include <cstdint>

namespace yavcu {

Rect FitRect(int src_w, int src_h, int dst_w, int dst_h, bool keep_aspect)
{
	if (src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0)
		return {};
	if (!keep_aspect)
		return {0, 0, dst_w, dst_h};
	const int64_t lhs = (int64_t)src_w * dst_h;
	const int64_t rhs = (int64_t)dst_w * src_h;
	if (lhs >= rhs) {
		// The picture is at least as wide as the area: full width, bars above and below.
		const int h = (int)(((int64_t)dst_w * src_h + src_w / 2) / src_w);
		return {0, (dst_h - h) / 2, dst_w, h};
	}
	const int w = (int)(((int64_t)dst_h * src_w + src_h / 2) / src_h);
	return {(dst_w - w) / 2, 0, w, dst_h};
}

Size ZoomedSize(int src_w, int src_h, int percent)
{
	return {src_w * percent / 100, src_h * percent / 100};
}

} // namespace yavcu
```

`src/core/frame_stats.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace yavcu {

struct StatsSnapshot {
	double fps = 0.0;       // frames presented in the last second
	double jitter_ms = 0.0; // standard deviation of the present intervals
	double delay_ms = 0.0;  // mean time from engine pickup to present
	uint64_t presented = 0;
	uint64_t dropped = 0;
	uint64_t last_present_ns = 0;
};

// Rolling statistics over the most recent presented frames. Not thread-safe;
// the owner guards it.
class FrameStats {
public:
	void onPresent(uint64_t pickup_ns, uint64_t present_ns);
	void onDropped(uint64_t count);
	StatsSnapshot snapshot(uint64_t now_ns) const;

private:
	static constexpr std::size_t kWindow = 256;
	std::array<uint64_t, kWindow> present_{};
	std::array<uint64_t, kWindow> delay_{};
	std::size_t count_ = 0;
	std::size_t next_ = 0;
	uint64_t presented_ = 0;
	uint64_t dropped_ = 0;
};

} // namespace yavcu
```

`src/core/frame_stats.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/frame_stats.h"
#include <cmath>

namespace yavcu {

void FrameStats::onPresent(uint64_t pickup_ns, uint64_t present_ns)
{
	present_[next_] = present_ns;
	delay_[next_] = present_ns >= pickup_ns ? present_ns - pickup_ns : 0;
	next_ = (next_ + 1) % kWindow;
	if (count_ < kWindow)
		++count_;
	++presented_;
}

void FrameStats::onDropped(uint64_t count)
{
	dropped_ += count;
}

StatsSnapshot FrameStats::snapshot(uint64_t now_ns) const
{
	StatsSnapshot s;
	s.presented = presented_;
	s.dropped = dropped_;
	if (!count_)
		return s;

	const std::size_t first = (next_ + kWindow - count_) % kWindow;
	uint64_t prev = 0;
	double delay_sum = 0.0;
	double interval_sum = 0.0;
	double interval_sq = 0.0;
	std::size_t intervals = 0;
	std::size_t recent = 0;
	for (std::size_t i = 0; i < count_; ++i) {
		const std::size_t k = (first + i) % kWindow;
		const uint64_t t = present_[k];
		if (i) {
			const double ms = (double)(t - prev) / 1e6;
			interval_sum += ms;
			interval_sq += ms * ms;
			++intervals;
		}
		prev = t;
		delay_sum += (double)delay_[k] / 1e6;
		if (t <= now_ns && now_ns - t <= 1'000'000'000ull)
			++recent;
	}
	s.last_present_ns = prev;
	s.delay_ms = delay_sum / (double)count_;
	s.fps = (double)recent;
	if (intervals >= 2) {
		const double mean = interval_sum / (double)intervals;
		const double variance = interval_sq / (double)intervals - mean * mean;
		s.jitter_ms = variance > 0.0 ? std::sqrt(variance) : 0.0;
	}
	return s;
}

} // namespace yavcu
```

`src/core/capture_text.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace yavcu {

// "30", "59.94"; empty for an interval of zero or less. The interval is in 100 ns units.
std::string FpsText(int64_t frame_interval_100ns);

// Status bar text for the capture source, for example
// "AVerMedia HD Capture GC573 1, 1080p 30".
std::string CaptureLabel(const std::string &device, int width, int height, int64_t frame_interval_100ns);

} // namespace yavcu
```

`src/core/capture_text.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/capture_text.h"
#include <cmath>
#include <cstdio>

namespace yavcu {

std::string FpsText(int64_t frame_interval_100ns)
{
	if (frame_interval_100ns <= 0)
		return "";
	const double fps = 10'000'000.0 / (double)frame_interval_100ns;
	char text[32];
	if (std::fabs(fps - std::round(fps)) < 0.005)
		std::snprintf(text, sizeof(text), "%d", (int)std::lround(fps));
	else
		std::snprintf(text, sizeof(text), "%.2f", fps);
	return text;
}

std::string CaptureLabel(const std::string &device, int width, int height, int64_t frame_interval_100ns)
{
	if (device.empty())
		return "No capture device";
	if (width <= 0 || height <= 0)
		return device + ", no signal";
	std::string label = device + ", " + std::to_string(height) + "p";
	const std::string fps = FpsText(frame_interval_100ns);
	if (!fps.empty())
		label += " " + fps;
	return label;
}

} // namespace yavcu
```

`src/core/capture_defaults.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

// Parses "1920x1080". Both numbers must be greater than zero.
bool ParseResolution(const std::string &text, int *w, int *h);

// First-start choice: "1920x1080" when offered, otherwise the entry with the
// most pixels; empty when no entry parses.
std::string PickDefaultResolution(const std::vector<std::string> &resolutions);

// First-start choice: the interval closest to 30 fps (333333, in 100 ns units);
// 333333 for an empty list.
int64_t PickDefaultInterval(const std::vector<int64_t> &intervals);

} // namespace yavcu
```

`src/core/capture_defaults.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/capture_defaults.h"
#include <cstdio>
#include <cstdlib>

namespace yavcu {

bool ParseResolution(const std::string &text, int *w, int *h)
{
	int pw = 0, ph = 0;
	char extra = 0;
	if (std::sscanf(text.c_str(), "%dx%d%c", &pw, &ph, &extra) != 2)
		return false;
	if (pw <= 0 || ph <= 0)
		return false;
	*w = pw;
	*h = ph;
	return true;
}

std::string PickDefaultResolution(const std::vector<std::string> &resolutions)
{
	std::string best;
	long long best_pixels = 0;
	for (const std::string &r : resolutions) {
		int w = 0, h = 0;
		if (!ParseResolution(r, &w, &h))
			continue;
		if (w == 1920 && h == 1080)
			return r;
		const long long pixels = (long long)w * h;
		if (pixels > best_pixels) {
			best_pixels = pixels;
			best = r;
		}
	}
	return best;
}

int64_t PickDefaultInterval(const std::vector<int64_t> &intervals)
{
	const int64_t target = 333333;
	int64_t best = target;
	int64_t best_distance = -1;
	for (int64_t interval : intervals) {
		if (interval <= 0)
			continue;
		const int64_t distance = std::llabs(interval - target);
		if (best_distance < 0 || distance < best_distance) {
			best_distance = distance;
			best = interval;
		}
	}
	return best;
}

} // namespace yavcu
```

- [ ] **Step 7: Run the build and tests to verify they pass**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: the build succeeds, `100% tests passed, 0 tests failed out of 1`, then `Build and tests complete.` To see the individual cases: `& "$CTest" --test-dir build\app -C RelWithDebInfo -V` shows `27 tests, 0 failures`.

- [ ] **Step 8: Commit**

```bash
git add CMakeLists.txt src/CMakeLists.txt src/core tests scripts/build.ps1
git commit -m "Add the project skeleton and the core logic with tests"
```

---

### Task 4: Settings

**Files:**
- Create: `src/core/settings.h`, `src/core/settings.cpp`
- Modify: `src/CMakeLists.txt` (add the two files to `yavcu_core`)
- Modify: `tests/CMakeLists.txt` (add `test_settings.cpp` to `yavcu_tests`)
- Test: `tests/test_settings.cpp`

**Interfaces:**
- Consumes: `yavcu_core`, `tests/check.h` from Task 3.
- Produces (namespace `yavcu`, `#include "core/settings.h"`):

```cpp
struct Settings {
	// capture
	QString device_id;   // win-dshow device id; empty = pick the first device
	QString device_name; // shown in the status bar
	QString resolution;  // "1920x1080"; empty = device default
	qint64 frame_interval = 333333; // 100 ns units; 30 fps
	int video_format = 0;           // DShow::VideoFormat; 0 = any
	bool use_custom_audio = false;
	QString audio_device_id;
	// sound output
	QString monitor_id = QStringLiteral("default");
	QString monitor_name = QStringLiteral("Default");
	int volume_percent = 100; // 0..100
	bool muted = false;
	// view
	bool keep_aspect = true;
	bool always_on_top = false;
	bool show_status_bar = true;
	QByteArray window_geometry; // QWidget::saveGeometry()
	bool operator==(const Settings &) const = default;
};
enum class LoadResult { Loaded, Missing, Bad };
LoadResult LoadSettings(const QString &path, Settings *out);
bool SaveSettings(const QString &path, const Settings &settings);
```

  `LoadSettings` always leaves `*out` valid. On `Bad` (unreadable JSON or a root that is not an object) the file is renamed to `settings.bad.json` in the same folder (replacing an older one) and `*out` holds the defaults.

- [ ] **Step 1: Write the failing tests**

`tests/test_settings.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/settings.h"
#include <QFile>
#include <QTemporaryDir>

using yavcu::LoadResult;
using yavcu::LoadSettings;
using yavcu::SaveSettings;
using yavcu::Settings;

TEST(settings_missing_file_gives_defaults)
{
	QTemporaryDir dir;
	Settings s;
	s.volume_percent = 12;
	CHECK(LoadSettings(dir.filePath("settings.json"), &s) == LoadResult::Missing);
	CHECK(s == Settings{});
}

TEST(settings_round_trip)
{
	QTemporaryDir dir;
	const QString path = dir.filePath("sub/settings.json"); // the folder does not exist yet
	Settings a;
	a.device_id = "AVerMedia HD Capture GC573 1:\\\\?\\pci#22ven_1461";
	a.device_name = "AVerMedia HD Capture GC573 1";
	a.resolution = "1920x1080";
	a.frame_interval = 166666;
	a.video_format = 201;
	a.use_custom_audio = true;
	a.audio_device_id = "Line In:xyz";
	a.monitor_id = "{0.0.0.00000000}.{abc}";
	a.monitor_name = "Speakers";
	a.volume_percent = 65;
	a.muted = true;
	a.keep_aspect = false;
	a.always_on_top = true;
	a.show_status_bar = false;
	a.window_geometry = QByteArray::fromHex("01d9d0cb0003000000");
	CHECK(SaveSettings(path, a));
	Settings b;
	CHECK(LoadSettings(path, &b) == LoadResult::Loaded);
	CHECK(a == b);
}

TEST(settings_bad_file_is_set_aside)
{
	QTemporaryDir dir;
	const QString path = dir.filePath("settings.json");
	QFile f(path);
	CHECK(f.open(QIODevice::WriteOnly));
	f.write("{ this is not json");
	f.close();
	Settings s;
	s.muted = true;
	CHECK(LoadSettings(path, &s) == LoadResult::Bad);
	CHECK(s == Settings{});
	CHECK(!QFile::exists(path));
	CHECK(QFile::exists(dir.filePath("settings.bad.json")));
}

TEST(settings_out_of_range_values_are_corrected)
{
	QTemporaryDir dir;
	const QString path = dir.filePath("settings.json");
	QFile f(path);
	CHECK(f.open(QIODevice::WriteOnly));
	f.write(R"({"version":1,"capture":{"frame_interval":-5},"audio":{"volume_percent":250}})");
	f.close();
	Settings s;
	CHECK(LoadSettings(path, &s) == LoadResult::Loaded);
	CHECK_EQ(s.frame_interval, 333333ll);
	CHECK_EQ(s.volume_percent, 100);
}
```

- [ ] **Step 2: Add the files to the build and verify the build fails**

In `src/CMakeLists.txt` add `core/settings.h core/settings.cpp` to the `yavcu_core` source list. In `tests/CMakeLists.txt` add `test_settings.cpp` to `yavcu_tests`.

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: FAIL with `Cannot find source file: core/settings.h` (or the matching compile error).

- [ ] **Step 3: Write `src/core/settings.h`**

The file holds exactly the declarations shown under **Interfaces**, inside `namespace yavcu`, after:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QString>
```

- [ ] **Step 4: Write `src/core/settings.cpp`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/settings.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>

namespace yavcu {

static QJsonObject ToJson(const Settings &s)
{
	QJsonObject capture;
	capture["device_id"] = s.device_id;
	capture["device_name"] = s.device_name;
	capture["resolution"] = s.resolution;
	capture["frame_interval"] = s.frame_interval;
	capture["video_format"] = s.video_format;
	capture["use_custom_audio"] = s.use_custom_audio;
	capture["audio_device_id"] = s.audio_device_id;

	QJsonObject audio;
	audio["monitor_id"] = s.monitor_id;
	audio["monitor_name"] = s.monitor_name;
	audio["volume_percent"] = s.volume_percent;
	audio["muted"] = s.muted;

	QJsonObject view;
	view["keep_aspect"] = s.keep_aspect;
	view["always_on_top"] = s.always_on_top;
	view["show_status_bar"] = s.show_status_bar;
	view["window_geometry"] = QString::fromLatin1(s.window_geometry.toBase64());

	QJsonObject root;
	root["version"] = 1;
	root["capture"] = capture;
	root["audio"] = audio;
	root["view"] = view;
	return root;
}

static Settings FromJson(const QJsonObject &root)
{
	Settings s;
	const QJsonObject capture = root["capture"].toObject();
	const QJsonObject audio = root["audio"].toObject();
	const QJsonObject view = root["view"].toObject();

	s.device_id = capture["device_id"].toString();
	s.device_name = capture["device_name"].toString();
	s.resolution = capture["resolution"].toString();
	const qint64 interval = capture["frame_interval"].toInteger(s.frame_interval);
	if (interval > 0)
		s.frame_interval = interval;
	s.video_format = capture["video_format"].toInt(0);
	s.use_custom_audio = capture["use_custom_audio"].toBool(false);
	s.audio_device_id = capture["audio_device_id"].toString();

	s.monitor_id = audio["monitor_id"].toString(s.monitor_id);
	s.monitor_name = audio["monitor_name"].toString(s.monitor_name);
	s.volume_percent = std::clamp(audio["volume_percent"].toInt(100), 0, 100);
	s.muted = audio["muted"].toBool(false);

	s.keep_aspect = view["keep_aspect"].toBool(true);
	s.always_on_top = view["always_on_top"].toBool(false);
	s.show_status_bar = view["show_status_bar"].toBool(true);
	s.window_geometry = QByteArray::fromBase64(view["window_geometry"].toString().toLatin1());
	return s;
}

LoadResult LoadSettings(const QString &path, Settings *out)
{
	*out = Settings{};
	QFile file(path);
	if (!file.exists())
		return LoadResult::Missing;

	QJsonDocument doc;
	bool ok = false;
	if (file.open(QIODevice::ReadOnly)) {
		QJsonParseError error;
		doc = QJsonDocument::fromJson(file.readAll(), &error);
		ok = error.error == QJsonParseError::NoError && doc.isObject();
		file.close();
	}
	if (!ok) {
		const QString bad = QFileInfo(path).dir().filePath(QStringLiteral("settings.bad.json"));
		QFile::remove(bad);
		QFile::rename(path, bad);
		return LoadResult::Bad;
	}
	*out = FromJson(doc.object());
	return LoadResult::Loaded;
}

bool SaveSettings(const QString &path, const Settings &settings)
{
	if (!QDir().mkpath(QFileInfo(path).path()))
		return false;
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	file.write(QJsonDocument(ToJson(settings)).toJson());
	return file.commit();
}

} // namespace yavcu
```

- [ ] **Step 5: Run the build and tests to verify they pass**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: `100% tests passed`, `Build and tests complete.` The verbose run shows `31 tests, 0 failures`.

- [ ] **Step 6: Commit**

```bash
git add src/core/settings.h src/core/settings.cpp src/CMakeLists.txt tests/CMakeLists.txt tests/test_settings.cpp
git commit -m "Add settings load and save with tests"
```

---

### Task 5: Engine

The libobs wrapper: start and stop, log file, capture device lists, the capture source, sound monitoring, and a synthetic test source. Checked by `yavcu_engine_check`, which needs `dist/` but no capture card.

**Files:**
- Create: `src/engine/obs_log.h`, `src/engine/obs_log.cpp`
- Create: `src/engine/test_pattern.h`, `src/engine/test_pattern.cpp`
- Create: `src/engine/engine.h`, `src/engine/engine.cpp`
- Modify: `src/CMakeLists.txt` (add library `yavcu_engine`)
- Modify: `tests/CMakeLists.txt` (add `yavcu_engine_check`, ctest name `engine`)
- Test: `tests/engine_check.cpp`

**Interfaces:**
- Consumes: `OBS::libobs`; `yavcu_core`; `yavcu_common`, `YAVCU_DIST`.
- Produces (namespace `yavcu`, `#include "engine/engine.h"`; the header includes no OBS header):

```cpp
struct ListItem {
	std::string label;
	std::string value;     // for text lists
	int64_t int_value = 0; // for number lists
	bool disabled = false;
};

struct CaptureConfig {
	std::string device_id;  // win-dshow device id
	std::string resolution; // "1920x1080"; empty = device default
	int64_t frame_interval = 333333; // 100 ns units
	int video_format = 0;            // DShow::VideoFormat; 0 = any
	bool use_custom_audio = false;
	std::string audio_device_id;
};

struct CaptureOptions {
	std::vector<ListItem> devices;         // value = device id
	std::vector<ListItem> resolutions;     // value = "WxH"
	std::vector<ListItem> frame_intervals; // int_value = interval in 100 ns units, always > 0
	std::vector<ListItem> video_formats;   // int_value = DShow::VideoFormat
	std::vector<ListItem> audio_devices;   // value = audio device id
};

struct AudioDevice {
	std::string name;
	std::string id;
};

class Engine {
public:
	Engine();
	~Engine();
	// The working directory must be dist\bin\64bit. Returns false and sets *error on failure.
	bool start(const std::string &log_path, std::string *error);
	void stop();
	bool running() const;

	// The lists that are valid for a partly chosen configuration.
	CaptureOptions captureOptions(const CaptureConfig &partial) const;
	void setCapture(const CaptureConfig &config); // creates or updates the capture source
	void setTestPattern(uint32_t width, uint32_t height, uint32_t fps); // synthetic source instead
	void clearCapture();
	bool hasSource() const;
	bool sourceSize(uint32_t *width, uint32_t *height) const; // false until frames arrive
	void setCanvasSize(uint32_t width, uint32_t height);

	std::vector<AudioDevice> monitorDevices() const;
	void setMonitorDevice(const std::string &name, const std::string &id);
	void setVolume(int percent); // 0..100
	void setMuted(bool muted);

private:
	struct Impl;
	std::unique_ptr<Impl> d;
};
```

  Also `void RegisterTestPattern();` (`engine/test_pattern.h`): registers source type `yavcu_test_pattern` (settings `width`, `height`, `fps`). Its picture is a background of B=64, G=128, R=192 with a white bar 40 pixels wide that moves 8 pixels per frame in the lower half only.
  Also `bool OpenLog(const std::string &path); void CloseLog();` (`engine/obs_log.h`).

- [ ] **Step 1: Write the failing check**

`tests/engine_check.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Starts the engine from dist\bin\64bit and checks it without a capture card.
#include <windows.h>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "engine/engine.h"

static int g_failures = 0;

static void Check(bool ok, const char *what)
{
	std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		++g_failures;
}

static bool WaitFor(const std::function<bool()> &done, DWORD timeout_ms)
{
	const DWORD start = GetTickCount();
	while (GetTickCount() - start < timeout_ms) {
		if (done())
			return true;
		Sleep(20);
	}
	return done();
}

int main()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());

	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	const std::string log_path = std::string(temp) + "yavcu-engine-check.log";

	yavcu::Engine engine;
	std::string error;
	const bool started = engine.start(log_path, &error);
	if (!started)
		std::printf("start error: %s\n", error.c_str());
	Check(started, "engine starts");
	if (!started)
		return 1;
	Check(engine.running(), "engine reports running");

	const yavcu::CaptureOptions options = engine.captureOptions({});
	std::printf("capture devices: %zu\n", options.devices.size());
	for (const yavcu::ListItem &d : options.devices)
		std::printf("  %s\n", d.label.c_str());
	if (!options.devices.empty()) {
		yavcu::CaptureConfig partial;
		partial.device_id = options.devices[0].value;
		const yavcu::CaptureOptions detail = engine.captureOptions(partial);
		std::printf("first device: %zu resolutions, %zu rates, %zu formats\n", detail.resolutions.size(),
			    detail.frame_intervals.size(), detail.video_formats.size());
		bool positive = true;
		for (const yavcu::ListItem &r : detail.frame_intervals)
			positive = positive && r.int_value > 0;
		Check(positive, "every listed frame interval is greater than zero");
	}

	const std::vector<yavcu::AudioDevice> monitors = engine.monitorDevices();
	std::printf("sound output devices: %zu\n", monitors.size());
	Check(!monitors.empty(), "at least one sound output device is listed");

	Check(!engine.hasSource(), "no source before one is set");
	engine.setTestPattern(640, 360, 30);
	Check(engine.hasSource(), "the test pattern becomes the source");
	uint32_t w = 0, h = 0;
	const bool sized = WaitFor([&] { return engine.sourceSize(&w, &h); }, 3000);
	Check(sized && w == 640 && h == 360, "the test pattern reports 640x360 within 3 seconds");
	engine.setCanvasSize(640, 360);
	engine.setVolume(50);
	engine.setMuted(true);
	engine.setMuted(false);

	engine.clearCapture();
	Check(!engine.hasSource(), "no source after clearCapture");
	engine.stop();
	Check(!engine.running(), "engine stops");

	std::printf(g_failures ? "RESULT: FAIL\n" : "RESULT: PASS\n");
	return g_failures ? 1 : 0;
}
```

- [ ] **Step 2: Add the targets and verify the build fails**

Append to `src/CMakeLists.txt`:

```cmake
add_library(yavcu_engine STATIC
  engine/obs_log.h engine/obs_log.cpp
  engine/test_pattern.h engine/test_pattern.cpp
  engine/engine.h engine/engine.cpp)
target_link_libraries(yavcu_engine PUBLIC yavcu_core PRIVATE OBS::libobs d3d11 dxgi)
yavcu_common(yavcu_engine)
```

Append to `tests/CMakeLists.txt`:

```cmake
add_executable(yavcu_engine_check engine_check.cpp)
target_link_libraries(yavcu_engine_check PRIVATE yavcu_engine)
yavcu_common(yavcu_engine_check)
set_target_properties(yavcu_engine_check PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${YAVCU_DIST}/bin/64bit")
add_test(NAME engine COMMAND yavcu_engine_check WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
```

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: FAIL with `Cannot find source file: engine/obs_log.h` (or the matching compile error).

- [ ] **Step 3: Write the log files**

`src/engine/obs_log.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

// Opens (and truncates) the log file at a UTF-8 path and routes libobs's log
// lines of level info and above into it. Safe to call before obs_startup.
bool OpenLog(const std::string &path);
void CloseLog();

} // namespace yavcu
```

`src/engine/obs_log.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/obs_log.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <util/base.h>

namespace yavcu {

static std::mutex g_log_mutex;
static FILE *g_log = nullptr;

static void LogHandler(int level, const char *format, va_list args, void *)
{
	if (level > LOG_INFO)
		return;
	char line[4096];
	vsnprintf(line, sizeof(line), format, args);
	const char *tag = level <= LOG_ERROR ? "error" : level <= LOG_WARNING ? "warning" : "info";
	SYSTEMTIME t;
	GetLocalTime(&t);
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (!g_log)
		return;
	fprintf(g_log, "%02d:%02d:%02d.%03d %s: %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, tag, line);
	fflush(g_log);
}

bool OpenLog(const std::string &path)
{
	wchar_t wide[1024];
	if (!MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide, 1024))
		return false;
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (g_log)
		fclose(g_log);
	g_log = _wfsopen(wide, L"w", _SH_DENYWR);
	base_set_log_handler(LogHandler, nullptr);
	return g_log != nullptr;
}

void CloseLog()
{
	base_set_log_handler(nullptr, nullptr);
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (g_log) {
		fclose(g_log);
		g_log = nullptr;
	}
}

} // namespace yavcu
```

- [ ] **Step 4: Write the test pattern source**

`src/engine/test_pattern.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// Registers the source type "yavcu_test_pattern" with libobs. Call after
// obs_startup. Settings: width, height, fps.
void RegisterTestPattern();

} // namespace yavcu
```

`src/engine/test_pattern.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/test_pattern.h"
#include <atomic>
#include <thread>
#include <vector>
#include <obs.h>
#include <util/platform.h>

namespace yavcu {
namespace {

struct TestPattern {
	obs_source_t *source = nullptr;
	std::thread thread;
	std::atomic<bool> stop{false};
	uint32_t width = 640;
	uint32_t height = 360;
	uint32_t fps = 30;
};

void Run(TestPattern *tp)
{
	std::vector<uint8_t> pixels((size_t)tp->width * tp->height * 4);
	const uint64_t interval = 1'000'000'000ull / tp->fps;
	uint64_t next = os_gettime_ns();
	uint32_t n = 0;
	while (!tp->stop) {
		const uint32_t bar = (n * 8) % tp->width;
		for (uint32_t y = 0; y < tp->height; ++y) {
			uint8_t *row = pixels.data() + (size_t)y * tp->width * 4;
			for (uint32_t x = 0; x < tp->width; ++x) {
				const bool white = y >= tp->height / 2 && x >= bar && x < bar + 40;
				row[x * 4 + 0] = white ? 255 : 64;  // blue
				row[x * 4 + 1] = white ? 255 : 128; // green
				row[x * 4 + 2] = white ? 255 : 192; // red
				row[x * 4 + 3] = 255;
			}
		}
		obs_source_frame frame = {};
		frame.data[0] = pixels.data();
		frame.linesize[0] = tp->width * 4;
		frame.width = tp->width;
		frame.height = tp->height;
		frame.format = VIDEO_FORMAT_BGRA;
		frame.full_range = true;
		frame.timestamp = os_gettime_ns();
		obs_source_output_video(tp->source, &frame);
		++n;
		next += interval;
		os_sleepto_ns(next);
	}
}

const char *GetName(void *)
{
	return "YAVCU test pattern";
}

void GetDefaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "width", 640);
	obs_data_set_default_int(settings, "height", 360);
	obs_data_set_default_int(settings, "fps", 30);
}

void *Create(obs_data_t *settings, obs_source_t *source)
{
	TestPattern *tp = new TestPattern;
	tp->source = source;
	tp->width = (uint32_t)obs_data_get_int(settings, "width");
	tp->height = (uint32_t)obs_data_get_int(settings, "height");
	tp->fps = (uint32_t)obs_data_get_int(settings, "fps");
	if (!tp->width || !tp->height || !tp->fps) {
		tp->width = 640;
		tp->height = 360;
		tp->fps = 30;
	}
	tp->thread = std::thread(Run, tp);
	return tp;
}

void Destroy(void *data)
{
	TestPattern *tp = static_cast<TestPattern *>(data);
	tp->stop = true;
	if (tp->thread.joinable())
		tp->thread.join();
	delete tp;
}

} // namespace

void RegisterTestPattern()
{
	obs_source_info info = {};
	info.id = "yavcu_test_pattern";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_CAP_DISABLED;
	info.get_name = GetName;
	info.get_defaults = GetDefaults;
	info.create = Create;
	info.destroy = Destroy;
	obs_register_source(&info);
}

} // namespace yavcu
```

- [ ] **Step 5: Write `src/engine/engine.h`**

The file holds exactly the declarations shown under **Interfaces**, inside `namespace yavcu`, after:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
```

- [ ] **Step 6: Write `src/engine/engine.cpp`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/engine.h"
#include "engine/obs_log.h"
#include "engine/test_pattern.h"
#include <algorithm>
#include <obs.h>
#include <util/bmem.h>

namespace yavcu {
namespace {

int ResetVideo(uint32_t width, uint32_t height)
{
	obs_video_info ovi = {};
	ovi.graphics_module = "libobs-d3d11";
	ovi.fps_num = 120; // a new capture frame waits at most about 8 ms for the next tick
	ovi.fps_den = 1;
	ovi.base_width = width;
	ovi.base_height = height;
	ovi.output_width = width;
	ovi.output_height = height;
	ovi.output_format = VIDEO_FORMAT_BGRA;
	ovi.adapter = 0;
	ovi.gpu_conversion = true;
	ovi.colorspace = VIDEO_CS_SRGB;
	ovi.range = VIDEO_RANGE_FULL;
	ovi.scale_type = OBS_SCALE_BILINEAR;
	return obs_reset_video(&ovi);
}

const char *VideoErrorText(int code)
{
	switch (code) {
	case OBS_VIDEO_NOT_SUPPORTED:
		return "the graphics card does not support Direct3D 11";
	case OBS_VIDEO_INVALID_PARAM:
		return "the video settings are invalid";
	case OBS_VIDEO_CURRENTLY_ACTIVE:
		return "video is in use";
	case OBS_VIDEO_MODULE_NOT_FOUND:
		return "libobs-d3d11.dll was not found";
	default:
		return "the renderer failed to start";
	}
}

std::vector<ListItem> ReadList(obs_properties_t *props, const char *name)
{
	std::vector<ListItem> out;
	obs_property_t *p = obs_properties_get(props, name);
	if (!p)
		return out;
	const bool is_int = obs_property_list_format(p) == OBS_COMBO_FORMAT_INT;
	const size_t count = obs_property_list_item_count(p);
	for (size_t i = 0; i < count; ++i) {
		ListItem item;
		const char *label = obs_property_list_item_name(p, i);
		item.label = label ? label : "";
		if (is_int) {
			item.int_value = obs_property_list_item_int(p, i);
		} else {
			const char *value = obs_property_list_item_string(p, i);
			item.value = value ? value : "";
		}
		item.disabled = obs_property_list_item_disabled(p, i);
		out.push_back(std::move(item));
	}
	return out;
}

obs_data_t *DshowSettings(const CaptureConfig &config)
{
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "video_device_id", config.device_id.c_str());
	obs_data_set_int(s, "res_type", config.resolution.empty() ? 0 : 1);
	obs_data_set_string(s, "resolution", config.resolution.c_str());
	obs_data_set_int(s, "frame_interval", config.frame_interval);
	obs_data_set_int(s, "video_format", config.video_format);
	obs_data_set_int(s, "buffering", 2);         // off: always the newest frame
	obs_data_set_int(s, "audio_output_mode", 0); // capture the audio into libobs
	obs_data_set_bool(s, "use_custom_audio_device", config.use_custom_audio);
	obs_data_set_string(s, "audio_device_id", config.audio_device_id.c_str());
	obs_data_set_bool(s, "deactivate_when_not_showing", false);
	obs_data_set_bool(s, "active", true);
	return s;
}

bool CollectAudioDevice(void *data, const char *name, const char *id)
{
	static_cast<std::vector<AudioDevice> *>(data)->push_back({name ? name : "", id ? id : ""});
	return true;
}

} // namespace

struct Engine::Impl {
	bool running = false;
	obs_source_t *source = nullptr;
	bool source_is_capture = false;
	uint32_t canvas_w = 1920;
	uint32_t canvas_h = 1080;
	int volume = 100;
	bool muted = false;

	void applyAudio()
	{
		if (!source)
			return;
		obs_source_set_audio_mixers(source, 0); // sound device only, no output mix
		obs_source_set_volume(source, (float)volume / 100.0f);
		// The monitor ignores the source's mute flag, so mute switches monitoring off.
		obs_source_set_monitoring_enabled(source, !muted);
	}

	void setSource(obs_source_t *new_source, bool is_capture)
	{
		clearSource();
		source = new_source;
		source_is_capture = is_capture;
		obs_set_output_source(0, source);
		applyAudio();
	}

	void clearSource()
	{
		if (!source)
			return;
		obs_set_output_source(0, nullptr);
		obs_source_release(source);
		source = nullptr;
		source_is_capture = false;
	}
};

Engine::Engine() : d(std::make_unique<Impl>()) {}

Engine::~Engine()
{
	stop();
}

bool Engine::start(const std::string &log_path, std::string *error)
{
	if (d->running)
		return true;
	OpenLog(log_path);
	auto fail = [&](const std::string &message, bool shutdown) {
		if (shutdown)
			obs_shutdown();
		CloseLog();
		if (error)
			*error = message;
		return false;
	};

	if (!obs_startup("en-US", nullptr, nullptr))
		return fail("The OBS engine failed to start.", false);

	obs_audio_info2 ai = {};
	ai.samples_per_sec = 48000;
	ai.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio2(&ai))
		return fail("The OBS engine could not start audio.", true);

	const int video = ResetVideo(d->canvas_w, d->canvas_h);
	if (video != OBS_VIDEO_SUCCESS)
		return fail(std::string("The OBS engine could not start video: ") + VideoErrorText(video) + ".", true);

	if (!obs_load_core_modules())
		return fail("The OBS core plugins failed to load. Is the program running from dist\\bin\\64bit?", true);
	obs_post_load_modules();
	RegisterTestPattern();

	blog(LOG_INFO, "YAVCU engine started, libobs %s", obs_get_version_string());
	d->running = true;
	return true;
}

void Engine::stop()
{
	if (!d->running)
		return;
	d->clearSource();
	obs_shutdown();
	blog(LOG_INFO, "Number of memory leaks: %ld", bnum_allocs());
	CloseLog();
	d->running = false;
}

bool Engine::running() const
{
	return d->running;
}

CaptureOptions Engine::captureOptions(const CaptureConfig &partial) const
{
	CaptureOptions out;
	if (!d->running)
		return out;
	obs_properties_t *props = obs_get_source_properties("dshow_input");
	if (!props)
		return out;
	obs_data_t *settings = DshowSettings(partial);
	obs_data_set_bool(settings, "use_custom_audio_device", true); // so the audio list is filled
	obs_properties_apply_settings(props, settings);

	out.devices = ReadList(props, "video_device_id");
	out.resolutions = ReadList(props, "resolution");
	out.video_formats = ReadList(props, "video_format");
	out.audio_devices = ReadList(props, "audio_device_id");
	for (ListItem &item : ReadList(props, "frame_interval")) {
		if (item.int_value > 0) // drop "match output" (-1) and "highest" (0)
			out.frame_intervals.push_back(std::move(item));
	}

	obs_data_release(settings);
	obs_properties_destroy(props);
	return out;
}

void Engine::setCapture(const CaptureConfig &config)
{
	if (!d->running)
		return;
	obs_data_t *settings = DshowSettings(config);
	if (d->source && d->source_is_capture) {
		obs_source_update(d->source, settings);
	} else {
		obs_source_t *source = obs_source_create("dshow_input", "capture", settings, nullptr);
		if (source)
			d->setSource(source, true);
	}
	obs_data_release(settings);
}

void Engine::setTestPattern(uint32_t width, uint32_t height, uint32_t fps)
{
	if (!d->running)
		return;
	obs_data_t *settings = obs_data_create();
	obs_data_set_int(settings, "width", width);
	obs_data_set_int(settings, "height", height);
	obs_data_set_int(settings, "fps", fps);
	obs_source_t *source = obs_source_create("yavcu_test_pattern", "test pattern", settings, nullptr);
	obs_data_release(settings);
	if (!source)
		return;
	obs_source_set_async_unbuffered(source, true);
	d->setSource(source, false);
}

void Engine::clearCapture()
{
	if (d->running)
		d->clearSource();
}

bool Engine::hasSource() const
{
	return d->source != nullptr;
}

bool Engine::sourceSize(uint32_t *width, uint32_t *height) const
{
	if (!d->source)
		return false;
	const uint32_t w = obs_source_get_width(d->source);
	const uint32_t h = obs_source_get_height(d->source);
	if (!w || !h)
		return false;
	*width = w;
	*height = h;
	return true;
}

void Engine::setCanvasSize(uint32_t width, uint32_t height)
{
	if (!d->running || !width || !height)
		return;
	if (width == d->canvas_w && height == d->canvas_h)
		return;
	if (ResetVideo(width, height) == OBS_VIDEO_SUCCESS) {
		d->canvas_w = width;
		d->canvas_h = height;
	} else {
		blog(LOG_WARNING, "Could not change the canvas to %ux%u", width, height);
	}
}

std::vector<AudioDevice> Engine::monitorDevices() const
{
	std::vector<AudioDevice> out;
	if (d->running)
		obs_enum_audio_monitoring_devices(CollectAudioDevice, &out);
	return out;
}

void Engine::setMonitorDevice(const std::string &name, const std::string &id)
{
	if (d->running)
		obs_set_audio_monitoring_device(name.c_str(), id.c_str());
}

void Engine::setVolume(int percent)
{
	d->volume = std::clamp(percent, 0, 100);
	d->applyAudio();
}

void Engine::setMuted(bool muted)
{
	d->muted = muted;
	d->applyAudio();
}

} // namespace yavcu
```

- [ ] **Step 7: Run the build and tests to verify they pass**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: `100% tests passed, 0 tests failed out of 2`. Then run `& .\dist\bin\64bit\yavcu_engine_check.exe` directly and read its output: every line `[PASS]`, the capture device list includes a name containing `GC573`, `RESULT: PASS`.

If the "sound output device" check fails because the monitoring list has no "Default" entry on this machine, do not weaken the check; print the list and report it.

- [ ] **Step 8: Commit**

```bash
git add src/engine src/CMakeLists.txt tests/CMakeLists.txt tests/engine_check.cpp
git commit -m "Add the libobs engine wrapper with a hardware-free check"
```

---

### Task 6: FrameTap

Detects each new frame of the source and copies the finished picture into a ring of shared Direct3D 11 textures for the output stage.

**Files:**
- Create: `src/engine/frame_tap.h`, `src/engine/frame_tap.cpp`
- Modify: `src/engine/engine.h`, `src/engine/engine.cpp` (own a FrameTap, attach it to every source)
- Modify: `src/CMakeLists.txt` (add the two files to `yavcu_engine`)
- Modify: `tests/engine_check.cpp` (add the frame checks)

**Interfaces:**
- Consumes: `core/frame_message.h` (`FrameMessage`, `RingInfo`, `IFrameSource`, `kRingSlots`), `core/spsc_queue.h`, `core/clock.h` (`NowNs`), the `Engine` from Task 5.
- Produces (namespace `yavcu`, `#include "engine/frame_tap.h"`; the header includes no OBS header):

```cpp
class FrameTap final : public IFrameSource {
public:
	FrameTap();
	~FrameTap() override;

	// IFrameSource (output thread)
	bool pop(FrameMessage *message) override;
	void *frameEvent() const override;
	void withRing(const std::function<void(const RingInfo &)> &fn) override;

	uint64_t handoffs() const; // frames published so far

	// Engine side. `source` is an obs_source_t*.
	void install();   // after obs_startup: registers the filter type and the render callback
	void uninstall(); // before obs_shutdown
	void attachTo(void *source);
	void detach();

	struct Impl; // public only so the file-local libobs callbacks in frame_tap.cpp can name it

private:
	std::unique_ptr<Impl> d;
};
```

  And on `Engine`: `FrameTap &tap();`.

  Behaviour: one `FrameMessage` per new source frame, published after the frame's picture has been copied into `handles[message.slot]` of the ring whose generation is `message.ring_generation` and the GPU has finished the copy. The ring is recreated, with a new generation, whenever the canvas size changes. If the queue is full (the consumer stalled for 15 frames) the frame is not published.

- [ ] **Step 1: Extend the check so it fails**

In `tests/engine_check.cpp`, add `#include "engine/frame_tap.h"` and insert this block directly after the line `engine.setCanvasSize(640, 360);`:

```cpp
	// Frame handoff: about 30 frames a second must arrive, in order, with a usable ring.
	// The check consumes the queue the whole time, as the output stage will; a frame is
	// only published while the queue has room.
	yavcu::FrameTap &tap = engine.tap();
	yavcu::FrameMessage message;
	Sleep(500); // let the canvas change settle
	while (tap.pop(&message)) {
	}
	const uint64_t before = tap.handoffs();
	uint64_t last_serial = 0;
	bool ordered = true, sized_ok = true, slots_ok = true;
	int popped = 0;
	const DWORD loop_start = GetTickCount();
	while (GetTickCount() - loop_start < 2000) {
		while (tap.pop(&message)) {
			ordered = ordered && message.serial > last_serial;
			last_serial = message.serial;
			sized_ok = sized_ok && message.width == 640 && message.height == 360;
			slots_ok = slots_ok && message.slot < yavcu::kRingSlots && message.pickup_ns != 0;
			++popped;
		}
		Sleep(5);
	}
	const uint64_t published = tap.handoffs() - before;
	std::printf("frames published in 2 seconds: %llu, received: %d\n", (unsigned long long)published, popped);
	Check(published >= 50 && published <= 70, "about 60 frames are published in 2 seconds at 30 fps");
	Check(popped >= 50 && ordered, "the messages arrive with rising serial numbers");
	Check(sized_ok, "messages carry the canvas size 640x360");
	Check(slots_ok, "messages carry a valid slot and pickup time");
	Check(WaitForSingleObject(tap.frameEvent(), 1000) == WAIT_OBJECT_0, "the frame event is signalled");
	bool ring_ok = false;
	tap.withRing([&](const yavcu::RingInfo &ring) {
		ring_ok = ring.generation != 0 && ring.width == 640 && ring.height == 360;
		for (void *handle : ring.handles)
			ring_ok = ring_ok && handle != nullptr;
	});
	Check(ring_ok, "the ring has four shared handles at 640x360");
```

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: FAIL to compile: `engine/frame_tap.h: No such file or directory`.

- [ ] **Step 2: Write `src/engine/frame_tap.h`**

The file holds exactly the class shown under **Interfaces**, inside `namespace yavcu`, after:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include "core/frame_message.h"
```

- [ ] **Step 3: Write `src/engine/frame_tap.cpp`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/frame_tap.h"
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <mutex>
#include <obs.h>
#include <graphics/graphics.h>
#include "core/clock.h"
#include "core/spsc_queue.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

struct FrameTap::Impl {
	// Graphics thread only.
	uint64_t seen_serial = 0; // frames picked up from the source
	uint64_t sent_serial = 0; // the last one published
	uint64_t capture_ts = 0;
	uint64_t pickup_ns = 0;
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<ID3D11Query> query;
	std::array<ComPtr<ID3D11Texture2D>, kRingSlots> textures;
	uint32_t next_slot = 0;

	// Shared with the output thread.
	std::mutex ring_mutex;
	RingInfo ring;
	SpscQueue<FrameMessage, 16> queue;
	HANDLE event = nullptr;
	std::atomic<uint64_t> handoffs{0};

	// Owner thread.
	obs_source_t *filter = nullptr;
	obs_source_t *attached = nullptr;
	bool installed = false;

	void closeRing() // caller holds ring_mutex
	{
		for (uint32_t i = 0; i < kRingSlots; ++i) {
			if (ring.handles[i])
				CloseHandle(static_cast<HANDLE>(ring.handles[i]));
			ring.handles[i] = nullptr;
			textures[i].Reset();
		}
		ring.width = 0;
		ring.height = 0;
	}

	void releaseDevice() // graphics context held, or libobs is shutting the device down
	{
		std::lock_guard<std::mutex> lock(ring_mutex);
		closeRing();
		query.Reset();
		context.Reset();
		device.Reset();
	}

	bool ensureDevice()
	{
		if (device)
			return true;
		ID3D11Device *raw = static_cast<ID3D11Device *>(gs_get_device_obj());
		if (!raw)
			return false;
		device = raw;
		device->GetImmediateContext(&context);
		D3D11_QUERY_DESC qd = {D3D11_QUERY_EVENT, 0};
		return SUCCEEDED(device->CreateQuery(&qd, &query));
	}

	bool ensureRing(uint32_t width, uint32_t height)
	{
		if (textures[0] && ring.width == width && ring.height == height)
			return true;
		std::lock_guard<std::mutex> lock(ring_mutex);
		closeRing();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = width;
		td.Height = height;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
		td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED;
		for (uint32_t i = 0; i < kRingSlots; ++i) {
			ComPtr<IDXGIResource1> resource;
			HANDLE handle = nullptr;
			if (FAILED(device->CreateTexture2D(&td, nullptr, &textures[i])) ||
			    FAILED(textures[i].As(&resource)) ||
			    FAILED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr, &handle))) {
				blog(LOG_ERROR, "YAVCU frame tap: could not create shared texture %u (%ux%u)", i, width,
				     height);
				closeRing();
				return false;
			}
			ring.handles[i] = handle;
		}
		ring.width = width;
		ring.height = height;
		++ring.generation;
		next_slot = 0;
		return true;
	}
};

namespace {

FrameTap::Impl *g_tap = nullptr; // one tap per process

const char *TapName(void *)
{
	return "YAVCU frame tap";
}

void *TapCreate(obs_data_t *, obs_source_t *)
{
	return g_tap;
}

void TapDestroy(void *) {}

// Runs on the graphics thread during the tick, once for each newly selected frame.
obs_source_frame *TapFilterVideo(void *data, obs_source_frame *frame)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(data);
	if (d && frame) {
		d->capture_ts = frame->timestamp;
		d->pickup_ns = NowNs();
		++d->seen_serial;
	}
	return frame;
}

// Runs on the graphics thread, inside the graphics context, after the main texture is drawn.
void OnMainRendered(void *param)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(param);
	if (d->seen_serial == d->sent_serial)
		return;
	gs_texture_t *main = obs_get_main_texture();
	if (!main)
		return;
	ID3D11Texture2D *src = static_cast<ID3D11Texture2D *>(gs_texture_get_obj(main));
	if (!src || !d->ensureDevice())
		return;
	D3D11_TEXTURE2D_DESC sd;
	src->GetDesc(&sd);
	if (!d->ensureRing(sd.Width, sd.Height))
		return;

	const uint32_t slot = d->next_slot;
	d->next_slot = (slot + 1) % kRingSlots;
	d->context->CopyResource(d->textures[slot].Get(), src);
	d->context->End(d->query.Get());
	d->context->Flush();
	// Wait until the GPU has finished the copy, so the other device reads a complete frame.
	const uint64_t deadline = NowNs() + 8'000'000ull;
	BOOL done = FALSE;
	while (d->context->GetData(d->query.Get(), &done, sizeof(done), 0) != S_OK || !done) {
		if (NowNs() > deadline)
			break;
		YieldProcessor();
	}

	d->sent_serial = d->seen_serial;
	FrameMessage message;
	message.ring_generation = d->ring.generation;
	message.slot = slot;
	message.width = sd.Width;
	message.height = sd.Height;
	message.serial = d->seen_serial;
	message.capture_ts_ns = d->capture_ts;
	message.pickup_ns = d->pickup_ns;
	if (d->queue.push(message)) {
		++d->handoffs;
		SetEvent(d->event);
	}
}

void OnDeviceLossRelease(void *data)
{
	static_cast<FrameTap::Impl *>(data)->releaseDevice();
}

void OnDeviceLossRebuild(void *, void *) {} // the device is fetched again on the next frame

} // namespace

FrameTap::FrameTap() : d(std::make_unique<Impl>())
{
	d->event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

FrameTap::~FrameTap()
{
	uninstall();
	CloseHandle(d->event);
}

bool FrameTap::pop(FrameMessage *message)
{
	return d->queue.pop(*message);
}

void *FrameTap::frameEvent() const
{
	return d->event;
}

void FrameTap::withRing(const std::function<void(const RingInfo &)> &fn)
{
	std::lock_guard<std::mutex> lock(d->ring_mutex);
	fn(d->ring);
}

uint64_t FrameTap::handoffs() const
{
	return d->handoffs.load();
}

void FrameTap::install()
{
	if (d->installed)
		return;
	g_tap = d.get();

	obs_source_info info = {};
	info.id = "yavcu_frame_tap";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_CAP_DISABLED; // hidden from every list
	info.get_name = TapName;
	info.create = TapCreate;
	info.destroy = TapDestroy;
	info.filter_video = TapFilterVideo;
	obs_register_source(&info);

	d->filter = obs_source_create_private("yavcu_frame_tap", "YAVCU frame tap", nullptr);
	obs_add_main_rendered_callback(OnMainRendered, d.get());

	gs_device_loss loss = {OnDeviceLossRelease, OnDeviceLossRebuild, d.get()};
	obs_enter_graphics();
	gs_register_loss_callbacks(&loss);
	obs_leave_graphics();
	d->installed = true;
}

void FrameTap::uninstall()
{
	if (!d->installed)
		return;
	detach();
	obs_remove_main_rendered_callback(OnMainRendered, d.get());
	obs_enter_graphics();
	gs_unregister_loss_callbacks(d.get());
	d->releaseDevice();
	obs_leave_graphics();
	if (d->filter) {
		obs_source_release(d->filter);
		d->filter = nullptr;
	}
	g_tap = nullptr;
	d->installed = false;
}

void FrameTap::attachTo(void *source)
{
	detach();
	if (!d->filter || !source)
		return;
	d->attached = static_cast<obs_source_t *>(source);
	obs_source_filter_add(d->attached, d->filter);
}

void FrameTap::detach()
{
	if (d->attached && d->filter)
		obs_source_filter_remove(d->attached, d->filter);
	d->attached = nullptr;
}

} // namespace yavcu
```

- [ ] **Step 4: Wire the tap into the Engine**

In `src/engine/engine.h`: add `class FrameTap;` before `class Engine` and this public member after `setMuted`:

```cpp
	FrameTap &tap(); // valid for the lifetime of the Engine
```

In `src/engine/engine.cpp`:

1. Add `#include "engine/frame_tap.h"` after `#include "engine/engine.h"`.
2. In `struct Engine::Impl`, add the member `FrameTap tap;` after `bool muted = false;`.
3. In `Impl::setSource`, add `tap.attachTo(source);` directly before `obs_set_output_source(0, source);`.
4. In `Impl::clearSource`, add `tap.detach();` directly after `obs_set_output_source(0, nullptr);`.
5. In `Engine::start`, add `d->tap.install();` directly after `RegisterTestPattern();`.
6. In `Engine::stop`, add `d->tap.uninstall();` directly after `d->clearSource();`.
7. Add at the end of the namespace:

```cpp
FrameTap &Engine::tap()
{
	return d->tap;
}
```

In `src/CMakeLists.txt`, add `engine/frame_tap.h engine/frame_tap.cpp` to the `yavcu_engine` source list.

- [ ] **Step 5: Run the build and tests to verify they pass**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`, then `& .\dist\bin\64bit\yavcu_engine_check.exe`
Expected: both ctest entries pass; the direct run prints `frames published in 2 seconds:` with a number between 50 and 70 and every line `[PASS]`, ending `RESULT: PASS`.

If "about 60 frames" fails with roughly double the count, the filter callback is being called more than once per frame: print `seen_serial` against the number of test-pattern frames sent and report, do not widen the range.

- [ ] **Step 6: Commit**

```bash
git add src/engine src/CMakeLists.txt tests/engine_check.cpp
git commit -m "Add the frame tap: new-frame detection and a shared texture ring"
```

---

### Task 7: Direct3D 11 presenter, output stage and self-test

The output thread with its own Direct3D 11 device, and `yavcu.exe --selftest`, which runs the whole path (test pattern, engine, frame tap, presenter) and checks the pixels that arrive.

**Files:**
- Create: `src/output/presenter.h`
- Create: `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`
- Create: `src/output/monitor.h`, `src/output/monitor.cpp`
- Create: `src/output/output_stage.h`, `src/output/output_stage.cpp`
- Create: `src/app/main.cpp`, `src/app/selftest.h`, `src/app/selftest.cpp`
- Modify: `src/CMakeLists.txt` (add library `yavcu_output` and executable `yavcu`)
- Modify: `tests/CMakeLists.txt` (add ctest `selftest`)

**Interfaces:**
- Consumes: `IFrameSource`, `RingInfo`, `FrameMessage`, `kRingSlots`, `NowNs`, `FitRect`, `FrameStats`, `StatsSnapshot` (core); `Engine`, `FrameTap` (engine).
- Produces (namespace `yavcu`):

```cpp
// output/presenter.h
struct PresentParams {
	bool keep_aspect = true;
	bool vsync = true;
};

class IPresenter {
public:
	virtual ~IPresenter() = default;
	// (Re)creates the device and the swap chain on the window. May be called again to recover.
	virtual bool init(void *hwnd, std::string *error) = 0;
	virtual bool openRing(const RingInfo &ring, std::string *error) = 0;
	virtual bool acquire(uint32_t slot) = 0; // copies a ring slot into the presenter's own texture
	virtual bool present(const PresentParams &params) = 0; // draws the own texture (or black) and presents
	virtual bool resize(uint32_t width, uint32_t height) = 0; // new back buffer size in pixels
	virtual bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) = 0; // from the own texture
	virtual const char *apiName() const = 0;
};

// output/d3d11_presenter.h
class D3D11Presenter final : public IPresenter { /* implements all of the above; apiName() is "Direct3D 11" */ };

// output/monitor.h
double MonitorRefreshHz(void *hwnd); // 0 when unknown

// output/output_stage.h
class OutputStage {
public:
	OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter);
	~OutputStage();
	bool start(void *hwnd, std::string *error);
	void stop();
	void resize(uint32_t width, uint32_t height);
	void requestRedraw();
	void setKeepAspect(bool keep);
	StatsSnapshot stats() const;
	const char *apiName() const;
	IPresenter &presenter(); // call its methods directly only after stop()
};

// app/selftest.h
int RunSelfTest(const std::string &report_path); // 0 = all checks passed
```

  `yavcu.exe --selftest <report file>` runs the self-test, writes one line per check to the report file and to stdout, and exits with 0 or 1. Without arguments the program exits with code 2 until Task 8 adds the window.

- [ ] **Step 1: Add the targets and the failing self-test**

Append to `src/CMakeLists.txt`:

```cmake
add_library(yavcu_output STATIC
  output/presenter.h
  output/d3d11_presenter.h output/d3d11_presenter.cpp
  output/monitor.h output/monitor.cpp
  output/output_stage.h output/output_stage.cpp)
target_link_libraries(yavcu_output PUBLIC yavcu_core PRIVATE d3d11 dxgi d3dcompiler)
yavcu_common(yavcu_output)

add_executable(yavcu
  app/main.cpp
  app/selftest.h app/selftest.cpp)
target_link_libraries(yavcu PRIVATE yavcu_core yavcu_engine yavcu_output)
# A GUI program whose entry point is the ordinary main().
target_link_options(yavcu PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
yavcu_common(yavcu)
set_target_properties(yavcu PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${YAVCU_DIST}/bin/64bit")
```

Append to `tests/CMakeLists.txt`:

```cmake
add_test(NAME selftest
  COMMAND yavcu --selftest "${CMAKE_BINARY_DIR}/selftest-report.txt"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
```

Write `src/app/selftest.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

// Runs the engine, the frame tap and the Direct3D 11 output with a synthetic
// source for 3 seconds. Writes one line per check to report_path and stdout.
// Returns 0 when every check passed.
int RunSelfTest(const std::string &report_path);

} // namespace yavcu
```

Write `src/app/main.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <cstring>
#include <string>
#include "app/selftest.h"

// libobs resolves ../../core and ../../data/libobs from the working directory.
static void SetWorkingDirectoryToExe()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());
}

int main(int argc, char **argv)
{
	// Resolve the report path before the working directory changes.
	std::string report;
	if (argc >= 3 && std::strcmp(argv[1], "--selftest") == 0) {
		char full[MAX_PATH];
		GetFullPathNameA(argv[2], MAX_PATH, full, nullptr);
		report = full;
	}
	SetWorkingDirectoryToExe();
	if (!report.empty())
		return yavcu::RunSelfTest(report);
	return 2;
}
```

Write `src/app/selftest.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include "core/clock.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/d3d11_presenter.h"
#include "output/monitor.h"
#include "output/output_stage.h"

namespace yavcu {
namespace {

FILE *g_report = nullptr;
int g_failures = 0;

void Line(const char *text)
{
	std::printf("%s\n", text);
	if (g_report) {
		std::fprintf(g_report, "%s\n", text);
		std::fflush(g_report);
	}
}

void Check(bool ok, const char *what)
{
	char line[512];
	std::snprintf(line, sizeof(line), "[%s] %s", ok ? "PASS" : "FAIL", what);
	Line(line);
	if (!ok)
		++g_failures;
}

void PumpFor(DWORD ms)
{
	const DWORD start = GetTickCount();
	while (GetTickCount() - start < ms) {
		MSG msg;
		while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
		Sleep(5);
	}
}

bool Near(int value, int target)
{
	return std::abs(value - target) <= 3;
}

} // namespace

int RunSelfTest(const std::string &report_path)
{
	g_failures = 0;
	fopen_s(&g_report, report_path.c_str(), "w");

	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	Engine engine;
	std::string error;
	const bool started = engine.start(std::string(temp) + "yavcu-selftest.log", &error);
	if (!started)
		Line(("engine error: " + error).c_str());
	Check(started, "engine starts");
	if (!started) {
		Line("RESULT: FAIL");
		if (g_report)
			std::fclose(g_report);
		return 1;
	}

	WNDCLASSW wc = {};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"YavcuSelfTest";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"YAVCU self-test", WS_POPUP, 60, 60, 640, 360, nullptr,
				    nullptr, wc.hInstance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);

	char line[256];
	std::snprintf(line, sizeof(line), "monitor refresh rate: %.0f Hz", MonitorRefreshHz(hwnd));
	Line(line);

	OutputStage stage(engine.tap(), std::make_unique<D3D11Presenter>());
	const bool stage_ok = stage.start(hwnd, &error);
	if (!stage_ok)
		Line(("output error: " + error).c_str());
	Check(stage_ok, "Direct3D 11 output starts");

	engine.setTestPattern(640, 360, 30);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !engine.sourceSize(&w, &h); ++i)
		PumpFor(20);
	Check(w == 640 && h == 360, "the test pattern reports 640x360");
	engine.setCanvasSize(640, 360);
	PumpFor(500); // settle after the canvas change

	const uint64_t handoffs_before = engine.tap().handoffs();
	const StatsSnapshot before = stage.stats();
	PumpFor(3000);
	const uint64_t handoffs = engine.tap().handoffs() - handoffs_before;
	const StatsSnapshot after = stage.stats(); // read before stop
	const uint64_t presented = after.presented - before.presented;
	const uint64_t dropped = after.dropped - before.dropped;

	std::snprintf(line, sizeof(line),
		      "3 seconds: %llu frames handed off, %llu presented, %llu dropped, %.1f fps, jitter %.2f ms, delay %.2f ms",
		      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)dropped,
		      after.fps, after.jitter_ms, after.delay_ms);
	Line(line);
	Check(handoffs >= 80 && handoffs <= 100, "about 90 frames are handed off in 3 seconds");
	Check(presented >= 75, "at least 75 frames are presented in 3 seconds");
	Check(dropped <= 5, "at most 5 frames are dropped");
	Check(after.delay_ms < 50.0, "the mean delay from pickup to present is under 50 ms");

	stage.stop();
	uint8_t bgra[4] = {0, 0, 0, 0};
	const bool read = stage.presenter().readPixel(8, 8, bgra);
	std::snprintf(line, sizeof(line), "pixel (8,8): B=%d G=%d R=%d", bgra[0], bgra[1], bgra[2]);
	Line(line);
	Check(read && Near(bgra[0], 64) && Near(bgra[1], 128) && Near(bgra[2], 192),
	      "the presented picture has the pattern's background colour (B 64, G 128, R 192)");

	engine.clearCapture();
	engine.stop();
	DestroyWindow(hwnd);

	Line(g_failures ? "RESULT: FAIL" : "RESULT: PASS");
	if (g_report)
		std::fclose(g_report);
	g_report = nullptr;
	return g_failures ? 1 : 0;
}

} // namespace yavcu
```

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: FAIL with `Cannot find source file: output/presenter.h` (or the matching compile error).

- [ ] **Step 2: Write `src/output/presenter.h`**

The file holds exactly `PresentParams` and `IPresenter` as shown under **Interfaces**, inside `namespace yavcu`, after:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include "core/frame_message.h"
```

- [ ] **Step 3: Write the monitor helper**

`src/output/monitor.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// Refresh rate of the monitor the window is mostly on; 0 when unknown.
double MonitorRefreshHz(void *hwnd);

} // namespace yavcu
```

`src/output/monitor.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/monitor.h"
#include <windows.h>

namespace yavcu {

double MonitorRefreshHz(void *hwnd)
{
	HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(hwnd), MONITOR_DEFAULTTONEAREST);
	MONITORINFOEXW info = {};
	info.cbSize = sizeof(info);
	if (!monitor || !GetMonitorInfoW(monitor, &info))
		return 0.0;
	DEVMODEW mode = {};
	mode.dmSize = sizeof(mode);
	if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode))
		return 0.0;
	return mode.dmDisplayFrequency > 1 ? (double)mode.dmDisplayFrequency : 0.0;
}

} // namespace yavcu
```

- [ ] **Step 4: Write the Direct3D 11 presenter**

`src/output/d3d11_presenter.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <array>
#include "output/presenter.h"

namespace yavcu {

class D3D11Presenter final : public IPresenter {
public:
	bool init(void *hwnd, std::string *error) override;
	bool openRing(const RingInfo &ring, std::string *error) override;
	bool acquire(uint32_t slot) override;
	bool present(const PresentParams &params) override;
	bool resize(uint32_t width, uint32_t height) override;
	bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) override;
	const char *apiName() const override { return "Direct3D 11"; }

private:
	void releaseAll();
	bool createTarget();

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_;
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
	Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> ps_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, kRingSlots> ring_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> frame_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> frame_view_;
	uint32_t frame_w_ = 0;
	uint32_t frame_h_ = 0;
	uint32_t back_w_ = 0;
	uint32_t back_h_ = 0;
	bool have_frame_ = false;
	bool tearing_ = false;
	UINT swap_flags_ = 0;
};

} // namespace yavcu
```

`src/output/d3d11_presenter.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d11_presenter.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "core/geometry.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {
namespace {

// One triangle that covers the viewport; the picture is sampled with bilinear filtering.
const char kShader[] = R"(
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut vs(uint id : SV_VertexID)
{
	VSOut o;
	o.uv = float2((id << 1) & 2, id & 2);
	o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
Texture2D tex : register(t0);
SamplerState smp : register(s0);
float4 ps(VSOut i) : SV_Target { return float4(tex.Sample(smp, i.uv).rgb, 1); }
)";

bool Fail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

} // namespace

void D3D11Presenter::releaseAll()
{
	if (context_)
		context_->ClearState();
	target_.Reset();
	frame_view_.Reset();
	frame_.Reset();
	for (auto &t : ring_)
		t.Reset();
	sampler_.Reset();
	ps_.Reset();
	vs_.Reset();
	swap_.Reset();
	context_.Reset();
	device1_.Reset();
	device_.Reset();
	frame_w_ = frame_h_ = back_w_ = back_h_ = 0;
	have_frame_ = false;
}

bool D3D11Presenter::init(void *hwnd_ptr, std::string *error)
{
	releaseAll();
	HWND hwnd = static_cast<HWND>(hwnd_ptr);

	ComPtr<IDXGIFactory2> factory;
	HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
	if (FAILED(hr))
		return Fail(error, "Could not create the DXGI factory", hr);
	// libobs renders on adapter 0; shared textures need the same adapter.
	ComPtr<IDXGIAdapter1> adapter;
	hr = factory->EnumAdapters1(0, &adapter);
	if (FAILED(hr))
		return Fail(error, "No graphics adapter was found", hr);

	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
			       2, D3D11_SDK_VERSION, &device_, nullptr, &context_);
	if (FAILED(hr))
		return Fail(error, "Could not create the Direct3D 11 device", hr);
	hr = device_.As(&device1_);
	if (FAILED(hr))
		return Fail(error, "Direct3D 11.1 is not available", hr);

	ComPtr<IDXGIFactory5> factory5;
	BOOL allow_tearing = FALSE;
	if (SUCCEEDED(factory.As(&factory5)) &&
	    SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing,
						    sizeof(allow_tearing))))
		tearing_ = allow_tearing != FALSE;
	swap_flags_ = tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

	RECT rc = {};
	GetClientRect(hwnd, &rc);
	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = (UINT)std::max<LONG>(rc.right - rc.left, 8);
	sd.Height = (UINT)std::max<LONG>(rc.bottom - rc.top, 8);
	sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = 2;
	sd.Scaling = DXGI_SCALING_STRETCH;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	sd.Flags = swap_flags_;
	hr = factory->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd, nullptr, nullptr, &swap_);
	if (FAILED(hr))
		return Fail(error, "Could not create the swap chain", hr);
	factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

	ComPtr<ID3DBlob> vs_blob, ps_blob, messages;
	hr = D3DCompile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs_blob,
			&messages);
	if (FAILED(hr))
		return Fail(error, "Could not compile the vertex shader", hr);
	hr = D3DCompile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps_blob,
			&messages);
	if (FAILED(hr))
		return Fail(error, "Could not compile the pixel shader", hr);
	device_->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs_);
	device_->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps_);

	D3D11_SAMPLER_DESC smp = {};
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	smp.MaxLOD = D3D11_FLOAT32_MAX;
	device_->CreateSamplerState(&smp, &sampler_);

	if (!createTarget())
		return Fail(error, "Could not create the render target", E_FAIL);
	return true;
}

bool D3D11Presenter::createTarget()
{
	ComPtr<ID3D11Texture2D> back;
	if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&back))))
		return false;
	D3D11_TEXTURE2D_DESC desc;
	back->GetDesc(&desc);
	back_w_ = desc.Width;
	back_h_ = desc.Height;
	return SUCCEEDED(device_->CreateRenderTargetView(back.Get(), nullptr, &target_));
}

bool D3D11Presenter::openRing(const RingInfo &ring, std::string *error)
{
	if (!device1_)
		return false;
	for (auto &t : ring_)
		t.Reset();
	for (uint32_t i = 0; i < kRingSlots; ++i) {
		const HRESULT hr =
			device1_->OpenSharedResource1(static_cast<HANDLE>(ring.handles[i]), IID_PPV_ARGS(&ring_[i]));
		if (FAILED(hr))
			return Fail(error, "Could not open a shared frame texture", hr);
	}
	if (!frame_ || frame_w_ != ring.width || frame_h_ != ring.height) {
		frame_view_.Reset();
		frame_.Reset();
		have_frame_ = false;
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = ring.width;
		td.Height = ring.height;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		HRESULT hr = device_->CreateTexture2D(&td, nullptr, &frame_);
		if (FAILED(hr))
			return Fail(error, "Could not create the frame texture", hr);
		hr = device_->CreateShaderResourceView(frame_.Get(), nullptr, &frame_view_);
		if (FAILED(hr))
			return Fail(error, "Could not create the frame texture view", hr);
		frame_w_ = ring.width;
		frame_h_ = ring.height;
	}
	return true;
}

bool D3D11Presenter::acquire(uint32_t slot)
{
	if (slot >= kRingSlots || !ring_[slot] || !frame_)
		return false;
	context_->CopyResource(frame_.Get(), ring_[slot].Get());
	have_frame_ = true;
	return true;
}

bool D3D11Presenter::present(const PresentParams &params)
{
	if (!swap_)
		return false;
	if (!target_ && !createTarget())
		return false;
	const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	context_->OMSetRenderTargets(1, target_.GetAddressOf(), nullptr);
	context_->ClearRenderTargetView(target_.Get(), black);
	if (have_frame_) {
		const Rect r = FitRect((int)frame_w_, (int)frame_h_, (int)back_w_, (int)back_h_, params.keep_aspect);
		if (r.w > 0 && r.h > 0) {
			D3D11_VIEWPORT vp = {(float)r.x, (float)r.y, (float)r.w, (float)r.h, 0.0f, 1.0f};
			context_->RSSetViewports(1, &vp);
			context_->IASetInputLayout(nullptr);
			context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			context_->VSSetShader(vs_.Get(), nullptr, 0);
			context_->PSSetShader(ps_.Get(), nullptr, 0);
			context_->PSSetShaderResources(0, 1, frame_view_.GetAddressOf());
			context_->PSSetSamplers(0, 1, sampler_.GetAddressOf());
			context_->Draw(3, 0);
		}
	}
	const bool tear = !params.vsync && tearing_;
	const HRESULT hr = swap_->Present(params.vsync ? 1 : 0, tear ? DXGI_PRESENT_ALLOW_TEARING : 0);
	return SUCCEEDED(hr);
}

bool D3D11Presenter::resize(uint32_t width, uint32_t height)
{
	if (!swap_)
		return false;
	if (!width || !height)
		return true;
	context_->OMSetRenderTargets(0, nullptr, nullptr);
	target_.Reset();
	if (FAILED(swap_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_flags_)))
		return false;
	return createTarget();
}

bool D3D11Presenter::readPixel(uint32_t x, uint32_t y, uint8_t bgra[4])
{
	if (!frame_ || !have_frame_ || x >= frame_w_ || y >= frame_h_)
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = 1;
	td.Height = 1;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging)))
		return false;
	const D3D11_BOX box = {x, y, 0, x + 1, y + 1, 1};
	context_->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, frame_.Get(), 0, &box);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	std::memcpy(bgra, mapped.pData, 4);
	context_->Unmap(staging.Get(), 0);
	return true;
}

} // namespace yavcu
```

- [ ] **Step 5: Write the output stage**

`src/output/output_stage.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "core/frame_message.h"
#include "core/frame_stats.h"
#include "output/presenter.h"

namespace yavcu {

// Owns the output thread: waits for frames, copies each one out of the shared
// ring and presents it. All presenter calls happen on that thread while it runs.
class OutputStage {
public:
	OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter);
	~OutputStage();

	bool start(void *hwnd, std::string *error);
	void stop();

	void resize(uint32_t width, uint32_t height); // new picture area in pixels
	void requestRedraw();
	void setKeepAspect(bool keep);

	StatsSnapshot stats() const;
	const char *apiName() const { return presenter_->apiName(); }
	IPresenter &presenter() { return *presenter_; } // direct calls only after stop()

private:
	void run();

	IFrameSource &source_;
	std::unique_ptr<IPresenter> presenter_;
	std::thread thread_;
	void *hwnd_ = nullptr;
	void *wake_ = nullptr; // auto-reset event: resize, redraw, stop
	std::atomic<bool> running_{false};
	std::atomic<bool> redraw_{false};
	std::atomic<bool> keep_aspect_{true};
	std::atomic<uint64_t> pending_size_{0}; // (width << 32) | height; 0 = none
	mutable std::mutex stats_mutex_;
	FrameStats stats_;
	uint32_t opened_generation_ = 0;
};

} // namespace yavcu
```

`src/output/output_stage.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/output_stage.h"
#include <windows.h>
#include "core/clock.h"

namespace yavcu {

OutputStage::OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter)
	: source_(source), presenter_(std::move(presenter))
{
	wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

OutputStage::~OutputStage()
{
	stop();
	CloseHandle(static_cast<HANDLE>(wake_));
}

bool OutputStage::start(void *hwnd, std::string *error)
{
	if (running_)
		return true;
	hwnd_ = hwnd;
	if (!presenter_->init(hwnd, error))
		return false;
	opened_generation_ = 0;
	running_ = true;
	thread_ = std::thread(&OutputStage::run, this);
	return true;
}

void OutputStage::stop()
{
	if (!running_)
		return;
	running_ = false;
	SetEvent(static_cast<HANDLE>(wake_));
	if (thread_.joinable())
		thread_.join();
}

void OutputStage::resize(uint32_t width, uint32_t height)
{
	if (!width || !height)
		return;
	pending_size_ = ((uint64_t)width << 32) | height;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::requestRedraw()
{
	redraw_ = true;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::setKeepAspect(bool keep)
{
	keep_aspect_ = keep;
	requestRedraw();
}

StatsSnapshot OutputStage::stats() const
{
	std::lock_guard<std::mutex> lock(stats_mutex_);
	return stats_.snapshot(NowNs());
}

void OutputStage::run()
{
	HANDLE handles[2] = {static_cast<HANDLE>(source_.frameEvent()), static_cast<HANDLE>(wake_)};
	uint64_t last_recover_ns = 0;
	while (running_) {
		WaitForMultipleObjects(2, handles, FALSE, 100);
		if (!running_)
			break;

		bool draw = redraw_.exchange(false);
		if (const uint64_t size = pending_size_.exchange(0)) {
			presenter_->resize((uint32_t)(size >> 32), (uint32_t)size);
			draw = true;
		}

		// Take the newest frame; older ones that queued up are counted as dropped.
		FrameMessage message, newest;
		int popped = 0;
		while (source_.pop(&message)) {
			newest = message;
			++popped;
		}
		bool new_frame = false;
		if (popped) {
			if (newest.ring_generation != opened_generation_) {
				source_.withRing([&](const RingInfo &ring) {
					std::string error;
					if (ring.generation && presenter_->openRing(ring, &error))
						opened_generation_ = ring.generation;
				});
			}
			if (newest.ring_generation == opened_generation_ && presenter_->acquire(newest.slot)) {
				new_frame = true;
				draw = true;
			}
		}

		if (!draw)
			continue;
		PresentParams params;
		params.keep_aspect = keep_aspect_;
		const bool ok = presenter_->present(params);
		const uint64_t now = NowNs();
		if (ok && new_frame) {
			std::lock_guard<std::mutex> lock(stats_mutex_);
			stats_.onPresent(newest.pickup_ns, now);
			if (popped > 1)
				stats_.onDropped((uint64_t)popped - 1);
		}
		// A failed present usually means the graphics device was reset: rebuild, at most once a second.
		if (!ok && now - last_recover_ns > 1'000'000'000ull) {
			last_recover_ns = now;
			std::string error;
			if (presenter_->init(hwnd_, &error))
				opened_generation_ = 0;
		}
	}
}

} // namespace yavcu
```

- [ ] **Step 6: Run the build and tests to verify they pass**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: `100% tests passed, 0 tests failed out of 3`. Then read the report: `Get-Content build\app\selftest-report.txt`. Every line is `[PASS]`, the "3 seconds" line shows about 90 frames handed off and presented, the pixel line reads `B=64 G=128 R=192` within 3, and the last line is `RESULT: PASS`. A small window appears at the top left for a few seconds while the test runs; that is expected.

If the pixel check fails with values near B=13 G=55 R=134 or B=137 G=188 R=225, the copy path applies a gamma conversion; if it fails with B and R swapped, a format is wrong. Report the values; do not widen the tolerance.

- [ ] **Step 7: Commit**

```bash
git add src/output src/app src/CMakeLists.txt tests/CMakeLists.txt
git commit -m "Add the Direct3D 11 presenter, the output stage and the self-test"
```

---
### Task 8: Main window

The Qt window: menu bar (File, View, Help), picture area, status bar, fullscreen, zoom, always on top, saved settings, and first-start capture defaults. Checked by `yavcu.exe --ui-check`, which drives the real window with the test pattern.

**Files:**
- Create: `src/ui/video_widget.h`, `src/ui/video_widget.cpp`
- Create: `src/ui/main_window.h`, `src/ui/main_window.cpp`
- Create: `src/app/ui_check.h`, `src/app/ui_check.cpp`
- Modify: `src/app/main.cpp` (start the window; add `--ui-check` and `--live-check`)
- Modify: `src/CMakeLists.txt` (the `yavcu` target gains the UI files, Qt Widgets and AUTOMOC)
- Modify: `tests/CMakeLists.txt` (add ctest `ui`)

**Interfaces:**
- Consumes: `Engine`, `FrameTap`, `CaptureConfig`, `CaptureOptions`, `ListItem` (engine); `OutputStage`, `D3D11Presenter`, `StatsSnapshot` (output, core); `Settings`, `LoadSettings`, `SaveSettings`, `LoadResult` (core); `CaptureLabel`, `PickDefaultResolution`, `PickDefaultInterval`, `ZoomedSize`, `NowNs` (core); `RunSelfTest` (app).
- Produces:

```cpp
// ui/video_widget.h  (global namespace, Q_OBJECT)
class VideoWidget : public QWidget {
signals:
	void pixelSizeChanged(int width, int height); // client size in physical pixels
	void repaintNeeded();
	void doubleClicked();
};

// ui/main_window.h  (global namespace, Q_OBJECT)
class MainWindow : public QMainWindow {
public:
	MainWindow(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &settings_path,
		   const QString &data_folder, bool test_pattern = false);
	void showNotice(const QString &text); // status bar message for 10 seconds
	QStringList menuTitles() const;       // top-level menu titles without '&'
	QStringList statusTexts() const;      // the six status fields, left to right
	yavcu::StatsSnapshot stats() const;
	const yavcu::Settings &settings() const;
};

// app/ui_check.h
struct UiCheckOptions {
	QString report_path;
	bool live = false;   // false: test pattern; true: a real capture device
	int seconds = 4;     // measuring time after a 2 second warm-up
	QString device_text; // live only: part of the device name; empty = first device
};
int RunUiCheck(yavcu::Engine &engine, const UiCheckOptions &options); // 0 = all checks passed
```

  Command line of `yavcu.exe`: no arguments starts the viewer; `--selftest <report>`; `--ui-check <report>`; `--live-check <report> <seconds> [device text]`.
  Status bar field order: capture, output rate, frame generation, renderer, delay, dropped frames. Texts: `<CaptureLabel>`, `Out <n> fps`, `Frame gen: off`, `Direct3D 11`, `Delay <n.n> ms`, `Dropped <n>`.

- [ ] **Step 1: Write the failing UI check**

`src/app/ui_check.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

namespace yavcu {
class Engine;
}

struct UiCheckOptions {
	QString report_path;
	bool live = false;   // false: test pattern; true: a real capture device
	int seconds = 4;     // measuring time after a 2 second warm-up
	QString device_text; // live only: part of the device name; empty = first device
};

// Opens the real main window, lets it run, and checks what it shows. Uses a
// temporary settings folder and keeps the sound muted. Needs a running
// QApplication and a started Engine. Returns 0 when every check passed.
int RunUiCheck(yavcu::Engine &engine, const UiCheckOptions &options);
```

`src/app/ui_check.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check.h"
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <cstdio>
#include "core/capture_defaults.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "ui/main_window.h"

using namespace yavcu;

namespace {

QFile *g_report = nullptr;
int g_failures = 0;

void Line(const QString &text)
{
	std::printf("%s\n", text.toUtf8().constData());
	if (g_report) {
		g_report->write(text.toUtf8());
		g_report->write("\n");
		g_report->flush();
	}
}

void Check(bool ok, const QString &what)
{
	Line(QStringLiteral("[%1] %2").arg(ok ? "PASS" : "FAIL", what));
	if (!ok)
		++g_failures;
}

void RunFor(int ms)
{
	QEventLoop loop;
	QTimer::singleShot(ms, &loop, &QEventLoop::quit);
	loop.exec();
}

int Finish()
{
	Line(g_failures ? QStringLiteral("RESULT: FAIL") : QStringLiteral("RESULT: PASS"));
	g_report = nullptr;
	return g_failures ? 1 : 0;
}

} // namespace

int RunUiCheck(Engine &engine, const UiCheckOptions &options)
{
	g_failures = 0;
	QFile report(options.report_path);
	if (report.open(QIODevice::WriteOnly | QIODevice::Text))
		g_report = &report;

	QTemporaryDir temp;
	Settings settings;
	settings.muted = true; // checks stay silent

	if (options.live) {
		const CaptureOptions all = engine.captureOptions({});
		for (const ListItem &device : all.devices) {
			const QString name = QString::fromStdString(device.label);
			if (options.device_text.isEmpty() || name.contains(options.device_text, Qt::CaseInsensitive)) {
				settings.device_id = QString::fromStdString(device.value);
				settings.device_name = name;
				break;
			}
		}
		Check(!settings.device_id.isEmpty(),
		      QStringLiteral("a capture device matching \"%1\" is present").arg(options.device_text));
		if (settings.device_id.isEmpty())
			return Finish();
		CaptureConfig config;
		config.device_id = settings.device_id.toStdString();
		std::vector<std::string> resolutions;
		for (const ListItem &r : engine.captureOptions(config).resolutions)
			resolutions.push_back(r.value);
		config.resolution = PickDefaultResolution(resolutions);
		std::vector<int64_t> intervals;
		for (const ListItem &r : engine.captureOptions(config).frame_intervals)
			intervals.push_back(r.int_value);
		settings.resolution = QString::fromStdString(config.resolution);
		settings.frame_interval = PickDefaultInterval(intervals);
		Line(QStringLiteral("device: %1, %2, interval %3")
			     .arg(settings.device_name, settings.resolution)
			     .arg(settings.frame_interval));
	}

	MainWindow window(engine, settings, temp.filePath("settings.json"), temp.path(), !options.live);
	window.show();
	RunFor(2000); // warm up
	const StatsSnapshot before = window.stats();
	RunFor(options.seconds * 1000);
	const StatsSnapshot after = window.stats();
	const quint64 presented = after.presented - before.presented;
	const quint64 dropped = after.dropped - before.dropped;

	const QStringList status = window.statusTexts();
	Line(QStringLiteral("title: %1").arg(window.windowTitle()));
	Line(QStringLiteral("menus: %1").arg(window.menuTitles().join(", ")));
	Line(QStringLiteral("status: %1").arg(status.join(" | ")));
	Line(QStringLiteral("%1 seconds: %2 presented, %3 dropped, jitter %4 ms, delay %5 ms")
		     .arg(options.seconds)
		     .arg(presented)
		     .arg(dropped)
		     .arg(after.jitter_ms, 0, 'f', 2)
		     .arg(after.delay_ms, 0, 'f', 2));

	Check(window.windowTitle() == QStringLiteral("Yet Another Video Capture Utility"), "the window title is correct");
	Check(window.menuTitles() == QStringList({"File", "View", "Help"}), "the menus are File, View, Help");
	Check(status.size() == 6, "the status bar has six fields");
	if (status.size() == 6) {
		Check(status[2] == QStringLiteral("Frame gen: off"), "the frame generation field reads \"Frame gen: off\"");
		Check(status[3] == QStringLiteral("Direct3D 11"), "the renderer field reads \"Direct3D 11\"");
	}

	const double rate = 10'000'000.0 / (double)window.settings().frame_interval;
	const double expected = rate * options.seconds;
	if (!options.live) {
		if (status.size() == 6)
			Check(status[0] == QStringLiteral("YAVCU test pattern, 360p 30"),
			      "the capture field reads \"YAVCU test pattern, 360p 30\"");
		Check((double)presented >= expected * 0.85, "at least 85 % of the expected frames were presented");
	} else {
		Check((double)presented >= expected * 0.9, "at least 90 % of the expected frames were presented");
		Check(dropped * 200 <= presented, "at most 0.5 % of the frames were dropped");
		Check(after.delay_ms <= 25.0, "the mean delay from pickup to present is at most 25 ms");
	}

	window.close();
	return Finish();
}
```

Replace `src/app/main.cpp` with:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <windows.h>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <cstring>
#include <string>
#include "app/selftest.h"
#include "app/ui_check.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "ui/main_window.h"

// libobs resolves ../../core and ../../data/libobs from the working directory.
static void SetWorkingDirectoryToExe()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());
}

static std::string FullPath(const char *path)
{
	char full[MAX_PATH];
	GetFullPathNameA(path, MAX_PATH, full, nullptr);
	return full;
}

int main(int argc, char **argv)
{
	// Resolve report paths before the working directory changes.
	const std::string mode = argc >= 2 ? argv[1] : "";
	const std::string report = argc >= 3 ? FullPath(argv[2]) : "";
	SetWorkingDirectoryToExe();

	if (mode == "--selftest" && !report.empty())
		return yavcu::RunSelfTest(report);

	QApplication app(argc, argv);
	QApplication::setApplicationName(QStringLiteral("Yet Another Video Capture Utility"));
	QApplication::setApplicationVersion(QStringLiteral("0.1.0"));

	const bool checking = (mode == "--ui-check" || mode == "--live-check") && !report.empty();
	const QString folder = checking ? QDir::tempPath()
					: QDir(qEnvironmentVariable("APPDATA")).filePath("YetAnotherVideoCaptureUtility");
	QDir().mkpath(folder);
	const QString settings_path = QDir(folder).filePath("settings.json");
	const QString log_path = QDir(folder).filePath(checking ? "yavcu-check.log" : "yavcu.log");

	yavcu::Engine engine;
	std::string error;
	if (!engine.start(log_path.toStdString(), &error)) {
		if (checking)
			return 1;
		QMessageBox::critical(nullptr, QApplication::applicationName(),
				      QString::fromStdString(error) + QStringLiteral("\n\nThe log is at ") + log_path);
		return 1;
	}

	int result = 0;
	if (checking) {
		UiCheckOptions options;
		options.report_path = QString::fromStdString(report);
		options.live = mode == "--live-check";
		if (options.live && argc >= 4)
			options.seconds = QString::fromLatin1(argv[3]).toInt();
		if (options.live && argc >= 5)
			options.device_text = QString::fromLocal8Bit(argv[4]);
		if (options.seconds <= 0)
			options.seconds = 4;
		result = RunUiCheck(engine, options);
	} else {
		yavcu::Settings settings;
		const yavcu::LoadResult loaded = yavcu::LoadSettings(settings_path, &settings);
		MainWindow window(engine, settings, settings_path, folder);
		if (loaded == yavcu::LoadResult::Bad)
			window.showNotice(QStringLiteral(
				"The settings file could not be read and was set aside as settings.bad.json. Defaults are in use."));
		window.show();
		result = app.exec();
	}
	engine.stop();
	return result;
}
```

In `src/CMakeLists.txt`, replace the `add_executable(yavcu ...)` call and its `target_link_libraries` line with:

```cmake
add_executable(yavcu
  app/main.cpp
  app/selftest.h app/selftest.cpp
  app/ui_check.h app/ui_check.cpp
  ui/video_widget.h ui/video_widget.cpp
  ui/main_window.h ui/main_window.cpp)
target_link_libraries(yavcu PRIVATE yavcu_core yavcu_engine yavcu_output Qt6::Widgets)
set_target_properties(yavcu PROPERTIES AUTOMOC ON)
```

Keep the existing `target_link_options`, `yavcu_common` and `RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO` lines.

Append to `tests/CMakeLists.txt`:

```cmake
add_test(NAME ui
  COMMAND yavcu --ui-check "${CMAKE_BINARY_DIR}/ui-check-report.txt"
  WORKING_DIRECTORY "${YAVCU_DIST}/bin/64bit")
```

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: FAIL with `Cannot find source file: ui/video_widget.h` (or the matching compile error).

- [ ] **Step 2: Write the video widget**

`src/ui/video_widget.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>

// The picture area: a native child window that the output stage draws into.
// Qt paints nothing here.
class VideoWidget : public QWidget {
	Q_OBJECT
public:
	explicit VideoWidget(QWidget *parent = nullptr);
	QPaintEngine *paintEngine() const override { return nullptr; }

signals:
	void pixelSizeChanged(int width, int height); // client size in physical pixels
	void repaintNeeded();
	void doubleClicked();

protected:
	void resizeEvent(QResizeEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;
};
```

`src/ui/video_widget.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/video_widget.h"
#include <windows.h>
#include <QMouseEvent>

VideoWidget::VideoWidget(QWidget *parent) : QWidget(parent)
{
	setAttribute(Qt::WA_NativeWindow);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAccessibleName(tr("Capture picture"));
	setMinimumSize(160, 90);
}

void VideoWidget::resizeEvent(QResizeEvent *)
{
	RECT rc = {};
	GetClientRect(reinterpret_cast<HWND>(winId()), &rc);
	emit pixelSizeChanged(rc.right - rc.left, rc.bottom - rc.top);
}

void VideoWidget::paintEvent(QPaintEvent *)
{
	emit repaintNeeded();
}

void VideoWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
		emit doubleClicked();
}
```

- [ ] **Step 3: Write `src/ui/main_window.h`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QMainWindow>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <memory>
#include "core/frame_stats.h"
#include "core/settings.h"

class QAction;
class QLabel;
class QMenu;
class QStackedWidget;
class VideoWidget;

namespace yavcu {
class Engine;
class OutputStage;
} // namespace yavcu

class MainWindow : public QMainWindow {
	Q_OBJECT
public:
	MainWindow(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &settings_path,
		   const QString &data_folder, bool test_pattern = false);
	~MainWindow() override;

	void showNotice(const QString &text); // status bar message for 10 seconds
	QStringList menuTitles() const;       // top-level menu titles without '&'
	QStringList statusTexts() const;      // the six status fields, left to right
	yavcu::StatsSnapshot stats() const;
	const yavcu::Settings &settings() const { return settings_; }

protected:
	void closeEvent(QCloseEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;

private:
	void buildMenus();
	void buildStatusBar();
	void startCapture();
	void poll();
	void toggleFullscreen();
	void setAlwaysOnTop(bool on);
	void setZoom(int percent);
	void showPicture(bool picture, const QString &message = QString());
	void scheduleSave();
	void saveNow();

	yavcu::Engine &engine_;
	yavcu::Settings settings_;
	QString settings_path_;
	QString data_folder_;
	bool test_pattern_ = false;

	std::unique_ptr<yavcu::OutputStage> stage_;
	bool stage_ok_ = false;
	QString stage_error_;

	QStackedWidget *stack_ = nullptr;
	QLabel *message_ = nullptr;
	VideoWidget *video_ = nullptr;

	QList<QMenu *> menus_; // top-level menus in menu bar order
	QAction *fullscreen_action_ = nullptr;
	QAction *on_top_action_ = nullptr;
	QAction *aspect_action_ = nullptr;
	QAction *status_action_ = nullptr;

	QLabel *capture_label_ = nullptr;
	QLabel *output_label_ = nullptr;
	QLabel *framegen_label_ = nullptr;
	QLabel *api_label_ = nullptr;
	QLabel *delay_label_ = nullptr;
	QLabel *dropped_label_ = nullptr;

	QTimer poll_timer_;
	QTimer save_timer_;
	uint32_t source_w_ = 0;
	uint32_t source_h_ = 0;
	qint64 capture_started_ms_ = 0;
	quint64 presented_at_start_ = 0;
	bool had_frames_ = false;
};
```

- [ ] **Step 4: Write `src/ui/main_window.cpp`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/main_window.h"
#include <windows.h>
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QUrl>
#include "core/capture_defaults.h"
#include "core/capture_text.h"
#include "core/clock.h"
#include "core/geometry.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/d3d11_presenter.h"
#include "output/output_stage.h"
#include "ui/video_widget.h"

using namespace yavcu;

static CaptureConfig ToConfig(const Settings &s)
{
	CaptureConfig c;
	c.device_id = s.device_id.toStdString();
	c.resolution = s.resolution.toStdString();
	c.frame_interval = s.frame_interval;
	c.video_format = s.video_format;
	c.use_custom_audio = s.use_custom_audio;
	c.audio_device_id = s.audio_device_id.toStdString();
	return c;
}

MainWindow::MainWindow(Engine &engine, const Settings &settings, const QString &settings_path,
		       const QString &data_folder, bool test_pattern)
	: engine_(engine),
	  settings_(settings),
	  settings_path_(settings_path),
	  data_folder_(data_folder),
	  test_pattern_(test_pattern)
{
	setWindowTitle(QStringLiteral("Yet Another Video Capture Utility"));

	stack_ = new QStackedWidget(this);
	message_ = new QLabel(tr("Starting the capture..."), stack_);
	message_->setAlignment(Qt::AlignCenter);
	message_->setWordWrap(true);
	message_->setAccessibleName(tr("Capture status"));
	message_->setFocusPolicy(Qt::TabFocus);
	video_ = new VideoWidget(stack_);
	stack_->addWidget(message_);
	stack_->addWidget(video_);
	setCentralWidget(stack_);

	buildMenus();
	buildStatusBar();

	if (settings_.window_geometry.isEmpty() || !restoreGeometry(settings_.window_geometry))
		resize(1280, 780);
	statusBar()->setVisible(settings_.show_status_bar);

	stage_ = std::make_unique<OutputStage>(engine_.tap(), std::make_unique<D3D11Presenter>());
	std::string error;
	stage_ok_ = stage_->start(reinterpret_cast<void *>(video_->winId()), &error);
	stage_error_ = QString::fromStdString(error);
	stage_->setKeepAspect(settings_.keep_aspect);
	connect(video_, &VideoWidget::pixelSizeChanged, this,
		[this](int w, int h) { stage_->resize((uint32_t)w, (uint32_t)h); });
	connect(video_, &VideoWidget::repaintNeeded, this, [this] { stage_->requestRedraw(); });
	connect(video_, &VideoWidget::doubleClicked, this, &MainWindow::toggleFullscreen);

	engine_.setVolume(settings_.volume_percent);
	engine_.setMuted(settings_.muted);

	save_timer_.setSingleShot(true);
	save_timer_.setInterval(500);
	connect(&save_timer_, &QTimer::timeout, this, &MainWindow::saveNow);
	poll_timer_.setInterval(250);
	connect(&poll_timer_, &QTimer::timeout, this, &MainWindow::poll);
	poll_timer_.start();

	startCapture();
	if (settings_.always_on_top)
		setAlwaysOnTop(true);
}

MainWindow::~MainWindow()
{
	poll_timer_.stop();
	if (stage_)
		stage_->stop();
}

void MainWindow::buildMenus()
{
	QMenu *file = menuBar()->addMenu(tr("&File"));
	QAction *exit_action = file->addAction(tr("E&xit"));
	exit_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
	connect(exit_action, &QAction::triggered, this, &QWidget::close);

	QMenu *view = menuBar()->addMenu(tr("&View"));
	fullscreen_action_ = view->addAction(tr("&Fullscreen"));
	fullscreen_action_->setCheckable(true);
	fullscreen_action_->setShortcuts({QKeySequence(Qt::Key_F11), QKeySequence(Qt::ALT | Qt::Key_Return)});
	connect(fullscreen_action_, &QAction::triggered, this, &MainWindow::toggleFullscreen);

	on_top_action_ = view->addAction(tr("Always on &Top"));
	on_top_action_->setCheckable(true);
	on_top_action_->setChecked(settings_.always_on_top);
	connect(on_top_action_, &QAction::toggled, this, [this](bool on) {
		settings_.always_on_top = on;
		setAlwaysOnTop(on);
		scheduleSave();
	});

	view->addSeparator();
	const int zooms[3] = {50, 100, 200};
	const Qt::Key keys[3] = {Qt::Key_1, Qt::Key_2, Qt::Key_3};
	for (int i = 0; i < 3; ++i) {
		const int percent = zooms[i];
		QAction *zoom = view->addAction(tr("Zoom %1 %").arg(percent));
		zoom->setShortcut(QKeySequence(Qt::ALT | keys[i]));
		connect(zoom, &QAction::triggered, this, [this, percent] { setZoom(percent); });
	}

	view->addSeparator();
	aspect_action_ = view->addAction(tr("&Keep Aspect Ratio"));
	aspect_action_->setCheckable(true);
	aspect_action_->setChecked(settings_.keep_aspect);
	connect(aspect_action_, &QAction::toggled, this, [this](bool on) {
		settings_.keep_aspect = on;
		stage_->setKeepAspect(on);
		scheduleSave();
	});

	status_action_ = view->addAction(tr("Show &Status Bar"));
	status_action_->setCheckable(true);
	status_action_->setChecked(settings_.show_status_bar);
	connect(status_action_, &QAction::toggled, this, [this](bool on) {
		settings_.show_status_bar = on;
		if (!isFullScreen())
			statusBar()->setVisible(on);
		scheduleSave();
	});

	QMenu *help = menuBar()->addMenu(tr("&Help"));
	QAction *about = help->addAction(tr("&About"));
	connect(about, &QAction::triggered, this, [this] {
		QMessageBox::about(this, tr("About"),
				   tr("Yet Another Video Capture Utility %1\n\n"
				      "A live viewer for capture cards, built on the OBS Studio engine (libobs).\n\n"
				      "Licence: GNU General Public License, version 2 or later.")
					   .arg(QApplication::applicationVersion()));
	});
	QAction *log_folder = help->addAction(tr("Open &Log Folder"));
	connect(log_folder, &QAction::triggered, this,
		[this] { QDesktopServices::openUrl(QUrl::fromLocalFile(data_folder_)); });

	menus_ = {file, view, help};
	// The menu bar is hidden in fullscreen; adding the actions to the window keeps their shortcuts alive.
	for (QMenu *menu : menus_)
		addActions(menu->actions());
}

void MainWindow::buildStatusBar()
{
	auto make = [this](const QString &description) {
		QLabel *label = new QLabel(this);
		label->setAccessibleDescription(description);
		statusBar()->addPermanentWidget(label);
		return label;
	};
	capture_label_ = make(tr("Capture device and format"));
	output_label_ = make(tr("Output rate"));
	framegen_label_ = make(tr("Frame generation"));
	api_label_ = make(tr("Renderer"));
	delay_label_ = make(tr("Delay from capture pickup to screen"));
	dropped_label_ = make(tr("Dropped frames"));
	framegen_label_->setText(QStringLiteral("Frame gen: off"));
}

void MainWindow::startCapture()
{
	had_frames_ = false;
	capture_started_ms_ = QDateTime::currentMSecsSinceEpoch();
	presented_at_start_ = stage_ ? stage_->stats().presented : 0;

	if (test_pattern_) {
		settings_.device_id = QStringLiteral("test");
		settings_.device_name = QStringLiteral("YAVCU test pattern");
		settings_.frame_interval = 333333;
		engine_.setTestPattern(640, 360, 30);
		return;
	}

	if (settings_.device_id.isEmpty()) {
		// First start: the first device, 1920x1080 if offered (else its largest size), 30 fps.
		const CaptureOptions all = engine_.captureOptions({});
		if (all.devices.empty())
			return;
		CaptureConfig config;
		config.device_id = all.devices[0].value;
		std::vector<std::string> resolutions;
		for (const ListItem &r : engine_.captureOptions(config).resolutions)
			resolutions.push_back(r.value);
		config.resolution = PickDefaultResolution(resolutions);
		std::vector<int64_t> intervals;
		for (const ListItem &r : engine_.captureOptions(config).frame_intervals)
			intervals.push_back(r.int_value);
		settings_.device_id = QString::fromStdString(config.device_id);
		settings_.device_name = QString::fromStdString(all.devices[0].label);
		settings_.resolution = QString::fromStdString(config.resolution);
		settings_.frame_interval = PickDefaultInterval(intervals);
		scheduleSave();
	}
	engine_.setCapture(ToConfig(settings_));
}

void MainWindow::poll()
{
	uint32_t w = 0, h = 0;
	if (engine_.sourceSize(&w, &h) && (w != source_w_ || h != source_h_)) {
		source_w_ = w;
		source_h_ = h;
		engine_.setCanvasSize(w, h);
	}

	const StatsSnapshot s = stage_->stats();
	const uint64_t now = NowNs();
	const bool flowing = s.last_present_ns != 0 && now > s.last_present_ns &&
			     now - s.last_present_ns < 1'000'000'000ull && s.presented > presented_at_start_;
	if (flowing)
		had_frames_ = true;

	if (!stage_ok_) {
		showPicture(false, tr("The Direct3D 11 output could not start.\n%1").arg(stage_error_));
	} else if (settings_.device_id.isEmpty()) {
		showPicture(false, tr("No capture device was found.\nConnect one, then choose File > Capture Device."));
	} else if (had_frames_) {
		showPicture(true);
	} else if (QDateTime::currentMSecsSinceEpoch() - capture_started_ms_ > 3000) {
		showPicture(false, tr("No picture from %1.\n"
				      "The device may be missing, in use by another program (such as OBS), "
				      "or have no signal.\nChoose File > Capture Device to try again.")
					   .arg(settings_.device_name));
	}

	capture_label_->setText(QString::fromStdString(CaptureLabel(settings_.device_name.toStdString(),
								    flowing ? (int)source_w_ : 0,
								    flowing ? (int)source_h_ : 0,
								    settings_.frame_interval)));
	output_label_->setText(QStringLiteral("Out %1 fps").arg(qRound(s.fps)));
	api_label_->setText(QString::fromLatin1(stage_->apiName()));
	delay_label_->setText(QStringLiteral("Delay %1 ms").arg(s.delay_ms, 0, 'f', 1));
	dropped_label_->setText(QStringLiteral("Dropped %1").arg(s.dropped));
}

void MainWindow::showPicture(bool picture, const QString &message)
{
	if (picture) {
		if (stack_->currentWidget() != video_)
			stack_->setCurrentWidget(video_);
		return;
	}
	if (message_->text() != message)
		message_->setText(message);
	if (stack_->currentWidget() != message_)
		stack_->setCurrentWidget(message_);
}

void MainWindow::toggleFullscreen()
{
	if (isFullScreen()) {
		showNormal();
		menuBar()->show();
		statusBar()->setVisible(settings_.show_status_bar);
	} else {
		menuBar()->hide();
		statusBar()->hide();
		showFullScreen();
	}
	fullscreen_action_->setChecked(isFullScreen());
}

void MainWindow::setAlwaysOnTop(bool on)
{
	// Qt's window flag would recreate the native windows and invalidate the swap chain.
	SetWindowPos(reinterpret_cast<HWND>(winId()), on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
		     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void MainWindow::setZoom(int percent)
{
	if (!source_w_ || !source_h_ || isFullScreen() || isMaximized())
		return;
	const Size zoomed = ZoomedSize((int)source_w_, (int)source_h_, percent);
	const qreal ratio = devicePixelRatioF();
	const QSize target(qRound(zoomed.w / ratio), qRound(zoomed.h / ratio));
	resize(size() + (target - stack_->size()));
}

void MainWindow::showNotice(const QString &text)
{
	statusBar()->showMessage(text, 10000);
}

QStringList MainWindow::menuTitles() const
{
	QStringList titles;
	for (QMenu *menu : menus_)
		titles << menu->title().remove(QLatin1Char('&'));
	return titles;
}

QStringList MainWindow::statusTexts() const
{
	return {capture_label_->text(), output_label_->text(), framegen_label_->text(),
		api_label_->text(),     delay_label_->text(),  dropped_label_->text()};
}

StatsSnapshot MainWindow::stats() const
{
	return stage_->stats();
}

void MainWindow::scheduleSave()
{
	save_timer_.start();
}

void MainWindow::saveNow()
{
	if (test_pattern_)
		return;
	if (!isFullScreen())
		settings_.window_geometry = saveGeometry();
	SaveSettings(settings_path_, settings_);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
	poll_timer_.stop();
	save_timer_.stop();
	saveNow();
	stage_->stop();
	engine_.clearCapture();
	event->accept();
}

void MainWindow::contextMenuEvent(QContextMenuEvent *event)
{
	QMenu menu(this);
	for (QMenu *top : menus_)
		menu.addMenu(top);
	menu.exec(event->globalPos());
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && isFullScreen()) {
		toggleFullscreen();
		return;
	}
	QMainWindow::keyPressEvent(event);
}
```

- [ ] **Step 5: Run the build and tests to verify they pass**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: `100% tests passed, 0 tests failed out of 4`. Read `build\app\ui-check-report.txt`: title, `menus: File, View, Help`, a status line of the form `YAVCU test pattern, 360p 30 | Out 30 fps | Frame gen: off | Direct3D 11 | Delay ... | Dropped ...` (the rate may read 29 or 31), every check `[PASS]`, `RESULT: PASS`. The window appears on screen for about 6 seconds during the check; that is expected.

If Qt cannot start (`no Qt platform plugin could be initialized`), check that `dist\bin\64bit\platforms\qwindows.dll` exists; if the OBS build put the Qt plugins elsewhere, extend `scripts\make-dist.ps1` to copy them and record it in `docs/notes/obs-build.md`.

- [ ] **Step 6: Look at the real window once**

Run: `& .\dist\bin\64bit\yavcu.exe` (the capture card is used; OBS Studio must not be holding it).
Check by hand, and report each as seen or not seen: the window opens with File, View, Help; a picture or the "No picture from ..." message appears within 4 seconds; F11 and double-click toggle fullscreen and Esc leaves it; Alt+1, Alt+2, Alt+3 resize the window; right-click opens the menus; closing and reopening restores the window position. Then close it. This run writes `%APPDATA%\YetAnotherVideoCaptureUtility\settings.json`; that is intended.

- [ ] **Step 7: Commit**

```bash
git add src/ui src/app src/CMakeLists.txt tests/CMakeLists.txt
git commit -m "Add the main window with menus, status bar and saved settings"
```

---

### Task 9: Capture Device dialog

**Files:**
- Create: `src/ui/device_dialog.h`, `src/ui/device_dialog.cpp`
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp` (File > Capture Device...)
- Modify: `src/app/ui_check.cpp` (dialog checks)
- Modify: `src/CMakeLists.txt` (add the two files to `yavcu`)

**Interfaces:**
- Consumes: `Engine::captureOptions`, `CaptureConfig`, `CaptureOptions`, `ListItem`; `FpsText`, `PickDefaultInterval`; `MainWindow` from Task 8.
- Produces:

```cpp
// ui/device_dialog.h  (global namespace, Q_OBJECT)
class DeviceDialog : public QDialog {
public:
	DeviceDialog(yavcu::Engine &engine, const yavcu::CaptureConfig &current, QWidget *parent = nullptr);
	yavcu::CaptureConfig config() const; // the choice as it stands
	QString deviceName() const;          // the chosen device's display name
};
```

  Object names of the controls, used by the check: `device`, `resolution`, `rate`, `format`, `customAudio`, `audioDevice`. On `MainWindow`: public slot-like method `void chooseCaptureDevice();`.

- [ ] **Step 1: Extend the UI check so it fails**

In `src/app/ui_check.cpp` add the includes `#include <QCheckBox>`, `#include <QComboBox>`, `#include "ui/device_dialog.h"`, and insert this block directly before `window.close();`:

```cpp
	{
		const CaptureOptions all = engine.captureOptions({});
		DeviceDialog dialog(engine, CaptureConfig{}, &window);
		QComboBox *device = dialog.findChild<QComboBox *>("device");
		QComboBox *resolution = dialog.findChild<QComboBox *>("resolution");
		QComboBox *rate = dialog.findChild<QComboBox *>("rate");
		QComboBox *format = dialog.findChild<QComboBox *>("format");
		QCheckBox *custom_audio = dialog.findChild<QCheckBox *>("customAudio");
		QComboBox *audio_device = dialog.findChild<QComboBox *>("audioDevice");
		const bool found = device && resolution && rate && format && custom_audio && audio_device;
		Check(found, "the Capture Device dialog has its six controls");
		if (found) {
			Check(device->count() == (int)all.devices.size(),
			      "the dialog lists every capture device the engine reports");
			Check(resolution->count() >= 1 && resolution->itemText(0) == QStringLiteral("Device default"),
			      "the resolution list starts with \"Device default\"");
			bool named = true;
			for (QComboBox *box : {device, resolution, rate, format, audio_device})
				named = named && !box->accessibleName().isEmpty();
			Check(named, "every list in the dialog has an accessible name");
			Check(!audio_device->isEnabled(), "the audio device list is disabled until the check box is ticked");
			if (!all.devices.empty()) {
				Check(dialog.config().device_id == all.devices[0].value,
				      "the dialog starts on the first device when none is configured");
				Check(!dialog.deviceName().isEmpty(), "the dialog reports the chosen device's name");
			}
		}
	}
```

Add `ui/device_dialog.h ui/device_dialog.cpp` to the `yavcu` source list in `src/CMakeLists.txt`.

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: FAIL with `Cannot find source file: ui/device_dialog.h` (or the matching compile error).

- [ ] **Step 2: Write `src/ui/device_dialog.h`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include "engine/engine.h"

class QCheckBox;
class QComboBox;

// File > Capture Device: device, resolution, frame rate, video format, audio input.
// The dependent lists are refilled from the engine whenever the device or the
// resolution changes.
class DeviceDialog : public QDialog {
	Q_OBJECT
public:
	DeviceDialog(yavcu::Engine &engine, const yavcu::CaptureConfig &current, QWidget *parent = nullptr);

	yavcu::CaptureConfig config() const;
	QString deviceName() const;

private:
	void reloadResolutions();
	void reloadRatesAndFormats();

	yavcu::Engine &engine_;
	yavcu::CaptureConfig wanted_; // what to select when the lists are refilled
	QComboBox *device_ = nullptr;
	QComboBox *resolution_ = nullptr;
	QComboBox *rate_ = nullptr;
	QComboBox *format_ = nullptr;
	QCheckBox *custom_audio_ = nullptr;
	QComboBox *audio_device_ = nullptr;
};
```

- [ ] **Step 3: Write `src/ui/device_dialog.cpp`**

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/device_dialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include "core/capture_defaults.h"
#include "core/capture_text.h"

using namespace yavcu;

static QComboBox *MakeCombo(QWidget *parent, const char *object_name, const QString &accessible_name)
{
	QComboBox *box = new QComboBox(parent);
	box->setObjectName(QString::fromLatin1(object_name));
	box->setAccessibleName(accessible_name);
	box->setSizeAdjustPolicy(QComboBox::AdjustToContents);
	return box;
}

DeviceDialog::DeviceDialog(Engine &engine, const CaptureConfig &current, QWidget *parent)
	: QDialog(parent), engine_(engine), wanted_(current)
{
	setWindowTitle(tr("Capture Device"));

	device_ = MakeCombo(this, "device", tr("Device"));
	resolution_ = MakeCombo(this, "resolution", tr("Resolution"));
	rate_ = MakeCombo(this, "rate", tr("Frame rate"));
	format_ = MakeCombo(this, "format", tr("Video format"));
	custom_audio_ = new QCheckBox(tr("Use a different &audio device"), this);
	custom_audio_->setObjectName(QStringLiteral("customAudio"));
	audio_device_ = MakeCombo(this, "audioDevice", tr("Audio device"));

	QFormLayout *form = new QFormLayout;
	form->addRow(tr("&Device:"), device_);
	form->addRow(tr("&Resolution:"), resolution_);
	form->addRow(tr("&Frame rate:"), rate_);
	form->addRow(tr("&Video format:"), format_);
	form->addRow(custom_audio_);
	form->addRow(tr("A&udio device:"), audio_device_);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->addLayout(form);
	layout->addWidget(buttons);

	const CaptureOptions all = engine_.captureOptions({});
	for (const ListItem &d : all.devices)
		device_->addItem(QString::fromStdString(d.label), QString::fromStdString(d.value));
	const int device_index = device_->findData(QString::fromStdString(wanted_.device_id));
	device_->setCurrentIndex(device_index >= 0 ? device_index : (device_->count() ? 0 : -1));

	for (const ListItem &a : all.audio_devices)
		audio_device_->addItem(QString::fromStdString(a.label), QString::fromStdString(a.value));
	const int audio_index = audio_device_->findData(QString::fromStdString(wanted_.audio_device_id));
	if (audio_index >= 0)
		audio_device_->setCurrentIndex(audio_index);
	custom_audio_->setChecked(wanted_.use_custom_audio);
	audio_device_->setEnabled(wanted_.use_custom_audio);
	connect(custom_audio_, &QCheckBox::toggled, audio_device_, &QWidget::setEnabled);

	reloadResolutions();

	connect(device_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = config();
		reloadResolutions();
	});
	connect(resolution_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = config();
		reloadRatesAndFormats();
	});
}

void DeviceDialog::reloadResolutions()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	const CaptureOptions options = engine_.captureOptions(partial);
	{
		const QSignalBlocker blocker(resolution_);
		resolution_->clear();
		resolution_->addItem(tr("Device default"), QString());
		for (const ListItem &r : options.resolutions)
			resolution_->addItem(QString::fromStdString(r.value), QString::fromStdString(r.value));
		const int index = resolution_->findData(QString::fromStdString(wanted_.resolution));
		resolution_->setCurrentIndex(index >= 0 ? index : 0);
	}
	reloadRatesAndFormats();
}

void DeviceDialog::reloadRatesAndFormats()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	partial.resolution = resolution_->currentData().toString().toStdString();
	const CaptureOptions options = engine_.captureOptions(partial);

	rate_->clear();
	std::vector<int64_t> intervals;
	for (const ListItem &r : options.frame_intervals) {
		rate_->addItem(tr("%1 fps").arg(QString::fromStdString(FpsText(r.int_value))), (qlonglong)r.int_value);
		intervals.push_back(r.int_value);
	}
	int rate_index = rate_->findData((qlonglong)wanted_.frame_interval);
	if (rate_index < 0)
		rate_index = rate_->findData((qlonglong)PickDefaultInterval(intervals));
	rate_->setCurrentIndex(rate_index >= 0 ? rate_index : (rate_->count() ? 0 : -1));

	format_->clear();
	for (const ListItem &f : options.video_formats)
		format_->addItem(QString::fromStdString(f.label), (int)f.int_value);
	const int format_index = format_->findData(wanted_.video_format);
	format_->setCurrentIndex(format_index >= 0 ? format_index : (format_->count() ? 0 : -1));

	// A device default has no rate or format to choose.
	const bool custom = !partial.resolution.empty();
	rate_->setEnabled(custom && rate_->count() > 0);
	format_->setEnabled(custom && format_->count() > 0);
}

CaptureConfig DeviceDialog::config() const
{
	CaptureConfig c;
	c.device_id = device_->currentData().toString().toStdString();
	c.resolution = resolution_->currentData().toString().toStdString();
	c.frame_interval = rate_->currentIndex() >= 0 ? rate_->currentData().toLongLong() : wanted_.frame_interval;
	c.video_format = format_->currentIndex() >= 0 ? format_->currentData().toInt() : 0;
	c.use_custom_audio = custom_audio_->isChecked();
	c.audio_device_id = audio_device_->currentData().toString().toStdString();
	return c;
}

QString DeviceDialog::deviceName() const
{
	return device_->currentText();
}
```

- [ ] **Step 4: Add the menu entry**

In `src/ui/main_window.h`, add to the public section: `void chooseCaptureDevice();`.

In `src/ui/main_window.cpp`:

1. Add `#include "ui/device_dialog.h"`.
2. In `buildMenus`, directly after `QMenu *file = menuBar()->addMenu(tr("&File"));` insert:

```cpp
	QAction *device_action = file->addAction(tr("Capture &Device..."));
	device_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
	connect(device_action, &QAction::triggered, this, &MainWindow::chooseCaptureDevice);
	file->addSeparator();
```

3. Add the method:

```cpp
void MainWindow::chooseCaptureDevice()
{
	if (test_pattern_)
		return;
	DeviceDialog dialog(engine_, ToConfig(settings_), this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	const CaptureConfig chosen = dialog.config();
	if (chosen.device_id.empty())
		return;
	settings_.device_id = QString::fromStdString(chosen.device_id);
	settings_.device_name = dialog.deviceName();
	settings_.resolution = QString::fromStdString(chosen.resolution);
	settings_.frame_interval = chosen.frame_interval;
	settings_.video_format = chosen.video_format;
	settings_.use_custom_audio = chosen.use_custom_audio;
	settings_.audio_device_id = QString::fromStdString(chosen.audio_device_id);
	source_w_ = 0;
	source_h_ = 0;
	startCapture();
	scheduleSave();
}
```

- [ ] **Step 5: Run the build and tests to verify they pass**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: `100% tests passed, 0 tests failed out of 4`; `build\app\ui-check-report.txt` now has the dialog lines, all `[PASS]`.

- [ ] **Step 6: Try the dialog once by hand**

Run `& .\dist\bin\64bit\yavcu.exe`, press Ctrl+D. Report as seen or not seen: both AVerMedia devices are listed; choosing the GC573 fills the resolution list; choosing 1920x1080 fills the frame rate and format lists; OK restarts the capture and the status bar shows the new format; Cancel changes nothing; Tab moves through every control.

- [ ] **Step 7: Commit**

```bash
git add src/ui src/app/ui_check.cpp src/CMakeLists.txt
git commit -m "Add the Capture Device dialog"
```

---

### Task 10: Audio menu

**Files:**
- Modify: `src/ui/main_window.h`, `src/ui/main_window.cpp`
- Modify: `src/app/ui_check.cpp`

**Interfaces:**
- Consumes: `Engine::monitorDevices`, `setMonitorDevice`, `setVolume`, `setMuted`, `AudioDevice`; `Settings::monitor_id`, `monitor_name`, `volume_percent`, `muted`.
- Produces: an **Audio** menu between View and Help with: Output Device (submenu, one checkable entry per device, rebuilt each time it opens), Volume Up (Ctrl+Up, +5), Volume Down (Ctrl+Down, -5), Mute (Ctrl+M, checkable). Object names of the actions, used by the check: `volumeUp`, `volumeDown`, `mute`. `menuTitles()` becomes File, View, Audio, Help. Volume and mute changes show `Volume <n> %` or `Muted` in the status bar for 2 seconds.

- [ ] **Step 1: Extend the UI check so it fails**

In `src/app/ui_check.cpp`:

1. Change the menus check to:

```cpp
	Check(window.menuTitles() == QStringList({"File", "View", "Audio", "Help"}),
	      "the menus are File, View, Audio, Help");
```

2. Add `#include <QAction>` and insert directly before the dialog block added in Task 9:

```cpp
	{
		QAction *up = window.findChild<QAction *>("volumeUp");
		QAction *down = window.findChild<QAction *>("volumeDown");
		QAction *mute = window.findChild<QAction *>("mute");
		Check(up && down && mute, "the Audio menu has Volume Up, Volume Down and Mute");
		if (up && down && mute) {
			Check(mute->isChecked(), "Mute is ticked when the settings say muted");
			const int start = window.settings().volume_percent; // 100 in the check's settings
			down->trigger();
			down->trigger();
			Check(window.settings().volume_percent == start - 10, "Volume Down lowers the volume by 5 each time");
			up->trigger();
			Check(window.settings().volume_percent == start - 5, "Volume Up raises the volume by 5");
			up->trigger();
			up->trigger();
			Check(window.settings().volume_percent == 100, "the volume stops at 100");
			mute->trigger();
			Check(!window.settings().muted, "Mute toggles the setting");
			mute->trigger();
			Check(window.settings().muted, "Mute toggles back");
		}
	}
```

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: the build succeeds and ctest `ui` FAILS; the report shows `[FAIL] the menus are File, View, Audio, Help` and `[FAIL] the Audio menu has Volume Up, Volume Down and Mute`.

- [ ] **Step 2: Add the Audio menu**

In `src/ui/main_window.h`, add to the private section:

```cpp
	void rebuildOutputDevices(QMenu *menu);
	void changeVolume(int delta);
	void applySoundDevice();
```

In `src/ui/main_window.cpp`:

1. Add `#include <QActionGroup>`.
2. In `buildMenus`, directly before `QMenu *help = menuBar()->addMenu(tr("&Help"));` insert:

```cpp
	QMenu *audio = menuBar()->addMenu(tr("&Audio"));
	QMenu *devices = audio->addMenu(tr("&Output Device"));
	connect(devices, &QMenu::aboutToShow, this, [this, devices] { rebuildOutputDevices(devices); });
	audio->addSeparator();
	QAction *volume_up = audio->addAction(tr("Volume &Up"));
	volume_up->setObjectName(QStringLiteral("volumeUp"));
	volume_up->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Up));
	connect(volume_up, &QAction::triggered, this, [this] { changeVolume(5); });
	QAction *volume_down = audio->addAction(tr("Volume &Down"));
	volume_down->setObjectName(QStringLiteral("volumeDown"));
	volume_down->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Down));
	connect(volume_down, &QAction::triggered, this, [this] { changeVolume(-5); });
	QAction *mute = audio->addAction(tr("&Mute"));
	mute->setObjectName(QStringLiteral("mute"));
	mute->setCheckable(true);
	mute->setChecked(settings_.muted);
	mute->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
	connect(mute, &QAction::toggled, this, [this](bool on) {
		settings_.muted = on;
		engine_.setMuted(on);
		statusBar()->showMessage(on ? tr("Muted") : tr("Volume %1 %").arg(settings_.volume_percent), 2000);
		scheduleSave();
	});
```

3. Change `menus_ = {file, view, help};` to `menus_ = {file, view, audio, help};`.
4. In the constructor, directly before `engine_.setVolume(settings_.volume_percent);` insert `applySoundDevice();`.
5. Add the methods:

```cpp
void MainWindow::applySoundDevice()
{
	// A saved device that is no longer present falls back to the default device.
	bool present = false;
	for (const AudioDevice &device : engine_.monitorDevices())
		present = present || device.id == settings_.monitor_id.toStdString();
	if (!present) {
		settings_.monitor_id = QStringLiteral("default");
		settings_.monitor_name = QStringLiteral("Default");
	}
	engine_.setMonitorDevice(settings_.monitor_name.toStdString(), settings_.monitor_id.toStdString());
}

void MainWindow::rebuildOutputDevices(QMenu *menu)
{
	menu->clear();
	QActionGroup *group = new QActionGroup(menu);
	group->setExclusive(true);
	for (const AudioDevice &device : engine_.monitorDevices()) {
		const QString name = QString::fromStdString(device.name);
		const QString id = QString::fromStdString(device.id);
		QAction *action = menu->addAction(name);
		action->setCheckable(true);
		action->setChecked(id == settings_.monitor_id);
		group->addAction(action);
		connect(action, &QAction::triggered, this, [this, name, id] {
			settings_.monitor_name = name;
			settings_.monitor_id = id;
			engine_.setMonitorDevice(name.toStdString(), id.toStdString());
			scheduleSave();
		});
	}
}

void MainWindow::changeVolume(int delta)
{
	settings_.volume_percent = qBound(0, settings_.volume_percent + delta, 100);
	engine_.setVolume(settings_.volume_percent);
	statusBar()->showMessage(tr("Volume %1 %").arg(settings_.volume_percent), 2000);
	scheduleSave();
}
```

- [ ] **Step 3: Run the build and tests to verify they pass**

Run: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1`
Expected: `100% tests passed, 0 tests failed out of 4`; the report shows the Audio lines, all `[PASS]`.

If "Mute is ticked" passes but no sound is heard later in Task 11, that is a routing problem, not a menu problem; note it for Task 11.

- [ ] **Step 4: Commit**

```bash
git add src/ui src/app/ui_check.cpp
git commit -m "Add the Audio menu: output device, volume and mute"
```

---

### Task 11: Live check, entry points and handoff

Runs the viewer against the real GC573, records the measurements against the spec's targets, adds the owner's entry points, and writes HANDOFF.md.

**Files:**
- Create: `build.bat`, `run.bat`
- Create: `docs/notes/live-check.md`
- Create: `HANDOFF.md`

**Interfaces:**
- Consumes: `yavcu.exe --live-check <report> <seconds> [device text]` from Task 8; all scripts.
- Produces: `build.bat` (builds and tests the app), `run.bat` (starts the viewer), `HANDOFF.md`.

- [ ] **Step 1: Write the entry points**

`build.bat`:

```bat
@echo off
rem Builds and tests the app. The OBS engine must have been built once with:
rem   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-obs.ps1
rem   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\make-dist.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build.ps1" %*
```

`run.bat`:

```bat
@echo off
start "" "%~dp0dist\bin\64bit\yavcu.exe" %*
```

Run: `.\build.bat`
Expected: `100% tests passed, 0 tests failed out of 4`, `Build and tests complete.`

- [ ] **Step 2: Check that the capture card is free**

Run: `Get-Process obs64 -ErrorAction SilentlyContinue | Select-Object Id, MainWindowTitle`
Expected: no output. If OBS Studio is running, do not close it: ask the owner to close it, and wait.

- [ ] **Step 3: Run the 30 second live check**

Run:
```powershell
$p = Start-Process -FilePath .\dist\bin\64bit\yavcu.exe -ArgumentList '--live-check', "$PWD\build\live-30.txt", '30', 'GC573' -Wait -PassThru
"exit code: $($p.ExitCode)"; Get-Content build\live-30.txt
```
Expected: the device line names the GC573 at 1920x1080, interval 333333; about 900 frames presented; `RESULT: PASS`; exit code 0.

If the result is FAIL because no frames arrive, the console may be off or the card may have no signal: record the report and ask the owner to switch the console on, then repeat. If frames arrive but a target is missed, record the measured figures; do not change the targets.

- [ ] **Step 4: Run the 10 minute live check in the background**

Run in the background:
```powershell
$p = Start-Process -FilePath .\dist\bin\64bit\yavcu.exe -ArgumentList '--live-check', "$PWD\build\live-600.txt", '600', 'GC573' -Wait -PassThru
"exit code: $($p.ExitCode)"; Get-Content build\live-600.txt
```
Expected: about 18000 frames presented, `at most 0.5 % of the frames were dropped` passes, `RESULT: PASS`. The spec's target is no dropped frames in 10 minutes: record the exact dropped count.

- [ ] **Step 5: Write `docs/notes/live-check.md`**

Record: date; device, resolution and rate used; for the 30 second and the 10 minute run the presented and dropped counts, jitter and delay; the monitor the window was on and its refresh rate (from `selftest-report.txt`'s "monitor refresh rate" line or Windows display settings); each spec section 7 target for frame generation Off with the measured figure beside it and "met" or "missed". State plainly that the delay figure counts from the engine picking the frame up to the present call returning, so it excludes the capture card's own delay and the wait of up to 8.3 ms for the engine's next tick.

- [ ] **Step 6: Write `HANDOFF.md`**

```markdown
# YAVCU handoff

## What exists
- `yavcu.exe` in `dist\bin\64bit`: a live viewer for a capture card on the OBS engine
  (libobs 33.0.1 from `obs-studio/` at fe1ed79), Direct3D 11 output, sound through OBS
  monitoring, File / View / Audio / Help menus, status bar, Capture Device dialog,
  settings in `%APPDATA%\YetAnotherVideoCaptureUtility`.
- Spec: `docs/superpowers/specs/2026-11-14-yavcu-design.md`.
- Plan 1 (this state): `docs/superpowers/plans/2026-11-14-yavcu-plan-1-foundations-viewer.md`.

## Build and run
- First time only: `scripts\build-obs.ps1`, then `scripts\make-dist.ps1` (10 to 30 minutes, about 1 GB download).
- `build.bat` builds the app and runs the four test groups (unit, engine, selftest, ui).
- `run.bat` starts the viewer.

## Verified
<one line per item with the figure: unit test count; engine check; self-test; UI check;
30 second and 10 minute live runs from docs/notes/live-check.md>

## AMD frame rate conversion
<the verdict table and the "how frames are returned" findings from docs/notes/frc-probe-results.md>

## Not done yet (later plans, in order)
1. Filters windows for video and audio, third-party plugin loading (`%ProgramData%\obs-studio\plugins`
   and the legacy `obs-plugins\64bit` layout), the source saved in OBS's own format.
2. Built-in frame generation on Direct3D 11 (AMF FRC), the pacer, audio delay, Sync Offset.
3. Direct3D 12 and Direct3D 10 presenters, the Renderer menu, FRC on Direct3D 12.
4. Driver-assisted fullscreen mode, Options dialog (VSync, fullscreen type), NVIDIA NvOFFRUC.

## For the owner to check
- [ ] Picture from the Switch looks right (colours, sharpness, no tearing).
- [ ] Sound plays, in sync with the picture.
- [ ] Volume Up, Volume Down and Mute work; the output device can be changed.
- [ ] Fullscreen (F11, double-click, Esc), zoom (Alt+1, Alt+2, Alt+3), always on top.
- [ ] The window and its settings come back after closing and reopening.
- [ ] The menus, the dialog and the status bar read correctly with the screen reader.

## Known limits
<anything recorded as missed, switched off or different in docs/notes/*.md>
```

Fill every `<...>` part from the notes files; leave no angle-bracket text in the committed file.

- [ ] **Step 7: Final verification and commit**

Run: `.\build.bat` and `git -C obs-studio status --short`
Expected: all tests pass; no output from the second command.

```bash
git add build.bat run.bat docs/notes/live-check.md HANDOFF.md
git commit -m "Add the live check results, entry points and the handoff"
```

---

## Spec coverage of this plan

| Spec item | Where |
|---|---|
| Section 12 step 1: FRC probe, OBS engine build | Tasks 1, 2 |
| 5.1 Engine: start, core plugins, one capture source, unbuffered, canvas = capture size, 120 fps tick, device lists | Task 5 |
| 5.2 FrameTap | Task 6 |
| 5.3 Presenter (Direct3D 11), device loss rebuild, refresh rate | Task 7 |
| 5.5 AudioPath: monitoring device, volume, mute | Tasks 5, 10 |
| 5.6 Main window, File / View / Audio / Help, context menu, status bar, Capture Device dialog, fullscreen | Tasks 8, 9, 10 |
| 5.7 Settings file, bad file set aside, first-start defaults, log file | Tasks 4, 5, 8 |
| 6 Error handling: no device, device busy, signal lost, renderer failure, sound device removed, bad settings | Tasks 7, 8, 10 |
| 7 Performance targets for frame generation Off | Task 11 |
| 9 Unit tests, self-test, live checks | Tasks 3 to 8, 11 |
| 11 Accessibility | Tasks 8, 9, 10 |

Left for later plans (spec section 12 steps 3 to 6): filters and third-party plugins, saving the source in OBS's format, FrameGenerator and Pacer, audio delay and Sync Offset, Direct3D 10 and 12 presenters and the Renderer menu, driver-assisted mode, the Options dialog, NVIDIA, the self-test's presenter and generator matrix, plugin failures in Help > About.
