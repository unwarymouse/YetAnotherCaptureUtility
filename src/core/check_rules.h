// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace yavcu {

// One line of a check's report: a plain line, or a check that passed or failed.
struct RuleLine {
	enum class Kind { Info, Pass, Fail };
	Kind kind = Kind::Info;
	std::string text;
};

// What the live check and the first-run check measured, for the frame-count rule.
struct FrameCountFigures {
	double chosen_fps = 0.0;            // the rate chosen for the capture; 0 = the device default
	uint64_t timestamp_interval_ns = 0; // capture-timestamp interval measured in the period; 0 = none
	int64_t first_picture_ms = -1;      // from the start of the capture to the first presented frame; -1 = none
	// From the first presented frame (or the start of the measuring period, if that is later) to the
	// end of the measuring period, and the frames counted in that time.
	double counted_s = 0.0;
	uint64_t presented = 0;
	uint64_t output_dropped = 0; // dropped by the output stage
	uint64_t limited = 0;        // held back by the frame rate limit (plan 12): they reached the output
	double limit_fps = 0.0;      // the frame rate limit in force; 0 = none (the frames shown are then at most this many a second)
	uint64_t skipped = 0;        // picked up by the frame tap but not published
	uint64_t upstream_gaps = 0;  // lost before the frame tap (estimated from the timestamps)
	std::string monitor;         // the monitor the window is on
	double refresh_hz = 0.0;     // its refresh rate
	double min_share = 0.9;      // frames that reached the output, as a share of rate x counted time
	bool judge_loss = false;     // judge the loss before and at the output (the live check)
	// Frame generation doubles the output on a monitor that cannot show it: output drops are then
	// expected and not judged, whatever the refresh rate is compared with the capture rate.
	bool output_drops_expected = false;
	bool spec_verdict = false;   // say whether the spec target was met (live runs of 600 s or more)
};

// The frame-count rule both capture checks use. Each returned line starts with `label`.
// 1. The first picture within 5 seconds of the start of the capture.
// 2. Frames that reached the output (presented plus dropped by the output plus held back by the frame rate limit) at least min_share of
//    rate x counted_s. The rate is the chosen one; for the device default it is taken from the
//    capture timestamps, and the line says so.
// 3. (judge_loss) Skipped plus upstream gaps at most 0.5 % of the frames that reached the output.
// 4. The monitor and its refresh rate. (judge_loss) When the refresh rate is at least the capture
//    rate, output drops at most 0.5 % too; when it is lower they are not judged, and a line says why.
// 5. (spec_verdict) The spec target (no lost frames in 10 minutes): met when skipped, upstream gaps
//    and the judged output drops are all zero.
std::vector<RuleLine> JudgeFrameCounts(const FrameCountFigures &figures, const std::string &label);

// The median of the positive values; 0 when there is none.
uint64_t MedianInterval(std::vector<uint64_t> intervals);

// The enabled interval (100 ns units) whose rate is closest to fps; on a tie the higher rate.
// No value for an empty list.
std::optional<int64_t> PickIntervalNearFps(const std::vector<int64_t> &intervals, int fps);

// "30", "59.94": whole numbers without decimals, else two decimals.
std::string RateText(double value);

} // namespace yavcu
