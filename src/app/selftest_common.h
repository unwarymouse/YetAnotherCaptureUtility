// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/frame_message.h"
#include "core/frame_stats.h"

namespace yavcu {
class OutputStage;

// The self-test's report helpers (defined in selftest.cpp), shared with its sections in other files.
namespace selftest {

void Line(const char *text); // to stdout and the report
void Line(const std::string &text);
void Check(bool ok, const char *what); // a [PASS] or [FAIL] line; a failure makes the result FAIL
void Check(bool ok, const std::string &what);
void PumpFor(unsigned long ms);   // lets this thread's window messages through for ms milliseconds
bool Near(int value, int target); // within 3

// A presented frame, as the back buffer held it just before Present: 8-bit B, G, R, A, row by row.
struct Picture {
	std::vector<uint8_t> bgra;
	uint32_t width = 0;
	uint32_t height = 0;
	const uint8_t *at(uint32_t x, uint32_t y) const { return bgra.data() + ((size_t)y * width + x) * 4; }
};
bool CapturePicture(OutputStage &stage, Picture *picture); // the next new frame presented, within 2 seconds
bool IsBackground(const uint8_t *p); // the test pattern's background B 64, G 128, R 192, each within 3
bool IsWhite(const uint8_t *p);
bool IsBlack(const uint8_t *p);
std::string PixelText(const Picture &picture, uint32_t x, uint32_t y); // "(x,y) B=.. G=.. R=.."

// One line with every loss counter of a measuring period, and one with its display figures (OutputStage::setDisplayTiming).
void LossLine(const char *period, uint64_t handed_off, uint64_t presented, uint64_t dropped,
	      const IFrameSource::SourceLoss &before, const IFrameSource::SourceLoss &after);
void DisplayLine(const char *period, const StatsSnapshot &stats);
// The presented picture at the window's 640x360 (the 30 fps pattern's background and white bar), then with keep-aspect on and
// off in a 400x300 back buffer; the stage is left at 400x300 with keep-aspect off.
void CheckPresentedPicture(OutputStage &stage);

} // namespace selftest
} // namespace yavcu
