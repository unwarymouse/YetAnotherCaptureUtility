// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace yavcu {

// Frame generation presents each source frame twice (the in-between frame, then the frame itself), which
// uses every monitor refresh, so a backlog in the present path is never worked off. When a source frame is
// behind, its in-between frame is left out: that frees one refresh and the backlog shrinks by one refresh
// for every later frame. This class decides, from how long each frame waited ("lag"), when to do that.

// How long a source frame waited apart from its own processing, in nanoseconds: the time from the engine's
// pickup to the end of the wait before its first present, less the time the output thread spent on getting
// the frame ready (popped to acquired). Never below 0 (a pickup after the wait's end, or processing that
// took longer than the wait, give 0).
uint64_t PaceLagNs(uint64_t pickup_ns, uint64_t wait_end_ns, uint64_t popped_ns, uint64_t acquired_ns);

// Why PaceCatchUp::onFrame returned true.
enum class PaceSkipReason { None, LagAtOnce, LagSteady, Display };

class PaceCatchUp {
public:
	// Reasons for the limits (monitor refresh T = 16.66 ms at 60 Hz):
	// - 4 ms is where the small-lag rule starts. The traces of the capture card on the development PC show that
	//   a wait of up to 2.9 ms (a lag of up to 3.55 ms) before the in-between frame costs nothing there (the
	//   in-between frame would have missed that vertical blank anyway), and that leaving a frame out at a lag
	//   of 2.1 to 3.0 ms did not hold (the next frame's first present again came too late for its blank). 4 ms
	//   is above both with a small margin. The figure depends on the machine (the graphics driver's and the
	//   compositor's deadline before a blank, the time from pickup to the output thread), which is why the rule
	//   checks its own effect: when a skip is followed by 4 lags at or above the limit, the skip did not hold,
	//   and the limit goes up by kLimitStepNs (up to kFarBehindNs), so it stops firing for waits that do not
	//   cost anything;
	// - 12 ms is clearly a missed refresh at 60 Hz and above, so one such frame is enough (and above 12 ms the
	//   small-lag rule would never fire before it);
	// - 4 frames in a row reject a single late frame (a hiccup that is gone by itself), and 4 lags are looked
	//   at after a skip;
	// - one lag below the limit among the 4 after a skip ends the look as "held", so where harmless lags sit
	//   close to the limit the self-check works more slowly than the waste happens (lags change slowly with the
	//   drift, so they mostly stay on one side of the limit for a stretch);
	// - the small-lag rule fires at most once a second: a skip needs a moment to show its effect, and a lag that
	//   stays above the limit anyway (the phase between source and screen) is not made smaller by more skips.
	static constexpr uint64_t kBehindNs = 4'000'000;      // the small-lag limit at the start and after reset()
	static constexpr uint64_t kLimitStepNs = 2'000'000;   // the raise after a skip that did not hold
	static constexpr uint64_t kFarBehindNs = 12'000'000;
	static constexpr uint32_t kBehindFrames = 4;
	static constexpr uint64_t kBehindIntervalNs = 1'000'000'000;

	// The longer look (plan 8). Under graphics-card load (2026-11-15) the small-lag rule fired about once a second, the four
	// lags after each skip held for a moment (so the look said "held"), and the lag came back within the second: one
	// in-between frame left out every second with no lasting gain, and the self-check did not see it. So a skip that the look
	// judged as held, followed by another small-lag skip within the window, did not hold after all: it counts in
	// wastedSkips() and repeatedSkips(), the limit rises by kLimitStepNs (up to kFarBehindNs) for the frames after the second
	// skip, and the shortest time between two small-lag skips doubles (from kBehindIntervalNs up to kMaxBehindIntervalNs).
	// The second skip itself is made. The window is kRepeatWindowNs at the starting interval and grows with the interval
	// (2.5 times the interval between skips now: 5 s at 2 s, 40 s at 16 s), or no skip after the doubling could fall inside
	// it and the longer look would go blind. The back-off is released with time: after kReleaseNs without a skip of either
	// lag rule, the interval halves and the limit falls by kLimitStepNs, and again after every further kReleaseNs, down to
	// kBehindIntervalNs and kBehindNs, so a real backlog later is drained at the starting values. reset() puts both back
	// at once.
	static constexpr uint64_t kRepeatWindowNs = 2'500'000'000;  // at the interval kBehindIntervalNs
	static constexpr uint64_t kMaxBehindIntervalNs = 16'000'000'000;
	static constexpr uint64_t kReleaseNs = 30'000'000'000;

	// The display rule. With the console on (a moving MiSTer picture, 2026-11-15, 60 Hz) the time from the end
	// of a real present to the screen, 33.0 ms (2 refreshes; min 32.1, max 33.3 over three console-off runs),
	// changed in one run to 49.6 ms (3 refreshes) at some record and stayed there (in another run it was
	// 49.6 ms from the first record). At the change nothing differed on the program's side (the same waits,
	// the same present times, a lag under 1 ms), only the screen times of both presents of a pair were one
	// refresh later from then on: the compositor holds one frame more. Because a present arrives at every
	// refresh, nothing drains it, and the lag rules cannot see it as no wait blocks. Why the compositor does
	// it is not known, only its effect. Leaving one present out gives it one refresh without a new frame.
	// The rule: 4 legs in a row at or above 2.5 refresh periods (kDisplayLegsTimes2 / 2) fire it, at most once
	// a second. Only legs of real presents that followed their own in-between frame count (see onDisplayLeg):
	// the present of a frame whose in-between frame was left out has no wait before it, so its leg is 2 refresh
	// periods plus the time to the next blank whatever the compositor does (measured 36.4 to 38.5 ms in the
	// 3-refresh state). If the first 4 legs after the rule's skip are all still at or above the limit the skip
	// did not hold, and the rule is switched off for kDisplayOffNs: it is not known whether a refresh without a
	// present drains the compositor at all, and a state that cannot be drained must cost at most one left-out
	// frame per 5 minutes. The off time is not cleared by reset() (that runs for every frame without an
	// in-between frame and at every generation switch, which would allow one more wasted skip each time).
	static constexpr uint32_t kDisplayLegsTimes2 = 5;  // the limit is 5 / 2 refresh periods
	static constexpr uint64_t kDisplayOffNs = 300'000'000'000ull;

	// Called once per source frame that has an in-between frame to show, with the frame's lag and the time (the
	// NowNs() clock) the frame's first wait ended. True: leave the in-between frame out this time. After a true
	// the remembered lags are cleared. The 12 ms rule is not limited; the small-lag rule returns true again only
	// intervalNs() after its last true (kBehindIntervalNs, doubled by the longer look; a time before it counts as
	// too soon), while the lags go on being remembered. After a true of the small-lag rule the next kBehindFrames
	// lags are looked at (the 12 ms frames are not among them and do not end the look): all at or above the limit
	// raise it.
	// *reason (if given) says which rule returned true (None for false). If a lag rule and the display rule
	// would both fire for one frame, it is one skip and the reason is the lag rule's.
	bool onFrame(uint64_t lag_ns, uint64_t now_ns, PaceSkipReason *reason = nullptr);
	// Forgets the remembered lags, the time of the last true and a look at a skip's effect, and puts the limit
	// back to kBehindNs: for a frame without an in-between frame, when frame generation is switched, and after
	// a rebuild of the output.
	void reset();
	// The small-lag limit now, and the running count of skips that did not hold (not cleared by reset()).
	uint64_t limitNs() const { return limit_ns_; }
	uint64_t wastedSkips() const { return wasted_; }
	// Skips that held by the look and were judged again as not held by the longer look (a running count, also in
	// wastedSkips(); not cleared by reset()), and the shortest time between two small-lag skips now.
	uint64_t repeatedSkips() const { return repeated_; }
	uint64_t intervalNs() const { return interval_ns_; }

	// The display rule (see the comment at the constants): a real present reached the screen leg_ns after
	// its present call ended (present_end_ns, the NowNs() clock of onFrame's now_ns); period_ns is the
	// monitor's refresh period (0: not known, the rule does nothing). Legs of presents that ended before
	// the last skip are ignored, and so are legs of presents that did not follow their own in-between frame
	// (from_pair false: the real present of a frame whose in-between frame was left out, or of a frame
	// without one), both for firing and for the look at a skip's effect. A skip that did not hold switches
	// the rule off from present_end_ns of the leg that showed it.
	void onDisplayLeg(uint64_t leg_ns, uint64_t present_end_ns, uint64_t period_ns, bool from_pair);
	// Sets the refresh period without a leg (so the limit is known before the first one).
	void setRefreshPeriod(uint64_t period_ns);
	// The display rule's limit: 2.5 refresh periods; 0 while no period is known. The running count of its skips
	// that did not hold (not cleared by reset()). The time (the clock of onFrame's now_ns) it was switched off
	// at by the last of them, 0 if never; whether it is off at now_ns, and how long it stays off from now_ns on
	// (a now_ns before the off time counts as the whole time still to go).
	uint64_t displayLimitNs() const;
	uint64_t displayWastedSkips() const { return display_wasted_; }
	uint64_t displayOffSinceNs() const { return have_off_ ? off_since_ns_ : 0; }
	bool displayOff(uint64_t now_ns) const { return DisplayOffRemainingNs(displayOffSinceNs(), now_ns) > 0; }
	static uint64_t DisplayOffRemainingNs(uint64_t off_since_ns, uint64_t now_ns);

private:
	uint64_t limit_ns_ = kBehindNs;
	uint64_t wasted_ = 0;
	uint32_t behind_ = 0;         // lags at the limit or above in a row, up to the newest (stops counting at kBehindFrames)
	bool have_true_ = false;      // the small-lag rule has returned true since the last reset
	uint64_t last_true_ns_ = 0;   // when (now_ns), if have_true_
	bool looking_ = false;        // a skip of the small-lag rule is being looked at
	uint32_t looked_ = 0;         // lags seen since that skip (all at or above the limit so far)
	bool last_held_ = false;                    // the small-lag rule's last skip was judged held by its look
	bool have_lag_skip_ = false;                // a lag rule skipped, or the back-off was released a step, since the last reset
	uint64_t lag_skip_ns_ = 0;                  // when (now_ns), if have_lag_skip_: the time kReleaseNs counts from
	uint64_t interval_ns_ = kBehindIntervalNs;  // the shortest time between two small-lag skips now
	uint64_t repeated_ = 0;                     // running count of the longer look's judgements

	// The display rule.
	PaceSkipReason onFrameLag(uint64_t lag_ns, uint64_t now_ns); // the two lag rules
	bool displayReady(uint64_t now_ns) const;
	// A skip is made at now_ns: the legs of earlier presents are stale, and a skip that the display rule
	// made (or would have made at once: `display_rule`) starts its once-a-second limit; `look` starts the
	// look at its effect.
	void noteSkip(uint64_t now_ns, bool display_rule, bool look);
	uint64_t period_ns_ = 0;
	uint32_t legs_high_ = 0;       // legs at or above the limit in a row (stops counting at kBehindFrames)
	bool have_off_ = false;        // the display rule was switched off (and stays so for kDisplayOffNs, reset() or not)
	uint64_t off_since_ns_ = 0;
	uint64_t display_wasted_ = 0;  // skips of the display rule that did not hold (running count)
	bool have_display_true_ = false;
	uint64_t last_display_true_ns_ = 0;
	uint64_t floor_ns_ = 0;        // legs of presents that ended before this (the last skip of either rule) are ignored
	bool display_looking_ = false; // the display rule's last skip is being looked at
	uint32_t display_looked_ = 0;
};

} // namespace yavcu
