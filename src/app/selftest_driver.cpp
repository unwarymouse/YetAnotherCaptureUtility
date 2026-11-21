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
