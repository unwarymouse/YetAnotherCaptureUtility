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
