// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>

struct ID3D11Device;
struct ID3D11Texture2D;

namespace yavcu {

// AMD frame rate conversion (AMF FRC, mode x2) on a Direct3D 11 device: for each source frame it
// produces the frame between the previous source frame and this one. Frames are submitted twice, as AMD's
// AMF_FRC_API.md describes: that returns the in-between frame with no source frame of delay.
// Not thread-safe: every call on one thread (the output thread), as the Direct3D device.
class AmfFrc {
public:
	AmfFrc();
	~AmfFrc();
	AmfFrc(const AmfFrc &) = delete;
	AmfFrc &operator=(const AmfFrc &) = delete;

	// Loads the AMF runtime from the AMD driver and starts the conversion of BGRA frames of this size
	// on `device`. The device must be multithread protected. On failure *error says why; a missing
	// runtime says "amfrt64.dll".
	bool init(ID3D11Device *device, uint32_t width, uint32_t height, std::string *error);
	void shutdown();
	bool running() const;

	// Submits one source frame: a BGRA texture of the init size on the init device, which must stay
	// unchanged until the second following process() call returns. pts and duration are in 100 ns units;
	// pts must rise. *between is the in-between frame of the previous and this frame: a texture owned by
	// AMF, valid until the next process() or shutdown(), null for the first frame (or when AMF returned
	// none). False, with *error, on a failure; the conversion then needs init() again.
	bool process(ID3D11Texture2D *frame, int64_t pts, int64_t duration, ID3D11Texture2D **between, std::string *error);
	// Milliseconds the last process() took (calls only; the GPU work follows asynchronously).
	double lastProcessMs() const;

private:
	struct Impl;
	std::unique_ptr<Impl> d_;
};

} // namespace yavcu
