// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
#include "core/filter_rules.h"
#include "core/settings.h"
#include "engine/engine.h"

// Plan 15's crash guard around the setting up of the saved filters.

// <settings_folder>/filter_loading.txt and <settings_folder>/filters.json, with native separators.
QString FilterMarkerPath(const QString &settings_folder);
QString FilterFilePath(const QString &settings_folder);
// Before the filters are set up: a filter_loading.txt left in settings_folder names the filter, and the step, that closed the
// program at the last start. For the step "set up" its item is added to settings->filters.crashed (once) and the settings are
// saved at once to save_path (unless it is empty: saving is off this session); then the file is deleted. True with *marker when
// the file named a filter; false when there is no file or it named none (it is deleted too). *log gets a line for the engine's
// log (empty without a file).
bool TakeFilterCrashMarker(const QString &settings_folder, yavcu::Settings *settings, const QString &save_path,
			   yavcu::FilterMarker *marker, QString *log);
// The engine's filter setup: filters.json and the marker in settings_folder, and the [filters] crashed items.
yavcu::FilterSetup FilterSetupFor(const QString &settings_folder, const yavcu::Settings &settings);
