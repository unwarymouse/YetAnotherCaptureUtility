// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <string>
#include "core/renderer.h"

namespace yavcu {

// The device and the swap chain a presenter draws with (plan 16): D3D11OutputDevice, or D3D12OutputDevice with a Direct3D 11
// device on top through Microsoft's 11-on-12 layer. The presenter does all its drawing with the Direct3D 11 interfaces this gives;
// only making the device and the swap chain, opening the capture's frames, getting the back buffer and presenting differ.
// Output thread only, like the presenter.
class IOutputDevice {
public:
	virtual ~IOutputDevice() = default;
	// Creates the device and a flip-model swap chain of 3 BGRA buffers on hwnd at the window's client size (at least 8 by 8), with
	// the maximum frame latency 1 and its waitable object. A failure releases everything and sets *error.
	virtual bool create(HWND hwnd, std::string *error) = 0;
	// Releases everything; create may be called again. The presenter has released every object it made on the device before.
	virtual void release() = 0;
	virtual Renderer renderer() const = 0;
	virtual ID3D11Device *device() const = 0;
	virtual ID3D11Device1 *device1() const = 0;
	virtual ID3D11DeviceContext *context() const = 0;
	// Opens one of the frame tap's NT handles (RingInfo, core/frame_message.h) as a texture of this device.
	virtual bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error) = 0;
	// Around every use of a texture openShared made: Direct3D 12's second way acquires and releases it; otherwise nothing.
	virtual void beginShared(ID3D11Texture2D *texture) = 0;
	virtual void endShared(ID3D11Texture2D *texture) = 0;
	// Starts drawing the next present: backBuffer() and target() are the buffer it shows and its render target view until
	// present(). False when there is none.
	virtual bool beginFrame() = 0;
	virtual ID3D11Texture2D *backBuffer() const = 0;
	virtual ID3D11RenderTargetView *target() const = 0;
	virtual uint32_t width() const = 0; // the back buffer's size in pixels
	virtual uint32_t height() const = 0;
	// Ends the frame begun by beginFrame and presents it (IDXGISwapChain::Present's arguments).
	virtual HRESULT present(UINT sync_interval, UINT flags) = 0;
	// A new back buffer size in pixels (neither 0); never between beginFrame and present.
	virtual bool resize(uint32_t width, uint32_t height) = 0;
	virtual IDXGISwapChain1 *swapChain() const = 0; // the frame statistics and the last present count
	virtual bool tearing() const = 0;               // DXGI_PRESENT_ALLOW_TEARING may be used
	virtual HANDLE waitable() const = 0;            // the frame-latency object, owned by the device; null without one
};

// "what (0x8007000e)" into *error; returns false.
inline bool DeviceFail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

} // namespace yavcu
