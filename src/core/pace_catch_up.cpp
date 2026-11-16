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

bool PaceCatchUp::onFrame(uint64_t lag_ns, uint64_t now_ns, PaceSkipReason *reason)
{
	PaceSkipReason why = onFrameLag(lag_ns, now_ns);
	const bool ready = displayReady(now_ns);
	if (why != PaceSkipReason::None) {
		noteSkip(now_ns, ready, false); // one skip, counted as the lag rule's
	} else if (ready) {
		why = PaceSkipReason::Display;
		noteSkip(now_ns, true, true);
	}
	if (reason)
		*reason = why;
	return why != PaceSkipReason::None;
}

PaceSkipReason PaceCatchUp::onFrameLag(uint64_t lag_ns, uint64_t now_ns)
{
	// The back-off is released with time: a step after kReleaseNs without a skip, and another after each further kReleaseNs.
	if (have_lag_skip_ && now_ns >= lag_skip_ns_ && now_ns - lag_skip_ns_ >= kReleaseNs &&
	    (limit_ns_ > kBehindNs || interval_ns_ > kBehindIntervalNs)) {
		limit_ns_ = limit_ns_ > kBehindNs + kLimitStepNs ? limit_ns_ - kLimitStepNs : kBehindNs;
		interval_ns_ = std::max(interval_ns_ / 2, kBehindIntervalNs);
		lag_skip_ns_ = now_ns;
	}
	if (lag_ns >= kFarBehindNs) {
		behind_ = 0; // not part of a look either way
		have_lag_skip_ = true;
		lag_skip_ns_ = now_ns;
		return PaceSkipReason::LagAtOnce;
	}
	if (looking_) {
		if (lag_ns < limit_ns_) {
			looking_ = false; // the skip held, as far as the four lags show (the longer look may judge it again)
			last_held_ = true;
		} else if (++looked_ >= kBehindFrames) {
			looking_ = false; // four lags in a row at the limit or above: the skip did not hold
			++wasted_;
			limit_ns_ = std::min(limit_ns_ + kLimitStepNs, kFarBehindNs);
		}
	}
	if (lag_ns < limit_ns_) {
		behind_ = 0;
		return PaceSkipReason::None;
	}
	if (behind_ < kBehindFrames)
		++behind_;
	if (behind_ < kBehindFrames)
		return PaceSkipReason::None;
	if (have_true_ && (now_ns < last_true_ns_ || now_ns - last_true_ns_ < interval_ns_))
		return PaceSkipReason::None; // too soon after the last one: the lags stay remembered
	// The longer look: a skip that held, followed by this one within the window (kRepeatWindowNs at the starting interval,
	// growing with it), did not hold after all.
	bool repeated = false;
	if (have_true_ && last_held_ && now_ns - last_true_ns_ < interval_ns_ / kBehindIntervalNs * kRepeatWindowNs) {
		repeated = true;
		++wasted_;
		++repeated_;
		interval_ns_ = std::min(interval_ns_ * 2, kMaxBehindIntervalNs);
	}
	behind_ = 0;
	have_true_ = true;
	last_true_ns_ = now_ns;
	have_lag_skip_ = true;
	lag_skip_ns_ = now_ns;
	last_held_ = false;
	looking_ = true;
	looked_ = 0;
	if (repeated)
		limit_ns_ = std::min(limit_ns_ + kLimitStepNs, kFarBehindNs); // for the frames after this skip
	return PaceSkipReason::LagSteady;
}

bool PaceCatchUp::displayReady(uint64_t now_ns) const
{
	if (!period_ns_ || legs_high_ < kBehindFrames || displayOff(now_ns))
		return false;
	return !have_display_true_ || (now_ns >= last_display_true_ns_ && now_ns - last_display_true_ns_ >= kBehindIntervalNs);
}

void PaceCatchUp::noteSkip(uint64_t now_ns, bool display_rule, bool look)
{
	floor_ns_ = now_ns;
	legs_high_ = 0;
	if (display_rule) {
		have_display_true_ = true;
		last_display_true_ns_ = now_ns;
	}
	if (look) {
		display_looking_ = true;
		display_looked_ = 0;
	}
}

void PaceCatchUp::setRefreshPeriod(uint64_t period_ns)
{
	period_ns_ = period_ns;
}

uint64_t PaceCatchUp::displayLimitNs() const
{
	return period_ns_ ? period_ns_ * kDisplayLegsTimes2 / 2 : 0;
}

void PaceCatchUp::onDisplayLeg(uint64_t leg_ns, uint64_t present_end_ns, uint64_t period_ns, bool from_pair)
{
	setRefreshPeriod(period_ns);
	if (!period_ns_ || !from_pair || present_end_ns < floor_ns_)
		return; // no period, a present without a wait before it, or one from before the last skip: it says nothing
	if (display_looking_) {
		if (leg_ns < displayLimitNs()) {
			display_looking_ = false; // the skip held
		} else if (++display_looked_ >= kBehindFrames) {
			display_looking_ = false; // the first four legs after the skip are all still high: it did not hold
			++display_wasted_; // off for kDisplayOffNs: a refresh without a present may not drain it at all
			have_off_ = true;
			off_since_ns_ = present_end_ns;
		}
	}
	if (leg_ns < displayLimitNs())
		legs_high_ = 0;
	else if (legs_high_ < kBehindFrames)
		++legs_high_;
}

uint64_t PaceCatchUp::DisplayOffRemainingNs(uint64_t off_since_ns, uint64_t now_ns)
{
	if (!off_since_ns)
		return 0;
	if (now_ns < off_since_ns)
		return kDisplayOffNs; // time going backwards: still off
	const uint64_t elapsed = now_ns - off_since_ns;
	return elapsed < kDisplayOffNs ? kDisplayOffNs - elapsed : 0;
}

void PaceCatchUp::reset()
{
	limit_ns_ = kBehindNs;
	behind_ = 0;
	have_true_ = false;
	last_true_ns_ = 0;
	looking_ = false;
	looked_ = 0;
	last_held_ = false;
	interval_ns_ = kBehindIntervalNs;
	have_lag_skip_ = false;
	lag_skip_ns_ = 0;
	legs_high_ = 0;
	have_display_true_ = false;
	last_display_true_ns_ = 0;
	floor_ns_ = 0;
	display_looking_ = false;
	display_looked_ = 0;
}

} // namespace yavcu
