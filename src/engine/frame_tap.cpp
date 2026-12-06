// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/frame_tap.h"
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <obs.h>
#include <graphics/graphics.h>
#include "core/clock.h"
#include "core/gap_estimator.h"
#include "core/spsc_queue.h"
#include "core/sync_tone.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {
namespace {

using FrameQueue = SpscQueue<FrameMessage, 16>;

// At most this many frames wait for their GPU copy at once. With the slot of the newest published
// message also protected, at least two slots are always free to be written.
constexpr uint32_t kMaxPending = kRingSlots - 2;
// How long a new frame's copy is waited for before the frame becomes pending. The engine ticks every
// 8.3 ms (120 Hz), so a copy that misses this wait is published one tick later; before pending
// frames existed the tap spun up to 8 ms. Measured on this machine with the test pattern: with 2 ms,
// 1 to 10 of every 90 frames missed the wait in one series of runs; with 5 ms, no frame was late in
// ten runs (4,209 frames taken) and the longest on-time wait was 2.39 ms. How long the copies that
// missed 2 ms really took was not measured. 5 ms leaves 3 ms of the tick for the rest of libobs's
// work.
constexpr uint64_t kOnTimeWaitNs = 5'000'000ull;
// A pending copy still incomplete this long after it was issued will not complete: drop it.
constexpr uint64_t kNeverCompletedNs = 1'000'000'000ull;
constexpr uint64_t kLogIntervalNs = 1'000'000'000ull; // at most one line a second per kind
constexpr uint32_t kNoSlot = kRingSlots;
// Task 2b of plan 21: a source that draws itself (window and display capture) is taken at every frame of the canvas, 120 a
// second, most of them repeats; only a frame that differs from the last one handed on is published. A still window would then
// publish nothing and read as a lost signal (the output's presentedRecently allows 1 s), so a frame goes out anyway when none
// has for this long.
constexpr uint64_t kKeepAliveNs = 400'000'000ull;
// Plan 26, the final review's fix: the second field of a two-field mode is looked for only from the moment libobs shows it,
// because an animated video filter (a ReShade effect with timer, framecount or random, OBS's Scroll filter) makes the canvas
// differ at every frame of the canvas, and the first field would otherwise be handed on again as the second. That moment, read
// in libobs:
// - deinterlace_render (obs-source-deinterlace.c) sets frame2 when video_time >= frame2_ts, frame2_ts = deinterlace_frame_ts +
//   deinterlace_offset + deinterlace_half_duration - TWOX_TOLERANCE, TWOX_TOLERANCE being 1 ms (this constant).
// - The program's capture devices are unbuffered (buffering off, DshowSettings in engine.cpp) and so is the test pattern
//   (obs_source_set_async_unbuffered). For such a source every new frame is selected through the unbuffered branch of
//   ready_deinterlace_frames, which sets deinterlace_offset to 0; deinterlace_get_closest_frames then sets deinterlace_frame_ts to
//   the selected frame's time and deinterlace_offset to video_time minus it. So frame2_ts is the selection's canvas frame time plus
//   deinterlace_half_duration less 1 ms, whatever clock the frame's own time is on.
// - deinterlace_half_duration is half the time from the previous picture of the pair (prev_async_frame) to the frame, else from the
//   frame selected before: the interval pickup() computes, halved by the same integer division. (Two exceptions: when libobs keeps
//   the newer of two queued frames back, "don't skip ahead", it takes the interval from that newer frame, which for a steady source
//   is the same; and after a gap of 100 ms or more pickup() takes the learned interval, see there.)
// - The selection's canvas frame time: async_tick reads sys_time = obs->video.video_time and runs the filters, the tap's
//   TapFilterVideo among them, in the same call (filter_frame), during tick_sources. obs_graphics_thread_loop then renders the
//   canvas (output_frames: deinterlace_render, then OnMainRendered) with video_time unchanged, and only video_sleep moves it on,
//   by whole canvas intervals. So obs_get_video_frame_time() is the selection's time in pickup(), and in a later OnMainRendered
//   it is the time deinterlace_render compares on that canvas frame: one clock.
// The window therefore opens at the selection's time + interval / 2 - kFrame2ToleranceNs, libobs's own frame2_ts, and its first
// canvas frame is the first that shows the second field, at any source rate. A margin larger than libobs's 1 ms would open it a
// canvas frame early whenever one falls within (margin - 1 ms) before frame2_ts. On the 120 Hz canvas (ResetVideo in engine.cpp),
// canvas frames fall at the selection + k * 8.333 ms; with 1 ms the window opens at:
// - 29.97 fps (interval 33.367 ms): 15.683 ms, so k = 2 (16.667 ms, 0.98 ms later); k = 1 (8.333 ms) shows the first field.
// - 30 fps: 15.667 ms, so k = 2 (16.667 ms, 1 ms later).
// - 25 fps: 19 ms, so k = 3 (25 ms); k = 2 (16.667 ms) shows the first field.
// - 59.94 fps (16.683 ms): 7.342 ms, so k = 1 (8.333 ms), the only canvas frame with that frame's second field: libobs selects the
//   next frame no earlier than the selection + interval - 1 ms (the hold at the top of deinterlace_get_closest_frames), 15.683 ms,
//   so k = 2.
// - 50 fps: 9 ms, so k = 2 (16.667 ms); with a 3 ms margin it would open at 7 ms and take k = 1 (8.333 ms), the first field.
// The window closes a frame interval after it opens (half an interval after libobs's earliest next selection), so a stalled source
// whose two fields are equal no longer costs a copy and a comparison at every canvas frame.
constexpr uint64_t kFrame2ToleranceNs = 1'000'000ull;

// The comparison of a new frame with the last one handed on (Task 2b), on the graphics card: one thread per pixel writes 1
// when its two pixels differ. Both textures are the ring's (8-bit BGRA, the same size), so equal pictures are equal bit for
// bit; a load outside the picture gives 0 for both.
const char kCompareShader[] = R"(
Texture2D<float4> current : register(t0);
Texture2D<float4> previous : register(t1);
RWByteAddressBuffer changed : register(u0);

[numthreads(8, 8, 1)]
void cs_changed(uint3 id : SV_DispatchThreadID)
{
	if (any(current.Load(int3(id.xy, 0)) != previous.Load(int3(id.xy, 0))))
		changed.Store(0, 1u);
}
)";

enum class SkipReason { QueueFull, Displaced, CopyFailed, NeverCompleted };

} // namespace

struct FrameTap::Impl {
	// A frame whose GPU copy into its ring slot was issued but not yet seen complete. Every value is
	// that frame's own, not a later frame's.
	struct Pending {
		uint32_t slot = 0;
		uint32_t generation = 0;
		uint32_t width = 0;
		uint32_t height = 0;
		uint64_t serial = 0;
		uint64_t capture_ts = 0;
		uint64_t pickup_ns = 0;
		uint64_t issued_ns = 0;   // when the copy was issued
		uint64_t issued_tick = 0; // the rendered callback that issued it
		bool forced = false;      // the engine check's seam (see forceLateCopiesForCheck)
		bool sync_mark = false;   // the slot holds the sync test's gray frame
		// A frame of a source that draws itself, compared with the last frame handed on (Task 2b): published only when the
		// comparison, issued with its copy and done with its query, found a difference; otherwise dropped as unchanged.
		bool compare = false;
		bool field = false; // plan 26: a second field (published at its own time)
		bool two_fields = false; // plan 26: this frame's second field is looked for (FrameMessage::two_fields)
	};

	// What happened to the frames of one source, from attach to detach (and to uninstall). Written
	// to the log once, at the end of the source's run, so the next decision about the on-time wait
	// has data.
	struct Totals {
		uint64_t taken = 0;     // copies issued
		uint64_t on_time = 0;   // published in the tick that issued the copy
		uint64_t late_one = 0;  // published one tick later
		uint64_t late_more = 0; // published two or more ticks later
		uint64_t skipped = 0;
		uint64_t cancelled = 0;
		uint64_t unchanged = 0; // a source that draws itself: not published, the canvas had not changed (Task 2b)
		uint64_t compare_dropped = 0; // a source that draws itself: compared, dropped before the result was read
		uint64_t max_wait_ns = 0;            // the longest on-time wait
		std::array<uint64_t, 5> wait_ms{};   // on-time waits: under 1 ms, 1-2, 2-3, 3-4, 4 or more
	};

	// Graphics thread only. TapFilterVideo and OnMainRendered both run on libobs's graphics thread,
	// but only OnMainRendered (and the device loss callbacks) run inside the graphics context:
	// libobs ticks the sources, and so calls the filter, after leaving the context
	// (obs_graphics_thread_loop in obs-video.c). detach and uninstall touch this state only between
	// obs_enter_graphics and obs_leave_graphics, which excludes OnMainRendered and the loss
	// callbacks. TapFilterVideo is excluded by its removal instead: obs_source_filter_remove erases
	// the filter under the source's filter mutex, which filter_async_video holds around every call,
	// so once it returns TapFilterVideo is neither running nor called again for that source, and
	// detach removes it before its graphics section (uninstall detaches first). The members
	// TapFilterVideo writes (the pickup and gap fields below) are not touched by detach or uninstall.
	// A source that draws itself (plan 21: window and display capture) has no frames of its own and
	// takes no filter: OnMainRendered makes its pickups itself, one per frame of the canvas, while
	// sync_source says such a source is attached in the current epoch (Task 2b).
	uint64_t seen_serial = 0;  // frames picked up from the source
	uint64_t sent_serial = 0;  // the last pickup handled by the rendered callback (copied or not)
	uint64_t capture_ts = 0;   // of the last pickup
	uint64_t pickup_ns = 0;    // of the last pickup
	uint32_t pickup_epoch = 0; // the source epoch the last pickup was made in
	uint32_t gap_epoch = 0;    // the source epoch the gap estimate belongs to
	GapEstimator gaps;         // upstream gap estimate (TapFilterVideo)
	uint64_t tick = 0;         // counts rendered callbacks
	uint64_t sync_pickup_time = 0; // the canvas frame time of the last pickup of a source that draws itself
	// When a frame was last handed on, or issued so that it surely will be (it is not compared): the keep-alive's clock.
	uint64_t last_out_ns = 0;
	// A pending frame left without being handed on (displaced, a failed or never completed copy): later frames compared with
	// it would read as unchanged although the picture they show was never handed on, so the next frame goes uncompared.
	bool pending_lost = false;
	// Plan 26, two-field modes (decisions 3 and 4 of the plan). previous_picture_ts: the time of the frame libobs passed as the
	// previous picture of a pair in this tick (TapFilterVideo), 0 when none; source_frame_ts: the last source frame picked up;
	// field_ts: when the last source frame's second field is shown, 0 when none is due; field_epoch: the epoch it belongs to;
	// field_open_ns and field_close_ns: the canvas frame times (obs_get_video_frame_time) from which and before which the canvas
	// is taken for it (see kFrame2ToleranceNs); two_fields_seen: two_fields as the last source frame's pickup saw it;
	// field_pickup: the pickup not yet handled is a second field's.
	uint64_t previous_picture_ts = 0;
	uint64_t source_frame_ts = 0;
	uint64_t field_ts = 0;
	uint64_t field_open_ns = 0;
	uint64_t field_close_ns = 0;
	uint32_t field_epoch = 0;
	bool two_fields_seen = false;
	bool field_pickup = false;

	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	std::array<ComPtr<ID3D11Query>, kRingSlots> queries; // one copy-completion query per slot
	std::array<ComPtr<ID3D11Texture2D>, kRingSlots> textures;
	// The sync test (plan 10). sync_active is true from armSyncMark until the beep and the frame are both done (or a
	// cancel): the filters look at the rest only then. The rest is under sync_mutex (the sound filter's thread, the graphics
	// thread and the caller of armSyncMark).
	std::atomic<bool> sync_active{false};
	mutable std::mutex sync_mutex;
	bool sync_armed = false; // waiting for the first sound packet
	bool sync_audio_info_logged = false; // obs_get_audio_info failure was logged for this mark
	FrameTap::SyncMark sync; // the current or last mark
	// Graphics thread only: the serial of the pickup that is the gray frame (0: none). Set by TapFilterVideo, used and
	// cleared by OnMainRendered.
	uint64_t sync_serial = 0;
	std::array<ComPtr<ID3D11RenderTargetView>, kRingSlots> slot_views; // made when a slot is first cleared
	// The comparison (Task 2b), made the first time a frame is compared. Its result for the frame in slot i is copied into
	// compare_staging[i] before that slot's copy query ends, so a complete query means a readable result.
	std::array<ComPtr<ID3D11ShaderResourceView>, kRingSlots> slot_inputs; // made when a slot is first compared
	ComPtr<ID3D11ComputeShader> compare_shader;
	ComPtr<ID3D11Buffer> compare_result;
	ComPtr<ID3D11UnorderedAccessView> compare_result_view;
	std::array<ComPtr<ID3D11Buffer>, kRingSlots> compare_staging;
	bool compare_failed = false; // could not be made on this device (logged once): see ensureCompare
	uint32_t next_slot = 0;
	std::array<Pending, kMaxPending> pending; // oldest first, from pending_first
	uint32_t pending_first = 0;
	uint32_t pending_count = 0;
	std::array<bool, kRingSlots> slot_pending{}; // a pending slot is never written
	uint32_t protected_slot = kNoSlot;           // the newest published message's slot, never written
	Totals totals;
	// Rate limits for the log, graphics thread only.
	uint64_t skip_log_ns = 0; // when the last "skipped" warning was written
	uint64_t skipped_full_unlogged = 0;
	uint64_t skipped_displaced_unlogged = 0;
	uint64_t skipped_failed_unlogged = 0;
	uint64_t skipped_never_unlogged = 0;
	uint64_t compare_dropped_unlogged = 0; // see countCompareDropped; written with the skips
	uint64_t late_log_ns = 0; // when the last "late" line was written
	uint64_t late_unlogged = 0;
	uint64_t late_max_ns = 0; // the largest lateness since that line
	uint32_t failed_ring_width = 0; // the size whose ring creation failed and was logged
	uint32_t failed_ring_height = 0;
	uint64_t query_error_log_ns = 0; // when the last query creation error was written

	// Shared with the output thread (pop, frameEvent, withRing, loss).
	std::mutex ring_mutex; // the graphics thread replaces or closes the ring only while holding it
	RingInfo ring;         // written under ring_mutex; the graphics thread also reads it without
	                       // the lock, which is safe because only that thread (or uninstall, inside
	                       // the graphics context, through releaseDevice) ever writes it
	FrameQueue queue;      // the graphics thread is the only producer, the output thread the consumer
	HANDLE event = nullptr; // created before install, closed in the destructor
	// The preview's consumer (plan 13). The graphics thread pushes into it only while on; the preview's output thread pops.
	struct PreviewSource final : IFrameSource {
		Impl *tap = nullptr;
		FrameQueue queue;
		HANDLE event = nullptr;
		std::atomic<bool> on{false};
		std::atomic<uint64_t> skipped{0};
		// Takes the newest message the queue holds and drops the older ones. The message is returned only while it is still the
		// newest one the tap has published: only then does its slot still hold its own frame, so a consumer that was late (or
		// left messages from an earlier subscription) never gets a slot the tap may be rewriting. Every message dropped or
		// refused here is counted in skipped, like the ones the tap could not push.
		bool pop(FrameMessage *message) override
		{
			FrameMessage newest;
			if (!queue.pop(newest))
				return false;
			FrameMessage next;
			uint64_t dropped = 0;
			while (queue.pop(next)) {
				++dropped;
				newest = next;
			}
			const bool current = newest.serial == tap->newest_serial.load(std::memory_order_acquire);
			if (dropped || !current)
				skipped += dropped + (current ? 0 : 1);
			if (!current)
				return false;
			*message = newest;
			return true;
		}
		void *frameEvent() const override { return event; }
		void withRing(const std::function<void(const RingInfo &)> &fn) override;
		SourceLoss loss() const override;
	} preview;
	// Counters: written by the graphics thread, read from any thread. Each is an independent count,
	// so relaxed atomics are enough.
	std::atomic<uint64_t> handoffs{0};
	std::atomic<uint64_t> newest_serial{0}; // the serial of the newest published message (the preview's pop checks it)
	std::atomic<uint64_t> skipped{0};
	std::atomic<uint64_t> late{0};
	std::atomic<uint64_t> cancelled{0};
	std::atomic<uint64_t> unchanged{0}; // see unchangedForCheck
	std::atomic<uint64_t> second_fields{0}; // see secondFieldsForCheck
	std::atomic<uint64_t> previous_pictures{0}; // see previousPicturesForCheck
	std::atomic<uint64_t> compare_dropped{0}; // see compareDroppedForCheck
	// Plan 27: the attached source's video timing as libobs's own (sourceTimingAdjust), from its newest selected frame; unknown before
	// the first frame after attachTo or detach.
	std::atomic<int64_t> timing_adjust{0};
	std::atomic<bool> timing_known{false};
	std::atomic<uint64_t> taken{0};           // copies issued (takenForCheck)
	// The skipped frames by reason (skipReasonsForCheck); they add up to skipped.
	std::atomic<uint64_t> skipped_full{0};
	std::atomic<uint64_t> skipped_displaced{0};
	std::atomic<uint64_t> skipped_failed{0};
	std::atomic<uint64_t> skipped_never{0};
	std::atomic<uint64_t> upstream_gaps{0};
	std::atomic<uint32_t> pending_now{0}; // a copy of pending_count for pendingForCheck
	std::atomic<bool> device_lost{false};

	// Written by the owner thread, read by the graphics thread.
	// detach increments epoch after removing the filter. TapFilterVideo stamps each pickup with the
	// epoch it reads, and OnMainRendered discards a pickup whose epoch is not the current one (and
	// counts it as cancelled; detach itself cancels the pending entries, inside the graphics context).
	// The filter of the old source cannot run after obs_source_filter_remove returns, and a new
	// source's filter is added only after the increment (same thread, and the release/acquire pair
	// orders it), so a pickup stamped with the current epoch is always of the current source. This
	// needs no new lock on the graphics thread's path.
	std::atomic<uint32_t> epoch{0};
	std::atomic<uint32_t> force_late{0}; // see forceLateCopiesForCheck
	// Task 2b: the epoch plus one while a source that draws itself is attached, 0 otherwise. attachTo stores it after detach's
	// increment and detach clears it before the next one, so OnMainRendered makes a pickup only when it equals the epoch it read
	// plus one, and stamps the pickup with that epoch: a pickup it made for a source detached meanwhile is discarded on the next
	// tick (see epoch above).
	std::atomic<uint64_t> sync_source{0};
	// Plan 26: setTwoFields. Written by the owner thread, read by the graphics thread.
	std::atomic<bool> two_fields{false};
	// The comparison's compiled shader (Task 2b): compiled by the owner thread (compileCompare) at the first attach of a source
	// that draws itself, before sync_source is stored, or at the first setTwoFields(true), before two_fields is stored (plan 26),
	// and never changed after; the graphics thread reads it only after seeing one of those stores.
	ComPtr<ID3DBlob> compare_code;
	bool compare_compile_tried = false; // owner thread

	// Owner thread.
	obs_source_t *filter = nullptr;       // on a source of asynchronous video
	obs_source_t *audio_filter = nullptr; // the sync test's beep (plan 10), on a source with sound only
	obs_source_t *attached = nullptr;       // the source of asynchronous video the filter is on
	obs_source_t *audio_attached = nullptr; // the source the beep is on (plan 21: it may differ from the video source)
	bool installed = false;

	Impl() { preview.tap = this; }

	Pending &pendingAt(uint32_t i) { return pending[(pending_first + i) % kMaxPending]; }

	// The comparison's shader (Task 2b of plan 21), compiled once by the owner thread before the store that lets the graphics
	// thread use it (sync_source, or two_fields for plan 26).
	void compileCompare()
	{
		if (compare_compile_tried)
			return;
		compare_compile_tried = true;
		ComPtr<ID3DBlob> errors;
		const HRESULT hr = D3DCompile(kCompareShader, sizeof(kCompareShader) - 1, "yavcu_frame_compare", nullptr, nullptr, "cs_changed",
					      "cs_5_0", 0, 0, &compare_code, &errors);
		if (FAILED(hr)) {
			compare_code.Reset();
			blog(LOG_ERROR,
			     "YAVCU frame tap: could not compile the comparison of frames (0x%08lX)%s%s; window and display capture hand on "
			     "every frame of the canvas, and a two-field deinterlacing mode hands on no second fields (one picture per source "
			     "frame)",
			     (unsigned long)hr, errors ? ": " : "", errors ? static_cast<const char *>(errors->GetBufferPointer()) : "");
		}
	}

	// Graphics thread, inside the graphics context: fills the slot with the sync test's gray. False when its view cannot be
	// made (the caller copies the canvas instead and the frame is not marked).
	bool clearSlotGray(uint32_t slot)
	{
		if (!slot_views[slot] && FAILED(device->CreateRenderTargetView(textures[slot].Get(), nullptr, &slot_views[slot])))
			return false;
		const float gray[4] = {48.0f / 255.0f, 48.0f / 255.0f, 48.0f / 255.0f, 1.0f};
		context->ClearRenderTargetView(slot_views[slot].Get(), gray);
		return true;
	}

	void appendPending(const Pending &entry)
	{
		pendingAt(pending_count) = entry; // behind any older pending frame
		++pending_count;
		slot_pending[entry.slot] = true;
		pending_now.store(pending_count, std::memory_order_relaxed);
	}

	void dropOldestPending()
	{
		slot_pending[pendingAt(0).slot] = false;
		pending_first = (pending_first + 1) % kMaxPending;
		--pending_count;
		pending_now.store(pending_count, std::memory_order_relaxed);
	}

	// Drops every frame still waiting for its copy, unpublished: its ring, device or source is gone.
	// Counted as cancelled, not skipped: the picture it belongs to is no longer shown anyway. Returns
	// the number dropped; the caller logs it (see logCancelled), outside the ring mutex.
	uint32_t cancelPending()
	{
		const uint32_t count = pending_count;
		while (pending_count)
			dropOldestPending();
		cancelled += count;
		totals.cancelled += count;
		return count;
	}

	// Graphics thread. Marks every pickup not yet handled as handled without copying it, and counts
	// it as cancelled, so that its serial gap is counted: its source has been detached, or the device
	// is lost. A pickup of a detached source is left out of the totals, which belong to the source
	// run they were written for (detach may already have written them).
	void cancelPickups(bool in_totals)
	{
		const uint64_t count = seen_serial - sent_serial;
		sent_serial = seen_serial;
		field_pickup = false; // plan 26: a second field's pickup among them is gone too
		cancelled += count;
		if (in_totals)
			totals.cancelled += count;
	}

	static void logCancelled(uint32_t count, const char *why)
	{
		if (count)
			blog(LOG_INFO, "YAVCU frame tap: %u frame(s) waiting for their GPU copy were cancelled: %s", count,
			     why);
	}

	// The caller holds ring_mutex, on the graphics thread or inside the graphics context. Returns the
	// number of pending frames cancelled, for the caller to log after unlocking.
	uint32_t closeRing()
	{
		const uint32_t count = cancelPending();
		bool had_textures = false;
		for (uint32_t i = 0; i < kRingSlots; ++i) {
			had_textures = had_textures || textures[i] != nullptr || ring.handles[i] != nullptr;
			if (ring.handles[i])
				CloseHandle(static_cast<HANDLE>(ring.handles[i]));
			ring.handles[i] = nullptr;
			slot_views[i].Reset();
			slot_inputs[i].Reset();
			textures[i].Reset();
		}
		ring.width = 0;
		ring.height = 0;
		protected_slot = kNoSlot;
		// A queued message of the closed ring must no longer match the current generation.
		if (had_textures)
			++ring.generation;
		return count;
	}

	// Writes the skips the rate limit held back (a warning) and the compared frames dropped meanwhile (an information line, as
	// they are most likely repeats, not losses).
	void logSkips(uint64_t now)
	{
		const uint64_t skips =
			skipped_full_unlogged + skipped_displaced_unlogged + skipped_failed_unlogged + skipped_never_unlogged;
		if (skips)
			blog(LOG_WARNING,
			     "YAVCU frame tap: %llu frame(s) not published since the last warning: %llu because the queue had no "
			     "room, %llu displaced by a newer frame while their GPU copy was late, %llu because the GPU copy failed, "
			     "%llu because the GPU copy never completed",
			     (unsigned long long)skips, (unsigned long long)skipped_full_unlogged,
			     (unsigned long long)skipped_displaced_unlogged, (unsigned long long)skipped_failed_unlogged,
			     (unsigned long long)skipped_never_unlogged);
		if (compare_dropped_unlogged)
			blog(LOG_INFO,
			     "YAVCU frame tap: %llu compared frame(s) of a source that draws itself dropped since the last line before "
			     "their comparison was read (displaced by a newer frame, or the GPU copy never completed); most likely "
			     "repeats, so not counted as skipped",
			     (unsigned long long)compare_dropped_unlogged);
		skip_log_ns = now;
		skipped_full_unlogged = 0;
		skipped_displaced_unlogged = 0;
		skipped_failed_unlogged = 0;
		skipped_never_unlogged = 0;
		compare_dropped_unlogged = 0;
	}

	bool hasUnloggedSkips() const
	{
		return skipped_full_unlogged + skipped_displaced_unlogged + skipped_failed_unlogged + skipped_never_unlogged +
			       compare_dropped_unlogged !=
		       0;
	}

	// Counts a frame that was picked up but not published, and writes at most one warning a second.
	void countSkip(SkipReason reason)
	{
		++skipped;
		++totals.skipped;
		switch (reason) {
		case SkipReason::QueueFull:
			++skipped_full;
			++skipped_full_unlogged;
			break;
		case SkipReason::Displaced:
			++skipped_displaced;
			++skipped_displaced_unlogged;
			break;
		case SkipReason::CopyFailed:
			++skipped_failed;
			++skipped_failed_unlogged;
			break;
		case SkipReason::NeverCompleted:
			++skipped_never;
			++skipped_never_unlogged;
			break;
		}
		const uint64_t now = NowNs();
		if (skip_log_ns == 0 || now - skip_log_ns >= kLogIntervalNs)
			logSkips(now);
	}

	// A compared frame of a source that draws itself (Task 2b) dropped before its comparison was read: displaced by a newer frame
	// while its copy was late, or its copy never completed. Such a source makes a frame at each frame of the canvas, so the frame
	// was most likely a repeat of the last one handed on: counted on its own (compareDroppedForCheck), not as skipped, and logged
	// with the skips under the same rate limit.
	void countCompareDropped()
	{
		++compare_dropped;
		++totals.compare_dropped;
		++compare_dropped_unlogged;
		const uint64_t now = NowNs();
		if (skip_log_ns == 0 || now - skip_log_ns >= kLogIntervalNs)
			logSkips(now);
	}

	void logLate(uint64_t now)
	{
		blog(LOG_INFO, "YAVCU frame tap: %llu frame(s) published late since the last line, the most late by %.1f ms",
		     (unsigned long long)late_unlogged, (double)late_max_ns / 1e6);
		late_log_ns = now;
		late_unlogged = 0;
		late_max_ns = 0;
	}

	void noteLate(uint64_t lateness_ns, uint64_t now)
	{
		++late;
		++late_unlogged;
		if (lateness_ns > late_max_ns)
			late_max_ns = lateness_ns;
		if (late_log_ns == 0 || now - late_log_ns >= kLogIntervalNs)
			logLate(now);
	}

	void logTotals()
	{
		const Totals &t = totals;
		blog(LOG_INFO,
		     "YAVCU frame tap totals for this source: %llu frame(s) taken, %llu published on time, %llu late by one "
		     "tick, %llu late by more, %llu skipped, %llu cancelled; longest on-time wait %.2f ms; on-time waits: "
		     "%llu under 1 ms, %llu 1-2 ms, %llu 2-3 ms, %llu 3-4 ms, %llu 4-5 ms",
		     (unsigned long long)t.taken, (unsigned long long)t.on_time, (unsigned long long)t.late_one,
		     (unsigned long long)t.late_more, (unsigned long long)t.skipped, (unsigned long long)t.cancelled,
		     (double)t.max_wait_ns / 1e6, (unsigned long long)t.wait_ms[0], (unsigned long long)t.wait_ms[1],
		     (unsigned long long)t.wait_ms[2], (unsigned long long)t.wait_ms[3], (unsigned long long)t.wait_ms[4]);
		if (t.unchanged || t.compare_dropped)
			blog(LOG_INFO,
			     "YAVCU frame tap totals for this source: %llu of the frames taken were unchanged and not handed on, %llu "
			     "compared frame(s) were dropped before their comparison was read",
			     (unsigned long long)t.unchanged, (unsigned long long)t.compare_dropped);
		totals = Totals{};
	}

	// Writes the counts the rate limits held back and the totals of the source's run. Called inside
	// the graphics context: at detach (the end of a source's run) and at uninstall.
	void flushLogs()
	{
		const uint64_t now = NowNs();
		if (hasUnloggedSkips())
			logSkips(now);
		if (late_unlogged)
			logLate(now);
		if (totals.taken || totals.skipped || totals.cancelled)
			logTotals();
	}

	// Stops all copying and waiting for good: libobs rebuilds its device only from a display's
	// present, and this program creates no libobs display. The ring is closed, so the consumer sees a
	// new generation without handles and stops using the old textures.
	void onDeviceLost()
	{
		if (device_lost.exchange(true))
			return;
		const HRESULT reason = device ? device->GetDeviceRemovedReason() : E_FAIL;
		blog(LOG_ERROR,
		     "YAVCU frame tap: the graphics device was removed (reason 0x%08lX); no more frames are handed off",
		     (unsigned long)reason);
		uint32_t count = 0;
		{
			std::lock_guard<std::mutex> lock(ring_mutex);
			count = closeRing();
		}
		logCancelled(count, "the graphics device was removed");
	}

	void releaseDevice() // graphics context held, or libobs is shutting the device down
	{
		uint32_t count = 0;
		{
			std::lock_guard<std::mutex> lock(ring_mutex);
			count = closeRing();
		}
		logCancelled(count, "the graphics device was released");
		for (ComPtr<ID3D11Query> &query : queries)
			query.Reset();
		for (ComPtr<ID3D11Buffer> &staging : compare_staging)
			staging.Reset();
		compare_result_view.Reset();
		compare_result.Reset();
		compare_shader.Reset();
		compare_failed = false; // a new device may make them
		context.Reset();
		device.Reset();
	}

	// Graphics thread, inside the graphics context: the comparison's shader and buffers (Task 2b). False when they cannot be
	// made (logged once per device); the caller then hands a frame of a source that draws itself on uncompared, as before the
	// comparison existed, and takes no second field of a two-field mode (plan 26).
	bool ensureCompare()
	{
		if (compare_shader)
			return true;
		if (compare_failed)
			return false;
		HRESULT hr = compare_code ? device->CreateComputeShader(compare_code->GetBufferPointer(), compare_code->GetBufferSize(),
									nullptr, &compare_shader)
					  : E_FAIL;
		D3D11_BUFFER_DESC rd = {};
		rd.ByteWidth = 16;
		rd.Usage = D3D11_USAGE_DEFAULT;
		rd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
		rd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
		if (SUCCEEDED(hr))
			hr = device->CreateBuffer(&rd, nullptr, &compare_result);
		D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
		uav.Format = DXGI_FORMAT_R32_TYPELESS;
		uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
		uav.Buffer.FirstElement = 0;
		uav.Buffer.NumElements = 4;
		uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
		if (SUCCEEDED(hr))
			hr = device->CreateUnorderedAccessView(compare_result.Get(), &uav, &compare_result_view);
		D3D11_BUFFER_DESC sd = {};
		sd.ByteWidth = 16;
		sd.Usage = D3D11_USAGE_STAGING;
		sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		for (ComPtr<ID3D11Buffer> &staging : compare_staging)
			if (SUCCEEDED(hr))
				hr = device->CreateBuffer(&sd, nullptr, &staging);
		if (SUCCEEDED(hr))
			return true;
		blog(LOG_ERROR,
		     "YAVCU frame tap: could not make the comparison of frames (0x%08lX); window and display capture hand on every frame "
		     "of the canvas, and a two-field deinterlacing mode hands on no second fields (one picture per source frame)",
		     (unsigned long)hr);
		for (ComPtr<ID3D11Buffer> &staging : compare_staging)
			staging.Reset();
		compare_result_view.Reset();
		compare_result.Reset();
		compare_shader.Reset();
		compare_failed = true;
		return false;
	}

	// Graphics thread, inside the graphics context: issues the comparison of the frame just copied into `slot` with the frame
	// in `reference` (Task 2b), and the copy of its result into compare_staging[slot]. The caller ends the slot's copy query
	// after this, so the result is ready when the query is complete. Commands on one context run in order, so the comparison
	// reads the slot after its copy, and a later copy into `reference` (once it is free) after the comparison. libobs's
	// Direct3D 11 renderer never uses the compute stage, so binding it here leaves no state libobs relies on; the bindings are
	// cleared afterwards anyway. Nothing waits here, and only 16 bytes are ever read back. False: not issued (the frame is
	// then handed on uncompared).
	bool issueCompare(uint32_t slot, uint32_t reference)
	{
		if (!ensureCompare())
			return false;
		for (const uint32_t i : {slot, reference})
			if (!slot_inputs[i] && FAILED(device->CreateShaderResourceView(textures[i].Get(), nullptr, &slot_inputs[i])))
				return false;
		const UINT zero[4] = {0, 0, 0, 0};
		context->ClearUnorderedAccessViewUint(compare_result_view.Get(), zero);
		ID3D11ShaderResourceView *inputs[2] = {slot_inputs[slot].Get(), slot_inputs[reference].Get()};
		context->CSSetShader(compare_shader.Get(), nullptr, 0);
		context->CSSetShaderResources(0, 2, inputs);
		context->CSSetUnorderedAccessViews(0, 1, compare_result_view.GetAddressOf(), nullptr);
		context->Dispatch((ring.width + 7) / 8, (ring.height + 7) / 8, 1);
		ID3D11ShaderResourceView *no_inputs[2] = {};
		ID3D11UnorderedAccessView *no_output = nullptr;
		context->CSSetShaderResources(0, 2, no_inputs);
		context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
		context->CSSetShader(nullptr, nullptr, 0);
		context->CopyResource(compare_staging[slot].Get(), compare_result.Get());
		return true;
	}

	enum class Compared { Changed, Unchanged, NotReady };

	// The comparison's result for the frame in `slot`, read once its copy query is complete (so the result is too; the read
	// never waits). A result that cannot be read counts as changed: the frame is handed on rather than lost.
	Compared readCompare(uint32_t slot)
	{
		D3D11_MAPPED_SUBRESOURCE mapped = {};
		const HRESULT hr = context->Map(compare_staging[slot].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
		if (hr == DXGI_ERROR_WAS_STILL_DRAWING)
			return Compared::NotReady;
		if (FAILED(hr))
			return Compared::Changed;
		const uint32_t changed = *static_cast<const uint32_t *>(mapped.pData);
		context->Unmap(compare_staging[slot].Get(), 0);
		return changed ? Compared::Changed : Compared::Unchanged;
	}

	bool ensureDevice()
	{
		if (device)
			return true;
		ID3D11Device *raw = static_cast<ID3D11Device *>(gs_get_device_obj());
		if (!raw)
			return false;
		ComPtr<ID3D11DeviceContext> immediate;
		std::array<ComPtr<ID3D11Query>, kRingSlots> event_queries;
		raw->GetImmediateContext(&immediate);
		D3D11_QUERY_DESC qd = {D3D11_QUERY_EVENT, 0};
		for (ComPtr<ID3D11Query> &query : event_queries) {
			if (FAILED(raw->CreateQuery(&qd, &query))) {
				// Retried on every frame: log at most once a second.
				const uint64_t now = NowNs();
				if (query_error_log_ns == 0 || now - query_error_log_ns >= kLogIntervalNs) {
					blog(LOG_ERROR, "YAVCU frame tap: could not create the copy queries");
					query_error_log_ns = now;
				}
				return false;
			}
		}
		query_error_log_ns = 0;
		device = raw;
		context = immediate;
		queries = event_queries;
		return true;
	}

	bool ensureRing(uint32_t width, uint32_t height)
	{
		if (textures[0] && ring.width == width && ring.height == height)
			return true;
		uint32_t cancelled_count = 0;
		bool created = true;
		uint32_t failed_texture = kRingSlots; // the texture to report after unlocking, if any
		{
			std::lock_guard<std::mutex> lock(ring_mutex);
			cancelled_count = closeRing();
			D3D11_TEXTURE2D_DESC td = {};
			td.Width = width;
			td.Height = height;
			td.MipLevels = 1;
			td.ArraySize = 1;
			td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			td.SampleDesc.Count = 1;
			td.Usage = D3D11_USAGE_DEFAULT;
			td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
			td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED;
			for (uint32_t i = 0; i < kRingSlots && created; ++i) {
				ComPtr<IDXGIResource1> resource;
				HANDLE handle = nullptr;
				if (FAILED(device->CreateTexture2D(&td, nullptr, &textures[i])) ||
				    FAILED(textures[i].As(&resource)) ||
				    FAILED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr,
									&handle))) {
					// Retried on every frame: log once per failing size, after unlocking.
					if (failed_ring_width != width || failed_ring_height != height) {
						failed_texture = i;
						failed_ring_width = width;
						failed_ring_height = height;
					}
					closeRing(); // nothing is pending any more
					created = false;
				} else {
					ring.handles[i] = handle;
				}
			}
			if (created) {
				ring.width = width;
				ring.height = height;
				++ring.generation;
				next_slot = 0;
				failed_ring_width = 0;
				failed_ring_height = 0;
			}
		}
		if (failed_texture != kRingSlots)
			blog(LOG_ERROR, "YAVCU frame tap: could not create shared texture %u (%ux%u)", failed_texture, width,
			     height);
		logCancelled(cancelled_count, "the ring was replaced");
		return created;
	}

	// Publishes a frame whose copy is complete. Room was reserved when the frame was taken.
	void publish(const Pending &entry)
	{
		FrameMessage message;
		message.ring_generation = entry.generation;
		message.slot = entry.slot;
		message.width = entry.width;
		message.height = entry.height;
		message.serial = entry.serial;
		message.capture_ts_ns = entry.capture_ts;
		message.pickup_ns = entry.pickup_ns;
		message.sync_mark = entry.sync_mark;
		message.two_fields = entry.two_fields;
		message.second_field = entry.field;
		if (!queue.push(message)) {
			// Not reached: a frame is taken only while the queue has room for it and for every
			// pending frame, and only this thread pushes.
			countSkip(SkipReason::QueueFull);
			return;
		}
		protected_slot = entry.slot; // not written again while this is the newest published message
		++handoffs;
		if (entry.field) {
			++second_fields;
			if (entry.capture_ts == field_ts)
				field_ts = 0; // this frame's second field is out: no more pickups for it
		}
		SetEvent(event);
		newest_serial.store(message.serial, std::memory_order_release); // before the preview's push: see PreviewSource::pop
		if (preview.on.load(std::memory_order_acquire)) {
			if (preview.queue.push(message)) {
				SetEvent(preview.event);
			} else {
				++preview.skipped;
			}
		}
		const uint64_t now = NowNs();
		last_out_ns = now;
		const uint64_t ticks_late = tick - entry.issued_tick;
		if (ticks_late == 0) {
			const uint64_t wait = now - entry.issued_ns;
			++totals.on_time;
			if (wait > totals.max_wait_ns)
				totals.max_wait_ns = wait;
			// The wait ends at kOnTimeWaitNs; one that ends just past it is counted in the last bin.
			const uint64_t bin = wait / 1'000'000ull;
			++totals.wait_ms[bin < totals.wait_ms.size() ? bin : totals.wait_ms.size() - 1];
		} else {
			if (ticks_late == 1)
				++totals.late_one;
			else
				++totals.late_more;
			noteLate(now - entry.issued_ns, now);
		}
		// The tail of a stall: skips held back by the rate limit are written once frames flow again.
		if (hasUnloggedSkips() && now - skip_log_ns >= kLogIntervalNs)
			logSkips(now);
	}

	// Publishes the pending frames whose copies are complete, oldest first, and stops at the first
	// one that is not. Polled with flags 0 (not D3D11_ASYNC_GETDATA_DONOTFLUSH): libobs flushes the
	// context every tick anyway, so the flush costs nothing, and a complete copy is never reported a
	// tick late. Returns false when the device was lost.
	bool publishReady()
	{
		while (pending_count) {
			const Pending entry = pendingAt(0);
			// The check's seam: a forced frame counts as incomplete until a newer frame is picked up.
			if (entry.forced && entry.serial == seen_serial)
				return true;
			BOOL done = FALSE;
			const HRESULT hr = context->GetData(queries[entry.slot].Get(), &done, sizeof(done), 0);
			if (FAILED(hr)) {
				if (FAILED(device->GetDeviceRemovedReason())) {
					onDeviceLost();
					return false;
				}
				dropOldestPending(); // never hand out a slot whose copy state is unknown
				pending_lost = pending_lost || pending_count > 0; // only a later pending frame can have compared with it
				countSkip(SkipReason::CopyFailed);
				continue;
			}
			if (hr != S_OK || !done) {
				if (NowNs() - entry.issued_ns < kNeverCompletedNs)
					return true;
				dropOldestPending(); // the copy will not complete: stop waiting for it
				pending_lost = pending_lost || pending_count > 0; // only a later pending frame can have compared with it
				if (entry.compare && !entry.field) // a second field is a picture of its own, not a likely repeat
					countCompareDropped();
				else
					countSkip(SkipReason::NeverCompleted);
				continue;
			}
			if (entry.compare) {
				const Compared compared = readCompare(entry.slot);
				if (compared == Compared::NotReady && NowNs() - entry.issued_ns < kNeverCompletedNs)
					return true;
				if (compared == Compared::Unchanged) {
					// The same picture as the last frame handed on: not published, and not a loss.
					dropOldestPending();
					++unchanged;
					++totals.unchanged;
					continue;
				}
			}
			dropOldestPending(); // the slot may be written again once its frame is published
			publish(entry);
		}
		return true;
	}

	// Graphics thread: true when the next frame has to take the late path (the engine check's seam).
	bool takeForcedLate()
	{
		uint32_t count = force_late.load(std::memory_order_relaxed);
		while (count && !force_late.compare_exchange_weak(count, count - 1, std::memory_order_relaxed)) {
		}
		return count != 0;
	}

	// Graphics thread: a new frame of the source, captured at `timestamp`, picked up in `current_epoch` (TapFilterVideo for a
	// source of asynchronous video, OnMainRendered for a source that draws itself).
	void pickup(uint64_t timestamp, uint32_t current_epoch)
	{
		// Plan 26: the first frame of a new source (a new epoch, seen before countUpstreamGaps starts the gap estimate over) times
		// its second field from nothing of the old source's. Its interval is then not known yet, and the learned one starts over
		// too, so it gets no second field.
		if (current_epoch != gap_epoch) {
			source_frame_ts = 0;
			previous_picture_ts = 0;
			two_fields_seen = false;
		}
		countUpstreamGaps(timestamp, current_epoch);
		capture_ts = timestamp;
		pickup_ns = NowNs();
		pickup_epoch = current_epoch;
		++seen_serial;
		// The sync test: the first frame at or after the beep's time is the gray frame.
		if (sync_active.load(std::memory_order_acquire)) {
			std::lock_guard<std::mutex> lock(sync_mutex);
			if (sync.beep_ns && !sync.frame_ns && timestamp >= sync.beep_ns) {
				sync.frame_ns = timestamp;
				sync_serial = seen_serial;
				if (sync.beep_done)
					sync_active.store(false, std::memory_order_release);
			}
		}
		// Plan 26: a two-field mode shows this frame's second field half a frame interval after it, as libobs's
		// deinterlace_half_duration: half the time since the frame before it (the previous picture of the pair, else the last
		// source frame), or the learned interval when that time is not usable. A source that draws itself never has two fields.
		// The canvas is taken for it from the moment libobs shows it, predicted from this selection's canvas frame time (this runs
		// in libobs's async_tick, whose video_time is that time), for one frame interval (see kFrame2ToleranceNs). After a gap
		// of 100 ms or more libobs still times the field from the gap, so the window can then open while libobs shows the first
		// field (with an animated filter that frame's first field then goes out as its second, once).
		// The first source frame picked up with two fields on looks for none. libobs's first selection with deinterlacing on
		// times frame2 from a deinterlace_frame_ts of 0, or of long ago (enable_deinterlacing leaves it), when the source had
		// frames before (measured on the test pattern: a half duration of 3.3 s, so that frame's second field never showed).
		// Engine::applyDeinterlace stores two fields on right after obs_source_set_deinterlace_mode, so that selection is this
		// pickup or, when a tick came between the two, the one before it (made with two fields still off); then this pickup's
		// good second field is not looked for.
		field_ts = 0;
		const bool two = two_fields.load(std::memory_order_acquire);
		if (two && two_fields_seen) {
			constexpr uint64_t kMaxFieldIntervalNs = 100'000'000ull;
			const uint64_t before = previous_picture_ts ? previous_picture_ts : source_frame_ts;
			// libobs halves (timestamp - before) unsigned (deinterlace_get_closest_frames): a time that went back wraps the half
			// duration to seconds, so this frame's second field is never shown; an equal time makes it 0, so it is shown at once and
			// this pickup already has it. No second field is looked for then.
			if (before && timestamp > before) {
				uint64_t interval = timestamp - before;
				if (interval >= kMaxFieldIntervalNs)
					interval = gaps.interval(); // a gap of 100 ms or more: the known limit (the spec's)
				if (interval && interval < kMaxFieldIntervalNs) {
					field_ts = timestamp + interval / 2;
					field_epoch = current_epoch;
					field_open_ns = obs_get_video_frame_time() + interval / 2 - kFrame2ToleranceNs;
					field_close_ns = field_open_ns + interval;
				}
			}
		}
		two_fields_seen = two;
		previous_picture_ts = 0;
		source_frame_ts = timestamp;
		// A second field's pickup an earlier tick left unhandled (no main texture, device or ring then) is superseded by this one,
		// and OnMainRendered counts it as cancelled with the other superseded pickups: the pickup it handles is this frame's own.
		field_pickup = false;
	}

	// Plan 26: a pickup of the canvas for the last source frame's second field (two-field modes), made by OnMainRendered at a
	// canvas frame in the field's window (from the moment libobs shows the field: kFrame2ToleranceNs): compared with the last
	// frame handed on and published only when the canvas changed, at the field's own time. Not counted by the gap estimate, and
	// never the sync test's gray frame.
	void fieldPickup(uint32_t current_epoch)
	{
		capture_ts = field_ts;
		pickup_ns = NowNs();
		pickup_epoch = current_epoch;
		++seen_serial;
		field_pickup = true;
	}

	// Plan 26: a second field of the current source frame waits for its copy or its comparison.
	bool fieldPending()
	{
		for (uint32_t i = 0; i < pending_count; ++i)
			if (pendingAt(i).field && pendingAt(i).capture_ts == field_ts)
				return true;
		return false;
	}

	// Plan 26: a second field's pickup that cannot be compared (a lost pending frame, nothing handed on yet, no comparison on this
	// device) is not handed on: counted with the unchanged frames (its serial gap is no loss), and no more second fields are taken
	// for this source frame.
	void dropFieldPickup()
	{
		field_pickup = false;
		field_ts = 0;
		++unchanged;
		++totals.unchanged;
	}

	// Estimates the frames libobs discarded before the filter saw them. An unbuffered async source
	// keeps only its newest queued frame at each tick (the unbuffered branch of ready_async_frame in
	// libobs/obs-source.c), so two capture frames inside one engine tick lose one without any counter
	// moving. GapEstimator judges that from the capture timestamps; it starts over when the tap is
	// attached to a source (a new epoch) and learns the interval from the stream.
	void countUpstreamGaps(uint64_t timestamp, uint32_t current_epoch)
	{
		if (current_epoch != gap_epoch) {
			gap_epoch = current_epoch;
			gaps.reset();
		}
		const uint64_t missing = gaps.onFrame(timestamp);
		if (missing)
			upstream_gaps += missing;
	}
};

void FrameTap::Impl::PreviewSource::withRing(const std::function<void(const RingInfo &)> &fn)
{
	std::lock_guard<std::mutex> lock(tap->ring_mutex);
	fn(tap->ring);
}

IFrameSource::SourceLoss FrameTap::Impl::PreviewSource::loss() const
{
	SourceLoss loss;
	loss.skipped = tap->skipped.load() + skipped.load();
	loss.late = tap->late.load();
	loss.cancelled = tap->cancelled.load();
	loss.upstream_gaps = tap->upstream_gaps.load();
	loss.device_lost = tap->device_lost.load();
	return loss;
}

namespace {

FrameTap::Impl *g_tap = nullptr; // one tap per process

const char *TapName(void *)
{
	return "YAVCU frame tap";
}

const char *TapAudioName(void *)
{
	return "YAVCU sync beep";
}

void *TapCreate(obs_data_t *, obs_source_t *)
{
	return g_tap;
}

void TapDestroy(void *) {}

// Runs on the thread that outputs the source's sound, once per packet, in libobs's output format (planar float). Passes the
// sound on unchanged except while a sync mark's beep is due (plan 10).
obs_audio_data *TapFilterAudio(void *data, obs_audio_data *audio)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(data);
	if (!d || !audio || !d->sync_active.load(std::memory_order_acquire))
		return audio;
	std::lock_guard<std::mutex> lock(d->sync_mutex);
	if (d->sync_armed) {
		d->sync_armed = false;
		d->sync.beep_ns = audio->timestamp + kBeepLeadNs;
	}
	if (d->sync.beep_ns && !d->sync.beep_done) {
		obs_audio_info info = {};
		if (obs_get_audio_info(&info)) {
			float *planes[MAX_AV_PLANES] = {};
			const uint32_t channels = std::min<uint32_t>((uint32_t)get_audio_channels(info.speakers), MAX_AV_PLANES);
			for (uint32_t c = 0; c < channels; ++c)
				planes[c] = reinterpret_cast<float *>(audio->data[c]);
			d->sync.beep_done =
				MixBeep(planes, channels, audio->frames, audio->timestamp, info.samples_per_sec, d->sync.beep_ns);
		} else if (!d->sync_audio_info_logged) {
			// Once per mark: without the audio format no beep can be mixed, and the test reads "no beep heard".
			d->sync_audio_info_logged = true;
			blog(LOG_WARNING, "YAVCU sync beep: the audio format could not be read (obs_get_audio_info failed); no beep is mixed");
		}
		if (d->sync.beep_done && d->sync.frame_ns)
			d->sync_active.store(false, std::memory_order_release);
	}
	return audio;
}

// Runs on the graphics thread during the tick, outside the graphics context, under the source's filter mutex, once for each newly
// selected frame. With deinterlacing on (plan 26) libobs also passes the frame it keeps as the previous picture of a pair
// (async_tick in obs-source.c filters prev_async_frame before cur_async_frame) and marks it prev_frame: that frame is never shown on
// its own, so it is no pickup; its time is kept for the second field's interval (see pickup).
obs_source_frame *TapFilterVideo(void *data, obs_source_frame *frame)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(data);
	if (!d || !frame)
		return frame;
	if (frame->prev_frame) {
		d->previous_picture_ts = frame->timestamp; // the second field's interval counts from it (pickup)
		d->previous_pictures.fetch_add(1, std::memory_order_relaxed);
		return frame;
	}
	// Plan 27: libobs's own timing_adjust for this source, as obs_source_update_async_video sets it when it shows this frame: the
	// canvas time of the frame's selection (this runs in libobs's async_tick, whose video_time it is) less the frame's time.
	d->timing_adjust.store((int64_t)(obs_get_video_frame_time() - frame->timestamp), std::memory_order_relaxed);
	d->timing_known.store(true, std::memory_order_release);
	d->pickup(frame->timestamp, d->epoch.load(std::memory_order_acquire));
	return frame;
}

// Runs on the graphics thread, inside the graphics context, after the main texture is drawn.
void OnMainRendered(void *param)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(param);
	++d->tick;
	if (d->device_lost.load(std::memory_order_relaxed)) {
		d->cancelPickups(true); // nothing is copied any more
		return;
	}
	const uint32_t epoch = d->epoch.load(std::memory_order_acquire);
	if (d->device && FAILED(d->device->GetDeviceRemovedReason())) {
		d->onDeviceLost();
		d->cancelPickups(true);
		return;
	}
	// A source that draws itself (plan 21: window and display capture; Task 2b): each frame of the canvas, 120 a second
	// (ResetVideo in engine.cpp), is a pickup, captured at the canvas's frame time (on the clock of libobs's sound). Windows
	// Graphics Capture's own frames cannot be seen through libobs-winrt, so most of these pickups repeat the last picture; they
	// are compared with the last frame handed on below and published only when they differ (or as a keep-alive). A second call
	// in the same frame (another mix) is not a new pickup.
	const bool sync = d->sync_source.load(std::memory_order_acquire) == (uint64_t)epoch + 1;
	if (sync) {
		const uint64_t frame_time = obs_get_video_frame_time();
		if (frame_time != d->sync_pickup_time) {
			d->sync_pickup_time = frame_time;
			d->pickup(frame_time, epoch);
		}
	}
	gs_texture_t *main = obs_get_main_texture();
	ID3D11Texture2D *src = main ? static_cast<ID3D11Texture2D *>(gs_texture_get_obj(main)) : nullptr;
	D3D11_TEXTURE2D_DESC sd = {};
	if (src)
		src->GetDesc(&sd);
	// The canvas changed size: the pending frames belong to a ring that is about to be replaced, so
	// they are cancelled instead of published into it.
	if (d->pending_count && src && (sd.Width != d->ring.width || sd.Height != d->ring.height))
		FrameTap::Impl::logCancelled(d->cancelPending(), "the canvas changed size");
	// Late copies of earlier ticks first, so frames leave in pickup order.
	if (!d->publishReady()) {
		d->cancelPickups(true); // the device was lost
		return;
	}
	// Plan 26: a two-field mode's second field. Once every pickup of the source is handled, each frame of the canvas in the field's
	// window (from the moment libobs shows the second field, predicted by pickup, for one frame interval: kFrame2ToleranceNs) is a
	// pickup compared with the last frame handed on; the change is the second field. Only with room in the queue and the pending
	// list, so it never displaces a frame or counts a skip, and only while the comparison can be made on this device. After
	// publishReady (a second field published just now ends the look), and none while a second field of this source frame still
	// waits for its copy or its comparison (with an animated filter a later pickup would differ from it and go out too).
	if (!sync && d->seen_serial == d->sent_serial && d->field_ts && d->field_epoch == epoch &&
	    d->two_fields.load(std::memory_order_acquire) && d->compare_code && !d->compare_failed && !d->fieldPending() &&
	    d->queue.size() + d->pending_count < FrameQueue::kCapacity && d->pending_count < kMaxPending) {
		const uint64_t frame_time = obs_get_video_frame_time();
		if (frame_time >= d->field_open_ns && frame_time < d->field_close_ns)
			d->fieldPickup(epoch);
	}

	if (d->seen_serial == d->sent_serial)
		return;
	if (d->pickup_epoch != epoch) {
		d->cancelPickups(false); // picked up from a source the tap has been detached from
		return;
	}
	if (!src || !d->ensureDevice()) // the pickup stays unhandled and is retried on the next tick
		return;
	if (!d->ensureRing(sd.Width, sd.Height)) // a new ring cancels every pending frame
		return;
	// Pickups an earlier tick left unhandled (no main texture, device or ring then) are superseded by
	// this one: counted as cancelled, so their serial gap is counted.
	const uint64_t superseded = d->seen_serial - d->sent_serial - 1;
	d->cancelled += superseded;
	d->totals.cancelled += superseded;
	d->sent_serial = d->seen_serial; // handled: not retried on the next tick

	// The queue must have room for this frame and for every pending one, so that a publish never
	// fails. Otherwise leave every slot alone, so each queued message still names the frame its slot
	// holds. This thread is the only producer, so room seen here stays until the push.
	if (d->queue.size() + d->pending_count >= FrameQueue::kCapacity) {
		d->countSkip(SkipReason::QueueFull);
		return;
	}
	// Too many late copies: a live viewer wants the newest frame, so the oldest pending one goes.
	if (d->pending_count == kMaxPending) {
		// A compared frame of a source that draws itself was most likely a repeat; a second field (plan 26) is a picture of its own.
		const bool repeat_likely = d->pendingAt(0).compare && !d->pendingAt(0).field;
		d->dropOldestPending();
		d->pending_lost = true;
		if (repeat_likely)
			d->countCompareDropped();
		else
			d->countSkip(SkipReason::Displaced);
	}
	// A second field (plan 26) is compared with the newest frame handed on or on its way, the newest pending frame or else the
	// newest published one, chosen before anything is copied: when it cannot be compared (a pending frame was lost, nothing was
	// handed on yet, the comparison cannot be made on this device), nothing is copied and it is not handed on.
	uint32_t field_reference = kNoSlot;
	if (d->field_pickup) {
		field_reference = d->pending_count ? d->pendingAt(d->pending_count - 1).slot : d->protected_slot;
		if (d->pending_lost || field_reference == kNoSlot || !d->ensureCompare()) {
			d->dropFieldPickup();
			return;
		}
	}

	// At most kMaxPending - 1 slots are pending here and one more is protected, so at least two of
	// the kRingSlots are free and the search ends.
	uint32_t slot = d->next_slot;
	while (d->slot_pending[slot] || slot == d->protected_slot)
		slot = (slot + 1) % kRingSlots;
	d->next_slot = (slot + 1) % kRingSlots;
	// The sync test's frame is the gray, not the canvas (plan 10). A marked pickup that an earlier tick superseded is no
	// longer this one: it is forgotten (the test reports the frame as not shown).
	if (d->sync_serial && d->sync_serial < d->seen_serial)
		d->sync_serial = 0;
	bool sync_mark = false;
	if (d->sync_serial && d->sync_serial == d->seen_serial) {
		d->sync_serial = 0;
		sync_mark = d->clearSlotGray(slot);
	}
	if (!sync_mark)
		d->context->CopyResource(d->textures[slot].Get(), src);
	// A source that draws itself (Task 2b): the frame is compared with the newest frame that is handed on or on its way, the
	// newest pending frame or else the newest published one. A pending frame that the comparison drops equals its own
	// reference, so a comparison with it is a comparison with what was last handed on. The first frame, the sync test's gray
	// frame and a keep-alive (no frame out for kKeepAliveNs) are handed on uncompared.
	bool compare = false;
	if (sync) {
		const uint64_t now = NowNs();
		if (!sync_mark) {
			const uint32_t reference = d->pending_count ? d->pendingAt(d->pending_count - 1).slot : d->protected_slot;
			const bool keep_alive = d->last_out_ns == 0 || now - d->last_out_ns >= kKeepAliveNs;
			compare = !keep_alive && !d->pending_lost && reference != kNoSlot && d->issueCompare(slot, reference);
		}
		if (!compare) {
			d->last_out_ns = now; // it will be handed on unless it is lost
			d->pending_lost = false;
		}
	} else if (d->field_pickup) {
		// A second field (plan 26), compared with the reference chosen above. When a slot's view for the comparison cannot be
		// made, it is not handed on either (its copy was issued, but the slot is not marked pending and no query was ended for it).
		compare = d->issueCompare(slot, field_reference);
		if (!compare) {
			d->dropFieldPickup();
			return;
		}
	} else {
		d->pending_lost = false; // a source frame goes out uncompared: later second fields compare with it
	}
	d->context->End(d->queries[slot].Get());
	d->context->Flush();

	FrameTap::Impl::Pending entry;
	entry.slot = slot;
	entry.generation = d->ring.generation;
	entry.width = sd.Width;
	entry.height = sd.Height;
	entry.serial = d->seen_serial;
	entry.capture_ts = d->capture_ts;
	entry.pickup_ns = d->pickup_ns;
	entry.issued_ns = NowNs();
	entry.issued_tick = d->tick;
	entry.forced = d->takeForcedLate();
	entry.sync_mark = sync_mark;
	entry.compare = compare;
	entry.field = d->field_pickup;
	// Plan 26: the frame is one of a pair of pictures only when its second field is looked for: a two-field mode, an interval
	// under 100 ms (pickup) and the comparison made on this device (the gate above). Otherwise the output must not halve its
	// interval (bug sweep 5: a 30 fps source on a device without the comparison read 60 and Auto kept x2 off).
	entry.two_fields = d->field_ts != 0 && d->compare_code && !d->compare_failed;
	d->field_pickup = false;
	d->appendPending(entry);
	++d->totals.taken;
	++d->taken;

	if (entry.forced)
		return; // the check's seam: no on-time wait
	// Wait briefly for the copy, so the other device reads a complete frame. Event queries on one
	// context complete in submission order, so the older pending frames are done by then too. A
	// compared frame's result is complete with its query, so the same wait decides it.
	const uint64_t deadline = entry.issued_ns + kOnTimeWaitNs;
	while (d->publishReady() && d->pending_count && NowNs() <= deadline)
		YieldProcessor();
}

void OnDeviceLossRelease(void *data)
{
	static_cast<FrameTap::Impl *>(data)->releaseDevice();
}

// libobs rebuilt its device (only from a display's present, which this program never makes, but
// handled anyway): the device is fetched again on the next frame and copying resumes.
void OnDeviceLossRebuild(void *, void *data)
{
	static_cast<FrameTap::Impl *>(data)->device_lost = false;
}

} // namespace

FrameTap::FrameTap() : d(std::make_unique<Impl>())
{
	d->event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (!d->event)
		blog(LOG_ERROR, "YAVCU frame tap: could not create the frame event (error %lu)", GetLastError());
	d->preview.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (!d->preview.event)
		blog(LOG_ERROR, "YAVCU frame tap: could not create the preview's frame event (error %lu)", GetLastError());
}

FrameTap::~FrameTap()
{
	uninstall();
	if (d->event)
		CloseHandle(d->event);
	if (d->preview.event)
		CloseHandle(d->preview.event);
}

IFrameSource &FrameTap::previewSource()
{
	return d->preview;
}

void FrameTap::setPreviewOn(bool on)
{
	d->preview.on = on;
}

bool FrameTap::pop(FrameMessage *message)
{
	return d->queue.pop(*message);
}

void *FrameTap::frameEvent() const
{
	return d->event;
}

void FrameTap::withRing(const std::function<void(const RingInfo &)> &fn)
{
	std::lock_guard<std::mutex> lock(d->ring_mutex);
	fn(d->ring);
}

IFrameSource::SourceLoss FrameTap::loss() const
{
	SourceLoss loss;
	loss.skipped = d->skipped.load();
	loss.late = d->late.load();
	loss.cancelled = d->cancelled.load();
	loss.upstream_gaps = d->upstream_gaps.load();
	loss.device_lost = d->device_lost.load();
	return loss;
}

uint64_t FrameTap::handoffs() const
{
	return d->handoffs.load();
}

uint64_t FrameTap::skipped() const
{
	return d->skipped.load();
}

uint64_t FrameTap::late() const
{
	return d->late.load();
}

uint64_t FrameTap::upstreamGaps() const
{
	return d->upstream_gaps.load();
}

bool FrameTap::deviceLost() const
{
	return d->device_lost.load();
}

bool FrameTap::installed() const
{
	return d->installed;
}

void FrameTap::forceLateCopiesForCheck(uint32_t count)
{
	d->force_late.store(count);
}

uint32_t FrameTap::pendingForCheck() const
{
	return d->pending_now.load(std::memory_order_relaxed);
}

uint64_t FrameTap::unchangedForCheck() const
{
	return d->unchanged.load(std::memory_order_relaxed);
}

uint64_t FrameTap::secondFieldsForCheck() const
{
	return d->second_fields.load(std::memory_order_relaxed);
}

uint64_t FrameTap::previousPicturesForCheck() const
{
	return d->previous_pictures.load(std::memory_order_relaxed);
}

bool FrameTap::sourceTimingAdjust(int64_t *adjust_ns) const
{
	if (!d->timing_known.load(std::memory_order_acquire))
		return false;
	*adjust_ns = d->timing_adjust.load(std::memory_order_relaxed);
	return true;
}

uint64_t FrameTap::compareDroppedForCheck() const
{
	return d->compare_dropped.load(std::memory_order_relaxed);
}

uint64_t FrameTap::takenForCheck() const
{
	return d->taken.load(std::memory_order_relaxed);
}

FrameTap::SkipReasons FrameTap::skipReasonsForCheck() const
{
	SkipReasons reasons;
	reasons.queue_full = d->skipped_full.load(std::memory_order_relaxed);
	reasons.displaced = d->skipped_displaced.load(std::memory_order_relaxed);
	reasons.copy_failed = d->skipped_failed.load(std::memory_order_relaxed);
	reasons.never_completed = d->skipped_never.load(std::memory_order_relaxed);
	return reasons;
}

bool FrameTap::pixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4])
{
	if (!d->installed)
		return false;
	bool ok = false;
	// Inside the graphics context: OnMainRendered, the only writer of the slots and of protected_slot, runs inside it too.
	obs_enter_graphics();
	const uint32_t slot = d->protected_slot;
	if (d->device && d->context && slot < kRingSlots && d->textures[slot] && x < d->ring.width && y < d->ring.height) {
		D3D11_TEXTURE2D_DESC desc = {};
		d->textures[slot]->GetDesc(&desc);
		desc.Width = 1;
		desc.Height = 1;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.SampleDesc.Count = 1;
		desc.SampleDesc.Quality = 0;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		desc.MiscFlags = 0;
		ComPtr<ID3D11Texture2D> staging;
		if (SUCCEEDED(d->device->CreateTexture2D(&desc, nullptr, &staging))) {
			const D3D11_BOX box = {x, y, 0, x + 1, y + 1, 1};
			d->context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, d->textures[slot].Get(), 0, &box);
			D3D11_MAPPED_SUBRESOURCE mapped = {};
			if (SUCCEEDED(d->context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
				std::memcpy(bgra, mapped.pData, 4);
				d->context->Unmap(staging.Get(), 0);
				ok = true;
			}
		}
	}
	obs_leave_graphics();
	return ok;
}

bool FrameTap::armSyncMark()
{
	std::lock_guard<std::mutex> lock(d->sync_mutex);
	if (d->sync_active.load(std::memory_order_acquire))
		return false;
	d->sync = SyncMark{};
	d->sync_armed = true;
	d->sync_audio_info_logged = false;
	d->sync_active.store(true, std::memory_order_release);
	return true;
}

FrameTap::SyncMark FrameTap::syncMark() const
{
	std::lock_guard<std::mutex> lock(d->sync_mutex);
	return d->sync;
}

void FrameTap::cancelSyncMark()
{
	std::lock_guard<std::mutex> lock(d->sync_mutex);
	d->sync_armed = false;
	d->sync_active.store(false, std::memory_order_release);
	// sync_serial belongs to the graphics thread: a frame already chosen is still published gray; the window ignores it.
}

void FrameTap::install()
{
	if (d->installed)
		return;
	// Without the event the output thread would wait on a null handle and spin.
	if (!d->event) {
		blog(LOG_ERROR, "YAVCU frame tap: not installed, the frame event does not exist");
		return; // installed() stays false
	}
	// No graphics thread runs the callbacks yet, so this state can be reset here.
	d->device_lost = false;
	d->totals = Impl::Totals{};
	g_tap = d.get();

	obs_source_info info = {};
	info.id = "yavcu_frame_tap";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_CAP_DISABLED; // hidden from every list
	info.get_name = TapName;
	info.create = TapCreate;
	info.destroy = TapDestroy;
	info.filter_video = TapFilterVideo;
	obs_register_source(&info);

	// The sync test's beep (plan 10) is a second filter, audio only: libobs attaches a filter only to a source that has every
	// capability the filter declares (filter_compatible in obs-source.c), so one filter with both flags would never be
	// attached to a source without sound, and the video tap would be lost there with it.
	obs_source_info audio_info = {};
	audio_info.id = "yavcu_sync_beep";
	audio_info.type = OBS_SOURCE_TYPE_FILTER;
	audio_info.output_flags = OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED; // hidden from every list
	audio_info.get_name = TapAudioName;
	audio_info.create = TapCreate;
	audio_info.destroy = TapDestroy;
	audio_info.filter_audio = TapFilterAudio;
	obs_register_source(&audio_info);

	d->filter = obs_source_create_private("yavcu_frame_tap", "YAVCU frame tap", nullptr);
	if (!d->filter) {
		blog(LOG_ERROR, "YAVCU frame tap: could not create the filter");
		g_tap = nullptr;
		return; // installed() stays false
	}
	d->audio_filter = obs_source_create_private("yavcu_sync_beep", "YAVCU sync beep", nullptr);
	if (!d->audio_filter)
		blog(LOG_ERROR, "YAVCU frame tap: could not create the sync beep filter; the sync test cannot play its beep");
	obs_add_main_rendered_callback(OnMainRendered, d.get());

	gs_device_loss loss = {OnDeviceLossRelease, OnDeviceLossRebuild, d.get()};
	obs_enter_graphics();
	gs_register_loss_callbacks(&loss);
	obs_leave_graphics();
	d->installed = true;
}

void FrameTap::uninstall()
{
	if (!d->installed)
		return;
	detach();
	// Once this returns the graphics thread is not inside OnMainRendered and will not call it again.
	obs_remove_main_rendered_callback(OnMainRendered, d.get());
	obs_enter_graphics();
	gs_unregister_loss_callbacks(d.get());
	d->releaseDevice();
	d->flushLogs();
	obs_leave_graphics();
	if (d->filter) {
		obs_source_release(d->filter);
		d->filter = nullptr;
	}
	if (d->audio_filter) {
		obs_source_release(d->audio_filter);
		d->audio_filter = nullptr;
	}
	g_tap = nullptr;
	d->installed = false;
}

void FrameTap::attachTo(obs_source *video, obs_source *audio)
{
	detach(); // also starts a new epoch, which resets the upstream gap estimate
	if (!d->filter || !video)
		return;
	const uint32_t video_flags = obs_source_get_output_flags(video);
	if (video_flags & OBS_SOURCE_ASYNC) {
		d->attached = video;
		obs_source_filter_add(d->attached, d->filter);
	} else if (video_flags & OBS_SOURCE_VIDEO) {
		// A source that draws itself (Task 2b): OnMainRendered takes the canvas from the next frame on. The comparison's
		// shader is compiled once, here, before the store that lets the graphics thread use it.
		d->compileCompare();
		d->sync_source.store((uint64_t)d->epoch.load(std::memory_order_acquire) + 1, std::memory_order_release);
	}
	// The beep filter goes only onto a source with sound. A source without sound never sets the beep's time B, and the sync
	// test reports that the source has no sound.
	if (d->audio_filter && audio && (obs_source_get_output_flags(audio) & OBS_SOURCE_AUDIO)) {
		obs_source_filter_add(audio, d->audio_filter);
		d->audio_attached = audio;
	}
}

void FrameTap::detach()
{
	// obs_source_filter_remove takes the filter mutex the tick holds while it runs the filters, so
	// TapFilterVideo is not called for this source after it returns.
	if (d->attached)
		obs_source_filter_remove(d->attached, d->filter);
	// A source that draws itself: no more pickups for it. A rendered callback that read the old value may still make one; it
	// carries the old epoch, and the graphics section below waits for that callback.
	d->sync_source.store(0, std::memory_order_release);
	// The same holds for TapFilterAudio and the source's sound thread (filter_async_audio holds the same filter mutex).
	if (d->audio_attached && d->audio_filter)
		obs_source_filter_remove(d->audio_attached, d->audio_filter);
	d->audio_attached = nullptr;
	d->attached = nullptr;
	// After the filter removal: no TapFilterVideo of the old source can set it again.
	d->timing_known.store(false, std::memory_order_release);
	// A new epoch: the graphics thread discards a pickup of the old source (see Impl::epoch).
	// Entering the graphics context then waits for a rendered callback that read the old epoch before
	// the increment (libobs runs OnMainRendered inside the graphics context); inside it the pending
	// frames of the old source are cancelled and the source's totals written, so when detach returns
	// nothing of the old source can still be published. TapFilterVideo runs outside the graphics
	// context; the filter removal above, not this section, is what keeps it away from the old source.
	// The graphics thread takes no new lock for this.
	d->epoch.fetch_add(1, std::memory_order_release);
	if (d->installed) {
		obs_enter_graphics();
		Impl::logCancelled(d->cancelPending(), "the tap was detached from its source");
		d->flushLogs();
		obs_leave_graphics();
	}
}

void FrameTap::setTwoFields(bool on)
{
	if (on)
		d->compileCompare(); // before the store: the graphics thread reads compare_code only after seeing it
	d->two_fields.store(on, std::memory_order_release);
}

} // namespace yavcu
