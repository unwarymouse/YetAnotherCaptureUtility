// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace yavcu {

// "30", "59.94"; empty for an interval of zero or less. The interval is in 100 ns units.
std::string FpsText(int64_t frame_interval_100ns);

// Status bar text for the capture source, for example
// "AVerMedia HD Capture GC573 1, 1080p 30".
std::string CaptureLabel(const std::string &device, int width, int height, int64_t frame_interval_100ns);

} // namespace yavcu
