// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace yavcu {

// The texts of the advanced status bar's eleven fields, built from plain numbers. A figure that is not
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

} // namespace yavcu
