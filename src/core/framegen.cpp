// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/framegen.h"
#include <algorithm>
#include <cctype>
#include <cmath>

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
	case FrameGenMode::Adaptive:
		return "adaptive";
	case FrameGenMode::X3:
		return "x3";
	case FrameGenMode::X4:
		return "x4";
	case FrameGenMode::Driver:
		return "driver";
	}
	return "off";
}

bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode)
{
	std::string lower = text;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	for (FrameGenMode candidate : {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always, FrameGenMode::Adaptive,
				    FrameGenMode::X3, FrameGenMode::X4, FrameGenMode::Driver}) {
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
	case FrameGenMode::Driver:
		return false; // no generator of the program's runs; the stage's driver presents do it (plan 18)
	case FrameGenMode::Always:
	case FrameGenMode::Adaptive:
	case FrameGenMode::X3:
	case FrameGenMode::X4:
		return true;
	case FrameGenMode::Auto:
		return capture_fps > 0.0 && monitor_hz > 0.0 && capture_fps * 2.0 <= monitor_hz * 1.03;
	}
	return false;
}

int FrameGenMultiplier(FrameGenMode mode)
{
	return mode == FrameGenMode::X3 ? 3 : mode == FrameGenMode::X4 ? 4 : 0;
}

bool UsesOwnGenerator(FrameGenMode mode)
{
	return mode == FrameGenMode::Adaptive || FrameGenMultiplier(mode) > 0;
}

GenerationRequest DecideGeneration(FrameGenMode mode, int target_fps, double capture_fps, double monitor_hz, bool failed)
{
	GenerationRequest r;
	if (failed || !FrameGenActive(mode, capture_fps, monitor_hz))
		return r;
	const int multiplier = FrameGenMultiplier(mode);
	r.kind = UsesOwnGenerator(mode) ? GenerationKind::Adaptive : GenerationKind::AmdX2;
	r.target_fps = r.kind == GenerationKind::Adaptive && !multiplier ? target_fps : 0;
	r.multiplier = r.kind == GenerationKind::Adaptive ? multiplier : 0;
	return r;
}

int AutomaticAudioDelayMs(double monitor_hz)
{
	if (!std::isfinite(monitor_hz) || monitor_hz <= 0.0)
		return 20;
	// A tiny rate would give an absurd delay: the caller adds the owner's offset and limits the sum, this only
	// keeps the conversion defined.
	return (int)std::lround(std::min(1000.0 / monitor_hz, 1000.0) + 3.0);
}

} // namespace yavcu
