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
	// - 2 ms is above the jitter of the wake-up and the pickup (measured: pickup intervals within 0.1 ms),
	//   so a lag of that size is a real wait for the screen, not noise;
	// - 12 ms is clearly a missed refresh at 60 Hz and above, so one such frame is enough;
	// - 4 frames in a row reject a single late frame (a hiccup that is gone by itself).
	static constexpr uint64_t kBehindNs = 2'000'000;
	static constexpr uint64_t kFarBehindNs = 12'000'000;
	static constexpr uint32_t kBehindFrames = 4;

	// Called once per source frame that has an in-between frame to show, with the frame's lag. True: leave the
	// in-between frame out this time. After a true the remembered lags are cleared.
	bool onFrame(uint64_t lag_ns);
	// Forgets the remembered lags: for a frame without an in-between frame, when frame generation is
	// switched, and after a rebuild of the output.
	void reset();

private:
	uint32_t behind_ = 0; // lags of kBehindNs or more in a row, up to the newest
};

} // namespace yavcu
