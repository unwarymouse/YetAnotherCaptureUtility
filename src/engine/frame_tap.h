// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include "core/frame_message.h"

struct obs_source; // libobs's obs_source_t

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

	// The preview window's frames (plan 13): a second consumer with its own queue and event. Fed only while on; the main
	// consumer (pop, frameEvent) is never held back by it. A full preview queue skips the preview only. The preview's pop takes
	// the newest message its queue holds and returns it only while it is still the newest one the tap has published (its slot
	// then still holds its own frame); the older messages and a message that is no longer the newest are dropped, so it never
	// gives out a slot the tap may be rewriting. Every frame the preview does not get (not pushed, dropped or refused by pop) is
	// counted in the preview source's loss().skipped, which is the tap's skipped plus these. withRing is the tap's own. The
	// consumer should be stopped before turning the preview off; a message left queued is harmless anyway, as the same check
	// refuses it when it is no longer the newest.
	IFrameSource &previewSource();
	void setPreviewOn(bool on); // any thread

	// Safe to read from any thread.
	uint64_t handoffs() const; // frames published so far
	// Frames picked up but not published: the queue had no room, a newer frame displaced the oldest
	// frame whose GPU copy was still running, the GPU copy failed, or the GPU copy never completed
	// (still incomplete one second after it was issued). Frames cancelled because their ring, source
	// or device went away are counted in loss().cancelled instead, and a compared frame of a source
	// that draws itself that is displaced or never completes in compareDroppedForCheck.
	uint64_t skipped() const;
	uint64_t late() const;         // frames whose GPU copy finished late, published on a later tick
	uint64_t upstreamGaps() const; // frames libobs discarded before the tap saw them (estimated)
	bool deviceLost() const;       // the graphics device was removed; the tap no longer copies

	// Engine side.
	void install();   // after obs_startup: registers the filter types and the render callback
	void uninstall(); // before obs_shutdown
	// True only when the frame event, the filter and the callbacks all exist.
	bool installed() const;
	// The tap takes the frames of `video`, the sync beep goes on `audio` (plan 21, decision 3): the engine passes the same source
	// for a capture card or the test pattern, and the application audio source for a window or display with sound. Without
	// such a source the engine passes the video source itself as `audio`; the beep then goes on only when that source has sound
	// (OBS_SOURCE_AUDIO), as libobs would refuse an audio filter on a source without it, and the sync test reports no sound.
	// A source of asynchronous video (a capture card, the test pattern) takes the tap's filter and is taken at each new frame.
	// A source that draws itself (window and display capture) takes no filter: the rendered callback takes the canvas at each
	// of its frames and hands on only the frames that differ from the last one handed on, and a keep-alive when none has gone
	// out for 400 ms (Task 2b; see unchangedForCheck). A two-field deinterlacing mode (plan 26, setTwoFields) also takes the
	// canvas at the frames of the canvas from the moment libobs shows each source frame's second field (predicted from the
	// frame's selection time and half its interval) for one frame interval, compared as above, and hands on the change, the
	// second field, at its own time.
	void attachTo(obs_source *video, obs_source *audio);
	void detach();
	// Plan 27 (the recording's sound, engine/record_audio.h): libobs's timing_adjust for the attached source of asynchronous video,
	// as obs_source_update_async_video sets it when the source's frame is shown: the canvas time of the newest frame's selection less
	// that frame's time, in nanoseconds. libobs moves a sound packet of the source whose time is not its own clock by this much.
	// False before the first frame after attachTo or detach, and for a source that draws itself. Any thread.
	bool sourceTimingAdjust(int64_t *adjust_ns) const;
	// Plan 26: a two-field deinterlacing mode is on for the attached source of asynchronous video (Engine::setDeinterlace): the tap
	// also hands on each source frame's second field (see OnMainRendered). Owner thread.
	void setTwoFields(bool on);

	// For the engine check only: the next `count` frames take the late path. Each skips the on-time
	// wait and counts as "not complete" until a newer frame has been picked up, so it is still
	// pending between ticks (and a canvas change or a detach then cancels it), and otherwise is
	// published on a later tick instead of lost. Owner thread.
	void forceLateCopiesForCheck(uint32_t count);
	// For the engine check only: how many frames are waiting for their GPU copy now. Any thread.
	uint32_t pendingForCheck() const;
	// For the engine check only (Task 2b of plan 21): the frames of a source that draws itself (window and display capture)
	// that were not handed on because the canvas had not changed since the last frame published. They are not skipped, late,
	// cancelled or lost, and are counted nowhere else. A second field's pickup of a two-field deinterlacing mode (plan 26) whose
	// canvas had not changed counts here too. Any thread.
	uint64_t unchangedForCheck() const;
	// For the checks only (plan 21's final review): the compared frames of a source that draws itself that were dropped before
	// their comparison was read: displaced by a newer frame while their GPU copy was late, or their copy never completed. Such a
	// source makes a frame at each frame of the canvas, so most of them are repeats; they are not counted as skipped (a frame
	// that was not compared still is). Any thread.
	uint64_t compareDroppedForCheck() const;
	// For the checks only (plan 26): the second-field pictures of a two-field deinterlacing mode published so far. Any thread.
	uint64_t secondFieldsForCheck() const;
	// For the checks only (plan 26's final review): the frames libobs passed to the tap's filter as the previous picture of a pair
	// (obs_source_frame::prev_frame, with deinterlacing on), which are no pickups. Any thread.
	uint64_t previousPicturesForCheck() const;
	// For the checks only: the copies issued so far, and the skipped frames by reason (they add up to skipped()). Any thread.
	struct SkipReasons {
		uint64_t queue_full = 0;      // the queue had no room
		uint64_t displaced = 0;       // displaced by a newer frame while the GPU copy was late
		uint64_t copy_failed = 0;     // the GPU copy failed
		uint64_t never_completed = 0; // the GPU copy never completed
	};
	uint64_t takenForCheck() const;
	SkipReasons skipReasonsForCheck() const;
	// For the engine check only (plan 15): B, G, R, A of the pixel (x, y) of the newest frame published. False before the first
	// frame, outside the frame, or when the copy cannot be read. Owner thread.
	bool pixelForCheck(uint32_t x, uint32_t y, uint8_t bgra[4]);

	// The sync test (plan 10). armSyncMark (any thread): the next sound packet the filter sees sets the beep's time B (that
	// packet's time plus kBeepLeadNs, core/sync_tone.h), the beep is mixed into the source's sound from B, and the first video
	// frame whose capture time is at least B is published as a solid gray frame (48, 48, 48) with FrameMessage::sync_mark.
	// False (nothing changes) while a mark is under way: armed, or its beep or frame not done yet. cancelSyncMark ends a mark
	// that is under way (the test gave up); syncMark is the last mark's state.
	struct SyncMark {
		uint64_t beep_ns = 0;   // B on the source's clock; 0: no sound packet since the arm
		uint64_t frame_ns = 0;  // T, the gray frame's capture time; 0: not taken yet
		bool beep_done = false; // the whole beep has been mixed
	};
	bool armSyncMark();
	SyncMark syncMark() const;
	void cancelSyncMark();

	struct Impl; // public only so the file-local libobs callbacks in frame_tap.cpp can name it

private:
	std::unique_ptr<Impl> d;
};

} // namespace yavcu
