// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace yavcu {

// Where a plugin was found (plan 14).
enum class PluginOrigin {
	Obs,         // OBS's own, shipped in dist\core\<name>\<name>.dll
	ProgramData, // %ProgramData%\obs-studio\plugins\<name>\bin\64bit\<name>.dll
	ObsInstall,  // <installed OBS>\obs-plugins\64bit\<name>.dll (the legacy layout)
	CheckFolder, // checks only: a folder in the %ProgramData% layout, searched instead of the two above
};

enum class PluginState {
	Load,         // to be loaded (DecidePlugins); Loaded or FailedToLoad once tried
	Loaded,
	TurnedOff,    // its name is in [plugins] off
	FailedToLoad, // see PluginFailure
	Crashed,      // its name is in [plugins] crashed: it closed the program while loading
	Duplicate,    // another plugin has the same name (an earlier one, or one of OBS's own)
	ObsNotUsed,   // OBS's own, not on the program's list
};

enum class PluginFailure { None, OpenFailed, NotAPlugin, NewerObs, Error, StartFailed };

struct PluginCandidate {
	std::string name;      // the DLL's file name without ".dll", as found
	std::string bin_path;  // the DLL
	std::string data_path; // its data folder
	PluginOrigin origin = PluginOrigin::ProgramData;
};

struct PluginRow {
	PluginCandidate plugin;
	PluginState state = PluginState::Load;
	PluginFailure failure = PluginFailure::None;
	bool third_party() const { return plugin.origin != PluginOrigin::Obs; }
	// The Plugins dialog shows a Load tick for third-party rows that are not duplicates.
	bool has_tick() const { return third_party() && state != PluginState::Duplicate; }
};

// OBS's own plugin names: the folders under obs-studio/plugins of the vendored OBS source, and plugins older OBS versions
// installed into obs-plugins\64bit. IsObsPluginName compares without case.
const std::vector<std::string> &ObsPluginNames();
bool IsObsPluginName(const std::string &name);
// The OBS plugins this program loads (libobs's safe list). Plan 27 added OBS's encoders and file outputs.
const std::vector<std::string> &UsedObsPlugins();
// Checks only (plan 27, decision 8): false gives the list of before plan 27 (without the encoder plugins) to the next
// UsedObsPlugins() calls, to time the start-up both ways; true (the default) the real list.
void SetUsedObsPluginsForCheck(bool with_encoders);

// Each third-party candidate's state, in the order given. A candidate from ObsInstall named like one of OBS's own is left
// out (it is OBS's own copy). One from elsewhere named like OBS's own, or named like an earlier candidate (whatever that
// one's state), is Duplicate. Otherwise a name in `crashed` is Crashed, else one in `off` is TurnedOff, else Load. Names
// compare without case.
std::vector<PluginRow> DecidePlugins(const std::vector<PluginCandidate> &found, const std::vector<std::string> &off,
				     const std::vector<std::string> &crashed);

// The text of the crash marker file (plugin_loading.txt): the name and the DLL path, one per line.
std::string PluginMarkerText(const PluginCandidate &plugin);
// The name in a marker's text (its first line, trimmed); empty when there is none.
std::string PluginMarkerName(const std::string &text);

// The Plugins dialog's State column.
std::string PluginStateText(const PluginRow &row);

// The [plugins] lists after the dialog, for each row with a tick (its name, and whether it is ticked). Ticked: the name
// leaves `off` and `crashed`. Not ticked: the name is added to the end of `off`, unless it is in `off` or `crashed` already.
// Names compare without case.
void ApplyPluginTicks(const std::vector<std::pair<std::string, bool>> &ticks, std::vector<std::string> *off,
		      std::vector<std::string> *crashed);

} // namespace yavcu
