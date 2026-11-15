// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/framegen.h"
#include <algorithm>
#include <cctype>

namespace yavcu {

const char *FrameGenModeName(FrameGenMode mode)
{
	switch (mode) {
	case FrameGenMode::Off:
		return "off";
	case FrameGenMode::Auto:
		return "auto";
	case FrameGenMode::Always:
		return "always";
	}
	return "off";
}

bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode)
{
	std::string lower = text;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	for (FrameGenMode candidate : {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always}) {
		if (lower == FrameGenModeName(candidate)) {
			*mode = candidate;
			return true;
		}
	}
	return false;
}

bool FrameGenActive(FrameGenMode mode, double capture_fps, double monitor_hz)
{
	switch (mode) {
	case FrameGenMode::Off:
		return false;
	case FrameGenMode::Always:
		return true;
	case FrameGenMode::Auto:
		return capture_fps > 0.0 && monitor_hz > 0.0 && capture_fps * 2.0 <= monitor_hz * 1.03;
	}
	return false;
}

} // namespace yavcu
