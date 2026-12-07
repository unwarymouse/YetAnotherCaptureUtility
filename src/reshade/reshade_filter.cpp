// SPDX-License-Identifier: GPL-2.0-or-later
// Video > Filters...'s ReShade effect (plan 24, reshade_filter.h). The filter's threads:
// - libobs's graphics thread (video_render) draws the effect, makes its Direct3D objects (EffectRuntime::create) and swaps a new
//   effect in;
// - the filter's own compile worker (CompileWorker) runs the preprocessor, the parser, the HLSL generator, D3DCompile and the
//   reading of the source= pictures, so a compile never stalls the picture (the controller's decision of 2026-11-26). Until a new
//   effect is ready the filter draws with the one before (or passes the picture through), and its Status reads "Compiling...";
//   a compile whose inputs changed before it ended is dropped. The worker sets the Status of its result itself, so the Status is
//   right while the filter is not drawn (the final review's M1); the definitions' wait (plan decision 7) is the worker's too;
// - libobs's tick (also on the graphics thread) runs Update, which asks for a compile at once with the last size the filter was
//   drawn at, so a change made while the filter is not drawn (unticked, or F7 off) still compiles;
// - the window's thread (get_properties, ApplyReshadeDefaults) reads the newest Description under the filter's mutex.
#include "reshade/reshade_filter.h"
#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <obs.h>
#include <graphics/graphics.h>
#include <util/platform.h>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>
#include "reshade/effect_compiler.h"
#include "reshade/effect_runtime.h"
#include "reshade/effect_settings.h"
#include "core/clock.h"

namespace yavcu {

namespace {

using Microsoft::WRL::ComPtr;

constexpr const char *kFolderKey = "shaders_folder";
constexpr const char *kEffectKey = "effect";
constexpr const char *kTechniqueKey = "technique";
constexpr const char *kDefinitionsKey = "definitions";
constexpr const char *kStatusKey = "status";
constexpr const char *kStatusNone = "No effect chosen";
constexpr const char *kStatusCompiled = "Compiled: ";
constexpr const char *kStatusFailed = "Could not compile: ";
constexpr const char *kStatusCompiling = "Compiling...";
constexpr uint64_t kDefinitionsWaitNs = 500'000'000; // plan decision 7
constexpr size_t kCacheEntries = 8;                  // plan decision 6
// A filter drawn within this long is taken as drawn (ReshadeFilterBusy: its result is made into a runtime at its next frame).
constexpr uint64_t kDrawnNs = 200'000'000;

std::atomic<uint32_t> g_compile_delay_ms{0}; // SetReshadeCompileDelayForCheck

std::string PassesText(size_t n)
{
	return n == 1 ? std::string("1 pass") : std::to_string(n) + " passes";
}

// Neither throws (effect_compiler.h): an exception must never reach libobs's callbacks or end the worker's thread.
std::filesystem::path Utf8Path(const std::string &text)
{
	return PathFromUtf8(text);
}

std::string Utf8(const std::filesystem::path &path)
{
	return Utf8OfPath(path);
}

// The Status's text after "Could not compile: " for an exception caught around the compile or the making of the runtime.
std::string ExceptionText(const char *what)
{
	return std::string("the effect could not be used (") + (what && *what ? what : "an unknown error") + ")";
}

std::mutex g_last_folder_mutex;
std::string g_last_folder;

void NoteFolder(const std::string &folder)
{
	if (!folder.empty())
		SetReshadeLastFolder(folder);
}

// What get_properties shows: made on the graphics thread, read on the window's thread.
struct Description {
	std::string folder, effect, definitions; // what it was made for
	std::vector<std::string> technique_names;
	std::vector<std::string> technique_labels;
	std::vector<EffectSetting> settings;
	std::string status = kStatusNone;
};

// What a compile is made for (the effect's text also depends on the size: BUFFER_WIDTH and BUFFER_HEIGHT).
struct CompileInputs {
	std::string folder, effect, definitions;
	uint32_t width = 0, height = 0;
	bool operator==(const CompileInputs &) const = default;
};

struct CompileResult {
	uint64_t id = 0;
	CompileInputs inputs;
	bool ok = false;
	std::string error; // ok false: the Status's text after "Could not compile: "
	std::shared_ptr<const CompiledEffect> effect;
	std::shared_ptr<const EffectBytecode> code;
};

// The filter's compile worker: one thread that compiles the newest request only, with the filter's cache (plan decision 6: at most
// 8 entries, keyed by the preprocessor's output and the textures folder). The filter owns it; its destructor stops and joins the
// thread (a compile in progress stops at its next step), so the thread never outlives the filter. `done` is called on the worker's
// thread with each result that is still wanted, under the worker's lock and before the result can be taken, so a later Status set by
// the graphics thread for the same result is never overwritten by it.
class CompileWorker {
public:
	using Done = std::function<void(const CompileResult &)>;
	explicit CompileWorker(Done done) : done_(std::move(done)) { thread_ = std::thread([this] { run(); }); }
	~CompileWorker()
	{
		{
			std::lock_guard<std::mutex> lock(mutex_);
			stop_ = true;
		}
		wake_.notify_all();
		thread_.join();
	}
	CompileWorker(const CompileWorker &) = delete;
	CompileWorker &operator=(const CompileWorker &) = delete;

	// A new compile, started no earlier than not_before_ns (NowNs; the definitions' wait); any earlier one's result is dropped.
	void request(uint64_t id, const CompileInputs &inputs, uint64_t not_before_ns)
	{
		{
			std::lock_guard<std::mutex> lock(mutex_);
			pending_ = inputs;
			pending_id_ = id;
			pending_not_before_ = not_before_ns;
			has_pending_ = true;
			latest_ = id;
			has_result_ = false;
		}
		wake_.notify_all();
	}
	// No compile is wanted any more (no effect): the results of earlier ones are dropped.
	void cancel(uint64_t id)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		latest_ = id;
		has_pending_ = false;
		has_result_ = false;
	}
	bool take(CompileResult *out)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!has_result_)
			return false;
		*out = std::move(result_);
		has_result_ = false;
		return true;
	}
	uint64_t compiles() const { return compiles_.load(); }
	// A compile asked for (waiting for its definitions included) or running.
	bool busy()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return has_pending_ || running_;
	}
	bool hasResult()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return has_result_;
	}
	// The compiled effect of request `id` while its result waits to be taken (prepare takes it when the filter is drawn); null
	// for none, another request's or a failed compile. Under the lock, so a result found was published (done_) before.
	std::shared_ptr<const CompiledEffect> resultEffect(uint64_t id)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return has_result_ && result_.id == id && result_.ok ? result_.effect : nullptr;
	}
	// A missing effect file is looked for again on this thread about once a second (a drive plugged in, the file put back), not
	// on libobs's graphics thread, where a slow or unreachable folder would stop the picture at each look. An empty path stops it.
	void watchMissing(const std::filesystem::path &file)
	{
		{
			std::lock_guard<std::mutex> lock(mutex_);
			watch_ = file;
			watch_found_ = false;
		}
		wake_.notify_all();
	}
	// True once when the watched file was found (the watch then ends).
	bool takeWatchFound()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return std::exchange(watch_found_, false);
	}

private:
	struct CacheEntry {
		std::string key;
		std::shared_ptr<const CompiledEffect> effect;
		std::shared_ptr<const EffectBytecode> code;
	};

	bool current(uint64_t id)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return !stop_ && latest_ == id;
	}

	void run()
	{
		for (;;) {
			CompileInputs inputs;
			uint64_t id = 0;
			{
				std::unique_lock<std::mutex> lock(mutex_);
				while (!stop_ && !has_pending_) {
					if (watch_.empty()) {
						wake_.wait(lock);
						continue;
					}
					if (wake_.wait_for(lock, std::chrono::seconds(1)) != std::cv_status::timeout || stop_ || has_pending_ ||
					    watch_.empty())
						continue;
					const std::filesystem::path file = watch_;
					lock.unlock();
					std::error_code ec;
					const bool found = std::filesystem::is_regular_file(file, ec);
					lock.lock();
					if (found && watch_ == file) {
						watch_.clear();
						watch_found_ = true;
					}
				}
				// The definitions' wait: a newer request (with its own time) replaces this one meanwhile.
				for (uint64_t now = NowNs(); !stop_ && has_pending_ && now < pending_not_before_; now = NowNs())
					wake_.wait_for(lock, std::chrono::nanoseconds(pending_not_before_ - now));
				if (stop_)
					return;
				if (!has_pending_)
					continue; // cancelled while it waited
				inputs = pending_;
				id = pending_id_;
				has_pending_ = false;
				running_ = true;
			}
			CompileResult result;
			bool wanted = false;
			// An exception escaping this thread would end the program (std::terminate): MSVC's std::filesystem throws on an
			// #include name that is not UTF-8 (the preprocessor's u8path), and a huge effect may run out of memory. It becomes
			// the compile's error instead. compile adds to the cache only at its end, so the cache stays whole.
			try {
				wanted = compile(id, inputs, &result);
			} catch (const std::exception &e) {
				result = CompileResult();
				result.id = id;
				result.inputs = inputs;
				result.error = ExceptionText(e.what());
				wanted = true;
			} catch (...) {
				result = CompileResult();
				result.id = id;
				result.inputs = inputs;
				result.error = ExceptionText(nullptr);
				wanted = true;
			}
			std::lock_guard<std::mutex> lock(mutex_);
			running_ = false;
			if (wanted && latest_ == id && !stop_) {
				if (done_) {
					try {
						done_(result);
					} catch (...) {
						// Only the Status was not published (out of memory): the result is still taken below.
					}
				}
				result_ = std::move(result);
				has_result_ = true;
			}
		}
	}

	// The check's delay (SetReshadeCompileDelayForCheck): false when the compile became stale meanwhile.
	bool checkDelay(uint64_t id)
	{
		const uint32_t ms = g_compile_delay_ms.load();
		const uint64_t end = NowNs() + (uint64_t)ms * 1'000'000ull;
		while (ms && NowNs() < end) {
			if (!current(id))
				return false;
			Sleep(5);
		}
		return current(id);
	}

	// False when the compile became stale on the way (its result is not wanted).
	bool compile(uint64_t id, const CompileInputs &inputs, CompileResult *r)
	{
		r->id = id;
		r->inputs = inputs;
		if (!checkDelay(id))
			return false;
		const std::filesystem::path folder = Utf8Path(inputs.folder);
		EffectSource source;
		source.file = folder / Utf8Path(inputs.effect);
		source.shaders_folder = folder;
		source.definitions = inputs.definitions;
		source.width = inputs.width;
		source.height = inputs.height;
		const PreprocessedEffect preprocessed = PreprocessEffect(source);
		if (!current(id))
			return false;
		const std::filesystem::path textures = TexturesFolderOf(folder);
		const std::string key = Utf8(textures) + "\n" + preprocessed.text;
		if (preprocessed.ok) {
			for (auto it = cache_.begin(); it != cache_.end(); ++it) {
				if (it->key != key)
					continue;
				CacheEntry hit = *it;
				cache_.erase(it);
				cache_.push_back(hit); // the newest at the back
				r->ok = true;
				r->effect = hit.effect;
				r->code = hit.code;
				return true;
			}
		}
		++compiles_;
		auto effect = std::make_shared<CompiledEffect>(CompileEffect(preprocessed));
		if (!effect->ok) {
			r->error = effect->first_error.empty() ? std::string("the effect has errors") : effect->first_error;
			return true;
		}
		if (!current(id))
			return false;
		auto code = std::make_shared<EffectBytecode>();
		std::string error;
		// Stopped between entry points and textures when the compile is no longer wanted (a newer request, or the filter going:
		// Destroy joins this thread, and libobs's source changes wait for that).
		const auto keep_going = [this, id] { return current(id); };
		if (!CompileEntryPoints(*effect, folder, code.get(), &error, keep_going) || !current(id) ||
		    !PrepareEffectData(*effect, textures, code.get(), &error, keep_going)) {
			if (!current(id))
				return false;
			r->error = error;
			return true;
		}
		cache_.push_back({key, effect, code});
		while (cache_.size() > kCacheEntries)
			cache_.pop_front();
		r->ok = true;
		r->effect = std::move(effect);
		r->code = std::move(code);
		return true;
	}

	Done done_;
	std::mutex mutex_;
	std::condition_variable wake_;
	bool stop_ = false;
	CompileInputs pending_;
	uint64_t pending_id_ = 0;
	uint64_t pending_not_before_ = 0;
	bool has_pending_ = false;
	bool running_ = false;
	uint64_t latest_ = 0;
	CompileResult result_;
	bool has_result_ = false;
	std::atomic<uint64_t> compiles_{0};
	std::filesystem::path watch_; // watchMissing
	bool watch_found_ = false;
	std::deque<CacheEntry> cache_; // the worker's thread only
	std::thread thread_;           // last: started when everything above is made
};

// The same setting rows in the panel: what get_properties builds from them (key, kind, label, tooltip, range, items, default).
bool SameSettings(const std::vector<EffectSetting> &a, const std::vector<EffectSetting> &b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i) {
		const EffectSetting &x = a[i], &y = b[i];
		if (x.kind != y.kind || x.key != y.key || x.label != y.label || x.tooltip != y.tooltip || x.integer != y.integer ||
		    x.min != y.min || x.max != y.max || x.step != y.step || x.items != y.items || x.default_value != y.default_value ||
		    !SameSettings(x.children, y.children))
			return false;
	}
	return true;
}

// The same panel: get_properties would build the same rows from both (the Effect list itself comes from the folder, which the
// panel's own folder callback refreshes). The Status is left out: the program's panel shows it in place (FilterPanel's status
// timer), so a change of the status alone needs no rebuild (which would make a screen reader read it a second time).
bool SamePanel(const Description &a, const Description &b)
{
	return a.folder == b.folder && a.effect == b.effect && a.technique_names == b.technique_names &&
	       a.technique_labels == b.technique_labels && SameSettings(a.settings, b.settings);
}

// The effect being drawn, with what it was made from.
struct Active {
	std::unique_ptr<EffectRuntime> runtime;
	std::shared_ptr<const CompiledEffect> effect;
	CompileInputs inputs;
	std::string effect_key;
	std::vector<EffectSetting> settings;
};

// "Compiled: <technique>, <n> passes" for the technique EffectRuntime::create runs (the one named, else the first; its ui_label,
// else its name). The effect has at least one technique.
std::string CompiledStatus(const CompiledEffect &e, const std::string &technique)
{
	const reshadefx::technique *tech = &e.module.techniques[0];
	for (const reshadefx::technique &t : e.module.techniques)
		if (!technique.empty() && t.name == technique) {
			tech = &t;
			break;
		}
	std::string label = tech->name;
	for (const reshadefx::annotation &a : tech->annotations)
		if (a.name == "ui_label") {
			if (!a.value.string_data.empty())
				label = a.value.string_data;
			break;
		}
	return kStatusCompiled + label + ", " + PassesText(tech->passes.size());
}

struct ReshadeFilter {
	obs_source_t *source = nullptr;
	// Made in Create, when the filter it reports to is whole (its thread starts in its constructor); Destroy joins it first.
	std::unique_ptr<CompileWorker> worker;

	// Under mutex.
	std::mutex mutex;
	std::string settings_json; // the newest update's (user values only)
	std::string folder_in, effect_in, technique_in, definitions_in; // the newest update's, defaults included
	uint64_t generation = 0;
	std::shared_ptr<const Description> description = std::make_shared<Description>();
	std::atomic<uint64_t> panel_rebuilds{0}; // obs_source_update_properties calls (checks)
	std::atomic<uint64_t> results{0};        // compile results taken from the worker, from its cache too (checks)
	// What get_properties last built a panel from (none: no panel was built, so none needs building again).
	std::shared_ptr<const Description> shown;

	// Read from any thread (ReshadeFilterBusy).
	std::atomic<uint64_t> last_render_ns{0};
	std::atomic<bool> working{false};        // Update or prepare decides a compile, or prepare makes a runtime

	// The graphics thread only (Update runs there too, at libobs's tick; the one call from Create comes before any size is known).
	uint64_t applied_generation = 0;
	bool read_once = false;
	std::string json;
	std::string folder, effect, technique;
	std::string definitions_seen;  // the newest update's definitions
	uint64_t definitions_since_ns = 0; // when they last changed (0: never since the first update: no wait)
	CompileInputs requested;
	bool has_requested = false;
	bool file_missing = false; // the requested effect's file was not found: the worker looks for it again (watchMissing)
	uint64_t request_id = 0;
	// The newest compiled effect for the requested inputs (taken from the result of request ready_id), and the runtime made (or
	// tried) from it, with the Status that runtime gave (made or failed).
	CompileInputs ready_inputs;
	std::shared_ptr<const CompiledEffect> ready;
	std::shared_ptr<const EffectBytecode> ready_code;
	uint64_t ready_id = 0;
	const CompiledEffect *tried_effect = nullptr;
	std::string tried_technique;
	std::string tried_status;
	ID3D11Device *tried_device = nullptr;
	Active active;
	bool values_due = false;
	ID3D11Device *device = nullptr;
	ComPtr<ID3DDeviceContextState> state;
	gs_texrender_t *input = nullptr;
	gs_texture_t *output = nullptr;
	uint32_t width = 0, height = 0;
	uint64_t start_ns = 0, last_ns = 0;
	uint32_t frame_count = 0;

	// The new description; the panel is asked to build itself again (on its thread) only when its rows would differ from the
	// ones it was last built from, so a recompile with the same rows, a status change alone (the panel shows the status in place)
	// or a size change leaves the panel (and the keyboard focus and the screen reader in it) alone. `rebuild` false: never (the
	// passing "Compiling..." status).
	void publish(std::shared_ptr<const Description> d, bool rebuild = true)
	{
		bool rebuild_now = false;
		{
			std::lock_guard<std::mutex> lock(mutex);
			description = d;
			rebuild_now = rebuild && shown && !SamePanel(*d, *shown);
		}
		if (!rebuild_now)
			return;
		++panel_rebuilds;
		obs_source_update_properties(source);
	}
	void publishStatus(const std::string &status, bool rebuild = true)
	{
		std::shared_ptr<Description> d;
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (description->status == status)
				return;
			d = std::make_shared<Description>(*description);
		}
		d->status = status;
		publish(std::move(d), rebuild);
	}
	std::shared_ptr<Description> describe(const CompileInputs &inputs, const CompiledEffect *e, const std::string &status) const
	{
		auto d = std::make_shared<Description>();
		d->folder = inputs.folder;
		d->effect = inputs.effect;
		d->definitions = inputs.definitions;
		d->status = status;
		if (e) {
			for (const reshadefx::technique &t : e->module.techniques) {
				std::string label = t.name;
				for (const reshadefx::annotation &a : t.annotations)
					if (a.name == "ui_label" && !a.value.string_data.empty())
						label = a.value.string_data;
				d->technique_names.push_back(t.name);
				d->technique_labels.push_back(label);
			}
			d->settings = EffectSettings(e->module, inputs.effect);
		}
		return d;
	}

	// Runs fn between the two SwapDeviceContextState calls, so libobs's own context state is untouched.
	template <typename Fn> bool isolated(Fn &&fn)
	{
		ComPtr<ID3D11DeviceContext> context;
		device->GetImmediateContext(&context);
		ComPtr<ID3D11DeviceContext1> context1;
		if (!context || FAILED(context.As(&context1)))
			return false;
		ComPtr<ID3DDeviceContextState> previous;
		context1->SwapDeviceContextState(state.Get(), &previous);
		const bool ok = fn(context.Get());
		context1->SwapDeviceContextState(previous.Get(), nullptr);
		return ok;
	}

	// The worker's result (on its thread): the Status it gives, so the Status is right while the filter is not drawn. A compiled
	// effect's Status is the one its runtime will give (CompiledStatus), so a drawn filter's prepare publishes the same again.
	void publishResult(const CompileResult &r)
	{
		if (!r.ok) {
			publish(describe(r.inputs, nullptr, kStatusFailed + r.error));
			return;
		}
		std::string chosen;
		{
			std::lock_guard<std::mutex> lock(mutex);
			chosen = technique_in;
		}
		if (r.effect->module.techniques.empty())
			publish(describe(r.inputs, nullptr, std::string(kStatusFailed) + "the effect has no technique"));
		else
			publish(describe(r.inputs, r.effect.get(), CompiledStatus(*r.effect, chosen)));
	}

	void readSettings();
	void considerRequest(uint32_t cx, uint32_t cy);
	void updateValues();
	bool prepare(ID3D11Device *d, uint32_t cx, uint32_t cy);
	FrameValues nextFrame();
};

void ReshadeFilter::readSettings()
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (generation == applied_generation)
			return;
		applied_generation = generation;
		json = settings_json;
		folder = folder_in;
		effect = effect_in;
		technique = technique_in;
		if (definitions_in != definitions_seen || !read_once) {
			definitions_seen = definitions_in;
			// A new or loaded filter compiles with its definitions at once; a change waits for the typing to stop.
			definitions_since_ns = read_once ? NowNs() : 0;
		}
	}
	read_once = true;
	values_due = true;
}

// A new compile when its inputs changed. While changed definitions still wait for the typing to stop, the compile waits with them
// (the worker starts it kDefinitionsWaitNs after their last change), so a compile is not started for inputs about to change; a
// newer request replaces a waiting one.
void ReshadeFilter::considerRequest(uint32_t cx, uint32_t cy)
{
	readSettings();
	const CompileInputs want{folder, effect, definitions_seen, cx, cy};
	std::error_code ec;
	// The same inputs: nothing to do, unless the missing effect file was found again (the worker looks for it).
	if (has_requested && want == requested && !(file_missing && worker->takeWatchFound()))
		return;
	requested = want;
	has_requested = true;
	++request_id;
	file_missing = false;
	worker->watchMissing({});
	if (effect.empty() || folder.empty() || !std::filesystem::is_regular_file(Utf8Path(folder) / Utf8Path(effect), ec)) {
		file_missing = !effect.empty() && !folder.empty();
		if (file_missing)
			worker->watchMissing(Utf8Path(folder) / Utf8Path(effect));
		worker->cancel(request_id);
		ready.reset();
		ready_code.reset();
		tried_effect = nullptr; // with ready gone its effect may be freed and a later one made at its address (bug sweep 5)
		// An effect that is set but whose file is gone (a moved folder, a profile from another PC) says so; it is not "none".
		const std::string status = effect.empty() || folder.empty()
						   ? std::string(kStatusNone)
						   : std::string(kStatusFailed) + effect + " was not found in the Shaders folder";
		publish(describe(want, nullptr, status));
	} else {
		// The earlier compile's result is dropped first, so it cannot set its Status after "Compiling..." (read by the next
		// rebuild, if any: no rebuild of its own).
		worker->cancel(request_id);
		publishStatus(kStatusCompiling, false);
		worker->request(request_id, want, definitions_since_ns ? definitions_since_ns + kDefinitionsWaitNs : 0);
	}
}

void ReshadeFilter::updateValues()
{
	if (!active.runtime)
		return;
	SettingValues values;
	if (obs_data_t *data = obs_data_create_from_json(json.c_str())) {
		std::vector<const EffectSetting *> todo;
		for (const EffectSetting &s : active.settings)
			todo.push_back(&s);
		while (!todo.empty()) {
			const EffectSetting *s = todo.back();
			todo.pop_back();
			if (s->kind == SettingKind::Group) {
				for (const EffectSetting &child : s->children)
					todo.push_back(&child);
				continue;
			}
			const char *key = s->key.c_str();
			if (!obs_data_has_user_value(data, key))
				continue;
			if (s->kind == SettingKind::Tick)
				values[s->key] = obs_data_get_bool(data, key) ? 1.0 : 0.0;
			else if ((s->kind == SettingKind::Slider || s->kind == SettingKind::Number) && !s->integer)
				values[s->key] = obs_data_get_double(data, key);
			else
				values[s->key] = (double)obs_data_get_int(data, key);
		}
		obs_data_release(data);
	}
	active.runtime->setUniforms(UniformBytes(active.effect->module, active.effect_key, values));
}

bool ReshadeFilter::prepare(ID3D11Device *d, uint32_t cx, uint32_t cy)
{
	if (d != device) {
		// A new device (or the first): its own state; everything made on the old one goes.
		active = Active();
		tried_effect = nullptr;
		state.Reset();
		device = d;
		ComPtr<ID3D11Device1> device1;
		HRESULT hr = E_NOINTERFACE;
		if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&device1)))) {
			const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
			hr = device1->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, &state);
		}
		if (FAILED(hr) || !state) {
			char text[16];
			snprintf(text, sizeof(text), "0x%08lX", (unsigned long)hr);
			publishStatus(std::string(kStatusFailed) + "the graphics card cannot keep libobs's drawing state apart (" + text + ")");
			state.Reset();
		}
	}
	if (!state)
		return false;
	if (!input)
		input = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	if (!output || width != cx || height != cy) {
		gs_texture_destroy(output);
		output = gs_texture_create(cx, cy, GS_RGBA, 1, nullptr, GS_RENDER_TARGET);
		width = cx;
		height = cy;
	}
	if (!input || !output)
		return false;

	const uint64_t now = NowNs();
	working = true; // until the runtime is made (ReshadeFilterBusy)
	considerRequest(cx, cy);
	// During a recompile for a new size the old runtime refuses the new size (EffectRuntime::render), so the picture passes
	// through unchanged until the new effect is ready.
	CompileResult result;
	if (worker->take(&result) && result.id == request_id) {
		++results;
		if (result.ok) {
			ready = result.effect;
			ready_code = result.code;
			ready_inputs = result.inputs;
			ready_id = result.id;
			tried_effect = nullptr; // a new effect is tried even when it is the same as before (from the cache)
		} else {
			ready.reset(); // the worker set the Status (publishResult)
			ready_code.reset();
			tried_effect = nullptr; // as above
		}
	}
	if (!ready) {
		active = Active(); // no effect, or it did not compile: the picture passes through
	} else if (ready.get() != tried_effect || technique != tried_technique || device != tried_device) {
		// A new runtime for the new effect or technique, swapped in only when it was made (EffectRuntime::create drops what it
		// had before it knows whether the new effect works).
		tried_effect = ready.get();
		tried_technique = technique;
		tried_device = device;
		auto runtime = std::make_unique<EffectRuntime>();
		std::string error;
		// Caught inside, so libobs's context state is swapped back and no exception reaches libobs (create may run out of
		// memory on a large effect's textures).
		const bool made = isolated([&](ID3D11DeviceContext *) {
			try {
				return runtime->create(device, *ready, *ready_code, technique, ready_inputs.width, ready_inputs.height, &error);
			} catch (const std::exception &e) {
				error = ExceptionText(e.what());
			} catch (...) {
				error = ExceptionText(nullptr);
			}
			return false;
		});
		if (made) {
			active.runtime = std::move(runtime);
			active.effect = ready;
			active.inputs = ready_inputs;
			active.effect_key = ready_inputs.effect;
			active.settings = EffectSettings(ready->module, ready_inputs.effect);
			start_ns = now;
			last_ns = 0;
			frame_count = 0;
			values_due = true;
			tried_status = kStatusCompiled + active.runtime->techniqueName() + ", " + PassesText(active.runtime->passCount());
			publish(describe(ready_inputs, ready.get(), tried_status));
		} else {
			if (error.empty())
				error = "the graphics card did not take the effect";
			// As after a failed compile (the final review's M2): the picture passes through, so the picture and the panel (the
			// new effect, with no setting rows) agree. The Technique list stays: another technique of the effect may work.
			active = Active();
			tried_status = kStatusFailed + error;
			auto failed = describe(ready_inputs, ready.get(), tried_status);
			failed->settings.clear();
			publish(std::move(failed));
		}
	}
	working = false;
	if (values_due && active.runtime) {
		updateValues();
		values_due = false;
	}
	return active.runtime != nullptr;
}

FrameValues ReshadeFilter::nextFrame()
{
	FrameValues frame;
	const uint64_t now = NowNs();
	frame.timer_ms = (double)(now - start_ns) / 1e6;
	frame.frame_time_ms = last_ns ? (double)(now - last_ns) / 1e6 : 0.0;
	last_ns = now;
	frame.frame_count = ++frame_count;
	SYSTEMTIME t;
	GetLocalTime(&t);
	frame.date[0] = t.wYear;
	frame.date[1] = t.wMonth;
	frame.date[2] = t.wDay;
	frame.date[3] = t.wHour * 3600 + t.wMinute * 60 + t.wSecond;
	return frame;
}

ReshadeFilter *FilterOf(obs_source_t *source)
{
	if (!source)
		return nullptr;
	const char *id = obs_source_get_unversioned_id(source);
	if (!id || std::strcmp(id, kReshadeFilterId) != 0)
		return nullptr;
	return static_cast<ReshadeFilter *>(obs_obj_get_data(source));
}

std::shared_ptr<const Description> DescriptionOf(ReshadeFilter *f)
{
	if (!f)
		return std::make_shared<Description>();
	std::lock_guard<std::mutex> lock(f->mutex);
	return f->description;
}

// The description a panel is built from now: publish compares later ones with it.
std::shared_ptr<const Description> ShownDescriptionOf(ReshadeFilter *f)
{
	if (!f)
		return std::make_shared<Description>();
	std::lock_guard<std::mutex> lock(f->mutex);
	f->shown = f->description;
	return f->shown;
}

// libobs's callbacks.

const char *Name(void *)
{
	return "ReShade effect";
}

void Update(void *data, obs_data_t *settings)
{
	ReshadeFilter *f = static_cast<ReshadeFilter *>(data);
	const char *json = obs_data_get_json(settings);
	const std::string folder = obs_data_get_string(settings, kFolderKey);
	{
		std::lock_guard<std::mutex> lock(f->mutex);
		f->settings_json = json ? json : "{}";
		f->folder_in = folder;
		f->effect_in = obs_data_get_string(settings, kEffectKey);
		f->technique_in = obs_data_get_string(settings, kTechniqueKey);
		f->definitions_in = obs_data_get_string(settings, kDefinitionsKey);
		++f->generation;
	}
	NoteFolder(folder);
	// The final review's M1: the compile is asked for now, at the size the filter was last drawn at, so a change made while the
	// filter is not drawn (unticked, F7 off) still compiles and sets the Status. Until the filter was first drawn no size is known:
	// its first frame asks for it, as before. libobs runs this at its tick on the graphics thread (a source with video), the
	// thread of prepare; Create's own call comes before any size is known.
	if (f->worker && f->width && f->height) {
		f->working = true;
		const std::string technique_before = f->technique;
		try {
			f->considerRequest(f->width, f->height);
		} catch (...) {
			// No exception may reach libobs (out of memory only: the paths do not throw); the next tick or frame asks again.
			f->has_requested = false;
			f->working = false;
			return;
		}
		// Another technique: the Status names it now, as the worker's result does, also while the filter is not drawn (prepare
		// makes its runtime when it is drawn, and gives the runtime's own Status then). Bug sweep 5's C1: only for the effect of
		// the current request (the one prepare took, else the worker's result still waiting for it), never an effect drawn before
		// (while a compile runs the Status stays "Compiling..."); back on the technique of the runtime made, that runtime's own
		// Status. Either effect's result was published (done_) before it is read here, so this copy of the description does not
		// lose it.
		if (f->technique != technique_before) {
			std::shared_ptr<const CompiledEffect> e = f->ready && f->ready_id == f->request_id ? f->ready : nullptr;
			if (!e)
				e = f->worker->resultEffect(f->request_id);
			if (e && !e->module.techniques.empty())
				f->publishStatus(e.get() == f->tried_effect && f->technique == f->tried_technique
							 ? f->tried_status
							 : CompiledStatus(*e, f->technique));
		}
		f->working = false;
	}
}

// The last folder as the folder's user value when it has none.
void SetFolderFromLast(obs_data_t *settings)
{
	const std::string last = ReshadeLastFolder();
	if (!obs_data_has_user_value(settings, kFolderKey) && !last.empty())
		obs_data_set_string(settings, kFolderKey, last.c_str());
}

void *Create(obs_data_t *settings, obs_source_t *source)
{
	ReshadeFilter *f = new ReshadeFilter();
	f->source = source;
	f->worker = std::make_unique<CompileWorker>([f](const CompileResult &r) { f->publishResult(r); });
	// Plan decision 13: a new filter keeps the folder it was made with, also when the last folder changes later. Defaults sets it
	// again on the window's thread (ApplyReshadeLastFolder, the last review's R3): Update runs on the graphics thread and never
	// writes the settings.
	SetFolderFromLast(settings);
	Update(f, settings);
	return f;
}

void Destroy(void *data)
{
	ReshadeFilter *f = static_cast<ReshadeFilter *>(data);
	f->worker.reset(); // joins the worker first: it never sees a freed filter
	obs_enter_graphics();
	f->active = Active();
	f->state.Reset();
	gs_texrender_destroy(f->input);
	gs_texture_destroy(f->output);
	f->input = nullptr;
	f->output = nullptr;
	obs_leave_graphics();
	delete f;
}

void Defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, kFolderKey, ReshadeLastFolder().c_str());
	obs_data_set_default_string(settings, kEffectKey, "");
	obs_data_set_default_string(settings, kTechniqueKey, "");
	obs_data_set_default_string(settings, kDefinitionsKey, "");
}

// The Effect list: "None" (no effect, plan decision 5), then the folder's .fx files.
void FillEffects(obs_property_t *list, const std::string &folder)
{
	obs_property_list_add_string(list, "None", "");
	if (folder.empty())
		return;
	for (const std::string &file : EffectFiles(Utf8Path(folder)))
		obs_property_list_add_string(list, file.c_str(), file.c_str());
}

bool FolderModified(void *, obs_properties_t *props, obs_property_t *, obs_data_t *settings)
{
	const std::string folder = obs_data_get_string(settings, kFolderKey);
	NoteFolder(folder);
	obs_property_t *effect = obs_properties_get(props, kEffectKey);
	if (effect) {
		obs_property_list_clear(effect);
		FillEffects(effect, folder);
	}
	return true;
}

void AddSettings(obs_properties_t *props, const std::vector<EffectSetting> &settings)
{
	for (const EffectSetting &s : settings) {
		const char *key = s.key.c_str();
		const char *label = s.label.c_str();
		obs_property_t *p = nullptr;
		switch (s.kind) {
		case SettingKind::Slider:
			p = s.integer ? obs_properties_add_int_slider(props, key, label, (int)s.min, (int)s.max, (int)s.step)
				      : obs_properties_add_float_slider(props, key, label, s.min, s.max, s.step);
			break;
		case SettingKind::Number:
			p = s.integer ? obs_properties_add_int(props, key, label, (int)s.min, (int)s.max, (int)s.step)
				      : obs_properties_add_float(props, key, label, s.min, s.max, s.step);
			break;
		case SettingKind::List:
			p = obs_properties_add_list(props, key, label, OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
			for (size_t i = 0; i < s.items.size(); ++i)
				obs_property_list_add_int(p, s.items[i].c_str(), (long long)i);
			break;
		case SettingKind::Tick:
			p = obs_properties_add_bool(props, key, label);
			break;
		case SettingKind::Colour:
			p = obs_properties_add_color(props, key, label);
			break;
		case SettingKind::ColourAlpha:
			p = obs_properties_add_color_alpha(props, key, label);
			break;
		case SettingKind::Group: {
			obs_properties_t *inner = obs_properties_create();
			AddSettings(inner, s.children);
			p = obs_properties_add_group(props, key, label, OBS_GROUP_NORMAL, inner);
			break;
		}
		}
		if (p && !s.tooltip.empty())
			obs_property_set_long_description(p, s.tooltip.c_str());
	}
}

obs_properties_t *Properties(void *data)
{
	ReshadeFilter *f = static_cast<ReshadeFilter *>(data);
	const std::shared_ptr<const Description> description = ShownDescriptionOf(f);
	std::string folder_text, effect_text;
	if (f && f->source) {
		obs_data_t *settings = obs_source_get_settings(f->source);
		folder_text = obs_data_get_string(settings, kFolderKey);
		effect_text = obs_data_get_string(settings, kEffectKey);
		obs_data_release(settings);
	}
	const std::string last = ReshadeLastFolder();
	obs_properties_t *props = obs_properties_create();
	obs_property_t *folder = obs_properties_add_path(props, kFolderKey, "Shaders folder", OBS_PATH_DIRECTORY, nullptr,
							 folder_text.empty() ? last.c_str() : folder_text.c_str());
	obs_property_set_modified_callback2(folder, FolderModified, f);
	obs_property_t *effect = obs_properties_add_list(props, kEffectKey, "Effect", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	FillEffects(effect, folder_text);
	obs_property_t *technique =
		obs_properties_add_list(props, kTechniqueKey, "Technique", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	const bool current = description->folder == folder_text && description->effect == effect_text;
	if (current)
		for (size_t i = 0; i < description->technique_names.size(); ++i)
			obs_property_list_add_string(technique, description->technique_labels[i].c_str(),
						     description->technique_names[i].c_str());
	obs_property_set_visible(technique, current && description->technique_names.size() > 1);
	if (current)
		AddSettings(props, description->settings);
	obs_property_t *definitions = obs_properties_add_text(props, kDefinitionsKey, "Preprocessor definitions", OBS_TEXT_MULTILINE);
	obs_property_set_long_description(definitions, "One NAME=value per line, applied before compiling.");
	obs_property_t *status = obs_properties_add_text(props, kStatusKey, "Status", OBS_TEXT_INFO);
	obs_property_set_long_description(status, description->status.c_str()); // shown as the row's text (plan decision 3)
	return props;
}

void Render(void *data, gs_effect_t *)
{
	ReshadeFilter *f = static_cast<ReshadeFilter *>(data);
	f->last_render_ns = NowNs();
	obs_source_t *target = obs_filter_get_target(f->source);
	obs_source_t *parent = obs_filter_get_parent(f->source);
	const uint32_t cx = target ? obs_source_get_base_width(target) : 0;
	const uint32_t cy = target ? obs_source_get_base_height(target) : 0;
	ID3D11Device *device = static_cast<ID3D11Device *>(gs_get_device_obj());
	// libobs's skip reads the parent unchecked, and a removal clears it at any time (outside any lock): a filter being taken out
	// draws nothing, and every skip reads the parent again first.
	const auto skip = [f] {
		if (obs_filter_get_parent(f->source))
			obs_source_skip_video_filter(f->source);
	};
	if (!target || !parent)
		return;
	bool prepared = false;
	if (cx && cy && device) {
		try {
			prepared = f->prepare(device, cx, cy);
		} catch (...) {
			// No exception may reach libobs (create's own are caught in prepare; this is out of memory elsewhere): the picture
			// passes through and the next frame asks again.
			f->active = Active();
			f->has_requested = false;
			f->working = false;
		}
	}
	if (!prepared) {
		skip(); // not compiled: the picture passes through unchanged (the spec)
		return;
	}
	// The parent into the filter's own texture, as obs_source_process_filter_begin_with_color_space draws it (plan decision 12).
	gs_texrender_reset(f->input);
	if (!gs_texrender_begin(f->input, cx, cy)) {
		skip();
		return;
	}
	gs_blend_state_push();
	gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	struct vec4 clear_color;
	vec4_zero(&clear_color);
	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_ortho(0.0f, (float)cx, 0.0f, (float)cy, -100.0f, 100.0f);
	const uint32_t parent_flags = obs_source_get_output_flags(parent);
	if (target == parent && !(parent_flags & OBS_SOURCE_CUSTOM_DRAW) && !(parent_flags & OBS_SOURCE_ASYNC))
		obs_source_default_render(target);
	else
		obs_source_video_render(target);
	gs_blend_state_pop();
	gs_texrender_end(f->input);
	// The effect, with libobs's context state saved and restored at once around every raw call.
	ID3D11Texture2D *in = static_cast<ID3D11Texture2D *>(gs_texture_get_obj(gs_texrender_get_texture(f->input)));
	ID3D11Texture2D *out = static_cast<ID3D11Texture2D *>(gs_texture_get_obj(f->output));
	bool drawn = false;
	if (in && out) {
		const FrameValues frame = f->nextFrame();
		drawn = f->isolated([&](ID3D11DeviceContext *context) {
			try {
				return f->active.runtime->render(context, in, out, frame);
			} catch (...) {
				return false; // no exception may reach libobs; the context state is swapped back by isolated
			}
		});
	}
	if (!drawn) {
		skip();
		return;
	}
	gs_effect_t *draw = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_effect_set_texture(gs_effect_get_param_by_name(draw, "image"), f->output);
	while (gs_effect_loop(draw, "Draw"))
		gs_draw_sprite(f->output, 0, cx, cy);
}

void ApplyDefaults(obs_data_t *copy, const std::vector<EffectSetting> &settings)
{
	for (const EffectSetting &s : settings) {
		const char *key = s.key.c_str();
		switch (s.kind) {
		case SettingKind::Slider:
		case SettingKind::Number:
			if (s.integer)
				obs_data_set_default_int(copy, key, (long long)s.default_value);
			else
				obs_data_set_default_double(copy, key, s.default_value);
			break;
		case SettingKind::List:
		case SettingKind::Colour:
		case SettingKind::ColourAlpha:
			obs_data_set_default_int(copy, key, (long long)s.default_value);
			break;
		case SettingKind::Tick:
			obs_data_set_default_bool(copy, key, s.default_value != 0.0);
			break;
		case SettingKind::Group:
			ApplyDefaults(copy, s.children);
			break;
		}
	}
}

} // namespace

void RegisterReshadeFilter()
{
	obs_source_info info = {};
	info.id = kReshadeFilterId;
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = Name;
	info.create = Create;
	info.destroy = Destroy;
	info.update = Update;
	info.get_defaults = Defaults;
	info.get_properties = Properties;
	info.video_render = Render;
	obs_register_source(&info);
}

void SetReshadeLastFolder(const std::string &folder)
{
	std::lock_guard<std::mutex> lock(g_last_folder_mutex);
	g_last_folder = folder;
}

std::string ReshadeLastFolder()
{
	std::lock_guard<std::mutex> lock(g_last_folder_mutex);
	return g_last_folder;
}

void ApplyReshadeDefaults(obs_source *filter, obs_data *copy)
{
	ReshadeFilter *f = FilterOf(filter);
	if (!f || !copy)
		return;
	const std::shared_ptr<const Description> description = DescriptionOf(f);
	ApplyDefaults(copy, description->settings);
	if (!description->technique_names.empty())
		obs_data_set_default_string(copy, kTechniqueKey, description->technique_names[0].c_str());
}

std::string ReshadeFilterStatus(obs_source *filter)
{
	ReshadeFilter *f = FilterOf(filter);
	return f ? DescriptionOf(f)->status : std::string();
}

void ApplyReshadeLastFolder(obs_source *filter, obs_data *settings)
{
	if (FilterOf(filter) && settings)
		SetFolderFromLast(settings);
}

bool ReshadeFilterBusy(obs_source *filter)
{
	ReshadeFilter *f = FilterOf(filter);
	if (!f || !f->worker)
		return false;
	// In this order: prepare sets `working` before it takes a result, and Update and prepare keep it set while they replace a
	// request, so no step between the three reads is missed.
	if (f->worker->busy())
		return true;
	const uint64_t now = NowNs();
	const uint64_t drawn_ns = f->last_render_ns.load();
	const bool drawn = drawn_ns && (drawn_ns >= now || now - drawn_ns < kDrawnNs);
	if (drawn && f->worker->hasResult())
		return true; // its next frame makes the runtime
	// A filter with no picture yet (no size known: a capture with no signal) compiles nothing, so it is not busy: its first compile,
	// when the picture comes, is unguarded, as a recompile for a new size is (the last review's R1).
	return f->working.load();
}

void SetReshadeCompileDelayForCheck(uint32_t ms)
{
	g_compile_delay_ms = ms;
}

uint64_t ReshadeFilterPanelRebuildsForCheck(obs_source *filter)
{
	ReshadeFilter *f = FilterOf(filter);
	return f ? f->panel_rebuilds.load() : 0;
}

uint64_t ReshadeFilterResultsForCheck(obs_source *filter)
{
	ReshadeFilter *f = FilterOf(filter);
	return f ? f->results.load() : 0;
}

std::string ReshadeFilterPanelStatusForCheck(obs_source *filter)
{
	if (!FilterOf(filter))
		return std::string();
	obs_properties_t *props = obs_source_properties(filter);
	const char *text = props ? obs_property_long_description(obs_properties_get(props, kStatusKey)) : nullptr;
	std::string status = text ? text : "";
	obs_properties_destroy(props);
	return status;
}

uint64_t ReshadeFilterCompilesForCheck(obs_source *filter)
{
	ReshadeFilter *f = FilterOf(filter);
	return f && f->worker ? f->worker->compiles() : 0;
}

} // namespace yavcu
