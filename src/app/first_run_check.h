// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

class QApplication;

// The owner's first start, checked: runs the viewer (RunViewer, the code of a normal start) twice
// against one empty temporary folder with the real capture card, muted, without taking the focus,
// each run closing itself after 8 seconds. Run 1 must start from nothing and save its settings;
// run 2 must restore them. With device_text, the device chosen on the first start must contain it.
// Writes one line per step to report_path; the two logs and the saved settings are kept beside it.
// Returns 0 when every check passed.
int RunFirstRunCheck(QApplication &app, const QString &report_path, const QString &device_text);
