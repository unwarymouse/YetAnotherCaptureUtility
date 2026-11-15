// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/pace_catch_up.h"

using namespace yavcu;

namespace {

constexpr uint64_t kMs = 1'000'000ull;

} // namespace

TEST(catch_up_no_true_below_2_ms)
{
	PaceCatchUp c;
	for (int i = 0; i < 20; ++i)
		CHECK(!c.onFrame(2 * kMs - 1));
	CHECK(!c.onFrame(0));
}

TEST(catch_up_true_on_the_fourth_of_four_lags_of_2_ms)
{
	PaceCatchUp c;
	CHECK(!c.onFrame(2 * kMs));
	CHECK(!c.onFrame(5 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(c.onFrame(2 * kMs));
}

TEST(catch_up_a_lag_below_2_ms_starts_the_count_again)
{
	PaceCatchUp c;
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(kMs)); // the fourth is too small: the three before it no longer count
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(c.onFrame(3 * kMs)); // four new ones
}

TEST(catch_up_true_at_once_at_12_ms)
{
	PaceCatchUp c;
	CHECK(!c.onFrame(12 * kMs - 1));
	PaceCatchUp d;
	CHECK(d.onFrame(12 * kMs));
	PaceCatchUp e;
	CHECK(e.onFrame(40 * kMs));
}

TEST(catch_up_the_count_starts_again_after_a_true)
{
	PaceCatchUp c;
	CHECK(c.onFrame(20 * kMs));
	CHECK(!c.onFrame(3 * kMs)); // the lags before the true are forgotten
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs)); // and again after the true of the second rule
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(c.onFrame(3 * kMs));
}

TEST(catch_up_a_far_lag_clears_the_earlier_ones_too)
{
	PaceCatchUp c;
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(c.onFrame(12 * kMs));
	CHECK(!c.onFrame(3 * kMs)); // not the 4th of four: the first three were cleared by the true
}

TEST(catch_up_reset_forgets_the_lags)
{
	PaceCatchUp c;
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	c.reset();
	CHECK(!c.onFrame(3 * kMs)); // would have been the fourth
	CHECK(!c.onFrame(3 * kMs));
	CHECK(!c.onFrame(3 * kMs));
	CHECK(c.onFrame(3 * kMs));
	c.reset(); // a reset on a fresh count changes nothing
	CHECK(c.onFrame(12 * kMs));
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
