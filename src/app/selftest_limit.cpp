// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_limit.h"
#include <cmath>
#include <cstdio>
#include <vector>
#include "app/selftest_common.h"
#include "core/clock.h"
#include "core/frame_message.h"
#include "core/frame_stats.h"
#include "engine/frame_tap.h"
#include "output/output_stage.h"

namespace yavcu::selftest {

void CheckFrameRateLimit(OutputStage &stage, FrameTap &tap)
{
	char line[512];
	stage.setFrameRateLimit(10);
	PumpFor(500); // the limit applies from the next frame
	const uint64_t handoffs_before = tap.handoffs();
	const IFrameSource::SourceLoss loss_before = tap.loss();
	const StatsSnapshot before = stage.stats();
	// The stage's own jitter figure covers the last 256 presents, most of them from before the limit, so the spacing is taken
	// here from the present times seen while the limit has been on.
	std::vector<double> present_ms;
	uint64_t last_seen = before.last_present_ns;
	for (const uint64_t end_ns = NowNs() + 3'000'000'000ull; NowNs() < end_ns;) {
		PumpFor(4);
		const uint64_t t = stage.stats().last_present_ns;
		if (t != last_seen) {
			last_seen = t;
			present_ms.push_back((double)t / 1e6);
		}
	}
	const StatsSnapshot after = stage.stats();
	const uint64_t handoffs = tap.handoffs() - handoffs_before;
	const IFrameSource::SourceLoss loss_after = tap.loss();
	double gap_sum = 0.0, gap_sq = 0.0, gap_min = 0.0, gap_max = 0.0;
	for (std::size_t i = 1; i < present_ms.size(); ++i) {
		const double gap = present_ms[i] - present_ms[i - 1];
		gap_sum += gap;
		gap_sq += gap * gap;
		gap_min = i == 1 || gap < gap_min ? gap : gap_min;
		gap_max = i == 1 || gap > gap_max ? gap : gap_max;
	}
	const std::size_t gaps = present_ms.size() > 1 ? present_ms.size() - 1 : 0;
	const double gap_mean = gaps ? gap_sum / (double)gaps : 0.0;
	const double gap_var = gaps ? gap_sq / (double)gaps - gap_mean * gap_mean : 0.0;
	const double gap_jitter_ms = gap_var > 0.0 ? std::sqrt(gap_var) : 0.0;
	const uint64_t presented = after.presented - before.presented;
	const uint64_t limited = after.limited - before.limited;
	const uint64_t dropped = after.dropped - before.dropped;
	std::snprintf(line, sizeof(line),
		      "frame rate limit 10 on the 30 fps pattern, 3 s: %llu presented, %llu held back, %llu dropped, %.1f fps, "
		      "%zu intervals between the presents, mean %.1f ms, jitter %.2f ms (the stage's own figure, over its last 256 presents: "
		      "%.2f ms), smallest %.1f ms, largest %.1f ms",
		      (unsigned long long)presented, (unsigned long long)limited, (unsigned long long)dropped, after.fps,
		      gaps, gap_mean, gap_jitter_ms, after.jitter_ms, gap_min, gap_max);
	Line(line);
	const uint64_t skipped = loss_after.skipped - loss_before.skipped;
	const uint64_t upstream_gaps = loss_after.upstream_gaps - loss_before.upstream_gaps;
	std::snprintf(line, sizeof(line),
		      "frame rate limit 10, 3 s: %llu frames handed off by the tap, %llu presented + %llu held back + %llu dropped = %llu; "
		      "%llu skipped by the tap, %llu upstream gaps",
		      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)limited,
		      (unsigned long long)dropped, (unsigned long long)(presented + limited + dropped), (unsigned long long)skipped,
		      (unsigned long long)upstream_gaps);
	Line(line);
	Check(presented >= 27 && presented <= 33, "a limit of 10 presents 9 to 11 frames a second (27 to 33 in 3 s)");
	Check(limited >= 50, "the frames the limit holds back are counted as held back (at least 50 in 3 s)");
	Check(dropped <= 1, "the limit drops no frame at the output (at most 1 in 3 s)");
	Check(after.fps >= 9.0 && after.fps <= 11.0, "the output's rate reads 9 to 11 fps with a limit of 10");
	Check(gaps >= 25 && gap_jitter_ms <= 17.0, "the presents are evenly spaced (jitter at most one 60 Hz refresh, 17 ms)");
	Check(gaps >= 25 && gap_min >= 83.0 && gap_max <= 117.0,
	      "every gap between presents is within one 60 Hz refresh of 100 ms (83 to 117 ms)");
	Check(presented + limited + dropped + 2 >= handoffs && presented + limited + dropped <= handoffs + 2,
	      "the frames presented, held back and dropped match the frames the tap handed off (within 2 at the period's edges)");
	Check(skipped == 0 && upstream_gaps == 0, "no frame is lost to the source with the limit on (none skipped, no upstream gap)");

	for (const int limit : {30, 60}) {
		stage.setFrameRateLimit(limit);
		PumpFor(500);
		const uint64_t handoffs_a = tap.handoffs();
		const StatsSnapshot a = stage.stats();
		PumpFor(2000);
		const StatsSnapshot b = stage.stats();
		const uint64_t handoffs_b = tap.handoffs() - handoffs_a;
		const uint64_t sum = (b.presented - a.presented) + (b.limited - a.limited) + (b.dropped - a.dropped);
		std::snprintf(line, sizeof(line),
			      "frame rate limit %d on the 30 fps pattern, 2 s: %llu presented, %llu held back, %llu dropped, %llu handed off by "
			      "the tap",
			      limit, (unsigned long long)(b.presented - a.presented), (unsigned long long)(b.limited - a.limited),
			      (unsigned long long)(b.dropped - a.dropped), (unsigned long long)handoffs_b);
		Line(line);
		std::snprintf(line, sizeof(line),
			      "the frames presented, held back and dropped at a limit of %d match the frames the tap handed off (within 2)", limit);
		Check(sum + 2 >= handoffs_b && sum <= handoffs_b + 2, line);
		std::snprintf(line, sizeof(line), "a limit of %d presents every frame of a 30 fps capture (at least 55 in 2 s, none held back)",
			      limit);
		Check(b.presented - a.presented >= 55 && b.limited == a.limited, line);
	}
	stage.setFrameRateLimit(0);
	PumpFor(500);
}

} // namespace yavcu::selftest
