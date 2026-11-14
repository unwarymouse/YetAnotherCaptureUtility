// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/frame_stats.h"
#include <cmath>

namespace yavcu {

void FrameStats::onPresent(uint64_t pickup_ns, uint64_t present_ns)
{
	present_[next_] = present_ns;
	delay_[next_] = present_ns >= pickup_ns ? present_ns - pickup_ns : 0;
	next_ = (next_ + 1) % kWindow;
	if (count_ < kWindow)
		++count_;
	++presented_;
}

void FrameStats::onDropped(uint64_t count)
{
	dropped_ += count;
}

StatsSnapshot FrameStats::snapshot(uint64_t now_ns) const
{
	StatsSnapshot s;
	s.presented = presented_;
	s.dropped = dropped_;
	if (!count_)
		return s;

	const std::size_t first = (next_ + kWindow - count_) % kWindow;
	uint64_t prev = 0;
	double delay_sum = 0.0;
	double interval_sum = 0.0;
	double interval_sq = 0.0;
	std::size_t intervals = 0;
	std::size_t recent = 0;
	for (std::size_t i = 0; i < count_; ++i) {
		const std::size_t k = (first + i) % kWindow;
		const uint64_t t = present_[k];
		if (i) {
			const double ms = (double)(t - prev) / 1e6;
			interval_sum += ms;
			interval_sq += ms * ms;
			++intervals;
		}
		prev = t;
		delay_sum += (double)delay_[k] / 1e6;
		if (t <= now_ns && now_ns - t <= 1'000'000'000ull)
			++recent;
	}
	s.last_present_ns = prev;
	s.delay_ms = delay_sum / (double)count_;
	s.fps = (double)recent;
	if (intervals >= 2) {
		const double mean = interval_sum / (double)intervals;
		const double variance = interval_sq / (double)intervals - mean * mean;
		s.jitter_ms = variance > 0.0 ? std::sqrt(variance) : 0.0;
	}
	return s;
}

} // namespace yavcu
