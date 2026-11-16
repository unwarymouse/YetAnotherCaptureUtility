// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/crop.h"
#include "core/adaptive.h"
#include "core/frame_message.h"
#include "core/scaling.h"

namespace yavcu {

// A present that has reached the screen (see IPresenter::pollDisplayed).
struct DisplayedPresent {
	uint32_t present_count = 0; // the swap chain's running count of that present (IPresenter::lastPresentCount)
	uint64_t display_ns = 0;    // NowNs() clock: the vertical blank it was shown at
};

struct PresentParams {
	bool keep_aspect = true;
	bool vsync = true;
	// The crop as the user set it; the presenter clamps it against its frame size.
	Crop crop;
	// Video > Scaling: the chosen filter, scale mode, percentage and that filter's sharpness (core/scaling.h).
	ScalingChoice scaling;
	// Checks only: the scaling filter (an int value of ScalingFilter) that is made to fail whenever it is built
	// (ScalingChain::failForCheck); -1 none. A filter that has already failed stays failed until the chain is built again.
	int scaling_fail_for_check = -1;
	// Time the scaling draws on the graphics card (OutputStage::setScalingTiming); off, no timing query is used.
	bool scaling_timing = false;
	// Checks only: keep a copy of the back buffer as drawn (after drawing, before Present), for
	// readBackBuffer.
	bool capture = false;
	// Screenshots: keep a copy of the frame the presenter draws from (the newest real frame, as captured: before the crop and
	// any pass), for readRawFrame.
	bool capture_raw = false;
	// Frame generation: draw the in-between frame of the last acquire() (see IPresenter::displayFrames)
	// instead of the frame itself. Ignored when there is none.
	bool generated = false;
};

class IPresenter {
public:
	virtual ~IPresenter() = default;
	// (Re)creates the device and the swap chain on the window. May be called again to recover.
	virtual bool init(void *hwnd, std::string *error) = 0;
	virtual bool openRing(const RingInfo &ring, std::string *error) = 0;
	virtual bool acquire(uint32_t slot) = 0; // copies a ring slot into the presenter's own texture
	virtual bool present(const PresentParams &params) = 0; // draws the own texture (or black) and presents
	virtual bool resize(uint32_t width, uint32_t height) = 0; // new back buffer size in pixels
	// Check hook, used only by checks: one pixel of the own texture (the frame copied for presenting).
	virtual bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) = 0;
	// Copies the back buffer as it is about to be presented (after drawing, before Present) into
	// *bgra (8-bit B, G, R, A; row by row, no padding) and sets the size. Called on the output thread.
	// The flip-model back buffer is undefined after Present, so the copy is taken inside the last
	// present() whose params had `capture` set; false when that present() made none.
	virtual bool readBackBuffer(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) = 0;
	// The frame the presenter draws from, as the capture source delivered it (before the crop, the scaling and frame
	// generation), at its full size: 8-bit B, G, R, A, row by row, the alpha set to opaque. Like readBackBuffer, called on
	// the output thread after the present() whose params had `capture_raw` set; false when that present() made no copy.
	virtual bool readRawFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height)
	{
		(void)bgra;
		(void)width;
		(void)height;
		return false;
	}
	// Frame generation (x2). The presenter owns the generator.
	// setFrameGeneration(true) asks for it: the generator may be built later, when the frame size is
	// known; it returns false, with *error, when it cannot be built now. frameGenerationOn() is true only
	// while the generator runs; frameGenerationError() is the reason it stopped or could not start (empty
	// otherwise). After an acquire() with the generator running, displayFrames() is 2 (present with
	// `generated` first, then the frame itself) or 1 (the first frame after a start, or no generator).
	virtual bool setFrameGeneration(bool on, std::string *error)
	{
		(void)on;
		if (error)
			*error = "This renderer does not support frame generation.";
		return false;
	}
	virtual bool frameGenerationOn() const { return false; }
	virtual std::string frameGenerationError() const { return std::string(); }
	virtual uint32_t displayFrames() const { return 1; }
	// Blocks until the swap chain can take another frame without queueing it behind one still waiting, or
	// until timeout_ms has passed (a timeout is not an error). True when the swap chain was ready or the
	// presenter does not wait, false when timeout_ms passed first. Called by the output thread before every
	// present(); the default does not wait.
	virtual bool waitForPace(uint32_t timeout_ms) { (void)timeout_ms; return true; }
	// Display times, for statistics. pollDisplayed is true, with *shown, when the newest present that has
	// reached the screen is one it did not report before. Only the newest is known: a caller that wants
	// every present asks more often than the monitor refreshes. lastPresentCount is the swap chain's
	// running count of the last successful present() (0: unknown), the number pollDisplayed reports for
	// that present later. Output thread only; the defaults report nothing.
	virtual bool pollDisplayed(DisplayedPresent *shown) { (void)shown; return false; }
	virtual uint32_t lastPresentCount() const { return 0; }
	virtual double lastGenerateMs() const { return 0.0; } // the generator's time for the last acquire()
	// Scaling (core/scaling.h), output thread only: the filter the last present() drew with and whether that was
	// Lanczos standing in for a filter that only enlarges; the newest graphics-card time of a present's scaling
	// draws that was not taken yet (its filter and ms); and a filter that could not be built during a present()
	// (Bilinear was drawn instead), one report per call, oldest first, each failure once.
	virtual ScalingFilter scalingFilterUsed() const { return ScalingFilter::Bilinear; }
	virtual bool scalingFellBack() const { return false; }
	virtual bool takeScalingTime(ScalingFilter *filter, double *ms)
	{
		(void)filter;
		(void)ms;
		return false;
	}
	virtual bool takeScalingFailure(ScalingFilter *filter, std::string *text)
	{
		(void)filter;
		(void)text;
		return false;
	}
	// Compile ahead (plan 8), output thread: the scaling filter chosen now. The presenter starts building its shaders (and
	// Lanczos's, for a filter that only enlarges) on a worker thread and returns at once; until they are ready the presents
	// draw Bilinear. Called when a filter is chosen and after every build of the output. The default does nothing.
	virtual void prepareScaling(ScalingFilter chosen) { (void)chosen; }
	// Repeat detection (plan 8), output thread: while it is on (or while Adaptive runs, Task 6), each acquire() compares the
	// new picture with the one acquired before it on the graphics card; repeatFigures gives the figures of the last acquire()
	// (false when nothing was compared: the first picture, a new size, detection off or not built yet). The defaults detect nothing.
	virtual void setRepeatDetection(bool on) { (void)on; }
	virtual bool repeatFigures(BlockDiffFigures *figures)
	{
		(void)figures;
		return false;
	}
	// Why repeat detection cannot work (its shader or the copy of the previous picture could not be made); empty while it
	// can, or is not asked for. Output thread.
	virtual std::string repeatError() const { return std::string(); }
	virtual const char *apiName() const = 0;
};

} // namespace yavcu
