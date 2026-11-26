// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <dxgi1_3.h>
#include "output/output_device.h"

namespace yavcu {

// The Direct3D 11.1 device the presenter draws with, on the given adapter (plan 19 decision 3: D3D11OutputDevice's and
// D3D10OutputDevice's): levels 11.1 and 11.0, BGRA support, multithread protected (AMF's worker threads use it). A failure sets
// *error and leaves the three untouched.
bool MakeD3D11Device(IDXGIAdapter1 *adapter, Microsoft::WRL::ComPtr<ID3D11Device> *device,
		     Microsoft::WRL::ComPtr<ID3D11Device1> *device1, Microsoft::WRL::ComPtr<ID3D11DeviceContext> *context,
		     std::string *error);

// Direct3D 11 output (plan 1's device and swap chain, moved here in plan 16): a Direct3D 11.1 device on the given adapter (libobs
// renders on the engine's adapter (Engine::adapterIndex, plan 23); shared textures need the same adapter) and a flip-discard swap
// chain whose buffer 0 is always the one drawn.
class D3D11OutputDevice final : public IOutputDevice {
public:
	explicit D3D11OutputDevice(uint32_t adapter = 0) : adapter_(adapter) {}
	~D3D11OutputDevice() override { release(); }
	bool create(HWND hwnd, std::string *error) override;
	void release() override;
	Renderer renderer() const override { return Renderer::D3D11; }
	ID3D11Device *device() const override { return device_.Get(); }
	ID3D11Device1 *device1() const override { return device1_.Get(); }
	ID3D11DeviceContext *context() const override { return context_.Get(); }
	bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error) override;
	void beginShared(ID3D11Texture2D *) override {}
	void endShared(ID3D11Texture2D *) override {}
	bool beginFrame() override;
	ID3D11Texture2D *backBuffer() const override { return back_.Get(); }
	ID3D11RenderTargetView *target() const override { return target_.Get(); }
	uint32_t width() const override { return width_; }
	uint32_t height() const override { return height_; }
	HRESULT present(UINT sync_interval, UINT flags) override;
	bool resize(uint32_t width, uint32_t height) override;
	IDXGISwapChain1 *swapChain() const override { return swap_.Get(); }
	bool tearing() const override { return tearing_; }
	HANDLE waitable() const override { return waitable_; }

private:
	uint32_t adapter_ = 0; // the DXGI index (plan 23): libobs's adapter, which the shared textures need
	bool createTarget();
	void setupPacing(); // latency 1 and the waitable handle; after creating or resizing the swap chain

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_;
	Microsoft::WRL::ComPtr<IDXGISwapChain2> swap2_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> back_;
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
	HANDLE waitable_ = nullptr; // owned: closed in release
	bool tearing_ = false;
	UINT swap_flags_ = 0;
	uint32_t width_ = 0;
	uint32_t height_ = 0;
};

} // namespace yavcu
