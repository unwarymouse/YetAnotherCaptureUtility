// SPDX-License-Identifier: GPL-2.0-or-later
// Helpers the filter sections of the UI check share (ui_check_filters.cpp, plan 15; ui_check_reshade.cpp, plan 24): the tab
// order of a filter window; the cleanup of a section that returns early.
#pragma once
#include <QList>
#include <QString>

class FiltersWindow;
class MainWindow;
class QWidget;

namespace yavcu {
class Engine;
} // namespace yavcu

namespace uicheck {

// Made at the top of a filter section: when it goes (the section returns, also early after a FAIL), the filter windows are
// closed, the user's filters removed and [filters] crashed emptied, so the sections after it start as they expect (bug sweep
// 5's D13: an early return left a window open and filters on the source, which failed the sections after it and changed their
// pictures). It does nothing when the section left all that clean itself, as on its normal path.
class LeaveFiltersClean {
public:
	LeaveFiltersClean(yavcu::Engine &engine, MainWindow &window) : engine_(engine), window_(window) {}
	~LeaveFiltersClean();
	LeaveFiltersClean(const LeaveFiltersClean &) = delete;
	LeaveFiltersClean &operator=(const LeaveFiltersClean &) = delete;

private:
	yavcu::Engine &engine_;
	MainWindow &window_;
};

// Whether Tab stops at the widget in its window: it takes Tab, is shown in the window, is enabled and has no focus proxy.
bool IsTabStop(QWidget *widget, QWidget *window);
// The next tab stop after `from` in its window's focus chain; null when there is none.
QWidget *NextTabStop(QWidget *from);
// The stops Tab should go through, from the list to Close: the list, the enabled buttons, Try Again when it shows, the panel's
// note when it shows (instead of the settings), the panel's enabled controls top to bottom, Defaults when enabled, Close.
QList<QWidget *> ExpectedTabStops(FiltersWindow &window);
// Whether Tab goes from each stop to the next; else *where tells where it goes instead.
bool TabOrderIs(const QList<QWidget *> &stops, QString *where);

} // namespace uicheck
