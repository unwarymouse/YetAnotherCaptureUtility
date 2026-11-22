// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

// The filter windows (plan 15): Video > Filters... and Audio > Filters... each keep one list of filters on the capture.
enum class FilterKind { Video, Audio };

// A row of a list. Ready: created (and attached to the capture while one runs). NotAvailable: its type is not registered (its
// plugin is turned off or missing), or libobs made no filter of it; its entry is kept as read. HeldBack: it closed the program
// while it was set up at an earlier start ([filters] crashed); its entry is kept as read.
enum class FilterState { Ready, NotAvailable, HeldBack };

// The steps the crash guard covers (filter_loading.txt).
enum class FilterStep { SetUp, Add, Change };

enum class FilterFileStatus { Missing, Loaded, Unreadable };

struct FilterRow {
	uint64_t id = 0;        // the engine's id of the filter in this run
	std::string name;
	std::string type_id;    // the versioned type id ("color_filter_v2")
	std::string type_name;  // the type's display name; the id when the type is not registered
	FilterState state = FilterState::Ready;
	bool enabled = true;    // the tick
};

struct FilterType {
	std::string id;   // versioned
	std::string name; // display name
};

const char *FilterKindName(FilterKind kind); // "video", "audio"
bool ParseFilterKind(const std::string &text, FilterKind *kind);
const char *FilterStepName(FilterStep step); // "set up", "add", "change"
bool ParseFilterStep(const std::string &text, FilterStep *step);

// Names. A name is trimmed (spaces, tabs and line breaks at both ends); an empty one is no name. Names compare exactly.
std::string TrimmedFilterName(const std::string &text);
bool FilterNameTaken(const std::vector<std::string> &names, const std::string &name);
// A new filter's name: base (trimmed; "Filter" when empty) when it is free, else "base 2", "base 3", ... the first that is free.
std::string UniqueFilterName(const std::string &base, const std::vector<std::string> &names);

// The Add menu: sorted by display name without case, then by id.
void SortFilterTypes(std::vector<FilterType> *types);
// Whether a type belongs in a window's Add menu. output_flags are libobs's OBS_SOURCE_* bits (passed as a number, so this file
// needs no OBS header): video (1 << 0) for the video window, audio (1 << 1) for the audio window, and neither CAP_DISABLED
// (1 << 10, also CAP_OBSOLETE) nor DEPRECATED (1 << 8). The program's own types (yavcu_frame_tap, yavcu_frame_tap_sync,
// yavcu_sync_beep, yavcu_filter_timer) are never listed.
bool ListedFilterType(FilterKind kind, const std::string &id, uint32_t output_flags);

// A move of a row by delta (-1 up, +1 down) in a list of count rows: false when it would leave the list.
bool MovedPosition(size_t count, size_t position, int delta, size_t *to);

// Which rows of the two lists are attached to the capture source, and how many of the program's filters were added after
// them (the self-test's timer). The program's own filters added before them (the frame tap, the sync beep) need no count:
// libobs inserts each added filter at index 0, so those stay at the end of the array, after every user filter.
struct ChainLayout {
	size_t outer = 0;
	std::vector<bool> video; // per row of the video list
	std::vector<bool> audio; // per row of the audio list
};
// The index obs_source_filter_set_index takes for the row at `position` of its kind's list, so that the attached user filters
// are in the order libobs would have after adding them one by one: the video list's in order, then the audio list's. -1 when
// that row is not attached (or does not exist).
int ChainIndex(const ChainLayout &layout, FilterKind kind, size_t position);

// [filters] crashed items and the marker: a name's '%', ',', CR and LF as %25, %2C, %0D and %0A.
std::string EncodeFilterName(const std::string &name);
std::string DecodeFilterName(const std::string &text);
std::string CrashedFilterItem(FilterKind kind, const std::string &name); // "video:<encoded name>"
bool ParseCrashedFilterItem(const std::string &item, FilterKind *kind, std::string *name);
bool IsFilterHeldBack(const std::vector<std::string> &crashed, FilterKind kind, const std::string &name);
std::vector<std::string> WithoutCrashedFilter(const std::vector<std::string> &crashed, FilterKind kind, const std::string &name);

// filter_loading.txt: the step, the kind, the (encoded) name and the type id, one per line.
struct FilterMarker {
	FilterStep step = FilterStep::SetUp;
	FilterKind kind = FilterKind::Video;
	std::string name;
	std::string type_id;
};
std::string FilterMarkerText(const FilterMarker &marker);
bool ParseFilterMarker(const std::string &text, FilterMarker *marker);
// The decision at start for a marker left by a crash: the [filters] crashed item it adds (the filter is held back) for the step
// "set up"; empty for "add" (the new filter was never written to filters.json) and "change" (filters.json holds the settings
// from before the change, which were set up at the last start).
std::string HeldBackItem(const FilterMarker &marker);

// Texts.
std::string FilterRowText(const FilterRow &row);    // "<name>", "<name> (not available)", "<name> (closed the program while starting)"
std::string FilterStateName(FilterState state);     // "ready", "not available", "held back" (the checks' output)
std::string FilterCrashNoticeTitle(FilterStep step);
// The notice for a marker taken at start; type_name is the type's display name (the id when empty) for the step "add".
std::string FilterCrashNoticeText(const FilterMarker &marker, const std::string &type_name);
std::string FilterFileNoticeTitle();
std::string FilterFileNoticeText(bool kept); // kept: the file was kept as filters.bad.json

} // namespace yavcu
