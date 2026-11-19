// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class FrameTap;
class OutputStage;
namespace selftest {
// The frame rate limit (plan 12) on the 30 fps test pattern: 10 fps presents about 10 frames a second, evenly; 30 and 60
// present every frame; the held-back frames are counted as limited, not as dropped or lost: presented + limited + dropped
// matches the frames the tap handed off, and the tap skipped none and saw no upstream gap. Leaves the limit off.
void CheckFrameRateLimit(OutputStage &stage, FrameTap &tap);
} // namespace selftest
} // namespace yavcu
