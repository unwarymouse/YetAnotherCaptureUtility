// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

class Engine;
class OutputStage;

// Adaptive frame generation on the output stage (plan 8), on the engine's test pattern at 60 fps and 1280x720 carrying a
// slower game: 20 fps (each picture three times), 30 fps, uneven repeats (2, 3, 2, 3), a hitch, and 20 fps again after the
// source was opened again at the same size (its capture clock starting again near 0). Judged: the real rate,
// one frame shown per refresh, the bar where its real frames and the moment put it (within 1 pixel), even steps at 60 Hz,
// a hitch held and D grown; printed: D, the generator's time, the rate shown. Then x3 and x4 (plan 9): a 20 fps game at x3
// (60, not held) and at x4 (held to 60), a 15 fps game at x4 (60, not held) and at x3 (45 below a 60 Hz monitor's rate): the
// target, the hold and the rate shown; at the monitor's rate also Adaptive's judged lines. Leaves the stage with frame generation off
// and the 640x360 pattern at 30 fps.
void CheckAdaptiveOnStage(OutputStage &stage, Engine &engine, double monitor_hz);

} // namespace yavcu
