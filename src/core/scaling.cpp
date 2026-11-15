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
