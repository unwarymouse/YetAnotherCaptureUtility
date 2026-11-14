// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace yavcu {

// "30", "59.94"; empty for an interval of zero or less. The interval is in 100 ns units.
std::string FpsText(int64_t frame_interval_100ns);

// Where the capture stands, as the status bar's capture field shows it.
enum class CaptureState {
	Starting, // (re)started; no frames yet and the start time limit has not passed
	Flowing,  // frames flow
	NoSignal, // no frames after the start time limit, or frames stopped
};

// Status bar text for the capture source, for example
// "AVerMedia HD Capture GC573 1, 1080p 30" while frames flow, "<device>, starting" and
// "<device>, no signal". Flowing without a picture size reads as no signal.
std::string CaptureLabel(const std::string &device, CaptureState state, int width, int height,
			 int64_t frame_interval_100ns);

} // namespace yavcu
