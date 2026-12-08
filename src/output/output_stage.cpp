// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/output_stage.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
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
	applyRendererChoice();
	const bool ok = presenter_->init(hwnd, &init_error);
	relayRendererFallback();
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
	renderer_in_use_ = presenter_->rendererInUse();
	++build_count_;
	opened_generation_ = 0;
	prepared_scaling_ = -1; // the new presenter compiles the chosen filter ahead
	repeat_figures_applied_ = false; // and is told about the repeat figures again
	adaptive_running_ = false; // starts again once the presenter's generator is ready
	have_show_ = false;
	pace_signal_taken_ = false; // the new swap chain's frame-latency object starts afresh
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

void OutputStage::setDriverPresent(bool on)
{
	// Both windows call this from every poll, so only a change asks for a redraw.
	if (driver_present_.exchange(on) != on)
		requestRedraw();
}

void OutputStage::setFrameRateLimit(int fps)
{
	frame_limit_ = ValidFrameRateLimit(fps) ? fps : 0;
	SetEvent(static_cast<HANDLE>(wake_)); // applied at the next pass, not at the next frame's wait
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

void OutputStage::setRenderer(Renderer renderer)
{
	renderer_wanted_ = renderer;
	++renderer_serial_; // after the choice: a reader that sees the new serial sees the new choice
	rebuild();
}

void OutputStage::applyRendererChoice()
{
	presenter_->failRendererForCheck(renderer_fail_point_.load());
	const uint32_t serial = renderer_serial_.load();
	if (serial == renderer_serial_applied_)
		return;
	renderer_serial_applied_ = serial;
	presenter_->setRenderer(renderer_wanted_.load());
}

void OutputStage::relayRendererFallback()
{
	std::string reason;
	Renderer failed = Renderer::D3D12; // the presenter says which renderer failed (it may not be the one asked for last)
	if (!presenter_->takeRendererFallback(&reason, &failed))
		return;
	{
		std::lock_guard<std::mutex> lock(fallback_mutex_);
		fallbacks_.push_back({failed, reason});
		while (fallbacks_.size() > 8)
			fallbacks_.pop_front();
	}
	if (reason != last_fallback_logged_ && log_)
		log_(std::string(RendererName(failed)) + " could not be used; the output uses Direct3D 11. Reason: " + reason);
	last_fallback_logged_ = reason;
}

bool OutputStage::takeRendererFallback(std::string *reason, Renderer *failed)
{
	std::lock_guard<std::mutex> lock(fallback_mutex_);
	if (fallbacks_.empty())
		return false;
	if (reason)
		*reason = fallbacks_.front().second;
	if (failed)
		*failed = fallbacks_.front().first;
	fallbacks_.pop_front();
	return true;
}

void OutputStage::setGeneration(GenerationKind kind, int target_fps, int multiplier)
{
	adaptive_target_fps_ = target_fps;
	adaptive_multiplier_ = kind == GenerationKind::Adaptive ? multiplier : 0;
	fg_kind_ = (int)kind;
	++fg_request_;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::setFrameGeneration(bool on)
{
	setGeneration(on ? GenerationKind::AmdX2 : GenerationKind::Off, 0);
}

void OutputStage::setGeneratorTiming(bool on)
{
	if (generator_timing_.exchange(on) == on)
		return;
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.restartGeneratorTime();
	}
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::setAdaptiveRecording(bool on, int probe_row)
{
	if (on) {
		std::lock_guard<std::mutex> lock(records_mutex_);
		records_.frames.clear();
		records_.presents.clear();
		records_.acquire_ms.clear();
		records_.screen_interval_ms.clear();
		last_screen_count_ = 0;
		last_screen_ns_ = 0;
		first_record_count_ = 0;
	}
	probe_row_ = on ? probe_row : -1;
	adaptive_recording_ = on;
	SetEvent(static_cast<HANDLE>(wake_));
}

OutputStage::AdaptiveRecords OutputStage::adaptiveRecords() const
{
	std::lock_guard<std::mutex> lock(records_mutex_);
	return records_;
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

void OutputStage::watchSyncMark()
{
	{
		// Under the lock with the count, so that the result of an earlier watch is not published over the cleared one
		// (publishSync).
		std::lock_guard<std::mutex> lock(sync_mutex_);
		sync_seen_ = SyncSeen{};
		sync_request_.fetch_add(1);
	}
	sync_watch_ = true;
	SetEvent(static_cast<HANDLE>(wake_));
}

void OutputStage::stopSyncWatch()
{
	sync_watch_ = false;
}

OutputStage::SyncSeen OutputStage::syncSeen() const
{
	std::lock_guard<std::mutex> lock(sync_mutex_);
	return sync_seen_;
}

void OutputStage::publishSync()
{
	std::lock_guard<std::mutex> lock(sync_mutex_);
	if (sync_applied_ == sync_request_.load()) // a newer watch the thread has not started yet is not this one's
		sync_seen_ = sync_work_;
}

void OutputStage::noteSyncPresent(uint64_t shown_capture_ns)
{
	// Compared on the source's clock in every mode: a present shows the marked frame or a moment after it when the moment it
	// shows was captured no earlier than the marked frame.
	if (!sync_work_.pickup_ns || sync_work_.present_count || shown_capture_ns < sync_work_.capture_ns)
		return;
	const uint32_t count = presenter_->lastPresentCount();
	if (!count)
		return; // not known: a later present will be the one
	sync_work_.present_count = count;
	publishSync();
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
	if (present_end_ns && shown.display_ns > present_end_ns && gridPeriodNs()) {
		catch_up_.onDisplayLeg(shown.display_ns - present_end_ns, present_end_ns, gridPeriodNs(), from_pair);
		publishCatchUp();
	}
	// The sync test: the screen time of the present that first showed the gray frame. The presenter reports only the newest
	// shown present, so when a later one comes first, that present's own time is lost (a miss, not a guess).
	if (sync_watch_.load() && sync_work_.present_count && !sync_done_) {
		if (shown.present_count == sync_work_.present_count) {
			sync_work_.display_ns = shown.display_ns;
			sync_done_ = true;
			publishSync();
		} else if (shown.present_count > sync_work_.present_count) {
			sync_work_.missed = true;
			sync_done_ = true;
			publishSync();
		}
	}
	if (!statistics)
		return;
	if (adaptive_recording_) {
		// Checks: the screen time of an Adaptive present that was recorded.
		std::lock_guard<std::mutex> lock(records_mutex_);
		// Counted from the first recorded present on (the presents still in flight when recording started are not the records'),
		// so that the count and the records' own pairs agree.
		if (first_record_count_ && shown.present_count >= first_record_count_) {
			if (last_screen_count_ && shown.present_count == last_screen_count_ + 1 && shown.display_ns > last_screen_ns_)
				records_.screen_interval_ms.push_back((double)(shown.display_ns - last_screen_ns_) / 1e6);
			last_screen_count_ = shown.present_count;
			last_screen_ns_ = shown.display_ns;
		}
		for (auto it = records_.presents.rbegin(); it != records_.presents.rend() && it - records_.presents.rbegin() < 16;
		     ++it)
			if (it->present_count == shown.present_count) {
				it->display_ns = shown.display_ns;
				break;
			}
	}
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
	    catch_up_.displayOffSinceNs() == published_display_off_since_ns_ && catch_up_.repeatedSkips() == published_repeated_)
		return;
	published_wasted_ = catch_up_.wastedSkips();
	published_limit_ns_ = catch_up_.limitNs();
	published_display_wasted_ = catch_up_.displayWastedSkips();
	published_display_limit_ns_ = catch_up_.displayLimitNs();
	published_display_off_since_ns_ = catch_up_.displayOffSinceNs();
	published_repeated_ = catch_up_.repeatedSkips();
	std::lock_guard<std::mutex> lock(stats_mutex_);
	stats_.setCatchUp(published_wasted_, published_limit_ns_);
	stats_.setDisplayCatchUp(published_display_wasted_, published_display_limit_ns_, published_display_off_since_ns_);
	stats_.setCatchUpRepeated(published_repeated_);
}

// The monitor's refresh rate of the window, from MonitorRefreshHz, and the desktop's composition period (CompositionRefreshHz,
// Adaptive's refresh grid): both ask Windows directly and send no message to the window's thread, so the output thread cannot
// be blocked on the UI thread by them. Called only after the presents of a frame or when the loop is idle (never between a frame's
// pickup and its present, so its cost is no frame's lag), at most once a second (and again at once after a rebuild or a resize, which set
// next_refresh_check_ns_ to 0); the display rule does nothing while the period is not known.
void OutputStage::updateRefreshPeriod()
{
	const uint64_t now = NowNs();
	if (now < next_refresh_check_ns_)
		return;
	next_refresh_check_ns_ = now + 1'000'000'000ull;
	last_refresh_read_ns_ = now;
	// The exact rate where Windows gives it (a 59.94 Hz panel that is not the one the desktop is composed for), else the
	// display settings' whole number.
	const double exact_hz = MonitorExactRefreshHz(hwnd_);
	const double hz = exact_hz > 0.0 ? exact_hz : MonitorRefreshHz(hwnd_);
	const uint64_t period = hz > 0.0 ? (uint64_t)(1e9 / hz + 0.5) : 0;
	// Adaptive's grid: the desktop's composition period, which paces the presents (see CompositionRefreshHz).
	const double composition_hz = CompositionRefreshHz();
	const uint64_t grid_before = gridPeriodNs();
	composition_period_ns_ = composition_hz > 0.0 ? (uint64_t)(1e9 / composition_hz + 0.5) : 0;
	// The display settings give a whole number (59 for a 59.94 Hz mode); a composition within 1 Hz of it is the panel's own
	// exact rate. With the whole number Adaptive's target (59) would fall below the grid's 59.94 and repeat a picture about
	// once a second.
	refresh_period_ns_ = hz > 0.0 && composition_period_ns_ && std::abs(composition_hz - hz) < 1.0 ? composition_period_ns_ : period;
	// The display rule's legs come from DXGI's frame statistics, which count in composition time: its limit is 2.5 periods of
	// the composition, not of the panel (a 42 Hz panel composed at 60 Hz would never reach 2.5 of its own periods).
	if (gridPeriodNs() == grid_before)
		return;
	catch_up_.setRefreshPeriod(gridPeriodNs());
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

void OutputStage::clearCaptureIntervals()
{
	std::lock_guard<std::mutex> lock(stats_mutex_);
	intervals_.fill(0);
	intervals_next_ = 0;
	// last_capture_ts_ belongs to the output thread: it is forgotten there (the output loop's pops).
	intervals_epoch_.fetch_add(1);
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
	// The new size's history and generators are built outside withRing, so the producer's graphics thread does not wait for them.
	if (ok)
		presenter_->finishRingOpen();
	// Reported outside withRing, so the log function never runs under the producer's lock.
	if (tried)
		noteResult(ok, error.empty() ? std::string("Could not open the shared frame textures.") : error);
	// Plan 16: frames that would not open on Direct3D 12 are a fallback, and the output is built again at once, on Direct3D 11.
	relayRendererFallback();
	if (tried && !ok && presenter_->takeRebuildNeeded())
		rebuild();
}

void OutputStage::run()
{
	bool needs_rebuild = false;
	uint64_t pace_wait_since_ns = 0; // since when the Adaptive wait has had no frame-latency signal (0: not waiting)
	uint64_t occluded_until_ns = 0;  // Adaptive's next present waits until then: its last one found the window occluded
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
		// While Adaptive runs (plan 8) the thread presents once per monitor refresh: it also waits on the swap chain's
		// frame-latency object, first of the three so that a refresh goes before a picture that came at the same time, and
		// presents when that is signalled, before it takes the pictures that came meanwhile (the timeline runs D late: a
		// picture of this moment is not needed for this refresh); it takes each new frame as it comes, for the timeline (not to
		// present it on its own). Without that object it presents at every wake-up, at least every 2 ms (Present then waits for
		// the refresh). Off without frame generation waits on that object too (pace first, below); x2 waits as before. A signal taken in an earlier pass and not presented yet stands for the wait
		// on the object (pace_signal_taken_). While a repeat comparison's result is pending, the thread looks for it every
		// millisecond.
		const bool display_timing = display_timing_;
		// The sync test (watchSyncMark): a new request starts afresh; while it watches and its screen time is not known, the
		// screen times are asked for as with display timing (statistics only with display timing itself).
		const uint32_t sync_request = sync_request_.load();
		if (sync_request != sync_applied_) {
			sync_applied_ = sync_request;
			sync_work_ = SyncSeen{};
			sync_done_ = false;
		}
		const bool sync_polling = sync_watch_.load() && !sync_done_;
		// Not while the output waits to be built again: the old swap chain's signal, once taken, would make the wait spin.
		const bool adaptive = adaptive_running_ && !needs_rebuild;
		// An occluded window (minimized, the PC locked) takes a present at once and shows nothing: Adaptive would present (and
		// make its frames) as fast as the thread runs. It presents again only every kOccludedRetryNs then, to see when the window
		// is shown again; until then it waits for frames and the wake as Off does.
		constexpr uint64_t kOccludedRetryNs = 50'000'000ull;
		const uint64_t pass_ns = NowNs();
		const bool occluded_wait = adaptive && occluded_until_ns > pass_ns;
		// Off without frame generation waits for the refresh first and takes the newest frame after it (pace first). It took the
		// frame first and then waited in the present loop, up to a whole refresh, while a newer frame came in behind it: a live
		// GC573 run at 1080p60 on the 60 Hz monitor (2026-12-07) measured pickup to popped 13.9 ms and a wait of 16.4 ms on every
		// frame, 30.6 ms from pickup to present. Now the frame-latency signal is waited for with the frames; a frame that comes
		// while the refresh is not free stays in the queue until it is (or until kPaceFirstHoldNs, after which the frames are taken
		// at once and the present loop waits as before, as for a window that is not shown). x2 and the driver's frame generation
		// wait as before.
		constexpr uint64_t kPaceFirstHoldNs = 100'000'000ull;
		const bool pace_first = !adaptive && !needs_rebuild && !driver_present_ && presenter_->displayFrames() <= 1;
		HANDLE pace = adaptive || pace_first ? static_cast<HANDLE>(presenter_->paceHandle()) : nullptr;
		const bool wait_pace = pace && !pace_signal_taken_ && !occluded_wait;
		HANDLE handles[3] = {};
		DWORD handle_count = 0;
		if (wait_pace)
			handles[handle_count++] = pace;
		handles[handle_count++] = static_cast<HANDLE>(source_.frameEvent());
		handles[handle_count++] = static_cast<HANDLE>(wake_);
		DWORD timeout = occluded_wait ? (DWORD)((occluded_until_ns - pass_ns + 999'999ull) / 1'000'000ull)
				: adaptive    ? (wait_pace ? 100 : (pace ? 0 : 2))
					      : (display_timing || sync_polling ? 2 : 100);
		if (presenter_->repeatPending())
			timeout = std::min<DWORD>(timeout, 1);
		if (!wait_pace)
			pace_wait_since_ns = 0;
		else if (!pace_wait_since_ns)
			pace_wait_since_ns = NowNs();
		const DWORD waited = WaitForMultipleObjects(handle_count, handles, FALSE, timeout);
		if (waited == WAIT_FAILED) {
			if (!wait_failure_logged && log_)
				log_("The output thread could not wait for frames (Windows error " +
				     std::to_string(GetLastError()) + ").");
			wait_failure_logged = true;
			Sleep(100); // poll instead of spinning
		}
		if (!running_)
			break;
		const uint64_t woke_ns = NowNs();
		// No signal for 100 ms counts as the signal: a pass that took the signal and presented nothing (Direct3D 10's keyed
		// mutex wait ran out) leaves no present to signal it again, and the picture would stop until a rebuild. (Timed from the
		// wait's start: a frame or a pending repeat comparison wakes the thread sooner.) Only when the last present queued
		// nothing (its count is 0, as after that S_FALSE): a present that is only late (a GPU stall) still releases its signal,
		// and taking one more would leave the frame-latency semaphore a signal ahead for good.
		if (wait_pace && (waited == WAIT_OBJECT_0 ||
				  (woke_ns - pace_wait_since_ns >= 100'000'000ull && presenter_->lastPresentCount() == 0)))
			pace_signal_taken_ = true;
		if (pace_signal_taken_)
			pace_wait_since_ns = 0;
		const bool refresh_due = adaptive && !(occluded_until_ns > woke_ns) && (!pace || pace_signal_taken_);
		if (display_timing || sync_polling)
			pollDisplayed(display_timing);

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
				applyRendererChoice();
				const bool ok = presenter_->init(hwnd_, &error);
				relayRendererFallback();
				const Renderer wanted = renderer_wanted_.load();
				const uint64_t rebuild_took_ns = NowNs() - now;
				if (rebuild_took_ns >= kSlowCallNs && log_)
					log_("The output's rebuild took " + std::to_string(rebuild_took_ns / 1'000'000ull) + " ms.");
				noteResult(ok, error.empty() ? std::string("Could not build the ") + RendererName(wanted) +
								       " output again."
							     : error);
				if (ok) {
					renderer_in_use_ = presenter_->rendererInUse();
					++build_count_;
					needs_rebuild = false;
					opened_generation_ = 0; // the new device opens the ring again
					prepared_scaling_ = -1; // the new device compiles the chosen filter again
					presented_frames_ = {}; // and its swap chain counts its presents from the start
					pace_signal_taken_ = false; // and its frame-latency object starts afresh
					// Adaptive runs again once the new presenter is ready (updateGenerationState): this pass must not present
					// on the new swap chain without waiting on its frame-latency object.
					adaptive_running_ = false;
					resetCatchUp();         // the lags of the old output say nothing about the new one
					next_refresh_check_ns_ = 0; // the window may be on another monitor now
					{
						std::lock_guard<std::mutex> lock(stats_mutex_);
						stats_.forgetLastDisplayed();
					}
					// The limiter restarts with the new output, so the first frame after a rebuild is shown and a due frame that
					// arrived while the output was down is not waited out.
					limiter_.setLimit(applied_frame_limit_);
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
		applyGenerationRequest(needs_rebuild);
		applyGeneratorQuality(needs_rebuild);
		applyCheckSwitches(needs_rebuild);
		if (!needs_rebuild)
			prepareChosenScaling();

		// Adaptive: one present per monitor refresh, whatever came in meanwhile, before the pictures of this pass are taken
		// (the results that have come back first, without waiting).
		if (adaptive_running_ && refresh_due && !needs_rebuild) {
			takeRepeatResults();
			pace_signal_taken_ = false;
			if (!adaptivePresent(woke_ns, display_timing, display_timing || sync_polling))
				needs_rebuild = true;
			occluded_until_ns = presenter_->occluded() ? NowNs() + kOccludedRetryNs : 0;
		}

		// Take the newest frame; older ones that queued up are counted as dropped. Every popped
		// frame is counted exactly once: presented, dropped, or held back by the frame rate limit.
		FrameMessage message, newest;
		uint64_t popped = 0;
		bool sync_mark_popped = false;
		// Capture timestamp deltas of this wake-up (usually one; a longer backlog keeps its first 16).
		std::array<uint64_t, 16> deltas{};
		std::size_t delta_count = 0;
		// The capture restarted since the last pass (clearCaptureIntervals): no delta reaches back to the old source's frames.
		const uint64_t intervals_epoch = intervals_epoch_.load();
		if (intervals_epoch != intervals_epoch_seen_) {
			intervals_epoch_seen_ = intervals_epoch;
			last_capture_ts_ = 0;
		}
		// Pace first: the frames stay queued while the refresh is not free (see pace_first).
		const bool hold_frames = pace_first && wait_pace && !pace_signal_taken_ &&
					 NowNs() - pace_wait_since_ns < kPaceFirstHoldNs;
		while (!hold_frames && source_.pop(&message)) {
			newest = message;
			++popped;
			if (message.sync_mark)
				sync_mark_popped = true;
			// The sync test: the marked frame counts from its pop, even when a newer frame of this pass is the one acquired (that
			// one's present then shows a moment after the mark) or nothing is acquired in this pass.
			if (message.sync_mark && sync_watch_.load() && !sync_work_.pickup_ns) {
				sync_work_.pickup_ns = message.pickup_ns;
				sync_work_.capture_ns = message.capture_ts_ns;
				publishSync();
			}
			// The source's own interval, from its frames only (plan 26): a two-field mode's second field goes out only when it
			// differs from the first, so the deltas between handed-on pictures would follow the motion (Auto would turn x2 on and
			// off as the picture stops and moves). With two fields the picture rate is twice the source's whatever the content.
			if (!message.second_field) {
				if (last_capture_ts_ && message.capture_ts_ns > last_capture_ts_ && delta_count < deltas.size()) {
					const uint64_t delta = message.capture_ts_ns - last_capture_ts_;
					deltas[delta_count++] = message.two_fields ? delta / 2 : delta;
				}
				last_capture_ts_ = message.capture_ts_ns;
			}
		}
		if (delta_count) {
			std::lock_guard<std::mutex> lock(stats_mutex_);
			// A restart during this pass: its deltas may mix both sources, so they are left out.
			for (std::size_t i = 0; i < delta_count && intervals_epoch_.load() == intervals_epoch; ++i) {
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
			// The frame rate limit (plan 12): the newest frame is shown only when it is due. One that is not is neither copied
			// nor presented (the screen keeps its picture) and counts as limited, not as dropped. Only without frame generation;
			// the sync test's gray frame is always due, so the test can see it on the screen. A frame held back while a rebuild is
			// pending counts as limited too (it was dropped before).
			const int limit = frame_limit_.load();
			if (limit != applied_frame_limit_) {
				applied_frame_limit_ = limit;
				limiter_.setLimit(limit);
			}
			const bool limiting = limit > 0 && applied_kind_ == GenerationKind::Off && !adaptive_running_;
			// A screenshot is taken on a new frame's present, so while one is requested the newest frame is due: the
			// caller would otherwise wait for the next due frame, up to a whole limit interval.
			const bool held_back = limiting && !limiter_.due(newest.capture_ts_ns, captureIntervalNs(),
									 sync_mark_popped || capture_requested_.load());
			if (held_back) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onLimited(1);
			} else if (!needs_rebuild) {
				if (newest.ring_generation != opened_generation_)
					openCurrentRing();
				new_frame = newest.ring_generation == opened_generation_ &&
					    presenter_->acquire(newest.slot);
			}
			acquired_ns = NowNs();
			if (new_frame)
				draw = true;
			else if (!held_back) {
				addDropped(1);
				// The frame was due but could not be shown (a rebuild is pending, the ring is not open or the acquire failed):
				// the limiter restarts, so the next frame is shown instead of waiting out the limit interval.
				limiter_.setLimit(applied_frame_limit_);
			}
		}

		updateGenerationState();
		if (new_frame)
			afterAcquire(newest, acquired_ns - popped_ns);
		takeRepeatResults(); // also those of earlier pictures that have come back since
		takeRowProbes();

		if (adaptive_running_) {
			updateRefreshPeriod(); // after the present: its cost counts as no frame's lag
			continue;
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
		// statistics and the trace stays tied to display timing. The sync test, while it watches, polls as well.
		const bool poll_display = display_timing || shown == 2 || sync_polling;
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
			// returns at once whenever the previous frame has been taken. (A signal Adaptive took in the pass it
			// stopped in, with no present after it, is this wait: waiting again would run into the time limit.)
			const bool vsync = (vsync_ && !driver_present_) || shown > 1;
			const bool paced = pace_signal_taken_ || presenter_->waitForPace(100);
			pace_signal_taken_ = false;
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
			last_present_vsync_ = vsync;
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
			takeScalingResults(params, ok);
			// Recorded before the poll below: a frame shown in between is matched with its pickup time.
			if (ok && new_frame && !generated && poll_display) {
				const uint32_t count = presenter_->lastPresentCount();
				if (count) {
					presented_frames_[presented_frames_next_] = {count, newest.pickup_ns, present_start_ns + present_took_ns, planned == 2};
					presented_frames_next_ = (presented_frames_next_ + 1) % presented_frames_.size();
				}
			}
			if (ok && new_frame && !generated && sync_watch_.load())
				noteSyncPresent(newest.capture_ts_ns);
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
			// The sync test, with frame generation off: the marked frame itself was acquired and presented; its picture as
			// acquired is read back (the checks' proof of the gray). After its present, so that the blocking read does not delay
			// the measured present; the presenter's own texture holds that picture until the next acquire.
			if (new_frame && !generated && newest.sync_mark && applied_kind_ == GenerationKind::Off && sync_watch_.load() &&
			    sync_work_.gray_level < 0) {
				uint8_t px[4] = {0, 0, 0, 0};
				if (presenter_->readPixel(newest.width / 2, newest.height / 2, px)) {
					sync_work_.gray_level = px[1];
					publishSync();
				}
			}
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

void OutputStage::setGeneratorQuality(const GeneratorQuality &quality)
{
	{
		std::lock_guard<std::mutex> lock(quality_mutex_);
		quality_ = quality;
	}
	++quality_request_;
	SetEvent(static_cast<HANDLE>(wake_));
}

GeneratorQuality OutputStage::generatorQuality() const
{
	std::lock_guard<std::mutex> lock(quality_mutex_);
	return quality_;
}

void OutputStage::applyGeneratorQuality(bool needs_rebuild)
{
	const uint32_t request = quality_request_;
	if (request == quality_applied_request_ || needs_rebuild)
		return;
	quality_applied_request_ = request;
	GeneratorQuality quality;
	{
		std::lock_guard<std::mutex> lock(quality_mutex_);
		quality = quality_;
	}
	presenter_->setGeneratorQuality(quality);
}

void OutputStage::applyGenerationRequest(bool needs_rebuild)
{
	const uint32_t request = fg_request_;
	if (request == fg_applied_request_ || needs_rebuild)
		return;
	fg_applied_request_ = request;
	const GenerationKind kind = (GenerationKind)fg_kind_.load();
	// Only the target or the multiplier changed: the next present uses it. After a failure (the reason is passed on as the error) Adaptive is
	// built again.
	if (kind == GenerationKind::Adaptive && applied_kind_ == GenerationKind::Adaptive && fg_error_seen_.empty())
		return;
	applied_kind_ = kind;
	fg_error_seen_.clear(); // a repeated identical error is passed on and logged again
	resetCatchUp();        // frame generation is switched: start again
	{
		std::lock_guard<std::mutex> lock(error_mutex_);
		fg_error_.clear();
	}
	if (kind != GenerationKind::Adaptive)
		presenter_->setAdaptive(false);
	std::string text;
	presenter_->setFrameGeneration(kind == GenerationKind::AmdX2, &text); // the error is read in updateGenerationState
	if (kind == GenerationKind::Adaptive)
		presenter_->setAdaptive(true);
	adaptive_wanted_ = kind == GenerationKind::Adaptive;
	if (!adaptive_wanted_)
		adaptive_running_ = false;
}

void OutputStage::applyCheckSwitches(bool needs_rebuild)
{
	if (!needs_rebuild) {
		// Repeat figures (checks, plan 8): the presenter compares the pictures while they are asked for.
		const bool repeat = repeat_figures_;
		if (repeat != repeat_figures_applied_) {
			presenter_->setRepeatDetection(repeat);
			repeat_figures_applied_ = repeat;
			repeat_error_seen_.clear(); // a repeated identical error is passed on and logged again
		}
		const bool timing = generator_timing_;
		if (timing != generator_timing_applied_) {
			presenter_->setGeneratorTiming(timing);
			generator_timing_applied_ = timing;
		}
		const int row = probe_row_;
		if (row != probe_row_applied_) {
			presenter_->setRowProbe(row);
			probe_row_applied_ = row;
		}
	}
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

void OutputStage::prepareChosenScaling()
{
	// Compile ahead (plan 8): the chosen scaling filter's shaders are built on the chain's worker thread when the filter is
	// chosen and after every build of the output, so that no present waits for a compiler.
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

void OutputStage::updateGenerationState()
{
	// Adaptive runs once the presenter's generator, repeat detector and history are ready. A new start, or a history made
	// again (a new frame size, a new device), starts its timeline again.
	const bool ready = adaptive_wanted_ && presenter_->adaptiveReady();
	const uint32_t epoch = presenter_->adaptiveEpoch();
	if (ready && (!adaptive_running_ || epoch != adaptive_epoch_)) {
		timeline_.reset();
		last_new_capture_ns_ = 0;
		frame_times_.reset();
		multiplied_.reset();
		last_refresh_ns_ = 0;
		late_wakes_ = 0;
		have_show_ = false;
		pictures_since_present_ = 0;
		std::lock_guard<std::mutex> lock(stats_mutex_);
		stats_.restartAdaptive();
	}
	adaptive_running_ = ready;
	adaptive_epoch_ = epoch;
	fg_on_ = presenter_->frameGenerationOn() || adaptive_running_;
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

void OutputStage::afterAcquire(const FrameMessage &frame, uint64_t acquire_ns)
{
	last_pickup_ns_ = frame.pickup_ns;
	last_capture_ns_ = frame.capture_ts_ns;
	++pictures_since_present_;
	if (adaptive_running_ && adaptive_recording_) {
		std::lock_guard<std::mutex> lock(records_mutex_);
		if (records_.acquire_ms.size() < kAdaptiveRecords)
			records_.acquire_ms.push_back((double)acquire_ns / 1e6);
	}
	// Its repeat result comes later (takeRepeatResults): the picture waits for it.
	if (!adaptive_running_ && !repeat_figures_applied_)
		return;
	if (awaiting_.size() >= kAwaitingPictures)
		awaiting_.pop_front();
	awaiting_.push_back(
		AwaitingPicture{presenter_->lastAcquireSerial(), frame.capture_ts_ns, frame.pickup_ns, adaptive_running_});
}

void OutputStage::takeRepeatResults()
{
	IPresenter::RepeatResult result;
	while (presenter_->takeRepeatResult(&result)) {
		// The picture it belongs to (older ones whose results did not come are left out).
		while (!awaiting_.empty() && awaiting_.front().serial < result.picture)
			awaiting_.pop_front();
		if (awaiting_.empty() || awaiting_.front().serial != result.picture)
			continue;
		const AwaitingPicture picture = awaiting_.front();
		awaiting_.pop_front();
		if (result.compared && (repeat_figures_applied_ || adaptive_running_)) {
			std::lock_guard<std::mutex> lock(stats_mutex_);
			stats_.onRepeatFigures(result.figures);
		}
		if (!picture.adaptive)
			continue;
		if (adaptive_running_) {
			adaptivePicture(picture, result.figures, result.compared);
		} else {
			// Adaptive stopped while its result was pending: counted once all the same (it reached the output).
			std::lock_guard<std::mutex> lock(stats_mutex_);
			stats_.onAdaptivePicture(result.compared && IsRepeat(result.figures), NowNs());
		}
	}
}

void OutputStage::adaptivePicture(const AwaitingPicture &picture, const BlockDiffFigures &figures, bool compared)
{
	// Its arrival: now, when its result is known (D measures how late new frames arrive, this included).
	const uint64_t arrival_ns = NowNs();
	// The source's clock broke (a capture source opened again at the same size starts its clock again; a new size or device
	// starts Adaptive again in updateGenerationState): the timeline started again, and so does what the stage kept of it.
	const bool restarted = timeline_.onPicture(picture.capture_ns, picture.pickup_ns, arrival_ns);
	if (restarted) {
		last_new_capture_ns_ = 0;
		have_show_ = false;
	}
	// A picture with nothing to compare with (the first) is a new frame.
	const bool repeat = compared && IsRepeat(figures);
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		if (restarted)
			stats_.restartAdaptive();
		stats_.onAdaptivePicture(repeat, arrival_ns);
	}
	if (repeat)
		return; // set aside: the timeline shows the game's new frames only
	const uint64_t id = adaptive_next_id_++;
	if (!presenter_->keepNewFrame(id))
		return;
	// The wait its arrival makes for D, as the timeline measures it (after the offset was updated by onPicture above).
	const double wait_ms = last_new_capture_ns_ ? (double)((int64_t)arrival_ns - ((int64_t)last_new_capture_ns_ +
										      timeline_.offsetNs())) / 1e6
						    : -1.0;
	timeline_.onNewFrame(id, picture.capture_ns, arrival_ns);
	last_new_capture_ns_ = picture.capture_ns;
	if (adaptive_recording_) {
		std::lock_guard<std::mutex> lock(records_mutex_);
		if (records_.frames.size() < kAdaptiveRecords)
			records_.frames.push_back(AdaptiveFrameRecord{id, picture.capture_ns, -1.0, wait_ms});
	}
}

bool OutputStage::adaptivePresent(uint64_t woke_ns, bool display_timing, bool poll)
{
	// The target follows the panel's scan-out rate (the monitor's rate the owner sees); the refresh grid follows the rate the
	// presents are paced at, the desktop's composition (the panel's rate when that is not known). The two differ when the
	// panel is slower than the composition: frame times then fall on the faster grid, at the target rate.
	const double monitor_hz = refresh_period_ns_ ? 1e9 / (double)refresh_period_ns_ : 0.0;
	const uint64_t grid_period_ns = gridPeriodNs();
	const double hz = grid_period_ns ? 1e9 / (double)grid_period_ns : 0.0;
	// x3 and x4 (plan 9): the target is the multiplier times the game's real rate, held to the panel's rate; Adaptive: its
	// target. The rest of the path is the same.
	const int multiplier = adaptive_multiplier_;
	MultipliedRate target{EffectiveTargetFps(adaptive_target_fps_, monitor_hz), false};
	if (multiplier)
		target = multiplied_.onRealFps(timeline_.realFps(), multiplier, monitor_hz);
	const double fps = target.fps;
	// The time of the refresh this present is for, on the grid of the last one (RefreshTime, core/adaptive.h): a wake the
	// thread took late, or a refresh the compositor signalled late, does not move the moment shown off the refreshes.
	const uint64_t refresh_ns = RefreshTime(woke_ns, last_refresh_ns_, grid_period_ns);
	last_refresh_ns_ = refresh_ns;
	// Two late wakes in a row (more than the grid's re-anchoring allowance after their refresh) may mean the composition's period
	// changed (the window moved to another screen) and the grid is stale: it is read again at once, not within a second.
	late_wakes_ = woke_ns > refresh_ns + kRefreshReanchorNs ? late_wakes_ + 1 : 0;
	if (late_wakes_ >= 2) {
		late_wakes_ = 0;
		// At once, but not more often than every kMinRefreshReReadNs: lateness that lasts must not bypass the once-a-second limit.
		next_refresh_check_ns_ = EarlierRefreshRead(next_refresh_check_ns_, last_refresh_read_ns_);
	}
	bool new_slot = false;
	const uint64_t frame_ns = frame_times_.onRefresh(refresh_ns, fps, hz, &new_slot);
	bool new_picture = false;
	bool made = false;
	uint64_t tag = 0;
	if (new_slot || !have_show_) {
		// A waiting screenshot asks for a real frame.
		const AdaptiveShow show = timeline_.decide(frame_ns, (uint64_t)kGeneratorAllowanceNs, capture_requested_.load());
		new_picture = !have_show_ || show.kind != show_.kind || show.a != show_.a || show.b != show_.b || show.t != show_.t ||
			      (show.kind == AdaptiveKind::Nothing && pictures_since_present_ > 0);
		show_ = show;
		have_show_ = true;
		tag = ++present_serial_;
		const bool prepared = presenter_->prepareAdaptive(show_, adaptive_recording_ ? tag : 0);
		made = prepared && show_.kind == AdaptiveKind::Between;
	}
	pictures_since_present_ = 0;
	PresentParams params;
	params.keep_aspect = keep_aspect_;
	params.vsync = true; // frame generation always presents with VSync
	last_present_vsync_ = true;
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
	params.adaptive = true;
	// A screenshot is served at a present that shows a real frame (never a made one).
	const uint8_t capture_taken =
		show_.kind != AdaptiveKind::Between && capture_requested_ ? capture_what_.load() : (uint8_t)0;
	params.capture = (capture_taken & kCaptureProcessed) != 0;
	params.capture_raw = (capture_taken & kCaptureRaw) != 0;
	const uint32_t pending = presenter_->repeatPending();
	const uint64_t present_start_ns = NowNs();
	const bool ok = presenter_->present(params);
	const uint64_t present_took_ns = NowNs() - present_start_ns;
	if (present_took_ns >= kSlowCallNs && log_)
		log_("Presenting a frame took " + std::to_string(present_took_ns / 1'000'000ull) +
		     " ms (the wait for the swap chain included).");
	takeScalingResults(params, ok);
	// The present's pickup time: when the moment it shows was picked up (the newest picture's own before the first new frame).
	const uint64_t pickup_ns = show_.kind == AdaptiveKind::Nothing ? last_pickup_ns_ : timeline_.pickupOf(show_.moment_ns);
	if (ok && display_timing) {
		// Matched with its screen time later; no end time: the catch-up's display rule does not watch Adaptive.
		const uint32_t count = presenter_->lastPresentCount();
		if (count) {
			presented_frames_[presented_frames_next_] = {count, pickup_ns, 0, false};
			presented_frames_next_ = (presented_frames_next_ + 1) % presented_frames_.size();
		}
	}
	// The moment shown, on the source's clock: a real frame's capture time or the moment between two (Real, Between), or the
	// newest picture's capture time (Nothing).
	if (ok && sync_watch_.load())
		noteSyncPresent(show_.kind == AdaptiveKind::Nothing ? last_capture_ns_ : show_.moment_ns);
	if (poll)
		pollDisplayed(display_timing);
	if (capture_taken)
		finishCapture(ok, capture_taken);
	double gpu_ms = 0.0;
	bool gpu_new_pair = false;
	const bool timed = ok && generator_timing_applied_ && presenter_->takeGeneratorTime(&gpu_ms, &gpu_new_pair);
	const uint64_t now = NowNs();
	{
		std::lock_guard<std::mutex> lock(stats_mutex_);
		if (ok)
			stats_.onAdaptivePresent(now, pickup_ns, made, new_picture, (uint64_t)timeline_.delayNs());
		// Not when the timing was switched off meanwhile: setGeneratorTiming(false) has forgotten the times already.
		if (timed && generator_timing_)
			stats_.onGeneratorTime(gpu_ms, gpu_new_pair);
		stats_.setAdaptiveFigures(timeline_.realFps(), (uint64_t)timeline_.delayNs(), timeline_.generating(),
					  timeline_.hitches());
		stats_.setAdaptiveTarget(fps, target.held);
	}
	if (ok && adaptive_recording_) {
		AdaptivePresentRecord r;
		r.present_ns = now;
		r.frame_ns = frame_ns;
		// A wake a little before its refresh (RefreshTime's allowance) was not late: 0.
		r.late_ms = (double)std::max<int64_t>(0, (int64_t)woke_ns - (int64_t)refresh_ns) / 1e6;
		r.kind = show_.kind;
		r.a = show_.a;
		r.b = show_.b;
		r.a_capture_ns = show_.a_capture_ns;
		r.b_capture_ns = show_.b_capture_ns;
		r.moment_ns = show_.moment_ns;
		r.t = show_.t;
		r.hitch = new_slot && show_.hitch;
		r.new_picture = new_picture;
		r.generating = show_.generating;
		r.delay_ms = (double)timeline_.delayNs() / 1e6;
		r.tag = tag;
		r.present_count = presenter_->lastPresentCount();
		r.pending = pending;
		std::lock_guard<std::mutex> lock(records_mutex_);
		if (records_.presents.empty())
			first_record_count_ = r.present_count;
		if (records_.presents.size() < kAdaptiveRecords)
			records_.presents.push_back(r);
	}
	if (ok && first_present_ns_ == 0)
		first_present_ns_ = now;
	// A failed present usually means the graphics device was reset or removed: rebuild.
	noteResult(ok, "Could not present the picture (the graphics device may have been reset).");
	if (ok)
		logged_error_.clear();
	return ok;
}

void OutputStage::takeScalingResults(const PresentParams &params, bool ok)
{
	if (!ok)
		return;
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

void OutputStage::takeRowProbes()
{
	RowProbe probe;
	while (presenter_->takeRowProbe(&probe)) {
		std::lock_guard<std::mutex> lock(records_mutex_);
		if (probe.tag & kProbeFrameTag) {
			const uint64_t id = probe.tag & ~kProbeFrameTag;
			for (auto it = records_.frames.rbegin(); it != records_.frames.rend(); ++it)
				if (it->id == id) {
					it->probe_x = probe.edge_x;
					break;
				}
		} else {
			for (auto it = records_.presents.rbegin(); it != records_.presents.rend(); ++it)
				if (it->tag == probe.tag) {
					it->probe_x = probe.edge_x;
					break;
				}
		}
	}
}

} // namespace yavcu
