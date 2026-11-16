// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

class OutputStage;

// The program's own frame generator on still test frames, on a Direct3D 11 device of its own (plan 8): the motion field of
// a moving bar, of a panning patterned background and of a still box on it, and the generator's time at 1920x1080 (and,
// from Task 4, the frames at t, a scene cut and the same bar through AMD's generator).
void CheckGeneratorBench();

// Repeat detection (plan 8): still pictures at 1920x1080 on a device of its own (identical pictures, one changed block, a
// cursor of 2 by 2 pixels, a level of noise everywhere), then the output stage on the moving 30 fps pattern (every picture new).
void CheckRepeatBench(OutputStage &stage);

} // namespace yavcu
