// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "core/adaptive.h"
#include "core/crop.h"
#include "core/frame_limit.h"
#include "core/generator_quality.h"
#include "core/frame_message.h"
#include "core/frame_stats.h"
#include "core/framegen.h"
#include "core/pace_catch_up.h"
#include "core/pace_trace.h"
#include "core/renderer.h"
#include "core/scaling.h"
#include "output/presenter.h"

namespace yavcu {

// Owns the output thread: waits for frames, copies each one out of the shared
// ring and presents it. All presenter calls happen on that thread while it runs.
// When presenting or a rebuild fails, the thread keeps trying to build the
// presenter again, at most once a second, until it works or the stage stops.
class OutputStage {
public:
	OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter);
	~OutputStage();

	bool start(void *hwnd, std::string *error);
	// Waits for the output thread while letting messages sent to this thread's windows through,
	// so a window call on the output thread cannot deadlock against it.
	void stop();

	void resize(uint32_t width, uint32_t height); // new picture area in pixels
	void requestRedraw();
	void setKeepAspect(bool keep);
	// The crop and the VSync choice, from any thread; the output thread applies them with the next present.
	// With frame generation active VSync is on whatever the choice.
	void setCrop(const Crop &crop);
	void setVsync(bool on);
	// Driver frame generation (plan 18), any thread: while on, every present uses VSync off, whatever the VSync choice; the
	// presenter adds DXGI_PRESENT_ALLOW_TEARING when the device allows tearing. It applies while frame generation is Off (generated
	// pairs and Adaptive keep VSync), as Driver mode guarantees. The window turns it on while Driver is chosen and the window is
	// fullscreen. The frame-latency wait stays (at most one frame queued). Only a change asks for a redraw, so the windows may
	// call it from every poll.
	void setDriverPresent(bool on);
	// Checks: driver presents on; the VSync of the last present; whether the presenter's device allows tearing; the swap chain's
	// count of presents so far, redraws included (0: the presenter does not know it).
	bool driverPresentForCheck() const { return driver_present_.load(); }
	bool lastPresentVsyncForCheck() const { return last_present_vsync_.load(); }
	bool tearingAllowedForCheck() const { return presenter_->tearingAllowed(); }
	uint32_t presentCountForCheck() const { return presenter_->lastPresentCount(); }
	// Video > Frame Rate Limit (plan 12): 0 off, else at most fps new pictures a second (core/frame_limit.h). Any thread; the
	// output thread applies it at its next frame. It acts only while the applied frame generation is Off.
	void setFrameRateLimit(int fps);
	// Video > Scaling (core/scaling.h), from any thread; applied with the next present (a redraw is asked for).
	void setScaling(const ScalingChoice &choice);
	// Checks: the scaling filter (an int value of ScalingFilter; -1 none) fails every time the presenter builds it, through
	// the normal failure path, also after a rebuild of the output, until this is called with -1. Calling it with -1 only
	// stops failing filters that are chosen later: a filter that has already failed stays on Bilinear until the output is
	// built again (rebuild()), which makes the chain try every filter afresh.
	void failScalingFilterForCheck(int filter);
	// The graphics-card time of the scaling draws (off by default): while on, the presenter times each present's scaling
	// draws and stats() has the time (StatsSnapshot::scaling_ms, scaling_timed); off, it begins, ends and polls no timing
	// query, allocates nothing for timing, and stats() has no time ("--" in the texts). The filter in use, the fallback
	// flag and the failed filters are reported either way. From any thread; changing it starts the measured figures again.
	void setScalingTiming(bool on);
	// Checks (plan 8): the presenter compares each picture with the one before it (repeat detection) and stats() counts the
	// figures (StatsSnapshot::repeat_*). From any thread; turning it on starts the counts again. Adaptive compares anyway.
	void setRepeatFigures(bool on);
	void rebuild(); // tears the presenter down and builds it again on the same window
	// Video > Renderer (plan 16), from any thread. Before start() the choice is used by start()'s build; after it the output is
	// built again at once (rebuild()). Called again with the same renderer it builds again too, and the presenter forgets that
	// the capture's frames could not be opened on Direct3D 12 (plan decision 4).
	void setRenderer(Renderer renderer);
	// The renderer of the output now built (Direct3D 11 after a fallback), from any thread.
	Renderer rendererInUse() const { return renderer_in_use_.load(); }
	// Successful builds of the output (start() and every rebuild) since the stage was made, from any thread.
	uint64_t buildCount() const { return build_count_.load(); }
	// A fallback from Direct3D 12 or Direct3D 10 to Direct3D 11 (plans 16 and 19), oldest first, each once; the window's thread
	// takes them. *failed, when given, is the renderer that was asked for when the fallback happened. The stage also logs each.
	bool takeRendererFallback(std::string *reason, Renderer *failed = nullptr);
	// Checks: Direct3D 12 or Direct3D 10, whichever is asked for, fails at that point every time the output is built (Device), or
	// Direct3D 12 every time it opens the frames (Frames), until None. It applies from the next build on (it builds nothing by itself).
	void failRendererForCheck(RendererFailPoint point) { renderer_fail_point_ = point; }

	// Frame generation, asked for from any thread and applied by the output thread. AmdX2: AMD's x2 as before plan 8, each
	// new source frame presented twice, the in-between frame, then the frame (the presenter's frame-latency wait before each
	// present puts them one vertical blank apart). Adaptive (plan 8): the program's own generator to target_fps (0: the
	// monitor's refresh rate): the output presents once per monitor refresh and shows the game's timeline late by D
	// (core/adaptive.h). Active only while the presenter's generator runs (Adaptive: its shaders compiled and its textures
	// made); the error is the reason it could not start or stopped (empty otherwise). Called again with Adaptive while
	// Adaptive is on, it changes only the target. multiplier (plan 9): 0 for Adaptive's target_fps; 3 or 4 for x3 and x4,
	// whose target is that many times the game's real rate, held to the monitor's rate (core/adaptive.h, MultipliedTarget),
	// target_fps unused; ignored for other kinds.
	void setGeneration(GenerationKind kind, int target_fps, int multiplier = 0);
	// AMD's x2 on or off: setGeneration(on ? AmdX2 : Off, 0), as before plan 8.
	void setFrameGeneration(bool on);
	bool frameGenerationActive() const { return fg_on_; }
	std::string frameGenerationError() const;
	// The graphics-card time of the program's own generator (off by default), like setScalingTiming: while on, each made frame
	// is timed and stats() has the time (StatsSnapshot::generator_ms, generator_timed); off, no timing query is used. From any
	// thread; changing it starts the measured times again.
	void setGeneratorTiming(bool on);
	// Flow Scale and Performance Mode of the program's own generator (plan 20, core/generator_quality.h), asked for from any
	// thread and applied by the output thread (as setGeneration): the presenter's generator takes it at its next pair. Kept
	// across rebuilds (the presenter keeps it). generatorQuality: the last asked (the checks).
	void setGeneratorQuality(const GeneratorQuality &quality);
	GeneratorQuality generatorQuality() const;
	// Why repeat detection could not work while setRepeatFigures(true) asks for it (its shader or the copy of the previous
	// picture could not be made); empty otherwise. The first such error is also logged, once.
	std::string repeatError() const;

	// Display timing (checks and measurements; off by default): while on, the output thread asks the
	// presenter every 2 ms which present has reached the screen, and stats() has the display figures
	// (StatsSnapshot::display_*). Off, it asks nothing and wakes only for frames and requests. Turning it
	// on (also when it is on already) starts the display figures again from nothing.
	void setDisplayTiming(bool on);

	// Checks: asks the output thread to copy the back buffer of the next new source frame it presents
	// (not a plain redraw) and waits for it, at most timeout_ms. Like stop(), the wait lets messages
	// sent to this thread's windows through and holds no lock the output thread needs. False when the
	// stage is not running, no such frame was presented in time, or the copy failed.
	bool captureFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height, uint32_t timeout_ms);

	// Screenshots: what one capture request asks for and gives back. The processed picture is the back buffer of
	// captureFrame (as drawn in the picture area: cropped, scaled, with the black around it); the raw picture is the
	// frame the output draws from, as the capture source delivered it, at its full size, before the crop, the scaling
	// and frame generation (8-bit B, G, R, A, the alpha opaque). Both are taken at the same present, so they show the
	// same source frame. With Adaptive the present is one that shows a real frame (the timeline gives the next real frame
	// instead of a frame between while a request waits).
	struct FrameCapture {
		bool want_processed = false;
		bool want_raw = false;
		std::vector<uint8_t> processed; // set when want_processed and the capture succeeded
		uint32_t processed_width = 0;
		uint32_t processed_height = 0;
		std::vector<uint8_t> raw; // set when want_raw and the capture succeeded
		uint32_t raw_width = 0;
		uint32_t raw_height = 0;
	};
	// Like captureFrame, for the pictures `capture` asks for; the same rules: served only on a new source frame that is
	// really presented (never an in-between frame), a timeout withdraws the request, the wait holds no lock the output
	// thread needs. False when nothing was asked for, the stage is not running, no such frame was presented in time, or a
	// copy failed.
	bool captureFrames(FrameCapture *capture, uint32_t timeout_ms);

	// Checks (plan 8): what Adaptive did, recorded while setAdaptiveRecording is on (at most kAdaptiveRecords of each; later
	// ones are not recorded). probe_row >= 0 also reads that row of each kept frame and of each present's picture (before
	// the scaling) and records the test pattern's bar there (RisingEdge of the green channel at kBarLevel; -1 when not found
	// or not read back yet). Turning it on clears the records.
	static constexpr std::size_t kAdaptiveRecords = 4096;
	struct AdaptiveFrameRecord {
		uint64_t id = 0;
		uint64_t capture_ns = 0;
		double probe_x = -1.0;
		// The wait its arrival makes for D: how long after the previous new frame's moment it arrived (their gap plus its
		// lateness, as AdaptiveTimeline measures it); -1 for the first new frame since the timeline started.
		double wait_ms = -1.0;
	};
	struct AdaptivePresentRecord {
		uint64_t present_ns = 0; // NowNs() after the present call
		uint64_t frame_ns = 0;   // the frame time (TargetFrameTimes)
		double late_ms = 0.0;    // how late the thread woke for its refresh: the wake minus the refresh time (RefreshTime), at least 0
		AdaptiveKind kind = AdaptiveKind::Nothing;
		uint64_t a = 0;
		uint64_t b = 0;
		uint64_t a_capture_ns = 0;
		uint64_t b_capture_ns = 0;
		uint64_t moment_ns = 0;
		double t = 0.0;
		bool hitch = false;
		bool new_picture = false; // the picture differs from the previous present's
		bool generating = false;
		double delay_ms = 0.0;    // D at this present
		uint64_t tag = 0;         // the probe's tag; 0: no probe (the same picture again)
		double probe_x = -1.0;
		uint32_t present_count = 0; // the swap chain's count of this present (0: unknown)
		uint64_t display_ns = 0;    // when it reached the screen, while display timing is on (0: not seen)
		uint32_t pending = 0;       // repeat results not back yet at this present
	};
	struct AdaptiveRecords {
		std::vector<AdaptiveFrameRecord> frames;
		std::vector<AdaptivePresentRecord> presents;
		// The time each acquire() of a captured picture took while Adaptive ran, in ms: from the pop to the end of the copy
		// out of the ring and of the start of the comparison with the previous picture (which is not waited for).
		std::vector<double> acquire_ms;
		// The time between the screen times of two successive presents (their present counts one apart), in ms, counted as the
		// screen times arrive over the whole period since the recording was turned on (not only the first kAdaptiveRecords
		// presents).
		std::vector<double> screen_interval_ms;
	};
	void setAdaptiveRecording(bool on, int probe_row);
	AdaptiveRecords adaptiveRecords() const;
	// Checks: the textures the presenter's scaling chain has created since it was made (IPresenter::scalingTexturesMade).
	// From any thread.
	uint64_t scalingTexturesMade() const { return presenter_->scalingTexturesMade(); }

	// The most recent failure text of init, openRing, resize or present; empty when the last of
	// these operations succeeded.
	std::string lastError() const;
	// Set before start(). Called once per new failure text: on the output thread while it runs, and by
	// start() on the calling thread when start() fails (the output thread is not running then).
	void setLog(std::function<void(const std::string &)> log);

	StatsSnapshot stats() const;
	// Checks: NowNs() of the first new frame presented since start(); 0 before it.
	uint64_t firstPresentNs() const { return first_present_ns_; }
	// Checks: the median interval between the capture timestamps of the last kIntervals frames taken
	// from the source (presented or dropped); 0 before two frames. The source's own frame rate,
	// unaffected by frames lost on the way.
	uint64_t captureIntervalNs() const;
	// The capture restarted (a new source, perhaps at another rate): the intervals of the old one are forgotten, so
	// captureIntervalNs() is 0 again until two frames of the new one, as at the start. From any thread.
	void clearCaptureIntervals();
	// Checks and diagnostics: the pacing trace, one record per source frame presented while display timing
	// was on (newest kPaceRecords at most), oldest first; setDisplayTiming(true) clears it. A record's screen
	// times are filled in as the presenter reports them, so the newest records may not have them yet.
	// Only the checks read it, but it is recorded in normal use too: the advanced status bar turns display
	// timing on (and restarts it every 2 seconds), so the ring (kPaceRecords records, about 1.1 MB) is
	// allocated and written then, at the cost of one lock per present and per 2 ms poll. (Adaptive's presents
	// are not traced: they are not source frames.)
	std::vector<PaceRecord> paceTrace() const;
	// The sync test (plan 10), from any thread. watchSyncMark starts afresh: the output thread watches for the next frame
	// published with FrameMessage::sync_mark (from its pop, even when a newer frame of the same pass is the one acquired), then
	// for the first present whose picture is that frame or a moment after it (the moment it shows captured no earlier than the
	// marked frame, on the source's clock, in every mode), then for that present's screen time. While watching, the screen
	// times are asked for every 2 ms even when display timing is off: the statistics and the pacing trace are not touched
	// then, but with frame generation off the presents are recorded (presented_frames_) and their screen times feed the
	// catch-up's display leg, as with display timing on (the catch-up starts again at every such frame). Only the exact
	// present count counts: when a later present's time comes first, `missed` is set. After stopSyncWatch the result no
	// longer changes. With frame generation off, gray_level is the green value at the centre of the marked picture as
	// acquired (read after its present; the checks' proof of the gray).
	struct SyncSeen {
		uint64_t pickup_ns = 0;     // the marked frame's pickup; 0: not taken yet
		uint64_t capture_ns = 0;    // the marked frame's capture time (FrameMessage::capture_ts_ns, the source's clock)
		uint32_t present_count = 0; // the first present showing it; 0: none yet
		uint64_t display_ns = 0;    // that present's screen time; 0: not yet
		bool missed = false;
		int gray_level = -1;
	};
	void watchSyncMark();
	void stopSyncWatch();
	SyncSeen syncSeen() const;
	const char *apiName() const { return presenter_->apiName(); }
	IPresenter &presenter() { return *presenter_; } // direct calls only after stop()

private:
	void run();
	void openCurrentRing();
	void addDropped(uint64_t count);
	void noteResult(bool ok, const std::string &failure); // output thread
	// Output thread, after presenting a new frame: `taken` is what that present was asked to copy (kCaptureProcessed,
	// kCaptureRaw).
	void finishCapture(bool presented, uint8_t taken);
	static constexpr uint8_t kCaptureProcessed = 1;
	static constexpr uint8_t kCaptureRaw = 2;
	// Output thread: asks for the newest shown present. A real present that was recorded gives the display
	// rule of the catch-up its leg (present end to screen) and the sync test its screen time; `statistics` (display
	// timing on) also passes the present to the statistics and the trace.
	void pollDisplayed(bool statistics);
	// Output thread, at most once a second: the panel's refresh period (the display rule, Adaptive's target) and the desktop's
	// composition period (Adaptive's refresh grid).
	void updateRefreshPeriod();
	// The period of the desktop's composition, the clock of the presents and of DXGI's frame statistics (the panel's period when
	// the composition's is not known; 0: neither is): Adaptive's refresh grid and the catch-up's display rule. Output thread.
	uint64_t gridPeriodNs() const { return GridPeriodNs(composition_period_ns_, refresh_period_ns_); }
	// Output thread, only while display timing is on: the pacing trace (see paceTrace). The newest record is
	// the one of the source frame being presented.
	void tracePush(const PaceRecord &record);
	void tracePresent(uint32_t index, const PacePresent &present); // sets the newest record's present
	void traceLeftOut();                                          // the newest record: its in-between frame was left out
	void traceDiscardNewest();                                    // the frame was not presented after all
	void traceDisplayed(uint32_t present_count, uint64_t display_ns);
	// Output thread, plan 8: the steps of the loop that run() calls in turn.
	void applyGenerationRequest(bool needs_rebuild); // a new setGeneration: the presenter switched
	void applyGeneratorQuality(bool needs_rebuild);  // a new setGeneratorQuality: passed to the presenter
	void applyCheckSwitches(bool needs_rebuild);     // repeat figures, generator timing, row probe
	void prepareChosenScaling();                     // compile ahead of the chosen filter (Task 2)
	void updateGenerationState();                    // fg_on_, the error, Adaptive running or not
	// Repeat figures; Adaptive's picture (acquire_ns: how long its acquire() took, for the records).
	void afterAcquire(const FrameMessage &frame, uint64_t acquire_ns);
	// The pictures acquired while their repeat results are wanted (repeat figures or Adaptive), oldest first, until their
	// results come back (IPresenter::takeRepeatResult): at most kAwaitingPictures.
	struct AwaitingPicture {
		uint64_t serial = 0; // the acquire's number (IPresenter::lastAcquireSerial, as RepeatResult::picture carries it)
		uint64_t capture_ns = 0;
		uint64_t pickup_ns = 0;
		bool adaptive = false; // acquired while Adaptive ran: counted in `presented` when its result comes
	};
	static constexpr std::size_t kAwaitingPictures = 16;
	void takeRepeatResults(); // every result that has come back, without waiting: the statistics and Adaptive's timeline
	void adaptivePicture(const AwaitingPicture &picture, const BlockDiffFigures &figures, bool compared);
	// poll: ask for the screen times after the present (display timing on, or the sync test watching); display_timing: pass
	// them to the statistics. False when the present failed.
	bool adaptivePresent(uint64_t woke_ns, bool display_timing, bool poll);
	void takeScalingResults(const PresentParams &params, bool ok); // a present's scaling failures, filter and time
	void takeRowProbes();
	// Plan 16: the renderer choice (any thread) and its serial; the serial last handed to the presenter (the thread that inits:
	// start()'s caller, then the output thread); the renderer in use and the builds.
	void applyRendererChoice();
	std::atomic<Renderer> renderer_wanted_{Renderer::D3D11};
	std::atomic<uint32_t> renderer_serial_{0};
	uint32_t renderer_serial_applied_ = 0;
	std::atomic<Renderer> renderer_in_use_{Renderer::D3D11};
	std::atomic<uint64_t> build_count_{0};
	void relayRendererFallback(); // the thread that inits, after init and after openRing
	std::atomic<RendererFailPoint> renderer_fail_point_{RendererFailPoint::None};
	std::mutex fallback_mutex_;
	std::deque<std::pair<Renderer, std::string>> fallbacks_; // at most 8 not taken
	std::string last_fallback_logged_;   // the thread that inits

	IFrameSource &source_;
	std::unique_ptr<IPresenter> presenter_;
	std::thread thread_;
	void *hwnd_ = nullptr;
	void *wake_ = nullptr; // auto-reset event: resize, redraw, rebuild, stop
	std::atomic<bool> running_{false};
	std::atomic<bool> redraw_{false};
	std::atomic<bool> rebuild_requested_{false};
	std::atomic<bool> keep_aspect_{true};
	std::atomic<bool> vsync_{true};
	std::atomic<bool> driver_present_{false};
	std::atomic<bool> last_present_vsync_{true};
	std::mutex crop_mutex_;
	Crop crop_; // under crop_mutex_
	std::mutex scaling_mutex_;
	ScalingChoice scaling_; // under scaling_mutex_
	std::atomic<int> scaling_fail_for_check_{-1};
	std::atomic<bool> scaling_timing_{false};
	std::atomic<int> frame_limit_{0};  // setFrameRateLimit; read by the output thread
	int applied_frame_limit_ = 0;      // output thread
	FrameLimiter limiter_;             // output thread
	std::atomic<bool> repeat_figures_{false};
	bool repeat_figures_applied_ = false; // output thread: what the presenter was last told
	std::atomic<int> fg_kind_{0};         // GenerationKind of the last setGeneration
	std::atomic<int> adaptive_target_fps_{0};
	std::atomic<int> adaptive_multiplier_{0}; // 0, 3 or 4
	std::atomic<bool> fg_on_{false};
	std::atomic<uint32_t> fg_request_{0}; // counts setGeneration calls
	mutable std::mutex quality_mutex_;
	GeneratorQuality quality_;                 // under quality_mutex_
	std::atomic<uint32_t> quality_request_{0}; // counts setGeneratorQuality calls
	uint32_t quality_applied_request_ = 0;     // output thread
	uint32_t fg_applied_request_ = 0;    // output thread: the last request passed to the presenter
	GenerationKind applied_kind_ = GenerationKind::Off; // output thread: what the presenter was last switched to
	std::string fg_error_seen_;  // output thread: the last presenter error passed on
	std::string fg_error_;       // under error_mutex_
	std::string repeat_error_seen_; // output thread: the last repeat detection error passed on
	std::string repeat_error_;      // under error_mutex_
	std::atomic<uint64_t> pending_size_{0}; // (width << 32) | height; 0 = none
	std::atomic<bool> display_timing_{false};
	// The sync test (plan 10). sync_request_ counts watchSyncMark calls; the output thread starts afresh when it differs from
	// sync_applied_. sync_watch_ is true while watching. The result is under sync_mutex_; the output thread's working copy
	// is sync_work_.
	std::atomic<uint32_t> sync_request_{0};
	uint32_t sync_applied_ = 0;
	std::atomic<bool> sync_watch_{false};
	mutable std::mutex sync_mutex_;
	SyncSeen sync_seen_;  // under sync_mutex_
	SyncSeen sync_work_;  // output thread
	bool sync_done_ = false; // output thread: the screen time or the miss is known
	void publishSync();   // output thread: sync_work_ to sync_seen_
	void noteSyncPresent(uint64_t shown_capture_ns); // output thread, after a successful present: the capture time it shows
	// Adaptive (plan 8), output thread.
	bool adaptive_wanted_ = false;  // asked for: the presenter builds its generator
	bool adaptive_running_ = false; // the generator is ready: the output presents once per refresh
	uint32_t adaptive_epoch_ = 0;   // IPresenter::adaptiveEpoch when the timeline last started
	AdaptiveTimeline timeline_;
	TargetFrameTimes frame_times_;
	MultipliedTarget multiplied_;   // x3 and x4: the target from the game's rate (output thread)
	uint64_t last_refresh_ns_ = 0;  // the refresh time of the last present (adaptivePresent); 0: none since the start
	uint32_t late_wakes_ = 0;       // the wakes in a row that were late by more than kRefreshReanchorNs (adaptivePresent)
	AdaptiveShow show_;             // the last decision
	bool have_show_ = false;
	uint64_t adaptive_next_id_ = 1; // the next new frame's id
	uint64_t present_serial_ = 0;   // the tag of the last decision's probe
	uint32_t pictures_since_present_ = 0;
	uint64_t last_pickup_ns_ = 0;   // the last acquired picture's pickup
	uint64_t last_capture_ns_ = 0;  // and its capture time (the source's clock)
	uint64_t last_new_capture_ns_ = 0; // the capture time of the newest frame given to the timeline; 0: none since it started
	std::deque<AwaitingPicture> awaiting_;
	// A frame-latency signal that Adaptive's wait took in the pass Adaptive stopped in, with no present after it: the next
	// present of the other paths goes without its wait (the object keeps one signal per present; with one lost that wait
	// would run into its time limit).
	bool pace_signal_taken_ = false;
	std::atomic<bool> generator_timing_{false};
	bool generator_timing_applied_ = false;
	std::atomic<int> probe_row_{-1};
	int probe_row_applied_ = -1;
	std::atomic<bool> adaptive_recording_{false};
	mutable std::mutex records_mutex_;
	AdaptiveRecords records_; // under records_mutex_
	uint32_t first_record_count_ = 0; // the present count of the first recorded present (0: none yet); records_mutex_
	uint32_t last_screen_count_ = 0;  // the present count of the newest screen time seen while recording (0: none); records_mutex_
	uint64_t last_screen_ns_ = 0;     // and its time
	// Output thread: the presenter's count and the pickup time of the last real frames presented, to find
	// the pickup time of a present when its display time arrives (some refreshes later).
	struct PresentedFrame {
		uint32_t present_count = 0; // 0: empty
		uint64_t pickup_ns = 0;
		uint64_t present_end_ns = 0; // NowNs() when its present call returned; 0 for Adaptive's (no display leg)
		bool from_pair = false;      // it followed its own in-between frame (its present had a wait before it that blocked on that one)
	};
	std::array<PresentedFrame, 16> presented_frames_{};
	std::size_t presented_frames_next_ = 0;
	// Output thread: decides when a source frame that is behind is presented without its in-between frame.
	PaceCatchUp catch_up_;
	uint64_t published_wasted_ = 0; // the catch-up's figures as last passed to the statistics
	uint64_t published_limit_ns_ = 0;
	uint64_t published_display_wasted_ = 0;
	uint64_t published_display_limit_ns_ = 0;
	uint64_t published_display_off_since_ns_ = 0;
	uint64_t published_repeated_ = 0;
	// The panel's refresh period, the scan-out rate the owner sees (MonitorRefreshHz; 0: not known): Adaptive's target and the
	// audio delay of x2; the grid's when the composition period is not known. Output thread.
	uint64_t refresh_period_ns_ = 0;
	uint64_t composition_period_ns_ = 0;  // the desktop's composition period (0: not known), Adaptive's refresh grid; output thread
	uint64_t last_refresh_read_ns_ = 0;   // output thread: when the periods were read last (the floor of an early re-read)
	uint64_t next_refresh_check_ns_ = 0;  // output thread: 0 asks again at once (after a rebuild or resize)
	void resetCatchUp();   // output thread: catch_up_.reset(), figures passed on
	void publishCatchUp(bool force = false); // output thread: passes the catch-up's skips that did not hold and limits to the statistics
	static constexpr std::size_t kPaceRecords = 8192;
	mutable std::mutex pace_mutex_;
	std::vector<PaceRecord> pace_ring_; // under pace_mutex_: kPaceRecords entries once the first record is pushed
	std::size_t pace_next_ = 0;         // under pace_mutex_: where the next record goes
	std::size_t pace_count_ = 0;        // under pace_mutex_: records held, at most kPaceRecords
	mutable std::mutex stats_mutex_;
	FrameStats stats_;
	static constexpr std::size_t kIntervals = 256;
	std::array<uint64_t, kIntervals> intervals_{}; // under stats_mutex_: capture timestamp deltas
	std::size_t intervals_next_ = 0;               // under stats_mutex_
	uint64_t last_capture_ts_ = 0;                 // output thread
	// Raised (under stats_mutex_) by clearCaptureIntervals. The output thread forgets last_capture_ts_ when it sees a new value, and
	// drops the deltas of a pass during which it changed: they may span the old source and the new one.
	std::atomic<uint64_t> intervals_epoch_{0};
	uint64_t intervals_epoch_seen_ = 0; // output thread
	std::atomic<uint64_t> first_present_ns_{0};
	mutable std::mutex error_mutex_;
	std::string last_error_; // under error_mutex_
	std::function<void(const std::string &)> log_; // set before start (see setLog)
	std::string logged_error_; // output thread: the last text passed to log_
	uint32_t opened_generation_ = 0; // output thread
	int prepared_scaling_ = -1; // output thread: the filter last passed to IPresenter::prepareScaling; -1 after a build of the output

	// captureFrame: the caller asks under capture_mutex_ and waits on capture_done_event_; the output
	// thread checks the atomic flag, copies the back buffer, and answers under the mutex. The flag is
	// only changed under the mutex and is true exactly while a request is open (capture_wanted_ != 0).
	void *capture_done_event_ = nullptr; // auto-reset
	std::atomic<bool> capture_requested_{false};
	std::atomic<uint8_t> capture_what_{0}; // the open request's pictures (kCapture...); set before capture_requested_
	std::mutex capture_mutex_;
	uint64_t capture_serial_ = 0;   // under capture_mutex_: the last request made
	uint64_t capture_wanted_ = 0;   // under capture_mutex_: the open request, 0 = none
	uint64_t capture_answered_ = 0; // under capture_mutex_: the request the result belongs to
	bool capture_ok_ = false;       // under capture_mutex_
	std::vector<uint8_t> capture_pixels_; // under capture_mutex_
	uint32_t capture_width_ = 0;    // under capture_mutex_
	uint32_t capture_height_ = 0;   // under capture_mutex_
	std::vector<uint8_t> capture_raw_pixels_; // under capture_mutex_
	uint32_t capture_raw_width_ = 0;  // under capture_mutex_
	uint32_t capture_raw_height_ = 0; // under capture_mutex_
};

} // namespace yavcu
