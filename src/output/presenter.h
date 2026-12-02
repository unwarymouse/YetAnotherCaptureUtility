// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/crop.h"
#include "core/adaptive.h"
#include "core/frame_message.h"
#include "core/generator_quality.h"
#include "core/scaling.h"
#include "core/renderer.h"

namespace yavcu {

// A present that has reached the screen (see IPresenter::pollDisplayed).
struct DisplayedPresent {
	uint32_t present_count = 0; // the swap chain's running count of that present (IPresenter::lastPresentCount)
	uint64_t display_ns = 0;    // NowNs() clock: the vertical blank it was shown at
};

// A row read back for the checks (IPresenter::setRowProbe): the tag it was read for, and the test pattern's bar there.
struct RowProbe {
	uint64_t tag = 0;     // a kept frame's id with kProbeFrameTag set, or a present's tag (prepareAdaptive)
	double edge_x = -1.0; // RisingEdge of the green channel at kBarLevel (core/adaptive.h); -1 when there is none
};
constexpr uint64_t kProbeFrameTag = 1ull << 63;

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
	// Adaptive (plan 8): draw the picture of the last prepareAdaptive() instead of the frame.
	bool adaptive = false;
};

class IPresenter {
public:
	virtual ~IPresenter() = default;
	// (Re)creates the device and the swap chain on the window. May be called again to recover.
	virtual bool init(void *hwnd, std::string *error) = 0;
	virtual bool openRing(const RingInfo &ring, std::string *error) = 0;
	// After a successful openRing, outside the producer's ring lock: the work for a new frame size that does not need the
	// ring's handles (the history, the generators), so the capture's graphics thread is never held up by it.
	virtual void finishRingOpen() {}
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
	// The last present() found the window occluded (DXGI_STATUS_OCCLUDED: minimized, or the PC locked): nothing was shown, and
	// the swap chain takes the next present at once. Output thread only.
	virtual bool occluded() const { return false; }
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
	// Repeat detection (plan 8), output thread: while it is on (or while Adaptive runs, Task 6), each acquire() starts the
	// comparison of the new picture with the one acquired before it on the graphics card and returns without waiting for it
	// (at most RepeatDetector::kMaxPending are pending; one more waits for the oldest). takeRepeatResult gives the results
	// in the order of the acquires, each once it has come back, without waiting: false while the oldest is not back, or none
	// is left. `picture` counts the successful acquire() calls since the presenter was made (the one it belongs to);
	// `compared` is false when nothing was compared (the first picture, a new size, detection not built yet), which makes it
	// a new frame. repeatPending: results not back yet. The defaults detect nothing.
	struct RepeatResult {
		uint64_t picture = 0;
		bool compared = false;
		BlockDiffFigures figures;
	};
	virtual void setRepeatDetection(bool on) { (void)on; }
	virtual bool takeRepeatResult(RepeatResult *result)
	{
		(void)result;
		return false;
	}
	virtual uint32_t repeatPending() const { return 0; }
	// The number of the last successful acquire() (the `picture` its repeat result will carry); 0 before the first.
	virtual uint64_t lastAcquireSerial() const { return 0; }
	// Why repeat detection cannot work (its shader or the copy of the previous picture could not be made); empty while it
	// can, or is not asked for. Output thread.
	virtual std::string repeatError() const { return std::string(); }
	// Adaptive frame generation (plan 8), output thread. The presenter owns the program's own generator, the repeat detector
	// and a history of kAdaptiveHistory textures. setAdaptive(true) asks for them: built when the frame size is known (their
	// shaders compiled ahead); adaptiveReady() is true once all are ready; a failure is told by frameGenerationError().
	// adaptiveEpoch() changes whenever the history is made again (a new size, a new device): the timeline must start again.
	virtual void setAdaptive(bool on) { (void)on; }
	virtual bool adaptiveReady() const { return false; }
	virtual uint32_t adaptiveEpoch() const { return 0; }
	// Keeps the picture of the last repeat result taken (takeRepeatResult; its acquire() kept it in a provisional slot of the
	// history while its result was pending) as the game's new frame `id`; the newest kAdaptiveHistory are kept. False when not
	// ready or that picture has no slot (it was acquired before Adaptive was ready).
	virtual bool keepNewFrame(uint64_t id)
	{
		(void)id;
		return false;
	}
	// Makes the picture the next present(adaptive) draws: a kept frame, the frame at t between two kept frames, or (Nothing)
	// the last acquired picture. probe_tag != 0 reads the probe row of it (setRowProbe). False when it could not: the last
	// acquired picture is drawn then.
	virtual bool prepareAdaptive(const AdaptiveShow &show, uint64_t probe_tag)
	{
		(void)show;
		(void)probe_tag;
		return false;
	}
	// The generator's graphics-card time per made frame (FrameGenerator::setTiming, takeGpuTime): *new_pair says whether that
	// frame computed its pair's motion fields.
	virtual void setGeneratorTiming(bool on) { (void)on; }
	virtual bool takeGeneratorTime(double *ms, bool *new_pair)
	{
		(void)ms;
		(void)new_pair;
		return false;
	}
	// The program's own generator's Flow Scale and Performance Mode (plan 20, FrameGenerator::setQuality), output thread: taken
	// at its next pair and kept across init(). The default does nothing.
	virtual void setGeneratorQuality(const GeneratorQuality &quality) { (void)quality; }
	// Checks: row `row` (-1: none) of each kept frame and of each prepared picture is read back without waiting; takeRowProbe
	// gives the next one that came back.
	virtual void setRowProbe(int row) { (void)row; }
	virtual bool takeRowProbe(RowProbe *probe)
	{
		(void)probe;
		return false;
	}
	// The waitable object the swap chain signals when it can take a frame (waitForPace waits on it); null without one.
	virtual void *paceHandle() const { return nullptr; }
	// DXGI_PRESENT_ALLOW_TEARING may be used (plan 18); any thread after a build.
	virtual bool tearingAllowed() const { return false; }
	// Checks: how many textures the scaling chain has created since the presenter was made. From any thread.
	virtual uint64_t scalingTexturesMade() const { return 0; }
	// Video > Renderer (plan 16). setRenderer: the renderer the next init builds, called by the output stage before an init (on
	// the thread that inits) when the choice was made anew. rendererInUse: the renderer of the device the last init adopted, set
	// when the device is adopted and before what lives on it (the scaling chain) is built, so after an init that failed there it
	// names the renderer that was tried; from any thread. The defaults: Direct3D 11 only.
	virtual void setRenderer(Renderer wanted) { (void)wanted; }
	virtual Renderer rendererInUse() const { return Renderer::D3D11; }
	// A fallback from Direct3D 12 or 10 to Direct3D 11 since the last call: true once per fallback, with its reason (plan 16) and
	// the renderer that failed (plan 19; *failed is left alone by the default and when null).
	virtual bool takeRendererFallback(std::string *reason, Renderer *failed = nullptr)
	{
		(void)reason;
		(void)failed;
		return false;
	}
	// True once after openRing failed in a way only a new init mends (the capture's frames would not open on Direct3D 12): the
	// stage builds the output again at once (plan decision 3).
	virtual bool takeRebuildNeeded() { return false; }
	// Checks: Direct3D 12 fails at that point at every init or ring opening until called with None.
	virtual void failRendererForCheck(RendererFailPoint point) { (void)point; }
	virtual const char *apiName() const = 0;
};

} // namespace yavcu
