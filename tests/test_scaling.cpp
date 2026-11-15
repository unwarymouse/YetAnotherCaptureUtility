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
