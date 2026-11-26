// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d11_output_device.h"
#include <d3d10.h>
#include <dxgi1_5.h>
#include <algorithm>
#include <utility>

using Microsoft::WRL::ComPtr;

namespace yavcu {

bool MakeD3D11Device(IDXGIAdapter1 *adapter, ComPtr<ID3D11Device> *device, ComPtr<ID3D11Device1> *device1,
		     ComPtr<ID3D11DeviceContext> *context, std::string *error)
{
	ComPtr<ID3D11Device> made;
	ComPtr<ID3D11Device1> made1;
	ComPtr<ID3D11DeviceContext> made_context;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	HRESULT hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
				       D3D11_SDK_VERSION, &made, nullptr, &made_context);
	if (FAILED(hr))
		return DeviceFail(error, "Could not create the Direct3D 11 device", hr);
	hr = made.As(&made1);
	if (FAILED(hr))
		return DeviceFail(error, "Direct3D 11.1 is not available", hr);
	// AMF works on this device from the output thread's calls and its own worker threads.
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(made.As(&multithread)))
		multithread->SetMultithreadProtected(TRUE);
	*device = std::move(made);
	*device1 = std::move(made1);
	*context = std::move(made_context);
	return true;
}

bool D3D11OutputDevice::create(HWND hwnd, std::string *error)
{
	release();
	// Every failure releases what was built, so a failed create never leaves a device that presents.
	auto fail = [this, error](const char *what, HRESULT hr) {
		release();
		return DeviceFail(error, what, hr);
	};
	ComPtr<IDXGIFactory2> factory;
	HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
	if (FAILED(hr))
		return fail("Could not create the DXGI factory", hr);
	// libobs renders on the engine's adapter (Engine::adapterIndex, plan 23); shared textures need the same adapter.
	ComPtr<IDXGIAdapter1> adapter;
	hr = factory->EnumAdapters1(adapter_, &adapter);
	if (FAILED(hr))
		return fail("No graphics adapter was found at that index", hr);

	if (!MakeD3D11Device(adapter.Get(), &device_, &device1_, &context_, error)) {
		release();
		return false;
	}

	ComPtr<IDXGIFactory5> factory5;
	BOOL allow_tearing = FALSE;
	if (SUCCEEDED(factory.As(&factory5)) &&
	    SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing, sizeof(allow_tearing))))
		tearing_ = allow_tearing != FALSE;
	swap_flags_ = (tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

	RECT rc = {};
	GetClientRect(hwnd, &rc);
	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = (UINT)std::max<LONG>(rc.right - rc.left, 8);
	sd.Height = (UINT)std::max<LONG>(rc.bottom - rc.top, 8);
	sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = 3;
	sd.Scaling = DXGI_SCALING_STRETCH;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	sd.Flags = swap_flags_;
	hr = factory->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd, nullptr, nullptr, &swap_);
	if (FAILED(hr))
		return fail("Could not create the swap chain", hr);
	factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
	setupPacing();
	if (!createTarget())
		return fail("Could not create the render target", E_FAIL);
	return true;
}

void D3D11OutputDevice::release()
{
	target_.Reset();
	back_.Reset();
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap2_.Reset();
	swap_.Reset();
	if (context_) {
		// ClearState drops the context's own references to the objects released above; Flush then destroys them now instead
		// of later, so a new swap chain can be created on the same window.
		context_->ClearState();
		context_->Flush();
	}
	context_.Reset();
	device1_.Reset();
	device_.Reset();
	width_ = height_ = 0;
	tearing_ = false;
	swap_flags_ = 0;
}

bool D3D11OutputDevice::createTarget()
{
	back_.Reset();
	target_.Reset();
	if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&back_))))
		return false;
	D3D11_TEXTURE2D_DESC desc;
	back_->GetDesc(&desc);
	width_ = desc.Width;
	height_ = desc.Height;
	return SUCCEEDED(device_->CreateRenderTargetView(back_.Get(), nullptr, &target_));
}

void D3D11OutputDevice::setupPacing()
{
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap2_.Reset();
	if (!swap_ || FAILED(swap_.As(&swap2_)))
		return; // no waitable object: the presenter's waitForPace does not wait
	swap2_->SetMaximumFrameLatency(1);
	waitable_ = swap2_->GetFrameLatencyWaitableObject();
}

bool D3D11OutputDevice::openShared(HANDLE handle, ComPtr<ID3D11Texture2D> *texture, std::string *error)
{
	if (!device1_)
		return DeviceFail(error, "The Direct3D 11 output is not built", E_FAIL);
	const HRESULT hr = device1_->OpenSharedResource1(handle, IID_PPV_ARGS(texture->ReleaseAndGetAddressOf()));
	if (FAILED(hr))
		return DeviceFail(error, "Could not open a shared frame texture", hr);
	return true;
}

bool D3D11OutputDevice::beginFrame()
{
	if (!swap_)
		return false;
	return target_ || createTarget();
}

HRESULT D3D11OutputDevice::present(UINT sync_interval, UINT flags)
{
	return swap_ ? swap_->Present(sync_interval, flags) : E_FAIL;
}

bool D3D11OutputDevice::resize(uint32_t width, uint32_t height)
{
	if (!swap_)
		return false;
	context_->OMSetRenderTargets(0, nullptr, nullptr);
	target_.Reset();
	back_.Reset();
	if (FAILED(swap_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_flags_)))
		return false;
	setupPacing();
	return createTarget();
}

} // namespace yavcu
