// SPDX-License-Identifier: GPL-2.0-or-later
// frc_probe: proves that AMD AMF frame rate conversion (AMFFRC) runs on this
// GPU and records how it hands frames back.
#include <windows.h>
#include <d3d11.h> // includes d3d10_1.h, which must come before d3d10.h
#include <d3d10.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

#include "public/include/core/Factory.h"
#include "public/include/core/Context.h"
#include "public/include/core/Surface.h"
#include "public/include/core/Trace.h"
#include "public/include/core/Version.h"
#include "public/include/components/Component.h"
#include "public/include/components/FRC.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kWidth = 1920;
constexpr int kHeight = 1080;
constexpr int kBarWidth = 64;
constexpr int kStep = 48;
constexpr int kFrames = 12;
constexpr amf_pts kFrameDuration = 333333; // 30 fps in 100 ns units

amf::AMFFactory *g_factory = nullptr;
amf::AMFTrace *g_trace = nullptr;

const wchar_t *ResultText(AMF_RESULT r)
{
	return g_trace ? g_trace->GetResultText(r) : L"?";
}

double NowMs()
{
	static LARGE_INTEGER freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f;
	}();
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

int BarLeft(int frame)
{
	return 200 + frame * kStep;
}

// BGRA: dark grey background, white vertical bar.
void FillPattern(uint8_t *dst, int pitch, int frame)
{
	const int left = BarLeft(frame);
	for (int y = 0; y < kHeight; ++y) {
		uint8_t *row = dst + (size_t)y * (size_t)pitch;
		for (int x = 0; x < kWidth; ++x) {
			const uint8_t v = (x >= left && x < left + kBarWidth) ? 255 : 32;
			row[x * 4 + 0] = v;
			row[x * 4 + 1] = v;
			row[x * 4 + 2] = v;
			row[x * 4 + 3] = 255;
		}
	}
}

// Centre x of the bright bar on the middle row, or -1 when there is none.
double BarCentre(const uint8_t *src, int pitch)
{
	const uint8_t *row = src + (size_t)(kHeight / 2) * (size_t)pitch;
	long long sum = 0;
	long long count = 0;
	for (int x = 0; x < kWidth; ++x) {
		if (row[x * 4 + 1] > 144) {
			sum += x;
			++count;
		}
	}
	return count ? (double)sum / (double)count : -1.0;
}

struct Io {
	std::function<amf::AMFSurfacePtr(int frame)> make_input;
	std::function<double(amf::AMFSurface *surface)> read_centre;
};

struct Summary {
	bool started = false;
	int outputs = 0;
	int originals = 0;
	int interpolated = 0;
	int other = 0;
	double submit_ms = 0.0;   // SubmitInput + QueryOutput calls, per input
	double readback_ms = 0.0; // the same plus reading every output back, per input
	bool pass() const { return started && interpolated >= kFrames - 3; }
};

Summary RunFrc(const char *label, amf::AMFContext *context, AMF_FRC_ENGINE engine, bool resubmit, const Io &io)
{
	Summary s;
	printf("\n-- %s, %s --\n", label, resubmit ? "resubmit on AMF_REPEAT" : "query only");

	amf::AMFComponentPtr frc;
	AMF_RESULT res = g_factory->CreateComponent(context, AMFFRC, &frc);
	printf("  CreateComponent(AMFFRC): %ls\n", ResultText(res));
	if (res != AMF_OK || frc == NULL)
		return s;

	frc->SetProperty(AMF_FRC_ENGINE_TYPE, (amf_int64)engine);
	frc->SetProperty(AMF_FRC_MODE, (amf_int64)FRC_x2_PRESENT);
	frc->SetProperty(AMF_FRC_ENABLE_FALLBACK, false);
	frc->SetProperty(AMF_FRC_INDICATOR, false);
	frc->SetProperty(AMF_FRC_PROFILE, (amf_int64)FRC_PROFILE_HIGH);
	frc->SetProperty(AMF_FRC_MV_SEARCH_MODE, (amf_int64)FRC_MV_SEARCH_NATIVE);
	frc->SetProperty(AMF_FRC_USE_FUTURE_FRAME, false);

	res = frc->Init(amf::AMF_SURFACE_BGRA, kWidth, kHeight);
	printf("  Init(BGRA %dx%d): %ls\n", kWidth, kHeight, ResultText(res));
	if (res != AMF_OK) {
		frc->Terminate();
		return s;
	}
	s.started = true;

	struct Row {
		int pass;
		int call;
		AMF_RESULT submit;
		AMF_RESULT query;
		bool surface;
		amf_pts pts;
	};

	printf("  in pass call submit              query               pts       centre  class\n");
	double prev_centre = -1.0;
	int timed = 0;
	for (int i = 0; i < kFrames; ++i) {
		amf::AMFSurfacePtr in = io.make_input(i);
		if (in == NULL) {
			printf("  input %d could not be created\n", i);
			break;
		}
		in->SetPts(i * kFrameDuration);
		in->SetDuration(kFrameDuration);
		const double this_centre = BarLeft(i) + kBarWidth / 2.0 - 0.5;

		std::vector<Row> rows;
		std::vector<amf::AMFSurfacePtr> outs;
		bool saw_repeat = false;
		const double t0 = NowMs();
		for (int pass = 0; pass < (resubmit ? 2 : 1); ++pass) {
			if (pass == 1 && !saw_repeat)
				break;
			const AMF_RESULT submit = frc->SubmitInput(in);
			for (int call = 0; call < 4; ++call) {
				amf::AMFDataPtr data;
				const AMF_RESULT query = frc->QueryOutput(&data);
				const bool has = data != NULL;
				rows.push_back({pass, call, submit, query, has, has ? data->GetPts() : -1});
				if (query == AMF_REPEAT)
					saw_repeat = true;
				if (!has)
					break;
				outs.push_back(amf::AMFSurfacePtr(data));
			}
		}
		const double t1 = NowMs();
		std::vector<double> centres;
		for (amf::AMFSurfacePtr &o : outs)
			centres.push_back(io.read_centre(o));
		const double t2 = NowMs();
		if (i >= 2) {
			s.submit_ms += t1 - t0;
			s.readback_ms += t2 - t0;
			++timed;
		}

		size_t out_index = 0;
		for (const Row &r : rows) {
			const char *cls = "-";
			double centre = -1.0;
			if (r.surface) {
				centre = centres[out_index++];
				++s.outputs;
				if (std::fabs(centre - this_centre) < 3.0) {
					cls = "original";
					++s.originals;
				} else if (prev_centre >= 0 && centre > prev_centre + 3.0 && centre < this_centre - 3.0) {
					cls = "interpolated";
					++s.interpolated;
				} else if (prev_centre >= 0 && std::fabs(centre - prev_centre) < 3.0) {
					cls = "previous";
					++s.other;
				} else {
					cls = "other";
					++s.other;
				}
			}
			printf("  %2d %4d %4d %-19ls %-19ls %-9lld %7.1f %s\n", i, r.pass, r.call, ResultText(r.submit),
			       ResultText(r.query), (long long)r.pts, centre, cls);
		}
		prev_centre = this_centre;
	}
	if (timed) {
		s.submit_ms /= timed;
		s.readback_ms /= timed;
	}
	frc->Terminate();
	printf("  outputs %d: originals %d, interpolated %d, other %d; %.2f ms per input (calls only), %.2f ms (with readback)\n",
	       s.outputs, s.originals, s.interpolated, s.other, s.submit_ms, s.readback_ms);
	return s;
}

// Frames allocated by AMF in system memory and converted to the GPU memory type.
Io HostIo(amf::AMFContext *context, amf::AMF_MEMORY_TYPE memory)
{
	Io io;
	io.make_input = [context, memory](int frame) -> amf::AMFSurfacePtr {
		amf::AMFSurfacePtr s;
		if (context->AllocSurface(amf::AMF_MEMORY_HOST, amf::AMF_SURFACE_BGRA, kWidth, kHeight, &s) != AMF_OK)
			return amf::AMFSurfacePtr();
		amf::AMFPlane *p = s->GetPlaneAt(0);
		FillPattern(static_cast<uint8_t *>(p->GetNative()), p->GetHPitch(), frame);
		if (s->Convert(memory) != AMF_OK)
			return amf::AMFSurfacePtr();
		return s;
	};
	io.read_centre = [](amf::AMFSurface *s) -> double {
		if (s->Convert(amf::AMF_MEMORY_HOST) != AMF_OK)
			return -1.0;
		amf::AMFPlane *p = s->GetPlaneAt(0);
		return BarCentre(static_cast<const uint8_t *>(p->GetNative()), p->GetHPitch());
	};
	return io;
}

// Frames that are the caller's own Direct3D 11 textures, as the app will supply them.
Io NativeDx11Io(amf::AMFContext *context, ID3D11Device *device, std::vector<ComPtr<ID3D11Texture2D>> *keep)
{
	Io io;
	io.make_input = [context, device, keep](int frame) -> amf::AMFSurfacePtr {
		std::vector<uint8_t> pixels((size_t)kWidth * kHeight * 4);
		FillPattern(pixels.data(), kWidth * 4, frame);
		D3D11_TEXTURE2D_DESC d = {};
		d.Width = kWidth;
		d.Height = kHeight;
		d.MipLevels = 1;
		d.ArraySize = 1;
		d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		d.SampleDesc.Count = 1;
		d.Usage = D3D11_USAGE_DEFAULT;
		d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
		D3D11_SUBRESOURCE_DATA init = {pixels.data(), (UINT)kWidth * 4, 0};
		ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&d, &init, &tex)))
			return amf::AMFSurfacePtr();
		keep->push_back(tex);
		amf::AMFSurfacePtr s;
		if (context->CreateSurfaceFromDX11Native(tex.Get(), &s, nullptr) != AMF_OK)
			return amf::AMFSurfacePtr();
		return s;
	};
	io.read_centre = [device](amf::AMFSurface *s) -> double {
		ID3D11Texture2D *tex = static_cast<ID3D11Texture2D *>(s->GetPlaneAt(0)->GetNative());
		if (!tex)
			return -1.0;
		D3D11_TEXTURE2D_DESC d;
		tex->GetDesc(&d);
		static bool printed = false;
		if (!printed) {
			printf("  output texture: %ux%u, DXGI format %d, array size %u, bind 0x%x, misc 0x%x, memory type %d\n",
			       d.Width, d.Height, (int)d.Format, d.ArraySize, d.BindFlags, d.MiscFlags,
			       (int)s->GetMemoryType());
			printed = true;
		}
		D3D11_TEXTURE2D_DESC sd = d;
		sd.ArraySize = 1;
		sd.MipLevels = 1;
		sd.Usage = D3D11_USAGE_STAGING;
		sd.BindFlags = 0;
		sd.MiscFlags = 0;
		sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		ComPtr<ID3D11Texture2D> staging;
		if (FAILED(device->CreateTexture2D(&sd, nullptr, &staging)))
			return -1.0;
		ComPtr<ID3D11DeviceContext> ctx;
		device->GetImmediateContext(&ctx);
		ctx->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, tex, 0, nullptr);
		D3D11_MAPPED_SUBRESOURCE m;
		if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m)))
			return -1.0;
		const double centre = BarCentre(static_cast<const uint8_t *>(m.pData), (int)m.RowPitch);
		ctx->Unmap(staging.Get(), 0);
		return centre;
	};
	return io;
}

amf::AMFContextPtr MakeContext(amf::AMF_MEMORY_TYPE memory, ID3D11Device *own_device)
{
	amf::AMFContextPtr context;
	AMF_RESULT res = g_factory->CreateContext(&context);
	if (res != AMF_OK) {
		printf("  CreateContext: %ls\n", ResultText(res));
		return amf::AMFContextPtr();
	}
	if (memory == amf::AMF_MEMORY_DX11) {
		res = context->InitDX11(own_device);
	} else {
		amf::AMFContext2Ptr context2(context);
		res = context2 != NULL ? context2->InitDX12(nullptr) : AMF_NOT_SUPPORTED;
	}
	printf("  device init: %ls\n", ResultText(res));
	if (res != AMF_OK)
		return amf::AMFContextPtr();
	return context;
}

} // namespace

int main()
{
	HMODULE dll = LoadLibraryW(AMF_DLL_NAME);
	if (!dll) {
		printf("RESULT: FAIL (amfrt64.dll not found; the AMD driver's AMF runtime is missing)\n");
		return 2;
	}
	AMFInit_Fn init = (AMFInit_Fn)GetProcAddress(dll, AMF_INIT_FUNCTION_NAME);
	AMFQueryVersion_Fn query_version = (AMFQueryVersion_Fn)GetProcAddress(dll, AMF_QUERY_VERSION_FUNCTION_NAME);
	if (!init || !query_version) {
		printf("RESULT: FAIL (AMFInit or AMFQueryVersion missing from amfrt64.dll)\n");
		return 2;
	}
	amf_uint64 runtime = 0;
	query_version(&runtime);
	printf("AMF runtime %llu.%llu.%llu.%llu, headers %d.%d.%d.%d\n", (runtime >> 48) & 0xffff,
	       (runtime >> 32) & 0xffff, (runtime >> 16) & 0xffff, runtime & 0xffff, AMF_VERSION_MAJOR,
	       AMF_VERSION_MINOR, AMF_VERSION_RELEASE, AMF_VERSION_BUILD_NUM);

	AMF_RESULT res = init(AMF_FULL_VERSION, &g_factory);
	if (res != AMF_OK || !g_factory) {
		printf("AMFInit with the header version failed (%d); retrying with the runtime's own version\n", (int)res);
		res = init(runtime, &g_factory);
	}
	if (res != AMF_OK || !g_factory) {
		printf("RESULT: FAIL (AMFInit failed, result %d)\n", (int)res);
		return 2;
	}
	g_factory->GetTrace(&g_trace);

	// Phase A: AMF's own devices, both engines, both call patterns.
	struct EngineCase {
		const char *label;
		amf::AMF_MEMORY_TYPE memory;
		AMF_FRC_ENGINE engine;
	};
	const EngineCase cases[] = {
		{"DX11 engine, AMF device", amf::AMF_MEMORY_DX11, FRC_ENGINE_DX11},
		{"DX12 engine, AMF device", amf::AMF_MEMORY_DX12, FRC_ENGINE_DX12},
	};
	bool engine_pass[2] = {false, false};
	bool dx11_resubmit_better = false;
	for (int c = 0; c < 2; ++c) {
		for (int variant = 0; variant < 2; ++variant) {
			printf("\n== %s ==\n", cases[c].label);
			amf::AMFContextPtr context = MakeContext(cases[c].memory, nullptr);
			if (context == NULL)
				continue;
			const Summary s = RunFrc(cases[c].label, context, cases[c].engine, variant == 1,
						 HostIo(context, cases[c].memory));
			if (s.pass()) {
				if (c == 0 && variant == 1 && !engine_pass[0])
					dx11_resubmit_better = true;
				engine_pass[c] = true;
			}
			context->Terminate();
		}
	}

	// Phase B: the caller's own Direct3D 11 device and textures.
	bool native_pass = false;
	{
		printf("\n== DX11 engine, own device, native textures ==\n");
		ComPtr<ID3D11Device> device;
		ComPtr<ID3D11DeviceContext> ctx;
		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
		HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
					       levels, 2, D3D11_SDK_VERSION, &device, nullptr, &ctx);
		if (FAILED(hr)) {
			printf("  D3D11CreateDevice failed: 0x%08lx\n", (unsigned long)hr);
		} else {
			ComPtr<ID3D10Multithread> mt;
			if (SUCCEEDED(device.As(&mt)))
				mt->SetMultithreadProtected(TRUE);
			ComPtr<IDXGIDevice> dxgi_device;
			ComPtr<IDXGIAdapter> adapter;
			DXGI_ADAPTER_DESC desc = {};
			if (SUCCEEDED(device.As(&dxgi_device)) && SUCCEEDED(dxgi_device->GetAdapter(&adapter)))
				adapter->GetDesc(&desc);
			printf("  adapter: %ls\n", desc.Description);
			amf::AMFContextPtr context = MakeContext(amf::AMF_MEMORY_DX11, device.Get());
			if (context != NULL) {
				std::vector<ComPtr<ID3D11Texture2D>> keep;
				const Summary s = RunFrc("DX11 engine, own device", context, FRC_ENGINE_DX11,
							 dx11_resubmit_better,
							 NativeDx11Io(context, device.Get(), &keep));
				native_pass = s.pass();
				keep.clear();
				context->Terminate();
			}
		}
	}

	printf("\nRESULT DX11: %s\n", engine_pass[0] ? "PASS" : "FAIL");
	printf("RESULT DX12: %s\n", engine_pass[1] ? "PASS" : "FAIL");
	printf("RESULT DX11-native: %s\n", native_pass ? "PASS" : "FAIL");
	return (engine_pass[0] || engine_pass[1]) ? 0 : 1;
}
