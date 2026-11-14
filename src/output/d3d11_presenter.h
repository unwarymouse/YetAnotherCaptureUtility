// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <array>
#include "output/presenter.h"

namespace yavcu {

class D3D11Presenter final : public IPresenter {
public:
	bool init(void *hwnd, std::string *error) override;
	bool openRing(const RingInfo &ring, std::string *error) override;
	bool acquire(uint32_t slot) override;
	bool present(const PresentParams &params) override;
	bool resize(uint32_t width, uint32_t height) override;
	bool readPixel(uint32_t x, uint32_t y, uint8_t bgra[4]) override;
	bool readBackBuffer(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height) override;
	const char *apiName() const override { return "Direct3D 11"; }

private:
	void releaseAll();
	bool createTarget();

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11Device1> device1_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_;
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
	Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> ps_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
	std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, kRingSlots> ring_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> frame_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> frame_view_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> captured_; // staging copy of the back buffer (checks)
	uint32_t frame_w_ = 0;
	uint32_t frame_h_ = 0;
	uint32_t back_w_ = 0;
	uint32_t back_h_ = 0;
	bool have_frame_ = false;
	bool tearing_ = false;
	UINT swap_flags_ = 0;
};

} // namespace yavcu
