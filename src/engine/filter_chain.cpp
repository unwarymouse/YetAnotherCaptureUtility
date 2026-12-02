// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/filter_chain.h"
#include <windows.h>
#include <obs.h>
#include <graphics/graphics.h>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <thread>
#include <utility>
#include "core/clock.h"
#include "engine/filter_file.h"
#include "engine/win_file.h"
#include "reshade/reshade_filter.h"

namespace yavcu {

namespace {

constexpr const char *kTimerId = "yavcu_filter_timer";
constexpr size_t kTimerSlots = 8;
// A step on a video filter waits for the graphics thread's next ticks at most this long (the canvas runs at 120 fps).
constexpr uint64_t kTickWaitNs = 250'000'000ull;
// A ReShade filter's step keeps its marker at most this long after the step while the filter compiles (the final review's I1).
constexpr uint64_t kHoldNs = 5'000'000'000ull;

// Whether the filter behind a weak reference is a ReShade filter with a compile or a runtime's creation pending.
bool HeldFilterBusy(obs_weak_source_t *weak)
{
	obs_source_t *filter = obs_weak_source_get_source(weak);
	const bool busy = filter && ReshadeFilterBusy(filter);
	obs_source_release(filter);
	return busy;
}

void DeleteMarker(const std::string &path, const std::string &name)
{
	if (DeleteFileW(Wide(path).c_str()))
		return;
	const DWORD error = GetLastError();
	if (error != ERROR_FILE_NOT_FOUND)
		blog(LOG_WARNING, "filters: the crash guard's file %s could not be deleted (error %lu); the next start will blame %s",
		     path.c_str(), (unsigned long)error, name.c_str());
}

// Whether libobs lists the id as a filter type (a registered type that is not a filter, such as a capture source, is not one).
bool IsFilterType(const std::string &id)
{
	const char *type = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &type); ++i)
		if (type && id == type)
			return true;
	return false;
}

// The program's own hidden filters: never created from a file, like a type that is not registered.
bool IsOwnType(const std::string &id)
{
	return id == "yavcu_frame_tap" || id == "yavcu_sync_beep" || id == kTimerId;
}

std::string TypeName(const std::string &id)
{
	const char *name = obs_source_get_display_name(id.c_str());
	return name && *name ? std::string(name) : id;
}

// libobs runs the update of a source with video at its next tick on the graphics thread, not in obs_source_update
// (obs-source.c: obs_source_update and obs_source_video_tick).
bool HasVideo(const std::string &type_id)
{
	return (obs_get_source_output_flags(type_id.c_str()) & OBS_SOURCE_VIDEO) != 0;
}

void SetKind(obs_source_t *filter, FilterKind kind)
{
	obs_data_t *priv = obs_source_get_private_settings(filter);
	obs_data_set_string(priv, "yavcu_kind", FilterKindName(kind));
	obs_data_release(priv);
}

void CollectName(obs_source_t *, obs_source_t *filter, void *param)
{
	const char *name = obs_source_get_name(filter);
	static_cast<std::vector<std::string> *>(param)->push_back(name ? name : "");
}

// The timer (the self-test's figure): an effect filter attached outermost while timing is on. Its draw wraps the drawing of
// the capture with the filters below it in timestamp queries; a slot is read kTimerSlots frames after it was timed, when the
// graphics card has long finished it, so gs_timer_get_data (which waits for its result) does not wait.
struct TimerSlot {
	gs_timer_range_t *range = nullptr;
	gs_timer_t *timer = nullptr;
	bool pending = false;
};

struct TimerData {
	explicit TimerData(obs_source_t *s) : source(s) {}
	obs_source_t *source;
	std::array<TimerSlot, kTimerSlots> slots{};
	size_t next = 0;                   // graphics thread
	std::atomic<uint64_t> frames{0};   // read from any thread
	std::atomic<uint64_t> total_ns{0};
};

const char *TimerName(void *)
{
	return "YAVCU filter timer";
}

void *TimerCreate(obs_data_t *, obs_source_t *source)
{
	return new TimerData(source);
}

void TimerDestroy(void *data)
{
	TimerData *t = static_cast<TimerData *>(data);
	obs_enter_graphics();
	for (TimerSlot &slot : t->slots) {
		if (slot.timer)
			gs_timer_destroy(slot.timer);
		if (slot.range)
			gs_timer_range_destroy(slot.range);
	}
	obs_leave_graphics();
	delete t;
}

// Inside the graphics context (libobs draws the filters there).
void TimerRender(void *data, gs_effect_t *)
{
	TimerData *t = static_cast<TimerData *>(data);
	TimerSlot &slot = t->slots[t->next];
	t->next = (t->next + 1) % kTimerSlots;
	if (slot.pending) {
		uint64_t ticks = 0, frequency = 0;
		bool disjoint = true;
		if (gs_timer_get_data(slot.timer, &ticks) && gs_timer_range_get_data(slot.range, &disjoint, &frequency) && !disjoint &&
		    frequency) {
			t->total_ns += (uint64_t)((double)ticks * 1e9 / (double)frequency);
			++t->frames;
		}
		slot.pending = false;
	}
	if (!slot.range)
		slot.range = gs_timer_range_create();
	if (!slot.timer)
		slot.timer = gs_timer_create();
	const bool timed = slot.range && slot.timer;
	if (timed) {
		gs_timer_range_begin(slot.range);
		gs_timer_begin(slot.timer);
	}
	if (obs_filter_get_parent(t->source)) // libobs's skip reads the parent unchecked; a removal clears it at any time
		obs_source_skip_video_filter(t->source);
	if (timed) {
		gs_timer_end(slot.timer);
		gs_timer_range_end(slot.range);
		slot.pending = true;
	}
}

} // namespace

struct FilterChain::Impl {
	struct Entry {
		uint64_t id = 0;
		FilterKind kind = FilterKind::Video;
		std::string name;
		std::string type_id;
		FilterState state = FilterState::Ready;
		obs_source_t *source = nullptr; // Ready: one reference
		obs_data_t *saved = nullptr;    // NotAvailable and HeldBack: the entry as read, one reference
		bool attached = false;
	};
	std::vector<Entry> video;
	std::vector<Entry> audio;
	// The sources the filters are on (plan 21, decision 3): the video filters and the timer on the video source, the audio
	// filters on the source that carries the sound. For a capture card (or the test pattern) both are its own source; for a window
	// the sound is the application audio source, and null without sound (the audio filters then stay unattached).
	obs_source_t *video_parent = nullptr;
	obs_source_t *audio_parent = nullptr;
	obs_source_t *timer = nullptr;
	bool timing = false;
	bool timer_attached = false;
	bool video_off = false; // FilterChain::setKindOn
	bool audio_off = false;
	bool installed = false;
	std::string marker_path;
	uint64_t next_id = 1;
	std::atomic<uint64_t> ticks{0}; // counted by the tick callback on the graphics thread

	// The final review's I1: a ReShade filter compiles on its own worker and makes its runtime at a later frame, after its step
	// ended. Its step then leaves the marker on disk, held: the holder thread deletes it when the filter has nothing pending
	// (ReshadeFilterBusy), or kHoldNs after the step, so the window's thread never waits for a compile. The next step takes the
	// marker over; when it ends with nothing of its own pending while the held filter still compiles, the held filter's marker is
	// written back and held again.
	struct Hold {
		obs_weak_source_t *filter = nullptr; // null: nothing is held
		std::string path, text, name;
		bool flush = false;
		uint64_t deadline_ns = 0;
	};
	std::mutex hold_mutex;
	std::condition_variable hold_wake;
	Hold hold;               // under hold_mutex
	uint64_t hold_serial = 0; // under hold_mutex: changes whenever `hold` is taken or set
	bool hold_stop = false;  // under hold_mutex
	std::thread holder;      // started at the first hold

	void dropHold(Hold &h)
	{
		if (h.filter)
			obs_weak_source_release(h.filter);
		h = Hold();
	}

	// This step's marker replaces the held one: the holder no longer deletes it.
	Hold takeHold()
	{
		std::lock_guard<std::mutex> lock(hold_mutex);
		Hold h = std::move(hold);
		hold = Hold();
		++hold_serial;
		return h;
	}

	void startHold(Hold h)
	{
		{
			std::lock_guard<std::mutex> lock(hold_mutex);
			hold = std::move(h);
			++hold_serial;
			if (!holder.joinable()) {
				hold_stop = false;
				holder = std::thread([this] { holdLoop(); });
			}
		}
		hold_wake.notify_all();
	}

	void holdLoop()
	{
		std::unique_lock<std::mutex> lock(hold_mutex);
		for (;;) {
			hold_wake.wait(lock, [this] { return hold_stop || hold.filter; });
			if (hold_stop)
				return;
			const uint64_t serial = hold_serial;
			obs_weak_source_t *weak = hold.filter;
			obs_weak_source_addref(weak);
			lock.unlock(); // the filter's own locks are taken without the hold's
			const bool busy = HeldFilterBusy(weak);
			obs_weak_source_release(weak);
			lock.lock();
			if (hold_serial != serial || !hold.filter)
				continue; // a step took it over meanwhile
			const bool late = NowNs() >= hold.deadline_ns;
			if (busy && !late) {
				hold_wake.wait_for(lock, std::chrono::milliseconds(5));
				continue;
			}
			if (late)
				blog(LOG_WARNING, "filters: %s still had a compile pending %llu s after its step; the crash guard's file is deleted",
				     hold.name.c_str(), (unsigned long long)(kHoldNs / 1'000'000'000ull));
			DeleteMarker(hold.path, hold.name);
			dropHold(hold);
			++hold_serial;
		}
	}

	// Ends a hold as a step would (the program goes on normally): its marker is deleted. With stop, the holder thread ends too.
	void endHold(bool stop)
	{
		Hold h = takeHold();
		if (h.filter)
			DeleteMarker(h.path, h.name);
		dropHold(h);
		if (!stop)
			return;
		{
			std::lock_guard<std::mutex> lock(hold_mutex);
			hold_stop = true;
		}
		hold_wake.notify_all();
		if (holder.joinable())
			holder.join();
	}

	std::vector<Entry> &list(FilterKind kind) { return kind == FilterKind::Video ? video : audio; }
	const std::vector<Entry> &list(FilterKind kind) const { return kind == FilterKind::Video ? video : audio; }
	bool kindOff(FilterKind kind) const { return kind == FilterKind::Video ? video_off : audio_off; }
	obs_source_t *parent(FilterKind kind) const { return kind == FilterKind::Video ? video_parent : audio_parent; }

	Entry *find(uint64_t id, size_t *position = nullptr)
	{
		for (std::vector<Entry> *l : {&video, &audio}) {
			for (size_t i = 0; i < l->size(); ++i) {
				if ((*l)[i].id == id) {
					if (position)
						*position = i;
					return &(*l)[i];
				}
			}
		}
		return nullptr;
	}
	const Entry *find(uint64_t id) const { return const_cast<Impl *>(this)->find(id); }

	std::vector<std::string> names(FilterKind kind, uint64_t except = 0) const
	{
		std::vector<std::string> out;
		for (const Entry &e : list(kind))
			if (e.id != except)
				out.push_back(e.name);
		return out;
	}

	// The filters on the parent of `kind`: on one source both lists' (and the timer), on separate sources that kind's alone
	// (the timer is on the video source).
	ChainLayout layout(FilterKind kind) const
	{
		const bool shared = video_parent == audio_parent;
		const bool with_video = shared || kind == FilterKind::Video;
		const bool with_audio = shared || kind == FilterKind::Audio;
		ChainLayout l;
		l.outer = timer_attached && with_video ? 1 : 0;
		for (const Entry &e : video)
			l.video.push_back(e.attached && with_video);
		for (const Entry &e : audio)
			l.audio.push_back(e.attached && with_audio);
		return l;
	}

	// Waits until `count` ticks have started after this call: when the second one starts, the source pass of the first one,
	// which runs every update counted before it, has ended.
	void waitTicks(uint64_t count)
	{
		const uint64_t start = ticks.load();
		const uint64_t deadline = NowNs() + kTickWaitNs;
		while (ticks.load() < start + count && NowNs() < deadline)
			Sleep(1);
		if (ticks.load() < start + count)
			blog(LOG_WARNING, "filters: the graphics thread did not tick %llu times within %llu ms; the step ends without waiting",
			     (unsigned long long)count, (unsigned long long)(kTickWaitNs / 1'000'000ull));
	}

	// One guarded step: the marker (plan 15's crash guard) is written before `work` and deleted after it. A step that created
	// or updated a filter with video (video_work) ends only when the graphics thread has ticked twice since, because libobs runs
	// such a filter's update at its next tick. Without a marker path the step runs unguarded. `filter` is the step's filter once
	// `work` ran (the variable `work` sets, for a step that creates it). A step on a ReShade filter always waits for the two ticks
	// (its update, its first frame after the step), then leaves its marker held while the filter compiles or makes its runtime
	// (Hold, the final review's I1).
	template<typename Work>
	void guarded(FilterStep step, const Entry &e, bool video_work, obs_source_t *const &filter, Work &&work)
	{
		const bool reshade = e.type_id == kReshadeFilterId;
		Hold previous = takeHold();
		bool written = false;
		Hold mine;
		if (!marker_path.empty()) {
			FilterMarker marker;
			marker.step = step;
			marker.kind = e.kind;
			marker.name = e.name;
			marker.type_id = e.type_id;
			mine.path = marker_path;
			mine.text = FilterMarkerText(marker);
			mine.name = e.name;
			mine.flush = step != FilterStep::Change;
			written = WriteMarker(mine.path, mine.text, mine.flush);
			if (!written)
				blog(LOG_WARNING, "filters: the crash guard's file %s could not be written; the step \"%s\" of %s runs without it",
				     marker_path.c_str(), FilterStepName(step), e.name.c_str());
		}
		work();
		if (written && (video_work || reshade))
			waitTicks(2);
		if (!written) {
			if (previous.filter)
				startHold(std::move(previous)); // the file is as the held step left it, or as far as this write got
			return;
		}
		if (reshade && filter && ReshadeFilterBusy(filter)) {
			dropHold(previous);
			mine.filter = obs_source_get_weak_source(filter);
			mine.deadline_ns = NowNs() + kHoldNs;
			startHold(std::move(mine));
			return;
		}
		if (previous.filter && NowNs() < previous.deadline_ns && HeldFilterBusy(previous.filter) &&
		    WriteMarker(previous.path, previous.text, previous.flush)) {
			startHold(std::move(previous));
			return;
		}
		dropHold(previous);
		DeleteMarker(marker_path, e.name);
	}

	// Puts an attached filter at its place among the attached ones (libobs added it at index 0).
	void place(Entry &e, size_t position)
	{
		obs_source_t *p = parent(e.kind);
		if (!p || !e.attached)
			return;
		const int index = ChainIndex(layout(e.kind), e.kind, position);
		if (index >= 0)
			obs_source_filter_set_index(p, e.source, (size_t)index);
	}

	// Not while the filter's kind is off (setKindOn): it is attached when the kind is turned on.
	void attach(Entry &e, size_t position)
	{
		obs_source_t *p = parent(e.kind);
		if (!p || e.state != FilterState::Ready || e.attached || kindOff(e.kind))
			return;
		guarded(FilterStep::SetUp, e, false, e.source, [&] { obs_source_filter_add(p, e.source); });
		// libobs refuses a filter the source cannot take (an audio filter on a source without sound) without saying so.
		e.attached = obs_source_filter_get_index(p, e.source) >= 0;
		place(e, position);
	}

	void detachEntry(Entry &e)
	{
		obs_source_t *p = parent(e.kind);
		if (p && e.attached)
			obs_source_filter_remove(p, e.source);
		e.attached = false;
	}

	// Creates a filter from its saved entry (step "set up") and attaches it while a source is there. NotAvailable when libobs
	// made no filter of it.
	void setUp(Entry &e, size_t position, obs_data_t *data)
	{
		// obs_load_source also creates every item of an entry's "filters" array, of any type, as a filter of this filter
		// (obs.c, obs_load_source_type), past the checks of load and retry: a hand-edited entry could open a capture device
		// so. A filter's entry never has one (OBS writes it for sources only), so it is dropped.
		if (obs_data_has_user_value(data, "filters")) {
			obs_data_erase(data, "filters");
			blog(LOG_WARNING, "filters: the entry of %s (%s) has filters of its own; they are dropped", e.name.c_str(),
			     e.type_id.c_str());
		}
		obs_source_t *created = nullptr;
		guarded(FilterStep::SetUp, e, HasVideo(e.type_id), created, [&] { created = obs_load_source(data); });
		if (created && obs_source_get_type(created) != OBS_SOURCE_TYPE_FILTER) {
			obs_source_release(created);
			created = nullptr;
		}
		if (!created) {
			e.state = FilterState::NotAvailable;
			obs_data_addref(data);
			e.saved = data;
			blog(LOG_WARNING, "filters: %s (%s) could not be set up; its entry is kept", e.name.c_str(), e.type_id.c_str());
			return;
		}
		SetKind(created, e.kind);
		e.source = created;
		e.state = FilterState::Ready;
		attach(e, position);
	}

	// After a filter is taken out of a chain, the frame libobs's graphics thread may be drawing still reaches it through the
	// chain's raw filter_target pointers (obs_source_video_render(target) takes a reference from its control block, which
	// obs_source_release frees at once): the release waits for that frame to end (the graphics thread holds the graphics
	// context for a whole frame).
	static void WaitForFrame()
	{
		if (!obs_initialized())
			return;
		obs_enter_graphics();
		obs_leave_graphics();
	}

	void release(Entry &e, bool wait_for_frame = true)
	{
		const bool was_attached = e.attached;
		detachEntry(e);
		if (was_attached && wait_for_frame)
			WaitForFrame();
		if (e.source)
			obs_source_release(e.source);
		if (e.saved)
			obs_data_release(e.saved);
		e.source = nullptr;
		e.saved = nullptr;
	}

	void attachTimer()
	{
		if (!video_parent || !timer || !timing || timer_attached)
			return;
		obs_source_filter_add(video_parent, timer); // at index 0: outside every user filter
		timer_attached = obs_source_filter_get_index(video_parent, timer) >= 0;
	}

	void detachTimer()
	{
		if (video_parent && timer_attached)
			obs_source_filter_remove(video_parent, timer);
		timer_attached = false;
	}

	void clear()
	{
		detachTimer();
		for (std::vector<Entry> *l : {&video, &audio})
			for (Entry &e : *l)
				detachEntry(e);
		WaitForFrame(); // once for all (release)
		for (std::vector<Entry> *l : {&video, &audio}) {
			for (Entry &e : *l)
				release(e, false);
			l->clear();
		}
	}

	TimerData *timerData() const { return timer ? static_cast<TimerData *>(obs_obj_get_data(timer)) : nullptr; }
};

namespace {

void OnTick(void *param, float)
{
	++static_cast<FilterChain::Impl *>(param)->ticks;
}

} // namespace

FilterChain::FilterChain() : d(std::make_unique<Impl>()) {}

FilterChain::~FilterChain()
{
	uninstall();
	d->endHold(true);
}

void FilterChain::install()
{
	if (d->installed)
		return;
	obs_source_info info = {};
	info.id = kTimerId;
	info.type = OBS_SOURCE_TYPE_FILTER;
	// Hidden from every list. SRGB: a pass-through wrapper must not turn linear sRGB off for the filters it wraps.
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CAP_DISABLED | OBS_SOURCE_SRGB;
	info.get_name = TimerName;
	info.create = TimerCreate;
	info.destroy = TimerDestroy;
	info.video_render = TimerRender;
	obs_register_source(&info);
	d->timer = obs_source_create_private(kTimerId, "YAVCU filter timer", nullptr);
	obs_add_tick_callback(OnTick, d.get());
	d->installed = true;
}

void FilterChain::uninstall()
{
	if (!d->installed)
		return;
	d->endHold(true); // a normal end: no filter is to blame
	d->clear();
	d->video_parent = nullptr;
	d->audio_parent = nullptr;
	obs_remove_tick_callback(OnTick, d.get());
	if (d->timer) {
		obs_source_release(d->timer);
		d->timer = nullptr;
	}
	d->timing = false;
	d->installed = false;
}

FilterFileStatus FilterChain::load(const std::string &file_path, const std::string &marker_path,
				   const std::vector<std::string> &crashed, bool *kept_bad)
{
	d->endHold(false);
	d->clear();
	d->marker_path = marker_path;
	if (kept_bad)
		*kept_bad = false;
	std::vector<SavedFilter> saved;
	const FilterFileStatus status = ReadFilterFile(file_path, &saved);
	if (status == FilterFileStatus::Unreadable) {
		const bool kept = KeepBadFilterFile(file_path);
		if (kept_bad)
			*kept_bad = kept;
		blog(LOG_WARNING, "filters: %s could not be read; %s; no filter is used", file_path.c_str(),
		     kept ? "it is kept as filters.bad.json" : "it could not be kept as filters.bad.json");
		d->attachTimer();
		return status;
	}
	for (const SavedFilter &s : saved) {
		Impl::Entry e;
		e.id = d->next_id++;
		e.name = s.name;
		e.type_id = s.type_id;
		e.kind = s.kind;
		// The program's own types are not available either: TapCreate would hand out the one global instance a second time.
		const bool known = IsFilterType(s.type_id) && !IsOwnType(s.type_id);
		if (!s.kind_saved && known) {
			const uint32_t flags = obs_get_source_output_flags(s.type_id.c_str());
			e.kind = (flags & OBS_SOURCE_AUDIO) && !(flags & OBS_SOURCE_VIDEO) ? FilterKind::Audio : FilterKind::Video;
		}
		obs_data_t *data = obs_data_create_from_json(s.json.c_str());
		if (!data)
			continue; // cannot happen: the text is libobs's own
		std::vector<Impl::Entry> &l = d->list(e.kind);
		const bool held_back = IsFilterHeldBack(crashed, e.kind, e.name);
		if (held_back || !known) {
			e.state = held_back ? FilterState::HeldBack : FilterState::NotAvailable;
			e.saved = data; // the reference is the entry's
			l.push_back(std::move(e));
		} else {
			l.push_back(std::move(e));
			d->setUp(l.back(), l.size() - 1, data);
			obs_data_release(data);
		}
		const Impl::Entry &added = l.back();
		blog(LOG_INFO, "filters: %s filter %s (%s): %s", FilterKindName(added.kind), added.name.c_str(), added.type_id.c_str(),
		     FilterStateName(added.state).c_str());
	}
	d->attachTimer();
	return status;
}

namespace {

std::vector<std::string> SavedEntries(const FilterChain::Impl &d)
{
	std::vector<std::string> entries;
	for (const std::vector<FilterChain::Impl::Entry> *l : {&d.video, &d.audio}) {
		for (const FilterChain::Impl::Entry &e : *l) {
			obs_data_t *data = e.source ? obs_save_source(e.source) : e.saved;
			if (!data)
				continue;
			const char *json = obs_data_get_json(data);
			if (json)
				entries.push_back(json);
			if (e.source)
				obs_data_release(data);
		}
	}
	return entries;
}

} // namespace

bool FilterChain::save(const std::string &path) const
{
	return WriteFilterFile(path, SavedEntries(*d));
}

std::string FilterChain::text() const
{
	return FilterFileText(SavedEntries(*d));
}

void FilterChain::attachTo(obs_source *video, obs_source *audio)
{
	detach();
	d->video_parent = video;
	d->audio_parent = audio;
	if (!video && !audio)
		return;
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio}) {
		std::vector<Impl::Entry> &l = d->list(kind);
		for (size_t i = 0; i < l.size(); ++i)
			d->attach(l[i], i);
	}
	d->attachTimer();
}

void FilterChain::detach()
{
	if (!d->video_parent && !d->audio_parent)
		return;
	d->detachTimer();
	for (std::vector<Impl::Entry> *l : {&d->video, &d->audio})
		for (Impl::Entry &e : *l)
			d->detachEntry(e);
	d->video_parent = nullptr;
	d->audio_parent = nullptr;
}

std::string FilterChain::typeName(const std::string &type_id)
{
	return TypeName(type_id);
}

std::vector<FilterType> FilterChain::types(FilterKind kind) const
{
	std::vector<FilterType> out;
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &id); ++i) {
		if (!id || !ListedFilterType(kind, id, obs_get_source_output_flags(id)))
			continue;
		out.push_back({id, TypeName(id)});
	}
	SortFilterTypes(&out);
	return out;
}

std::vector<FilterRow> FilterChain::rows(FilterKind kind) const
{
	std::vector<FilterRow> out;
	for (const Impl::Entry &e : d->list(kind)) {
		FilterRow row;
		row.id = e.id;
		row.name = e.name;
		row.type_id = e.type_id;
		row.type_name = TypeName(e.type_id);
		row.state = e.state;
		if (e.source)
			row.enabled = obs_source_enabled(e.source);
		else
			row.enabled = !e.saved || !obs_data_has_user_value(e.saved, "enabled") || obs_data_get_bool(e.saved, "enabled");
		out.push_back(row);
	}
	return out;
}

uint64_t FilterChain::add(FilterKind kind, const std::string &type_id)
{
	if (!IsFilterType(type_id) || !ListedFilterType(kind, type_id, obs_get_source_output_flags(type_id.c_str())))
		return 0;
	std::vector<Impl::Entry> &l = d->list(kind);
	Impl::Entry e;
	e.id = d->next_id++;
	e.kind = kind;
	e.type_id = type_id;
	e.name = UniqueFilterName(TypeName(type_id), d->names(kind));
	l.push_back(e);
	Impl::Entry &added = l.back();
	const size_t position = l.size() - 1;
	obs_source_t *created = nullptr;
	// Created and attached in one step: filters.json gets the filter only after this returned (the window saves afterwards). While
	// its kind is off it is only created; setKindOn attaches it with the others.
	obs_source_t *parent = d->parent(kind);
	const bool attach_now = parent && !d->kindOff(kind);
	d->guarded(FilterStep::Add, added, HasVideo(type_id), created, [&] {
		created = obs_source_create(type_id.c_str(), added.name.c_str(), nullptr, nullptr);
		if (created && attach_now)
			obs_source_filter_add(parent, created);
	});
	if (!created) {
		l.pop_back();
		return 0;
	}
	SetKind(created, kind);
	added.source = created;
	added.state = FilterState::Ready;
	added.attached = parent && obs_source_filter_get_index(parent, created) >= 0;
	d->place(added, position);
	blog(LOG_INFO, "filters: added the %s filter %s (%s)", FilterKindName(kind), added.name.c_str(), type_id.c_str());
	return added.id;
}

void FilterChain::remove(uint64_t id)
{
	size_t position = 0;
	Impl::Entry *e = d->find(id, &position);
	if (!e)
		return;
	std::vector<Impl::Entry> &l = d->list(e->kind);
	d->release(*e);
	l.erase(l.begin() + (std::ptrdiff_t)position);
}

bool FilterChain::rename(uint64_t id, const std::string &name)
{
	Impl::Entry *e = d->find(id);
	const std::string trimmed = TrimmedFilterName(name);
	if (!e || e->state != FilterState::Ready || trimmed.empty() || FilterNameTaken(d->names(e->kind, id), trimmed))
		return false;
	if (trimmed == e->name)
		return true;
	d->guarded(FilterStep::Change, *e, false, e->source, [&] { obs_source_set_name(e->source, trimmed.c_str()); });
	e->name = trimmed;
	return true;
}

void FilterChain::setEnabled(uint64_t id, bool enabled)
{
	Impl::Entry *e = d->find(id);
	if (!e || e->state != FilterState::Ready || obs_source_enabled(e->source) == enabled)
		return;
	d->guarded(FilterStep::Change, *e, false, e->source, [&] { obs_source_set_enabled(e->source, enabled); });
}

bool FilterChain::move(uint64_t id, int delta)
{
	size_t position = 0;
	Impl::Entry *e = d->find(id, &position);
	if (!e)
		return false;
	std::vector<Impl::Entry> &l = d->list(e->kind);
	size_t to = 0;
	if (!MovedPosition(l.size(), position, delta, &to))
		return false;
	std::swap(l[position], l[to]);
	// Only the moved filter changes its place among the attached ones; the others keep their order.
	d->place(l[to], to);
	return true;
}

bool FilterChain::changeSettings(uint64_t id, const std::string &settings_json)
{
	Impl::Entry *e = d->find(id);
	if (!e || e->state != FilterState::Ready)
		return false;
	obs_data_t *data = obs_data_create_from_json(settings_json.c_str());
	if (!data)
		return false;
	d->guarded(FilterStep::Change, *e, HasVideo(e->type_id), e->source, [&] { obs_source_update(e->source, data); });
	obs_data_release(data);
	return true;
}

bool FilterChain::resetSettings(uint64_t id)
{
	Impl::Entry *e = d->find(id);
	if (!e || e->state != FilterState::Ready)
		return false;
	// As OBS's Defaults does (OBSBasicFilters::ResetFilters): every user value goes, and the filter takes its defaults.
	d->guarded(FilterStep::Change, *e, HasVideo(e->type_id), e->source, [&] {
		obs_data_t *live = obs_source_get_settings(e->source);
		obs_data_clear(live);
		ApplyReshadeLastFolder(e->source, live); // plan 24's M3, here on the window's thread (the last review's R3)
		obs_data_release(live);
		obs_source_update(e->source, nullptr);
	});
	return true;
}

bool FilterChain::retry(uint64_t id)
{
	size_t position = 0;
	Impl::Entry *e = d->find(id, &position);
	if (!e || e->state != FilterState::HeldBack || !e->saved)
		return false;
	obs_data_t *data = e->saved;
	e->saved = nullptr;
	// As load: a type that is not a filter type, or one of the program's own, is never created.
	if (!IsFilterType(e->type_id) || IsOwnType(e->type_id)) {
		e->saved = data;
		e->state = FilterState::NotAvailable;
		return false;
	}
	d->setUp(*e, position, data);
	obs_data_release(data);
	return e->state == FilterState::Ready;
}

obs_source *FilterChain::source(uint64_t id) const
{
	const Impl::Entry *e = d->find(id);
	return e && e->state == FilterState::Ready ? e->source : nullptr;
}

// Off: obs_source_filter_remove of each attached filter of the kind, the same call as at a source change (detach), unguarded
// as there: libobs runs the filter's filter_remove hook if it has one (of OBS's own, only Video Delay, which frees the frames it
// holds), a hook that lets go of the parent and sets nothing up, which every source change runs as well. On: Impl::attach for
// each, in the list's order, so each obs_source_filter_add (which runs the filter's filter_add hook) is a guarded "set up" step
// like every attach; ChainIndex puts each at its place among the filters attached so far, so the order is the one attachTo
// gives. The filter's own enabled flag is never touched.
void FilterChain::setKindOn(FilterKind kind, bool on)
{
	bool &off = kind == FilterKind::Video ? d->video_off : d->audio_off;
	if (off == !on)
		return;
	off = !on;
	std::vector<Impl::Entry> &l = d->list(kind);
	for (size_t i = 0; i < l.size(); ++i) {
		if (on)
			d->attach(l[i], i);
		else
			d->detachEntry(l[i]);
	}
	blog(LOG_INFO, "filters: the %s filters are %s", FilterKindName(kind), on ? "on" : "off");
}

bool FilterChain::kindOn(FilterKind kind) const
{
	return !d->kindOff(kind);
}

void FilterChain::setTiming(bool on)
{
	d->timing = on;
	if (!on) {
		d->detachTimer();
		return;
	}
	if (TimerData *t = d->timerData()) {
		t->frames = 0;
		t->total_ns = 0;
	}
	d->attachTimer();
}

void FilterChain::timingTotals(uint64_t *frames, uint64_t *total_ns) const
{
	const TimerData *t = d->timerData();
	*frames = t ? t->frames.load() : 0;
	*total_ns = t ? t->total_ns.load() : 0;
}

std::vector<std::string> FilterChain::attachedNames() const
{
	std::vector<std::string> names;
	if (d->video_parent)
		obs_source_enum_filters(d->video_parent, CollectName, &names); // from the end of the array: the order applied
	if (d->audio_parent && d->audio_parent != d->video_parent)
		obs_source_enum_filters(d->audio_parent, CollectName, &names); // then the sound source's (plan 21)
	return names;
}

std::string FilterChain::settingsJson(uint64_t id) const
{
	const Impl::Entry *e = d->find(id);
	if (!e || !e->source)
		return std::string();
	// From a copy: obs_data_get_json replaces the object's own text buffer without a lock, and the filter's update (the ReShade
	// filter's, on the graphics thread) may call it on the live settings at the same time.
	obs_data_t *settings = obs_source_get_settings(e->source);
	obs_data_t *copy = obs_data_create();
	obs_data_apply(copy, settings);
	obs_data_release(settings);
	const char *json = obs_data_get_json(copy);
	const std::string text = json ? json : "";
	obs_data_release(copy);
	return text;
}

} // namespace yavcu
