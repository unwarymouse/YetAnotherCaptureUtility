// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include "core/framegen.h"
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

// Status bar messages of Adaptive frame generation (Video > Frame Generation). The monitor's rate is rounded; 0, a negative
// rate or one that is not a number counts as not known.
// "Frame generation adaptive, target 60 fps": the target in use (a custom target, or the monitor's rate for 0);
// "Frame generation adaptive, target the monitor's refresh rate" while that is not known.
std::string AdaptiveMessage(int target_fps, double monitor_hz);
// "Target frame rate: monitor's refresh rate (60 fps)", "Target frame rate: monitor's refresh rate" (not known),
// "Target frame rate: 72 fps".
std::string TargetFrameRateMessage(int target_fps, double monitor_hz);
// The one-time notice of Adaptive (the window adds "This message is shown once.").
std::string AdaptiveNoticeText();
// The Gen figure while Adaptive runs: "Gen 20 to 60 fps 1.2 ms": the game's real rate and the rate shown (whole numbers),
// then the generator's graphics-card time per made frame (one decimal); "--" for the time before its first measurement
// (timed 0) or a time that is no figure (also for the rate shown); "Gen --" while the real rate is not known (0 or no figure).
std::string AdaptiveGeneratorText(double real_fps, double shown_fps, double generator_ms, uint64_t timed);

// Status bar messages of Always x3 and Always x4 (plan 9): "Frame generation always x3".
std::string MultiplierMessage(int multiplier);
// The message of a Frame Generation entry, as the main window shows it: "Frame generation off", "Frame generation automatic",
// "Frame generation always x2", MultiplierMessage(3 or 4), or AdaptiveMessage(target_fps, monitor_hz).
std::string FrameGenModeMessage(FrameGenMode mode, int target_fps, double monitor_hz);
// Driver frame generation (plan 18): real frames in fullscreen with VSync off, for AMD Fluid Motion Frames. The field text
// of the status bar, "Driver: on" in fullscreen and "Driver: fullscreen needed" otherwise.
std::string DriverFieldText(bool fullscreen);
// Driver on Direct3D 10 (plan 19): the driver's frame generation does not work there. The field text, and the status tip of
// the Driver entry while Direct3D 10 is in use.
std::string DriverNotOnD3D10FieldText();
std::string DriverNotOnD3D10Tip();
// The one-time notice of Driver, complete: it already ends with "This message is shown once." and has its own title.
std::string DriverNoticeText();
const char *DriverNoticeTitle(); // "Driver frame generation"
// The message when Target Frame Rate... is used while x3 or x4 runs (the value is kept for Adaptive).
std::string TargetFrameRateUnusedMessage();
// The Gen figure while x3 or x4 runs: "Gen 20 x3 to 60 fps 2.1 ms", or "Gen 30 x3, held to 60 fps 2.1 ms" while 3 times the
// game's rate is above the monitor's rate: the game's real rate, the multiplier, the rate shown (whole numbers) and the
// generator's time as in AdaptiveGeneratorText ("--" before its first measurement or for a time or rate that is no figure);
// "Gen --" while the real rate is not known.
std::string MultipliedGeneratorText(double real_fps, int multiplier, double shown_fps, bool held, double generator_ms,
				    uint64_t timed);

} // namespace yavcu
