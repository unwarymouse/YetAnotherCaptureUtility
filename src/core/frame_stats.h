// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace yavcu {

struct StatsSnapshot {
	// (n - 1) / span over the n presents of the last second, span from the oldest to the newest of
	// them; 0 with fewer than three, and 0 when the newest is older than twice their mean interval
	// or 250 ms, whichever is larger.
	double fps = 0.0;
	double jitter_ms = 0.0; // standard deviation of the present intervals
	double delay_ms = 0.0;  // mean time from engine pickup to present
	uint64_t presented = 0;
	uint64_t dropped = 0;
	uint64_t last_present_ns = 0;
};

// Rolling statistics over the most recent presented frames. Not thread-safe;
// the owner guards it.
class FrameStats {
public:
	void onPresent(uint64_t pickup_ns, uint64_t present_ns);
	void onDropped(uint64_t count);
	StatsSnapshot snapshot(uint64_t now_ns) const;

private:
	static constexpr std::size_t kWindow = 256;
	std::array<uint64_t, kWindow> present_{};
	std::array<uint64_t, kWindow> delay_{};
	std::size_t count_ = 0;
	std::size_t next_ = 0;
	uint64_t presented_ = 0;
	uint64_t dropped_ = 0;
};

} // namespace yavcu
