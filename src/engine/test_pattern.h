// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// The video-only test pattern, and the same pattern with silent audio. libobs takes a source type's
// output flags from its registration, so the audio variant (OBS_SOURCE_AUDIO) is its own type.
inline constexpr const char *kTestPatternId = "yavcu_test_pattern";
inline constexpr const char *kTestPatternAudioId = "yavcu_test_pattern_audio";

// Registers both source types with libobs. Call after obs_startup.
// Settings: width, height, fps, and audio (bool, default false): with audio set on the audio type,
// the pattern's thread also outputs silent audio (48 kHz stereo float, zero samples) in step with its
// video frames.
void RegisterTestPattern();

} // namespace yavcu
