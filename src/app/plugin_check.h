// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

// yavcu --plugin-child <settings folder> <plugin folder> <rows file> (plan 14): loads the settings of the folder, takes a
// crash marker as the normal start does, starts the engine with the plugins of <plugin folder>, writes what it found to
// <rows file> and ends. Run by the plugin check only; needs no QApplication.
int RunPluginChild(const QString &settings_folder, const QString &plugin_folder, const QString &rows_path);
// yavcu --plugin-check <report> <test plugin folder>: runs the child several times with one temporary settings folder and
// checks the crash guard, the states and [plugins]. Needs the QApplication of main().
int RunPluginCheck(const QString &report_path, const QString &plugin_folder);
