// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <array>
#include "output/output_device.h"

namespace yavcu {

// Direct3D 12 output (plan 16): a Direct3D 12 device on the engine's adapter, its direct command queue and a flip-model swap
// chain on that queue, with a Direct3D 11 device on top through Microsoft's 11-on-12 layer, so the presenter's Direct3D 11 code
// draws into Direct3D 12 back buffers. Each back buffer is wrapped once; beginFrame acquires the current one, and present()
// releases it, hands the Direct3D 11 work to the queue (Flush) and presents. The capture's frames are opened one of two ways (plan decision 1).
// Output thread only, like the presenter.
class D3D12OutputDevice final : public IOutputDevice {
public:
	explicit D3D12OutputDevice(uint32_t adapter = 0) : adapter_(adapter) {}
	~D3D12OutputDevice() override { release(); }
	bool create(HWND hwnd, std::string *error) override;
	void release() override;
	Renderer renderer() const override { return Renderer::D3D12; }
	ID3D11Device *device() const override { return device_.Get(); }
	ID3D11Device1 *device1() const override { return device1_.Get(); }
	ID3D11DeviceContext *context() const override { return context_.Get(); }
	bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error) override;
	void beginShared(ID3D11Texture2D *texture) override;
	void endShared(ID3D11Texture2D *texture) override;
	bool beginFrame() override;
	ID3D11Texture2D *backBuffer() const override { return current_ < kBuffers ? wrapped_[current_].Get() : nullptr; }
	ID3D11RenderTargetView *target() const override { return current_ < kBuffers ? targets_[current_].Get() : nullptr; }
	uint32_t width() const override { return width_; }
	uint32_t height() const override { return height_; }
	HRESULT present(UINT sync_interval, UINT flags) override;
	bool resize(uint32_t width, uint32_t height) override;
	IDXGISwapChain1 *swapChain() const override { return swap_.Get(); }
	bool tearing() const override { return tearing_; }
	HANDLE waitable() const override { return waitable_; }

private:
	uint32_t adapter_ = 0; // the DXGI index (plan 23): libobs's adapter, which the shared textures need
	static constexpr UINT kBuffers = 3;
	bool wrapBuffers();    // wraps the swap chain's buffers and makes their views; takes the size
	void releaseBuffers(); // the wrapped buffers and their views (the render targets unbound first)
	void endFrame();       // releases the acquired buffer and hands the Direct3D 11 work to the queue
	void waitForQueue();   // the queue done with everything handed to it (at most 2 s)
	void setupPacing();

	Microsoft::WRL::ComPtr<ID3D12Device> device12_;
	Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
	Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
	HANDLE fence_event_ = nullptr; // owned
	UINT64 fence_value_ = 0;
	Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<ID3D11On12Device> on12_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, kBuffers> wrapped_;
	std::array<Microsoft::WRL::ComPtr<ID3D11RenderTargetView>, kBuffers> targets_;
	UINT current_ = kBuffers; // the buffer beginFrame acquired; kBuffers: none
	int shared_way_ = 0;      // 0 none opened yet; 1 OpenSharedResource1; 2 OpenSharedHandle and wrapped
	HANDLE waitable_ = nullptr; // owned
	bool tearing_ = false;
	UINT swap_flags_ = 0;
	uint32_t width_ = 0;
	uint32_t height_ = 0;
};

} // namespace yavcu
