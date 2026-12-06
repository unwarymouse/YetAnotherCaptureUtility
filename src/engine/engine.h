// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "core/deinterlace.h"
#include "core/filter_rules.h"
#include "core/plugin_list.h"
#include "core/record_presets.h"
#include "core/window_match.h"

struct obs_source; // libobs's obs_source_t, for the filter windows' panel (plan 15)

namespace yavcu {

struct ListItem {
	std::string label;
	std::string value;     // for text lists
	int64_t int_value = 0; // for number lists
	bool disabled = false;
};

struct CaptureConfig {
	// What is captured (plan 21): a capture card (the fields up to audio_device_id), a window or a display.
	CaptureKind kind = CaptureKind::Card;
	std::string device_id;  // win-dshow device id
	std::string resolution; // "1920x1080"; empty = device default
	int64_t frame_interval = 333333; // 100 ns units
	int video_format = 0;            // DShow::VideoFormat; 0 = any
	bool use_custom_audio = false;
	std::string audio_device_id;
	WindowTarget window;               // Window: the saved window, found again among the open windows (BestWindow)
	int display = 1;                   // Display: 1 the primary display, 2 the next one (engine/window_list.h's order)
	bool cursor = true;                // Window and Display: the mouse pointer is drawn
	bool window_sound = true;          // Window and Game: the window's program's sound (an application audio source)
	std::string display_sound_window;  // Display: OBS's window text of the program whose sound is played; empty for none
	// Game (plan 22): any fullscreen game, or the saved `window` (A specific window); OBS's anti-cheat compatibility hook. A game
	// capture also uses `cursor` and `window_sound`.
	GameMode game_mode = GameMode::Any;
	bool game_anticheat = true;
};

struct CaptureOptions {
	std::vector<ListItem> devices;         // value = device id
	std::vector<ListItem> resolutions;     // value = "WxH"
	std::vector<ListItem> frame_intervals; // int_value = interval in 100 ns units, always > 0
	std::vector<ListItem> video_formats;   // int_value = DShow::VideoFormat
	std::vector<ListItem> audio_devices;   // value = audio device id
};

struct AudioDevice {
	std::string name;
	std::string id;
};

class FrameTap;
class IFrameSource;

// The test pattern's motion (plan 8's checks of Adaptive frame generation): the bar moves `step` pixels per game frame, and
// each game frame is output as repeats[k % repeats.size()] identical pictures (all 1: every picture is new, as before plan
// 8); after hitch_after pictures (0: never) the pattern outputs nothing for hitch_ms, once, then goes on with the next game
// frame. clock_from_start: the pictures' capture times count from the pattern's start (1 ms for the first), as a DirectShow
// source's stream time starts again near 0 each time the source is opened; otherwise they are os_gettime_ns().
struct TestPatternMotion {
	uint32_t step = 8;
	std::vector<uint32_t> repeats{1};
	uint32_t hitch_after = 0;
	uint32_t hitch_ms = 0;
	bool clock_from_start = false;
	// Plan 26: an interlaced picture, two fields woven into each frame: the even lines show the bar where the frame's time puts it,
	// the odd lines half a step further on (the field after it in time, the top field first).
	bool interlaced = false;
	// Plan 26's final review: the pictures' capture times advance at this percentage of the real time (100: with it), as a device
	// whose clock runs slow, so libobs's unbuffered deinterlacing finds the newer of two queued frames due and pairs them; the
	// sound's times are not changed.
	uint32_t clock_percent = 100;
};

// What Engine::setCanvasSize did.
enum class CanvasChange {
	Unchanged, // the canvas already had that size (and video works)
	Changed,   // the canvas now has the new size
	Failed,    // the engine is not running, the size is zero, or libobs could not change it
};

// File > Start Recording (plan 27).
struct RecordJob {
	std::string path; // the file to write, UTF-8, extension included (RecordExtension)
	RecordFormat format = RecordFormat::Mkv;
	RecordEncoder encoder = RecordEncoder::X264;
	RecordQuality quality = RecordQuality::High;
	std::string advanced_json; // Advanced: the encoder's own settings (libobs's JSON); empty: the encoder's defaults
	FrameRate source_rate;     // the capture's rate (decision 5); {0, 1}: 60
	int audio_offset_ms = 0;   // the owner's own Audio Sync Offset, without frame generation's automatic part
};
// Checks: what the recording's sound forwarder (engine/record_audio.h) did with the sound packets of the current or last
// recording.
struct RecordSoundCounts {
	uint64_t direct = 0;         // packets whose times are libobs's own clock, sent on with only the offset
	uint64_t adjusted = 0;       // packets of a source clock (a card's), lined up with the video as libobs does
	uint64_t dropped = 0;        // packets dropped: no video frame yet to line them up with, or a time below 0
	uint64_t dropped_frames = 0; // the sound frames (samples per channel) of the dropped packets
	bool adjust_known = false;   // the last adjusted packet's video timing
	int64_t adjust_ns = 0;
	// Each forwarded packet's time on libobs's clock, without the offset, less the time it was forwarded: the smallest and the
	// largest (0 and 0 before the first). A packet on libobs's clock in step with its picture is near 0.
	bool lead_known = false;
	int64_t lead_min_ns = 0;
	int64_t lead_max_ns = 0;
};
// A recording that ended other than by stopRecording (decision 4).
struct RecordEnd {
	std::string path;
	std::string reason;  // kRecordReason* for the engine's own stops; libobs's error text for a failed one
	bool failed = false; // libobs stopped it with an error
};
// Third-party plugin loading (plan 14). Engine::start without options loads none.
struct PluginLoadOptions {
	bool system_folders = false; // %ProgramData%\obs-studio\plugins and the installed OBS's obs-plugins\64bit
	std::string check_folder;    // checks: a folder in the %ProgramData% layout, searched instead of the system folders
	std::string marker_path;     // plugin_loading.txt of the crash guard; empty: no guard
	std::vector<std::string> off;     // [plugins] off
	std::vector<std::string> crashed; // [plugins] crashed
};

// The user's filters at start (plan 15): filters.json, the crash guard's marker, and the filters held back.
struct FilterSetup {
	std::string file_path;            // filters.json
	std::string marker_path;          // filter_loading.txt; empty: no guard
	std::vector<std::string> crashed; // [filters] crashed: these filters are held back
};

class Engine {
public:
	Engine();
	~Engine();
	// The working directory must be dist\bin\64bit. plugin_config_dir is a UTF-8 folder path outside
	// dist where OBS plugins keep their own files; it is created if missing. With `plugins`, third-party plugins are
	// loaded after OBS's own (see PluginLoadOptions).
	// Returns false and sets *error on failure.
	bool start(const std::string &log_path, const std::string &plugin_config_dir, std::string *error,
		   const PluginLoadOptions *plugins = nullptr);
	void stop();
	// Plan 23: the DXGI adapter libobs renders on (ovi.adapter, also at every canvas change), set before start and kept across
	// stop and start; kFirstAdapter (0, today's adapter) by default. The windows give the same index to their output stage.
	void setAdapter(uint32_t dxgi_index);
	// The next start adds to the log instead of keeping it as the .previous.log (a second try in the same run, so the last
	// run's log is not overwritten by the failed try's).
	void appendLogAtNextStart();
	uint32_t adapterIndex() const;
	// After a start: the written name (core/gpu_choice.h) of the adapter libobs's Direct3D 11 device is on, found by its LUID in
	// ListAdapters() (the device's own description when it is not listed); empty before the first start.
	std::string adapterName() const;
	// After a failed start: why libobs could not start its graphics (as "the graphics card does not support Direct3D 11"); empty
	// when the start failed elsewhere or did not fail.
	std::string videoErrorReason() const;
	// Checks: start's obs_reset_video on this DXGI index reports OBS_VIDEO_NOT_SUPPORTED without libobs being asked; UINT32_MAX
	// (the default) for none.
	void failAdapterForCheck(uint32_t dxgi_index);
	bool running() const;
	// Every plugin found at start: OBS's own (the folders of dist\core) first, then the third-party ones in loading order.
	const std::vector<PluginRow> &plugins() const;
	// Whether a source, filter or transition type of this id is registered (a loaded plugin provides it).
	bool hasSourceType(const std::string &id) const;
	// Writes a warning line to the log file. Thread-safe; does nothing when the engine is not running.
	void log(const std::string &text);

	// The lists that are valid for a partly chosen configuration.
	// - frame_intervals stays empty until partial.resolution is set.
	// - An entry may have disabled == true: win-dshow lists the currently configured but unsupported
	//   rate or format that way, and callers should not offer it.
	// - video_formats is the list for partial.frame_interval (default 333333), not for every rate.
	CaptureOptions captureOptions(const CaptureConfig &partial) const;
	// Replaces the current source (if any) with a new capture source.
	void setCapture(const CaptureConfig &config);
	// A synthetic source instead. With with_audio it also outputs silent audio (48 kHz stereo, zero
	// samples), so the sound path (monitoring, device changes, mute) can be checked without a sound. `motion` (plan 8) makes
	// the bar's step and repeated pictures; the default is the pattern of before plan 8.
	void setTestPattern(uint32_t width, uint32_t height, uint32_t fps, bool with_audio = false,
			    const TestPatternMotion &motion = TestPatternMotion{});
	void clearCapture();
	// Plan 26: Video > Deinterlacing. libobs's deinterlacing (obs_source_set_deinterlace_mode and _field_order) on a capture
	// device's source and the test pattern's, now and on every such source made later; window, display and game capture are never
	// given a mode. The frame tap hands on both fields of a two-field mode (core/deinterlace.h, IsTwoFieldMode). Owner thread.
	void setDeinterlace(DeinterlaceMode mode, FieldOrder order);
	// For the checks: the current source's libobs mode and field order; false without a source.
	bool deinterlaceForCheck(DeinterlaceMode *mode, FieldOrder *order) const;
	// Window and display capture (plan 21). Available when libobs-winrt.dll has Windows Graphics Capture (Windows 10 1903 or
	// later).
	bool windowCaptureAvailable() const;
	std::vector<WindowInfo> windows() const;   // the windows a capture can take, in z-order (engine/window_list.h)
	std::vector<std::string> displays() const; // "Display N (WxH)", display 1 first
	// The programs win-wasapi's application audio capture lists (label: the window's row; value: OBS's window text).
	std::vector<ListItem> soundPrograms() const;
	// Game capture (plan 22): OBS's game capture from the program's own plugin, yavcu-game-capture.dll beside the program, opened at
	// start with the data folder dist\core\win-capture\data. Available when the plugin loaded and registered game_capture; else
	// gameCaptureError() says why (empty while it is available or before the first start).
	bool gameCaptureAvailable() const;
	std::string gameCaptureError() const;
	// Decision 4: OBS Studio's installed hook, both C:\ProgramData\obs-studio-hook\graphics-hook32.dll and graphics-hook64.dll
	// exist (read only; the engine need not be running).
	bool installedHookPresent() const;
	// A game capture's state (plan 22), from game capture's hooked and unhooked signals: hooked while the hook reports a game's
	// frames. gameWaitingText is "Waiting for a game to go fullscreen." (any fullscreen game) or "Waiting for <title>." (a specific
	// window) while a game capture is not hooked, and empty when it is hooked or the capture is not a game capture. Any thread.
	bool gameHooked() const;
	std::string gameWaitingText() const;
	// Checks (decision 3): makes the plugin's get_hook_path take its own hook even when OBS Studio's installed hook exists. Applies
	// to the next hook attempt. Does nothing when the plugin is not loaded.
	void forceOwnHookForCheck(bool on);
	// Checks: gameCaptureAvailable reports false, with a reason in gameCaptureError, as when the plugin did not load (the dialog's
	// greyed Game choice); the plugin itself is untouched, but a Game capture started meanwhile creates no source (the main window
	// then shows the reason on its message page).
	void forceGameUnavailableForCheck(bool on);
	// The window watch (decision 4): call it often (the main window's poll); it acts at most once a second. For a window capture
	// whose window is gone it matches the saved window again among the open windows and gives the source the new window, or
	// reports waiting when none matches; while the window is open it takes the window's current title for captureName.
	// For a game capture (plan 22) it acts at each call: after a hooked signal it makes the game's sound source (when the sound is
	// on and the game's program is not the one the current sound source follows).
	void updateWindowCapture();
	bool windowWaiting() const; // a window capture's window is not open
	// The window's title, "Display N", the capture card's name or "YAVCU test pattern"; empty without a source. For a game capture
	// the hooked window's title (the last one hooked while waiting; before the first, the saved window's title, or "Game capture"
	// for any fullscreen game).
	std::string captureName() const;
	// Checks: list this process's own windows too (the checks capture windows they make); the separate sound source's type id
	// (empty when the sound is the video source's own or there is none) and its "window" setting.
	// With window_class, only the own windows of that class are listed (and matched): the UI check's process has other windows of the
	// same program, which a match by program alone would find when the check's window is gone.
	void setOwnWindowsForCheck(bool on, const std::string &window_class = std::string());
	std::string soundSourceIdForCheck() const;
	std::string soundSourceWindowForCheck() const;
	bool hasSource() const;
	bool sourceSize(uint32_t *width, uint32_t *height) const; // false until frames arrive
	// When libobs cannot change the size (Failed), the previous size is restored; if that fails too,
	// the source is cleared and videoFailed() becomes true. A call with the current size while video
	// has failed tries that size again.
	CanvasChange setCanvasSize(uint32_t width, uint32_t height);
	bool videoFailed() const; // libobs has no working video; cleared by the next successful change
	// Plan 27: whether libobs has the encoder (the plugin that provides it loaded); false when the engine is not running.
	bool recordEncoderAvailable(RecordEncoder encoder) const;
	// Checks: libobs's canvas as a recording's (RecordCanvasFor's rate, NV12, Rec. 709, partial range); null puts the live view's
	// (120 fps, BGRA, sRGB, full range) back. False when libobs could not make it (the old mode is back).
	bool setRecordCanvasForCheck(const RecordCanvas *canvas);
	// Checks: libobs's canvas rate and obs_video_info's output_format (a video_format as an int).
	bool canvasInfoForCheck(uint32_t *fps_num, uint32_t *fps_den, int *format);
	// Checks: how long the last start took, in milliseconds.
	uint64_t lastStartMsForCheck() const;
	// File > Start Recording (plan 27). Owner thread.
	// - startRecording sets libobs's canvas to the recording's (RecordCanvasFor) and starts OBS's encoders and output on it, with the
	//   sound of the sound source (the capture's own, or the application audio source) at full level, moved by job.audio_offset_ms.
	//   Empty when it runs; else the reason, and nothing is kept and the canvas is the live one.
	// - stopRecording finishes the file (waits at most 10 s) and puts the live canvas back; nothing while not recording.
	// - setCapture, setTestPattern, clearCapture, a setCanvasSize that changes the size, and stop stop a recording first (decision
	//   4) and queue a RecordEnd with the reason; libobs's own stop with an error queues a failed one. takeRecordingEnd gives the
	//   oldest (and cleans up after a failed one); false when there is none. Call it at every poll.
	std::string startRecording(const RecordJob &job);
	void stopRecording();
	bool recording() const;
	std::string recordingPath() const;
	uint64_t recordingStartNs() const; // os_gettime_ns() when the output started
	void setRecordAudioOffsetMs(int ms);
	bool takeRecordingEnd(RecordEnd *end);
	// Checks: the sound forwarder's counts of the current or last recording.
	RecordSoundCounts recordSoundForCheck() const;

	std::vector<AudioDevice> monitorDevices() const;
	void setMonitorDevice(const std::string &name, const std::string &id);
	void setVolume(int percent); // 0..100
	void setMuted(bool muted);
	// Delays the sound by ms (-1000 to 1000; negative plays it earlier): libobs's sync offset of the
	// source. Remembered, and applied to the current and every later source.
	void setAudioDelayMs(int ms);
	int audioDelayMs() const; // what libobs holds for the current source; the remembered value without one
	// The sound calls below act on the source that carries the sound: the capture's own, or a window's application audio source
	// (plan 21).
	// True when the current source has audio and monitoring is switched on for it: after
	// setMuted(false), false after setMuted(true). This is libobs's flag, which is set even when
	// libobs could not create the monitor (for example on a device that failed to open); it does not
	// prove that the sound plays. libobs logs every monitor failure, so a scan of the log for those
	// lines is what proves a working monitor.
	bool monitoring() const;
	FrameTap &tap(); // valid for the lifetime of the Engine
	// The frame tap as its interface: what the output stage and the window need (frames, ring, loss).
	// Valid for the lifetime of the Engine.
	IFrameSource &frames();
	// The preview window's frames (plan 13): FrameTap::previewSource, fed only while setPreviewFrames(true).
	IFrameSource &previewFrames();
	void setPreviewFrames(bool on); // FrameTap::setPreviewOn; any thread

	// The user's filters (plan 15, engine/filter_chain.h). Owner thread. They are on every source after the frame tap and the
	// sync beep, in their lists' order (video, then audio), and they stay when the source changes. Every call that runs a
	// filter's own set-up or change code is guarded by the marker file of the last loadFilters (see FilterChain).
	// Replaces the lists with the filters of setup.file_path, set up one at a time (the current source gets them at once).
	FilterFileStatus loadFilters(const FilterSetup &setup, bool *kept_bad);
	bool saveFilters(const std::string &path) const;
	// Plan 25: the text saveFilters would write, without a file; {"filters": []} (as FilterFileText writes it) when not running.
	std::string filtersText() const;
	std::vector<FilterType> filterTypes(FilterKind kind) const;   // the Add menu, sorted
	std::string filterTypeName(const std::string &type_id) const; // the display name; the id when it is not registered
	std::vector<FilterRow> filters(FilterKind kind) const;
	uint64_t addFilter(FilterKind kind, const std::string &type_id); // 0: not added
	void removeFilter(uint64_t id);
	bool renameFilter(uint64_t id, const std::string &name);
	void setFilterEnabled(uint64_t id, bool enabled);
	bool moveFilter(uint64_t id, int delta);
	// True when the change was applied: false when the engine is not running, the filter is not set up or the JSON does not parse.
	bool changeFilterSettings(uint64_t id, const std::string &settings_json);
	bool resetFilterSettings(uint64_t id); // true when applied (as changeFilterSettings)
	bool retryFilter(uint64_t id);
	// For the properties panel; null unless the filter is set up. The pointer is borrowed (the chain owns the reference) and is
	// valid until removeFilter of that filter, loadFilters or stop; do not keep it longer or release it.
	obs_source *filterSource(uint64_t id) const;
	// Video > Filters Enabled (F7) and Audio > Filters Enabled (F8): every filter of the kind off the source and on it again
	// (FilterChain::setKindOn). Kept for the Engine's lifetime, across loadFilters and source changes; both start on.
	void setFiltersOn(FilterKind kind, bool on);
	bool filtersOn(FilterKind kind) const;
	// The self-test: the graphics-card time of drawing the capture with its filters (FilterChain::setTiming).
	void setFilterTiming(bool on);
	void filterTimingTotals(uint64_t *frames, uint64_t *total_ns) const;
	// Checks: the filters on the current source in the order applied, the program's own included (empty without a source); a
	// filter's settings as JSON; a pixel of the newest frame published (FrameTap::pixelForCheck).
	std::vector<std::string> sourceFilterNamesForCheck() const;
	std::string filterSettingsJsonForCheck(uint64_t id) const;
	bool canvasPixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4]);

private:
	struct Impl;
	std::unique_ptr<Impl> d;
};

} // namespace yavcu
