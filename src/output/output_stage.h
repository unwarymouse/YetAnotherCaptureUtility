// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "core/frame_message.h"
#include "core/frame_stats.h"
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
	void rebuild(); // tears the presenter down and builds it again on the same window

	// The most recent failure text of init, openRing, resize or present; empty when the last of
	// these operations succeeded.
	std::string lastError() const;
	// Set before start(). Called on the output thread once per new failure text.
	void setLog(std::function<void(const std::string &)> log);

	StatsSnapshot stats() const;
	const char *apiName() const { return presenter_->apiName(); }
	IPresenter &presenter() { return *presenter_; } // direct calls only after stop()

private:
	void run();
	void openCurrentRing();
	void addDropped(uint64_t count);
	void noteResult(bool ok, const std::string &failure); // output thread

	IFrameSource &source_;
	std::unique_ptr<IPresenter> presenter_;
	std::thread thread_;
	void *hwnd_ = nullptr;
	void *wake_ = nullptr; // auto-reset event: resize, redraw, rebuild, stop
	std::atomic<bool> running_{false};
	std::atomic<bool> redraw_{false};
	std::atomic<bool> rebuild_requested_{false};
	std::atomic<bool> keep_aspect_{true};
	std::atomic<uint64_t> pending_size_{0}; // (width << 32) | height; 0 = none
	mutable std::mutex stats_mutex_;
	FrameStats stats_;
	mutable std::mutex error_mutex_;
	std::string last_error_; // under error_mutex_
	std::function<void(const std::string &)> log_; // set before start, then called on the output thread
	std::string logged_error_; // output thread: the last text passed to log_
	uint32_t opened_generation_ = 0; // output thread
};

} // namespace yavcu
