// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/adaptive.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace yavcu {

namespace {

bool KnownRate(double value)
{
	return std::isfinite(value) && value > 0.0;
}

// `from` moved toward `to` by at most `step`.
int64_t Toward(int64_t from, int64_t to, int64_t step)
{
	return from < to ? std::min(to, from + step) : std::max(to, from - step);
}

void SetReal(AdaptiveShow *show, uint64_t id, int64_t capture)
{
	show->kind = AdaptiveKind::Real;
	show->a = id;
	show->b = id;
	show->t = 0.0;
	show->moment_ns = (uint64_t)capture;
	show->a_capture_ns = (uint64_t)capture;
	show->b_capture_ns = (uint64_t)capture;
}

} // namespace

uint32_t BlockThreshold(double threshold_levels)
{
	if (!(threshold_levels > 0.0)) // also not a number
		return 0;
	return (uint32_t)std::floor(std::min(threshold_levels, 255.0) * (double)kBlockPixels);
}

bool IsRepeat(const BlockDiffFigures &figures, double threshold_levels)
{
	return figures.blocks > 0 && figures.largest <= BlockThreshold(threshold_levels);
}

int RepeatBin(uint32_t largest)
{
	// The bins' upper ends as block figures: 0.25, 0.5, 1, 2, 4, 8, 16 and 32 levels times 64 pixels.
	static const uint32_t kEnds[kRepeatBins - 2] = {16, 32, 64, 128, 256, 512, 1024, 2048};
	if (largest == 0)
		return 0;
	for (int i = 0; i < kRepeatBins - 2; ++i)
		if (largest <= kEnds[i])
			return i + 1;
	return kRepeatBins - 1;
}

const char *RepeatBinName(int bin)
{
	static const char *const kNames[kRepeatBins] = {"0", "<=0.25", "<=0.5", "<=1", "<=2", "<=4", "<=8", "<=16", "<=32", ">32"};
	return kNames[std::clamp(bin, 0, kRepeatBins - 1)];
}

bool ValidTargetFps(int target_fps)
{
	return target_fps == 0 || (target_fps >= kTargetFpsMin && target_fps <= kTargetFpsMax);
}

double EffectiveTargetFps(int target_fps, double monitor_hz)
{
	const bool monitor_known = KnownRate(monitor_hz);
	if (!ValidTargetFps(target_fps) || target_fps == 0)
		return monitor_known ? monitor_hz : 0.0;
	return monitor_known ? std::min((double)target_fps, monitor_hz) : (double)target_fps;
}

void MultipliedTarget::reset()
{
	*this = MultipliedTarget();
}

MultipliedRate MultipliedTarget::onRealFps(double real_fps, int multiplier, double monitor_hz)
{
	const double real = std::isfinite(real_fps) && real_fps > 0.0 ? real_fps : 0.0;
	if (game_fps_ == 0.0 || std::fabs(real - game_fps_) >= kMultiplierStepFps)
		game_fps_ = std::round(real);
	const bool monitor_known = KnownRate(monitor_hz);
	MultipliedRate rate;
	if ((multiplier != 3 && multiplier != 4) || game_fps_ < kMinGeneratingFps) {
		rate.fps = monitor_known ? monitor_hz : 0.0;
		return rate;
	}
	const double wanted = (double)multiplier * game_fps_;
	if (!monitor_known) {
		rate.fps = wanted;
		return rate;
	}
	rate.held = wanted > monitor_hz * 1.005;
	rate.fps = std::min(wanted, monitor_hz);
	return rate;
}

uint64_t RefreshTime(uint64_t wake_ns, uint64_t last_refresh_ns, uint64_t period_ns)
{
	if (!period_ns || !last_refresh_ns || wake_ns < last_refresh_ns + period_ns)
		return wake_ns; // no grid yet, or a wake on time or early: the grid moves to it
	// The refresh on the grid the wake is for: a wake up to kRefreshEarlyNs before one is that one's (at least the first).
	const uint64_t periods = (wake_ns - last_refresh_ns + kRefreshEarlyNs) / period_ns;
	const uint64_t on_grid = last_refresh_ns + periods * period_ns;
	if (wake_ns <= on_grid)
		return on_grid; // a little before it: that refresh itself (the wake was not late)
	const uint64_t remainder = wake_ns - on_grid;
	if (periods >= 2 && remainder > kRefreshReanchorNs)
		return wake_ns; // the grid is stale (a gap in the presents, a changed period): it moves to the wake
	return on_grid + std::min<uint64_t>(remainder, kRefreshSlewNs);
}

uint64_t GridPeriodNs(uint64_t composition_period_ns, uint64_t panel_period_ns)
{
	return composition_period_ns ? composition_period_ns : panel_period_ns;
}

uint64_t EarlierRefreshRead(uint64_t next_read_ns, uint64_t last_read_ns)
{
	return std::min(next_read_ns, last_read_ns + kMinRefreshReReadNs);
}

void TargetFrameTimes::reset()
{
	*this = TargetFrameTimes();
}

uint64_t TargetFrameTimes::onRefresh(uint64_t wake_ns, double effective_fps, double monitor_hz, bool *new_frame)
{
	if (!KnownRate(effective_fps) || !KnownRate(monitor_hz) || effective_fps >= monitor_hz * 0.995) {
		// Every refresh is a frame time of its own.
		grid_fps_ = 0.0;
		*new_frame = true;
		have_last_ = true;
		last_ns_ = wake_ns;
		return wake_ns;
	}
	if (grid_fps_ != effective_fps) {
		grid_fps_ = effective_fps;
		const uint64_t half_refresh = (uint64_t)std::llround(0.5e9 / monitor_hz);
		anchor_ns_ = wake_ns > half_refresh ? wake_ns - half_refresh : 0;
	}
	const uint64_t period = (uint64_t)std::llround(1e9 / effective_fps);
	const uint64_t k = wake_ns > anchor_ns_ ? (wake_ns - anchor_ns_) / period : 0;
	const uint64_t frame = anchor_ns_ + k * period;
	*new_frame = !have_last_ || frame != last_ns_;
	have_last_ = true;
	last_ns_ = frame;
	return frame;
}

bool GeneratesFrames(double real_fps)
{
	return std::isfinite(real_fps) && real_fps >= kMinGeneratingFps;
}

int AdaptiveAudioDelayMs(double delay_ms, double monitor_hz)
{
	const double d = std::isfinite(delay_ms) && delay_ms > 0.0 ? delay_ms : 0.0;
	const double half_refresh = KnownRate(monitor_hz) ? 500.0 / monitor_hz : 0.0;
	return (int)std::lround(std::min(d + half_refresh, 1000.0));
}

double RisingEdge(const uint8_t *row, uint32_t width, int channel, double level)
{
	for (uint32_t x = 1; x < width; ++x) {
		const double before = row[(size_t)(x - 1) * 4 + (size_t)channel];
		const double here = row[(size_t)x * 4 + (size_t)channel];
		if (before < level && here >= level)
			return (double)x - 0.5 + (level - before) / (here - before);
	}
	return -1.0;
}

double FallingEdge(const uint8_t *row, uint32_t width, int channel, double level, double from)
{
	const uint32_t start = from < 0.0 ? 1u : std::max<uint32_t>(1u, (uint32_t)std::floor(from) + 1u);
	for (uint32_t x = start; x < width; ++x) {
		const double before = row[(size_t)(x - 1) * 4 + (size_t)channel];
		const double here = row[(size_t)x * 4 + (size_t)channel];
		if (before >= level && here < level)
			return (double)x - 0.5 + (before - level) / (before - here);
	}
	return -1.0;
}

void AdaptiveTimeline::reset()
{
	*this = AdaptiveTimeline();
}

bool AdaptiveTimeline::onPicture(uint64_t capture_ns, uint64_t pickup_ns, uint64_t arrival_ns)
{
	const int64_t capture = (int64_t)capture_ns;
	const int64_t arrival = (int64_t)arrival_ns;
	// A broken source clock (a source opened again starts its stream time again near 0; a clock can jump ahead): the capture
	// time lies more than kClockBackNs before the newest, or arrival minus capture differs from the offset in use by more than
	// the 2 second window. Kept, the timeline would map every moment far from the new capture times and make no frame until
	// Adaptive is started again; it starts again with this picture instead.
	const int64_t offset_change = have_offset_ ? arrival - capture - offset_ : 0;
	const bool restarted = have_newest_ && (capture < newest_capture_ - kClockBackNs || offset_change > kAdaptiveWindowNs ||
						offset_change < -kAdaptiveWindowNs);
	if (restarted)
		reset();
	pictures_[pictures_next_] = {arrival, arrival - capture, (int64_t)pickup_ns - capture};
	pictures_next_ = (pictures_next_ + 1) % kPictureRing;
	pictures_count_ = std::min(pictures_count_ + 1, kPictureRing);
	if (!have_offset_)
		first_arrival_ = arrival;
	newest_capture_ = have_newest_ ? std::max(newest_capture_, capture) : capture;
	have_newest_ = true;
	// The smallest offsets of the last 2 seconds: followed at once in the first 2 seconds, then by at most
	// kOffsetSlewNsPerSecond, so that the moment shown moves by at most a fraction of a frame when they change.
	int64_t min_arrival = std::numeric_limits<int64_t>::max();
	int64_t min_pickup = std::numeric_limits<int64_t>::max();
	for (std::size_t i = 0; i < pictures_count_; ++i) {
		const Picture &p = pictures_[i];
		if (arrival - p.arrival > kAdaptiveWindowNs)
			continue;
		min_arrival = std::min(min_arrival, p.arrival_offset);
		min_pickup = std::min(min_pickup, p.pickup_offset);
	}
	if (!have_offset_ || arrival - first_arrival_ < kAdaptiveWindowNs) {
		offset_ = min_arrival;
		pickup_offset_ = min_pickup;
	} else {
		const int64_t dt = std::clamp<int64_t>(arrival - offset_time_, 0, 10'000'000'000);
		const int64_t step = kOffsetSlewNsPerSecond * dt / 1'000'000'000;
		offset_ = Toward(offset_, min_arrival, step);
		pickup_offset_ = Toward(pickup_offset_, min_pickup, step);
	}
	have_offset_ = true;
	offset_time_ = arrival;
	return restarted;
}

void AdaptiveTimeline::onNewFrame(uint64_t id, uint64_t capture_ns, uint64_t arrival_ns)
{
	const int64_t capture = (int64_t)capture_ns;
	const int64_t arrival = (int64_t)arrival_ns;
	if (kept_count_ > 0) {
		// How long after the moment of the new frame before it this one arrived: the gap between them plus its lateness.
		const int64_t wait = arrival - (keptAt(kept_count_ - 1).capture + offset_);
		if (wait >= 0 && wait <= kMaxDelayNs) {
			waits_[waits_next_] = {arrival, wait};
			waits_next_ = (waits_next_ + 1) % kWaitRing;
			waits_count_ = std::min(waits_count_ + 1, kWaitRing);
		}
	}
	if (kept_count_ == kAdaptiveHistory) {
		kept_first_ = (kept_first_ + 1) % kAdaptiveHistory;
		--kept_count_;
	}
	kept_[(kept_first_ + kept_count_) % kAdaptiveHistory] = {id, capture};
	++kept_count_;
	new_captures_[new_next_] = capture;
	new_next_ = (new_next_ + 1) % kRateRing;
	new_count_ = std::min(new_count_ + 1, kRateRing);
}

double AdaptiveTimeline::realFps() const
{
	if (!have_newest_)
		return 0.0;
	// A count of the frames in the window reads one too many whenever a frame jitters in just inside its far edge (21 for a
	// 20 fps game): the rate is the intervals between the first and the last frame inside it instead. While no new frame
	// comes, the time since the last one counts once it is longer than their mean interval, so a stopped game reads less and
	// less until its frames leave the window.
	std::size_t n = 0;
	int64_t first = 0, last = 0;
	for (std::size_t i = 0; i < new_count_; ++i) {
		const int64_t c = new_captures_[i];
		if (c <= newest_capture_ && newest_capture_ - c < kRateWindowNs) {
			first = n ? std::min(first, c) : c;
			last = n ? std::max(last, c) : c;
			++n;
		}
	}
	if (n < 2 || last <= first)
		return (double)n * 1e9 / (double)kRateWindowNs;
	const int64_t span = last - first;
	const int64_t mean = span / (int64_t)(n - 1);
	const int64_t with_wait = newest_capture_ - first - mean; // the wait since the last frame, beyond one mean interval
	return (double)(n - 1) * 1e9 / (double)std::max(span, with_wait);
}

uint64_t AdaptiveTimeline::pickupOf(uint64_t capture_ns) const
{
	return have_offset_ ? (uint64_t)((int64_t)capture_ns + pickup_offset_) : capture_ns;
}

AdaptiveShow AdaptiveTimeline::decide(uint64_t frame_time_ns, uint64_t allowance_ns, bool want_real)
{
	AdaptiveShow show;
	if (kept_count_ == 0 || !have_offset_)
		return show;
	const int64_t frame_ns = (int64_t)frame_time_ns;
	const int64_t allowance = (int64_t)allowance_ns;
	// D: the wait within which 9 in 10 of the new frames of the last 2 seconds arrived (the smallest wait at or above 90 % of
	// them by count) plus the allowance for the generator, at most kMaxDelayNs; it grows at once and shrinks by at most
	// kShrinkNsPerSecond. A longer wait is held through (the newest picture shown again), not covered.
	std::array<int64_t, kWaitRing> recent;
	std::size_t recent_count = 0;
	for (std::size_t i = 0; i < waits_count_; ++i)
		if (frame_ns - waits_[i].arrival <= kAdaptiveWindowNs)
			recent[recent_count++] = waits_[i].wait;
	int64_t wanted = allowance;
	if (recent_count > 0) {
		const std::size_t rank = (9 * recent_count + 9) / 10 - 1; // ceil(0.9 * count), as an index
		std::nth_element(recent.begin(), recent.begin() + (std::ptrdiff_t)rank, recent.begin() + (std::ptrdiff_t)recent_count);
		wanted = recent[rank] + allowance;
	}
	wanted = std::min(wanted, kMaxDelayNs);
	if (!have_decided_ || wanted >= delay_ns_) {
		delay_ns_ = wanted;
	} else {
		// The gap is held to a minute: that already takes D from its largest to nothing (10 ms a second against 150 ms), and an
		// unclamped gap of a quarter of an hour or more overflowed the product.
		constexpr int64_t kLongestGapNs = 60'000'000'000;
		const int64_t dt = std::clamp<int64_t>(frame_ns - last_decide_ns_, 0, kLongestGapNs);
		delay_ns_ = std::max(wanted, delay_ns_ - kShrinkNsPerSecond * dt / 1'000'000'000);
	}
	have_decided_ = true;
	last_decide_ns_ = frame_ns;

	int64_t moment = frame_ns - delay_ns_ - offset_;
	if (have_moment_ && moment < last_moment_)
		moment = last_moment_; // never back: the last picture is shown again while the timeline catches up
	const bool gen = generating();
	show.generating = gen;
	const Kept &oldest = keptAt(0);
	const Kept &newest = keptAt(kept_count_ - 1);
	int64_t next_moment = moment;
	if (moment <= oldest.capture) {
		SetReal(&show, oldest.id, oldest.capture);
		next_moment = oldest.capture;
	} else if (moment >= newest.capture) {
		// Nothing is drawn beyond the newest real frame. Past it while frames are made, the next new frame is late: a hitch.
		SetReal(&show, newest.id, newest.capture);
		next_moment = newest.capture;
		if (gen && moment > newest.capture) {
			show.hitch = true;
			++hitches_;
		}
	} else {
		std::size_t i = 0;
		while (i + 2 < kept_count_ && keptAt(i + 1).capture <= moment)
			++i;
		const Kept &a = keptAt(i);
		const Kept &b = keptAt(i + 1);
		if (!gen) {
			// No frame is made: the real frame at or before the moment, but never one before the last picture shown.
			if (a.capture >= last_shown_) {
				SetReal(&show, a.id, a.capture);
			} else {
				SetReal(&show, b.id, b.capture);
				next_moment = b.capture;
			}
		} else if (want_real) {
			// A waiting screenshot: the next real frame (forward; it has arrived), then held until the timeline gets there.
			SetReal(&show, b.id, b.capture);
			next_moment = b.capture;
		} else if (moment - a.capture < kSnapNs) {
			SetReal(&show, a.id, a.capture);
		} else if (b.capture - moment < kSnapNs) {
			SetReal(&show, b.id, b.capture);
			next_moment = b.capture;
		} else {
			show.kind = AdaptiveKind::Between;
			show.a = a.id;
			show.b = b.id;
			show.a_capture_ns = (uint64_t)a.capture;
			show.b_capture_ns = (uint64_t)b.capture;
			show.t = (double)(moment - a.capture) / (double)(b.capture - a.capture);
			show.moment_ns = (uint64_t)moment;
		}
	}
	last_moment_ = next_moment;
	have_moment_ = true;
	last_shown_ = (int64_t)show.moment_ns;
	return show;
}

} // namespace yavcu
