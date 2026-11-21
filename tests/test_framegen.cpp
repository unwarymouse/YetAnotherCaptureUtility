// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <limits>
#include <string>
#include "core/framegen.h"

using yavcu::AutomaticAudioDelayMs;
using yavcu::FrameGenActive;
using yavcu::FrameGenMode;
using yavcu::FrameGenModeName;
using yavcu::FrameGenMultiplier;
using yavcu::ParseFrameGenMode;
using yavcu::UsesOwnGenerator;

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

TEST(framegen_x3_and_x4_mode_names_round_trip)
{
	CHECK(std::string(FrameGenModeName(FrameGenMode::X3)) == "x3");
	CHECK(std::string(FrameGenModeName(FrameGenMode::X4)) == "x4");
	FrameGenMode parsed = FrameGenMode::Off;
	CHECK(ParseFrameGenMode("x3", &parsed));
	CHECK(parsed == FrameGenMode::X3);
	CHECK(ParseFrameGenMode("X4", &parsed));
	CHECK(parsed == FrameGenMode::X4);
	CHECK(!ParseFrameGenMode("x2", &parsed)); // Always x2 is "always"
	CHECK(!ParseFrameGenMode("x5", &parsed));
	CHECK(parsed == FrameGenMode::X4); // unchanged
}

TEST(framegen_multiplier_of_each_mode)
{
	CHECK_EQ(FrameGenMultiplier(FrameGenMode::X3), 3);
	CHECK_EQ(FrameGenMultiplier(FrameGenMode::X4), 4);
	for (FrameGenMode m : {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always, FrameGenMode::Adaptive})
		CHECK_EQ(FrameGenMultiplier(m), 0);
}

TEST(framegen_own_generator_modes_are_adaptive_x3_and_x4)
{
	CHECK(UsesOwnGenerator(FrameGenMode::Adaptive));
	CHECK(UsesOwnGenerator(FrameGenMode::X3));
	CHECK(UsesOwnGenerator(FrameGenMode::X4));
	CHECK(!UsesOwnGenerator(FrameGenMode::Off));
	CHECK(!UsesOwnGenerator(FrameGenMode::Auto));
	CHECK(!UsesOwnGenerator(FrameGenMode::Always)); // x2 is AMD's
}

TEST(framegen_x3_and_x4_are_active_whatever_the_rates)
{
	CHECK(FrameGenActive(FrameGenMode::X3, 30.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::X4, 60.0, 60.0));
	CHECK(FrameGenActive(FrameGenMode::X3, 0.0, 0.0)); // the target follows the game's rate once it is known
}

TEST(framegen_driver_mode)
{
	FrameGenMode m = FrameGenMode::Off;
	CHECK(ParseFrameGenMode("driver", &m) && m == FrameGenMode::Driver);
	m = FrameGenMode::Off;
	CHECK(ParseFrameGenMode("DRIVER", &m) && m == FrameGenMode::Driver);
	CHECK(std::string(FrameGenModeName(FrameGenMode::Driver)) == "driver");
	CHECK(yavcu::FrameGenMultiplier(FrameGenMode::Driver) == 0);
	CHECK(!yavcu::UsesOwnGenerator(FrameGenMode::Driver));
	CHECK(!yavcu::FrameGenActive(FrameGenMode::Driver, 30.0, 60.0)); // no generator of the program's runs
	CHECK(yavcu::DecideGeneration(FrameGenMode::Driver, 0, 30.0, 60.0, false) == yavcu::GenerationRequest{});
}

TEST(framegen_decide_generation)
{
	using yavcu::DecideGeneration;
	using yavcu::GenerationKind;
	using yavcu::FrameGenMode;
	CHECK(DecideGeneration(FrameGenMode::Off, 0, 30, 60, false).kind == GenerationKind::Off);
	CHECK(DecideGeneration(FrameGenMode::Auto, 0, 30, 60, false).kind == GenerationKind::AmdX2);
	CHECK(DecideGeneration(FrameGenMode::Auto, 0, 60, 60, false).kind == GenerationKind::Off);
	CHECK(DecideGeneration(FrameGenMode::Always, 0, 60, 60, false).kind == GenerationKind::AmdX2);
	const yavcu::GenerationRequest adaptive = DecideGeneration(FrameGenMode::Adaptive, 90, 30, 60, false);
	CHECK(adaptive.kind == GenerationKind::Adaptive && adaptive.target_fps == 90 && adaptive.multiplier == 0);
	const yavcu::GenerationRequest x3 = DecideGeneration(FrameGenMode::X3, 90, 30, 60, false);
	CHECK(x3.kind == GenerationKind::Adaptive && x3.target_fps == 0 && x3.multiplier == 3);
	CHECK(DecideGeneration(FrameGenMode::X4, 0, 0, 0, false).multiplier == 4);
	CHECK(DecideGeneration(FrameGenMode::Always, 0, 30, 60, true) == yavcu::GenerationRequest{});
}
