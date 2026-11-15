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
	// Four more lags within the second (and more after them): no true. They are 9 ms: at or above the limit
	// that the skip's look raises to 6 ms when four of them follow it.
	while (r.now < true_ns + kSecond - kFrame)
		CHECK(!r.frame(9 * kMs));
	// The lags were remembered meanwhile: the first frame at or after 1 second is the true.
	CHECK_EQ(r.catch_up.onFrame(9 * kMs, true_ns + kSecond - 1), false);
	CHECK_EQ(r.catch_up.onFrame(9 * kMs, true_ns + kSecond), true);
	// And the count starts again after it.
	CHECK(!r.catch_up.onFrame(9 * kMs, true_ns + kSecond + 1));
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

namespace {

// The second rule's true: three lags below it, then the fourth. Returns the time of the true.
uint64_t Fire(Run &r, uint64_t lag_ns)
{
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(lag_ns));
	const uint64_t at = r.now;
	CHECK(r.frame(lag_ns));
	return at;
}

} // namespace

TEST(catch_up_the_limit_starts_at_4_ms)
{
	Run r;
	CHECK_EQ(r.catch_up.limitNs(), 4 * kMs);
	CHECK_EQ(r.catch_up.wastedSkips(), 0u);
}

TEST(catch_up_a_skip_followed_by_four_lags_at_the_limit_raises_it_by_2_ms)
{
	Run r;
	Fire(r, 5 * kMs);
	for (int i = 0; i < 3; ++i) {
		CHECK(!r.frame(4 * kMs));
		CHECK_EQ(r.catch_up.limitNs(), 4 * kMs); // not yet: four lags are looked at
	}
	CHECK(!r.frame(4 * kMs)); // the fourth: the skip did not hold
	CHECK_EQ(r.catch_up.limitNs(), 6 * kMs);
	CHECK_EQ(r.catch_up.wastedSkips(), 1u);
	// Only one raise for this skip.
	for (int i = 0; i < 6; ++i)
		r.frame(9 * kMs);
	CHECK_EQ(r.catch_up.limitNs(), 6 * kMs);
	CHECK_EQ(r.catch_up.wastedSkips(), 1u);
}

TEST(catch_up_a_lag_below_the_limit_within_the_four_after_a_skip_does_not_raise_it)
{
	Run r;
	Fire(r, 5 * kMs);
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(3 * kMs)); // the skip held
	for (int i = 0; i < 5; ++i)
		CHECK(!r.frame(5 * kMs));
	CHECK_EQ(r.catch_up.limitNs(), 4 * kMs);
	CHECK_EQ(r.catch_up.wastedSkips(), 0u);
}

TEST(catch_up_the_raised_limit_is_the_one_the_rule_uses)
{
	Run r;
	Fire(r, 5 * kMs);
	for (int i = 0; i < 4; ++i)
		r.frame(5 * kMs);
	CHECK_EQ(r.catch_up.limitNs(), 6 * kMs);
	r.now += 2 * kSecond;
	for (int i = 0; i < 20; ++i)
		CHECK(!r.frame(5 * kMs + 999'999)); // between 4 and 6 ms: no longer fires
	r.now += 2 * kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(6 * kMs));
	CHECK(r.frame(6 * kMs));
}

TEST(catch_up_the_limit_stops_at_12_ms)
{
	Run r;
	for (int round = 0; round < 6; ++round) {
		r.now += 2 * kSecond; // clear of the once-a-second limit
		if (r.catch_up.limitNs() >= 12 * kMs)
			break;
		const uint64_t lag = r.catch_up.limitNs();
		Fire(r, lag);
		for (int i = 0; i < 4; ++i)
			r.frame(lag);
	}
	CHECK_EQ(r.catch_up.limitNs(), 12 * kMs);
	CHECK_EQ(r.catch_up.wastedSkips(), 4u); // 4 -> 6 -> 8 -> 10 -> 12
	// At 12 ms the second rule cannot fire before the first.
	r.now += 2 * kSecond;
	for (int i = 0; i < 10; ++i)
		CHECK(!r.frame(12 * kMs - 1));
	CHECK(r.frame(12 * kMs));
	CHECK_EQ(r.catch_up.limitNs(), 12 * kMs);
}

TEST(catch_up_reset_puts_the_limit_back_and_forgets_a_pending_look)
{
	Run r;
	Fire(r, 5 * kMs);
	CHECK(!r.frame(5 * kMs));
	CHECK(!r.frame(5 * kMs));
	r.catch_up.reset(); // the look is gone
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(5 * kMs)); // would have been the 3rd and 4th of the look
	CHECK_EQ(r.catch_up.limitNs(), 4 * kMs);
	CHECK_EQ(r.catch_up.wastedSkips(), 0u);

	Run q;
	Fire(q, 5 * kMs);
	for (int i = 0; i < 4; ++i)
		q.frame(5 * kMs);
	CHECK_EQ(q.catch_up.limitNs(), 6 * kMs);
	q.catch_up.reset();
	CHECK_EQ(q.catch_up.limitNs(), 4 * kMs);
	CHECK_EQ(q.catch_up.wastedSkips(), 1u); // a running count: reset keeps it
}

TEST(catch_up_a_12_ms_true_neither_starts_nor_cancels_a_look)
{
	// Not started: a true by the 12 ms rule alone does not make the lags after it a look.
	Run a;
	CHECK(a.frame(20 * kMs));
	for (int i = 0; i < 3; ++i)
		CHECK(!a.frame(5 * kMs));
	CHECK_EQ(a.catch_up.wastedSkips(), 0u);
	CHECK_EQ(a.catch_up.limitNs(), 4 * kMs);

	// Not cancelled, and not one of the four lags: the look goes on after it.
	Run b;
	Fire(b, 5 * kMs);
	CHECK(!b.frame(5 * kMs));
	CHECK(b.frame(12 * kMs));
	CHECK(!b.frame(5 * kMs));
	CHECK(!b.frame(5 * kMs));
	CHECK_EQ(b.catch_up.limitNs(), 4 * kMs); // three lags counted so far
	CHECK(!b.frame(5 * kMs));
	CHECK_EQ(b.catch_up.limitNs(), 6 * kMs);
	CHECK_EQ(b.catch_up.wastedSkips(), 1u);
}

TEST(catch_up_a_time_before_the_last_true_counts_as_too_soon)
{
	PaceCatchUp c;
	const uint64_t at = 10 * kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!c.onFrame(5 * kMs, at - 4 * kFrame + (uint64_t)i * kFrame));
	CHECK(c.onFrame(5 * kMs, at)); // a true at `at`
	// A clock reading before it (an unsigned difference would wrap and look like a long time ago).
	for (int i = 0; i < 8; ++i)
		CHECK(!c.onFrame(9 * kMs, at - kSecond + (uint64_t)i));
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
