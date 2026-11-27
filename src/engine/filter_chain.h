// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "core/filter_rules.h"

struct obs_source;

namespace yavcu {

// The user's filters (plan 15). Owns one reference to each filter source, apart from the capture source. attachTo adds them to
// a new capture source after the program's own filters (the frame tap's, on a source of asynchronous video only, and the sync
// beep), in their lists' order (the video list, then the audio list), and detach removes them before the source goes, so a
// change of the capture keeps them and their state.
// Every move keeps each user filter between the program's own filters and the timer (core/filter_rules.h, ChainIndex).
// Every step that runs a filter's own code to set it up or change it (create, update, filter_add, rename, enable) is guarded by
// the marker file (Impl::guarded in filter_chain.cpp). Owner thread only (the UI thread), as OBS's filters window does it.
class FilterChain {
public:
	FilterChain();
	~FilterChain();
	FilterChain(const FilterChain &) = delete;
	FilterChain &operator=(const FilterChain &) = delete;

	// After the plugins are loaded: the timer's type and source, and the tick callback the guard counts ticks with.
	void install();
	// Before obs_shutdown: detaches and releases every filter and the timer.
	void uninstall();
	// Replaces the lists with the filters of file_path: each set up under the guard (step "set up"), in the file's order; a
	// filter in `crashed` is held back and one of a type that is not registered is not available (both keep their entries as
	// read). An unreadable file is renamed to filters.bad.json (*kept_bad: that worked) and the lists stay empty. marker_path
	// (empty: no guard) is the guard's file for this and every later step.
	FilterFileStatus load(const std::string &file_path, const std::string &marker_path, const std::vector<std::string> &crashed,
			      bool *kept_bad);
	bool save(const std::string &path) const;
	// The text save would write (FilterFileText of the same entries).
	std::string text() const;
	// After the frame tap; each filter_add is a "set up" step. The video filters (and the timer) go on `video`, the audio filters
	// on `audio` (plan 21, decision 3): the same source for a capture card or the test pattern, the application audio source for
	// a window or display with sound. Without sound the engine passes the video source itself as `audio`: libobs refuses an
	// audio filter on a source without sound (without saying so), and the audio filters are then held unattached.
	void attachTo(obs_source *video, obs_source *audio);
	void detach();

	// The display name of a type; the id when it is not registered.
	static std::string typeName(const std::string &type_id);
	std::vector<FilterType> types(FilterKind kind) const;
	std::vector<FilterRow> rows(FilterKind kind) const;
	// A new filter of the type at the end of its list, named after the type's display name (step "add"): its id, 0 when the
	// type is not a listed filter type of that kind.
	uint64_t add(FilterKind kind, const std::string &type_id);
	void remove(uint64_t id);
	bool rename(uint64_t id, const std::string &name); // Ready rows; false when the name is empty or taken
	void setEnabled(uint64_t id, bool enabled);        // Ready rows
	bool move(uint64_t id, int delta);                 // -1 up, +1 down; false at an end of the list
	bool changeSettings(uint64_t id, const std::string &settings_json); // obs_source_update (step "change"); false: not applied
	bool resetSettings(uint64_t id);                   // every value back to its default (step "change"); false: not applied
	bool retry(uint64_t id);                           // Try Again on a HeldBack row (step "set up"): true when it is Ready
	obs_source *source(uint64_t id) const;             // Ready rows; null otherwise

	// F7 and F8 (2026-11-20): every user filter of a kind off the source and on it again at once, for a before and after. Off
	// detaches the kind's filters (each filter's own enabled flag, its place in the list and its settings stay, so a save writes
	// them as they are); on attaches them again in their list's order, behind the program's own filters, each attach a "set
	// up" step as at a source change. While a kind is off, an Add, a Try Again, a load and a new source attach none of its
	// filters. For the session only: a new chain starts with both kinds on.
	void setKindOn(FilterKind kind, bool on);
	bool kindOn(FilterKind kind) const;

	// The self-test's figure: the graphics-card time of the drawing of the capture with its filters (the timer filter wraps it).
	void setTiming(bool on);
	void timingTotals(uint64_t *frames, uint64_t *total_ns) const;
	// Checks: the names of the filters on the source, in the order applied (then those on a separate sound source); a filter's
	// settings (user values) as JSON.
	std::vector<std::string> attachedNames() const;
	std::string settingsJson(uint64_t id) const;

	struct Impl; // public only so the file-local libobs callbacks in filter_chain.cpp can name it

private:
	std::unique_ptr<Impl> d;
};

} // namespace yavcu
