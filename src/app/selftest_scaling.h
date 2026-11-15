// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class OutputStage;

// The scaling section of the self-test (selftest_scaling.cpp). First the filters on a still frame of the test
// pattern, on a Direct3D 11 device of its own (exact pixels, the old bilinear path, the processor's Lanczos,
// fallbacks, sharpness, properties of the ports); then each filter on the output stage, enlarging and shrinking
// (the picture's size, the filter in use, the graphics card's time per present). Leaves the stage with Bilinear,
// fit, keep-aspect off and a 400x300 back buffer, as CheckCropAndVsync left it.
void CheckScaling(OutputStage &stage);

} // namespace yavcu
