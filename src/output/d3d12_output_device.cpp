// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d12_output_device.h"
#include <d3d10.h>
#include <dxgi1_5.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace yavcu {

bool D3D12OutputDevice::create(HWND hwnd, std::string *error)
{
	release();
	// Every failure releases what was built; the text is the fallback's reason (plan 16).
	auto fail = [this, error](const char *what, HRESULT hr) {
		release();
		return DeviceFail(error, what, hr);
	};
	ComPtr<IDXGIFactory4> factory;
	HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
	if (FAILED(hr))
		return fail("Could not create the DXGI factory", hr);
	// libobs renders on the engine's adapter (Engine::adapterIndex, plan 23); shared textures need the same adapter.
	ComPtr<IDXGIAdapter1> adapter;
	hr = factory->EnumAdapters1(adapter_, &adapter);
	if (FAILED(hr))
		return fail("No graphics adapter was found at that index", hr);
	hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device12_));
	if (FAILED(hr))
		return fail("Could not create the Direct3D 12 device", hr);
	D3D12_COMMAND_QUEUE_DESC qd = {};
	qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	hr = device12_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_));
	if (FAILED(hr))
		return fail("Could not create the Direct3D 12 command queue", hr);
	hr = device12_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
	if (FAILED(hr))
		return fail("Could not create the Direct3D 12 fence", hr);
	fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (!fence_event_)
		return fail("Could not create the Direct3D 12 fence's event", HRESULT_FROM_WIN32(GetLastError()));

	ComPtr<IDXGIFactory5> factory5;
	BOOL allow_tearing = FALSE;
	if (SUCCEEDED(factory.As(&factory5)) &&
	    SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing, sizeof(allow_tearing))))
		tearing_ = allow_tearing != FALSE;
	swap_flags_ = (tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
	// The same swap chain as Direct3D 11's, made on the queue.
	RECT rc = {};
	GetClientRect(hwnd, &rc);
	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = (UINT)std::max<LONG>(rc.right - rc.left, 8);
	sd.Height = (UINT)std::max<LONG>(rc.bottom - rc.top, 8);
	sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = kBuffers;
	sd.Scaling = DXGI_SCALING_STRETCH;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	sd.Flags = swap_flags_;
	ComPtr<IDXGISwapChain1> swap1;
	hr = factory->CreateSwapChainForHwnd(queue_.Get(), hwnd, &sd, nullptr, nullptr, &swap1);
	if (FAILED(hr))
		return fail("Could not create the Direct3D 12 swap chain", hr);
	hr = swap1.As(&swap_);
	if (FAILED(hr))
		return fail("The Direct3D 12 swap chain has no IDXGISwapChain3", hr);
	factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

	IUnknown *queues[] = {queue_.Get()};
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	hr = D3D11On12CreateDevice(device12_.Get(), D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2, queues, 1, 0, &device_, &context_,
				   nullptr);
	if (FAILED(hr))
		return fail("The 11-on-12 layer could not start", hr);
	hr = device_.As(&device1_);
	if (FAILED(hr))
		return fail("Direct3D 11.1 is not available on the 11-on-12 layer", hr);
	hr = device_.As(&on12_);
	if (FAILED(hr))
		return fail("The 11-on-12 layer has no ID3D11On12Device", hr);
	// AMF works on this device from the output thread's calls and its own worker threads, as on Direct3D 11.
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(device_.As(&multithread)))
		multithread->SetMultithreadProtected(TRUE);
	if (!wrapBuffers())
		return fail("Could not wrap the Direct3D 12 back buffers", E_FAIL);
	setupPacing();
	return true;
}

bool D3D12OutputDevice::wrapBuffers()
{
	DXGI_SWAP_CHAIN_DESC1 desc = {};
	if (FAILED(swap_->GetDesc1(&desc)))
		return false;
	width_ = desc.Width;
	height_ = desc.Height;
	const D3D11_RESOURCE_FLAGS flags = {D3D11_BIND_RENDER_TARGET, 0, 0, 0};
	for (UINT i = 0; i < kBuffers; ++i) {
		ComPtr<ID3D12Resource> buffer;
		if (FAILED(swap_->GetBuffer(i, IID_PPV_ARGS(&buffer))))
			return false;
		// No Direct3D 12 command touches the buffers: they stay in the present state between frames (plan decision 9).
		if (FAILED(on12_->CreateWrappedResource(buffer.Get(), &flags, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PRESENT,
							IID_PPV_ARGS(&wrapped_[i]))))
			return false;
		if (FAILED(device_->CreateRenderTargetView(wrapped_[i].Get(), nullptr, &targets_[i])))
			return false;
	}
	return true;
}

void D3D12OutputDevice::releaseBuffers()
{
	if (context_)
		context_->OMSetRenderTargets(0, nullptr, nullptr);
	for (UINT i = 0; i < kBuffers; ++i) {
		targets_[i].Reset();
		wrapped_[i].Reset();
	}
	current_ = kBuffers;
}

void D3D12OutputDevice::waitForQueue()
{
	if (!queue_ || !fence_ || !fence_event_)
		return;
	const UINT64 value = ++fence_value_;
	if (FAILED(queue_->Signal(fence_.Get(), value)))
		return;
	// A removed device reports UINT64_MAX as done, so this does not wait then; otherwise at most 2 s.
	if (fence_->GetCompletedValue() < value) {
		// A wait that timed out leaves the event to be signalled later, and nothing resets it then: without this reset the next
		// wait would end at once.
		ResetEvent(fence_event_);
		if (SUCCEEDED(fence_->SetEventOnCompletion(value, fence_event_)))
			WaitForSingleObject(fence_event_, 2000);
	}
}

void D3D12OutputDevice::setupPacing()
{
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	if (!swap_)
		return;
	swap_->SetMaximumFrameLatency(1);
	waitable_ = swap_->GetFrameLatencyWaitableObject();
}

void D3D12OutputDevice::release()
{
	if (context_ && current_ < kBuffers)
		endFrame();
	releaseBuffers();
	// Plan decision 10: the layer hands its work and its deferred releases to the queue, the queue finishes, then the swap chain
	// and the devices go, so a new swap chain can be made on the same window.
	if (context_) {
		context_->ClearState();
		context_->Flush();
	}
	waitForQueue();
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap_.Reset();
	on12_.Reset();
	device1_.Reset();
	context_.Reset();
	device_.Reset();
	fence_.Reset();
	queue_.Reset();
	device12_.Reset();
	if (fence_event_) {
		CloseHandle(fence_event_);
		fence_event_ = nullptr;
	}
	fence_value_ = 0;
	shared_way_ = 0;
	tearing_ = false;
	swap_flags_ = 0;
	width_ = height_ = 0;
}

bool D3D12OutputDevice::openShared(HANDLE handle, ComPtr<ID3D11Texture2D> *texture, std::string *error)
{
	if (!device1_)
		return DeviceFail(error, "The Direct3D 12 output is not built", E_FAIL);
	HRESULT hr = E_FAIL;
	if (shared_way_ != 2) {
		// Way 1: the 11-on-12 device opens the frame tap's handle itself, as Direct3D 11 does.
		hr = device1_->OpenSharedResource1(handle, IID_PPV_ARGS(texture->ReleaseAndGetAddressOf()));
		if (SUCCEEDED(hr)) {
			shared_way_ = 1;
			return true;
		}
		if (shared_way_ == 1)
			return DeviceFail(error, "The capture's frames could not be opened on Direct3D 12", hr);
	}
	// Way 2: Direct3D 12 opens it and the layer wraps it; each use is acquired and released (beginShared, endShared).
	ComPtr<ID3D12Resource> resource;
	hr = device12_->OpenSharedHandle(handle, IID_PPV_ARGS(&resource));
	if (FAILED(hr))
		return DeviceFail(error, "The capture's frames could not be opened on Direct3D 12", hr);
	const D3D11_RESOURCE_FLAGS flags = {D3D11_BIND_SHADER_RESOURCE, 0, 0, 0};
	hr = on12_->CreateWrappedResource(resource.Get(), &flags, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON,
					  IID_PPV_ARGS(texture->ReleaseAndGetAddressOf()));
	if (FAILED(hr))
		return DeviceFail(error, "The capture's frames could not be opened on Direct3D 12", hr);
	shared_way_ = 2;
	return true;
}

void D3D12OutputDevice::beginShared(ID3D11Texture2D *texture)
{
	if (shared_way_ != 2 || !texture)
		return;
	ID3D11Resource *resource = texture;
	on12_->AcquireWrappedResources(&resource, 1);
}

void D3D12OutputDevice::endShared(ID3D11Texture2D *texture)
{
	if (shared_way_ != 2 || !texture)
		return;
	ID3D11Resource *resource = texture;
	on12_->ReleaseWrappedResources(&resource, 1);
}

bool D3D12OutputDevice::beginFrame()
{
	if (!swap_)
		return false;
	if (current_ < kBuffers)
		return true; // begun and not presented yet
	const UINT index = swap_->GetCurrentBackBufferIndex();
	if (index >= kBuffers || !wrapped_[index] || !targets_[index])
		return false;
	ID3D11Resource *buffer = wrapped_[index].Get();
	on12_->AcquireWrappedResources(&buffer, 1);
	current_ = index;
	return true;
}

void D3D12OutputDevice::endFrame()
{
	if (current_ < kBuffers) {
		// The render targets are unbound before the buffer goes back to Direct3D 12 (plan decision 9).
		context_->OMSetRenderTargets(0, nullptr, nullptr);
		ID3D11Resource *buffer = wrapped_[current_].Get();
		on12_->ReleaseWrappedResources(&buffer, 1);
		current_ = kBuffers;
	}
	// The Direct3D 11 work goes to the queue before the present that shows it.
	context_->Flush();
}

HRESULT D3D12OutputDevice::present(UINT sync_interval, UINT flags)
{
	if (!swap_)
		return E_FAIL;
	endFrame();
	return swap_->Present(sync_interval, flags);
}

bool D3D12OutputDevice::resize(uint32_t width, uint32_t height)
{
	if (!swap_)
		return false;
	if (current_ < kBuffers)
		endFrame();
	releaseBuffers();
	// The wrapped buffers are gone only once the layer has handed its work to the queue and the queue has done it. No ClearState
	// here: the presenter's other bound state (the scaling chain's) must survive a resize, as on Direct3D 11.
	context_->Flush();
	waitForQueue();
	if (FAILED(swap_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_flags_)))
		return false;
	setupPacing();
	return wrapBuffers();
}

} // namespace yavcu
