// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>

namespace yavcu {

// Shared textures in the producer's ring. Up to kRingSlots - 2 of them may hold a frame whose GPU copy
// has not finished yet; those are never written until their frame is published or dropped. The slot
// of the newest published message is never written either, so at least one slot is always free.
constexpr uint32_t kRingSlots = 6;

// One finished frame, published by the engine side for the output stage.
//
// What a consumer may rely on:
// - A message is usable only when its ring_generation equals the current ring's generation (read in
//   IFrameSource::withRing) and the ring's handles are not null.
// - When a message is published, its slot holds exactly that frame's finished picture, and the
//   producer does not write that slot again until a newer message has been published. After that
//   the slot may be reused by any later frame, even one whose message is not published yet, so
//   only the newest published message is sure to name a slot that still holds its own frame. A
//   consumer takes the newest message in the queue and drops the older ones.
// - Copy window: the slot of the newest published message is rewritten no earlier than the copy of
//   the sixth frame taken after that message's frame (and only once a newer message has been
//   published). The producer takes at most one frame per frame of the canvas (the engine's 120 Hz
//   tick; window and display capture, and a two-field deinterlacing mode while a second field is
//   due, take one at every frame of the canvas); with a source of asynchronous video and no
//   two-field mode, at most one per source frame. When the message's frame was late, up to three
//   of those six may already have been taken when it is published (at most four frames wait for
//   their copy, the late one among them), so the window can be as short as about two of those
//   intervals after the publish (about 17 ms at a frame of the canvas each); about five when the
//   frame was on time (about 42 ms). A consumer must copy the slot within that time of its pop, so
//   it copies right after the pop.
// - Messages arrive in serial order (serials rise strictly). Every gap in the serials is a frame
//   that was picked up but skipped or cancelled, and is counted in IFrameSource::SourceLoss, or,
//   for a source that draws itself (window and display capture), a frame of the canvas that had
//   not changed since the last message, which is not a loss (FrameTap::unchangedForCheck); with a
//   two-field deinterlacing mode (plan 26), likewise a pickup for a second field whose canvas had
//   not changed.
struct FrameMessage {
	uint32_t ring_generation = 0; // which ring the slot belongs to
	uint32_t slot = 0;            // index into the ring
	uint32_t width = 0;
	uint32_t height = 0;
	uint64_t serial = 0;        // counts frames picked up from the capture source
	uint64_t capture_ts_ns = 0; // the source's own timestamp (not a system clock)
	uint64_t pickup_ns = 0;     // NowNs() when the engine picked the frame up
	// The sync test (plan 10): this frame is the test's gray frame (FrameTap::armSyncMark); at most one per test.
	bool sync_mark = false;
	// Plan 26: this frame's second field is looked for, so the source's frames come as pairs of pictures (two_fields), and the
	// message is a second field, not a frame of the source (second_field). The output measures the source's interval from its
	// own frames, halved with two fields (OutputStage::captureIntervalNs).
	bool two_fields = false;
	bool second_field = false;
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
		// Picked up but not published: the queue was full, a newer frame displaced it while its copy
		// was late, or its GPU copy failed or never completed.
		uint64_t skipped = 0;
		uint64_t late = 0;      // published on a later tick (not lost)
		// Picked up but not published because their ring, source or device went away first (a canvas
		// change, a detach, a device release or loss; this includes frames picked up while the device
		// was lost and frames of a source picked up just before it was detached), or because no
		// device or ring existed to copy them into before a newer frame replaced them.
		uint64_t cancelled = 0;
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
