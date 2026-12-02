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

double FrameStats::Samples::median() const
{
	if (!count_)
		return 0.0;
	std::array<double, kSamples> sorted = values_;
	std::sort(sorted.begin(), sorted.begin() + (std::ptrdiff_t)count_);
	return sorted[count_ / 2];
}

double FrameStats::Samples::largest() const
{
	if (!count_)
		return 0.0;
	return *std::max_element(values_.begin(), values_.begin() + (std::ptrdiff_t)count_);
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
	last_frame_ns_ = present_ns;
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

void FrameStats::onLimited(uint64_t count)
{
	limited_ += count;
}

void FrameStats::onPaceTimeout()
{
	++pace_timeouts_;
}

void FrameStats::setCatchUp(uint64_t wasted_skips, uint64_t limit_ns)
{
	generation_skips_wasted_ = wasted_skips;
	catch_up_limit_ns_ = limit_ns;
}

void FrameStats::setCatchUpRepeated(uint64_t repeated)
{
	generation_skips_repeated_ = repeated;
}

void FrameStats::onGenerationSkip(bool by_display_rule)
{
	++generation_skips_;
	if (by_display_rule)
		++generation_skips_display_;
}

void FrameStats::setDisplayCatchUp(uint64_t wasted_skips, uint64_t limit_ns, uint64_t off_since_ns)
{
	catch_up_display_off_since_ns_ = off_since_ns;
	generation_skips_display_wasted_ = wasted_skips;
	catch_up_display_limit_ns_ = limit_ns;
}

void FrameStats::onDisplayed(uint32_t present_count, uint64_t display_ns, uint64_t pickup_ns)
{
	Display &d = display_;
	if (d.have_last && present_count == d.last_count)
		return;
	if (d.have_last && present_count > d.last_count) {
		const uint32_t step = present_count - d.last_count;
		if (step > 1) {
			d.missed += step - 1;
		} else if (display_ns > d.last_ns) {
			const double ms = (double)(display_ns - d.last_ns) / 1e6;
			++d.intervals;
			d.interval_sum += ms;
			d.interval_sq += ms * ms;
		}
	}
	d.have_last = true;
	d.last_count = present_count;
	d.last_ns = display_ns;
	++d.displayed;
	if (pickup_ns && display_ns >= pickup_ns) {
		++d.delays;
		d.delay_sum += (double)(display_ns - pickup_ns) / 1e6;
	}
}

void FrameStats::restartDisplay()
{
	display_ = Display();
	adaptive_delay_sum_ms_ = 0.0; // the mean D covers the same presents as the display figures
	adaptive_delay_count_ = 0;
}

void FrameStats::forgetLastDisplayed()
{
	display_.have_last = false;
}

void FrameStats::onScalingUsed(ScalingFilter used, bool fell_back)
{
	scaling_used_ = used;
	scaling_fell_back_ = fell_back;
}

void FrameStats::onScalingTime(ScalingFilter filter, double gpu_ms)
{
	if (filter != scaling_timed_filter_ || scaling_timed_ == 0) {
		scaling_ms_ = Samples{};
		scaling_timed_ = 0;
		scaling_timed_filter_ = filter;
	}
	scaling_ms_.add(gpu_ms);
	++scaling_timed_;
}

void FrameStats::restartScalingTime()
{
	scaling_ms_ = Samples{};
	scaling_timed_ = 0;
}

void FrameStats::onScalingFailed(ScalingFilter filter)
{
	scaling_failed_ |= ScalingBit(filter);
}

void FrameStats::onRepeatFigures(const BlockDiffFigures &figures)
{
	if (figures.blocks == 0)
		return;
	++repeat_compared_;
	const size_t bin = (size_t)RepeatBin(figures.largest);
	if (IsRepeat(figures))
		++repeat_bins_[bin];
	else
		++new_bins_[bin];
}

void FrameStats::restartRepeatFigures()
{
	repeat_compared_ = 0;
	repeat_bins_ = {};
	new_bins_ = {};
}

void FrameStats::onAdaptivePicture(bool repeat, uint64_t arrival_ns)
{
	++presented_;
	if (arrival_ns)
		last_frame_ns_ = arrival_ns;
	if (repeat)
		++adaptive_repeats_;
	else
		++adaptive_new_;
}

void FrameStats::onAdaptivePresent(uint64_t present_ns, uint64_t pickup_ns, bool made, bool new_picture, uint64_t delay_ns)
{
	adaptive_ = true;
	push(present_ns, present_ns >= pickup_ns ? present_ns - pickup_ns : 0, true);
	if (made)
		++generated_;
	if (new_picture) {
		shown_[shown_next_] = present_ns;
		shown_next_ = (shown_next_ + 1) % kWindow;
		if (shown_count_ < kWindow)
			++shown_count_;
	}
	adaptive_delay_sum_ms_ += (double)delay_ns / 1e6;
	++adaptive_delay_count_;
}

void FrameStats::onGeneratorTime(double gpu_ms, bool new_pair)
{
	generator_.add(gpu_ms);
	++generator_timed_;
	if (new_pair) {
		generator_new_pair_.add(gpu_ms);
		++generator_new_pair_timed_;
	}
}

void FrameStats::restartGeneratorTime()
{
	generator_ = Samples{};
	generator_timed_ = 0;
	generator_new_pair_ = Samples{};
	generator_new_pair_timed_ = 0;
}

void FrameStats::setAdaptiveFigures(double real_fps, uint64_t delay_ns, bool generating, uint64_t hitches)
{
	adaptive_ = true;
	adaptive_real_fps_ = real_fps;
	adaptive_delay_ns_ = delay_ns;
	adaptive_generating_ = generating;
	adaptive_hitches_ = hitches;
}

void FrameStats::setAdaptiveTarget(double target_fps, bool held)
{
	adaptive_target_fps_ = target_fps;
	adaptive_held_ = held;
}

void FrameStats::restartAdaptive()
{
	adaptive_ = false;
	adaptive_real_fps_ = 0.0;
	adaptive_delay_ns_ = 0;
	adaptive_generating_ = false;
	adaptive_hitches_ = 0;
	adaptive_target_fps_ = 0.0;
	adaptive_held_ = false;
	adaptive_repeats_ = 0;
	adaptive_new_ = 0;
	adaptive_delay_sum_ms_ = 0.0;
	adaptive_delay_count_ = 0;
	shown_count_ = 0;
	shown_next_ = 0;
	restartGeneratorTime();
}

StatsSnapshot FrameStats::snapshot(uint64_t now_ns) const
{
	StatsSnapshot s;
	s.presented = presented_;
	s.last_frame_ns = last_frame_ns_;
	s.dropped = dropped_;
	s.limited = limited_;
	s.generated = generated_;
	s.added_delay_ms = added_.mean();
	s.generate_ms = generate_.mean();
	s.displayed = display_.displayed;
	s.display_missed = display_.missed;
	s.pace_timeouts = pace_timeouts_;
	s.generation_skips = generation_skips_;
	s.generation_skips_wasted = generation_skips_wasted_;
	s.generation_skips_repeated = generation_skips_repeated_;
	s.generation_skips_display = generation_skips_display_;
	s.generation_skips_display_wasted = generation_skips_display_wasted_;
	s.catch_up_display_limit_ns = catch_up_display_limit_ns_;
	s.catch_up_display_off_since_ns = catch_up_display_off_since_ns_;
	s.catch_up_limit_ns = catch_up_limit_ns_;
	if (display_.delays)
		s.display_delay_ms = display_.delay_sum / (double)display_.delays;
	if (display_.intervals) {
		const double n = (double)display_.intervals;
		s.display_interval_ms = display_.interval_sum / n;
		if (display_.intervals >= 2) {
			const double variance = display_.interval_sq / n - s.display_interval_ms * s.display_interval_ms;
			s.display_jitter_ms = variance > 0.0 ? std::sqrt(variance) : 0.0;
		}
	}
	s.scaling_filter = scaling_used_;
	s.scaling_fell_back = scaling_fell_back_;
	const bool timed_in_use = scaling_timed_filter_ == scaling_used_;
	s.scaling_ms = timed_in_use ? scaling_ms_.mean() : 0.0;
	s.scaling_timed = timed_in_use ? scaling_timed_ : 0;
	s.scaling_failed = scaling_failed_;
	s.repeat_compared = repeat_compared_;
	s.repeat_bins = repeat_bins_;
	s.new_bins = new_bins_;
	s.adaptive = adaptive_;
	s.adaptive_real_fps = adaptive_real_fps_;
	s.adaptive_delay_ms = (double)adaptive_delay_ns_ / 1e6;
	s.adaptive_delay_mean_ms = adaptive_delay_count_ ? adaptive_delay_sum_ms_ / (double)adaptive_delay_count_ : 0.0;
	s.adaptive_generating = adaptive_generating_;
	s.adaptive_hitches = adaptive_hitches_;
	s.adaptive_target_fps = adaptive_target_fps_;
	s.adaptive_held = adaptive_held_;
	s.adaptive_repeats = adaptive_repeats_;
	s.adaptive_new_frames = adaptive_new_;
	s.generator_ms = generator_.mean();
	s.generator_timed = generator_timed_;
	s.generator_new_pair_median_ms = generator_new_pair_.median();
	s.generator_new_pair_max_ms = generator_new_pair_.largest();
	s.generator_new_pair_timed = generator_new_pair_timed_;
	{
		// The rate shown: the presents of a new picture in the last second, measured as fps is.
		std::size_t recent = 0;
		uint64_t oldest = 0, newest = 0;
		const std::size_t first = (shown_next_ + kWindow - shown_count_) % kWindow;
		for (std::size_t i = 0; i < shown_count_; ++i) {
			const uint64_t t = shown_[(first + i) % kWindow];
			if (t <= now_ns && now_ns - t <= 1'000'000'000ull) {
				if (!recent)
					oldest = t;
				newest = t;
				++recent;
			}
		}
		if (recent >= 3 && newest > oldest)
			s.adaptive_shown_fps = (double)(recent - 1) * 1e9 / (double)(newest - oldest);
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
