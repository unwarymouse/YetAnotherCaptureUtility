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
// source_clock(capture) is the capture time the source stamps on a picture taken at `capture` (its own clock: the same unless
// a test says otherwise); the pickup and the arrival stay on the program's clock.
struct Sim {
	AdaptiveTimeline timeline;
	std::function<bool(uint64_t)> is_new = [](uint64_t k) { return k % 3 == 0; };
	std::function<uint64_t(uint64_t)> arrival_delay = [](uint64_t) { return 5 * kMs; };
	std::function<bool(size_t)> want_real = [](size_t) { return false; };
	std::function<uint64_t(uint64_t)> source_clock = [](uint64_t capture) { return capture; };
	uint64_t restarts = 0; // the times onPicture restarted the timeline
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
				const uint64_t stamped = source_clock(capture);
				if (timeline.onPicture(stamped, capture + 3 * kMs, arrival))
					++restarts;
				if (is_new(next_picture))
					timeline.onNewFrame(next_id++, stamped, arrival);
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

TEST(adaptive_multiplied_target_is_n_times_the_game_rate_held_to_the_monitor)
{
	struct Case {
		double real;
		int multiplier;
		double hz;
		double fps;
		bool held;
	};
	const Case cases[] = {
		{20.0, 3, 60.0, 60.0, false},   // 3 x 20 is the monitor's rate: shown, not held
		{30.0, 3, 60.0, 60.0, true},    // 90 held to 60
		{20.0, 4, 60.0, 60.0, true},    // 80 held to 60
		{15.0, 4, 60.0, 60.0, false},
		{15.0, 3, 60.0, 45.0, false},   // below the monitor's rate: a grid of 45
		{20.0, 3, 59.94, 59.94, false}, // 60 against 59.94 is within 0.5 %: not held
		{14.985, 3, 60.0, 45.0, false}, // the game's rate as a whole number
		{30.0, 4, 144.0, 120.0, false},
		{30.0, 3, 41.7, 41.7, true},    // the owner's 42 Hz panel
		{20.0, 3, 0.0, 60.0, false},    // no known monitor rate: as it is
	};
	for (const Case &c : cases) {
		MultipliedTarget target;
		const MultipliedRate rate = target.onRealFps(c.real, c.multiplier, c.hz);
		CHECK_NEAR(rate.fps, c.fps, 1e-9);
		CHECK_EQ(rate.held, c.held);
	}
}

TEST(adaptive_multiplied_target_keeps_the_game_rate_through_jitter)
{
	MultipliedTarget target;
	CHECK_NEAR(target.onRealFps(20.0, 3, 144.0).fps, 60.0, 1e-9);
	CHECK_NEAR(target.onRealFps(20.6, 3, 144.0).fps, 60.0, 1e-9); // 0.6 away: the rate in use stays 20
	CHECK_NEAR(target.onRealFps(19.3, 3, 144.0).fps, 60.0, 1e-9);
	CHECK_EQ(target.gameFps(), 20.0);
	CHECK_NEAR(target.onRealFps(19.2, 3, 144.0).fps, 57.0, 1e-9); // 0.8 away: 19
	CHECK_EQ(target.gameFps(), 19.0);
	CHECK_NEAR(target.onRealFps(24.0, 4, 144.0).fps, 96.0, 1e-9); // a changed rate, or multiplier, is followed at once
	target.reset();
	CHECK_EQ(target.gameFps(), 0.0);
}

TEST(adaptive_multiplied_target_below_10_fps_or_unknown_is_the_monitor_rate)
{
	MultipliedTarget target;
	CHECK_NEAR(target.onRealFps(0.0, 3, 60.0).fps, 60.0, 1e-9); // the real rate is not known yet
	CHECK(!target.onRealFps(0.0, 3, 60.0).held);
	CHECK_NEAR(target.onRealFps(8.0, 4, 60.0).fps, 60.0, 1e-9); // below 10 Adaptive's rule stays: no frame is made
	CHECK(!GeneratesFrames(8.0));
	CHECK_NEAR(target.onRealFps(std::numeric_limits<double>::quiet_NaN(), 3, 60.0).fps, 60.0, 1e-9);
	CHECK_EQ(MultipliedTarget().onRealFps(0.0, 3, 0.0).fps, 0.0);           // nothing known
	CHECK_NEAR(MultipliedTarget().onRealFps(20.0, 2, 60.0).fps, 60.0, 1e-9); // not 3 or 4: the monitor's rate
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
	CHECK_EQ(RefreshTime(wake, last, kP), last + 2 * kP); // the grid point itself (final fix 8: it was the wake)
	// A wake 2 ms before it is a wake of the first refresh, taken late (the thread's own lateness stays visible).
	CHECK_EQ(RefreshTime(last + 2 * kP - 2 * kMs, last, kP), last + kP + kRefreshSlewNs);
}

TEST(adaptive_refresh_signalled_late_and_woken_0_7_ms_early_is_its_grid_point)
{
	// A wake within the 1 ms allowance before a grid point two or more refreshes on is that grid point, not the wake: the
	// interval stays a whole number of refreshes (the self-test judges them within 0.5 ms). The wake was early, so it was not
	// late at all (the output stage clamps its lateness at 0).
	const uint64_t last = kStart;
	CHECK_EQ(RefreshTime(last + 2 * kP - kMs * 7 / 10, last, kP), last + 2 * kP);
	CHECK_EQ(RefreshTime(last + 3 * kP - kMs * 7 / 10, last, kP), last + 3 * kP);
	// Just outside the allowance (1.1 ms early) it is the refresh before it, taken late.
	CHECK_EQ(RefreshTime(last + 2 * kP - kMs * 11 / 10, last, kP), last + kP + kRefreshSlewNs);
}

TEST(adaptive_refresh_times_re_anchor_on_the_wake_after_a_gap_that_leaves_the_grid_stale)
{
	// The composition's period changes from 16.67 to 23.8 ms (a 42 Hz mode) while no present is made for a moment, and the new
	// refreshes lie 10 ms off the old grid. The first wake after the gap is two or more periods after the last refresh time and
	// more than 4 ms after the grid point before it: it is a refresh of its own (the grid moves to it), and so within two
	// refreshes the refresh times are the wakes again, on the new grid. (Kept on the stale grid, they would lag the wakes by
	// almost 10 ms and catch up by only 0.25 ms a refresh.)
	constexpr uint64_t kSlowP = 23'809'524ull; // 42 Hz
	uint64_t last = 0;
	for (int j = 0; j < 4; ++j)
		last = RefreshTime(kStart + (uint64_t)j * kP, last, kP);
	CHECK_EQ(last, kStart + 3 * kP);
	const uint64_t first = kStart + 3 * kP + 3 * kSlowP + 10 * kMs; // the first wake on the new grid, after the gap
	std::vector<uint64_t> times;
	for (int j = 0; j < 6; ++j) {
		last = RefreshTime(first + (uint64_t)j * kSlowP, last, kSlowP);
		times.push_back(last);
	}
	for (int j = 1; j < 6; ++j)
		CHECK_EQ(times[(size_t)j], first + (uint64_t)j * kSlowP);
	// A wake two periods on but within 4 ms of its grid point is a refresh signalled late: it stays on the grid.
	CHECK_EQ(RefreshTime(kStart + 2 * kP + 3 * kMs, kStart, kP), kStart + 2 * kP + kRefreshSlewNs);
	// One period on, a wake more than 4 ms late is the thread's own lateness: it stays on the grid too (the stage records it).
	CHECK_EQ(RefreshTime(kStart + kP + 6 * kMs, kStart, kP), kStart + kP + kRefreshSlewNs);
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
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000); // waits of 33 and 50 ms, half each: the 90th percentile is 50 ms, plus 4 ms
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

TEST(adaptive_delay_grows_as_soon_as_the_percentile_moves_and_shrinks_slowly)
{
	Sim sim;
	// D is the 90th percentile of the waits (decisions 20 and 21 as the owner changed them on 2026-11-16; it was the longest
	// wait): one long wait does not move it, a tenth of the waits being long does. A 20 fps game (50 ms waits) for 2 seconds,
	// then 2 seconds of a game with a new frame every 100 ms (pictures 120 to 240), then 20 fps again.
	sim.is_new = [](uint64_t k) { return k < 120 ? k % 3 == 0 : k < 240 ? k % 6 == 0 : k % 3 == 0; };
	sim.runUntil(kStart + 120 * kP + 10 * kMs);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	// The first 100 ms wait arrives with picture 126: 1 long wait of about 31 does not move the percentile.
	sim.runUntil(kStart + 126 * kP + 5 * kMs + kP);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	// By the fifth (picture 150) the long waits are 5 of about 35 (14 %, above a tenth): D is the 100 ms wait plus 4 ms, at once.
	sim.runUntil(kStart + 150 * kP + 5 * kMs + kP);
	CHECK(sim.timeline.delayNs() >= 103'990'000 && sim.timeline.delayNs() <= 104'010'000);
	sim.runUntil(kStart + 240 * kP + 5 * kMs + kSecond); // 1 s after the last long wait: 10 of 30 waits in the window are long
	CHECK(sim.timeline.delayNs() >= 103'990'000 && sim.timeline.delayNs() <= 104'010'000);
	// Back at 20 fps: the percentile falls once the long waits are under a tenth of the window (1.75 s after the last of them:
	// 3 long of 38), and D shrinks by 10 ms a second from there, so 0.75 s on it is about 7.5 ms below its 104 ms.
	sim.runUntil(kStart + 240 * kP + 5 * kMs + 2500 * kMs);
	CHECK(sim.timeline.delayNs() >= 94'500'000 && sim.timeline.delayNs() <= 97'500'000);
	sim.runUntil(kStart + 240 * kP + 8 * kSecond);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
}

TEST(adaptive_frame_times_that_stop_for_1000_seconds_give_a_sane_d_not_an_overflow)
{
	Sim sim;
	sim.runUntil(kStart + 3 * kSecond);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	// Frame times stop for 1000 s (the shrink multiplied an unclamped gap: 10 ms a second times 1e12 ns overflowed 64 bits and
	// gave a huge D), then a decision comes: D has shrunk to the 4 ms allowance, no more than it ever was.
	const uint64_t later = kStart + 3 * kSecond + 1000 * kSecond;
	sim.timeline.decide(later, (uint64_t)kGeneratorAllowanceNs);
	CHECK(sim.timeline.delayNs() >= 0 && sim.timeline.delayNs() <= 54'010'000);
	CHECK(sim.timeline.delayNs() == kGeneratorAllowanceNs);
	// A gap of a day too.
	sim.timeline.decide(later + 86'400 * kSecond, (uint64_t)kGeneratorAllowanceNs);
	CHECK(sim.timeline.delayNs() == kGeneratorAllowanceNs);
}

TEST(adaptive_one_long_gap_does_not_raise_d_the_last_picture_is_held_and_the_step_returns)
{
	Sim sim;
	// A 20 fps game with one gap of 5 pictures (83 ms) between the frames of pictures 117 and 122. The longest-wait rule made D
	// 87.33 ms here (the wait of 83.33 ms plus 4 ms); the 90th percentile is the regular 50 ms wait, so D stays 54 ms.
	sim.is_new = [](uint64_t k) { return k <= 117 ? k % 3 == 0 : k >= 122 && (k - 122) % 3 == 0; };
	const uint64_t last_id = 40; // pictures 0, 3, ..., 117
	sim.runUntil(kStart + 122 * kP + 4 * kMs); // up to just before the late frame's arrival (122 pictures + 5 ms)
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	// The newest picture is held while the next new frame is late: the refreshes at 2020 and 2036.7 ms are after the moment
	// reached picture 117 (1950 ms + D 54 ms + the 5 ms offset = 2009 ms) and before the late frame's arrival (2038.3 ms).
	CHECK_EQ(sim.timeline.hitches(), 2u);
	size_t held = 0;
	for (const auto &s : sim.shows)
		if (s.second.hitch) {
			CHECK(s.second.kind == AdaptiveKind::Real);
			CHECK_EQ(s.second.a, last_id);
			CHECK_EQ(s.second.moment_ns, kStart + 117 * kP);
			++held;
		}
	CHECK_EQ(held, 2u);
	const uint64_t late_arrival = kStart + 122 * kP + 5 * kMs;
	sim.runUntil(late_arrival + 2 * kP);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000); // the long wait did not raise it
	sim.runUntil(kStart + 6 * kSecond);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	CHECK_EQ(sim.timeline.hitches(), 2u);
	// The moment never goes back, and after the late frame the timeline goes on from where the moment is: the pair of frames
	// 117 and 122 is entered part-way (t = 0.53), not at its start.
	for (size_t i = 1; i < sim.shows.size(); ++i)
		if (sim.shows[i].second.kind != AdaptiveKind::Nothing && sim.shows[i - 1].second.kind != AdaptiveKind::Nothing)
			CHECK(sim.shows[i].second.moment_ns >= sim.shows[i - 1].second.moment_ns);
	size_t resumed = 0;
	for (size_t i = 1; i < sim.shows.size(); ++i)
		if (sim.shows[i - 1].second.hitch && !sim.shows[i].second.hitch) {
			CHECK(sim.shows[i].second.kind == AdaptiveKind::Between);
			CHECK(sim.shows[i].second.t > 0.4 && sim.shows[i].second.t < 0.65);
			++resumed;
		}
	CHECK_EQ(resumed, 1u);
	// Then the step is a third of the game's step per refresh again (pairs of 3 pictures, from the pair after the long one).
	const std::vector<AdaptiveShow> shows = sim.from(late_arrival + 500 * kMs);
	CHECK(shows.size() > 180);
	for (size_t i = 1; i < shows.size(); ++i) {
		CHECK(shows[i].kind == AdaptiveKind::Between);
		CHECK(!shows[i].hitch);
		CHECK(shows[i].a == shows[i - 1].a || shows[i].a == shows[i - 1].b);
		const double step = shows[i].a == shows[i - 1].a ? shows[i].t - shows[i - 1].t : shows[i].t + 1.0 - shows[i - 1].t;
		CHECK_NEAR(step, 1.0 / 3.0, 1e-6);
	}
}

TEST(adaptive_an_irregular_game_gets_the_delay_of_its_typical_wait)
{
	Sim sim;
	// Gaps of 2 pictures (33.3 ms) 14 times and then one of 5 pictures (83.3 ms): 1 gap in 15 is long. The longest-wait rule made
	// D 87.33 ms; the 90th percentile of the waits is the 33.33 ms wait (the long waits are 3 or 4 of about 54 in 2 s, under a
	// tenth), so D is 37.33 ms. (A game with exactly a tenth of its gaps long has the percentile on its edge, where D would
	// jump between the two: the next test pins the rule there.)
	sim.is_new = [](uint64_t k) {
		const uint64_t in_cycle = k % 33; // frames at 0, 2, ..., 28, then the next cycle's at 33
		return in_cycle <= 28 && in_cycle % 2 == 0;
	};
	sim.runUntil(kStart + 8 * kSecond);
	CHECK(sim.timeline.delayNs() >= 37'320'000 && sim.timeline.delayNs() <= 37'340'000); // 33.33 ms plus 4 ms
	// The long gaps are held for a moment (a short hitch), and the moment never goes back.
	CHECK(sim.timeline.hitches() > 0u);
	for (size_t i = 1; i < sim.shows.size(); ++i)
		if (sim.shows[i].second.kind != AdaptiveKind::Nothing && sim.shows[i - 1].second.kind != AdaptiveKind::Nothing)
			CHECK(sim.shows[i].second.moment_ns >= sim.shows[i - 1].second.moment_ns);
}

TEST(adaptive_the_delay_is_the_wait_9_in_10_of_the_new_frames_arrive_within)
{
	// The rule at its edge, fed directly: new frames whose gaps (and so waits, with no lateness) are listed, in ms.
	auto delay_of = [](const std::vector<uint64_t> &gaps_ms) {
		AdaptiveTimeline timeline;
		uint64_t capture = kStart;
		timeline.onPicture(capture, capture + 3 * kMs, capture + 5 * kMs);
		timeline.onNewFrame(1, capture, capture + 5 * kMs);
		uint64_t id = 2;
		for (const uint64_t gap : gaps_ms) {
			capture += gap * kMs;
			timeline.onPicture(capture, capture + 3 * kMs, capture + 5 * kMs);
			timeline.onNewFrame(id++, capture, capture + 5 * kMs);
		}
		timeline.decide(capture + 30 * kMs, (uint64_t)kGeneratorAllowanceNs);
		return timeline.delayNs();
	};
	// 10 waits, 9 of 33 ms and 1 of 90 ms: 9 of 10 arrive within 33 ms.
	CHECK_EQ(delay_of({33, 33, 33, 33, 90, 33, 33, 33, 33, 33}), 37'000'000);
	// 2 of 10 long: only 8 of 10 arrive within 33 ms, so the 90th percentile is the long wait.
	CHECK_EQ(delay_of({33, 33, 33, 90, 33, 33, 90, 33, 33, 33}), 94'000'000);
	// 11 waits, 1 long: 10 of 11 (91 %) arrive within 33 ms. 11 waits, 2 long: 9 of 11 (82 %) do not.
	CHECK_EQ(delay_of({33, 33, 33, 33, 90, 33, 33, 33, 33, 33, 33}), 37'000'000);
	CHECK_EQ(delay_of({33, 33, 33, 33, 90, 33, 33, 33, 90, 33, 33}), 94'000'000);
	// Few waits: the smallest wait at or above 90 % of them by count.
	CHECK_EQ(delay_of({40}), 44'000'000);
	CHECK_EQ(delay_of({40, 60}), 64'000'000);
	CHECK_EQ(delay_of({}), (int64_t)kGeneratorAllowanceNs); // no wait yet: the allowance
	// A wait above the 150 ms cap is a stall and left out, as before.
	CHECK_EQ(delay_of({33, 33, 400, 33}), 37'000'000);
}

TEST(adaptive_a_game_that_slows_from_30_to_20_fps_gets_the_longer_delay_within_a_fraction_of_a_second)
{
	Sim sim;
	sim.is_new = [](uint64_t k) { return k < 180 ? k % 2 == 0 : k % 3 == 0; }; // 30 fps for 3 seconds, then 20 fps
	sim.runUntil(kStart + 180 * kP);
	CHECK(sim.timeline.delayNs() >= 37'320'000 && sim.timeline.delayNs() <= 37'340'000); // the 33.3 ms wait plus 4 ms
	CHECK_EQ(sim.timeline.hitches(), 0u);
	// The first 50 ms waits are longer than D: the last picture is held, and D does not follow at once (after 0.15 s there
	// have been 3 of them, 3 of about 58 waits; the longest-wait rule had D at 54 ms from the first).
	sim.runUntil(kStart + 180 * kP + 150 * kMs);
	CHECK(sim.timeline.hitches() > 0u);
	CHECK(sim.timeline.delayNs() >= 37'320'000 && sim.timeline.delayNs() <= 37'340'000);
	// Once they are a tenth of the waits in the window (the sixth, 6 of about 57, arrives 0.3 s after the change) D is the 50 ms
	// wait plus 4 ms.
	sim.runUntil(kStart + 180 * kP + 500 * kMs);
	CHECK(sim.timeline.hitches() > 0u);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	// And the holds stop.
	const uint64_t hitches = sim.timeline.hitches();
	sim.runUntil(kStart + 180 * kP + 3 * kSecond);
	CHECK_EQ(sim.timeline.hitches(), hitches);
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
	sim.is_new = [](uint64_t k) { return k % 3 == 0 && k != 120 && k != 240; }; // two late frames (100 ms waits)
	sim.runUntil(kStart + 6 * kSecond);
	for (size_t i = 1; i < sim.shows.size(); ++i)
		CHECK(sim.shows[i].second.moment_ns >= sim.shows[i - 1].second.moment_ns);
	// While each late frame is awaited (the owner's 2026-11-16 rule: D does not grow for one long wait) the last picture is held.
	bool held = false;
	for (size_t i = 1; i < sim.shows.size(); ++i)
		if (sim.shows[i].first > kStart + 117 * kP && sim.shows[i].first < kStart + 123 * kP + 5 * kMs &&
		    sim.shows[i].second.kind == AdaptiveKind::Real && sim.shows[i - 1].second.kind == AdaptiveKind::Real &&
		    sim.shows[i].second.a == sim.shows[i - 1].second.a && sim.shows[i].second.hitch)
			held = true;
	CHECK(held);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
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

TEST(adaptive_the_long_waits_count_for_the_full_2_seconds_at_60_new_frames_a_second)
{
	Sim sim;
	// 60 new frames a second, except that pictures 121 to 151 (odd) are repeats: 16 waits of 33 ms (the owner's 2026-11-16 rule
	// takes D from the 90th percentile, so a single long wait would not show; 16 of about 114 do).
	sim.is_new = [](uint64_t k) { return k < 120 || k >= 152 || k % 2 == 0; };
	sim.runUntil(kStart + 119 * kP + 10 * kMs);
	CHECK(sim.timeline.delayNs() >= 20'660'000 && sim.timeline.delayNs() <= 20'680'000); // 16.67 ms wait plus 4 ms
	const uint64_t first_long = kStart + 122 * kP + 5 * kMs; // the first 33 ms wait arrives
	sim.runUntil(first_long + 1900 * kMs); // 114 new frames later (the old wait ring held 64) and still within 2 seconds
	CHECK(sim.timeline.delayNs() >= 37'320'000 && sim.timeline.delayNs() <= 37'340'000); // 33.33 ms wait plus 4 ms
	// The long waits leave the window from 2 s after the first (the percentile falls once 11 of them are left, 2.17 s after the
	// first), and D then shrinks by 10 ms a second.
	sim.runUntil(first_long + 2500 * kMs);
	CHECK(sim.timeline.delayNs() >= 33'000'000 && sim.timeline.delayNs() <= 35'500'000);
	sim.runUntil(first_long + 6 * kSecond);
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
	// The waits are the game's gap (50 ms) plus the lateness above the smallest (0, 3 or 6 ms, a third each): the 90th percentile
	// is the largest, 56 ms, plus the 4 ms allowance (as the longest wait was before the owner's 2026-11-16 rule).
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

// After a source clock broke at `at` (the Sim's source_clock), the timeline started again once, and 2.5 seconds on Adaptive
// works as from a new start: the real rate 20, D the 50 ms wait plus 4 ms, and from 1.5 seconds after the break every frame
// time shows a frame between, with no hitch.
static void CheckWorksAgainAfterTheClockBroke(Sim &sim, uint64_t at)
{
	sim.runUntil(at + 2500 * kMs);
	CHECK_EQ(sim.restarts, 1u);
	CHECK(sim.timeline.realFps() >= 19.0 && sim.timeline.realFps() <= 21.0);
	CHECK(sim.timeline.delayNs() >= 53'990'000 && sim.timeline.delayNs() <= 54'010'000);
	CHECK_EQ(sim.timeline.hitches(), 0u);
	const std::vector<AdaptiveShow> shows = sim.from(at + 1500 * kMs);
	CHECK(shows.size() > 50);
	size_t between = 0, hitches = 0;
	for (const AdaptiveShow &s : shows) {
		between += s.kind == AdaptiveKind::Between ? 1 : 0;
		hitches += s.hitch ? 1 : 0;
	}
	CHECK_EQ(between, shows.size());
	CHECK_EQ(hitches, 0u);
}

TEST(adaptive_a_capture_clock_that_starts_again_restarts_the_timeline)
{
	// A capture source opened again at the same size (File > Capture Device, 30 to 60 fps at 1080p): DirectShow's stream time
	// starts again near 0 while the pictures go on arriving. 3 seconds of a 20 fps game, then the source's clock starts again.
	const uint64_t restart = kStart + 3 * kSecond;
	Sim sim;
	sim.source_clock = [restart](uint64_t capture) { return capture < restart ? capture : capture - restart; };
	sim.runUntil(restart - kMs);
	CHECK_EQ(sim.restarts, 0u);
	CheckWorksAgainAfterTheClockBroke(sim, restart);
}

TEST(adaptive_a_capture_clock_that_jumps_a_minute_ahead_restarts_the_timeline)
{
	// A source whose clock jumps ahead: arrival minus capture changes by more than the 2 second window.
	const uint64_t jump = kStart + 3 * kSecond;
	Sim sim;
	sim.source_clock = [jump](uint64_t capture) { return capture < jump ? capture : capture + 60 * kSecond; };
	CheckWorksAgainAfterTheClockBroke(sim, jump);
}

TEST(adaptive_the_timeline_restarts_only_when_the_source_clock_breaks)
{
	AdaptiveTimeline timeline;
	CHECK(!timeline.onPicture(kStart, kStart + 3 * kMs, kStart + 5 * kMs)); // the first picture
	CHECK(!timeline.onPicture(kStart + kP, kStart + kP + 3 * kMs, kStart + kP + 5 * kMs));
	timeline.onNewFrame(1, kStart + kP, kStart + kP + 5 * kMs);
	// Stamped up to 1 ms before the newest (a source's jitter), or arriving 1.9 s later than the clocks' offset says (the
	// output thread held up): taken as they are.
	CHECK(!timeline.onPicture(kStart + kP - kMs * 9 / 10, kStart + 2 * kP, kStart + 2 * kP + 5 * kMs));
	CHECK(!timeline.onPicture(kStart + 2 * kP, kStart + 2 * kP + 3 * kMs, kStart + 2 * kP + 1900 * kMs));
	CHECK_EQ(timeline.kept(), 1u);
	// Stamped more than 1 ms before the newest: the source's clock started again. The timeline starts again with this picture.
	const uint64_t capture = kStart + 2 * kP - kMs * 11 / 10;
	const uint64_t arrival = kStart + 2 * kP + 1910 * kMs;
	CHECK(timeline.onPicture(capture, arrival - 2 * kMs, arrival));
	CHECK_EQ(timeline.kept(), 0u);
	CHECK_EQ(timeline.offsetNs(), (int64_t)(arrival - capture));
	// Arriving more than 2 s later than the offset says (2.1 s): the same.
	CHECK(timeline.onPicture(capture + kP, arrival + kP - 2 * kMs, arrival + kP + 2100 * kMs));
	CHECK_EQ(timeline.offsetNs(), (int64_t)(arrival + 2100 * kMs - capture));
}

// The period the refresh grid and the catch-up's display rule count in: the desktop's composition period, the panel's when
// that is not known. A 42 Hz panel composed at 60 Hz gives the composition period (DXGI's frame statistics count in it).
TEST(adaptive_the_grid_period_is_the_compositions_else_the_panels)
{
	constexpr uint64_t k42Hz = 23'809'524ull;
	CHECK_EQ(GridPeriodNs(kP, k42Hz), kP);   // composed at 60 Hz on a 42 Hz panel
	CHECK_EQ(GridPeriodNs(kP, kP), kP);
	CHECK_EQ(GridPeriodNs(0, k42Hz), k42Hz); // the composition's period is not known
	CHECK_EQ(GridPeriodNs(0, 0), 0u);        // neither is known
}

// The immediate re-read of the display's periods after two late wakes keeps at least kMinRefreshReReadNs between two reads: under
// lateness that lasts, the once-a-second limit is not bypassed on every second present.
TEST(adaptive_an_early_re_read_waits_for_the_floor_since_the_last_read)
{
	const uint64_t last_read = 10 * kSecond;
	// The regular next read, one second after the last: the early request brings it forward to the floor.
	CHECK_EQ(EarlierRefreshRead(last_read + kSecond, last_read), last_read + kMinRefreshReReadNs);
	// Already asked for (0: a rebuild or a resize) or due earlier than the floor: left as it is.
	CHECK_EQ(EarlierRefreshRead(0, last_read), 0u);
	CHECK_EQ(EarlierRefreshRead(last_read + kMinRefreshReReadNs / 2, last_read), last_read + kMinRefreshReReadNs / 2);
	CHECK(kMinRefreshReReadNs >= 250 * kMs);
	CHECK(kMinRefreshReReadNs < kSecond);
}
