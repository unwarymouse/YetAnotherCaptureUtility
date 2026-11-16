# Scaling Filters and Custom Scale Factor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Video > Scaling: eleven scaling filters in one list (Bilinear, Nearest, Integer, Sharp Bilinear, Lanczos, Bilinear + CAS, AMD FSR 1, NVIDIA Image Scaling, SGSR, Anime4K, xBR) with an automatic fallback to Lanczos while the picture is shrunk, one Sharpness dialog, a custom scale factor, and a twelfth advanced status bar figure, Filter.

**Architecture:** A pure planning function in `src/core/scaling.*` turns the source size, the crop, the picture area, Keep Aspect Ratio and the user's choice into a plan: the filter really used, the target rectangle, the visible part of it with the matching part of the source, and a list of passes with their sizes. `src/output/scaling_chain.*` runs a plan on the presenter's Direct3D 11 device: it compiles a filter's shaders the first time the filter is used (third-party headers come from RCDATA resources built into `yavcu.exe`), keeps the textures between passes, and times its draws with timestamp queries. The presenter hands every present (real or in-between frame) to the chain; the output stage carries the choice to the output thread and the filter in use and its time back through the statistics snapshot; the window owns the menu, two dialogs, the notices and the figure.

**Tech Stack:** C++20, MSVC `/W4`, Qt 6 Widgets, Direct3D 11 with HLSL Shader Model 5 compiled at run time by `D3DCompile` (FXC), the repo's unit framework (`tests/check.h`), the app's own checks (`--selftest`, `--ui-check`, `--live-check`).

**Spec:** `docs/superpowers/specs/2026-11-15-scaling-filters-design.md`. Every statement in it is binding; read it before starting a task. Where this plan had to choose something the design leaves open, the choice is listed in "Decisions made in this plan" at the end.

## Global Constraints

- Work on branch `plan-7-scaling-filters`, never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20.
- LF line endings (`.gitattributes` has `* text=auto eol=lf`; `.bat` files stay CRLF).
- Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Licence GPL-2.0-or-later and no code from GPL-3.0 projects (no Magpie code). Third-party shader code only from the six sources named in Tasks 5 to 8, each at its pinned commit, each in its own folder under `third_party/` with its licence text and a `NOTE.txt`. A file whose licence text is not as stated is not used: stop and report.
- Nothing under `obs-studio/` is touched; OBS headers only under `src/engine/`.
- Never start, stop or kill `obs64.exe`.
- Implementers do not run the live or first-run check (they open the capture card; the controller runs them). Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility` or `dist\bin\64bit\yavcu.ini`.
- The program sends no announcement to a screen reader, messages are status bar text, a caveat the user must know is a one-time message box.
- Every control has an accessible name and is reachable from the keyboard.
- All user-visible text is plain English.
- Do not weaken or remove an existing check or tolerance. (Changing a count from eleven to twelve because a twelfth figure is added, or adding "Scaling" to the expected entries of Video, is not weakening.)
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A`, and the UI check lines "the frame tap skipped no frame during the check" and "no window of the check took the keyboard focus" fail now and then. If `ui` fails only on those lines, run it again (up to four runs) and report every run.
- Commit messages end with `Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>`.
- Comments in plain full sentences, tabs for indentation, the surrounding code's style. New source files go into `src/CMakeLists.txt` (tests into `tests/CMakeLists.txt`) next to their neighbours.

### Commands used in every task (PowerShell, in the repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Expected at the end of every task: no compiler warning; ctest entries `unit`, `selftest`, `ui`, `frc` pass; `engine` fails only on the known line. A failure of the build itself prints `Build failed.`.
- Fast unit loop (only the test program):
  ```powershell
  . .\scripts\env.ps1
  & $CMake --build build\app --config RelWithDebInfo --target yavcu_tests
  $env:PATH = "$PWD\dist\bin\64bit;$env:PATH"; .\build\app\tests\RelWithDebInfo\yavcu_tests.exe scaling
  ```
  The argument is a substring of the test names to run; the last line is `N tests, 0 failures` when they pass.
- One check with its report printed: `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode selftest` (or `-Mode ui`). Expected: the report ends with `RESULT: PASS` and `Exit code: 0`.
- Commit (one per task, at its end), for example:
  ```powershell
  git add -A
  git commit -m @'
  <title line>

  Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
  '@
  ```

## File map

| File | Task | Responsibility |
|---|---|---|
| `src/core/scaling.h/.cpp` | 1 | Filter table, sharpness mapping, Lanczos helpers, `PlanScaling` |
| `tests/test_scaling.cpp` | 1 | Unit tests of the above |
| `src/core/settings.h/.cpp`, `tests/test_settings.cpp` | 1 | `[video] scaling, scale_mode, scale_percent`, `[scaling] ...` |
| `src/core/frame_stats.h/.cpp`, `tests/test_frame_stats.cpp` | 2 | Filter in use, its time, failures in `StatsSnapshot` |
| `src/output/shader_compile.h/.cpp` | 2, 5 | `CompileShader`; (5) `ResourceInclude`, `LoadShaderResource` |
| `src/output/scaling_hlsl.h` | 2 | Declares the shared HLSL prelude |
| `src/output/scaling_chain.h/.cpp` | 2, 3 | The chain; own shaders (Bilinear, Nearest, Sharp Bilinear; Lanczos in 3) |
| `src/output/scaling_amd.cpp` | 2 (stub), 5 | Bilinear + CAS, FSR 1 |
| `src/output/scaling_nis_sgsr.cpp` | 2 (stub), 6 | NVIDIA Image Scaling, SGSR |
| `src/output/scaling_anime4k.cpp` | 2 (stub), 7 | Anime4K |
| `src/output/scaling_xbr.cpp` | 2 (stub), 8 | xBR |
| `src/output/presenter.h`, `d3d11_presenter.h/.cpp`, `output_stage.h/.cpp` | 2 | Plumbing |
| `src/app/selftest_common.h`, `src/app/selftest.cpp` | 2 | Shared self-test helpers |
| `src/app/selftest_scaling.h/.cpp` | 2, 3, 5-8 | The self-test's scaling section |
| `src/core/status_text.h/.cpp`, `tests/test_status_text.cpp` | 4 | Filter figure and the four message texts |
| `src/ui/sharpness_dialog.h/.cpp`, `src/ui/scale_factor_dialog.h/.cpp` | 4 | The two dialogs |
| `src/ui/main_window.h/.cpp` | 4 | Menu, notices, figure |
| `src/app/ui_check_scaling.cpp`, `ui_check_sections.h`, `ui_check.cpp`, `ui_check_video.cpp`, `ui_check_status.cpp` | 4 | UI check |
| `scripts/fetch-scaling-shaders.ps1` | 5-8 | Fetches and checks the pinned third-party files |
| `src/app/scaling_shaders.rc.in` | 5-8 | RCDATA resources of the third-party shader files |
| `third_party/fidelityfx-fsr/`, `fidelityfx-cas/`, `nvidia-image-scaling/`, `snapdragon-gsr/`, `anime4k/`, `xbr/` | 5-8 | Third-party code, licence, `NOTE.txt`; the two hand ports |
| `src/app/main.cpp`, `ui_check.h/.cpp`, `scripts/run-check.ps1`, `HANDOFF.md` | 9 | Live check argument, documentation |

---

### Task 1: Core model and planning

**Files:**
- Create: `src/core/scaling.h`, `src/core/scaling.cpp`, `tests/test_scaling.cpp`
- Modify: `src/CMakeLists.txt` (add `core/scaling.h core/scaling.cpp` to `yavcu_core`, after `core/crop.h core/crop.cpp`), `tests/CMakeLists.txt` (add `test_scaling.cpp` after `test_crop.cpp`), `src/core/settings.h`, `src/core/settings.cpp`, `tests/test_settings.cpp`

**Interfaces:**
- Consumes: `yavcu::Size`, `Rect`, `FitRect` (`src/core/geometry.h`); `yavcu::Crop`, `ClampCrop` (`src/core/crop.h`).
- Produces (later tasks use exactly these names): everything in `src/core/scaling.h` below; in `src/core/settings.h` the members `scaling`, `scale_mode`, `scale_percent`, `sharpness_bilinear_cas`, `sharpness_fsr1`, `sharpness_nis`, `sharpness_sgsr`, `scaling_fallback_notice_shown` and the functions `int SharpnessOf(const Settings &s, ScalingFilter filter)`, `void SetSharpness(Settings *s, ScalingFilter filter, int value)`, `ScalingChoice ScalingChoiceOf(const Settings &s)`.

- [ ] **Step 1: Write the header `src/core/scaling.h`** (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/crop.h"
#include "core/geometry.h"

namespace yavcu {

// The filters of Video > Scaling, in menu order. The values are stable: they index tables and bit masks.
enum class ScalingFilter {
	Bilinear = 0,
	Nearest = 1,
	Integer = 2,
	SharpBilinear = 3,
	Lanczos = 4,
	BilinearCas = 5,
	Fsr1 = 6,
	Nis = 7,
	Sgsr = 8,
	Anime4K = 9,
	Xbr = 10,
};
constexpr int kScalingFilterCount = 11;
// The bit of a filter in a mask of filters (StatsSnapshot::scaling_failed).
constexpr uint32_t ScalingBit(ScalingFilter filter)
{
	return 1u << (int)filter;
}

// Video > Scaling > Scale Factor: fit the window (as before plan 7), or the source size times a percentage.
enum class ScaleMode { Fit = 0, Custom = 1 };
constexpr int kScalePercentMin = 25;
constexpr int kScalePercentMax = 800;
constexpr int kScalePercentStep = 5;
constexpr int kScalePercentDefault = 100;

// The authors' default sharpness of the four filters that have one, on the 0 to 100 scale of Sharpness....
constexpr int kDefaultSharpnessCas = 50;
constexpr int kDefaultSharpnessFsr1 = 90;
constexpr int kDefaultSharpnessNis = 50;
constexpr int kDefaultSharpnessSgsr = 100;

struct ScalingFilterInfo {
	const char *menu_text;  // "&Bilinear": the menu entry with its access key
	const char *name;       // "Bilinear": the menu text without '&', used in status bar messages
	const char *short_name; // "Bilinear": the advanced status bar's Filter figure
	const char *ini_value;  // "bilinear": [video] scaling
	bool can_shrink;        // false: while the picture is shrunk, Lanczos is used instead
	bool has_sharpness;     // Video > Scaling > Sharpness... applies
	int fixed_factor;       // 2: first makes exactly twice the source (Anime4K, xBR), then Lanczos to the target; else 0
	int default_sharpness;  // 0 to 100 for a filter with sharpness, -1 otherwise
};

// The table entry of a filter (a value outside the enum is clamped to it).
const ScalingFilterInfo &FilterInfo(ScalingFilter filter);
// The filter at a menu position, 0 to kScalingFilterCount - 1 (clamped).
ScalingFilter FilterAt(int index);
// An ini value, case-insensitive. False, with *filter unchanged, for any other text.
bool ParseScalingFilter(const std::string &text, ScalingFilter *filter);
// "fit" or "custom".
const char *ScaleModeName(ScaleMode mode);
// Case-insensitive. False, with *mode unchanged, for any other text.
bool ParseScaleMode(const std::string &text, ScaleMode *mode);

// The sharpness of Sharpness... (0 to 100, clamped) as the filter's own parameter: Bilinear + CAS 0 to 1 (CAS's
// sharpness); AMD FSR 1 2.0 to 0.0 stops of RCAS (100 is the sharpest, 0 stops); NVIDIA Image Scaling 0 to 1;
// SGSR's edge sharpness 1.0 to 2.0. 0 for a filter without sharpness.
float SharpnessParameter(ScalingFilter filter, int sharpness);

// What the user chose: the filter, the scale mode and percentage, and that filter's sharpness.
struct ScalingChoice {
	ScalingFilter filter = ScalingFilter::Bilinear;
	ScaleMode mode = ScaleMode::Fit;
	int percent = kScalePercentDefault; // used with Custom; clamped to kScalePercentMin..kScalePercentMax
	int sharpness = 0;                   // 0 to 100: the chosen filter's; ignored by a filter without sharpness
	bool operator==(const ScalingChoice &) const = default;
};

// A rectangle in pixels that need not be whole (a part of a picture mapped onto another one).
struct RectF {
	double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
	bool operator==(const RectF &) const = default;
};

// One step of a plan. Pixel k of any picture covers k to k + 1; its centre is k + 0.5.
enum class PassKind {
	Bilinear,      // the bilinear shader (the presenter's before plan 7)
	CopySource,    // copies the whole pixels `input` of the frame into a texture of their size (no filtering)
	Nearest,       // point sampling (Nearest and Integer)
	SharpBilinear, // hard pixel edges at whole multiples, bilinear in between (ScalingPlan::sharp_prescale)
	LanczosH,      // Lanczos, 3 lobes, horizontal; keeps the input's rows
	LanczosV,      // the same, vertical
	Cas,           // AMD CAS at the output size, on the Bilinear pass's result
	FsrEasu,       // AMD FSR 1 EASU to the output size
	FsrRcas,       // AMD FSR 1 RCAS at the output size
	Nis,           // the NVIDIA Image Scaling scaler (a compute shader), then copied into the output
	Sgsr,          // Qualcomm Snapdragon Game Super Resolution 1
	Anime4K,       // Anime4K Upscale CNN x2 (M), all its passes: exactly twice its input
	Xbr,           // xBR level 2 at 2x: exactly twice its input
};

struct ScalingPass {
	PassKind kind = PassKind::Bilinear;
	Size output;               // what this pass writes: a texture of this size, or the visible rectangle for the last pass
	RectF input;               // the part of its input, in the input's pixels, that maps onto the whole output
	Rect readable;             // the input's pixels this pass may read: the crop for the frame, a whole texture otherwise
	float kernel_scale = 1.0f; // LanczosH and LanczosV: the kernel's widening, 1 to kLanczosMaxKernelScale
	bool operator==(const ScalingPass &) const = default;
};

struct ScalingPlan {
	ScalingFilter used = ScalingFilter::Bilinear; // the filter really used
	bool fell_back = false;        // used is Lanczos because the chosen filter only enlarges and the picture is shrunk
	Rect source;                   // the cropped picture, in frame pixels; empty when nothing can be drawn
	Rect target;                   // where the whole picture is drawn, in the picture area's pixels; may reach past it
	Rect visible;                  // the part of target inside the picture area: what is drawn
	RectF visible_source;          // the part of the frame, in frame pixels, that maps onto visible
	int integer_factor = 0;        // Integer: the whole multiple n; 0 otherwise
	Size sharp_prescale{1, 1};     // Sharp Bilinear: the whole multiples per axis; 1, 1 otherwise
	float filter_parameter = 0.0f; // SharpnessParameter(used, the choice's sharpness); 0 after a fallback
	// In order: the first pass reads the frame, every later one the previous pass's output; the last one writes
	// `visible` of the render target. Empty when nothing is drawn.
	std::vector<ScalingPass> passes;
};

// The plan for drawing a frame of frame.w x frame.h with `crop` into a picture area of area.w x area.h.
// Fit: the target is FitRect of the cropped size (Keep Aspect Ratio applies). Custom: the cropped size times the
// percentage, rounded to whole pixels, centred in the area (Keep Aspect Ratio has no effect); a target larger
// than the area is cut off equally on both sides. Shrinking (the target narrower or lower than the cropped
// source) makes a filter that cannot shrink use Lanczos. Integer uses the largest whole multiple n (at least 1)
// that fits the area (Fit) or does not exceed the percentage (Custom), centred. Only the visible part is
// computed: no texture of a pass is wider or higher than the larger of the area and twice the cropped source.
ScalingPlan PlanScaling(Size frame, const Crop &crop, Size area, bool keep_aspect, const ScalingChoice &choice);

constexpr int kLanczosLobes = 3;
constexpr float kLanczosMaxKernelScale = 4.0f;
// The widening of the Lanczos kernel from in_length input pixels to out_length output pixels: 1 when enlarging
// or keeping the size, the shrink factor when shrinking, at most kLanczosMaxKernelScale.
float LanczosKernelScale(double in_length, double out_length);
// The Lanczos weight at x (a distance in input pixels divided by the kernel scale): sinc(x) sinc(x / 3) for
// |x| < 3, else 0. The self-test's processor reference uses it too.
double LanczosWeight(double x);

} // namespace yavcu
```

- [ ] **Step 2: Write the failing unit tests `tests/test_scaling.cpp`** (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>
#include <string>
#include "core/crop.h"
#include "core/geometry.h"
#include "core/scaling.h"

using namespace yavcu;

namespace {

ScalingChoice Choice(ScalingFilter filter, ScaleMode mode = ScaleMode::Fit, int percent = 100, int sharpness = 0)
{
	ScalingChoice c;
	c.filter = filter;
	c.mode = mode;
	c.percent = percent;
	c.sharpness = sharpness;
	return c;
}

// The plan for the 640x360 test pattern without a crop.
ScalingPlan Plan(ScalingFilter filter, int area_w, int area_h, bool keep = true, ScaleMode mode = ScaleMode::Fit,
		 int percent = 100, int sharpness = 0)
{
	return PlanScaling(Size{640, 360}, Crop{}, Size{area_w, area_h}, keep, Choice(filter, mode, percent, sharpness));
}

bool Near(double a, double b, double eps = 1e-9)
{
	return a - b < eps && b - a < eps;
}

bool Same(const RectF &a, const RectF &b)
{
	return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.w, b.w) && Near(a.h, b.h);
}

bool SamePass(const ScalingPass &p, PassKind kind, Size output, RectF input, Rect readable, float kernel = 1.0f)
{
	return p.kind == kind && p.output == output && Same(p.input, input) && p.readable == readable &&
	       Near(p.kernel_scale, kernel, 1e-6);
}

} // namespace

TEST(scaling_filter_table_names_and_values)
{
	const char *menu[] = {"&Bilinear", "&Nearest", "&Integer", "&Sharp Bilinear", "&Lanczos", "Bilinear + &CAS",
			      "AMD &FSR 1", "N&VIDIA Image Scaling", "S&GSR", "&Anime4K", "&xBR"};
	const char *names[] = {"Bilinear", "Nearest", "Integer", "Sharp Bilinear", "Lanczos", "Bilinear + CAS",
			       "AMD FSR 1", "NVIDIA Image Scaling", "SGSR", "Anime4K", "xBR"};
	const char *shorts[] = {"Bilinear", "Nearest", "Integer", "Sharp", "Lanczos", "CAS",
				"FSR 1", "NIS", "SGSR", "Anime4K", "xBR"};
	const char *ini[] = {"bilinear", "nearest", "integer", "sharp_bilinear", "lanczos", "bilinear_cas",
			     "fsr1", "nis", "sgsr", "anime4k", "xbr"};
	CHECK_EQ(kScalingFilterCount, 11);
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const ScalingFilterInfo &info = FilterInfo(FilterAt(i));
		CHECK_EQ((int)FilterAt(i), i);
		CHECK(std::strcmp(info.menu_text, menu[i]) == 0);
		CHECK(std::strcmp(info.name, names[i]) == 0);
		CHECK(std::strcmp(info.short_name, shorts[i]) == 0);
		CHECK(std::strcmp(info.ini_value, ini[i]) == 0);
	}
	CHECK(FilterAt(-3) == ScalingFilter::Bilinear);
	CHECK(FilterAt(99) == ScalingFilter::Xbr);
	CHECK_EQ(ScalingBit(ScalingFilter::Nis), 1u << 7);
}

TEST(scaling_filter_properties)
{
	const bool shrink[] = {true, true, false, true, true, true, false, false, false, false, false};
	const bool sharp[] = {false, false, false, false, false, true, true, true, true, false, false};
	const int factor[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2};
	const int defaults[] = {-1, -1, -1, -1, -1, 50, 90, 50, 100, -1, -1};
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const ScalingFilterInfo &info = FilterInfo(FilterAt(i));
		CHECK_EQ(info.can_shrink, shrink[i]);
		CHECK_EQ(info.has_sharpness, sharp[i]);
		CHECK_EQ(info.fixed_factor, factor[i]);
		CHECK_EQ(info.default_sharpness, defaults[i]);
	}
}

TEST(scaling_menu_access_keys_are_unique)
{
	// The eleven filters, then S&harpness... and Scale Fac&tor... of the same submenu.
	std::set<char> keys = {'h', 't'};
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const char *amp = std::strchr(FilterInfo(FilterAt(i)).menu_text, '&');
		CHECK(amp != nullptr && amp[1] != '\0');
		if (amp)
			keys.insert((char)std::tolower((unsigned char)amp[1]));
	}
	CHECK_EQ(keys.size(), (size_t)13);
}

TEST(scaling_parse_filter)
{
	for (int i = 0; i < kScalingFilterCount; ++i) {
		ScalingFilter f = ScalingFilter::Bilinear;
		CHECK(ParseScalingFilter(FilterInfo(FilterAt(i)).ini_value, &f));
		CHECK(f == FilterAt(i));
	}
	ScalingFilter f = ScalingFilter::Nearest;
	CHECK(ParseScalingFilter("FSR1", &f));
	CHECK(f == ScalingFilter::Fsr1);
	f = ScalingFilter::Nearest;
	CHECK(!ParseScalingFilter("lanczos3", &f));
	CHECK(!ParseScalingFilter("", &f));
	CHECK(f == ScalingFilter::Nearest);
}

TEST(scaling_parse_mode)
{
	ScaleMode m = ScaleMode::Fit;
	CHECK(ParseScaleMode("Custom", &m));
	CHECK(m == ScaleMode::Custom);
	CHECK(ParseScaleMode("fit", &m));
	CHECK(m == ScaleMode::Fit);
	CHECK(!ParseScaleMode("zoom", &m));
	CHECK(m == ScaleMode::Fit);
	CHECK(std::strcmp(ScaleModeName(ScaleMode::Fit), "fit") == 0);
	CHECK(std::strcmp(ScaleModeName(ScaleMode::Custom), "custom") == 0);
}

TEST(scaling_sharpness_mapping)
{
	CHECK_NEAR(SharpnessParameter(ScalingFilter::BilinearCas, 0), 0.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::BilinearCas, 50), 0.5f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::BilinearCas, 100), 1.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Fsr1, 100), 0.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Fsr1, 90), 0.2f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Fsr1, 0), 2.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Nis, 50), 0.5f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Sgsr, 0), 1.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Sgsr, 50), 1.5f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Sgsr, 100), 2.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::BilinearCas, -5), 0.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Fsr1, 150), 0.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Lanczos, 80), 0.0f, 1e-6f);
	CHECK_NEAR(SharpnessParameter(ScalingFilter::Bilinear, 80), 0.0f, 1e-6f);
}

TEST(scaling_fit_target_follows_fitrect)
{
	ScalingPlan p = Plan(ScalingFilter::Bilinear, 1280, 720);
	CHECK(p.used == ScalingFilter::Bilinear && !p.fell_back);
	CHECK(p.source == (Rect{0, 0, 640, 360}));
	CHECK(p.target == (Rect{0, 0, 1280, 720}));
	CHECK(p.visible == p.target);
	CHECK(Same(p.visible_source, RectF{0, 0, 640, 360}));
	CHECK_EQ(p.passes.size(), (size_t)1);
	if (p.passes.size() == 1)
		CHECK(SamePass(p.passes[0], PassKind::Bilinear, Size{1280, 720}, RectF{0, 0, 640, 360}, Rect{0, 0, 640, 360}));
	p = Plan(ScalingFilter::Bilinear, 1280, 1024);
	CHECK(p.target == (Rect{0, 152, 1280, 720}));
	CHECK(p.target == FitRect(640, 360, 1280, 1024, true));
	p = Plan(ScalingFilter::Bilinear, 1280, 1024, false);
	CHECK(p.target == (Rect{0, 0, 1280, 1024}));
	// Nothing cut off: the visible source is the cropped picture exactly.
	p = Plan(ScalingFilter::Bilinear, 1300, 700);
	CHECK(p.target == (Rect{28, 0, 1244, 700}));
	CHECK(p.visible_source == (RectF{0.0, 0.0, 640.0, 360.0}));
}

TEST(scaling_custom_target_is_centred_and_ignores_keep_aspect)
{
	ScalingPlan p = Plan(ScalingFilter::Bilinear, 640, 360, true, ScaleMode::Custom, 50);
	CHECK(p.target == (Rect{160, 90, 320, 180}));
	CHECK(p.visible == p.target);
	CHECK(Same(p.visible_source, RectF{0, 0, 640, 360}));
	p = Plan(ScalingFilter::Bilinear, 640, 360, true, ScaleMode::Custom, 100);
	CHECK(p.target == (Rect{0, 0, 640, 360}));
	p = Plan(ScalingFilter::Bilinear, 1000, 1000, false, ScaleMode::Custom, 100);
	CHECK(p.target == (Rect{180, 320, 640, 360}));
	p = Plan(ScalingFilter::Bilinear, 640, 360, true, ScaleMode::Custom, 10); // clamped to 25 %
	CHECK(p.target == (Rect{240, 135, 160, 90}));
	p = PlanScaling(Size{641, 360}, Crop{}, Size{640, 360}, true, Choice(ScalingFilter::Bilinear, ScaleMode::Custom, 25));
	CHECK(p.target.w == 160 && p.target.h == 90); // 160.25 rounds to 160
}

TEST(scaling_custom_cut_off_edges_give_the_visible_part)
{
	const ScalingPlan p = Plan(ScalingFilter::Nearest, 640, 360, true, ScaleMode::Custom, 300);
	CHECK(p.target == (Rect{-640, -360, 1920, 1080}));
	CHECK(p.visible == (Rect{0, 0, 640, 360}));
	CHECK(Same(p.visible_source, RectF{640.0 / 3.0, 120.0, 640.0 / 3.0, 120.0}));
	CHECK_EQ(p.passes.size(), (size_t)1);
	if (p.passes.size() == 1)
		CHECK(SamePass(p.passes[0], PassKind::Nearest, Size{640, 360}, RectF{640.0 / 3.0, 120.0, 640.0 / 3.0, 120.0},
			       Rect{0, 0, 640, 360}));
}

TEST(scaling_integer_uses_the_largest_whole_multiple)
{
	ScalingPlan p = Plan(ScalingFilter::Integer, 1600, 900);
	CHECK(p.used == ScalingFilter::Integer && !p.fell_back);
	CHECK_EQ(p.integer_factor, 2);
	CHECK(p.target == (Rect{160, 90, 1280, 720}));
	CHECK_EQ(p.passes.size(), (size_t)1);
	if (p.passes.size() == 1)
		CHECK(SamePass(p.passes[0], PassKind::Nearest, Size{1280, 720}, RectF{0, 0, 640, 360}, Rect{0, 0, 640, 360}));
	p = Plan(ScalingFilter::Integer, 1600, 900, false); // Keep Aspect Ratio has no effect
	CHECK(p.target == (Rect{160, 90, 1280, 720}));
	p = Plan(ScalingFilter::Integer, 1920, 1080);
	CHECK_EQ(p.integer_factor, 3);
	CHECK(p.target == (Rect{0, 0, 1920, 1080}));
	p = Plan(ScalingFilter::Integer, 1300, 700);
	CHECK_EQ(p.integer_factor, 1);
	CHECK(p.target == (Rect{330, 170, 640, 360}));
	p = Plan(ScalingFilter::Integer, 1600, 900, true, ScaleMode::Custom, 250);
	CHECK_EQ(p.integer_factor, 2);
	CHECK(p.target == (Rect{160, 90, 1280, 720}));
	p = Plan(ScalingFilter::Integer, 640, 360, true, ScaleMode::Custom, 150);
	CHECK_EQ(p.integer_factor, 1);
	CHECK(p.target == (Rect{0, 0, 640, 360}));
}

TEST(scaling_integer_falls_back_to_lanczos_when_shrinking)
{
	ScalingPlan p = Plan(ScalingFilter::Integer, 320, 180);
	CHECK(p.used == ScalingFilter::Lanczos && p.fell_back);
	CHECK_EQ(p.integer_factor, 0);
	CHECK(p.target == (Rect{0, 0, 320, 180}));
	CHECK_EQ(p.passes.size(), (size_t)2);
	p = Plan(ScalingFilter::Integer, 640, 360, true, ScaleMode::Custom, 50);
	CHECK(p.used == ScalingFilter::Lanczos && p.fell_back);
	CHECK(p.target == (Rect{160, 90, 320, 180}));
}

TEST(scaling_fallback_for_every_filter)
{
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const ScalingFilter f = FilterAt(i);
		const bool can = FilterInfo(f).can_shrink;
		ScalingPlan shrunk = Plan(f, 320, 180);
		CHECK(shrunk.used == (can ? f : ScalingFilter::Lanczos));
		CHECK_EQ(shrunk.fell_back, !can);
		shrunk = Plan(f, 640, 360, true, ScaleMode::Custom, 50);
		CHECK(shrunk.used == (can ? f : ScalingFilter::Lanczos));
		const ScalingPlan enlarged = Plan(f, 1280, 720);
		CHECK(enlarged.used == f);
		CHECK(!enlarged.fell_back);
		const ScalingPlan same = Plan(f, 640, 360, true, ScaleMode::Custom, 100);
		CHECK(same.used == f && !same.fell_back);
	}
}

TEST(scaling_shrinking_in_one_direction_counts)
{
	const ScalingPlan p = Plan(ScalingFilter::Fsr1, 1280, 300, false);
	CHECK(p.target == (Rect{0, 0, 1280, 300}));
	CHECK(p.used == ScalingFilter::Lanczos && p.fell_back);
}

TEST(scaling_sharp_bilinear_whole_multiples_per_axis)
{
	ScalingPlan p = Plan(ScalingFilter::SharpBilinear, 1600, 900);
	CHECK(p.sharp_prescale == (Size{2, 2}));
	CHECK_EQ(p.passes.size(), (size_t)1);
	if (p.passes.size() == 1)
		CHECK(p.passes[0].kind == PassKind::SharpBilinear);
	p = Plan(ScalingFilter::SharpBilinear, 1600, 1000, false);
	CHECK(p.sharp_prescale == (Size{2, 2}));
	p = Plan(ScalingFilter::SharpBilinear, 2000, 1100, false);
	CHECK(p.sharp_prescale == (Size{3, 3}));
	p = Plan(ScalingFilter::SharpBilinear, 2000, 400, false);
	CHECK(p.sharp_prescale == (Size{3, 1}));
	p = Plan(ScalingFilter::SharpBilinear, 320, 180); // acts as Bilinear: multiples of 1, no fallback
	CHECK(p.used == ScalingFilter::SharpBilinear && !p.fell_back);
	CHECK(p.sharp_prescale == (Size{1, 1}));
	CHECK(Plan(ScalingFilter::Bilinear, 1600, 900).sharp_prescale == (Size{1, 1}));
}

TEST(scaling_lanczos_passes_and_kernel_widths)
{
	ScalingPlan p = Plan(ScalingFilter::Lanczos, 1280, 720);
	CHECK_EQ(p.passes.size(), (size_t)2);
	if (p.passes.size() == 2) {
		CHECK(SamePass(p.passes[0], PassKind::LanczosH, Size{1280, 360}, RectF{0, 0, 640, 360}, Rect{0, 0, 640, 360}, 1.0f));
		CHECK(SamePass(p.passes[1], PassKind::LanczosV, Size{1280, 720}, RectF{0, 0, 1280, 360}, Rect{0, 0, 1280, 360}, 1.0f));
	}
	p = Plan(ScalingFilter::Lanczos, 320, 180);
	CHECK_EQ(p.passes.size(), (size_t)2);
	if (p.passes.size() == 2) {
		CHECK(SamePass(p.passes[0], PassKind::LanczosH, Size{320, 360}, RectF{0, 0, 640, 360}, Rect{0, 0, 640, 360}, 2.0f));
		CHECK(SamePass(p.passes[1], PassKind::LanczosV, Size{320, 180}, RectF{0, 0, 320, 360}, Rect{0, 0, 320, 360}, 2.0f));
	}
	p = Plan(ScalingFilter::Lanczos, 64, 36); // a tenth: the kernel stays at 4 times
	CHECK_EQ(p.passes.size(), (size_t)2);
	if (p.passes.size() == 2) {
		CHECK_NEAR(p.passes[0].kernel_scale, 4.0f, 1e-6f);
		CHECK_NEAR(p.passes[1].kernel_scale, 4.0f, 1e-6f);
	}
	// Cut-off edges: the first pass keeps only the rows the second one reads (3 lobes plus one row of margin).
	p = Plan(ScalingFilter::Lanczos, 640, 360, true, ScaleMode::Custom, 300);
	CHECK_EQ(p.passes.size(), (size_t)2);
	if (p.passes.size() == 2) {
		CHECK(SamePass(p.passes[0], PassKind::LanczosH, Size{640, 128}, RectF{640.0 / 3.0, 116, 640.0 / 3.0, 128},
			       Rect{0, 0, 640, 360}, 1.0f));
		CHECK(SamePass(p.passes[1], PassKind::LanczosV, Size{640, 360}, RectF{0, 4, 640, 120}, Rect{0, 0, 640, 128}, 1.0f));
	}
}

TEST(scaling_lanczos_kernel_scale_and_weight)
{
	CHECK_NEAR(LanczosKernelScale(100, 100), 1.0f, 1e-6f);
	CHECK_NEAR(LanczosKernelScale(100, 200), 1.0f, 1e-6f);
	CHECK_NEAR(LanczosKernelScale(100, 50), 2.0f, 1e-6f);
	CHECK_NEAR(LanczosKernelScale(100, 30), 100.0f / 30.0f, 1e-5f);
	CHECK_NEAR(LanczosKernelScale(100, 10), 4.0f, 1e-6f);
	CHECK_NEAR(LanczosKernelScale(0, 10), 1.0f, 1e-6f);
	CHECK_NEAR(LanczosWeight(0.0), 1.0, 1e-12);
	CHECK_NEAR(LanczosWeight(1.0), 0.0, 1e-12);
	CHECK_NEAR(LanczosWeight(2.0), 0.0, 1e-12);
	CHECK_NEAR(LanczosWeight(3.0), 0.0, 1e-12);
	CHECK_NEAR(LanczosWeight(3.5), 0.0, 1e-12);
	CHECK_NEAR(LanczosWeight(0.5), 0.6079271018540267, 1e-9);
	CHECK_NEAR(LanczosWeight(-0.5), 0.6079271018540267, 1e-9);
	CHECK_NEAR(LanczosWeight(1.5), -0.1350949115231170, 1e-9);
}

TEST(scaling_vendor_filter_passes)
{
	const Rect whole_src{0, 0, 640, 360};
	const Rect whole_out{0, 0, 1280, 720};
	ScalingPlan p = Plan(ScalingFilter::BilinearCas, 1280, 720, true, ScaleMode::Fit, 100, 50);
	CHECK_EQ(p.passes.size(), (size_t)2);
	CHECK_NEAR(p.filter_parameter, 0.5f, 1e-6f);
	if (p.passes.size() == 2) {
		CHECK(SamePass(p.passes[0], PassKind::Bilinear, Size{1280, 720}, RectF{0, 0, 640, 360}, whole_src));
		CHECK(SamePass(p.passes[1], PassKind::Cas, Size{1280, 720}, RectF{0, 0, 1280, 720}, whole_out));
	}
	p = Plan(ScalingFilter::Fsr1, 1280, 720, true, ScaleMode::Fit, 100, 90);
	CHECK_EQ(p.passes.size(), (size_t)3);
	CHECK_NEAR(p.filter_parameter, 0.2f, 1e-6f);
	if (p.passes.size() == 3) {
		CHECK(SamePass(p.passes[0], PassKind::CopySource, Size{640, 360}, RectF{0, 0, 640, 360}, whole_src));
		CHECK(SamePass(p.passes[1], PassKind::FsrEasu, Size{1280, 720}, RectF{0, 0, 640, 360}, whole_src));
		CHECK(SamePass(p.passes[2], PassKind::FsrRcas, Size{1280, 720}, RectF{0, 0, 1280, 720}, whole_out));
	}
	p = Plan(ScalingFilter::Nis, 1280, 720);
	CHECK_EQ(p.passes.size(), (size_t)2);
	if (p.passes.size() == 2) {
		CHECK(SamePass(p.passes[0], PassKind::CopySource, Size{640, 360}, RectF{0, 0, 640, 360}, whole_src));
		CHECK(SamePass(p.passes[1], PassKind::Nis, Size{1280, 720}, RectF{0, 0, 640, 360}, whole_src));
	}
	p = Plan(ScalingFilter::Sgsr, 1280, 720);
	CHECK_EQ(p.passes.size(), (size_t)2);
	if (p.passes.size() == 2) {
		CHECK(SamePass(p.passes[0], PassKind::CopySource, Size{640, 360}, RectF{0, 0, 640, 360}, whole_src));
		CHECK(SamePass(p.passes[1], PassKind::Sgsr, Size{1280, 720}, RectF{0, 0, 640, 360}, whole_src));
	}
	// Cut-off edges: FSR copies the visible part with 4 pixels of margin; NIS takes it rounded to whole pixels.
	p = Plan(ScalingFilter::Fsr1, 640, 360, true, ScaleMode::Custom, 300);
	CHECK_EQ(p.passes.size(), (size_t)3);
	if (p.passes.size() == 3) {
		CHECK(SamePass(p.passes[0], PassKind::CopySource, Size{222, 128}, RectF{209, 116, 222, 128}, whole_src));
		CHECK(SamePass(p.passes[1], PassKind::FsrEasu, Size{640, 360}, RectF{640.0 / 3.0 - 209.0, 4, 640.0 / 3.0, 120},
			       Rect{0, 0, 222, 128}));
	}
	p = Plan(ScalingFilter::Nis, 640, 360, true, ScaleMode::Custom, 300);
	CHECK_EQ(p.passes.size(), (size_t)2);
	if (p.passes.size() == 2) {
		CHECK(SamePass(p.passes[0], PassKind::CopySource, Size{214, 120}, RectF{213, 120, 214, 120}, whole_src));
		CHECK(SamePass(p.passes[1], PassKind::Nis, Size{640, 360}, RectF{0, 0, 214, 120}, Rect{0, 0, 214, 120}));
	}
}

TEST(scaling_fixed_factor_filters_make_twice_the_source)
{
	for (const ScalingFilter f : {ScalingFilter::Anime4K, ScalingFilter::Xbr}) {
		const PassKind kind = f == ScalingFilter::Anime4K ? PassKind::Anime4K : PassKind::Xbr;
		ScalingPlan p = Plan(f, 1280, 720);
		CHECK_EQ(p.passes.size(), (size_t)4);
		if (p.passes.size() == 4) {
			CHECK(SamePass(p.passes[0], PassKind::CopySource, Size{640, 360}, RectF{0, 0, 640, 360}, Rect{0, 0, 640, 360}));
			CHECK(SamePass(p.passes[1], kind, Size{1280, 720}, RectF{0, 0, 640, 360}, Rect{0, 0, 640, 360}));
			CHECK(SamePass(p.passes[2], PassKind::LanczosH, Size{1280, 720}, RectF{0, 0, 1280, 720}, Rect{0, 0, 1280, 720}, 1.0f));
			CHECK(SamePass(p.passes[3], PassKind::LanczosV, Size{1280, 720}, RectF{0, 0, 1280, 720}, Rect{0, 0, 1280, 720}, 1.0f));
		}
		// 1.5 times the source: twice, then Lanczos shrinks by 4/3 with a kernel widened as much.
		p = Plan(f, 960, 540);
		CHECK(p.used == f);
		CHECK_EQ(p.passes.size(), (size_t)4);
		if (p.passes.size() == 4) {
			CHECK(p.passes[1].output == (Size{1280, 720}));
			CHECK(SamePass(p.passes[2], PassKind::LanczosH, Size{960, 720}, RectF{0, 0, 1280, 720}, Rect{0, 0, 1280, 720},
				       4.0f / 3.0f));
			CHECK(SamePass(p.passes[3], PassKind::LanczosV, Size{960, 540}, RectF{0, 0, 960, 720}, Rect{0, 0, 960, 720},
				       4.0f / 3.0f));
		}
		// Cut-off edges: only the visible part with 12 pixels of margin is doubled.
		p = Plan(f, 640, 360, true, ScaleMode::Custom, 300);
		CHECK_EQ(p.passes.size(), (size_t)4);
		if (p.passes.size() == 4) {
			CHECK(SamePass(p.passes[0], PassKind::CopySource, Size{238, 144}, RectF{201, 108, 238, 144}, Rect{0, 0, 640, 360}));
			CHECK(SamePass(p.passes[1], kind, Size{476, 288}, RectF{0, 0, 238, 144}, Rect{0, 0, 238, 144}));
			CHECK(SamePass(p.passes[2], PassKind::LanczosH, Size{640, 248},
				       RectF{2.0 * (640.0 / 3.0 - 201.0), 20, 2.0 * 640.0 / 3.0, 248}, Rect{0, 0, 476, 288}, 1.0f));
			CHECK(SamePass(p.passes[3], PassKind::LanczosV, Size{640, 360}, RectF{0, 4, 640, 240}, Rect{0, 0, 640, 248}, 1.0f));
		}
	}
}

TEST(scaling_crop_is_the_source)
{
	const ScalingPlan p = PlanScaling(Size{640, 360}, Crop{40, 20, 40, 20}, Size{1120, 640}, true,
					  Choice(ScalingFilter::Bilinear));
	CHECK(p.source == (Rect{40, 20, 560, 320}));
	CHECK(p.target == (Rect{0, 0, 1120, 640}));
	CHECK(Same(p.visible_source, RectF{40, 20, 560, 320}));
	CHECK_EQ(p.passes.size(), (size_t)1);
	if (p.passes.size() == 1)
		CHECK(p.passes[0].readable == (Rect{40, 20, 560, 320}));
}

TEST(scaling_empty_sizes_give_no_passes)
{
	ScalingPlan p = PlanScaling(Size{0, 0}, Crop{}, Size{640, 360}, true, Choice(ScalingFilter::Fsr1));
	CHECK(p.passes.empty());
	CHECK(p.visible == Rect{});
	CHECK(p.source == Rect{});
	p = PlanScaling(Size{640, 360}, Crop{}, Size{0, 0}, true, Choice(ScalingFilter::Fsr1));
	CHECK(p.passes.empty());
	CHECK(p.visible == Rect{});
}

TEST(scaling_no_texture_is_larger_than_the_area_or_twice_the_source)
{
	struct Setup {
		Size area;
		ScaleMode mode;
		int percent;
	};
	const Setup setups[] = {{{1920, 1080}, ScaleMode::Fit, 100},   {{320, 180}, ScaleMode::Fit, 100},
				{{640, 360}, ScaleMode::Custom, 300},  {{1920, 1080}, ScaleMode::Custom, 800},
				{{640, 360}, ScaleMode::Custom, 25},   {{3840, 2160}, ScaleMode::Fit, 100}};
	for (int i = 0; i < kScalingFilterCount; ++i)
		for (const Setup &s : setups) {
			const ScalingPlan p = Plan(FilterAt(i), s.area.w, s.area.h, true, s.mode, s.percent);
			CHECK(!p.passes.empty());
			for (size_t k = 0; k + 1 < p.passes.size(); ++k) {
				CHECK(p.passes[k].output.w <= std::max(s.area.w, 2 * 640));
				CHECK(p.passes[k].output.h <= std::max(s.area.h, 2 * 360));
				CHECK(p.passes[k].output.w >= 1 && p.passes[k].output.h >= 1);
			}
			if (!p.passes.empty())
				CHECK(p.passes.back().output == (Size{p.visible.w, p.visible.h}));
		}
}

TEST(scaling_filter_parameter_follows_the_filter_used)
{
	CHECK_NEAR(Plan(ScalingFilter::Fsr1, 1280, 720, true, ScaleMode::Fit, 100, 90).filter_parameter, 0.2f, 1e-6f);
	CHECK_NEAR(Plan(ScalingFilter::Fsr1, 320, 180, true, ScaleMode::Fit, 100, 90).filter_parameter, 0.0f, 1e-6f);
	CHECK_NEAR(Plan(ScalingFilter::Sgsr, 1280, 720, true, ScaleMode::Fit, 100, 100).filter_parameter, 2.0f, 1e-6f);
	CHECK_NEAR(Plan(ScalingFilter::Nearest, 1280, 720, true, ScaleMode::Fit, 100, 100).filter_parameter, 0.0f, 1e-6f);
}
```

  Where the cut-off numbers come from: at 300 % the visible source is x 213.333 to 426.667 and y 120 to 240. FSR 1 copies it with 4 pixels of margin: x `floor(213.333) - 4` = 209 to `ceil(426.667) + 4` = 431 (width 222), y 116 to 244 (height 128). NIS rounds it: x 213 to 427 (width 214), y 120 to 240 (height 120). Anime4K and xBR take 12 pixels of margin: x 201 to 439 (width 238), y 108 to 252 (height 144).

- [ ] **Step 3: Add the files to the CMake lists and run the tests to see them fail.** In `src/CMakeLists.txt` add `core/scaling.h core/scaling.cpp` to `yavcu_core`; in `tests/CMakeLists.txt` add `test_scaling.cpp`. Run the fast unit loop (see Commands). Expected: the build stops with `fatal error C1083: Cannot open include file: 'core/scaling.h'` or, once the header exists, with unresolved externals for `PlanScaling` and the other functions.

- [ ] **Step 4: Implement `src/core/scaling.cpp`** (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/scaling.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>

namespace yavcu {

namespace {

constexpr ScalingFilterInfo kFilters[kScalingFilterCount] = {
	{"&Bilinear", "Bilinear", "Bilinear", "bilinear", true, false, 0, -1},
	{"&Nearest", "Nearest", "Nearest", "nearest", true, false, 0, -1},
	{"&Integer", "Integer", "Integer", "integer", false, false, 0, -1},
	{"&Sharp Bilinear", "Sharp Bilinear", "Sharp", "sharp_bilinear", true, false, 0, -1},
	{"&Lanczos", "Lanczos", "Lanczos", "lanczos", true, false, 0, -1},
	{"Bilinear + &CAS", "Bilinear + CAS", "CAS", "bilinear_cas", true, true, 0, kDefaultSharpnessCas},
	{"AMD &FSR 1", "AMD FSR 1", "FSR 1", "fsr1", false, true, 0, kDefaultSharpnessFsr1},
	{"N&VIDIA Image Scaling", "NVIDIA Image Scaling", "NIS", "nis", false, true, 0, kDefaultSharpnessNis},
	{"S&GSR", "SGSR", "SGSR", "sgsr", false, true, 0, kDefaultSharpnessSgsr},
	{"&Anime4K", "Anime4K", "Anime4K", "anime4k", false, false, 2, -1},
	{"&xBR", "xBR", "xBR", "xbr", false, false, 2, -1},
};

// Margins, in source pixels, of the part copied for the filters that sample with their own code: FSR 1 and SGSR
// read up to 2 pixels around a position, Anime4K's seven 3x3 layers 7 (plus the Lanczos step's reach).
constexpr int kVendorMargin = 4;
constexpr int kFixedFactorMargin = 12;

std::string Lower(const std::string &text)
{
	std::string out = text;
	for (char &c : out)
		c = (char)std::tolower((unsigned char)c);
	return out;
}

Rect Intersect(const Rect &a, const Rect &b)
{
	const int x0 = std::max(a.x, b.x);
	const int y0 = std::max(a.y, b.y);
	const int x1 = std::min(a.x + a.w, b.x + b.w);
	const int y1 = std::min(a.y + a.h, b.y + b.h);
	if (x1 <= x0 || y1 <= y0)
		return {};
	return {x0, y0, x1 - x0, y1 - y0};
}

RectF ToF(const Rect &r)
{
	return {(double)r.x, (double)r.y, (double)r.w, (double)r.h};
}

Rect Whole(Size s)
{
	return {0, 0, s.w, s.h};
}

// The whole pixels that cover `part`, widened by `margin` on each side, inside `limit`; at least one pixel.
Rect Cover(const RectF &part, int margin, const Rect &limit)
{
	const int x0 = std::max(limit.x, (int)std::floor(part.x) - margin);
	const int y0 = std::max(limit.y, (int)std::floor(part.y) - margin);
	const int x1 = std::min(limit.x + limit.w, (int)std::ceil(part.x + part.w) + margin);
	const int y1 = std::min(limit.y + limit.h, (int)std::ceil(part.y + part.h) + margin);
	return {x0, y0, std::max(x1 - x0, 1), std::max(y1 - y0, 1)};
}

// `part` rounded to whole pixels, inside `limit`; at least one pixel.
Rect Round(const RectF &part, const Rect &limit)
{
	const int x0 = std::clamp((int)std::lround(part.x), limit.x, limit.x + limit.w - 1);
	const int y0 = std::clamp((int)std::lround(part.y), limit.y, limit.y + limit.h - 1);
	const int x1 = std::clamp((int)std::lround(part.x + part.w), x0 + 1, limit.x + limit.w);
	const int y1 = std::clamp((int)std::lround(part.y + part.h), y0 + 1, limit.y + limit.h);
	return {x0, y0, x1 - x0, y1 - y0};
}

// `part` in the pixels of a texture that holds `origin` of the frame, enlarged `scale` times.
RectF Shift(const RectF &part, const Rect &origin, double scale)
{
	return {(part.x - origin.x) * scale, (part.y - origin.y) * scale, part.w * scale, part.h * scale};
}

void Add(ScalingPlan *plan, PassKind kind, Size output, const RectF &input, const Rect &readable, float kernel = 1.0f)
{
	ScalingPass pass;
	pass.kind = kind;
	pass.output = output;
	pass.input = input;
	pass.readable = readable;
	pass.kernel_scale = kernel;
	plan->passes.push_back(pass);
}

// The two Lanczos passes from `in` (of an input whose readable pixels are `readable`) to `out`. The first pass
// keeps only the input rows the second one reads: 3 lobes of the widened kernel plus one row.
void AddLanczos(ScalingPlan *plan, const RectF &in, const Rect &readable, Size out)
{
	const float kx = LanczosKernelScale(in.w, out.w);
	const float ky = LanczosKernelScale(in.h, out.h);
	const double reach = kLanczosLobes * (double)ky + 1.0;
	const int y0 = std::max(readable.y, (int)std::floor(in.y - reach));
	const int y1 = std::min(readable.y + readable.h, (int)std::ceil(in.y + in.h + reach));
	const Size rows{out.w, y1 - y0};
	Add(plan, PassKind::LanczosH, rows, RectF{in.x, (double)y0, in.w, (double)(y1 - y0)}, readable, kx);
	Add(plan, PassKind::LanczosV, out, RectF{0.0, in.y - y0, (double)out.w, in.h}, Whole(rows), ky);
}

} // namespace

const ScalingFilterInfo &FilterInfo(ScalingFilter filter)
{
	return kFilters[std::clamp((int)filter, 0, kScalingFilterCount - 1)];
}

ScalingFilter FilterAt(int index)
{
	return (ScalingFilter)std::clamp(index, 0, kScalingFilterCount - 1);
}

bool ParseScalingFilter(const std::string &text, ScalingFilter *filter)
{
	const std::string lower = Lower(text);
	for (int i = 0; i < kScalingFilterCount; ++i)
		if (lower == kFilters[i].ini_value) {
			*filter = FilterAt(i);
			return true;
		}
	return false;
}

const char *ScaleModeName(ScaleMode mode)
{
	return mode == ScaleMode::Custom ? "custom" : "fit";
}

bool ParseScaleMode(const std::string &text, ScaleMode *mode)
{
	const std::string lower = Lower(text);
	if (lower == "fit") {
		*mode = ScaleMode::Fit;
		return true;
	}
	if (lower == "custom") {
		*mode = ScaleMode::Custom;
		return true;
	}
	return false;
}

float SharpnessParameter(ScalingFilter filter, int sharpness)
{
	const float s = (float)std::clamp(sharpness, 0, 100) / 100.0f;
	switch (filter) {
	case ScalingFilter::BilinearCas:
		return s;
	case ScalingFilter::Fsr1:
		return 2.0f * (1.0f - s);
	case ScalingFilter::Nis:
		return s;
	case ScalingFilter::Sgsr:
		return 1.0f + s;
	default:
		return 0.0f;
	}
}

float LanczosKernelScale(double in_length, double out_length)
{
	if (in_length <= 0.0 || out_length <= 0.0 || out_length >= in_length)
		return 1.0f;
	return (float)std::min(in_length / out_length, (double)kLanczosMaxKernelScale);
}

double LanczosWeight(double x)
{
	x = std::abs(x);
	if (x < 1e-9)
		return 1.0;
	if (x >= kLanczosLobes)
		return 0.0;
	const double px = std::numbers::pi * x;
	return kLanczosLobes * std::sin(px) * std::sin(px / kLanczosLobes) / (px * px);
}

ScalingPlan PlanScaling(Size frame, const Crop &crop, Size area, bool keep_aspect, const ScalingChoice &choice)
{
	ScalingPlan plan;
	plan.used = choice.filter;
	if (frame.w <= 0 || frame.h <= 0 || area.w <= 0 || area.h <= 0)
		return plan;
	const Crop c = ClampCrop(crop, frame.w, frame.h);
	const Rect src{c.left, c.top, frame.w - c.left - c.right, frame.h - c.top - c.bottom};
	if (src.w <= 0 || src.h <= 0)
		return plan;
	plan.source = src;

	const int percent = std::clamp(choice.percent, kScalePercentMin, kScalePercentMax);
	Rect base;
	if (choice.mode == ScaleMode::Custom) {
		const int w = std::max(1, (int)(((int64_t)src.w * percent + 50) / 100));
		const int h = std::max(1, (int)(((int64_t)src.h * percent + 50) / 100));
		base = {(area.w - w) / 2, (area.h - h) / 2, w, h};
	} else {
		base = FitRect(src.w, src.h, area.w, area.h, keep_aspect);
	}
	const bool shrinking = base.w < src.w || base.h < src.h;
	if (shrinking && !FilterInfo(choice.filter).can_shrink) {
		plan.used = ScalingFilter::Lanczos;
		plan.fell_back = true;
	}
	plan.target = base;
	if (plan.used == ScalingFilter::Integer) {
		const int n = std::max(1, choice.mode == ScaleMode::Custom ? percent / 100 : std::min(area.w / src.w, area.h / src.h));
		plan.integer_factor = n;
		plan.target = {(area.w - n * src.w) / 2, (area.h - n * src.h) / 2, n * src.w, n * src.h};
	}
	if (plan.used == ScalingFilter::SharpBilinear)
		plan.sharp_prescale = Size{std::max(1, plan.target.w / src.w), std::max(1, plan.target.h / src.h)};
	plan.filter_parameter = plan.fell_back ? 0.0f : SharpnessParameter(plan.used, choice.sharpness);

	plan.visible = Intersect(plan.target, Rect{0, 0, area.w, area.h});
	const Rect &t = plan.target;
	const Rect &v = plan.visible;
	if (v.w <= 0 || v.h <= 0)
		return plan;
	if (v == t) {
		plan.visible_source = ToF(src); // nothing is cut off: the cropped picture exactly
	} else {
		const double sx = (double)src.w / t.w;
		const double sy = (double)src.h / t.h;
		plan.visible_source = {src.x + (v.x - t.x) * sx, src.y + (v.y - t.y) * sy, v.w * sx, v.h * sy};
	}
	const RectF &vs = plan.visible_source;
	const Size out{v.w, v.h};

	switch (plan.used) {
	case ScalingFilter::Bilinear:
		Add(&plan, PassKind::Bilinear, out, vs, src);
		break;
	case ScalingFilter::Nearest:
	case ScalingFilter::Integer:
		Add(&plan, PassKind::Nearest, out, vs, src);
		break;
	case ScalingFilter::SharpBilinear:
		Add(&plan, PassKind::SharpBilinear, out, vs, src);
		break;
	case ScalingFilter::Lanczos:
		AddLanczos(&plan, vs, src, out);
		break;
	case ScalingFilter::BilinearCas:
		Add(&plan, PassKind::Bilinear, out, vs, src);
		Add(&plan, PassKind::Cas, out, ToF(Whole(out)), Whole(out));
		break;
	case ScalingFilter::Fsr1: {
		const Rect r = Cover(vs, kVendorMargin, src);
		Add(&plan, PassKind::CopySource, Size{r.w, r.h}, ToF(r), src);
		Add(&plan, PassKind::FsrEasu, out, Shift(vs, r, 1.0), Whole(Size{r.w, r.h}));
		Add(&plan, PassKind::FsrRcas, out, ToF(Whole(out)), Whole(out));
		break;
	}
	case ScalingFilter::Nis: {
		const Rect r = Round(vs, src);
		Add(&plan, PassKind::CopySource, Size{r.w, r.h}, ToF(r), src);
		Add(&plan, PassKind::Nis, out, ToF(Whole(Size{r.w, r.h})), Whole(Size{r.w, r.h}));
		break;
	}
	case ScalingFilter::Sgsr: {
		const Rect r = Cover(vs, kVendorMargin, src);
		Add(&plan, PassKind::CopySource, Size{r.w, r.h}, ToF(r), src);
		Add(&plan, PassKind::Sgsr, out, Shift(vs, r, 1.0), Whole(Size{r.w, r.h}));
		break;
	}
	case ScalingFilter::Anime4K:
	case ScalingFilter::Xbr: {
		const Rect r = Cover(vs, kFixedFactorMargin, src);
		const Size twice{2 * r.w, 2 * r.h};
		Add(&plan, PassKind::CopySource, Size{r.w, r.h}, ToF(r), src);
		Add(&plan, plan.used == ScalingFilter::Anime4K ? PassKind::Anime4K : PassKind::Xbr, twice,
		    ToF(Whole(Size{r.w, r.h})), Whole(Size{r.w, r.h}));
		AddLanczos(&plan, Shift(vs, r, 2.0), Whole(twice), out);
		break;
	}
	}
	return plan;
}

} // namespace yavcu
```

- [ ] **Step 5: Run the scaling tests.** Fast unit loop with the filter `scaling`. Expected: every `scaling_*` test `[PASS]`, last line `22 tests, 0 failures`.

- [ ] **Step 6: Write the failing settings tests.** Append to `tests/test_settings.cpp` (after the last test):

```cpp
TEST(settings_scaling_defaults)
{
	const Settings s;
	CHECK(s.scaling == yavcu::ScalingFilter::Bilinear);
	CHECK(s.scale_mode == yavcu::ScaleMode::Fit);
	CHECK_EQ(s.scale_percent, 100);
	CHECK_EQ(s.sharpness_bilinear_cas, 50);
	CHECK_EQ(s.sharpness_fsr1, 90);
	CHECK_EQ(s.sharpness_nis, 50);
	CHECK_EQ(s.sharpness_sgsr, 100);
	CHECK_EQ(s.scaling_fallback_notice_shown, false);
	CHECK_EQ(yavcu::SharpnessOf(s, yavcu::ScalingFilter::Fsr1), 90);
	CHECK_EQ(yavcu::SharpnessOf(s, yavcu::ScalingFilter::Nearest), -1);
	const yavcu::ScalingChoice c = yavcu::ScalingChoiceOf(s);
	CHECK(c.filter == yavcu::ScalingFilter::Bilinear && c.mode == yavcu::ScaleMode::Fit && c.percent == 100 && c.sharpness == 0);
}

TEST(settings_scaling_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	Settings a;
	a.scaling = yavcu::ScalingFilter::Fsr1;
	a.scale_mode = yavcu::ScaleMode::Custom;
	a.scale_percent = 150;
	a.sharpness_bilinear_cas = 10;
	a.sharpness_fsr1 = 20;
	a.sharpness_nis = 30;
	a.sharpness_sgsr = 40;
	a.scaling_fallback_notice_shown = true;
	CHECK(SaveSettings(path, a));
	const QByteArray text = ReadBytes(path);
	CHECK(text.contains("crop_right=0\nscaling=fsr1\nscale_mode=custom\nscale_percent=150\n"));
	CHECK(text.contains("[scaling]\nsharpness_bilinear_cas=10\nsharpness_fsr1=20\nsharpness_nis=30\nsharpness_sgsr=40\n"
			    "fallback_notice_shown=true\n"));
	Settings b;
	QStringList warnings;
	CHECK(LoadSettings(path, &b, &warnings) == LoadResult::Loaded);
	CHECK(a == b);
	CHECK(warnings.isEmpty());
	const yavcu::ScalingChoice c = yavcu::ScalingChoiceOf(b);
	CHECK(c.filter == yavcu::ScalingFilter::Fsr1 && c.mode == yavcu::ScaleMode::Custom && c.percent == 150 && c.sharpness == 20);
}

TEST(settings_every_scaling_filter_round_trips)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	for (int i = 0; i < yavcu::kScalingFilterCount; ++i) {
		Settings a;
		a.scaling = yavcu::FilterAt(i);
		CHECK(SaveSettings(path, a));
		Settings b;
		CHECK(LoadSettings(path, &b) == LoadResult::Loaded);
		CHECK(b.scaling == yavcu::FilterAt(i));
	}
}

TEST(settings_bad_scaling_values_fall_back)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[video]\nscaling=lanczos3\nscale_mode=zoom\nscale_percent=20\n"
			       "[scaling]\nsharpness_fsr1=101\nsharpness_nis=-1\nfallback_notice_shown=perhaps\nsharpness_sgsr=70\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.scaling == yavcu::ScalingFilter::Bilinear); // an unknown value reads as bilinear
	CHECK(s.scale_mode == yavcu::ScaleMode::Fit);
	CHECK_EQ(s.scale_percent, 100);
	CHECK_EQ(s.sharpness_fsr1, 90);
	CHECK_EQ(s.sharpness_nis, 50);
	CHECK_EQ(s.scaling_fallback_notice_shown, false);
	CHECK_EQ(s.sharpness_sgsr, 70); // the rest of the section is kept
	CHECK_EQ(warnings.size(), 6);
}

TEST(settings_scaling_values_are_read_without_case_and_any_whole_percent)
{
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const QString path = dir.filePath("yavcu.ini");
	CHECK(WriteBytes(path, "[video]\nscaling=FSR1\nscale_mode=CUSTOM\nscale_percent=103\n"));
	Settings s;
	QStringList warnings;
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK(s.scaling == yavcu::ScalingFilter::Fsr1);
	CHECK(s.scale_mode == yavcu::ScaleMode::Custom);
	CHECK_EQ(s.scale_percent, 103);
	CHECK(warnings.isEmpty());
	CHECK(WriteBytes(path, "[video]\nscale_percent=805\n"));
	CHECK(LoadSettings(path, &s, &warnings) == LoadResult::Loaded);
	CHECK_EQ(s.scale_percent, 100);
}

TEST(settings_set_sharpness_clamps_and_ignores_filters_without_it)
{
	Settings s;
	yavcu::SetSharpness(&s, yavcu::ScalingFilter::Nis, 150);
	CHECK_EQ(s.sharpness_nis, 100);
	yavcu::SetSharpness(&s, yavcu::ScalingFilter::BilinearCas, -4);
	CHECK_EQ(s.sharpness_bilinear_cas, 0);
	yavcu::SetSharpness(&s, yavcu::ScalingFilter::Sgsr, 35);
	CHECK_EQ(s.sharpness_sgsr, 35);
	const Settings before = s;
	yavcu::SetSharpness(&s, yavcu::ScalingFilter::Lanczos, 10);
	CHECK(s == before);
	s.scaling = yavcu::ScalingFilter::Sgsr;
	CHECK_EQ(yavcu::ScalingChoiceOf(s).sharpness, 35);
}
```

  Run the fast unit loop with the filter `settings`. Expected: the build fails (`'scaling': is not a member of 'yavcu::Settings'`).

- [ ] **Step 7: Implement the settings.** In `src/core/settings.h` add `#include "core/scaling.h"` after `#include "core/framegen.h"`, and after `int crop_right = 0;`:

```cpp
	// Video > Scaling (core/scaling.h): the chosen filter, the scale mode, the custom percentage (kept while the
	// mode is fit), the sharpness of each filter that has one (0 to 100), and the one-time notice that a filter
	// which only enlarges was replaced by Lanczos.
	ScalingFilter scaling = ScalingFilter::Bilinear;
	ScaleMode scale_mode = ScaleMode::Fit;
	int scale_percent = kScalePercentDefault;
	int sharpness_bilinear_cas = kDefaultSharpnessCas;
	int sharpness_fsr1 = kDefaultSharpnessFsr1;
	int sharpness_nis = kDefaultSharpnessNis;
	int sharpness_sgsr = kDefaultSharpnessSgsr;
	bool scaling_fallback_notice_shown = false;
```

  and before `} // namespace yavcu`:

```cpp
// The sharpness kept for a filter, 0 to 100; -1 for a filter without sharpness.
int SharpnessOf(const Settings &s, ScalingFilter filter);
// Stores it (clamped to 0..100); does nothing for a filter without sharpness.
void SetSharpness(Settings *s, ScalingFilter filter, int value);
// What the output stage is given: the chosen filter, the scale mode and percentage, and that filter's
// sharpness (0 for a filter without it).
ScalingChoice ScalingChoiceOf(const Settings &s);
```

  In `src/core/settings.cpp`:
  - The file header text in `ToIni` gets two more lines after the `[video] vsync` line:
    ```cpp
    "; [video] scaling: bilinear, nearest, integer, sharp_bilinear, lanczos, bilinear_cas, fsr1, nis, sgsr, anime4k or xbr. "
    "scale_mode: fit or custom. scale_percent: 25 to 800.\n"
    "; [scaling] sharpness_bilinear_cas, sharpness_fsr1, sharpness_nis, sharpness_sgsr: 0 to 100. fallback_notice_shown: true or false.\n");
    ```
    (the `);` moves from the `[video]` line to the new last line).
  - After `put("crop_right", ...)`:
    ```cpp
    	put("scaling", QString::fromLatin1(FilterInfo(s.scaling).ini_value));
    	put("scale_mode", QString::fromLatin1(ScaleModeName(s.scale_mode)));
    	put("scale_percent", QString::number(s.scale_percent));
    	section("scaling");
    	put("sharpness_bilinear_cas", QString::number(s.sharpness_bilinear_cas));
    	put("sharpness_fsr1", QString::number(s.sharpness_fsr1));
    	put("sharpness_nis", QString::number(s.sharpness_nis));
    	put("sharpness_sgsr", QString::number(s.sharpness_sgsr));
    	put("fallback_notice_shown", yes(s.scaling_fallback_notice_shown));
    ```
  - In `FromIni`, after the `video.crop_right` line:
    ```cpp
    	const QString scaling_text = r.text(QStringLiteral("video.scaling"), QString::fromLatin1(FilterInfo(s.scaling).ini_value));
    	if (!ParseScalingFilter(scaling_text.toStdString(), &s.scaling))
    		warnings->append(QStringLiteral("video.scaling=%1: expected bilinear, nearest, integer, sharp_bilinear, lanczos, "
    						"bilinear_cas, fsr1, nis, sgsr, anime4k or xbr; the default is used")
    					 .arg(scaling_text));
    	const QString scale_mode_text = r.text(QStringLiteral("video.scale_mode"), QString::fromLatin1(ScaleModeName(s.scale_mode)));
    	if (!ParseScaleMode(scale_mode_text.toStdString(), &s.scale_mode))
    		warnings->append(QStringLiteral("video.scale_mode=%1: expected fit or custom; the default is used").arg(scale_mode_text));
    	s.scale_percent = (int)r.integer(QStringLiteral("video.scale_percent"), s.scale_percent, kScalePercentMin, kScalePercentMax);
    	s.sharpness_bilinear_cas = (int)r.integer(QStringLiteral("scaling.sharpness_bilinear_cas"), s.sharpness_bilinear_cas, 0, 100);
    	s.sharpness_fsr1 = (int)r.integer(QStringLiteral("scaling.sharpness_fsr1"), s.sharpness_fsr1, 0, 100);
    	s.sharpness_nis = (int)r.integer(QStringLiteral("scaling.sharpness_nis"), s.sharpness_nis, 0, 100);
    	s.sharpness_sgsr = (int)r.integer(QStringLiteral("scaling.sharpness_sgsr"), s.sharpness_sgsr, 0, 100);
    	s.scaling_fallback_notice_shown = r.flag(QStringLiteral("scaling.fallback_notice_shown"), s.scaling_fallback_notice_shown);
    ```
  - After `KeepCopyOfSettingsFile` (anywhere in the namespace):
    ```cpp
    int SharpnessOf(const Settings &s, ScalingFilter filter)
    {
    	switch (filter) {
    	case ScalingFilter::BilinearCas:
    		return s.sharpness_bilinear_cas;
    	case ScalingFilter::Fsr1:
    		return s.sharpness_fsr1;
    	case ScalingFilter::Nis:
    		return s.sharpness_nis;
    	case ScalingFilter::Sgsr:
    		return s.sharpness_sgsr;
    	default:
    		return -1;
    	}
    }

    void SetSharpness(Settings *s, ScalingFilter filter, int value)
    {
    	value = std::clamp(value, 0, 100);
    	switch (filter) {
    	case ScalingFilter::BilinearCas:
    		s->sharpness_bilinear_cas = value;
    		break;
    	case ScalingFilter::Fsr1:
    		s->sharpness_fsr1 = value;
    		break;
    	case ScalingFilter::Nis:
    		s->sharpness_nis = value;
    		break;
    	case ScalingFilter::Sgsr:
    		s->sharpness_sgsr = value;
    		break;
    	default:
    		break;
    	}
    }

    ScalingChoice ScalingChoiceOf(const Settings &s)
    {
    	ScalingChoice c;
    	c.filter = s.scaling;
    	c.mode = s.scale_mode;
    	c.percent = s.scale_percent;
    	c.sharpness = std::max(0, SharpnessOf(s, s.scaling));
    	return c;
    }
    ```
  The legacy JSON loader does not know these keys: they keep their defaults.

- [ ] **Step 8: Run all unit tests.** Fast unit loop without a filter argument. Expected: last line `N tests, 0 failures` (every older test still passes; `settings_video_round_trips` still finds its `[video]` text because the new keys follow `crop_right`).

- [ ] **Step 9: Full build.** `.\build.bat`. Expected as in the Commands section (nothing else uses the new code yet).

- [ ] **Step 10: Commit.**

```powershell
git add src/core/scaling.h src/core/scaling.cpp src/core/settings.h src/core/settings.cpp src/CMakeLists.txt tests/CMakeLists.txt tests/test_scaling.cpp tests/test_settings.cpp
git commit -m @'
Scaling: the filter list, the planning function and the settings keys

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---
### Task 2: The chain and the single-pass filters

**Files:**
- Create: `src/output/shader_compile.h`, `src/output/shader_compile.cpp`, `src/output/scaling_hlsl.h`, `src/output/scaling_chain.h`, `src/output/scaling_chain.cpp`, `src/output/scaling_amd.cpp`, `src/output/scaling_nis_sgsr.cpp`, `src/output/scaling_anime4k.cpp`, `src/output/scaling_xbr.cpp`, `src/app/selftest_common.h`, `src/app/selftest_scaling.h`, `src/app/selftest_scaling.cpp`
- Modify: `src/CMakeLists.txt`, `src/core/frame_stats.h`, `src/core/frame_stats.cpp`, `tests/test_frame_stats.cpp`, `src/output/presenter.h`, `src/output/d3d11_presenter.h`, `src/output/d3d11_presenter.cpp`, `src/output/output_stage.h`, `src/output/output_stage.cpp`, `src/app/selftest.cpp`

**Interfaces:**
- Consumes (Task 1): `ScalingFilter`, `ScalingBit`, `FilterInfo`, `FilterAt`, `kScalingFilterCount`, `ScalingChoice`, `ScaleMode`, `RectF`, `PassKind`, `ScalingPass`, `ScalingPlan`, `PlanScaling`.
- Produces:
  - `src/output/scaling_chain.h`: class `ScalingChain` exactly as in Step 4 (public: `init`, `release`, `prepare`, `draw`, `takeGpuTime`, `failForCheck`; the private `build*`/`run*` members that Tasks 3 and 5 to 8 define).
  - `src/output/shader_compile.h`: `bool CompileShader(const std::string &source, const char *entry, const char *target, const D3D_SHADER_MACRO *defines, ID3DInclude *include, const char *what, Microsoft::WRL::ComPtr<ID3DBlob> *blob, std::string *error);`
  - `src/output/scaling_hlsl.h`: `extern const char kPassPrelude[];`
  - `PresentParams::scaling` (`ScalingChoice`) and `PresentParams::scaling_fail_for_check` (`int`, -1 none).
  - `IPresenter`: `virtual ScalingFilter scalingFilterUsed() const`, `virtual bool scalingFellBack() const`, `virtual bool takeScalingTime(ScalingFilter *filter, double *ms)`, `virtual bool takeScalingFailure(ScalingFilter *filter, std::string *text)`.
  - `OutputStage`: `void setScaling(const ScalingChoice &choice);` and `void failScalingFilterForCheck(int filter);` (any thread).
  - `StatsSnapshot`: `ScalingFilter scaling_filter`, `bool scaling_fell_back`, `double scaling_ms`, `uint64_t scaling_timed`, `uint32_t scaling_failed`. `FrameStats`: `void onScalingUsed(ScalingFilter used, bool fell_back);`, `void onScalingTime(ScalingFilter filter, double gpu_ms);`, `void onScalingFailed(ScalingFilter filter);`.
  - `src/app/selftest_common.h` (namespace `yavcu::selftest`): `Line`, `Check` (two overloads each), `PumpFor`, `Near`, `Picture`, `CapturePicture`, `IsBackground`, `IsWhite`, `IsBlack`, `PixelText`.
  - `src/app/selftest_scaling.h`: `void CheckScaling(OutputStage &stage);`. In `selftest_scaling.cpp` (file-local, extended by later tasks): `class Bench` (`init`, `draw`, `drawOldBilinear`, `timeOf`, `pattern`), the helpers `Choice`, `ExpectPixel`, `ExpectNotBlack`, `ExpectBlack`, `CountDifferent`, `EdgeEnergy`, the lists `kEnlarge` and `kShrink`, and `CheckBench(Bench &bench)`.

- [ ] **Step 1: Failing statistics tests.** Append to `tests/test_frame_stats.cpp` (it already includes `core/frame_stats.h`; add `using yavcu::ScalingFilter;` after its other `using` lines if it has them, or write the full name as below):

```cpp
TEST(frame_stats_scaling_starts_with_bilinear_and_no_time)
{
	yavcu::FrameStats stats;
	const yavcu::StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK(s.scaling_filter == yavcu::ScalingFilter::Bilinear);
	CHECK_EQ(s.scaling_fell_back, false);
	CHECK_EQ(s.scaling_ms, 0.0);
	CHECK_EQ(s.scaling_timed, 0ull);
	CHECK_EQ(s.scaling_failed, 0u);
}

TEST(frame_stats_scaling_time_is_the_mean_of_the_filter_in_use)
{
	yavcu::FrameStats stats;
	stats.onScalingUsed(yavcu::ScalingFilter::Fsr1, false);
	stats.onScalingTime(yavcu::ScalingFilter::Fsr1, 0.4);
	stats.onScalingTime(yavcu::ScalingFilter::Fsr1, 0.4);
	stats.onScalingTime(yavcu::ScalingFilter::Fsr1, 0.6);
	yavcu::StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK(s.scaling_filter == yavcu::ScalingFilter::Fsr1);
	CHECK_NEAR(s.scaling_ms, 1.4 / 3.0, 1e-9);
	CHECK_EQ(s.scaling_timed, 3ull);
	// A time of another filter (a present drawn before a switch) starts the mean again and is not shown for this one.
	stats.onScalingTime(yavcu::ScalingFilter::Bilinear, 0.1);
	s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.scaling_ms, 0.0);
	CHECK_EQ(s.scaling_timed, 0ull);
	stats.onScalingUsed(yavcu::ScalingFilter::Bilinear, false);
	s = stats.snapshot(1'000'000'000ull);
	CHECK_NEAR(s.scaling_ms, 0.1, 1e-9);
	CHECK_EQ(s.scaling_timed, 1ull);
	stats.onScalingUsed(yavcu::ScalingFilter::Lanczos, true);
	CHECK_EQ(stats.snapshot(1'000'000'000ull).scaling_fell_back, true);
}

TEST(frame_stats_scaling_failures_are_a_mask)
{
	yavcu::FrameStats stats;
	stats.onScalingFailed(yavcu::ScalingFilter::Nis);
	stats.onScalingFailed(yavcu::ScalingFilter::Xbr);
	stats.onScalingFailed(yavcu::ScalingFilter::Nis);
	CHECK_EQ(stats.snapshot(1'000'000'000ull).scaling_failed, (1u << 7) | (1u << 10));
}
```

  Run the fast unit loop with the filter `frame_stats`. Expected: build error (`'onScalingUsed': is not a member of 'yavcu::FrameStats'`).

- [ ] **Step 2: Implement the statistics.** In `src/core/frame_stats.h` add `#include "core/scaling.h"`; at the end of `StatsSnapshot`:

```cpp
	// Scaling (core/scaling.h): the filter the last present drew with and whether it was Lanczos standing in for a
	// filter that only enlarges; the mean graphics-card time of that filter's draws per present over its last 64
	// measured presents (0 and scaling_timed 0 before the first measurement of that filter); the filters that could
	// not be built since the output stage was made (ScalingBit of each).
	ScalingFilter scaling_filter = ScalingFilter::Bilinear;
	bool scaling_fell_back = false;
	double scaling_ms = 0.0;
	uint64_t scaling_timed = 0;
	uint32_t scaling_failed = 0;
```

  In `class FrameStats`, public, after `forgetLastDisplayed()`:

```cpp
	// Scaling: the filter the last present drew with (and whether it was a fallback); the graphics card's time of
	// one present's scaling draws, measured for `filter` (a time of another filter than the last one starts the mean
	// again); a filter that could not be built (a running mask, never reset).
	void onScalingUsed(ScalingFilter used, bool fell_back);
	void onScalingTime(ScalingFilter filter, double gpu_ms);
	void onScalingFailed(ScalingFilter filter);
```

  private, after `Samples generate_;`:

```cpp
	ScalingFilter scaling_used_ = ScalingFilter::Bilinear;
	bool scaling_fell_back_ = false;
	ScalingFilter scaling_timed_filter_ = ScalingFilter::Bilinear;
	uint64_t scaling_timed_ = 0;
	Samples scaling_ms_;
	uint32_t scaling_failed_ = 0;
```

  In `src/core/frame_stats.cpp`:

```cpp
void FrameStats::onScalingUsed(ScalingFilter used, bool fell_back)
{
	scaling_used_ = used;
	scaling_fell_back_ = fell_back;
}

void FrameStats::onScalingTime(ScalingFilter filter, double gpu_ms)
{
	if (filter != scaling_timed_filter_ || scaling_timed_ == 0) {
		scaling_ms_ = Samples{};
		scaling_timed_ = 0;
		scaling_timed_filter_ = filter;
	}
	scaling_ms_.add(gpu_ms);
	++scaling_timed_;
}

void FrameStats::onScalingFailed(ScalingFilter filter)
{
	scaling_failed_ |= ScalingBit(filter);
}
```

  and in `snapshot`, before `return s;`:

```cpp
	s.scaling_filter = scaling_used_;
	s.scaling_fell_back = scaling_fell_back_;
	const bool timed_in_use = scaling_timed_filter_ == scaling_used_;
	s.scaling_ms = timed_in_use ? scaling_ms_.mean() : 0.0;
	s.scaling_timed = timed_in_use ? scaling_timed_ : 0;
	s.scaling_failed = scaling_failed_;
```

  Fast unit loop, filter `frame_stats`. Expected: all `[PASS]`.

- [ ] **Step 3: The shader compiler helper.** `src/output/shader_compile.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <string>

namespace yavcu {

// Compiles HLSL text with D3DCompile (no flags, as the presenter always did). On failure returns false and sets
// *error to "<what> (0x........)" followed by ": " and the compiler's messages (at most 1000 characters).
bool CompileShader(const std::string &source, const char *entry, const char *target, const D3D_SHADER_MACRO *defines,
		   ID3DInclude *include, const char *what, Microsoft::WRL::ComPtr<ID3DBlob> *blob, std::string *error);

} // namespace yavcu
```

  `src/output/shader_compile.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/shader_compile.h"
#include <cstdio>

namespace yavcu {

bool CompileShader(const std::string &source, const char *entry, const char *target, const D3D_SHADER_MACRO *defines,
		   ID3DInclude *include, const char *what, Microsoft::WRL::ComPtr<ID3DBlob> *blob, std::string *error)
{
	Microsoft::WRL::ComPtr<ID3DBlob> messages;
	const HRESULT hr = D3DCompile(source.data(), source.size(), nullptr, defines, include, entry, target, 0, 0,
				      blob->ReleaseAndGetAddressOf(), &messages);
	if (SUCCEEDED(hr))
		return true;
	if (error) {
		char head[256];
		std::snprintf(head, sizeof(head), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = head;
		if (messages && messages->GetBufferSize()) {
			std::string text(static_cast<const char *>(messages->GetBufferPointer()), messages->GetBufferSize());
			while (!text.empty() && (text.back() == '\0' || text.back() == '\n' || text.back() == '\r'))
				text.pop_back();
			if (text.size() > 1000)
				text.resize(1000);
			*error += ": " + text;
		}
	}
	return false;
}

} // namespace yavcu
```

- [ ] **Step 4: The chain's declaration** `src/output/scaling_chain.h` (complete; final for every later task):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "core/scaling.h"

namespace yavcu {

// Draws the captured frame into a render target as a ScalingPlan says (core/scaling.h), on the presenter's device
// and immediate context. A filter's shaders are compiled the first time the filter is prepared (Bilinear's, the
// presenter's shader before plan 7, at init); the textures between passes are kept and made again when a size
// changes. The graphics card's time of each draw is measured with timestamp queries and read back a few presents
// later, never waited for. Output thread only, like the presenter. The definitions are in scaling_chain.cpp and,
// per group of filters, scaling_amd.cpp, scaling_nis_sgsr.cpp, scaling_anime4k.cpp and scaling_xbr.cpp.
class ScalingChain {
public:
	ScalingChain() = default;
	~ScalingChain() { release(); }
	ScalingChain(const ScalingChain &) = delete;
	ScalingChain &operator=(const ScalingChain &) = delete;

	// Builds what every plan needs: the bilinear shader, the samplers, the constant buffers, the vertex shader of
	// the other passes and the timing queries. False, with *error, when the bilinear path cannot be built (the
	// presenter's init fails then). Forgets which filters failed before.
	bool init(ID3D11Device *device, ID3D11DeviceContext *context, std::string *error);
	void release();

	// Builds the shaders of `filter` the first time; true when it can be drawn. The first false for a filter sets
	// *error; later calls for it return false without a text, until init().
	bool prepare(ScalingFilter filter, std::string *error);
	// Draws `frame` (the whole captured texture, frame_size) as `plan` says into `target`, which the caller has
	// cleared to black; plan.used must have been prepared. False, with *error, when a texture of the plan cannot be
	// made: nothing has been drawn then, and the filter counts as failed (prepare returns false for it).
	bool draw(ID3D11ShaderResourceView *frame, Size frame_size, const ScalingPlan &plan, ID3D11RenderTargetView *target,
		  std::string *error);
	// The newest graphics-card time of a draw that has not been taken yet: its filter and its time in ms. False when
	// no new one has come back.
	bool takeGpuTime(ScalingFilter *filter, double *ms);
	// Checks: `filter` (an int value of ScalingFilter; -1 none) fails the next time it is prepared, with the text
	// "The check made this filter fail to build.", through the normal failure path.
	void failForCheck(int filter);

private:
	// A texture between passes and its views.
	struct Texture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
		Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
		Size size;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	};
	// What one pass reads and writes.
	struct PassIo {
		ID3D11ShaderResourceView *input = nullptr; // the frame for the first pass, else the previous pass's texture
		ID3D11Resource *input_resource = nullptr;  // the same as a resource (CopySource copies from it)
		Size input_size;                           // the whole input texture's size
		ID3D11RenderTargetView *output = nullptr;  // the pass's texture, or the target for the last pass
		ID3D11Resource *output_resource = nullptr; // the pass's texture; null for the last pass
		Rect viewport;                             // where the pass draws: `visible` for the last pass, else the whole texture
	};
	// One set of timestamp queries; a slot is used again once its result has been read.
	struct Timing {
		Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
		Microsoft::WRL::ComPtr<ID3D11Query> begin;
		Microsoft::WRL::ComPtr<ID3D11Query> end;
		ScalingFilter filter = ScalingFilter::Bilinear;
		uint64_t serial = 0;
		bool pending = false;
	};

	bool ensureTexture(Texture *texture, Size size, DXGI_FORMAT format, bool unordered, std::string *error);
	bool makePixelShader(const std::string &source, const char *what, const char *entry, const D3D_SHADER_MACRO *defines,
			     ID3DInclude *include, Microsoft::WRL::ComPtr<ID3D11PixelShader> *shader, std::string *error);
	bool makeComputeShader(const std::string &source, const char *what, const char *entry, const D3D_SHADER_MACRO *defines,
			       ID3DInclude *include, Microsoft::WRL::ComPtr<ID3D11ComputeShader> *shader, std::string *error);
	// The Pass constant buffer (b0) for `pass` drawn at `viewport`, with the two pass parameters.
	void setPassConstants(const ScalingPass &pass, const Rect &viewport, float param0, float param1);
	// A filter's own constants (b1), at most 64 bytes.
	void setFilterConstants(const void *data, size_t bytes);
	// One full-viewport triangle with pass_vs_ and `shader`, the inputs at t0.., both constant buffers and both samplers.
	void drawPass(ID3D11PixelShader *shader, ID3D11ShaderResourceView *const *inputs, UINT input_count,
		      ID3D11RenderTargetView *output, const Rect &viewport);
	void unbind(UINT inputs); // clears the shader resources and the render target the last pass bound
	bool runPass(const ScalingPlan &plan, const ScalingPass &pass, const PassIo &io, std::string *error);
	void drawBilinear(const ScalingPass &pass, const PassIo &io);
	Timing *beginTiming(ScalingFilter filter);
	void endTiming(Timing *timing);
	void pollTiming();

	// Built here (scaling_chain.cpp).
	bool buildOwn(Microsoft::WRL::ComPtr<ID3D11PixelShader> *shader, const char *entry, const char *what, std::string *error);
	bool buildLanczos(std::string *error); // Task 3
	// Built in scaling_amd.cpp (Task 5): Bilinear + CAS, and FSR 1's EASU and RCAS.
	bool buildCas(std::string *error);
	bool buildFsr(std::string *error);
	bool runCas(const ScalingPass &pass, const PassIo &io, float sharpness);
	bool runFsrEasu(const ScalingPass &pass, const PassIo &io);
	bool runFsrRcas(const ScalingPass &pass, const PassIo &io, float stops);
	// Built in scaling_nis_sgsr.cpp (Task 6).
	bool buildNis(std::string *error);
	bool buildSgsr(std::string *error);
	bool runNis(const ScalingPass &pass, const PassIo &io, float sharpness, std::string *error);
	bool runSgsr(const ScalingPass &pass, const PassIo &io, float edge_sharpness);
	// Built in scaling_anime4k.cpp (Task 7) and scaling_xbr.cpp (Task 8).
	bool buildAnime4K(std::string *error);
	bool runAnime4K(const ScalingPass &pass, const PassIo &io, std::string *error);
	bool buildXbr(std::string *error);
	bool runXbr(const ScalingPass &pass, const PassIo &io);

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	// The bilinear path: the presenter's shader before plan 7, unchanged, with its 32-byte constant buffer.
	Microsoft::WRL::ComPtr<ID3D11VertexShader> bilinear_vs_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> bilinear_ps_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> crop_buffer_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp_; // also the bilinear path's sampler
	Microsoft::WRL::ComPtr<ID3D11SamplerState> point_clamp_;
	// Every other pass: the shared vertex shader and the two constant buffers (b0 Pass, b1 the filter's own).
	Microsoft::WRL::ComPtr<ID3D11VertexShader> pass_vs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> pass_buffer_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> filter_buffer_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> nearest_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> sharp_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> lanczos_h_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> lanczos_v_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> cas_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> easu_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> rcas_ps_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> nis_cs_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> nis_coef_scale_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> nis_coef_usm_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> nis_buffer_; // NISConfig, 256 bytes
	uint32_t nis_block_w_ = 32;
	uint32_t nis_block_h_ = 24;
	Texture nis_output_; // the scaler's result (an unordered access texture), copied into the output
	Microsoft::WRL::ComPtr<ID3D11PixelShader> sgsr_ps_;
	std::array<Microsoft::WRL::ComPtr<ID3D11PixelShader>, 9> anime4k_ps_;
	std::array<Texture, 8> anime4k_textures_; // conv2d_tf, conv2d_1_tf .. conv2d_6_tf, conv2d_last_tf
	Microsoft::WRL::ComPtr<ID3D11PixelShader> xbr_ps_;
	std::vector<Texture> textures_; // one per pass output except the last
	uint32_t built_ = 0;            // ScalingBit of each prepared filter
	uint32_t failed_ = 0;           // ScalingBit of each filter that failed since init
	int fail_for_check_ = -1;
	std::array<Timing, 4> timing_;
	std::size_t timing_next_ = 0;
	uint64_t timing_serial_ = 0;     // the serial of the newest draw that was timed
	uint64_t time_serial_ = 0;       // the serial of the newest time read back
	uint64_t taken_serial_ = 0;      // the serial of the last time takeGpuTime returned
	ScalingFilter time_filter_ = ScalingFilter::Bilinear;
	double time_ms_ = 0.0;
};

} // namespace yavcu
```

  `src/output/scaling_hlsl.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// HLSL text every pass shader except the bilinear one starts with (defined in scaling_chain.cpp): the constant
// buffer Pass (b0: in_part, readable, out_size, out_origin, params), the input texture src (t0), the samplers
// linear_clamp (s0) and point_clamp (s1), the vertex shader vs_pass, and the helpers InputPos, ClampTexel and
// OutputPixel. A filter's own constants are in b1.
extern const char kPassPrelude[];

} // namespace yavcu
```

- [ ] **Step 5: The chain** `src/output/scaling_chain.cpp` (complete for this task; Task 3 adds the Lanczos shaders and replaces `buildLanczos`):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/scaling_chain.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "output/scaling_hlsl.h"
#include "output/shader_compile.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// The presenter's shader before plan 7, moved here unchanged: one triangle that covers the viewport; the picture
// is sampled with bilinear filtering. The crop moves the sampled area: uv_scale_offset is the scale (xy) and the
// offset (zw) of the texture coordinate. uv_min_max (minimum u and v in xy, maximum u and v in zw) keeps the
// sampling half a texel inside the crop, so that an enlarged picture does not mix in the row or column that was
// cut away.
const char kBilinearShader[] = R"(
cbuffer Crop : register(b0) { float4 uv_scale_offset; float4 uv_min_max; };
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut vs(uint id : SV_VertexID)
{
	VSOut o;
	float2 base_uv = float2((id << 1) & 2, id & 2);
	o.uv = base_uv * uv_scale_offset.xy + uv_scale_offset.zw;
	o.pos = float4(base_uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
Texture2D tex : register(t0);
SamplerState smp : register(s0);
float4 ps(VSOut i) : SV_Target { return float4(tex.Sample(smp, clamp(i.uv, uv_min_max.xy, uv_min_max.zw)).rgb, 1); }
)";

// Nearest (also Integer) and Sharp Bilinear, after kPassPrelude.
const char kOwnShaders[] = R"(
float4 ps_nearest(float4 svpos : SV_Position) : SV_Target
{
	return float4(src.Load(int3(ClampTexel(int2(floor(InputPos(svpos.xy)))), 0)).rgb, 1);
}

// Hard pixel edges at the whole multiples params.xy, bilinear in the rest: inside each source pixel the position
// stays on the pixel's colour for all but the outer 1 / (2 n) of it, where it moves on to the neighbour linearly.
// With n = 1 this is plain bilinear filtering.
float4 ps_sharp(float4 svpos : SV_Position) : SV_Target
{
	float2 texel = InputPos(svpos.xy);
	float2 prescale = params.xy;
	float2 region = 0.5 - 0.5 / prescale;
	float2 dist = frac(texel) - 0.5;
	float2 f = (dist - clamp(dist, -region, region)) * prescale + 0.5;
	float2 pos = clamp(floor(texel) + f, readable.xy + 0.5, readable.zw - 0.5);
	float2 size;
	src.GetDimensions(size.x, size.y);
	return float4(src.SampleLevel(linear_clamp, pos / size, 0).rgb, 1);
}
)";

bool Fail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		std::snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

struct PassConstants {
	float in_part[4];
	float readable[4];
	float out_size[2];
	float out_origin[2];
	float params[4];
};
static_assert(sizeof(PassConstants) == 64);

DXGI_FORMAT FormatOf(PassKind kind)
{
	switch (kind) {
	case PassKind::LanczosH:
	case PassKind::Anime4K:
	case PassKind::Xbr:
		return DXGI_FORMAT_R16G16B16A16_FLOAT;
	default:
		return DXGI_FORMAT_B8G8R8A8_UNORM;
	}
}

void Update(ID3D11DeviceContext *context, ID3D11Buffer *buffer, const void *data, size_t bytes)
{
	D3D11_MAPPED_SUBRESOURCE mapped;
	// A failed Map on a dynamic buffer means the device is lost: the draw goes ahead with the previous contents
	// and the following Present reports the failure.
	if (SUCCEEDED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		std::memcpy(mapped.pData, data, bytes);
		context->Unmap(buffer, 0);
	}
}

} // namespace

const char kPassPrelude[] = R"(
cbuffer Pass : register(b0)
{
	float4 in_part;    // x, y, w, h: the part of the input, in its pixels, that maps onto the whole output
	float4 readable;   // x0, y0, x1, y1: the input pixels that may be read; x1 and y1 are not included
	float2 out_size;   // the output's size in pixels
	float2 out_origin; // the output's top left corner in the render target
	float4 params;     // per pass: Sharp Bilinear's whole multiples (xy), the Lanczos kernel's widening (x)
};
Texture2D<float4> src : register(t0);
SamplerState linear_clamp : register(s0);
SamplerState point_clamp : register(s1);

float4 vs_pass(uint id : SV_VertexID) : SV_Position
{
	float2 base_uv = float2((id << 1) & 2, id & 2);
	return float4(base_uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// The input position (input pixels; pixel k's centre is at k + 0.5) of the centre of the output pixel at svpos.
float2 InputPos(float2 svpos)
{
	return in_part.xy + (svpos - out_origin) * in_part.zw / out_size;
}

// A texel position moved inside the readable part.
int2 ClampTexel(int2 t)
{
	return clamp(t, int2(readable.xy), int2(readable.zw) - 1);
}

// The output pixel of svpos, counted from the output's corner.
uint2 OutputPixel(float2 svpos)
{
	return uint2(svpos - out_origin);
}
)";

bool ScalingChain::init(ID3D11Device *device, ID3D11DeviceContext *context, std::string *error)
{
	release();
	device_ = device;
	context_ = context;
	auto fail = [this, error](const char *what, HRESULT hr) {
		release();
		return Fail(error, what, hr);
	};
	const std::string bilinear(kBilinearShader, sizeof(kBilinearShader) - 1);
	ComPtr<ID3DBlob> blob;
	if (!CompileShader(bilinear, "vs", "vs_5_0", nullptr, nullptr, "Could not compile the vertex shader", &blob, error)) {
		release();
		return false;
	}
	HRESULT hr = device_->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &bilinear_vs_);
	if (FAILED(hr))
		return fail("Could not create the vertex shader", hr);
	if (!CompileShader(bilinear, "ps", "ps_5_0", nullptr, nullptr, "Could not compile the pixel shader", &blob, error)) {
		release();
		return false;
	}
	hr = device_->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &bilinear_ps_);
	if (FAILED(hr))
		return fail("Could not create the pixel shader", hr);
	const std::string prelude(kPassPrelude);
	if (!CompileShader(prelude, "vs_pass", "vs_5_0", nullptr, nullptr, "Could not compile the scaling vertex shader", &blob,
			   error)) {
		release();
		return false;
	}
	hr = device_->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &pass_vs_);
	if (FAILED(hr))
		return fail("Could not create the scaling vertex shader", hr);

	D3D11_SAMPLER_DESC smp = {};
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	smp.MaxLOD = D3D11_FLOAT32_MAX;
	hr = device_->CreateSamplerState(&smp, &linear_clamp_);
	if (FAILED(hr))
		return fail("Could not create the sampler", hr);
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
	hr = device_->CreateSamplerState(&smp, &point_clamp_);
	if (FAILED(hr))
		return fail("Could not create the point sampler", hr);

	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 32;
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	// The identity transform and the whole texture; used if a later Map fails.
	const float whole[8] = {1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
	D3D11_SUBRESOURCE_DATA initial = {whole, 0, 0};
	hr = device_->CreateBuffer(&bd, &initial, &crop_buffer_);
	if (FAILED(hr))
		return fail("Could not create the crop buffer", hr);
	bd.ByteWidth = 64;
	hr = device_->CreateBuffer(&bd, nullptr, &pass_buffer_);
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&bd, nullptr, &filter_buffer_);
	if (FAILED(hr))
		return fail("Could not create the scaling constant buffers", hr);

	// Timing is optional: a slot whose queries cannot be made is never used.
	for (Timing &t : timing_) {
		D3D11_QUERY_DESC qd = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
		ComPtr<ID3D11Query> disjoint, begin, end;
		if (FAILED(device_->CreateQuery(&qd, &disjoint)))
			continue;
		qd.Query = D3D11_QUERY_TIMESTAMP;
		if (FAILED(device_->CreateQuery(&qd, &begin)) || FAILED(device_->CreateQuery(&qd, &end)))
			continue;
		t.disjoint = disjoint;
		t.begin = begin;
		t.end = end;
	}
	return true;
}

void ScalingChain::release()
{
	textures_.clear();
	for (Texture &t : anime4k_textures_)
		t = Texture{};
	nis_output_ = Texture{};
	for (auto &ps : anime4k_ps_)
		ps.Reset();
	xbr_ps_.Reset();
	sgsr_ps_.Reset();
	nis_buffer_.Reset();
	nis_coef_usm_.Reset();
	nis_coef_scale_.Reset();
	nis_cs_.Reset();
	rcas_ps_.Reset();
	easu_ps_.Reset();
	cas_ps_.Reset();
	lanczos_v_ps_.Reset();
	lanczos_h_ps_.Reset();
	sharp_ps_.Reset();
	nearest_ps_.Reset();
	filter_buffer_.Reset();
	pass_buffer_.Reset();
	pass_vs_.Reset();
	point_clamp_.Reset();
	linear_clamp_.Reset();
	crop_buffer_.Reset();
	bilinear_ps_.Reset();
	bilinear_vs_.Reset();
	for (Timing &t : timing_)
		t = Timing{};
	timing_next_ = 0;
	timing_serial_ = time_serial_ = taken_serial_ = 0;
	built_ = failed_ = 0;
	context_.Reset();
	device_.Reset();
}

void ScalingChain::failForCheck(int filter)
{
	if (filter == fail_for_check_)
		return;
	fail_for_check_ = filter;
	if (filter >= 0 && filter < kScalingFilterCount)
		built_ &= ~ScalingBit((ScalingFilter)filter); // the next prepare goes through the build, and fails
}

bool ScalingChain::prepare(ScalingFilter filter, std::string *error)
{
	const uint32_t bit = ScalingBit(filter);
	if (failed_ & bit)
		return false;
	if (built_ & bit)
		return true;
	std::string text;
	bool ok = true;
	if ((int)filter == fail_for_check_) {
		ok = false;
		text = "The check made this filter fail to build.";
	} else {
		switch (filter) {
		case ScalingFilter::Bilinear:
			break;
		case ScalingFilter::Nearest:
		case ScalingFilter::Integer:
			ok = buildOwn(&nearest_ps_, "ps_nearest", "Could not compile the Nearest shader", &text);
			break;
		case ScalingFilter::SharpBilinear:
			ok = buildOwn(&sharp_ps_, "ps_sharp", "Could not compile the Sharp Bilinear shader", &text);
			break;
		case ScalingFilter::Lanczos:
			ok = buildLanczos(&text);
			break;
		case ScalingFilter::BilinearCas:
			ok = buildCas(&text);
			break;
		case ScalingFilter::Fsr1:
			ok = buildFsr(&text);
			break;
		case ScalingFilter::Nis:
			// The scaler's result is copied into the output pixel for pixel by the Nearest shader.
			ok = buildOwn(&nearest_ps_, "ps_nearest", "Could not compile the Nearest shader", &text) && buildNis(&text);
			break;
		case ScalingFilter::Sgsr:
			ok = buildSgsr(&text);
			break;
		case ScalingFilter::Anime4K:
			ok = buildLanczos(&text) && buildAnime4K(&text);
			break;
		case ScalingFilter::Xbr:
			ok = buildLanczos(&text) && buildXbr(&text);
			break;
		}
	}
	if (!ok) {
		failed_ |= bit;
		if (error)
			*error = text;
		return false;
	}
	built_ |= bit;
	return true;
}

bool ScalingChain::buildOwn(ComPtr<ID3D11PixelShader> *shader, const char *entry, const char *what, std::string *error)
{
	return makePixelShader(std::string(kPassPrelude) + kOwnShaders, what, entry, nullptr, nullptr, shader, error);
}

bool ScalingChain::buildLanczos(std::string *error)
{
	// Task 3 builds the two Lanczos shaders here.
	if (error)
		*error = "Lanczos is not part of this build yet.";
	return false;
}

bool ScalingChain::makePixelShader(const std::string &source, const char *what, const char *entry,
				   const D3D_SHADER_MACRO *defines, ID3DInclude *include, ComPtr<ID3D11PixelShader> *shader,
				   std::string *error)
{
	if (*shader)
		return true;
	ComPtr<ID3DBlob> blob;
	if (!CompileShader(source, entry, "ps_5_0", defines, include, what, &blob, error))
		return false;
	const HRESULT hr = device_->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
						      shader->ReleaseAndGetAddressOf());
	return SUCCEEDED(hr) || Fail(error, what, hr);
}

bool ScalingChain::makeComputeShader(const std::string &source, const char *what, const char *entry,
				     const D3D_SHADER_MACRO *defines, ID3DInclude *include, ComPtr<ID3D11ComputeShader> *shader,
				     std::string *error)
{
	if (*shader)
		return true;
	ComPtr<ID3DBlob> blob;
	if (!CompileShader(source, entry, "cs_5_0", defines, include, what, &blob, error))
		return false;
	const HRESULT hr = device_->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
							shader->ReleaseAndGetAddressOf());
	return SUCCEEDED(hr) || Fail(error, what, hr);
}

bool ScalingChain::ensureTexture(Texture *t, Size size, DXGI_FORMAT format, bool unordered, std::string *error)
{
	if (t->texture && t->size == size && t->format == format && (t->uav != nullptr) == unordered)
		return true;
	*t = Texture{};
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = (UINT)size.w;
	td.Height = (UINT)size.h;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = format;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (unordered ? D3D11_BIND_UNORDERED_ACCESS : D3D11_BIND_RENDER_TARGET);
	HRESULT hr = device_->CreateTexture2D(&td, nullptr, &t->texture);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(t->texture.Get(), nullptr, &t->srv);
	if (SUCCEEDED(hr))
		hr = unordered ? device_->CreateUnorderedAccessView(t->texture.Get(), nullptr, &t->uav)
			       : device_->CreateRenderTargetView(t->texture.Get(), nullptr, &t->rtv);
	if (FAILED(hr)) {
		*t = Texture{};
		return Fail(error, "Could not create a scaling texture", hr);
	}
	t->size = size;
	t->format = format;
	return true;
}

void ScalingChain::setPassConstants(const ScalingPass &pass, const Rect &viewport, float param0, float param1)
{
	PassConstants c = {};
	c.in_part[0] = (float)pass.input.x;
	c.in_part[1] = (float)pass.input.y;
	c.in_part[2] = (float)pass.input.w;
	c.in_part[3] = (float)pass.input.h;
	c.readable[0] = (float)pass.readable.x;
	c.readable[1] = (float)pass.readable.y;
	c.readable[2] = (float)(pass.readable.x + pass.readable.w);
	c.readable[3] = (float)(pass.readable.y + pass.readable.h);
	c.out_size[0] = (float)pass.output.w;
	c.out_size[1] = (float)pass.output.h;
	c.out_origin[0] = (float)viewport.x;
	c.out_origin[1] = (float)viewport.y;
	c.params[0] = param0;
	c.params[1] = param1;
	Update(context_.Get(), pass_buffer_.Get(), &c, sizeof(c));
}

void ScalingChain::setFilterConstants(const void *data, size_t bytes)
{
	float block[16] = {};
	std::memcpy(block, data, std::min(bytes, sizeof(block)));
	Update(context_.Get(), filter_buffer_.Get(), block, sizeof(block));
}

void ScalingChain::drawPass(ID3D11PixelShader *shader, ID3D11ShaderResourceView *const *inputs, UINT input_count,
			    ID3D11RenderTargetView *output, const Rect &viewport)
{
	context_->OMSetRenderTargets(1, &output, nullptr);
	const D3D11_VIEWPORT vp = {(float)viewport.x, (float)viewport.y, (float)viewport.w, (float)viewport.h, 0.0f, 1.0f};
	context_->RSSetViewports(1, &vp);
	context_->IASetInputLayout(nullptr);
	context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context_->VSSetShader(pass_vs_.Get(), nullptr, 0);
	context_->PSSetShader(shader, nullptr, 0);
	ID3D11Buffer *buffers[2] = {pass_buffer_.Get(), filter_buffer_.Get()};
	context_->PSSetConstantBuffers(0, 2, buffers);
	ID3D11SamplerState *samplers[2] = {linear_clamp_.Get(), point_clamp_.Get()};
	context_->PSSetSamplers(0, 2, samplers);
	context_->PSSetShaderResources(0, input_count, inputs);
	context_->Draw(3, 0);
	unbind(input_count);
}

void ScalingChain::unbind(UINT inputs)
{
	ID3D11ShaderResourceView *none[8] = {};
	context_->PSSetShaderResources(0, std::min<UINT>(inputs, 8), none);
	context_->OMSetRenderTargets(0, nullptr, nullptr);
}

void ScalingChain::drawBilinear(const ScalingPass &pass, const PassIo &io)
{
	// The presenter's draw before plan 7: the sampled part as a scale and offset of the texture coordinate and its
	// half-texel bounds. With nothing cut off these are CropUv and CropUvBounds of the crop, bit for bit.
	const float fw = (float)io.input_size.w;
	const float fh = (float)io.input_size.h;
	const float values[8] = {(float)pass.input.w / fw,
				 (float)pass.input.h / fh,
				 (float)pass.input.x / fw,
				 (float)pass.input.y / fh,
				 ((float)pass.readable.x + 0.5f) / fw,
				 ((float)pass.readable.y + 0.5f) / fh,
				 ((float)(pass.readable.x + pass.readable.w) - 0.5f) / fw,
				 ((float)(pass.readable.y + pass.readable.h) - 0.5f) / fh};
	Update(context_.Get(), crop_buffer_.Get(), values, sizeof(values));
	ID3D11RenderTargetView *output = io.output;
	context_->OMSetRenderTargets(1, &output, nullptr);
	context_->VSSetConstantBuffers(0, 1, crop_buffer_.GetAddressOf());
	context_->PSSetConstantBuffers(0, 1, crop_buffer_.GetAddressOf());
	const D3D11_VIEWPORT vp = {(float)io.viewport.x, (float)io.viewport.y, (float)io.viewport.w, (float)io.viewport.h, 0.0f, 1.0f};
	context_->RSSetViewports(1, &vp);
	context_->IASetInputLayout(nullptr);
	context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context_->VSSetShader(bilinear_vs_.Get(), nullptr, 0);
	context_->PSSetShader(bilinear_ps_.Get(), nullptr, 0);
	ID3D11ShaderResourceView *input = io.input;
	context_->PSSetShaderResources(0, 1, &input);
	context_->PSSetSamplers(0, 1, linear_clamp_.GetAddressOf());
	context_->Draw(3, 0);
	unbind(1);
}

bool ScalingChain::runPass(const ScalingPlan &plan, const ScalingPass &pass, const PassIo &io, std::string *error)
{
	switch (pass.kind) {
	case PassKind::Bilinear:
		drawBilinear(pass, io);
		return true;
	case PassKind::CopySource: {
		const D3D11_BOX box = {(UINT)pass.input.x, (UINT)pass.input.y, 0, (UINT)(pass.input.x + pass.input.w),
				       (UINT)(pass.input.y + pass.input.h), 1};
		context_->CopySubresourceRegion(io.output_resource, 0, 0, 0, 0, io.input_resource, 0, &box);
		return true;
	}
	case PassKind::Nearest:
		setPassConstants(pass, io.viewport, 0.0f, 0.0f);
		drawPass(nearest_ps_.Get(), &io.input, 1, io.output, io.viewport);
		return true;
	case PassKind::SharpBilinear:
		setPassConstants(pass, io.viewport, (float)plan.sharp_prescale.w, (float)plan.sharp_prescale.h);
		drawPass(sharp_ps_.Get(), &io.input, 1, io.output, io.viewport);
		return true;
	case PassKind::LanczosH:
		setPassConstants(pass, io.viewport, pass.kernel_scale, 0.0f);
		drawPass(lanczos_h_ps_.Get(), &io.input, 1, io.output, io.viewport);
		return true;
	case PassKind::LanczosV:
		setPassConstants(pass, io.viewport, pass.kernel_scale, 0.0f);
		drawPass(lanczos_v_ps_.Get(), &io.input, 1, io.output, io.viewport);
		return true;
	case PassKind::Cas:
		return runCas(pass, io, plan.filter_parameter);
	case PassKind::FsrEasu:
		return runFsrEasu(pass, io);
	case PassKind::FsrRcas:
		return runFsrRcas(pass, io, plan.filter_parameter);
	case PassKind::Nis:
		return runNis(pass, io, plan.filter_parameter, error);
	case PassKind::Sgsr:
		return runSgsr(pass, io, plan.filter_parameter);
	case PassKind::Anime4K:
		return runAnime4K(pass, io, error);
	case PassKind::Xbr:
		return runXbr(pass, io);
	}
	return false;
}

bool ScalingChain::draw(ID3D11ShaderResourceView *frame, Size frame_size, const ScalingPlan &plan,
			ID3D11RenderTargetView *target, std::string *error)
{
	if (plan.passes.empty() || !frame || !target || !device_)
		return true;
	ComPtr<ID3D11Resource> frame_resource;
	frame->GetResource(&frame_resource);
	const size_t count = plan.passes.size();
	if (textures_.size() < count - 1)
		textures_.resize(count - 1);
	// Every texture first: a plan that cannot get one draws nothing.
	for (size_t i = 0; i + 1 < count; ++i) {
		DXGI_FORMAT format = FormatOf(plan.passes[i].kind);
		if (plan.passes[i].kind == PassKind::CopySource) {
			// A copy keeps the frame's own format (CopySubresourceRegion needs the same one).
			ComPtr<ID3D11Texture2D> frame_texture;
			D3D11_TEXTURE2D_DESC desc = {};
			if (SUCCEEDED(frame_resource.As(&frame_texture))) {
				frame_texture->GetDesc(&desc);
				format = desc.Format;
			}
		}
		if (!ensureTexture(&textures_[i], plan.passes[i].output, format, false, error)) {
			failed_ |= ScalingBit(plan.used);
			return false;
		}
	}
	Timing *timing = beginTiming(plan.used);
	bool ok = true;
	for (size_t i = 0; i < count && ok; ++i) {
		const bool last = i + 1 == count;
		PassIo io;
		io.input = i == 0 ? frame : textures_[i - 1].srv.Get();
		io.input_resource = i == 0 ? frame_resource.Get() : textures_[i - 1].texture.Get();
		io.input_size = i == 0 ? frame_size : textures_[i - 1].size;
		io.output = last ? target : textures_[i].rtv.Get();
		io.output_resource = last ? nullptr : textures_[i].texture.Get();
		io.viewport = last ? plan.visible : Rect{0, 0, plan.passes[i].output.w, plan.passes[i].output.h};
		ok = runPass(plan, plan.passes[i], io, error);
	}
	endTiming(timing);
	if (!ok)
		failed_ |= ScalingBit(plan.used);
	return ok;
}

ScalingChain::Timing *ScalingChain::beginTiming(ScalingFilter filter)
{
	pollTiming();
	Timing &t = timing_[timing_next_ % timing_.size()];
	if (!t.disjoint || t.pending)
		return nullptr; // the slot's result has not come back yet: this draw is not timed
	++timing_next_;
	t.filter = filter;
	t.serial = ++timing_serial_;
	context_->Begin(t.disjoint.Get());
	context_->End(t.begin.Get());
	return &t;
}

void ScalingChain::endTiming(Timing *t)
{
	if (!t)
		return;
	context_->End(t->end.Get());
	context_->End(t->disjoint.Get());
	t->pending = true;
}

void ScalingChain::pollTiming()
{
	for (Timing &t : timing_) {
		if (!t.pending)
			continue;
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
		UINT64 begin = 0, end = 0;
		if (context_->GetData(t.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
		    context_->GetData(t.begin.Get(), &begin, sizeof(begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
		    context_->GetData(t.end.Get(), &end, sizeof(end), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
			continue;
		t.pending = false;
		if (disjoint.Disjoint || disjoint.Frequency == 0 || end < begin || t.serial <= time_serial_)
			continue;
		time_serial_ = t.serial;
		time_filter_ = t.filter;
		time_ms_ = (double)(end - begin) * 1000.0 / (double)disjoint.Frequency;
	}
}

bool ScalingChain::takeGpuTime(ScalingFilter *filter, double *ms)
{
	if (!context_)
		return false;
	pollTiming();
	if (time_serial_ <= taken_serial_)
		return false;
	taken_serial_ = time_serial_;
	*filter = time_filter_;
	*ms = time_ms_;
	return true;
}

} // namespace yavcu
```

- [ ] **Step 6: The four files of later filters, as stubs** (each later task replaces its file's whole content). `src/output/scaling_amd.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Bilinear + CAS and AMD FSR 1 (plan 7, task 5). Until then they report that they are not part of this build,
// through the normal failure path.
#include "output/scaling_chain.h"

namespace yavcu {

bool ScalingChain::buildCas(std::string *error)
{
	if (error)
		*error = "Bilinear + CAS is not part of this build yet.";
	return false;
}

bool ScalingChain::buildFsr(std::string *error)
{
	if (error)
		*error = "AMD FSR 1 is not part of this build yet.";
	return false;
}

bool ScalingChain::runCas(const ScalingPass &, const PassIo &, float)
{
	return false;
}

bool ScalingChain::runFsrEasu(const ScalingPass &, const PassIo &)
{
	return false;
}

bool ScalingChain::runFsrRcas(const ScalingPass &, const PassIo &, float)
{
	return false;
}

} // namespace yavcu
```

  `src/output/scaling_nis_sgsr.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// NVIDIA Image Scaling and SGSR (plan 7, task 6). Until then they report that they are not part of this build,
// through the normal failure path.
#include "output/scaling_chain.h"

namespace yavcu {

bool ScalingChain::buildNis(std::string *error)
{
	if (error)
		*error = "NVIDIA Image Scaling is not part of this build yet.";
	return false;
}

bool ScalingChain::buildSgsr(std::string *error)
{
	if (error)
		*error = "SGSR is not part of this build yet.";
	return false;
}

bool ScalingChain::runNis(const ScalingPass &, const PassIo &, float, std::string *)
{
	return false;
}

bool ScalingChain::runSgsr(const ScalingPass &, const PassIo &, float)
{
	return false;
}

} // namespace yavcu
```

  `src/output/scaling_anime4k.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Anime4K (plan 7, task 7). Until then it reports that it is not part of this build, through the normal failure path.
#include "output/scaling_chain.h"

namespace yavcu {

bool ScalingChain::buildAnime4K(std::string *error)
{
	if (error)
		*error = "Anime4K is not part of this build yet.";
	return false;
}

bool ScalingChain::runAnime4K(const ScalingPass &, const PassIo &, std::string *)
{
	return false;
}

} // namespace yavcu
```

  `src/output/scaling_xbr.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// xBR (plan 7, task 8). Until then it reports that it is not part of this build, through the normal failure path.
#include "output/scaling_chain.h"

namespace yavcu {

bool ScalingChain::buildXbr(std::string *error)
{
	if (error)
		*error = "xBR is not part of this build yet.";
	return false;
}

bool ScalingChain::runXbr(const ScalingPass &, const PassIo &)
{
	return false;
}

} // namespace yavcu
```

  In `src/CMakeLists.txt`, `yavcu_output` gets, after `output/d3d11_presenter.h output/d3d11_presenter.cpp`:
  ```cmake
  output/shader_compile.h output/shader_compile.cpp
  output/scaling_hlsl.h
  output/scaling_chain.h output/scaling_chain.cpp
  output/scaling_amd.cpp output/scaling_nis_sgsr.cpp output/scaling_anime4k.cpp output/scaling_xbr.cpp
  ```

- [ ] **Step 7: The presenter interface.** In `src/output/presenter.h` add `#include "core/scaling.h"`; in `PresentParams`, after `Crop crop;`:

```cpp
	// Video > Scaling: the chosen filter, scale mode, percentage and that filter's sharpness (core/scaling.h).
	ScalingChoice scaling;
	// Checks only: the scaling filter (an int value of ScalingFilter) that is made to fail the next time it is
	// built (ScalingChain::failForCheck); -1 none.
	int scaling_fail_for_check = -1;
```

  In `IPresenter`, after `lastGenerateMs`:

```cpp
	// Scaling (core/scaling.h), output thread only: the filter the last present() drew with and whether that was
	// Lanczos standing in for a filter that only enlarges; the newest graphics-card time of a present's scaling
	// draws that was not taken yet (its filter and ms); and a filter that could not be built during a present()
	// (Bilinear was drawn instead), one report per call, oldest first, each failure once.
	virtual ScalingFilter scalingFilterUsed() const { return ScalingFilter::Bilinear; }
	virtual bool scalingFellBack() const { return false; }
	virtual bool takeScalingTime(ScalingFilter *filter, double *ms)
	{
		(void)filter;
		(void)ms;
		return false;
	}
	virtual bool takeScalingFailure(ScalingFilter *filter, std::string *text)
	{
		(void)filter;
		(void)text;
		return false;
	}
```

- [ ] **Step 8: The presenter.** `src/output/d3d11_presenter.h`: add `#include <utility>`, `#include <vector>` and `#include "output/scaling_chain.h"`; add after `apiName()`:

```cpp
	ScalingFilter scalingFilterUsed() const override { return scaling_used_; }
	bool scalingFellBack() const override { return scaling_fell_back_; }
	bool takeScalingTime(ScalingFilter *filter, double *ms) override { return chain_.takeGpuTime(filter, ms); }
	bool takeScalingFailure(ScalingFilter *filter, std::string *text) override;
```

  Remove the members `vs_`, `ps_`, `sampler_` and `crop_buffer_` (they move into the chain) and add, after `fg_error_`:

```cpp
	// Scaling: the chain owns the bilinear shader of before plan 7 and every filter. Released before the device.
	ScalingChain chain_;
	ScalingFilter scaling_used_ = ScalingFilter::Bilinear;
	bool scaling_fell_back_ = false;
	std::vector<std::pair<ScalingFilter, std::string>> scaling_failures_; // reported by present(), taken by takeScalingFailure
	void noteScalingFailure(ScalingFilter filter, const std::string &text);
```

  `src/output/d3d11_presenter.cpp`:
  - Delete `kShader` and its comment (it is in the chain now). Add `#include "core/scaling.h"`.
  - In `releaseAll()`, replace the four lines `sampler_.Reset(); crop_buffer_.Reset(); ps_.Reset(); vs_.Reset();` with `chain_.release();`.
  - In `init()`, replace everything from `ComPtr<ID3DBlob> vs_blob, ps_blob, messages;` down to the `return fail("Could not create the crop buffer", hr);` block (the shader compiles, the two shader creations, the sampler and the crop buffer) with:
    ```cpp
    	std::string chain_error;
    	if (!chain_.init(device_.Get(), context_.Get(), &chain_error)) {
    		releaseAll();
    		if (error)
    			*error = chain_error;
    		return false;
    	}
    ```
  - Add, before `bool D3D11Presenter::present`:
    ```cpp
    namespace {

    // The choice with Bilinear in place of its filter: what is drawn when that filter cannot be.
    ScalingChoice BilinearInstead(const ScalingChoice &choice)
    {
    	ScalingChoice c = choice;
    	c.filter = ScalingFilter::Bilinear;
    	c.sharpness = 0;
    	return c;
    }

    } // namespace

    void D3D11Presenter::noteScalingFailure(ScalingFilter filter, const std::string &text)
    {
    	if (!text.empty())
    		scaling_failures_.emplace_back(filter, text);
    }

    bool D3D11Presenter::takeScalingFailure(ScalingFilter *filter, std::string *text)
    {
    	if (scaling_failures_.empty())
    		return false;
    	*filter = scaling_failures_.front().first;
    	*text = scaling_failures_.front().second;
    	scaling_failures_.erase(scaling_failures_.begin());
    	return true;
    }
    ```
  - In `present()`, replace the whole `if (have_frame_) { ... }` block (from `const Crop crop = ClampCrop(...)` to the closing brace after `context_->Draw(3, 0);`) with:
    ```cpp
    	if (have_frame_) {
    		// The plan for this present (core/scaling.h); with Bilinear and the window's fit it is the draw of before
    		// plan 7: the cropped picture fitted into the back buffer by the same shader.
    		const Size frame_size{(int)frame_w_, (int)frame_h_};
    		const Size back{(int)back_w_, (int)back_h_};
    		ScalingPlan plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, params.scaling);
    		ID3D11ShaderResourceView *view = params.generated && between_view_ ? between_view_.Get() : frame_view_.Get();
    		chain_.failForCheck(params.scaling_fail_for_check);
    		std::string failure;
    		if (!chain_.prepare(plan.used, &failure)) {
    			// The filter cannot be built: Bilinear is drawn, the setting is kept, the stage logs the reason once.
    			noteScalingFailure(plan.used, failure);
    			plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, BilinearInstead(params.scaling));
    		}
    		if (!chain_.draw(view, frame_size, plan, target_.Get(), &failure) && plan.used != ScalingFilter::Bilinear) {
    			noteScalingFailure(plan.used, failure);
    			plan = PlanScaling(frame_size, params.crop, back, params.keep_aspect, BilinearInstead(params.scaling));
    			chain_.draw(view, frame_size, plan, target_.Get(), &failure);
    		}
    		scaling_used_ = plan.used;
    		scaling_fell_back_ = plan.fell_back;
    	}
    ```
    `#include "core/crop.h"` and `#include "core/geometry.h"` stay (geometry is used through the plan; remove an include only if the compiler then warns that it is unused — MSVC does not).

- [ ] **Step 9: The output stage.** `src/output/output_stage.h`: add `#include "core/scaling.h"`; after `void setVsync(bool on);`:

```cpp
	// Video > Scaling (core/scaling.h), from any thread; applied with the next present (a redraw is asked for).
	void setScaling(const ScalingChoice &choice);
	// Checks: the scaling filter (an int value of ScalingFilter; -1 none) fails the next time the presenter builds it,
	// through the normal failure path; it stays failed until the output is rebuilt.
	void failScalingFilterForCheck(int filter);
```

  private, after `Crop crop_; // under crop_mutex_`:

```cpp
	std::mutex scaling_mutex_;
	ScalingChoice scaling_; // under scaling_mutex_
	std::atomic<int> scaling_fail_for_check_{-1};
```

  `src/output/output_stage.cpp`: after `setVsync`:

```cpp
void OutputStage::setScaling(const ScalingChoice &choice)
{
	{
		std::lock_guard<std::mutex> lock(scaling_mutex_);
		scaling_ = choice;
	}
	requestRedraw();
}

void OutputStage::failScalingFilterForCheck(int filter)
{
	scaling_fail_for_check_ = filter;
	requestRedraw();
}
```

  In `run()`, where `params` is filled (after the `crop_mutex_` block):

```cpp
			{
				std::lock_guard<std::mutex> lock(scaling_mutex_);
				params.scaling = scaling_;
			}
			params.scaling_fail_for_check = scaling_fail_for_check_;
```

  and directly after the `if (present_took_ns >= kSlowCallNs && log_) ...` statement that follows `const bool ok = presenter_->present(params);`:

```cpp
			if (ok) {
				// A filter that could not be built: logged, and counted for the window's one-time message box.
				ScalingFilter failed_filter = ScalingFilter::Bilinear;
				std::string failed_text;
				while (presenter_->takeScalingFailure(&failed_filter, &failed_text)) {
					if (log_)
						log_("The scaling filter " + std::string(FilterInfo(failed_filter).name) +
						     " could not be built; Bilinear is used instead. " + failed_text);
					std::lock_guard<std::mutex> lock(stats_mutex_);
					stats_.onScalingFailed(failed_filter);
				}
				ScalingFilter timed_filter = ScalingFilter::Bilinear;
				double gpu_ms = 0.0;
				const bool timed = presenter_->takeScalingTime(&timed_filter, &gpu_ms);
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onScalingUsed(presenter_->scalingFilterUsed(), presenter_->scalingFellBack());
				if (timed)
					stats_.onScalingTime(timed_filter, gpu_ms);
			}
```

- [ ] **Step 10: Share the self-test helpers.** Create `src/app/selftest_common.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {
class OutputStage;

// The self-test's report helpers (defined in selftest.cpp), shared with its sections in other files.
namespace selftest {

void Line(const char *text); // to stdout and the report
void Line(const std::string &text);
void Check(bool ok, const char *what); // a [PASS] or [FAIL] line; a failure makes the result FAIL
void Check(bool ok, const std::string &what);
void PumpFor(unsigned long ms);   // lets this thread's window messages through for ms milliseconds
bool Near(int value, int target); // within 3

// A presented frame, as the back buffer held it just before Present: 8-bit B, G, R, A, row by row.
struct Picture {
	std::vector<uint8_t> bgra;
	uint32_t width = 0;
	uint32_t height = 0;
	const uint8_t *at(uint32_t x, uint32_t y) const { return bgra.data() + ((size_t)y * width + x) * 4; }
};
bool CapturePicture(OutputStage &stage, Picture *picture); // the next new frame presented, within 2 seconds
bool IsBackground(const uint8_t *p); // the test pattern's background B 64, G 128, R 192, each within 3
bool IsWhite(const uint8_t *p);
bool IsBlack(const uint8_t *p);
std::string PixelText(const Picture &picture, uint32_t x, uint32_t y); // "(x,y) B=.. G=.. R=.."

} // namespace selftest
} // namespace yavcu
```

  In `src/app/selftest.cpp`: add `#include "app/selftest_common.h"` and `#include "app/selftest_scaling.h"`. Restructure the top of `namespace yavcu` so that:
  1. a first anonymous namespace holds only `g_report`, `g_failures` and `g_line_mutex`;
  2. then `namespace selftest { ... }` holds the definitions of `Line` (both), `Check`, a new `void Check(bool ok, const std::string &what) { Check(ok, what.c_str()); }`, `PumpFor`, `Near`, `CapturePicture`, `IsBackground`, `IsWhite`, `IsBlack`, `PixelText` — moved unchanged from the old anonymous namespace (the old `struct Picture` is deleted: the header has it);
  3. then the existing anonymous namespace continues with `using namespace selftest;` as its first line, followed by everything else it had (`Finish`, `StopWatchdog`, `LossLine`, `DisplayLine`, `CheckPresentedPicture`, ...), in the old order.
  Nothing else changes in those functions. In `RunSelfTest`, directly after `Check(log_calls == 0, "the output logs no failure during the clean run ...");` add:
  ```cpp
  	// The scaling filters (selftest_scaling.cpp). After the clean run: compiling a filter's shaders the first time
  	// can take long enough for the output to log a slow present.
  	CheckScaling(stage);
  ```

- [ ] **Step 11: The self-test's scaling section.** `src/app/selftest_scaling.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class OutputStage;

// The scaling section of the self-test (selftest_scaling.cpp). First the filters on a still frame of the test
// pattern, on a Direct3D 11 device of its own (exact pixels, the old bilinear path, the processor's Lanczos,
// fallbacks, sharpness, properties of the ports); then each filter on the output stage, enlarging and shrinking
// (the picture's size, the filter in use, the graphics card's time per present). Leaves the stage with Bilinear,
// fit, keep-aspect off and a 400x300 back buffer, as CheckCropAndVsync left it.
void CheckScaling(OutputStage &stage);

} // namespace yavcu
```

  `src/app/selftest_scaling.cpp` (complete for this task; later tasks add to `CheckBench`, `kEnlarge` and `kShrink`):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_scaling.h"
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/crop.h"
#include "core/frame_stats.h"
#include "core/geometry.h"
#include "core/scaling.h"
#include "output/output_stage.h"
#include "output/scaling_chain.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {
namespace {

using namespace selftest;

constexpr int kPatternW = 640;
constexpr int kPatternH = 360;
constexpr int kBarX = 200; // the bench picture's white bar: x 200 to 239, rows 180 to 359
constexpr int kBarW = 40;

// The filters run on the output stage, enlarging (1280x720) and shrinking (320x180). A filter is added to a list in
// the task that builds it; Integer shrinks through Lanczos, built in Task 3.
const std::vector<ScalingFilter> kEnlarge = {ScalingFilter::Bilinear, ScalingFilter::Nearest, ScalingFilter::Integer,
					     ScalingFilter::SharpBilinear};
const std::vector<ScalingFilter> kShrink = {ScalingFilter::Bilinear, ScalingFilter::Nearest, ScalingFilter::SharpBilinear};

ScalingChoice Choice(ScalingFilter filter, ScaleMode mode = ScaleMode::Fit, int percent = 100, int sharpness = 0)
{
	ScalingChoice c;
	c.filter = filter;
	c.mode = mode;
	c.percent = percent;
	c.sharpness = sharpness;
	return c;
}

// One frame of the test pattern (src/engine/test_pattern.cpp) with its bar at x 200: background B 64, G 128,
// R 192, the white bar 40 pixels wide in the lower half.
std::vector<uint8_t> BenchPattern()
{
	std::vector<uint8_t> pixels((size_t)kPatternW * kPatternH * 4);
	for (int y = 0; y < kPatternH; ++y)
		for (int x = 0; x < kPatternW; ++x) {
			const bool white = y >= kPatternH / 2 && x >= kBarX && x < kBarX + kBarW;
			uint8_t *p = &pixels[((size_t)y * kPatternW + x) * 4];
			p[0] = white ? 255 : 64;
			p[1] = white ? 255 : 128;
			p[2] = white ? 255 : 192;
			p[3] = 255;
		}
	return pixels;
}

// The bench: a device of its own, the still pattern as a texture, render targets of any size read back to the
// processor, and a ScalingChain on that device. A still frame gives exact pixels and the same picture twice; the
// moving pattern of the engine cannot.
class Bench {
public:
	bool init(std::string *error)
	{
		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
		HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
					       2, D3D11_SDK_VERSION, &device_, nullptr, &context_);
		if (FAILED(hr)) {
			*error = "D3D11CreateDevice failed";
			return false;
		}
		pattern_ = BenchPattern();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = kPatternW;
		td.Height = kPatternH;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		const D3D11_SUBRESOURCE_DATA data = {pattern_.data(), kPatternW * 4, 0};
		hr = device_->CreateTexture2D(&td, &data, &frame_);
		if (SUCCEEDED(hr))
			hr = device_->CreateShaderResourceView(frame_.Get(), nullptr, &frame_view_);
		if (FAILED(hr)) {
			*error = "the bench picture could not be made";
			return false;
		}
		return chain_.init(device_.Get(), context_.Get(), error);
	}

	// Draws the bench picture with `choice` into an area of area.w x area.h, keep-aspect on, as the presenter does:
	// cleared to black, then the chain. False (with *error when there is a text) when the filter cannot be
	// prepared or drawn.
	bool draw(const ScalingChoice &choice, Size area, Picture *out, ScalingPlan *plan, std::string *error,
		  const Crop &crop = Crop{})
	{
		*plan = PlanScaling(Size{kPatternW, kPatternH}, crop, area, true, choice);
		if (!makeTarget(area)) {
			*error = "the bench target could not be made";
			return false;
		}
		const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
		context_->ClearRenderTargetView(target_view_.Get(), black);
		std::string text;
		if (!chain_.prepare(plan->used, &text)) {
			*error = text.empty() ? std::string(FilterInfo(plan->used).name) + " failed to build before" : text;
			return false;
		}
		if (!chain_.draw(frame_view_.Get(), Size{kPatternW, kPatternH}, *plan, target_view_.Get(), &text)) {
			*error = text;
			return false;
		}
		return readBack(out);
	}

	// The reference for "Bilinear is unchanged": the shader and the draw of d3d11_presenter.cpp's present() at commit
	// 587cd62 (before plan 7), copied unchanged, for the uncropped pattern with keep-aspect on.
	bool drawOldBilinear(Size area, Picture *out, std::string *error)
	{
		static const char kOldShader[] = R"(
cbuffer Crop : register(b0) { float4 uv_scale_offset; float4 uv_min_max; };
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut vs(uint id : SV_VertexID)
{
	VSOut o;
	float2 base_uv = float2((id << 1) & 2, id & 2);
	o.uv = base_uv * uv_scale_offset.xy + uv_scale_offset.zw;
	o.pos = float4(base_uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
Texture2D tex : register(t0);
SamplerState smp : register(s0);
float4 ps(VSOut i) : SV_Target { return float4(tex.Sample(smp, clamp(i.uv, uv_min_max.xy, uv_min_max.zw)).rgb, 1); }
)";
		ComPtr<ID3DBlob> vs_blob, ps_blob, messages;
		ComPtr<ID3D11VertexShader> vs;
		ComPtr<ID3D11PixelShader> ps;
		ComPtr<ID3D11SamplerState> sampler;
		ComPtr<ID3D11Buffer> buffer;
		HRESULT hr = D3DCompile(kOldShader, sizeof(kOldShader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0,
					&vs_blob, &messages);
		if (SUCCEEDED(hr))
			hr = D3DCompile(kOldShader, sizeof(kOldShader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps_blob,
					&messages);
		if (SUCCEEDED(hr))
			hr = device_->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs);
		if (SUCCEEDED(hr))
			hr = device_->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps);
		D3D11_SAMPLER_DESC smp = {};
		smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		smp.MaxLOD = D3D11_FLOAT32_MAX;
		if (SUCCEEDED(hr))
			hr = device_->CreateSamplerState(&smp, &sampler);
		D3D11_BUFFER_DESC bd = {};
		bd.ByteWidth = 32;
		bd.Usage = D3D11_USAGE_DYNAMIC;
		bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (SUCCEEDED(hr))
			hr = device_->CreateBuffer(&bd, nullptr, &buffer);
		if (FAILED(hr) || !makeTarget(area)) {
			*error = "the old bilinear path could not be built";
			return false;
		}
		const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
		context_->OMSetRenderTargets(1, target_view_.GetAddressOf(), nullptr);
		context_->ClearRenderTargetView(target_view_.Get(), black);
		const Crop crop = ClampCrop(Crop{}, kPatternW, kPatternH);
		const Size shown = CroppedSize(crop, kPatternW, kPatternH);
		const Rect r = FitRect(shown.w, shown.h, area.w, area.h, true);
		const UvTransform uv = CropUv(crop, kPatternW, kPatternH);
		const UvBounds bounds = CropUvBounds(crop, kPatternW, kPatternH);
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (SUCCEEDED(context_->Map(buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
			const float values[8] = {uv.scale_u,   uv.scale_v,   uv.offset_u,  uv.offset_v,
						 bounds.min_u, bounds.min_v, bounds.max_u, bounds.max_v};
			std::memcpy(mapped.pData, values, sizeof(values));
			context_->Unmap(buffer.Get(), 0);
		}
		context_->VSSetConstantBuffers(0, 1, buffer.GetAddressOf());
		context_->PSSetConstantBuffers(0, 1, buffer.GetAddressOf());
		D3D11_VIEWPORT vp = {(float)r.x, (float)r.y, (float)r.w, (float)r.h, 0.0f, 1.0f};
		context_->RSSetViewports(1, &vp);
		context_->IASetInputLayout(nullptr);
		context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context_->VSSetShader(vs.Get(), nullptr, 0);
		context_->PSSetShader(ps.Get(), nullptr, 0);
		ID3D11ShaderResourceView *view = frame_view_.Get();
		context_->PSSetShaderResources(0, 1, &view);
		context_->PSSetSamplers(0, 1, sampler.GetAddressOf());
		context_->Draw(3, 0);
		ID3D11ShaderResourceView *none = nullptr;
		context_->PSSetShaderResources(0, 1, &none);
		return readBack(out);
	}

	// The newest graphics-card time of the chain, waiting up to a second for it.
	bool timeOf(ScalingFilter *filter, double *ms)
	{
		context_->Flush();
		for (int i = 0; i < 500; ++i) {
			if (chain_.takeGpuTime(filter, ms))
				return true;
			Sleep(2);
		}
		return false;
	}

	const std::vector<uint8_t> &pattern() const { return pattern_; }

private:
	bool makeTarget(Size area)
	{
		if (target_ && target_size_ == area)
			return true;
		target_.Reset();
		target_view_.Reset();
		staging_.Reset();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = (UINT)area.w;
		td.Height = (UINT)area.h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_RENDER_TARGET;
		if (FAILED(device_->CreateTexture2D(&td, nullptr, &target_)) ||
		    FAILED(device_->CreateRenderTargetView(target_.Get(), nullptr, &target_view_)))
			return false;
		td.Usage = D3D11_USAGE_STAGING;
		td.BindFlags = 0;
		td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging_)))
			return false;
		target_size_ = area;
		return true;
	}

	bool readBack(Picture *out)
	{
		context_->CopyResource(staging_.Get(), target_.Get());
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			return false;
		out->width = (uint32_t)target_size_.w;
		out->height = (uint32_t)target_size_.h;
		const size_t row = (size_t)out->width * 4;
		out->bgra.resize(row * out->height);
		for (uint32_t y = 0; y < out->height; ++y)
			std::memcpy(out->bgra.data() + row * y, static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y, row);
		context_->Unmap(staging_.Get(), 0);
		return true;
	}

	ComPtr<ID3D11Device> device_;
	ComPtr<ID3D11DeviceContext> context_;
	std::vector<uint8_t> pattern_;
	ComPtr<ID3D11Texture2D> frame_;
	ComPtr<ID3D11ShaderResourceView> frame_view_;
	ComPtr<ID3D11Texture2D> target_;
	ComPtr<ID3D11RenderTargetView> target_view_;
	ComPtr<ID3D11Texture2D> staging_;
	Size target_size_;
	ScalingChain chain_;
};

// One exact pixel: printed and checked in one line.
void ExpectPixel(const Picture &p, uint32_t x, uint32_t y, int b, int g, int r, const std::string &what)
{
	const bool inside = x < p.width && y < p.height;
	const bool ok = inside && p.at(x, y)[0] == b && p.at(x, y)[1] == g && p.at(x, y)[2] == r;
	char line[512];
	std::snprintf(line, sizeof(line), "%s: pixel %s, expected B=%d G=%d R=%d", what.c_str(),
		      inside ? PixelText(p, x, y).c_str() : "(outside the picture)", b, g, r);
	Check(ok, line);
}

void ExpectBlack(const Picture &p, uint32_t x, uint32_t y, const std::string &what)
{
	ExpectPixel(p, x, y, 0, 0, 0, what);
}

void ExpectNotBlack(const Picture &p, uint32_t x, uint32_t y, const std::string &what)
{
	const bool inside = x < p.width && y < p.height;
	char line[512];
	std::snprintf(line, sizeof(line), "%s: pixel %s is not black", what.c_str(),
		      inside ? PixelText(p, x, y).c_str() : "(outside the picture)");
	Check(inside && !IsBlack(p.at(x, y)), line);
}

// The number of bytes in which two pictures of the same size differ (all of them when the sizes differ).
size_t CountDifferent(const Picture &a, const Picture &b)
{
	if (a.width != b.width || a.height != b.height)
		return std::max(a.bgra.size(), b.bgra.size());
	size_t n = 0;
	for (size_t i = 0; i < a.bgra.size(); ++i)
		n += a.bgra[i] != b.bgra[i] ? 1 : 0;
	return n;
}

// The edge contrast of a row: the sum of the squared steps of the green channel from pixel to pixel. A sharper
// edge between the same two colours puts the change into fewer, larger steps, which gives a larger sum.
long long EdgeEnergy(const Picture &p, uint32_t y)
{
	long long sum = 0;
	for (uint32_t x = 0; x + 1 < p.width; ++x) {
		const long long step = (long long)p.at(x + 1, y)[1] - (long long)p.at(x, y)[1];
		sum += step * step;
	}
	return sum;
}

// Prints the graphics card's time of the bench's last draw.
void PrintTime(Bench &bench, const char *label)
{
	ScalingFilter filter = ScalingFilter::Bilinear;
	double ms = 0.0;
	char line[256];
	if (bench.timeOf(&filter, &ms))
		std::snprintf(line, sizeof(line), "bench %s: %.3f ms on the graphics card (%s)", label, ms, FilterInfo(filter).name);
	else
		std::snprintf(line, sizeof(line), "bench %s: no graphics-card time came back within a second", label);
	Line(line);
}

void CheckBench(Bench &bench)
{
	Picture now, old;
	ScalingPlan plan;
	std::string error;
	char line[512];

	// Bilinear against the old path: enlarged to 1280x720, and shrunk with bars into 400x300.
	for (const Size area : {Size{1280, 720}, Size{400, 300}}) {
		const bool drawn = bench.draw(Choice(ScalingFilter::Bilinear), area, &now, &plan, &error);
		const bool old_drawn = bench.drawOldBilinear(area, &old, &error);
		if (!drawn || !old_drawn)
			Line("bench Bilinear: " + error);
		const size_t differ = CountDifferent(now, old);
		std::snprintf(line, sizeof(line), "bench Bilinear %dx%d: %zu of %zu bytes differ from the old bilinear path", area.w,
			      area.h, differ, old.bgra.size());
		Line(line);
		std::snprintf(line, sizeof(line), "Bilinear draws exactly the picture of the presenter's old bilinear path (%dx%d)",
			      area.w, area.h);
		Check(drawn && old_drawn && differ == 0, line);
	}
	bench.draw(Choice(ScalingFilter::Bilinear), Size{1280, 720}, &now, &plan, &error);
	PrintTime(bench, "Bilinear 1280x720");

	// Nearest at exactly twice: every source pixel is a 2x2 block; the bar (source x 200 to 239) covers x 400 to 479.
	{
		const bool drawn = bench.draw(Choice(ScalingFilter::Nearest), Size{1280, 720}, &now, &plan, &error);
		if (!drawn)
			Line("bench Nearest: " + error);
		Check(drawn && now.width == 1280 && now.height == 720, "Nearest at 1280x720 draws a picture of the planned size");
		ExpectPixel(now, 0, 0, 64, 128, 192, "Nearest 2x, top left");
		ExpectPixel(now, 399, 540, 64, 128, 192, "Nearest 2x, left of the bar");
		ExpectPixel(now, 400, 540, 255, 255, 255, "Nearest 2x, the bar's first column");
		ExpectPixel(now, 479, 540, 255, 255, 255, "Nearest 2x, the bar's last column");
		ExpectPixel(now, 480, 540, 64, 128, 192, "Nearest 2x, right of the bar");
		ExpectPixel(now, 440, 359, 64, 128, 192, "Nearest 2x, the row above the bar");
		ExpectPixel(now, 440, 360, 255, 255, 255, "Nearest 2x, the bar's first row");
		PrintTime(bench, "Nearest 1280x720");
	}

	// Integer in 1600x900: n = 2, 1280x720 centred at (160,90), black around it.
	{
		const bool drawn = bench.draw(Choice(ScalingFilter::Integer), Size{1600, 900}, &now, &plan, &error);
		if (!drawn)
			Line("bench Integer: " + error);
		std::snprintf(line, sizeof(line), "bench Integer 1600x900: factor %d, target %dx%d at (%d,%d)", plan.integer_factor,
			      plan.target.w, plan.target.h, plan.target.x, plan.target.y);
		Line(line);
		Check(drawn && plan.used == ScalingFilter::Integer && plan.integer_factor == 2 && plan.target == (Rect{160, 90, 1280, 720}),
		      "Integer in 1600x900 uses twice the source, centred");
		ExpectBlack(now, 159, 450, "Integer, left of the picture");
		ExpectPixel(now, 160, 450, 64, 128, 192, "Integer, the picture's first column");
		ExpectPixel(now, 559, 450, 64, 128, 192, "Integer, left of the bar");
		ExpectPixel(now, 560, 450, 255, 255, 255, "Integer, the bar's first column");
		ExpectPixel(now, 639, 450, 255, 255, 255, "Integer, the bar's last column");
		ExpectPixel(now, 640, 450, 64, 128, 192, "Integer, right of the bar");
		ExpectPixel(now, 1439, 450, 64, 128, 192, "Integer, the picture's last column");
		ExpectBlack(now, 1440, 450, "Integer, right of the picture");
		ExpectBlack(now, 800, 89, "Integer, above the picture");
		ExpectPixel(now, 800, 90, 64, 128, 192, "Integer, the picture's first row");
		ExpectPixel(now, 600, 809, 255, 255, 255, "Integer, the picture's last row in the bar");
		ExpectBlack(now, 800, 810, "Integer, below the picture");
		PrintTime(bench, "Integer 1600x900");
	}

	// Sharp Bilinear at 2.5 times: hard edges, so more edge contrast than Bilinear across the bar.
	{
		Picture bilinear;
		const bool drawn = bench.draw(Choice(ScalingFilter::SharpBilinear), Size{1600, 900}, &now, &plan, &error) &&
				   bench.draw(Choice(ScalingFilter::Bilinear), Size{1600, 900}, &bilinear, &plan, &error);
		if (!drawn)
			Line("bench Sharp Bilinear: " + error);
		const long long sharp = drawn ? EdgeEnergy(now, 675) : 0;
		const long long soft = drawn ? EdgeEnergy(bilinear, 675) : 0;
		std::snprintf(line, sizeof(line), "bench Sharp Bilinear 1600x900: edge energy of row 675 %lld, Bilinear's %lld", sharp, soft);
		Line(line);
		Check(drawn && sharp > soft, "Sharp Bilinear at 2.5 times has more edge contrast than Bilinear");
		ExpectPixel(now, 550, 675, 255, 255, 255, "Sharp Bilinear, inside the bar");
	}

	// Custom 50 %, 100 % and 300 % in a 640x360 area, with Nearest and Bilinear.
	for (const ScalingFilter f : {ScalingFilter::Nearest, ScalingFilter::Bilinear}) {
		const std::string name = FilterInfo(f).name;
		const bool half = bench.draw(Choice(f, ScaleMode::Custom, 50), Size{640, 360}, &now, &plan, &error);
		if (!half)
			Line("bench " + name + " 50 %: " + error);
		Check(half && plan.target == (Rect{160, 90, 320, 180}), name + " at 50 % has a 320x180 target centred at (160,90)");
		ExpectBlack(now, 159, 180, name + " 50 %, left of the picture");
		ExpectNotBlack(now, 160, 180, name + " 50 %, the picture's first column");
		ExpectNotBlack(now, 479, 180, name + " 50 %, the picture's last column");
		ExpectBlack(now, 480, 180, name + " 50 %, right of the picture");
		ExpectBlack(now, 320, 89, name + " 50 %, above the picture");
		ExpectNotBlack(now, 320, 90, name + " 50 %, the picture's first row");
		ExpectNotBlack(now, 320, 269, name + " 50 %, the picture's last row");
		ExpectBlack(now, 320, 270, name + " 50 %, below the picture");

		const bool same = bench.draw(Choice(f, ScaleMode::Custom, 100), Size{640, 360}, &now, &plan, &error);
		Check(same && plan.target == (Rect{0, 0, 640, 360}), name + " at 100 % has the source's size as its target");
		if (f == ScalingFilter::Nearest) {
			bool identical = same && now.bgra.size() == bench.pattern().size();
			for (size_t i = 0; identical && i < now.bgra.size(); i += 4)
				identical = now.bgra[i] == bench.pattern()[i] && now.bgra[i + 1] == bench.pattern()[i + 1] &&
					    now.bgra[i + 2] == bench.pattern()[i + 2];
			Check(identical, "Nearest at 100 % draws the pattern itself, pixel for pixel");
		}

		const bool triple = bench.draw(Choice(f, ScaleMode::Custom, 300), Size{640, 360}, &now, &plan, &error);
		std::snprintf(line, sizeof(line), "bench %s 300 %%: target %dx%d at (%d,%d), visible source %.3f,%.3f %.3fx%.3f",
			      name.c_str(), plan.target.w, plan.target.h, plan.target.x, plan.target.y, plan.visible_source.x,
			      plan.visible_source.y, plan.visible_source.w, plan.visible_source.h);
		Line(line);
		Check(triple && plan.target == (Rect{-640, -360, 1920, 1080}) && plan.visible == (Rect{0, 0, 640, 360}),
		      name + " at 300 % has a 1920x1080 target with its edges cut off equally");
		ExpectNotBlack(now, 0, 0, name + " 300 %, top left corner (cut off, not black)");
		ExpectNotBlack(now, 639, 0, name + " 300 %, top right corner");
		ExpectNotBlack(now, 0, 359, name + " 300 %, bottom left corner");
		ExpectNotBlack(now, 639, 359, name + " 300 %, bottom right corner");
		if (f == ScalingFilter::Nearest) {
			// Output pixel x shows source x 213.333 + (x + 0.5) / 3: the bar ends after output x 79, starts at row 180.
			ExpectPixel(now, 79, 300, 255, 255, 255, "Nearest 300 %, the bar's last column");
			ExpectPixel(now, 80, 300, 64, 128, 192, "Nearest 300 %, right of the bar");
			ExpectPixel(now, 40, 179, 64, 128, 192, "Nearest 300 %, above the bar");
			ExpectPixel(now, 40, 180, 255, 255, 255, "Nearest 300 %, the bar's first row");
		}
	}
}

// One filter on the output stage at `area` (keep-aspect on): the presented picture has the back buffer's size and
// is not blank where the plan draws, the filter in use is the planned one, and its graphics-card time per present
// is printed and at most 8 ms.
void CheckOnStage(OutputStage &stage, ScalingFilter filter, Size area)
{
	ScalingChoice choice = Choice(filter);
	choice.sharpness = std::max(0, FilterInfo(filter).default_sharpness);
	stage.setScaling(choice);
	stage.resize((uint32_t)area.w, (uint32_t)area.h);
	PumpFor(500);
	Picture picture;
	const bool captured = CapturePicture(stage, &picture) && picture.width == (uint32_t)area.w &&
			      picture.height == (uint32_t)area.h;
	PumpFor(300); // more presents, so that their graphics-card times come back
	const StatsSnapshot s = stage.stats();
	const ScalingPlan plan = PlanScaling(Size{kPatternW, kPatternH}, Crop{}, area, true, choice);
	const uint32_t x = (uint32_t)(plan.visible.x + plan.visible.w / 2);
	const uint32_t y = (uint32_t)(plan.visible.y + plan.visible.h / 4); // the upper half: the background
	const std::string name = FilterInfo(filter).name;
	char line[512];
	std::snprintf(line, sizeof(line),
		      "output %s at %dx%d: picture %ux%u, in use %s (planned %s), %.3f ms per present on the graphics card "
		      "(%llu measured), pixel %s",
		      name.c_str(), area.w, area.h, picture.width, picture.height, FilterInfo(s.scaling_filter).name,
		      FilterInfo(plan.used).name, s.scaling_ms, (unsigned long long)s.scaling_timed,
		      captured ? PixelText(picture, x, y).c_str() : "(none)");
	Line(line);
	std::snprintf(line, sizeof(line), "%s at %dx%d", name.c_str(), area.w, area.h);
	const std::string at = line;
	Check(captured, at + ": the presented picture has the back buffer's size");
	Check(captured && !IsBlack(picture.at(x, y)), at + ": the presented picture is not blank where the plan draws");
	Check(s.scaling_filter == plan.used, at + ": the filter in use is the planned one");
	Check(s.scaling_timed > 0 && s.scaling_ms <= 8.0, at + ": at most 8 ms of graphics-card time per present");
}

} // namespace

void CheckScaling(OutputStage &stage)
{
	Line("scaling: a still frame of the test pattern on a device of its own");
	Bench bench;
	std::string error;
	const bool ready = bench.init(&error);
	if (!ready)
		Line("scaling bench: " + error);
	Check(ready, "the scaling bench's device, picture and chain are built");
	if (ready)
		CheckBench(bench);

	Line("scaling on the output stage");
	stage.setKeepAspect(true);
	for (const ScalingFilter f : kEnlarge)
		CheckOnStage(stage, f, Size{1280, 720});
	for (const ScalingFilter f : kShrink)
		CheckOnStage(stage, f, Size{320, 180});
	const StatsSnapshot s = stage.stats();
	char line[128];
	std::snprintf(line, sizeof(line), "scaling filters that failed to build on the output: mask 0x%x", s.scaling_failed);
	Line(line);
	Check(s.scaling_failed == 0, "no scaling filter failed to build on the output");
	stage.setScaling(ScalingChoice{});
	stage.setKeepAspect(false);
	stage.resize(400, 300);
	PumpFor(300);
}

} // namespace yavcu
```

  In `src/CMakeLists.txt`, the `yavcu` executable gets `app/selftest_common.h app/selftest_scaling.h app/selftest_scaling.cpp` after `app/selftest.h app/selftest.cpp`, and `d3d11 d3dcompiler` added to its `target_link_libraries`.

- [ ] **Step 12: Build and run everything.** `.\build.bat`. Expected as in the Commands section. The self-test report (`build\app\selftest-report.txt`) has the new lines starting with `scaling:`, `bench ...`, `output ... at 1280x720`, `output ... at 320x180`, all checks PASS, and still `[PASS] the output logs no failure during the clean run ...`. Paste the scaling lines into the report to the controller. Run the self-test twice more (`powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode selftest`) and report each RESULT line and its duration.

  If "Bilinear draws exactly the picture of the presenter's old bilinear path" fails: the chain's bilinear draw is not the old one; compare `drawBilinear` with the old `present()` value by value (do not loosen the check).

- [ ] **Step 13: Commit.**

```powershell
git add -A
git commit -m @'
Scaling chain: Bilinear unchanged, Nearest, Integer, Sharp Bilinear, custom scale factor, graphics-card time

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---
### Task 3: Lanczos and the fallback

**Files:**
- Modify: `src/output/scaling_chain.cpp`, `src/app/selftest_scaling.cpp`

**Interfaces:**
- Consumes: `ScalingChain` (Task 2), `LanczosWeight`, `LanczosKernelScale`, `PassKind::LanczosH/LanczosV`, `ScalingPass::kernel_scale` (Task 1); the bench helpers of `selftest_scaling.cpp` (Task 2).
- Produces: `ScalingChain::buildLanczos` (real); in `selftest_scaling.cpp` the file-local helpers `std::vector<uint8_t> LanczosReference(const std::vector<uint8_t> &pattern, int frame_w, const ScalingPlan &plan)`, `int MaxDifference(const Picture &picture, const std::vector<uint8_t> &reference, const Rect &visible)`, `void CheckLanczos(Bench &bench)` and `void CheckFallbackEqualsLanczos(Bench &bench, ScalingFilter filter)` (Tasks 5 to 8 call the last one for their filters).

The fallback itself is already in the planning function (Task 1): every filter whose `can_shrink` is false gets `used == Lanczos` while the picture is shrunk, and the presenter prepares and draws `plan.used`. This task makes Lanczos drawable, so Integer now really falls back; FSR 1, NIS, SGSR, Anime4K and xBR fall back the same way from their own tasks on.

- [ ] **Step 1: Write the failing self-test lines.** In `src/app/selftest_scaling.cpp`, in the anonymous namespace before `CheckBench`, add:

```cpp
// The Lanczos picture of a plan (LanczosH from the frame, then LanczosV), computed on the processor in double
// precision with the same taps, weights and clamping as the shaders: 8-bit B, G, R, A of the visible rectangle.
std::vector<uint8_t> LanczosReference(const std::vector<uint8_t> &pattern, int frame_w, const ScalingPlan &plan)
{
	const ScalingPass &h = plan.passes[0];
	const ScalingPass &v = plan.passes[1];
	std::vector<double> mid((size_t)h.output.w * h.output.h * 3);
	for (int oy = 0; oy < h.output.h; ++oy)
		for (int ox = 0; ox < h.output.w; ++ox) {
			const double px = h.input.x + (ox + 0.5) * h.input.w / h.output.w;
			const double py = h.input.y + (oy + 0.5) * h.input.h / h.output.h;
			const int y = std::clamp((int)std::floor(py), h.readable.y, h.readable.y + h.readable.h - 1);
			const double k = h.kernel_scale;
			const int x0 = (int)std::floor(px - kLanczosLobes * k - 0.5);
			const int x1 = (int)std::ceil(px + kLanczosLobes * k - 0.5);
			double sum[3] = {0.0, 0.0, 0.0};
			double weights = 0.0;
			for (int x = x0; x <= x1; ++x) {
				const double w = LanczosWeight((x + 0.5 - px) / k);
				const int xc = std::clamp(x, h.readable.x, h.readable.x + h.readable.w - 1);
				const uint8_t *p = &pattern[((size_t)y * frame_w + xc) * 4];
				for (int c = 0; c < 3; ++c)
					sum[c] += w * p[c] / 255.0;
				weights += w;
			}
			for (int c = 0; c < 3; ++c)
				mid[((size_t)oy * h.output.w + ox) * 3 + c] = sum[c] / weights;
		}
	std::vector<uint8_t> out((size_t)v.output.w * v.output.h * 4);
	for (int oy = 0; oy < v.output.h; ++oy)
		for (int ox = 0; ox < v.output.w; ++ox) {
			const double px = v.input.x + (ox + 0.5) * v.input.w / v.output.w;
			const double py = v.input.y + (oy + 0.5) * v.input.h / v.output.h;
			const int x = std::clamp((int)std::floor(px), v.readable.x, v.readable.x + v.readable.w - 1);
			const double k = v.kernel_scale;
			const int y0 = (int)std::floor(py - kLanczosLobes * k - 0.5);
			const int y1 = (int)std::ceil(py + kLanczosLobes * k - 0.5);
			double sum[3] = {0.0, 0.0, 0.0};
			double weights = 0.0;
			for (int y = y0; y <= y1; ++y) {
				const double w = LanczosWeight((y + 0.5 - py) / k);
				const int yc = std::clamp(y, v.readable.y, v.readable.y + v.readable.h - 1);
				for (int c = 0; c < 3; ++c)
					sum[c] += w * mid[((size_t)yc * h.output.w + x) * 3 + c];
				weights += w;
			}
			uint8_t *o = &out[((size_t)oy * v.output.w + ox) * 4];
			for (int c = 0; c < 3; ++c)
				o[c] = (uint8_t)std::lround(std::clamp(sum[c] / weights, 0.0, 1.0) * 255.0);
			o[3] = 255;
		}
	return out;
}

// The largest difference of one channel between the visible rectangle of a picture and a reference of that
// rectangle's size; 256 when the sizes do not fit.
int MaxDifference(const Picture &picture, const std::vector<uint8_t> &reference, const Rect &visible)
{
	if ((size_t)visible.w * visible.h * 4 != reference.size() || (uint32_t)(visible.x + visible.w) > picture.width ||
	    (uint32_t)(visible.y + visible.h) > picture.height)
		return 256;
	int worst = 0;
	for (int y = 0; y < visible.h; ++y)
		for (int x = 0; x < visible.w; ++x) {
			const uint8_t *p = picture.at((uint32_t)(visible.x + x), (uint32_t)(visible.y + y));
			const uint8_t *r = &reference[((size_t)y * visible.w + x) * 4];
			for (int c = 0; c < 3; ++c)
				worst = std::max(worst, std::abs((int)p[c] - (int)r[c]));
		}
	return worst;
}

// Lanczos against the processor's reference: enlarged, shrunk by 2 (kernel twice as wide), shrunk by 5 (kernel at
// its limit of 4), and at 300 % with the edges cut off. At most 2 of 255 per channel apart.
void CheckLanczos(Bench &bench)
{
	struct Case {
		Size area;
		ScaleMode mode;
		int percent;
		const char *label;
	};
	const Case cases[] = {{{1280, 720}, ScaleMode::Fit, 100, "1280x720"},
			      {{320, 180}, ScaleMode::Fit, 100, "320x180"},
			      {{128, 72}, ScaleMode::Fit, 100, "128x72"},
			      {{640, 360}, ScaleMode::Custom, 300, "300 % in 640x360"}};
	for (const Case &c : cases) {
		Picture picture;
		ScalingPlan plan;
		std::string error;
		const bool drawn = bench.draw(Choice(ScalingFilter::Lanczos, c.mode, c.percent), c.area, &picture, &plan, &error);
		if (!drawn)
			Line(std::string("bench Lanczos ") + c.label + ": " + error);
		const int worst = drawn && plan.passes.size() == 2 ? MaxDifference(picture, LanczosReference(bench.pattern(), kPatternW, plan), plan.visible) : 256;
		char line[512];
		std::snprintf(line, sizeof(line), "bench Lanczos %s: kernel widening %.3f x %.3f, largest difference from the processor's reference %d of 255",
			      c.label, plan.passes.size() == 2 ? plan.passes[0].kernel_scale : 0.0f,
			      plan.passes.size() == 2 ? plan.passes[1].kernel_scale : 0.0f, worst);
		Line(line);
		std::snprintf(line, sizeof(line), "Lanczos %s is within 2 of 255 per channel of the processor's reference", c.label);
		Check(drawn && worst <= 2, line);
		if (c.mode == ScaleMode::Fit && c.area.w == 1280)
			PrintTime(bench, "Lanczos 1280x720");
	}
}

// A filter that only enlarges, drawn shrunk (320x180, and 50 % in 640x360), gives exactly the picture of Lanczos
// chosen directly.
void CheckFallbackEqualsLanczos(Bench &bench, ScalingFilter filter)
{
	struct Case {
		Size area;
		ScaleMode mode;
		int percent;
		const char *label;
	};
	const Case cases[] = {{{320, 180}, ScaleMode::Fit, 100, "320x180"}, {{640, 360}, ScaleMode::Custom, 50, "50 % in 640x360"}};
	for (const Case &c : cases) {
		Picture fallback, lanczos;
		ScalingPlan plan, lanczos_plan;
		std::string error;
		const bool drawn = bench.draw(Choice(filter, c.mode, c.percent, 100), c.area, &fallback, &plan, &error) &&
				   bench.draw(Choice(ScalingFilter::Lanczos, c.mode, c.percent), c.area, &lanczos, &lanczos_plan, &error);
		if (!drawn)
			Line(std::string("bench fallback of ") + FilterInfo(filter).name + ": " + error);
		const size_t differ = drawn ? CountDifferent(fallback, lanczos) : 0;
		char line[512];
		std::snprintf(line, sizeof(line), "bench %s shrunk to %s: in use %s (fallback %s), %zu bytes differ from Lanczos chosen directly",
			      FilterInfo(filter).name, c.label, FilterInfo(plan.used).name, plan.fell_back ? "yes" : "no", differ);
		Line(line);
		std::snprintf(line, sizeof(line), "%s shrunk to %s falls back to Lanczos and gives the same picture as Lanczos chosen directly",
			      FilterInfo(filter).name, c.label);
		Check(drawn && plan.used == ScalingFilter::Lanczos && plan.fell_back && differ == 0, line);
	}
}
```

  At the end of `CheckBench` add:

```cpp
	CheckLanczos(bench);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Integer);
```

  and change the two lists to:

```cpp
const std::vector<ScalingFilter> kEnlarge = {ScalingFilter::Bilinear, ScalingFilter::Nearest, ScalingFilter::Integer,
					     ScalingFilter::SharpBilinear, ScalingFilter::Lanczos};
const std::vector<ScalingFilter> kShrink = {ScalingFilter::Bilinear, ScalingFilter::Nearest, ScalingFilter::Integer,
					    ScalingFilter::SharpBilinear, ScalingFilter::Lanczos};
```

  Run `.\build.bat`. Expected: it builds; the `selftest` entry FAILS on the new lines ("Lanczos 1280x720 is within 2 ...", the fallback lines, "Lanczos at 1280x720: the filter in use is the planned one", "Integer at 320x180 ...", "no scaling filter failed to build on the output"), because Lanczos is "not part of this build yet". Report the FAIL lines.

- [ ] **Step 2: The Lanczos shaders.** In `src/output/scaling_chain.cpp`, append to the text of `kOwnShaders` (inside the raw string, after `ps_sharp`):

```hlsl
static const float kPi = 3.14159265358979;

// sinc(x) sinc(x / 3) for |x| < 3, else 0 (core/scaling.cpp's LanczosWeight in single precision).
float LanczosWeight(float x)
{
	x = abs(x);
	if (x < 1e-5)
		return 1.0;
	if (x >= 3.0)
		return 0.0;
	float px = kPi * x;
	return 3.0 * sin(px) * sin(px / 3.0) / (px * px);
}

// Horizontal Lanczos, 3 lobes, the kernel widened params.x times; the output keeps the input's rows. The taps are
// every input pixel whose centre is less than 3 widened lobes away; positions outside the readable part repeat
// its edge; the weights are normalised.
float4 ps_lanczos_h(float4 svpos : SV_Position) : SV_Target
{
	float2 p = InputPos(svpos.xy);
	float k = params.x;
	int y = clamp(int(floor(p.y)), int(readable.y), int(readable.w) - 1);
	int x0 = int(floor(p.x - 3.0 * k - 0.5));
	int x1 = int(ceil(p.x + 3.0 * k - 0.5));
	float3 sum = 0;
	float weights = 0;
	[loop] for (int x = x0; x <= x1; ++x) {
		float w = LanczosWeight((x + 0.5 - p.x) / k);
		sum += w * src.Load(int3(clamp(x, int(readable.x), int(readable.z) - 1), y, 0)).rgb;
		weights += w;
	}
	return float4(sum / weights, 1);
}

// The same, vertical.
float4 ps_lanczos_v(float4 svpos : SV_Position) : SV_Target
{
	float2 p = InputPos(svpos.xy);
	float k = params.x;
	int x = clamp(int(floor(p.x)), int(readable.x), int(readable.z) - 1);
	int y0 = int(floor(p.y - 3.0 * k - 0.5));
	int y1 = int(ceil(p.y + 3.0 * k - 0.5));
	float3 sum = 0;
	float weights = 0;
	[loop] for (int y = y0; y <= y1; ++y) {
		float w = LanczosWeight((y + 0.5 - p.y) / k);
		sum += w * src.Load(int3(x, clamp(y, int(readable.y), int(readable.w) - 1), 0)).rgb;
		weights += w;
	}
	return float4(sum / weights, 1);
}
```

  The first pass writes a 16-bit float texture (`FormatOf(PassKind::LanczosH)`), so its negative lobes and values above 1 are kept for the second pass; the render target of the last pass clamps to 0..1.

  Replace `buildLanczos` with:

```cpp
bool ScalingChain::buildLanczos(std::string *error)
{
	return buildOwn(&lanczos_h_ps_, "ps_lanczos_h", "Could not compile the horizontal Lanczos shader", error) &&
	       buildOwn(&lanczos_v_ps_, "ps_lanczos_v", "Could not compile the vertical Lanczos shader", error);
}
```

- [ ] **Step 3: Build and run everything.** `.\build.bat`. Expected as in the Commands section; the self-test report has `bench Lanczos ...` lines with differences of at most 2, `bench Integer shrunk to ...: in use Lanczos (fallback yes), 0 bytes differ ...`, and the output lines for Lanczos and for Integer at 320x180 with `in use Lanczos (planned Lanczos)`. Paste those lines into the report.

  If a Lanczos case differs by more than 2: first compare the shader's tap range and weight with `LanczosReference` (they must be the same formula); do not raise the tolerance.

- [ ] **Step 4: Commit.**

```powershell
git add -A
git commit -m @'
Scaling: Lanczos with a widened kernel when shrinking, and the fallback for filters that only enlarge

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---
### Task 4: Menu, dialogs, notices, the Filter figure

**Files:**
- Create: `src/ui/sharpness_dialog.h`, `src/ui/sharpness_dialog.cpp`, `src/ui/scale_factor_dialog.h`, `src/ui/scale_factor_dialog.cpp`, `src/app/ui_check_scaling.cpp`
- Modify: `src/core/status_text.h`, `src/core/status_text.cpp`, `tests/test_status_text.cpp`, `src/ui/main_window.h`, `src/ui/main_window.cpp`, `src/app/ui_check_sections.h`, `src/app/ui_check.cpp`, `src/app/ui_check_video.cpp`, `src/app/ui_check_status.cpp`, `src/CMakeLists.txt`

**Interfaces:**
- Consumes: `Settings` scaling members, `SharpnessOf`, `SetSharpness`, `ScalingChoiceOf` (Task 1); `FilterInfo`, `FilterAt`, `ScalingBit`, `kScalingFilterCount`, `ScaleMode`, `kScalePercent*`, `PlanScaling` (Task 1); `OutputStage::setScaling`, `OutputStage::failScalingFilterForCheck`, `StatsSnapshot::scaling_filter/scaling_fell_back/scaling_ms/scaling_timed/scaling_failed` (Task 2).
- Produces:
  - `src/core/status_text.h`: `std::string FilterText(ScalingFilter used, double gpu_ms, uint64_t timed);`, `std::string ScalingMessage(ScalingFilter chosen);`, `std::string SharpnessMessage(int sharpness, ScalingFilter filter);`, `std::string ScaleFactorMessage(ScaleMode mode, int percent);`
  - `class SharpnessDialog : public QDialog` with `SharpnessDialog(int current, const QString &filter_name, QWidget *parent)` and `int sharpness() const`; object names `sharpnessValue` (spin box).
  - `class ScaleFactorDialog : public QDialog` with `ScaleFactorDialog(yavcu::ScaleMode mode, int percent, QWidget *parent)`, `yavcu::ScaleMode mode() const`, `int percent() const`; object names `scaleFit`, `scaleCustom` (radio buttons), `scalePercent` (spin box).
  - Menu object names: submenu `scaling`, entries `scaling0` to `scaling10` (in `FilterAt` order), `sharpness`, `scaleFactor`.
  - `MainWindow`: `void applySharpnessForCheck(int sharpness)`, `void applyScaleFactorForCheck(yavcu::ScaleMode mode, int percent)`, `void failScalingFilterForCheck(int filter)`; `advancedStatusTexts()` returns twelve texts, the twelfth `FilterText(...)`.
  - UI check: `void uicheck::CheckScaling(MainWindow &window);`, `void uicheck::CheckScalingRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);` and, moved out of `ui_check_video.cpp`'s anonymous namespace into `namespace uicheck` (declared in `ui_check_sections.h`): `QString AccessKey(const QString &text)`, `bool UniqueKeys(const QStringList &texts, QStringList *keys)`, `QStringList EntryTexts(const QMenu &menu)`, `QStringList WithoutAmpersand(QStringList texts)`.

All eleven filters are in the menu from this task on. Filters whose task has not come yet (Bilinear + CAS, FSR 1, NIS, SGSR, Anime4K, xBR) report "not part of this build yet" through the normal failure path: choosing one draws Bilinear and records the once-per-run message box. The UI check below does not depend on which filters are built: it reads only the notices it causes itself and uses the check hook `failScalingFilterForCheck` for the failure path.

- [ ] **Step 1: Failing status text tests.** Append to `tests/test_status_text.cpp` (it includes `core/status_text.h`; write full names as below):

```cpp
TEST(status_text_filter_figure)
{
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Fsr1, 0.4, 3) == "Filter FSR 1 0.4 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Bilinear, 0.04, 10) == "Filter Bilinear 0.0 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Anime4K, 1.26, 1) == "Filter Anime4K 1.3 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::SharpBilinear, 0.25, 1) == "Filter Sharp 0.3 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Nis, 0.5, 0) == "Filter NIS --");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Xbr, -1.0, 5) == "Filter xBR --");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::Lanczos, 12345.0, 1) == "Filter Lanczos 9999.0 ms");
	CHECK(yavcu::FilterText(yavcu::ScalingFilter::BilinearCas, 2.0, 4) == "Filter CAS 2.0 ms");
}

TEST(status_text_scaling_messages)
{
	CHECK(yavcu::ScalingMessage(yavcu::ScalingFilter::Fsr1) == "Scaling: AMD FSR 1");
	CHECK(yavcu::ScalingMessage(yavcu::ScalingFilter::BilinearCas) == "Scaling: Bilinear + CAS");
	CHECK(yavcu::ScalingMessage(yavcu::ScalingFilter::Bilinear) == "Scaling: Bilinear");
	CHECK(yavcu::SharpnessMessage(90, yavcu::ScalingFilter::Fsr1) == "Sharpness 90 for AMD FSR 1");
	CHECK(yavcu::SharpnessMessage(0, yavcu::ScalingFilter::Nis) == "Sharpness 0 for NVIDIA Image Scaling");
	CHECK(yavcu::ScaleFactorMessage(yavcu::ScaleMode::Fit, 300) == "Scale factor: fit the window");
	CHECK(yavcu::ScaleFactorMessage(yavcu::ScaleMode::Custom, 150) == "Scale factor 150 %");
}
```

  Fast unit loop with the filter `status_text`. Expected: build error (`'FilterText': is not a member of 'yavcu'`).

- [ ] **Step 2: Implement the texts.** `src/core/status_text.h`: add `#include "core/scaling.h"`; change the first comment line to "The texts of the advanced status bar's twelve fields ..." and add at the end of the namespace:

```cpp
// "Filter FSR 1 0.4 ms": the short name of the scaling filter in use and its graphics-card time per present (one
// decimal); "Filter FSR 1 --" before the first measurement of that filter.
std::string FilterText(ScalingFilter used, double gpu_ms, uint64_t timed);

// Status bar messages of Video > Scaling.
std::string ScalingMessage(ScalingFilter chosen);                 // "Scaling: AMD FSR 1"
std::string SharpnessMessage(int sharpness, ScalingFilter filter); // "Sharpness 90 for AMD FSR 1"
std::string ScaleFactorMessage(ScaleMode mode, int percent);      // "Scale factor: fit the window", "Scale factor 150 %"
```

  `src/core/status_text.cpp`, at the end of the namespace:

```cpp
std::string FilterText(ScalingFilter used, double gpu_ms, uint64_t timed)
{
	const std::string name = std::string("Filter ") + FilterInfo(used).short_name;
	if (timed == 0 || !Measurable(gpu_ms))
		return name + " --";
	return name + " " + Tenths(gpu_ms) + " ms";
}

std::string ScalingMessage(ScalingFilter chosen)
{
	return std::string("Scaling: ") + FilterInfo(chosen).name;
}

std::string SharpnessMessage(int sharpness, ScalingFilter filter)
{
	return Format("Sharpness %d for ", sharpness) + FilterInfo(filter).name;
}

std::string ScaleFactorMessage(ScaleMode mode, int percent)
{
	if (mode == ScaleMode::Fit)
		return "Scale factor: fit the window";
	return Format("Scale factor %d %%", percent);
}
```

  Fast unit loop, filter `status_text`: all `[PASS]`.

- [ ] **Step 3: The Sharpness dialog.** `src/ui/sharpness_dialog.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QString>

class QSpinBox;

// Video > Scaling > Sharpness: the sharpness of the chosen filter, 0 to 100 (higher is sharper). One number field,
// OK and Cancel.
class SharpnessDialog : public QDialog {
	Q_OBJECT
public:
	SharpnessDialog(int current, const QString &filter_name, QWidget *parent);
	int sharpness() const;

private:
	QSpinBox *spin_;
};
```

  `src/ui/sharpness_dialog.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/sharpness_dialog.h"
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

SharpnessDialog::SharpnessDialog(int current, const QString &filter_name, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Sharpness"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QLabel *label = new QLabel(tr("&Sharpness for %1 (0 to 100, higher is sharper):").arg(filter_name), this);
	label->setWordWrap(true);
	spin_ = new QSpinBox(this);
	spin_->setObjectName(QStringLiteral("sharpnessValue"));
	spin_->setRange(0, 100);
	spin_->setSingleStep(5);
	spin_->setValue(current);
	spin_->setAccessibleName(tr("Sharpness for %1, 0 to 100").arg(filter_name));
	label->setBuddy(spin_);
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(label);
	layout->addWidget(spin_);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(spin_, ok);
	setTabOrder(ok, cancel);
	spin_->setFocus();
}

int SharpnessDialog::sharpness() const
{
	return spin_->value();
}
```

- [ ] **Step 4: The Scale Factor dialog.** `src/ui/scale_factor_dialog.h`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include "core/scaling.h"

class QRadioButton;
class QSpinBox;

// Video > Scaling > Scale Factor: "Fit the window" (the default) or "Custom" with a percentage of the captured size,
// 25 to 800 in steps of 5, enabled only with Custom. OK and Cancel.
class ScaleFactorDialog : public QDialog {
	Q_OBJECT
public:
	ScaleFactorDialog(yavcu::ScaleMode mode, int percent, QWidget *parent);
	yavcu::ScaleMode mode() const;
	int percent() const;

private:
	QRadioButton *fit_;
	QRadioButton *custom_;
	QSpinBox *percent_;
};
```

  `src/ui/scale_factor_dialog.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/scale_factor_dialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

ScaleFactorDialog::ScaleFactorDialog(yavcu::ScaleMode mode, int percent, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Scale Factor"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	// The two choices are auto-exclusive radio buttons (same parent); their texts are their accessible names.
	fit_ = new QRadioButton(tr("&Fit the window"), this);
	fit_->setObjectName(QStringLiteral("scaleFit"));
	custom_ = new QRadioButton(tr("&Custom"), this);
	custom_->setObjectName(QStringLiteral("scaleCustom"));
	layout->addWidget(fit_);
	layout->addWidget(custom_);
	QFormLayout *form = new QFormLayout();
	percent_ = new QSpinBox(this);
	percent_->setObjectName(QStringLiteral("scalePercent"));
	percent_->setRange(yavcu::kScalePercentMin, yavcu::kScalePercentMax);
	percent_->setSingleStep(yavcu::kScalePercentStep);
	percent_->setSuffix(tr(" %"));
	percent_->setValue(percent);
	percent_->setAccessibleName(tr("Custom scale factor in percent of the captured size"));
	QLabel *label = new QLabel(tr("&Percentage:"), this);
	label->setBuddy(percent_);
	form->addRow(label, percent_);
	layout->addLayout(form);
	const bool custom = mode == yavcu::ScaleMode::Custom;
	fit_->setChecked(!custom);
	custom_->setChecked(custom);
	percent_->setEnabled(custom);
	connect(custom_, &QRadioButton::toggled, percent_, &QSpinBox::setEnabled);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(fit_, custom_);
	setTabOrder(custom_, percent_);
	setTabOrder(percent_, ok);
	setTabOrder(ok, cancel);
	// The first field is the choice in effect.
	(custom ? custom_ : fit_)->setFocus();
}

yavcu::ScaleMode ScaleFactorDialog::mode() const
{
	return custom_->isChecked() ? yavcu::ScaleMode::Custom : yavcu::ScaleMode::Fit;
}

int ScaleFactorDialog::percent() const
{
	return percent_->value();
}
```

  Add both dialogs to the `yavcu` executable in `src/CMakeLists.txt` after `ui/crop_dialog.h ui/crop_dialog.cpp`: `ui/sharpness_dialog.h ui/sharpness_dialog.cpp ui/scale_factor_dialog.h ui/scale_factor_dialog.cpp`.

- [ ] **Step 5: The window — declarations.** In `src/ui/main_window.h` add `#include "core/scaling.h"`; in the public part after `applyCropForCheck`:

```cpp
	// Video > Scaling: what Sharpness... and Scale Factor... do on OK (settings, output stage, status bar message,
	// save), for the checks.
	void applySharpnessForCheck(int sharpness) { applySharpness(sharpness); }
	void applyScaleFactorForCheck(yavcu::ScaleMode mode, int percent) { applyScaleFactor(mode, percent); }
	// Checks: the scaling filter (an int value of yavcu::ScalingFilter; -1 none) fails the next time the output builds
	// it, through the normal failure path (OutputStage::failScalingFilterForCheck).
	void failScalingFilterForCheck(int filter);
```

  Change the comments of `advancedStatusTexts()` and `statusBarReadout()` from "eleven" to "twelve". In the private part after `void applyCrop(const yavcu::Crop &crop);`:

```cpp
	void applyScalingFilter(yavcu::ScalingFilter filter);
	void applySharpness(int sharpness);
	void applyScaleFactor(yavcu::ScaleMode mode, int percent);
	// Sharpness... is enabled only for a filter with sharpness; its status tip says why when it is not.
	void updateSharpnessAction();
	// The first time a filter that only enlarges is replaced by Lanczos: a message box once ever
	// (Settings::scaling_fallback_notice_shown). In a check's window the text is recorded instead.
	void showScalingFallbackNoticeOnce();
	// A filter that could not be built: a message box once per run and filter, naming it and saying that Bilinear
	// is used. In a check's window the text is recorded instead.
	void showScalingFailureNotice(yavcu::ScalingFilter filter);
```

  and members after `QAction *dark_action_ = nullptr;`:

```cpp
	QAction *sharpness_action_ = nullptr;
	uint32_t scaling_failures_shown_ = 0; // ScalingBit of each filter whose failure box was shown (or recorded)
```

  and after `QLabel *adv_unseen_ = nullptr;`: `QLabel *adv_filter_ = nullptr;`

- [ ] **Step 6: The window — the menu.** In `src/ui/main_window.cpp` add `#include "ui/scale_factor_dialog.h"` and `#include "ui/sharpness_dialog.h"`. In `buildMenus()`, directly after the `crop_action` block (before `QMenu *audio = ...`):

```cpp
	QMenu *scaling_menu = video->addMenu(tr("&Scaling"));
	scaling_menu->setObjectName(QStringLiteral("scaling"));
	QActionGroup *scaling_group = new QActionGroup(scaling_menu);
	scaling_group->setExclusive(true);
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const ScalingFilter filter = FilterAt(i);
		QAction *choice = scaling_menu->addAction(QString::fromLatin1(FilterInfo(filter).menu_text));
		choice->setObjectName(QStringLiteral("scaling%1").arg(i));
		choice->setCheckable(true);
		scaling_group->addAction(choice);
		choice->setChecked(settings_.scaling == filter);
		connect(choice, &QAction::triggered, this, [this, filter] { applyScalingFilter(filter); });
	}
	scaling_menu->addSeparator();
	sharpness_action_ = scaling_menu->addAction(tr("S&harpness..."));
	sharpness_action_->setObjectName(QStringLiteral("sharpness"));
	connect(sharpness_action_, &QAction::triggered, this, [this] {
		const int current = SharpnessOf(settings_, settings_.scaling);
		if (current < 0)
			return;
		SharpnessDialog dialog(current, QString::fromLatin1(FilterInfo(settings_.scaling).name), this);
		if (dialog.exec() != QDialog::Accepted || dialog.sharpness() == current)
			return;
		applySharpness(dialog.sharpness());
	});
	QAction *scale_factor = scaling_menu->addAction(tr("Scale Fac&tor..."));
	scale_factor->setObjectName(QStringLiteral("scaleFactor"));
	connect(scale_factor, &QAction::triggered, this, [this] {
		ScaleFactorDialog dialog(settings_.scale_mode, settings_.scale_percent, this);
		if (dialog.exec() != QDialog::Accepted)
			return;
		const bool same = dialog.mode() == settings_.scale_mode &&
				  (dialog.mode() == ScaleMode::Fit || dialog.percent() == settings_.scale_percent);
		if (!same)
			applyScaleFactor(dialog.mode(), dialog.percent());
	});
	updateSharpnessAction();
```

  In the constructor, after `stage_->setCrop(crop());`: `stage_->setScaling(ScalingChoiceOf(settings_));`.

- [ ] **Step 7: The window — what the entries do, and the notices.** After `MainWindow::applyCrop`:

```cpp
void MainWindow::applyScalingFilter(ScalingFilter filter)
{
	settings_.scaling = filter;
	stage_->setScaling(ScalingChoiceOf(settings_));
	updateSharpnessAction();
	feedback(QString::fromStdString(ScalingMessage(filter)));
	scheduleSave();
}

void MainWindow::applySharpness(int sharpness)
{
	if (!FilterInfo(settings_.scaling).has_sharpness)
		return;
	SetSharpness(&settings_, settings_.scaling, sharpness);
	stage_->setScaling(ScalingChoiceOf(settings_));
	feedback(QString::fromStdString(SharpnessMessage(SharpnessOf(settings_, settings_.scaling), settings_.scaling)));
	scheduleSave();
}

void MainWindow::applyScaleFactor(ScaleMode mode, int percent)
{
	settings_.scale_mode = mode;
	if (mode == ScaleMode::Custom) // the percentage is kept while the mode is fit
		settings_.scale_percent = std::clamp(percent, kScalePercentMin, kScalePercentMax);
	stage_->setScaling(ScalingChoiceOf(settings_));
	feedback(QString::fromStdString(ScaleFactorMessage(mode, settings_.scale_percent)));
	scheduleSave();
}

void MainWindow::updateSharpnessAction()
{
	const bool has = FilterInfo(settings_.scaling).has_sharpness;
	sharpness_action_->setEnabled(has);
	sharpness_action_->setStatusTip(has ? tr("Set the sharpness of the chosen filter.")
					    : tr("The chosen filter has no sharpness setting."));
}

void MainWindow::failScalingFilterForCheck(int filter)
{
	if (stage_)
		stage_->failScalingFilterForCheck(filter);
}

void MainWindow::showScalingFallbackNoticeOnce()
{
	if (settings_.scaling_fallback_notice_shown)
		return;
	// A box or dialog of the program is open: this one waits for it, so that boxes never stack (the next poll
	// comes here again).
	if (!checks_only_ && QApplication::activeModalWidget())
		return;
	settings_.scaling_fallback_notice_shown = true;
	scheduleSave();
	const QString title = tr("Scaling filter");
	const QString text = tr("This filter only enlarges the picture. While the picture is drawn smaller than the capture, "
				"Lanczos is used instead.\n\nThis message is shown once.");
	if (checks_only_)
		notices_for_check_ << text;
	else
		QMessageBox::information(this, title, text);
}

void MainWindow::showScalingFailureNotice(ScalingFilter filter)
{
	if (!checks_only_ && QApplication::activeModalWidget())
		return; // as above: the next poll tries again
	scaling_failures_shown_ |= ScalingBit(filter);
	const QString title = tr("Scaling filter not available");
	const QString text = tr("The scaling filter %1 could not be started, so the picture is drawn with Bilinear instead. "
				"The log has the details. The setting is kept.\n\nThis message is shown once while the program runs.")
				     .arg(QString::fromLatin1(FilterInfo(filter).name));
	if (checks_only_)
		notices_for_check_ << text;
	else
		QMessageBox::warning(this, title, text);
}
```

  In `poll()`, directly after `const StatsSnapshot s = stage_->stats();`:

```cpp
	// Scaling: a filter that could not be built, and the first fallback to Lanczos (both from the output's last presents).
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const uint32_t bit = ScalingBit(FilterAt(i));
		if ((s.scaling_failed & bit) && !(scaling_failures_shown_ & bit))
			showScalingFailureNotice(FilterAt(i));
	}
	if (s.scaling_fell_back)
		showScalingFallbackNoticeOnce();
```

- [ ] **Step 8: The window — the twelfth figure.** In `buildAdvancedStatusBar()`, after the `adv_unseen_ = make(...)` statement:

```cpp
	// The widest Filter text: every short name with the widest time.
	QString widest_filter;
	int widest_advance = -1;
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const QString text = QString::fromStdString(FilterText(FilterAt(i), 9999.9, 1));
		const int advance = fontMetrics().horizontalAdvance(text);
		if (advance > widest_advance) {
			widest_advance = advance;
			widest_filter = text;
		}
	}
	adv_filter_ = make(QString::fromStdString(FilterText(ScalingFilter::Bilinear, 0.0, 0)), widest_filter,
			   tr("Scaling filter in use and its graphics-card time per present"));
```

  In `updateAdvancedStatus()`: replace the computation of `drawn` and the `adv_scale_` line with the plan's target (the Custom scale factor and Integer draw at another size than the window's fit):

```cpp
	// The drawn picture's width, not the widget's: with Keep Aspect Ratio, a custom scale factor or Integer it differs.
	const Size cropped = CroppedSize(crop(), (int)source_w_, (int)source_h_);
	const qreal ratio = video_->devicePixelRatioF();
	const ScalingPlan plan = PlanScaling(Size{(int)source_w_, (int)source_h_}, crop(),
					     Size{qRound(video_->width() * ratio), qRound(video_->height() * ratio)},
					     settings_.keep_aspect, ScalingChoiceOf(settings_));
	adv_scale_->setText(QString::fromStdString(ScaleText(plan.target.w, cropped.w)));
```

  and at the end of `updateAdvancedStatus()`:

```cpp
	adv_filter_->setText(QString::fromStdString(FilterText(s.scaling_filter, s.scaling_ms, s.scaling_timed)));
```

  In `advancedStatusTexts()` append `adv_filter_->text()` after `adv_unseen_->text()`. Update the comment above `StatusBarAccessible` ("its eleven figures" becomes "its twelve figures"). `#include "core/scaling.h"` is already pulled in through `main_window.h`.

- [ ] **Step 9: Build.** `.\build.bat`. Expected: it builds without warnings; `ui` FAILS on the existing checks that count eleven figures and on "Video holds Frame Generation, Keep Aspect Ratio, VSync and Crop..., in this order" (Video now ends with Scaling). Steps 10 and 11 update those checks. Report the FAIL lines.

- [ ] **Step 10: Update the existing UI checks.**
  - `src/app/ui_check_video.cpp`: move `AccessKey`, `UniqueKeys`, `EntryTexts` and `WithoutAmpersand` out of the anonymous namespace into `namespace uicheck` (unchanged bodies) and declare them in `src/app/ui_check_sections.h` inside `namespace uicheck` (add `class QMenu;` and `#include <QStringList>` there):
    ```cpp
    // Menu helpers shared by the sections (ui_check_video.cpp): the access key of a text (the letter after the first
    // single '&', lower case; empty without one); whether every text has one and no two share one (*keys gets
    // "text: KEY" for each); a menu's entry texts without separators; texts without their '&'.
    QString AccessKey(const QString &text);
    bool UniqueKeys(const QStringList &texts, QStringList *keys);
    QStringList EntryTexts(const QMenu &menu);
    QStringList WithoutAmpersand(QStringList texts);
    ```
    In `CheckVideoMenu`, the expected entries become `Frame Generation, Keep Aspect Ratio, VSync, Crop..., Scaling` and the check text "Video holds Frame Generation, Keep Aspect Ratio, VSync, Crop... and Scaling, in this order". Update the section's comment in `ui_check_sections.h` the same way.
  - `src/app/ui_check_status.cpp`: every count of the bar's labels or texts (`11`) becomes `12` and every "eleven" in the file becomes "twelve" (lines 53, 169-170, 227, 242-243, 284, 291, 294, 313, 317, 321, 325, 332, 337-338 at commit 587cd62). In the "at once" check add `&& at_once[11].startsWith(QStringLiteral("Filter "))` and in its text ", the twelfth (Filter) is filled". After the `t[10]` ("Unseen") check add:
    ```cpp
    		Check(Matches(t[11], QStringLiteral("Filter Bilinear \\d+\\.\\d ms")),
    		      "the twelfth text is \"Filter Bilinear <time> ms\" (the filter in use, measured, after 3 seconds)");
    ```
    The comment of `CheckAdvancedStatusBar` in `ui_check_sections.h` says "the twelve texts".

- [ ] **Step 11: The UI check section** `src/app/ui_check_scaling.cpp` (complete):

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QActionGroup>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QWidget>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/scaling.h"
#include "core/settings.h"
#include "core/status_text.h"
#include "ui/main_window.h"
#include "ui/scale_factor_dialog.h"
#include "ui/sharpness_dialog.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {

const QString kFallbackText = QStringLiteral(
	"This filter only enlarges the picture. While the picture is drawn smaller than the capture, Lanczos is used instead.");

QAction *Entry(MainWindow &window, ScalingFilter filter)
{
	return window.findChild<QAction *>(QStringLiteral("scaling%1").arg((int)filter));
}

bool Matches(const QString &text, const QString &pattern)
{
	return QRegularExpression(QStringLiteral("^(?:%1)$").arg(pattern)).match(text).hasMatch();
}

// The notices recorded from position `from` on that contain `text`.
int NoticesWith(const MainWindow &window, int from, const QString &text)
{
	const QStringList notices = window.noticesForCheck();
	int n = 0;
	for (int i = from; i < notices.size(); ++i)
		n += notices[i].contains(text) ? 1 : 0;
	return n;
}

// The advanced status bar's twelfth text; empty while the bar is off.
QString FilterFigure(const MainWindow &window)
{
	const QStringList t = window.advancedStatusTexts();
	return t.size() == 12 ? t[11] : QString();
}

// Chooses a filter as its menu entry does and waits for the output's next presents.
void Choose(MainWindow &window, ScalingFilter filter, int wait_ms)
{
	if (QAction *entry = Entry(window, filter))
		entry->trigger();
	RunFor(wait_ms);
}

// The next presented picture: whether its four corners are black and whether its centre is.
bool CornersAndCentre(MainWindow &window, bool *corners_black, bool *centre_black, QString *described)
{
	std::vector<uint8_t> bgra;
	uint32_t w = 0, h = 0;
	if (!window.captureFrameForCheck(&bgra, &w, &h, 3000) || !w || !h)
		return false;
	auto black = [&](uint32_t x, uint32_t y) {
		const uint8_t *p = bgra.data() + ((size_t)y * w + x) * 4;
		return p[0] <= 3 && p[1] <= 3 && p[2] <= 3;
	};
	*corners_black = black(0, 0) && black(w - 1, 0) && black(0, h - 1) && black(w - 1, h - 1);
	*centre_black = black(w / 2, h / 4);
	*described = QStringLiteral("%1x%2, corners black %3, centre black %4")
			     .arg(w)
			     .arg(h)
			     .arg(check::YesNo(*corners_black), check::YesNo(*centre_black));
	return true;
}

} // namespace

void CheckScaling(MainWindow &window)
{
	// The submenu: its place, its entries, their access keys and ticks.
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *scaling = window.findChild<QMenu *>(QStringLiteral("scaling"));
	Check(video && scaling && video->actions().contains(scaling->menuAction()) &&
		      video->actions().indexOf(scaling->menuAction()) == video->actions().size() - 1,
	      "Video > Scaling is the last entry of Video, after Crop...");
	if (!scaling)
		return;
	Check(scaling->menuAction()->text() == QStringLiteral("&Scaling"), "the submenu's title is \"&Scaling\" (access key S)");
	QStringList expected;
	for (int i = 0; i < kScalingFilterCount; ++i)
		expected << QString::fromLatin1(FilterInfo(FilterAt(i)).menu_text);
	expected << QStringLiteral("S&harpness...") << QStringLiteral("Scale Fac&tor...");
	const QStringList entries = EntryTexts(*scaling);
	Line(QStringLiteral("Scaling entries: %1").arg(WithoutAmpersand(entries).join(QStringLiteral(" | "))));
	Check(entries == expected, "Scaling holds the eleven filters in the design's order, then Sharpness... and Scale Factor..., "
				   "with the design's access keys");
	const QList<QAction *> actions = scaling->actions();
	Check(actions.size() == kScalingFilterCount + 3 && actions[kScalingFilterCount]->isSeparator(),
	      "a separator stands between the filters and Sharpness...");
	QStringList keys;
	Check(UniqueKeys(entries, &keys), "every Scaling entry has an access key and no two share one");
	Line(QStringLiteral("Scaling access keys: %1").arg(keys.join(QStringLiteral(", "))));
	bool checkable = true;
	int ticked = 0;
	QActionGroup *group = nullptr;
	for (int i = 0; i < kScalingFilterCount; ++i) {
		QAction *a = Entry(window, FilterAt(i));
		checkable = checkable && a && a->isCheckable() && a->actionGroup() && (!group || a->actionGroup() == group);
		if (a && !group)
			group = a->actionGroup();
		ticked += a && a->isChecked() ? 1 : 0;
	}
	Check(checkable && group && group->isExclusive(), "the eleven filters are tick entries of one exclusive group");
	Check(ticked == 1 && Entry(window, ScalingFilter::Bilinear)->isChecked() && window.settings().scaling == ScalingFilter::Bilinear,
	      "exactly one filter is ticked at the start: Bilinear, the default");
	QAction *sharpness = window.findChild<QAction *>(QStringLiteral("sharpness"));
	QAction *scale_factor = window.findChild<QAction *>(QStringLiteral("scaleFactor"));
	Check(sharpness && scale_factor, "Sharpness... (sharpness) and Scale Factor... (scaleFactor) exist");
	if (!sharpness || !scale_factor)
		return;

	// Each filter in turn at 100 % (never shrunk, whatever the window's size): its message, the setting, the tick,
	// and Sharpness... enabled only for the four filters with sharpness.
	window.clearMessagesForCheck();
	window.applyScaleFactorForCheck(ScaleMode::Custom, 100);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Scale factor 100 %")}), "Custom 100 % shows the message \"Scale factor 100 %\"");
	bool messages_ok = true, settings_ok = true, ticks_ok = true, sharpness_ok = true;
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const ScalingFilter f = FilterAt(i);
		window.clearMessagesForCheck();
		Choose(window, f, 150);
		const QString message = QString::fromStdString(ScalingMessage(f));
		messages_ok = messages_ok && window.messagesForCheck() == QStringList({message});
		settings_ok = settings_ok && window.settings().scaling == f;
		ticks_ok = ticks_ok && Entry(window, f)->isChecked();
		const bool has = FilterInfo(f).has_sharpness;
		const QString tip = has ? QStringLiteral("Set the sharpness of the chosen filter.")
					: QStringLiteral("The chosen filter has no sharpness setting.");
		sharpness_ok = sharpness_ok && sharpness->isEnabled() == has && sharpness->statusTip() == tip;
		Line(QStringLiteral("chose %1: message \"%2\", Sharpness... %3, status tip \"%4\"")
			     .arg(QString::fromLatin1(FilterInfo(f).name), window.messagesForCheck().join(QStringLiteral(" | ")),
				  sharpness->isEnabled() ? QStringLiteral("enabled") : QStringLiteral("disabled"), sharpness->statusTip()));
	}
	Check(messages_ok, "choosing each filter shows the message \"Scaling: <name>\"");
	Check(settings_ok && ticks_ok, "choosing each filter sets the setting and ticks its entry");
	Check(sharpness_ok, "Sharpness... is enabled only for Bilinear + CAS, AMD FSR 1, NVIDIA Image Scaling and SGSR; otherwise "
			    "its status tip says the chosen filter has no sharpness");

	// The Filter figure: the twelfth text of the advanced status bar, the filter in use and its time.
	QAction *advanced = window.findChild<QAction *>(QStringLiteral("advancedStatus"));
	Check(advanced != nullptr, "View > Advanced Status Bar exists");
	if (!advanced)
		return;
	Choose(window, ScalingFilter::Bilinear, 100);
	advanced->trigger();
	RunFor(2500);
	Line(QStringLiteral("Filter figure with Bilinear: \"%1\"").arg(FilterFigure(window)));
	Check(Matches(FilterFigure(window), QStringLiteral("Filter Bilinear \\d+\\.\\d ms")),
	      "with Bilinear the Filter figure reads \"Filter Bilinear <time> ms\"");
	Choose(window, ScalingFilter::Nearest, 1500);
	Line(QStringLiteral("Filter figure with Nearest: \"%1\"").arg(FilterFigure(window)));
	Check(Matches(FilterFigure(window), QStringLiteral("Filter Nearest \\d+\\.\\d ms")),
	      "with Nearest the Filter figure reads \"Filter Nearest <time> ms\"");
	const QString readout = window.statusBarReadout();
	Check(readout.endsWith(FilterFigure(window)), "the Filter figure is the last part of the status bar's accessible name");

	// A filter that cannot be built (made to fail by the check, through the normal path): Bilinear is drawn, a
	// message box names the filter once per run, the setting is kept.
	const int before_failure = (int)window.noticesForCheck().size();
	window.failScalingFilterForCheck((int)ScalingFilter::SharpBilinear);
	Choose(window, ScalingFilter::SharpBilinear, 800);
	const int failure_notices = NoticesWith(window, before_failure, QStringLiteral("Sharp Bilinear could not be started"));
	Line(QStringLiteral("Sharp Bilinear made to fail: %1 notice(s), Filter figure \"%2\", setting %3")
		     .arg(failure_notices)
		     .arg(FilterFigure(window), QString::fromLatin1(FilterInfo(window.settings().scaling).name)));
	Check(failure_notices == 1 && NoticesWith(window, before_failure, QStringLiteral("Bilinear instead")) == 1,
	      "a filter that cannot be built records one message box that names it and says Bilinear is used");
	Check(FilterFigure(window).startsWith(QStringLiteral("Filter Bilinear")) && window.settings().scaling == ScalingFilter::SharpBilinear,
	      "while the filter cannot be built Bilinear is in use and the setting is kept");
	Choose(window, ScalingFilter::Bilinear, 300);
	Choose(window, ScalingFilter::SharpBilinear, 600);
	Check(NoticesWith(window, before_failure, QStringLiteral("Sharp Bilinear could not be started")) == 1,
	      "the message box of a filter that cannot be built comes once per run");
	window.failScalingFilterForCheck(-1);

	// The fallback: Integer at 50 % is shrunk, so Lanczos is used; the notice is recorded once, also for another
	// filter that falls back later.
	const int before_fallback = (int)window.noticesForCheck().size();
	Check(!window.settings().scaling_fallback_notice_shown, "the fallback notice has not been shown at the start");
	window.applyScaleFactorForCheck(ScaleMode::Custom, 50);
	Choose(window, ScalingFilter::Integer, 800);
	Line(QStringLiteral("Integer at 50 %: Filter figure \"%1\", fallback notices %2")
		     .arg(FilterFigure(window))
		     .arg(NoticesWith(window, before_fallback, kFallbackText)));
	Check(FilterFigure(window).startsWith(QStringLiteral("Filter Lanczos")) && Entry(window, ScalingFilter::Integer)->isChecked(),
	      "Integer shrunk uses Lanczos: the Filter figure shows Lanczos, the menu keeps Integer ticked");
	Check(NoticesWith(window, before_fallback, kFallbackText) == 1 && window.settings().scaling_fallback_notice_shown,
	      "the first fallback records the notice \"This filter only enlarges the picture. ...\" and sets its flag");
	Choose(window, ScalingFilter::Fsr1, 800);
	Check(FilterFigure(window).startsWith(QStringLiteral("Filter Lanczos")) && NoticesWith(window, before_fallback, kFallbackText) == 1,
	      "AMD FSR 1 shrunk falls back too, and the notice is not recorded again");
	advanced->trigger(); // the bar off again, as the next section expects
	RunFor(200);

	// Sharpness, remembered per filter.
	window.applyScaleFactorForCheck(ScaleMode::Custom, 100);
	Choose(window, ScalingFilter::BilinearCas, 200);
	window.clearMessagesForCheck();
	window.applySharpnessForCheck(70);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Sharpness 70 for Bilinear + CAS")}) &&
		      window.settings().sharpness_bilinear_cas == 70,
	      "Sharpness 70 for Bilinear + CAS shows its message and is saved in the settings");
	Choose(window, ScalingFilter::Fsr1, 200);
	window.clearMessagesForCheck();
	window.applySharpnessForCheck(100);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Sharpness 100 for AMD FSR 1")}) &&
		      window.settings().sharpness_fsr1 == 100 && window.settings().sharpness_bilinear_cas == 70,
	      "Sharpness 100 for AMD FSR 1 is kept apart from Bilinear + CAS's value");
	Check(SharpnessOf(window.settings(), ScalingFilter::BilinearCas) == 70, "each filter remembers its own sharpness");

	// The Sharpness dialog, built as the window builds it and inspected without exec() or activation.
	{
		SharpnessDialog dialog(70, QStringLiteral("Bilinear + CAS"), &window);
		QSpinBox *spin = dialog.findChild<QSpinBox *>(QStringLiteral("sharpnessValue"));
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		Check(spin && ok && cancel && dialog.windowTitle() == QStringLiteral("Sharpness"),
		      "the Sharpness dialog has its title, the number field, OK and Cancel");
		if (spin && ok && cancel) {
			QLabel *label = nullptr;
			for (QLabel *l : dialog.findChildren<QLabel *>())
				if (l->buddy() == spin)
					label = l;
			Check(label && !AccessKey(label->text()).isEmpty() && label->text().contains(QStringLiteral("Bilinear + CAS")),
			      "the Sharpness field has a label with an access key that names the filter, as its buddy");
			Check(!spin->accessibleName().isEmpty(), "the Sharpness field has an accessible name");
			Check(spin->minimum() == 0 && spin->maximum() == 100 && spin->value() == 70 && dialog.sharpness() == 70,
			      "the Sharpness field ranges from 0 to 100 and starts with the filter's value");
			QList<QWidget *> chain;
			const QList<QWidget *> visual = {spin, ok, cancel};
			QWidget *w = spin;
			for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
				if (visual.contains(w) && !chain.contains(w))
					chain << w;
			Check(chain == visual, "the Sharpness dialog's tab order is the field, OK, Cancel");
			Check(ok->isDefault() && dialog.focusWidget() == spin, "OK is the default button and the field has the focus");
		}
	}

	// The Scale Factor dialog.
	{
		ScaleFactorDialog dialog(ScaleMode::Fit, 150, &window);
		QRadioButton *fit = dialog.findChild<QRadioButton *>(QStringLiteral("scaleFit"));
		QRadioButton *custom = dialog.findChild<QRadioButton *>(QStringLiteral("scaleCustom"));
		QSpinBox *percent = dialog.findChild<QSpinBox *>(QStringLiteral("scalePercent"));
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		const bool found = fit && custom && percent && ok && cancel;
		Check(found && dialog.windowTitle() == QStringLiteral("Scale Factor"),
		      "the Scale Factor dialog has its title, Fit the window, Custom, the percentage, OK and Cancel");
		if (found) {
			QLabel *label = nullptr;
			for (QLabel *l : dialog.findChildren<QLabel *>())
				if (l->buddy() == percent)
					label = l;
			Check(fit->text() == QStringLiteral("&Fit the window") && custom->text() == QStringLiteral("&Custom") && label &&
				      label->text() == QStringLiteral("&Percentage:") && !percent->accessibleName().isEmpty(),
			      "Fit the window, Custom and Percentage have their texts with access keys; the field has an accessible name");
			QStringList dialog_keys;
			Check(label && UniqueKeys({fit->text(), custom->text(), label->text()}, &dialog_keys),
			      "the Scale Factor dialog's access keys are unique");
			Line(QStringLiteral("Scale Factor dialog access keys: %1").arg(dialog_keys.join(QStringLiteral(", "))));
			Check(percent->minimum() == 25 && percent->maximum() == 800 && percent->singleStep() == 5 && percent->value() == 150,
			      "the percentage ranges from 25 to 800 in steps of 5 and starts with the kept value");
			Check(fit->isChecked() && !custom->isChecked() && !percent->isEnabled() && dialog.focusWidget() == fit,
			      "with fit in effect, Fit the window is chosen and has the focus, and the percentage is disabled");
			custom->setChecked(true);
			Check(percent->isEnabled() && dialog.mode() == ScaleMode::Custom && dialog.percent() == 150,
			      "choosing Custom enables the percentage");
			QList<QWidget *> chain;
			const QList<QWidget *> visual = {fit, custom, percent, ok, cancel};
			QWidget *w = fit;
			for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
				if (visual.contains(w) && !chain.contains(w))
					chain << w;
			Check(chain == visual, "the Scale Factor dialog's tab order is Fit the window, Custom, Percentage, OK, Cancel");
			Check(ok->isDefault(), "OK is the Scale Factor dialog's default button");
		}
		ScaleFactorDialog custom_dialog(ScaleMode::Custom, 300, &window);
		QRadioButton *custom2 = custom_dialog.findChild<QRadioButton *>(QStringLiteral("scaleCustom"));
		QSpinBox *percent2 = custom_dialog.findChild<QSpinBox *>(QStringLiteral("scalePercent"));
		Check(custom2 && percent2 && custom2->isChecked() && percent2->isEnabled() && custom_dialog.focusWidget() == custom2,
		      "with a custom factor in effect, Custom is chosen and has the focus, and the percentage is enabled");
	}

	// Scale factors applied: 300 % cuts the edges off (no black corners), 50 % leaves black around the picture.
	window.clearMessagesForCheck();
	window.applyScaleFactorForCheck(ScaleMode::Custom, 300);
	RunFor(400);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Scale factor 300 %")}) &&
		      window.settings().scale_mode == ScaleMode::Custom && window.settings().scale_percent == 300,
	      "Custom 300 % shows the message \"Scale factor 300 %\" and is in the settings");
	bool corners_black = true, centre_black = true;
	QString described;
	bool captured = CornersAndCentre(window, &corners_black, &centre_black, &described);
	Line(QStringLiteral("presented picture at 300 %: %1").arg(described));
	Check(captured && !corners_black && !centre_black, "at 300 % the picture fills the window: its edges are cut off");

	// The settings, with a filter, sharpness values and a custom factor, survive a save and a load unchanged. (A
	// test-pattern window does not write its settings file, so the round trip is made here.)
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
		Settings loaded;
		const bool saved = dir.isValid() && SaveSettings(path, window.settings());
		const bool read = saved && LoadSettings(path, &loaded) == LoadResult::Loaded;
		Line(QStringLiteral("settings round trip: filter %1, mode %2, percent %3, sharpness CAS %4 FSR %5")
			     .arg(QString::fromLatin1(FilterInfo(loaded.scaling).ini_value), QString::fromLatin1(ScaleModeName(loaded.scale_mode)))
			     .arg(loaded.scale_percent)
			     .arg(loaded.sharpness_bilinear_cas)
			     .arg(loaded.sharpness_fsr1));
		Check(read && loaded == window.settings(), "the window's settings, scaling included, survive a save and a load unchanged");
	}

	window.clearMessagesForCheck();
	window.applyScaleFactorForCheck(ScaleMode::Custom, 50);
	RunFor(400);
	captured = CornersAndCentre(window, &corners_black, &centre_black, &described);
	Line(QStringLiteral("presented picture at 50 %: %1").arg(described));
	const QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
	const qreal ratio = stack ? stack->devicePixelRatioF() : 1.0;
	if (stack && stack->width() * ratio > 330 && stack->height() * ratio > 190)
		Check(captured && corners_black && !centre_black, "at 50 % the picture is drawn smaller with black around it");
	else
		Line(QStringLiteral("at 50 % the black around the picture is not judged: the picture area is too small"));
	window.clearMessagesForCheck();
	window.applyScaleFactorForCheck(ScaleMode::Fit, 100);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Scale factor: fit the window")}) &&
		      window.settings().scale_mode == ScaleMode::Fit && window.settings().scale_percent == 50,
	      "Fit shows the message \"Scale factor: fit the window\" and keeps the custom percentage");

	// Back to the defaults, so later sections are not affected.
	window.applyScaleFactorForCheck(ScaleMode::Custom, 100);
	window.applyScaleFactorForCheck(ScaleMode::Fit, 100);
	Choose(window, ScalingFilter::BilinearCas, 100);
	window.applySharpnessForCheck(kDefaultSharpnessCas);
	Choose(window, ScalingFilter::Fsr1, 100);
	window.applySharpnessForCheck(kDefaultSharpnessFsr1);
	Choose(window, ScalingFilter::Nearest, 100);
	Check(!sharpness->isEnabled() && sharpness->statusTip() == QStringLiteral("The chosen filter has no sharpness setting."),
	      "with Nearest chosen Sharpness... is disabled with its status tip");
	Choose(window, ScalingFilter::Bilinear, 300);
	window.clearMessagesForCheck();
	Check(window.settings().scaling == ScalingFilter::Bilinear && window.settings().scale_mode == ScaleMode::Fit &&
		      window.settings().scale_percent == 100 && window.settings().sharpness_bilinear_cas == kDefaultSharpnessCas &&
		      window.settings().sharpness_fsr1 == kDefaultSharpnessFsr1 && !window.settings().advanced_status_bar,
	      "the settings end with Bilinear, fit, the default sharpness values and the advanced bar off");
}

void CheckScalingRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	// A window started with scaling settings (as a saved yavcu.ini gives them) shows them in the menu.
	Settings with = settings;
	with.window_geometry.clear();
	with.scaling = ScalingFilter::Nis;
	with.scale_mode = ScaleMode::Custom;
	with.scale_percent = 150;
	with.sharpness_nis = 30;
	MainWindow fourth(engine, with, QString(), folder, true, true);
	fourth.show();
	RunFor(800);
	QAction *nis = fourth.findChild<QAction *>(QStringLiteral("scaling%1").arg((int)ScalingFilter::Nis));
	QAction *sharpness = fourth.findChild<QAction *>(QStringLiteral("sharpness"));
	Line(QStringLiteral("window started with NIS, custom 150 %, sharpness 30: entry ticked %1, Sharpness... %2")
		     .arg(check::YesNo(nis && nis->isChecked()), sharpness && sharpness->isEnabled() ? QStringLiteral("enabled")
												   : QStringLiteral("disabled")));
	Check(nis && nis->isChecked() && sharpness && sharpness->isEnabled() && fourth.settings().scaling == ScalingFilter::Nis &&
		      fourth.settings().scale_mode == ScaleMode::Custom && fourth.settings().scale_percent == 150 &&
		      fourth.settings().sharpness_nis == 30,
	      "a window started with saved scaling settings ticks the saved filter and keeps the factor and the sharpness");
	fourth.close();
}

} // namespace uicheck
```

  Declare both in `src/app/ui_check_sections.h` after `CheckVideoMenu`:

```cpp
// Video > Scaling on the test pattern: the submenu's place, order, ticks and unique access keys; each filter's
// message, setting and Sharpness... state; the Filter figure; a filter that cannot be built (made to fail by the
// check) and the fallback notice, each recorded once; the Sharpness and Scale Factor dialogs' controls, names,
// ranges and tab order; custom factors applied (cut-off edges, black around); the settings' round trip. Leaves
// Bilinear, fit, the default sharpness values and the advanced bar off.
void CheckScaling(MainWindow &window);
// Test-pattern mode, after the check's window closed: a window started with scaling settings ticks the saved
// filter and keeps the factor and the sharpness.
void CheckScalingRestored(yavcu::Engine &engine, const yavcu::Settings &settings, const QString &folder);
```

  In `src/app/ui_check.cpp`, `RunUiCheck`: after `uicheck::CheckVideoMenu(window);` add `uicheck::CheckScaling(window);`, and after `uicheck::CheckAdvancedBarDefaultSize(engine, settings, temp.path());` add `uicheck::CheckScalingRestored(engine, settings, temp.path());`. Add `app/ui_check_scaling.cpp` to the `yavcu` sources in `src/CMakeLists.txt` after `app/ui_check_status.cpp`.

- [ ] **Step 12: Build and run everything.** `.\build.bat`. Expected as in the Commands section, with the UI check's new section passing, the twelve-figure checks passing, and `[PASS] the program sent no announcement to a screen reader`. If `ui` fails only on the two known flaky lines, run `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode ui` again (up to four runs) and report every run. Paste the section's lines (from "Scaling entries:" to "the settings end with ...") into the report.

- [ ] **Step 13: Commit.**

```powershell
git add -A
git commit -m @'
Video > Scaling: the eleven filters, Sharpness and Scale Factor dialogs, notices and the Filter figure

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---
### Task 5: Bilinear + CAS and AMD FSR 1

**Files:**
- Create: `scripts/fetch-scaling-shaders.ps1`, `src/app/scaling_shaders.rc.in`, `third_party/fidelityfx-fsr/` (`ffx_a.h`, `ffx_fsr1.h`, `license.txt`, `NOTE.txt`), `third_party/fidelityfx-cas/` (`ffx_a.h`, `ffx_cas.h`, `LICENSE.txt`, `NOTE.txt`)
- Modify: `src/output/shader_compile.h`, `src/output/shader_compile.cpp`, `src/output/scaling_amd.cpp` (whole file replaced), `src/CMakeLists.txt`, `src/app/selftest_scaling.cpp`

**Interfaces:**
- Consumes: `ScalingChain` private members `buildCas`, `buildFsr`, `runCas`, `runFsrEasu`, `runFsrRcas`, `makePixelShader`, `setPassConstants`, `setFilterConstants`, `drawPass`, `cas_ps_`, `easu_ps_`, `rcas_ps_` (Task 2); `kPassPrelude` (Task 2); `PassKind::Cas/FsrEasu/FsrRcas`, `ScalingPlan::filter_parameter` (Task 1); `CheckFallbackEqualsLanczos` (Task 3).
- Produces: in `src/output/shader_compile.h`: `class ResourceInclude final : public ID3DInclude` (with `struct Entry { const char *include_name; const wchar_t *resource; const char *replace_line = nullptr; const char *replacement = nullptr; }`, `explicit ResourceInclude(std::vector<Entry> entries)`, `const std::string &error() const`) and `bool LoadShaderResource(const wchar_t *name, std::string *text);`; the script `scripts/fetch-scaling-shaders.ps1 -Set <name>` with a table that Tasks 6 to 8 extend; the resource template `src/app/scaling_shaders.rc.in` and the CMake variable `YAVCU_SCALING_SHADER_FILES` that Tasks 6 to 8 extend; in `selftest_scaling.cpp` the helper `void CheckSharpness(Bench &bench, ScalingFilter filter)` (Task 6 calls it too).

The sources (verified reachable on 2026-11-15; the SHA-256 values are of the files as downloaded at these commits):

| Set | Repository | Commit | Files (path in the repository) | Licence text that must be in the file |
|---|---|---|---|---|
| `fsr` | `https://github.com/GPUOpen-Effects/FidelityFX-FSR` | `a21ffb8f6c13233ba336352bdff293894c706575` | `ffx-fsr/ffx_a.h` (f60e2722fcd13989523b9164d776ab382b3692791767f3bf8bb19967f763f3fb), `ffx-fsr/ffx_fsr1.h` (93c3922362ea7fc99cbcc698ca30c98de4f8c246d1fbb0b09e015ddef38ce3a5), `license.txt` (db089274ce766da70f5b7d791029c3486f9f9e27c8c79c652689603d3192e802) | "Permission is hereby granted, free of charge" and "Advanced Micro Devices" (both headers); "Permission is hereby granted, free of charge" (license.txt) |
| `cas` | `https://github.com/GPUOpen-Effects/FidelityFX-CAS` | `9fabcc9a2c45f958aff55ddfda337e74ef894b7f` | `ffx-cas/ffx_a.h` (ab5d9fbcda3399e3793a67e92ccebe510a671e9913a7e3ec74bf00d489162c5f), `ffx-cas/ffx_cas.h` (3224935584202390ca9bc0149a45973ad2269f4d874abb2ff13625263fc036e0), `LICENSE.txt` (e008031a95f6f655def9eaf914118531c9e1055b8ea201eb98b9f95f1af9bec4) | the same |

CAS and FSR 1 each ship their own `ffx_a.h` (different versions); each folder keeps its own and each wrapper compiles against its own.

- [ ] **Step 1: The fetch script** `scripts/fetch-scaling-shaders.ps1` (complete; Tasks 6 to 8 add entries to `$Sets`):

```powershell
# Fetches the third-party shader files of the scaling filters at their pinned commits into third_party\<folder>,
# checks each file's SHA-256 and licence text, and writes third_party\<folder>\NOTE.txt.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set fsr
#
# The fetched files are committed with the program; run this only to add a set or to check one again. A file whose
# hash or licence text is not as expected is deleted and the script stops with exit code 1: the file must not be
# used, and the owner must be told. Exit code 2: an unknown set.
param(
    [Parameter(Mandatory = $true)]
    [string]$Set
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$MitAmd = @('Permission is hereby granted, free of charge', 'Advanced Micro Devices')
$Mit = @('Permission is hereby granted, free of charge')
$Sets = @{
    'fsr' = @{
        Folder = 'fidelityfx-fsr'; Repository = 'GPUOpen-Effects/FidelityFX-FSR'
        Commit = 'a21ffb8f6c13233ba336352bdff293894c706575'; Licence = 'MIT'
        Use = 'ffx_a.h and ffx_fsr1.h are compiled at run time (EASU and RCAS of AMD FSR 1) from copies built into yavcu.exe.'
        Files = @(
            @{ Path = 'ffx-fsr/ffx_a.h'; Name = 'ffx_a.h'; Sha256 = 'f60e2722fcd13989523b9164d776ab382b3692791767f3bf8bb19967f763f3fb'; Markers = $MitAmd },
            @{ Path = 'ffx-fsr/ffx_fsr1.h'; Name = 'ffx_fsr1.h'; Sha256 = '93c3922362ea7fc99cbcc698ca30c98de4f8c246d1fbb0b09e015ddef38ce3a5'; Markers = $MitAmd },
            @{ Path = 'license.txt'; Name = 'license.txt'; Sha256 = 'db089274ce766da70f5b7d791029c3486f9f9e27c8c79c652689603d3192e802'; Markers = $Mit }
        )
    }
    'cas' = @{
        Folder = 'fidelityfx-cas'; Repository = 'GPUOpen-Effects/FidelityFX-CAS'
        Commit = '9fabcc9a2c45f958aff55ddfda337e74ef894b7f'; Licence = 'MIT'
        Use = 'ffx_a.h and ffx_cas.h are compiled at run time (Bilinear + CAS) from copies built into yavcu.exe.'
        Files = @(
            @{ Path = 'ffx-cas/ffx_a.h'; Name = 'ffx_a.h'; Sha256 = 'ab5d9fbcda3399e3793a67e92ccebe510a671e9913a7e3ec74bf00d489162c5f'; Markers = $MitAmd },
            @{ Path = 'ffx-cas/ffx_cas.h'; Name = 'ffx_cas.h'; Sha256 = '3224935584202390ca9bc0149a45973ad2269f4d874abb2ff13625263fc036e0'; Markers = $MitAmd },
            @{ Path = 'LICENSE.txt'; Name = 'LICENSE.txt'; Sha256 = 'e008031a95f6f655def9eaf914118531c9e1055b8ea201eb98b9f95f1af9bec4'; Markers = $Mit }
        )
    }
}
if (-not $Sets.ContainsKey($Set)) {
    Write-Host "Unknown set '$Set'. Known sets: $(($Sets.Keys | Sort-Object) -join ', ')."
    exit 2
}
$s = $Sets[$Set]
$dir = Join-Path $Root (Join-Path 'third_party' $s.Folder)
New-Item -ItemType Directory -Force -Path $dir | Out-Null
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$lines = @()
foreach ($f in $s.Files) {
    $url = "https://raw.githubusercontent.com/$($s.Repository)/$($s.Commit)/$($f.Path)"
    $target = Join-Path $dir $f.Name
    Write-Host "Fetching $url"
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $target
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $target).Hash.ToLower()
    $text = [IO.File]::ReadAllText($target)
    $problems = @()
    if ($hash -ne $f.Sha256) { $problems += "its SHA-256 is $hash, expected $($f.Sha256)" }
    foreach ($m in $f.Markers) {
        if (-not $text.Contains($m)) { $problems += "the licence text '$m' is missing" }
    }
    if ($problems.Count) {
        Remove-Item -LiteralPath $target -Force
        Write-Host "STOP: $($f.Path): $($problems -join '; '). The file was deleted and must not be used. Report this to the owner."
        exit 1
    }
    $lines += "  $($f.Path) -> $($f.Name)  sha256 $hash"
}
$note = @(
    "Taken from: https://github.com/$($s.Repository)"
    "Commit: $($s.Commit)"
    "Fetched: $(Get-Date -Format 'yyyy-MM-dd') by scripts\fetch-scaling-shaders.ps1 -Set $Set"
    'Files (path in the repository -> name here, SHA-256 as downloaded):'
) + $lines + @(
    "Licence: $($s.Licence). Each file keeps its own notice. Compatible with YAVCU's GPL-2.0-or-later."
    "Changes: none. $($s.Use)"
)
[IO.File]::WriteAllText((Join-Path $dir 'NOTE.txt'), (($note -join "`n") + "`n"))
Write-Host "Set $Set fetched into $dir."
```

- [ ] **Step 2: Fetch and check the two sets.**
  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set fsr
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set cas
  ```
  Expected for each: three `Fetching ...` lines and `Set fsr fetched into ...` (or `cas`), exit code 0. If the script prints `STOP:`: **stop and report** the line to the controller; do not use the file and do not go on with this task. Then read the licence part of each fetched file yourself (the comment block at its top, and the licence file): it must be the MIT licence with AMD's copyright notice; anything else is a stop-and-report too. The files are not changed in any way.

- [ ] **Step 3: Read the vendor declarations before writing the calls.** Open the fetched files and confirm each declaration below (checked at the pinned commits while this plan was written; line numbers are approximate). If any differs, **stop and report** instead of adapting the calls.
  - `third_party/fidelityfx-fsr/ffx_a.h`: under `A_GPU` and `A_HLSL`, `A_STATIC` is empty and `outAU4` is `out AU4`, so the `*Con` setup functions can be called from HLSL; `AU1_AH2_AF2` is defined for HLSL without `A_HALF` (around line 1092).
  - `third_party/fidelityfx-fsr/ffx_fsr1.h`: `FsrEasuConOffset(outAU4 con0, outAU4 con1, outAU4 con2, outAU4 con3, AF1 inputViewportInPixelsX, AF1 inputViewportInPixelsY, AF1 inputSizeInPixelsX, AF1 inputSizeInPixelsY, AF1 outputSizeInPixelsX, AF1 outputSizeInPixelsY, AF1 inputOffsetInPixelsX, AF1 inputOffsetInPixelsY)` (line 205); under `FSR_EASU_F` the callbacks `AF4 FsrEasuRF(AF2 p)`, `FsrEasuGF`, `FsrEasuBF` (234-236) and `void FsrEasuF(out AF3 pix, AU2 ip, AU4 con0, AU4 con1, AU4 con2, AU4 con3)` (315); `FsrRcasCon(outAU4 con, AF1 sharpness)` with sharpness in stops, 0 the sharpest (662); under `FSR_RCAS_F` the callbacks `AF4 FsrRcasLoadF(ASU2 p)` and `void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b)` (681-682) and `void FsrRcasF(out AF1 pixR, out AF1 pixG, out AF1 pixB, AU2 ip, AU4 con)` without `FSR_RCAS_PASSTHROUGH_ALPHA` (684).
  - `third_party/fidelityfx-cas/ffx_cas.h`: `CasSetup(outAU4 const0, outAU4 const1, AF1 sharpness, AF1 inputSizeInPixelsX, AF1 inputSizeInPixelsY, AF1 outputSizeInPixelsX, AF1 outputSizeInPixelsY)` with sharpness 0 to 1 (375); the callbacks `AF3 CasLoad(ASU2 p)` and `void CasInput(inout AF1 r, inout AF1 g, inout AF1 b)` that the calling shader defines (documented around lines 93-103); `void CasFilter(out AF1 pixR, out AF1 pixG, out AF1 pixB, AU2 ip, AU4 const0, AU4 const1, AP1 noScaling)` (408).

- [ ] **Step 4: Resources and the include handler.** `src/app/scaling_shaders.rc.in` (complete for this task; later tasks add lines):

```
// The third-party shader files of the scaling filters, built into yavcu.exe as RCDATA resources. The scaling chain
// loads them by these names (src/output/shader_compile.cpp, LoadShaderResource). Configured by src/CMakeLists.txt.
YAVCU_FSR_FFX_A RCDATA "@YAVCU_ROOT@/third_party/fidelityfx-fsr/ffx_a.h"
YAVCU_FSR_FFX_FSR1 RCDATA "@YAVCU_ROOT@/third_party/fidelityfx-fsr/ffx_fsr1.h"
YAVCU_CAS_FFX_A RCDATA "@YAVCU_ROOT@/third_party/fidelityfx-cas/ffx_a.h"
YAVCU_CAS_FFX_CAS RCDATA "@YAVCU_ROOT@/third_party/fidelityfx-cas/ffx_cas.h"
```

  In `src/CMakeLists.txt`, before `add_executable(yavcu`:

```cmake
# The third-party shader files of the scaling filters, built into yavcu.exe as RCDATA resources (the scaling chain
# loads them by name). A change of one of these files rebuilds the resources.
set(YAVCU_ROOT "${CMAKE_SOURCE_DIR}")
set(YAVCU_SCALING_SHADER_FILES
  "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-fsr/ffx_a.h"
  "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-fsr/ffx_fsr1.h"
  "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-cas/ffx_a.h"
  "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-cas/ffx_cas.h")
configure_file(app/scaling_shaders.rc.in "${CMAKE_CURRENT_BINARY_DIR}/scaling_shaders.rc" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/scaling_shaders.rc" PROPERTIES
  OBJECT_DEPENDS "${YAVCU_SCALING_SHADER_FILES}")
```

  add `"${CMAKE_CURRENT_BINARY_DIR}/scaling_shaders.rc"` as the last source of `add_executable(yavcu ...)`, and after the `set_target_properties(yavcu PROPERTIES RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO ...)` block:

```cmake
# The licences of the third-party shader code built into yavcu.exe, beside it.
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${YAVCU_DIST}/bin/64bit/third-party-licences"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-fsr/license.txt"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/fidelityfx-fsr.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/fidelityfx-cas/LICENSE.txt"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/fidelityfx-cas.txt"
  VERBATIM)
```

  `src/output/shader_compile.h`: add `#include <memory>` and `#include <vector>`, and after `CompileShader`:

```cpp
// The text of an RCDATA resource of yavcu.exe (src/app/scaling_shaders.rc.in); false when it is missing.
bool LoadShaderResource(const wchar_t *name, std::string *text);

// Serves #include "name" of HLSL from RCDATA resources of yavcu.exe, so third-party headers are compiled from the
// copies built into the program. An entry may replace one whole line of its file (it must be there exactly once)
// in the text that is served; the file itself is never changed.
class ResourceInclude final : public ID3DInclude {
public:
	struct Entry {
		const char *include_name;           // as written after #include, without a leading "./"
		const wchar_t *resource;            // the RCDATA resource's name
		const char *replace_line = nullptr; // a whole line to replace, or null
		const char *replacement = nullptr;
	};
	explicit ResourceInclude(std::vector<Entry> entries) : entries_(std::move(entries)) {}
	HRESULT __stdcall Open(D3D_INCLUDE_TYPE type, LPCSTR name, LPCVOID parent, LPCVOID *data, UINT *bytes) override;
	HRESULT __stdcall Close(LPCVOID data) override;
	// Why the last Open failed; empty when none did.
	const std::string &error() const { return error_; }

private:
	std::vector<Entry> entries_;
	std::vector<std::unique_ptr<std::string>> open_;
	std::string error_;
};
```

  `src/output/shader_compile.cpp`: add `#include <utility>` and:

```cpp
bool LoadShaderResource(const wchar_t *name, std::string *text)
{
	HMODULE module = GetModuleHandleW(nullptr);
	HRSRC found = FindResourceW(module, name, RT_RCDATA);
	if (!found)
		return false;
	HGLOBAL loaded = LoadResource(module, found);
	const void *data = loaded ? LockResource(loaded) : nullptr;
	const DWORD size = SizeofResource(module, found);
	if (!data || !size)
		return false;
	text->assign(static_cast<const char *>(data), size);
	return true;
}

namespace {

// Replaces the one line of `text` that equals `line` (a carriage return at its end ignored). False when there is not
// exactly one such line.
bool ReplaceLine(std::string *text, const char *line, const char *replacement)
{
	size_t found = std::string::npos, found_length = 0, start = 0;
	int count = 0;
	while (start <= text->size()) {
		size_t end = text->find('\n', start);
		if (end == std::string::npos)
			end = text->size();
		size_t stop = end;
		if (stop > start && (*text)[stop - 1] == '\r')
			--stop;
		if (text->compare(start, stop - start, line) == 0) {
			found = start;
			found_length = stop - start;
			++count;
		}
		if (end == text->size())
			break;
		start = end + 1;
	}
	if (count != 1)
		return false;
	text->replace(found, found_length, replacement);
	return true;
}

} // namespace

HRESULT ResourceInclude::Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID *data, UINT *bytes)
{
	std::string wanted = name ? name : "";
	if (wanted.rfind("./", 0) == 0)
		wanted.erase(0, 2);
	for (const Entry &e : entries_) {
		if (wanted != e.include_name)
			continue;
		auto text = std::make_unique<std::string>();
		if (!LoadShaderResource(e.resource, text.get())) {
			error_ = "The shader file " + wanted + " is missing from yavcu.exe.";
			return E_FAIL;
		}
		if (e.replace_line && !ReplaceLine(text.get(), e.replace_line, e.replacement)) {
			error_ = std::string("The line \"") + e.replace_line + "\" is not in " + wanted + " exactly once.";
			return E_FAIL;
		}
		*data = text->data();
		*bytes = (UINT)text->size();
		open_.push_back(std::move(text));
		return S_OK;
	}
	error_ = "No shader file is known for #include \"" + wanted + "\".";
	return E_FAIL;
}

HRESULT ResourceInclude::Close(LPCVOID data)
{
	for (auto it = open_.begin(); it != open_.end(); ++it)
		if ((*it)->data() == data) {
			open_.erase(it);
			break;
		}
	return S_OK;
}
```

- [ ] **Step 5: Write the failing self-test lines.** In `src/app/selftest_scaling.cpp`, before `CheckBench`:

```cpp
// Sharpness 0 and 100 of a filter at twice the size: the pictures differ, and the edges across the bar (row 540,
// source row 270) have more contrast at 100.
void CheckSharpness(Bench &bench, ScalingFilter filter)
{
	const std::string name = FilterInfo(filter).name;
	Picture soft, sharp;
	ScalingPlan plan;
	std::string error;
	const bool drawn = bench.draw(Choice(filter, ScaleMode::Fit, 100, 0), Size{1280, 720}, &soft, &plan, &error) &&
			   bench.draw(Choice(filter, ScaleMode::Fit, 100, 100), Size{1280, 720}, &sharp, &plan, &error);
	if (!drawn)
		Line("bench " + name + ": " + error);
	const size_t differ = drawn ? CountDifferent(soft, sharp) : 0;
	const long long e0 = drawn ? EdgeEnergy(soft, 540) : 0;
	const long long e100 = drawn ? EdgeEnergy(sharp, 540) : 0;
	char line[512];
	std::snprintf(line, sizeof(line), "bench %s 1280x720: sharpness 0 and 100 differ in %zu bytes; edge energy of row 540: %lld at 0, %lld at 100",
		      name.c_str(), differ, e0, e100);
	Line(line);
	Check(drawn && differ > 0, name + ": sharpness 0 and 100 give different pictures");
	Check(drawn && e100 > e0, name + ": the edges have more contrast at sharpness 100 than at 0");
	PrintTime(bench, (name + " 1280x720").c_str());
}
```

  At the end of `CheckBench`:

```cpp
	CheckSharpness(bench, ScalingFilter::BilinearCas);
	CheckSharpness(bench, ScalingFilter::Fsr1);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Fsr1);
```

  and append `ScalingFilter::BilinearCas, ScalingFilter::Fsr1` to both `kEnlarge` and `kShrink`. Run `.\build.bat`: the self-test FAILS on these lines ("Bilinear + CAS is not part of this build yet." in the bench and on the output). Report the FAIL lines.

- [ ] **Step 6: The CAS and FSR 1 shaders and passes** — replace the whole content of `src/output/scaling_amd.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Bilinear + CAS and AMD FSR 1. The algorithms are AMD's (third_party/fidelityfx-cas and third_party/fidelityfx-fsr,
// MIT); these wrappers only define the callbacks the headers ask for and call their setup and filter functions,
// one output pixel per pixel-shader invocation.
#include "output/scaling_chain.h"
#include <string>
#include "output/scaling_hlsl.h"
#include "output/shader_compile.h"

namespace yavcu {

namespace {

// After kPassPrelude. CAS sharpens the Bilinear pass's result at the output size (no scaling).
const char kCasShader[] = R"(
#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"
cbuffer Cas : register(b1)
{
	float4 cas; // x: the sharpness, 0 to 1
};
AF3 CasLoad(ASU2 p) { return src.Load(int3(ClampTexel(int2(p)), 0)).rgb; }
void CasInput(inout AF1 r, inout AF1 g, inout AF1 b) {}
#include "ffx_cas.h"

float4 ps_cas(float4 svpos : SV_Position) : SV_Target
{
	AU4 const0, const1;
	CasSetup(const0, const1, cas.x, out_size.x, out_size.y, out_size.x, out_size.y);
	AF3 c;
	CasFilter(c.r, c.g, c.b, OutputPixel(svpos.xy), const0, const1, true);
	return float4(c, 1);
}
)";

// After kPassPrelude. EASU from the copied source part to the output size, then RCAS at the output size.
const char kFsrShader[] = R"(
#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"
cbuffer Fsr : register(b1)
{
	float4 fsr_easu; // EASU: the input part's width and height, the source copy's width and height
	float4 fsr_more; // EASU: the input part's offset in the copy (xy); RCAS: its sharpness in stops (z)
};
#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return src.GatherRed(linear_clamp, p); }
AF4 FsrEasuGF(AF2 p) { return src.GatherGreen(linear_clamp, p); }
AF4 FsrEasuBF(AF2 p) { return src.GatherBlue(linear_clamp, p); }
#define FSR_RCAS_F 1
AF4 FsrRcasLoadF(ASU2 p) { return src.Load(int3(ClampTexel(int2(p)), 0)); }
void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}
#include "ffx_fsr1.h"

float4 ps_easu(float4 svpos : SV_Position) : SV_Target
{
	AU4 con0, con1, con2, con3;
	FsrEasuConOffset(con0, con1, con2, con3, fsr_easu.x, fsr_easu.y, fsr_easu.z, fsr_easu.w, out_size.x, out_size.y,
			 fsr_more.x, fsr_more.y);
	AF3 c;
	FsrEasuF(c, OutputPixel(svpos.xy), con0, con1, con2, con3);
	return float4(c, 1);
}

float4 ps_rcas(float4 svpos : SV_Position) : SV_Target
{
	AU4 con;
	FsrRcasCon(con, fsr_more.z);
	AF3 c;
	FsrRcasF(c.r, c.g, c.b, OutputPixel(svpos.xy), con);
	return float4(c, 1);
}
)";

} // namespace

bool ScalingChain::buildCas(std::string *error)
{
	if (cas_ps_)
		return true;
	ResourceInclude include({{"ffx_a.h", L"YAVCU_CAS_FFX_A"}, {"ffx_cas.h", L"YAVCU_CAS_FFX_CAS"}});
	if (makePixelShader(std::string(kPassPrelude) + kCasShader, "Could not compile the CAS shader", "ps_cas", nullptr,
			    &include, &cas_ps_, error))
		return true;
	if (error && !include.error().empty())
		*error += " " + include.error();
	return false;
}

bool ScalingChain::buildFsr(std::string *error)
{
	if (easu_ps_ && rcas_ps_)
		return true;
	ResourceInclude include({{"ffx_a.h", L"YAVCU_FSR_FFX_A"}, {"ffx_fsr1.h", L"YAVCU_FSR_FFX_FSR1"}});
	const std::string source = std::string(kPassPrelude) + kFsrShader;
	if (makePixelShader(source, "Could not compile the FSR 1 EASU shader", "ps_easu", nullptr, &include, &easu_ps_, error) &&
	    makePixelShader(source, "Could not compile the FSR 1 RCAS shader", "ps_rcas", nullptr, &include, &rcas_ps_, error))
		return true;
	if (error && !include.error().empty())
		*error += " " + include.error();
	return false;
}

bool ScalingChain::runCas(const ScalingPass &pass, const PassIo &io, float sharpness)
{
	const float constants[4] = {sharpness, 0.0f, 0.0f, 0.0f};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f);
	drawPass(cas_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

bool ScalingChain::runFsrEasu(const ScalingPass &pass, const PassIo &io)
{
	const float constants[8] = {(float)pass.input.w, (float)pass.input.h, (float)io.input_size.w, (float)io.input_size.h,
				    (float)pass.input.x, (float)pass.input.y, 0.0f, 0.0f};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f);
	drawPass(easu_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

bool ScalingChain::runFsrRcas(const ScalingPass &pass, const PassIo &io, float stops)
{
	const float constants[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, stops, 0.0f};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f);
	drawPass(rcas_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

} // namespace yavcu
```

  Notes for the implementer: EASU's position is `ip * con0.xy + con0.zw` in input pixels counted from pixel centres; `FsrEasuConOffset` adds the input part's offset in the copy to `con0.zw`, which matches the chain's convention (pixel k's centre at k + 0.5). The texture between EASU and RCAS is 8-bit (`FormatOf` gives B8G8R8A8 for `FsrEasu`). If FXC (`ps_5_0`) rejects a vendor header itself (an error inside `ffx_a.h`, `ffx_fsr1.h` or `ffx_cas.h`, not in the wrapper), **stop and report** the compiler message: the headers are not edited.

- [ ] **Step 7: Build and run everything.** `.\build.bat`. Expected as in the Commands section; the self-test report shows `bench Bilinear + CAS 1280x720: sharpness 0 and 100 differ in N bytes; edge energy ...` and the same for AMD FSR 1 with N > 0 and the second energy larger, `bench AMD FSR 1 shrunk to 320x180: in use Lanczos (fallback yes), 0 bytes differ ...`, and the output lines for both filters with at most 8 ms. `dist\bin\64bit\third-party-licences\` holds `fidelityfx-fsr.txt` and `fidelityfx-cas.txt`. Paste the scaling lines into the report.

- [ ] **Step 8: Commit.**

```powershell
git add -A
git commit -m @'
Scaling: Bilinear + CAS and AMD FSR 1 from AMD's MIT headers, pinned and checked

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---
### Task 6: NVIDIA Image Scaling and SGSR

**Files:**
- Create: `third_party/nvidia-image-scaling/` (`NIS_Scaler.h`, `NIS_Config.h`, `NIS_Main.hlsl`, `licence.txt`, `NOTE.txt`), `third_party/snapdragon-gsr/` (`sgsr1_mobile.h`, `LICENSE`, `NOTE.txt`)
- Modify: `scripts/fetch-scaling-shaders.ps1`, `src/app/scaling_shaders.rc.in`, `src/CMakeLists.txt`, `src/output/scaling_nis_sgsr.cpp` (whole file replaced), `src/app/selftest_scaling.cpp`

**Interfaces:**
- Consumes: `ResourceInclude`, `LoadShaderResource` (Task 5); `ScalingChain` members `buildNis`, `buildSgsr`, `runNis`, `runSgsr`, `makeComputeShader`, `makePixelShader`, `ensureTexture`, `setPassConstants`, `setFilterConstants`, `drawPass`, `nearest_ps_`, `nis_cs_`, `nis_coef_scale_`, `nis_coef_usm_`, `nis_buffer_`, `nis_block_w_`, `nis_block_h_`, `nis_output_`, `sgsr_ps_`, `linear_clamp_` (Task 2); `CheckSharpness` (Task 5), `CheckFallbackEqualsLanczos` (Task 3).
- Produces: the two filters drawn; script sets `nis` and `sgsr`; resources `YAVCU_NIS_MAIN`, `YAVCU_NIS_SCALER`, `YAVCU_SGSR1_MOBILE`.

| Set | Repository | Commit | Files (path in the repository, SHA-256 as downloaded) | Licence text that must be in the file |
|---|---|---|---|---|
| `nis` | `https://github.com/NVIDIAGameWorks/NVIDIAImageScaling` | `35e13ba316c98eeecf16f37eae70ce88019911f6` | `NIS/NIS_Scaler.h` (2d3bd5b45d6a0c4169fe36dfe349e7ff5a099dff6fb6876f8a3286489f74d3bf), `NIS/NIS_Config.h` (f33c5dd82bb63f3c1cc7cefd86690053de0bd3fe0e730463a5e63e90e7778754), `NIS/NIS_Main.hlsl` (46402103801007b402aeeb8481d60b1bda37799bf68b543b32daea65f255f301), `licence.txt` (62207f1c0fae72800ea7d28ee108e7dbeb852dde20b00c70fc7b0d235e19e46d) | "Permission is hereby granted, free of charge" and "NVIDIA CORPORATION" in each |
| `sgsr` | `https://github.com/SnapdragonGameStudios/snapdragon-gsr` (the old address `SnapdragonStudios/snapdragon-gsr` redirects here) | `d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e` | `sgsr/v1/include/hlsl/sgsr1_mobile.h` (ada85dc193372b520b4c72b766b2eba57797384eda064b935b815655f080aa34), `LICENSE` (bc496633d3db8c6ca1362216ec382d361b69c7d5518acd6bbfd91503febfb3ef) | "SPDX-License-Identifier: BSD-3-Clause" and "Qualcomm Innovation Center" (sgsr1_mobile.h); "Redistribution and use in source and binary forms" and "Qualcomm Innovation Center" (LICENSE) |

- [ ] **Step 1: Add the two sets to the fetch script** (inside `$Sets`, after `'cas'`):

```powershell
    'nis' = @{
        Folder = 'nvidia-image-scaling'; Repository = 'NVIDIAGameWorks/NVIDIAImageScaling'
        Commit = '35e13ba316c98eeecf16f37eae70ce88019911f6'; Licence = 'MIT'
        Use = 'NIS_Main.hlsl and NIS_Scaler.h are compiled at run time (the scaler, a compute shader) from copies built into yavcu.exe; NIS_Config.h is compiled into yavcu.exe (the constants and the coefficient tables).'
        Files = @(
            @{ Path = 'NIS/NIS_Scaler.h'; Name = 'NIS_Scaler.h'; Sha256 = '2d3bd5b45d6a0c4169fe36dfe349e7ff5a099dff6fb6876f8a3286489f74d3bf'; Markers = @('Permission is hereby granted, free of charge', 'NVIDIA CORPORATION') },
            @{ Path = 'NIS/NIS_Config.h'; Name = 'NIS_Config.h'; Sha256 = 'f33c5dd82bb63f3c1cc7cefd86690053de0bd3fe0e730463a5e63e90e7778754'; Markers = @('Permission is hereby granted, free of charge', 'NVIDIA CORPORATION') },
            @{ Path = 'NIS/NIS_Main.hlsl'; Name = 'NIS_Main.hlsl'; Sha256 = '46402103801007b402aeeb8481d60b1bda37799bf68b543b32daea65f255f301'; Markers = @('Permission is hereby granted, free of charge', 'NVIDIA CORPORATION') },
            @{ Path = 'licence.txt'; Name = 'licence.txt'; Sha256 = '62207f1c0fae72800ea7d28ee108e7dbeb852dde20b00c70fc7b0d235e19e46d'; Markers = @('Permission is hereby granted, free of charge', 'NVIDIA CORPORATION') }
        )
    }
    'sgsr' = @{
        Folder = 'snapdragon-gsr'; Repository = 'SnapdragonGameStudios/snapdragon-gsr'
        Commit = 'd926f074bcb9d714e179f1ce0fcb9ee2eeb5074e'; Licence = 'BSD 3-clause'
        Use = 'sgsr1_mobile.h is compiled at run time (SGSR 1) from a copy built into yavcu.exe; while it is compiled, its line "#define EdgeSharpness 2.0" is served as "#define EdgeSharpness sgsr_edge_sharpness" so that Sharpness... can set it. The file itself is unchanged.'
        Files = @(
            @{ Path = 'sgsr/v1/include/hlsl/sgsr1_mobile.h'; Name = 'sgsr1_mobile.h'; Sha256 = 'ada85dc193372b520b4c72b766b2eba57797384eda064b935b815655f080aa34'; Markers = @('SPDX-License-Identifier: BSD-3-Clause', 'Qualcomm Innovation Center') },
            @{ Path = 'LICENSE'; Name = 'LICENSE'; Sha256 = 'bc496633d3db8c6ca1362216ec382d361b69c7d5518acd6bbfd91503febfb3ef'; Markers = @('Redistribution and use in source and binary forms', 'Qualcomm Innovation Center') }
        )
    }
```

  Note: the `Changes:` line the script writes says "none." followed by `Use`; for SGSR the `Use` text says what is replaced while compiling.

- [ ] **Step 2: Fetch and check.**
  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set nis
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set sgsr
  ```
  Expected: `Set nis fetched ...`, `Set sgsr fetched ...`, exit code 0. A `STOP:` line: **stop and report**. Read each file's licence block: MIT with NVIDIA's notice; BSD 3-clause with Qualcomm's notice. Anything else: stop and report.

- [ ] **Step 3: Read the vendor declarations before writing the calls** (checked at the pinned commits; if one differs, **stop and report**):
  - `NIS_Main.hlsl`: defines `NIS_HLSL 1`; declares `cbuffer cb : register(b0)` whose members match `struct NISConfig` of `NIS_Config.h` member for member; `SamplerState samplerLinearClamp : register(s0)`, `Texture2D in_texture : register(t0)`, `RWTexture2D<float4> out_texture : register(u0)`, `Texture2D coef_scaler : register(t1)`, `Texture2D coef_usm : register(t2)` (with `NIS_SCALER` 1); `#include "NIS_Scaler.h"`; the entry `void main(uint3 blockIdx : SV_GroupID, uint3 threadIdx : SV_GroupThreadID)` with `[numthreads(NIS_THREAD_GROUP_SIZE, 1, 1)]`.
  - `NIS_Config.h`: `struct NIS_ALIGNED(256) NISConfig`; `enum class NISHDRMode : uint32_t { None, ... }`; `struct NISOptimizer` with `constexpr NISOptimizer(bool isUpscaling = true, NISGPUArchitecture gpuArch = NISGPUArchitecture::NVIDIA_Generic)` and `GetOptimalBlockWidth()`, `GetOptimalBlockHeight()`, `GetOptimalThreadGroupSize()`; `inline bool NVScalerUpdateConfig(NISConfig& config, float sharpness, uint32_t inputViewportOriginX, uint32_t inputViewportOriginY, uint32_t inputViewportWidth, uint32_t inputViewportHeight, uint32_t inputTextureWidth, uint32_t inputTextureHeight, uint32_t outputViewportOriginX, uint32_t outputViewportOriginY, uint32_t outputViewportWidth, uint32_t outputViewportHeight, uint32_t outputTextureWidth, uint32_t outputTextureHeight, NISHDRMode hdrMode = NISHDRMode::None)` which sets every field and only at its end returns false when `kScaleX` or `kScaleY` is outside 0.5 to 1 (line ~250); `kPhaseCount` 64, `kFilterSize` 8, `constexpr float coef_scale[kPhaseCount][kFilterSize]` and `coef_usm[kPhaseCount][kFilterSize]` in an anonymous namespace.
  - `sgsr1_mobile.h`: the line `#define EdgeSharpness 2.0` exactly once; `#define OperationMode 1`; under `#if defined(SGSR_MOBILE)` the function `void SgsrYuvH(out half4 pix, float2 uv, float4 con1)` that calls the user's `SGSRRGBH(float2)` and `SGSRH(float2, uint)` (mode 1 reads `pix[1]`, green, as its luma) and uses `con1.xy` as one texel's size and `con1.zw` as the texture's size in pixels (`imgCoord = uv * con1.zw + float2(-0.5, 0.5)`, `coord = imgCoordPixel * con1.xy`).

- [ ] **Step 4: Resources and CMake.** Append to `src/app/scaling_shaders.rc.in`:

```
YAVCU_NIS_MAIN RCDATA "@YAVCU_ROOT@/third_party/nvidia-image-scaling/NIS_Main.hlsl"
YAVCU_NIS_SCALER RCDATA "@YAVCU_ROOT@/third_party/nvidia-image-scaling/NIS_Scaler.h"
YAVCU_SGSR1_MOBILE RCDATA "@YAVCU_ROOT@/third_party/snapdragon-gsr/sgsr1_mobile.h"
```

  In `src/CMakeLists.txt`: add the three files to `YAVCU_SCALING_SHADER_FILES`; add `target_include_directories(yavcu_output PRIVATE "${CMAKE_SOURCE_DIR}/third_party/nvidia-image-scaling")` after the existing `target_include_directories(yavcu_output PRIVATE "${AMF_ROOT}")`; and after Task 5's licence block:

```cmake
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/nvidia-image-scaling/licence.txt"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/nvidia-image-scaling.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/snapdragon-gsr/LICENSE"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/snapdragon-gsr.txt"
  VERBATIM)
```

  (The BSD licence of SGSR asks for its notice with every binary copy; these files sit beside `yavcu.exe`.)

- [ ] **Step 5: Write the failing self-test lines.** In `src/app/selftest_scaling.cpp`, before `CheckBench`:

```cpp
// NVIDIA Image Scaling at three times (beyond the SDK's documented 1x to 2x, see the plan's decisions): a picture of
// the planned size that is not blank and differs from Bilinear's.
void CheckNisBeyondTwice(Bench &bench)
{
	Picture nis, bilinear;
	ScalingPlan plan;
	std::string error;
	const bool drawn = bench.draw(Choice(ScalingFilter::Nis, ScaleMode::Fit, 100, kDefaultSharpnessNis), Size{1920, 1080}, &nis, &plan, &error) &&
			   bench.draw(Choice(ScalingFilter::Bilinear), Size{1920, 1080}, &bilinear, &plan, &error);
	if (!drawn)
		Line("bench NVIDIA Image Scaling 1920x1080: " + error);
	const size_t differ = drawn ? CountDifferent(nis, bilinear) : 0;
	char line[256];
	std::snprintf(line, sizeof(line), "bench NVIDIA Image Scaling 1920x1080 (3x): %zu bytes differ from Bilinear", differ);
	Line(line);
	Check(drawn && nis.width == 1920 && nis.height == 1080 && differ > 0,
	      "NVIDIA Image Scaling at three times draws a picture of the planned size that differs from Bilinear");
	ExpectNotBlack(nis, 960, 270, "NVIDIA Image Scaling 3x, the centre of the upper half");
}
```

  At the end of `CheckBench`:

```cpp
	CheckSharpness(bench, ScalingFilter::Nis);
	CheckSharpness(bench, ScalingFilter::Sgsr);
	CheckNisBeyondTwice(bench);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Nis);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Sgsr);
```

  and append `ScalingFilter::Nis, ScalingFilter::Sgsr` to `kEnlarge` and `kShrink`. `.\build.bat`: the self-test FAILS on these lines ("... is not part of this build yet."). Report them.

- [ ] **Step 6: The NIS and SGSR passes** — replace the whole content of `src/output/scaling_nis_sgsr.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// NVIDIA Image Scaling (third_party/nvidia-image-scaling, MIT) and Qualcomm SGSR 1 (third_party/snapdragon-gsr,
// BSD 3-clause). NIS runs NVIDIA's own NIS_Main.hlsl (a compute shader) with the constants and coefficient tables
// of NIS_Config.h; SGSR runs a pixel-shader wrapper that defines the callbacks sgsr1_mobile.h asks for.
#include "output/scaling_chain.h"
#include <cstdio>
#include <cstring>
#include <string>
#include "output/scaling_hlsl.h"
#include "output/shader_compile.h"
// NVIDIA's header is compiled as it is; its own warnings (for example a structure padded for alignment) are not
// this program's.
#pragma warning(push, 0)
#include "NIS_Config.h"
#pragma warning(pop)

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// After kPassPrelude. SGSR samples the copied source part with gathers; the edge sharpness comes from b1.
const char kSgsrShader[] = R"(
#define SGSR_MOBILE 1
cbuffer Sgsr : register(b1)
{
	float4 sgsr_viewport; // 1 / width, 1 / height, width, height of the source copy (SGSR's ViewportInfo)
	float4 sgsr_more;     // x: the edge sharpness, 1 to 2
};
#define sgsr_edge_sharpness (sgsr_more.x)
half4 SGSRRH(float2 p) { return src.GatherRed(linear_clamp, p); }
half4 SGSRGH(float2 p) { return src.GatherGreen(linear_clamp, p); }
half4 SGSRBH(float2 p) { return src.GatherBlue(linear_clamp, p); }
half4 SGSRAH(float2 p) { return src.GatherAlpha(linear_clamp, p); }
half4 SGSRRGBH(float2 p) { return src.SampleLevel(linear_clamp, p, 0); }
half4 SGSRH(float2 p, uint channel)
{
	if (channel == 0)
		return SGSRRH(p);
	if (channel == 1)
		return SGSRGH(p);
	if (channel == 2)
		return SGSRBH(p);
	return SGSRAH(p);
}
#include "sgsr1_mobile.h"

float4 ps_sgsr(float4 svpos : SV_Position) : SV_Target
{
	half4 color = half4(0, 0, 0, 1);
	SgsrYuvH(color, InputPos(svpos.xy) / sgsr_viewport.zw, sgsr_viewport);
	return float4(color.rgb, 1);
}
)";

bool Fail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		std::snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

} // namespace

bool ScalingChain::buildNis(std::string *error)
{
	if (nis_cs_)
		return true;
	std::string main_source;
	if (!LoadShaderResource(L"YAVCU_NIS_MAIN", &main_source)) {
		if (error)
			*error = "The NVIDIA Image Scaling shader is missing from yavcu.exe.";
		return false;
	}
	// The block sizes of NVIDIA's DX11 sample for upscaling on any graphics card.
	NISOptimizer optimizer(true, NISGPUArchitecture::NVIDIA_Generic);
	nis_block_w_ = optimizer.GetOptimalBlockWidth();
	nis_block_h_ = optimizer.GetOptimalBlockHeight();
	const std::string block_w = std::to_string(nis_block_w_);
	const std::string block_h = std::to_string(nis_block_h_);
	const std::string group = std::to_string(optimizer.GetOptimalThreadGroupSize());
	const D3D_SHADER_MACRO defines[] = {{"NIS_SCALER", "1"},
					    {"NIS_HDR_MODE", "0"},
					    {"NIS_BLOCK_WIDTH", block_w.c_str()},
					    {"NIS_BLOCK_HEIGHT", block_h.c_str()},
					    {"NIS_THREAD_GROUP_SIZE", group.c_str()},
					    {"NIS_USE_HALF_PRECISION", "0"},
					    {"NIS_VIEWPORT_SUPPORT", "0"},
					    {nullptr, nullptr}};
	ResourceInclude include({{"NIS_Scaler.h", L"YAVCU_NIS_SCALER"}});
	if (!makeComputeShader(main_source, "Could not compile the NVIDIA Image Scaling shader", "main", defines, &include,
			       &nis_cs_, error)) {
		if (error && !include.error().empty())
			*error += " " + include.error();
		return false;
	}
	// The two coefficient tables as 2x64 textures of four floats per texel, as NVIDIA's DX11 sample makes them.
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = (UINT)(kFilterSize / 4);
	td.Height = (UINT)kPhaseCount;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_IMMUTABLE;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const UINT pitch = (UINT)(kFilterSize * sizeof(float));
	const D3D11_SUBRESOURCE_DATA scale_data = {coef_scale, pitch, 0};
	const D3D11_SUBRESOURCE_DATA usm_data = {coef_usm, pitch, 0};
	ComPtr<ID3D11Texture2D> scale, usm;
	HRESULT hr = device_->CreateTexture2D(&td, &scale_data, &scale);
	if (SUCCEEDED(hr))
		hr = device_->CreateTexture2D(&td, &usm_data, &usm);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(scale.Get(), nullptr, &nis_coef_scale_);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(usm.Get(), nullptr, &nis_coef_usm_);
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = (UINT)sizeof(NISConfig);
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&bd, nullptr, &nis_buffer_);
	if (FAILED(hr)) {
		nis_cs_.Reset();
		return Fail(error, "Could not create the NVIDIA Image Scaling tables", hr);
	}
	return true;
}

bool ScalingChain::runNis(const ScalingPass &pass, const PassIo &io, float sharpness, std::string *error)
{
	if (!ensureTexture(&nis_output_, pass.output, DXGI_FORMAT_R8G8B8A8_UNORM, true, error))
		return false;
	NISConfig config = {};
	// NVScalerUpdateConfig returns false outside 1x to 2x, after setting every field. Above 2x the scaler's
	// source tiles only get smaller than at 2x, so the constants are used there too (a decision of plan 7); the
	// planning function never asks NIS to shrink.
	NVScalerUpdateConfig(config, sharpness, 0, 0, (uint32_t)io.input_size.w, (uint32_t)io.input_size.h,
			     (uint32_t)io.input_size.w, (uint32_t)io.input_size.h, 0, 0, (uint32_t)pass.output.w,
			     (uint32_t)pass.output.h, (uint32_t)pass.output.w, (uint32_t)pass.output.h, NISHDRMode::None);
	if (!(config.kScaleX > 0.0f && config.kScaleX <= 1.0f && config.kScaleY > 0.0f && config.kScaleY <= 1.0f)) {
		if (error)
			*error = "NVIDIA Image Scaling was asked to shrink the picture.";
		return false;
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (SUCCEEDED(context_->Map(nis_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		std::memcpy(mapped.pData, &config, sizeof(config));
		context_->Unmap(nis_buffer_.Get(), 0);
	}
	ID3D11ShaderResourceView *inputs[3] = {io.input, nis_coef_scale_.Get(), nis_coef_usm_.Get()};
	ID3D11UnorderedAccessView *uav = nis_output_.uav.Get();
	context_->CSSetShader(nis_cs_.Get(), nullptr, 0);
	context_->CSSetShaderResources(0, 3, inputs);
	context_->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
	context_->CSSetSamplers(0, 1, linear_clamp_.GetAddressOf());
	context_->CSSetConstantBuffers(0, 1, nis_buffer_.GetAddressOf());
	context_->Dispatch(((UINT)pass.output.w + nis_block_w_ - 1) / nis_block_w_,
			   ((UINT)pass.output.h + nis_block_h_ - 1) / nis_block_h_, 1);
	ID3D11ShaderResourceView *no_inputs[3] = {};
	ID3D11UnorderedAccessView *no_uav = nullptr;
	context_->CSSetShaderResources(0, 3, no_inputs);
	context_->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
	context_->CSSetShader(nullptr, nullptr, 0);
	// The scaler's result, pixel for pixel, into the output at the pass's viewport.
	ScalingPass copy;
	copy.kind = PassKind::Nearest;
	copy.output = pass.output;
	copy.input = RectF{0.0, 0.0, (double)pass.output.w, (double)pass.output.h};
	copy.readable = Rect{0, 0, pass.output.w, pass.output.h};
	setPassConstants(copy, io.viewport, 0.0f, 0.0f);
	ID3D11ShaderResourceView *result = nis_output_.srv.Get();
	drawPass(nearest_ps_.Get(), &result, 1, io.output, io.viewport);
	return true;
}

bool ScalingChain::buildSgsr(std::string *error)
{
	if (sgsr_ps_)
		return true;
	ResourceInclude include({{"sgsr1_mobile.h", L"YAVCU_SGSR1_MOBILE", "#define EdgeSharpness 2.0",
				  "#define EdgeSharpness sgsr_edge_sharpness"}});
	if (makePixelShader(std::string(kPassPrelude) + kSgsrShader, "Could not compile the SGSR shader", "ps_sgsr", nullptr,
			    &include, &sgsr_ps_, error))
		return true;
	if (error && !include.error().empty())
		*error += " " + include.error();
	return false;
}

bool ScalingChain::runSgsr(const ScalingPass &pass, const PassIo &io, float edge_sharpness)
{
	const float w = (float)io.input_size.w;
	const float h = (float)io.input_size.h;
	const float constants[8] = {1.0f / w, 1.0f / h, w, h, edge_sharpness, 0.0f, 0.0f, 0.0f};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f);
	drawPass(sgsr_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

} // namespace yavcu
```

  The NIS scaler's output texture is RGBA (a typed unordered-access store of B8G8R8A8 is optional in Direct3D 11; R8G8B8A8 is not); the copy pass reads it as colours, so the channel order is right. If FXC rejects `NIS_Scaler.h` or `sgsr1_mobile.h` itself (an error inside the vendor file), **stop and report** the compiler message; the files are not edited.

- [ ] **Step 7: Build and run everything.** `.\build.bat`. Expected as in the Commands section; the report shows the sharpness lines for NVIDIA Image Scaling and SGSR (bytes differ > 0, energy at 100 larger), the 3x line, the two fallback lines with 0 bytes, and both filters on the output at 1280x720 and 320x180 within 8 ms. Paste the scaling lines into the report.

- [ ] **Step 8: Commit.**

```powershell
git add -A
git commit -m @'
Scaling: NVIDIA Image Scaling and SGSR from their vendors' headers, pinned and checked

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---
### Task 7: Anime4K (Upscale CNN x2 M)

**Files:**
- Create: `third_party/anime4k/` (`Anime4K_Upscale_CNN_x2_M.glsl` (the original, kept for comparison), `LICENSE`, `NOTE.txt`, `Anime4K_Upscale_CNN_x2_M.hlsl` (the hand port))
- Modify: `scripts/fetch-scaling-shaders.ps1`, `src/app/scaling_shaders.rc.in`, `src/CMakeLists.txt`, `src/output/scaling_anime4k.cpp` (whole file replaced), `src/app/selftest_scaling.cpp`

**Interfaces:**
- Consumes: `LoadShaderResource` (Task 5); `ScalingChain` members `buildAnime4K`, `runAnime4K`, `makePixelShader`, `ensureTexture`, `setPassConstants`, `setFilterConstants`, `drawPass`, `anime4k_ps_` (9), `anime4k_textures_` (8) (Task 2); `PassKind::Anime4K` and the plan `CopySource, Anime4K, LanczosH, LanczosV` (Task 1); `CheckFallbackEqualsLanczos` (Task 3).
- Produces: Anime4K drawn; the script set `anime4k`; the resource `YAVCU_ANIME4K`; in `selftest_scaling.cpp` `void CheckFixedFactor(Bench &bench, ScalingFilter filter)` (Task 8 calls it for xBR).

| Set | Repository | Commit | Files (path in the repository, SHA-256 as downloaded) | Licence text that must be in the file |
|---|---|---|---|---|
| `anime4k` | `https://github.com/bloc97/Anime4K` | `7684e9586f8dcc738af08a1cdceb024cc184f426` | `glsl/Upscale/Anime4K_Upscale_CNN_x2_M.glsl` (716e02098a68f0d648761f2b96b4dd139e1cb09b174bb369fca3aa34328fff7e), `LICENSE` (5bad448b737378e3d0c977ad0d0521fa37ad279a7e76ea9a31d9257eeb6953f5) | "Permission is hereby granted, free of charge" and "bloc97" in both |

- [ ] **Step 1: Add the set and fetch.** In `$Sets` of `scripts/fetch-scaling-shaders.ps1`, after `'sgsr'`:

```powershell
    'anime4k' = @{
        Folder = 'anime4k'; Repository = 'bloc97/Anime4K'
        Commit = '7684e9586f8dcc738af08a1cdceb024cc184f426'; Licence = 'MIT'
        Use = 'Anime4K_Upscale_CNN_x2_M.glsl is the original (an mpv user shader), kept for comparison and not built. Anime4K_Upscale_CNN_x2_M.hlsl beside it is the hand port to HLSL that yavcu.exe compiles at run time; every weight and bias in it is copied unchanged, and it keeps the original licence.'
        Files = @(
            @{ Path = 'glsl/Upscale/Anime4K_Upscale_CNN_x2_M.glsl'; Name = 'Anime4K_Upscale_CNN_x2_M.glsl'; Sha256 = '716e02098a68f0d648761f2b96b4dd139e1cb09b174bb369fca3aa34328fff7e'; Markers = @('Permission is hereby granted, free of charge', 'bloc97') },
            @{ Path = 'LICENSE'; Name = 'LICENSE'; Sha256 = '5bad448b737378e3d0c977ad0d0521fa37ad279a7e76ea9a31d9257eeb6953f5'; Markers = @('Permission is hereby granted, free of charge', 'bloc97') }
        )
    }
```

  Run `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set anime4k`. Expected `Set anime4k fetched ...`, exit code 0; `STOP:` means **stop and report**. Read both licence texts: MIT, "Copyright (c) 2019-2021 bloc97" in the shader and "Copyright (c) 2019 bloc97" in LICENSE. Anything else: stop and report.

- [ ] **Step 2: Learn the original's structure** (it was checked at the pinned commit; if the fetched file differs from this, **stop and report**). The file has nine blocks, each starting with `//!DESC` and ending with the `}` of `vec4 hook()`:

| Pass | `//!DESC` (after `Anime4K-v3.2-Upscale-CNN-x2-(M)-`) | `//!BIND` lines, in order (texture register t0, t1, ...) | `//!SAVE` | Size | Texture written (this program) |
|---|---|---|---|---|---|
| 0 | `Conv-4x3x3x3` | MAIN | conv2d_tf | the source part (R) | `anime4k_textures_[0]`, R16G16B16A16_FLOAT |
| 1 | `Conv-4x3x3x8` | conv2d_tf | conv2d_1_tf | R | `anime4k_textures_[1]`, the same format |
| 2 | `Conv-4x3x3x8` | conv2d_1_tf | conv2d_2_tf | R | `anime4k_textures_[2]` |
| 3 | `Conv-4x3x3x8` | conv2d_2_tf | conv2d_3_tf | R | `anime4k_textures_[3]` |
| 4 | `Conv-4x3x3x8` | conv2d_3_tf | conv2d_4_tf | R | `anime4k_textures_[4]` |
| 5 | `Conv-4x3x3x8` | conv2d_4_tf | conv2d_5_tf | R | `anime4k_textures_[5]` |
| 6 | `Conv-4x3x3x8` | conv2d_5_tf | conv2d_6_tf | R | `anime4k_textures_[6]` |
| 7 | `Conv-4x1x1x56` | conv2d_tf, conv2d_1_tf, ..., conv2d_6_tf (seven) | conv2d_last_tf | R | `anime4k_textures_[7]` |
| 8 | `Depth-to-Space` | MAIN, conv2d_last_tf | MAIN | 2R (`//!WIDTH conv2d_last_tf.w 2 *`) | the plan's Anime4K texture (R16G16B16A16_FLOAT, `FormatOf`) |

  "MAIN" is the copied source part (8-bit). The intermediate textures hold signed values (the passes read them through `max(x, 0)` and `max(-x, 0)`), so they are 16-bit float, as mpv uses by default. The file has 131 `mat4(` weight matrices and 8 `result += vec4(` bias lines. `//!WHEN OUTPUT.w MAIN.w / 1.200 > ...` (run only above 1.2 times) is not followed: this program runs Anime4K whenever the picture is not shrunk, as the design says (see the decisions).

  mpv's meaning of the names used inside the passes (from mpv's user shader documentation): `X_texOff(vec2(a, b))` samples texture X at the current pixel's position moved by a and b pixels; all of X's passes have the output's size and sample at pixel centres, so this is the texel a, b pixels away, the edge repeated (clamp-to-edge). `X_tex(X_pos)` is the texel at the current pixel.

- [ ] **Step 3: Write the port** `third_party/anime4k/Anime4K_Upscale_CNN_x2_M.hlsl` by these rules, construct by construct. The result is mechanical; nothing is reordered, rounded or reformatted.
  1. Start with the original's licence comment, lines 1 to 22 (from `// MIT License` to `// SOFTWARE.`), copied unchanged. Then this text (complete):

```hlsl

// Ported to HLSL (Shader Model 5) for YAVCU from glsl/Upscale/Anime4K_Upscale_CNN_x2_M.glsl of
// https://github.com/bloc97/Anime4K at commit 7684e9586f8dcc738af08a1cdceb024cc184f426. Each block of the original
// is one pixel shader, ps_pass0 to ps_pass8, in the original's order; every weight and bias is copied unchanged.
// The licence above (the original's) applies to this file.

cbuffer Anime4K : register(b1)
{
	float2 a4k_size;     // the source part's size: the size of passes 0 to 7
	float2 a4k_out_size; // twice that: the size of pass 8
};
Texture2D<float4> tex0 : register(t0);
Texture2D<float4> tex1 : register(t1);
Texture2D<float4> tex2 : register(t2);
Texture2D<float4> tex3 : register(t3);
Texture2D<float4> tex4 : register(t4);
Texture2D<float4> tex5 : register(t5);
Texture2D<float4> tex6 : register(t6);
SamplerState linear_clamp : register(s0);

// mpv's NAME_texOff(vec2(dx, dy)) for the texture bound as t: the texel dx, dy pixels from this one, the edge repeated.
#define FETCH(t, svpos, dx, dy) t.Load(int3(clamp(int2(svpos.xy) + int2(dx, dy), int2(0, 0), int2(a4k_size) - 1), 0))
```

  2. Each of passes 0 to 7 becomes, in order: a comment line with its `//!DESC` text (`// Anime4K-v3.2-Upscale-CNN-x2-(M)-Conv-4x3x3x3`), its `#define` lines translated by rule 4, the function translated by rules 3, 5 and 6, then `#undef` of every macro the pass defined (`#undef go_0`, `#undef go_1`; for pass 7 `#undef g_0` to `#undef g_13`). The lines `//!HOOK`, `//!BIND`, `//!SAVE`, `//!WIDTH`, `//!HEIGHT`, `//!COMPONENTS` and `//!WHEN` are left out (the table in Step 2 carries their meaning).
  3. `vec4 hook() {` becomes `float4 ps_passN(float4 svpos : SV_Position) : SV_Target {` with N the pass number. `return result;` and the closing `}` stay.
  4. Inside pass N, the name on its k-th `//!BIND` line (k = 0, 1, ...) is the texture `texk`. Then `X_texOff(vec2(x_off, y_off))` becomes `FETCH(texk, svpos, x_off, y_off)` and `X_tex(X_pos)` becomes `FETCH(texk, svpos, 0, 0)`; every other character of the `#define` stays. Examples: pass 0 `#define go_0(x_off, y_off) (MAIN_texOff(vec2(x_off, y_off)))` becomes `#define go_0(x_off, y_off) (FETCH(tex0, svpos, x_off, y_off))`; pass 1 `#define go_1(x_off, y_off) (max(-(conv2d_tf_texOff(vec2(x_off, y_off))), 0.0))` becomes `#define go_1(x_off, y_off) (max(-(FETCH(tex0, svpos, x_off, y_off)), 0.0))`; pass 7 `#define g_3 (max(-(conv2d_1_tf_tex(conv2d_1_tf_pos)), 0.0))` becomes `#define g_3 (max(-(FETCH(tex1, svpos, 0, 0)), 0.0))`.
  5. `vec4 result = mat4(N0, N1, ..., N15) * E;` becomes `float4 result = mul(E, float4x4(N0, N1, ..., N15));`, and `result += mat4(N0, ..., N15) * E;` becomes `result += mul(E, float4x4(N0, ..., N15));`, the sixteen numbers copied character for character. Why this is the same computation: GLSL's `mat4(...)` fills columns and `M * v` gives result_j = sum_i N[4i + j] * v_i; HLSL's `float4x4(...)` fills rows and `mul(v, M)` gives result_j = sum_i v_i * N[4i + j].
  6. `result += vec4(b0, b1, b2, b3);` becomes `result += float4(b0, b1, b2, b3);` with the numbers unchanged.
  7. Pass 8 (Depth-to-Space) is not translated line by line; it is this function (complete; it holds no weights):

```hlsl
// Anime4K-v3.2-Upscale-CNN-x2-(M)-Depth-to-Space: each texel of conv2d_last_tf (t1) holds the residuals of a 2x2
// block of the output, in the order (0,0), (1,0), (0,1), (1,1); the residual is added to every colour of the
// bilinearly enlarged source (t0), which is MAIN_tex(MAIN_pos) of the original.
float4 ps_pass8(float4 svpos : SV_Position) : SV_Target
{
	const int2 ip = int2(svpos.xy);
	const int2 texel = ip / 2;
	const int2 i0 = ip - texel * 2;
	const float c0 = tex1.Load(int3(texel, 0))[i0.y * 2 + i0.x];
	const float3 base = tex0.SampleLevel(linear_clamp, svpos.xy / a4k_out_size, 0).rgb;
	return float4(base + c0, 1);
}
```

  (In the original, `f0 = fract(conv2d_last_tf_pos * conv2d_last_tf_size)` is 0.25 or 0.75 for the two output pixels of a texel, so `i0 = ivec2(f0 * 2)` is the output pixel's position in its 2x2 block, and the texel read is the one that holds the block; the alpha the original also adds the residual to is not used here.)

- [ ] **Step 4: Prove that the weights are unchanged.** In PowerShell, in the repository root:

```powershell
$g = Get-Content -Raw third_party\anime4k\Anime4K_Upscale_CNN_x2_M.glsl
$h = Get-Content -Raw third_party\anime4k\Anime4K_Upscale_CNN_x2_M.hlsl
$gm = ([regex]::Matches($g, 'mat4\(([^)]*)\)') | ForEach-Object { $_.Groups[1].Value }) -join '|'
$hm = ([regex]::Matches($h, 'float4x4\(([^)]*)\)') | ForEach-Object { $_.Groups[1].Value }) -join '|'
$gb = ([regex]::Matches($g, 'result \+= vec4\(([^)]*)\)') | ForEach-Object { $_.Groups[1].Value }) -join '|'
$hb = ([regex]::Matches($h, 'result \+= float4\(([^)]*)\)') | ForEach-Object { $_.Groups[1].Value }) -join '|'
"matrices: $(([regex]::Matches($g, 'mat4\(')).Count) in the original, $(([regex]::Matches($h, 'float4x4\(')).Count) in the port, identical: $($gm -ceq $hm)"
"biases: $(([regex]::Matches($g, 'result \+= vec4\(')).Count) in the original, $(([regex]::Matches($h, 'result \+= float4\(')).Count) in the port, identical: $($gb -ceq $hb)"
"entries: $(([regex]::Matches($h, 'float4 ps_pass[0-8]\(float4 svpos : SV_Position\) : SV_Target')).Count) of 9"
```

  Expected output exactly:
  ```
  matrices: 131 in the original, 131 in the port, identical: True
  biases: 8 in the original, 8 in the port, identical: True
  entries: 9 of 9
  ```
  Paste it into the report. Anything else: fix the port until it is so (never edit the original).

- [ ] **Step 5: Resources and CMake.** Append to `src/app/scaling_shaders.rc.in`:

```
YAVCU_ANIME4K RCDATA "@YAVCU_ROOT@/third_party/anime4k/Anime4K_Upscale_CNN_x2_M.hlsl"
```

  Add the `.hlsl` file to `YAVCU_SCALING_SHADER_FILES` in `src/CMakeLists.txt`, and after Task 6's licence block:

```cmake
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/anime4k/LICENSE"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/anime4k.txt"
  VERBATIM)
```

- [ ] **Step 6: Write the failing self-test lines.** In `src/app/selftest_scaling.cpp`, before `CheckBench`:

```cpp
// Anime4K and xBR are hand ports that cannot be compared with their authors' shaders here (the design), so their
// properties are checked at 1280x720, exactly twice the pattern: the plan doubles the source and then uses Lanczos,
// the picture is not blank, its edges across the bar have more contrast than Bilinear's, its top, left and right
// borders keep the background colour (within 12 per channel: no wrong colours at the picture's borders), and the
// same input gives the same picture twice.
void CheckFixedFactor(Bench &bench, ScalingFilter filter)
{
	const std::string name = FilterInfo(filter).name;
	Picture first, second, bilinear;
	ScalingPlan plan, bilinear_plan;
	std::string error;
	const bool drawn = bench.draw(Choice(filter), Size{1280, 720}, &first, &plan, &error) &&
			   bench.draw(Choice(filter), Size{1280, 720}, &second, &plan, &error) &&
			   bench.draw(Choice(ScalingFilter::Bilinear), Size{1280, 720}, &bilinear, &bilinear_plan, &error);
	if (!drawn)
		Line("bench " + name + ": " + error);
	const bool doubled = plan.passes.size() == 4 && plan.passes[0].kind == PassKind::CopySource &&
			     plan.passes[1].output == (Size{1280, 720}) && plan.passes[2].kind == PassKind::LanczosH &&
			     plan.passes[3].kind == PassKind::LanczosV;
	Check(drawn && doubled, name + " at 1280x720 first makes exactly twice the source, then uses Lanczos to the target");
	ExpectNotBlack(first, 640, 180, name + " 2x, the centre of the upper half");
	int worst = 0;
	if (drawn) {
		auto border = [&](uint32_t x, uint32_t y) {
			const uint8_t *p = first.at(x, y);
			worst = std::max({worst, std::abs(p[0] - 64), std::abs(p[1] - 128), std::abs(p[2] - 192)});
		};
		for (uint32_t x = 0; x < first.width; ++x)
			border(x, 0);
		for (uint32_t y = 0; y < first.height; ++y) {
			border(0, y);
			border(first.width - 1, y);
		}
	}
	const long long energy = drawn ? EdgeEnergy(first, 540) : 0;
	const long long bilinear_energy = drawn ? EdgeEnergy(bilinear, 540) : 0;
	const size_t repeat_differ = drawn ? CountDifferent(first, second) : 0;
	char line[512];
	std::snprintf(line, sizeof(line),
		      "bench %s 1280x720: edge energy of row 540 %lld (Bilinear %lld); largest border difference from the "
		      "background %d; %zu bytes differ between two draws",
		      name.c_str(), energy, bilinear_energy, worst, repeat_differ);
	Line(line);
	Check(drawn && energy > bilinear_energy, name + " has sharper edges across the bar than Bilinear");
	Check(drawn && worst <= 12, name + " keeps the background colour along the top, left and right borders (within 12)");
	Check(drawn && repeat_differ == 0, name + " draws the same picture twice from the same input");
	PrintTime(bench, (name + " 1280x720").c_str());
}
```

  At the end of `CheckBench`:

```cpp
	CheckFixedFactor(bench, ScalingFilter::Anime4K);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Anime4K);
```

  and append `ScalingFilter::Anime4K` to `kEnlarge` and `kShrink`. `.\build.bat`: the self-test FAILS on these lines ("Anime4K is not part of this build yet."). Report them.

- [ ] **Step 7: The Anime4K passes** — replace the whole content of `src/output/scaling_anime4k.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// Anime4K Upscale CNN x2 (M) by bloc97 and contributors (MIT): the hand port third_party/anime4k/
// Anime4K_Upscale_CNN_x2_M.hlsl, nine pixel shaders run in the original's order. Passes 0 to 7 work at the size of
// the copied source part, on 16-bit float textures; pass 8 writes exactly twice that size into the plan's texture,
// which the plan's Lanczos passes then bring to the target.
#include "output/scaling_chain.h"
#include <string>
#include "output/shader_compile.h"

namespace yavcu {

bool ScalingChain::buildAnime4K(std::string *error)
{
	if (anime4k_ps_[8])
		return true;
	std::string source;
	if (!LoadShaderResource(L"YAVCU_ANIME4K", &source)) {
		if (error)
			*error = "The Anime4K shader is missing from yavcu.exe.";
		return false;
	}
	for (int i = 0; i < 9; ++i) {
		const std::string entry = "ps_pass" + std::to_string(i);
		if (!makePixelShader(source, "Could not compile the Anime4K shader", entry.c_str(), nullptr, nullptr,
				     &anime4k_ps_[(size_t)i], error))
			return false;
	}
	return true;
}

bool ScalingChain::runAnime4K(const ScalingPass &pass, const PassIo &io, std::string *error)
{
	const Size size = io.input_size; // the copied source part
	for (Texture &t : anime4k_textures_)
		if (!ensureTexture(&t, size, DXGI_FORMAT_R16G16B16A16_FLOAT, false, error))
			return false;
	const float constants[4] = {(float)size.w, (float)size.h, (float)pass.output.w, (float)pass.output.h};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f); // not read by the port; b0 stays valid
	const Rect at_size{0, 0, size.w, size.h};
	// Passes 0 to 6: each reads the one before (pass 0 the source part) and writes its own texture.
	ID3D11ShaderResourceView *in = io.input;
	for (size_t i = 0; i < 7; ++i) {
		drawPass(anime4k_ps_[i].Get(), &in, 1, anime4k_textures_[i].rtv.Get(), at_size);
		in = anime4k_textures_[i].srv.Get();
	}
	// Pass 7 reads all seven.
	ID3D11ShaderResourceView *all[7];
	for (size_t i = 0; i < 7; ++i)
		all[i] = anime4k_textures_[i].srv.Get();
	drawPass(anime4k_ps_[7].Get(), all, 7, anime4k_textures_[7].rtv.Get(), at_size);
	// Pass 8: the source part and conv2d_last_tf, into the plan's texture of twice the size.
	ID3D11ShaderResourceView *last[2] = {io.input, anime4k_textures_[7].srv.Get()};
	drawPass(anime4k_ps_[8].Get(), last, 2, io.output, io.viewport);
	return true;
}

} // namespace yavcu
```

- [ ] **Step 8: Build and run everything.** `.\build.bat`. Expected as in the Commands section; the report shows `bench Anime4K 1280x720: edge energy of row 540 E (Bilinear B); largest border difference from the background W; 0 bytes differ between two draws` with E > B and W <= 12, `bench Anime4K shrunk to ...: in use Lanczos (fallback yes), 0 bytes differ ...`, and `output Anime4K at 1280x720` and `at 320x180` within 8 ms. Paste these lines and the output of Step 4 into the report.

  If a property fails: first compare the port with the original by the rules (a wrong BIND index in rule 4 is the likeliest mistake); do not change the tolerances.

- [ ] **Step 9: Commit.**

```powershell
git add -A
git commit -m @'
Scaling: Anime4K Upscale CNN x2 (M), ported to HLSL with its weights unchanged

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---

### Task 8: xBR (level 2 at 2x)

**Files:**
- Create: `third_party/xbr/` (`xbr-lv2-standalone.slang` (the original, kept for comparison), `NOTE.txt`, `xbr_lv2_2x.hlsl` (the hand port))
- Modify: `scripts/fetch-scaling-shaders.ps1`, `src/app/scaling_shaders.rc.in`, `src/CMakeLists.txt`, `src/output/scaling_xbr.cpp` (whole file replaced), `src/app/selftest_scaling.cpp`

**Interfaces:**
- Consumes: `LoadShaderResource` (Task 5); `ScalingChain` members `buildXbr`, `runXbr`, `makePixelShader`, `setPassConstants`, `setFilterConstants`, `drawPass`, `xbr_ps_` (Task 2); `PassKind::Xbr` (Task 1); `CheckFixedFactor` (Task 7), `CheckFallbackEqualsLanczos` (Task 3).
- Produces: xBR drawn; the script set `xbr`; the resource `YAVCU_XBR`.

| Set | Repository | Commit | File (path in the repository, SHA-256 as downloaded) | Licence text that must be in the file |
|---|---|---|---|---|
| `xbr` | `https://github.com/libretro/slang-shaders` | `259ff81f4b8d63800bdaa752e3f05df3e3df3761` (the last commit that changed the file) | `edge-smoothing/xbr/shaders/xbr-lv2-standalone.slang` (8fd8e802bbd25e73c169cccf343acec79d22cf03fe5febcf3633740dffad2255) | "Permission is hereby granted, free of charge" and "Hyllian" |

The repository holds shaders under many licences; only this file is taken, and its own header is the MIT licence (Copyright (C) 2011-2022 Hyllian). Its preset `edge-smoothing/xbr/other presets/xbr-lv2-standalone.slangp` (one pass, `filter_linear0 = false`, `scale_type0 = viewport`) is not taken; the port uses point sampling as that preset says.

- [ ] **Step 1: Add the set and fetch.** In `$Sets`, after `'anime4k'`:

```powershell
    'xbr' = @{
        Folder = 'xbr'; Repository = 'libretro/slang-shaders'
        Commit = '259ff81f4b8d63800bdaa752e3f05df3e3df3761'; Licence = 'MIT (the header of the file)'
        Use = 'xbr-lv2-standalone.slang is the original (a libretro shader), kept for comparison and not built. xbr_lv2_2x.hlsl beside it is the hand port to HLSL that yavcu.exe compiles at run time (the parameters at their defaults, drawn at exactly twice the source), and it keeps the original licence.'
        Files = @(
            @{ Path = 'edge-smoothing/xbr/shaders/xbr-lv2-standalone.slang'; Name = 'xbr-lv2-standalone.slang'; Sha256 = '8fd8e802bbd25e73c169cccf343acec79d22cf03fe5febcf3633740dffad2255'; Markers = @('Permission is hereby granted, free of charge', 'Hyllian') }
        )
    }
```

  Run `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-scaling-shaders.ps1 -Set xbr`. Expected `Set xbr fetched ...`, exit code 0; `STOP:` means **stop and report**. Read the comment block at the top of the file: the MIT licence with Hyllian's copyright. Anything else: stop and report.

- [ ] **Step 2: Learn the original's structure** (checked at the pinned commit; if it differs, **stop and report**): `#version 450`; a `layout(push_constant) uniform Push` block with `SourceSize`, `OriginalSize`, `OutputSize`, `FrameCount` and the three parameters `XBR_EQ_THRESHOLD` (default 0.32), `XBR_LV2_COEFFICIENT` (default 0.30) and `XBR_BLENDING` (default 1.0, the AA blending) declared by `#pragma parameter` lines; a `UBO` with `MVP`; `#define CORNER_C`; `#define lv2_cf (XBR_LV2_COEFFICIENT + 2.0)`; `#define saturate(c) clamp(c, 0.0, 1.0)`; twelve `const vec4`/`const vec3` values (`Ao Bo Co Ax Bx Cx Ay By Cy Ci v2f Y`); the functions `LTE`, `LT`, `NOT`, `diff`, `dist`, `dist4`, `eq`, `neq`, `weighted_distance`; `#pragma stage vertex` with a `main` that computes `texCoord`, `aa_factor` and `t1` to `t7`; `#pragma stage fragment` with a `main` that samples 21 texels of `Source` and ends with `FragColor = vec4(res, 1.0);`.

- [ ] **Step 3: Write the port** `third_party/xbr/xbr_lv2_2x.hlsl` by these rules:
  1. Start with the original's comment block from `/*` to `*/` (its lines 3 to 28), copied unchanged. Then this text (complete):

```hlsl

// Ported to HLSL (Shader Model 5) for YAVCU from edge-smoothing/xbr/shaders/xbr-lv2-standalone.slang of
// https://github.com/libretro/slang-shaders at commit 259ff81f4b8d63800bdaa752e3f05df3e3df3761, with the parameters
// at their defaults and drawn at exactly twice the source. The licence above (the original's) applies to this file.

cbuffer Xbr : register(b1)
{
	float4 SourceSize; // width, height, 1 / width, 1 / height of the source copy (params.SourceSize)
	float4 OutputSize; // the same of the output, twice the source (params.OutputSize)
};
Texture2D<float4> Source : register(t0);
SamplerState point_clamp : register(s1); // the preset's filter_linear0 = false

// The #pragma parameter defaults.
static const float XBR_EQ_THRESHOLD = 0.32;
static const float XBR_LV2_COEFFICIENT = 0.30;
static const float XBR_BLENDING = 1.0;

#define CORNER_C
#define lv2_cf (XBR_LV2_COEFFICIENT + 2.0)
```

  2. Leave out: `#version`, the `layout(push_constant)` block, the `#pragma parameter` lines, the three `#define XBR_... params.XBR_...` lines, the `UBO` block, the commented `CORNER_A`/`CORNER_B` lines, `#define CORNER_C` and `#define lv2_cf` (both are in the text above), `#define saturate(c) clamp(c, 0.0, 1.0)` (HLSL's own `saturate` is the same), the `#pragma stage` lines and every `layout(location = ...) in/out` and `layout(set = ...) uniform` declaration.
  3. Types: `vec2`, `vec3`, `vec4` become `float2`, `float3`, `float4`; `mat4x3` (four columns of three) becomes `float4x3` (four rows of three: the GLSL columns are the HLSL rows), and `mat4x3(A, B, C, D)` becomes `float4x3(A, B, C, D)`; an index `M[i]` stays (row i of the HLSL matrix is column i of the GLSL one).
  4. `const vec4 X = vec4(a, b, c, d);` becomes `static const float4 X = float4(a, b, c, d);` and `const vec3 X = vec3(...)` becomes `static const float3 X = float3(...)`, numbers unchanged.
  5. A product of a `vec3` and a `mat4x3` (`v2f * b` and the like: `b_`, `c_`, `e_`, `i4_`, `i5_`, `h5_`) becomes `mul(M, v)`, e.g. `vec4 b_ = v2f * b;` becomes `float4 b_ = mul(b, v2f);` (GLSL's row vector times matrix gives one dot product per column; HLSL's `mul(float4x3, float3)` gives one per row).
  6. Functions: `mix(a, b, t)` becomes `lerp(a, b, t)`; `fract` becomes `frac`; `lessThan(A, B)` becomes `(A < B)`; `notEqual(A, B)` becomes `(A != B)`; a cast `vec4(boolean vector)` becomes `float4(...)`; `vec4(1.0)` becomes `float4(1.0, 1.0, 1.0, 1.0)`; `vec4(x)` of a single float x (`vec4(aa_factor)`, `vec4(XBR_EQ_THRESHOLD)`) becomes `(float4)(x)`; `step`, `clamp`, `abs`, `dot`, `max`, `saturate` stay.
  7. `texture(Source, uv).xyz` becomes `Source.SampleLevel(point_clamp, uv, 0).xyz`.
  8. The helper functions (`LTE` to `weighted_distance`) keep their names, parameters and bodies, translated by rules 3 to 6.
  9. The vertex stage becomes the start of the pixel function, and the fragment `main` its body. The pixel function is (complete except for the marked body):

```hlsl
float4 ps_xbr(float4 svpos : SV_Position) : SV_Target
{
	// The original's vertex stage, for this pixel: TexCoord is the pixel's centre in 0..1 of the output.
	float2 texCoord = svpos.xy * OutputSize.zw * 1.0001;
	float aa_factor = 2.0 * OutputSize.z * SourceSize.x;
	float dx = SourceSize.z;
	float dy = SourceSize.w;
	float4 t1 = texCoord.xxxy + float4(-dx, 0, dx, -2.0 * dy); // A1 B1 C1
	float4 t2 = texCoord.xxxy + float4(-dx, 0, dx, -dy);       //  A  B  C
	float4 t3 = texCoord.xxxy + float4(-dx, 0, dx, 0);         //  D  E  F
	float4 t4 = texCoord.xxxy + float4(-dx, 0, dx, dy);        //  G  H  I
	float4 t5 = texCoord.xxxy + float4(-dx, 0, dx, 2.0 * dy);  // G5 H5 I5
	float4 t6 = texCoord.xyyy + float4(-2.0 * dx, -dy, 0, dy); // A0 D0 G0
	float4 t7 = texCoord.xyyy + float4(2.0 * dx, -dy, 0, dy);  // C4 F4 I4

	// <<< here: every statement of the original fragment main(), from "vec4 edri, edr, edr_l, edr_u, px;" to
	// "vec3 res = mix(res1a, res1b, step(dist(E, res1a), dist(E, res1b)));", in order, translated by rules 3 to 7;
	// "params.SourceSize" becomes "SourceSize" >>>

	return float4(res, 1.0);
}
```

  (`FragColor = vec4(res, 1.0);` becomes the `return` above. The original multiplies `TexCoord` by 1.0001 in its vertex stage; the interpolated value at a pixel's centre times 1.0001 is the same as here.)

  10. Nothing else changes: no reordering, no new logic, numbers unchanged. There are no weight tables in xBR; Step 4 proves the constants and the names.

- [ ] **Step 4: Prove the constants and names.** In PowerShell, in the repository root:

```powershell
$o = Get-Content -Raw third_party\xbr\xbr-lv2-standalone.slang
$p = Get-Content -Raw third_party\xbr\xbr_lv2_2x.hlsl
$oc = ([regex]::Matches($o, '(?m)^const\s+vec[34]\s+(\w+)\s*=\s*vec[34]\(([^)]*)\)') | ForEach-Object { $_.Groups[1].Value + '=' + ($_.Groups[2].Value -replace '\s', '') }) -join ';'
$pc = ([regex]::Matches($p, '(?m)^static const float[34]\s+(\w+)\s*=\s*float[34]\(([^)]*)\)') | ForEach-Object { $_.Groups[1].Value + '=' + ($_.Groups[2].Value -replace '\s', '') }) -join ';'
"constants: $(([regex]::Matches($o, '(?m)^const\s+vec')).Count) in the original, identical in the port: $($oc -ceq $pc)"
$names = 'LTE', 'LT', 'NOT', 'diff', 'dist', 'dist4', 'eq', 'neq', 'weighted_distance'
"functions in the port: $(($names | Where-Object { $p -match "\b$_\s*\(" }).Count) of 9"
"texels sampled: $(([regex]::Matches($o, 'texture\(Source')).Count) in the original, $(([regex]::Matches($p, 'Source\.SampleLevel\(point_clamp')).Count) in the port"
```

  Expected exactly:
  ```
  constants: 12 in the original, identical in the port: True
  functions in the port: 9 of 9
  texels sampled: 21 in the original, 21 in the port
  ```
  Paste it into the report; anything else: fix the port.

- [ ] **Step 5: Resources and CMake.** Append to `src/app/scaling_shaders.rc.in`:

```
YAVCU_XBR RCDATA "@YAVCU_ROOT@/third_party/xbr/xbr_lv2_2x.hlsl"
```

  Add the file to `YAVCU_SCALING_SHADER_FILES`, and after Task 7's licence block (the original carries the licence in its header):

```cmake
add_custom_command(TARGET yavcu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/xbr/xbr-lv2-standalone.slang"
          "${YAVCU_DIST}/bin/64bit/third-party-licences/xbr.txt"
  VERBATIM)
```

- [ ] **Step 6: Write the failing self-test lines.** At the end of `CheckBench`:

```cpp
	CheckFixedFactor(bench, ScalingFilter::Xbr);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Xbr);
```

  and append `ScalingFilter::Xbr` to `kEnlarge` and `kShrink` (both lists now hold all eleven filters). `.\build.bat`: the self-test FAILS on the xBR lines ("xBR is not part of this build yet."). Report them.

- [ ] **Step 7: The xBR pass** — replace the whole content of `src/output/scaling_xbr.cpp`:

```cpp
// SPDX-License-Identifier: GPL-2.0-or-later
// xBR level 2 by Hyllian (MIT): the hand port third_party/xbr/xbr_lv2_2x.hlsl, one pixel shader that draws the
// copied source part at exactly twice its size with point sampling; the plan's Lanczos passes bring it to the target.
#include "output/scaling_chain.h"
#include <string>
#include "output/shader_compile.h"

namespace yavcu {

bool ScalingChain::buildXbr(std::string *error)
{
	if (xbr_ps_)
		return true;
	std::string source;
	if (!LoadShaderResource(L"YAVCU_XBR", &source)) {
		if (error)
			*error = "The xBR shader is missing from yavcu.exe.";
		return false;
	}
	return makePixelShader(source, "Could not compile the xBR shader", "ps_xbr", nullptr, nullptr, &xbr_ps_, error);
}

bool ScalingChain::runXbr(const ScalingPass &pass, const PassIo &io)
{
	const float sw = (float)io.input_size.w;
	const float sh = (float)io.input_size.h;
	const float ow = (float)pass.output.w;
	const float oh = (float)pass.output.h;
	const float constants[8] = {sw, sh, 1.0f / sw, 1.0f / sh, ow, oh, 1.0f / ow, 1.0f / oh};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f); // not read by the port; b0 stays valid
	drawPass(xbr_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

} // namespace yavcu
```

- [ ] **Step 8: Build and run everything.** `.\build.bat`. Expected as in the Commands section; the report shows the xBR property line (energy above Bilinear's, border difference at most 12, 0 bytes between two draws), the fallback line with 0 bytes, and xBR on the output within 8 ms; `no scaling filter failed to build on the output` passes with all eleven filters in both lists. Paste these lines and Step 4's output into the report. Then run the self-test three more times and the UI check twice (`powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode selftest`, `... -Mode ui`) and report each RESULT and the self-test's duration (the report's first and last lines' times, or the script's run time).

- [ ] **Step 9: Commit.**

```powershell
git add -A
git commit -m @'
Scaling: xBR level 2 at 2x, ported to HLSL

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---
### Task 9: Live check, the frame generation run, documentation

**Files:**
- Modify: `src/app/main.cpp`, `src/app/ui_check.h`, `src/app/ui_check.cpp`, `scripts/run-check.ps1`, `HANDOFF.md`

**Interfaces:**
- Consumes: `ParseScalingFilter`, `FilterInfo`, `FilterAt`, `ScalingBit`, `kScalingFilterCount` (Task 1); `Settings::scaling` (Task 1); `StatsSnapshot::scaling_*` (Task 2).
- Produces: `UiCheckOptions::scaling` (`yavcu::ScalingFilter`, default Bilinear); the live check's ninth argument `[scaling filter]` (an ini value); `run-check.ps1 -Filter <ini value>` (needs `-Display`, as the program takes the arguments in order); the live report's line `scaling: chosen ..., in use ..., ... ms per present ...`.

- [ ] **Step 1: The program's argument.** In `src/app/main.cpp`:
  - `#include "core/scaling.h"`.
  - `PrintUsage`: the live line becomes `"       yavcu --live-check <report> <seconds> [device text] [fps] [off|auto|always] [display 0|1|2] [scaling filter]\n"`.
  - `const bool live_check = mode == "--live-check" && argc >= 4 && argc <= 9;`
  - The display block's condition `if (live_check && argc == 8)` becomes `if (live_check && argc >= 8)`.
  - After the display block:
    ```cpp
    	// The check window's scaling filter, by its yavcu.ini value (core/scaling.h); Bilinear when not given.
    	yavcu::ScalingFilter scaling = yavcu::ScalingFilter::Bilinear;
    	if (live_check && argc == 9 && !yavcu::ParseScalingFilter(argv[8], &scaling)) {
    		std::fprintf(stderr, "The scaling filter %s is not one of bilinear, nearest, integer, sharp_bilinear, lanczos, "
    				     "bilinear_cas, fsr1, nis, sgsr, anime4k or xbr.\n",
    			     argv[8]);
    		PrintUsage();
    		return 2;
    	}
    ```
  - With the other options: `options.scaling = scaling;`.

- [ ] **Step 2: The live check.** `src/app/ui_check.h`: `#include "core/scaling.h"` and in `UiCheckOptions` after `display`:
  ```cpp
  	// Live only: the window's scaling filter (Settings::scaling); Bilinear, the default, when not given.
  	yavcu::ScalingFilter scaling = yavcu::ScalingFilter::Bilinear;
  ```
  `src/app/ui_check.cpp`: `#include "core/scaling.h"`; in the anonymous namespace:
  ```cpp
  // The names of the filters in a mask of StatsSnapshot::scaling_failed; "none" for an empty one.
  QString FailedFilters(uint32_t mask)
  {
  	QStringList names;
  	for (int i = 0; i < yavcu::kScalingFilterCount; ++i)
  		if (mask & yavcu::ScalingBit(yavcu::FilterAt(i)))
  			names << QString::fromLatin1(yavcu::FilterInfo(yavcu::FilterAt(i)).name);
  	return names.isEmpty() ? QStringLiteral("none") : names.join(QStringLiteral(", "));
  }
  ```
  After `settings.preferred_display = options.display;` (inside the same `if (options.live)`, turn it into a block): `settings.scaling = options.scaling;`. After the live `frame generation: ...` line:
  ```cpp
  		Line(QStringLiteral("scaling: chosen %1, in use %2 (fallback to Lanczos: %3), %4 ms per present on the graphics card "
  				    "(%5 presents measured), filters that could not be built: %6")
  			     .arg(QString::fromLatin1(yavcu::FilterInfo(options.scaling).name),
  				  QString::fromLatin1(yavcu::FilterInfo(after.scaling_filter).name), check::YesNo(after.scaling_fell_back))
  			     .arg(after.scaling_ms, 0, 'f', 3)
  			     .arg(after.scaling_timed)
  			     .arg(FailedFilters(after.scaling_failed)));
  ```
  The line is printed, not judged (the design asks the live check to print the filter and its time; the frame counts, drops and the delay lines of plan 6 are judged as before).

- [ ] **Step 3: `scripts/run-check.ps1`.**
  - Header comment, after the `-Display` lines:
    ```
    #   ... -Mode live ... -FrameGen off|auto|always -Display 0|1|2 [-Filter <filter>]
    #       -Filter: the window's scaling filter by its yavcu.ini value (bilinear, nearest, integer, sharp_bilinear,
    #       lanczos, bilinear_cas, fsr1, nis, sgsr, anime4k, xbr); needs -Display (the program takes them in order).
    ```
  - `param(...)`: add `[string]$Filter = '',` before `[string]$Report = ''`.
  - After the `-FrameGen needs -Fps` check:
    ```powershell
    $filterGiven = $PSBoundParameters.ContainsKey('Filter')
    $filters = @('bilinear', 'nearest', 'integer', 'sharp_bilinear', 'lanczos', 'bilinear_cas', 'fsr1', 'nis', 'sgsr', 'anime4k', 'xbr')
    if ($filterGiven -and ($Mode -ne 'live' -or -not $displayGiven)) {
        Write-Host "-Filter applies to the live mode only and needs -Fps, -FrameGen and -Display as well (the program takes them in that order). The check was not started."
        exit 4
    }
    if ($filterGiven -and ($filters -notcontains $Filter.ToLower())) {
        Write-Host "-Filter must be one of $($filters -join ', '). The check was not started."
        exit 4
    }
    ```
  - In the `'live'` branch after `if ($displayGiven) ...`: `if ($filterGiven) { $arguments += $Filter.ToLower() }`.
  - The self-test's duration: `'selftest' { $arguments = @('--selftest', $Report); $duration = 60 }` and the comment above the switch says "the self-test about 45 (plan 7's scaling section included)".
  - Check the refusals without starting anything (they exit before the process starts):
    ```powershell
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Fps 30 -FrameGen off -Filter fsr1
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode live -Fps 30 -FrameGen off -Display 1 -Filter lanczos3
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-check.ps1 -Mode selftest -Filter fsr1
    ```
    Expected: each prints its `-Filter ...` refusal and `$LASTEXITCODE` is 4. (These are argument checks only: the script refuses before it opens anything. Do not run a live check with valid arguments.)

- [ ] **Step 4: Build and run everything.** `.\build.bat`; expected as in the Commands section (the live check's code is compiled; only the controller runs it).

- [ ] **Step 5: `HANDOFF.md`.** Make these changes (plain English, the file's style):
  1. State header, a new paragraph after the plan 5 one: "Plan 7 (scaling filters and the custom scale factor) is built on the branch `plan-7-scaling-filters`: Video > Scaling with eleven filters, Sharpness... and Scale Factor..., the advanced status bar's twelfth figure Filter. The unit, selftest, ui and frc checks pass on the test pattern. The live runs with filters (list under "For the controller") were not run by the implementer."
  2. "What exists", the yavcu.ini line: the sections are `[capture], [audio], [view], [display], [framegen], [video], [scaling]`.
  3. "Menus and shortcuts", the Video line: "Video (Alt+D): Frame Generation (submenu), Keep Aspect Ratio, VSync, Crop..., Scaling (submenu) (see the next sections)."
  4. The advanced status bar bullet: "eleven figures" becomes "twelve figures"; add after Unseen: "and Filter (the scaling filter in use and its graphics-card time per present, for example "Filter FSR 1 0.4 ms"; "--" until the first measurement)". Also in owner step 32: "eleven" becomes "twelve".
  5. A new bullet after the Video menu bullet, "Scaling (plan 7)", that says: Video > &Scaling, after Crop..., holds in order &Bilinear (default, the shader of before plan 7, unchanged), &Nearest, &Integer, &Sharp Bilinear, &Lanczos, Bilinear + &CAS, AMD &FSR 1, N&VIDIA Image Scaling, S&GSR, &Anime4K, &xBR, a separator, S&harpness... and Scale Fac&tor... (object names `scaling`, `scaling0`..`scaling10`, `sharpness`, `scaleFactor`); one ticked choice, saved at once, the status bar shows "Scaling: <name>". Sharpness... (0 to 100 in steps of 5, remembered per filter; enabled for Bilinear + CAS, FSR 1, NIS, SGSR; disabled with the status tip "The chosen filter has no sharpness setting.") shows "Sharpness N for <name>"; the mapping (CAS 0 to 1, default 50; FSR 1 RCAS 2.0 to 0.0 stops, default 90 = 0.2 stops; NIS 0 to 1, default 50; SGSR edge sharpness 1.0 to 2.0, default 100). Scale Factor... ("Fit the window" or "Custom" 25 to 800 % in steps of 5) shows "Scale factor: fit the window" or "Scale factor N %"; Custom draws the cropped size times the percentage centred, black around a smaller picture, the edges cut off equally around a larger one; Keep Aspect Ratio has no effect then; View > Zoom is unchanged. Integer draws the largest whole multiple that fits (Fit) or does not exceed the factor (Custom). While the picture is drawn smaller than the cropped capture, Integer, FSR 1, NIS, SGSR, Anime4K and xBR use Lanczos (its kernel widened by the shrink factor, at most 4 times); the menu keeps the chosen filter ticked, the Filter figure shows Lanczos, and the first time a message box says once "This filter only enlarges the picture. While the picture is drawn smaller than the capture, Lanczos is used instead." (`[scaling] fallback_notice_shown`). A filter that cannot be built: a message box once per run and filter ("The scaling filter <name> could not be started, so the picture is drawn with Bilinear instead. ..."), the log has the error, the setting is kept. Keys: `[video] scaling` (bilinear, nearest, integer, sharp_bilinear, lanczos, bilinear_cas, fsr1, nis, sgsr, anime4k, xbr; an unknown value reads as bilinear and the log names it), `[video] scale_mode` (fit or custom), `[video] scale_percent` (25 to 800, default 100, kept while the mode is fit), `[scaling] sharpness_bilinear_cas`, `sharpness_fsr1`, `sharpness_nis`, `sharpness_sgsr` (0 to 100), `[scaling] fallback_notice_shown`. Scaling happens at presentation, on real and in-between frames alike; the frame generator still sees the whole captured picture. Only the visible part is computed. The filters' shaders are compiled the first time a filter is used. Third-party code, each in `third_party/<folder>` with its licence and a `NOTE.txt` (repository, commit, SHA-256): FidelityFX FSR 1 and CAS (AMD, MIT), NVIDIA Image Scaling (MIT), Snapdragon GSR 1 (Qualcomm, BSD 3-clause), Anime4K Upscale CNN x2 M (bloc97, MIT, ported by hand to HLSL with the weights unchanged), xBR level 2 (Hyllian, MIT, ported by hand); the shader files are built into `yavcu.exe` as resources and the licences are copied to `dist\bin\64bit\third-party-licences\`. `scripts\fetch-scaling-shaders.ps1 -Set <name>` fetches and checks a set again (the files are committed). Checks: unit tests of the planning function, the sharpness mapping, the keys and the texts; the self-test's scaling section (a still frame of the pattern on its own device: Bilinear byte for byte as before plan 7, exact pixels of Nearest, Integer and the custom factors, Lanczos within 2 of a processor reference, every fallback equal to Lanczos, sharpness 0 and 100 of the four, properties of the two ports; then every filter on the output enlarging and shrinking with at most 8 ms of graphics-card time per present); the UI check's Scaling section.
  6. "Check modes": the live check's arguments end with `[display 0|1|2] [scaling filter]`; `run-check.ps1 ... -Display 1 -Filter fsr1`.
  7. "Known limits", a new bullet "Scaling (plan 7)": not in this piece: LS1 (proprietary), "resize before scaling", other sizes and modes of Anime4K and other levels of xBR, settings per filter other than Sharpness, resampling in linear light, HDR, a loader for RetroArch or mpv shader presets. Also: NVIDIA Image Scaling is documented by NVIDIA for 1x to 2x; above 2x it is used anyway (its setup sets every value and only reports the range; its tiles only shrink), quality there not judged; at cut-off edges (Custom above the window) NIS starts from whole source pixels, so its picture can sit up to half a source pixel off; SGSR's edge sharpness is a fixed line in its header, which is replaced while it is compiled; the Anime4K and xBR ports are checked by properties only (size, sharper edges than Bilinear, no wrong colours at the borders, the same picture twice), not against their authors' shaders; Anime4K also runs between 1x and 1.2x, where its mpv version would not; the first use of a filter compiles its shaders (Anime4K: nine), which can pause the picture once; the filters work on the 8-bit sRGB picture.
  8. "For the owner to check": new steps 34 to 38:
     - 34. Alt+D, S opens Scaling; arrow through the eleven filters, the separator, Sharpness... and Scale Factor...; the letters B, N, I, S, L, C, F, V, G, A, X, H, T choose directly. Choose AMD FSR 1: the status bar shows "Scaling: AMD FSR 1"; with View > Advanced Status Bar on, the Filter figure shows "Filter FSR 1" and a time. Say which filters look best on the console picture.
     - 35. With FSR 1 chosen: Alt+D, S, H opens Sharpness; Tab goes field, OK, Cancel; type 100 and Enter: "Sharpness 100 for AMD FSR 1"; Esc cancels. Choose Nearest: Sharpness... is disabled. Both themes.
     - 36. Alt+D, S, T opens Scale Factor: Tab goes Fit the window, Custom, Percentage, OK, Cancel; choose Custom (Alt+C), Alt+P, type 300, Enter: the status bar shows "Scale factor 300 %" and the picture's edges are cut off; 50: a smaller picture with black around it; Fit the window: "Scale factor: fit the window".
     - 37. Choose Integer with Custom 50 % (or make the window smaller than the capture): the first time a message box says that the filter only enlarges and Lanczos is used; it does not come back. Restart the viewer: filter, factor and sharpness are kept.
     - 38. With the console on: Video > Frame Generation > Always x2 and Anime4K: judge the picture and whether the motion stays smooth; To screen should read as without Anime4K (about 38 to 55 ms).
  9. "Next plans", item 0b: "The scaling filter chain is built (plan 7). Left from the Lossless Scaling list: adaptive and target frame generation and multipliers above 2, HDR, the preferred GPU; LS1 is not possible (proprietary)."
  10. A short section "For the controller (plan 7 live runs)", after "For the owner to check", with the console on and the window on the primary monitor (`-Display 1`), each saved picture looked at:
      ```
      scripts\run-check.ps1 -Mode live -Seconds 60 -Device GC573 -Fps 30 -FrameGen off -Display 1 -Filter fsr1 -Report build\plan7\live-fsr1.txt
      scripts\run-check.ps1 -Mode live -Seconds 120 -Device GC573 -Fps 30 -FrameGen always -Display 1 -Filter anime4k -Report build\plan7\live-anime4k-always.txt
      ```
      What the second must show (the design's frame generation run): the `scaling:` line with Anime4K in use and its time; 0 frames dropped by the output in the frame-count lines; the delay lines of plan 6 (pickup to screen at most 58 ms and at most 3 refreshes plus 5 ms, present end to screen below 2.5 refreshes) PASS.

- [ ] **Step 6: Commit.**

```powershell
git add -A
git commit -m @'
Live check: an optional scaling filter; handoff: scaling filters, keys, checks, limits, owner steps

Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>
'@
```

---

## Decisions made in this plan

Each is a choice the design leaves open; the reason follows the dash.

1. **The bilinear shader and draw move into `ScalingChain` unchanged** (with the presenter's former shader, sampler and crop buffer), and the self-test compares the chain's Bilinear with a verbatim copy of the old code byte for byte — "the existing shader and draw, unchanged" stays provable, and Bilinear + CAS reuses the same pass.
2. **The self-test's exact-pixel and comparison checks run on a bench**: a still frame of the test pattern (the pattern's formula, bar at x 200) on a Direct3D 11 device of its own, through the same `ScalingChain`; the output stage part checks size, filter in use and time — the engine's pattern moves 8 pixels a frame, so it gives neither exact pixels at known places nor the same picture twice.
3. **The self-test's scaling section runs after the clean-run check** — compiling a filter's shaders the first time can make the output log a slow present.
4. **Unknown `[video] scaling` / `scale_mode` values read as the default and add a log warning; `scale_percent` outside 25 to 800 reads as 100 with a warning; any whole percentage in range is accepted (not only multiples of 5)** — the same as `framegen.mode` and the other keys.
5. **Message box texts**: fallback "This filter only enlarges the picture. While the picture is drawn smaller than the capture, Lanczos is used instead.\n\nThis message is shown once." (title "Scaling filter"); failure "The scaling filter <name> could not be started, so the picture is drawn with Bilinear instead. The log has the details. The setting is kept.\n\nThis message is shown once while the program runs." (title "Scaling filter not available"); the failure box is once per run **per filter**; both wait while another box or dialog of the program is open — the design quotes only the fallback sentences; the added last line and the waiting follow the existing notices.
6. **The log line of a failure**: "The scaling filter <name> could not be built; Bilinear is used instead. <details>" — the design asks only that the log has the error.
7. **Sharpness... status tips**: enabled "Set the sharpness of the chosen filter.", disabled "The chosen filter has no sharpness setting."; the dialog's label "&Sharpness for <name> (0 to 100, higher is sharper):", step 5 — the design gives only the meaning.
8. **Scale Factor dialog**: radio buttons "&Fit the window" and "&Custom", label "&Percentage:"; the focus starts on the choice in effect; the percentage is kept (not changed) when OK is pressed with Fit — "the first field focused" for a radio pair, and the design keeps `scale_percent` while the mode is fit.
9. **The UI check tests the failure path with a check hook** (`failScalingFilterForCheck`, which makes the chain's `prepare` fail through the normal path) instead of a filter not built yet — after Task 8 every filter is built, so a check relying on an unbuilt filter would break; the unbuilt filters of Tasks 4 to 7 still report through the same path.
10. **Sharp Bilinear while shrinking stays "Sharp Bilinear"** (multiples of 1, which is plain bilinear filtering; no fallback, no notice) — the design says "acts as Bilinear", not "falls back".
11. **Custom target rounding**: `(size * percent + 50) / 100`, centred with integer division (an odd remainder goes right and down; cut-off edges equal within one pixel) — "rounded to whole pixels, centred".
12. **The vendor filters and the two ports first copy the visible source part into a texture** (FSR 1 and SGSR with 4 source pixels of margin, Anime4K and xBR with 12, NIS rounded to whole pixels without margin), so their own sampling clamps at the crop's edges and only the visible part is computed — the design asks for the visible part only and gives no margins.
13. **NIS above 2x**: used although `NVScalerUpdateConfig` returns false there (it sets every field first; the scaler's tiles only get smaller), checked at 3x for a picture of the right size that differs from Bilinear — the design asks NIS to scale to any target; NVIDIA documents 1x to 2x.
14. **NIS at cut-off edges starts from whole source pixels** (its input viewport is whole pixels) — up to half a source pixel of offset in that case only.
15. **SGSR's edge sharpness**: the header's `#define EdgeSharpness 2.0` is replaced, only in the text handed to the compiler, by a constant-buffer value; the file is unchanged — SGSR exposes it only as a compile-time define.
16. **FSR 1, RCAS and CAS constants are computed in the shader by the vendors' own setup functions** (`FsrEasuConOffset`, `FsrRcasCon`, `CasSetup`, which `ffx_a.h` makes callable from HLSL) — no C++ copy of AMD's code and no compiling of `ffx_a.h` as C++.
17. **Lanczos**: taps from `floor(p - 3k - 0.5)` to `ceil(p + 3k - 0.5)`, normalised weights, edges repeated, the first pass in 16-bit float and keeping 3k + 1 rows of margin; the tolerance against the processor reference is **2 of 255 per channel** — the design says "a small tolerance".
18. **Edge contrast** for "higher at Sharpness 100" and "sharper edges than Bilinear": the sum of squared green steps along row 540 of a 1280x720 output (source row 270, through the bar) — the design names the property, not the measure. For NVIDIA Image Scaling and SGSR the owner replaced that measure on 2026-11-15 by the steepest step of the green channel across a soft edge (a second still frame, 50 to 205 over about 5 source pixels, at 1280x720, larger at Sharpness 100 than at 0 by at least 2 levels), because the vendors' code leaves the hard-edged pattern's row nearly or not at all sharper (NVIDIA Image Scaling switches its sharpening off at a hard step; SGSR steepens the middle of a hard step, which lowers the sum of squares); the row 540 figures stay printed for them as information. *Changed since (HANDOFF.md, "Scaling filters (plan 7): what the checks measured"): the measure is the hard-edge energy (row 540) for Bilinear + CAS and AMD FSR 1, the soft-edge steepest step for NVIDIA Image Scaling only, and SGSR is no longer undecided: on 2026-11-15 the owner chose "Differs more from Bilinear", so SGSR is judged on the soft-edge frame by the mean absolute difference (red, green and blue of every output pixel) of its picture from plain Bilinear's, larger at Sharpness 100 than at 0; its steepest step is only printed.*
19. **Port properties**: border colour within **12** per channel along the top, left and right borders; "same picture" = byte equal; "sharper" = edge energy above Bilinear's at exactly 2x — the design names the properties only.
20. **Sharp Bilinear bench check**: more edge contrast than Bilinear at 2.5x, and white inside the bar — a check of the behaviour the design describes; the design's self-test list names no separate Sharp Bilinear check.
21. **The Filter figure's time** is the mean of the last 64 measured presents of the filter in use ("--" before the first); four rings of timestamp queries, a present untimed when all four are still pending — "graphics-card time per present".
22. **The Scale figure** uses the plan's target width (so Custom and Integer show their real scale) — without it the existing figure would be wrong with the new modes.
23. **Pass texture formats**: copies in the frame's format; Lanczos's first pass, Anime4K's intermediates and the 2x results of Anime4K and xBR in R16G16B16A16_FLOAT; the bilinear-before-CAS and EASU results in B8G8R8A8; the NIS result in R8G8B8A8 (a typed unordered-access store of B8G8R8A8 is optional in Direct3D 11) — the design says only "float textures" for Anime4K.
24. **Third-party files are committed** under `third_party/<folder>` (not fetched at build time like AMF), fetched once by `scripts/fetch-scaling-shaders.ps1` that checks SHA-256 and licence markers and writes `NOTE.txt`; the hand ports live beside their originals under the originals' MIT licence (a derived work) rather than in `src/` — the design asks for a note of repository and commit and a licence check at fetching.
25. **Pinned commits**: FSR a21ffb8f6c13, CAS 9fabcc9a2c45, NIS 35e13ba316c9, SGSR d926f074bcb9, Anime4K 7684e9586f8d, slang-shaders 259ff81f4b8d (the last commit that changed `xbr-lv2-standalone.slang`) — the heads of the repositories on 2026-11-15 (for xBR the file's own last change), each fetched and read while writing this plan.
26. **The xBR source is `xbr-lv2-standalone.slang`** (single pass, MIT 2011-2022), with its parameter defaults (AA blending on, `CORNER_C`) and point sampling as its preset says — "xBR level 2" exists in several libretro variants. *Changed since (commit 0c2b56b): the port leaves out the original's `* 1.0001` on the sampling position (with it a pixel of the wrong source column was read from a source about 2500 pixels wide on; at exactly 2x it is not needed); the original's file in `third_party/xbr` is unchanged.*
27. **Shader files are built into `yavcu.exe` as RCDATA resources** through a configured `.rc` file — MSVC limits string literals to 64 KB, and `ffx_a.h` alone is 180 KB.
28. **Third-party licences are copied to `dist\bin\64bit\third-party-licences\`** after every build — SGSR's BSD licence asks for its notice with binary copies.
29. **Anime4K runs whenever the picture is not shrunk**, also between 1x and 1.2x where the mpv shader's `//!WHEN` would skip it — the design says Anime4K falls back only when shrinking.
30. **The live check's filter is a ninth positional argument and `-Filter` needs `-Display`**; the `scaling:` line is printed, not judged — the program takes its optional arguments in order; the design asks the live check to print.
31. **The self-test's lists of filters on the output grow task by task** (Integer shrinking from Task 3, when Lanczos exists) — each task's build must pass on its own.
32. **The UI check's "saved and restored"** is a save/load round trip of the window's own settings plus a second window started with scaling settings — a test-pattern window does not write its settings file.
33. **The fallback notice is triggered from the statistics' `scaling_fell_back` of the last present** — the presenter, which knows the back buffer's size, decides the fallback; a flag from the present itself cannot be stale after a filter switch.
34. **`run-check.ps1`'s self-test time is raised to 60 s** (limit 180 s) — the scaling section makes the self-test about twice as long.
