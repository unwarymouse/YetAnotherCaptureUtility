// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/check_rules.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace yavcu {
namespace {

constexpr int64_t kFirstPictureLimitMs = 5000;

std::string Format(const char *format, double value)
{
	char text[64];
	std::snprintf(text, sizeof(text), format, value);
	return text;
}

RuleLine Info(const std::string &text)
{
	return {RuleLine::Kind::Info, text};
}

RuleLine Verdict(bool ok, const std::string &text)
{
	return {ok ? RuleLine::Kind::Pass : RuleLine::Kind::Fail, text};
}

// At most 0.5 % of `of`.
bool WithinHalfPercent(uint64_t count, uint64_t of)
{
	return count * 200 <= of;
}

} // namespace

std::string RateText(double value)
{
	if (std::fabs(value - std::round(value)) < 0.005)
		return std::to_string((long long)std::llround(value));
	return Format("%.2f", value);
}

std::vector<RuleLine> JudgeFrameCounts(const FrameCountFigures &f, const std::string &label)
{
	std::vector<RuleLine> lines;
	const bool pictured = f.first_picture_ms >= 0;

	// 1. Time to the first picture.
	if (pictured)
		lines.push_back(Verdict(f.first_picture_ms <= kFirstPictureLimitMs,
					label + "time to the first picture: " + Format("%.2f", f.first_picture_ms / 1000.0) +
						" s (at most 5 s)"));
	else
		lines.push_back(Verdict(false, label + "time to the first picture: no frame was presented (at most 5 s)"));

	// The rate: the chosen one, else the one the capture timestamps show.
	double rate = 0.0;
	std::string rate_source;
	if (f.chosen_fps > 0.0) {
		rate = f.chosen_fps;
		rate_source = "the chosen rate";
	} else if (f.timestamp_interval_ns > 0) {
		rate = 1e9 / (double)f.timestamp_interval_ns;
		rate_source = "the device default; the rate taken from the capture timestamps";
	}
	const uint64_t reached = f.presented + f.output_dropped + f.limited;
	const std::string share = RateText(f.min_share * 100.0) + " %";

	// 2. Frames that reached the output.
	if (rate <= 0.0) {
		lines.push_back(Verdict(false, label + "frames that reached the output: " + std::to_string(reached) +
						       "; the rate is not known (the device default, and no capture timestamps)"));
	} else if (!pictured || f.counted_s <= 0.0) {
		lines.push_back(Verdict(false, label + "frames that reached the output: no frame was presented, so none "
						       "can be counted from the first picture (at least " +
						       share + " of the frames expected at " + RateText(rate) + " fps, " +
						       rate_source + ")"));
	} else {
		const double expected = rate * f.counted_s;
		lines.push_back(Verdict((double)reached >= std::floor(expected * f.min_share),
					label + "frames that reached the output from the first picture to the end (" +
						Format("%.2f", f.counted_s) + " s at " + RateText(rate) + " fps, " + rate_source +
						"): " + std::to_string(reached) + " of " + Format("%.0f", expected) +
						" expected (" + std::to_string(f.presented) + " presented, " +
						std::to_string(f.output_dropped) + " dropped by the output" +
						(f.limited ? ", " + std::to_string(f.limited) + " held back by the frame rate limit"
							   : std::string()) +
						"), at least " + share));
	}

	// 3. Loss before the output.
	const uint64_t before_output = f.skipped + f.upstream_gaps;
	if (f.judge_loss)
		lines.push_back(Verdict(WithinHalfPercent(before_output, reached),
					label + "loss before the output: " + std::to_string(f.skipped) +
						" skipped by the frame tap and " + std::to_string(f.upstream_gaps) +
						" upstream gaps, " + std::to_string(before_output) + " of the " +
						std::to_string(reached) + " frames that reached the output (at most 0.5 %)"));

	// 4. Loss at the output: judged only where the monitor can show every frame.
	const std::string hz = RateText(f.refresh_hz);
	lines.push_back(Info(label + "monitor: " + (f.monitor.empty() ? std::string("(unknown)") : f.monitor) +
			     ", refresh rate " + hz + " Hz"));
	// With a frame rate limit the output shows at most the limit's rate, so it is that rate the monitor must be able to show.
	const double shown_rate = f.limit_fps > 0.0 ? std::min(rate, f.limit_fps) : rate;
	const bool output_judged = rate > 0.0 && f.refresh_hz >= shown_rate - 0.01 && !f.output_drops_expected;
	if (f.judge_loss) {
		// Frames held back by the frame rate limit never reach the presenter, so they are not part of this base.
		const uint64_t at_presenter = f.presented + f.output_dropped;
		if (output_judged)
			lines.push_back(Verdict(WithinHalfPercent(f.output_dropped, at_presenter),
						label + "loss at the output: " + std::to_string(f.output_dropped) +
							" dropped by the output of the " + std::to_string(at_presenter) +
							" frames that reached it (at most 0.5 %)"));
		else if (f.output_drops_expected)
			lines.push_back(Info(label + "frame generation doubles the output and the monitor (" + hz +
					     " Hz) cannot show it: output drops are expected and not judged"));
		else
			lines.push_back(Info(label + "the monitor (" + hz + " Hz) cannot show every frame of a " +
					     (rate > 0.0 ? RateText(rate) : std::string("(unknown)")) +
					     " fps capture: output drops are expected and not judged"));
	}

	// 5. The spec verdict.
	if (f.spec_verdict) {
		const uint64_t judged_output = output_judged ? f.output_dropped : 0;
		const uint64_t lost = before_output + judged_output;
		std::string text = label + "spec target (no lost frames in 10 minutes): ";
		if (lost == 0) {
			text += "met";
		} else {
			text += "missed: " + std::to_string(lost) + " lost (";
			if (output_judged)
				text += "output " + std::to_string(f.output_dropped) + ", ";
			text += "skipped " + std::to_string(f.skipped) + ", upstream " + std::to_string(f.upstream_gaps) + ")";
		}
		if (!output_judged)
			text += "; not judged at the output on this monitor";
		lines.push_back(Info(text));
	}
	return lines;
}

uint64_t MedianInterval(std::vector<uint64_t> intervals)
{
	intervals.erase(std::remove(intervals.begin(), intervals.end(), 0ull), intervals.end());
	if (intervals.empty())
		return 0;
	const auto middle = intervals.begin() + (std::ptrdiff_t)(intervals.size() / 2);
	std::nth_element(intervals.begin(), middle, intervals.end());
	return *middle;
}

std::optional<int64_t> PickIntervalNearFps(const std::vector<int64_t> &intervals, int fps)
{
	std::optional<int64_t> best;
	double best_distance = 0.0;
	for (int64_t interval : intervals) {
		if (interval <= 0)
			continue;
		const double distance = std::fabs(10'000'000.0 / (double)interval - fps);
		// A tie goes to the higher rate: the shorter interval.
		if (!best || distance < best_distance - 1e-9 ||
		    (std::fabs(distance - best_distance) <= 1e-9 && interval < *best)) {
			best = interval;
			best_distance = distance;
		}
	}
	return best;
}

} // namespace yavcu
