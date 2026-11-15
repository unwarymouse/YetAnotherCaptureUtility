// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/status_text.h"
#include <cmath>
#include <cstdio>

namespace yavcu {

namespace {

// printf into a std::string.
template<typename... Args> std::string Format(const char *format, Args... args)
{
	char buffer[96];
	std::snprintf(buffer, sizeof buffer, format, args...);
	return buffer;
}

} // namespace

std::string ToScreenText(double display_delay_ms, uint64_t displayed)
{
	if (displayed == 0 || display_delay_ms <= 0.0)
		return "To screen --";
	return Format("To screen %.0f ms", display_delay_ms);
}

std::string ScreenJitterText(double jitter_ms, uint64_t displayed)
{
	if (displayed < 3)
		return "Jitter --";
	return Format("Jitter %.1f ms", jitter_ms);
}

std::string CaptureRateText(uint64_t capture_interval_ns)
{
	if (capture_interval_ns == 0)
		return "In --";
	return Format("In %.2f fps", 1e9 / (double)capture_interval_ns);
}

std::string MonitorText(double refresh_hz)
{
	if (!(refresh_hz > 0.0))
		return "Monitor --";
	return Format("Monitor %.0f Hz", refresh_hz);
}

std::string ScaleText(int shown_width, int cropped_source_width)
{
	if (shown_width <= 0 || cropped_source_width <= 0)
		return "Scale --";
	return Format("Scale %.0f %%", 100.0 * shown_width / cropped_source_width);
}

std::string GeneratorText(bool generating, double generate_ms)
{
	if (!generating)
		return "Gen off";
	return Format("Gen %.1f ms", generate_ms);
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

std::string UnseenText(uint64_t display_missed)
{
	return Format("Unseen %llu", (unsigned long long)display_missed);
}

} // namespace yavcu
