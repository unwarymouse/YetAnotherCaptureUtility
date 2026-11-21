// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_driver.h"
#include <cstdio>
#include <string>
#include "app/selftest_common.h"
#include "core/clock.h"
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

	// The windows call setDriverPresent from every poll: with no change it must not ask for a redraw, which would present the old
	// frame again. The swap chain's present count includes redraws (the stats' presented count does not), so it is the figure to
	// compare; where the presenter does not know it, the stats' count is used and the line says so.
	stage.setDriverPresent(false);
	PumpFor(300);
	const uint32_t count_before = stage.presentCountForCheck();
	const uint64_t stats_before = stage.stats().presented;
	const uint64_t span_start_ns = NowNs();
	for (int i = 0; i < 10; ++i) {
		stage.setDriverPresent(false);
		PumpFor(100);
	}
	// PumpFor rounds up to the tick clock (about 16 ms), so the span is a little over 1 s: the count is taken per second of it.
	const double span_s = (double)(NowNs() - span_start_ns) / 1e9;
	const uint32_t count_after = stage.presentCountForCheck();
	const uint64_t stats_after = stage.stats().presented;
	const bool count_known = count_before != 0 && count_after != 0;
	const uint64_t counted = count_known ? (uint64_t)(count_after - count_before) : stats_after - stats_before;
	const double repeated = (double)counted / span_s;
	char figures[160];
	std::snprintf(figures, sizeof(figures), "%llu presents in %.3f s, %.1f a second", (unsigned long long)counted, span_s, repeated);
	Line(std::string("driver presents off, setDriverPresent(false) called 10 times in 1 s: ") + figures + " (" +
	     (count_known ? "the swap chain's count, redraws included" : "the stats' count; the swap chain's count is unknown") + ")");
	Check(repeated >= 27 && repeated <= 33,
	      "driver presents off: repeated setDriverPresent(false) calls add no presents (27 to 33 in 1 s, the 30 fps pattern)");
}

} // namespace yavcu
