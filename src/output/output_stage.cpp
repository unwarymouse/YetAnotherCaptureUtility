// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/output_stage.h"
#include <windows.h>
#include <algorithm>
#include "core/check_rules.h"
#include "core/clock.h"
#include "output/monitor.h"

namespace yavcu {
namespace {

constexpr uint64_t kRebuildIntervalNs = 1'000'000'000ull; // at most one rebuild attempt a second
constexpr uint64_t kSlowCallNs = 1'000'000'000ull; // a call that keeps the output thread this long is logged

// Waits for handle at most timeout_ms (INFINITE: no limit) while delivering the messages other
// threads send to this thread's windows: the output thread's DXGI calls (swap chain creation,
// ResizeBuffers) may send a message to the window, which belongs to this thread, and a plain wait
// would then wait forever. PeekMessageW delivers the sent messages without removing posted ones.
// True when the handle was signalled.
bool WaitLettingSentMessagesThrough(HANDLE handle, DWORD timeout_ms)
{
	const ULONGLONG start = GetTickCount64();
	for (;;) {
		MSG msg;
		PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
		DWORD left = INFINITE;
		if (timeout_ms != INFINITE) {
			const ULONGLONG spent = GetTickCount64() - start;
			left = spent >= timeout_ms ? 0 : (DWORD)(timeout_ms - spent);
		}
		const DWORD result = MsgWaitForMultipleObjects(1, &handle, FALSE, left, QS_SENDMESSAGE);
		if (result == WAIT_OBJECT_0)
			return true;
		if (result != WAIT_OBJECT_0 + 1)
			return false; // timed out, or the wait failed
	}
}

} // namespace

OutputStage::OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter)
	: source_(source), presenter_(std::move(presenter))
{
	wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr); // start() fails when this is null
	capture_done_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr); // captureFrame fails when null
}

OutputStage::~OutputStage()
{
	stop();
	if (wake_)
		CloseHandle(static_cast<HANDLE>(wake_));
	if (capture_done_event_)
		CloseHandle(static_cast<HANDLE>(capture_done_event_));
}

bool OutputStage::start(void *hwnd, std::string *error)
{
	if (running_)
		return true;
	if (!wake_) {
		const std::string text = "Could not create the output thread's wake-up event (Windows error " +
					 std::to_string(GetLastError()) + ").";
		if (error)
			*error = text;
		if (log_)
			log_(text); // the output thread is not running: called on this thread
		return false;
	}
	hwnd_ = hwnd;
	std::string init_error;
	const bool ok = presenter_->init(hwnd, &init_error);
	{
		std::lock_guard<std::mutex> lock(error_mutex_);
		last_error_ = ok ? std::string() : init_error;
	}
	if (!ok) {
		if (error)
			*error = init_error;
		if (log_)
			log_(init_error); // the output thread is not running: called on this thread
		return false;
	}
	opened_generation_ = 0;
	prepared_scaling_ = -1; // the new presenter compiles the chosen filter ahead
	repeat_figures_applied_ = false; // and is told about the repeat figures again
	presented_frames_ = {}; // the new swap chain counts its presents from the start
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.forgetLastDisplayed();
	}
	logged_error_.clear();
	rebuild_requested_ = false;
	running_ = true;
	thread_ = std::thread(&OutputStage::run, this);
	return true;
}

void OutputStage::stop()
{
	if (!running_)
		return;
	running_ = false;
	SetEvent(static_cast<HANDLE>(wake_));
	if (!thread_.joinable())
		return;
	// A plain join could wait forever for a window message the output thread sends (see
	// WaitLettingSentMessagesThrough). If the wait fails, the join waits instead.
	WaitLettingSentMessagesThrough(static_cast<HANDLE>(thread_.native_handle()), INFINITE);
	thread_.join();
}

void OutputStage::resize(uint32_t width, uint32_t height)
{
	if (!width || !height)
		return;
	pending_size_ = ((uint64_t)width << 32) | height;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::requestRedraw()
{
	redraw_ = true;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::setKeepAspect(bool keep)
{
	keep_aspect_ = keep;
	requestRedraw();
}

void OutputStage::setCrop(const Crop &crop)
{
	{
		std::lock_guard<std::mutex> lock(crop_mutex_);
		crop_ = crop;
	}
	requestRedraw();
}

void OutputStage::setVsync(bool on)
{
	vsync_ = on;
	requestRedraw();
}

void OutputStage::setScaling(const ScalingChoice &choice)
{
	{
		std::lock_guard<std::mutex> lock(scaling_mutex_);
		scaling_ = choice;
	}
	requestRedraw();
}

void OutputStage::failScalingFilterForCheck(int filter)
{
	scaling_fail_for_check_ = filter;
	requestRedraw();
}

void OutputStage::setScalingTiming(bool on)
{
	if (scaling_timing_.exchange(on) == on)
		return;
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.restartScalingTime();
	}
	requestRedraw();
}

void OutputStage::setRepeatFigures(bool on)
{
	if (on) {
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.restartRepeatFigures();
	}
	repeat_figures_ = on;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::rebuild()
{
	rebuild_requested_ = true;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::setFrameGeneration(bool on)
{
	fg_wanted_ = on;
	++fg_request_;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::setDisplayTiming(bool on)
{
	if (on) {
		{
			std::lock_guard<std::mutex> lock(stats_mutex_);
			stats_.restartDisplay();
		}
		std::lock_guard<std::mutex> lock(pace_mutex_);
		pace_next_ = 0;
		pace_count_ = 0;
	}
	display_timing_ = on;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::pollDisplayed(bool statistics)
{
	DisplayedPresent shown;
	if (!presenter_->pollDisplayed(&shown))
		return;
	uint64_t pickup_ns = 0;
	uint64_t present_end_ns = 0;
	bool from_pair = false;
	for (const PresentedFrame &frame : presented_frames_) {
		if (frame.present_count && frame.present_count == shown.present_count) {
			pickup_ns = frame.pickup_ns;
			present_end_ns = frame.present_end_ns;
			from_pair = frame.from_pair;
		}
	}
	// A real present that was recorded reached the screen: the time from its present call's end to the screen is
	// what the display rule of the catch-up watches (2 refreshes normally).
	if (present_end_ns && shown.display_ns > present_end_ns && refresh_period_ns_) {
		catch_up_.onDisplayLeg(shown.display_ns - present_end_ns, present_end_ns, refresh_period_ns_, from_pair);
		publishCatchUp();
	}
	if (!statistics)
		return;
	traceDisplayed(shown.present_count, shown.display_ns);
	std::lock_guard<std::mutex> lock(stats_mutex_);
	stats_.onDisplayed(shown.present_count, shown.display_ns, pickup_ns);
}

std::vector<PaceRecord> OutputStage::paceTrace() const
{
	std::lock_guard<std::mutex> lock(pace_mutex_);
	std::vector<PaceRecord> records;
	records.reserve(pace_count_);
	const std::size_t first = (pace_next_ + kPaceRecords - pace_count_) % kPaceRecords;
	for (std::size_t i = 0; i < pace_count_; ++i)
		records.push_back(pace_ring_[(first + i) % kPaceRecords]);
	return records;
}

void OutputStage::tracePush(const PaceRecord &record)
{
	std::lock_guard<std::mutex> lock(pace_mutex_);
	if (pace_ring_.empty())
		pace_ring_.resize(kPaceRecords);
	pace_ring_[pace_next_] = record;
	pace_next_ = (pace_next_ + 1) % kPaceRecords;
	pace_count_ = std::min(pace_count_ + 1, kPaceRecords);
}

void OutputStage::tracePresent(uint32_t index, const PacePresent &present)
{
	std::lock_guard<std::mutex> lock(pace_mutex_);
	if (!pace_count_ || index > 1)
		return; // the trace was cleared meanwhile
	PaceRecord &newest = pace_ring_[(pace_next_ + kPaceRecords - 1) % kPaceRecords];
	const uint64_t display_ns = newest.presents[index].display_ns; // a screen time seen already is kept
	newest.presents[index] = present;
	newest.presents[index].display_ns = display_ns;
}

void OutputStage::traceLeftOut()
{
	std::lock_guard<std::mutex> lock(pace_mutex_);
	if (!pace_count_)
		return; // the trace was cleared meanwhile
	PaceRecord &newest = pace_ring_[(pace_next_ + kPaceRecords - 1) % kPaceRecords];
	newest.frames = 1;
	newest.left_out = true;
}

void OutputStage::resetCatchUp()
{
	catch_up_.reset();
	publishCatchUp();
}

void OutputStage::publishCatchUp(bool force)
{
	if (!force && catch_up_.wastedSkips() == published_wasted_ && catch_up_.limitNs() == published_limit_ns_ &&
	    catch_up_.displayWastedSkips() == published_display_wasted_ &&
	    catch_up_.displayLimitNs() == published_display_limit_ns_ &&
	    catch_up_.displayOffSinceNs() == published_display_off_since_ns_)
		return;
	published_wasted_ = catch_up_.wastedSkips();
	published_limit_ns_ = catch_up_.limitNs();
	published_display_wasted_ = catch_up_.displayWastedSkips();
	published_display_limit_ns_ = catch_up_.displayLimitNs();
	published_display_off_since_ns_ = catch_up_.displayOffSinceNs();
	std::lock_guard<std::mutex> lock(stats_mutex_);
	stats_.setCatchUp(published_wasted_, published_limit_ns_);
	stats_.setDisplayCatchUp(published_display_wasted_, published_display_limit_ns_, published_display_off_since_ns_);
}

// The monitor's refresh rate of the window, from MonitorRefreshHz: it asks Windows for the monitor and its
// current display mode and sends no message to the window's thread, so the output thread cannot be blocked on
// the UI thread by it. Called only after the presents of a frame or when the loop is idle (never between a frame's
// pickup and its present, so its cost is no frame's lag), at most once a second (and again at once after a rebuild or a resize, which set
// next_refresh_check_ns_ to 0); the display rule does nothing while the period is not known.
void OutputStage::updateRefreshPeriod()
{
	const uint64_t now = NowNs();
	if (now < next_refresh_check_ns_)
		return;
	next_refresh_check_ns_ = now + 1'000'000'000ull;
	const double hz = MonitorRefreshHz(hwnd_);
	const uint64_t period = hz > 0.0 ? (uint64_t)(1e9 / hz + 0.5) : 0;
	if (period == refresh_period_ns_)
		return;
	refresh_period_ns_ = period;
	catch_up_.setRefreshPeriod(period);
	publishCatchUp();
}

void OutputStage::traceDiscardNewest()
{
	std::lock_guard<std::mutex> lock(pace_mutex_);
	if (!pace_count_)
		return;
	pace_next_ = (pace_next_ + kPaceRecords - 1) % kPaceRecords;
	--pace_count_;
}

// A present with this count reached the screen: sets the screen time of the newest record that has a present
// with that count and none yet. Only the newest few are looked at (the presenter reports within a few refreshes).
void OutputStage::traceDisplayed(uint32_t present_count, uint64_t display_ns)
{
	if (!present_count)
		return;
	std::lock_guard<std::mutex> lock(pace_mutex_);
	const std::size_t look = std::min<std::size_t>(pace_count_, 16);
	for (std::size_t back = 1; back <= look; ++back) {
		PaceRecord &record = pace_ring_[(pace_next_ + kPaceRecords - back) % kPaceRecords];
		for (uint32_t i = 0; i < record.frames && i < 2; ++i) {
			if (record.presents[i].present_count == present_count && record.presents[i].display_ns == 0) {
				record.presents[i].display_ns = display_ns;
				return;
			}
		}
	}
}

std::string OutputStage::repeatError() const
{
	std::lock_guard<std::mutex> lock(error_mutex_);
	return repeat_error_;
}

std::string OutputStage::frameGenerationError() const
{
	std::lock_guard<std::mutex> lock(error_mutex_);
	return fg_error_;
}

bool OutputStage::captureFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height, uint32_t timeout_ms)
{
	FrameCapture capture;
	capture.want_processed = true;
	if (!captureFrames(&capture, timeout_ms))
		return false;
	*bgra = std::move(capture.processed);
	*width = capture.processed_width;
	*height = capture.processed_height;
	return true;
}

bool OutputStage::captureFrames(FrameCapture *capture, uint32_t timeout_ms)
{
	if (!running_ || !capture_done_event_ || (!capture->want_processed && !capture->want_raw))
		return false;
	uint64_t serial = 0;
	{
		std::lock_guard<std::mutex> lock(capture_mutex_);
		serial = ++capture_serial_;
		capture_wanted_ = serial;
		capture_what_ = (uint8_t)((capture->want_processed ? kCaptureProcessed : 0) | (capture->want_raw ? kCaptureRaw : 0));
		capture_requested_ = true;
	}
	const ULONGLONG start = GetTickCount64();
	for (;;) {
		const ULONGLONG spent = GetTickCount64() - start;
		const DWORD left = spent >= timeout_ms ? 0 : (DWORD)(timeout_ms - spent);
		const bool signalled = WaitLettingSentMessagesThrough(static_cast<HANDLE>(capture_done_event_), left);
		std::lock_guard<std::mutex> lock(capture_mutex_);
		if (capture_answered_ == serial) {
			if (capture_ok_) {
				capture->processed = std::move(capture_pixels_);
				capture->processed_width = capture_width_;
				capture->processed_height = capture_height_;
				capture->raw = std::move(capture_raw_pixels_);
				capture->raw_width = capture_raw_width_;
				capture->raw_height = capture_raw_height_;
			}
			capture_pixels_.clear();
			capture_raw_pixels_.clear();
			capture_requested_ = capture_wanted_ != 0;
			return capture_ok_;
		}
		if (!signalled) {
			// Timed out: withdraw the request, so the output thread does not copy for nobody.
			if (capture_wanted_ == serial)
				capture_wanted_ = 0;
			capture_requested_ = capture_wanted_ != 0;
			return false;
		}
		// An answer to an older request that had timed out: keep waiting for this one.
	}
}

void OutputStage::finishCapture(bool presented, uint8_t taken)
{
	std::vector<uint8_t> pixels, raw_pixels;
	uint32_t width = 0, height = 0, raw_width = 0, raw_height = 0;
	bool processed_ok = false, raw_ok = false;
	if (presented && (taken & kCaptureProcessed))
		processed_ok = presenter_->readBackBuffer(&pixels, &width, &height);
	if (presented && (taken & kCaptureRaw))
		raw_ok = presenter_->readRawFrame(&raw_pixels, &raw_width, &raw_height);
	{
		std::lock_guard<std::mutex> lock(capture_mutex_);
		if (!capture_wanted_) {
			capture_requested_ = false;
			return; // withdrawn meanwhile
		}
		const uint8_t wanted = capture_what_;
		if (wanted & ~taken)
			return; // a newer request asks for a picture this present did not copy: the next present answers it
		capture_answered_ = capture_wanted_;
		capture_wanted_ = 0;
		capture_requested_ = false;
		capture_ok_ = (!(wanted & kCaptureProcessed) || processed_ok) && (!(wanted & kCaptureRaw) || raw_ok);
		capture_pixels_ = std::move(pixels);
		capture_width_ = width;
		capture_height_ = height;
		capture_raw_pixels_ = std::move(raw_pixels);
		capture_raw_width_ = raw_width;
		capture_raw_height_ = raw_height;
	}
	SetEvent(static_cast<HANDLE>(capture_done_event_));
}

std::string OutputStage::lastError() const
{
	std::lock_guard<std::mutex> lock(error_mutex_);
	return last_error_;
}

void OutputStage::setLog(std::function<void(const std::string &)> log)
{
	log_ = std::move(log);
}

StatsSnapshot OutputStage::stats() const
{
	std::lock_guard<std::mutex> lock(stats_mutex_);
	return stats_.snapshot(NowNs());
}

uint64_t OutputStage::captureIntervalNs() const
{
	std::vector<uint64_t> intervals;
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		intervals.assign(intervals_.begin(), intervals_.end()); // unfilled entries are 0: ignored
	}
	return MedianInterval(std::move(intervals));
}

void OutputStage::addDropped(uint64_t count)
{
	std::lock_guard<std::mutex> lock(stats_mutex_);
	stats_.onDropped(count);
}

void OutputStage::noteResult(bool ok, const std::string &failure)
{
	{
		std::lock_guard<std::mutex> lock(error_mutex_);
		last_error_ = ok ? std::string() : failure;
	}
	// A failure that repeats (a rebuild attempt every second, a ring that will not open) is logged
	// once, until a picture has been presented again.
	if (ok || failure == logged_error_)
		return;
	logged_error_ = failure;
	if (log_)
		log_(failure);
}

void OutputStage::openCurrentRing()
{
	bool tried = false;
	bool ok = false;
	std::string error;
	// The ring's handles are valid only inside withRing. A released ring has a generation but no
	// handles; there is nothing to open until the producer creates the next one.
	source_.withRing([&](const RingInfo &ring) {
		bool has_handles = ring.generation != 0;
		for (void *handle : ring.handles)
			has_handles = has_handles && handle != nullptr;
		if (!has_handles || ring.generation == opened_generation_)
			return;
		tried = true;
		ok = presenter_->openRing(ring, &error);
		if (ok)
			opened_generation_ = ring.generation;
	});
	// Reported outside withRing, so the log function never runs under the producer's lock.
	if (tried)
		noteResult(ok, error.empty() ? std::string("Could not open the shared frame textures.") : error);
}

void OutputStage::run()
{
	HANDLE handles[2] = {static_cast<HANDLE>(source_.frameEvent()), static_cast<HANDLE>(wake_)};
	bool needs_rebuild = false;
	uint64_t next_rebuild_ns = 0;
	bool wait_failure_logged = false;
	{
		// The statistics carry the catch-up's limits from the start (0 would read as "not running").
		updateRefreshPeriod();
		publishCatchUp(true);
	}
	while (running_) {
		// With display timing on, the thread also wakes every 2 ms to ask for the newest shown present: the
		// presenter knows only the newest, and one is shown per monitor refresh at most. The present loop below
		// asks as well, after each wait and each present, because those can block for a refresh. A present
		// whose time is still not seen is counted in display_missed.
		const bool display_timing = display_timing_;
		if (WaitForMultipleObjects(2, handles, FALSE, display_timing ? 2 : 100) == WAIT_FAILED) {
			if (!wait_failure_logged && log_)
				log_("The output thread could not wait for frames (Windows error " +
				     std::to_string(GetLastError()) + ").");
			wait_failure_logged = true;
			Sleep(100); // poll instead of spinning
		}
		if (!running_)
			break;
		if (display_timing)
			pollDisplayed(true);

		bool draw = redraw_.exchange(false);
		const uint64_t size = pending_size_.exchange(0);
		if (rebuild_requested_.exchange(false)) {
			needs_rebuild = true;
			next_rebuild_ns = 0; // a requested rebuild runs at once
		}
		if (needs_rebuild) {
			// init also takes the window's current size, so a pending resize is not needed.
			const uint64_t now = NowNs();
			if (now >= next_rebuild_ns) {
				if (!running_)
					break; // stopping: skip window work the stopping thread would wait for
				next_rebuild_ns = now + kRebuildIntervalNs;
				std::string error;
				const bool ok = presenter_->init(hwnd_, &error);
				const uint64_t rebuild_took_ns = NowNs() - now;
				if (rebuild_took_ns >= kSlowCallNs && log_)
					log_("The output's rebuild took " + std::to_string(rebuild_took_ns / 1'000'000ull) + " ms.");
				noteResult(ok, error.empty() ? std::string("Could not build the Direct3D 11 output again.")
							     : error);
				if (ok) {
					needs_rebuild = false;
					opened_generation_ = 0; // the new device opens the ring again
					prepared_scaling_ = -1; // the new device compiles the chosen filter again
					presented_frames_ = {}; // and its swap chain counts its presents from the start
					resetCatchUp();         // the lags of the old output say nothing about the new one
					next_refresh_check_ns_ = 0; // the window may be on another monitor now
					{
						std::lock_guard<std::mutex> lock(stats_mutex_);
						stats_.forgetLastDisplayed();
					}
					draw = true;
				}
			}
		} else if (size) {
			if (!running_)
				break;
			const uint32_t width = (uint32_t)(size >> 32);
			const uint32_t height = (uint32_t)size;
			next_refresh_check_ns_ = 0; // a resized window may have moved to another monitor
			const bool ok = presenter_->resize(width, height);
			noteResult(ok, "Could not resize the picture to " + std::to_string(width) + "x" +
					       std::to_string(height) + ".");
			draw = true;
		}
		const uint32_t request = fg_request_;
		if (request != fg_applied_request_ && !needs_rebuild) {
			fg_applied_request_ = request;
			fg_error_seen_.clear(); // a repeated identical error is passed on and logged again
			resetCatchUp();        // frame generation is switched: start again
			{
				std::lock_guard<std::mutex> lock(error_mutex_);
				fg_error_.clear();
			}
			std::string text;
			presenter_->setFrameGeneration(fg_wanted_, &text); // the error is read below
		}

		// Compile ahead (plan 8): the chosen scaling filter's shaders are built on the chain's worker thread when the filter
		// is chosen and after every build of the output, so that no present waits for a compiler.
		if (!needs_rebuild) {
			ScalingFilter chosen = ScalingFilter::Bilinear;
			{
				std::lock_guard<std::mutex> lock(scaling_mutex_);
				chosen = scaling_.filter;
			}
			if ((int)chosen != prepared_scaling_) {
				presenter_->prepareScaling(chosen);
				prepared_scaling_ = (int)chosen;
			}
		}

		// Repeat figures (checks, plan 8): the presenter compares the pictures while they are asked for.
		const bool repeat_wanted = repeat_figures_;
		if (repeat_wanted != repeat_figures_applied_ && !needs_rebuild) {
			presenter_->setRepeatDetection(repeat_wanted);
			repeat_figures_applied_ = repeat_wanted;
			repeat_error_seen_.clear(); // a repeated identical error is passed on and logged again
		}
		{
			// The reason repeat detection cannot work (the shader is built ahead, so this may come a moment later).
			const std::string text = repeat_figures_applied_ ? presenter_->repeatError() : std::string();
			if (text != repeat_error_seen_) {
				repeat_error_seen_ = text;
				{
					std::lock_guard<std::mutex> lock(error_mutex_);
					repeat_error_ = text;
				}
				if (!text.empty() && log_)
					log_("Repeat detection: " + text);
			}
		}

		// Take the newest frame; older ones that queued up are counted as dropped. Every popped
		// frame is counted exactly once: presented, or dropped.
		FrameMessage message, newest;
		uint64_t popped = 0;
		// Capture timestamp deltas of this wake-up (usually one; a longer backlog keeps its first 16).
		std::array<uint64_t, 16> deltas{};
		std::size_t delta_count = 0;
		while (source_.pop(&message)) {
			newest = message;
			++popped;
			if (last_capture_ts_ && message.capture_ts_ns > last_capture_ts_ && delta_count < deltas.size())
				deltas[delta_count++] = message.capture_ts_ns - last_capture_ts_;
			last_capture_ts_ = message.capture_ts_ns;
		}
		if (delta_count) {
			std::lock_guard<std::mutex> lock(stats_mutex_);
			for (std::size_t i = 0; i < delta_count; ++i) {
				intervals_[intervals_next_] = deltas[i];
				intervals_next_ = (intervals_next_ + 1) % kIntervals;
			}
		}
		bool new_frame = false;
		uint64_t popped_ns = 0;   // for the lag of the frame (catch-up) and the pacing trace
		uint64_t acquired_ns = 0; // the same
		if (popped) {
			popped_ns = NowNs();
			if (popped > 1)
				addDropped(popped - 1);
			if (!needs_rebuild) {
				if (newest.ring_generation != opened_generation_)
					openCurrentRing();
				new_frame = newest.ring_generation == opened_generation_ &&
					    presenter_->acquire(newest.slot);
			}
			acquired_ns = NowNs();
			if (new_frame)
				draw = true;
			else
				addDropped(1);
		}
		if (new_frame && repeat_figures_applied_) {
			BlockDiffFigures figures;
			if (presenter_->repeatFigures(&figures)) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onRepeatFigures(figures);
			}
		}

		fg_on_ = presenter_->frameGenerationOn();
		{
			const std::string text = presenter_->frameGenerationError();
			if (text != fg_error_seen_) {
				fg_error_seen_ = text;
				{
					std::lock_guard<std::mutex> lock(error_mutex_);
					fg_error_ = text;
				}
				if (!text.empty() && log_)
					log_("Frame generation: " + text);
			}
		}

		if (!draw || needs_rebuild) {
			updateRefreshPeriod(); // idle: its cost counts as no frame's lag
			continue;
		}
		// With frame generation a new source frame is presented twice: the in-between frame, then the frame
		// itself. The swap chain has three buffers and a maximum frame latency of 1, and waitForPace blocks
		// before each present until the previous one has been taken, so the two presents reach the screen
		// one vertical blank apart instead of queueing back to back.
		const uint32_t shown = new_frame ? std::max<uint32_t>(1, presenter_->displayFrames()) : 1;
		// A source frame without an in-between frame says nothing about being behind: start counting again.
		if (new_frame && shown != 2)
			resetCatchUp();
		// How many presents this source frame gets: `shown`, or 1 when it is behind and its in-between frame is
		// left out (decided after the first wait, below).
		uint32_t planned = shown;
		bool left_out = false;
		bool left_out_by_display = false; // left out by the display rule (else by a lag rule)
		// The time from a real present's end to the screen is watched for the display rule of the catch-up while
		// the frame has an in-between frame (with generation, the polls below and the recording of the real
		// present with its end time), whether or not display timing is on. Everything that feeds the
		// statistics and the trace stays tied to display timing.
		const bool poll_display = display_timing || shown == 2;
		// The pacing trace: one record per new source frame, pushed now and completed present by present.
		const bool trace = new_frame && display_timing;
		if (trace) {
			PaceRecord record;
			record.pickup_ns = newest.pickup_ns;
			record.capture_ts_ns = newest.capture_ts_ns;
			record.popped_ns = popped_ns;
			record.acquired_ns = acquired_ns;
			record.frames = std::min<uint32_t>(shown, 2);
			record.dropped_before = (uint32_t)(popped - 1);
			tracePush(record);
		}
		uint32_t presents_done = 0;
		for (uint32_t index = 0; index < planned && running_; ++index) {
			const uint64_t present_start_ns = NowNs();
			// The wait is never skipped, whatever the VSync choice. The frame-latency object is a semaphore:
			// every completed present releases one signal and every wait consumes one. A present without a
			// wait leaves a signal behind, and from then on every wait returns at once, so the two presents
			// of a generated pair would be queued back to back. With VSync off the wait costs nothing, as it
			// returns at once whenever the previous frame has been taken.
			const bool vsync = vsync_ || shown > 1;
			const bool paced = presenter_->waitForPace(100);
			const uint64_t wait_end_ns = NowNs();
			if (!paced) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onPaceTimeout();
			}
			// The path carries a backlog that nothing removes while every refresh is used by a pair of presents:
			// when this source frame has waited, or the compositor holds a frame more than it should (the
			// display rule, see PaceCatchUp), present only its real frame, which frees one refresh. The
			// display rule exists because of a measurement of 2026-11-15 (MiSTer picture, 60 Hz): the time from a
			// real present's end to the screen was 33.0 ms (2 refreshes) in every console-off run and became
			// 49.6 ms (3 refreshes) in a console-on run, with nothing different on this side (same waits, same
			// present times, a lag under 1 ms): the compositor held one frame more, and as a present arrives at
			// every refresh nothing drained it. Its cause is not known, only its effect. The wait's poll comes
			// first: it may bring the leg of an earlier present that decides this.
			if (poll_display)
				pollDisplayed(display_timing); // the wait may have taken a refresh: ask before and after the present too
			if (index == 0 && new_frame && shown == 2) {
				PaceSkipReason why = PaceSkipReason::None;
				const bool skip = catch_up_.onFrame(
					PaceLagNs(newest.pickup_ns, wait_end_ns, popped_ns, acquired_ns), wait_end_ns, &why);
				publishCatchUp();
				if (skip) {
					planned = 1;
					left_out = true;
					left_out_by_display = why == PaceSkipReason::Display;
					if (trace)
						traceLeftOut();
				}
			}
			const bool generated = index + 1 < planned;
			PresentParams params;
			params.keep_aspect = keep_aspect_;
			params.vsync = vsync;
			{
				std::lock_guard<std::mutex> lock(crop_mutex_);
				params.crop = crop_;
			}
			{
				std::lock_guard<std::mutex> lock(scaling_mutex_);
				params.scaling = scaling_;
			}
			params.scaling_fail_for_check = scaling_fail_for_check_;
			params.scaling_timing = scaling_timing_;
			params.generated = generated;
			const uint8_t capture_taken = new_frame && !generated && capture_requested_ ? capture_what_.load() : (uint8_t)0;
			params.capture = (capture_taken & kCaptureProcessed) != 0;
			params.capture_raw = (capture_taken & kCaptureRaw) != 0;
			const bool ok = presenter_->present(params);
			const uint64_t present_took_ns = NowNs() - present_start_ns;
			if (present_took_ns >= kSlowCallNs && log_)
				log_("Presenting a frame took " + std::to_string(present_took_ns / 1'000'000ull) +
				     " ms (the wait for the swap chain included).");
			if (ok) {
				// A filter that could not be built: logged, and counted for the window's one-time message box.
				ScalingFilter failed_filter = ScalingFilter::Bilinear;
				std::string failed_text;
				while (presenter_->takeScalingFailure(&failed_filter, &failed_text)) {
					if (log_)
						log_("The scaling filter " + std::string(FilterInfo(failed_filter).name) +
						     " could not be built; Bilinear is used instead. " + failed_text);
					std::lock_guard<std::mutex> lock(stats_mutex_);
					stats_.onScalingFailed(failed_filter);
				}
				ScalingFilter timed_filter = ScalingFilter::Bilinear;
				double gpu_ms = 0.0;
				const bool timed = params.scaling_timing && presenter_->takeScalingTime(&timed_filter, &gpu_ms);
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onScalingUsed(presenter_->scalingFilterUsed(), presenter_->scalingFellBack());
				// Not when the timing was switched off meanwhile: setScalingTiming(false) has forgotten the times already.
				if (timed && scaling_timing_)
					stats_.onScalingTime(timed_filter, gpu_ms);
			}
			// Recorded before the poll below: a frame shown in between is matched with its pickup time.
			if (ok && new_frame && !generated && poll_display) {
				const uint32_t count = presenter_->lastPresentCount();
				if (count) {
					presented_frames_[presented_frames_next_] = {count, newest.pickup_ns, present_start_ns + present_took_ns, planned == 2};
					presented_frames_next_ = (presented_frames_next_ + 1) % presented_frames_.size();
				}
			}
			if (trace && index < 2) {
				PacePresent traced;
				traced.wait_start_ns = present_start_ns;
				traced.wait_end_ns = wait_end_ns;
				traced.wait_timed_out = !paced;
				traced.present_end_ns = present_start_ns + present_took_ns;
				traced.present_count = ok ? presenter_->lastPresentCount() : 0;
				traced.generated = generated;
				tracePresent(index, traced); // before the poll below, which may report this very present
			}
			if (poll_display)
				pollDisplayed(display_timing);
			if (capture_taken)
				finishCapture(ok, capture_taken);
			const uint64_t now = NowNs();
			if (new_frame) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				if (!ok) {
					stats_.onDropped(1); // the loop breaks after a failed present: once per new frame
				} else if (generated) {
					stats_.onGeneratedPresent(now, presenter_->lastGenerateMs());
				} else {
					stats_.onPresent(newest.pickup_ns, now);
					if (left_out)
						stats_.onGenerationSkip(left_out_by_display);
				}
			}
			if (new_frame && ok && !generated && first_present_ns_ == 0)
				first_present_ns_ = now;
			// A failed present usually means the graphics device was reset or removed: rebuild.
			noteResult(ok, "Could not present the picture (the graphics device may have been reset).");
			if (ok) {
				logged_error_.clear();
			} else {
				needs_rebuild = true;
				break;
			}
			++presents_done;
		}
		if (trace && presents_done < planned)
			traceDiscardNewest(); // a present failed or the stage is stopping: not a whole source frame
		updateRefreshPeriod(); // after the presents of a frame: its cost counts as no frame's lag
	}
	fg_on_ = false;
}

} // namespace yavcu
