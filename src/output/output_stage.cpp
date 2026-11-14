// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/output_stage.h"
#include <windows.h>
#include "core/clock.h"

namespace yavcu {
namespace {

constexpr uint64_t kRebuildIntervalNs = 1'000'000'000ull; // at most one rebuild attempt a second

} // namespace

OutputStage::OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter)
	: source_(source), presenter_(std::move(presenter))
{
	wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr); // start() fails when this is null
}

OutputStage::~OutputStage()
{
	stop();
	if (wake_)
		CloseHandle(static_cast<HANDLE>(wake_));
}

bool OutputStage::start(void *hwnd, std::string *error)
{
	if (running_)
		return true;
	if (!wake_) {
		if (error)
			*error = "Could not create the output thread's wake-up event (Windows error " +
				 std::to_string(GetLastError()) + ").";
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
		return false;
	}
	opened_generation_ = 0;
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
	// The output thread's DXGI calls (swap chain creation, ResizeBuffers) may send a message to the
	// window, which belongs to this thread; a plain join would then wait forever. PeekMessageW
	// delivers the messages sent to this thread without removing posted ones.
	HANDLE thread = static_cast<HANDLE>(thread_.native_handle());
	for (;;) {
		MSG msg;
		PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
		if (MsgWaitForMultipleObjects(1, &thread, FALSE, INFINITE, QS_SENDMESSAGE) != WAIT_OBJECT_0 + 1)
			break; // the thread has ended (or the wait failed, and the join waits instead)
	}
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

void OutputStage::rebuild()
{
	rebuild_requested_ = true;
	SetEvent(static_cast<HANDLE>(wake_));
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
	while (running_) {
		if (WaitForMultipleObjects(2, handles, FALSE, 100) == WAIT_FAILED) {
			if (!wait_failure_logged && log_)
				log_("The output thread could not wait for frames (Windows error " +
				     std::to_string(GetLastError()) + ").");
			wait_failure_logged = true;
			Sleep(100); // poll instead of spinning
		}
		if (!running_)
			break;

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
				noteResult(ok, error.empty() ? std::string("Could not build the Direct3D 11 output again.")
							     : error);
				if (ok) {
					needs_rebuild = false;
					opened_generation_ = 0; // the new device opens the ring again
					draw = true;
				}
			}
		} else if (size) {
			if (!running_)
				break;
			const uint32_t width = (uint32_t)(size >> 32);
			const uint32_t height = (uint32_t)size;
			const bool ok = presenter_->resize(width, height);
			noteResult(ok, "Could not resize the picture to " + std::to_string(width) + "x" +
					       std::to_string(height) + ".");
			draw = true;
		}

		// Take the newest frame; older ones that queued up are counted as dropped. Every popped
		// frame is counted exactly once: presented, or dropped.
		FrameMessage message, newest;
		uint64_t popped = 0;
		while (source_.pop(&message)) {
			newest = message;
			++popped;
		}
		bool new_frame = false;
		if (popped) {
			if (popped > 1)
				addDropped(popped - 1);
			if (!needs_rebuild) {
				if (newest.ring_generation != opened_generation_)
					openCurrentRing();
				new_frame = newest.ring_generation == opened_generation_ &&
					    presenter_->acquire(newest.slot);
			}
			if (new_frame)
				draw = true;
			else
				addDropped(1);
		}

		if (!draw || needs_rebuild)
			continue;
		PresentParams params;
		params.keep_aspect = keep_aspect_;
		const bool ok = presenter_->present(params);
		const uint64_t now = NowNs();
		if (new_frame) {
			std::lock_guard<std::mutex> lock(stats_mutex_);
			if (ok)
				stats_.onPresent(newest.pickup_ns, now);
			else
				stats_.onDropped(1);
		}
		// A failed present usually means the graphics device was reset or removed: rebuild.
		noteResult(ok, "Could not present the picture (the graphics device may have been reset).");
		if (ok)
			logged_error_.clear();
		else
			needs_rebuild = true;
	}
}

} // namespace yavcu
