// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace yavcu {

// Estimates frames a source delivered that never arrived, from the timestamps of the frames that
// did. Not thread-safe; the caller owns it.
//
// The frame interval is always learned from the stream: the median of the last 32 positive deltas.
// A rate a caller chose is not trusted, since a card may deliver another one. No gap is counted
// until 8 deltas have been seen (since the reset or the last interruption). A delta of 1.5 intervals
// or more counts round(delta / interval) - 1 missing frames.
// A delta above 10 intervals or above 250 ms is an interruption (signal loss, restart): it counts
// nothing and learning starts again. A timestamp that repeats counts nothing; one that goes
// backwards counts nothing and also starts learning again (the source's clock was restarted).
// After reset() the first timestamp is never compared with the one before the reset.
//
// Two known limits:
// - A rate drop without an interruption counts a bounded burst: each of the next kHistory / 2 = 16
//   frames counts round(new interval / old interval) - 1 (16 frames when the rate halves), until
//   the new interval is the median; nothing after that.
// - A stream that steadily loses half or more of its frames is learned as the slower rate and counts
//   nothing: once such deltas are the median, they are the interval.
class GapEstimator {
public:
	void reset(); // forgets the stream: the interval is learned again
	// Returns the number of frames judged missing before this one (usually 0).
	uint64_t onFrame(uint64_t timestamp_ns);
	// The learned frame interval: the median of the history; 0 if none (the frame tap's second fields use it too, plan 26).
	uint64_t interval() const;

private:
	static constexpr std::size_t kHistory = 32;    // deltas the median is taken over
	static constexpr std::size_t kLearnDeltas = 8; // deltas seen before a gap is counted

	void restartLearning();

	bool have_prev_ = false;
	uint64_t prev_ = 0;
	std::array<uint64_t, kHistory> history_{};
	std::size_t history_count_ = 0;
	std::size_t history_next_ = 0;
	std::size_t seen_ = 0; // deltas seen since the reset or the last interruption
};

} // namespace yavcu
