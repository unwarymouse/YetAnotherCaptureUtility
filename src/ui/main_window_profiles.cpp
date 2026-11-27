// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: File > Profile (plan 25): named sets of the settings and filters in <settings folder>\profiles\<name>.
#include "ui/main_window.h"
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include "core/profile_files.h"
#include "core/profiles.h"
#include "engine/engine.h"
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

bool MainWindow::writeProfile(const QString &name)
{
	QString reason;
	if (!WriteProfile(settings_folder_, name, ProfileText(SettingsText(settings_)),
			  QByteArray::fromStdString(engine_.filtersText()), &reason)) {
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
	if (settings_folder_.isEmpty())
		return;
	const ProfileAnswer answer = profileChangesAnswer();
	if (answer == ProfileAnswer::Cancel || (answer == ProfileAnswer::Save && !writeProfile(settings_.profile)))
		return;
	openProfileNameDialog(ProfileSaveAsTitle(), settings_.profile, ListProfiles(settings_folder_), [this](const QString &name) {
		if (!writeProfile(name))
			return;
		settings_.profile = name;
		scheduleSave(); // [profiles] current
		rebuildProfileMenu();
		updateProfileState();
		feedback(ProfileSavedMessage(name));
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

void MainWindow::chooseProfile(const QString &name)
{
	// Loading a profile is plan 25's Task 4; until then the entries only show the profiles again (the tick goes back).
	Q_UNUSED(name);
	rebuildProfileMenu();
	updateProfileState();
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
