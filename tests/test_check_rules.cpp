// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/check_rules.h"

using yavcu::FrameCountFigures;
using yavcu::JudgeFrameCounts;
using yavcu::MedianInterval;
using yavcu::PickIntervalNearFps;
using yavcu::RuleLine;

namespace {

int Count(const std::vector<RuleLine> &lines, RuleLine::Kind kind)
{
	int n = 0;
	for (const RuleLine &l : lines)
		n += l.kind == kind ? 1 : 0;
	return n;
}

// The line whose text contains `part`; an Info line with "(missing)" when there is none.
RuleLine Find(const std::vector<RuleLine> &lines, const std::string &part)
{
	for (const RuleLine &l : lines)
		if (l.text.find(part) != std::string::npos)
			return l;
	return {RuleLine::Kind::Info, "(missing)"};
}

bool Contains(const std::string &text, const std::string &part)
{
	return text.find(part) != std::string::npos;
}

void Print(const std::vector<RuleLine> &lines)
{
	for (const RuleLine &l : lines)
		std::printf("    %s %s\n",
			    l.kind == RuleLine::Kind::Pass   ? "[PASS]"
			    : l.kind == RuleLine::Kind::Fail ? "[FAIL]"
							     : "      ",
			    l.text.c_str());
}

// A live run that measured `seconds` after a first picture at 1.2 s.
FrameCountFigures Live(double fps, double hz, double seconds, uint64_t presented, uint64_t output_dropped)
{
	FrameCountFigures f;
	f.chosen_fps = fps;
	f.first_picture_ms = 1200;
	f.counted_s = seconds;
	f.presented = presented;
	f.output_dropped = output_dropped;
	f.monitor = "\\\\.\\DISPLAY1";
	f.refresh_hz = hz;
	f.min_share = 0.9;
	f.judge_loss = true;
	f.spec_verdict = seconds >= 600;
	return f;
}

} // namespace

TEST(frame_rule_30fps_capture_on_42hz_monitor_judges_all_and_passes)
{
	const auto lines = JudgeFrameCounts(Live(30, 42, 600, 18000, 0), "");
	Print(lines);
	CHECK_EQ(Count(lines, RuleLine::Kind::Fail), 0);
	CHECK_EQ(Count(lines, RuleLine::Kind::Pass), 4); // first picture, reached, before the output, at the output
	CHECK(Find(lines, "loss at the output").kind == RuleLine::Kind::Pass);
	CHECK(Find(lines, "spec target").text == "spec target (no lost frames in 10 minutes): met");
	CHECK(Find(lines, "monitor: ").text == "monitor: \\\\.\\DISPLAY1, refresh rate 42 Hz");
}

TEST(frame_rule_60fps_capture_on_42hz_monitor_does_not_judge_output_drops)
{
	// 42 of every 60 frames are shown: 2520 presented, 1080 dropped by the output in 60 s.
	const auto lines = JudgeFrameCounts(Live(60, 42, 60, 2520, 1080), "");
	Print(lines);
	CHECK_EQ(Count(lines, RuleLine::Kind::Fail), 0);
	CHECK(Find(lines, "loss at the output").text == "(missing)");
	const RuleLine exempt = Find(lines, "cannot show");
	CHECK(exempt.kind == RuleLine::Kind::Info);
	CHECK(exempt.text ==
	      "the monitor (42 Hz) cannot show every frame of a 60 fps capture: output drops are expected and not judged");
	CHECK(Find(lines, "frames that reached the output").kind == RuleLine::Kind::Pass);
	CHECK(Contains(Find(lines, "frames that reached the output").text, "3600 of 3600 expected"));
	CHECK(Find(lines, "loss before the output").kind == RuleLine::Kind::Pass);
}

TEST(frame_rule_generation_on_a_monitor_too_slow_for_double_rate_does_not_judge_output_drops)
{
	// 30 fps capture, generation on, 42 Hz monitor (refresh above the capture rate): 180 drops at the output.
	FrameCountFigures f = Live(30, 42, 20, 419, 180);
	f.output_drops_expected = true;
	const auto lines = JudgeFrameCounts(f, "");
	Print(lines);
	CHECK_EQ(Count(lines, RuleLine::Kind::Fail), 0);
	CHECK(Find(lines, "loss at the output").text == "(missing)");
	CHECK(Find(lines, "frame generation doubles").kind == RuleLine::Kind::Info);
	CHECK(Find(lines, "loss before the output").kind == RuleLine::Kind::Pass);
}

TEST(frame_rule_60fps_capture_on_60hz_monitor_with_3_output_drops_misses_spec_target)
{
	const auto lines = JudgeFrameCounts(Live(60, 60, 600, 35997, 3), "");
	Print(lines);
	CHECK_EQ(Count(lines, RuleLine::Kind::Fail), 0); // 3 of 36000 is within 0.5 %
	CHECK(Find(lines, "loss at the output").kind == RuleLine::Kind::Pass);
	CHECK(Find(lines, "spec target").text ==
	      "spec target (no lost frames in 10 minutes): missed: 3 lost (output 3, skipped 0, upstream 0)");
}

TEST(frame_rule_spec_verdict_says_when_the_output_was_not_judged)
{
	FrameCountFigures f = Live(60, 42, 600, 25200, 10800);
	f.skipped = 2;
	const auto lines = JudgeFrameCounts(f, "");
	Print(lines);
	CHECK(Find(lines, "spec target").text == "spec target (no lost frames in 10 minutes): missed: 2 lost (skipped 2, "
						 "upstream 0); not judged at the output on this monitor");
}

TEST(frame_rule_first_picture_after_6_seconds_fails)
{
	FrameCountFigures f = Live(60, 60, 54, 3240, 0);
	f.first_picture_ms = 6000;
	const auto lines = JudgeFrameCounts(f, "run 1: ");
	Print(lines);
	const RuleLine first = Find(lines, "time to the first picture");
	CHECK(first.kind == RuleLine::Kind::Fail);
	CHECK(first.text == "run 1: time to the first picture: 6.00 s (at most 5 s)");
	CHECK_EQ(Count(lines, RuleLine::Kind::Fail), 1);
}

TEST(frame_rule_first_run_share_and_no_loss_judgement)
{
	// First-run: 80 %, the loss is not judged; 6.8 s from the first picture at 60 fps = 408 expected.
	FrameCountFigures f;
	f.chosen_fps = 60;
	f.first_picture_ms = 1200;
	f.counted_s = 6.8;
	f.presented = 300;
	f.output_dropped = 27; // 327 of 408 = 80.1 %
	f.skipped = 50;        // not judged
	f.refresh_hz = 42;
	f.min_share = 0.8;
	const auto lines = JudgeFrameCounts(f, "run 2: ");
	Print(lines);
	CHECK_EQ(Count(lines, RuleLine::Kind::Fail), 0);
	CHECK(Find(lines, "loss before").text == "(missing)");
	CHECK(Find(lines, "cannot show").text == "(missing)");
	CHECK(Contains(Find(lines, "frames that reached").text, "at least 80 %"));
	f.output_dropped = 25; // 325 < floor(326.4)
	CHECK(Find(JudgeFrameCounts(f, "run 2: "), "frames that reached").kind == RuleLine::Kind::Fail);
}

TEST(frame_rule_device_default_takes_the_rate_from_the_timestamps)
{
	FrameCountFigures f = Live(0, 60, 60, 3597, 0);
	f.timestamp_interval_ns = 16'683'333; // 59.94 fps
	const auto lines = JudgeFrameCounts(f, "");
	Print(lines);
	const RuleLine reached = Find(lines, "frames that reached the output");
	CHECK(reached.kind == RuleLine::Kind::Pass);
	CHECK(Contains(reached.text, "at 59.94 fps, the device default; the rate taken from the capture timestamps"));
	CHECK(Contains(reached.text, "of 3596 expected"));
	// 59.94 fps on a 60 Hz monitor: the output is judged.
	CHECK(Find(lines, "loss at the output").kind == RuleLine::Kind::Pass);
	// Without timestamps the rate is unknown, which fails.
	f.timestamp_interval_ns = 0;
	CHECK(Find(JudgeFrameCounts(f, ""), "frames that reached").kind == RuleLine::Kind::Fail);
}

TEST(frame_rule_zero_frames_fails)
{
	FrameCountFigures f = Live(60, 60, 0, 0, 0);
	f.first_picture_ms = -1;
	const auto lines = JudgeFrameCounts(f, "");
	Print(lines);
	CHECK(Find(lines, "time to the first picture").kind == RuleLine::Kind::Fail);
	CHECK(Find(lines, "time to the first picture").text == "time to the first picture: no frame was presented (at most 5 s)");
	CHECK(Find(lines, "frames that reached the output").kind == RuleLine::Kind::Fail);
}

TEST(median_interval_ignores_zero_and_outliers)
{
	CHECK_EQ(MedianInterval({}), 0ull);
	CHECK_EQ(MedianInterval({0, 0}), 0ull);
	CHECK_EQ(MedianInterval({100, 300, 100, 100, 5000}), 100ull);
}

TEST(rate_pick_takes_the_closest_enabled_rate)
{
	// 30, 59.94, 60 fps; 50 asked: 59.94 is closer than 30.
	CHECK(PickIntervalNearFps({333333, 166833, 166667}, 50) == std::optional<int64_t>(166833));
	CHECK(PickIntervalNearFps({333333, 166833, 166667}, 60) == std::optional<int64_t>(166667));
	CHECK(PickIntervalNearFps({333333, 166833, 166667}, 24) == std::optional<int64_t>(333333));
}

TEST(rate_pick_tie_goes_to_the_higher_rate)
{
	// 20 and 40 fps, 30 asked: equally far, the higher rate wins, in either order.
	CHECK(PickIntervalNearFps({500000, 250000}, 30) == std::optional<int64_t>(250000));
	CHECK(PickIntervalNearFps({250000, 500000}, 30) == std::optional<int64_t>(250000));
	// 10 and 50 fps, 30 asked.
	CHECK(PickIntervalNearFps({1000000, 200000}, 30) == std::optional<int64_t>(200000));
}

TEST(rate_pick_without_an_enabled_rate_returns_none)
{
	CHECK(!PickIntervalNearFps({}, 60).has_value());
}

TEST(frame_rule_frames_held_back_by_the_limit_reached_the_output)
{
	// 60 fps capture limited to 20 on a 60 Hz monitor for 60 s: 1200 presented, 2400 held back.
	FrameCountFigures f = Live(60, 60, 60, 1200, 0);
	f.limited = 2400;
	const auto lines = JudgeFrameCounts(f, "");
	Print(lines);
	CHECK_EQ(Count(lines, RuleLine::Kind::Fail), 0);
	CHECK(Contains(Find(lines, "frames that reached the output").text,
		       "3600 of 3600 expected (1200 presented, 0 dropped by the output, 2400 held back by the frame rate limit)"));
}

TEST(frame_rule_loss_at_the_output_does_not_count_the_frames_held_back_by_the_limit)
{
	// 60 fps capture limited to 20 on a 60 Hz monitor for 60 s. The limit's frames never reach the presenter, so the 0.5 % of
	// the output loss is of the 1212 that did: 12 is about 1 %, 5 is not.
	FrameCountFigures f = Live(60, 60, 60, 1200, 12);
	f.limited = 2388;
	CHECK(Find(JudgeFrameCounts(f, ""), "loss at the output").kind == RuleLine::Kind::Fail);
	f = Live(60, 60, 60, 1200, 5);
	f.limited = 2395;
	CHECK(Find(JudgeFrameCounts(f, ""), "loss at the output").kind == RuleLine::Kind::Pass);
}

TEST(frame_rule_loss_at_the_output_is_judged_when_the_limit_fits_the_monitor)
{
	// 60 fps capture limited to 20 on a 42 Hz monitor for 60 s: every shown frame fits, so the output loss is judged, and 0
	// drops pass. Without the limit the monitor cannot show the capture and the line is not judged.
	FrameCountFigures f = Live(60, 42, 60, 1200, 0);
	f.limited = 2400;
	f.limit_fps = 20;
	CHECK(Find(JudgeFrameCounts(f, ""), "loss at the output").kind == RuleLine::Kind::Pass);
	f.output_dropped = 12;
	CHECK(Find(JudgeFrameCounts(f, ""), "loss at the output").kind == RuleLine::Kind::Fail);
	f = Live(60, 42, 60, 1200, 0);
	f.limited = 2400;
	CHECK(Find(JudgeFrameCounts(f, ""), "the monitor (42 Hz) cannot show every frame").kind == RuleLine::Kind::Info);
	// A limit above the capture rate changes nothing.
	f.limit_fps = 120;
	CHECK(Find(JudgeFrameCounts(f, ""), "the monitor (42 Hz) cannot show every frame").kind == RuleLine::Kind::Info);
}
