// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's deinterlacing sections (plan 26), on the engine's interlaced 640x360 test pattern at 30 fps (one line at 240
// fps, one at 25).
#pragma once
#include <string>

namespace yavcu {
class Engine;
class FrameTap;
} // namespace yavcu

// "deinterlacing, one field (plan 26)": Off and each one-field mode give one picture per source frame; the choice reaches the
// source and stays for a new one; with Yadif on the pattern at 240 fps whose clock runs at 90 % of the real time, libobs pairs
// frames (previous pictures counted by the tap) and no previous picture of a pair is counted as a pickup (nothing cancelled, no
// second field). Leaves Off and Top.
void CheckDeinterlaceOneField(yavcu::Engine &engine, yavcu::FrameTap &tap);
// "deinterlacing, two fields (plan 26)": each two-field mode hands on about two pictures per source frame, the second half a frame
// interval after the first and taken when libobs shows it (two canvas frames after its frame); Retro's bar moves forward at every
// step with the top field first and steps back with the bottom field first, and still moves forward with an animated video filter
// (the program's test effect YavcuFrameCount.fx, in <temp>yavcu-engine-check-deinterlace-filter, removed with the filter at its
// end), at 30 fps and at 25 fps; the sync mark still lands on the first frame at or after the beep. Leaves Off and Top.
void CheckDeinterlaceTwoFields(yavcu::Engine &engine, yavcu::FrameTap &tap, const std::string &temp);
