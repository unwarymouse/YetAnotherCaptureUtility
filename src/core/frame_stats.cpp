// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/frame_stats.h"
#include <algorithm>
#include <cmath>

namespace yavcu {

void FrameStats::Samples::add(double value)
{
	values_[next_] = value;
	next_ = (next_ + 1) % kSamples;
	if (count_ < kSamples)
		++count_;
}

double FrameStats::Samples::mean() const
{
	if (!count_)
		return 0.0;
	double sum = 0.0;
	for (std::size_t i = 0; i < count_; ++i)
		sum += values_[i];
	return sum / (double)count_;
}

void FrameStats::push(uint64_t present_ns, uint64_t delay_ns, bool real)
{
	present_[next_] = present_ns;
	delay_[next_] = delay_ns;
	real_[next_] = real;
	next_ = (next_ + 1) % kWindow;
	if (count_ < kWindow)
		++count_;
}

void FrameStats::onPresent(uint64_t pickup_ns, uint64_t present_ns)
{
	push(present_ns, present_ns >= pickup_ns ? present_ns - pickup_ns : 0, true);
	++presented_;
	if (last_generated_ns_ && present_ns >= last_generated_ns_ && present_ns - last_generated_ns_ < kGroupGapNs)
		added_.add((double)(present_ns - last_generated_ns_) / 1e6);
	last_generated_ns_ = 0;
}

void FrameStats::onGeneratedPresent(uint64_t present_ns, double generate_ms)
{
	push(present_ns, 0, false);
	++generated_;
	last_generated_ns_ = present_ns;
	generate_.add(generate_ms);
}

void FrameStats::onDropped(uint64_t count)
{
	dropped_ += count;
}

void FrameStats::onDisplayed(uint64_t display_ns)
{
	if (displayed_count_) {
		const std::size_t last = (displayed_next_ + kWindow - 1) % kWindow;
		if (display_ns <= displayed_[last])
			return;
	}
	displayed_[displayed_next_] = display_ns;
	displayed_next_ = (displayed_next_ + 1) % kWindow;
	if (displayed_count_ < kWindow)
		++displayed_count_;
}

StatsSnapshot FrameStats::snapshot(uint64_t now_ns) const
{
	StatsSnapshot s;
	s.presented = presented_;
	s.dropped = dropped_;
	s.generated = generated_;
	s.added_delay_ms = added_.mean();
	s.generate_ms = generate_.mean();
	if (displayed_count_ >= 2) {
		const std::size_t first = (displayed_next_ + kWindow - displayed_count_) % kWindow;
		double sum = 0.0, sq = 0.0;
		for (std::size_t i = 1; i < displayed_count_; ++i) {
			const double ms = (double)(displayed_[(first + i) % kWindow] - displayed_[(first + i - 1) % kWindow]) / 1e6;
			sum += ms;
			sq += ms * ms;
		}
		const double n = (double)(displayed_count_ - 1);
		s.display_interval_ms = sum / n;
		if (displayed_count_ >= 3) {
			const double variance = sq / n - s.display_interval_ms * s.display_interval_ms;
			s.display_jitter_ms = variance > 0.0 ? std::sqrt(variance) : 0.0;
		}
	}
	if (!count_)
		return s;

	const std::size_t first = (next_ + kWindow - count_) % kWindow;
	uint64_t prev = 0;
	double delay_sum = 0.0;
	std::size_t real_count = 0;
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
		if (real_[k]) {
			delay_sum += (double)delay_[k] / 1e6;
			++real_count;
		}
		if (t <= now_ns && now_ns - t <= 1'000'000'000ull) {
			if (!recent)
				recent_oldest = t;
			recent_newest = t;
			++recent;
		}
	}
	s.last_present_ns = prev;
	s.delay_ms = real_count ? delay_sum / (double)real_count : 0.0;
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
