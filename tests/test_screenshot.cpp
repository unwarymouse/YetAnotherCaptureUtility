// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/screenshot.h"

using namespace yavcu;

TEST(screenshot_file_name_has_the_local_time_and_the_kind)
{
	CHECK_EQ(ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Raw, 1), std::string("2026-11-15_14-30-05_raw.jpg"));
	CHECK_EQ(ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Processed, 1),
		 std::string("2026-11-15_14-30-05_processed.jpg"));
	// Every field has two digits.
	CHECK_EQ(ScreenshotFileName(2027, 1, 2, 3, 4, 5, ScreenshotKind::Raw, 1), std::string("2027-01-02_03-04-05_raw.jpg"));
	CHECK_EQ(ScreenshotFileName(2026, 12, 31, 23, 59, 59, ScreenshotKind::Processed, 1),
		 std::string("2026-12-31_23-59-59_processed.jpg"));
}

TEST(screenshot_file_name_serial_goes_before_the_extension)
{
	CHECK_EQ(ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Raw, 2), std::string("2026-11-15_14-30-05_raw_2.jpg"));
	CHECK_EQ(ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Raw, 3), std::string("2026-11-15_14-30-05_raw_3.jpg"));
	CHECK_EQ(ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Processed, 12),
		 std::string("2026-11-15_14-30-05_processed_12.jpg"));
	// A serial below 1 is the first.
	CHECK_EQ(ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Raw, 0), std::string("2026-11-15_14-30-05_raw.jpg"));
	CHECK_EQ(ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Raw, -4), std::string("2026-11-15_14-30-05_raw.jpg"));
}

TEST(screenshot_the_two_kinds_of_one_moment_differ)
{
	CHECK(ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Raw, 1) !=
	      ScreenshotFileName(2026, 11, 15, 14, 30, 5, ScreenshotKind::Processed, 1));
}

TEST(screenshot_shortcut_rule_refuses_the_dialog_keys_alone)
{
	for (KeyClass key : {KeyClass::Escape, KeyClass::Tab, KeyClass::Enter, KeyClass::Space}) {
		KeyPress press;
		press.key = key;
		CHECK(!ShortcutAccepted(press));
		// With Ctrl or Shift each is a shortcut that does not take a key away from a dialog.
		KeyPress with_ctrl = press, with_shift = press;
		with_ctrl.ctrl = true;
		with_shift.shift = true;
		CHECK(ShortcutAccepted(with_ctrl));
		CHECK(ShortcutAccepted(with_shift));
	}
	// Alt+Enter is fine (it is Fullscreen's, and the conflict rule refuses it for that reason).
	KeyPress alt_enter;
	alt_enter.key = KeyClass::Enter;
	alt_enter.alt = true;
	CHECK(ShortcutAccepted(alt_enter));
}

TEST(screenshot_shortcut_rule_refuses_the_keys_windows_uses_for_windows)
{
	// Alt+F4 closes the window, Alt+Space opens its menu, Alt+Tab switches, Alt+Esc cycles.
	for (KeyClass key : {KeyClass::F4, KeyClass::Space, KeyClass::Tab, KeyClass::Escape}) {
		KeyPress alt;
		alt.key = key;
		alt.alt = true;
		CHECK(!ShortcutAccepted(alt));
		KeyPress ctrl_alt = alt, shift_alt = alt;
		ctrl_alt.ctrl = true;
		shift_alt.shift = true;
		CHECK(!ShortcutAccepted(ctrl_alt));
		CHECK(!ShortcutAccepted(shift_alt));
	}
	// F4 without Alt is a key like another; Alt with another key is too.
	KeyPress f4;
	f4.key = KeyClass::F4;
	CHECK(ShortcutAccepted(f4));
	f4.ctrl = true;
	CHECK(ShortcutAccepted(f4));
	KeyPress alt_f5;
	alt_f5.alt = true;
	CHECK(ShortcutAccepted(alt_f5));
}

TEST(screenshot_shortcut_rule_refuses_every_key_with_the_windows_key_held)
{
	for (KeyClass key : {KeyClass::Other, KeyClass::Escape, KeyClass::Tab, KeyClass::Enter, KeyClass::Space, KeyClass::F4,
			     KeyClass::Modifier}) {
		KeyPress press;
		press.key = key;
		press.meta = true;
		CHECK(!ShortcutAccepted(press));
		press.ctrl = true;
		CHECK(!ShortcutAccepted(press));
	}
	KeyPress without;
	without.ctrl = true;
	CHECK(ShortcutAccepted(without)); // the same key without the Windows key is accepted
}

TEST(screenshot_shortcut_rule_refuses_a_modifier_alone)
{
	KeyPress press;
	press.key = KeyClass::Modifier;
	CHECK(!ShortcutAccepted(press));
	// A modifier key is not a key whatever else is held: pressing Shift while Ctrl is down gives Ctrl+Shift, no key.
	press.ctrl = true;
	press.shift = true;
	press.alt = true;
	CHECK(!ShortcutAccepted(press));
}

TEST(screenshot_shortcut_rule_accepts_other_keys_with_or_without_modifiers)
{
	KeyPress press; // F11, a letter, a digit: the class Other
	CHECK(ShortcutAccepted(press));
	press.ctrl = true;
	CHECK(ShortcutAccepted(press));
	press.shift = true;
	press.alt = true;
	CHECK(ShortcutAccepted(press));
}

TEST(screenshot_key_conflict_names_the_entry_that_has_the_key)
{
	const std::vector<KeyUse> uses = {{"Ctrl+D", "Capture &Device..."}, {"Alt+Return", "&Fullscreen"}, {"F12", "Zoom 50 %"}};
	CHECK_EQ(KeyConflict("Ctrl+D", uses), std::string("Capture &Device..."));
	CHECK_EQ(KeyConflict("Alt+Return", uses), std::string("&Fullscreen"));
	CHECK_EQ(KeyConflict("F12", uses), std::string("Zoom 50 %"));
	CHECK_EQ(KeyConflict("F11", uses), std::string());
	CHECK_EQ(KeyConflict("Ctrl+Shift+D", uses), std::string());
	CHECK_EQ(KeyConflict("F11", {}), std::string());
}

TEST(screenshot_no_key_conflicts_with_nothing)
{
	// An entry without a key has an empty key; an empty key is no key and conflicts with none.
	const std::vector<KeyUse> uses = {{"", "Take Screenshot (Raw)"}, {"F12", "Take Screenshot (Processed)"}};
	CHECK_EQ(KeyConflict("", uses), std::string());
}

TEST(screenshot_plain_entry_title)
{
	CHECK_EQ(PlainEntryTitle("&Fullscreen"), std::string("Fullscreen"));
	CHECK_EQ(PlainEntryTitle("Capture &Device..."), std::string("Capture Device"));
	CHECK_EQ(PlainEntryTitle("Se&ttings..."), std::string("Settings"));
	CHECK_EQ(PlainEntryTitle("Preferred D&isplay"), std::string("Preferred Display"));
	CHECK_EQ(PlainEntryTitle("Zoom 50 %"), std::string("Zoom 50 %"));
	CHECK_EQ(PlainEntryTitle("Take Screenshot (&Raw)"), std::string("Take Screenshot (Raw)"));
	CHECK_EQ(PlainEntryTitle("Tom && Jerry"), std::string("Tom & Jerry"));
	CHECK_EQ(PlainEntryTitle(""), std::string());
	CHECK_EQ(PlainEntryTitle("..."), std::string());
}

TEST(screenshot_default_keys)
{
	CHECK_EQ(std::string(kDefaultKeyRaw), std::string("F11"));
	CHECK_EQ(std::string(kDefaultKeyProcessed), std::string("F12"));
	CHECK_EQ(std::string(kDefaultKeyBoth), std::string("F10"));
}
