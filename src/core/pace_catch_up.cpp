// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/pace_catch_up.h"

namespace yavcu {

uint64_t PaceLagNs(uint64_t pickup_ns, uint64_t wait_end_ns, uint64_t popped_ns, uint64_t acquired_ns)
{
	if (wait_end_ns <= pickup_ns)
		return 0;
	const uint64_t waited = wait_end_ns - pickup_ns;
	const uint64_t processing = acquired_ns > popped_ns ? acquired_ns - popped_ns : 0;
	return waited > processing ? waited - processing : 0;
}

bool PaceCatchUp::onFrame(uint64_t lag_ns)
{
	if (lag_ns >= kFarBehindNs) {
		behind_ = 0;
		return true;
	}
	if (lag_ns < kBehindNs) {
		behind_ = 0;
		return false;
	}
	if (++behind_ >= kBehindFrames) {
		behind_ = 0;
		return true;
	}
	return false;
}

void PaceCatchUp::reset()
{
	behind_ = 0;
}

} // namespace yavcu
