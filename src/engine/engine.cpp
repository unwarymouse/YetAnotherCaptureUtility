// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/engine.h"
#include "engine/adapters.h"
#include "engine/filter_chain.h"
#include "engine/filter_file.h"
#include "engine/frame_tap.h"
#include "engine/obs_log.h"
#include "engine/plugin_loader.h"
#include "engine/record_audio.h"
#include "engine/recorder.h"
#include "engine/test_pattern.h"
#include "engine/window_capture.h"
#include "engine/win_file.h"
#include "engine/window_list.h"
#include "reshade/reshade_filter.h"
#include "core/clock.h"
#include "core/record_presets.h"
#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <obs.h>
#include <util/bmem.h>
#include <util/platform.h>
#include <shlobj.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

namespace yavcu {
namespace {

// libobs's canvas settings beside its size: the live view's (120 fps, BGRA, sRGB, full range), or a recording's (plan 27: the
// recording canvas's rate, NV12, Rec. 709, partial range, OBS's defaults, so the hardware encoders take their texture path).
struct CanvasMode {
	FrameRate rate{120, 1};
	bool record = false;
};

int ResetVideo(uint32_t width, uint32_t height, uint32_t adapter, const CanvasMode &mode)
{
	obs_video_info ovi = {};
	ovi.graphics_module = "libobs-d3d11";
	ovi.fps_num = mode.rate.num; // the live view's 120: a new capture frame waits at most about 8 ms for the next tick
	ovi.fps_den = mode.rate.den;
	ovi.base_width = width;
	ovi.base_height = height;
	ovi.output_width = width;
	ovi.output_height = height;
	ovi.output_format = mode.record ? VIDEO_FORMAT_NV12 : VIDEO_FORMAT_BGRA;
	ovi.adapter = adapter;
	ovi.gpu_conversion = true;
	ovi.colorspace = mode.record ? VIDEO_CS_709 : VIDEO_CS_SRGB;
	ovi.range = mode.record ? VIDEO_RANGE_PARTIAL : VIDEO_RANGE_FULL;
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

// The written name of the adapter libobs's Direct3D 11 device is on (plan decision 6): its LUID found in ListAdapters(), else the
// device's own description; empty when the device or its adapter cannot be read.
std::string ObsAdapterName()
{
	obs_enter_graphics();
	ID3D11Device *device = static_cast<ID3D11Device *>(gs_get_device_obj());
	obs_leave_graphics();
	if (!device)
		return std::string();
	Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
	Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
	DXGI_ADAPTER_DESC desc = {};
	if (FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf()))) ||
	    FAILED(dxgi_device->GetAdapter(adapter.GetAddressOf())) || FAILED(adapter->GetDesc(&desc)))
		return std::string();
	const uint64_t luid = ((uint64_t)(uint32_t)desc.AdapterLuid.HighPart << 32) | desc.AdapterLuid.LowPart;
	for (const DxgiAdapter &a : ListAdapters())
		if (a.luid == luid)
			return a.written_name;
	const int size = WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, nullptr, 0, nullptr, nullptr);
	if (size <= 1)
		return std::string();
	std::string name((size_t)size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name.data(), size, nullptr, nullptr);
	name.resize((size_t)size - 1);
	return name;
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

// Plan 26: the program's modes as libobs's, one to one.
obs_deinterlace_mode ObsDeinterlaceMode(DeinterlaceMode mode)
{
	switch (mode) {
	case DeinterlaceMode::Off:
		return OBS_DEINTERLACE_MODE_DISABLE;
	case DeinterlaceMode::Discard:
		return OBS_DEINTERLACE_MODE_DISCARD;
	case DeinterlaceMode::Retro:
		return OBS_DEINTERLACE_MODE_RETRO;
	case DeinterlaceMode::Blend:
		return OBS_DEINTERLACE_MODE_BLEND;
	case DeinterlaceMode::Blend2x:
		return OBS_DEINTERLACE_MODE_BLEND_2X;
	case DeinterlaceMode::Linear:
		return OBS_DEINTERLACE_MODE_LINEAR;
	case DeinterlaceMode::Linear2x:
		return OBS_DEINTERLACE_MODE_LINEAR_2X;
	case DeinterlaceMode::Yadif:
		return OBS_DEINTERLACE_MODE_YADIF;
	case DeinterlaceMode::Yadif2x:
		return OBS_DEINTERLACE_MODE_YADIF_2X;
	}
	return OBS_DEINTERLACE_MODE_DISABLE;
}

DeinterlaceMode ModeFromObs(obs_deinterlace_mode mode)
{
	for (const DeinterlaceMode m : kDeinterlaceModes)
		if (ObsDeinterlaceMode(m) == mode)
			return m;
	return DeinterlaceMode::Off;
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

// obs_source_create of a type that is not registered (its plugin did not load) does not return null: libobs logs "Source ID
// not found" and returns an empty placeholder source. The capture code relies on null for a missing type, so it asks first.
obs_source_t *CreateKnownSource(const char *id, const char *name, obs_data_t *settings)
{
	if (!obs_source_get_display_name(id)) {
		blog(LOG_WARNING, "The source type %s is not loaded", id);
		return nullptr;
	}
	return obs_source_create(id, name, settings, nullptr);
}

// win-wasapi's application audio capture (plan 21).
constexpr const char *kProcessSoundId = "wasapi_process_output_capture";
// WINDOW_PRIORITY_EXE of obs-studio/libobs/util/windows/window-helpers.h (CLASS 0, TITLE 1, EXE 2): win-wasapi finds the window
// of the same program first, then the same title.
constexpr int64_t kWindowPriorityExe = 2;
constexpr uint64_t kWindowWatchNs = 1'000'000'000ull; // the window watch acts at most once a second

// An application audio source for the program of OBS's window text, or null.
obs_source_t *CreateProcessSound(const std::string &window_text)
{
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "window", window_text.c_str());
	obs_data_set_int(s, "priority", kWindowPriorityExe);
	obs_source_t *sound = CreateKnownSource(kProcessSoundId, "window sound", s);
	obs_data_release(s);
	if (!sound)
		blog(LOG_WARNING, "The application audio source for %s could not be created", window_text.c_str());
	return sound;
}

int64_t HandleNumber(HWND hwnd)
{
	return (int64_t)(intptr_t)hwnd;
}

// A path relative to the program's folder (dist\bin\64bit) as a full path, with forward slashes as libobs wants them (see
// LoadThirdPartyPlugins).
std::string ProgramPath(const std::wstring &relative)
{
	wchar_t exe[MAX_PATH];
	const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
	if (length == 0 || length >= MAX_PATH)
		return std::string();
	std::wstring path(exe, length);
	path.resize(path.find_last_of(L'\\') + 1);
	path += relative;
	wchar_t full[MAX_PATH];
	const DWORD full_length = GetFullPathNameW(path.c_str(), MAX_PATH, full, nullptr);
	if (full_length > 0 && full_length < MAX_PATH)
		path.assign(full, full_length);
	std::string utf8 = Utf8(path);
	std::replace(utf8.begin(), utf8.end(), '\\', '/');
	return utf8;
}

// Plan 22: opens and starts yavcu-game-capture.dll (decision 1). Returns the module, or null with *error set.
obs_module_t *OpenGameCapture(std::string *error)
{
	const std::string bin_path = ProgramPath(L"yavcu-game-capture.dll");
	const std::string data_path = ProgramPath(L"..\\..\\core\\win-capture\\data");
	obs_module_t *module = nullptr;
	const int code = bin_path.empty() ? MODULE_ERROR : obs_open_module(&module, bin_path.c_str(), data_path.c_str());
	if (code != MODULE_SUCCESS) {
		*error = "The game capture plugin (yavcu-game-capture.dll) could not be opened (libobs code " + std::to_string(code) +
			 ").";
	} else if (!obs_init_module(module)) {
		*error = "The game capture plugin (yavcu-game-capture.dll) failed to start.";
	} else {
		error->clear();
		blog(LOG_INFO, "game capture: %s loaded, data %s", bin_path.c_str(), data_path.c_str());
		return module;
	}
	blog(LOG_WARNING, "game capture: %s (%s, data %s)", error->c_str(), bin_path.c_str(), data_path.c_str());
	return nullptr;
}

// OBS's game capture (plan 22) and its settings, as obs-studio/plugins/win-capture/game-capture.c names them.
constexpr const char *kGameCaptureId = "game_capture";

// The picture page's text while a game capture is not hooked (the spec's texts).
std::string GameWaiting(GameMode mode, const std::string &title)
{
	if (mode == GameMode::Window)
		return "Waiting for " + title + ".";
	return "Waiting for a game to go fullscreen.";
}

std::string CalldataText(calldata_t *data, const char *name)
{
	const char *text = calldata_string(data, name);
	return text ? text : "";
}

} // namespace

struct Engine::Impl {
	std::atomic<bool> running{false}; // read by log() on other threads
	obs_source_t *source = nullptr; // the video source, in output channel 0
	// Plan 21: the application audio source of a window or display capture, in output channel 1 (decision 2); null when the
	// sound is the video source's own (a capture card, the test pattern) or there is none.
	obs_source_t *sound = nullptr;
	CaptureKind kind = CaptureKind::Card;
	bool test_pattern = false;
	std::string card_device_id;
	mutable std::string card_name; // looked up when first asked for (captureName)
	mutable bool card_name_known = false;
	WindowTarget window_target; // the saved window of a window capture
	std::string window_title;   // the title of the window found (the saved title while waiting)
	HWND window_handle = nullptr;
	bool window_waiting = false;
	uint64_t window_check_ns = 0;
	int display = 1;
	bool own_windows_for_check = false;
	bool game_unavailable_for_check = false; // plan 22: gameCaptureAvailable reports false (the dialog's greyed Game choice)
	std::string own_window_class_for_check; // with own_windows_for_check: only own windows of this class (empty: all)
	uint32_t canvas_w = 1920;
	uint32_t canvas_h = 1080;
	CanvasMode canvas_mode; // plan 27: the live view's, or the recording's while one runs
	uint64_t last_start_ms = 0; // how long the last start took (lastStartMsForCheck)
	// Plan 23: the DXGI adapter of start's and every canvas change's obs_reset_video; the check's adapter that fails on purpose;
	// the adapter libobs's device is on (after a start); why the last start could not start the graphics.
	uint32_t adapter = 0;
	uint32_t fail_adapter = UINT32_MAX;
	std::string adapter_name;
	bool append_log = false; // appendLogAtNextStart
	std::string video_error_reason;
	int volume = 100;
	bool muted = false;
	int audio_delay_ms = 0;
	// Plan 26: Engine::setDeinterlace's choice, applied to every capture device and test pattern source.
	DeinterlaceMode deinterlace = DeinterlaceMode::Off;
	FieldOrder field_order = FieldOrder::Top;
	bool video_failed = false; // the canvas could neither be changed nor restored
	std::vector<PluginRow> plugin_rows;
	// Plan 22: yavcu-game-capture.dll, opened at start (libobs frees it at obs_shutdown); why it is not available, empty when it is.
	obs_module_t *game_module = nullptr;
	std::string game_capture_error;
	// A game capture's state (plan 22). The hooked and unhooked signals arrive on libobs's video thread (game capture's tick), so
	// the fields they set are guarded by game_mutex; the owner thread makes the sound source at its next updateWindowCapture.
	// The signal handlers never call into libobs while they hold the mutex, and the owner thread never holds it while it
	// disconnects them (signal_handler_disconnect waits for a handler that is running).
	mutable std::mutex game_mutex;
	bool game_hooked = false;
	WindowTarget game_hooked_window; // the window the hook reported last (title, class, executable)
	bool game_hook_pending = false;  // a hooked signal the owner thread has not acted on yet
	std::string game_waiting;        // GameWaiting for the capture's mode and window
	std::string game_name;           // captureName: the hooked window's title, else game_waiting's subject
	// Owner thread only.
	bool game_connected = false; // the handlers are connected to `source`'s signals
	bool game_sound_on = false;  // config.window_sound of the game capture
	std::string game_sound_exe;  // the executable whose sound the current sound source follows
	FrameTap tap;
	FilterChain filters; // the user's filters (plan 15)
	// Plan 27: the recording (owner thread; the recorder's stop signal only touches its own guarded fields), its sound (after the
	// tap, whose video timing it reads), the file, and the ends the window has not taken yet (takeRecordingEnd).
	Recorder recorder;
	RecordAudio record_audio{tap};
	std::string record_path;
	std::deque<RecordEnd> record_ends;

	// The source that carries the sound: the application audio source, else the video source itself.
	obs_source_t *carrier() const { return sound ? sound : source; }
	bool carrierHasAudio() const
	{
		obs_source_t *c = carrier();
		return c && (obs_source_get_output_flags(c) & OBS_SOURCE_AUDIO);
	}

	void applyAudio()
	{
		// libobs removes a source from the monitoring mix on destroy only when the source has audio,
		// so monitoring a video-only source (the test pattern) leaves a dangling mix entry that
		// crashes obs_shutdown.
		if (!carrierHasAudio())
			return;
		obs_source_t *c = carrier();
		obs_source_set_audio_mixers(c, 0); // sound device only, no output mix
		obs_source_set_volume(c, (float)volume / 100.0f);
		obs_source_set_sync_offset(c, (int64_t)audio_delay_ms * 1'000'000); // nanoseconds
		// The monitor ignores the source's mute flag, so mute switches monitoring off.
		obs_source_set_monitoring_enabled(c, !muted);
	}

	// Plan 26: the deinterlacing on the current source when it is a capture device's or the test pattern's (kind Card; a source of
	// asynchronous video), and whether the tap hands on second fields. Window, display and game capture get no mode.
	void applyDeinterlace()
	{
		const bool card = source && kind == CaptureKind::Card;
		const bool two = card && IsTwoFieldMode(deinterlace);
		if (!two)
			tap.setTwoFields(false); // before libobs stops showing two fields: the tap never looks for a field it no longer shows
		if (card) {
			obs_source_set_deinterlace_mode(source, ObsDeinterlaceMode(deinterlace));
			obs_source_set_deinterlace_field_order(source, field_order == FieldOrder::Bottom ? OBS_DEINTERLACE_FIELD_ORDER_BOTTOM
												      : OBS_DEINTERLACE_FIELD_ORDER_TOP);
		}
		if (two)
			tap.setTwoFields(true); // after libobs shows two fields (see FrameTap::Impl::pickup)
	}

	// `new_sound`: a separate source of the sound (plan 21), or null when the sound is the video source's own or there is none.
	void setSource(obs_source_t *new_source, obs_source_t *new_sound = nullptr)
	{
		clearSource();
		source = new_source;
		sound = new_sound != new_source ? new_sound : nullptr;
		// The source goes into the canvas before the tap is attached: libobs ticks every source,
		// shown or not, so a frame the tap picked up before the source is in output channel 0 would
		// be a copy of the empty canvas.
		obs_set_output_source(0, source);
		// A separate sound source in channel 1, so libobs treats it as active (it captures and its monitor plays), as OBS's
		// desktop audio channels are (decision 2).
		if (sound)
			obs_set_output_source(1, sound);
		tap.attachTo(source, carrier());
		filters.attachTo(source, carrier()); // the user's filters after the program's own (plan 15)
		applyAudio();
	}

	static void OnGameHooked(void *param, calldata_t *data)
	{
		Impl *d = static_cast<Impl *>(param);
		WindowTarget window{CalldataText(data, "title"), CalldataText(data, "class"), CalldataText(data, "executable")};
		blog(LOG_INFO, "game capture: hooked %s", ObsWindowText(window).c_str());
		std::lock_guard<std::mutex> lock(d->game_mutex);
		d->game_hooked = true;
		if (!window.title.empty())
			d->game_name = window.title;
		d->game_hooked_window = std::move(window);
		d->game_hook_pending = true;
	}

	static void OnGameUnhooked(void *param, calldata_t *)
	{
		Impl *d = static_cast<Impl *>(param);
		blog(LOG_INFO, "game capture: unhooked");
		// A hooked and then an unhooked between two polls clears the pending flag, so no sound source is made (decision 5).
		std::lock_guard<std::mutex> lock(d->game_mutex);
		d->game_hooked = false;
		d->game_hook_pending = false;
	}

	// Connects the handlers to a new game capture before it goes into output channel 0, so a hooked it fires then is not missed.
	void connectGame(obs_source_t *game_source)
	{
		signal_handler_t *handler = obs_source_get_signal_handler(game_source);
		signal_handler_connect(handler, "hooked", OnGameHooked, this);
		signal_handler_connect(handler, "unhooked", OnGameUnhooked, this);
		game_connected = true;
	}

	// Before the game capture is released: once this returns no handler runs or will run.
	void disconnectGame()
	{
		if (!game_connected)
			return;
		signal_handler_t *handler = obs_source_get_signal_handler(source);
		signal_handler_disconnect(handler, "hooked", OnGameHooked, this);
		signal_handler_disconnect(handler, "unhooked", OnGameUnhooked, this);
		game_connected = false;
		std::lock_guard<std::mutex> lock(game_mutex);
		game_hooked = false;
		game_hook_pending = false;
		game_hooked_window = WindowTarget();
		game_waiting.clear();
		game_name.clear();
	}

	// Decision 5: after a hooked signal, the sound source for the hooked window's program, when the sound is on and the current
	// sound source does not already follow that program (it is kept across unhooked). Owner thread.
	void updateGameSound()
	{
		WindowTarget window;
		{
			std::lock_guard<std::mutex> lock(game_mutex);
			if (!game_hook_pending)
				return;
			game_hook_pending = false;
			window = game_hooked_window;
		}
		if (!game_sound_on || (sound && window.exe == game_sound_exe))
			return;
		obs_source_t *new_sound = CreateProcessSound(ObsWindowText(window));
		if (!new_sound)
			return;
		blog(LOG_INFO, "game capture: the sound of %s", window.exe.c_str());
		replaceSound(new_sound);
		game_sound_exe = window.exe;
	}

	// Puts new_sound in output channel 1 in place of the current sound source (or of the video source's own sound), with the
	// tap's sync beep and the user's audio filters moved onto it, in clearSource's order.
	void replaceSound(obs_source_t *new_sound)
	{
		filters.detach();
		tap.detach();
		if (carrierHasAudio())
			obs_source_set_monitoring_enabled(carrier(), false);
		if (sound) {
			obs_set_output_source(1, nullptr);
			obs_source_release(sound);
		}
		sound = new_sound;
		obs_set_output_source(1, sound);
		tap.attachTo(source, carrier());
		filters.attachTo(source, carrier());
		applyAudio();
		// Plan 27: the recording's sound follows (the forwarder holds a reference on the old source until it lets go of it here).
		if (record_audio.running())
			record_audio.moveTo(carrier());
	}

	// Plan 27: the canvas in a new mode (the recording's rate, NV12, Rec. 709, partial range; or the live view's), at the current size
	// and adapter. On a failure the old mode is set again. True when the new mode holds. Owner thread.
	bool resetCanvasMode(const CanvasMode &mode)
	{
		const int failed = ResetVideo(canvas_w, canvas_h, adapter, mode);
		if (failed == OBS_VIDEO_SUCCESS) {
			canvas_mode = mode;
			video_failed = false; // as setCanvasSize: libobs has working video again
			return true;
		}
		blog(LOG_WARNING, "Could not change the canvas to %u/%u fps (%s)", mode.rate.num, mode.rate.den, VideoErrorText(failed));
		const int restored = ResetVideo(canvas_w, canvas_h, adapter, canvas_mode);
		if (restored != OBS_VIDEO_SUCCESS) {
			// As setCanvasSize: libobs has no working video now. The mode is the live view's, the one most likely to work, so the next
			// setCanvasSize (which tries again while video_failed is set) asks for a canvas that can hold.
			clearSource();
			video_failed = true;
			blog(LOG_ERROR, "Could not restore the canvas to %u/%u fps either (%s); video has stopped", canvas_mode.rate.num,
			     canvas_mode.rate.den, VideoErrorText(restored));
			canvas_mode = CanvasMode{};
		}
		return false;
	}

	void clearSource()
	{
		if (!source && !sound)
			return;
		// Plan 27: the recording's sound lets go of the source (and of its reference on it), so the release below destroys it. The
		// engine's stop rule stops a recording before the source goes, so this matters only when video has failed during one.
		record_audio.moveTo(nullptr);
		disconnectGame(); // plan 22: no hooked or unhooked handler runs while the source goes
		game_sound_exe.clear();
		// The tap is detached before the source leaves output channel 0, so it never copies a canvas
		// without the source; when detach returns nothing of the source can be published any more.
		// It is also detached before the release, so libobs never destroys a source the tap's
		// filter is still on.
		filters.detach(); // the user's filters stay for the next source (plan 15)
		tap.detach();
		tap.setTwoFields(false); // plan 26: a new source decides again (applyDeinterlace)
		obs_set_output_source(0, nullptr);
		if (sound)
			obs_set_output_source(1, nullptr);
		// Monitoring off first, so the release does not depend on libobs's own clean-up order.
		if (carrierHasAudio())
			obs_source_set_monitoring_enabled(carrier(), false);
		if (sound) {
			obs_source_release(sound);
			sound = nullptr;
		}
		if (source) {
			obs_source_release(source);
			source = nullptr;
		}
		window_handle = nullptr;
		window_waiting = false;
		// The release only queues the destroy. Wait for it: a DirectShow source's destroy ends its
		// graph and thread, so a new source on the same device does not find it in use.
		obs_wait_for_destroy_queue();
	}

	// Plan 27: the live view's canvas after a recording, whatever happens. resetCanvasMode keeps the old mode when the new one fails
	// and the old one can be set again, so a canvas left in the recording's mode is tried once more; when that fails too, video is
	// treated as failed (as when no mode could be set): the next setCanvasSize asks for the live mode again.
	void restoreLiveCanvas()
	{
		if (resetCanvasMode(CanvasMode{}) || !canvas_mode.record)
			return;
		if (resetCanvasMode(CanvasMode{}) || !canvas_mode.record)
			return;
		clearSource();
		video_failed = true;
		canvas_mode = CanvasMode{};
		blog(LOG_ERROR, "recording: the live canvas could not be set again after the recording ended or failed to start; video has stopped");
	}

	// Plan 27: ends the recording: the sound forwarder off, the output stopped with its file finished (stop_output) or released
	// after libobs stopped it, and the live canvas back. A stop that failed (late, or never came) leaves its failure in the recorder
	// for the caller's recorder.failed (stopRecordingFor) or the next takeRecordingEnd (the window's own stop). Owner thread.
	void endRecording(bool stop_output)
	{
		record_audio.stop();
		bool finished = true;
		if (stop_output)
			finished = recorder.stop();
		else
			recorder.release();
		restoreLiveCanvas();
		if (finished)
			blog(LOG_INFO, "recording stopped: %s", record_path.c_str());
		else
			blog(LOG_WARNING, "recording stopped, its file not finished: %s", record_path.c_str());
	}

	void stopRecording()
	{
		if (recorder.active())
			endRecording(true);
	}

	// Decision 4: a change that resets libobs's canvas ends a running recording first, and the window learns why. One recording
	// gives exactly one end: a failure libobs reported before or during the stop wins over the reason.
	void stopRecordingFor(const char *reason)
	{
		if (!recorder.active())
			return;
		std::string failure;
		const bool failed_before = recorder.failed(&failure);
		endRecording(!failed_before);
		if (failed_before || recorder.failed(&failure))
			record_ends.push_back(RecordEnd{record_path, failure, true});
		else
			record_ends.push_back(RecordEnd{record_path, reason, false});
	}

	// The saved window among the open windows: the match's handle and title, or false.
	bool findWindow(HWND *handle, std::string *title) const
	{
		const std::vector<WindowInfo> windows = ListWindows(own_windows_for_check, own_window_class_for_check);
		const int index = BestWindow(windows, window_target);
		if (index < 0)
			return false;
		*handle = reinterpret_cast<HWND>((uintptr_t)windows[(size_t)index].handle);
		*title = windows[(size_t)index].target.title;
		return true;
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
	const uint64_t start_ns = os_gettime_ns();
	d->video_error_reason.clear();
	d->record_ends.clear(); // plan 27: an end of the last session is not this one's
	OpenLog(log_path, d->append_log);
	d->append_log = false;
	auto fail = [&](const std::string &message, bool shutdown) {
		if (shutdown)
			obs_shutdown();
		ReleaseWindowCapture(); // plan 23: libobs-winrt.dll fresh at the next start
		CloseLog();
		d->plugin_rows.clear();
		d->game_module = nullptr; // freed by obs_shutdown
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

	const int video = d->adapter == d->fail_adapter
				  ? OBS_VIDEO_NOT_SUPPORTED
				  : ResetVideo(d->canvas_w, d->canvas_h, d->adapter, d->canvas_mode);
	if (video != OBS_VIDEO_SUCCESS) {
		d->video_error_reason = VideoErrorText(video);
		return fail(std::string("The OBS engine could not start video: ") + VideoErrorText(video) + ".", true);
	}
	d->adapter_name = ObsAdapterName();
	blog(LOG_INFO, "graphics adapter: %s (DXGI %u)", d->adapter_name.c_str(), d->adapter);

	// obs_load_core_modules() would otherwise try all 28 bundled plugins: frontend-tools crashes the
	// process without the OBS main window, win-capture rewrites the machine-wide OBS hook folder, and
	// rtmp-services contacts obsproject.com. Core plugins not on a non-empty safe list are skipped.
	// The list is UsedObsPlugins (plan 14 added obs-vst3). Plan 27 added OBS's encoders (obs-x264, obs-ffmpeg for AAC and the
	// AMD encoders, obs-nvenc, obs-qsv11) and the file outputs (obs-outputs: the MP4 output) for File > Start Recording.
	for (const std::string &name : UsedObsPlugins())
		obs_add_safe_module(name.c_str());

	// Only win-dshow is required; it is checked below.
	if (!obs_load_core_modules())
		blog(LOG_WARNING, "One or more OBS plugins failed to load.");
	d->plugin_rows = ObsPluginRows(FindObsCorePlugins());
	// Plan 22: the program's own game capture plugin, after OBS's plugins and before the third-party ones. A failure is logged and
	// kept for the dialog (gameCaptureError); the rest of the engine works without it.
	d->game_module = OpenGameCapture(&d->game_capture_error);
	// Third-party plugins (plan 14) after OBS's own and before the post-load calls, as OBS itself does.
	if (plugins) {
		std::vector<PluginRow> third = DecidePlugins(FindThirdPartyPlugins(*plugins), plugins->off, plugins->crashed);
		LoadThirdPartyPlugins(&third, plugins->marker_path);
		d->plugin_rows.insert(d->plugin_rows.end(), third.begin(), third.end());
	}
	for (const PluginRow &row : d->plugin_rows)
		blog(LOG_INFO, "plugin %s (%s): %s", row.plugin.name.c_str(), row.plugin.bin_path.c_str(),
		     PluginStateText(row).c_str());
	// Each module's post_load runs here, the third-party ones' too: under the crash guard when there is one.
	PostLoadPlugins(d->plugin_rows, plugins ? plugins->marker_path : std::string());
	if (!obs_source_get_display_name("dshow_input"))
		return fail("The capture plugin (win-dshow) did not load. Is the program running from dist\\bin\\64bit?",
			    true);
	RegisterTestPattern();
	RegisterRecordAudio(); // plan 27: the recording's sound
	RegisterWindowCapture(); // plan 21
	RegisterReshadeFilter(); // plan 24: Video > Filters...'s ReShade effect
	d->tap.install();
	if (!d->tap.installed())
		return fail("The frame handoff could not be set up.", true);
	d->filters.install();

	blog(LOG_INFO, "YAVCU engine started, libobs %s", obs_get_version_string());
	d->running = true;
	d->last_start_ms = (os_gettime_ns() - start_ns) / 1000000;
	return true;
}

void Engine::stop()
{
	if (!d->running)
		return;
	d->stopRecordingFor(kRecordReasonClosing);
	d->clearSource();
	d->filters.uninstall();
	d->tap.uninstall();
	obs_shutdown();
	ReleaseWindowCapture(); // plan 23: libobs-winrt.dll fresh at the next start
	blog(LOG_INFO, "Number of memory leaks: %ld", bnum_allocs());
	CloseLog();
	d->plugin_rows.clear();
	d->game_module = nullptr; // freed by obs_shutdown
	d->canvas_mode = CanvasMode{}; // the next start's canvas is the live view's
	d->running = false;
}

void Engine::setAdapter(uint32_t dxgi_index)
{
	d->adapter = dxgi_index;
}

void Engine::appendLogAtNextStart()
{
	d->append_log = true;
}

uint32_t Engine::adapterIndex() const
{
	return d->adapter;
}

std::string Engine::adapterName() const
{
	return d->adapter_name;
}

std::string Engine::videoErrorReason() const
{
	return d->video_error_reason;
}

void Engine::failAdapterForCheck(uint32_t dxgi_index)
{
	d->fail_adapter = dxgi_index;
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
	d->stopRecordingFor(kRecordReasonSource);
	// First, so the old capture has ended (and released its device) before the new one opens it.
	d->clearSource();
	d->kind = config.kind;
	d->test_pattern = false;
	if (config.kind == CaptureKind::Card) {
		d->card_device_id = config.device_id;
		d->card_name_known = false;
		obs_data_t *settings = DshowSettings(config);
		obs_source_t *source = CreateKnownSource("dshow_input", "capture", settings);
		obs_data_release(settings);
		if (source) {
			d->setSource(source); // the card's own source carries its sound
			d->applyDeinterlace(); // plan 26
		}
		return;
	}
	if (config.kind == CaptureKind::Game) {
		// Plan 22: OBS's game capture, which draws itself (decision 6); its sound source is made once it hooks (decision 5).
		if (d->game_unavailable_for_check) {
			// As when the plugin did not load and the source cannot be created: no source, no waiting text.
			blog(LOG_WARNING, "game capture: switched off for a check");
			return;
		}
		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "capture_mode", config.game_mode == GameMode::Window ? "window" : "any_fullscreen");
		obs_data_set_string(settings, "window", ObsWindowText(config.window).c_str());
		obs_data_set_int(settings, "priority", kWindowPriorityExe);
		obs_data_set_bool(settings, "capture_cursor", config.cursor);
		obs_data_set_bool(settings, "anti_cheat_hook", config.game_anticheat);
		obs_source_t *source = CreateKnownSource(kGameCaptureId, "game capture", settings);
		obs_data_release(settings);
		if (!source) {
			blog(LOG_WARNING, "game capture: the source could not be created");
			return;
		}
		// The game state and the handlers first, so a hooked fired as soon as the source is in output channel 0 is not missed
		// and its name is not overwritten. setSource's own clearSource does nothing here (the old source is already gone).
		{
			std::lock_guard<std::mutex> lock(d->game_mutex);
			d->game_waiting = GameWaiting(config.game_mode, config.window.title);
			d->game_name = config.game_mode == GameMode::Window && !config.window.title.empty() ? config.window.title
													 : "Game capture";
		}
		d->game_sound_on = config.window_sound;
		d->connectGame(source);
		d->setSource(source);
		blog(LOG_INFO, "game capture: %s, %s", config.game_mode == GameMode::Window ? "window" : "any fullscreen game",
		     config.game_mode == GameMode::Window ? ObsWindowText(config.window).c_str() : "");
		return;
	}
	// Window and display capture (plan 21).
	obs_data_t *settings = obs_data_create();
	obs_data_set_bool(settings, "cursor", config.cursor);
	obs_source_t *sound = nullptr;
	HWND handle = nullptr; // the window found (Window)
	if (config.kind == CaptureKind::Window) {
		d->window_target = config.window;
		d->window_title = config.window.title;
		std::string title;
		if (d->findWindow(&handle, &title)) {
			d->window_title = title;
		} else {
			blog(LOG_INFO, "window capture: no open window matches %s; waiting for it", ObsWindowText(config.window).c_str());
		}
		obs_data_set_string(settings, "kind", "window");
		obs_data_set_int(settings, "hwnd", HandleNumber(handle));
		if (config.window_sound)
			sound = CreateProcessSound(ObsWindowText(config.window));
	} else {
		d->display = config.display;
		obs_data_set_string(settings, "kind", "display");
		obs_data_set_int(settings, "monitor", config.display);
		if (!config.display_sound_window.empty())
			sound = CreateProcessSound(config.display_sound_window);
	}
	obs_source_t *source = CreateKnownSource(kWindowCaptureId, "window capture", settings);
	obs_data_release(settings);
	if (!source) {
		if (sound)
			obs_source_release(sound);
		return;
	}
	d->setSource(source, sound);
	// The window watch's state, after setSource (clearSource resets it).
	d->window_handle = handle;
	d->window_waiting = config.kind == CaptureKind::Window && !handle;
	d->window_check_ns = NowNs();
}

bool Engine::windowCaptureAvailable() const
{
	return d->running && hasSourceType(kWindowCaptureId) && WindowCaptureAvailable();
}

bool Engine::gameCaptureAvailable() const
{
	return d->running && d->game_module && hasSourceType("game_capture") && !d->game_unavailable_for_check;
}

std::string Engine::gameCaptureError() const
{
	if (d->game_unavailable_for_check)
		return "The game capture plugin (yavcu-game-capture.dll) is switched off for a check.";
	if (d->running && d->game_module && !hasSourceType("game_capture"))
		return "The game capture plugin (yavcu-game-capture.dll) did not register game capture.";
	return d->game_capture_error;
}

bool Engine::gameHooked() const
{
	std::lock_guard<std::mutex> lock(d->game_mutex);
	return d->game_hooked;
}

std::string Engine::gameWaitingText() const
{
	std::lock_guard<std::mutex> lock(d->game_mutex);
	return d->game_hooked ? std::string() : d->game_waiting;
}

void Engine::forceGameUnavailableForCheck(bool on)
{
	d->game_unavailable_for_check = on;
}

void Engine::forceOwnHookForCheck(bool on)
{
	if (!d->running || !d->game_module)
		return;
	HMODULE module = static_cast<HMODULE>(obs_get_module_lib(d->game_module));
	using ForceOwnHook = void (*)(bool);
	const auto force = module ? reinterpret_cast<ForceOwnHook>(GetProcAddress(module, "yavcu_game_capture_force_own_hook"))
				  : nullptr;
	if (!force) {
		blog(LOG_WARNING, "game capture: yavcu_game_capture_force_own_hook was not found in the plugin");
		return;
	}
	force(on);
	blog(LOG_INFO, "game capture (check): the plugin's own hook %s", on ? "forced" : "no longer forced");
}

bool Engine::installedHookPresent() const
{
	PWSTR program_data = nullptr;
	if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &program_data))) {
		CoTaskMemFree(program_data); // the caller frees it even on failure
		return false;
	}
	const std::wstring folder = std::wstring(program_data) + L"\\obs-studio-hook\\";
	CoTaskMemFree(program_data);
	auto exists = [&](const wchar_t *name) {
		const DWORD attributes = GetFileAttributesW((folder + name).c_str());
		return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
	};
	return exists(L"graphics-hook32.dll") && exists(L"graphics-hook64.dll");
}

std::vector<WindowInfo> Engine::windows() const
{
	return ListWindows(d->own_windows_for_check, d->own_window_class_for_check);
}

std::vector<std::string> Engine::displays() const
{
	return ListDisplays();
}

std::vector<ListItem> Engine::soundPrograms() const
{
	std::vector<ListItem> out;
	if (!d->running)
		return out;
	obs_properties_t *props = obs_get_source_properties(kProcessSoundId);
	if (!props)
		return out;
	out = ReadList(props, "window");
	obs_properties_destroy(props);
	return out;
}

void Engine::updateWindowCapture()
{
	if (d->running && d->source && d->kind == CaptureKind::Game) {
		d->updateGameSound(); // plan 22: at each call, so the sound follows a hook at once
		return;
	}
	if (!d->running || !d->source || d->kind != CaptureKind::Window)
		return;
	const uint64_t now = NowNs();
	if (d->window_check_ns && now - d->window_check_ns < kWindowWatchNs)
		return;
	d->window_check_ns = now;
	if (d->window_handle && IsWindow(d->window_handle)) {
		// The title the window has now (a game's changes with its level or menu), for captureName; an empty title (a window
		// between two titles) keeps the last one.
		const std::string title = WindowTitle(d->window_handle);
		if (!title.empty())
			d->window_title = title;
		return;
	}
	HWND handle = nullptr;
	std::string title;
	if (!d->findWindow(&handle, &title)) {
		if (!d->window_waiting)
			blog(LOG_INFO, "window capture: the window %s is not open; waiting for it", d->window_title.c_str());
		d->window_handle = nullptr;
		d->window_waiting = true;
		return;
	}
	d->window_handle = handle;
	d->window_title = title;
	d->window_waiting = false;
	obs_data_t *settings = obs_data_create();
	obs_data_set_int(settings, "hwnd", HandleNumber(handle));
	obs_source_update(d->source, settings); // applied by libobs at the source's next tick
	obs_data_release(settings);
	blog(LOG_INFO, "window capture: found the window %s again", title.c_str());
}

bool Engine::windowWaiting() const
{
	return d->source && d->kind == CaptureKind::Window && d->window_waiting;
}

std::string Engine::captureName() const
{
	if (!d->source)
		return std::string();
	if (d->test_pattern)
		return "YAVCU test pattern";
	switch (d->kind) {
	case CaptureKind::Window:
		return d->window_title;
	case CaptureKind::Display:
		return "Display " + std::to_string(d->display);
	case CaptureKind::Game: {
		std::lock_guard<std::mutex> lock(d->game_mutex);
		return d->game_name;
	}
	case CaptureKind::Card:
		break;
	}
	if (!d->card_name_known) {
		d->card_name = d->card_device_id;
		for (const ListItem &item : captureOptions({}).devices)
			if (item.value == d->card_device_id)
				d->card_name = item.label;
		d->card_name_known = true;
	}
	return d->card_name;
}

void Engine::setOwnWindowsForCheck(bool on, const std::string &window_class)
{
	d->own_windows_for_check = on;
	d->own_window_class_for_check = on ? window_class : std::string();
}

std::string Engine::soundSourceIdForCheck() const
{
	const char *id = d->sound ? obs_source_get_id(d->sound) : nullptr;
	return id ? id : "";
}

std::string Engine::soundSourceWindowForCheck() const
{
	if (!d->sound)
		return std::string();
	obs_data_t *settings = obs_source_get_settings(d->sound);
	const char *window = obs_data_get_string(settings, "window");
	const std::string text = window ? window : "";
	obs_data_release(settings);
	return text;
}

void Engine::setTestPattern(uint32_t width, uint32_t height, uint32_t fps, bool with_audio, const TestPatternMotion &motion)
{
	if (!d->running)
		return;
	d->stopRecordingFor(kRecordReasonSource);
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
	obs_data_set_bool(settings, "interlaced", motion.interlaced);
	obs_data_set_int(settings, "clock_percent", motion.clock_percent);
	// libobs reads a source type's output flags from its registration, so the audio variant is a
	// second type (see RegisterTestPattern).
	obs_source_t *source = obs_source_create(with_audio ? kTestPatternAudioId : kTestPatternId, "test pattern",
						 settings, nullptr);
	obs_data_release(settings);
	if (!source)
		return;
	obs_source_set_async_unbuffered(source, true);
	d->setSource(source);
	d->kind = CaptureKind::Card;
	d->test_pattern = true;
	d->applyDeinterlace(); // plan 26: kind is Card now
}

void Engine::clearCapture()
{
	if (!d->running)
		return;
	d->stopRecordingFor(kRecordReasonSource);
	d->clearSource();
}

void Engine::setDeinterlace(DeinterlaceMode mode, FieldOrder order)
{
	d->deinterlace = mode;
	d->field_order = order;
	if (d->running)
		d->applyDeinterlace();
}

bool Engine::deinterlaceForCheck(DeinterlaceMode *mode, FieldOrder *order) const
{
	if (!d->running || !d->source)
		return false;
	*mode = ModeFromObs(obs_source_get_deinterlace_mode(d->source));
	*order = obs_source_get_deinterlace_field_order(d->source) == OBS_DEINTERLACE_FIELD_ORDER_BOTTOM ? FieldOrder::Bottom
													 : FieldOrder::Top;
	return true;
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
	if (width != d->canvas_w || height != d->canvas_h)
		d->stopRecordingFor(kRecordReasonSize);
	const int result = ResetVideo(width, height, d->adapter, d->canvas_mode);
	if (result == OBS_VIDEO_SUCCESS) {
		d->canvas_w = width;
		d->canvas_h = height;
		d->video_failed = false;
		return CanvasChange::Changed;
	}
	blog(LOG_WARNING, "Could not change the canvas to %ux%u: %s", width, height, VideoErrorText(result));
	const int restored = ResetVideo(d->canvas_w, d->canvas_h, d->adapter, d->canvas_mode);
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

bool Engine::recordEncoderAvailable(RecordEncoder encoder) const
{
	return d->running && obs_get_encoder_codec(RecordEncoderId(encoder)) != nullptr;
}

bool Engine::setRecordCanvasForCheck(const RecordCanvas *canvas)
{
	if (!d->running)
		return false;
	return d->resetCanvasMode(canvas ? CanvasMode{canvas->rate, true} : CanvasMode{});
}

bool Engine::canvasInfoForCheck(uint32_t *fps_num, uint32_t *fps_den, int *format)
{
	obs_video_info ovi = {};
	if (!d->running || !obs_get_video_info(&ovi))
		return false;
	*fps_num = ovi.fps_num;
	*fps_den = ovi.fps_den;
	*format = (int)ovi.output_format;
	return true;
}

uint64_t Engine::lastStartMsForCheck() const
{
	return d->last_start_ms;
}

std::string Engine::startRecording(const RecordJob &job)
{
	if (!d->running)
		return "the engine is not running";
	if (d->recorder.active())
		return "a recording is already running";
	if (!d->source || d->video_failed)
		return "there is no picture to record";
	const RecordCanvas canvas = RecordCanvasFor(job.source_rate, job.quality == RecordQuality::Lossless);
	if (!d->resetCanvasMode(CanvasMode{canvas.rate, true}))
		return "the canvas could not be set for recording";
	const std::string reason = d->recorder.start(job, canvas.divisor, d->canvas_w, d->canvas_h);
	if (!reason.empty()) {
		d->restoreLiveCanvas();
		return reason;
	}
	d->record_audio.start(d->carrier(), job.audio_offset_ms);
	d->record_path = job.path;
	blog(LOG_INFO, "recording: %s, encoder %s, quality %s, canvas %u/%u fps (divisor %u), source %u/%u", job.path.c_str(),
	     job.quality == RecordQuality::Lossless ? "utvideo" : RecordEncoderId(job.encoder), RecordQualityIniValue(job.quality),
	     canvas.rate.num, canvas.rate.den, canvas.divisor, job.source_rate.num, job.source_rate.den);
	return std::string();
}

void Engine::stopRecording()
{
	d->stopRecording();
}

bool Engine::recording() const
{
	return d->recorder.active();
}

std::string Engine::recordingPath() const
{
	return d->recorder.active() ? d->record_path : std::string();
}

uint64_t Engine::recordingStartNs() const
{
	return d->recorder.startNs();
}

void Engine::setRecordAudioOffsetMs(int ms)
{
	d->record_audio.setOffsetMs(ms);
}

bool Engine::takeRecordingEnd(RecordEnd *end)
{
	std::string reason;
	if (d->recorder.failed(&reason)) {
		// libobs stopped the output with an error (decision 4): clean up here, on the owner thread. After the window's own
		// stopRecording the recorder holds nothing any more, and only the end is queued.
		if (d->recorder.active())
			d->endRecording(false);
		blog(LOG_WARNING, "recording failed: %s: %s", d->record_path.c_str(), reason.c_str());
		d->record_ends.push_back(RecordEnd{d->record_path, reason, true});
	}
	if (d->record_ends.empty())
		return false;
	*end = d->record_ends.front();
	d->record_ends.pop_front();
	return true;
}

RecordSoundCounts Engine::recordSoundForCheck() const
{
	return d->record_audio.counts();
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
	if (d->carrierHasAudio() && !d->muted) {
		obs_source_set_monitoring_enabled(d->carrier(), false);
		obs_source_set_monitoring_enabled(d->carrier(), true);
	}
}

bool Engine::monitoring() const
{
	return d->carrierHasAudio() && obs_source_get_monitoring_enabled(d->carrier());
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
	if (d->carrierHasAudio())
		return (int)(obs_source_get_sync_offset(d->carrier()) / 1'000'000);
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

std::string Engine::filtersText() const
{
	return d->running ? d->filters.text() : FilterFileText({});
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
