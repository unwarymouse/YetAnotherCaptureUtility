// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

class Engine;
class OutputStage;

// The sync test's picture side (plan 10), on the test pattern with sound at 30 fps and 640x360: with frame generation off,
// AMD's x2, Adaptive and x3, a mark is armed (FrameTap::armSyncMark) and watched (OutputStage::watchSyncMark). Judged: the
// marked frame is the first at or after the beep's time (within one frame interval), its present's screen time is
// measured and comes after the marked frame's pickup (within 250 ms), and with frame generation off its picture is gray
// (48 within 3). x2, Adaptive and x3 are each not judged when their generator does not start. Leaves frame generation off
// and the 640x360 pattern at 30 fps without sound.
void CheckSyncMark(OutputStage &stage, Engine &engine);

} // namespace yavcu
