// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QStringList>
#include <QWidget>
#include <cstdint>
#include <string>
#include <vector>
#include "core/filter_rules.h"

class FilterPanel;
class MainWindow;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QPushButton;

namespace yavcu {
class Engine;
}

// Video > Filters... and Audio > Filters... (plan 15): one kind's filters on the capture, a row each with a tick (on or off) and
// its name; the buttons Add (a menu of the types), Remove, Move Up, Move Down and Try Again (while a held-back row is current);
// the current filter's settings in OBS's properties panel (FilterPanel) with Defaults; Close. A top-level window owned by the
// main window, modeless; Escape closes it and its geometry is kept per kind. Space toggles the current row's tick (the list's
// own handling of a checkable row), F2 renames it, Delete removes it after a Yes/No box, Ctrl+Up and Ctrl+Down move it. Every
// change applies at once (the engine's guarded steps) and the main window saves filters.json afterwards. The main window's
// Video and Audio > Filters Enabled entries are added to the window too, so their keys (F7, F8) work here; while the window's
// kind is off a line above the list says so (a tab stop before the list).
class FiltersWindow : public QWidget {
	Q_OBJECT
public:
	FiltersWindow(MainWindow &owner, yavcu::Engine &engine, yavcu::FilterKind kind, bool checks_only);
	// The texts of the window's controls that have an access key (Alt and the marked letter), as the window shows them. The
	// toggles' keys work in this window too, so MainWindow::shortcutUses keeps them from these keys.
	static QStringList AccessKeyTexts();
	yavcu::FilterKind kind() const { return kind_; }
	// Builds the list again from the engine; the row of `select` becomes current (0: the current row's filter stays current,
	// else the first row).
	void refresh(uint64_t select = 0);
	// Puts the window's geometry into the settings (at close, and at logoff while the window stays open).
	void storeGeometry();
	// The line above the list while the window's kind is off (F7 or F8, the Filters Enabled entries): shown or hidden as the
	// engine has it, with the key the settings hold. The main window calls it when the kind or the key changes.
	void updateOffNote();
	// Checks: the window's parts.
	QLabel *offNote() const { return off_note_; }
	QListWidget *list() const { return list_; }
	FilterPanel *panel() const { return panel_; }
	QMenu *addMenu() const { return add_menu_; }

protected:
	void keyPressEvent(QKeyEvent *event) override;
	void closeEvent(QCloseEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override; // the list's keys: Ctrl+Up, Ctrl+Down, Delete, Escape

private:
	const yavcu::FilterRow *currentRow() const;
	void currentChanged();
	void updateButtons();
	void fixTabOrder();
	void addFilter(const std::string &type_id);
	void removeCurrent();
	void moveCurrent(int delta);
	void retryCurrent();
	void resetCurrent();
	void itemChanged(QListWidgetItem *item);
	void refuseName(const QString &name);
	// A failed Add or Try Again (not a crash): a box in this window (title "Filters"; recorded instead in a check's window) and
	// the main window's status bar.
	void tellFailure(const QString &text);
	static QString noteFor(const yavcu::FilterRow *row);

	MainWindow &owner_;
	yavcu::Engine &engine_;
	yavcu::FilterKind kind_;
	bool checks_only_ = false;
	std::vector<yavcu::FilterRow> rows_; // the list's rows, in order
	QLabel *off_note_ = nullptr;
	QListWidget *list_ = nullptr;
	QPushButton *add_ = nullptr;
	QMenu *add_menu_ = nullptr;
	QPushButton *remove_ = nullptr;
	QPushButton *up_ = nullptr;
	QPushButton *down_ = nullptr;
	QPushButton *retry_ = nullptr;
	FilterPanel *panel_ = nullptr;
	QPushButton *defaults_ = nullptr;
	QPushButton *close_ = nullptr;
};
