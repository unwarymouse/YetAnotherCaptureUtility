// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/frame_stats.h"

using yavcu::FrameStats;
using yavcu::StatsSnapshot;

TEST(stats_are_zero_without_frames)
{
	FrameStats stats;
	const StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.fps, 0.0);
	CHECK_EQ(s.jitter_ms, 0.0);
	CHECK_EQ(s.delay_ms, 0.0);
	CHECK_EQ(s.presented, 0ull);
	CHECK_EQ(s.dropped, 0ull);
	CHECK_EQ(s.last_present_ns, 0ull);
}

TEST(stats_report_sixty_even_frames)
{
	FrameStats stats;
	const uint64_t start = 5'000'000'000ull;
	const uint64_t interval = 16'666'667ull;
	uint64_t t = start;
	for (int i = 0; i < 60; ++i) {
		stats.onPresent(t - 5'000'000ull, t); // each frame waited 5 ms
		t += interval;
	}
	const uint64_t last = t - interval;
	const StatsSnapshot s = stats.snapshot(last);
	CHECK_NEAR(s.fps, 60.0, 0.001); // 59 intervals of 16.67 ms
	CHECK_NEAR(s.jitter_ms, 0.0, 0.001);
	CHECK_NEAR(s.delay_ms, 5.0, 0.001);
	CHECK_EQ(s.presented, 60ull);
	CHECK_EQ(s.last_present_ns, last);
}

TEST(stats_jitter_is_the_spread_of_the_intervals)
{
	FrameStats stats;
	uint64_t t = 1'000'000'000ull;
	for (int i = 0; i < 41; ++i) {
		stats.onPresent(t, t);
		t += (i % 2 == 0) ? 10'000'000ull : 20'000'000ull; // 10 ms, 20 ms, 10 ms, ...
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_NEAR(s.jitter_ms, 5.0, 0.01);
}

TEST(stats_only_count_the_last_second_for_the_rate)
{
	FrameStats stats;
	stats.onPresent(0, 500'000'000ull);
	stats.onPresent(0, 1'000'000'000ull);
	stats.onPresent(0, 2'400'000'000ull);
	stats.onPresent(0, 2'600'000'000ull);
	stats.onPresent(0, 2'800'000'000ull);
	stats.onPresent(0, 3'000'000'000ull);
	// The last second holds the presents at 2.4 to 3.0 s: three intervals in 0.6 s. A count of the
	// last second's presents would read 4, and all six presents would read 2.
	CHECK_NEAR(stats.snapshot(3'100'000'000ull).fps, 5.0, 0.001);
}

TEST(stats_rate_is_zero_with_fewer_than_three_recent_presents)
{
	// Two presents close together after a pause are not a rate.
	FrameStats stats;
	stats.onPresent(0, 1'000'000'000ull);
	stats.onPresent(0, 2'900'000'000ull);
	stats.onPresent(0, 3'000'000'000ull);
	CHECK_EQ(stats.snapshot(3'050'000'000ull).fps, 0.0);
}

TEST(stats_rate_is_zero_soon_after_presents_stop)
{
	FrameStats stats;
	uint64_t t = 1'000'000'000ull;
	for (int i = 0; i < 31; ++i) {
		stats.onPresent(t, t);
		t += 33'333'333ull;
	}
	const uint64_t last = t - 33'333'333ull;
	// Twice the mean interval is 67 ms, so the 250 ms floor applies.
	CHECK_NEAR(stats.snapshot(last + 200'000'000ull).fps, 30.0, 0.001);
	CHECK_EQ(stats.snapshot(last + 300'000'000ull).fps, 0.0);
}

TEST(stats_slow_rate_waits_twice_its_interval_before_reading_zero)
{
	FrameStats stats;
	for (uint64_t t = 0; t <= 1'000'000'000ull; t += 200'000'000ull) // 5 fps
		stats.onPresent(t, t);
	// Twice the 200 ms interval is 400 ms, above the 250 ms floor. At 1.5 s the last second still
	// holds three presents (0.6, 0.8 and 1.0 s), so only the age of the newest makes the rate 0.
	CHECK_NEAR(stats.snapshot(1'350'000'000ull).fps, 5.0, 0.001);
	CHECK_EQ(stats.snapshot(1'500'000'000ull).fps, 0.0);
}
TEST(stats_steady_thirty_fps_reads_thirty)
{
	FrameStats stats;
	uint64_t t = 1'000'000'000ull;
	for (int i = 0; i < 90; ++i) {
		stats.onPresent(t, t);
		t += 33'333'333ull;
	}
	// 31 presents fall inside the inclusive second, which a plain count would read as 31.
	CHECK_NEAR(stats.snapshot(t - 33'333'333ull).fps, 30.0, 0.001);
}

TEST(stats_stay_right_after_the_window_wraps)
{
	FrameStats stats;
	const uint64_t interval = 3'333'333ull; // 300 fps: more presents a second than the 256-entry window
	uint64_t t = 2'000'000'000ull;
	for (int i = 0; i < 600; ++i) {
		stats.onPresent(t - 4'000'000ull, t); // each frame waited 4 ms
		t += interval;
	}
	stats.onDropped(7);
	const uint64_t last = t - interval;
	const StatsSnapshot s = stats.snapshot(last);
	CHECK_NEAR(s.fps, 300.0, 0.01);
	CHECK_NEAR(s.delay_ms, 4.0, 0.001);
	CHECK_NEAR(s.jitter_ms, 0.0, 0.001);
	CHECK_EQ(s.presented, 600ull);
	CHECK_EQ(s.dropped, 7ull);
	CHECK_EQ(s.last_present_ns, last);
}

TEST(stats_clamp_a_pickup_later_than_the_present_to_no_delay)
{
	FrameStats stats;
	stats.onPresent(2'000'000'000ull, 1'000'000'000ull);
	const StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.delay_ms, 0.0);
	CHECK_EQ(s.presented, 1ull);
}

TEST(stats_add_up_dropped_frames)
{
	FrameStats stats;
	stats.onDropped(2);
	stats.onDropped(3);
	CHECK_EQ(stats.snapshot(0).dropped, 5ull);
}

TEST(stats_generated_presents_count_in_fps_and_jitter_but_not_in_presented_or_delay)
{
	FrameStats stats;
	const uint64_t start = 5'000'000'000ull;
	const uint64_t interval = 16'666'667ull; // 60 presents a second: generated, real, generated, real ...
	uint64_t t = start;
	for (int i = 0; i < 30; ++i) {
		stats.onGeneratedPresent(t, 2.0);
		t += interval;
		stats.onPresent(t - 20'000'000ull, t); // the real frame waited 20 ms
		t += interval;
	}
	const uint64_t last = t - interval;
	const StatsSnapshot s = stats.snapshot(last);
	CHECK_NEAR(s.fps, 60.0, 0.01);
	CHECK_NEAR(s.jitter_ms, 0.0, 0.001);
	CHECK_NEAR(s.delay_ms, 20.0, 0.001); // the generated frames are not in the mean
	CHECK_EQ(s.presented, 30ull);
	CHECK_EQ(s.generated, 30ull);
	CHECK_NEAR(s.added_delay_ms, 16.666667, 0.001); // the real frame follows its in-between frame by one refresh
	CHECK_NEAR(s.generate_ms, 2.0, 0.001);
}

TEST(stats_a_real_frame_without_a_generated_one_adds_no_delay_sample)
{
	FrameStats stats;
	stats.onPresent(1'000'000'000ull, 1'005'000'000ull);
	stats.onPresent(1'033'000'000ull, 1'038'000'000ull);
	const StatsSnapshot s = stats.snapshot(1'038'000'000ull);
	CHECK_EQ(s.generated, 0ull);
	CHECK_EQ(s.added_delay_ms, 0.0);
	CHECK_EQ(s.generate_ms, 0.0);
	CHECK_NEAR(s.delay_ms, 5.0, 0.001);
}

TEST(display_figures_are_zero_without_display_times)
{
	FrameStats stats;
	const StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.display_jitter_ms, 0.0);
	CHECK_EQ(s.display_interval_ms, 0.0);
	CHECK_EQ(s.display_delay_ms, 0.0);
	CHECK_EQ(s.displayed, 0ull);
	CHECK_EQ(s.display_missed, 0ull);
}

TEST(display_intervals_of_even_frames_have_no_jitter)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (uint32_t i = 0; i < 41; ++i) {
		stats.onDisplayed(100 + i, t, 0);
		t += 16'666'667ull;
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001);
	CHECK_NEAR(s.display_jitter_ms, 0.0, 0.001);
	CHECK_EQ(s.displayed, 41ull);
	CHECK_EQ(s.display_missed, 0ull);
}

TEST(display_jitter_is_the_spread_of_uneven_display_intervals)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (uint32_t i = 0; i < 41; ++i) { // 40 intervals, 10 ms and 23.33 ms alternate: the mean stays 16.67
		stats.onDisplayed(100 + i, t, 0);
		t += (i % 2) ? 23'333'333ull : 10'000'000ull;
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.01);
	CHECK_NEAR(s.display_jitter_ms, 6.666667, 0.05);
}

TEST(display_a_present_whose_time_was_not_seen_is_counted_and_makes_no_interval)
{
	FrameStats stats;
	const uint64_t t = 5'000'000'000ull;
	const uint64_t step = 16'666'667ull;
	stats.onDisplayed(1, t, 0);
	stats.onDisplayed(2, t + step, 0);
	stats.onDisplayed(3, t + 2 * step, 0);
	stats.onDisplayed(5, t + 4 * step, 0); // present 4 was shown, but its time was never seen
	stats.onDisplayed(6, t + 5 * step, 0);
	const StatsSnapshot s = stats.snapshot(t + 6 * step);
	CHECK_EQ(s.displayed, 5ull);
	CHECK_EQ(s.display_missed, 1ull);
	// Three intervals count (1-2, 2-3, 5-6); the 33 ms from 3 to 5 spans two presents and is no interval.
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001);
	CHECK_NEAR(s.display_jitter_ms, 0.0, 0.001);
}

TEST(display_the_same_present_again_is_ignored)
{
	FrameStats stats;
	const uint64_t t = 5'000'000'000ull;
	stats.onDisplayed(7, t, 0);
	stats.onDisplayed(7, t, 0);
	stats.onDisplayed(8, t + 16'666'667ull, 0);
	stats.onDisplayed(8, t + 16'666'667ull, 0);
	const StatsSnapshot s = stats.snapshot(t + 20'000'000ull);
	CHECK_EQ(s.displayed, 2ull);
	CHECK_EQ(s.display_missed, 0ull);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001);
}

TEST(display_a_count_that_goes_back_starts_again_without_an_interval_or_a_miss)
{
	FrameStats stats;
	const uint64_t t = 5'000'000'000ull;
	const uint64_t step = 16'666'667ull;
	stats.onDisplayed(40, t, 0);
	stats.onDisplayed(41, t + step, 0);
	stats.onDisplayed(1, t + 60 * step, 0); // a new swap chain counts from the start again
	stats.onDisplayed(2, t + 61 * step, 0);
	const StatsSnapshot s = stats.snapshot(t + 62 * step);
	CHECK_EQ(s.displayed, 4ull);
	CHECK_EQ(s.display_missed, 0ull);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001); // two intervals; the second of pause is none
	CHECK_NEAR(s.display_jitter_ms, 0.0, 0.001);
}

TEST(display_a_time_that_does_not_increase_makes_no_interval)
{
	FrameStats stats;
	const uint64_t t = 5'000'000'000ull;
	stats.onDisplayed(1, t, 0);
	stats.onDisplayed(2, t, 0); // the next present, reported with the same time
	stats.onDisplayed(3, t + 16'666'667ull, 0);
	const StatsSnapshot s = stats.snapshot(t + 20'000'000ull);
	CHECK_EQ(s.displayed, 3ull);
	CHECK_EQ(s.display_missed, 0ull);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001); // one interval, from 2 to 3
	CHECK_EQ(s.display_jitter_ms, 0.0);                  // a single interval has no spread
}

TEST(display_after_forgetting_the_last_present_the_next_one_has_no_predecessor)
{
	FrameStats stats;
	const uint64_t t = 5'000'000'000ull;
	const uint64_t step = 16'666'667ull;
	stats.onDisplayed(1, t, 0);
	stats.onDisplayed(2, t + step, 0);
	stats.forgetLastDisplayed(); // a new swap chain: its counts may by chance follow or exceed the old ones
	stats.onDisplayed(3, t + 120 * step, 0); // would be an interval of 2 seconds
	stats.onDisplayed(4, t + 121 * step, 0);
	stats.forgetLastDisplayed();
	stats.onDisplayed(9, t + 300 * step, 0); // would be 4 missed presents
	stats.onDisplayed(10, t + 301 * step, 0);
	const StatsSnapshot s = stats.snapshot(t + 302 * step);
	CHECK_EQ(s.displayed, 6ull); // the figures gathered before stay
	CHECK_EQ(s.display_missed, 0ull);
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001); // three intervals of one step
	CHECK_NEAR(s.display_jitter_ms, 0.0, 0.001);
}

TEST(display_delay_is_the_mean_from_pickup_to_the_screen_for_real_frames_only)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (uint32_t i = 0; i < 20; ++i) {
		// An in-between frame (no pickup time), then its real frame, picked up 40 ms before it is shown.
		stats.onDisplayed(2 * i + 1, t, 0);
		t += 16'666'667ull;
		stats.onDisplayed(2 * i + 2, t, t - 40'000'000ull);
		t += 16'666'667ull;
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_NEAR(s.display_delay_ms, 40.0, 0.001);
	CHECK_EQ(s.displayed, 40ull);
}

TEST(display_a_pickup_time_after_the_display_time_adds_no_delay_sample)
{
	FrameStats stats;
	stats.onDisplayed(1, 5'000'000'000ull, 5'000'000'000ull - 30'000'000ull);
	stats.onDisplayed(2, 5'033'333'333ull, 5'040'000'000ull); // impossible: ignored for the delay
	const StatsSnapshot s = stats.snapshot(5'050'000'000ull);
	CHECK_NEAR(s.display_delay_ms, 30.0, 0.001);
	CHECK_EQ(s.displayed, 2ull);
}

TEST(display_figures_cover_more_than_the_rolling_window_of_presents)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	// 600 intervals of 33.33 ms, then 400 of 16.67 ms: all 1000 count, not only the last 256.
	for (uint32_t i = 0; i < 1001; ++i) {
		stats.onDisplayed(1 + i, t, 0);
		t += i < 600 ? 33'333'333ull : 16'666'667ull;
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_EQ(s.displayed, 1001ull);
	CHECK_NEAR(s.display_interval_ms, (600 * 33.333333 + 400 * 16.666667) / 1000.0, 0.001);
}

TEST(display_restart_forgets_the_earlier_display_times)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (uint32_t i = 0; i < 30; ++i) {
		stats.onDisplayed(1 + i, t, t - 50'000'000ull);
		t += 33'333'333ull;
	}
	stats.onDisplayed(40, t, 0); // and some missed ones
	stats.restartDisplay();
	const StatsSnapshot empty = stats.snapshot(t);
	CHECK_EQ(empty.displayed, 0ull);
	CHECK_EQ(empty.display_missed, 0ull);
	CHECK_EQ(empty.display_interval_ms, 0.0);
	CHECK_EQ(empty.display_delay_ms, 0.0);
	for (uint32_t i = 0; i < 20; ++i) {
		t += 16'666'667ull;
		stats.onDisplayed(41 + i, t, t - 20'000'000ull);
	}
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_EQ(s.displayed, 20ull);
	CHECK_EQ(s.display_missed, 0ull); // the first present after the restart has no predecessor
	CHECK_NEAR(s.display_interval_ms, 16.666667, 0.001);
	CHECK_NEAR(s.display_jitter_ms, 0.0, 0.001);
	CHECK_NEAR(s.display_delay_ms, 20.0, 0.001);
}

TEST(stats_count_the_waits_that_timed_out_and_keep_the_count_across_a_display_restart)
{
	FrameStats stats;
	CHECK_EQ(stats.snapshot(1'000'000'000ull).pace_timeouts, 0ull);
	stats.onPaceTimeout();
	stats.onPaceTimeout();
	stats.onPaceTimeout();
	CHECK_EQ(stats.snapshot(1'000'000'000ull).pace_timeouts, 3ull);
	stats.restartDisplay();
	CHECK_EQ(stats.snapshot(1'000'000'000ull).pace_timeouts, 3ull);
}

TEST(stats_a_generated_frame_far_before_the_real_one_is_not_one_group)
{
	FrameStats stats;
	stats.onGeneratedPresent(1'000'000'000ull, 1.0);
	stats.onPresent(1'500'000'000ull, 1'600'000'000ull); // 600 ms later: another group, no sample
	const StatsSnapshot s = stats.snapshot(1'600'000'000ull);
	CHECK_EQ(s.added_delay_ms, 0.0);
}

TEST(stats_count_the_in_between_frames_left_out_apart_from_the_dropped_ones)
{
	FrameStats stats;
	CHECK_EQ(stats.snapshot(1'000'000'000ull).generation_skips, 0ull);
	stats.onGenerationSkip();
	stats.onGenerationSkip();
	stats.onPresent(1'000'000'000ull, 1'030'000'000ull);
	const StatsSnapshot s = stats.snapshot(1'030'000'000ull);
	CHECK_EQ(s.generation_skips, 2ull);
	CHECK_EQ(s.dropped, 0ull);
	CHECK_EQ(s.presented, 1ull);
	stats.restartDisplay();
	CHECK_EQ(stats.snapshot(1'030'000'000ull).generation_skips, 2ull); // a running count, like the timeouts
}

TEST(stats_carry_the_catch_ups_figures_and_keep_them_across_a_display_restart)
{
	FrameStats stats;
	CHECK_EQ(stats.snapshot(1'000'000'000ull).generation_skips_wasted, 0ull);
	CHECK_EQ(stats.snapshot(1'000'000'000ull).catch_up_limit_ns, 0ull);
	stats.setCatchUp(2, 8'000'000);
	StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.generation_skips_wasted, 2ull);
	CHECK_EQ(s.catch_up_limit_ns, 8'000'000ull);
	stats.restartDisplay();
	s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.generation_skips_wasted, 2ull);
	CHECK_EQ(s.catch_up_limit_ns, 8'000'000ull);
}

TEST(stats_count_the_display_rules_skips_in_the_total_and_carry_its_figures)
{
	FrameStats stats;
	stats.onGenerationSkip();
	stats.onGenerationSkip(true);
	stats.onGenerationSkip(true);
	stats.setDisplayCatchUp(1, 40'000'000, 123456789ull);
	StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.generation_skips, 3ull);
	CHECK_EQ(s.generation_skips_display, 2ull);
	CHECK_EQ(s.generation_skips_display_wasted, 1ull);
	CHECK_EQ(s.catch_up_display_limit_ns, 40'000'000ull);
	CHECK_EQ(s.catch_up_display_off_since_ns, 123456789ull);
	stats.restartDisplay();
	s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.generation_skips_display, 2ull);
	CHECK_EQ(s.catch_up_display_limit_ns, 40'000'000ull);
	CHECK_EQ(s.catch_up_display_off_since_ns, 123456789ull);
}

TEST(frame_stats_scaling_starts_with_bilinear_and_no_time)
{
	yavcu::FrameStats stats;
	const yavcu::StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK(s.scaling_filter == yavcu::ScalingFilter::Bilinear);
	CHECK_EQ(s.scaling_fell_back, false);
	CHECK_EQ(s.scaling_ms, 0.0);
	CHECK_EQ(s.scaling_timed, 0ull);
	CHECK_EQ(s.scaling_failed, 0u);
}

TEST(frame_stats_scaling_time_is_the_mean_of_the_filter_in_use)
{
	yavcu::FrameStats stats;
	stats.onScalingUsed(yavcu::ScalingFilter::Fsr1, false);
	stats.onScalingTime(yavcu::ScalingFilter::Fsr1, 0.4);
	stats.onScalingTime(yavcu::ScalingFilter::Fsr1, 0.4);
	stats.onScalingTime(yavcu::ScalingFilter::Fsr1, 0.6);
	yavcu::StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK(s.scaling_filter == yavcu::ScalingFilter::Fsr1);
	CHECK_NEAR(s.scaling_ms, 1.4 / 3.0, 1e-9);
	CHECK_EQ(s.scaling_timed, 3ull);
	// A time of another filter (a present drawn before a switch) starts the mean again and is not shown for this one.
	stats.onScalingTime(yavcu::ScalingFilter::Bilinear, 0.1);
	s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.scaling_ms, 0.0);
	CHECK_EQ(s.scaling_timed, 0ull);
	stats.onScalingUsed(yavcu::ScalingFilter::Bilinear, false);
	s = stats.snapshot(1'000'000'000ull);
	CHECK_NEAR(s.scaling_ms, 0.1, 1e-9);
	CHECK_EQ(s.scaling_timed, 1ull);
	stats.onScalingUsed(yavcu::ScalingFilter::Lanczos, true);
	CHECK_EQ(stats.snapshot(1'000'000'000ull).scaling_fell_back, true);
}

TEST(frame_stats_scaling_restart_forgets_the_time_and_keeps_the_filter)
{
	yavcu::FrameStats stats;
	stats.onScalingUsed(yavcu::ScalingFilter::Fsr1, false);
	stats.onScalingTime(yavcu::ScalingFilter::Fsr1, 0.4);
	stats.restartScalingTime();
	yavcu::StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK(s.scaling_filter == yavcu::ScalingFilter::Fsr1);
	CHECK_EQ(s.scaling_ms, 0.0);
	CHECK_EQ(s.scaling_timed, 0ull);
	// A new measurement of the same filter counts from one again.
	stats.onScalingTime(yavcu::ScalingFilter::Fsr1, 0.5);
	s = stats.snapshot(1'000'000'000ull);
	CHECK_NEAR(s.scaling_ms, 0.5, 1e-9);
	CHECK_EQ(s.scaling_timed, 1ull);
}

TEST(frame_stats_scaling_failures_are_a_mask)
{
	yavcu::FrameStats stats;
	stats.onScalingFailed(yavcu::ScalingFilter::Nis);
	stats.onScalingFailed(yavcu::ScalingFilter::Xbr);
	stats.onScalingFailed(yavcu::ScalingFilter::Nis);
	CHECK_EQ(stats.snapshot(1'000'000'000ull).scaling_failed, (1u << 7) | (1u << 10));
}

TEST(frame_stats_repeat_figures_are_counted_in_bins_apart_for_repeats_and_new_frames)
{
	FrameStats stats;
	stats.onRepeatFigures(yavcu::BlockDiffFigures{100, 0, 0});    // a repeat, bin 0
	stats.onRepeatFigures(yavcu::BlockDiffFigures{100, 100, 0});  // a repeat at 1.6 levels, bin 4 (at most 2)
	stats.onRepeatFigures(yavcu::BlockDiffFigures{100, 1600, 3}); // a new frame at 25 levels, bin 8 (at most 32)
	stats.onRepeatFigures(yavcu::BlockDiffFigures{0, 0, 0});      // nothing compared: not counted
	const StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.repeat_compared, 3u);
	CHECK_EQ(s.repeat_bins[0], 1u);
	CHECK_EQ(s.repeat_bins[4], 1u);
	CHECK_EQ(s.new_bins[8], 1u);
	uint64_t total = 0;
	for (int i = 0; i < yavcu::kRepeatBins; ++i)
		total += s.repeat_bins[(size_t)i] + s.new_bins[(size_t)i];
	CHECK_EQ(total, 3u);
	stats.restartRepeatFigures();
	const StatsSnapshot r = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(r.repeat_compared, 0u);
	CHECK_EQ(r.repeat_bins[0], 0u);
	CHECK_EQ(r.new_bins[8], 0u);
}

TEST(frame_stats_adaptive_counts_pictures_as_presented_and_presents_in_the_rate)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (int i = 0; i < 60; ++i) {
		stats.onAdaptivePicture(i % 3 != 0); // 60 pictures, 20 of them new
		stats.onAdaptivePresent(t, t - 70'000'000ull, i % 3 != 0, true, 54'000'000ull); // 70 ms from the moment's pickup
		t += 16'666'667ull;
	}
	const StatsSnapshot s = stats.snapshot(t - 16'666'667ull);
	CHECK_EQ(s.presented, 60u); // every picture taken in counts as one that reached the output
	CHECK_EQ(s.generated, 40u);
	CHECK_EQ(s.adaptive_repeats, 40u);
	CHECK_EQ(s.adaptive_new_frames, 20u);
	CHECK(s.adaptive);
	CHECK_NEAR(s.fps, 60.0, 0.01); // the presents
	CHECK_NEAR(s.adaptive_shown_fps, 60.0, 0.01);
	CHECK_NEAR(s.delay_ms, 70.0, 0.01);
	CHECK_NEAR(s.adaptive_delay_mean_ms, 54.0, 0.001);
}

TEST(frame_stats_last_frame_is_the_last_source_frame_not_adaptives_last_present)
{
	FrameStats stats;
	CHECK_EQ(stats.snapshot(1'000'000'000ull).last_frame_ns, 0ull);
	stats.onPresent(1'000'000'000ull, 1'010'000'000ull);
	CHECK_EQ(stats.snapshot(1'010'000'000ull).last_frame_ns, 1'010'000'000ull);
	stats.onAdaptivePicture(false, 2'000'000'000ull);
	// Adaptive goes on presenting at every refresh when the capture sends nothing more (a lost signal): the last frame stays.
	uint64_t t = 2'010'000'000ull;
	for (int i = 0; i < 120; ++i, t += 16'666'667ull)
		stats.onAdaptivePresent(t, 1'990'000'000ull, false, false, 20'000'000ull);
	const StatsSnapshot s = stats.snapshot(t);
	CHECK_EQ(s.last_frame_ns, 2'000'000'000ull);
	CHECK(s.last_present_ns > 3'000'000'000ull);
	stats.onAdaptivePicture(true); // no arrival time: left as it is
	CHECK_EQ(stats.snapshot(t).last_frame_ns, 2'000'000'000ull);
}

TEST(frame_stats_adaptive_shown_rate_counts_only_new_pictures)
{
	FrameStats stats;
	uint64_t t = 5'000'000'000ull;
	for (int i = 0; i < 61; ++i) {
		// A target of 30 on a 60 Hz monitor: every second present shows the same picture again.
		stats.onAdaptivePresent(t, t - 10'000'000ull, false, i % 2 == 0, 30'000'000ull);
		t += 16'666'667ull;
	}
	const StatsSnapshot s = stats.snapshot(t - 16'666'667ull);
	CHECK_NEAR(s.adaptive_shown_fps, 30.0, 0.01);
	CHECK_NEAR(s.fps, 60.0, 0.01);
}

TEST(frame_stats_adaptive_figures_and_generator_time_restart_with_adaptive)
{
	FrameStats stats;
	stats.setAdaptiveFigures(20.0, 54'000'000ull, true, 2);
	stats.onGeneratorTime(1.0);
	stats.onGeneratorTime(2.0);
	StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK(s.adaptive);
	CHECK_NEAR(s.adaptive_real_fps, 20.0, 1e-9);
	CHECK_NEAR(s.adaptive_delay_ms, 54.0, 1e-9);
	CHECK(s.adaptive_generating);
	CHECK_EQ(s.adaptive_hitches, 2u);
	CHECK_NEAR(s.generator_ms, 1.5, 1e-9);
	CHECK_EQ(s.generator_timed, 2u);
	stats.restartAdaptive();
	s = stats.snapshot(1'000'000'000ull);
	CHECK(!s.adaptive);
	CHECK_EQ(s.adaptive_real_fps, 0.0);
	CHECK_EQ(s.generator_timed, 0u);
	CHECK_EQ(s.generator_ms, 0.0);
	stats.onGeneratorTime(3.0);
	stats.restartGeneratorTime();
	CHECK_EQ(stats.snapshot(1'000'000'000ull).generator_timed, 0u);
}

TEST(frame_stats_adaptive_target_and_hold_restart_with_adaptive)
{
	FrameStats stats;
	StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.adaptive_target_fps, 0.0);
	CHECK(!s.adaptive_held);
	stats.setAdaptiveTarget(60.0, true);
	s = stats.snapshot(1'000'000'000ull);
	CHECK_NEAR(s.adaptive_target_fps, 60.0, 1e-9);
	CHECK(s.adaptive_held);
	stats.restartAdaptive();
	s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.adaptive_target_fps, 0.0);
	CHECK(!s.adaptive_held);
}

TEST(frame_stats_generator_times_of_new_pair_frames_have_their_own_median_and_largest)
{
	// A frame that computed its pair's motion fields costs more than one made from fields already made: the times of those
	// frames are kept apart (the last 64), their median and the largest beside the mean of all.
	FrameStats stats;
	stats.onGeneratorTime(0.5);
	stats.onGeneratorTime(4.0, true);
	stats.onGeneratorTime(0.5);
	stats.onGeneratorTime(6.0, true);
	stats.onGeneratorTime(5.0, true);
	StatsSnapshot s = stats.snapshot(1'000'000'000ull);
	CHECK_NEAR(s.generator_ms, 3.2, 1e-9);
	CHECK_EQ(s.generator_timed, 5u);
	CHECK_EQ(s.generator_new_pair_timed, 3u);
	CHECK_NEAR(s.generator_new_pair_median_ms, 5.0, 1e-9);
	CHECK_NEAR(s.generator_new_pair_max_ms, 6.0, 1e-9);
	// Only the last 64 count: 64 more of 1 ms leave the 6 ms out.
	for (int i = 0; i < 64; ++i)
		stats.onGeneratorTime(1.0, true);
	s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.generator_new_pair_timed, 67u);
	CHECK_NEAR(s.generator_new_pair_median_ms, 1.0, 1e-9);
	CHECK_NEAR(s.generator_new_pair_max_ms, 1.0, 1e-9);
	stats.restartAdaptive();
	s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.generator_new_pair_timed, 0u);
	CHECK_EQ(s.generator_new_pair_median_ms, 0.0);
	CHECK_EQ(s.generator_new_pair_max_ms, 0.0);
	stats.onGeneratorTime(2.0, true);
	stats.restartGeneratorTime();
	s = stats.snapshot(1'000'000'000ull);
	CHECK_EQ(s.generator_new_pair_timed, 0u);
	CHECK_EQ(s.generator_new_pair_max_ms, 0.0);
}

TEST(frame_stats_adaptive_delay_mean_restarts_with_the_display_figures)
{
	FrameStats stats;
	stats.onAdaptivePresent(5'000'000'000ull, 4'900'000'000ull, true, true, 60'000'000ull);
	stats.onAdaptivePresent(5'016'666'667ull, 4'916'666'667ull, true, true, 40'000'000ull);
	CHECK_NEAR(stats.snapshot(5'100'000'000ull).adaptive_delay_mean_ms, 50.0, 1e-9);
	stats.restartDisplay();
	CHECK_EQ(stats.snapshot(5'100'000'000ull).adaptive_delay_mean_ms, 0.0);
	stats.onAdaptivePresent(5'033'333'334ull, 4'933'333'334ull, true, true, 54'000'000ull);
	CHECK_NEAR(stats.snapshot(5'100'000'000ull).adaptive_delay_mean_ms, 54.0, 1e-9);
}

TEST(frame_stats_carry_the_catch_ups_repeated_skips_across_a_display_restart)
{
	FrameStats stats;
	stats.setCatchUpRepeated(3);
	CHECK_EQ(stats.snapshot(1'000'000'000ull).generation_skips_repeated, 3u);
	stats.restartDisplay();
	CHECK_EQ(stats.snapshot(1'000'000'000ull).generation_skips_repeated, 3u);
}

TEST(frame_stats_limited_frames_are_counted_apart)
{
	yavcu::FrameStats stats;
	stats.onLimited(2);
	stats.onLimited(3);
	stats.onDropped(1);
	const yavcu::StatsSnapshot s = stats.snapshot(0);
	CHECK_EQ(s.limited, (uint64_t)5);
	CHECK_EQ(s.dropped, (uint64_t)1);
	CHECK_EQ(s.presented, (uint64_t)0);
}
