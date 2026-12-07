// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d10_output_device.h"
#include <dxgi1_5.h>
#include <algorithm>
#include "output/d3d11_output_device.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

bool D3D10OutputDevice::create(HWND hwnd, std::string *error)
{
	release();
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
	hr = D3D10CreateDevice1(adapter.Get(), D3D10_DRIVER_TYPE_HARDWARE, nullptr, D3D10_CREATE_DEVICE_BGRA_SUPPORT,
				D3D10_FEATURE_LEVEL_10_1, D3D10_1_SDK_VERSION, &device10_);
	if (FAILED(hr))
		return fail("Could not create the Direct3D 10.1 device", hr);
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
	hr = factory->CreateSwapChainForHwnd(device10_.Get(), hwnd, &sd, nullptr, nullptr, &swap_);
	if (FAILED(hr))
		return fail("Could not create the Direct3D 10 swap chain", hr);
	factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
	setupPacing();
	if (!makeShared(sd.Width, sd.Height))
		return fail("Could not create the texture shared between Direct3D 11 and 10", E_FAIL);
	return true;
}

bool D3D10OutputDevice::makeShared(uint32_t width, uint32_t height)
{
	releaseShared();
	width_ = height_ = 0;
	key11_ = 0; // a new keyed mutex starts at key 0
	// A partial failure leaves nothing half built: beginFrame and present fail cleanly and the stage builds the output again.
	if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&back10_)))) {
		releaseShared();
		return false;
	}
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = width;
	td.Height = height;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
	ComPtr<IDXGIResource> resource;
	HANDLE handle = nullptr;
	if (FAILED(device_->CreateTexture2D(&td, nullptr, &shared11_)) ||
	    FAILED(device_->CreateRenderTargetView(shared11_.Get(), nullptr, &target_)) || FAILED(shared11_.As(&mutex11_)) ||
	    FAILED(shared11_.As(&resource)) || FAILED(resource->GetSharedHandle(&handle)) ||
	    FAILED(device10_->OpenSharedResource(handle, IID_PPV_ARGS(&shared10_))) || FAILED(shared10_.As(&mutex10_))) {
		releaseShared();
		return false;
	}
	width_ = width;
	height_ = height;
	return true;
}

void D3D10OutputDevice::releaseShared()
{
	if (frame_open_ && mutex11_)
		mutex11_->ReleaseSync(0);
	frame_open_ = false;
	if (context_)
		context_->OMSetRenderTargets(0, nullptr, nullptr);
	mutex10_.Reset();
	shared10_.Reset();
	back10_.Reset();
	target_.Reset();
	mutex11_.Reset();
	shared11_.Reset();
	if (device10_)
		device10_->ClearState();
}

void D3D10OutputDevice::setupPacing()
{
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	ComPtr<IDXGISwapChain2> swap2;
	if (!swap_ || FAILED(swap_.As(&swap2)))
		return;
	swap2->SetMaximumFrameLatency(1);
	waitable_ = swap2->GetFrameLatencyWaitableObject();
}

void D3D10OutputDevice::release()
{
	releaseShared();
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap_.Reset();
	if (device10_) {
		device10_->ClearState();
		device10_->Flush();
	}
	device10_.Reset();
	if (context_) {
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

bool D3D10OutputDevice::openShared(HANDLE handle, ComPtr<ID3D11Texture2D> *texture, std::string *error)
{
	if (!device1_)
		return DeviceFail(error, "The Direct3D 10 output is not built", E_FAIL);
	const HRESULT hr = device1_->OpenSharedResource1(handle, IID_PPV_ARGS(texture->ReleaseAndGetAddressOf()));
	if (FAILED(hr))
		return DeviceFail(error, "Could not open a shared frame texture", hr);
	return true;
}

bool D3D10OutputDevice::beginFrame()
{
	if (!swap_ || !mutex10_ || !back10_ || !mutex11_)
		return false;
	if (frame_open_)
		return true;
	// Plan 19 decision 4: a wait that runs out skips the frame. key11_ is 0 unless the Direct3D 10 side's wait ran out last time
	// (then key 1 is still there, and the frame drawn now takes it and hands it over again).
	if (mutex11_->AcquireSync(key11_, 1000) != S_OK)
		return false;
	frame_open_ = true;
	return true;
}

HRESULT D3D10OutputDevice::present(UINT sync_interval, UINT flags)
{
	if (!swap_ || !mutex10_ || !back10_ || !mutex11_ || !frame_open_)
		return E_FAIL; // nothing is built, or no frame is open: the stage builds the output again
	context_->OMSetRenderTargets(0, nullptr, nullptr);
	mutex11_->ReleaseSync(1);
	frame_open_ = false;
	context_->Flush();
	const HRESULT acquired = mutex10_->AcquireSync(1, 1000);
	if (acquired == static_cast<HRESULT>(WAIT_TIMEOUT)) {
		key11_ = 1; // decision 4: nothing presented, not a failure; key 1 waits for the next frame
		return S_FALSE;
	}
	if (acquired != S_OK)
		return FAILED(acquired) ? acquired : E_FAIL; // WAIT_ABANDONED and the like: the stage builds the output again
	device10_->CopyResource(back10_.Get(), shared10_.Get());
	mutex10_->ReleaseSync(0);
	key11_ = 0;
	return swap_->Present(sync_interval, flags);
}

bool D3D10OutputDevice::resize(uint32_t width, uint32_t height)
{
	if (!swap_)
		return false;
	releaseShared();
	// The swap chain belongs to the Direct3D 10 device, which destroys released objects later rather than at once. releaseShared
	// has dropped back10_ and cleared the state; Flush makes the device let go of the back buffer now (as release() does),
	// so ResizeBuffers does not fail on a reference still waiting and force a full rebuild on every window resize.
	if (device10_)
		device10_->Flush();
	if (FAILED(swap_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_flags_)))
		return false;
	setupPacing();
	return makeShared(width, height);
}

} // namespace yavcu
