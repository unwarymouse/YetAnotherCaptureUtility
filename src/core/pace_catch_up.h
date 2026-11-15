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
	// - the small-lag rule fires at most once a second: a skip needs a moment to show its effect, and a lag that
	//   stays above the limit anyway (the phase between source and screen) is not made smaller by more skips.
	static constexpr uint64_t kBehindNs = 4'000'000;      // the small-lag limit at the start and after reset()
	static constexpr uint64_t kLimitStepNs = 2'000'000;   // the raise after a skip that did not hold
	static constexpr uint64_t kFarBehindNs = 12'000'000;
	static constexpr uint32_t kBehindFrames = 4;
	static constexpr uint64_t kBehindIntervalNs = 1'000'000'000;

	// Called once per source frame that has an in-between frame to show, with the frame's lag and the time (the
	// NowNs() clock) the frame's first wait ended. True: leave the in-between frame out this time. After a true
	// the remembered lags are cleared. The 12 ms rule is not limited; the small-lag rule returns true again only
	// kBehindIntervalNs after its last true (a time before it counts as too soon), while the lags go on being
	// remembered. After a true of the small-lag rule the next kBehindFrames lags are looked at (the 12 ms
	// frames are not among them and do not end the look): all at or above the limit raise it.
	bool onFrame(uint64_t lag_ns, uint64_t now_ns);
	// Forgets the remembered lags, the time of the last true and a look at a skip's effect, and puts the limit
	// back to kBehindNs: for a frame without an in-between frame, when frame generation is switched, and after
	// a rebuild of the output.
	void reset();
	// The small-lag limit now, and the running count of skips that did not hold (not cleared by reset()).
	uint64_t limitNs() const { return limit_ns_; }
	uint64_t wastedSkips() const { return wasted_; }

private:
	uint64_t limit_ns_ = kBehindNs;
	uint64_t wasted_ = 0;
	uint32_t behind_ = 0;         // lags at the limit or above in a row, up to the newest (stops counting at kBehindFrames)
	bool have_true_ = false;      // the small-lag rule has returned true since the last reset
	uint64_t last_true_ns_ = 0;   // when (now_ns), if have_true_
	bool looking_ = false;        // a skip of the small-lag rule is being looked at
	uint32_t looked_ = 0;         // lags seen since that skip (all at or above the limit so far)
};

} // namespace yavcu
