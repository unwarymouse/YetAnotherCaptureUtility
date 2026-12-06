// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: File > Profile (plan 25): named sets of the settings and filters in <settings folder>\profiles\<name>.
#include "ui/main_window.h"
#include <QAction>
#include <QActionGroup>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include "core/profile_files.h"
#include "core/profiles.h"
#include "engine/engine.h"
#include "engine/filter_file.h"
#include "reshade/reshade_filter.h"
#include "ui/filters_window.h"
#include "ui/preview_window.h"
#include "ui/profile_name_dialog.h"

using namespace yavcu;

void MainWindow::setSettingsFolder(const QString &folder)
{
	settings_folder_ = folder;
	// [profiles] current names the profile in use only when its folder holds a yavcu.ini (the spec); the name as it is listed.
	QString current;
	for (const QString &name : ListProfiles(folder))
		if (!settings_.profile.isEmpty() && name.compare(settings_.profile, Qt::CaseInsensitive) == 0)
			current = name;
	if (current != settings_.profile) {
		settings_.profile = current;
		scheduleSave();
	}
	// Plan 24's follow-up (plan decision 13): with no folder used before, a new ReShade filter starts at <program folder>\shaders
	// when it exists. The constructor has given the last folder ([reshade] last_folder) already.
	reshade_program_shaders_.clear();
	const QString shaders = QDir(folder).filePath(QStringLiteral("shaders"));
	if (settings_.reshade_last_folder.isEmpty() && !folder.isEmpty() && QFileInfo(shaders).isDir()) {
		reshade_program_shaders_ = QDir::toNativeSeparators(shaders);
		SetReshadeLastFolder(reshade_program_shaders_.toStdString());
	}
	rebuildProfileMenu();
	updateProfileState();
}

ProfileNameDialog *MainWindow::profileDialogForCheck() const
{
	return profile_dialog_.data();
}

void MainWindow::buildProfileMenu(QMenu *file)
{
	profile_menu_ = file->addMenu(ProfileMenuText());
	profile_menu_->setObjectName(QStringLiteral("profileMenu"));
	profile_menu_->setStatusTip(ProfileStatusTip());
	profile_menu_->menuAction()->setStatusTip(ProfileStatusTip());
	profile_group_ = new QActionGroup(profile_menu_);
	profile_group_->setExclusive(true);
	profile_separator_ = profile_menu_->addSeparator();
	auto add = [this](const QString &text, const char *name, void (MainWindow::*slot)()) {
		QAction *action = profile_menu_->addAction(text);
		action->setObjectName(QString::fromLatin1(name));
		connect(action, &QAction::triggered, this, [this, slot] { postProfileAction([this, slot] { (this->*slot)(); }); });
		return action;
	};
	profile_save_ = add(ProfileSaveText(), "profileSave", &MainWindow::saveProfile);
	profile_save_as_ = add(ProfileSaveAsText(), "profileSaveAs", &MainWindow::saveProfileAs);
	profile_rename_ = add(ProfileRenameText(), "profileRename", &MainWindow::renameProfile);
	profile_delete_ = add(ProfileDeleteText(), "profileDelete", &MainWindow::deleteProfile);
	// The spec: the unsaved check also runs on opening the File menu; the entries are made again then (the submenu is closed).
	connect(file, &QMenu::aboutToShow, this, [this] {
		rebuildProfileMenu();
		updateProfileState();
	});
	rebuildProfileMenu();
}

void MainWindow::rebuildProfileMenu()
{
	if (!profile_menu_)
		return;
	for (QAction *old : profile_entries_) {
		profile_group_->removeAction(old);
		profile_menu_->removeAction(old);
		old->setObjectName(QString()); // a check's findChild must not find it before it is deleted
		old->deleteLater();             // this may run inside the slot of one of them
	}
	profile_entries_.clear();
	const QStringList names = ListProfiles(settings_folder_);
	if (names.isEmpty()) {
		QAction *none = new QAction(NoProfilesText(), profile_menu_);
		none->setObjectName(QStringLiteral("profileNone"));
		none->setEnabled(false);
		profile_menu_->insertAction(profile_separator_, none);
		profile_entries_ << none;
	}
	for (int i = 0; i < names.size(); ++i) {
		const QString name = names[i];
		const bool current = name == settings_.profile;
		QAction *entry = new QAction(ProfileEntryText(i + 1, name, current && profile_unsaved_), profile_menu_);
		entry->setObjectName(ProfileEntryObjectName(i + 1));
		entry->setCheckable(true);
		entry->setChecked(current);
		entry->setData(i + 1);
		entry->setProperty("profileName", name);
		profile_group_->addAction(entry);
		profile_menu_->insertAction(profile_separator_, entry);
		connect(entry, &QAction::triggered, this, [this, name] { postProfileAction([this, name] { chooseProfile(name); }); });
		profile_entries_ << entry;
	}
	const bool folder = !settings_folder_.isEmpty();
	const bool in_use = folder && !settings_.profile.isEmpty();
	profile_save_->setEnabled(folder);
	profile_save_as_->setEnabled(folder);
	profile_rename_->setEnabled(in_use);
	profile_delete_->setEnabled(in_use);
}

void MainWindow::updateProfileState()
{
	const QString in_use = settings_folder_.isEmpty() ? QString() : settings_.profile;
	bool unsaved = false;
	if (!in_use.isEmpty()) {
		ProfileFiles files;
		QString reason;
		unsaved = !ReadProfile(settings_folder_, in_use, &files, &reason) ||
			  ProfileDiffers(settings_, QByteArray::fromStdString(engine_.filtersText()), files.settings, files.filters);
	}
	profile_unsaved_ = unsaved;
	setWindowTitle(ProfileWindowTitle(in_use, unsaved));
	for (QAction *entry : profile_entries_)
		if (entry->isCheckable())
			entry->setText(ProfileEntryText(entry->data().toInt(), entry->property("profileName").toString(),
							entry->isChecked() && unsaved));
}

void MainWindow::postProfileAction(std::function<void()> action)
{
	if (checks_only_) {
		action(); // a check's window opens no box: the questions are answered at once
		return;
	}
	// Posted: a menu action's slot must not start a box's event loop.
	QTimer::singleShot(0, this, [this, action] {
		if (!closing_)
			action();
	});
}

ProfileAnswer MainWindow::profileChangesAnswer()
{
	updateProfileState();
	if (settings_folder_.isEmpty() || settings_.profile.isEmpty() || !profile_unsaved_)
		return ProfileAnswer::DontSave;
	const QString title = ProfileQuestionTitle();
	const QString text = ProfileChangesQuestion(settings_.profile);
	if (checks_only_) {
		profile_questions_for_check_ << QStringLiteral("%1: %2").arg(title, text);
		return profile_answer_for_check_;
	}
	QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
	box.button(QMessageBox::Save)->setText(tr("&Save"));
	box.button(QMessageBox::Discard)->setText(tr("Do&n't Save")); // Qt's own text is "Discard" on Windows
	box.button(QMessageBox::Cancel)->setText(tr("&Cancel"));
	box.setDefaultButton(QMessageBox::Save);
	box.setEscapeButton(QMessageBox::Cancel);
	const int answer = box.exec();
	return answer == QMessageBox::Save ? ProfileAnswer::Save
	       : answer == QMessageBox::Discard ? ProfileAnswer::DontSave
						: ProfileAnswer::Cancel;
}

ProfileReplaceAnswer MainWindow::profileReplaceAnswer(const QString &name)
{
	const QString title = ProfileQuestionTitle();
	const QString text = ProfileReplaceQuestion(name);
	if (checks_only_) {
		profile_questions_for_check_ << QStringLiteral("%1: %2").arg(title, text);
		return profile_replace_answer_for_check_;
	}
	QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, this);
	QPushButton *save_as = box.addButton(tr("Save &As..."), QMessageBox::AcceptRole);
	QPushButton *replace = box.addButton(tr("&Replace"), QMessageBox::DestructiveRole);
	QPushButton *cancel = box.addButton(tr("&Cancel"), QMessageBox::RejectRole);
	box.setDefaultButton(cancel);
	box.setEscapeButton(cancel);
	box.exec();
	const QAbstractButton *clicked = box.clickedButton();
	return clicked == save_as ? ProfileReplaceAnswer::SaveAs
	       : clicked == replace ? ProfileReplaceAnswer::Replace
				    : ProfileReplaceAnswer::Cancel;
}

bool MainWindow::writeProfile(const QString &name)
{
	// The preview's fullscreen state is a profile key, kept in the settings only when the preview stores its window.
	if (preview_)
		preview_->storeWindowForSession();
	const QByteArray filters = QByteArray::fromStdString(engine_.filtersText());
	if (filters.isEmpty()) { // a filter's entry that did not rebuild: an empty filters.json would make the profile unloadable
		noteProfileNotice(ProfileSaveFailedNotice(name, ProfileFiltersTextFailedReason()));
		return false;
	}
	QString reason;
	if (!WriteProfile(settings_folder_, name, ProfileText(SettingsText(settings_)), filters, &reason)) {
		noteProfileNotice(ProfileSaveFailedNotice(name, reason));
		return false;
	}
	return true;
}

void MainWindow::saveProfile()
{
	if (settings_folder_.isEmpty())
		return;
	if (settings_.profile.isEmpty()) {
		saveProfileAs(); // the spec: with no profile in use, Save works as Save As
		return;
	}
	if (writeProfile(settings_.profile))
		feedback(ProfileSavedMessage(settings_.profile));
	updateProfileState();
}

void MainWindow::saveProfileAs()
{
	saveProfileAsThen({});
}

void MainWindow::saveProfileAsThen(std::function<void()> after)
{
	if (settings_folder_.isEmpty())
		return;
	const ProfileAnswer answer = profileChangesAnswer();
	if (answer == ProfileAnswer::Cancel || (answer == ProfileAnswer::Save && !writeProfile(settings_.profile)))
		return;
	openProfileNameDialog(ProfileSaveAsTitle(), settings_.profile, ListProfiles(settings_folder_), [this, after](const QString &name) {
		if (!writeProfile(name))
			return;
		settings_.profile = name;
		scheduleSave(); // [profiles] current
		rebuildProfileMenu();
		updateProfileState();
		feedback(ProfileSavedMessage(name));
		if (after)
			after();
	});
}

void MainWindow::renameProfile()
{
	const QString from = settings_.profile;
	if (settings_folder_.isEmpty() || from.isEmpty())
		return;
	QStringList others = ListProfiles(settings_folder_);
	others.removeAll(from); // plan decision 6: a change of capitals alone is a rename
	openProfileNameDialog(ProfileRenameTitle(), from, others, [this, from](const QString &to) {
		if (to == from)
			return;
		if (!RenameProfile(settings_folder_, from, to)) {
			noteProfileNotice(ProfileRenameFailedNotice(from, to));
			return;
		}
		settings_.profile = to;
		scheduleSave();
		rebuildProfileMenu();
		updateProfileState();
		feedback(ProfileRenamedMessage(to));
	});
}

void MainWindow::deleteProfile()
{
	const QString name = settings_.profile;
	if (settings_folder_.isEmpty() || name.isEmpty())
		return;
	const QString title = ProfileDeleteTitle();
	const QString text = ProfileDeleteQuestion(name);
	bool yes = false;
	if (checks_only_) {
		profile_questions_for_check_ << QStringLiteral("%1: %2").arg(title, text);
		yes = profile_delete_yes_for_check_;
	} else {
		yes = QMessageBox::question(this, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
	}
	if (!yes)
		return;
	if (!DeleteProfile(settings_folder_, name)) {
		noteProfileNotice(ProfileDeleteFailedNotice(name));
		return;
	}
	settings_.profile.clear(); // the working state stays as it is
	scheduleSave();
	rebuildProfileMenu();
	updateProfileState();
	feedback(ProfileDeletedMessage(name));
}

// A profile's entry that is not ticked (plan decision 7): its files first, then the unsaved-changes question, then its filters.json
// and settings over the program's, and the program starts again.
void MainWindow::chooseProfile(const QString &name)
{
	// A load or a Preferred GPU restart already on its way (its close may be waiting in a box): the program starts again once.
	if (profile_loaded_ || restart_requested_ || closing_) {
		rebuildProfileMenu();
		return;
	}
	if (name == settings_.profile) {
		rebuildProfileMenu(); // the tick stays
		return;
	}
	ProfileFiles files;
	QString reason;
	if (!ReadProfile(settings_folder_, name, &files, &reason)) {
		noteProfileNotice(ProfileLoadFailedNotice(name, reason));
		rebuildProfileMenu();
		return;
	}
	if (settings_path_.isEmpty() || filters_path_.isEmpty()) {
		noteProfileNotice(ProfileLoadFailedNotice(name, settings_path_.isEmpty() ? ProfileNoSavingReason() : ProfileNoFiltersReason()));
		rebuildProfileMenu();
		return;
	}
	if (settings_.profile.isEmpty()) {
		// The owner's decision on the final review's I1: with no profile in use the working state is stored nowhere, so a load
		// asks first. Save As... keeps it as a new profile, then this load goes on (posted: the dialog's OK is a slot too).
		const ProfileReplaceAnswer replace = profileReplaceAnswer(name);
		if (replace == ProfileReplaceAnswer::Cancel) {
			rebuildProfileMenu();
			return;
		}
		if (replace == ProfileReplaceAnswer::SaveAs) {
			rebuildProfileMenu();
			if (!restart_requested_ && !closing_)
				saveProfileAsThen([this, name] { postProfileAction([this, name] { chooseProfile(name); }); });
			return;
		}
	} else {
		const ProfileAnswer answer = profileChangesAnswer();
		if (answer == ProfileAnswer::Cancel || (answer == ProfileAnswer::Save && !writeProfile(settings_.profile))) {
			rebuildProfileMenu();
			return;
		}
	}
	// The question's box runs its own event loop: a Preferred GPU restart may have begun in it.
	if (restart_requested_ || closing_) {
		rebuildProfileMenu();
		return;
	}
	// The PC's own state as it is now: the windows' places go into the settings first.
	if (preview_)
		preview_->storeWindowForSession();
	for (FiltersWindow *filters : {video_filters_.data(), audio_filters_.data()})
		if (filters)
			filters->storeGeometry();
	takeReshadeLastFolder(); // this writes the settings itself, past the save that takes it
	Settings working = settings_;
	working.window_geometry = fullscreen_state_.geometryToSave(*this);
	Settings loaded = SettingsFromText(MergeProfile(SettingsText(working), files.settings));
	loaded.profile = name;
	const QByteArray filters = files.filters.isEmpty() ? QByteArray::fromStdString(FilterFileText({})) : files.filters;
	if (!WriteFileAtomically(filters_path_, filters) || !SaveSettings(settings_path_, loaded)) {
		filters_dirty_ = true; // the working filters go back into filters.json at the next save, which is made now
		scheduleSave();
		noteProfileNotice(ProfileLoadFailedNotice(name, ProfileWriteFailedReason()));
		rebuildProfileMenu();
		return;
	}
	// From here on the files are the profile's: saveNow and the close-time save write nothing, and no question is asked.
	profile_loaded_ = true;
	save_timer_.stop();
	stopRecordingForRestart(); // plan 27: a recording ends with its message before the program starts again
	if (checks_only_) {
		++restart_requests_for_check_; // a check never restarts or closes anything: it reads the files
		return;
	}
	restart_requested_ = true;
	restart_failure_text_ = ProfileRestartFailedText(name);
	close(); // main starts the program again once the engine has stopped and the instance lock is released (plan 23)
}

void MainWindow::openProfileNameDialog(const QString &title, const QString &name, const QStringList &existing,
				       std::function<void(const QString &)> on_ok)
{
	if (profile_dialog_)
		profile_dialog_->close();
	ProfileNameDialog *dialog = new ProfileNameDialog(title, name, existing, this);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	profile_dialog_ = dialog;
	connect(dialog, &QDialog::accepted, this, [dialog, on_ok] { on_ok(dialog->name()); });
	if (checks_only_) {
		dialog->setRecordWarningsForCheck(true); // a refused name's box is recorded, never opened
		// Not modal and never activated: the check fills it and presses OK or Cancel itself.
		dialog->setAttribute(Qt::WA_ShowWithoutActivating);
		dialog->show();
		return;
	}
	dialog->open(); // window-modal; the keyboard focus is in the name field
}

void MainWindow::noteProfileNotice(const QString &text)
{
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	profile_notices_pending_ << text;
	queueOlderNotices();
}
