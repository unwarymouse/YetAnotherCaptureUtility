// SPDX-License-Identifier: GPL-2.0-or-later
// Helpers the capture source sections of the UI check share (window capture, plan 21; game capture, plan 22).
#pragma once
#include <QList>
#include <QString>
#include <QStringList>

class MainWindow;
class QListWidget;
class QWidget;

namespace uicheck {

// The row of `list` whose text is `text`; -1 for none.
int RowOf(const QListWidget *list, const QString &text);
// The object name of the main window's current picture page ("capturePicture" or "captureMessage").
QString CurrentPage(const MainWindow &window);
bool WaitForPage(const MainWindow &window, const QString &page, int timeout_ms);
// The widgets of `among`, in the order the focus chain visits them from `first`.
QList<QWidget *> ChainFrom(QWidget *first, const QList<QWidget *> &among);
// The access key letters (lower case) of the widgets shown now in the dialog: the texts of buttons and labels with an '&'.
QStringList AccessKeys(const QWidget &dialog);
bool AllDifferent(const QStringList &keys);
// A key press and release sent to `target`.
void PressKey(QWidget *target, int key);

} // namespace uicheck
