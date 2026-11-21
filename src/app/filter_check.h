// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

// yavcu --filter-child <settings folder> <plugin folder> <out file> <action> (plan 15): loads the settings of the folder, takes a
// filter crash marker as the normal start does, starts the engine with the plugins of <plugin folder> (yavcu-test-crash held
// back), sets up the filters of the folder's filters.json, starts the test pattern (the first capture: each filter is attached),
// writes what it found to <out file> line by line (flushed, so a run that ends inside a filter leaves what it wrote), then does
// the action: start (nothing more), retry (Try Again on "Crash Test"), change-crash (sets "Crash Test"'s crash to true). Run by
// the filter check only; needs no QApplication.
int RunFilterChild(const QString &settings_folder, const QString &plugin_folder, const QString &out_path, const QString &action);
// yavcu --filter-check <report> <test plugin folder>: runs the child seven times with one temporary settings folder and a
// filters.json with Color Correction, the crash filter and Sharpen, and checks the guard's three steps. Needs the QApplication
// of main().
int RunFilterCheck(const QString &report_path, const QString &plugin_folder);
