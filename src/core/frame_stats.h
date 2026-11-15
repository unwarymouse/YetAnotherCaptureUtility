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
	uint64_t generated = 0;        // in-between frames presented (frame generation)
	double added_delay_ms = 0.0;   // mean wait of a real frame behind its in-between frame; 0 without one
	double generate_ms = 0.0;      // mean time the generator took per source frame
	uint64_t last_present_ns = 0;
	double display_jitter_ms = 0.0;   // standard deviation of the intervals between display times (screen), not presents
	double display_interval_ms = 0.0; // their mean
};

// Rolling statistics over the most recent presented frames. Not thread-safe;
// the owner guards it.
class FrameStats {
public:
	void onPresent(uint64_t pickup_ns, uint64_t present_ns);
	// An in-between frame of frame generation was presented: it counts in the present intervals (fps and
	// jitter), not in `presented` or the delay mean. generate_ms is the generator's time for its source frame.
	void onGeneratedPresent(uint64_t present_ns, double generate_ms);
	void onDropped(uint64_t count);
	void onDisplayed(uint64_t display_ns); // a present reached the screen at this time (increasing times only)
	StatsSnapshot snapshot(uint64_t now_ns) const;

private:
	// The mean of the last kSamples values.
	class Samples {
	public:
		void add(double value);
		double mean() const;

	private:
		static constexpr std::size_t kSamples = 64;
		std::array<double, kSamples> values_{};
		std::size_t next_ = 0;
		std::size_t count_ = 0;
	};
	void push(uint64_t present_ns, uint64_t delay_ns, bool real);

	static constexpr std::size_t kWindow = 256;
	static constexpr uint64_t kGroupGapNs = 100'000'000ull; // a real frame this soon after its in-between frame
	std::array<uint64_t, kWindow> present_{};
	std::array<uint64_t, kWindow> delay_{};
	std::array<bool, kWindow> real_{};
	std::size_t count_ = 0;
	std::size_t next_ = 0;
	uint64_t presented_ = 0;
	uint64_t dropped_ = 0;
	uint64_t generated_ = 0;
	uint64_t last_generated_ns_ = 0; // 0: none waiting for its real frame
	std::array<uint64_t, kWindow> displayed_{};
	std::size_t displayed_count_ = 0;
	std::size_t displayed_next_ = 0;
	Samples added_;
	Samples generate_;
};

} // namespace yavcu
