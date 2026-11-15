// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/d3d11_presenter.h"
#include <d3dcompiler.h>
#include <d3d10.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "core/clock.h"
#include "core/crop.h"
#include "core/geometry.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {
namespace {

// One triangle that covers the viewport; the picture is sampled with bilinear filtering. The crop moves
// the sampled area: uv_scale_offset is the scale (xy) and the offset (zw) of the texture coordinate.
// uv_min_max (minimum u and v in xy, maximum u and v in zw) keeps the sampling half a texel inside the crop,
// so that an enlarged picture does not mix in the row or column that was cut away.
const char kShader[] = R"(
cbuffer Crop : register(b0) { float4 uv_scale_offset; float4 uv_min_max; };
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut vs(uint id : SV_VertexID)
{
	VSOut o;
	float2 base_uv = float2((id << 1) & 2, id & 2);
	o.uv = base_uv * uv_scale_offset.xy + uv_scale_offset.zw;
	o.pos = float4(base_uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
Texture2D tex : register(t0);
SamplerState smp : register(s0);
float4 ps(VSOut i) : SV_Target { return float4(tex.Sample(smp, clamp(i.uv, uv_min_max.xy, uv_min_max.zw)).rgb, 1); }
)";

bool Fail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

} // namespace

void D3D11Presenter::releaseAll()
{
	stopGeneration(); // fg_wanted_ stays: openRing builds the generator again for the new device
	target_.Reset();
	captured_.Reset();
	frame_view_.Reset();
	frame_.Reset();
	for (auto &t : ring_)
		t.Reset();
	sampler_.Reset();
	crop_buffer_.Reset();
	ps_.Reset();
	vs_.Reset();
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap2_.Reset();
	last_displayed_count_ = 0;
	last_present_count_ = 0;
	swap_.Reset();
	if (context_) {
		// ClearState drops the context's own references to the objects released above; Flush then
		// destroys them now instead of later, so a new swap chain can be created on the same window.
		context_->ClearState();
		context_->Flush();
	}
	context_.Reset();
	device1_.Reset();
	device_.Reset();
	frame_w_ = frame_h_ = back_w_ = back_h_ = 0;
	have_frame_ = false;
	tearing_ = false;
	swap_flags_ = 0;
}

bool D3D11Presenter::init(void *hwnd_ptr, std::string *error)
{
	releaseAll();
	// Every failure releases what was built, so a failed init never leaves a presenter that presents.
	auto fail = [this, error](const char *what, HRESULT hr) {
		releaseAll();
		return Fail(error, what, hr);
	};
	HWND hwnd = static_cast<HWND>(hwnd_ptr);

	ComPtr<IDXGIFactory2> factory;
	HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
	if (FAILED(hr))
		return fail("Could not create the DXGI factory", hr);
	// libobs renders on adapter 0; shared textures need the same adapter.
	ComPtr<IDXGIAdapter1> adapter;
	hr = factory->EnumAdapters1(0, &adapter);
	if (FAILED(hr))
		return fail("No graphics adapter was found", hr);

	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
			       2, D3D11_SDK_VERSION, &device_, nullptr, &context_);
	if (FAILED(hr))
		return fail("Could not create the Direct3D 11 device", hr);
	hr = device_.As(&device1_);
	if (FAILED(hr))
		return fail("Direct3D 11.1 is not available", hr);
	// AMF works on this device from the output thread's calls and its own worker threads.
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(device_.As(&multithread)))
		multithread->SetMultithreadProtected(TRUE);

	ComPtr<IDXGIFactory5> factory5;
	BOOL allow_tearing = FALSE;
	if (SUCCEEDED(factory.As(&factory5)) &&
	    SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing,
						    sizeof(allow_tearing))))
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

	ComPtr<ID3DBlob> vs_blob, ps_blob, messages;
	hr = D3DCompile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs_blob,
			&messages);
	if (FAILED(hr))
		return fail("Could not compile the vertex shader", hr);
	hr = D3DCompile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps_blob,
			&messages);
	if (FAILED(hr))
		return fail("Could not compile the pixel shader", hr);
	hr = device_->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs_);
	if (FAILED(hr))
		return fail("Could not create the vertex shader", hr);
	hr = device_->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps_);
	if (FAILED(hr))
		return fail("Could not create the pixel shader", hr);

	D3D11_SAMPLER_DESC smp = {};
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	smp.MaxLOD = D3D11_FLOAT32_MAX;
	hr = device_->CreateSamplerState(&smp, &sampler_);
	if (FAILED(hr))
		return fail("Could not create the sampler", hr);
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 32;
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	// The identity transform and the whole texture; used if a later Map fails.
	const float whole[8] = {1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
	D3D11_SUBRESOURCE_DATA initial = {whole, 0, 0};
	hr = device_->CreateBuffer(&bd, &initial, &crop_buffer_);
	if (FAILED(hr))
		return fail("Could not create the crop buffer", hr);

	if (!createTarget())
		return fail("Could not create the render target", E_FAIL);
	return true;
}

bool D3D11Presenter::createTarget()
{
	ComPtr<ID3D11Texture2D> back;
	if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&back))))
		return false;
	D3D11_TEXTURE2D_DESC desc;
	back->GetDesc(&desc);
	back_w_ = desc.Width;
	back_h_ = desc.Height;
	return SUCCEEDED(device_->CreateRenderTargetView(back.Get(), nullptr, &target_));
}

bool D3D11Presenter::openRing(const RingInfo &ring, std::string *error)
{
	if (!device1_)
		return Fail(error, "The Direct3D 11 output is not built", E_FAIL);
	// Everything is opened into temporaries first: a ring that does not open leaves the current one.
	std::array<ComPtr<ID3D11Texture2D>, kRingSlots> opened;
	for (uint32_t i = 0; i < kRingSlots; ++i) {
		if (!ring.handles[i])
			return Fail(error, "The frame ring has no shared texture", E_INVALIDARG);
		const HRESULT hr =
			device1_->OpenSharedResource1(static_cast<HANDLE>(ring.handles[i]), IID_PPV_ARGS(&opened[i]));
		if (FAILED(hr))
			return Fail(error, "Could not open a shared frame texture", hr);
	}
	ComPtr<ID3D11Texture2D> frame;
	ComPtr<ID3D11ShaderResourceView> frame_view;
	const bool new_size = !frame_ || frame_w_ != ring.width || frame_h_ != ring.height;
	if (new_size) {
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = ring.width;
		td.Height = ring.height;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		HRESULT hr = device_->CreateTexture2D(&td, nullptr, &frame);
		if (FAILED(hr))
			return Fail(error, "Could not create the frame texture", hr);
		hr = device_->CreateShaderResourceView(frame.Get(), nullptr, &frame_view);
		if (FAILED(hr))
			return Fail(error, "Could not create the frame texture view", hr);
	}
	ring_ = std::move(opened);
	if (new_size) {
		frame_ = std::move(frame);
		frame_view_ = std::move(frame_view);
		frame_w_ = ring.width;
		frame_h_ = ring.height;
		have_frame_ = false;
		if (fg_wanted_) {
			std::string text;
			if (!buildGeneration(&text)) {
				fg_wanted_ = false;
				fg_error_ = text;
			}
		}
	}
	return true;
}

bool D3D11Presenter::acquire(uint32_t slot)
{
	if (slot >= kRingSlots || !ring_[slot] || !frame_)
		return false;
	context_->CopyResource(frame_.Get(), ring_[slot].Get());
	have_frame_ = true;
	display_frames_ = 1;
	between_view_.Reset();
	if (frc_ && frc_->running()) {
		// The converter keeps the last frames: it reads copies that are not overwritten for three frames.
		ID3D11Texture2D *input = fg_inputs_[fg_next_++ % fg_inputs_.size()].Get();
		context_->CopyResource(input, frame_.Get());
		constexpr int64_t kStep = 333333; // AMF only needs rising times; the pacer sets the real display time
		ID3D11Texture2D *between = nullptr;
		std::string text;
		if (frc_->process(input, fg_pts_, kStep, &between, &text)) {
			fg_pts_ += kStep;
			if (between && SUCCEEDED(device_->CreateShaderResourceView(between, nullptr, &between_view_)))
				display_frames_ = 2;
		} else {
			fg_error_ = text;
			fg_wanted_ = false;
			stopGeneration();
		}
	}
	return true;
}

bool D3D11Presenter::setFrameGeneration(bool on, std::string *error)
{
	fg_error_.clear();
	if (!on) {
		fg_wanted_ = false;
		stopGeneration();
		return true;
	}
	fg_wanted_ = true;
	if (!frame_w_)
		return true; // built when the first ring opens and the frame size is known
	if (!buildGeneration(error)) {
		fg_error_ = error ? *error : std::string("Frame generation could not start.");
		fg_wanted_ = false;
		return false;
	}
	return true;
}

bool D3D11Presenter::buildGeneration(std::string *error)
{
	stopGeneration();
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = frame_w_;
	td.Height = frame_h_;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; // as the probe's inputs
	for (auto &texture : fg_inputs_) {
		const HRESULT hr = device_->CreateTexture2D(&td, nullptr, &texture);
		if (FAILED(hr)) {
			stopGeneration();
			return Fail(error, "Could not create a frame generation texture", hr);
		}
	}
	auto frc = std::make_unique<AmfFrc>();
	if (!frc->init(device_.Get(), frame_w_, frame_h_, error)) {
		fg_error_ = error ? *error : std::string();
		stopGeneration();
		return false;
	}
	frc_ = std::move(frc);
	fg_next_ = 0;
	fg_pts_ = 0;
	return true;
}

void D3D11Presenter::stopGeneration()
{
	between_view_.Reset();
	frc_.reset();
	for (auto &texture : fg_inputs_)
		texture.Reset();
	display_frames_ = 1;
}

bool D3D11Presenter::present(const PresentParams &params)
{
	if (!swap_)
		return false;
	if (!target_ && !createTarget())
		return false;
	const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	context_->OMSetRenderTargets(1, target_.GetAddressOf(), nullptr);
	context_->ClearRenderTargetView(target_.Get(), black);
	if (have_frame_) {
		const Crop crop = ClampCrop(params.crop, (int)frame_w_, (int)frame_h_);
		const Size shown = CroppedSize(crop, (int)frame_w_, (int)frame_h_);
		const Rect r = FitRect(shown.w, shown.h, (int)back_w_, (int)back_h_, params.keep_aspect);
		if (r.w > 0 && r.h > 0) {
			const UvTransform uv = CropUv(crop, (int)frame_w_, (int)frame_h_);
			const UvBounds bounds = CropUvBounds(crop, (int)frame_w_, (int)frame_h_);
			D3D11_MAPPED_SUBRESOURCE mapped;
			// A failed Map on this dynamic buffer means the device is lost: the draw goes ahead with the
			// previous contents and the following Present reports the failure.
			if (SUCCEEDED(context_->Map(crop_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
				const float values[8] = {uv.scale_u,   uv.scale_v,   uv.offset_u,  uv.offset_v,
							 bounds.min_u, bounds.min_v, bounds.max_u, bounds.max_v};
				std::memcpy(mapped.pData, values, sizeof(values));
				context_->Unmap(crop_buffer_.Get(), 0);
			}
			context_->VSSetConstantBuffers(0, 1, crop_buffer_.GetAddressOf());
			context_->PSSetConstantBuffers(0, 1, crop_buffer_.GetAddressOf());
			D3D11_VIEWPORT vp = {(float)r.x, (float)r.y, (float)r.w, (float)r.h, 0.0f, 1.0f};
			context_->RSSetViewports(1, &vp);
			context_->IASetInputLayout(nullptr);
			context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			context_->VSSetShader(vs_.Get(), nullptr, 0);
			context_->PSSetShader(ps_.Get(), nullptr, 0);
			ID3D11ShaderResourceView *view = params.generated && between_view_ ? between_view_.Get() : frame_view_.Get();
			context_->PSSetShaderResources(0, 1, &view);
			context_->PSSetSamplers(0, 1, sampler_.GetAddressOf());
			context_->Draw(3, 0);
		}
	}
	captured_.Reset();
	if (params.capture) {
		// Before Present: a flip-model back buffer is undefined afterwards. Buffer 0 is the current one.
		ComPtr<ID3D11Texture2D> back;
		if (SUCCEEDED(swap_->GetBuffer(0, IID_PPV_ARGS(&back)))) {
			D3D11_TEXTURE2D_DESC desc;
			back->GetDesc(&desc);
			desc.BindFlags = 0;
			desc.MiscFlags = 0;
			desc.Usage = D3D11_USAGE_STAGING;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, &captured_)))
				context_->CopyResource(captured_.Get(), back.Get());
		}
	}
	const bool tear = !params.vsync && tearing_;
	const HRESULT hr = swap_->Present(params.vsync ? 1 : 0, tear ? DXGI_PRESENT_ALLOW_TEARING : 0);
	UINT count = 0;
	last_present_count_ = SUCCEEDED(hr) && SUCCEEDED(swap_->GetLastPresentCount(&count)) ? count : 0;
	return SUCCEEDED(hr);
}

bool D3D11Presenter::readBackBuffer(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height)
{
	if (!captured_)
		return false;
	D3D11_TEXTURE2D_DESC desc;
	captured_->GetDesc(&desc);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(captured_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
		captured_.Reset();
		return false;
	}
	const size_t row = (size_t)desc.Width * 4;
	bgra->resize(row * desc.Height);
	for (UINT y = 0; y < desc.Height; ++y)
		std::memcpy(bgra->data() + row * y, static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y,
			    row);
	context_->Unmap(captured_.Get(), 0);
	captured_.Reset();
	*width = desc.Width;
	*height = desc.Height;
	return true;
}

bool D3D11Presenter::resize(uint32_t width, uint32_t height)
{
	if (!swap_)
		return false;
	if (!width || !height)
		return true;
	context_->OMSetRenderTargets(0, nullptr, nullptr);
	target_.Reset();
	if (FAILED(swap_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_flags_)))
		return false;
	setupPacing();
	return createTarget();
}

void D3D11Presenter::setupPacing()
{
	if (waitable_) {
		CloseHandle(waitable_);
		waitable_ = nullptr;
	}
	swap2_.Reset();
	if (!swap_ || FAILED(swap_.As(&swap2_)))
		return; // no waitable object: waitForPace does not wait
	swap2_->SetMaximumFrameLatency(1);
	waitable_ = swap2_->GetFrameLatencyWaitableObject();
}

bool D3D11Presenter::waitForPace(uint32_t timeout_ms)
{
	if (waitable_)
		return WaitForSingleObjectEx(waitable_, timeout_ms, FALSE) != WAIT_TIMEOUT;
	return true;
}

bool D3D11Presenter::pollDisplayed(DisplayedPresent *shown)
{
	// The statistics describe the newest present that has been shown: PresentCount is its count and
	// SyncQPCTime the vertical blank it was shown at (measured here: they change together, once per shown
	// present, and SyncRefreshCount equals PresentRefreshCount). A failure (statistics disjoint or not
	// available yet) means nothing new.
	DXGI_FRAME_STATISTICS fs = {};
	if (!swap_ || FAILED(swap_->GetFrameStatistics(&fs)) || fs.SyncQPCTime.QuadPart <= 0)
		return false;
	if (fs.PresentCount == last_displayed_count_)
		return false;
	last_displayed_count_ = fs.PresentCount;
	shown->present_count = fs.PresentCount;
	shown->display_ns = QpcToNs(fs.SyncQPCTime.QuadPart);
	return true;
}

bool D3D11Presenter::readPixel(uint32_t x, uint32_t y, uint8_t bgra[4])
{
	if (!frame_ || !have_frame_ || x >= frame_w_ || y >= frame_h_)
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = 1;
	td.Height = 1;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging)))
		return false;
	const D3D11_BOX box = {x, y, 0, x + 1, y + 1, 1};
	context_->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, frame_.Get(), 0, &box);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	std::memcpy(bgra, mapped.pData, 4);
	context_->Unmap(staging.Get(), 0);
	return true;
}

} // namespace yavcu
