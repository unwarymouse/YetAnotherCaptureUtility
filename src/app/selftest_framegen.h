// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

struct IDXGIAdapter1;

namespace yavcu {

class OutputStage;

// The program's own frame generator on still test frames, on a Direct3D 11 device of its own (plan 8): the motion field of
// a moving bar, of a panning patterned background and of a still box on it, and the generator's time at 1920x1080 (and,
// from Task 4, the frames at t, a scene cut and the same bar through AMD's generator).
void CheckGeneratorBench();
// Plan 23: the same bench on another graphics adapter (the self-test's run on the other adapter): the bar at t = 0.5 within
// 1 pixel at both edges (judged) and the time of a made frame with its pair's fields (printed). name: the adapter's written name.
void CheckGeneratorBenchOn(IDXGIAdapter1 *adapter, const std::string &name);

// Repeat detection (plan 8): still pictures at 1920x1080 on a device of its own (identical pictures, one changed block, a
// cursor of 2 by 2 pixels, a level of noise everywhere), then the output stage on the moving 30 fps pattern (every picture new).
void CheckRepeatBench(OutputStage &stage);

} // namespace yavcu
