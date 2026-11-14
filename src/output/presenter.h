// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/frame_message.h"

namespace yavcu {

struct PresentParams {
	bool keep_aspect = true;
	bool vsync = true;
	// Checks only: keep a copy of the back buffer as drawn (after drawing, before Present), for
	// readBackBuffer.
	bool capture = false;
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
	virtual const char *apiName() const = 0;
};

} // namespace yavcu
