// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/window_match.h"

namespace yavcu {

const char *CaptureKindIniValue(CaptureKind kind)
{
	switch (kind) {
	case CaptureKind::Window:
		return "window";
	case CaptureKind::Display:
		return "display";
	case CaptureKind::Game:
		return "game";
	case CaptureKind::Card:
		break;
	}
	return "card";
}

bool ParseCaptureKind(const std::string &text, CaptureKind *kind)
{
	for (CaptureKind k : {CaptureKind::Card, CaptureKind::Window, CaptureKind::Display, CaptureKind::Game}) {
		if (text == CaptureKindIniValue(k)) {
			*kind = k;
			return true;
		}
	}
	return false;
}

const char *GameModeIniValue(GameMode mode)
{
	return mode == GameMode::Window ? "window" : "any";
}

bool ParseGameMode(const std::string &text, GameMode *mode)
{
	for (GameMode m : {GameMode::Any, GameMode::Window}) {
		if (text == GameModeIniValue(m)) {
			*mode = m;
			return true;
		}
	}
	return false;
}

std::string HookLineText(bool installed)
{
	return installed ? "Hook: OBS Studio's signed hook (installed)"
			 : "Hook: this program's own hook (unsigned; anti-cheat in online games may block it)";
}

// ASCII letters only, as OBS's dstr_cmpi (astrcmpi) compares: a program's name differs in case between the saved target and
// the window found (GAME.EXE and game.exe) and is still the same program.
static bool SameExe(const std::string &a, const std::string &b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i) {
		const char x = (a[i] >= 'A' && a[i] <= 'Z') ? (char)(a[i] - 'A' + 'a') : a[i];
		const char y = (b[i] >= 'A' && b[i] <= 'Z') ? (char)(b[i] - 'A' + 'a') : b[i];
		if (x != y)
			return false;
	}
	return true;
}

int BestWindow(const std::vector<WindowInfo> &windows, const WindowTarget &target)
{
	int same_exe = -1;
	for (size_t i = 0; i < windows.size(); ++i) {
		if (!SameExe(windows[i].target.exe, target.exe))
			continue;
		if (windows[i].target.title == target.title)
			return (int)i;
		if (same_exe < 0)
			same_exe = (int)i;
	}
	return same_exe;
}

// Replaces every occurrence of `from` in `text`, scanning on after each replacement (as dstr_replace does).
static std::string ReplaceAll(const std::string &text, const std::string &from, const std::string &to)
{
	std::string out;
	size_t pos = 0;
	for (;;) {
		const size_t at = text.find(from, pos);
		if (at == std::string::npos) {
			out.append(text, pos, std::string::npos);
			return out;
		}
		out.append(text, pos, at - pos);
		out += to;
		pos = at + from.size();
	}
}

// OBS's encode_dstr: '#' first, then ':'.
static std::string EncodePart(const std::string &part)
{
	return ReplaceAll(ReplaceAll(part, "#", "#22"), ":", "#3A");
}

// OBS's decode_str: "#3A" first, then "#22".
static std::string DecodePart(const std::string &part)
{
	return ReplaceAll(ReplaceAll(part, "#3A", ":"), "#22", "#");
}

std::string ObsWindowText(const WindowTarget &target)
{
	return EncodePart(target.title) + ":" + EncodePart(target.window_class) + ":" + EncodePart(target.exe);
}

bool ParseObsWindowText(const std::string &text, WindowTarget *target)
{
	// strlist_split(text, ':', true): empty parts count; any part after the third is ignored.
	std::string parts[3];
	size_t start = 0;
	for (int i = 0; i < 3; ++i) {
		const size_t colon = text.find(':', start);
		if (colon == std::string::npos) {
			if (i < 2)
				return false;
			parts[i] = text.substr(start);
			break;
		}
		parts[i] = text.substr(start, colon - start);
		start = colon + 1;
	}
	target->title = DecodePart(parts[0]);
	target->window_class = DecodePart(parts[1]);
	target->exe = DecodePart(parts[2]);
	return true;
}

std::string WindowRowText(const WindowTarget &target)
{
	return (target.title.empty() ? std::string("(untitled)") : target.title) + " \xE2\x80\x93 " + target.exe;
}

} // namespace yavcu
