// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_scaling.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/crop.h"
#include "core/frame_stats.h"
#include "core/geometry.h"
#include "core/scaling.h"
#include "output/frame_generator.h"
#include "output/output_stage.h"
#include "output/shader_cache.h"

namespace yavcu {

namespace selftest {

ScalingChoice Choice(ScalingFilter filter, ScaleMode mode, int percent, int sharpness)
{
	ScalingChoice c;
	c.filter = filter;
	c.mode = mode;
	c.percent = percent;
	c.sharpness = sharpness;
	return c;
}

} // namespace selftest

namespace {

using namespace selftest;

// The filters run on the output stage, enlarging (1280x720) and shrinking (320x180). A filter is added to a list in
// the task that builds it; Integer shrinks through Lanczos.
const std::vector<ScalingFilter> kEnlarge = {ScalingFilter::Bilinear, ScalingFilter::Nearest, ScalingFilter::Integer,
					     ScalingFilter::SharpBilinear, ScalingFilter::Lanczos, ScalingFilter::BilinearCas,
					     ScalingFilter::Fsr1, ScalingFilter::Nis, ScalingFilter::Sgsr,
					     ScalingFilter::Anime4K, ScalingFilter::Xbr};
const std::vector<ScalingFilter> kShrink = {ScalingFilter::Bilinear, ScalingFilter::Nearest, ScalingFilter::Integer,
					    ScalingFilter::SharpBilinear, ScalingFilter::Lanczos, ScalingFilter::BilinearCas,
					    ScalingFilter::Fsr1, ScalingFilter::Nis, ScalingFilter::Sgsr, ScalingFilter::Anime4K,
					    ScalingFilter::Xbr};

// Waits until the output's filter in use is `filter`, at most timeout_ms; the milliseconds it took, or -1.
int WaitForFilter(OutputStage &stage, ScalingFilter filter, int timeout_ms)
{
	for (int waited = 0; waited <= timeout_ms; waited += 20) {
		if (stage.stats().scaling_filter == filter)
			return waited;
		PumpFor(20);
	}
	return -1;
}

// One filter on the output stage at `area` (keep-aspect on): the presented picture has the back buffer's size and
// is not blank where the plan draws, the filter in use is the planned one, and its graphics-card time per present
// is printed and at most 8 ms.
void CheckOnStage(OutputStage &stage, ScalingFilter filter, Size area)
{
	ScalingChoice choice = Choice(filter);
	choice.sharpness = std::max(0, FilterInfo(filter).default_sharpness);
	const ScalingPlan plan = PlanScaling(Size{kPatternW, kPatternH}, Crop{}, area, true, choice);
	stage.setScaling(choice);
	stage.resize((uint32_t)area.w, (uint32_t)area.h);
	// The filter's shaders are compiled ahead (plan 8): until they are ready the presents draw Bilinear, and those are not
	// presents of this filter. Its presents are counted from the moment it is in use.
	const int ready_ms = WaitForFilter(stage, plan.used, 5000);
	{
		char ready[160];
		std::snprintf(ready, sizeof(ready), "output %s at %dx%d: in use %d ms after it was chosen (-1: not within 5 s)",
			      FilterInfo(filter).name, area.w, area.h, ready_ms);
		Line(ready);
	}
	const uint64_t presented_before = stage.stats().presented;
	PumpFor(500);
	Picture picture;
	const bool captured = CapturePicture(stage, &picture) && picture.width == (uint32_t)area.w &&
			      picture.height == (uint32_t)area.h;
	PumpFor(300); // more presents, so that their graphics-card times come back
	const StatsSnapshot s = stage.stats();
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
	// The window's presents are the real frames presented since the filter was chosen (the stage keeps no count of the
	// few redraws a resize adds, which are timed as well); the timed ones are those of the filter in use.
	const uint64_t made = s.presented - presented_before;
	std::snprintf(line, sizeof(line), "output %s at %dx%d: %llu presents timed of the %llu real frames presented in the window",
		      name.c_str(), area.w, area.h, (unsigned long long)s.scaling_timed, (unsigned long long)made);
	Line(line);
	Check(made > 0 && s.scaling_timed * 2 > made, at + ": more than half of the presents were timed");
}

// The switch of the scaling timing (OutputStage::setScalingTiming): off, frames flow and no present is timed, the filter
// in use is still reported; on, the presents are timed.
void CheckTimingSwitch(OutputStage &stage)
{
	stage.setScaling(Choice(ScalingFilter::Bilinear));
	stage.resize(1280, 720);
	stage.setScalingTiming(false);
	const uint64_t off_before = stage.stats().presented;
	PumpFor(800);
	const StatsSnapshot off = stage.stats();
	char line[256];
	std::snprintf(line, sizeof(line), "scaling timing off: %llu real frames presented, %llu presents timed, %.3f ms, in use %s",
		      (unsigned long long)(off.presented - off_before), (unsigned long long)off.scaling_timed, off.scaling_ms,
		      FilterInfo(off.scaling_filter).name);
	Line(line);
	Check(off.presented > off_before, "scaling timing off: frames were presented");
	Check(off.scaling_timed == 0 && off.scaling_ms == 0.0, "scaling timing off: no present is timed and the statistics report no time");
	Check(off.scaling_filter == ScalingFilter::Bilinear, "scaling timing off: the filter in use is still reported");
	stage.setScalingTiming(true);
	const uint64_t on_before = stage.stats().presented;
	PumpFor(800);
	const StatsSnapshot on = stage.stats();
	std::snprintf(line, sizeof(line), "scaling timing on: %llu real frames presented, %llu presents timed, %.3f ms",
		      (unsigned long long)(on.presented - on_before), (unsigned long long)on.scaling_timed, on.scaling_ms);
	Line(line);
	Check(on.presented > on_before && on.scaling_timed > 0, "scaling timing on: the presents are timed");
	stage.setScalingTiming(false);
	PumpFor(200);
	const StatsSnapshot after = stage.stats();
	Check(after.scaling_timed == 0 && after.scaling_ms == 0.0, "turning the scaling timing off forgets the measured time");
}

// A filter made to fail by a check stays on Bilinear when the check hook is cleared, and is drawn again once the output
// is built again (the chain forgets its failed filters in init()).
void CheckFailedFilterReturnsAfterRebuild(OutputStage &stage)
{
	stage.setScalingTiming(false);
	stage.setScaling(Choice(ScalingFilter::SharpBilinear));
	stage.resize(1280, 720);
	stage.failScalingFilterForCheck((int)ScalingFilter::SharpBilinear);
	PumpFor(500);
	const ScalingFilter failing = stage.stats().scaling_filter;
	stage.failScalingFilterForCheck(-1);
	PumpFor(500);
	const ScalingFilter cleared = stage.stats().scaling_filter;
	stage.rebuild();
	PumpFor(1500);
	const ScalingFilter rebuilt = stage.stats().scaling_filter;
	char line[256];
	std::snprintf(line, sizeof(line), "a filter made to fail: in use %s, after the hook is cleared %s, after a rebuild %s",
		      FilterInfo(failing).name, FilterInfo(cleared).name, FilterInfo(rebuilt).name);
	Line(line);
	Check(failing == ScalingFilter::Bilinear, "a filter made to fail is replaced by Bilinear");
	Check(cleared == ScalingFilter::Bilinear, "clearing the check hook does not bring a failed filter back in the same run of the output");
	Check(rebuilt == ScalingFilter::SharpBilinear, "after the output is built again the chosen filter is built again and is in use");
}

// The first use of a filter after the output was built again (its shaders went with the old device): the presents go on
// while the filter's shaders compile. Plan 7 measured about 14 frames, about 470 ms, without a present at NVIDIA Image
// Scaling's first use, when its shaders were compiled inside a present. Measured on the pacing trace: the longest time
// between the ends of two real presents, at most 100 ms (three source frames of the 30 fps pattern).
// Bug sweep 5's D3: by now the run's shader cache holds NIS's bytecode (the scaling bench and CheckOnStage compiled it), and a
// build from the cache takes a few ms, so a build moved back into a present would leave no gap either. The cache is off for this
// first use, so NIS compiles cold, as plan 7 measured; the time until it is in use is printed (the cold compile's).
void CheckFirstUseGap(OutputStage &stage)
{
	stage.setScalingTiming(false);
	stage.setScaling(Choice(ScalingFilter::Bilinear));
	stage.resize(1280, 720);
	stage.rebuild();
	PumpFor(1500);
	stage.setDisplayTiming(true); // clears the pacing trace
	PumpFor(300);
	// The folder is switched only while the shared compile worker is idle, as CheckGeneratorCache does, so that no build of
	// another part saves into it or misses it.
	const bool idle_before = GeneratorWarmIdleForCheck(30000);
	const std::wstring cache_folder = ShaderCacheFolder();
	SetShaderCacheFolder(std::wstring());
	ScalingChoice nis = Choice(ScalingFilter::Nis);
	nis.sharpness = kDefaultSharpnessNis;
	const ULONGLONG chosen_ms = GetTickCount64();
	stage.setScaling(nis);
	long long in_use_ms = -1;
	for (int waited = 0; waited < 1500; waited += 20) {
		PumpFor(20);
		if (in_use_ms < 0 && stage.stats().scaling_filter == ScalingFilter::Nis)
			in_use_ms = (long long)(GetTickCount64() - chosen_ms);
	}
	const std::vector<PaceRecord> trace = stage.paceTrace();
	stage.setDisplayTiming(false);
	const bool idle_after = GeneratorWarmIdleForCheck(30000);
	SetShaderCacheFolder(cache_folder);
	const StatsSnapshot s = stage.stats();
	uint64_t largest_ns = 0;
	uint64_t previous_ns = 0;
	size_t presents = 0;
	for (const PaceRecord &r : trace) {
		const uint64_t end_ns = r.presents[r.frames > 1 ? 1 : 0].present_end_ns;
		if (!end_ns)
			continue;
		if (previous_ns && end_ns > previous_ns)
			largest_ns = std::max(largest_ns, end_ns - previous_ns);
		previous_ns = end_ns;
		++presents;
	}
	char line[400];
	std::snprintf(line, sizeof(line),
		      "first use of NVIDIA Image Scaling after a rebuild of the output, with the shader cache off (a cold compile): %zu "
		      "real presents in 1.8 s, the longest time between two of them %.1f ms, in use %s, %lld ms after it was chosen "
		      "(-1: not within 1.5 s); the shared compile worker idle before and after (judged here): %s, %s",
		      presents, (double)largest_ns / 1e6, FilterInfo(s.scaling_filter).name, in_use_ms, idle_before ? "yes" : "no",
		      idle_after ? "yes" : "no");
	Line(line);
	Check(idle_before && idle_after && presents >= 30 && largest_ns <= 100'000'000ull,
	      "the first use of a filter after a rebuild, its shaders compiled cold, leaves no gap of more than 100 ms between two "
	      "presents (they are compiled ahead, not inside a present)");
	Check(s.scaling_filter == ScalingFilter::Nis, "once its shaders were compiled ahead, NVIDIA Image Scaling is in use");
}

} // namespace

void CheckScaling(OutputStage &stage, bool bench)
{
	if (bench)
		CheckScalingBench();
	else
		Line("the scaling filters' still frames on a device of their own are left out of this run");

	Line("scaling on the output stage");
	stage.setKeepAspect(true);
	CheckTimingSwitch(stage);
	stage.setScalingTiming(true); // the checks below judge the time
	for (const ScalingFilter f : kEnlarge)
		CheckOnStage(stage, f, Size{1280, 720});
	for (const ScalingFilter f : kShrink)
		CheckOnStage(stage, f, Size{320, 180});
	const StatsSnapshot s = stage.stats();
	char line[128];
	std::snprintf(line, sizeof(line), "scaling filters that failed to build on the output: mask 0x%x", s.scaling_failed);
	Line(line);
	Check(s.scaling_failed == 0, "no scaling filter failed to build on the output");
	CheckFailedFilterReturnsAfterRebuild(stage);
	CheckFirstUseGap(stage);
	stage.setScaling(ScalingChoice{});
	stage.setScalingTiming(false);
	stage.setKeepAspect(false);
	stage.resize(400, 300);
	PumpFor(300);
}

} // namespace yavcu
