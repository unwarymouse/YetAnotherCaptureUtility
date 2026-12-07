// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QString>
#include "core/settings.h"
#include "engine/engine.h"

// Plan 14's crash guard around the engine's start.

// <settings_folder>/plugin_loading.txt, with native separators.
QString PluginMarkerPath(const QString &settings_folder);
// Before the engine starts: a plugin_loading.txt left in settings_folder names the plugin that closed the program while it
// loaded at the last start, or (the post-load marker) every third-party plugin loaded when the program closed in their
// post-load. The names are added to settings->plugins.crashed (when not there yet), the settings are saved at once to
// save_path (unless it is empty: saving is off this session), then the file is deleted; when the save failed it is kept, and
// *kept_text (when not null) gets its text for RestoreCrashMarker. Returns the names, joined by ", "; empty when there is no
// file, or when the file names no plugin (it is deleted too). *log gets a line for the engine's log (empty without a file).
QString TakePluginCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			      QString *log, QByteArray *kept_text = nullptr);
// After the guarded loading (which writes and deletes the same file): writes text back to the marker at path when it is not
// empty and the file is gone, so a crash that could not be saved is found again at the next start.
void RestoreCrashMarker(const QString &path, const QByteArray &text);
// The engine's plugin options: the marker in settings_folder, the [plugins] lists, and the folders to search (the check
// folder when not empty, else the system folders when system_folders).
yavcu::PluginLoadOptions PluginOptions(const QString &settings_folder, const yavcu::Settings &settings, bool system_folders,
				       const QString &check_folder);
