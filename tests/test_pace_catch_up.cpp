// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/pace_catch_up.h"

using namespace yavcu;

namespace {

constexpr uint64_t kMs = 1'000'000ull;
constexpr uint64_t kSecond = 1'000'000'000ull;
constexpr uint64_t kFrame = 33 * kMs; // one source frame at 30 fps

// Source frames one after the other, 33 ms apart, starting at 5 s.
struct Run {
	PaceCatchUp catch_up;
	uint64_t now = 5 * kSecond;
	bool frame(uint64_t lag_ns)
	{
		const bool result = catch_up.onFrame(lag_ns, now);
		now += kFrame;
		return result;
	}
};

} // namespace

TEST(catch_up_no_true_below_4_ms)
{
	Run r;
	for (int i = 0; i < 20; ++i)
		CHECK(!r.frame(4 * kMs - 1));
	CHECK(!r.frame(0));
}

TEST(catch_up_3_9_ms_four_times_gives_no_true_and_4_ms_four_times_gives_true)
{
	Run r;
	for (int i = 0; i < 4; ++i)
		CHECK(!r.frame(3'900'000ull));
	Run q;
	CHECK(!q.frame(4 * kMs));
	CHECK(!q.frame(4 * kMs));
	CHECK(!q.frame(4 * kMs));
	CHECK(q.frame(4 * kMs));
}

TEST(catch_up_true_on_the_fourth_of_four_lags_over_the_limit)
{
	Run r;
	CHECK(!r.frame(4 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(7 * kMs));
	CHECK(r.frame(4 * kMs));
}

TEST(catch_up_a_lag_below_the_limit_starts_the_count_again)
{
	Run r;
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(kMs)); // the fourth is too small: the three before it no longer count
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(r.frame(5 * kMs)); // four new ones
}

TEST(catch_up_true_at_once_at_12_ms)
{
	Run r;
	CHECK(!r.frame(12 * kMs - 1));
	Run d;
	CHECK(d.frame(12 * kMs));
	Run e;
	CHECK(e.frame(40 * kMs));
}

TEST(catch_up_the_count_starts_again_after_a_true)
{
	Run r;
	CHECK(r.frame(20 * kMs));
	CHECK(!r.frame(5 * kMs)); // the lags before the true are forgotten
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(r.frame(5 * kMs));
}

TEST(catch_up_a_far_lag_clears_the_earlier_ones_too)
{
	Run r;
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(r.frame(12 * kMs));
	CHECK(!r.frame(5 * kMs)); // not the 4th of four: the first three were cleared by the true
}

TEST(catch_up_the_second_rule_fires_at_most_once_a_second)
{
	Run r;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(5 * kMs));
	const uint64_t true_ns = r.now;
	CHECK(r.frame(5 * kMs)); // the fourth: true
	// Four more lags within the second (and more after them): no true.
	while (r.now < true_ns + kSecond - kFrame)
		CHECK(!r.frame(5 * kMs));
	// The lags were remembered meanwhile: the first frame at or after 1 second is the true.
	CHECK_EQ(r.catch_up.onFrame(5 * kMs, true_ns + kSecond - 1), false);
	CHECK_EQ(r.catch_up.onFrame(5 * kMs, true_ns + kSecond), true);
	// And the count starts again after it.
	CHECK(!r.catch_up.onFrame(5 * kMs, true_ns + kSecond + 1));
}

TEST(catch_up_after_the_second_the_four_lags_must_still_be_in_a_row)
{
	Run r;
	for (int i = 0; i < 3; ++i)
		r.frame(5 * kMs);
	const uint64_t true_ns = r.now;
	CHECK(r.frame(5 * kMs));
	CHECK(!r.catch_up.onFrame(5 * kMs, true_ns + 100 * kMs));
	CHECK(!r.catch_up.onFrame(kMs, true_ns + 200 * kMs)); // below the limit: the count starts again
	CHECK(!r.catch_up.onFrame(5 * kMs, true_ns + kSecond));
	CHECK(!r.catch_up.onFrame(5 * kMs, true_ns + kSecond + kFrame));
	CHECK(!r.catch_up.onFrame(5 * kMs, true_ns + kSecond + 2 * kFrame));
	CHECK(r.catch_up.onFrame(5 * kMs, true_ns + kSecond + 3 * kFrame));
}

TEST(catch_up_a_far_lag_inside_that_second_gives_true_at_once)
{
	Run r;
	for (int i = 0; i < 3; ++i)
		r.frame(5 * kMs);
	CHECK(r.frame(5 * kMs)); // the second rule's true
	CHECK(!r.frame(5 * kMs));
	CHECK(r.frame(12 * kMs)); // not limited
	CHECK(r.frame(30 * kMs));
}

TEST(catch_up_reset_forgets_the_lags_and_the_time_limit)
{
	Run r;
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	r.catch_up.reset();
	CHECK(!r.frame(5 * kMs)); // would have been the fourth
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(r.frame(5 * kMs));
	r.catch_up.reset(); // the time of the last true is forgotten too
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(r.frame(5 * kMs)); // within a second of the last true, but reset
}

TEST(catch_up_lag_is_the_wait_less_the_processing)
{
	// pickup 0, popped 1 ms, acquired 3 ms, wait ended at 20 ms: waited 20 ms, processing 2 ms.
	CHECK_EQ(PaceLagNs(1000 * kMs, 1020 * kMs, 1001 * kMs, 1003 * kMs), 18 * kMs);
	// Nothing to take off: popped and acquired together.
	CHECK_EQ(PaceLagNs(1000 * kMs, 1015 * kMs, 1001 * kMs, 1001 * kMs), 15 * kMs);
}

TEST(catch_up_lag_is_never_below_zero)
{
	// The pickup is after the end of the wait.
	CHECK_EQ(PaceLagNs(1010 * kMs, 1005 * kMs, 1011 * kMs, 1012 * kMs), 0u);
	// The processing took longer than the whole wait.
	CHECK_EQ(PaceLagNs(1000 * kMs, 1004 * kMs, 1001 * kMs, 1008 * kMs), 0u);
	// The same instant.
	CHECK_EQ(PaceLagNs(1000 * kMs, 1000 * kMs, 1000 * kMs, 1000 * kMs), 0u);
	// Acquired before popped (clock oddity): no processing time is taken off, no wrap.
	CHECK_EQ(PaceLagNs(1000 * kMs, 1010 * kMs, 1005 * kMs, 1004 * kMs), 10 * kMs);
}
