// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/status_text.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace yavcu {

namespace {

// printf into a std::string, for whole numbers only: the decimal texts are built by hand below, so no
// text depends on the process locale.
template<typename... Args> std::string Format(const char *format, Args... args)
{
	char buffer[96];
	std::snprintf(buffer, sizeof buffer, format, args...);
	return buffer;
}

// The largest value that is printed; a larger one is shown as this.
constexpr double kLargest = 9999.0;

// A figure that can be shown: finite and not negative.
bool Measurable(double value)
{
	return std::isfinite(value) && value >= 0.0;
}

// "12" for 12.4: rounded to whole numbers, clamped.
std::string Whole(double value)
{
	return std::to_string(std::llround(std::min(value, kLargest)));
}

// "12.4": rounded to tenths with integer arithmetic, so the separator is always a point.
std::string Tenths(double value)
{
	const long long tenths = std::llround(std::min(value, kLargest) * 10.0);
	return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10);
}

// "30.00": rounded to hundredths, the same way.
std::string Hundredths(double value)
{
	const long long hundredths = std::llround(std::min(value, kLargest) * 100.0);
	const long long fraction = hundredths % 100;
	return std::to_string(hundredths / 100) + "." + (fraction < 10 ? "0" : "") + std::to_string(fraction);
}

// The monitor's rate rounded, or 0 when it is not known.
long long RoundedHz(double hz)
{
	return Measurable(hz) && hz > 0.0 ? std::llround(std::min(hz, kLargest)) : 0;
}

} // namespace

std::string ToScreenText(double display_delay_ms, uint64_t displayed)
{
	if (displayed == 0 || !Measurable(display_delay_ms) || display_delay_ms <= 0.0)
		return "To screen --";
	return "To screen " + Whole(display_delay_ms) + " ms";
}

std::string ScreenJitterText(double jitter_ms, uint64_t displayed)
{
	if (displayed < 3 || !Measurable(jitter_ms))
		return "Jitter --";
	return "Jitter " + Tenths(jitter_ms) + " ms";
}

std::string CaptureRateText(uint64_t capture_interval_ns)
{
	if (capture_interval_ns == 0)
		return "In --";
	return "In " + Hundredths(1e9 / (double)capture_interval_ns) + " fps";
}

std::string MonitorText(double refresh_hz)
{
	if (!Measurable(refresh_hz) || refresh_hz <= 0.0)
		return "Monitor --";
	return "Monitor " + Whole(refresh_hz) + " Hz";
}

std::string ScaleText(int shown_width, int cropped_source_width)
{
	if (shown_width <= 0 || cropped_source_width <= 0)
		return "Scale --";
	const long long percent = (100LL * shown_width + cropped_source_width / 2) / cropped_source_width;
	return "Scale " + std::to_string(percent) + " %";
}

std::string GeneratorText(bool generating, double generate_ms)
{
	if (!generating)
		return "Gen off";
	if (!Measurable(generate_ms))
		return "Gen --";
	return "Gen " + Tenths(generate_ms) + " ms";
}

std::string AudioDelayText(int delay_ms)
{
	if (delay_ms > 0)
		return Format("Audio +%d ms", delay_ms);
	return Format("Audio %d ms", delay_ms);
}

std::string VsyncText(bool vsync_setting, bool generating)
{
	if (vsync_setting)
		return "VSync on";
	return generating ? "VSync on (frame gen)" : "VSync off";
}

std::string CropText(int top, int bottom, int left, int right)
{
	if (top == 0 && bottom == 0 && left == 0 && right == 0)
		return "Crop off";
	return Format("Crop T%d B%d L%d R%d", top, bottom, left, right);
}

std::string LateText(uint64_t late)
{
	return Format("Late %llu", (unsigned long long)late);
}

std::string UnseenText(uint64_t display_missed, uint64_t displayed)
{
	if (displayed == 0)
		return "Unseen --";
	return Format("Unseen %llu", (unsigned long long)display_missed);
}

std::string FilterText(ScalingFilter used, double gpu_ms, uint64_t timed)
{
	const std::string name = std::string("Filter ") + FilterInfo(used).short_name;
	if (timed == 0 || !Measurable(gpu_ms))
		return name + " --";
	return name + " " + Tenths(gpu_ms) + " ms";
}

std::string ScalingMessage(ScalingFilter chosen)
{
	return std::string("Scaling: ") + FilterInfo(chosen).name;
}

std::string SharpnessMessage(int sharpness, ScalingFilter filter)
{
	return Format("Sharpness %d for ", sharpness) + FilterInfo(filter).name;
}

std::string ScaleFactorMessage(ScaleMode mode, int percent)
{
	if (mode == ScaleMode::Fit)
		return "Scale factor: fit the window";
	return Format("Scale factor %d %%", percent);
}

std::string ScreenshotSavedText(const std::string &name)
{
	return "Screenshot saved: " + name;
}

std::string ScreenshotsSavedText(const std::string &raw, const std::string &processed)
{
	return "Screenshots saved: " + raw + " and " + processed;
}

std::string NoScreenshotPictureText()
{
	return "There is no picture to take a screenshot of.";
}

std::string ScreenshotFailureText(const std::string &name, const std::string &reason)
{
	return "The screenshot " + name + " could not be saved: " + reason;
}

std::string KeyChangedText(const std::string &action, const std::string &key)
{
	return "Key for " + action + ": " + (key.empty() ? std::string("None") : key);
}

std::string KeysChangedText(const std::string &raw, const std::string &processed, const std::string &both)
{
	auto key = [](const std::string &text) { return text.empty() ? std::string("None") : text; };
	return "Screenshot keys: Raw " + key(raw) + ", Processed " + key(processed) + ", Both " + key(both);
}

std::string KeyInUseText(const std::string &key, const std::string &entry)
{
	return key + " is already used by " + entry + ".";
}

std::string AdaptiveMessage(int target_fps, double monitor_hz)
{
	if (target_fps > 0)
		return Format("Frame generation adaptive, target %d fps", target_fps);
	const long long hz = RoundedHz(monitor_hz);
	if (hz <= 0)
		return "Frame generation adaptive, target the monitor's refresh rate";
	return Format("Frame generation adaptive, target %lld fps", hz);
}

std::string TargetFrameRateMessage(int target_fps, double monitor_hz)
{
	if (target_fps > 0)
		return Format("Target frame rate: %d fps", target_fps);
	const long long hz = RoundedHz(monitor_hz);
	if (hz <= 0)
		return "Target frame rate: monitor's refresh rate";
	return Format("Target frame rate: monitor's refresh rate (%lld fps)", hz);
}

std::string AdaptiveNoticeText()
{
	return "Adaptive frame generation adds delay: about one of the game's frames. It works best when the capture runs at "
	       "the console's own rate, usually 60 fps (File > Capture Device).";
}

std::string AdaptiveGeneratorText(double real_fps, double shown_fps, double generator_ms, uint64_t timed)
{
	if (!Measurable(real_fps) || real_fps <= 0.0)
		return "Gen --";
	const std::string shown = Measurable(shown_fps) ? Whole(shown_fps) : std::string("--");
	const std::string time = timed > 0 && Measurable(generator_ms) ? Tenths(generator_ms) + " ms" : std::string("--");
	return "Gen " + Whole(real_fps) + " to " + shown + " fps " + time;
}

std::string MultiplierMessage(int multiplier)
{
	return Format("Frame generation always x%d", multiplier);
}

std::string FrameGenModeMessage(FrameGenMode mode, int target_fps, double monitor_hz)
{
	switch (mode) {
	case FrameGenMode::Off:
		return "Frame generation off";
	case FrameGenMode::Auto:
		return "Frame generation automatic";
	case FrameGenMode::Always:
		return "Frame generation always x2";
	case FrameGenMode::X3:
	case FrameGenMode::X4:
		return MultiplierMessage(FrameGenMultiplier(mode));
	case FrameGenMode::Driver:
		return "Frame generation driver";
	case FrameGenMode::Adaptive:
		break;
	}
	return AdaptiveMessage(target_fps, monitor_hz);
}

std::string DriverFieldText(bool fullscreen)
{
	return fullscreen ? "Driver: on" : "Driver: fullscreen needed";
}

std::string DriverNotOnD3D10FieldText()
{
	return "Driver: not on Direct3D 10";
}

std::string DriverNotOnD3D10Tip()
{
	return "AMD Fluid Motion Frames does not work with Direct3D 10. Choose Direct3D 11 or 12 in Video > Renderer to use it.";
}

std::string DriverNoticeText()
{
	return "Driver frame generation shows real frames in fullscreen with VSync off, so that AMD Fluid Motion Frames can add "
	       "frames. Turn Fluid Motion Frames on for yavcu.exe (or for all games) in AMD Software: Adrenalin Edition. The "
	       "program cannot tell whether the driver is adding frames.\n\nThis message is shown once.";
}

const char *DriverNoticeTitle()
{
	return "Driver frame generation";
}

std::string TargetFrameRateUnusedMessage()
{
	return "The target frame rate is used with Adaptive; x3 and x4 follow the game's rate.";
}

std::string MultipliedGeneratorText(double real_fps, int multiplier, double shown_fps, bool held, double generator_ms,
				    uint64_t timed)
{
	if (!Measurable(real_fps) || real_fps <= 0.0)
		return "Gen --";
	const std::string shown = Measurable(shown_fps) ? Whole(shown_fps) : std::string("--");
	const std::string time = timed > 0 && Measurable(generator_ms) ? Tenths(generator_ms) + " ms" : std::string("--");
	return "Gen " + Whole(real_fps) + Format(" x%d", multiplier) + (held ? ", held to " : " to ") + shown + " fps " + time;
}

} // namespace yavcu
