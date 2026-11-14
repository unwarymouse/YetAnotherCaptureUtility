// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/capture_text.h"
#include <cmath>
#include <cstdio>

namespace yavcu {

std::string FpsText(int64_t frame_interval_100ns)
{
	if (frame_interval_100ns <= 0)
		return "";
	const double fps = 10'000'000.0 / (double)frame_interval_100ns;
	char text[32];
	if (std::fabs(fps - std::round(fps)) < 0.005)
		std::snprintf(text, sizeof(text), "%d", (int)std::lround(fps));
	else
		std::snprintf(text, sizeof(text), "%.2f", fps);
	return text;
}

std::string CaptureLabel(const std::string &device, CaptureState state, int width, int height,
			 int64_t frame_interval_100ns)
{
	if (device.empty())
		return "No capture device";
	if (state == CaptureState::Starting)
		return device + ", starting";
	if (state == CaptureState::NoSignal || width <= 0 || height <= 0)
		return device + ", no signal";
	std::string label = device + ", " + std::to_string(height) + "p";
	const std::string fps = FpsText(frame_interval_100ns);
	if (!fps.empty())
		label += " " + fps;
	return label;
}

} // namespace yavcu
