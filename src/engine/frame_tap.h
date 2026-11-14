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

	// IFrameSource (output thread; loss() from any thread)
	bool pop(FrameMessage *message) override;
	void *frameEvent() const override;
	void withRing(const std::function<void(const RingInfo &)> &fn) override;
	SourceLoss loss() const override;

	// Safe to read from any thread.
	uint64_t handoffs() const; // frames published so far
	// Frames picked up but not published: the queue had no room, or a newer frame displaced the
	// oldest frame whose GPU copy was still running.
	uint64_t skipped() const;
	uint64_t late() const;         // frames whose GPU copy finished late, published on a later tick
	uint64_t upstreamGaps() const; // frames libobs discarded before the tap saw them (estimated)
	bool deviceLost() const;       // the graphics device was removed; the tap no longer copies

	// Engine side. `source` is an obs_source_t*.
	void install();   // after obs_startup: registers the filter type and the render callback
	void uninstall(); // before obs_shutdown
	// True only when the frame event, the filter and the callbacks all exist.
	bool installed() const;
	void attachTo(void *source);
	void detach();

	// For the engine check only: the next `count` frames take the late path (their first completion
	// poll is treated as "not complete"), so the check can prove that a late copy is published on a
	// later tick instead of lost. Owner thread.
	void forceLateCopiesForCheck(uint32_t count);

	struct Impl; // public only so the file-local libobs callbacks in frame_tap.cpp can name it

private:
	std::unique_ptr<Impl> d;
};

} // namespace yavcu
