// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <cstdio>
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

namespace {

constexpr uint64_t kT = 16 * kMs; // one refresh period (16 ms keeps the limits whole: 2.5 T = 40 ms)

// A display-rule fixture: legs of real presents arrive for source frames 33 ms apart.
struct DisplayRun {
	PaceCatchUp catch_up;
	uint64_t now = 20 * kSecond; // the time of the next onFrame
	uint64_t end = 20 * kSecond; // the end of the next real present
	// A leg of a real present that followed its own in-between frame (from_pair), or of one that did not.
	void leg(uint64_t leg_ns, bool from_pair = true)
	{
		catch_up.onDisplayLeg(leg_ns, end, kT, from_pair);
		end += kFrame;
	}
	void legs(int n, uint64_t leg_ns, bool from_pair = true)
	{
		for (int i = 0; i < n; ++i)
			leg(leg_ns, from_pair);
	}
	bool frame(PaceSkipReason *reason = nullptr)
	{
		const bool result = catch_up.onFrame(0, now, reason);
		now += kFrame;
		return result;
	}
	// Four legs at 3 T and a frame: the display rule's true. The legs that follow are of later presents.
	void fire()
	{
		legs(4, 3 * kT);
		PaceSkipReason why = PaceSkipReason::None;
		CHECK(frame(&why));
		CHECK(why == PaceSkipReason::Display);
		end = now + kFrame;
	}
};

} // namespace

TEST(display_rule_four_legs_at_2_5_periods_fire)
{
	DisplayRun r;
	CHECK_EQ(r.catch_up.displayLimitNs(), 0u); // no period known yet
	r.catch_up.setRefreshPeriod(kT);
	CHECK_EQ(r.catch_up.displayLimitNs(), 40 * kMs);
	for (int i = 0; i < 3; ++i) {
		r.leg(40 * kMs);
		CHECK(!r.frame());
	}
	r.leg(40 * kMs);
	PaceSkipReason why = PaceSkipReason::None;
	CHECK(r.frame(&why));
	CHECK(why == PaceSkipReason::Display);
}

TEST(display_rule_four_legs_just_below_2_5_periods_do_not_fire)
{
	DisplayRun r;
	for (int i = 0; i < 10; ++i) {
		r.leg(40 * kMs - 1);
		CHECK(!r.frame());
	}
}

TEST(display_rule_a_leg_below_the_limit_in_between_starts_the_count_again)
{
	DisplayRun r;
	r.legs(3, 3 * kT);
	r.leg(2 * kT); // a leg of 2 refreshes: the three before it no longer count
	r.legs(3, 3 * kT);
	CHECK(!r.frame());
	r.leg(3 * kT);
	CHECK(r.frame());
}

TEST(display_rule_legs_of_presents_from_before_the_true_are_ignored)
{
	DisplayRun r;
	r.fire();
	const uint64_t at = r.now - kFrame; // the time of the true
	// Four legs of presents that ended before it: ignored (neither a look nor a count).
	for (int i = 0; i < 4; ++i)
		r.catch_up.onDisplayLeg(3 * kT, at - 100 * kMs + (uint64_t)i * kMs, kT, true);
	r.now = at + 2 * kSecond;
	CHECK(!r.frame());
	CHECK_EQ(r.catch_up.displayWastedSkips(), 0u);
	CHECK_EQ(r.catch_up.displayOffSinceNs(), 0u);
}

TEST(display_rule_fires_at_most_once_a_second)
{
	DisplayRun r;
	r.fire();
	const uint64_t at = r.now - kFrame;
	r.leg(2 * kT); // the skip held
	r.legs(4, 3 * kT);
	CHECK(!r.frame()); // within the second
	r.now = at + kSecond - 1;
	CHECK(!r.frame());
	r.now = at + kSecond;
	CHECK(r.frame());
}

TEST(display_rule_after_a_skip_legs_of_3_periods_from_pairs_did_not_hold)
{
	DisplayRun r;
	r.fire();
	r.legs(3, 3 * kT);
	CHECK_EQ(r.catch_up.displayWastedSkips(), 0u);
	const uint64_t fourth_end = r.end;
	r.leg(3 * kT);
	CHECK_EQ(r.catch_up.displayWastedSkips(), 1u);
	CHECK_EQ(r.catch_up.displayLimitNs(), 40 * kMs); // the limit is not raised any more
	CHECK_EQ(r.catch_up.displayOffSinceNs(), fourth_end); // switched off from that moment
}

TEST(display_rule_a_leg_of_a_frame_without_its_in_between_frame_is_ignored_when_firing)
{
	DisplayRun r;
	r.legs(4, 3 * kT, false); // none of them followed an in-between frame
	CHECK(!r.frame());
	DisplayRun q;
	q.legs(3, 3 * kT);
	q.leg(3 * kT, false); // ignored: it does not count ...
	CHECK(!q.frame());
	q.leg(3 * kT);
	CHECK(q.frame());
	DisplayRun p;
	p.legs(3, 3 * kT);
	p.leg(2 * kT, false); // ... and does not start the count again
	p.leg(3 * kT);
	CHECK(p.frame());
}

TEST(display_rule_a_leg_of_a_frame_without_its_in_between_frame_is_ignored_in_the_look)
{
	// The review's case: right after the skip a leg of 2 refreshes plus 5 ms (the skipped frame's own present),
	// then legs of 3 refreshes from pairs: the skip did not hold.
	DisplayRun r;
	r.fire();
	r.leg(2 * kT + 5 * kMs, false);
	CHECK_EQ(r.catch_up.displayWastedSkips(), 0u); // not "held" either
	r.legs(4, 3 * kT);
	CHECK_EQ(r.catch_up.displayWastedSkips(), 1u);
	// And such legs, even at 3 refreshes, are not among the 4 that show it.
	DisplayRun q;
	q.fire();
	q.legs(4, 3 * kT, false);
	CHECK_EQ(q.catch_up.displayWastedSkips(), 0u);
	q.legs(3, 3 * kT);
	CHECK_EQ(q.catch_up.displayWastedSkips(), 0u);
	q.leg(3 * kT);
	CHECK_EQ(q.catch_up.displayWastedSkips(), 1u);
}

TEST(display_rule_is_off_for_5_minutes_after_a_skip_that_did_not_hold_also_across_reset)
{
	DisplayRun r;
	r.fire();
	r.legs(3, 10 * kT);
	const uint64_t off_since = r.end;
	r.leg(10 * kT); // did not hold
	CHECK_EQ(r.catch_up.displayOffSinceNs(), off_since);
	CHECK(r.catch_up.displayOff(off_since + 1));
	CHECK(r.catch_up.displayOff(off_since + 5 * 60 * kSecond - 1));
	CHECK(!r.catch_up.displayOff(off_since + 5 * 60 * kSecond));
	// Qualifying legs go on: no true while it is off.
	r.legs(4, 10 * kT);
	r.now = off_since + 2 * kSecond;
	CHECK(!r.frame());
	r.catch_up.reset(); // a frame without an in-between frame, a generation switch: the off time stays
	r.end = r.now + kFrame;
	r.legs(4, 10 * kT);
	r.now = off_since + 5 * 60 * kSecond - 1;
	CHECK(!r.frame());
	// And on again after the 5 minutes.
	r.now = off_since + 5 * 60 * kSecond;
	PaceSkipReason why = PaceSkipReason::None;
	CHECK(r.frame(&why));
	CHECK(why == PaceSkipReason::Display);
	CHECK_EQ(r.catch_up.displayWastedSkips(), 1u);
}

TEST(display_rule_time_going_backwards_counts_as_still_off)
{
	DisplayRun r;
	r.fire();
	r.legs(3, 10 * kT);
	const uint64_t off_since = r.end;
	r.leg(10 * kT);
	r.legs(4, 10 * kT);
	r.now = off_since - 10 * kSecond;
	CHECK(r.catch_up.displayOff(r.now));
	CHECK(!r.frame());
	CHECK_EQ(PaceCatchUp::DisplayOffRemainingNs(off_since, off_since - 1), 300 * kSecond);
	CHECK_EQ(PaceCatchUp::DisplayOffRemainingNs(off_since, off_since + kSecond), 299 * kSecond);
	CHECK_EQ(PaceCatchUp::DisplayOffRemainingNs(off_since, off_since + 300 * kSecond), 0u);
	CHECK_EQ(PaceCatchUp::DisplayOffRemainingNs(0, 5 * kSecond), 0u); // never switched off
}

TEST(display_rule_a_held_skip_changes_nothing)
{
	DisplayRun r;
	r.fire();
	r.leg(3 * kT);
	r.leg(2 * kT); // legs back at 2 refreshes: the skip held
	r.legs(6, 3 * kT);
	CHECK_EQ(r.catch_up.displayLimitNs(), 40 * kMs);
	CHECK_EQ(r.catch_up.displayWastedSkips(), 0u);
	CHECK_EQ(r.catch_up.displayOffSinceNs(), 0u);
	r.now += 2 * kSecond;
	CHECK(r.frame()); // still on
}

TEST(display_rule_without_a_period_never_fires)
{
	PaceCatchUp c;
	for (int i = 0; i < 20; ++i)
		c.onDisplayLeg(100 * kMs, 20 * kSecond + (uint64_t)i * kFrame, 0, true);
	PaceSkipReason why = PaceSkipReason::LagAtOnce;
	CHECK(!c.onFrame(0, 30 * kSecond, &why));
	CHECK(why == PaceSkipReason::None);
	CHECK_EQ(c.displayLimitNs(), 0u);
}

TEST(display_rule_reset_forgets_the_legs_and_the_time_of_the_last_true)
{
	DisplayRun r;
	r.fire();
	r.catch_up.reset();
	// The legs are forgotten: three high legs are not four.
	r.end = r.now + kFrame;
	r.legs(3, 3 * kT);
	CHECK(!r.frame());
	// The time of the last true is forgotten too: the fourth leg fires within a second of the old true.
	r.leg(3 * kT);
	CHECK(r.frame());
	CHECK_EQ(r.catch_up.displayLimitNs(), 40 * kMs);
}

TEST(display_rule_both_rules_at_once_are_one_skip_counted_as_lag)
{
	DisplayRun r;
	r.legs(4, 3 * kT);
	PaceSkipReason why = PaceSkipReason::None;
	CHECK(r.catch_up.onFrame(20 * kMs, r.now, &why)); // 12 ms rule and the display rule together
	CHECK(why == PaceSkipReason::LagAtOnce);
	// One skip: the display rule does not fire for the next frame too.
	r.now += kFrame;
	CHECK(!r.catch_up.onFrame(0, r.now, &why));
	CHECK(why == PaceSkipReason::None);
	r.now += 2 * kSecond;
	CHECK(!r.frame());
	// The same for the steady lag rule: the fourth lag and the fourth leg together.
	DisplayRun q;
	for (int i = 0; i < 3; ++i)
		CHECK(!q.catch_up.onFrame(5 * kMs, q.now + (uint64_t)i * kFrame, &why));
	q.legs(4, 3 * kT);
	CHECK(q.catch_up.onFrame(5 * kMs, q.now + 3 * kFrame, &why));
	CHECK(why == PaceSkipReason::LagSteady);
	q.now += 2 * kSecond;
	CHECK(!q.frame()); // consumed too
}

TEST(display_rule_a_lag_skip_alone_makes_the_legs_of_earlier_presents_stale)
{
	DisplayRun r;
	r.legs(3, 3 * kT); // presents that ended at 20.000, 20.033 and 20.066 s
	r.now = 20 * kSecond + 100 * kMs;
	CHECK(r.catch_up.onFrame(20 * kMs, r.now, nullptr)); // a skip by the 12 ms rule at 20.1 s
	r.leg(3 * kT);                                       // a 4th leg, of a present that ended at 20.099 s: before it
	r.now += 2 * kSecond;
	CHECK(!r.frame()); // not four legs of presents made after the skip
	r.end = r.now + kFrame;
	r.legs(4, 3 * kT); // four of later presents do fire
	CHECK(r.frame());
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

TEST(catch_up_backs_off_when_its_skips_repeat_every_second)
{
	// Graphics-card load (2026-11-15): the lag stays above the limit (6 ms); a skip helps for one frame (2 ms), then the lag
	// comes back. The rule fired every 1.03 s with no lasting gain, and its look said "held" each time.
	Run r;
	bool just_skipped = false;
	int skips = 0;
	uint64_t last_skip_ns = 0;
	const uint64_t start = r.now;
	while (r.now < start + 10 * kSecond) {
		const uint64_t at = r.now;
		const bool skip = r.frame(just_skipped ? 2 * kMs : 6 * kMs);
		just_skipped = skip;
		if (skip) {
			++skips;
			last_skip_ns = at;
		}
	}
	std::printf("    the pattern: %d skips in 10 s, the last at %.2f s, %llu did not hold, limit %.0f ms\n", skips,
		    (double)(last_skip_ns - start) / 1e9, (unsigned long long)r.catch_up.wastedSkips(),
		    (double)r.catch_up.limitNs() / 1e6);
	CHECK(skips <= 3);
	CHECK(r.catch_up.wastedSkips() >= 2u);
	CHECK(r.catch_up.limitNs() > 6 * kMs);
	CHECK(last_skip_ns < start + 5 * kSecond); // it stopped leaving frames out
}

TEST(catch_up_the_longer_look_counts_doubles_the_time_and_reset_undoes_it)
{
	Run r;
	const uint64_t first = Fire(r, 5 * kMs);
	CHECK(!r.frame(kMs)); // the look: held
	CHECK_EQ(r.catch_up.intervalNs(), kSecond);
	r.now = first + kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(7 * kMs));
	CHECK(r.frame(7 * kMs)); // made: and the held skip before it, 1.1 s ago, did not hold after all
	CHECK_EQ(r.catch_up.repeatedSkips(), 1u);
	CHECK_EQ(r.catch_up.wastedSkips(), 1u);
	CHECK_EQ(r.catch_up.limitNs(), 6 * kMs);
	CHECK_EQ(r.catch_up.intervalNs(), 2 * kSecond);
	// A skip that held and is not followed within 2.5 times the interval (5 s at 2 s) stays held.
	CHECK(!r.frame(kMs));
	r.now += 6 * kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(7 * kMs));
	CHECK(r.frame(7 * kMs));
	CHECK_EQ(r.catch_up.repeatedSkips(), 1u);
	CHECK_EQ(r.catch_up.wastedSkips(), 1u);
	r.catch_up.reset();
	CHECK_EQ(r.catch_up.intervalNs(), kSecond);
	CHECK_EQ(r.catch_up.limitNs(), 4 * kMs);
	CHECK_EQ(r.catch_up.repeatedSkips(), 1u); // a running count
}

TEST(catch_up_the_longer_look_keeps_seeing_repeats_while_the_interval_doubles)
{
	// The lag stays at 11 ms (under the 12 ms rule); a skip helps for one frame (2 ms), then it comes back. The window of
	// the longer look is 2.5 times the interval between skips, so the repeats are still seen at 2 s, 4 s and 8 s, the
	// interval goes on doubling to 16 s, and the limit rises until the 11 ms lags are below it.
	Run r;
	bool just_skipped = false;
	int skips = 0;
	uint64_t last_skip_ns = 0;
	const uint64_t start = r.now;
	while (r.now < start + 40 * kSecond) {
		const uint64_t at = r.now;
		const bool skip = r.frame(just_skipped ? 2 * kMs : 11 * kMs);
		just_skipped = skip;
		if (skip) {
			++skips;
			last_skip_ns = at;
		}
	}
	// The 40 s run has a margin of 5 s before the first release: the last skip is at 15.18 s (the printed line), the back-off is
	// released 30 s after the last skip (kReleaseNs), at 45.18 s, so the interval of 16 s and the limit of 12 ms checked below
	// are still the climbed ones at 40 s. A run past 45 s sees the release and the cycle that follows (the 100 s test below).
	std::printf("    the pattern at 11 ms: %d skips in 40 s, the last at %.2f s, %llu repeats, interval %.0f s, limit %.0f ms\n",
		    skips, (double)(last_skip_ns - start) / 1e9, (unsigned long long)r.catch_up.repeatedSkips(),
		    (double)r.catch_up.intervalNs() / 1e9, (double)r.catch_up.limitNs() / 1e6);
	CHECK(skips >= 5);
	CHECK(r.catch_up.repeatedSkips() >= 4u);
	CHECK_EQ(r.catch_up.intervalNs(), 16 * kSecond);
	CHECK_EQ(r.catch_up.limitNs(), 12 * kMs);
}

TEST(catch_up_a_steady_11_ms_lag_over_100_s_leaves_few_frames_out_and_ends_at_16_s_and_12_ms)
{
	// The cycle under a lag that stays at 11 ms (a skip helps for one frame): the back-off climbs to 16 s and 12 ms (5 skips by
	// 15.18 s, as the 40 s test above), the release steps 30 s after the last skip bring it down and the lags climb it again.
	// Measured (the printed line): 9 skips in 100 s, the last at 91.48 s, 6 repeats, and it ends at 16 s and 12 ms.
	Run r;
	bool just_skipped = false;
	int skips = 0;
	uint64_t last_skip_ns = 0;
	const uint64_t start = r.now;
	while (r.now < start + 100 * kSecond) {
		const uint64_t at = r.now;
		const bool skip = r.frame(just_skipped ? 2 * kMs : 11 * kMs);
		just_skipped = skip;
		if (skip) {
			++skips;
			last_skip_ns = at;
		}
	}
	std::printf("    the pattern at 11 ms: %d skips in 100 s, the last at %.2f s, %llu repeats, interval %.0f s, limit %.0f ms\n",
		    skips, (double)(last_skip_ns - start) / 1e9, (unsigned long long)r.catch_up.repeatedSkips(),
		    (double)r.catch_up.intervalNs() / 1e9, (double)r.catch_up.limitNs() / 1e6);
	CHECK(skips >= 5);
	CHECK(skips <= 12);
	CHECK_EQ(r.catch_up.intervalNs(), 16 * kSecond);
	CHECK_EQ(r.catch_up.limitNs(), 12 * kMs);
}

namespace {

// Two repeats: the limit is 8 ms and the interval 4 s. Returns the time of the second repeat's skip.
uint64_t BackOff(Run &r)
{
	const uint64_t first = Fire(r, 5 * kMs);
	CHECK(!r.frame(kMs)); // held
	r.now = first + kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(7 * kMs));
	CHECK(r.frame(7 * kMs)); // repeat 1: limit 6 ms, interval 2 s
	CHECK(!r.frame(kMs));    // held
	r.now += 3 * kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(7 * kMs));
	const uint64_t second = r.now;
	CHECK(r.frame(7 * kMs)); // repeat 2 (within 2.5 times 2 s): limit 8 ms, interval 4 s
	CHECK_EQ(r.catch_up.limitNs(), 8 * kMs);
	CHECK_EQ(r.catch_up.intervalNs(), 4 * kSecond);
	return second;
}

} // namespace

TEST(catch_up_the_back_off_is_released_with_time_and_a_backlog_is_drained_again)
{
	Run r;
	BackOff(r);
	CHECK(!r.frame(kMs)); // held
	// 30 s without a skip: one step back (2 ms lower, the interval halved); 30 s more: the starting values.
	r.now += 31 * kSecond;
	CHECK(!r.frame(0));
	CHECK_EQ(r.catch_up.limitNs(), 6 * kMs);
	CHECK_EQ(r.catch_up.intervalNs(), 2 * kSecond);
	r.now += 30 * kSecond;
	CHECK(!r.frame(0));
	CHECK_EQ(r.catch_up.limitNs(), 4 * kMs);
	CHECK_EQ(r.catch_up.intervalNs(), kSecond);
	r.now += 100 * kSecond;
	CHECK(!r.frame(0)); // no further step below the starting values
	CHECK_EQ(r.catch_up.limitNs(), 4 * kMs);
	CHECK_EQ(r.catch_up.intervalNs(), kSecond);
	// A 5 ms backlog appears: the rule skips again at its starting limit, and the skip drains it.
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(5 * kMs));
	CHECK(r.frame(5 * kMs));
	const uint64_t wasted = r.catch_up.wastedSkips();
	for (int i = 0; i < 10; ++i)
		CHECK(!r.frame(kMs));
	CHECK_EQ(r.catch_up.wastedSkips(), wasted); // the skip held
	CHECK_EQ(r.catch_up.limitNs(), 4 * kMs);
}

TEST(catch_up_a_skip_is_blocked_1_5_s_after_a_back_off_to_a_2_s_interval)
{
	Run r;
	const uint64_t first = Fire(r, 5 * kMs);
	CHECK(!r.frame(kMs)); // held
	r.now = first + kSecond;
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(9 * kMs));
	const uint64_t at = r.now;
	CHECK(r.frame(9 * kMs)); // repeat: interval 2 s
	CHECK_EQ(r.catch_up.intervalNs(), 2 * kSecond);
	// The lags stay at 9 ms (above the limit all the time): no skip before 2 s have passed, the first frame at or
	// after 2 s is one.
	while (r.now < at + 2 * kSecond)
		CHECK(!r.frame(9 * kMs));
	CHECK(r.frame(9 * kMs));
}

TEST(catch_up_after_a_reset_skipping_returns_to_the_1_s_interval_and_the_4_ms_limit)
{
	Run r;
	BackOff(r);
	r.catch_up.reset();
	CHECK(!r.frame(0));
	const uint64_t at = Fire(r, 5 * kMs); // 5 ms is above 4 ms, below the 8 ms before the reset
	CHECK(!r.frame(kMs));                  // held
	r.now = at + kSecond;                  // 1 s after: the interval is 1 s again
	for (int i = 0; i < 3; ++i)
		CHECK(!r.frame(5 * kMs));
	CHECK(r.frame(5 * kMs));
}
