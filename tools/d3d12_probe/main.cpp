// SPDX-License-Identifier: GPL-2.0-or-later
// Plan 16, task 1: what Microsoft's 11-on-12 layer does on this PC, before the Direct3D 12 renderer is built on it. The probe
// makes frame textures with NT handles the way the frame tap does (on a Direct3D 11 device of its own, on adapter 0, as libobs's),
// builds a Direct3D 12 device on adapter 0 with a Direct3D 11 device on top through the layer, and tries: opening the frames two
// ways (read-only handles, then read and write); AMD's x2 (AmfFrc) on the layer's device; timing queries around a compute
// dispatch; and a swap chain on the Direct3D 12 queue in a window (the frame-latency wait, the display times, a resize). One line
// per case, then four summary lines. Exit 0: at least one way opened the frames; 1: none did, or the layer could not start.
#include <windows.h>
#include <d3d10_1.h>
#include <d3d11_1.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "output/amf_frc.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT kW = 640;
constexpr UINT kH = 360;
constexpr UINT kSlots = 3;

const char *Result(bool pass)
{
	return pass ? "PASS" : "FAIL";
}

std::string Hex(const char *what, HRESULT hr)
{
	char text[256];
	snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
	return text;
}

// The probe's frame pattern: pixel (x, y) of slot s is B = x mod 256, G = y mod 256, R = 0x80 + s, A = 255.
uint32_t PatternPixel(UINT x, UINT y, UINT slot)
{
	return 0xFF000000u | ((0x80u + slot) << 16) | ((y & 0xFFu) << 8) | (x & 0xFFu);
}

// Waits until the device's queued work is done (an event query), at most 2 s.
void WaitForDevice(ID3D11Device *device, ID3D11DeviceContext *context)
{
	D3D11_QUERY_DESC qd = {D3D11_QUERY_EVENT, 0};
	ComPtr<ID3D11Query> query;
	if (FAILED(device->CreateQuery(&qd, &query)))
		return;
	context->End(query.Get());
	context->Flush();
	BOOL done = FALSE;
	for (int i = 0; i < 2000 && context->GetData(query.Get(), &done, sizeof(done), 0) != S_OK; ++i)
		Sleep(1);
}

// The frame tap's side: a Direct3D 11 device on adapter 0 and BGRA textures shared with NT handles, as the ring is made.
struct Producer {
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	std::array<ComPtr<ID3D11Texture2D>, kSlots> textures;
	std::array<HANDLE, kSlots> handles{};
	~Producer()
	{
		for (HANDLE h : handles)
			if (h)
				CloseHandle(h);
	}
};

bool MakeProducer(IDXGIAdapter1 *adapter, DWORD access, Producer *p, std::string *why)
{
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	HRESULT hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
				       D3D11_SDK_VERSION, &p->device, nullptr, &p->context);
	if (FAILED(hr)) {
		*why = Hex("the producer's Direct3D 11 device", hr);
		return false;
	}
	std::vector<uint32_t> pixels((size_t)kW * kH);
	for (UINT slot = 0; slot < kSlots; ++slot) {
		for (UINT y = 0; y < kH; ++y)
			for (UINT x = 0; x < kW; ++x)
				pixels[(size_t)y * kW + x] = PatternPixel(x, y, slot);
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = kW;
		td.Height = kH;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
		td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED; // as frame_tap.cpp's ring
		const D3D11_SUBRESOURCE_DATA init = {pixels.data(), kW * 4, 0};
		hr = p->device->CreateTexture2D(&td, &init, &p->textures[slot]);
		ComPtr<IDXGIResource1> resource;
		if (SUCCEEDED(hr))
			hr = p->textures[slot].As(&resource);
		if (SUCCEEDED(hr))
			hr = resource->CreateSharedHandle(nullptr, access, nullptr, &p->handles[slot]);
		if (FAILED(hr)) {
			*why = Hex("a shared frame texture or its handle", hr);
			return false;
		}
	}
	// The frame tap publishes a slot only once its copy is done; here the initial pixels must be in place before the layer reads.
	WaitForDevice(p->device.Get(), p->context.Get());
	return true;
}

// The Direct3D 12 device, its queue and fence, and the Direct3D 11 device the 11-on-12 layer puts on top.
struct Layer {
	ComPtr<ID3D12Device> device12;
	ComPtr<ID3D12CommandQueue> queue;
	ComPtr<ID3D12Fence> fence;
	HANDLE fence_event = nullptr;
	UINT64 fence_value = 0;
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11Device1> device1;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<ID3D11On12Device> on12;
	bool multithread = false;
	~Layer()
	{
		if (fence_event)
			CloseHandle(fence_event);
	}
	// The Direct3D 11 work handed to the queue, and the queue done with it (at most 2 s).
	void waitIdle()
	{
		if (context)
			context->Flush();
		if (!queue || !fence || !fence_event)
			return;
		const UINT64 value = ++fence_value;
		if (FAILED(queue->Signal(fence.Get(), value)))
			return;
		if (fence->GetCompletedValue() < value && SUCCEEDED(fence->SetEventOnCompletion(value, fence_event)))
			WaitForSingleObject(fence_event, 2000);
	}
};

bool MakeLayer(IDXGIAdapter1 *adapter, Layer *l, std::string *why)
{
	HRESULT hr = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&l->device12));
	if (FAILED(hr)) {
		*why = Hex("Could not create the Direct3D 12 device", hr);
		return false;
	}
	D3D12_COMMAND_QUEUE_DESC qd = {};
	qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	hr = l->device12->CreateCommandQueue(&qd, IID_PPV_ARGS(&l->queue));
	if (SUCCEEDED(hr))
		hr = l->device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&l->fence));
	if (FAILED(hr)) {
		*why = Hex("Could not create the Direct3D 12 queue or fence", hr);
		return false;
	}
	l->fence_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	IUnknown *queues[] = {l->queue.Get()};
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	D3D_FEATURE_LEVEL chosen = D3D_FEATURE_LEVEL_11_0;
	hr = D3D11On12CreateDevice(l->device12.Get(), D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2, queues, 1, 0, &l->device,
				   &l->context, &chosen);
	if (FAILED(hr)) {
		*why = Hex("The 11-on-12 layer could not start", hr);
		return false;
	}
	if (FAILED(l->device.As(&l->device1)) || FAILED(l->device.As(&l->on12))) {
		*why = "The 11-on-12 device has no ID3D11Device1 or no ID3D11On12Device";
		return false;
	}
	ComPtr<ID3D10Multithread> multithread;
	l->multithread = SUCCEEDED(l->device.As(&multithread));
	if (l->multithread)
		multithread->SetMultithreadProtected(TRUE); // AmfFrc needs it, as on Direct3D 11
	std::printf("11-on-12 device: feature level %s\n", chosen == D3D_FEATURE_LEVEL_11_1 ? "11.1" : "11.0");
	return true;
}

// Copies `source` on the layer into a staging texture and compares it with the slot's pattern.
bool CopyMatches(Layer &l, ID3D11Texture2D *source, bool wrapped, UINT slot, std::string *detail)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = kW;
	td.Height = kH;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	HRESULT hr = l.device->CreateTexture2D(&td, nullptr, &staging);
	if (FAILED(hr)) {
		*detail = Hex("no staging texture", hr);
		return false;
	}
	ID3D11Resource *resource = source;
	if (wrapped)
		l.on12->AcquireWrappedResources(&resource, 1);
	l.context->CopyResource(staging.Get(), source);
	if (wrapped)
		l.on12->ReleaseWrappedResources(&resource, 1);
	l.context->Flush();
	D3D11_MAPPED_SUBRESOURCE mapped;
	hr = l.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
	if (FAILED(hr)) {
		*detail = Hex("the staging copy could not be read", hr);
		return false;
	}
	size_t wrong = 0;
	for (UINT y = 0; y < kH; ++y) {
		const uint32_t *row = reinterpret_cast<const uint32_t *>(static_cast<const uint8_t *>(mapped.pData) +
									 (size_t)mapped.RowPitch * y);
		for (UINT x = 0; x < kW; ++x)
			wrong += row[x] != PatternPixel(x, y, slot) ? 1 : 0;
	}
	l.context->Unmap(staging.Get(), 0);
	*detail = wrong == 0 ? std::string("all pixels match")
			     : std::to_string(wrong) + " of " + std::to_string(kW * kH) + " pixels differ";
	return wrong == 0;
}

// Opens every slot one way and compares it; true when all three open and match.
bool FramesCase(Layer &l, const Producer &p, int way, const char *access_name)
{
	int good = 0;
	std::string last;
	for (UINT slot = 0; slot < kSlots; ++slot) {
		ComPtr<ID3D11Texture2D> texture;
		HRESULT hr = E_FAIL;
		if (way == 1) {
			hr = l.device1->OpenSharedResource1(p.handles[slot], IID_PPV_ARGS(&texture));
		} else {
			ComPtr<ID3D12Resource> resource;
			hr = l.device12->OpenSharedHandle(p.handles[slot], IID_PPV_ARGS(&resource));
			if (SUCCEEDED(hr)) {
				const D3D11_RESOURCE_FLAGS flags = {D3D11_BIND_SHADER_RESOURCE, 0, 0, 0};
				hr = l.on12->CreateWrappedResource(resource.Get(), &flags, D3D12_RESOURCE_STATE_COMMON,
								   D3D12_RESOURCE_STATE_COMMON, IID_PPV_ARGS(&texture));
			}
		}
		if (FAILED(hr)) {
			last = Hex("did not open", hr);
			continue;
		}
		good += CopyMatches(l, texture.Get(), way == 2, slot, &last) ? 1 : 0;
	}
	const bool pass = good == (int)kSlots;
	std::printf("frames, way %d (%s), %s handles: %s (%d of %u slots open and match; last: %s)\n", way,
		    way == 1 ? "OpenSharedResource1 on the 11-on-12 device" : "OpenSharedHandle on Direct3D 12, wrapped",
		    access_name, Result(pass), good, kSlots, last.c_str());
	return pass;
}

// AMD's x2 on the layer's device: frc_check.cpp's moving bar (12 inputs, 48 px a step); at least 8 in-between frames with the
// bar between its neighbours pass.
constexpr int kFrcW = 1920;
constexpr int kFrcH = 1080;
constexpr int kBar = 64;
constexpr int kStep = 48;
constexpr int kFrcFrames = 12;

ComPtr<ID3D11Texture2D> MakeBarFrame(ID3D11Device *device, int frame)
{
	std::vector<uint8_t> pixels((size_t)kFrcW * kFrcH * 4, 0);
	const int left = 200 + kStep * frame;
	for (int y = 0; y < kFrcH; ++y)
		for (int x = left; x < left + kBar; ++x) {
			uint8_t *px = &pixels[((size_t)y * kFrcW + x) * 4];
			px[0] = px[1] = px[2] = px[3] = 255;
		}
	D3D11_TEXTURE2D_DESC d = {};
	d.Width = kFrcW;
	d.Height = kFrcH;
	d.MipLevels = 1;
	d.ArraySize = 1;
	d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	d.SampleDesc.Count = 1;
	d.Usage = D3D11_USAGE_DEFAULT;
	d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	const D3D11_SUBRESOURCE_DATA init = {pixels.data(), (UINT)kFrcW * 4, 0};
	ComPtr<ID3D11Texture2D> texture;
	device->CreateTexture2D(&d, &init, &texture);
	return texture;
}

// The centre of the bright pixels of the middle row (red above 128), the bright width (red above 200) and the mid pixels.
void ReadBar(Layer &l, ID3D11Texture2D *texture, double *centre, int *bright, int *mid)
{
	*centre = -1.0;
	*bright = *mid = 0;
	D3D11_TEXTURE2D_DESC d;
	texture->GetDesc(&d);
	d.ArraySize = 1;
	d.MipLevels = 1;
	d.Usage = D3D11_USAGE_STAGING;
	d.BindFlags = 0;
	d.MiscFlags = 0;
	d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(l.device->CreateTexture2D(&d, nullptr, &staging)))
		return;
	l.context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture, 0, nullptr);
	D3D11_MAPPED_SUBRESOURCE m;
	if (FAILED(l.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m)))
		return;
	const uint8_t *row = static_cast<const uint8_t *>(m.pData) + (size_t)m.RowPitch * (kFrcH / 2);
	double sum = 0.0;
	int count = 0;
	for (int x = 0; x < kFrcW; ++x) {
		const int red = row[x * 4 + 2];
		if (red > 128) {
			sum += x;
			++count;
		}
		*bright += red > 200 ? 1 : 0;
		*mid += red >= 64 && red <= 192 ? 1 : 0;
	}
	l.context->Unmap(staging.Get(), 0);
	*centre = count ? sum / count : -1.0;
}

// "PASS", "FAIL" or "SKIPPED" (no AMF runtime on this PC).
const char *AmfCase(Layer &l)
{
	yavcu::AmfFrc frc;
	std::string error;
	if (!frc.init(l.device.Get(), kFrcW, kFrcH, &error)) {
		const bool skipped = error.find("amfrt64.dll") != std::string::npos;
		std::printf("amf x2 on the 11-on-12 device: %s (init: %s)\n", skipped ? "SKIPPED" : "FAIL", error.c_str());
		return skipped ? "SKIPPED" : "FAIL";
	}
	std::vector<ComPtr<ID3D11Texture2D>> keep; // the inputs stay alive for the whole run, as AmfFrc asks
	int matched = 0;
	for (int i = 0; i < kFrcFrames; ++i) {
		ComPtr<ID3D11Texture2D> input = MakeBarFrame(l.device.Get(), i);
		if (!input) {
			std::printf("amf x2 on the 11-on-12 device: FAIL (input %d could not be made)\n", i);
			return "FAIL";
		}
		keep.push_back(input);
		ID3D11Texture2D *between = nullptr;
		if (!frc.process(input.Get(), (int64_t)i * 333333, 333333, &between, &error)) {
			std::printf("amf x2 on the 11-on-12 device: FAIL (process %d: %s)\n", i, error.c_str());
			return "FAIL";
		}
		if (i == 0 || !between)
			continue;
		double centre = 0.0;
		int bright = 0, mid = 0;
		ReadBar(l, between, &centre, &bright, &mid);
		const double expected = 200.0 + kStep * (i - 0.5) + kBar / 2.0 - 0.5;
		const bool ok = centre >= 0.0 && std::fabs(centre - expected) <= 12.0 && std::abs(bright - kBar) <= 12 && mid < 16;
		matched += ok ? 1 : 0;
	}
	frc.shutdown();
	const bool pass = matched >= 8;
	std::printf("amf x2 on the 11-on-12 device: %s (bar between its neighbours in %d of %d in-between frames, need 8)\n",
		    Result(pass), matched, kFrcFrames - 1);
	return pass ? "PASS" : "FAIL";
}

// A compute dispatch between two timestamps, read back without a wait longer than 1 s.
bool TimingCase(Layer &l)
{
	static const char kShader[] = "RWTexture2D<float4> output : register(u0);\n"
				      "[numthreads(8, 8, 1)]\n"
				      "void main(uint3 id : SV_DispatchThreadID)\n"
				      "{\n"
				      "\toutput[id.xy] = float4(id.x / 640.0, id.y / 360.0, 0.5, 1.0);\n"
				      "}\n";
	ComPtr<ID3DBlob> code, errors;
	HRESULT hr = D3DCompile(kShader, sizeof(kShader) - 1, "probe_cs", nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, &errors);
	ComPtr<ID3D11ComputeShader> shader;
	if (SUCCEEDED(hr))
		hr = l.device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = kW;
	td.Height = kH;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	ComPtr<ID3D11Texture2D> target;
	ComPtr<ID3D11UnorderedAccessView> uav;
	if (SUCCEEDED(hr))
		hr = l.device->CreateTexture2D(&td, nullptr, &target);
	if (SUCCEEDED(hr))
		hr = l.device->CreateUnorderedAccessView(target.Get(), nullptr, &uav);
	ComPtr<ID3D11Query> disjoint, start, end;
	const D3D11_QUERY_DESC dq = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, tq = {D3D11_QUERY_TIMESTAMP, 0};
	if (SUCCEEDED(hr))
		hr = l.device->CreateQuery(&dq, &disjoint);
	if (SUCCEEDED(hr))
		hr = l.device->CreateQuery(&tq, &start);
	if (SUCCEEDED(hr))
		hr = l.device->CreateQuery(&tq, &end);
	if (FAILED(hr)) {
		std::printf("timing queries: FAIL (%s)\n", Hex("the shader, its texture or a query could not be made", hr).c_str());
		return false;
	}
	l.context->Begin(disjoint.Get());
	l.context->End(start.Get());
	l.context->CSSetShader(shader.Get(), nullptr, 0);
	l.context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
	l.context->Dispatch(kW / 8, kH / 8, 1);
	ID3D11UnorderedAccessView *none = nullptr;
	l.context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
	l.context->End(end.Get());
	l.context->End(disjoint.Get());
	l.context->Flush();
	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj = {};
	UINT64 t0 = 0, t1 = 0;
	bool back = false;
	for (int i = 0; i < 1000 && !back; ++i) {
		back = l.context->GetData(disjoint.Get(), &dj, sizeof(dj), 0) == S_OK &&
		       l.context->GetData(start.Get(), &t0, sizeof(t0), 0) == S_OK &&
		       l.context->GetData(end.Get(), &t1, sizeof(t1), 0) == S_OK;
		if (!back)
			Sleep(1);
	}
	const bool pass = back && !dj.Disjoint && dj.Frequency > 0 && t1 >= t0;
	std::printf("timing queries: %s (came back %s, disjoint %s, %.3f ms on the graphics card)\n", Result(pass),
		    back ? "yes" : "no", dj.Disjoint ? "yes" : "no",
		    dj.Frequency ? (double)(t1 - t0) * 1000.0 / (double)dj.Frequency : 0.0);
	return pass;
}

LRESULT CALLBACK ProbeWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

void Pump()
{
	MSG msg;
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
}

struct WindowResult {
	bool wait_pass = false;
	bool statistics_pass = false;
	bool resize_pass = false;
};

// A swap chain on the Direct3D 12 queue, its back buffers wrapped for the 11-on-12 device, cleared and presented 120 times with
// VSync and the frame-latency wait; then a resize and 10 presents more.
WindowResult WindowCase(Layer &l, IDXGIFactory4 *factory)
{
	WindowResult r;
	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSW wc = {};
	wc.lpfnWndProc = ProbeWindowProc;
	wc.hInstance = instance;
	wc.lpszClassName = L"YavcuD3D12Probe";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU Direct3D 12 probe", WS_POPUP, 60, 60, (int)kW,
				    (int)kH, nullptr, nullptr, instance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	Pump();
	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = kW;
	sd.Height = kH;
	sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = 3;
	sd.Scaling = DXGI_SCALING_STRETCH;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
	ComPtr<IDXGISwapChain1> swap1;
	ComPtr<IDXGISwapChain3> swap;
	HRESULT hr = factory->CreateSwapChainForHwnd(l.queue.Get(), hwnd, &sd, nullptr, nullptr, &swap1);
	if (SUCCEEDED(hr))
		hr = swap1.As(&swap);
	if (FAILED(hr)) {
		std::printf("swap chain on the Direct3D 12 queue: FAIL (%s)\n", Hex("not made", hr).c_str());
		DestroyWindow(hwnd);
		return r;
	}
	swap->SetMaximumFrameLatency(1);
	HANDLE waitable = swap->GetFrameLatencyWaitableObject();
	std::array<ComPtr<ID3D11Texture2D>, 3> wrapped;
	std::array<ComPtr<ID3D11RenderTargetView>, 3> views;
	auto wrap = [&]() {
		const D3D11_RESOURCE_FLAGS flags = {D3D11_BIND_RENDER_TARGET, 0, 0, 0};
		for (UINT i = 0; i < 3; ++i) {
			ComPtr<ID3D12Resource> buffer;
			if (FAILED(swap->GetBuffer(i, IID_PPV_ARGS(&buffer))) ||
			    FAILED(l.on12->CreateWrappedResource(buffer.Get(), &flags, D3D12_RESOURCE_STATE_PRESENT,
								 D3D12_RESOURCE_STATE_PRESENT, IID_PPV_ARGS(&wrapped[i]))) ||
			    FAILED(l.device->CreateRenderTargetView(wrapped[i].Get(), nullptr, &views[i])))
				return false;
		}
		return true;
	};
	auto unwrap = [&]() {
		l.context->OMSetRenderTargets(0, nullptr, nullptr);
		for (UINT i = 0; i < 3; ++i) {
			views[i].Reset();
			wrapped[i].Reset();
		}
		l.context->ClearState();
		l.waitIdle();
	};
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	int waits_ok = 0, waits_late = 0, presents_ok = 0, shown = 0, intervals = 0;
	UINT last_count = 0;
	LONGLONG last_qpc = 0, interval_sum = 0;
	auto presentFrames = [&](int count) {
		for (int i = 0; i < count; ++i) {
			Pump();
			if (waitable)
				(WaitForSingleObjectEx(waitable, 1000, FALSE) == WAIT_OBJECT_0 ? waits_ok : waits_late) += 1;
			const UINT index = swap->GetCurrentBackBufferIndex();
			ID3D11Resource *buffer = wrapped[index].Get();
			l.on12->AcquireWrappedResources(&buffer, 1);
			const float colour[4] = {0.1f, (float)(i % 60) / 60.0f, 0.3f, 1.0f};
			l.context->ClearRenderTargetView(views[index].Get(), colour);
			l.on12->ReleaseWrappedResources(&buffer, 1);
			l.context->Flush();
			presents_ok += SUCCEEDED(swap->Present(1, 0)) ? 1 : 0;
			DXGI_FRAME_STATISTICS fs = {};
			if (SUCCEEDED(swap->GetFrameStatistics(&fs)) && fs.SyncQPCTime.QuadPart > 0 && fs.PresentCount != last_count) {
				if (last_count != 0 && fs.PresentCount == last_count + 1) {
					interval_sum += fs.SyncQPCTime.QuadPart - last_qpc;
					++intervals;
				}
				last_count = fs.PresentCount;
				last_qpc = fs.SyncQPCTime.QuadPart;
				++shown;
			}
		}
	};
	if (!wrap()) {
		std::printf("wrapping the back buffers: FAIL\n");
	} else {
		presentFrames(120);
		r.wait_pass = presents_ok == 120 && waits_ok >= 110;
		r.statistics_pass = shown >= 60;
		std::printf("frame-latency wait: %s (%d of 120 presents succeeded, the wait signalled %d times, timed out %d times)\n",
			    Result(r.wait_pass), presents_ok, waits_ok, waits_late);
		std::printf("frame statistics: %s (%d presents seen on the screen, mean interval %.3f ms over %d)\n",
			    Result(r.statistics_pass), shown,
			    intervals ? (double)interval_sum * 1000.0 / (double)frequency.QuadPart / intervals : 0.0, intervals);
		unwrap();
		hr = swap->ResizeBuffers(0, kW / 2, kH / 2, DXGI_FORMAT_UNKNOWN, sd.Flags);
		bool resized = SUCCEEDED(hr) && wrap();
		if (resized) {
			if (waitable)
				CloseHandle(waitable);
			waitable = swap->GetFrameLatencyWaitableObject();
			presents_ok = 0;
			presentFrames(10);
			resized = presents_ok == 10;
		}
		r.resize_pass = resized;
		std::printf("resize: %s (%s, %d of 10 presents after it)\n", Result(resized), Hex("ResizeBuffers", hr).c_str(),
			    presents_ok);
	}
	unwrap();
	if (waitable)
		CloseHandle(waitable);
	swap.Reset();
	swap1.Reset();
	DestroyWindow(hwnd);
	Pump();
	return r;
}

} // namespace

int main()
{
	ComPtr<IDXGIFactory4> factory;
	ComPtr<IDXGIAdapter1> adapter;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters1(0, &adapter))) {
		std::printf("No DXGI factory or no adapter 0.\nRESULT: FAIL\n");
		return 1;
	}
	DXGI_ADAPTER_DESC1 desc = {};
	adapter->GetDesc1(&desc);
	LARGE_INTEGER umd = {};
	adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd);
	std::printf("adapter 0: %ls, driver %u.%u.%u.%u\n", desc.Description, (unsigned)HIWORD(umd.HighPart),
		    (unsigned)LOWORD(umd.HighPart), (unsigned)HIWORD(umd.LowPart), (unsigned)LOWORD(umd.LowPart));

	Layer layer;
	std::string why;
	if (!MakeLayer(adapter.Get(), &layer, &why)) {
		std::printf("%s\nsummary: the 11-on-12 layer could not start\nRESULT: FAIL\n", why.c_str());
		return 1;
	}

	bool frames[2][2] = {}; // [read-write][way - 1]
	const DWORD accesses[2] = {DXGI_SHARED_RESOURCE_READ, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE};
	const char *access_names[2] = {"read-only", "read-write"};
	for (int a = 0; a < 2; ++a) {
		Producer producer;
		if (!MakeProducer(adapter.Get(), accesses[a], &producer, &why)) {
			std::printf("frames, %s handles: FAIL (%s)\n", access_names[a], why.c_str());
			continue;
		}
		for (int way = 1; way <= 2; ++way)
			frames[a][way - 1] = FramesCase(layer, producer, way, access_names[a]);
	}
	const char *amf = AmfCase(layer);
	const bool timing = TimingCase(layer);
	const WindowResult window = WindowCase(layer, factory.Get());

	std::printf("summary: frames way 1 read-only %s, way 2 read-only %s, way 1 read-write %s, way 2 read-write %s\n",
		    Result(frames[0][0]), Result(frames[0][1]), Result(frames[1][0]), Result(frames[1][1]));
	std::printf("summary: amf x2 on 11-on-12: %s\n", amf);
	std::printf("summary: timing queries %s, multithread protection %s\n", Result(timing), layer.multithread ? "yes" : "no");
	std::printf("summary: frame-latency wait %s, frame statistics %s, resize %s\n", Result(window.wait_pass),
		    Result(window.statistics_pass), Result(window.resize_pass));
	const bool any_way = frames[0][0] || frames[0][1] || frames[1][0] || frames[1][1];
	std::printf("RESULT: %s\n", any_way ? "PASS" : "FAIL (no way opened the frames)");
	return any_way ? 0 : 1;
}
