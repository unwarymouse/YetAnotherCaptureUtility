// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>

namespace yavcu {

// Shared textures in the producer's ring. Up to kRingSlots - 2 of them may hold a frame whose GPU copy
// has not finished yet; those are never written until their frame is published.
constexpr uint32_t kRingSlots = 6;

// One finished frame, published by the engine side for the output stage.
//
// What a consumer may rely on:
// - A message is usable only when its ring_generation equals the current ring's generation (read in
//   IFrameSource::withRing) and the ring's handles are not null.
// - When a message is published, its slot holds exactly that frame's finished picture. The producer
//   then reuses the slot for a later frame: with a queue of 15 messages and 6 slots, only the newest
//   queued messages still name slots that hold their own frame. A consumer that takes the newest
//   message is safe; one that uses an older message must check that no newer message names the same
//   slot.
// - Messages arrive in serial order (serials rise strictly). Serials have gaps where frames were
//   picked up but skipped.
struct FrameMessage {
	uint32_t ring_generation = 0; // which ring the slot belongs to
	uint32_t slot = 0;            // index into the ring
	uint32_t width = 0;
	uint32_t height = 0;
	uint64_t serial = 0;        // counts frames picked up from the capture source
	uint64_t capture_ts_ns = 0; // the source's own timestamp (not a system clock)
	uint64_t pickup_ns = 0;     // NowNs() when the engine picked the frame up
};

// The ring of shared textures a FrameMessage refers to. The handles are NT
// shared handles of 8-bit BGRA Direct3D 11 textures and stay owned by the producer.
struct RingInfo {
	// 0 means "no ring yet". The generation rises whenever the ring is replaced or released, so a
	// FrameMessage is usable only when its ring_generation equals this generation and the handles
	// are not null.
	uint32_t generation = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	std::array<void *, kRingSlots> handles{};
};

// What the output stage needs from the frame producer.
class IFrameSource {
public:
	// Frame loss on the producer side, counted since the producer was created.
	struct SourceLoss {
		uint64_t skipped = 0;       // picked up but not published (queue full, pending overflow)
		uint64_t late = 0;          // published on a later tick (not lost)
		uint64_t upstream_gaps = 0; // lost before the tap saw them (estimated from timestamps)
		bool device_lost = false;   // the engine's graphics device was removed
	};

	virtual ~IFrameSource() = default;
	virtual bool pop(FrameMessage *message) = 0;
	// Win32 auto-reset event that is set after every published frame.
	virtual void *frameEvent() const = 0;
	// Calls fn with the current ring while the ring cannot be replaced.
	virtual void withRing(const std::function<void(const RingInfo &)> &fn) = 0;
	// Safe to call from any thread.
	virtual SourceLoss loss() const = 0;
};

} // namespace yavcu
