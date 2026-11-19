// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace yavcu {

// The highest frame rate limit, in frames a second.
inline constexpr int kFrameLimitMax = 240;
// The limits of the Video > Frame Rate Limit menu's fixed entries.
inline constexpr std::array<int, 5> kFrameLimitPresets = {10, 15, 20, 24, 30};
// The limit the "Custom" entry starts with when no custom value was chosen yet.
inline constexpr int kFrameLimitCustomDefault = 20;

// Whether fps is a setting the limit accepts: 0 (off) or 1 to 240.
bool ValidFrameRateLimit(int fps);
// Whether fps is one of kFrameLimitPresets.
bool IsFrameLimitPreset(int fps);
// The text shown when the limit is set; framegen_turned_off adds that frame generation was turned off by it.
std::string FrameLimitMessage(int fps, bool framegen_turned_off);
// What a message about frame generation gains when it turned the limit off.
std::string FrameLimitOffSuffix();
// The text of the status bar's limit field.
std::string FrameLimitFieldText(int fps);

// Decides which frames a frame rate limit shows. It works on the capture times of the frames, not on the clock of the
// machine, so the shown frames are the same whatever the pace of the output.
class FrameLimiter {
public:
	// 0 or less: off. Any change restarts the due time.
	void setLimit(int fps);
	int limit() const { return fps_; }
	// Whether the frame with this capture time (the source's own clock) is shown. frame_interval_ns: the capture's frame
	// interval, 0 when not known (no tolerance then). force: shown whatever the due time, and the due time restarts from it.
	bool due(uint64_t capture_ts_ns, uint64_t frame_interval_ns, bool force = false);

private:
	int fps_ = 0;
	uint64_t step_ns_ = 0;
	uint64_t due_ns_ = 0; // 0: the next frame is shown and restarts it
};

} // namespace yavcu
