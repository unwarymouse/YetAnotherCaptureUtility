// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's deinterlacing sections (plan 26), on the engine's interlaced 640x360 test pattern at 30 fps.
#pragma once

namespace yavcu {
class Engine;
class FrameTap;
} // namespace yavcu

// "deinterlacing, one field (plan 26)": Off and each one-field mode give one picture per source frame, with the previous picture
// libobs pairs a frame with not counted; the choice reaches the source and stays for a new one. Leaves Off and Top.
void CheckDeinterlaceOneField(yavcu::Engine &engine, yavcu::FrameTap &tap);
// "deinterlacing, two fields (plan 26)": each two-field mode hands on about two pictures per source frame, the second half a frame
// interval after the first; Retro's bar moves forward at every step with the top field first and steps back with the bottom field
// first; the sync mark still lands on the first frame at or after the beep. Leaves Off and Top.
void CheckDeinterlaceTwoFields(yavcu::Engine &engine, yavcu::FrameTap &tap);
