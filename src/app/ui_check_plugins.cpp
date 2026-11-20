// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's Plugins section (plan 14): Help > Plugins..., its dialog by keyboard, and the crash notice.
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <functional>
#include <memory>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/plugin_list.h"
#include "engine/engine.h"
#include "ui/main_window.h"
#include "ui/plugins_dialog.h"

using check::Check;
using check::Line;
using namespace yavcu;

namespace {

const PluginRow *RowOf(const std::vector<PluginRow> &rows, const char *name)
{
	for (const PluginRow &row : rows) {
		if (row.plugin.name == name)
			return &row;
	}
	return nullptr;
}

int TableRowOf(const QTableWidget &table, const QString &name)
{
	for (int r = 0; r < table.rowCount(); ++r) {
		if (table.item(r, 1) && table.item(r, 1)->text() == name)
			return r;
	}
	return -1;
}

void PressSpace(QTableWidget *table)
{
	QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
	QApplication::sendEvent(table, &press);
	QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
	QApplication::sendEvent(table, &release);
}

// Untick yavcu-test-ok in a dialog (its row made current, Space).
void UntickOk(PluginsDialog &dialog)
{
	QTableWidget *table = dialog.findChild<QTableWidget *>(QStringLiteral("pluginTable"));
	const int row = table ? TableRowOf(*table, QStringLiteral("yavcu-test-ok")) : -1;
	if (row < 0)
		return;
	table->setCurrentCell(row, 1);
	PressSpace(table);
}

// Triggers Help > Plugins...; while its dialog is open, `act` changes it, then it is accepted (ok) or rejected. A dialog that
// did not appear where expected is closed after 5 s, so the check cannot hang.
bool RunDialog(MainWindow &window, QAction *action, const std::function<void(PluginsDialog &)> &act, bool ok)
{
	// Shared and copied: if no dialog opened, the timer fires after this function has returned.
	const std::shared_ptr<bool> seen = std::make_shared<bool>(false);
	const std::shared_ptr<bool> done = std::make_shared<bool>(false);
	QTimer::singleShot(300, &window, [seen, act, ok] {
		PluginsDialog *dialog = qobject_cast<PluginsDialog *>(QApplication::activeModalWidget());
		if (!dialog)
			return;
		*seen = true;
		act(*dialog);
		if (ok)
			dialog->accept();
		else
			dialog->reject();
	});
	// The safety timer does nothing once this function has returned, so it never closes a dialog a later section opened.
	QTimer::singleShot(5000, &window, [&window, done] {
		if (*done)
			return;
		for (PluginsDialog *dialog : window.findChildren<PluginsDialog *>())
			dialog->reject();
	});
	action->trigger();
	*done = true;
	return *seen;
}

} // namespace

namespace uicheck {

void CheckPlugins(Engine &engine, MainWindow &window, bool test_plugins)
{
	Line(QStringLiteral("plugins:"));
	QMenu *help = window.findChild<QMenu *>(QStringLiteral("helpMenu"));
	QAction *action = window.findChild<QAction *>(QStringLiteral("plugins"));
	Check(help && EntryTexts(*help) == QStringList({QStringLiteral("&About"), QStringLiteral("&Plugins..."),
							QStringLiteral("Open &Log Folder")}),
	      "the Help menu holds About, Plugins... and Open Log Folder");
	QStringList keys;
	Check(help && UniqueKeys(EntryTexts(*help), &keys), QStringLiteral("the Help menu's access keys are unique: %1").arg(keys.join(QStringLiteral(", "))));
	Check(action != nullptr, "Help > Plugins... has the object name plugins");

	const std::vector<PluginRow> &rows = engine.plugins();
	for (const PluginRow &row : rows)
		Line(QStringLiteral("  %1: %2").arg(QString::fromStdString(row.plugin.name), QString::fromStdString(PluginStateText(row))));
	const PluginRow *dshow = RowOf(rows, "win-dshow");
	const PluginRow *frontend = RowOf(rows, "frontend-tools");
	Check(dshow && !dshow->third_party() && dshow->state == PluginState::Loaded, "win-dshow is listed as OBS's own and loaded");
	Check(frontend && frontend->state == PluginState::ObsNotUsed, "frontend-tools is listed as OBS's own, not used");
	Check(test_plugins, "the test plugins were given (the ui check runs through ctest with build\\app\\test-plugins)");
	if (!help || !action || !test_plugins)
		return;
	const PluginRow *crash = RowOf(rows, "yavcu-test-crash");
	const PluginRow *fail = RowOf(rows, "yavcu-test-fail");
	const PluginRow *ok = RowOf(rows, "yavcu-test-ok");
	Check(crash && crash->state == PluginState::Crashed, "yavcu-test-crash is held back as crashed");
	Check(fail && fail->state == PluginState::FailedToLoad, "yavcu-test-fail failed to load");
	Check(ok && ok->state == PluginState::Loaded, "yavcu-test-ok is loaded");
	if (!crash || !fail || !ok)
		return;

	// The dialog by itself: its controls, names, ticks and Space.
	{
		PluginsDialog dialog(rows, window.settings().plugins, &window);
		QTableWidget *table = dialog.findChild<QTableWidget *>(QStringLiteral("pluginTable"));
		QLabel *note = dialog.findChild<QLabel *>(QStringLiteral("pluginsNote"));
		QDialogButtonBox *buttons = dialog.findChild<QDialogButtonBox *>();
		Check(table && note && buttons, "the dialog has its table, its note and OK and Cancel");
		if (!table || !note || !buttons)
			return;
		Check(dialog.windowTitle() == QStringLiteral("Plugins"), "the dialog's title is Plugins");
		Check(table->rowCount() == (int)rows.size(), "the table has a row for every plugin");
		QStringList headers;
		for (int c = 0; c < table->columnCount(); ++c)
			headers << table->horizontalHeaderItem(c)->text();
		Check(headers == QStringList({QStringLiteral("Load"), QStringLiteral("Name"), QStringLiteral("Folder"), QStringLiteral("State")}),
		      "the columns are Load, Name, Folder, State");
		Check(table->accessibleName() == QStringLiteral("Plugins"), "the table's accessible name is Plugins");
		Check(note->text() == QStringLiteral("Changes apply when the program starts again."), "the note says changes apply at the next start");
		QPushButton *ok_button = buttons->button(QDialogButtonBox::Ok);
		Check(ok_button && ok_button->isDefault() && buttons->button(QDialogButtonBox::Cancel), "OK is the default button; Cancel is there");
		Check(dialog.focusWidget() == table, "the keyboard focus starts in the table");
		const int r_ok = TableRowOf(*table, QStringLiteral("yavcu-test-ok"));
		const int r_crash = TableRowOf(*table, QStringLiteral("yavcu-test-crash"));
		const int r_dshow = TableRowOf(*table, QStringLiteral("win-dshow"));
		Check(r_ok >= 0 && r_crash >= 0 && r_dshow >= 0, "the table lists yavcu-test-ok, yavcu-test-crash and win-dshow");
		if (r_ok < 0 || r_crash < 0 || r_dshow < 0)
			return;
		Check((table->item(r_ok, 0)->flags() & Qt::ItemIsUserCheckable) && table->item(r_ok, 0)->checkState() == Qt::Checked,
		      "yavcu-test-ok has a ticked Load box");
		Check(table->item(r_crash, 0)->checkState() == Qt::Unchecked, "yavcu-test-crash's Load box is not ticked");
		Check(table->item(r_crash, 3)->text() == QStringLiteral("closed the program while loading"), "yavcu-test-crash's state text");
		Check(table->item(r_ok, 0)->data(Qt::AccessibleTextRole).toString() == QStringLiteral("Load yavcu-test-ok"),
		      "a Load box's accessible text names its plugin");
		Check(!(table->item(r_dshow, 0)->flags() & Qt::ItemIsUserCheckable) && !table->item(r_dshow, 0)->data(Qt::CheckStateRole).isValid(),
		      "OBS's own rows have no Load box");
		// The owner, 2026-11-20: rows that can never be turned off are hidden unless Show all plugins is ticked.
		QCheckBox *show_all = dialog.findChild<QCheckBox *>(QStringLiteral("showAllPlugins"));
		Check(show_all && show_all->text() == QStringLiteral("&Show all plugins") && !show_all->isChecked(),
		      "the dialog has Show all plugins, not ticked");
		if (!show_all)
			return;
		Check(table->isRowHidden(r_dshow) && !table->isRowHidden(r_ok) && !table->isRowHidden(r_crash),
		      "by default OBS's own rows are hidden and the third-party rows are shown");
		Check(table->currentRow() >= 0 && !table->isRowHidden(table->currentRow()), "a shown row is current at the start");
		show_all->setChecked(true);
		Check(!table->isRowHidden(r_dshow), "Show all plugins shows OBS's own rows");
		table->setCurrentCell(r_ok, 1);
		PressSpace(table);
		Check(table->item(r_ok, 0)->checkState() == Qt::Unchecked, "Space on the Name column unticks yavcu-test-ok");
		table->setCurrentCell(r_crash, 3);
		PressSpace(table);
		Check(table->item(r_crash, 0)->checkState() == Qt::Checked, "Space on the State column ticks yavcu-test-crash");
		table->setCurrentCell(r_dshow, 1);
		PressSpace(table);
		Check(!table->item(r_dshow, 0)->data(Qt::CheckStateRole).isValid(), "Space on an OBS row changes nothing");
		// The owner's step 54 (2026-11-20): Space on a row without a box seemed to do nothing. The Load column says
		// always or never there, Space says why under the table, and a note says when no third-party plugin was found.
		QLabel *space_note = dialog.findChild<QLabel *>(QStringLiteral("pluginsSpaceNote"));
		QLabel *none_found = dialog.findChild<QLabel *>(QStringLiteral("pluginsNoneFound"));
		const int r_frontend = TableRowOf(*table, QStringLiteral("frontend-tools"));
		Check(table->item(r_dshow, 0)->text() == QStringLiteral("always"), "win-dshow's Load column says always");
		Check(r_frontend >= 0 && table->item(r_frontend, 0)->text() == QStringLiteral("never"),
		      "frontend-tools' Load column says never");
		Check(table->item(r_ok, 0)->text().isEmpty(), "a row with a Load box has no Load text");
		Check(space_note && space_note->text() == QStringLiteral("OBS's own plugins cannot be turned off here."),
		      "Space on an OBS row says OBS's own plugins cannot be turned off here");
		table->setCurrentCell(r_ok, 1);
		Check(space_note && space_note->text().isEmpty(), "moving to another row clears that line");
		Check(none_found && none_found->isHidden(), "with third-party plugins found, the none-found note is hidden");
		table->setCurrentCell(r_dshow, 1);
		show_all->setChecked(false);
		Check(table->isRowHidden(r_dshow) && table->currentRow() >= 0 && !table->isRowHidden(table->currentRow()),
		      "unticking Show all plugins hides OBS's own rows again and moves the current row to a shown one");
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		// The widget Tab reaches next: the first in the focus chain after w that takes Tab focus and is neither w nor one of
		// its children (the table's viewport, header and scroll bars come right after it in the chain).
		auto next_tab = [](QWidget *w) {
			QWidget *next = w->nextInFocusChain();
			while (next && next != w && (next == w || w->isAncestorOf(next) || !(next->focusPolicy() & Qt::TabFocus)))
				next = next->nextInFocusChain();
			return next;
		};
		QWidget *after_table = next_tab(table);
		QWidget *after_show_all = next_tab(show_all);
		Line(QStringLiteral("Tab after the table: %1; after Show all plugins: %2")
			     .arg(after_table ? after_table->metaObject()->className() : "(none)",
				  after_show_all ? after_show_all->metaObject()->className() : "(none)"));
		Check(after_table == show_all && box && after_show_all == box->button(QDialogButtonBox::Ok),
		      "Tab goes from the table to Show all plugins, then to OK");
		const PluginSettings result = dialog.pluginSettings();
		Check(result.off.contains(QStringLiteral("yavcu-test-ok")) && !result.crashed.contains(QStringLiteral("yavcu-test-crash")),
		      "the dialog's result turns yavcu-test-ok off and tries yavcu-test-crash again");
	}
	// Without third-party plugins (the owner's machine today): the note says none were found.
	{
		std::vector<PluginRow> obs_rows;
		for (const PluginRow &row : rows) {
			if (!row.third_party())
				obs_rows.push_back(row);
		}
		PluginsDialog dialog(obs_rows, PluginSettings{}, &window);
		QTableWidget *table = dialog.findChild<QTableWidget *>(QStringLiteral("pluginTable"));
		QCheckBox *show_all = dialog.findChild<QCheckBox *>(QStringLiteral("showAllPlugins"));
		bool all_hidden = table && !obs_rows.empty();
		for (int r = 0; table && r < table->rowCount(); ++r)
			all_hidden = all_hidden && table->isRowHidden(r);
		Check(all_hidden && table->currentRow() < 0, "with only OBS's own plugins every row is hidden by default and none is current");
		if (show_all)
			show_all->setChecked(true);
		bool all_shown = table && show_all;
		for (int r = 0; table && r < table->rowCount(); ++r)
			all_shown = all_shown && !table->isRowHidden(r);
		Check(all_shown && table->currentRow() >= 0, "Show all plugins shows them all and makes the first current");
		QLabel *none_found = dialog.findChild<QLabel *>(QStringLiteral("pluginsNoneFound"));
		Check(none_found && !none_found->isHidden() &&
			      none_found->text() == QStringLiteral("No third-party plugins were found in %ProgramData%\\obs-studio\\plugins "
								   "or the installed OBS's plugin folder."),
		      "with only OBS's own plugins, a note says no third-party plugins were found");
	}

	// Through the menu entry: Cancel changes nothing, OK stores the lists and says so.
	const PluginSettings before = window.settings().plugins;
	Check(RunDialog(window, action, UntickOk, false), "Help > Plugins... opened its dialog (Cancel)");
	Check(window.settings().plugins == before, "Cancel leaves [plugins] as it was");
	window.clearMessagesForCheck();
	Check(RunDialog(window, action, UntickOk, true), "Help > Plugins... opened its dialog (OK)");
	Check(window.settings().plugins.off.contains(QStringLiteral("yavcu-test-ok")), "OK stores [plugins] off=yavcu-test-ok");
	Check(window.messagesForCheck().contains(QStringLiteral("Plugin changes apply when the program starts again.")),
	      "the status bar says the changes apply at the next start");

	// Reopened in the same session: the boxes show the stored lists, and OK without a change stores nothing.
	const PluginSettings stored = window.settings().plugins;
	window.clearMessagesForCheck();
	bool ok_unticked = false;
	bool crash_unticked = false;
	Check(RunDialog(window,
			action,
			[&ok_unticked, &crash_unticked](PluginsDialog &dialog) {
				QTableWidget *table = dialog.findChild<QTableWidget *>(QStringLiteral("pluginTable"));
				const int r_ok = table ? TableRowOf(*table, QStringLiteral("yavcu-test-ok")) : -1;
				const int r_crash = table ? TableRowOf(*table, QStringLiteral("yavcu-test-crash")) : -1;
				ok_unticked = r_ok >= 0 && table->item(r_ok, 0)->checkState() == Qt::Unchecked;
				crash_unticked = r_crash >= 0 && table->item(r_crash, 0)->checkState() == Qt::Unchecked;
			},
			true),
	      "Help > Plugins... opened its dialog again (OK without a change)");
	Check(ok_unticked, "reopened, yavcu-test-ok's Load box is still unticked");
	Check(crash_unticked, "reopened, yavcu-test-crash's Load box is still unticked");
	Check(window.settings().plugins == stored && window.settings().plugins.off.contains(QStringLiteral("yavcu-test-ok")),
	      "OK without a change keeps [plugins] as it was");
	Check(!window.messagesForCheck().contains(QStringLiteral("Plugin changes apply when the program starts again.")),
	      "OK without a change puts no \"Plugin changes apply\" message on the status bar");
	window.applyPluginSettings(before);
	window.clearMessagesForCheck();

	// The crash notice: recorded once for one call.
	const int from = (int)window.noticesForCheck().size();
	window.notePluginCrash(QStringLiteral("yavcu-test-crash"));
	check::RunFor(100);
	Check(NoticesWith(window, from, QStringLiteral("The plugin yavcu-test-crash closed the program while it was loading")) == 1,
	      "the crash notice is recorded once");
	Check(MainWindow::pluginCrashNoticeText(QStringLiteral("x")) ==
		      QStringLiteral("The plugin x closed the program while it was loading, so it is not loaded any more. "
				     "Help > Plugins... can try it again."),
	      "the crash notice's text");
}

} // namespace uicheck
