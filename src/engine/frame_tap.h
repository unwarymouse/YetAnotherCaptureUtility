// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include "core/frame_message.h"

namespace yavcu {

class FrameTap final : public IFrameSource {
public:
	FrameTap();
	~FrameTap() override;

	// IFrameSource (output thread)
	bool pop(FrameMessage *message) override;
	void *frameEvent() const override;
	void withRing(const std::function<void(const RingInfo &)> &fn) override;

	// Safe to read from any thread.
	uint64_t handoffs() const; // frames published so far
	// Frames picked up but not published: the queue was full or the GPU copy did not finish in time.
	uint64_t skipped() const;

	// Engine side. `source` is an obs_source_t*.
	void install();   // after obs_startup: registers the filter type and the render callback
	void uninstall(); // before obs_shutdown
	bool installed() const; // true only when the filter exists and the callbacks are registered
	void attachTo(void *source);
	void detach();

	struct Impl; // public only so the file-local libobs callbacks in frame_tap.cpp can name it

private:
	std::unique_ptr<Impl> d;
};

} // namespace yavcu
