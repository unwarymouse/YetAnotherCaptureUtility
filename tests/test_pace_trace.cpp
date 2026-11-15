// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/pace_trace.h"

using namespace yavcu;

namespace {

constexpr uint64_t kMs = 1'000'000ull;

// A record of `frames` presents. Times are in ms after a base of 1000 ms (so none is 0 by accident):
// popped/acquired after pickup, the wait before the first present lasts wait_ms, the real present ends at
// real_end_ms, and its screen time is display_ms (0: not seen).
PaceRecord Make(uint32_t frames, uint64_t pickup_ms, uint64_t popped_ms, uint64_t acquired_ms, uint64_t wait_ms,
		uint64_t real_end_ms, uint64_t display_ms)
{
	PaceRecord r;
	r.pickup_ns = (1000 + pickup_ms) * kMs;
	r.capture_ts_ns = 5 * kMs;
	r.popped_ns = (1000 + popped_ms) * kMs;
	r.acquired_ns = (1000 + acquired_ms) * kMs;
	r.frames = frames;
	r.presents[0].wait_start_ns = r.acquired_ns;
	r.presents[0].wait_end_ns = r.acquired_ns + wait_ms * kMs;
	PacePresent &real = r.presents[frames - 1];
	real.present_end_ns = (1000 + real_end_ms) * kMs;
	real.display_ns = display_ms ? (1000 + display_ms) * kMs : 0;
	real.present_count = 10;
	return r;
}

} // namespace

TEST(pace_empty_trace)
{
	const PaceSummary s = SummarizePace({});
	CHECK_EQ(s.two.count, 0u);
	CHECK_EQ(s.one.count, 0u);
	CHECK_EQ(s.two.blocked, 0u);
	CHECK_EQ(s.two.wait_median_ns, 0);
	CHECK_EQ(s.two.wait_max_ns, 0);
	CHECK_EQ(s.two.with_display, 0u);
	CHECK_EQ(s.two.without_display, 0u);
	const std::vector<std::string> lines = PaceSummaryLines(s);
	CHECK_EQ(lines.size(), 3u);
	for (const std::string &line : lines)
		CHECK(line.rfind("pace: ", 0) == 0);
}

TEST(pace_single_two_frame_record)
{
	const PaceSummary s = SummarizePace({Make(2, 0, 1, 3, 12, 20, 29)});
	CHECK_EQ(s.two.count, 1u);
	CHECK_EQ(s.one.count, 0u);
	CHECK_EQ(s.two.blocked, 1u);
	CHECK_EQ(s.two.wait_median_ns, 12'000'000);
	CHECK_EQ(s.two.wait_max_ns, 12'000'000);
	CHECK_EQ(s.two.pickup_to_popped_median_ns, 1'000'000);
	CHECK_EQ(s.two.popped_to_acquired_median_ns, 2'000'000);
	CHECK_EQ(s.two.pickup_to_present_median_ns, 20'000'000);
	CHECK_EQ(s.two.with_display, 1u);
	CHECK_EQ(s.two.without_display, 0u);
	CHECK_EQ(s.two.present_to_display_median_ns, 9'000'000);
	CHECK_EQ(s.two.pickup_to_display_median_ns, 29'000'000);
}

TEST(pace_single_one_frame_record_uses_the_first_present)
{
	const PaceSummary s = SummarizePace({Make(1, 0, 0, 2, 0, 5, 12)});
	CHECK_EQ(s.one.count, 1u);
	CHECK_EQ(s.two.count, 0u);
	CHECK_EQ(s.one.blocked, 0u);
	CHECK_EQ(s.one.pickup_to_present_median_ns, 5'000'000);
	CHECK_EQ(s.one.present_to_display_median_ns, 7'000'000);
	CHECK_EQ(s.one.pickup_to_display_median_ns, 12'000'000);
}

TEST(pace_blocked_threshold_is_one_millisecond)
{
	PaceRecord just_under = Make(2, 0, 0, 1, 0, 5, 9);
	just_under.presents[0].wait_end_ns = just_under.presents[0].wait_start_ns + 999'999;
	PaceRecord exactly = Make(2, 0, 0, 1, 1, 5, 9);
	const PaceSummary s = SummarizePace({just_under, exactly});
	CHECK_EQ(s.two.count, 2u);
	CHECK_EQ(s.two.blocked, 1u);
}

TEST(pace_odd_count_median_is_the_middle_value)
{
	const PaceSummary s = SummarizePace({Make(2, 0, 0, 0, 30, 40, 50), Make(2, 0, 0, 0, 10, 40, 50),
					     Make(2, 0, 0, 0, 20, 40, 50)});
	CHECK_EQ(s.two.wait_median_ns, 20'000'000);
	CHECK_EQ(s.two.wait_max_ns, 30'000'000);
	CHECK_EQ(s.two.blocked, 3u);
}

TEST(pace_even_count_median_is_the_lower_middle_value)
{
	const PaceSummary s = SummarizePace(
		{Make(2, 0, 0, 0, 40, 60, 70), Make(2, 0, 0, 0, 10, 60, 70), Make(2, 0, 0, 0, 30, 60, 70),
		 Make(2, 0, 0, 0, 20, 60, 70)});
	CHECK_EQ(s.two.wait_median_ns, 20'000'000); // sorted 10 20 30 40: the lower middle one
	CHECK_EQ(s.two.wait_max_ns, 40'000'000);
}

TEST(pace_records_without_display_time_are_left_out_and_counted)
{
	// Screen times of 10, 20 ms after the end of the present; one record has none.
	const PaceSummary s = SummarizePace({Make(2, 0, 0, 0, 0, 10, 20), Make(2, 0, 0, 0, 0, 10, 0),
					     Make(2, 0, 0, 0, 0, 10, 30)});
	CHECK_EQ(s.two.count, 3u);
	CHECK_EQ(s.two.with_display, 2u);
	CHECK_EQ(s.two.without_display, 1u);
	CHECK_EQ(s.two.present_to_display_median_ns, 10'000'000); // 10 and 20: the lower middle
	CHECK_EQ(s.two.pickup_to_display_median_ns, 20'000'000);  // 20 and 30: the lower middle
	// The figures that need no screen time still count every record.
	CHECK_EQ(s.two.pickup_to_present_median_ns, 10'000'000);
}

TEST(pace_no_record_has_a_display_time)
{
	const PaceSummary s = SummarizePace({Make(1, 0, 0, 0, 0, 5, 0), Make(1, 0, 0, 0, 0, 6, 0)});
	CHECK_EQ(s.one.with_display, 0u);
	CHECK_EQ(s.one.without_display, 2u);
	CHECK_EQ(s.one.present_to_display_median_ns, 0);
	CHECK_EQ(s.one.pickup_to_display_median_ns, 0);
	CHECK_EQ(s.one.pickup_to_present_median_ns, 5'000'000);
}

TEST(pace_mixed_one_and_two_frame_records_are_summarised_apart)
{
	const PaceSummary s = SummarizePace({Make(2, 0, 0, 0, 14, 30, 40), Make(1, 0, 0, 0, 0, 8, 16),
					     Make(2, 0, 0, 0, 16, 34, 44), Make(1, 0, 0, 0, 0, 9, 17),
					     Make(1, 0, 0, 0, 0, 10, 18)});
	CHECK_EQ(s.two.count, 2u);
	CHECK_EQ(s.one.count, 3u);
	CHECK_EQ(s.two.wait_median_ns, 14'000'000); // 14 and 16: the lower middle
	CHECK_EQ(s.two.wait_max_ns, 16'000'000);
	CHECK_EQ(s.two.pickup_to_present_median_ns, 30'000'000);
	CHECK_EQ(s.one.blocked, 0u);
	CHECK_EQ(s.one.wait_max_ns, 0);
	CHECK_EQ(s.one.pickup_to_present_median_ns, 9'000'000);
	CHECK_EQ(s.one.pickup_to_display_median_ns, 17'000'000);
}

TEST(pace_a_negative_difference_stays_negative)
{
	// The screen time is before the end of the present call: the figure is negative, not wrapped around.
	const PaceSummary s = SummarizePace({Make(1, 0, 0, 0, 0, 10, 8)});
	CHECK_EQ(s.one.present_to_display_median_ns, -2'000'000);
	CHECK_EQ(PaceMsText(-2'000'000), std::string("-2.00"));
}

TEST(pace_ms_text_is_built_from_integers)
{
	CHECK_EQ(PaceMsText(0), std::string("0.00"));
	CHECK_EQ(PaceMsText(1'000'000), std::string("1.00"));
	CHECK_EQ(PaceMsText(16'666'667), std::string("16.67"));
	CHECK_EQ(PaceMsText(10'000), std::string("0.01"));
	CHECK_EQ(PaceMsText(4'999), std::string("0.00"));
	CHECK_EQ(PaceMsText(5'000), std::string("0.01"));
	CHECK_EQ(PaceMsText(123'456'789), std::string("123.46"));
	CHECK_EQ(PaceMsText(-400'000), std::string("-0.40"));
	CHECK_EQ(PaceMsText(-1'000), std::string("0.00")); // rounds to zero: no minus sign
}

TEST(pace_summary_lines_print_the_figures)
{
	const std::vector<std::string> lines =
		PaceSummaryLines(SummarizePace({Make(2, 0, 1, 3, 12, 20, 29), Make(1, 0, 0, 0, 0, 5, 0)}));
	CHECK_EQ(lines.size(), 3u);
	if (lines.size() < 3)
		return;
	CHECK(lines[0].find("2 frames") != std::string::npos);
	CHECK(lines[0].find("1 record") != std::string::npos);
	CHECK(lines[0].find("12.00") != std::string::npos);
	CHECK(lines[0].find("29.00") != std::string::npos);
	CHECK(lines[0].find("lag median 13.00 ms") != std::string::npos);
	CHECK(lines[1].find("in-between frame left out") != std::string::npos);
	CHECK(lines[1].find("0 records") != std::string::npos);
	CHECK(lines[2].find("no in-between frame") != std::string::npos);
	CHECK(lines[2].find("1 without") != std::string::npos);
}

TEST(pace_csv_has_a_header_and_one_line_per_record)
{
	CHECK(PaceCsv({}).find('\n') == PaceCsv({}).size() - 1); // the header line only
	PaceRecord first = Make(2, 0, 1, 3, 12, 20, 29);
	first.presents[0].present_count = 9;
	first.presents[0].generated = true;
	first.presents[0].wait_timed_out = true;
	PaceRecord second = Make(1, 33, 34, 35, 0, 40, 0);
	second.dropped_before = 2;
	second.left_out = true;
	const std::string csv = PaceCsv({first, second});
	std::vector<std::string> lines;
	std::size_t start = 0;
	for (std::size_t end; (end = csv.find('\n', start)) != std::string::npos; start = end + 1)
		lines.push_back(csv.substr(start, end - start));
	CHECK_EQ(start, csv.size()); // ends with a line feed
	CHECK_EQ(lines.size(), 3u);
	CHECK(csv.find('\r') == std::string::npos);
	for (const std::string &line : lines)
		for (char c : line)
			CHECK(c >= 0x20 && c < 0x7f);
	const auto columns = [](const std::string &line) {
		std::size_t n = 1;
		for (char c : line)
			n += c == ',';
		return n;
	};
	CHECK_EQ(columns(lines[1]), columns(lines[0]));
	CHECK_EQ(columns(lines[2]), columns(lines[0]));
	CHECK_EQ(lines[0], std::string("seq,frames,dropped_before,pickup_us,capture_us,popped_us,acquired_us,"
				       "p0_wait_start_us,p0_wait_end_us,p0_wait_timed_out,p0_present_end_us,p0_present_count,"
				       "p0_generated,p0_display_us,p1_wait_start_us,p1_wait_end_us,p1_wait_timed_out,"
				       "p1_present_end_us,p1_present_count,p1_generated,p1_display_us,left_out"));
	// The first record starts at 0 microseconds; the second picked up 33 ms later; unseen times are 0.
	CHECK_EQ(lines[1], std::string("0,2,0,0,0,1000,3000,3000,15000,1,0,9,1,0,0,0,0,20000,10,0,29000,0"));
	CHECK_EQ(lines[2], std::string("1,1,2,33000,0,34000,35000,35000,35000,0,40000,10,0,0,0,0,0,0,0,0,0,1"));
}

TEST(pace_lag_median_of_the_frames_with_an_in_between_frame)
{
	// Make(frames, pickup, popped, acquired, wait, ...): the first wait ends at acquired + wait, the lag is
	// (that - pickup) - (acquired - popped).
	const PaceSummary s = SummarizePace({Make(2, 0, 1, 3, 12, 20, 29),  // 15 - 0 - 2 = 13 ms
					     Make(2, 0, 0, 2, 3, 20, 29),   // 5 - 0 - 2 = 3 ms
					     Make(2, 10, 11, 12, 0, 30, 0)}); // 12 - 10 - 1 = 1 ms
	CHECK_EQ(s.two.count, 3u);
	CHECK_EQ(s.two.lag_median_ns, 3'000'000);
	// Never below 0: the wait ended before the pickup.
	PaceRecord early = Make(2, 20, 21, 22, 0, 30, 0);
	early.presents[0].wait_end_ns = early.pickup_ns - kMs;
	CHECK_EQ(SummarizePace({early}).two.lag_median_ns, 0);
	CHECK_EQ(SummarizePace({}).two.lag_median_ns, 0);
}

TEST(pace_frames_left_out_are_a_group_of_their_own)
{
	PaceRecord skipped = Make(1, 0, 1, 3, 15, 20, 29);
	skipped.left_out = true;
	PaceRecord skipped2 = Make(1, 33, 34, 36, 20, 50, 0);
	skipped2.left_out = true;
	const PaceSummary s = SummarizePace({Make(2, 0, 1, 3, 12, 20, 29), skipped, Make(1, 0, 0, 0, 0, 5, 0), skipped2,
					     Make(1, 0, 0, 0, 0, 7, 0)});
	CHECK_EQ(s.two.count, 1u);
	CHECK_EQ(s.skipped.count, 2u);
	CHECK_EQ(s.one.count, 2u);
	CHECK_EQ(s.two.lag_median_ns, 13'000'000); // the skipped frames' lags are not in it
	CHECK_EQ(s.skipped.pickup_to_present_median_ns, 17'000'000); // 17 and 20: the lower middle
	CHECK_EQ(s.skipped.blocked, 2u);
	CHECK_EQ(s.one.blocked, 0u);
	const std::vector<std::string> lines = PaceSummaryLines(s);
	CHECK_EQ(lines.size(), 3u);
	if (lines.size() < 3)
		return;
	CHECK(lines[1].find("2 records") != std::string::npos);
	CHECK(lines[2].find("2 records") != std::string::npos);
}
