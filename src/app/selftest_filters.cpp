// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_filters.h"
#include <cstdio>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/filter_rules.h"
#include "core/frame_message.h"
#include "core/frame_stats.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/output_stage.h"

namespace yavcu::selftest {

namespace {

// The mean graphics-card time per frame since the totals `frames` and `total_ns` were taken; *timed gets the frames counted.
double MeanSince(Engine &engine, uint64_t frames, uint64_t total_ns, uint64_t *timed)
{
	uint64_t frames_now = 0, total_now = 0;
	engine.filterTimingTotals(&frames_now, &total_now);
	*timed = frames_now - frames;
	return *timed ? (double)(total_now - total_ns) / (double)*timed / 1e6 : 0.0;
}

} // namespace

void CheckFilterChain(Engine &engine, OutputStage &stage)
{
	char line[640];
	FrameTap &tap = engine.tap();
	const uint64_t color = engine.addFilter(FilterKind::Video, "color_filter_v2");
	const uint64_t sharpen = engine.addFilter(FilterKind::Video, "sharpness_filter_v2");
	const uint64_t crop = engine.addFilter(FilterKind::Video, "crop_filter");
	Check(color && sharpen && crop, "Color Correction, Sharpen and Crop/Pad are added to the 30 fps pattern");
	if (color && sharpen && crop) {
		Check(engine.changeFilterSettings(color, "{\"gamma\":0.4}"), "Color Correction takes gamma 0.4");
		engine.setFilterTiming(true);
		PumpFor(500);
		const uint64_t handoffs_before = tap.handoffs();
		const IFrameSource::SourceLoss loss_before = tap.loss();
		const StatsSnapshot before = stage.stats();
		uint64_t frames_before = 0, ns_before = 0;
		engine.filterTimingTotals(&frames_before, &ns_before);
		PumpFor(3000);
		const uint64_t handoffs = tap.handoffs() - handoffs_before;
		const IFrameSource::SourceLoss loss_after = tap.loss();
		const StatsSnapshot after = stage.stats();
		uint64_t timed = 0;
		const double filters_ms = MeanSince(engine, frames_before, ns_before, &timed);
		const uint64_t presented = after.presented - before.presented;
		const uint64_t dropped = after.dropped - before.dropped;
		const uint64_t limited = after.limited - before.limited;
		const uint64_t skipped = loss_after.skipped - loss_before.skipped;
		const uint64_t sum = presented + dropped + limited;
		std::snprintf(line, sizeof(line),
			      "three video filters (Color Correction with gamma 0.4, Sharpen, Crop/Pad) on the 30 fps pattern, 3 s: %llu "
			      "frames handed off, %llu presented, %llu dropped, %llu held back, %llu skipped by the tap; drawing the "
			      "capture with its filters took %.3f ms per frame on the graphics card (%llu frames timed)",
			      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)dropped,
			      (unsigned long long)limited, (unsigned long long)skipped, filters_ms, (unsigned long long)timed);
		Line(line);
		Check(handoffs >= 80 && handoffs <= 100, "with three video filters about 90 frames are handed off in 3 seconds");
		Check(sum + 2 >= handoffs && sum <= handoffs + 2,
		      "with three video filters, presented + dropped + held back equal the frames handed off (within 2)");
		Check(skipped == 0, "the frame tap skips no frame with three video filters");
		// The timer counts the graphics thread's draws of the capture (about 120 a second, 360 in the 3 s), not the pattern's
		// 30 frames a second; half of them is the floor.
		Check(timed >= 180, "the graphics-card time of the filters is measured on at least 180 draws");

		// The same drawing without the filters, for comparison (printed, not judged).
		engine.removeFilter(color);
		engine.removeFilter(sharpen);
		engine.removeFilter(crop);
		PumpFor(300);
		engine.filterTimingTotals(&frames_before, &ns_before);
		PumpFor(1500);
		uint64_t bare_timed = 0;
		const double bare_ms = MeanSince(engine, frames_before, ns_before, &bare_timed);
		std::snprintf(line, sizeof(line),
			      "without the filters drawing the capture took %.3f ms per frame on the graphics card (%llu frames timed); "
			      "the three filters added about %.3f ms",
			      bare_ms, (unsigned long long)bare_timed, filters_ms - bare_ms);
		Line(line);
		engine.setFilterTiming(false);
	} else {
		for (const uint64_t id : {color, sharpen, crop})
			if (id)
				engine.removeFilter(id);
	}
	Check(engine.sourceFilterNamesForCheck() == std::vector<std::string>({"YAVCU frame tap"}),
	      "afterwards only the frame tap is on the pattern");
}

} // namespace yavcu::selftest
