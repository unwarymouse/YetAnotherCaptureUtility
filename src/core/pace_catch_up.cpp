// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/pace_catch_up.h"
#include <algorithm>

namespace yavcu {

uint64_t PaceLagNs(uint64_t pickup_ns, uint64_t wait_end_ns, uint64_t popped_ns, uint64_t acquired_ns)
{
	if (wait_end_ns <= pickup_ns)
		return 0;
	const uint64_t waited = wait_end_ns - pickup_ns;
	const uint64_t processing = acquired_ns > popped_ns ? acquired_ns - popped_ns : 0;
	return waited > processing ? waited - processing : 0;
}

bool PaceCatchUp::onFrame(uint64_t lag_ns, uint64_t now_ns)
{
	if (lag_ns >= kFarBehindNs) {
		behind_ = 0; // not part of a look either way
		return true;
	}
	if (looking_) {
		if (lag_ns < limit_ns_) {
			looking_ = false; // the skip held
		} else if (++looked_ >= kBehindFrames) {
			looking_ = false; // four lags in a row at the limit or above: the skip did not hold
			++wasted_;
			limit_ns_ = std::min(limit_ns_ + kLimitStepNs, kFarBehindNs);
		}
	}
	if (lag_ns < limit_ns_) {
		behind_ = 0;
		return false;
	}
	if (behind_ < kBehindFrames)
		++behind_;
	if (behind_ < kBehindFrames)
		return false;
	if (have_true_ && (now_ns < last_true_ns_ || now_ns - last_true_ns_ < kBehindIntervalNs))
		return false; // too soon after the last one: the lags stay remembered
	behind_ = 0;
	have_true_ = true;
	last_true_ns_ = now_ns;
	looking_ = true;
	looked_ = 0;
	return true;
}

void PaceCatchUp::reset()
{
	limit_ns_ = kBehindNs;
	behind_ = 0;
	have_true_ = false;
	last_true_ns_ = 0;
	looking_ = false;
	looked_ = 0;
}

} // namespace yavcu
