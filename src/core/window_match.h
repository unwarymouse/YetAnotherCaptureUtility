// SPDX-License-Identifier: GPL-2.0-or-later
// File > Capture Source... (plan 21): what is captured (a capture card, a window or a display), how a saved window is found again
// among the open windows, OBS's text for a window (the value of window capture's "window" setting) and the dialog's row text.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

enum class CaptureKind { Card, Window, Display, Game };

// "card", "window", "display", "game": the value of [capture] kind.
const char *CaptureKindIniValue(CaptureKind kind);
// The ini value back; false, with *kind unchanged, for any other text (exact, lower case).
bool ParseCaptureKind(const std::string &text, CaptureKind *kind);

// Game capture (plan 22): any fullscreen game, or the game of a specific window (the saved window of plan 21).
enum class GameMode { Any, Window };

// "any", "window": the value of [capture] game_mode.
const char *GameModeIniValue(GameMode mode);
// The ini value back; false, with *mode unchanged, for any other text (exact, lower case).
bool ParseGameMode(const std::string &text, GameMode *mode);

// The Game page's hook line: OBS Studio's installed hook when both of its files exist, else this program's own.
std::string HookLineText(bool installed);

// A window as saved: its title, its class and the file name of its program.
struct WindowTarget {
	std::string title, window_class, exe; // exe: the file name only, "game.exe"
	bool operator==(const WindowTarget &) const = default;
};

struct WindowInfo {
	WindowTarget target;
	uint64_t handle = 0; // the HWND as a number
};

// The best match for a saved target: the same exe and title, else the same exe (the first such, in the list's order); -1 for none.
// The exe is compared without regard to the case of ASCII letters (as OBS's window_rating does), the title exactly.
int BestWindow(const std::vector<WindowInfo> &windows, const WindowTarget &target);

// OBS's window text, "title:class:exe", each part with '#' written as "#22" and ':' as "#3A" (window-helpers.c's encoding).
std::string ObsWindowText(const WindowTarget &target);
// Splits OBS's window text and decodes the parts; false, with *target unchanged, when it has fewer than three parts.
bool ParseObsWindowText(const std::string &text, WindowTarget *target);

// The dialog's row: "<title> – <exe>" (U+2013 with a space each side, in UTF-8), the title "(untitled)" when it is empty.
std::string WindowRowText(const WindowTarget &target);

} // namespace yavcu
