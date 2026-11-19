// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/frame_limit.h"
#include <algorithm>

namespace yavcu {

bool ValidFrameRateLimit(int fps)
{
	return fps >= 0 && fps <= kFrameLimitMax;
}

bool IsFrameLimitPreset(int fps)
{
	return std::find(kFrameLimitPresets.begin(), kFrameLimitPresets.end(), fps) != kFrameLimitPresets.end();
}

std::string FrameLimitMessage(int fps, bool framegen_turned_off)
{
	if (fps <= 0)
		return "Frame rate limit off";
	return "Frame rate limit " + std::to_string(fps) + " fps" + (framegen_turned_off ? "; frame generation off" : "");
}

std::string FrameLimitOffSuffix()
{
	return "; frame rate limit off";
}

std::string FrameLimitFieldText(int fps)
{
	return "Limit: " + std::to_string(fps) + " fps";
}

void FrameLimiter::setLimit(int fps)
{
	fps_ = fps > 0 ? fps : 0;
	step_ns_ = fps_ ? 1'000'000'000ull / (uint64_t)fps_ : 0;
	due_ns_ = 0;
}

bool FrameLimiter::due(uint64_t capture_ts_ns, uint64_t frame_interval_ns, bool force)
{
	if (fps_ == 0)
		return true;
	// The first frame, a forced one, and one more than a step after the due time (a gap in the capture, or a limit at or
	// above the capture rate) are shown and restart the due time, so nothing is caught up in a burst. So is a frame more than
	// two steps before the due time: the source's clock went backwards (a device restart), and waiting for it to catch up
	// would freeze the picture.
	if (force || due_ns_ == 0 || capture_ts_ns > due_ns_ + step_ns_ || capture_ts_ns + 2 * step_ns_ < due_ns_) {
		due_ns_ = capture_ts_ns + step_ns_;
		return true;
	}
	// A quarter of the capture's interval absorbs jitter in the capture times.
	if (capture_ts_ns + frame_interval_ns / 4 < due_ns_)
		return false;
	// From the previous due time, not from this frame's time: the average rate stays exact on uneven ratios.
	due_ns_ += step_ns_;
	return true;
}

} // namespace yavcu
