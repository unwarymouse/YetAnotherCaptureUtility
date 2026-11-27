// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Filters...'s ReShade effect (plan 24): the libobs filter yavcu_reshade_filter, which runs one technique of a ReShade .fx
// file (effect_compiler.h, effect_settings.h, effect_runtime.h) on the source's picture at its own size, on libobs's Direct3D 11
// device. The engine registers it at every start, as its other own types.
#pragma once
#include <cstdint>
#include <string>

struct obs_data;
struct obs_source;

namespace yavcu {

constexpr const char *kReshadeFilterId = "yavcu_reshade_filter";

void RegisterReshadeFilter();
// [reshade] last_folder (plan decision 13): the folder last used in any ReShade filter, the Shaders folder's default for a new one.
void SetReshadeLastFolder(const std::string &folder);
std::string ReshadeLastFolder();
// Puts the defaults of a ReShade filter's effect settings (and its first technique) into the panel's copy of its settings (plan
// decision 10). Nothing for another filter.
void ApplyReshadeDefaults(obs_source *filter, obs_data *copy);
// Defaults (FilterChain::resetSettings, on the window's thread, after the user values were cleared and before the update): the
// last folder becomes the folder's user value again, as at Create, so filters.json keeps the folder. Nothing for another filter.
void ApplyReshadeLastFolder(obs_source *filter, obs_data *settings);
// A ReShade filter's Status text, and how many times it compiled an effect that was not in its cache (checks). Another filter: empty
// and 0.
std::string ReshadeFilterStatus(obs_source *filter);
// Whether a ReShade filter has work pending that runs ReShade's compiler, D3DCompile, the image reader or the runtime's Direct3D
// creation (the final review's I1): a compile asked for, waiting for its definitions or running; a result not yet made into its
// runtime while the filter is drawn. A filter with no picture yet compiles nothing and is not busy. Any thread; FilterChain keeps plan 15's crash marker while it is true. Another filter: false.
bool ReshadeFilterBusy(obs_source *filter);
// Checks: the worker waits this long before each compile, so a check sees the marker kept while it is pending. 0: no wait.
void SetReshadeCompileDelayForCheck(uint32_t ms);
uint64_t ReshadeFilterCompilesForCheck(obs_source *filter);
// Checks: how many compile results the filter took from its worker (its cache's included); how many times it asked its panel
// to build itself again (obs_source_update_properties; only when the rows of a panel built before would change, not for the
// status alone), and the Status of a panel built now (obs_source_properties). Another filter: 0 and empty.
uint64_t ReshadeFilterResultsForCheck(obs_source *filter);
uint64_t ReshadeFilterPanelRebuildsForCheck(obs_source *filter);
std::string ReshadeFilterPanelStatusForCheck(obs_source *filter);

} // namespace yavcu
