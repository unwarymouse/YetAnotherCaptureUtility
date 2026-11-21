// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

enum class FrameGenMode { Off = 0, Auto = 1, Always = 2, Adaptive = 3, X3 = 4, X4 = 5, Driver = 6 };

// What frame generation the output stage runs (output/output_stage.h): none, AMD's x2 (Auto and Always x2), or the
// program's own generator (Adaptive, x3 and x4: Adaptive's machinery, to a target frame rate or to 3 or 4 times the
// game's rate).
enum class GenerationKind { Off = 0, AmdX2 = 1, Adaptive = 2 };

// "off", "auto", "always", "adaptive", "x3", "x4", "driver".
const char *FrameGenModeName(FrameGenMode mode);
// Case-insensitive. False, with *mode unchanged, for any other text.
bool ParseFrameGenMode(const std::string &text, FrameGenMode *mode);
// The fixed multiplier of a mode (plan 9): 3 for X3, 4 for X4, 0 for every other mode (Always x2 is AMD's generator).
int FrameGenMultiplier(FrameGenMode mode);
// Whether a mode runs on the program's own generator (GenerationKind::Adaptive): Adaptive, X3 and X4.
bool UsesOwnGenerator(FrameGenMode mode);

// Whether frames are generated now.
// Off: never. Driver: never (the output stage's driver presents, plan 18). Always, Adaptive, x3 and x4: always, also while
// the rates are not known yet (Adaptive decides itself, from the game's rate, whether it makes frames; core/adaptive.h).
// Auto: when the capture rate is at most half the monitor's refresh rate (with 3 % of slack, so 30 fps on a 59.94 Hz monitor
// qualifies); false while either rate is not known (0).
bool FrameGenActive(FrameGenMode mode, double capture_fps, double monitor_hz);

// What the output stage is asked to run (MainWindow::updateFrameGeneration's decision, plan 13 makes it shared).
struct GenerationRequest {
	GenerationKind kind = GenerationKind::Off;
	int target_fps = 0; // Adaptive without a multiplier only
	int multiplier = 0; // x3 and x4 only
	bool operator==(const GenerationRequest &) const = default;
};
// From the mode, Adaptive's target, the two rates (0 = not known) and whether frame generation failed since the mode was
// chosen (a failed one asks for Off).
GenerationRequest DecideGeneration(FrameGenMode mode, int target_fps, double capture_fps, double monitor_hz, bool failed);

// The sound's automatic delay in ms while frames are generated: one monitor refresh plus 3 ms, rounded to the
// nearest ms (1000 / hz + 3). 20 ms (the value at 60 Hz) when the rate is 0, negative or not finite.
int AutomaticAudioDelayMs(double monitor_hz);

} // namespace yavcu
