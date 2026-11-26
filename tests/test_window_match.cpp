// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/window_match.h"
#include <string>
#include <vector>

using yavcu::BestWindow;
using yavcu::CaptureKind;
using yavcu::CaptureKindIniValue;
using yavcu::GameMode;
using yavcu::GameModeIniValue;
using yavcu::HookLineText;
using yavcu::ObsWindowText;
using yavcu::ParseCaptureKind;
using yavcu::ParseGameMode;
using yavcu::ParseObsWindowText;
using yavcu::WindowInfo;
using yavcu::WindowRowText;
using yavcu::WindowTarget;

TEST(window_match_capture_kind_values_and_parse)
{
	CHECK(std::string(CaptureKindIniValue(CaptureKind::Card)) == "card");
	CHECK(std::string(CaptureKindIniValue(CaptureKind::Window)) == "window");
	CHECK(std::string(CaptureKindIniValue(CaptureKind::Display)) == "display");
	CHECK(std::string(CaptureKindIniValue(CaptureKind::Game)) == "game");
	for (CaptureKind k : {CaptureKind::Card, CaptureKind::Window, CaptureKind::Display, CaptureKind::Game}) {
		CaptureKind back = CaptureKind::Card;
		if (k == CaptureKind::Card)
			back = CaptureKind::Display; // so that a parse that does nothing is seen
		CHECK(ParseCaptureKind(CaptureKindIniValue(k), &back));
		CHECK(back == k);
	}
	CaptureKind kind = CaptureKind::Window;
	for (const char *bad : {"", "Card", "WINDOW", "display ", "screen", "1", "Game", "games"}) {
		CHECK(!ParseCaptureKind(bad, &kind));
		CHECK(kind == CaptureKind::Window); // unchanged
	}
}

TEST(window_match_game_mode_values_and_parse)
{
	CHECK(std::string(GameModeIniValue(GameMode::Any)) == "any");
	CHECK(std::string(GameModeIniValue(GameMode::Window)) == "window");
	for (GameMode m : {GameMode::Any, GameMode::Window}) {
		GameMode back = m == GameMode::Any ? GameMode::Window : GameMode::Any; // so that a parse that does nothing is seen
		CHECK(ParseGameMode(GameModeIniValue(m), &back));
		CHECK(back == m);
	}
	GameMode mode = GameMode::Window;
	for (const char *bad : {"", "Any", "WINDOW", "any ", "fullscreen", "any_fullscreen", "1"}) {
		CHECK(!ParseGameMode(bad, &mode));
		CHECK(mode == GameMode::Window); // unchanged
	}
}

TEST(window_match_hook_line_text)
{
	CHECK(HookLineText(true) == "Hook: OBS Studio's signed hook (installed)");
	CHECK(HookLineText(false) == "Hook: this program's own hook (unsigned; anti-cheat in online games may block it)");
}

namespace {
std::vector<WindowInfo> Candidates()
{
	return {{{"Menu", "C", "game.exe"}, 1}, {{"Level 1", "C", "game.exe"}, 2}, {{"Level 1", "C", "other.exe"}, 3}};
}
} // namespace

TEST(window_match_best_window_prefers_exe_and_title_then_exe)
{
	const std::vector<WindowInfo> list = Candidates();
	CHECK_EQ(BestWindow(list, {"Level 1", "C", "game.exe"}), 1);
	CHECK_EQ(BestWindow(list, {"Credits", "C", "game.exe"}), 0); // the same program, the first such
	CHECK_EQ(BestWindow(list, {"Level 1", "C", "none.exe"}), -1);
	CHECK_EQ(BestWindow({}, {"Level 1", "C", "game.exe"}), -1);
}

TEST(window_match_best_window_takes_the_first_of_equal_matches)
{
	std::vector<WindowInfo> list = Candidates();
	list.push_back({{"Level 1", "C", "game.exe"}, 4});
	CHECK_EQ(BestWindow(list, {"Level 1", "C", "game.exe"}), 1);
}

// OBS's window_rating compares the program's name with dstr_cmpi (ASCII, case-insensitive); the title stays exact.
TEST(window_match_best_window_compares_the_exe_case_insensitively)
{
	const std::vector<WindowInfo> list = Candidates();
	CHECK_EQ(BestWindow(list, {"Level 1", "C", "GAME.EXE"}), 1);
	CHECK_EQ(BestWindow(list, {"level 1", "C", "Game.Exe"}), 0); // the title is not matched case-insensitively
}

TEST(window_match_obs_window_text_encodes_colon_and_hash)
{
	const WindowTarget t{"a:b#c", "Cls", "x.exe"};
	CHECK(ObsWindowText(t) == "a#3Ab#22c:Cls:x.exe");
	WindowTarget back;
	CHECK(ParseObsWindowText("a#3Ab#22c:Cls:x.exe", &back));
	CHECK(back == t);
}

TEST(window_match_obs_window_text_round_trips_awkward_text)
{
	// Text that looks like an escape must come back as written.
	const WindowTarget t{"#3A#22::", ":#", "#223A.exe"};
	WindowTarget back;
	CHECK(ParseObsWindowText(ObsWindowText(t), &back));
	CHECK(back == t);
	const WindowTarget empty{"", "", ""};
	CHECK(ObsWindowText(empty) == "::");
	CHECK(ParseObsWindowText("::", &back));
	CHECK(back == empty);
}

TEST(window_match_obs_window_text_with_fewer_than_three_parts_fails)
{
	WindowTarget t{"keep", "keep", "keep"};
	for (const char *bad : {"", "title", "title:class"}) {
		CHECK(!ParseObsWindowText(bad, &t));
		CHECK(t == (WindowTarget{"keep", "keep", "keep"})); // unchanged
	}
}

TEST(window_match_row_text)
{
	CHECK(WindowRowText({"Doom", "", "doom.exe"}) == "Doom \xE2\x80\x93 doom.exe");
	CHECK(WindowRowText({"", "", "x.exe"}) == "(untitled) \xE2\x80\x93 x.exe");
}
