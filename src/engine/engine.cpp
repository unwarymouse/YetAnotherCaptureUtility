// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/engine.h"
#include "engine/filter_chain.h"
#include "engine/frame_tap.h"
#include "engine/obs_log.h"
#include "engine/plugin_loader.h"
#include "engine/test_pattern.h"
#include <algorithm>
#include <atomic>
#include <string>
#include <obs.h>
#include <util/bmem.h>
#include <util/platform.h>

namespace yavcu {
namespace {

int ResetVideo(uint32_t width, uint32_t height)
{
	obs_video_info ovi = {};
	ovi.graphics_module = "libobs-d3d11";
	ovi.fps_num = 120; // a new capture frame waits at most about 8 ms for the next tick
	ovi.fps_den = 1;
	ovi.base_width = width;
	ovi.base_height = height;
	ovi.output_width = width;
	ovi.output_height = height;
	ovi.output_format = VIDEO_FORMAT_BGRA;
	ovi.adapter = 0;
	ovi.gpu_conversion = true;
	ovi.colorspace = VIDEO_CS_SRGB;
	ovi.range = VIDEO_RANGE_FULL;
	ovi.scale_type = OBS_SCALE_BILINEAR;
	return obs_reset_video(&ovi);
}

const char *VideoErrorText(int code)
{
	switch (code) {
	case OBS_VIDEO_NOT_SUPPORTED:
		return "the graphics card does not support Direct3D 11";
	case OBS_VIDEO_INVALID_PARAM:
		return "the video settings are invalid";
	case OBS_VIDEO_CURRENTLY_ACTIVE:
		return "video is in use";
	case OBS_VIDEO_MODULE_NOT_FOUND:
		return "libobs-d3d11.dll was not found";
	default:
		return "the renderer failed to start";
	}
}

// libobs appends "/<module>/<file>" to the module config path, so it gets forward slashes and no
// trailing separator.
std::string ModuleConfigPath(const std::string &dir)
{
	std::string path = dir;
	std::replace(path.begin(), path.end(), '\\', '/');
	while (path.size() > 1 && path.back() == '/')
		path.pop_back();
	return path;
}

std::vector<ListItem> ReadList(obs_properties_t *props, const char *name)
{
	std::vector<ListItem> out;
	obs_property_t *p = obs_properties_get(props, name);
	if (!p)
		return out;
	const bool is_int = obs_property_list_format(p) == OBS_COMBO_FORMAT_INT;
	const size_t count = obs_property_list_item_count(p);
	for (size_t i = 0; i < count; ++i) {
		ListItem item;
		const char *label = obs_property_list_item_name(p, i);
		item.label = label ? label : "";
		if (is_int) {
			item.int_value = obs_property_list_item_int(p, i);
		} else {
			const char *value = obs_property_list_item_string(p, i);
			item.value = value ? value : "";
		}
		item.disabled = obs_property_list_item_disabled(p, i);
		out.push_back(std::move(item));
	}
	return out;
}

obs_data_t *DshowSettings(const CaptureConfig &config)
{
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "video_device_id", config.device_id.c_str());
	obs_data_set_int(s, "res_type", config.resolution.empty() ? 0 : 1);
	obs_data_set_string(s, "resolution", config.resolution.c_str());
	obs_data_set_int(s, "frame_interval", config.frame_interval);
	obs_data_set_int(s, "video_format", config.video_format);
	obs_data_set_int(s, "buffering", 2);         // off: always the newest frame
	obs_data_set_int(s, "audio_output_mode", 0); // capture the audio into libobs
	obs_data_set_bool(s, "use_custom_audio_device", config.use_custom_audio);
	obs_data_set_string(s, "audio_device_id", config.audio_device_id.c_str());
	obs_data_set_bool(s, "deactivate_when_not_showing", false);
	obs_data_set_bool(s, "active", true);
	return s;
}

bool CollectAudioDevice(void *data, const char *name, const char *id)
{
	static_cast<std::vector<AudioDevice> *>(data)->push_back({name ? name : "", id ? id : ""});
	return true;
}

} // namespace

struct Engine::Impl {
	std::atomic<bool> running{false}; // read by log() on other threads
	obs_source_t *source = nullptr;
	uint32_t canvas_w = 1920;
	uint32_t canvas_h = 1080;
	int volume = 100;
	bool muted = false;
	int audio_delay_ms = 0;
	bool video_failed = false; // the canvas could neither be changed nor restored
	std::vector<PluginRow> plugin_rows;
	FrameTap tap;
	FilterChain filters; // the user's filters (plan 15)

	void applyAudio()
	{
		if (!source)
			return;
		// libobs removes a source from the monitoring mix on destroy only when the source has audio,
		// so monitoring a video-only source (the test pattern) leaves a dangling mix entry that
		// crashes obs_shutdown.
		if (!(obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO))
			return;
		obs_source_set_audio_mixers(source, 0); // sound device only, no output mix
		obs_source_set_volume(source, (float)volume / 100.0f);
		obs_source_set_sync_offset(source, (int64_t)audio_delay_ms * 1'000'000); // nanoseconds
		// The monitor ignores the source's mute flag, so mute switches monitoring off.
		obs_source_set_monitoring_enabled(source, !muted);
	}

	void setSource(obs_source_t *new_source)
	{
		clearSource();
		source = new_source;
		// The source goes into the canvas before the tap is attached: libobs ticks every source,
		// shown or not, so a frame the tap picked up before the source is in output channel 0 would
		// be a copy of the empty canvas.
		obs_set_output_source(0, source);
		tap.attachTo(source);
		filters.attachTo(source); // the user's filters after the program's own (plan 15)
		applyAudio();
	}

	void clearSource()
	{
		if (!source)
			return;
		// The tap is detached before the source leaves output channel 0, so it never copies a canvas
		// without the source; when detach returns nothing of the source can be published any more.
		// It is also detached before the release, so libobs never destroys a source the tap's
		// filter is still on.
		filters.detach(); // the user's filters stay for the next source (plan 15)
		tap.detach();
		obs_set_output_source(0, nullptr);
		// Monitoring off first, so the release does not depend on libobs's own clean-up order.
		if (obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO)
			obs_source_set_monitoring_enabled(source, false);
		obs_source_release(source);
		source = nullptr;
		// The release only queues the destroy. Wait for it: a DirectShow source's destroy ends its
		// graph and thread, so a new source on the same device does not find it in use.
		obs_wait_for_destroy_queue();
	}
};

Engine::Engine() : d(std::make_unique<Impl>()) {}

Engine::~Engine()
{
	stop();
}

bool Engine::start(const std::string &log_path, const std::string &plugin_config_dir, std::string *error,
		   const PluginLoadOptions *plugins)
{
	if (d->running)
		return true;
	OpenLog(log_path);
	auto fail = [&](const std::string &message, bool shutdown) {
		if (shutdown)
			obs_shutdown();
		CloseLog();
		d->plugin_rows.clear();
		if (error)
			*error = message;
		return false;
	};

	const std::string config_path = ModuleConfigPath(plugin_config_dir);
	if (config_path.empty() || os_mkdirs(config_path.c_str()) == MKDIR_ERROR)
		return fail("The plugin settings folder " + plugin_config_dir + " could not be created.", false);

	if (!obs_startup("en-US", config_path.c_str(), nullptr))
		return fail("The OBS engine failed to start.", false);

	obs_audio_info2 ai = {};
	ai.samples_per_sec = 48000;
	ai.speakers = SPEAKERS_STEREO;
	if (!obs_reset_audio2(&ai))
		return fail("The OBS engine could not start audio.", true);

	const int video = ResetVideo(d->canvas_w, d->canvas_h);
	if (video != OBS_VIDEO_SUCCESS)
		return fail(std::string("The OBS engine could not start video: ") + VideoErrorText(video) + ".", true);

	// obs_load_core_modules() would otherwise try all 28 bundled plugins: frontend-tools crashes the
	// process without the OBS main window, win-capture rewrites the machine-wide OBS hook folder, and
	// rtmp-services contacts obsproject.com. Core plugins not on a non-empty safe list are skipped.
	// The list is UsedObsPlugins (plan 14 added obs-vst3).
	for (const std::string &name : UsedObsPlugins())
		obs_add_safe_module(name.c_str());

	// Only win-dshow is required; it is checked below.
	if (!obs_load_core_modules())
		blog(LOG_WARNING, "One or more OBS plugins failed to load.");
	d->plugin_rows = ObsPluginRows(FindObsCorePlugins());
	// Third-party plugins (plan 14) after OBS's own and before the post-load calls, as OBS itself does.
	if (plugins) {
		std::vector<PluginRow> third = DecidePlugins(FindThirdPartyPlugins(*plugins), plugins->off, plugins->crashed);
		LoadThirdPartyPlugins(&third, plugins->marker_path);
		d->plugin_rows.insert(d->plugin_rows.end(), third.begin(), third.end());
	}
	for (const PluginRow &row : d->plugin_rows)
		blog(LOG_INFO, "plugin %s (%s): %s", row.plugin.name.c_str(), row.plugin.bin_path.c_str(),
		     PluginStateText(row).c_str());
	obs_post_load_modules();
	if (!obs_source_get_display_name("dshow_input"))
		return fail("The capture plugin (win-dshow) did not load. Is the program running from dist\\bin\\64bit?",
			    true);
	RegisterTestPattern();
	d->tap.install();
	if (!d->tap.installed())
		return fail("The frame handoff could not be set up.", true);
	d->filters.install();

	blog(LOG_INFO, "YAVCU engine started, libobs %s", obs_get_version_string());
	d->running = true;
	return true;
}

void Engine::stop()
{
	if (!d->running)
		return;
	d->clearSource();
	d->filters.uninstall();
	d->tap.uninstall();
	obs_shutdown();
	blog(LOG_INFO, "Number of memory leaks: %ld", bnum_allocs());
	CloseLog();
	d->plugin_rows.clear();
	d->running = false;
}

bool Engine::running() const
{
	return d->running;
}

const std::vector<PluginRow> &Engine::plugins() const
{
	return d->plugin_rows;
}

bool Engine::hasSourceType(const std::string &id) const
{
	return d->running && obs_source_get_display_name(id.c_str()) != nullptr;
}

void Engine::log(const std::string &text)
{
	if (d->running)
		blog(LOG_WARNING, "%s", text.c_str());
}

CaptureOptions Engine::captureOptions(const CaptureConfig &partial) const
{
	CaptureOptions out;
	if (!d->running)
		return out;
	obs_properties_t *props = obs_get_source_properties("dshow_input");
	if (!props)
		return out;
	obs_data_t *settings = DshowSettings(partial);
	obs_data_set_bool(settings, "use_custom_audio_device", true); // so the audio list is filled
	obs_properties_apply_settings(props, settings);

	out.devices = ReadList(props, "video_device_id");
	out.resolutions = ReadList(props, "resolution");
	out.video_formats = ReadList(props, "video_format");
	out.audio_devices = ReadList(props, "audio_device_id");
	for (ListItem &item : ReadList(props, "frame_interval")) {
		if (item.int_value > 0) // drop "match output" (-1) and "highest" (0)
			out.frame_intervals.push_back(std::move(item));
	}

	obs_data_release(settings);
	obs_properties_destroy(props);
	return out;
}

void Engine::setCapture(const CaptureConfig &config)
{
	if (!d->running)
		return;
	// First, so the old capture has ended (and released its device) before the new one opens it.
	d->clearSource();
	obs_data_t *settings = DshowSettings(config);
	obs_source_t *source = obs_source_create("dshow_input", "capture", settings, nullptr);
	obs_data_release(settings);
	if (source)
		d->setSource(source);
}

void Engine::setTestPattern(uint32_t width, uint32_t height, uint32_t fps, bool with_audio, const TestPatternMotion &motion)
{
	if (!d->running)
		return;
	d->clearSource(); // first, so the new source's name is free
	obs_data_t *settings = obs_data_create();
	obs_data_set_int(settings, "width", width);
	obs_data_set_int(settings, "height", height);
	obs_data_set_int(settings, "fps", fps);
	obs_data_set_bool(settings, "audio", with_audio);
	obs_data_set_int(settings, "step", motion.step);
	std::string repeats;
	for (const uint32_t r : motion.repeats)
		repeats += (repeats.empty() ? "" : ",") + std::to_string(r);
	obs_data_set_string(settings, "repeats", repeats.c_str());
	obs_data_set_int(settings, "hitch_after", motion.hitch_after);
	obs_data_set_int(settings, "hitch_ms", motion.hitch_ms);
	obs_data_set_bool(settings, "clock_from_start", motion.clock_from_start);
	// libobs reads a source type's output flags from its registration, so the audio variant is a
	// second type (see RegisterTestPattern).
	obs_source_t *source = obs_source_create(with_audio ? kTestPatternAudioId : kTestPatternId, "test pattern",
						 settings, nullptr);
	obs_data_release(settings);
	if (!source)
		return;
	obs_source_set_async_unbuffered(source, true);
	d->setSource(source);
}

void Engine::clearCapture()
{
	if (d->running)
		d->clearSource();
}

bool Engine::hasSource() const
{
	return d->source != nullptr;
}

bool Engine::sourceSize(uint32_t *width, uint32_t *height) const
{
	if (!d->source)
		return false;
	const uint32_t w = obs_source_get_width(d->source);
	const uint32_t h = obs_source_get_height(d->source);
	if (!w || !h)
		return false;
	*width = w;
	*height = h;
	return true;
}

CanvasChange Engine::setCanvasSize(uint32_t width, uint32_t height)
{
	if (!d->running || !width || !height)
		return CanvasChange::Failed;
	if (width == d->canvas_w && height == d->canvas_h && !d->video_failed)
		return CanvasChange::Unchanged;
	const int result = ResetVideo(width, height);
	if (result == OBS_VIDEO_SUCCESS) {
		d->canvas_w = width;
		d->canvas_h = height;
		d->video_failed = false;
		return CanvasChange::Changed;
	}
	blog(LOG_WARNING, "Could not change the canvas to %ux%u: %s", width, height, VideoErrorText(result));
	const int restored = ResetVideo(d->canvas_w, d->canvas_h);
	if (restored == OBS_VIDEO_SUCCESS) {
		d->video_failed = false;
		blog(LOG_WARNING, "The canvas stays at %ux%u", d->canvas_w, d->canvas_h);
		return CanvasChange::Failed;
	}
	d->clearSource();
	d->video_failed = true;
	blog(LOG_ERROR, "Could not restore the canvas to %ux%u either (%s); video has stopped", d->canvas_w,
	     d->canvas_h, VideoErrorText(restored));
	return CanvasChange::Failed;
}

bool Engine::videoFailed() const
{
	return d->video_failed;
}

std::vector<AudioDevice> Engine::monitorDevices() const
{
	std::vector<AudioDevice> out;
	if (d->running)
		obs_enum_audio_monitoring_devices(CollectAudioDevice, &out);
	return out;
}

void Engine::setMonitorDevice(const std::string &name, const std::string &id)
{
	if (!d->running)
		return;
	if (!obs_set_audio_monitoring_device(name.c_str(), id.c_str()))
		blog(LOG_WARNING, "Could not set the sound output device \"%s\" (%s)", name.c_str(), id.c_str());
	// libobs moves existing monitors only when the id changes, resolves "default" only when a monitor
	// is created, and never retries a monitor that failed to be created. Switching monitoring off and
	// on destroys the current source's monitor and creates a new one on the device now set. Only a
	// source with audio is ever monitored (see applyAudio), and a muted one has no monitor.
	if (d->source && (obs_source_get_output_flags(d->source) & OBS_SOURCE_AUDIO) && !d->muted) {
		obs_source_set_monitoring_enabled(d->source, false);
		obs_source_set_monitoring_enabled(d->source, true);
	}
}

bool Engine::monitoring() const
{
	return d->source && (obs_source_get_output_flags(d->source) & OBS_SOURCE_AUDIO) &&
	       obs_source_get_monitoring_enabled(d->source);
}

void Engine::setVolume(int percent)
{
	d->volume = std::clamp(percent, 0, 100);
	d->applyAudio();
}

void Engine::setMuted(bool muted)
{
	d->muted = muted;
	d->applyAudio();
}

void Engine::setAudioDelayMs(int ms)
{
	d->audio_delay_ms = std::clamp(ms, -1000, 1000);
	d->applyAudio();
}

int Engine::audioDelayMs() const
{
	if (d->source && (obs_source_get_output_flags(d->source) & OBS_SOURCE_AUDIO))
		return (int)(obs_source_get_sync_offset(d->source) / 1'000'000);
	return d->audio_delay_ms;
}

FrameTap &Engine::tap()
{
	return d->tap;
}

IFrameSource &Engine::frames()
{
	return d->tap;
}

IFrameSource &Engine::previewFrames()
{
	return d->tap.previewSource();
}

void Engine::setPreviewFrames(bool on)
{
	d->tap.setPreviewOn(on);
}

FilterFileStatus Engine::loadFilters(const FilterSetup &setup, bool *kept_bad)
{
	if (kept_bad)
		*kept_bad = false;
	if (!d->running)
		return FilterFileStatus::Missing;
	return d->filters.load(setup.file_path, setup.marker_path, setup.crashed, kept_bad);
}

bool Engine::saveFilters(const std::string &path) const
{
	return d->running && d->filters.save(path);
}

std::vector<FilterType> Engine::filterTypes(FilterKind kind) const
{
	return d->running ? d->filters.types(kind) : std::vector<FilterType>();
}

std::string Engine::filterTypeName(const std::string &type_id) const
{
	return d->running ? FilterChain::typeName(type_id) : type_id;
}

std::vector<FilterRow> Engine::filters(FilterKind kind) const
{
	return d->running ? d->filters.rows(kind) : std::vector<FilterRow>();
}

uint64_t Engine::addFilter(FilterKind kind, const std::string &type_id)
{
	return d->running ? d->filters.add(kind, type_id) : 0;
}

void Engine::removeFilter(uint64_t id)
{
	if (d->running)
		d->filters.remove(id);
}

bool Engine::renameFilter(uint64_t id, const std::string &name)
{
	return d->running && d->filters.rename(id, name);
}

void Engine::setFilterEnabled(uint64_t id, bool enabled)
{
	if (d->running)
		d->filters.setEnabled(id, enabled);
}

bool Engine::moveFilter(uint64_t id, int delta)
{
	return d->running && d->filters.move(id, delta);
}

bool Engine::changeFilterSettings(uint64_t id, const std::string &settings_json)
{
	return d->running && d->filters.changeSettings(id, settings_json);
}

bool Engine::resetFilterSettings(uint64_t id)
{
	return d->running && d->filters.resetSettings(id);
}

bool Engine::retryFilter(uint64_t id)
{
	return d->running && d->filters.retry(id);
}

obs_source *Engine::filterSource(uint64_t id) const
{
	return d->running ? d->filters.source(id) : nullptr;
}

// Also while not running: the chain only keeps the choice then (it has no source), and applies it when filters are attached.
void Engine::setFiltersOn(FilterKind kind, bool on)
{
	d->filters.setKindOn(kind, on);
}

bool Engine::filtersOn(FilterKind kind) const
{
	return d->filters.kindOn(kind);
}

void Engine::setFilterTiming(bool on)
{
	if (d->running)
		d->filters.setTiming(on);
}

void Engine::filterTimingTotals(uint64_t *frames, uint64_t *total_ns) const
{
	*frames = 0;
	*total_ns = 0;
	if (d->running)
		d->filters.timingTotals(frames, total_ns);
}

std::vector<std::string> Engine::sourceFilterNamesForCheck() const
{
	return d->running ? d->filters.attachedNames() : std::vector<std::string>();
}

std::string Engine::filterSettingsJsonForCheck(uint64_t id) const
{
	return d->running ? d->filters.settingsJson(id) : std::string();
}

bool Engine::canvasPixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4])
{
	return d->running && d->tap.pixelForCheck(x, y, bgra);
}

} // namespace yavcu
