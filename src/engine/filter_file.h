// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>
#include "core/filter_rules.h"

namespace yavcu {

// filters.json (plan 15): {"filters": [ ... ]}, each entry what obs_save_source writes for a filter, the video list's filters
// first, then the audio list's. Read and written through libobs's obs_data (no engine start needed), so an entry comes back
// exactly as libobs wrote it, also one of a type that is not registered.
struct SavedFilter {
	FilterKind kind = FilterKind::Video;
	bool kind_saved = false; // the entry's private_settings hold "yavcu_kind"
	std::string name;
	std::string type_id;     // versioned_id, or id when the entry has none
	std::string json;        // the entry (obs_data_get_json)
};

// Missing: no file. Unreadable: not JSON, no "filters" array, or an entry without a name or a type (*out stays empty). Names
// are trimmed (spaces, tabs, line breaks), in SavedFilter::name and in the entry's JSON; a name that is empty after trimming
// counts as none.
FilterFileStatus ReadFilterFile(const std::string &path, std::vector<SavedFilter> *out);
// The file's text for these entries (each a JSON object), indented as OBS writes its scene collections.
std::string FilterFileText(const std::vector<std::string> &entries);
// Writes it through a temporary file that then replaces the old one.
bool WriteFilterFile(const std::string &path, const std::vector<std::string> &entries);
// <folder>\filters.bad.json for <folder>\filters.json.
std::string BadFilterFilePath(const std::string &path);
// Renames an unreadable file to BadFilterFilePath, replacing an older one.
bool KeepBadFilterFile(const std::string &path);

} // namespace yavcu
