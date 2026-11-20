// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/plugins_dialog.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <string>
#include <utility>

using namespace yavcu;

namespace {

QTableWidgetItem *TextItem(const QString &text)
{
	QTableWidgetItem *item = new QTableWidgetItem(text);
	item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
	return item;
}

} // namespace

PluginsDialog::PluginsDialog(const std::vector<PluginRow> &rows, const PluginSettings &current, QWidget *parent)
	: QDialog(parent), rows_(rows), current_(current)
{
	setWindowTitle(tr("Plugins"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QLabel *label = new QLabel(tr("&Plugins:"), this);
	table_ = new QTableWidget((int)rows_.size(), 4, this);
	table_->setObjectName(QStringLiteral("pluginTable"));
	table_->setAccessibleName(tr("Plugins"));
	table_->setHorizontalHeaderLabels({tr("Load"), tr("Name"), tr("Folder"), tr("State")});
	table_->verticalHeader()->hide();
	table_->setSelectionBehavior(QAbstractItemView::SelectRows);
	table_->setSelectionMode(QAbstractItemView::SingleSelection);
	table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table_->setTabKeyNavigation(false); // Tab leaves the table for the buttons
	label->setBuddy(table_);
	for (int r = 0; r < (int)rows_.size(); ++r) {
		const PluginRow &row = rows_[(size_t)r];
		const QString name = QString::fromStdString(row.plugin.name);
		QTableWidgetItem *load = TextItem(QString());
		if (row.has_tick()) {
			load->setFlags(load->flags() | Qt::ItemIsUserCheckable);
			// The box shows the stored lists, not this run's state: the state does not change when the lists do.
			const bool ticked = !current_.off.contains(name, Qt::CaseInsensitive) &&
					    !current_.crashed.contains(name, Qt::CaseInsensitive);
			load->setCheckState(ticked ? Qt::Checked : Qt::Unchecked);
			load->setData(Qt::AccessibleTextRole, tr("Load %1").arg(name));
		} else {
			// No tick (owner, 2026-11-20: Space seemed to do nothing): the cell says whether the plugin loads at every
			// start (one of OBS's own the program uses) or never (the rest of OBS's own, a duplicate).
			const std::vector<std::string> &used = UsedObsPlugins();
			const bool always = !row.third_party() && std::find(used.begin(), used.end(), row.plugin.name) != used.end();
			load->setText(always ? tr("always") : tr("never"));
		}
		table_->setItem(r, 0, load);
		table_->setItem(r, 1, TextItem(name));
		table_->setItem(r, 2, TextItem(QDir::toNativeSeparators(QFileInfo(QString::fromStdString(row.plugin.bin_path)).absolutePath())));
		table_->setItem(r, 3, TextItem(QString::fromStdString(PluginStateText(row))));
	}
	table_->resizeColumnsToContents();
	table_->horizontalHeader()->setStretchLastSection(true);
	table_->installEventFilter(this);
	layout->addWidget(label);
	layout->addWidget(table_);
	// The owner, 2026-11-20: rows that can never be turned off (OBS's own, duplicates) are hidden unless this is ticked.
	show_all_ = new QCheckBox(tr("&Show all plugins"), this);
	show_all_->setObjectName(QStringLiteral("showAllPlugins"));
	layout->addWidget(show_all_);
	connect(show_all_, &QCheckBox::toggled, this, [this] { applyShowAll(); });
	applyShowAll();
	// Said under the table after Space on a row without a Load tick; cleared when another row becomes current.
	space_note_ = new QLabel(this);
	space_note_->setObjectName(QStringLiteral("pluginsSpaceNote"));
	space_note_->setWordWrap(true);
	layout->addWidget(space_note_);
	connect(table_, &QTableWidget::currentCellChanged, this,
		[this](int row, int, int previous_row, int) {
			if (row != previous_row)
				space_note_->clear();
		});
	const bool any_third_party = std::any_of(rows_.begin(), rows_.end(), [](const PluginRow &row) { return row.third_party(); });
	QLabel *none_found = new QLabel(tr("No third-party plugins were found in %ProgramData%\\obs-studio\\plugins or the installed "
					  "OBS's plugin folder."),
				       this);
	none_found->setObjectName(QStringLiteral("pluginsNoneFound"));
	none_found->setWordWrap(true);
	none_found->setVisible(!any_third_party);
	layout->addWidget(none_found);
	QLabel *note = new QLabel(tr("Changes apply when the program starts again."), this);
	note->setObjectName(QStringLiteral("pluginsNote"));
	layout->addWidget(note);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(table_, show_all_);
	setTabOrder(show_all_, ok);
	setTabOrder(ok, cancel);
	resize(900, 480);
	table_->setFocus();
}

void PluginsDialog::applyShowAll()
{
	const bool all = show_all_->isChecked();
	int first_shown = -1;
	for (int r = 0; r < (int)rows_.size(); ++r) {
		const bool hidden = !all && !rows_[(size_t)r].has_tick();
		table_->setRowHidden(r, hidden);
		if (!hidden && first_shown < 0)
			first_shown = r;
	}
	// The current row stays where it is while it is shown; otherwise the first shown row becomes current (none: no row).
	const int current = table_->currentRow();
	if (current < 0 || table_->isRowHidden(current)) {
		if (first_shown >= 0)
			table_->setCurrentCell(first_shown, 1);
		else
			table_->setCurrentCell(-1, -1);
	}
}

PluginSettings PluginsDialog::pluginSettings() const
{
	std::vector<std::pair<std::string, bool>> ticks;
	for (int r = 0; r < (int)rows_.size(); ++r) {
		if (rows_[(size_t)r].has_tick())
			ticks.push_back({rows_[(size_t)r].plugin.name, table_->item(r, 0)->checkState() == Qt::Checked});
	}
	std::vector<std::string> off;
	std::vector<std::string> crashed;
	for (const QString &name : current_.off)
		off.push_back(name.toStdString());
	for (const QString &name : current_.crashed)
		crashed.push_back(name.toStdString());
	ApplyPluginTicks(ticks, &off, &crashed);
	PluginSettings out;
	for (const std::string &name : off)
		out.off.append(QString::fromStdString(name));
	for (const std::string &name : crashed)
		out.crashed.append(QString::fromStdString(name));
	return out;
}

bool PluginsDialog::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == table_ && event->type() == QEvent::KeyPress &&
	    static_cast<QKeyEvent *>(event)->key() == Qt::Key_Space) {
		QTableWidgetItem *load = table_->currentRow() >= 0 ? table_->item(table_->currentRow(), 0) : nullptr;
		if (load && (load->flags() & Qt::ItemIsUserCheckable)) {
			load->setCheckState(load->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
		} else if (load) {
			const PluginRow &row = rows_[(size_t)table_->currentRow()];
			space_note_->setText(row.third_party()
						     ? tr("This plugin cannot be loaded: another plugin has the same name.")
						     : tr("OBS's own plugins cannot be turned off here."));
		}
		return true;
	}
	return QDialog::eventFilter(watched, event);
}
