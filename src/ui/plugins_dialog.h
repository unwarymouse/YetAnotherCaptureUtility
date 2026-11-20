// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <vector>
#include "core/plugin_list.h"
#include "core/settings.h"

class QCheckBox;
class QLabel;
class QTableWidget;

// Help > Plugins... (plan 14): every plugin found, OBS's own and third-party, with its folder and state, and a Load tick for
// each third-party one that is not a duplicate (the other rows say "always" or "never" in the Load column). A note says when no
// third-party plugin was found. Rows without a tick are hidden unless Show all plugins is ticked. Changes apply at the next
// start. OK and Cancel.
class PluginsDialog : public QDialog {
	Q_OBJECT
public:
	PluginsDialog(const std::vector<yavcu::PluginRow> &rows, const yavcu::PluginSettings &current, QWidget *parent);
	// The [plugins] lists the dialog was opened with, with its ticks applied (yavcu::ApplyPluginTicks).
	yavcu::PluginSettings pluginSettings() const;

protected:
	// Space toggles the current row's Load tick, whichever column is current; on a row without one it says why under the table.
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	// Hides the rows without a Load tick unless Show all plugins is ticked; keeps a shown row current.
	void applyShowAll();

	QTableWidget *table_;
	QLabel *space_note_;
	QCheckBox *show_all_;
	std::vector<yavcu::PluginRow> rows_;
	yavcu::PluginSettings current_;
};
