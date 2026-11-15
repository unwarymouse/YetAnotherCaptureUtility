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
	// - 4 ms is above the 2.2 ms that a present must reach the swap chain before a vertical blank to be shown at
	//   that blank (a later one is taken one blank later; measured), with a margin. Leaving the in-between
	//   frame out at a lag x puts the next frame's first present x before a blank; with a smaller limit a skip at
	//   a lag just above it would still miss the blank, the lag would stay above the limit and the rule would
	//   fire again 4 frames later, every time wasted;
	// - 12 ms is clearly a missed refresh at 60 Hz and above, so one such frame is enough;
	// - 4 frames in a row reject a single late frame (a hiccup that is gone by itself);
	// - the 4 ms rule fires at most once a second: a skip needs a moment to show its effect, and a lag that
	//   stays above the limit anyway (the phase between source and screen) is not made smaller by more skips.
	static constexpr uint64_t kBehindNs = 4'000'000;
	static constexpr uint64_t kFarBehindNs = 12'000'000;
	static constexpr uint32_t kBehindFrames = 4;
	static constexpr uint64_t kBehindIntervalNs = 1'000'000'000;

	// Called once per source frame that has an in-between frame to show, with the frame's lag and the time (the
	// NowNs() clock) the frame's first wait ended. True: leave the in-between frame out this time. After a true
	// the remembered lags are cleared. The 12 ms rule is not limited; the 4 ms rule returns true again only
	// kBehindIntervalNs after its last true, while the lags go on being remembered.
	bool onFrame(uint64_t lag_ns, uint64_t now_ns);
	// Forgets the remembered lags and the time of the last true: for a frame without an in-between frame, when
	// frame generation is switched, and after a rebuild of the output.
	void reset();

private:
	uint32_t behind_ = 0;         // lags of kBehindNs or more in a row, up to the newest (stops counting at kBehindFrames)
	bool have_true_ = false;      // the 4 ms rule has returned true since the last reset
	uint64_t last_true_ns_ = 0;   // when (now_ns), if have_true_
};

} // namespace yavcu
