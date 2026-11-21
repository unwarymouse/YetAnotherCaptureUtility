// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class Engine;
class OutputStage;
namespace selftest {
// The user's filters (plan 15) on the 30 fps test pattern: with Color Correction, Sharpen and Crop/Pad on, frames flow as
// without them (presented + dropped + held back within 2 of the frames handed off, no frame skipped by the tap), and the
// graphics-card time of drawing the capture with the filters is printed, then without them. About 5.5 s. Leaves no filter.
void CheckFilterChain(Engine &engine, OutputStage &stage);
} // namespace selftest
} // namespace yavcu
