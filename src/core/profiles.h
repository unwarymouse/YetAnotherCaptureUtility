// SPDX-License-Identifier: GPL-2.0-or-later
// File > Profile (plan 25): named sets of the settings and filters. The PC's own keys, a profile's text and the merge at loading
// (on the settings' text, SettingsText), the comparisons that find unsaved changes, the name rules, and every text of the
// submenu, its dialog, its questions and its notices. The folders are read and written by core/profile_files.h.
#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include "core/settings.h"

namespace yavcu {

// The PC's own keys (the spec's list): the window positions, every *_notice_shown key, [preview] initialized, the crash records,
// [plugins] off, [reshade] last_folder and the [profiles] section. Never written to a profile, never replaced by loading one;
// every other key, also one added later, is the profile's. Section and key compared without case.
bool IsPcKey(const QString &section, const QString &key);
// The settings text without the PC's keys: the header comment as it is, then each section that keeps a key, as "\n[section]\n"
// and its kept key lines in their order. Comments and empty lines inside the sections are left out.
QByteArray ProfileText(const QByteArray &settings_text);
// The working text's header, the profile text's keys that are not the PC's, then the working text's PC keys, each in its
// section. A profile key the profile's text lacks is left out, so it reads as its default. Read it with SettingsFromText.
QByteArray MergeProfile(const QByteArray &working_text, const QByteArray &profile_text);
// Two filters.json texts hold the same filters: equal as JSON values (key order and spacing do not count; the order of the
// filters does). An empty text counts as {"filters": []}; a text that is not JSON equals only the same text.
bool SameFilters(const QByteArray &a, const QByteArray &b);
// Unsaved changes: the working state differs from a profile's files. The profile's keys are compared as text after the settings'
// own writing (plan decision 4), the filters by SameFilters.
bool ProfileDiffers(const Settings &working, const QByteArray &working_filters, const QByteArray &profile_settings,
		    const QByteArray &profile_filters);
// Empty for a good name, else the reason shown under the field, in the spec's order of the rules. existing: the names it must not
// match, capitals not counted.
QString CheckProfileName(const QString &name, const QStringList &existing);
// The name a typed text gives: its leading spaces and tabs taken off (plan decision 6).
QString ProfileNameFromText(const QString &typed);
// Sorted by name, capitals not counted; the same names but for capitals by their exact text.
QStringList SortProfileNames(QStringList names);

// The answer to "Save the changes to profile <name>?". DontSave is also what a caller gets when nothing had to be asked.
enum class ProfileAnswer { Save, DontSave, Cancel };
// The answer to "Replace the current settings and filters with profile <name>?", asked before a load with no profile in use (the
// owner's decision on the final review's I1): SaveAs keeps the working state as a new profile first, then loads.
enum class ProfileReplaceAnswer { SaveAs, Replace, Cancel };

QString ProfileMenuText();   // "&Profile"
QString ProfileStatusTip();
// "&1 <name>" to "&9 <name>", then "<number> <name>"; " *" after an unsaved one; a '&' of the name doubled.
QString ProfileEntryText(int number, const QString &name, bool unsaved);
QString ProfileEntryObjectName(int number); // "profile<number>"
QString NoProfilesText();
QString ProfileSaveText();
QString ProfileSaveAsText();
QString ProfileRenameText();
QString ProfileDeleteText();
// "Yet Another Video Capture Utility - <name>" with " *" when unsaved; without a name the program's name alone.
QString ProfileWindowTitle(const QString &name, bool unsaved);
QString ProfileSaveAsTitle();
QString ProfileRenameTitle();
QString ProfileNameLabel();
QString ProfileQuestionTitle(); // also the notices' title
QString ProfileChangesQuestion(const QString &name);
QString ProfileReplaceQuestion(const QString &name);
QString ProfileDeleteTitle();
QString ProfileDeleteQuestion(const QString &name);
QString ProfileLoadFailedNotice(const QString &name, const QString &reason);
// Plan decision 11's texts.
QString ProfileSaveFailedNotice(const QString &name, const QString &reason);
QString ProfileRenameFailedNotice(const QString &from, const QString &to);
QString ProfileDeleteFailedNotice(const QString &name);
QString ProfileRestartFailedText(const QString &name);
QString ProfileSavedMessage(const QString &name);
QString ProfileRenamedMessage(const QString &name);
QString ProfileDeletedMessage(const QString &name);
QString ProfileNoSavingReason();
QString ProfileNoFiltersReason();
QString ProfileWriteFailedReason();
QString ProfileFiltersTextFailedReason(); // the working filters gave no text (FilterFileText), so nothing is written

} // namespace yavcu
