// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// The program's own frame generator on still test frames, on a Direct3D 11 device of its own (plan 8): the motion field of
// a moving bar, of a panning patterned background and of a still box on it, and the generator's time at 1920x1080 (and,
// from Task 4, the frames at t, a scene cut and the same bar through AMD's generator).
void CheckGeneratorBench();

} // namespace yavcu
