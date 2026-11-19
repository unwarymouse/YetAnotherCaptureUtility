// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <cstdint>
#include <string>
#include <vector>
#include "core/frame_limit.h"

using namespace yavcu;

namespace {
constexpr uint64_t kMs = 1'000'000;
constexpr uint64_t k60 = 16'666'667; // ns per frame at 60 fps

// Feeds `count` frames at 60 fps (times start at 1 s, plus jitter[k % jitter.size()] ns) and returns the indexes shown.
std::vector<int> Shown(FrameLimiter &limiter, int count, const std::vector<int64_t> &jitter = {0})
{
	std::vector<int> shown;
	for (int k = 0; k < count; ++k) {
		const uint64_t ts = 1000 * kMs + (uint64_t)k * k60 + (uint64_t)jitter[(size_t)k % jitter.size()];
		if (limiter.due(ts, k60))
			shown.push_back(k);
	}
	return shown;
}
} // namespace

TEST(frame_limit_values)
{
	CHECK(ValidFrameRateLimit(0));
	CHECK(ValidFrameRateLimit(1));
	CHECK(ValidFrameRateLimit(240));
	CHECK(!ValidFrameRateLimit(-1));
	CHECK(!ValidFrameRateLimit(241));
	CHECK(IsFrameLimitPreset(24));
	CHECK(!IsFrameLimitPreset(25));
	CHECK(!IsFrameLimitPreset(0));
}

TEST(frame_limit_texts)
{
	CHECK_EQ(FrameLimitMessage(20, false), std::string("Frame rate limit 20 fps"));
	CHECK_EQ(FrameLimitMessage(20, true), std::string("Frame rate limit 20 fps; frame generation off"));
	CHECK_EQ(FrameLimitMessage(0, false), std::string("Frame rate limit off"));
	CHECK_EQ(FrameLimitOffSuffix(), std::string("; frame rate limit off"));
	CHECK_EQ(FrameLimitFieldText(15), std::string("Limit: 15 fps"));
}

TEST(frame_limit_off_shows_every_frame)
{
	FrameLimiter limiter;
	CHECK_EQ(Shown(limiter, 60).size(), (size_t)60);
}

TEST(frame_limit_20_of_60_is_every_third_frame)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	const std::vector<int> shown = Shown(limiter, 60);
	CHECK_EQ(shown.size(), (size_t)20);
	for (size_t i = 0; i < shown.size(); ++i)
		CHECK_EQ(shown[i], (int)i * 3);
}

TEST(frame_limit_30_of_60_is_every_other_frame)
{
	FrameLimiter limiter;
	limiter.setLimit(30);
	const std::vector<int> shown = Shown(limiter, 60);
	CHECK_EQ(shown.size(), (size_t)30);
	for (size_t i = 0; i < shown.size(); ++i)
		CHECK_EQ(shown[i], (int)i * 2);
}

TEST(frame_limit_25_of_60_averages_25_with_gaps_of_two_and_three)
{
	FrameLimiter limiter;
	limiter.setLimit(25);
	const std::vector<int> shown = Shown(limiter, 600); // 10 seconds
	CHECK(shown.size() >= 249 && shown.size() <= 251);
	for (size_t i = 1; i < shown.size(); ++i) {
		const int gap = shown[i] - shown[i - 1];
		CHECK(gap == 2 || gap == 3);
	}
}

TEST(frame_limit_at_or_above_the_capture_rate_shows_every_frame)
{
	for (const int fps : {60, 61, 120, 240}) {
		FrameLimiter limiter;
		limiter.setLimit(fps);
		CHECK_EQ(Shown(limiter, 120).size(), (size_t)120);
	}
}

TEST(frame_limit_jitter_of_a_fifth_of_an_interval_keeps_every_third_frame)
{
	// Capture times within +-1/10 of an interval of their place (a spread of a fifth).
	const std::vector<int64_t> jitter = {0, 1'500'000, -1'600'000, 1'200'000, -1'000'000, 1'666'000, -1'666'000};
	FrameLimiter limiter;
	limiter.setLimit(20);
	const std::vector<int> shown = Shown(limiter, 120, jitter);
	CHECK_EQ(shown.size(), (size_t)40);
	for (size_t i = 0; i < shown.size(); ++i)
		CHECK_EQ(shown[i], (int)i * 3);
}

TEST(frame_limit_a_gap_restarts_without_a_burst)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	CHECK(limiter.due(1000 * kMs, k60));
	CHECK(!limiter.due(1000 * kMs + k60, k60));
	// One second without frames: the next frame is shown, and the following two are not (no catching up).
	CHECK(limiter.due(2000 * kMs, k60));
	CHECK(!limiter.due(2000 * kMs + k60, k60));
	CHECK(!limiter.due(2000 * kMs + 2 * k60, k60));
	CHECK(limiter.due(2000 * kMs + 3 * k60, k60));
}

TEST(frame_limit_a_new_limit_takes_effect_at_the_next_frame)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	CHECK(limiter.due(1000 * kMs, k60));
	CHECK(!limiter.due(1000 * kMs + k60, k60));
	limiter.setLimit(10);
	CHECK(limiter.due(1000 * kMs + 2 * k60, k60)); // restarted: shown
	for (int k = 3; k < 8; ++k)
		CHECK(!limiter.due(1000 * kMs + (uint64_t)k * k60, k60)); // the next 5 frames are not (100 ms steps)
	CHECK(limiter.due(1000 * kMs + 8 * k60, k60));
	limiter.setLimit(0);
	CHECK(limiter.due(1000 * kMs + 9 * k60, k60));
	CHECK(limiter.due(1000 * kMs + 10 * k60, k60));
}

TEST(frame_limit_a_forced_frame_is_shown_and_restarts_the_due_time)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	CHECK(limiter.due(1000 * kMs, k60));
	CHECK(limiter.due(1000 * kMs + k60, k60, true)); // the sync test's gray frame
	CHECK(!limiter.due(1000 * kMs + 2 * k60, k60));
	CHECK(!limiter.due(1000 * kMs + 3 * k60, k60));
	CHECK(limiter.due(1000 * kMs + 4 * k60, k60)); // three frames after the forced one
}

TEST(frame_limit_a_backward_clock_restarts)
{
	FrameLimiter limiter;
	limiter.setLimit(20);
	CHECK(limiter.due(1000 * kMs, k60));
	CHECK(!limiter.due(1000 * kMs + k60, k60));
	// The source's clock jumps back to 500 ms (a device restart): that frame is shown and restarts the due time.
	CHECK(limiter.due(500 * kMs, k60));
	CHECK(!limiter.due(500 * kMs + k60, k60));
	CHECK(!limiter.due(500 * kMs + 2 * k60, k60));
	CHECK(limiter.due(500 * kMs + 3 * k60, k60));
}
