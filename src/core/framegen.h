// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

enum class FrameGenMode { Off = 0, Auto = 1, Always = 2, Adaptive = 3 };

// What frame generation the output stage runs (output/output_stage.h): none, AMD's x2 (Auto and Always x2), or the
// program's own generator to a target frame rate (Adaptive).
enum class GenerationKind { Off = 0, AmdX2 = 1, Adaptive = 2 };

// "off", "auto", "always", "adaptive".
const char *FrameGenModeName(FrameGenMode mode);
// Case-insensitive. False, with *mode unchanged, for any other text.
bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode);

// Whether frames are generated now.
// Off: never. Always and Adaptive: always, also while the rates are not known yet (Adaptive decides itself, from the game's
// rate, whether it makes frames; core/adaptive.h). Auto: when the capture rate is at most half the monitor's refresh rate
// (with 3 % of slack, so 30 fps on a 59.94 Hz monitor qualifies); false while either rate is not known (0).
bool FrameGenActive(FrameGenMode mode, double capture_fps, double monitor_hz);

// The sound's automatic delay in ms while frames are generated: one monitor refresh plus 3 ms, rounded to the
// nearest ms (1000 / hz + 3). 20 ms (the value at 60 Hz) when the rate is 0, negative or not finite.
int AutomaticAudioDelayMs(double monitor_hz);

} // namespace yavcu
