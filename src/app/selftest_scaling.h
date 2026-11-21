// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/scaling.h"

namespace yavcu {
class OutputStage;

// The scaling section of the self-test (selftest_scaling.cpp). First the filters on a still frame of the test
// pattern, on a Direct3D 11 device of its own (exact pixels, the old bilinear path, the processor's Lanczos,
// fallbacks, sharpness, properties of the ports); then each filter on the output stage, enlarging and shrinking
// (the picture's size, the filter in use, the graphics card's time per present). Leaves the stage with Bilinear,
// fit, keep-aspect off and a 400x300 back buffer, as CheckCropAndVsync left it.
// bench false (the Direct3D 12 run, plan 16): the still frames on a device of their own are left out.
void CheckScaling(OutputStage &stage, bool bench = true);
// The first part of CheckScaling: the filters on a still frame on a device of their own (selftest_scaling_bench.cpp).
void CheckScalingBench();

namespace selftest {
// A scaling choice for the self-test's scaling sections (defined in selftest_scaling.cpp).
ScalingChoice Choice(ScalingFilter filter, ScaleMode mode = ScaleMode::Fit, int percent = 100, int sharpness = 0);
// The size of the test pattern's frame, which both parts of the scaling section use.
constexpr int kPatternW = 640;
constexpr int kPatternH = 360;
} // namespace selftest

} // namespace yavcu
