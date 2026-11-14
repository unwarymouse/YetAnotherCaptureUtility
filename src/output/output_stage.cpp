// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/output_stage.h"
#include <windows.h>
#include "core/clock.h"

namespace yavcu {

OutputStage::OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter)
	: source_(source), presenter_(std::move(presenter))
{
	wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

OutputStage::~OutputStage()
{
	stop();
	CloseHandle(static_cast<HANDLE>(wake_));
}

bool OutputStage::start(void *hwnd, std::string *error)
{
	if (running_)
		return true;
	hwnd_ = hwnd;
	if (!presenter_->init(hwnd, error))
		return false;
	opened_generation_ = 0;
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
	if (thread_.joinable())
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

StatsSnapshot OutputStage::stats() const
{
	std::lock_guard<std::mutex> lock(stats_mutex_);
	return stats_.snapshot(NowNs());
}

void OutputStage::run()
{
	HANDLE handles[2] = {static_cast<HANDLE>(source_.frameEvent()), static_cast<HANDLE>(wake_)};
	uint64_t last_recover_ns = 0;
	while (running_) {
		WaitForMultipleObjects(2, handles, FALSE, 100);
		if (!running_)
			break;

		bool draw = redraw_.exchange(false);
		if (const uint64_t size = pending_size_.exchange(0)) {
			presenter_->resize((uint32_t)(size >> 32), (uint32_t)size);
			draw = true;
		}

		// Take the newest frame; older ones that queued up are counted as dropped.
		FrameMessage message, newest;
		int popped = 0;
		while (source_.pop(&message)) {
			newest = message;
			++popped;
		}
		bool new_frame = false;
		if (popped) {
			if (popped > 1) {
				std::lock_guard<std::mutex> lock(stats_mutex_);
				stats_.onDropped((uint64_t)popped - 1);
			}
			if (newest.ring_generation != opened_generation_) {
				// The ring's handles are valid only inside withRing.
				source_.withRing([&](const RingInfo &ring) {
					std::string error;
					if (ring.generation && presenter_->openRing(ring, &error))
						opened_generation_ = ring.generation;
				});
			}
			if (newest.ring_generation == opened_generation_ && presenter_->acquire(newest.slot)) {
				new_frame = true;
				draw = true;
			}
		}

		if (!draw)
			continue;
		PresentParams params;
		params.keep_aspect = keep_aspect_;
		const bool ok = presenter_->present(params);
		const uint64_t now = NowNs();
		if (ok && new_frame) {
			std::lock_guard<std::mutex> lock(stats_mutex_);
			stats_.onPresent(newest.pickup_ns, now);
		}
		// A failed present usually means the graphics device was reset: rebuild, at most once a second.
		if (!ok && now - last_recover_ns > 1'000'000'000ull) {
			last_recover_ns = now;
			std::string error;
			if (presenter_->init(hwnd_, &error))
				opened_generation_ = 0;
		}
	}
}

} // namespace yavcu
