// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include "core/profiles.h"
#include "core/scaling.h"
#include "core/settings.h"

using yavcu::CheckProfileName;
using yavcu::IsPcKey;
using yavcu::MergeProfile;
using yavcu::ProfileDiffers;
using yavcu::ProfileText;
using yavcu::SameFilters;
using yavcu::ScalingFilter;
using yavcu::Settings;
using yavcu::SettingsFromText;
using yavcu::SettingsText;

namespace {

// Whether the text has a "key=..." line under "[section]", as the settings' reader would find it.
bool HasKey(const QByteArray &text, const QString &section, const QString &key)
{
	QString current;
	for (const QString &raw : QString::fromUtf8(text).split(QLatin1Char('\n'))) {
		const QString line = raw.trimmed();
		if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
			current = line.mid(1, line.size() - 2).trimmed().toLower();
			continue;
		}
		if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || !line.contains(QLatin1Char('=')))
			continue;
		if (current == section && line.section(QLatin1Char('='), 0, 0).trimmed().toLower() == key)
			return true;
	}
	return false;
}

// The spec's list of the PC's own keys, as the settings file writes them.
const char *const kPcKeys[][2] = {
	{"view", "window_geometry"},
	{"preview", "window_geometry"},
	{"filters", "video_window_geometry"},
	{"filters", "audio_window_geometry"},
	{"capture", "window_sound_notice_shown"},
	{"framegen", "vsync_notice_shown"},
	{"framegen", "adaptive_notice_shown"},
	{"framegen", "driver_notice_shown"},
	{"video", "limit_framegen_off_notice_shown"},
	{"video", "framegen_limit_off_notice_shown"},
	{"scaling", "fallback_notice_shown"},
	{"preview", "initialized"},
	{"plugins", "crashed"},
	{"plugins", "off"},
	{"filters", "crashed"},
	{"reshade", "last_folder"},
	{"profiles", "current"},
};

// Settings with every PC key away from its default.
Settings WithPcKeys()
{
	Settings s;
	s.window_geometry = QByteArray("main window");
	s.preview.window_geometry = QByteArray("preview window");
	s.filters.video_window_geometry = QByteArray("video filters");
	s.filters.audio_window_geometry = QByteArray("audio filters");
	s.window_sound_notice_shown = true;
	s.framegen_vsync_notice_shown = true;
	s.framegen_adaptive_notice_shown = true;
	s.framegen_driver_notice_shown = true;
	s.limit_framegen_off_notice_shown = true;
	s.framegen_limit_off_notice_shown = true;
	s.scaling_fallback_notice_shown = true;
	s.preview.initialized = true;
	s.plugins.crashed = QStringList({QStringLiteral("crashed-plugin")});
	s.plugins.off = QStringList({QStringLiteral("off-plugin")});
	s.filters.crashed = QStringList({QStringLiteral("video:Crashed")});
	s.reshade_last_folder = QStringLiteral("Q:\\Shaders");
	s.profile = QStringLiteral("PS5");
	return s;
}

const QString kBadCharacters = QStringLiteral("A name cannot contain \\ / : * ? \" < > |.");

} // namespace

TEST(profiles_pc_keys_are_the_specs_list)
{
	for (const auto &k : kPcKeys)
		CHECK(IsPcKey(QString::fromLatin1(k[0]), QString::fromLatin1(k[1])));
	CHECK(IsPcKey("VIEW", "Window_Geometry")); // without case, as the reader
	CHECK(IsPcKey("future", "something_notice_shown")); // every *_notice_shown key, also a later one
	CHECK(IsPcKey("profiles", "anything"));            // the whole [profiles] section
	CHECK(!IsPcKey("video", "crop_top"));
	CHECK(!IsPcKey("capture", "device_id"));
	CHECK(!IsPcKey("video", "gpu"));
	CHECK(!IsPcKey("keys", "screenshot_raw"));
	CHECK(!IsPcKey("preview", "open"));
	CHECK(!IsPcKey("preview", "scaling"));
	CHECK(!IsPcKey("video", "a_key_added_later")); // a new key is the profile's
	CHECK(!IsPcKey("future", "key"));
}

TEST(profiles_profile_text_leaves_out_every_pc_key)
{
	Settings s = WithPcKeys();
	s.crop_top = 16;
	s.device_name = QStringLiteral("GC573");
	const QByteArray text = ProfileText(SettingsText(s));
	for (const auto &k : kPcKeys)
		CHECK(!HasKey(text, QString::fromLatin1(k[0]), QString::fromLatin1(k[1])));
	CHECK(HasKey(text, "capture", "device_name"));
	CHECK(HasKey(text, "video", "crop_top"));
	CHECK(HasKey(text, "preview", "scaling"));
	CHECK(HasKey(text, "keys", "screenshot_raw"));
	CHECK(text.contains("crop_top=16\n"));
	// No such section (the header comment, kept as it is, names them as "; [plugins] off" and so on).
	CHECK(!text.contains("\n[plugins]\n") && !text.contains("\n[reshade]\n") && !text.contains("\n[profiles]\n"));
	CHECK(text.startsWith("; Yet Another Video Capture Utility settings.\n"));
	const Settings back = SettingsFromText(text);
	CHECK(back.crop_top == 16 && back.device_name == QStringLiteral("GC573"));
	CHECK(back.window_geometry.isEmpty() && !back.framegen_vsync_notice_shown && back.profile.isEmpty());
}

TEST(profiles_an_unknown_key_is_the_profiles)
{
	const QByteArray working = "; header\n\n[video]\ncrop_top=1\nold_unknown=1\n\n[view]\nwindow_geometry=AAAA\n";
	const QByteArray profile = "; header\n\n[video]\ncrop_top=2\nnew_unknown=2\n\n[future]\nkey=3\n";
	const QByteArray kept = ProfileText(profile);
	CHECK(kept.contains("new_unknown=2\n") && kept.contains("[future]\nkey=3\n"));
	const QByteArray merged = MergeProfile(working, profile);
	CHECK(merged.startsWith("; header\n"));
	CHECK(merged.contains("crop_top=2\n") && !merged.contains("crop_top=1"));
	CHECK(merged.contains("new_unknown=2\n") && !merged.contains("old_unknown=1"));
	CHECK(merged.contains("[view]\nwindow_geometry=AAAA\n"));
}

TEST(profiles_merge_takes_the_profiles_keys_and_keeps_the_pcs)
{
	Settings working = WithPcKeys();
	working.crop_top = 5;
	working.device_id = QStringLiteral("working device");
	// The profile was saved on another day, with other PC values, and edited by hand to hold a PC line: none of them comes back.
	Settings other;
	other.crop_top = 7;
	other.scaling = ScalingFilter::Lanczos;
	other.device_id = QStringLiteral("profile device");
	other.window_geometry = QByteArray("profile's window");
	other.plugins.off = QStringList({QStringLiteral("profile-off")});
	const QByteArray profile = SettingsText(other) + "\n[framegen]\nvsync_notice_shown=false\n";
	const Settings merged = SettingsFromText(MergeProfile(SettingsText(working), profile));
	CHECK(merged.crop_top == 7 && merged.scaling == ScalingFilter::Lanczos && merged.device_id == QStringLiteral("profile device"));
	CHECK(merged.window_geometry == working.window_geometry && merged.preview.window_geometry == working.preview.window_geometry);
	CHECK(merged.filters.video_window_geometry == working.filters.video_window_geometry &&
	      merged.filters.audio_window_geometry == working.filters.audio_window_geometry);
	CHECK(merged.window_sound_notice_shown && merged.framegen_vsync_notice_shown && merged.framegen_adaptive_notice_shown &&
	      merged.framegen_driver_notice_shown && merged.limit_framegen_off_notice_shown && merged.framegen_limit_off_notice_shown &&
	      merged.scaling_fallback_notice_shown && merged.preview.initialized);
	CHECK(merged.plugins.off == working.plugins.off && merged.plugins.crashed == working.plugins.crashed &&
	      merged.filters.crashed == working.filters.crashed);
	CHECK(merged.reshade_last_folder == working.reshade_last_folder && merged.profile == working.profile);
}

TEST(profiles_a_key_the_profile_lacks_reads_as_its_default)
{
	Settings working;
	working.crop_top = 5;
	working.sharpness_fsr1 = 10;
	const Settings merged = SettingsFromText(MergeProfile(SettingsText(working), "[video]\nscaling=lanczos\n"));
	CHECK(merged.scaling == ScalingFilter::Lanczos);
	CHECK(merged.crop_top == 0 && merged.sharpness_fsr1 == Settings{}.sharpness_fsr1);
}

TEST(profiles_same_filters)
{
	CHECK(SameFilters("{\"filters\": [{\"a\": 1, \"b\": [1, 2]}]}", "{\n  \"filters\": [\n    {\"b\": [1, 2], \"a\": 1}\n  ]\n}"));
	CHECK(!SameFilters("{\"filters\": [{\"a\": 1}]}", "{\"filters\": [{\"a\": 2}]}"));
	CHECK(!SameFilters("{\"filters\": [{\"a\": 1}, {\"b\": 1}]}", "{\"filters\": [{\"b\": 1}, {\"a\": 1}]}")); // their order counts
	CHECK(SameFilters("", "{\"filters\": []}"));
	CHECK(SameFilters("  \n", ""));
	CHECK(SameFilters("not json", "not json"));
	CHECK(!SameFilters("not json", "{\"filters\": []}"));
}

TEST(profiles_differs)
{
	Settings s;
	s.crop_top = 16;
	const QByteArray filters = "{\"filters\": [{\"name\": \"Sharpen\", \"id\": \"sharpness_filter_v2\"}]}";
	const QByteArray profile = ProfileText(SettingsText(s));
	CHECK(!ProfileDiffers(s, filters, profile, filters));
	Settings moved = s; // only PC keys changed
	moved.window_geometry = QByteArray("elsewhere");
	moved.framegen_adaptive_notice_shown = true;
	moved.profile = QStringLiteral("Other");
	CHECK(!ProfileDiffers(moved, filters, profile, filters));
	Settings changed = s;
	changed.crop_top = 8;
	CHECK(ProfileDiffers(changed, filters, profile, filters));
	CHECK(ProfileDiffers(s, "{\"filters\": []}", profile, filters));
	CHECK(!ProfileDiffers(s, "{\"filters\":[{\"id\":\"sharpness_filter_v2\",\"name\":\"Sharpen\"}]}", profile, filters));
	// A profile written before a key existed: the key's default is the profile's value.
	QByteArray without_crop = ProfileText(SettingsText(Settings{}));
	without_crop.replace("crop_top=0\n", "");
	CHECK(!ProfileDiffers(Settings{}, "", without_crop, ""));
}

TEST(profiles_name_rules)
{
	const QStringList none;
	CHECK(CheckProfileName("PS5", none).isEmpty());
	CHECK(CheckProfileName("Switch (docked) 60 Hz", none).isEmpty());
	CHECK(CheckProfileName("", none) == QStringLiteral("Enter a name."));
	CHECK(CheckProfileName("   ", none) == QStringLiteral("Enter a name."));
	for (const char *c : {"\\", "/", ":", "*", "?", "\"", "<", ">", "|"})
		CHECK(CheckProfileName(QStringLiteral("a") + QString::fromLatin1(c) + QStringLiteral("b"), none) == kBadCharacters);
	CHECK(CheckProfileName("a\tb", none) == kBadCharacters); // control characters too (plan decision 6)
	for (const char *r : {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
			      "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"})
		CHECK(CheckProfileName(QString::fromLatin1(r), none) == QString::fromLatin1(r) + QStringLiteral(" is a name Windows keeps for itself."));
	CHECK(CheckProfileName("con", none) == QStringLiteral("con is a name Windows keeps for itself."));
	CHECK(CheckProfileName("Nul.txt", none) == QStringLiteral("Nul.txt is a name Windows keeps for itself."));
	CHECK(CheckProfileName("lpt9.tar.gz", none) == QStringLiteral("lpt9.tar.gz is a name Windows keeps for itself."));
	for (const char *ok : {"CONSOLE", "COM0", "COM10", "LPT", "AUX1", "CON2", "PRN-2"})
		CHECK(CheckProfileName(QString::fromLatin1(ok), none).isEmpty());
	CHECK(CheckProfileName("PS5.", none) == QStringLiteral("A name cannot end with a dot or a space."));
	CHECK(CheckProfileName("PS5 ", none) == QStringLiteral("A name cannot end with a dot or a space."));
	// Other spaces at either end: Windows keeps them in the folder name, but [profiles] current is saved trimmed.
	const QString space_end = QStringLiteral("A name cannot start or end with a space.");
	CHECK(CheckProfileName(QStringLiteral("PS5") + QChar(0x3000), none) == space_end);
	CHECK(CheckProfileName(QStringLiteral("PS5") + QChar(0x00A0), none) == space_end);
	CHECK(CheckProfileName(QChar(0x00A0) + QStringLiteral("PS5"), none) == space_end);
	CHECK(CheckProfileName(QStringLiteral("PS5") + QChar(0x00A0) + QStringLiteral("Pro"), none).isEmpty());
}

TEST(profiles_names_clash_without_capitals)
{
	const QStringList existing = {QStringLiteral("PS5"), QStringLiteral("Switch")};
	CHECK(CheckProfileName("ps5", existing) == QStringLiteral("A profile named ps5 already exists."));
	CHECK(CheckProfileName("SWITCH", existing) == QStringLiteral("A profile named SWITCH already exists."));
	CHECK(CheckProfileName("PS5 Pro", existing).isEmpty());
	CHECK(CheckProfileName("PS5?", {QStringLiteral("PS5?")}) == kBadCharacters); // the rules in the spec's order
}

TEST(profiles_typed_name_loses_its_leading_spaces)
{
	CHECK(yavcu::ProfileNameFromText("  PS5") == QStringLiteral("PS5"));
	CHECK(yavcu::ProfileNameFromText("\tPS5") == QStringLiteral("PS5"));
	CHECK(yavcu::ProfileNameFromText("PS5 ") == QStringLiteral("PS5 ")); // refused by the rule, not changed
}

TEST(profiles_sorted_without_capitals)
{
	CHECK(yavcu::SortProfileNames({"switch", "PS5", "Atari", "ps4"}) == QStringList({"Atari", "ps4", "PS5", "switch"}));
}

TEST(profiles_menu_texts)
{
	CHECK(yavcu::ProfileMenuText() == QStringLiteral("&Profile"));
	CHECK(yavcu::ProfileStatusTip() ==
	      QStringLiteral("Named sets of all the settings and filters. Loading a profile starts the program again."));
	CHECK(yavcu::ProfileEntryText(1, "PS5", false) == QStringLiteral("&1 PS5"));
	CHECK(yavcu::ProfileEntryText(2, "Switch", true) == QStringLiteral("&2 Switch *"));
	CHECK(yavcu::ProfileEntryText(9, "Nine", false) == QStringLiteral("&9 Nine"));
	CHECK(yavcu::ProfileEntryText(10, "Ten", false) == QStringLiteral("10 Ten")); // no access key from 10 on
	CHECK(yavcu::ProfileEntryText(11, "Eleven", true) == QStringLiteral("11 Eleven *"));
	CHECK(yavcu::ProfileEntryText(3, "R&D", false) == QStringLiteral("&3 R&&D")); // a '&' of the name is shown
	CHECK(yavcu::ProfileEntryObjectName(1) == QStringLiteral("profile1"));
	CHECK(yavcu::ProfileEntryObjectName(12) == QStringLiteral("profile12"));
	CHECK(yavcu::NoProfilesText() == QStringLiteral("No profiles"));
	CHECK(yavcu::ProfileSaveText() == QStringLiteral("&Save"));
	CHECK(yavcu::ProfileSaveAsText() == QStringLiteral("Save &As..."));
	CHECK(yavcu::ProfileRenameText() == QStringLiteral("&Rename..."));
	CHECK(yavcu::ProfileDeleteText() == QStringLiteral("&Delete..."));
}

TEST(profiles_window_title)
{
	CHECK(yavcu::ProfileWindowTitle(QString(), false) == QStringLiteral("Yet Another Video Capture Utility"));
	CHECK(yavcu::ProfileWindowTitle(QString(), true) == QStringLiteral("Yet Another Video Capture Utility"));
	CHECK(yavcu::ProfileWindowTitle("PS5", false) == QStringLiteral("Yet Another Video Capture Utility - PS5"));
	CHECK(yavcu::ProfileWindowTitle("PS5", true) == QStringLiteral("Yet Another Video Capture Utility - PS5 *"));
}

TEST(profiles_dialog_question_and_notice_texts)
{
	CHECK(yavcu::ProfileSaveAsTitle() == QStringLiteral("Save Profile As"));
	CHECK(yavcu::ProfileRenameTitle() == QStringLiteral("Rename Profile"));
	CHECK(yavcu::ProfileNameLabel() == QStringLiteral("Profile &name:"));
	CHECK(yavcu::ProfileQuestionTitle() == QStringLiteral("Profile"));
	CHECK(yavcu::ProfileChangesQuestion("PS5") == QStringLiteral("Save the changes to profile PS5?"));
	CHECK(yavcu::ProfileReplaceQuestion("PS5") == QStringLiteral("Replace the current settings and filters with profile PS5?"));
	CHECK(yavcu::ProfileDeleteTitle() == QStringLiteral("Delete Profile"));
	CHECK(yavcu::ProfileDeleteQuestion("PS5") ==
	      QStringLiteral("Delete the profile PS5? Its saved settings and filters are removed."));
	CHECK(yavcu::ProfileLoadFailedNotice("PS5", "its yavcu.ini could not be read") ==
	      QStringLiteral("The profile PS5 could not be loaded: its yavcu.ini could not be read."));
	CHECK(yavcu::ProfileSaveFailedNotice("PS5", "its folder could not be written") ==
	      QStringLiteral("The profile PS5 could not be saved: its folder could not be written."));
	CHECK(yavcu::ProfileRenameFailedNotice("PS5", "PS5 Pro") == QStringLiteral("The profile PS5 could not be renamed to PS5 Pro."));
	CHECK(yavcu::ProfileDeleteFailedNotice("PS5") == QStringLiteral("The profile PS5 could not be deleted."));
	CHECK(yavcu::ProfileRestartFailedText("PS5") ==
	      QStringLiteral("The program could not be started again. Start it again yourself to use the profile PS5."));
	CHECK(yavcu::ProfileSavedMessage("PS5") == QStringLiteral("Profile PS5 saved"));
	CHECK(yavcu::ProfileRenamedMessage("PS5 Pro") == QStringLiteral("Profile renamed to PS5 Pro"));
	CHECK(yavcu::ProfileDeletedMessage("PS5") == QStringLiteral("Profile PS5 deleted"));
	CHECK(yavcu::ProfileNoSavingReason() == QStringLiteral("the settings cannot be saved in this run"));
	CHECK(yavcu::ProfileNoFiltersReason() == QStringLiteral("the filters cannot be saved in this run"));
	CHECK(yavcu::ProfileWriteFailedReason() == QStringLiteral("the program's settings or filters could not be written"));
	CHECK(yavcu::ProfileFiltersTextFailedReason() == QStringLiteral("the filters could not be written"));
}

TEST(profiles_keep_the_deinterlacing_but_not_its_notice)
{
	CHECK(!yavcu::IsPcKey(QStringLiteral("capture"), QStringLiteral("deinterlace")));
	CHECK(!yavcu::IsPcKey(QStringLiteral("capture"), QStringLiteral("deinterlace_field_order")));
	CHECK(yavcu::IsPcKey(QStringLiteral("capture"), QStringLiteral("deinterlace_notice_shown")));
	yavcu::Settings s;
	s.deinterlace = yavcu::DeinterlaceMode::Retro;
	s.deinterlace_notice_shown = true;
	// The header comment, which every profile keeps, names the notice key; only its line is a PC key.
	const QByteArray profile = yavcu::ProfileText(yavcu::SettingsText(s));
	CHECK(profile.contains("\ndeinterlace=retro\n") && !profile.contains("\ndeinterlace_notice_shown="));
}

TEST(profiles_keep_the_recording_choice_but_not_its_notice)
{
	CHECK(!yavcu::IsPcKey(QStringLiteral("record"), QStringLiteral("encoder")));
	CHECK(!yavcu::IsPcKey(QStringLiteral("keys"), QStringLiteral("record")));
	CHECK(yavcu::IsPcKey(QStringLiteral("view"), QStringLiteral("record_notice_shown")));
	yavcu::Settings s;
	s.record_encoder = yavcu::RecordEncoder::Amd;
	s.record_notice_shown = true;
	const QByteArray profile = yavcu::ProfileText(yavcu::SettingsText(s));
	CHECK(profile.contains("\n[record]\n") && profile.contains("\nencoder=amd\n") && !profile.contains("\nrecord_notice_shown="));
}
