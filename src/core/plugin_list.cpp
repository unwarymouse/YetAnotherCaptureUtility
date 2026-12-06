// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/plugin_list.h"
#include <algorithm>
#include <cctype>

namespace yavcu {

namespace {

std::string Lower(const std::string &text)
{
	std::string out = text;
	std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return out;
}

bool Contains(const std::vector<std::string> &names, const std::string &name)
{
	const std::string key = Lower(name);
	return std::any_of(names.begin(), names.end(), [&key](const std::string &n) { return Lower(n) == key; });
}

void Remove(std::vector<std::string> *names, const std::string &name)
{
	const std::string key = Lower(name);
	names->erase(std::remove_if(names->begin(), names->end(), [&key](const std::string &n) { return Lower(n) == key; }),
		     names->end());
}

std::string Trimmed(const std::string &text)
{
	const size_t first = text.find_first_not_of(" \t\r");
	if (first == std::string::npos)
		return std::string();
	const size_t last = text.find_last_not_of(" \t\r");
	return text.substr(first, last - first + 1);
}

} // namespace

const std::vector<std::string> &ObsPluginNames()
{
	// The folders under obs-studio/plugins of the vendored OBS 33 source, then plugins of older OBS versions that an
	// installed OBS may still hold in obs-plugins\64bit.
	static const std::vector<std::string> names = {
		"aja", "aja-output-ui", "asio-output-ui", "coreaudio-encoder", "decklink", "decklink-captions",
		"decklink-output-ui", "frontend-tools", "image-source", "linux-alsa", "linux-capture", "linux-jack",
		"linux-pipewire", "linux-pulseaudio", "linux-v4l2", "mac-avcapture", "mac-capture", "mac-syphon",
		"mac-videotoolbox", "mac-virtualcam", "nv-filters", "obs-browser", "obs-ffmpeg", "obs-filters", "obs-libfdk",
		"obs-nvenc", "obs-outputs", "obs-qsv11", "obs-text", "obs-transitions", "obs-vst", "obs-vst3", "obs-webrtc",
		"obs-websocket", "obs-x264", "oss-audio", "rtmp-services", "sndio", "text-freetype2", "vlc-video", "win-asio",
		"win-capture", "win-dshow", "win-wasapi",
		// Older OBS versions.
		"enc-amf", "win-mf", "win-ivcam", "obs-websocket-compat"};
	return names;
}

bool IsObsPluginName(const std::string &name)
{
	return Contains(ObsPluginNames(), name);
}

namespace {
bool g_with_encoders = true; // SetUsedObsPluginsForCheck
}

const std::vector<std::string> &UsedObsPlugins()
{
	// Plan 27: obs-x264, obs-ffmpeg, obs-nvenc, obs-qsv11 and obs-outputs, for File > Start Recording.
	static const std::vector<std::string> names = {"win-dshow", "win-wasapi", "obs-filters", "obs-vst",    "obs-vst3", "nv-filters",
							"obs-x264",  "obs-ffmpeg", "obs-nvenc",  "obs-qsv11", "obs-outputs"};
	static const std::vector<std::string> before = {"win-dshow", "win-wasapi", "obs-filters",
							"obs-vst",   "obs-vst3",   "nv-filters"};
	return g_with_encoders ? names : before;
}

void SetUsedObsPluginsForCheck(bool with_encoders)
{
	g_with_encoders = with_encoders;
}

std::vector<PluginRow> DecidePlugins(const std::vector<PluginCandidate> &found, const std::vector<std::string> &off,
				     const std::vector<std::string> &crashed)
{
	std::vector<PluginRow> rows;
	std::vector<std::string> taken; // the names an earlier candidate took
	for (const PluginCandidate &candidate : found) {
		const bool obs_name = IsObsPluginName(candidate.name);
		if (obs_name && candidate.origin == PluginOrigin::ObsInstall)
			continue; // OBS's own copy in an installed OBS's folder
		PluginRow row;
		row.plugin = candidate;
		if (obs_name || Contains(taken, candidate.name)) {
			row.state = PluginState::Duplicate;
		} else {
			taken.push_back(candidate.name);
			if (Contains(crashed, candidate.name))
				row.state = PluginState::Crashed;
			else if (Contains(off, candidate.name))
				row.state = PluginState::TurnedOff;
			else
				row.state = PluginState::Load;
		}
		rows.push_back(std::move(row));
	}
	return rows;
}

std::string PluginMarkerText(const PluginCandidate &plugin)
{
	return plugin.name + "\n" + plugin.bin_path + "\n";
}

std::string PluginMarkerName(const std::string &text)
{
	return Trimmed(text.substr(0, text.find('\n')));
}

std::string PluginStateText(const PluginRow &row)
{
	switch (row.state) {
	case PluginState::Load:
		return "not loaded yet";
	case PluginState::Loaded:
		return "loaded";
	case PluginState::TurnedOff:
		return "turned off";
	case PluginState::Crashed:
		return "closed the program while loading";
	case PluginState::Duplicate:
		return "not loaded: another plugin has the same name";
	case PluginState::ObsNotUsed:
		return "OBS's own, not used by this program";
	case PluginState::FailedToLoad:
		break;
	}
	switch (row.failure) {
	case PluginFailure::None:
		return "failed to load";
	case PluginFailure::OpenFailed:
		return "failed to load: the file, or a file it needs, could not be opened";
	case PluginFailure::NotAPlugin:
		return "failed to load: it is not an OBS plugin";
	case PluginFailure::NewerObs:
		return "failed to load: it was built for a newer OBS";
	case PluginFailure::Error:
		return "failed to load: libobs reported an error";
	case PluginFailure::StartFailed:
		return "failed to load: its start-up failed";
	}
	return "failed to load";
}

void ApplyPluginTicks(const std::vector<std::pair<std::string, bool>> &ticks, std::vector<std::string> *off,
		      std::vector<std::string> *crashed)
{
	for (const auto &[name, ticked] : ticks) {
		if (ticked) {
			Remove(off, name);
			Remove(crashed, name);
		} else if (!Contains(*off, name) && !Contains(*crashed, name)) {
			off->push_back(name);
		}
	}
}

} // namespace yavcu
