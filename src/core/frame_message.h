// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>

namespace yavcu {

constexpr uint32_t kRingSlots = 4;

// One finished frame, published by the engine side for the output stage.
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
	virtual ~IFrameSource() = default;
	virtual bool pop(FrameMessage *message) = 0;
	// Win32 auto-reset event that is set after every published frame.
	virtual void *frameEvent() const = 0;
	// Calls fn with the current ring while the ring cannot be replaced.
	virtual void withRing(const std::function<void(const RingInfo &)> &fn) = 0;
};

} // namespace yavcu
