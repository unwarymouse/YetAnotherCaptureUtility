// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <limits>
#include <string>
#include "core/framegen.h"

using yavcu::AutomaticAudioDelayMs;
using yavcu::FrameGenActive;
using yavcu::FrameGenMode;
using yavcu::FrameGenModeName;
using yavcu::ParseFrameGenMode;

TEST(framegen_mode_names_round_trip)
{
	for (FrameGenMode m : {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always}) {
		FrameGenMode parsed = FrameGenMode::Off;
		CHECK(ParseFrameGenMode(FrameGenModeName(m), &parsed));
		CHECK(parsed == m);
	}
}

TEST(framegen_mode_parse_ignores_case_and_rejects_other_text)
{
	FrameGenMode m = FrameGenMode::Auto;
	CHECK(ParseFrameGenMode("ALWAYS", &m));
	CHECK(m == FrameGenMode::Always);
	CHECK(!ParseFrameGenMode("sometimes", &m));
	CHECK(m == FrameGenMode::Always); // unchanged
	CHECK(!ParseFrameGenMode("", &m));
}

TEST(framegen_off_is_never_active)
{
	CHECK(!FrameGenActive(FrameGenMode::Off, 30.0, 60.0));
	CHECK(!FrameGenActive(FrameGenMode::Off, 0.0, 0.0));
}

TEST(framegen_always_is_active_whatever_the_rates)
{
	CHECK(FrameGenActive(FrameGenMode::Always, 30.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Always, 60.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Always, 0.0, 0.0)); // rates not known yet
}

TEST(framegen_auto_needs_the_capture_at_most_half_the_monitor_rate)
{
	CHECK(FrameGenActive(FrameGenMode::Auto, 30.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Auto, 29.97, 59.94));
	CHECK(FrameGenActive(FrameGenMode::Auto, 30.0, 59.94)); // 3 % slack for the monitor's real rate
	CHECK(FrameGenActive(FrameGenMode::Auto, 25.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Auto, 30.0, 144.0));
	CHECK(!FrameGenActive(FrameGenMode::Auto, 60.0, 60.0));
	CHECK(!FrameGenActive(FrameGenMode::Auto, 50.0, 60.0));
	CHECK(!FrameGenActive(FrameGenMode::Auto, 30.0, 42.0)); // a 42 Hz monitor cannot show 60 fps
}

TEST(framegen_auto_is_off_while_a_rate_is_unknown)
{
	CHECK(!FrameGenActive(FrameGenMode::Auto, 0.0, 60.0));
	CHECK(!FrameGenActive(FrameGenMode::Auto, 30.0, 0.0));
}

TEST(framegen_automatic_audio_delay_is_one_refresh_plus_3_ms)
{
	CHECK_EQ(AutomaticAudioDelayMs(60.0), 20);   // 16.67 + 3 = 19.67
	CHECK_EQ(AutomaticAudioDelayMs(120.0), 11);  // 8.33 + 3 = 11.33
	CHECK_EQ(AutomaticAudioDelayMs(42.0), 27);   // 23.81 + 3 = 26.81
	CHECK_EQ(AutomaticAudioDelayMs(59.94), 20);
	CHECK_EQ(AutomaticAudioDelayMs(144.0), 10);  // 6.94 + 3 = 9.94
}

TEST(framegen_automatic_audio_delay_without_a_usable_rate_is_20_ms)
{
	CHECK_EQ(AutomaticAudioDelayMs(0.0), 20);
	CHECK_EQ(AutomaticAudioDelayMs(-60.0), 20);
	CHECK_EQ(AutomaticAudioDelayMs(std::numeric_limits<double>::quiet_NaN()), 20);
	CHECK_EQ(AutomaticAudioDelayMs(std::numeric_limits<double>::infinity()), 20);
	CHECK_EQ(AutomaticAudioDelayMs(-std::numeric_limits<double>::infinity()), 20);
}

TEST(framegen_adaptive_mode_name_round_trips)
{
	FrameGenMode parsed = FrameGenMode::Off;
	CHECK(std::string(FrameGenModeName(FrameGenMode::Adaptive)) == "adaptive");
	CHECK(ParseFrameGenMode("adaptive", &parsed));
	CHECK(parsed == FrameGenMode::Adaptive);
	parsed = FrameGenMode::Off;
	CHECK(ParseFrameGenMode("ADAPTIVE", &parsed));
	CHECK(parsed == FrameGenMode::Adaptive);
}

TEST(framegen_adaptive_is_active_whatever_the_rates)
{
	CHECK(FrameGenActive(FrameGenMode::Adaptive, 30.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Adaptive, 60.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::Adaptive, 0.0, 0.0)); // Adaptive itself decides from the game's rate
}
