// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest.h"
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "app/foreground_watch.h"
#include "core/foreground_guard.h"
#include "app/selftest_common.h"
#include "app/selftest_framegen.h"
#include "app/selftest_adaptive.h"
#include "app/selftest_scaling.h"
#include "app/selftest_shader_cache.h"
#include "app/selftest_renderer.h"
#include "app/selftest_driver.h"
#include "app/selftest_gpu.h"
#include "app/selftest_limit.h"
#include "app/selftest_filters.h"
#include "app/selftest_preview.h"
#include "app/selftest_record.h"
#include "app/selftest_sync.h"
#include "core/clock.h"
#include "core/crop.h"
#include "core/geometry.h"
#include "core/pace_catch_up.h"
#include "core/pace_trace.h"
#include "core/renderer.h"
#include "engine/check_silence.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/d3d11_presenter.h"
#include "output/frame_generator.h"
#include "output/monitor.h"
#include "output/output_stage.h"
#include "output/shader_cache.h"

namespace yavcu {
namespace {

FILE *g_report = nullptr;
int g_failures = 0;
std::mutex g_line_mutex; // the output thread's log function writes lines too

} // namespace

namespace selftest {

void Line(const char *text)
{
	std::lock_guard<std::mutex> lock(g_line_mutex);
	std::printf("%s\n", text);
	std::fflush(stdout);
	if (g_report) {
		std::fprintf(g_report, "%s\n", text);
		std::fflush(g_report);
	}
	ForegroundWatch::setContext(text);
}

void Line(const std::string &text)
{
	Line(text.c_str());
}

void Check(bool ok, const char *what)
{
	char line[512];
	std::snprintf(line, sizeof(line), "[%s] %s", ok ? "PASS" : "FAIL", what);
	Line(line);
	if (!ok)
		++g_failures;
}

void Check(bool ok, const std::string &what)
{
	Check(ok, what.c_str());
}

void PumpFor(DWORD ms)
{
	const DWORD start = GetTickCount();
	while (GetTickCount() - start < ms) {
		MSG msg;
		while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
		Sleep(5);
	}
}

bool Near(int value, int target)
{
	return std::abs(value - target) <= 3;
}

bool CapturePicture(OutputStage &stage, Picture *picture)
{
	return stage.captureFrame(&picture->bgra, &picture->width, &picture->height, 2000) && picture->width &&
	       picture->height;
}

bool IsBackground(const uint8_t *p)
{
	return Near(p[0], 64) && Near(p[1], 128) && Near(p[2], 192);
}

bool IsWhite(const uint8_t *p)
{
	return Near(p[0], 255) && Near(p[1], 255) && Near(p[2], 255);
}

bool IsBlack(const uint8_t *p)
{
	return p[0] <= 3 && p[1] <= 3 && p[2] <= 3;
}

std::string PixelText(const Picture &picture, uint32_t x, uint32_t y)
{
	const uint8_t *p = picture.at(x, y);
	char text[96];
	std::snprintf(text, sizeof(text), "(%u,%u) B=%d G=%d R=%d", x, y, p[0], p[1], p[2]);
	return text;
}

} // namespace selftest

namespace {

using namespace selftest;

int Finish()
{
	const std::string sound = yavcu::CheckSoundLine(); // plan 22: whether the self-test's sound was silent, and how many buffers
	if (!sound.empty())
		Line(sound);
	Line(g_failures ? "RESULT: FAIL" : "RESULT: PASS");
	std::lock_guard<std::mutex> lock(g_line_mutex);
	if (g_report)
		std::fclose(g_report);
	g_report = nullptr;
	return g_failures ? 1 : 0;
}

// Ends the process with a FAIL report when a stop() call has not returned in time, so a deadlock
// shows up as a failed check instead of a hung test.
class StopWatchdog {
public:
	explicit StopWatchdog(DWORD limit_ms = 10000,
			      const char *what = "stop() returns (it had not returned after 10 seconds)")
		: done_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
	{
		thread_ = std::thread([this, limit_ms, what] {
			if (WaitForSingleObject(done_, limit_ms) == WAIT_TIMEOUT) {
				Check(false, what);
				Line("RESULT: FAIL");
				TerminateProcess(GetCurrentProcess(), 3);
			}
		});
	}
	~StopWatchdog()
	{
		SetEvent(done_);
		thread_.join();
		CloseHandle(done_);
	}

private:
	HANDLE done_;
	std::thread thread_;
};

} // namespace

namespace selftest {

// One line with every loss counter of a measuring period.
void LossLine(const char *period, uint64_t handed_off, uint64_t presented, uint64_t dropped,
	      const IFrameSource::SourceLoss &before, const IFrameSource::SourceLoss &after)
{
	char line[512];
	std::snprintf(line, sizeof(line),
		      "loss (%s): %llu handed off, %llu presented, %llu dropped by the output, %llu skipped, %llu late, "
		      "%llu upstream gaps",
		      period, (unsigned long long)handed_off, (unsigned long long)presented, (unsigned long long)dropped,
		      (unsigned long long)(after.skipped - before.skipped), (unsigned long long)(after.late - before.late),
		      (unsigned long long)(after.upstream_gaps - before.upstream_gaps));
	Line(line);
}

// One line with the display figures of a measuring period (OutputStage::setDisplayTiming).
void DisplayLine(const char *period, const StatsSnapshot &stats)
{
	char line[512];
	std::snprintf(line, sizeof(line),
		      "display (%s): %llu presents timed on the screen, %llu missed, interval %.2f ms, jitter %.2f ms, "
		      "pickup to screen %.2f ms, %llu waits timed out",
		      period, (unsigned long long)stats.displayed, (unsigned long long)stats.display_missed,
		      stats.display_interval_ms, stats.display_jitter_ms, stats.display_delay_ms,
		      (unsigned long long)stats.pace_timeouts);
	Line(line);
}

} // namespace selftest

namespace {

bool RowIs(const Picture &picture, uint32_t y, bool (*test)(const uint8_t *))
{
	for (uint32_t x = 0; x < picture.width; ++x)
		if (!test(picture.at(x, y)))
			return false;
	return true;
}

// The captures CheckPresentedPicture and CheckCropAndVsync take at most for a frame with the pattern's whole white bar.
constexpr uint32_t kBarCaptures = 6;

// The pattern's white bar (40 pixels) is whole in row y: it is not cut by the right edge (the last pixel is not white, or the
// pixel 40 from the end is white too, so the bar ends at the edge).
bool WholeBar(const Picture &picture, uint32_t y)
{
	return picture.width >= 40 && (!IsWhite(picture.at(picture.width - 1, y)) || IsWhite(picture.at(picture.width - 40, y)));
}

} // namespace

namespace selftest {

// What the window shows: the presented back buffer, not the presenter's private copy.
void CheckPresentedPicture(OutputStage &stage)
{
	// The window's 16:9 size. The pattern's white bar, 40 pixels wide, moves 8 pixels a frame and is cut at the right edge
	// for a few frames (it does not wrap); such a frame is replaced by the next one. A frame is judged once the whole bar is in
	// it: the last pixel of the row is not white, or the bar ends there (the pixel 40 from the end is white too). Bug sweep 5's
	// D2: with three captures and the last pixel alone, a first capture of the bar at 600, 608 or 616 ended on a cut bar of 24,
	// 16 or 8 pixels, about 4 % of the runs; the cut frames come at most four in a row, so up to six are taken.
	Picture picture;
	bool captured = false;
	uint32_t white = 0, row = 0, attempt = 0;
	while (attempt < kBarCaptures) {
		++attempt;
		captured = CapturePicture(stage, &picture);
		if (!captured)
			break;
		row = picture.height * 3 / 4;
		white = 0;
		for (uint32_t x = 0; x < picture.width; ++x)
			white += IsWhite(picture.at(x, row)) ? 1 : 0;
		if (WholeBar(picture, row))
			break; // the bar is not cut by the right edge: this frame is judged
	}
	char line[512];
	if (captured) {
		std::snprintf(line, sizeof(line),
			      "presented picture %ux%u (capture %u of at most 6): pixel %s; row %u: %u of %u pixels white",
			      picture.width, picture.height, attempt,
			      PixelText(picture, picture.width / 10, picture.height / 10).c_str(), row, white, picture.width);
		Line(line);
	} else {
		Line("presented picture: no frame was captured within 2 seconds");
	}
	Check(captured && picture.width == 640 && picture.height == 360,
	      "the presented picture is 640x360, the back buffer's size");
	Check(captured && IsBackground(picture.at(picture.width / 10, picture.height / 10)),
	      "the presented picture has the pattern's background colour at 10 % of its width and height");
	Check(captured && white * 20 >= picture.width && white * 100 <= picture.width * 15,
	      "the lower half of the presented picture has a white bar (5 to 15 % of the row at 75 % of the height)");

	// A 4:3 back buffer: with keep-aspect black bars above and below, without it the picture fills it.
	stage.resize(400, 300);
	stage.setKeepAspect(true);
	PumpFor(300);
	Picture bars;
	const bool bars_captured = CapturePicture(stage, &bars) && bars.width == 400 && bars.height == 300;
	// Where the 640x360 picture lies in the 400x300 back buffer: 400x225 at (0,37).
	const Rect fit = FitRect(640, 360, 400, 300, true);
	const uint32_t first_row = (uint32_t)fit.y;
	bool edges = false;
	if (bars_captured) {
		edges = first_row >= 1 && IsBackground(bars.at((uint32_t)fit.x, first_row)) &&
			IsBackground(bars.at((uint32_t)(fit.x + fit.w - 1), first_row)) &&
			IsBlack(bars.at(bars.width / 2, first_row - 1));
		std::snprintf(line, sizeof(line),
			      "presented picture %ux%u with keep-aspect on: top row black %s, bottom row black %s, centre %s; "
			      "picture %dx%d at (%d,%d): first row %s and %s, row above %s",
			      bars.width, bars.height, RowIs(bars, 0, IsBlack) ? "yes" : "no",
			      RowIs(bars, bars.height - 1, IsBlack) ? "yes" : "no",
			      PixelText(bars, bars.width / 2, bars.height * 2 / 5).c_str(), fit.w, fit.h, fit.x, fit.y,
			      PixelText(bars, (uint32_t)fit.x, first_row).c_str(),
			      PixelText(bars, (uint32_t)(fit.x + fit.w - 1), first_row).c_str(),
			      first_row >= 1 ? PixelText(bars, bars.width / 2, first_row - 1).c_str() : "(none)");
		Line(line);
	} else {
		Line("presented picture with keep-aspect on: no 400x300 frame was captured within 2 seconds");
	}
	Check(bars_captured, "with keep-aspect on, the presented picture is 400x300, the resized back buffer's size");
	Check(bars_captured && RowIs(bars, 0, IsBlack) && RowIs(bars, bars.height - 1, IsBlack),
	      "in a 400x300 back buffer with keep-aspect on, the top and bottom rows are black bars");
	Check(edges, "in a 400x300 back buffer with keep-aspect on, the picture's first row has the background colour at "
		     "both ends and the row above it is black (a 400x225 picture at (0,37))");
	Check(bars_captured && IsBackground(bars.at(bars.width / 2, bars.height * 2 / 5)),
	      "in a 400x300 back buffer with keep-aspect on, the centre has the background colour");

	stage.setKeepAspect(false);
	PumpFor(300);
	Picture filled;
	const bool filled_captured = CapturePicture(stage, &filled);
	Check(filled_captured && filled.width == 400 && filled.height == 300,
	      "with keep-aspect off, the presented picture is 400x300, the resized back buffer's size");
	if (filled_captured) {
		std::snprintf(line, sizeof(line), "presented picture %ux%u with keep-aspect off: top row %s, pixel %s",
			      filled.width, filled.height, RowIs(filled, 0, IsBackground) ? "background" : "not background",
			      PixelText(filled, filled.width / 10, 0).c_str());
		Line(line);
	} else {
		Line("presented picture with keep-aspect off: no frame was captured within 2 seconds");
	}
	Check(filled_captured && RowIs(filled, 0, IsBackground),
	      "in a 400x300 back buffer with keep-aspect off, the top row has the background colour");
}

} // namespace selftest

namespace {

// Pixels of a row that are white.
uint32_t WhiteInRow(const Picture &picture, uint32_t y)
{
	uint32_t white = 0;
	for (uint32_t x = 0; x < picture.width; ++x)
		white += IsWhite(picture.at(x, y)) ? 1 : 0;
	return white;
}

// The crop and VSync off, on the 640x360 pattern (white bar in the lower half). Leaves the stage as it found
// it: crop none, VSync on, the 400x300 back buffer with keep-aspect off that CheckPresentedPicture leaves.
void CheckCropAndVsync(OutputStage &stage)
{
	char line[512];
	stage.resize(640, 360);
	stage.setKeepAspect(false);
	PumpFor(300);

	// The lower half cropped away: the picture left is the upper half, stretched over the back buffer.
	stage.setCrop(Crop{0, 0, 0, 180});
	PumpFor(300);
	Picture cropped;
	const bool cropped_captured = CapturePicture(stage, &cropped) && cropped.width == 640 && cropped.height == 360;
	const uint32_t row = cropped.height * 3 / 4;
	Check(cropped_captured && WhiteInRow(cropped, row) == 0 &&
		      IsBackground(cropped.at(cropped.width / 10, row)),
	      "with the lower half cropped away, the presented picture has no white bar");
	if (cropped_captured) {
		std::snprintf(line, sizeof(line),
			      "cropped picture %ux%u, keep-aspect off: row %u has %u white pixels, pixel %s",
			      cropped.width, cropped.height, row, WhiteInRow(cropped, row),
			      PixelText(cropped, cropped.width / 10, row).c_str());
		Line(line);
	} else {
		Line("cropped picture: no 640x360 frame was captured within 2 seconds");
	}

	// The same picture: rows 0..179 are kept, the last kept row (179) lies directly above the white bar (rows 180..359),
	// and the 180 rows are stretched over the 360 of the back buffer. Where the bar is cut by the picture's edge,
	// the bottom row has to stay the background colour; a sampler that reaches over the edge mixes in white.
	// The bar covers 40 pixels of a row, so the whole row is judged, not only the three printed pixels.
	if (cropped_captured) {
		const uint32_t last = cropped.height - 1;
		std::snprintf(line, sizeof(line),
			      "cropped picture, bottom row %u: pixel %s at 10 %%, %s at 50 %%, %s at 90 %% of the width; "
			      "whole row background %s",
			      last, PixelText(cropped, cropped.width / 10, last).c_str(),
			      PixelText(cropped, cropped.width / 2, last).c_str(),
			      PixelText(cropped, cropped.width * 9 / 10, last).c_str(),
			      RowIs(cropped, last, IsBackground) ? "yes" : "no");
		Line(line);
	}
	Check(cropped_captured && IsBackground(cropped.at(cropped.width / 10, cropped.height - 1)) &&
		      IsBackground(cropped.at(cropped.width / 2, cropped.height - 1)) &&
		      IsBackground(cropped.at(cropped.width * 9 / 10, cropped.height - 1)) &&
		      RowIs(cropped, cropped.height - 1, IsBackground),
	      "at a crop edge next to the white bar, the picture's last row is not mixed with the row that was cut away");

	// With keep-aspect the 640x180 picture is fitted as 640x180 centred in 640x360: y 90..269.
	stage.setKeepAspect(true);
	PumpFor(300);
	Picture bars;
	const bool bars_captured = CapturePicture(stage, &bars) && bars.width == 640 && bars.height == 360;
	Check(bars_captured && RowIs(bars, 0, IsBlack) && RowIs(bars, bars.height - 1, IsBlack) &&
		      IsBackground(bars.at(bars.width / 10, bars.height / 2)),
	      "with the lower half cropped away and keep-aspect on, black bars are above and below");
	if (bars_captured) {
		std::snprintf(line, sizeof(line),
			      "cropped picture %ux%u, keep-aspect on: top row black %s, bottom row black %s, centre %s",
			      bars.width, bars.height, RowIs(bars, 0, IsBlack) ? "yes" : "no",
			      RowIs(bars, bars.height - 1, IsBlack) ? "yes" : "no",
			      PixelText(bars, bars.width / 10, bars.height / 2).c_str());
		Line(line);
	}

	// More than the picture has: clamped to 16 pixels of width, and the output goes on.
	stage.setCrop(Crop{600, 0, 600, 0});
	PumpFor(300);
	Picture tiny;
	const bool tiny_captured = CapturePicture(stage, &tiny) && tiny.width == 640 && tiny.height == 360;
	// With keep-aspect on, the clamped picture is a 16x360 column centred in the back buffer (x 312..327).
	if (tiny_captured) {
		std::snprintf(line, sizeof(line), "crop larger than the picture: centre pixel %s, pixel at the left edge %s",
			      PixelText(tiny, 320, 180).c_str(), PixelText(tiny, 0, 180).c_str());
		Line(line);
	}
	Check(tiny_captured && !IsBlack(tiny.at(320, 180)) && IsBlack(tiny.at(0, 180)),
	      "a crop larger than the picture leaves a picture and no error");

	// The upper half cropped away: the lower half, with the white bar, is stretched over the back buffer. A source
	// row y in 180..359 lands at about (y - 180) * 2, so the bar covers the whole picture height. Source row 180,
	// the bar's first row, lands in row 0; with the crop ignored row 0 would show the background only, and row 180
	// holds the bar either way. A frame in which the moving bar is cut by the picture's edge is replaced, at most
	// three captures.
	stage.setCrop(Crop{0, 180, 0, 0});
	stage.setKeepAspect(false);
	PumpFor(300);
	bool lower_captured = false;
	uint32_t lower_row = 0, lower_white_top = 0, lower_white_mid = 0;
	for (int attempt = 0; attempt < 3; ++attempt) {
		Picture lower;
		lower_captured = CapturePicture(stage, &lower) && lower.width == 640 && lower.height == 360;
		if (!lower_captured)
			break;
		lower_row = lower.height / 2; // source row 270
		lower_white_top = WhiteInRow(lower, 0);
		lower_white_mid = WhiteInRow(lower, lower_row);
		if (lower_white_top > 0 && lower_white_mid > 0)
			break;
	}
	if (lower_captured) {
		std::snprintf(line, sizeof(line),
			      "upper half cropped away, keep-aspect off: row 0 has %u white pixels, row %u has %u",
			      lower_white_top, lower_row, lower_white_mid);
		Line(line);
	} else {
		Line("upper half cropped away: no 640x360 frame was captured within 2 seconds");
	}
	Check(lower_captured && lower_white_top > 0 && lower_white_mid > 0,
	      "with the upper half cropped away, the white bar is still in the picture, from its first row at the top");

	// No crop again: the white bar is back (a frame with the bar cut by the right edge is replaced, at most six captures, as in
	// CheckPresentedPicture).
	stage.setCrop(Crop{});
	stage.setKeepAspect(false);
	PumpFor(300);
	uint32_t white = 0, white_row = 0;
	bool back_captured = false;
	for (uint32_t attempt = 0; attempt < kBarCaptures; ++attempt) {
		Picture again;
		back_captured = CapturePicture(stage, &again);
		if (!back_captured)
			break;
		white_row = again.height * 3 / 4;
		white = WhiteInRow(again, white_row);
		if (WholeBar(again, white_row))
			break;
	}
	std::snprintf(line, sizeof(line), "no crop again: row %u has %u white pixels", white_row, white);
	Line(line);
	Check(back_captured && white * 20 >= 640 && white * 100 <= 640 * 15,
	      "without a crop the white bar is back");

	// VSync off for 1.5 seconds on the 30 fps pattern: the frames keep flowing and none is dropped.
	const StatsSnapshot before = stage.stats();
	stage.setVsync(false);
	PumpFor(1500);
	const StatsSnapshot after = stage.stats();
	stage.setVsync(true);
	const uint64_t presented = after.presented - before.presented;
	const uint64_t dropped = after.dropped - before.dropped;
	std::snprintf(line, sizeof(line), "VSync off, 1.5 seconds: %llu frames presented, %llu dropped",
		      (unsigned long long)presented, (unsigned long long)dropped);
	Line(line);
	Check(presented >= 40 && dropped == 0, "with VSync off the frames keep flowing and none is dropped");

	stage.setCrop(Crop{});
	stage.resize(400, 300);
	stage.setKeepAspect(false);
	PumpFor(300);
}

// Wraps the real presenter and fails on request, so the output stage's recovery can be checked.
class FlakyPresenter final : public IPresenter {
public:
	explicit FlakyPresenter(std::unique_ptr<IPresenter> inner)
		: inner_(std::move(inner)), init_entered_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
	{
	}
	~FlakyPresenter() override { CloseHandle(init_entered_); }

	// Set on the check's thread; read on the output thread.
	void failNextPresent() { fail_presents_ = 1; }
	void failNextInits(int count) { fail_inits_ = count; }
	// From now on, every init first signals initEntered() and then sends `message` to `hwnd`.
	void sendFromInit(HWND hwnd, UINT message)
	{
		send_hwnd_ = hwnd;
		send_message_ = message;
		ResetEvent(init_entered_);
	}
	HANDLE initEntered() const { return init_entered_; }
	bool failuresUsed() const { return fail_presents_ == 0 && fail_inits_ == 0; }

	bool init(void *hwnd, std::string *error) override
	{
		if (HWND target = send_hwnd_.load()) {
			SetEvent(init_entered_);
			SendMessageW(target, send_message_.load(), 0, 0);
		}
		if (fail_inits_ > 0) {
			--fail_inits_;
			if (error)
				*error = "The self-test made init fail.";
			return false;
		}
		return inner_->init(hwnd, error);
	}
	bool openRing(const RingInfo &ring, std::string *error) override { return inner_->openRing(ring, error); }
	void finishRingOpen() override { inner_->finishRingOpen(); }
	bool acquire(uint32_t slot) override { return inner_->acquire(slot); }
	bool present(const PresentParams &params) override
	{
		if (fail_presents_ > 0) {
			--fail_presents_;
			return false;
		}
		return inner_->present(params);
	}
	bool resize(uint32_t width, uint32_t height) override { return inner_->resize(width, height); }
	bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) override { return inner_->readPixel(x, y, bgra); }
	bool readBackBuffer(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override
	{
		return inner_->readBackBuffer(bgra, width, height);
	}
	bool readRawFrame(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override
	{
		return inner_->readRawFrame(bgra, width, height);
	}
	bool waitForPace(uint32_t timeout_ms) override { return inner_->waitForPace(timeout_ms); }
	bool tearingAllowed() const override { return inner_->tearingAllowed(); }
	bool pollDisplayed(DisplayedPresent *shown) override { return inner_->pollDisplayed(shown); }
	uint32_t lastPresentCount() const override { return inner_->lastPresentCount(); }
	ScalingFilter scalingFilterUsed() const override { return inner_->scalingFilterUsed(); }
	bool scalingFellBack() const override { return inner_->scalingFellBack(); }
	bool takeScalingTime(ScalingFilter *filter, double *ms) override { return inner_->takeScalingTime(filter, ms); }
	bool takeScalingFailure(ScalingFilter *filter, std::string *text) override
	{
		return inner_->takeScalingFailure(filter, text);
	}
	void prepareScaling(ScalingFilter filter) override { inner_->prepareScaling(filter); }
	const char *apiName() const override { return inner_->apiName(); }
	void setRenderer(Renderer wanted) override { inner_->setRenderer(wanted); }
	Renderer rendererInUse() const override { return inner_->rendererInUse(); }
	bool takeRendererFallback(std::string *reason, Renderer *failed = nullptr) override
	{
		return inner_->takeRendererFallback(reason, failed);
	}
	bool takeRebuildNeeded() override { return inner_->takeRebuildNeeded(); }
	void failRendererForCheck(RendererFailPoint point) override { inner_->failRendererForCheck(point); }

private:
	std::unique_ptr<IPresenter> inner_;
	std::atomic<int> fail_presents_{0};
	std::atomic<int> fail_inits_{0};
	std::atomic<HWND> send_hwnd_{nullptr};
	std::atomic<UINT> send_message_{0};
	HANDLE init_entered_;
};

UINT g_ping_message = 0;          // registered private message the recovery window counts
std::atomic<int> g_ping_count{0}; // window thread only, atomic for the report

LRESULT CALLBACK RecoveryWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (g_ping_message && message == g_ping_message) {
		++g_ping_count;
		return 0;
	}
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

// The output stage's recovery, pinned with a presenter that fails on request: one failed present,
// then two failed rebuilds; and a stop() while init sends a message to the window.
void CheckRecovery(IFrameSource &frames, HINSTANCE instance, Renderer renderer)
{
	g_ping_message = RegisterWindowMessageW(L"YavcuSelfTestPing");
	WNDCLASSW wc = {};
	wc.lpfnWndProc = RecoveryWindowProc;
	wc.hInstance = instance;
	wc.lpszClassName = L"YavcuSelfTestRecovery";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU self-test recovery", WS_POPUP, 720, 60,
				    640, 360, nullptr, nullptr, instance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);

	auto flaky_owned = std::make_unique<FlakyPresenter>(std::make_unique<D3D11Presenter>());
	FlakyPresenter *flaky = flaky_owned.get();
	OutputStage stage(frames, std::move(flaky_owned));
	stage.setRenderer(renderer);
	std::mutex texts_mutex;
	std::vector<std::string> texts;
	stage.setLog([&](const std::string &text) {
		{
			std::lock_guard<std::mutex> lock(texts_mutex);
			texts.push_back(text);
		}
		Line("recovery output log: " + text);
	});
	std::string error;
	const bool started = stage.start(hwnd, &error);
	if (!started)
		Line("recovery output error: " + error);
	Check(started, "the output with the failing presenter starts");
	if (!started) {
		DestroyWindow(hwnd);
		return;
	}
	PumpFor(1000);
	const uint64_t presented_before = stage.stats().presented;

	// One failed present, then two failed rebuilds; the stage tries again once a second.
	flaky->failNextInits(2);
	flaky->failNextPresent();
	const uint64_t start_ns = NowNs();
	bool error_seen = false;
	bool recovered = false;
	bool used_seen = false;
	uint64_t presented_when_used = 0;
	uint64_t recovered_ms = 0;
	while (NowNs() - start_ns < 4'000'000'000ull) {
		PumpFor(20);
		error_seen = error_seen || !stage.lastError().empty();
		const uint64_t presented = stage.stats().presented;
		if (!used_seen && flaky->failuresUsed()) {
			used_seen = true;
			presented_when_used = presented;
		} else if (used_seen && presented >= presented_when_used + 5) {
			recovered = true;
			recovered_ms = (NowNs() - start_ns) / 1'000'000ull;
			break;
		}
	}
	PumpFor(200);
	const std::string last_error = stage.lastError();
	std::vector<std::string> logged;
	{
		std::lock_guard<std::mutex> lock(texts_mutex);
		logged = texts;
	}
	bool distinct = true;
	for (size_t i = 0; i < logged.size(); ++i)
		for (size_t j = i + 1; j < logged.size(); ++j)
			distinct = distinct && logged[i] != logged[j];
	char line[512];
	std::snprintf(line, sizeof(line),
		      "recovery: %llu presented before; frames presented again %s%llu ms after the failures were set; "
		      "last error seen in between: %s; last error at the end: \"%s\"; log calls: %zu",
		      (unsigned long long)presented_before, recovered ? "" : "not within 4000 ms, ",
		      (unsigned long long)(recovered ? recovered_ms : 4000), error_seen ? "yes" : "no", last_error.c_str(),
		      logged.size());
	Line(line);
	Check(recovered, "after a failed present and two failed rebuilds, frames are presented again within 4 seconds");
	Check(error_seen, "lastError() reports the failure while the output recovers");
	Check(last_error.empty(), "lastError() is empty once frames are presented again");
	Check(logged.size() == 2 && distinct,
	      "the log function was called once for each distinct failure text (the failed present, the failed init)");

	// stop() while init, on the output thread, sends a message to the window of this thread.
	flaky->sendFromInit(hwnd, g_ping_message);
	const int pings_before = g_ping_count;
	stage.rebuild();
	const bool entered = WaitForSingleObject(flaky->initEntered(), 3000) == WAIT_OBJECT_0; // no pumping here
	const uint64_t stop_start = NowNs();
	{
		StopWatchdog watchdog(5000, "stop() returns while init sends a message to the window (it had not returned "
					    "after 5 seconds)");
		stage.stop();
	}
	const uint64_t stop_ms = (NowNs() - stop_start) / 1'000'000ull;
	std::snprintf(line, sizeof(line),
		      "stop during an init that sends a window message: init entered %s, stop() returned after %llu ms, "
		      "private messages received by the window: %d",
		      entered ? "yes" : "no", (unsigned long long)stop_ms, g_ping_count - pings_before);
	Line(line);
	Check(entered && g_ping_count - pings_before == 1,
	      "stop() returns while init sends a message to the window, and the window receives it");
	DestroyWindow(hwnd);
}

} // namespace

int RunSelfTest(const std::string &report_path, Renderer renderer)
{
	g_failures = 0;
	if (fopen_s(&g_report, report_path.c_str(), "w") != 0 || !g_report) {
		g_report = nullptr;
		std::printf("The report file %s could not be opened.\n", report_path.c_str());
		return 1;
	}
	const ForegroundWatch foreground_watch;
	ForegroundGuard foreground_guard; // the whole run, on a thread of its own
	const ULONGLONG started_ms = GetTickCount64();

	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	// The shader cache (plan 11) on a folder of this run's own, set before anything compiles: it starts empty, so the
	// first compile of each shader is a miss and later starts of the same shader are hits. Removed at the end.
	const std::wstring cache_folder = std::filesystem::path(temp).wstring() + L"yavcu-selftest-cache-" + std::to_wstring(GetCurrentProcessId());
	std::error_code cache_ec;
	std::filesystem::remove_all(cache_folder, cache_ec);
	SetShaderCacheLog([](const std::string &text) { Line("shader cache log: " + text); });
	SetShaderCacheFolder(cache_folder);
	Engine engine;
	std::string error;
	const bool started = engine.start(std::string(temp) + "yavcu-selftest.log",
					  std::string(temp) + "yavcu-selftest\\plugin_config", &error);
	if (!started)
		Line(("engine error: " + error).c_str());
	Check(started, "engine starts");
	if (!started) {
		SetShaderCacheFolder(std::wstring());
		SetShaderCacheLog(nullptr);
		std::filesystem::remove_all(cache_folder, cache_ec);
		return Finish();
	}
	CheckShaderCache(); // the cache's basics, before the first section that compiles (selftest_shader_cache.cpp)
	const ShaderCacheCounts after_basics = ShaderCacheCountsForCheck();
	// The generator's kernels into the run's cache in the background, as the program warms them at its start (MainWindow), so
	// the first build of the program's own generator (the bench on Direct3D 11, the sync mark's Adaptive on every renderer) is
	// read from the cache (bug sweep 5's E1: CheckShaderCache compiles them only into folders of its own, and a cold build took 6
	// to 15 s, against the bench's 10 s wait and the sync mark's).
	WarmGeneratorShaders();

	WNDCLASSW wc = {};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"YavcuSelfTest";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU self-test", WS_POPUP, 60, 60, 640, 360,
				    nullptr, nullptr, wc.hInstance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);

	char line[512];
	// The rate as the output stage takes it (OutputStage::updateRefreshPeriod; bug sweep 5's D10): the exact rate where Windows
	// gives it, else the display settings' whole number, and the desktop's composition rate when it is within 1 Hz of that (a
	// 59.94 Hz mode is 59 in the display settings). Adaptive's target is judged against it.
	const double whole_hz = MonitorRefreshHz(hwnd);
	const double exact_hz = MonitorExactRefreshHz(hwnd);
	const double composition_hz = CompositionRefreshHz();
	double monitor_hz = exact_hz > 0.0 ? exact_hz : whole_hz;
	if (monitor_hz > 0.0 && composition_hz > 0.0 && std::abs(composition_hz - monitor_hz) < 1.0)
		monitor_hz = composition_hz;
	std::snprintf(line, sizeof(line),
		      "monitor refresh rate: %.3f Hz as the output stage takes it (display settings %.0f Hz, exact %.3f Hz, desktop "
		      "composed at %.3f Hz)",
		      monitor_hz, whole_hz, exact_hz, composition_hz);
	Line(line);
	Line(std::string("renderer: ") + RendererName(renderer));

	OutputStage stage(engine.tap(), std::make_unique<D3D11Presenter>());
	stage.setRenderer(renderer);
	// Every call is a failure; the clean part of the check must cause none.
	std::atomic<int> log_calls{0};
	stage.setLog([&log_calls](const std::string &text) {
		++log_calls;
		Line(("output log: " + text).c_str());
	});
	const bool stage_ok = stage.start(hwnd, &error);
	if (!stage_ok)
		Line(("output error: " + error).c_str());
	Check(stage_ok, std::string(RendererName(renderer)) + " output starts");
	Check(stage.rendererInUse() == renderer && std::string(stage.apiName()) == RendererName(renderer),
	      std::string("the output runs on ") + RendererName(renderer) + " (no fallback)");

	engine.setTestPattern(640, 360, 30);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !engine.sourceSize(&w, &h); ++i)
		PumpFor(20);
	Check(w == 640 && h == 360, "the test pattern reports 640x360");
	engine.setCanvasSize(640, 360);
	PumpFor(500); // settle after the canvas change

	// 3 seconds of frames, with the calls the window makes at different moments.
	const uint64_t handoffs_before = engine.tap().handoffs();
	const IFrameSource::SourceLoss loss_before = engine.frames().loss();
	stage.setDisplayTiming(true); // the display figures cover these 3 seconds
	const StatsSnapshot before = stage.stats();
	PumpFor(750);
	stage.resize(320, 180);
	PumpFor(750);
	stage.requestRedraw();
	PumpFor(750);
	stage.setKeepAspect(false);
	PumpFor(750);
	const uint64_t handoffs = engine.tap().handoffs() - handoffs_before;
	const IFrameSource::SourceLoss loss_after = engine.frames().loss();
	const StatsSnapshot after = stage.stats(); // read before stop
	stage.setDisplayTiming(false);
	const uint64_t presented = after.presented - before.presented;
	const uint64_t dropped = after.dropped - before.dropped;

	std::snprintf(line, sizeof(line),
		      "3 seconds: %llu frames handed off, %llu presented, %llu dropped, %.1f fps, jitter %.2f ms, delay %.2f ms, "
		      "frame tap: %llu skipped, %llu late, %llu upstream gaps",
		      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)dropped,
		      after.fps, after.jitter_ms, after.delay_ms,
		      (unsigned long long)(loss_after.skipped - loss_before.skipped),
		      (unsigned long long)(loss_after.late - loss_before.late),
		      (unsigned long long)(loss_after.upstream_gaps - loss_before.upstream_gaps));
	Line(line);
	LossLine("3 seconds at 30 fps", handoffs, presented, dropped, loss_before, loss_after);
	DisplayLine("3 seconds at 30 fps", after);
	Check(handoffs >= 80 && handoffs <= 100, "about 90 frames are handed off in 3 seconds");
	Check(presented >= 75, "at least 75 frames are presented in 3 seconds");
	Check(dropped <= 5, "at most 5 frames are dropped");
	Check(presented + dropped <= handoffs + 2, "no frame is counted twice");
	Check(loss_after.skipped == loss_before.skipped, "the frame tap skips no frame at 30 fps");
	Check(after.delay_ms < 50.0, "the mean delay from pickup to present is under 50 ms");

	// Recovery: tear the presenter down and build it again on the same window. The frames are counted from the moment the new
	// output is built (bug sweep 5's E2): counted from rebuild(), the 1.5 s also held the release, the new device and swap chain
	// (Direct3D 12 adds its 11-on-12 layer) and their first steps, so a build of about half a second under load left fewer than
	// 30 of the 45 frames. The build's time is printed; one of 1 s or more is logged by the output, which the clean run's log
	// line below judges. At 30 fps the second after the build has about 30 frames: at least 25.
	const uint64_t builds_before = stage.buildCount();
	const uint64_t rebuild_from_ns = NowNs();
	stage.rebuild();
	for (int i = 0; i < 150 && stage.buildCount() == builds_before; ++i)
		PumpFor(20);
	const bool built_again = stage.buildCount() > builds_before;
	const double build_ms = (double)(NowNs() - rebuild_from_ns) / 1e6;
	const StatsSnapshot built = stage.stats();
	PumpFor(1000);
	const StatsSnapshot rebuilt = stage.stats();
	const uint64_t presented_after_rebuild = rebuilt.presented - built.presented;
	const std::string last_error = stage.lastError();
	std::snprintf(line, sizeof(line),
		      "after rebuild: built again %s after %.0f ms (seen within 20 ms), %llu frames presented in the second after it, last "
		      "error: \"%s\"",
		      built_again ? "yes" : "no", build_ms, (unsigned long long)presented_after_rebuild, last_error.c_str());
	Line(line);
	Check(built_again && presented_after_rebuild >= 25,
	      "the output is built again within 3 s of a rebuild, and at least 25 frames are presented in the second after it");
	Check(last_error.empty(), "the output reports no error after the rebuild");

	// The picture as presented, at the window's size (the rebuild took the window's 640x360) and 4:3.
	CheckPresentedPicture(stage);
	CheckCropAndVsync(stage);
	CheckFrameRateLimit(stage, engine.tap());
	CheckDriverPresents(stage);
	CheckPreviewStage(engine, stage); // a second output stage on the preview source (selftest_preview.cpp)
	CheckFilterChain(engine, stage); // the user's filters on the pattern (selftest_filters.cpp, plan 15)

	std::snprintf(line, sizeof(line), "output log calls during the clean run: %d", log_calls.load());
	Line(line);
	Check(log_calls == 0, "the output logs no failure during the clean run (resizes, redraw, keep-aspect, rebuild, "
			      "picture captures)");

	// The recording and the output stage (selftest_record.cpp, plan 27): the same frames and picture while a recording runs. After
	// the clean run too: the recording's start changes libobs's canvas, which could make the output log a slow present.
	CheckRecordingStage(stage, engine);

	// The scaling filters (selftest_scaling.cpp). After the clean run: compiling a filter's shaders the first time
	// can take long enough for the output to log a slow present.
	CheckScaling(stage, renderer == Renderer::D3D11);

	// The program's own frame generator on still frames, on a device of its own (selftest_framegen.cpp).
	if (renderer == Renderer::D3D11)
		CheckGeneratorBench();
	else
		Line("the generator's bench on a device of its own is left out of this run");

	// Repeat detection (selftest_framegen.cpp): still pictures, then the output stage on the 30 fps pattern.
	CheckRepeatBench(stage);

	// Frame generation on the 30 fps pattern for 3 seconds, on display times. Whether the
	// generator can run depends on the graphics driver, so only the pickup to the screen is judged here, and
	// only where it runs; the UI and live checks judge the rest.
	{
		const StatsSnapshot fg_before = stage.stats();
		stage.setFrameGeneration(true);
		PumpFor(700); // the generator starts with the next frames
		if (stage.frameGenerationActive()) {
			stage.setDisplayTiming(true);
			const StatsSnapshot fg_timed_before = stage.stats();
			PumpFor(3000);
			const StatsSnapshot fg_after = stage.stats();
			stage.setDisplayTiming(false);
			std::snprintf(line, sizeof(line),
				      "frame generation, 3.7 seconds: %llu generated, %llu presented, generator %.2f ms, added delay "
				      "%.2f ms (between the two Present calls), present jitter %.2f ms",
				      (unsigned long long)(fg_after.generated - fg_before.generated),
				      (unsigned long long)(fg_after.presented - fg_before.presented), fg_after.generate_ms,
				      fg_after.added_delay_ms, fg_after.jitter_ms);
			Line(line);
			std::snprintf(line, sizeof(line),
				      "the two presents of a pair are %.2f ms apart in the mean; under 1 ms would mean the wait "
				      "before the second one returns at once (a frame-latency signal left over, for example by a "
				      "present without a wait)",
				      fg_after.added_delay_ms);
			Line(line);
			DisplayLine("the last 3 seconds with frame generation", fg_after);
			// The pacing trace of the same 3 seconds: information only.
			const PaceSummary pace = SummarizePace(stage.paceTrace());
			for (const std::string &pace_line : PaceSummaryLines(pace))
				Line(pace_line);
			// The did-not-hold counts are since frame generation was switched on (the counts of the snapshot
			// before it are taken off), like the second figure of each rule.
			const uint64_t display_off_ns =
				PaceCatchUp::DisplayOffRemainingNs(fg_after.catch_up_display_off_since_ns, NowNs());
			char display_state[64];
			if (display_off_ns)
				std::snprintf(display_state, sizeof(display_state), "off for %llu s more",
					      (unsigned long long)((display_off_ns + 999'999'999ull) / 1'000'000'000ull));
			else
				std::snprintf(display_state, sizeof(display_state), "on");
			std::snprintf(line, sizeof(line),
				      "catch-up: %llu in-between frames left out (%llu since frame generation was switched on), "
				      "%llu did not hold since frame generation was switched on, limit now %.0f ms; display rule: "
				      "%llu left out (%llu since frame generation was switched on), %llu did not hold since frame "
				      "generation was switched on, limit %.1f ms, %s",
				      (unsigned long long)(fg_after.generation_skips - fg_timed_before.generation_skips),
				      (unsigned long long)(fg_after.generation_skips - fg_before.generation_skips),
				      (unsigned long long)(fg_after.generation_skips_wasted - fg_before.generation_skips_wasted),
				      (double)fg_after.catch_up_limit_ns / 1e6,
				      (unsigned long long)(fg_after.generation_skips_display - fg_timed_before.generation_skips_display),
				      (unsigned long long)(fg_after.generation_skips_display - fg_before.generation_skips_display),
				      (unsigned long long)(fg_after.generation_skips_display_wasted -
							   fg_before.generation_skips_display_wasted),
				      (double)fg_after.catch_up_display_limit_ns / 1e6, display_state);
			Line(line);
			std::snprintf(line, sizeof(line),
				      "catch-up, the longer look: %llu skips that held were followed by another within 2.5 times the interval between skips (2.5 s at the starting 1 s) and counted as "
				      "not held, since frame generation was switched on",
				      (unsigned long long)(fg_after.generation_skips_repeated - fg_before.generation_skips_repeated));
			Line(line);
			// Pickup to the screen is printed only: its mean over 3 seconds is one point of the sawtooth that
			// the drift between the source and the monitor draws (2 to 3 refreshes plus the generator's work).
			std::snprintf(line, sizeof(line), "pickup to screen with frame generation %.2f ms (printed, not judged)",
				      fg_after.display_delay_ms);
			Line(line);
			// Judged only where the monitor can show twice the capture rate (the pattern is 30 fps): no standing
			// backlog. The lag of a source frame (PaceLagNs) is how long it waited apart from its own processing;
			// the median over the frames that kept their in-between frame must be below the catch-up's
			// small-lag limit, or the catch-up would be firing for most frames.
			if (monitor_hz >= 30.0 * 2.0 * 0.97) {
				const double lag_ms = (double)pace.two.lag_median_ns / 1e6;
				const double limit_ms = (double)fg_after.catch_up_limit_ns / 1e6;
				std::snprintf(line, sizeof(line),
					      "backlog: the median lag of %llu source frames with an in-between frame is %.2f ms; "
					      "the catch-up's own small-lag limit is now %.2f ms (the rule raises it itself when its skips "
					      "do not hold: not a fixed bound)",
					      (unsigned long long)pace.two.count, lag_ms, limit_ms);
				Line(line);
				Check(pace.two.count > 0 && fg_after.catch_up_limit_ns > 0 &&
					      pace.two.lag_median_ns < (int64_t)fg_after.catch_up_limit_ns,
				      "with frame generation the median lag of the source frames is below the catch-up's own "
				      "current small-lag limit (no standing backlog; the limit is the rule's, not a fixed bound)");
				std::snprintf(line, sizeof(line),
					      "backlog against the starting limit: the median lag %.2f ms, the starting small-lag limit %.2f ms "
					      "(printed, not judged: the line above judges against the rule's own limit, which rises when its "
					      "skips do not hold)",
					      lag_ms, (double)PaceCatchUp::kBehindNs / 1e6);
				Line(line);
				// The compositor's side: from a real present's end to the screen, 2 refreshes normally, 3 when it
				// holds a frame more (measured with the console on, 2026-11-15). Seen again in the self-test on
				// the same day: the display rule left one in-between frame out, that did not help, and the rule
				// switched itself off. The program cannot mend this state, so the self-test prints it without
				// judging it (the owner's decision, 2026-11-15); the live check judges it.
				const double leg_limit_ms = 2.5 * 1000.0 / monitor_hz;
				if (pace.two.with_display >= 30) {
					const double leg_ms = (double)pace.two.present_to_display_median_ns / 1e6;
					std::snprintf(line, sizeof(line),
						      "present end to screen: the median of %llu real presents is %.2f ms (2.5 monitor "
						      "refreshes are %.2f ms)",
						      (unsigned long long)pace.two.with_display, leg_ms, leg_limit_ms);
					Line(line);
					if (leg_ms < leg_limit_ms)
						Line("present end to screen: the compositor holds no extra frame");
					else
						Line("present end to screen: the compositor holds one frame more (not judged in the "
						     "self-test: the program cannot mend this state; the live check judges it)");
				} else {
					Line("present end to screen is not judged: fewer than 30 real presents have a screen time");
				}
			} else {
				Line("the backlog is not judged: the monitor cannot show twice the capture rate");
			}
		} else {
			Line(("frame generation did not start (not judged here): " + stage.frameGenerationError()).c_str());
		}
		stage.setFrameGeneration(false);
		PumpFor(300);
	}

	// The sync test's mark on the output stage (selftest_sync.cpp): the gray frame, its present and its screen time.
	CheckSyncMark(stage, engine);

	// Adaptive frame generation on the output stage (selftest_adaptive.cpp): the pattern at 60 fps with repeated pictures.
	CheckAdaptiveOnStage(stage, engine, monitor_hz);

	{
		StopWatchdog watchdog;
		stage.stop();
	}
	uint8_t bgra[4] = {0, 0, 0, 0};
	const bool read = stage.presenter().readPixel(8, 8, bgra);
	std::snprintf(line, sizeof(line), "pixel (8,8): B=%d G=%d R=%d", bgra[0], bgra[1], bgra[2]);
	Line(line);
	Check(read && Near(bgra[0], 64) && Near(bgra[1], 128) && Near(bgra[2], 192),
	      "the frame copied for presenting has the pattern's background colour (B 64, G 128, R 192)");

	// Stop during work: a resize (even rounds) or a rebuild (odd rounds) is pending or running when
	// stop() is called. Separate rounds, because the loop drops a pending size while a rebuild is
	// pending. The first round of each kind calls stop() directly; the others first let the output
	// thread get into the work for 2 to 8 ms while this (the window's) thread does not process messages.
	bool restarted = true;
	uint64_t stop_ms[2] = {0, 0}; // resize, rebuild
	for (DWORD round = 0; round < 10 && restarted; ++round) {
		restarted = stage.start(hwnd, &error);
		if (!restarted) {
			Line(("output error: " + error).c_str());
			break;
		}
		PumpFor(200);
		StopWatchdog watchdog;
		const int kind = round % 2;
		if (kind == 0)
			stage.resize(round % 4 ? 480 : 560, round % 4 ? 270 : 315);
		else
			stage.rebuild();
		const DWORD delay = round / 2 * 2;
		if (delay)
			Sleep(delay);
		const uint64_t stop_start = NowNs();
		stage.stop();
		const uint64_t ms = (NowNs() - stop_start) / 1'000'000ull;
		if (ms > stop_ms[kind])
			stop_ms[kind] = ms;
	}
	Check(restarted, "the output starts again after each stop");
	std::snprintf(line, sizeof(line),
		      "stop during a resize: longest of 5 rounds %llu ms; stop during a rebuild: longest of 5 rounds %llu ms",
		      (unsigned long long)stop_ms[0], (unsigned long long)stop_ms[1]);
	Line(line);
	Check(stop_ms[0] < 2000, "stop() during a resize returns within 2 seconds");
	Check(stop_ms[1] < 2000, "stop() during a rebuild returns within 2 seconds");

	// The test pattern at 60 fps for 3 seconds. A frame arrives every second engine tick, so a frame
	// published two ticks late reaches the output together with its successor, and the output, which
	// takes only the newest, drops it. That drop is printed but not yet required to be 0: a later plan
	// replaces the newest-only rule.
	if (restarted) {
		const bool started_60 = stage.start(hwnd, &error);
		if (!started_60)
			Line(("output error: " + error).c_str());
		Check(started_60, "the output starts for the 60 fps run");
		engine.setTestPattern(640, 360, 60);
		w = 0;
		h = 0;
		for (int i = 0; i < 150 && !engine.sourceSize(&w, &h); ++i)
			PumpFor(20);
		PumpFor(500); // settle
		const uint64_t handoffs_60_before = engine.tap().handoffs();
		const IFrameSource::SourceLoss loss_60_before = engine.frames().loss();
		stage.setDisplayTiming(true);
		const StatsSnapshot before_60 = stage.stats();
		PumpFor(3000);
		const uint64_t handoffs_60 = engine.tap().handoffs() - handoffs_60_before;
		const IFrameSource::SourceLoss loss_60 = engine.frames().loss();
		const StatsSnapshot after_60 = stage.stats();
		stage.setDisplayTiming(false);
		const uint64_t presented_60 = after_60.presented - before_60.presented;
		const uint64_t dropped_60 = after_60.dropped - before_60.dropped;
		const uint64_t skipped_60 = loss_60.skipped - loss_60_before.skipped;
		std::snprintf(line, sizeof(line),
			      "60 fps, 3 seconds: %llu frames handed off, %llu presented, %llu dropped by the output, %.1f fps, "
			      "jitter %.2f ms, delay %.2f ms, frame tap: %llu skipped, %llu late, %llu upstream gaps",
			      (unsigned long long)handoffs_60, (unsigned long long)presented_60,
			      (unsigned long long)dropped_60, after_60.fps, after_60.jitter_ms, after_60.delay_ms,
			      (unsigned long long)skipped_60, (unsigned long long)(loss_60.late - loss_60_before.late),
			      (unsigned long long)(loss_60.upstream_gaps - loss_60_before.upstream_gaps));
		Line(line);
		LossLine("3 seconds at 60 fps", handoffs_60, presented_60, dropped_60, loss_60_before, loss_60);
		DisplayLine("3 seconds at 60 fps", after_60);
		std::snprintf(line, sizeof(line), "60 fps: the output dropped none: %s (printed, not required yet)",
			      dropped_60 == 0 ? "yes" : "no");
		Line(line);
		Check(w == 640 && h == 360 && handoffs_60 >= 170 && handoffs_60 <= 190,
		      "about 180 frames are handed off in 3 seconds at 60 fps");
		Check(skipped_60 == 0, "the frame tap skips no frame at 60 fps");
		const uint64_t accounted = presented_60 + dropped_60;
		Check(accounted + 2 >= handoffs_60 && accounted <= handoffs_60 + 2,
		      "at 60 fps, frames presented plus dropped by the output equal the frames handed off (within 2)");
		StopWatchdog watchdog;
		stage.stop();
	}

	// The recovery checks, on their own window and output stage, with the 30 fps pattern.
	engine.setTestPattern(640, 360, 30);
	PumpFor(300);
	if (renderer != Renderer::D3D11)
		CheckRendererFallback(engine.frames(), wc.hInstance, renderer); // the fallback (plans 16, 19), on the 30 fps pattern
	CheckRecovery(engine.frames(), wc.hInstance, renderer);

	engine.clearCapture();
	engine.stop();
	// Plan 23: the run on the other adapter, after the main engine has stopped (one libobs per process); Direct3D 11 only.
	if (renderer == Renderer::D3D11)
		CheckOtherAdapter(wc.hInstance);
	else
		Line("the run on the other adapter is left out of this run");
	DestroyWindow(hwnd);
	PumpFor(100); // deliver the last foreground events
	const std::vector<std::string> activations = foreground_watch.activations();
	std::string taken;
	for (const std::string &a : activations)
		taken += (taken.empty() ? "" : "; ") + a;
	Line("windows of the check that took the keyboard focus: " + (taken.empty() ? std::string("none") : taken));
	Check(foreground_watch.installed() && activations.empty(), "no window of the check took the keyboard focus");
	const ForegroundGuard::Result guard = foreground_guard.finish();
	Line(guard.line);
	Check(guard.passed, ForegroundGuard::kCheckText);
	// The run time (printed, not judged): ctest and run-check.ps1 allow the self-test 180 s; above 150 s it is told here.
	const double took_s = (double)(GetTickCount64() - started_ms) / 1000.0;
	std::snprintf(line, sizeof(line), "the self-test took %.1f s%s", took_s,
		      took_s > 150.0 ? ", more than 150 s (the time limits are 180 s)" : "");
	Line(line);
	// The cache's counts from the end of its own check to here: the generator and the filters compile more than once (each
	// output, each start), so later starts are hits.
	const ShaderCacheCounts end = ShaderCacheCountsForCheck();
	const uint64_t run_hits = end.hits - after_basics.hits, run_misses = end.misses - after_basics.misses;
	std::snprintf(line, sizeof(line),
		      "shader cache over the rest of the run: %llu hits, %llu misses, %llu damaged entries, %llu saved, %llu not saved, "
		      "%zu entries in the folder",
		      (unsigned long long)run_hits, (unsigned long long)run_misses, (unsigned long long)(end.bad - after_basics.bad),
		      (unsigned long long)(end.saved - after_basics.saved),
		      (unsigned long long)(end.save_failed - after_basics.save_failed), ShaderCacheEntriesForCheck());
	Line(line);
	Check(run_hits > 0 && end.bad == after_basics.bad && end.save_failed == after_basics.save_failed,
	      "the shader cache served later compiles from the folder, found no damaged entry and lost no save");
	GeneratorWarmIdleForCheck(30000); // no compile may still save into the folder removed below
	SetShaderCacheFolder(std::wstring());
	SetShaderCacheLog(nullptr);
	std::filesystem::remove_all(cache_folder, cache_ec);
	return Finish();
}

} // namespace yavcu
