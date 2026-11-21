// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>

namespace yavcu {

// Screenshots (View > Take Screenshot ...) and the keys that take them. Plain data and text only: the window turns
// Qt's keys and key texts into these.

enum class ScreenshotKind { Raw, Processed };

// The default keys of the three screenshot actions, in Qt's portable key text.
inline constexpr const char *kDefaultKeyRaw = "F11";
inline constexpr const char *kDefaultKeyProcessed = "F12";
inline constexpr const char *kDefaultKeyBoth = "F10";
// Audio > Sync Test (plan 10); F8 until 2026-11-20, when F7 and F8 became the filter toggles (a file from before that reads
// its sync_test=F8 as F9: core/settings.cpp).
inline constexpr const char *kDefaultKeySyncTest = "F9";
inline constexpr const char *kDefaultKeyVideoFilters = "F7"; // Video > Filters Enabled
inline constexpr const char *kDefaultKeyAudioFilters = "F8"; // Audio > Filters Enabled

// "2026-11-15_14-30-05_raw.jpg" or "..._processed.jpg" for serial 1, "..._raw_2.jpg", "..._raw_3.jpg" for serial 2, 3
// (the serial goes before ".jpg"; a serial below 1 counts as 1). The caller raises the serial until the name is free.
std::string ScreenshotFileName(int year, int month, int day, int hour, int minute, int second, ScreenshotKind kind,
			       int serial);

// What a key press is, as far as the rule for shortcut keys needs it.
// Letter and Digit are the keys that type; Navigation is an arrow key, Home, End, Page Up, Page Down, Insert, Delete or
// Backspace; ContextMenu is the Applications key; F10 is kept apart for Shift+F10. A function key is Other.
enum class KeyClass { Other, Escape, Tab, Enter, Space, F4, F10, Letter, Digit, Navigation, ContextMenu, Modifier };
struct KeyPress {
	KeyClass key = KeyClass::Other;
	bool ctrl = false;
	bool shift = false;
	bool alt = false;
	bool meta = false; // the Windows key
};
// Whether a key press may become the key of an action. Not accepted: a modifier key (Ctrl, Shift, Alt) alone; Esc, Tab,
// Enter and Space without Ctrl, Shift or Alt (they keep working a dialog); the keys Windows uses for windows (Alt+F4, Alt+Space,
// Alt+Tab, Alt+Esc, and Ctrl+Esc and Ctrl+Shift+Esc, which Windows takes first); any key with the Windows key held; a
// letter, a digit, an arrow key, Home, End, Page Up, Page Down, Insert, Delete or Backspace without Ctrl or Alt (Shift alone
// does not count: these keys move through the menu bar and the window); the Applications key; and Shift+F10 (both open the
// context menu); and Shift+Tab (it moves the focus backwards). A function key alone is accepted.
bool ShortcutAccepted(const KeyPress &press);

// A key in use: its portable text and the title of the entry that has it.
struct KeyUse {
	std::string key;
	std::string entry;
};
// The entry that already has `key`; empty when none has it (and for an empty key, which is no key).
std::string KeyConflict(const std::string &key, const std::vector<KeyUse> &uses);

// A menu entry's title as a sentence names it: the access-key mark "&" removed ("&&" stays one "&"), and trailing
// dots removed. "Capture &Device..." gives "Capture Device".
std::string PlainEntryTitle(const std::string &title);

} // namespace yavcu
