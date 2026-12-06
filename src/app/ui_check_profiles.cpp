// SPDX-License-Identifier: GPL-2.0-or-later
// The ui check's File > Profile section (plan 25). Its windows work in <the check's folder>\profiles-check only; a check's window
// answers the questions with the answers the check sets, its dialog is filled and closed by the check, and a load only counts the
// restart.
#include <QAction>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <cstdint>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/filter_rules.h"
#include "core/profile_files.h"
#include "core/profiles.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "reshade/reshade_filter.h"
#include "ui/main_window.h"
#include "ui/profile_name_dialog.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {
namespace {

const QString kProgram = QStringLiteral("Yet Another Video Capture Utility");

QAction *Find(const MainWindow &window, const QString &object_name)
{
	return window.findChild<QAction *>(object_name);
}

// The menu bar's first menu.
QMenu *FileMenu(MainWindow &window)
{
	const QList<QAction *> actions = window.menuBar()->actions();
	return actions.isEmpty() ? nullptr : actions.first()->menu();
}

QMenu *ProfileMenu(MainWindow &window)
{
	return window.findChild<QMenu *>(QStringLiteral("profileMenu"));
}

// The texts of the entries before the submenu's first separator.
QStringList ProfileEntries(const QMenu &menu)
{
	QStringList texts;
	for (const QAction *action : menu.actions()) {
		if (action->isSeparator())
			break;
		texts << action->text();
	}
	return texts;
}

// The profile entries that are ticked (their texts).
QStringList Ticked(const QMenu &menu)
{
	QStringList texts;
	for (const QAction *action : menu.actions()) {
		if (action->isSeparator())
			break;
		if (action->isChecked())
			texts << action->text();
	}
	return texts;
}

// Sets the field's text and clicks OK; true when the dialog is still visible 50 ms later.
bool Fill(ProfileNameDialog *dialog, const QString &text)
{
	if (!dialog)
		return false;
	QPointer<ProfileNameDialog> guard(dialog);
	dialog->nameEdit()->setText(text);
	dialog->okButton()->click();
	RunFor(50);
	return guard && guard->isVisible();
}

QPushButton *CancelButton(ProfileNameDialog *dialog)
{
	QDialogButtonBox *buttons = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
	return buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
}

QByteArray Bytes(const QString &path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return QByteArray();
	return file.readAll();
}

QString ProfileFile(const QString &sub, const QString &name, const char *file)
{
	return QDir(ProfilesFolder(sub)).filePath(name + QStringLiteral("/") + QString::fromLatin1(file));
}

// The PC's own keys found in a settings text (section and key lines only; the header's comments do not count).
QStringList PcKeysIn(const QByteArray &text)
{
	QStringList found;
	for (const QString &raw : QString::fromUtf8(text).split(QLatin1Char('\n'))) {
		const QString line = raw.trimmed();
		if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('#')))
			continue;
		if (line.startsWith(QLatin1Char('['))) {
			if (line.compare(QStringLiteral("[profiles]"), Qt::CaseInsensitive) == 0)
				found << line;
			continue;
		}
		const int equals = line.indexOf(QLatin1Char('='));
		if (equals < 0)
			continue;
		const QString key = line.left(equals).trimmed();
		static const QStringList pc = {QStringLiteral("window_geometry"), QStringLiteral("initialized"),
					       QStringLiteral("crashed"), QStringLiteral("off"), QStringLiteral("last_folder"),
					       QStringLiteral("video_window_geometry"), QStringLiteral("audio_window_geometry")};
		if (pc.contains(key, Qt::CaseInsensitive) || key.endsWith(QStringLiteral("_notice_shown"), Qt::CaseInsensitive))
			found << key;
	}
	return found;
}

bool HasLine(const QByteArray &text, const QByteArray &line)
{
	for (const QByteArray &raw : text.split('\n'))
		if (raw.trimmed() == line)
			return true;
	return false;
}

// The profile entry named name (its "profileName"), or null.
QAction *Entry(const QMenu &menu, const QString &name)
{
	for (QAction *action : menu.actions()) {
		if (action->isSeparator())
			break;
		if (action->property("profileName").toString() == name)
			return action;
	}
	return nullptr;
}

// The names of the ticked profile entries.
QStringList TickedNames(const QMenu &menu)
{
	QStringList names;
	for (const QAction *action : menu.actions()) {
		if (action->isSeparator())
			break;
		if (action->isChecked())
			names << action->property("profileName").toString();
	}
	return names;
}

bool WriteBytes(const QString &path, const QByteArray &bytes, bool append = false)
{
	QFile file(path);
	return file.open(append ? QIODevice::Append : (QIODevice::WriteOnly | QIODevice::Truncate)) && file.write(bytes) == bytes.size();
}

// The engine's filters as a new start of the program sets them up: none, then those of the filters.json at path.
void LoadFiltersAsAtStart(Engine &engine, const QString &path)
{
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
		for (const FilterRow &row : engine.filters(kind))
			engine.removeFilter(row.id);
	FilterSetup setup;
	setup.file_path = path.toStdString();
	bool kept = false;
	engine.loadFilters(setup, &kept);
}

QString Title(const QString &name, bool unsaved)
{
	return name.isEmpty() ? kProgram : kProgram + QStringLiteral(" - ") + name + (unsaved ? QStringLiteral(" *") : QString());
}

} // namespace

void CheckProfiles(Engine &engine, const Settings &settings, const QString &folder)
{
	QElapsedTimer clock;
	clock.start();
	const QString sub = QDir(folder).filePath(QStringLiteral("profiles-check"));
	QDir().mkpath(sub);
	Settings with = settings;
	with.window_geometry.clear();
	// The PC's own values: none may reach a profile.
	with.framegen_vsync_notice_shown = true;
	with.plugins.off = {QStringLiteral("yavcu-check-off")};
	with.filters.video_window_geometry = QByteArray("yavcu-check");
	const QString ps5_ini = ProfileFile(sub, QStringLiteral("PS5"), "yavcu.ini");
	const QString ps5_filters = ProfileFile(sub, QStringLiteral("PS5"), "filters.json");
	{
		MainWindow w1(engine, with, QDir(sub).filePath(QStringLiteral("yavcu.ini")), sub, true, true);
		w1.setFiltersFile(QDir(sub).filePath(QStringLiteral("filters.json")));
		w1.setSettingsFolder(sub);
		w1.show();
		RunFor(500);

		// 1. The place.
		QMenu *file = FileMenu(w1);
		QMenu *menu = ProfileMenu(w1);
		QAction *save = Find(w1, QStringLiteral("profileSave"));
		QAction *save_as = Find(w1, QStringLiteral("profileSaveAs"));
		QAction *rename = Find(w1, QStringLiteral("profileRename"));
		QAction *remove = Find(w1, QStringLiteral("profileDelete"));
		if (!file || !menu || !save || !save_as || !rename || !remove) {
			Check(false, "File > Profile and its entries exist");
			return;
		}
		const QList<QAction *> file_actions = file->actions();
		const QList<QAction *> actions = menu->actions();
		QAction *none = Find(w1, QStringLiteral("profileNone"));
		Line(QStringLiteral("File > Profile: title %1, entries %2, status tip \"%3\"")
			     .arg(menu->title(), ProfileEntries(*menu).join(QStringLiteral(", ")), menu->menuAction()->statusTip()));
		Check(file_actions.size() == 7 && file_actions[0]->objectName() == QStringLiteral("captureSource") &&
			      file_actions[1]->objectName() == QStringLiteral("record") &&
			      file_actions[2]->objectName() == QStringLiteral("recordSettings") &&
			      file_actions[3]->objectName() == QStringLiteral("settings") && file_actions[4] == menu->menuAction() &&
			      file_actions[5]->isSeparator() && file_actions[6]->text() == QStringLiteral("E&xit") &&
			      menu->title() == QStringLiteral("&Profile") &&
			      menu->statusTip() ==
				      QStringLiteral("Named sets of all the settings and filters. Loading a profile starts the program again.") &&
			      menu->menuAction()->statusTip() == menu->statusTip() && actions.size() == 6 && actions[0] == none &&
			      none->text() == QStringLiteral("No profiles") && !none->isEnabled() && actions[1]->isSeparator() &&
			      actions[2] == save && save->text() == QStringLiteral("&Save") && actions[3] == save_as &&
			      save_as->text() == QStringLiteral("Save &As...") && actions[4] == rename &&
			      rename->text() == QStringLiteral("&Rename...") && actions[5] == remove &&
			      remove->text() == QStringLiteral("&Delete...") && save->isEnabled() && save_as->isEnabled() &&
			      !rename->isEnabled() && !remove->isEnabled() && w1.windowTitle() == kProgram,
		      "File > Profile sits after Settings... with its texts, object names and status tip, and with no profile Rename and "
		      "Delete are disabled");
		QStringList keys;
		Check(UniqueKeys(QStringList{save->text(), save_as->text(), rename->text(), remove->text()}, &keys),
		      "File > Profile's Save, Save As..., Rename... and Delete... have an access key each, none shared");
		Line(QStringLiteral("File > Profile access keys: %1").arg(keys.join(QStringLiteral(", "))));

		// 2. Save As with bad names.
		save_as->trigger();
		RunFor(50);
		QPointer<ProfileNameDialog> dialog = w1.profileDialogForCheck();
		QLineEdit *field = dialog ? dialog->nameEdit() : nullptr;
		bool labelled = false;
		if (dialog)
			for (const QLabel *label : dialog->findChildren<QLabel *>())
				labelled = labelled || (label->buddy() == field && label->text() == QStringLiteral("Profile &name:"));
		Check(dialog && dialog->isVisible() && !dialog->isModal() && dialog->windowTitle() == QStringLiteral("Save Profile As") &&
			      field && field->objectName() == QStringLiteral("profileName") && field->text().isEmpty() && labelled &&
			      field->accessibleName() == QStringLiteral("Profile name") && dialog->okButton() && CancelButton(dialog),
		      "the Save As dialog has its title, its labelled field (access key N, accessible name Profile name) and OK and Cancel");
		if (!dialog || !field) {
			w1.close();
			return;
		}
		for (const QString &bad : {QString(), QStringLiteral("a/b"), QStringLiteral("a|b"), QStringLiteral("con"),
					   QStringLiteral("com1.txt"), QStringLiteral("PS5."), QStringLiteral("PS5 ")}) {
			const QString reason = CheckProfileName(bad, {});
			const int warnings_before = dialog ? dialog->warningsForCheck().size() : 0;
			const bool open = Fill(dialog, bad);
			const QStringList warnings = dialog ? dialog->warningsForCheck() : QStringList();
			const bool warned = warnings.size() == warnings_before + 1 &&
					    warnings.last() == QStringLiteral("Save Profile As: ") + reason;
			const bool focus_back = dialog && dialog->focusWidget() == field && field->selectedText() == field->text();
			Check(open && dialog && !reason.isEmpty() && dialog->reasonLabel()->text() == reason &&
				      dialog->reasonLabel()->isVisible() && field->accessibleDescription() == reason && warned && focus_back,
			      QStringLiteral("Save As with \"%1\" stays open, gives the reason \"%2\" in a warning titled Save Profile As and as "
					     "the field's accessible description, and puts the focus back in the field with its text selected")
				      .arg(bad, reason));
		}
		const bool still_open = Fill(dialog, QStringLiteral("PS5"));
		RunFor(100);
		QAction *first = Find(w1, QStringLiteral("profile1"));
		const QByteArray saved_ini = Bytes(ps5_ini);
		const QStringList pc_keys = PcKeysIn(saved_ini);
		Line(QStringLiteral("after Save As PS5: entries %1, title \"%2\", PC keys in the profile: %3")
			     .arg(ProfileEntries(*menu).join(QStringLiteral(", ")), w1.windowTitle(),
				  pc_keys.isEmpty() ? QStringLiteral("none") : pc_keys.join(QStringLiteral(", "))));
		Check(!still_open && !w1.profileDialogForCheck() && QFile::exists(ps5_ini) && QFile::exists(ps5_filters) && first &&
			      first->text() == QStringLiteral("&1 PS5") && first->isChecked() &&
			      w1.settings().profile == QStringLiteral("PS5") && w1.windowTitle() == Title(QStringLiteral("PS5"), false) &&
			      rename->isEnabled() && remove->isEnabled() && pc_keys.isEmpty() && saved_ini.contains("\ncrop_top="),
		      "a good name saves the profile, ticks it and names it in the title, and its yavcu.ini holds none of the PC's keys");

		// 3. A clash and Cancel.
		save_as->trigger();
		RunFor(50);
		dialog = w1.profileDialogForCheck();
		field = dialog ? dialog->nameEdit() : nullptr;
		const QString clash = QStringLiteral("A profile named ps5 already exists.");
		const bool start_ps5 = field && field->text() == QStringLiteral("PS5");
		const bool clash_open = Fill(dialog, QStringLiteral("ps5"));
		const bool clash_reason = dialog && dialog->reasonLabel()->text() == clash && field->accessibleDescription() == clash &&
					  dialog->warningsForCheck() == QStringList{QStringLiteral("Save Profile As: ") + clash} &&
					  dialog->focusWidget() == field && field->selectedText() == field->text();
		if (QPushButton *cancel = CancelButton(dialog))
			cancel->click();
		RunFor(100);
		Check(start_ps5 && clash_open && clash_reason && !w1.profileDialogForCheck() && ListProfiles(sub) == QStringList{QStringLiteral("PS5")},
		      "a name that differs only in capitals is refused, and Cancel saves nothing");

		// 4. The unsaved mark.
		w1.applyCropForCheck({0, 16, 0, 0});
		w1.saveNowForCheck();
		first = Find(w1, QStringLiteral("profile1"));
		Line(QStringLiteral("after a crop change: title \"%1\", entry \"%2\"").arg(w1.windowTitle(), first ? first->text() : QString()));
		Check(w1.windowTitle().endsWith(QStringLiteral(" - PS5 *")) && first && first->text() == QStringLiteral("&1 PS5 *") &&
			      w1.profileUnsaved(),
		      "a settings change gives \" *\" in the entry and the title");
		save->trigger();
		RunFor(50);
		Check(w1.profileQuestionsForCheck().isEmpty() && w1.windowTitle() == Title(QStringLiteral("PS5"), false) &&
			      !w1.profileUnsaved() && HasLine(Bytes(ps5_ini), "crop_top=16"),
		      "Save writes the profile in use and clears the mark");
		const uint64_t color = engine.addFilter(FilterKind::Video, "color_filter_v2");
		w1.filtersChangedForCheck();
		w1.saveNowForCheck();
		Check(color != 0 && w1.windowTitle() == Title(QStringLiteral("PS5"), true) && w1.profileUnsaved(),
		      "a filter change gives the mark");
		save->trigger();
		RunFor(50);
		Check(w1.windowTitle() == Title(QStringLiteral("PS5"), false) && !w1.profileUnsaved() &&
			      Bytes(ps5_filters).contains("\"Color Correction\""),
		      "Save clears the mark and the profile's filters.json holds the filter");
		w1.applyCropForCheck({0, 8, 0, 0});
		emit FileMenu(w1)->aboutToShow();
		first = Find(w1, QStringLiteral("profile1"));
		Check(w1.windowTitle() == Title(QStringLiteral("PS5"), true) && first && first->text() == QStringLiteral("&1 PS5 *"),
		      "opening the File menu finds an unsaved change");
		w1.applyCropForCheck({0, 16, 0, 0});
		save->trigger();
		RunFor(50);
		Check(w1.windowTitle() == Title(QStringLiteral("PS5"), false), "Save after the File menu's change clears the mark");

		// 5. Save As with unsaved changes.
		w1.applyCropForCheck({0, 8, 0, 0});
		w1.setProfileAnswerForCheck(ProfileAnswer::Save);
		save_as->trigger();
		RunFor(50);
		dialog = w1.profileDialogForCheck();
		const QStringList asked = w1.profileQuestionsForCheck();
		const bool asked_save = !asked.isEmpty() && asked.last() == QStringLiteral("Profile: Save the changes to profile PS5?");
		const bool ps5_saved = HasLine(Bytes(ps5_ini), "crop_top=8");
		const bool starts_ps5 = dialog && dialog->nameEdit()->text() == QStringLiteral("PS5");
		const bool switch_open = Fill(dialog, QStringLiteral("Switch"));
		RunFor(100);
		QAction *second = Find(w1, QStringLiteral("profile2"));
		const QString switch_ini = ProfileFile(sub, QStringLiteral("Switch"), "yavcu.ini");
		const QString switch_filters = ProfileFile(sub, QStringLiteral("Switch"), "filters.json");
		Check(asked_save && ps5_saved && starts_ps5 && !switch_open && second && second->text() == QStringLiteral("&2 Switch") &&
			      second->isChecked() && w1.windowTitle() == Title(QStringLiteral("Switch"), false) &&
			      !Bytes(switch_ini).isEmpty() && Bytes(switch_ini) == Bytes(ps5_ini),
		      "Save As with unsaved changes asks first, Save writes the profile in use, and the new profile gets the same state");
		w1.applyCropForCheck({0, 24, 0, 0});
		engine.removeFilter(color);
		w1.filtersChangedForCheck();
		save->trigger();
		RunFor(50);
		Check(HasLine(Bytes(switch_ini), "crop_top=24") && !Bytes(switch_filters).contains("\"Color Correction\"") &&
			      !w1.profileUnsaved(),
		      "Switch saved with its own crop and no filter");
		w1.setProfileAnswerForCheck(ProfileAnswer::Cancel);

		// 6. Rename.
		rename->trigger();
		RunFor(50);
		dialog = w1.profileDialogForCheck();
		field = dialog ? dialog->nameEdit() : nullptr;
		const bool rename_title = dialog && dialog->windowTitle() == QStringLiteral("Rename Profile") && field &&
					  field->text() == QStringLiteral("Switch");
		const QString taken = QStringLiteral("A profile named PS5 already exists.");
		const bool taken_open = Fill(dialog, QStringLiteral("PS5"));
		const bool taken_reason = dialog && dialog->reasonLabel()->text() == taken && field->accessibleDescription() == taken &&
					  dialog->warningsForCheck() == QStringList{QStringLiteral("Rename Profile: ") + taken} &&
					  dialog->focusWidget() == field && field->selectedText() == field->text();
		const bool renamed_open = Fill(dialog, QStringLiteral("Switch 2"));
		RunFor(100);
		second = Find(w1, QStringLiteral("profile2"));
		Check(rename_title && taken_open && taken_reason && !renamed_open &&
			      !QDir(QDir(ProfilesFolder(sub)).filePath(QStringLiteral("Switch"))).exists() &&
			      QFile::exists(ProfileFile(sub, QStringLiteral("Switch 2"), "yavcu.ini")) && second &&
			      second->text() == QStringLiteral("&2 Switch 2") && second->isChecked() &&
			      w1.settings().profile == QStringLiteral("Switch 2") && w1.windowTitle() == Title(QStringLiteral("Switch 2"), false),
		      "Rename renames the folder and keeps the profile in use");

		// 7. Delete.
		const int questions_before_spare = w1.profileQuestionsForCheck().size();
		save_as->trigger();
		RunFor(50);
		const bool spare_open = Fill(w1.profileDialogForCheck(), QStringLiteral("Spare"));
		RunFor(100);
		const QString spare_folder = QDir(ProfilesFolder(sub)).filePath(QStringLiteral("Spare"));
		Check(!spare_open && w1.profileQuestionsForCheck().size() == questions_before_spare &&
			      Ticked(*menu) == QStringList{QStringLiteral("&2 Spare")} && w1.settings().profile == QStringLiteral("Spare"),
		      "Save As Spare with no unsaved change asks nothing and ticks Spare");
		w1.setProfileDeleteAnswerForCheck(false);
		remove->trigger();
		RunFor(50);
		const QStringList delete_asked = w1.profileQuestionsForCheck();
		Check(!delete_asked.isEmpty() &&
			      delete_asked.last() ==
				      QStringLiteral("Delete Profile: Delete the profile Spare? Its saved settings and filters are removed.") &&
			      QDir(spare_folder).exists() && w1.settings().profile == QStringLiteral("Spare"),
		      "Delete answered No keeps the profile");
		w1.setProfileDeleteAnswerForCheck(true);
		remove->trigger();
		RunFor(50);
		Line(QStringLiteral("after Delete: entries %1, title \"%2\"")
			     .arg(ProfileEntries(*menu).join(QStringLiteral(", ")), w1.windowTitle()));
		Check(!QDir(spare_folder).exists() && Ticked(*menu).isEmpty() && w1.settings().profile.isEmpty() &&
			      w1.windowTitle() == kProgram && !rename->isEnabled() && !remove->isEnabled() &&
			      ProfileEntries(*menu) == QStringList({QStringLiteral("&1 PS5"), QStringLiteral("&2 Switch 2")}),
		      "Delete answered Yes removes the folder and leaves no profile in use");
		w1.setProfileDeleteAnswerForCheck(false);
		save_as->trigger();
		RunFor(50);
		const bool spare_again_open = Fill(w1.profileDialogForCheck(), QStringLiteral("Spare"));
		RunFor(100);
		w1.saveNowForCheck();
		const QString ini = QDir(sub).filePath(QStringLiteral("yavcu.ini"));
		const QString filters_json = QDir(sub).filePath(QStringLiteral("filters.json"));
		const QString spare_ini = ProfileFile(sub, QStringLiteral("Spare"), "yavcu.ini");
		const QString spare_filters = ProfileFile(sub, QStringLiteral("Spare"), "filters.json");
		const QString switch2_ini = ProfileFile(sub, QStringLiteral("Switch 2"), "yavcu.ini");
		const QString switch2_filters = ProfileFile(sub, QStringLiteral("Switch 2"), "filters.json");

		// 8. Loading. A profile that cannot be loaded.
		const QString broken_folder = QDir(ProfilesFolder(sub)).filePath(QStringLiteral("Broken"));
		QDir().mkpath(broken_folder);
		const bool broken_written = WriteBytes(QDir(broken_folder).filePath(QStringLiteral("yavcu.ini")), "[video]\ncrop_top=4\n") &&
					    WriteBytes(QDir(broken_folder).filePath(QStringLiteral("filters.json")), "not json");
		emit FileMenu(w1)->aboutToShow();
		const QStringList with_broken = ProfileEntries(*menu);
		Line(QStringLiteral("with Broken: entries %1").arg(with_broken.join(QStringLiteral(", "))));
		const QByteArray filters_before_broken = Bytes(filters_json);
		const int questions_before_broken = w1.profileQuestionsForCheck().size();
		const int notices_before_broken = w1.noticesForCheck().size();
		if (QAction *broken = Entry(*menu, QStringLiteral("Broken")))
			broken->trigger();
		RunFor(50);
		const QStringList broken_notices = w1.noticesForCheck();
		Check(broken_written &&
			      with_broken == QStringList({QStringLiteral("&1 Broken"), QStringLiteral("&2 PS5"), QStringLiteral("&3 Spare"),
							  QStringLiteral("&4 Switch 2")}) &&
			      broken_notices.size() == notices_before_broken + 1 &&
			      broken_notices.last() ==
				      QStringLiteral("The profile Broken could not be loaded: its filters.json is not a list of filters.") &&
			      w1.profileQuestionsForCheck().size() == questions_before_broken && w1.restartRequestsForCheck() == 0 &&
			      !QFile::exists(ini) && Bytes(filters_json) == filters_before_broken &&
			      TickedNames(*menu) == QStringList{QStringLiteral("Spare")} && w1.settings().profile == QStringLiteral("Spare"),
		      "a profile whose files cannot be read gives its notice and changes nothing");
		QDir(broken_folder).removeRecursively();
		emit FileMenu(w1)->aboutToShow();

		// 8b. Unsaved changes answered Cancel.
		const QByteArray spare_ini_before = Bytes(spare_ini);
		const QByteArray spare_filters_before = Bytes(spare_filters);
		w1.applyCropForCheck({0, 4, 0, 0});
		w1.saveNowForCheck();
		const bool spare_unsaved = w1.profileUnsaved();
		w1.setProfileAnswerForCheck(ProfileAnswer::Cancel);
		const int questions_before_cancel = w1.profileQuestionsForCheck().size();
		if (QAction *entry = Entry(*menu, QStringLiteral("Switch 2")))
			entry->trigger();
		RunFor(50);
		const QStringList cancel_asked = w1.profileQuestionsForCheck();
		Check(spare_unsaved && cancel_asked.size() == questions_before_cancel + 1 &&
			      cancel_asked.last() == QStringLiteral("Profile: Save the changes to profile Spare?") &&
			      w1.restartRequestsForCheck() == 0 && !QFile::exists(ini) &&
			      TickedNames(*menu) == QStringList{QStringLiteral("Spare")} && w1.settings().profile == QStringLiteral("Spare"),
		      "loading with unsaved changes answered Cancel changes nothing");

		// 8c. The Switch profile edited by hand to hold PC lines.
		const bool edited = WriteBytes(switch2_ini,
					       "\n[view]\nwindow_geometry=AAAA\n[plugins]\noff=other\n[framegen]\nvsync_notice_shown=false\n"
					       "[reshade]\nlast_folder=Q:\\elsewhere\n",
					       true);

		// 8d. Don't Save.
		w1.setProfileAnswerForCheck(ProfileAnswer::DontSave);
		if (QAction *entry = Entry(*menu, QStringLiteral("Switch 2")))
			entry->trigger();
		RunFor(50);
		const QStringList dont_save_asked = w1.profileQuestionsForCheck();
		Check(edited && dont_save_asked.size() == cancel_asked.size() + 1 &&
			      dont_save_asked.last() == QStringLiteral("Profile: Save the changes to profile Spare?") &&
			      w1.restartRequestsForCheck() == 1 && w1.isVisible(),
		      "the load counts the restart and restarts nothing (the check-only switch)");
		const QByteArray loaded_filters = Bytes(filters_json);
		const QByteArray loaded_ini = Bytes(ini);
		Check(!loaded_filters.isEmpty() && loaded_filters == Bytes(switch2_filters),
		      "the profile's filters.json is written over the program's");
		Settings loaded;
		const LoadResult load_result = LoadSettings(ini, &loaded);
		Line(QStringLiteral("after loading Switch 2: crop_top %1, profile \"%2\"").arg(loaded.crop_top).arg(loaded.profile));
		Check(load_result == LoadResult::Loaded && loaded.crop_top == 24 && loaded.profile == QStringLiteral("Switch 2"),
		      "the profile's settings are written and it is the profile in use");
		Check(!loaded.window_geometry.isEmpty() && loaded.window_geometry == w1.saveGeometry() &&
			      loaded.framegen_vsync_notice_shown && loaded.plugins.off == QStringList{QStringLiteral("yavcu-check-off")} &&
			      loaded.filters.video_window_geometry == QByteArray("yavcu-check") &&
			      loaded.reshade_last_folder == w1.settings().reshade_last_folder,
		      "the window positions and the other PC keys are kept");
		Check(Bytes(spare_ini) == spare_ini_before && Bytes(spare_filters) == spare_filters_before,
		      "Don't Save leaves the profile in use before the load unchanged");

		// 8e. Nothing more is written (a test-pattern window writes filters.json, so the filters show it).
		const uint64_t extra = engine.addFilter(FilterKind::Video, "color_filter_v2");
		w1.filtersChangedForCheck();
		w1.saveNowForCheck();
		Check(extra != 0 && Bytes(filters_json) == loaded_filters && Bytes(ini) == loaded_ini,
		      "after a load the window writes nothing more");
		engine.removeFilter(extra);
		const int questions_before_close = w1.profileQuestionsForCheck().size();
		w1.close();
		RunFor(200);
		Check(!w1.isVisible() && w1.profileQuestionsForCheck().size() == questions_before_close &&
			      Bytes(filters_json) == loaded_filters && Bytes(ini) == loaded_ini,
		      "after a load the window closes without a question and writes nothing at the close");
		Check(!spare_again_open && QDir(spare_folder).exists() && w1.profileQuestionsForCheck().size() == questions_before_close &&
			      !w1.isVisible(),
		      "Spare saved again is the profile in use, and the window closes without a question");
	}

	// 9. After the restart (as far as a check can go without one): the engine's filters set up from the written filters.json and a
	// window with the written yavcu.ini, as a new start would have them.
	{
		const QString ini = QDir(sub).filePath(QStringLiteral("yavcu.ini"));
		const QString switch2_filters = ProfileFile(sub, QStringLiteral("Switch 2"), "filters.json");
		Settings restarted;
		LoadSettings(ini, &restarted);
		LoadFiltersAsAtStart(engine, QDir(sub).filePath(QStringLiteral("filters.json")));
		{
			MainWindow w5(engine, restarted, ini, sub, true, true);
			w5.setFiltersFile(QDir(sub).filePath(QStringLiteral("filters.json")));
			w5.setSettingsFolder(sub);
			w5.show();
			RunFor(500);
			QMenu *menu = ProfileMenu(w5);
			Line(QStringLiteral("a window started as after the load: title \"%1\"").arg(w5.windowTitle()));
			Check(menu && TickedNames(*menu) == QStringList{QStringLiteral("Switch 2")} &&
				      w5.windowTitle() == Title(QStringLiteral("Switch 2"), false) && !w5.profileUnsaved(),
			      "after loading, the state compared with the profile reads as unchanged (the settings)");
			// The profile with a filter of the program's own saving, for the filters' side.
			const uint64_t color = engine.addFilter(FilterKind::Video, "color_filter_v2");
			const uint64_t gain = engine.addFilter(FilterKind::Audio, "gain_filter");
			w5.filtersChangedForCheck();
			if (QAction *save = Find(w5, QStringLiteral("profileSave")))
				save->trigger();
			RunFor(50);
			Check(color != 0 && gain != 0 && !w5.profileUnsaved() && Bytes(switch2_filters).contains("\"Color Correction\""),
			      "the profile in use saved with a video and an audio filter");
			w5.setProfileAnswerForCheck(ProfileAnswer::DontSave);
			w5.close();
			RunFor(200);
		}
		LoadFiltersAsAtStart(engine, switch2_filters);
		{
			MainWindow w6(engine, restarted, ini, sub, true, true);
			w6.setFiltersFile(QDir(sub).filePath(QStringLiteral("filters.json")));
			w6.setSettingsFolder(sub);
			w6.show();
			RunFor(500);
			const size_t set_up = engine.filters(FilterKind::Video).size() + engine.filters(FilterKind::Audio).size();
			Line(QStringLiteral("a window started with the profile's filters: %1 filters, title \"%2\"")
				     .arg(set_up)
				     .arg(w6.windowTitle()));
			Check(set_up == 2 && w6.windowTitle() == Title(QStringLiteral("Switch 2"), false) && !w6.profileUnsaved(),
			      "after loading, the state compared with the profile reads as unchanged (the filters as libobs sets them up)");
			w6.setProfileAnswerForCheck(ProfileAnswer::DontSave);
			w6.close();
			RunFor(200);
		}
		for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
			for (const FilterRow &row : engine.filters(kind))
				engine.removeFilter(row.id);
	}

	// 10. The closing question.
	const QByteArray ps5_ini_before = Bytes(ps5_ini);
	const QByteArray ps5_filters_before = Bytes(ps5_filters);
	auto make = [&](MainWindow &window) {
		window.setFiltersFile(QDir(sub).filePath(QStringLiteral("filters.json")));
		window.setSettingsFolder(sub);
		window.show();
		RunFor(500);
	};
	Settings at_ps5 = with;
	at_ps5.profile = QStringLiteral("PS5");
	at_ps5.crop_top = 0;
	{
		MainWindow w2(engine, at_ps5, QDir(sub).filePath(QStringLiteral("yavcu.ini")), sub, true, true);
		make(w2);
		QAction *first = Find(w2, QStringLiteral("profile1"));
		Line(QStringLiteral("a window started with PS5: title \"%1\"").arg(w2.windowTitle()));
		Check(first && first->isChecked() && w2.windowTitle() == Title(QStringLiteral("PS5"), true) && w2.profileUnsaved(),
		      "a window started with a profile ticks it, and a state that is not the profile's is marked unsaved");
		w2.setProfileAnswerForCheck(ProfileAnswer::Cancel);
		w2.close();
		RunFor(200);
		Check(w2.isVisible() &&
			      w2.profileQuestionsForCheck() == QStringList{QStringLiteral("Profile: Save the changes to profile PS5?")},
		      "the closing question answered Cancel keeps the window open");
		w2.setProfileAnswerForCheck(ProfileAnswer::DontSave);
		w2.close();
		RunFor(200);
		Check(!w2.isVisible() && Bytes(ps5_ini) == ps5_ini_before && Bytes(ps5_filters) == ps5_filters_before,
		      "Don't Save closes and leaves the profile unchanged");
	}
	{
		MainWindow w3(engine, at_ps5, QDir(sub).filePath(QStringLiteral("yavcu.ini")), sub, true, true);
		make(w3);
		w3.setProfileAnswerForCheck(ProfileAnswer::Save);
		w3.close();
		RunFor(200);
		Check(!w3.isVisible() && w3.profileQuestionsForCheck().size() == 1 && HasLine(Bytes(ps5_ini), "crop_top=0"),
		      "Save saves the profile and closes");
	}
	{
		Settings gone = with;
		gone.profile = QStringLiteral("Gone");
		MainWindow w4(engine, gone, QDir(sub).filePath(QStringLiteral("yavcu.ini")), sub, true, true);
		make(w4);
		QMenu *menu = ProfileMenu(w4);
		Check(menu && Ticked(*menu).isEmpty() && w4.settings().profile.isEmpty() && w4.windowTitle() == kProgram,
		      "a profile named in the settings that no longer exists is no profile in use");
		w4.close();
		RunFor(200);
		Check(!w4.isVisible() && w4.profileQuestionsForCheck().isEmpty(), "a window with no profile in use closes without a question");
	}

	// 10a. Loading with no profile in use asks first (the owner's decision on the final review's I1): Cancel changes nothing,
	// Replace loads, and Save As keeps the working state as a new profile, then loads.
	{
		const QString ini = QDir(sub).filePath(QStringLiteral("yavcu.ini"));
		const QString filters_json = QDir(sub).filePath(QStringLiteral("filters.json"));
		const QString replace_question = QStringLiteral("Profile: Replace the current settings and filters with profile PS5?");
		QFile::remove(ini);
		QFile::remove(filters_json);
		Settings no_profile = with;
		no_profile.crop_top = 12;
		no_profile.profile.clear();
		{
			MainWindow w8(engine, no_profile, ini, sub, true, true);
			make(w8);
			QMenu *menu = ProfileMenu(w8);
			const bool none_in_use = menu && Ticked(*menu).isEmpty() && w8.settings().profile.isEmpty();
			// Cancel (also the default answer of a check's window).
			w8.setProfileReplaceAnswerForCheck(ProfileReplaceAnswer::Cancel);
			if (QAction *entry = menu ? Entry(*menu, QStringLiteral("PS5")) : nullptr)
				entry->trigger();
			RunFor(50);
			const QStringList cancel_asked = w8.profileQuestionsForCheck();
			Line(QStringLiteral("no profile in use, load PS5: asked %1").arg(cancel_asked.join(QStringLiteral(" | "))));
			Check(none_in_use && cancel_asked == QStringList{replace_question} && w8.restartRequestsForCheck() == 0 &&
				      !QFile::exists(ini) && !QFile::exists(filters_json) && menu && Ticked(*menu).isEmpty() &&
				      w8.settings().profile.isEmpty() && !w8.profileDialogForCheck(),
			      "with no profile in use, a load asks to replace the settings and filters first, and Cancel changes nothing");
			// Replace.
			w8.setProfileReplaceAnswerForCheck(ProfileReplaceAnswer::Replace);
			if (QAction *entry = menu ? Entry(*menu, QStringLiteral("PS5")) : nullptr)
				entry->trigger();
			RunFor(50);
			Settings loaded;
			const LoadResult result = LoadSettings(ini, &loaded);
			Check(w8.profileQuestionsForCheck() == QStringList({replace_question, replace_question}) &&
				      w8.restartRequestsForCheck() == 1 && result == LoadResult::Loaded && loaded.crop_top == 0 &&
				      loaded.profile == QStringLiteral("PS5") && Bytes(filters_json) == Bytes(ps5_filters),
			      "Replace loads the profile and counts the restart");
			w8.close();
			RunFor(200);
		}
		QFile::remove(ini);
		QFile::remove(filters_json);
		{
			MainWindow w9(engine, no_profile, ini, sub, true, true);
			make(w9);
			QMenu *menu = ProfileMenu(w9);
			w9.setProfileReplaceAnswerForCheck(ProfileReplaceAnswer::SaveAs);
			// Save As answered, then the dialog cancelled: the load stops.
			if (QAction *entry = menu ? Entry(*menu, QStringLiteral("PS5")) : nullptr)
				entry->trigger();
			RunFor(50);
			QPointer<ProfileNameDialog> dialog = w9.profileDialogForCheck();
			const bool dialog_shown = dialog && dialog->isVisible() && dialog->windowTitle() == QStringLiteral("Save Profile As");
			if (QPushButton *cancel = CancelButton(dialog))
				cancel->click();
			RunFor(100);
			Check(dialog_shown && w9.profileQuestionsForCheck() == QStringList{replace_question} &&
				      !w9.profileDialogForCheck() && w9.restartRequestsForCheck() == 0 && !QFile::exists(ini) &&
				      !QFile::exists(filters_json) && w9.settings().profile.isEmpty() &&
				      !ListProfiles(sub).contains(QStringLiteral("Kept")),
			      "Save As answered opens the Save As dialog, and cancelling it stops the load");
			// Save As with a name: the working state becomes that profile, then PS5 is loaded.
			if (QAction *entry = menu ? Entry(*menu, QStringLiteral("PS5")) : nullptr)
				entry->trigger();
			RunFor(50);
			const bool kept_open = Fill(w9.profileDialogForCheck(), QStringLiteral("Kept"));
			RunFor(100);
			const QByteArray kept_ini = Bytes(ProfileFile(sub, QStringLiteral("Kept"), "yavcu.ini"));
			Settings loaded;
			const LoadResult result = LoadSettings(ini, &loaded);
			Line(QStringLiteral("Save As Kept, then the load: profiles %1, loaded profile \"%2\", questions %3")
				     .arg(ListProfiles(sub).join(QStringLiteral(", ")), loaded.profile)
				     .arg(w9.profileQuestionsForCheck().size()));
			Check(!kept_open && HasLine(kept_ini, "crop_top=12") && PcKeysIn(kept_ini).isEmpty() &&
				      QFile::exists(ProfileFile(sub, QStringLiteral("Kept"), "filters.json")) &&
				      w9.profileQuestionsForCheck() == QStringList({replace_question, replace_question}) &&
				      w9.restartRequestsForCheck() == 1 && result == LoadResult::Loaded && loaded.crop_top == 0 &&
				      loaded.profile == QStringLiteral("PS5") && Bytes(filters_json) == Bytes(ps5_filters),
			      "Save As with a name makes that profile from the working state, then loads the chosen profile");
			w9.close();
			RunFor(200);
		}
		QDir(QDir(ProfilesFolder(sub)).filePath(QStringLiteral("Kept"))).removeRecursively();
	}

	// 10b. The plan 24 follow-up: a new ReShade filter starts at <settings folder>\shaders when no folder was used before. The check
	// makes its own shaders folder with the program's own test shaders (tests/reshade); no other shaders are used.
	{
		const QString program_shaders = QDir::toNativeSeparators(QDir(sub).filePath(QStringLiteral("shaders")));
		bool copied = QDir().mkpath(program_shaders);
		const QDir tests(QStringLiteral(YAVCU_RESHADE_TESTS));
		int shader_files = 0;
		for (const QFileInfo &info : tests.entryInfoList(QDir::Files)) {
			copied = QFile::copy(info.absoluteFilePath(), QDir(program_shaders).filePath(info.fileName())) && copied;
			++shader_files;
		}
		Check(copied && shader_files > 0 && QFileInfo(program_shaders).isDir(), "the profile section made its own shaders folder with test shaders");
		{
			Settings without = with;
			without.reshade_last_folder.clear();
			MainWindow w5(engine, without, QDir(sub).filePath(QStringLiteral("yavcu.ini")), sub, true, true);
			w5.setFiltersFile(QDir(sub).filePath(QStringLiteral("filters.json")));
			w5.setSettingsFolder(sub);
			w5.show();
			RunFor(300);
			const QString last = QString::fromStdString(ReshadeLastFolder());
			const uint64_t id = engine.addFilter(FilterKind::Video, kReshadeFilterId);
			QString started;
			if (id != 0)
				started = QJsonDocument::fromJson(QByteArray::fromStdString(engine.filterSettingsJsonForCheck(id)))
						  .object()
						  .value(QStringLiteral("shaders_folder"))
						  .toString();
			Line(QStringLiteral("a new ReShade filter's folder: \"%1\" (last folder \"%2\")").arg(started, last));
			Check(last == program_shaders && id != 0 && started == program_shaders,
			      "with <program folder>\\shaders present and no last folder, a new ReShade filter starts there");
			w5.filtersChangedForCheck();
			Check(w5.settings().reshade_last_folder.isEmpty(), "the program's shaders folder is not written as the last folder");
			if (id != 0)
				engine.removeFilter(id);
			w5.close();
			RunFor(200);
		}
		{
			Settings last_set = with;
			last_set.reshade_last_folder = QStringLiteral("Q:\\yavcu-check\\last");
			MainWindow w6(engine, last_set, QDir(sub).filePath(QStringLiteral("yavcu.ini")), sub, true, true);
			w6.setFiltersFile(QDir(sub).filePath(QStringLiteral("filters.json")));
			w6.setSettingsFolder(sub);
			w6.show();
			RunFor(300);
			Check(ReshadeLastFolder() == "Q:\\yavcu-check\\last", "a last folder wins over the program's shaders folder");
			w6.close();
			RunFor(200);
		}
		{
			const QString other = QDir(folder).filePath(QStringLiteral("profiles-check-2"));
			QDir().mkpath(other);
			Settings without = with;
			without.reshade_last_folder.clear();
			MainWindow w7(engine, without, QDir(other).filePath(QStringLiteral("yavcu.ini")), other, true, true);
			w7.setFiltersFile(QDir(other).filePath(QStringLiteral("filters.json")));
			w7.setSettingsFolder(other);
			w7.show();
			RunFor(300);
			Check(!QFileInfo(QDir(other).filePath(QStringLiteral("shaders"))).exists() && ReshadeLastFolder().empty(),
			      "without the program's shaders folder a new ReShade filter has no folder, as before");
			w7.close();
			RunFor(200);
		}
		SetReshadeLastFolder(std::string()); // the check's folder is not the last folder of the windows made after this section
	}

	// 11. The end.
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
		for (const FilterRow &row : engine.filters(kind))
			engine.removeFilter(row.id);
	Check(engine.filters(FilterKind::Video).empty() && engine.filters(FilterKind::Audio).empty() &&
		      !QFile::exists(QDir(folder).filePath(QStringLiteral("yavcu.ini"))) &&
		      !QDir(QDir(folder).filePath(QStringLiteral("profiles"))).exists(),
	      "the profile section leaves no filter, and nothing outside its own folder was written");
	Line(QStringLiteral("profiles section: %1 s").arg(clock.elapsed() / 1000.0, 0, 'f', 1));
}

} // namespace uicheck
