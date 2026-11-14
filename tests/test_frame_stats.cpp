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
	CHECK_EQ(s.fps, 60.0);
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
	stats.onPresent(0, 1'000'000'000ull);
	stats.onPresent(0, 1'500'000'000ull);
	stats.onPresent(0, 3'000'000'000ull);
	CHECK_EQ(stats.snapshot(3'200'000'000ull).fps, 1.0);
}

TEST(stats_add_up_dropped_frames)
{
	FrameStats stats;
	stats.onDropped(2);
	stats.onDropped(3);
	CHECK_EQ(stats.snapshot(0).dropped, 5ull);
}
