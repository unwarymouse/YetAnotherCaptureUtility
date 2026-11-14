// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include "core/frame_message.h"

namespace yavcu {

struct PresentParams {
	bool keep_aspect = true;
	bool vsync = true;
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
	virtual bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) = 0; // from the own texture
	virtual const char *apiName() const = 0;
};

} // namespace yavcu
