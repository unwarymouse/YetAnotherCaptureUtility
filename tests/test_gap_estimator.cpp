// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <random>
#include <vector>
#include "check.h"
#include "core/gap_estimator.h"

using yavcu::GapEstimator;

namespace {

constexpr uint64_t k30 = 33'333'333ull;    // 30 fps
constexpr uint64_t k2997 = 33'366'667ull;  // 29.97 fps
constexpr uint64_t k5994 = 16'683'333ull;  // 59.94 fps
constexpr uint64_t kStart = 5'000'000'000ull;

uint64_t Feed(GapEstimator &gaps, const std::vector<uint64_t> &timestamps)
{
	uint64_t missing = 0;
	for (uint64_t ts : timestamps)
		missing += gaps.onFrame(ts);
	return missing;
}

// Frames n = first .. last - 1 on a steady grid, except the indices in `skip`.
void AddGrid(std::vector<uint64_t> *out, uint64_t base, uint64_t interval, int first, int last,
	     const std::vector<int> &skip = {})
{
	for (int n = first; n < last; ++n) {
		bool skipped = false;
		for (int s : skip)
			skipped = skipped || s == n;
		if (!skipped)
			out->push_back(base + (uint64_t)n * interval);
	}
}

} // namespace

TEST(gaps_steady_stream_counts_nothing)
{
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k30, 0, 300);
	GapEstimator nominal;
	nominal.reset(k30);
	CHECK_EQ(Feed(nominal, ts), 0ull);
	GapEstimator learning;
	learning.reset();
	CHECK_EQ(Feed(learning, ts), 0ull);
}

TEST(gaps_one_missing_frame_counts_one)
{
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k30, 0, 60, {30});
	GapEstimator gaps;
	gaps.reset(k30);
	CHECK_EQ(Feed(gaps, ts), 1ull);
}

TEST(gaps_two_missing_frames_in_a_row_count_two)
{
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k30, 0, 60, {30, 31});
	GapEstimator gaps;
	gaps.reset(k30);
	CHECK_EQ(Feed(gaps, ts), 2ull);
}

TEST(gaps_one_early_timestamp_does_not_make_later_frames_count)
{
	// Frame 20 arrives at two thirds of the interval after frame 19; the grid then goes on.
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k30, 0, 20);
	ts.push_back(kStart + 19 * k30 + k30 * 2 / 3);
	AddGrid(&ts, kStart, k30, 21, 300);
	GapEstimator learning;
	learning.reset();
	CHECK_EQ(Feed(learning, ts), 0ull);
	GapEstimator nominal;
	nominal.reset(k30);
	CHECK_EQ(Feed(nominal, ts), 0ull);
}

TEST(gaps_an_interruption_of_ten_seconds_counts_nothing)
{
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k30, 0, 30);
	AddGrid(&ts, kStart + 10'000'000'000ull, k30, 30, 300);
	GapEstimator nominal;
	nominal.reset(k30);
	CHECK_EQ(Feed(nominal, ts), 0ull);
	GapEstimator learning;
	learning.reset();
	CHECK_EQ(Feed(learning, ts), 0ull);
	// Counting resumes once the estimator has learned again.
	std::vector<uint64_t> more;
	AddGrid(&more, kStart + 10'000'000'000ull, k30, 300, 340, {320});
	CHECK_EQ(Feed(nominal, more), 1ull);
	CHECK_EQ(Feed(learning, more), 1ull);
}

TEST(gaps_more_than_ten_intervals_is_an_interruption)
{
	// 12 intervals at 59.94 fps is 200 ms: under 250 ms, but more than ten intervals.
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k5994, 0, 60, {30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40});
	GapEstimator gaps;
	gaps.reset(k5994);
	CHECK_EQ(Feed(gaps, ts), 0ull);
}

TEST(gaps_more_than_250_ms_is_an_interruption)
{
	// At 10 fps, three intervals (300 ms) are an interruption, not two missing frames.
	const uint64_t interval = 100'000'000ull;
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, interval, 0, 40, {20, 21});
	GapEstimator gaps;
	gaps.reset(interval);
	CHECK_EQ(Feed(gaps, ts), 0ull);
}

TEST(gaps_learning_counts_nothing_for_eight_deltas_then_finds_a_missing_frame)
{
	// Without a nominal interval: a gap in the first eight deltas is not counted, a later one is.
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k30, 0, 40, {3, 30});
	GapEstimator gaps;
	gaps.reset();
	std::vector<uint64_t> first(ts.begin(), ts.begin() + 9); // eight deltas, the gap among them
	std::vector<uint64_t> rest(ts.begin() + 9, ts.end());
	CHECK_EQ(Feed(gaps, first), 0ull);
	CHECK_EQ(Feed(gaps, rest), 1ull);
}

TEST(gaps_a_backwards_or_repeated_timestamp_counts_nothing)
{
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k30, 0, 30);
	ts.push_back(kStart + 26 * k30); // backwards by three intervals
	AddGrid(&ts, kStart, k30, 30, 60);
	ts.push_back(kStart + 59 * k30); // repeated
	AddGrid(&ts, kStart, k30, 60, 120);
	GapEstimator nominal;
	nominal.reset(k30);
	CHECK_EQ(Feed(nominal, ts), 0ull);
	GapEstimator learning;
	learning.reset();
	CHECK_EQ(Feed(learning, ts), 0ull);
}

TEST(gaps_ntsc_rates_with_jitter_count_nothing)
{
	for (uint64_t interval : {k2997, k5994}) {
		std::mt19937 random(1234);
		std::uniform_int_distribution<int64_t> jitter(-1'000'000, 1'000'000); // plus or minus 1 ms
		std::vector<uint64_t> ts;
		for (int n = 0; n < 1000; ++n)
			ts.push_back((uint64_t)((int64_t)(kStart + (uint64_t)n * interval) + jitter(random)));
		GapEstimator nominal;
		nominal.reset(interval);
		CHECK_EQ(Feed(nominal, ts), 0ull);
		GapEstimator learning;
		learning.reset();
		CHECK_EQ(Feed(learning, ts), 0ull);
	}
}

TEST(gaps_reset_starts_over)
{
	GapEstimator gaps;
	gaps.reset(k30);
	std::vector<uint64_t> ts;
	AddGrid(&ts, kStart, k30, 0, 30);
	CHECK_EQ(Feed(gaps, ts), 0ull);
	// A new source at another rate and clock: the first frames after the reset are not compared with
	// the old source's last timestamp.
	gaps.reset(k5994);
	std::vector<uint64_t> next;
	AddGrid(&next, kStart + 2 * k30, k5994, 0, 60, {40});
	CHECK_EQ(Feed(gaps, next), 1ull);
}
