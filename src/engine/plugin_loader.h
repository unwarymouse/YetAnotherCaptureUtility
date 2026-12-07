// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>
#include "core/plugin_list.h"
#include "engine/engine.h"

namespace yavcu {

// OBS's own plugins under dist\core (..\..\core from the program's folder): dist\core\<name>\<name>.dll, data in
// dist\core\<name>\data; sorted by name without case.
std::vector<PluginCandidate> FindObsCorePlugins();
// Their rows, after obs_load_core_modules: Loaded when libobs has the module, FailedToLoad when it is on UsedObsPlugins but
// libobs does not have it, else ObsNotUsed.
std::vector<PluginRow> ObsPluginRows(const std::vector<PluginCandidate> &core);
// The third-party candidates: those of options.check_folder alone when it is not empty; else, with system_folders, those of
// %ProgramData%\obs-studio\plugins, then those of the installed OBS's obs-plugins\64bit (HKLM\SOFTWARE\OBS Studio). Each
// folder's candidates sorted by name without case; DLLs that are not OBS plugins (os_is_obs_plugin) are left out.
std::vector<PluginCandidate> FindThirdPartyPlugins(const PluginLoadOptions &options);
// Loads the rows whose state is Load, one at a time, in order. Before each, marker_path (when not empty) is written with
// PluginMarkerText and flushed; after its obs_init_module returns (or its obs_open_module failed) the file is deleted. Each
// row becomes Loaded or FailedToLoad.
void LoadThirdPartyPlugins(std::vector<PluginRow> *rows, const std::string &marker_path);
// The first line of the marker kept around obs_post_load_modules, before the names of the plugins it names.
inline constexpr char kPostLoadMarkerStart[] = "post-load:";
// obs_post_load_modules, which runs each loaded module's post_load. When a third-party row is Loaded and marker_path is not
// empty, the marker is written first with "post-load: a, b" on its first line and then each name on a line of its own, and
// deleted after: a plugin that closes the program there leaves the names of all of them, as it cannot be told which one did.
void PostLoadPlugins(const std::vector<PluginRow> &rows, const std::string &marker_path);

} // namespace yavcu
