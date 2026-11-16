// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>
#include "core/adaptive.h"

using namespace yavcu;

namespace {

constexpr uint64_t kMs = 1'000'000ull;
constexpr uint64_t kSecond = 1'000'000'000ull;
constexpr uint64_t kP = 16'666'667ull; // one picture of a 60 fps capture, and one refresh of a 60 Hz monitor
constexpr uint64_t kStart = 1'000'000'000ull;

// A 60 fps capture: picture k has the capture time kStart + k * kP, is picked up 3 ms after it and arrives on the output
// thread arrival_delay(k) after it (5 ms unless a test says otherwise); is_new(k) says which pictures are new frames of the
// game (every third: a 20 fps game). The refreshes come every kP, refresh_offset after the pictures. Everything happens in
// time order up to `until`; every decision is kept with its frame time; want_real(i) asks the i-th decision for a real frame.
struct Sim {
	AdaptiveTimeline timeline;
	std::function<bool(uint64_t)> is_new = [](uint64_t k) { return k % 3 == 0; };
	std::function<uint64_t(uint64_t)> arrival_delay = [](uint64_t) { return 5 * kMs; };
	std::function<bool(size_t)> want_real = [](size_t) { return false; };
	uint64_t refresh_offset = 20 * kMs;
	uint64_t next_picture = 0;
	uint64_t next_refresh = 0;
	uint64_t next_id = 1;
	std::vector<std::pair<uint64_t, AdaptiveShow>> shows;

	void runUntil(uint64_t until)
	{
		for (;;) {
			const uint64_t capture = kStart + next_picture * kP;
			const uint64_t arrival = capture + arrival_delay(next_picture);
			const uint64_t refresh = kStart + refresh_offset + next_refresh * kP;
			if (std::min(arrival, refresh) > until)
				return;
			if (arrival <= refresh) {
				timeline.onPicture(capture, capture + 3 * kMs, arrival);
				if (is_new(next_picture))
					timeline.onNewFrame(next_id++, capture, arrival);
				++next_picture;
			} else {
				const bool real = want_real(shows.size());
				shows.push_back({refresh, timeline.decide(refresh, (uint64_t)kGeneratorAllowanceNs, real)});
				++next_refresh;
			}
		}
	}
	// The decisions whose frame time is at or after from_ns.
	std::vector<AdaptiveShow> from(uint64_t from_ns) const
	{
		std::vector<AdaptiveShow> out;
		for (const auto &s : shows)
			if (s.first >= from_ns)
				out.push_back(s.second);
		return out;
	}
};

// The wakes of a 60 Hz monitor with up to 1.5 ms of jitter either way.
uint64_t JitteredWake(int j)
{
	const int64_t jitter = ((int64_t)((j * 7919) % 31) - 15) * 100'000;
	return (uint64_t)((int64_t)(kStart + (uint64_t)j * kP) + jitter);
}

} // namespace

TEST(adaptive_block_threshold_is_the_mean_level_times_64)
{
	CHECK_EQ(BlockThreshold(2.0), 128u);
	CHECK_EQ(BlockThreshold(0.5), 32u);
	CHECK_EQ(BlockThreshold(2.01), 128u); // 128.64, rounded down
	CHECK_EQ(BlockThreshold(0.0), 0u);
	CHECK_EQ(BlockThreshold(-1.0), 0u);
	CHECK_EQ(BlockThreshold(std::numeric_limits<double>::quiet_NaN()), 0u);
}

TEST(adaptive_a_repeat_has_no_block_above_the_threshold)
{
	CHECK_EQ(kRepeatThresholdLevels, 2.0);
	CHECK(IsRepeat(BlockDiffFigures{100, 0, 0}));
	CHECK(IsRepeat(BlockDiffFigures{100, 128, 0})); // at the threshold of 2 levels
	CHECK(!IsRepeat(BlockDiffFigures{100, 129, 1}));
	CHECK(!IsRepeat(BlockDiffFigures{0, 0, 0})); // nothing was compared: a new frame
	CHECK(IsRepeat(BlockDiffFigures{100, 0, 0}, 0.0));
	CHECK(!IsRepeat(BlockDiffFigures{100, 1, 1}, 0.0));
}

TEST(adaptive_repeat_bins_are_mean_levels_per_pixel)
{
	CHECK_EQ(RepeatBin(0), 0);
	CHECK_EQ(RepeatBin(1), 1);
	CHECK_EQ(RepeatBin(16), 1); // 0.25 levels
	CHECK_EQ(RepeatBin(17), 2);
	CHECK_EQ(RepeatBin(32), 2);
	CHECK_EQ(RepeatBin(64), 3);
	CHECK_EQ(RepeatBin(128), 4);
	CHECK_EQ(RepeatBin(129), 5);
	CHECK_EQ(RepeatBin(2048), 8);
	CHECK_EQ(RepeatBin(2049), 9);
	CHECK_EQ(RepeatBin(16320), 9);
	CHECK(std::string(RepeatBinName(0)) == "0");
	CHECK(std::string(RepeatBinName(4)) == "<=2");
	CHECK(std::string(RepeatBinName(9)) == ">32");
	CHECK(std::string(RepeatBinName(42)) == ">32"); // clamped
}

TEST(adaptive_target_fps_is_0_or_30_to_240)
{
	CHECK(ValidTargetFps(0));
	CHECK(ValidTargetFps(30));
	CHECK(ValidTargetFps(240));
	CHECK(!ValidTargetFps(29));
	CHECK(!ValidTargetFps(241));
	CHECK(!ValidTargetFps(-60));
}

TEST(adaptive_effective_target_is_held_to_the_monitor_rate)
{
	CHECK_EQ(EffectiveTargetFps(0, 60.0), 60.0);
	CHECK_EQ(EffectiveTargetFps(0, 144.0), 144.0);
	CHECK_EQ(EffectiveTargetFps(30, 60.0), 30.0);
	CHECK_EQ(EffectiveTargetFps(72, 60.0), 60.0);
	CHECK_EQ(EffectiveTargetFps(240, 240.0), 240.0);
	CHECK_EQ(EffectiveTargetFps(0, 0.0), 0.0);    // the monitor's rate is not known
	CHECK_EQ(EffectiveTargetFps(72, 0.0), 72.0);  // a custom target as it is
	CHECK_EQ(EffectiveTargetFps(25, 60.0), 60.0); // not a valid target: the monitor's rate
}

TEST(adaptive_target_at_the_monitor_rate_makes_every_refresh_a_frame_time)
{
	TargetFrameTimes times;
	for (int j = 0; j < 30; ++j) {
		bool fresh = false;
		const uint64_t wake = kStart + (uint64_t)j * kP + (uint64_t)(j % 3) * 300'000ull;
		CHECK_EQ(times.onRefresh(wake, EffectiveTargetFps(0, 60.0), 60.0, &fresh), wake);
		CHECK(fresh);
	}
	// 120 is held to 60 by EffectiveTargetFps; 59.8 is within 0.5 % of 60.
	bool fresh = false;
	CHECK_EQ(times.onRefresh(kStart, EffectiveTargetFps(120, 60.0), 60.0, &fresh), kStart);
	CHECK(fresh);
	CHECK_EQ(times.onRefresh(kStart + kP, 59.8, 60.0, &fresh), kStart + kP);
	CHECK(fresh);
}

TEST(adaptive_target_of_half_the_monitor_rate_changes_every_second_refresh)
{
	TargetFrameTimes times;
	std::vector<bool> fresh_at;
	uint64_t previous = 0;
	for (int j = 0; j < 120; ++j) {
		bool fresh = false;
		const uint64_t t = times.onRefresh(JitteredWake(j), 30.0, 60.0, &fresh);
		CHECK(t <= JitteredWake(j));
		CHECK(j == 0 || t >= previous);
		previous = t;
		fresh_at.push_back(fresh);
	}
	CHECK(fresh_at[0]);
	for (int j = 1; j < 120; ++j)
		CHECK(fresh_at[(size_t)j] == (j % 2 == 0));
}

TEST(adaptive_target_that_does_not_divide_the_monitor_rate_shows_unevenly)
{
	TargetFrameTimes times;
	int fresh_count = 0;
	int last_fresh = 0;
	bool saw_one = false, saw_two = false, saw_other = false;
	for (int j = 0; j < 61; ++j) {
		bool fresh = false;
		times.onRefresh(kStart + (uint64_t)j * kP, 40.0, 60.0, &fresh);
		if (!fresh)
			continue;
		if (fresh_count > 0) {
			const int gap = j - last_fresh;
			saw_one = saw_one || gap == 1;
			saw_two = saw_two || gap == 2;
			saw_other = saw_other || (gap != 1 && gap != 2);
		}
		++fresh_count;
		last_fresh = j;
	}
	CHECK(fresh_count >= 40 && fresh_count <= 42);
	CHECK(saw_one && saw_two && !saw_other);
}

TEST(adaptive_refresh_time_of_a_wake_late_by_less_than_a_refresh_moves_on_by_one_period)
{
	CHECK_EQ(RefreshTime(kStart, 0, kP), kStart);                                 // no refresh before: the wake
	CHECK_EQ(RefreshTime(kStart + kP + 3 * kMs, kStart, 0), kStart + kP + 3 * kMs); // no period known: the wake
	CHECK_EQ(RefreshTime(kStart + kP + 3 * kMs, kStart, kP), kStart + kP + kRefreshSlewNs); // the thread was 3 ms late
	CHECK_EQ(RefreshTime(kStart + kP - kMs, kStart, kP), kStart + kP - kMs);      // early: the refresh time itself
}

TEST(adaptive_refresh_times_stay_on_the_grid_after_a_refresh_signalled_late)
{
	// The compositor signals one refresh late, and 2 ms after that refresh; then the wakes are on time again. Every interval
	// of the refresh times is a whole number of refreshes (within 0.5 ms), the late one two refreshes on.
	const uint64_t wakes[] = {kStart, kStart + kP, kStart + 3 * kP + 2 * kMs, kStart + 4 * kP + kMs / 20, kStart + 5 * kP + kMs / 20};
	std::vector<uint64_t> times;
	uint64_t last = 0;
	for (const uint64_t wake : wakes) {
		last = RefreshTime(wake, last, kP);
		times.push_back(last);
	}
	CHECK(times[2] >= kStart + 3 * kP && times[2] <= kStart + 3 * kP + kRefreshSlewNs);
	for (std::size_t i = 1; i < times.size(); ++i) {
		const double interval = (double)(times[i] - times[i - 1]);
		const double refreshes = std::max(1.0, std::round(interval / (double)kP));
		CHECK(std::fabs(interval - refreshes * (double)kP) <= 0.5 * (double)kMs);
	}
}

TEST(adaptive_refresh_signalled_late_just_before_two_periods_is_that_refresh)
{
	// The wakes jitter around the refreshes, and the grid can lie a little after them (the slew): a refresh signalled late
	// whose wake comes 0.3 ms before the second refresh on the grid is that refresh, not one taken 16.4 ms late.
	const uint64_t last = kStart + kRefreshSlewNs;
	const uint64_t wake = last + 2 * kP - kMs * 3 / 10;
	CHECK_EQ(RefreshTime(wake, last, kP), wake);
	// A wake 2 ms before it is a wake of the first refresh, taken late (the thread's own lateness stays visible).
	CHECK_EQ(RefreshTime(last + 2 * kP - 2 * kMs, last, kP), last + kP + kRefreshSlewNs);
}

TEST(adaptive_frames_are_made_from_10_new_frames_a_second)
{
	CHECK(!GeneratesFrames(0.0));
	CHECK(!GeneratesFrames(9.99));
	CHECK(GeneratesFrames(10.0));
	CHECK(GeneratesFrames(20.0));
	CHECK(!GeneratesFrames(std::numeric_limits<double>::quiet_NaN()));
}

TEST(adaptive_audio_delay_is_d_plus_half_a_refresh)
{
	CHECK_EQ(AdaptiveAudioDelayMs(54.0, 60.0), 62);    // 54 + 8.33
	CHECK_EQ(AdaptiveAudioDelayMs(54.0, 0.0), 54);     // no monitor rate: D alone
	CHECK_EQ(AdaptiveAudioDelayMs(104.4, 120.0), 109); // 104.4 + 4.17
	CHECK_EQ(AdaptiveAudioDelayMs(-5.0, 60.0), 8);     // no D: half a refresh
	CHECK_EQ(AdaptiveAudioDelayMs(std::numeric_limits<double>::quiet_NaN(), 60.0), 8);
	CHECK_EQ(AdaptiveAudioDelayMs(5000.0, 60.0), 1000); // at most 1000 ms
}

TEST(adaptive_edges_of_a_bar_in_a_row)
{
	// 32 pixels of B, G, R, A: green 128, then 255 from pixel 10 to 19, then 128 again.
	std::vector<uint8_t> row(32 * 4, 0);
	for (int x = 0; x < 32; ++x)
		row[(size_t)x * 4 + 1] = (uint8_t)((x >= 10 && x < 20) ? 255 : 128);
	const double left = RisingEdge(row.data(), 32, 1, kBarLevel);
	CHECK_NEAR(left, 10.0, 1e-9);
	CHECK_NEAR(FallingEdge(row.data(), 32, 1, kBarLevel, left), 20.0, 1e-9);
	// The same bar a quarter of a pixel further right, drawn with bilinear weights: its edges follow within 0.1 pixel.
	for (int x = 0; x < 32; ++x)
		row[(size_t)x * 4 + 1] = (uint8_t)(x == 10 ? 223 : x == 20 ? 160 : (x > 10 && x < 20) ? 255 : 128);
	const double moved = RisingEdge(row.data(), 32, 1, kBarLevel);
	CHECK_NEAR(moved, 10.25, 0.1);
	CHECK_NEAR(FallingEdge(row.data(), 32, 1, kBarLevel, moved), 20.25, 0.1);
	// None: -1.
	const std::vector<uint8_t> flat(32 * 4, 128);
	CHECK_EQ(RisingEdge(flat.data(), 32, 1, kBarLevel), -1.0);
	CHECK_EQ(FallingEdge(row.data(), 32, 1, kBarLevel, 25.0), -1.0);
}

TEST(adaptive_timeline_shows_nothing_before_the_first_new_frame)
{
	AdaptiveTimeline timeline;
	CHECK(timeline.decide(kStart, (uint64_t)kGeneratorAllowanceNs).kind == AdaptiveKind::Nothing);
	timeline.onPicture(kStart, kStart + 3 * kMs, kStart + 5 * kMs);
	CHECK(timeline.decide(kStart + 10 * kMs, (uint64_t)kGeneratorAllowanceNs).kind == AdaptiveKind::Nothing);
	CHECK_EQ(timeline.kept(), 0u);
}

TEST(adaptive_timeline_steps_a_third_of_a_20_fps_game_in_a_60_fps_capture)
{
	Sim sim; // a new frame every third picture
	sim.runUntil(kStart + 3 * kSecond);
	const std::vector<AdaptiveShow> shows = sim.from(kStart + 1500 * kMs);
	CHECK(shows.size() > 80);
	CHECK(sim.timeline.realFps() >= 19.0 && sim.timeline.realFps() <= 21.0);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000); // the 50 ms wait plus 4 ms
	CHECK_EQ(sim.timeline.hitches(), 0u);
	for (size_t i = 0; i < shows.size(); ++i) {
		CHECK(shows[i].kind == AdaptiveKind::Between);
		CHECK(shows[i].generating);
		if (i == 0)
			continue;
		// A third of the game's step each time, also from one pair to the next.
		CHECK(shows[i].a == shows[i - 1].a || shows[i].a == shows[i - 1].b);
		const double step = shows[i].a == shows[i - 1].a ? shows[i].t - shows[i - 1].t : shows[i].t + 1.0 - shows[i - 1].t;
		CHECK_NEAR(step, 1.0 / 3.0, 1e-6);
	}
}

TEST(adaptive_timeline_follows_the_capture_times_of_uneven_repeats)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 5 == 0 || k % 5 == 2; }; // repeats 2, 3, 2, 3: frames 33 and 50 ms apart
	sim.runUntil(kStart + 3 * kSecond);
	const std::vector<AdaptiveShow> shows = sim.from(kStart + 1500 * kMs);
	CHECK(shows.size() > 80);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000); // the longest wait, 50 ms, plus 4 ms
	bool saw_short = false, saw_long = false;
	for (size_t i = 0; i < shows.size(); ++i) {
		const AdaptiveShow &s = shows[i];
		CHECK(s.kind == AdaptiveKind::Between);
		const uint64_t gap = s.b_capture_ns - s.a_capture_ns;
		CHECK(gap == 2 * kP || gap == 3 * kP);
		saw_short = saw_short || gap == 2 * kP;
		saw_long = saw_long || gap == 3 * kP;
		CHECK(s.a_capture_ns < s.moment_ns && s.moment_ns < s.b_capture_ns);
		CHECK_NEAR(s.t, (double)(s.moment_ns - s.a_capture_ns) / (double)gap, 1e-12);
		if (i > 0)
			CHECK_EQ(s.moment_ns - shows[i - 1].moment_ns, kP); // one refresh of the game's time per refresh
	}
	CHECK(saw_short && saw_long);
}

TEST(adaptive_delay_grows_at_once_and_shrinks_slowly)
{
	Sim sim;
	// The new frame due at picture 120 (2 s) does not come: the next one arrives 100 ms after the one before.
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k != 120; };
	sim.runUntil(kStart + 120 * kP + 10 * kMs);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	const uint64_t late_arrival = kStart + 123 * kP + 5 * kMs;
	sim.runUntil(late_arrival + kP); // a decision after the late frame arrived
	CHECK(sim.timeline.delayNs() >= 103'990'000 && sim.timeline.delayNs() <= 104'010'000); // its 100 ms wait plus 4 ms, at once
	sim.runUntil(late_arrival + kSecond);
	CHECK(sim.timeline.delayNs() >= 103'990'000 && sim.timeline.delayNs() <= 104'010'000); // still in the 2 second window
	sim.runUntil(late_arrival + 2500 * kMs);
	CHECK(sim.timeline.delayNs() >= 98'500'000 && sim.timeline.delayNs() <= 99'500'000); // 10 ms a second for half a second
	sim.runUntil(late_arrival + 8 * kSecond);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
}

TEST(adaptive_hitch_shows_the_newest_frame_again)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k <= 117; }; // the game stops after 2 seconds
	sim.runUntil(kStart + 2600 * kMs);
	const uint64_t last_id = 40; // pictures 0, 3, ..., 117
	size_t first_hitch = sim.shows.size();
	for (size_t i = 0; i < sim.shows.size(); ++i)
		if (sim.shows[i].second.hitch) {
			first_hitch = i;
			break;
		}
	CHECK(first_hitch < sim.shows.size());
	CHECK(sim.timeline.hitches() >= 1u);
	for (size_t i = first_hitch; i < sim.shows.size(); ++i) {
		CHECK(sim.shows[i].second.kind == AdaptiveKind::Real);
		CHECK_EQ(sim.shows[i].second.a, last_id);
		CHECK_EQ(sim.shows[i].second.moment_ns, kStart + 117 * kP); // nothing beyond the newest real frame
	}
}

TEST(adaptive_moment_never_goes_back)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k != 120 && k != 240; }; // two late frames: D grows twice
	sim.runUntil(kStart + 6 * kSecond);
	for (size_t i = 1; i < sim.shows.size(); ++i)
		CHECK(sim.shows[i].second.moment_ns >= sim.shows[i - 1].second.moment_ns);
	// After the first late frame the last picture is held while the timeline catches up with the larger D.
	bool held = false;
	for (size_t i = 1; i < sim.shows.size(); ++i)
		if (sim.shows[i].first > kStart + 123 * kP && sim.shows[i].second.kind == AdaptiveKind::Real &&
		    sim.shows[i - 1].second.kind == AdaptiveKind::Real && sim.shows[i].second.a == sim.shows[i - 1].second.a)
			held = true;
	CHECK(held);
}

TEST(adaptive_below_10_new_frames_a_second_only_real_frames_are_shown)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 8 == 0; }; // 7.5 new frames a second
	sim.runUntil(kStart + 3 * kSecond);
	CHECK(sim.timeline.realFps() >= 7.0 && sim.timeline.realFps() <= 8.0);
	CHECK(!sim.timeline.generating());
	for (const auto &s : sim.shows)
		CHECK(s.second.kind != AdaptiveKind::Between);
	CHECK_EQ(sim.timeline.hitches(), 0u);
	for (size_t i = 1; i < sim.shows.size(); ++i)
		CHECK(sim.shows[i].second.moment_ns >= sim.shows[i - 1].second.moment_ns);
}

TEST(adaptive_a_still_picture_shows_only_real_frames)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k < 60; }; // one second of a 20 fps game, then a still picture
	sim.runUntil(kStart + 3 * kSecond);
	CHECK(!sim.timeline.generating());
	for (const AdaptiveShow &s : sim.from(kStart + 2200 * kMs)) {
		CHECK(s.kind == AdaptiveKind::Real);
		CHECK(!s.generating);
	}
	for (size_t i = 1; i < sim.shows.size(); ++i)
		CHECK(sim.shows[i].second.moment_ns >= sim.shows[i - 1].second.moment_ns); // also across the switch to real frames only
}

TEST(adaptive_a_moment_within_1_ms_of_a_real_frame_shows_that_frame)
{
	Sim sim;
	sim.refresh_offset = 59 * kMs + 1; // with D 54.000001 ms and the 5 ms offset the moments fall on the capture times
	sim.runUntil(kStart + 3 * kSecond);
	int real = 0, between = 0;
	for (const auto &s : sim.shows) {
		if (s.first < kStart + 1500 * kMs)
			continue;
		const uint64_t j = (s.first - kStart - sim.refresh_offset) / kP;
		if (j % 3 == 0) {
			CHECK(s.second.kind == AdaptiveKind::Real);
			CHECK_EQ(s.second.moment_ns, kStart + j * kP);
			++real;
		} else {
			CHECK(s.second.kind == AdaptiveKind::Between);
			CHECK_NEAR(s.second.t, (double)(j % 3) / 3.0, 1e-6);
			++between;
		}
	}
	CHECK(real > 20 && between > 40);
}

TEST(adaptive_a_waiting_screenshot_gets_the_next_real_frame)
{
	Sim sim;
	sim.want_real = [](size_t i) { return i == 121; };
	sim.runUntil(kStart + 3 * kSecond);
	CHECK(sim.shows.size() > 125);
	const AdaptiveShow &before = sim.shows[120].second;
	const AdaptiveShow &shot = sim.shows[121].second;
	const AdaptiveShow &after = sim.shows[122].second;
	CHECK(before.kind == AdaptiveKind::Between);
	CHECK(shot.kind == AdaptiveKind::Real);
	CHECK_EQ(shot.a, before.b); // the later real frame of the pair: forward, never back
	CHECK_EQ(shot.moment_ns, before.b_capture_ns);
	CHECK(after.kind == AdaptiveKind::Real && after.a == shot.a); // held until the timeline catches up
}

TEST(adaptive_timeline_keeps_the_last_sixteen_new_frames)
{
	Sim sim;
	sim.runUntil(kStart + 2 * kSecond);
	CHECK_EQ(sim.timeline.kept(), kAdaptiveHistory);
	const uint64_t newest_id = sim.next_id - 1;
	CHECK(sim.shows.back().second.a + kAdaptiveHistory > newest_id);
}

TEST(adaptive_real_rate_counts_the_new_frames_of_the_last_second)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k % 2 == 0; }; // 30 new frames a second
	sim.runUntil(kStart + 2 * kSecond);
	CHECK(sim.timeline.realFps() >= 29.0 && sim.timeline.realFps() <= 31.0);
}

TEST(adaptive_real_rate_counts_only_the_frames_inside_the_last_second)
{
	// A 20 fps game whose frame times jitter: the frame twenty frames before the newest came 0.1 ms late, so it lies 999.9 ms
	// before the newest, just inside the window. The rate reads 20, not 21.
	AdaptiveTimeline timeline;
	for (uint64_t k = 0; k <= 40; ++k) {
		const uint64_t capture = kStart + k * 50 * kMs + (k == 20 ? kMs / 10 : 0);
		timeline.onPicture(capture, capture + 3 * kMs, capture + 5 * kMs);
		timeline.onNewFrame(k + 1, capture, capture + 5 * kMs);
	}
	CHECK_NEAR(timeline.realFps(), 20.0, 0.05);
}

TEST(adaptive_pickup_time_of_a_moment_uses_the_smallest_pickup_offset)
{
	Sim sim;
	sim.runUntil(kStart + kSecond);
	CHECK_EQ(sim.timeline.pickupOf(kStart + 500 * kMs), kStart + 503 * kMs); // pickup 3 ms after the capture
}

TEST(adaptive_clock_offset_follows_a_smaller_latency_by_2_ms_a_second)
{
	Sim sim;
	sim.arrival_delay = [](uint64_t k) { return k < 180 ? 10 * kMs : 5 * kMs; }; // 10 ms for 3 seconds, then 5 ms
	sim.runUntil(kStart + 179 * kP + 11 * kMs);
	CHECK_EQ(sim.timeline.offsetNs(), (int64_t)(10 * kMs));
	sim.runUntil(kStart + 180 * kP + kSecond + 6 * kMs);
	CHECK(sim.timeline.offsetNs() >= 7'900'000 && sim.timeline.offsetNs() <= 8'100'000);
	sim.runUntil(kStart + 180 * kP + 4 * kSecond);
	CHECK_EQ(sim.timeline.offsetNs(), (int64_t)(5 * kMs));
}

TEST(adaptive_the_longest_wait_counts_for_the_full_2_seconds_at_60_new_frames_a_second)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k != 120; }; // 60 new frames a second; picture 120 is a repeat: one 33 ms wait
	sim.runUntil(kStart + 119 * kP + 10 * kMs);
	CHECK(sim.timeline.delayNs() >= 20'660'000 && sim.timeline.delayNs() <= 20'680'000); // 16.67 ms wait plus 4 ms
	const uint64_t late_arrival = kStart + 121 * kP + 5 * kMs;
	sim.runUntil(late_arrival + kP);
	CHECK(sim.timeline.delayNs() >= 37'320'000 && sim.timeline.delayNs() <= 37'340'000); // 33.33 ms wait plus 4 ms, at once
	sim.runUntil(late_arrival + 1900 * kMs); // 64 new frames later (the old wait ring's size) and still within 2 seconds
	CHECK(sim.timeline.delayNs() >= 37'320'000 && sim.timeline.delayNs() <= 37'340'000);
	sim.runUntil(late_arrival + 2500 * kMs); // 0.5 s after it left the window: 5 ms of shrinking
	CHECK(sim.timeline.delayNs() >= 31'800'000 && sim.timeline.delayNs() <= 32'900'000);
	sim.runUntil(late_arrival + 6 * kSecond);
	CHECK(sim.timeline.delayNs() >= 20'660'000 && sim.timeline.delayNs() <= 20'680'000);
}

TEST(adaptive_the_smallest_offset_counts_for_the_full_2_seconds_at_240_pictures_a_second)
{
	AdaptiveTimeline timeline;
	constexpr uint64_t kStep = kSecond / 240;
	// Pictures at 240 a second, arriving 10 ms after their capture, except the one at 1 second: 5 ms.
	for (uint64_t k = 0; k <= 600; ++k) { // 2.5 seconds
		const uint64_t capture = kStart + k * kStep;
		timeline.onPicture(capture, capture + 3 * kMs, capture + (k == 240 ? 5 : 10) * kMs);
	}
	// 1.5 seconds after that picture it is still in the last 2 seconds (480 pictures, more than the old ring of 256).
	CHECK_EQ(timeline.offsetNs(), (int64_t)(5 * kMs));
}

TEST(adaptive_timeline_with_a_jittering_arrival_keeps_the_later_frame_of_a_pair_present)
{
	Sim sim;
	sim.arrival_delay = [](uint64_t k) { return (5 + (k * 7) % 9) * kMs; }; // 5 to 13 ms late; the new frames 5, 8 or 11 ms
	sim.runUntil(kStart + 4 * kSecond);
	CHECK(sim.timeline.offsetNs() == (int64_t)(5 * kMs)); // the smallest arrival delay
	// The longest wait: the game's gap (50 ms) plus the largest lateness above the smallest (6 ms), plus the 4 ms allowance.
	CHECK(sim.timeline.delayNs() >= 59'990'000 && sim.timeline.delayNs() <= 60'010'000);
	const std::vector<AdaptiveShow> shows = sim.from(kStart + 2 * kSecond);
	CHECK(shows.size() > 100);
	for (size_t i = 0; i < shows.size(); ++i) {
		CHECK(shows[i].kind == AdaptiveKind::Between);
		CHECK(!shows[i].hitch);
		if (i == 0)
			continue;
		CHECK(shows[i].moment_ns >= shows[i - 1].moment_ns);
		CHECK_EQ(shows[i].moment_ns - shows[i - 1].moment_ns, kP); // one refresh of the game's time per refresh
	}
	for (size_t i = 1; i < sim.shows.size(); ++i)
		if (sim.shows[i].second.kind != AdaptiveKind::Nothing && sim.shows[i - 1].second.kind != AdaptiveKind::Nothing)
			CHECK(sim.shows[i].second.moment_ns >= sim.shows[i - 1].second.moment_ns);
}

TEST(adaptive_the_moment_never_goes_back_across_the_switches_to_real_frames_only_and_back)
{
	Sim sim;
	// 20 new frames a second for 3 seconds, 7.5 for 3 seconds (below 10: real frames only), then 20 again.
	sim.is_new = [](uint64_t k) { return k < 180 ? k % 3 == 0 : k < 360 ? k % 8 == 0 : k % 3 == 0; };
	sim.runUntil(kStart + 9 * kSecond);
	bool between_first = false, only_real_middle = true, between_last = false;
	for (size_t i = 0; i < sim.shows.size(); ++i) {
		const uint64_t at = sim.shows[i].first - kStart;
		const AdaptiveShow &s = sim.shows[i].second;
		if (i > 0 && s.kind != AdaptiveKind::Nothing && sim.shows[i - 1].second.kind != AdaptiveKind::Nothing)
			CHECK(s.moment_ns >= sim.shows[i - 1].second.moment_ns);
		if (at > 2 * kSecond && at < 3 * kSecond)
			between_first = between_first || s.kind == AdaptiveKind::Between;
		if (at > 4500 * kMs && at < 6 * kSecond)
			only_real_middle = only_real_middle && s.kind == AdaptiveKind::Real;
		if (at > 8 * kSecond)
			between_last = between_last || s.kind == AdaptiveKind::Between;
	}
	CHECK(between_first && only_real_middle && between_last);
}
