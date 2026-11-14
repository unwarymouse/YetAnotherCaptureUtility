// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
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
class OutputStage {
public:
	OutputStage(IFrameSource &source, std::unique_ptr<IPresenter> presenter);
	~OutputStage();

	bool start(void *hwnd, std::string *error);
	void stop();

	void resize(uint32_t width, uint32_t height); // new picture area in pixels
	void requestRedraw();
	void setKeepAspect(bool keep);

	StatsSnapshot stats() const;
	const char *apiName() const { return presenter_->apiName(); }
	IPresenter &presenter() { return *presenter_; } // direct calls only after stop()

private:
	void run();

	IFrameSource &source_;
	std::unique_ptr<IPresenter> presenter_;
	std::thread thread_;
	void *hwnd_ = nullptr;
	void *wake_ = nullptr; // auto-reset event: resize, redraw, stop
	std::atomic<bool> running_{false};
	std::atomic<bool> redraw_{false};
	std::atomic<bool> keep_aspect_{true};
	std::atomic<uint64_t> pending_size_{0}; // (width << 32) | height; 0 = none
	mutable std::mutex stats_mutex_;
	FrameStats stats_;
	uint32_t opened_generation_ = 0;
};

} // namespace yavcu
