// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {
class Engine;
class OutputStage;
namespace selftest {
// Plan 27: the live view's output stage while a recording runs, on the 640x360 test pattern at 30 fps. The stage's frames and
// picture are measured for 3 seconds without a recording and for 3 seconds with one (x264, High, MKV, into a folder of the run's own
// in %TEMP%, removed after); judged: the stage presents as many frames (within 5 %) and the same picture. Both counts are printed,
// with the start's and the stop's time and the section's, which may take at most 15 s. Leaves the stage as it found it.
void CheckRecordingStage(OutputStage &stage, Engine &engine);
} // namespace selftest
} // namespace yavcu
