// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include "core/scaling.h"

namespace yavcu {

// The texts of the advanced status bar's twelve fields, built from plain numbers. A figure that is not
// finite or is negative is "no figure" and prints as "--"; one above 9999 prints as 9999. The texts do not
// depend on the process locale (a decimal point always).

// "To screen 67 ms" (rounded); "To screen --" when nothing was displayed yet or the delay is 0.
std::string ToScreenText(double display_delay_ms, uint64_t displayed);
// "Jitter 0.3 ms" (one decimal); "Jitter --" with fewer than 3 displayed frames.
std::string ScreenJitterText(double jitter_ms, uint64_t displayed);
// "In 30.00 fps" (two decimals); "In --" without an interval.
std::string CaptureRateText(uint64_t capture_interval_ns);
// "Monitor 60 Hz" (rounded); "Monitor --" without a rate.
std::string MonitorText(double refresh_hz);
// "Scale 60 %" (rounded); "Scale --" when either width is not positive.
std::string ScaleText(int shown_width, int cropped_source_width);
// "Gen 1.5 ms" (one decimal); "Gen off" when the generator does not run.
std::string GeneratorText(bool generating, double generate_ms);
// "Audio +42 ms", "Audio -20 ms", "Audio 0 ms".
std::string AudioDelayText(int delay_ms);
// "VSync on", "VSync off", or "VSync on (frame gen)" when frame generation forces it with the setting off.
std::string VsyncText(bool vsync_setting, bool generating);
// "Crop off" when all are 0, else "Crop T0 B0 L256 R256".
std::string CropText(int top, int bottom, int left, int right);
// "Late 35".
std::string LateText(uint64_t late);
// "Unseen 2" (the last 2 seconds); "Unseen --" while nothing was displayed yet.
std::string UnseenText(uint64_t display_missed, uint64_t displayed);
// "Filter FSR 1 0.4 ms": the short name of the scaling filter in use and its graphics-card time per present (one
// decimal); "Filter FSR 1 --" before the first measurement of that filter.
std::string FilterText(ScalingFilter used, double gpu_ms, uint64_t timed);

// Status bar messages of Video > Scaling.
std::string ScalingMessage(ScalingFilter chosen);                  // "Scaling: AMD FSR 1"
std::string SharpnessMessage(int sharpness, ScalingFilter filter); // "Sharpness 90 for AMD FSR 1"
std::string ScaleFactorMessage(ScaleMode mode, int percent);       // "Scale factor: fit the window", "Scale factor 150 %"

// Status bar messages and the failure text of the screenshots (View > Take Screenshot ...) and of the keys.
std::string ScreenshotSavedText(const std::string &name);  // "Screenshot saved: <file name>"
std::string ScreenshotsSavedText(const std::string &raw, const std::string &processed); // "Screenshots saved: <raw name> and <processed name>"
std::string NoScreenshotPictureText();                      // "There is no picture to take a screenshot of."
std::string ScreenshotFailureText(const std::string &name, const std::string &reason); // "The screenshot <name> could not be saved: <reason>"
std::string KeyChangedText(const std::string &action, const std::string &key);         // "Key for <action>: <key>"; "None" for no key
// One message for several changed keys, naming all three: "Screenshot keys: Raw F11, Processed F12, Both F10" ("None" for no key).
std::string KeysChangedText(const std::string &raw, const std::string &processed, const std::string &both);
std::string KeyInUseText(const std::string &key, const std::string &entry);            // "<key> is already used by <entry>."

} // namespace yavcu
