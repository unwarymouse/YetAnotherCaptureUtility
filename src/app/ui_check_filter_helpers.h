// SPDX-License-Identifier: GPL-2.0-or-later
// Helpers the filter sections of the UI check share (ui_check_filters.cpp, plan 15; ui_check_reshade.cpp, plan 24): the tab
// order of a filter window.
#pragma once
#include <QList>
#include <QString>

class FiltersWindow;
class QWidget;

namespace uicheck {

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
