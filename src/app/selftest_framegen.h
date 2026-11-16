// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

class Engine;
class OutputStage;

// The program's own frame generator on still test frames, on a Direct3D 11 device of its own (plan 8): the motion field of
// a moving bar, of a panning patterned background and of a still box on it, and the generator's time at 1920x1080 (and,
// from Task 4, the frames at t, a scene cut and the same bar through AMD's generator).
void CheckGeneratorBench();

// Repeat detection (plan 8): still pictures at 1920x1080 on a device of its own (identical pictures, one changed block, a
// cursor of 2 by 2 pixels, a level of noise everywhere), then the output stage on the moving 30 fps pattern (every picture new).
void CheckRepeatBench(OutputStage &stage);

// Adaptive frame generation on the output stage (plan 8), on the engine's test pattern at 60 fps and 1280x720 carrying a
// slower game: 20 fps (each picture three times), 30 fps, uneven repeats (2, 3, 2, 3), a hitch, and 20 fps again after the
// source was opened again at the same size (its capture clock starting again near 0). Judged: the real rate,
// one frame shown per refresh, the bar where its real frames and the moment put it (within 1 pixel), even steps at 60 Hz,
// a hitch held and D grown; printed: D, the generator's time, the rate shown. Leaves the stage with frame generation off
// and the 640x360 pattern at 30 fps.
void CheckAdaptiveOnStage(OutputStage &stage, Engine &engine, double monitor_hz);

} // namespace yavcu
