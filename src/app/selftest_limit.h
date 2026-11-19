// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class OutputStage;
namespace selftest {
// The frame rate limit (plan 12) on the 30 fps test pattern: 10 fps presents about 10 frames a second, evenly; 30 and 60
// present every frame; the held-back frames are counted as limited, not as dropped or lost. Leaves the limit off.
void CheckFrameRateLimit(OutputStage &stage);
} // namespace selftest
} // namespace yavcu
