// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <d3d10_1.h>
#include <dxgi1_2.h>
#include "output/output_device.h"

namespace yavcu {

// Direct3D 10 output (plan 19): the presenter draws with a Direct3D 11 device (made as D3D11OutputDevice makes it) into a shared
// keyed-mutex texture of the back buffer's size; present() hands it to a Direct3D 10.1 device on the same adapter, which copies it
// into its flip-model swap chain's buffer and presents. One copy per present; everything the presenter does runs on Direct3D 11.
class D3D10OutputDevice final : public IOutputDevice {
public:
	explicit D3D10OutputDevice(uint32_t adapter = 0) : adapter_(adapter) {}
	~D3D10OutputDevice() override { release(); }
	bool create(HWND hwnd, std::string *error) override;
	void release() override;
	Renderer renderer() const override { return Renderer::D3D10; }
	ID3D11Device *device() const override { return device_.Get(); }
	ID3D11Device1 *device1() const override { return device1_.Get(); }
	ID3D11DeviceContext *context() const override { return context_.Get(); }
	bool openShared(HANDLE handle, Microsoft::WRL::ComPtr<ID3D11Texture2D> *texture, std::string *error) override;
	void beginShared(ID3D11Texture2D *) override {}
	void endShared(ID3D11Texture2D *) override {}
	bool beginFrame() override;
	ID3D11Texture2D *backBuffer() const override { return shared11_.Get(); }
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
	bool makeShared(uint32_t width, uint32_t height); // the shared texture, its view, the Direct3D 10 view of it, both mutexes
	void releaseShared();
	void setupPacing();

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<ID3D10Device1> device10_;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_;
	Microsoft::WRL::ComPtr<ID3D10Texture2D> back10_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> shared11_;
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
	Microsoft::WRL::ComPtr<IDXGIKeyedMutex> mutex11_;
	Microsoft::WRL::ComPtr<ID3D10Texture2D> shared10_;
	Microsoft::WRL::ComPtr<IDXGIKeyedMutex> mutex10_;
	bool frame_open_ = false; // the Direct3D 11 side holds a key (beginFrame to present)
	UINT key11_ = 0;          // the key the Direct3D 11 side takes next: 0, or 1 after the Direct3D 10 side's wait ran out
	HANDLE waitable_ = nullptr;
	bool tearing_ = false;
	UINT swap_flags_ = 0;
	uint32_t width_ = 0;
	uint32_t height_ = 0;
};

} // namespace yavcu
