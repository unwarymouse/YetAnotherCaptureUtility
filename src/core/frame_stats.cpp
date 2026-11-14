// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/frame_stats.h"
#include <algorithm>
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
	std::size_t recent = 0; // presents in the last second
	uint64_t recent_oldest = 0;
	uint64_t recent_newest = 0;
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
		if (t <= now_ns && now_ns - t <= 1'000'000'000ull) {
			if (!recent)
				recent_oldest = t;
			recent_newest = t;
			++recent;
		}
	}
	s.last_present_ns = prev;
	s.delay_ms = delay_sum / (double)count_;
	// Intervals per second between the presents of the last second: a steady rate reads exactly, and
	// it does not saturate at the window size. At least three presents, so two close together after
	// a pause are not a rate, and 0 once the newest is older than twice their mean interval (at least
	// 250 ms), so a stopped stream reads 0 soon instead of its old rate for up to a second.
	if (recent >= 3 && recent_newest > recent_oldest) {
		const uint64_t mean_interval = (recent_newest - recent_oldest) / (recent - 1);
		const uint64_t stale_after = std::max<uint64_t>(2 * mean_interval, 250'000'000ull);
		if (now_ns - recent_newest <= stale_after)
			s.fps = (double)(recent - 1) * 1e9 / (double)(recent_newest - recent_oldest);
	}
	if (intervals >= 2) {
		const double mean = interval_sum / (double)intervals;
		const double variance = interval_sq / (double)intervals - mean * mean;
		s.jitter_ms = variance > 0.0 ? std::sqrt(variance) : 0.0;
	}
	return s;
}

} // namespace yavcu
