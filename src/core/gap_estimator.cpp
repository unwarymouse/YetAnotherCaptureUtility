// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/gap_estimator.h"
#include <algorithm>

namespace yavcu {
namespace {

constexpr uint64_t kInterruptionNs = 250'000'000ull; // above this a delta is an interruption
constexpr uint64_t kInterruptionIntervals = 10;      // ... and above this many intervals

} // namespace

void GapEstimator::reset(uint64_t nominal_interval_ns)
{
	nominal_ = nominal_interval_ns;
	have_prev_ = false;
	prev_ = 0;
	restartLearning();
}

void GapEstimator::restartLearning()
{
	history_count_ = 0;
	history_next_ = 0;
	seen_ = 0;
}

uint64_t GapEstimator::interval() const
{
	if (nominal_)
		return nominal_;
	if (!history_count_)
		return 0;
	std::array<uint64_t, kHistory> sorted = history_;
	const auto middle = sorted.begin() + (std::ptrdiff_t)(history_count_ / 2);
	std::nth_element(sorted.begin(), middle, sorted.begin() + (std::ptrdiff_t)history_count_);
	return *middle;
}

uint64_t GapEstimator::onFrame(uint64_t timestamp_ns)
{
	if (!have_prev_) {
		prev_ = timestamp_ns;
		have_prev_ = true;
		return 0;
	}
	if (timestamp_ns == prev_)
		return 0; // repeated
	if (timestamp_ns < prev_) {
		prev_ = timestamp_ns; // the clock went back: measure from here, after learning again
		restartLearning();
		return 0;
	}
	const uint64_t delta = timestamp_ns - prev_;
	prev_ = timestamp_ns;

	const uint64_t current = interval();
	if (delta > kInterruptionNs || (current && delta > current * kInterruptionIntervals)) {
		restartLearning();
		return 0;
	}

	const bool learned = seen_ >= kLearnDeltas && current != 0;
	history_[history_next_] = delta;
	history_next_ = (history_next_ + 1) % kHistory;
	if (history_count_ < kHistory)
		++history_count_;
	++seen_;

	if (!learned || delta * 2 < current * 3)
		return 0;
	return (delta + current / 2) / current - 1; // round(delta / interval) - 1
}

} // namespace yavcu
