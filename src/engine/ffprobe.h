// SPDX-License-Identifier: GPL-2.0-or-later
// Plan 27: reads a recording with ffprobe (from the OBS dependency pack), for the record check and the live check's --record.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace yavcu {

// One stream of a file as ffprobe reads it. width, height and frames are 0 for an audio stream; duration is -1 when ffprobe gives
// none (MKV keeps it in the stream's DURATION tag, MP4 and AVI in the stream).
struct ProbeStream {
	std::string type;
	std::string codec;
	int width = 0;
	int height = 0;
	long frames = 0;
	double duration = -1.0;
	double start = -1e9; // start_time in seconds; -1e9 when ffprobe gives none
};

// Runs ffprobe on the file without a window, its output through a pipe, for at most 30 s; frames are counted by reading the file.
// The streams in the file's order; none when ffprobe could not be run or read the file. `say` (may be empty) is given what ffprobe
// printed that is not a stream's value, and the reasons it could not run.
std::vector<ProbeStream> ProbeFile(const std::wstring &ffprobe_path, const std::string &file_path,
				   const std::function<void(const std::string &)> &say = nullptr);

// The ffprobe of the OBS dependency pack: obs-studio\.deps\obs-deps-20*-x64\bin\ffprobe.exe, looked for in the folder and in each of
// the folders above it (the program runs from <repo>\dist\bin\64bit, the pack is in <repo>). The newest pack when there are several;
// empty when none is found.
std::wstring FindFfprobe(const std::wstring &program_folder);

} // namespace yavcu
