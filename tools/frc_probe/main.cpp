// SPDX-License-Identifier: GPL-2.0-or-later
// frc_probe: proves that AMD AMF frame rate conversion (AMFFRC) runs on this
// GPU and records how it hands frames back, at several motion sizes.
#include <windows.h>
#include <d3d11.h> // includes d3d10_1.h, which must come before d3d10.h
#include <d3d10.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "public/include/core/Factory.h"
#include "public/include/core/Context.h"
#include "public/include/core/Surface.h"
#include "public/include/core/Trace.h"
#include "public/include/core/Variant.h"
#include "public/include/core/Version.h"
#include "public/include/components/Component.h"
#include "public/include/components/FRC.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kWidth = 1920;
constexpr int kHeight = 1080;
constexpr int kBarWidth = 64;
constexpr int kSteps[] = {48, 64, 80, 96}; // bar movement per input, in pixels
constexpr int kGateStep = 48;              // the gate uses this step only
constexpr int kStepCount = (int)(sizeof(kSteps) / sizeof(kSteps[0]));
constexpr int kFrames = 12;
constexpr int kGateMoved = kFrames - 4; // moved-bar interpolations a 48 px run needs to pass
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

int BarLeft(int frame, int step)
{
	return 200 + frame * step;
}

double BarCentreOf(int frame, int step)
{
	return BarLeft(frame, step) + kBarWidth / 2.0 - 0.5;
}

// BGRA: dark grey background, white vertical bar.
void FillPattern(uint8_t *dst, int pitch, int frame, int step)
{
	const int left = BarLeft(frame, step);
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

// What the middle row of an output shows. A moved bar has about 64 bright and 0 mid pixels;
// a 50/50 blend of two inputs has fewer bright and many mid pixels.
struct BarRead {
	double centre = -1.0; // centre x of the bright pixels, -1 when there are none
	int bright = 0;       // green value above 200
	int mid = 0;          // green value 80 to 200
};

BarRead ReadBar(const uint8_t *src, int pitch)
{
	const uint8_t *row = src + (size_t)(kHeight / 2) * (size_t)pitch;
	BarRead r;
	long long sum = 0;
	for (int x = 0; x < kWidth; ++x) {
		const uint8_t g = row[x * 4 + 1];
		if (g > 200) {
			sum += x;
			++r.bright;
		} else if (g >= 80) {
			++r.mid;
		}
	}
	if (r.bright)
		r.centre = (double)sum / (double)r.bright;
	return r;
}

struct Io {
	std::function<amf::AMFSurfacePtr(int frame)> make_input;
	std::function<BarRead(amf::AMFSurface *surface)> read;
	std::function<void()> gpu_wait; // empty when the probe has no device of its own
};

bool IsWholeBar(const BarRead &r)
{
	return r.bright >= 48 && r.bright <= 80 && r.mid <= 8;
}

bool IsAt(const BarRead &r, int frame, int step)
{
	return frame >= 0 && r.bright > 0 && std::fabs(r.centre - BarCentreOf(frame, step)) < 3.0;
}

// Classes of an output in an in-between slot (the slot where the in-between frame of inputs a and b
// is expected), counted in the summary.
enum SlotClass { kMoved, kBlend, kRepeat, kOther, kSlotClassCount };
const char *const kSlotClassNames[kSlotClassCount] = {"moved", "blend", "repeat", "other"};

SlotClass ClassifySlot(const BarRead &r, int a, int b, int step)
{
	if (IsWholeBar(r) && r.centre > BarCentreOf(a, step) + 3.0 && r.centre < BarCentreOf(b, step) - 3.0)
		return kMoved;
	if (r.mid > 32)
		return kBlend;
	if (IsWholeBar(r) && (IsAt(r, a, step) || IsAt(r, b, step)))
		return kRepeat;
	return kOther;
}

struct Stats {
	double min = 0.0, median = 0.0, max = 0.0;
};

Stats StatsOf(std::vector<double> v)
{
	Stats s;
	if (v.empty())
		return s;
	std::sort(v.begin(), v.end());
	s.min = v.front();
	s.max = v.back();
	const size_t n = v.size();
	s.median = (n % 2) ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
	return s;
}

struct Summary {
	bool started = false;
	int outputs = 0;
	int slots = 0;
	int counts[kSlotClassCount] = {};
};

struct VariantText {
	char text[32];
	explicit VariantText(const amf::AMFVariant &v)
	{
		switch (v.type) {
		case amf::AMF_VARIANT_BOOL:
			snprintf(text, sizeof(text), "%s", v.boolValue ? "true" : "false");
			break;
		case amf::AMF_VARIANT_INT64:
			snprintf(text, sizeof(text), "%lld", (long long)v.int64Value);
			break;
		case amf::AMF_VARIANT_EMPTY:
			snprintf(text, sizeof(text), "(empty)");
			break;
		default:
			snprintf(text, sizeof(text), "(variant type %d)", (int)v.type);
			break;
		}
	}
};

// One FRC run over kFrames inputs. The in-between slot of input i is, for "submit twice",
// the first output of the second submission (pair i-1, i; inputs 1 on), and for "query only",
// the first output of the submission (pair i-2, i-1; inputs 3 on, because inputs 1 and 2 return
// input 0 there while FRC fills its history).
Summary RunFrc(const char *label, amf::AMFContext *context, AMF_FRC_ENGINE engine, bool submit_twice, int step,
	       bool full, const Io &io)
{
	Summary s;
	printf("\n-- %s, %s, step %d px --\n", label, submit_twice ? "submit twice" : "query only", step);

	amf::AMFComponentPtr frc;
	AMF_RESULT res = g_factory->CreateComponent(context, AMFFRC, &frc);
	if (full || res != AMF_OK)
		printf("  CreateComponent(AMFFRC): %ls\n", ResultText(res));
	if (res != AMF_OK || frc == NULL)
		return s;

	struct Prop {
		const wchar_t *name;
		amf::AMFVariant requested;
		AMF_RESULT set;
	};
	Prop props[] = {
		{AMF_FRC_ENGINE_TYPE, amf::AMFVariant((amf_int64)engine), AMF_OK},
		{AMF_FRC_MODE, amf::AMFVariant((amf_int64)FRC_x2_PRESENT), AMF_OK},
		{AMF_FRC_ENABLE_FALLBACK, amf::AMFVariant(false), AMF_OK},
		{AMF_FRC_INDICATOR, amf::AMFVariant(false), AMF_OK},
		{AMF_FRC_PROFILE, amf::AMFVariant((amf_int64)FRC_PROFILE_HIGH), AMF_OK},
		{AMF_FRC_MV_SEARCH_MODE, amf::AMFVariant((amf_int64)FRC_MV_SEARCH_NATIVE), AMF_OK},
		{AMF_FRC_USE_FUTURE_FRAME, amf::AMFVariant(false), AMF_OK},
	};
	for (Prop &p : props)
		p.set = frc->SetProperty(p.name, static_cast<const amf::AMFVariantStruct &>(p.requested));

	res = frc->Init(amf::AMF_SURFACE_BGRA, kWidth, kHeight);
	if (full || res != AMF_OK)
		printf("  Init(BGRA %dx%d): %ls\n", kWidth, kHeight, ResultText(res));

	// Read back after Init, so the values are the ones the component runs with.
	int applied = 0;
	if (full)
		printf("  property                 requested  set result          read-back result    read-back value\n");
	for (const Prop &p : props) {
		amf::AMFVariant back;
		const AMF_RESULT get = frc->GetProperty(p.name, static_cast<amf::AMFVariantStruct *>(&back));
		if (p.set == AMF_OK && get == AMF_OK && back == p.requested)
			++applied;
		if (full)
			printf("  %-24ls %-10s %-19ls %-19ls %s\n", p.name, VariantText(p.requested).text, ResultText(p.set),
			       ResultText(get), get == AMF_OK ? VariantText(back).text : "-");
	}
	if (!full)
		printf("  properties applied (set OK, read back equal): %d of %d\n", applied, (int)(sizeof(props) / sizeof(props[0])));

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

	std::vector<double> calls_ms, gpu_ms, readback_ms;
	if (full)
		printf("  in pass call submit              query               pts        centre bright  mid class\n");
	for (int i = 0; i < kFrames; ++i) {
		amf::AMFSurfacePtr in = io.make_input(i);
		if (in == NULL) {
			printf("  input %d could not be created\n", i);
			break;
		}
		in->SetPts(i * kFrameDuration);
		in->SetDuration(kFrameDuration);

		std::vector<Row> rows;
		std::vector<amf::AMFSurfacePtr> outs;
		const double t0 = NowMs();
		for (int pass = 0; pass < (submit_twice ? 2 : 1); ++pass) {
			const AMF_RESULT submit = frc->SubmitInput(in);
			for (int call = 0; call < 4; ++call) {
				amf::AMFDataPtr data;
				const AMF_RESULT query = frc->QueryOutput(&data);
				const bool has = data != NULL;
				rows.push_back({pass, call, submit, query, has, has ? data->GetPts() : -1});
				if (!has)
					break;
				outs.push_back(amf::AMFSurfacePtr(data));
			}
		}
		const double t1 = NowMs();
		double tg = t1;
		if (io.gpu_wait) {
			io.gpu_wait();
			tg = NowMs();
		}
		std::vector<BarRead> reads;
		for (amf::AMFSurfacePtr &o : outs)
			reads.push_back(io.read(o));
		const double t2 = NowMs();
		if (i >= 1) {
			calls_ms.push_back(t1 - t0);
			if (io.gpu_wait)
				gpu_ms.push_back(tg - t0);
			readback_ms.push_back(t2 - t0);
		}

		// The in-between slot of this input, and the pair it should show.
		const int slot_pass = submit_twice ? 1 : 0;
		const bool has_slot = submit_twice ? i >= 1 : i >= 3;
		const int a = submit_twice ? i - 1 : i - 2;
		const int b = submit_twice ? i : i - 1;

		size_t out_index = 0;
		for (const Row &r : rows) {
			if (!r.surface) {
				if (full)
					printf("  %2d %4d %4d %-19ls %-19ls %-9s %7s %6s %4s -\n", i, r.pass, r.call,
					       ResultText(r.submit), ResultText(r.query), "-", "-", "-", "-");
				continue;
			}
			const BarRead &br = reads[out_index++];
			++s.outputs;
			std::string cls;
			if (has_slot && r.pass == slot_pass && r.call == 0) {
				const SlotClass c = ClassifySlot(br, a, b, step);
				++s.slots;
				++s.counts[c];
				char buf[48];
				snprintf(buf, sizeof(buf), "slot(%d,%d): %s", a, b, kSlotClassNames[c]);
				cls = buf;
			} else if (IsWholeBar(br) && IsAt(br, i, step)) {
				cls = "input i";
			} else if (IsWholeBar(br) && IsAt(br, i - 1, step)) {
				cls = "input i-1";
			} else if (IsWholeBar(br) && IsAt(br, i - 2, step)) {
				cls = "input i-2";
			} else {
				cls = "other";
			}
			if (full)
				printf("  %2d %4d %4d %-19ls %-19ls %-9lld %7.1f %6d %4d %s\n", i, r.pass, r.call,
				       ResultText(r.submit), ResultText(r.query), (long long)r.pts, br.centre, br.bright, br.mid,
				       cls.c_str());
		}
	}
	frc->Terminate();

	printf("  outputs %d, in-between slots %d: moved %d, blend %d, repeat %d, other %d\n", s.outputs, s.slots,
	       s.counts[kMoved], s.counts[kBlend], s.counts[kRepeat], s.counts[kOther]);
	if (step == kGateStep) {
		const Stats c = StatsOf(calls_ms);
		printf("  ms per input, inputs 1-%d, calls only:      min %.2f, median %.2f, max %.2f\n", kFrames - 1, c.min,
		       c.median, c.max);
		if (io.gpu_wait) {
			const Stats g = StatsOf(gpu_ms);
			printf("  ms per input, inputs 1-%d, calls + GPU wait: min %.2f, median %.2f, max %.2f\n", kFrames - 1,
			       g.min, g.median, g.max);
		}
		const Stats b = StatsOf(readback_ms);
		printf("  ms per input, inputs 1-%d, %s: min %.2f, median %.2f, max %.2f\n", kFrames - 1,
		       io.gpu_wait ? "calls + GPU wait + readback" : "calls + readback", b.min, b.median, b.max);
	}
	return s;
}

// Frames allocated by AMF in system memory and converted to the GPU memory type.
Io HostIo(amf::AMFContext *context, amf::AMF_MEMORY_TYPE memory, int step)
{
	Io io;
	io.make_input = [context, memory, step](int frame) -> amf::AMFSurfacePtr {
		amf::AMFSurfacePtr s;
		if (context->AllocSurface(amf::AMF_MEMORY_HOST, amf::AMF_SURFACE_BGRA, kWidth, kHeight, &s) != AMF_OK)
			return amf::AMFSurfacePtr();
		amf::AMFPlane *p = s->GetPlaneAt(0);
		FillPattern(static_cast<uint8_t *>(p->GetNative()), p->GetHPitch(), frame, step);
		if (s->Convert(memory) != AMF_OK)
			return amf::AMFSurfacePtr();
		return s;
	};
	io.read = [](amf::AMFSurface *s) -> BarRead {
		if (s->Convert(amf::AMF_MEMORY_HOST) != AMF_OK)
			return BarRead();
		amf::AMFPlane *p = s->GetPlaneAt(0);
		return ReadBar(static_cast<const uint8_t *>(p->GetNative()), p->GetHPitch());
	};
	return io;
}

// Frames that are the caller's own Direct3D 11 textures, as the app will supply them.
Io NativeDx11Io(amf::AMFContext *context, ID3D11Device *device, std::vector<ComPtr<ID3D11Texture2D>> *keep,
		int step)
{
	Io io;
	io.make_input = [context, device, keep, step](int frame) -> amf::AMFSurfacePtr {
		std::vector<uint8_t> pixels((size_t)kWidth * kHeight * 4);
		FillPattern(pixels.data(), kWidth * 4, frame, step);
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
	auto printed = std::make_shared<bool>(false);
	io.read = [device, printed](amf::AMFSurface *s) -> BarRead {
		ID3D11Texture2D *tex = static_cast<ID3D11Texture2D *>(s->GetPlaneAt(0)->GetNative());
		if (!tex)
			return BarRead();
		D3D11_TEXTURE2D_DESC d;
		tex->GetDesc(&d);
		if (!*printed) {
			printf("  output texture: %ux%u, DXGI format %d, array size %u, bind 0x%x, misc 0x%x, memory type %d\n",
			       d.Width, d.Height, (int)d.Format, d.ArraySize, d.BindFlags, d.MiscFlags,
			       (int)s->GetMemoryType());
			*printed = true;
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
			return BarRead();
		ComPtr<ID3D11DeviceContext> ctx;
		device->GetImmediateContext(&ctx);
		ctx->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, tex, 0, nullptr);
		D3D11_MAPPED_SUBRESOURCE m;
		if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m)))
			return BarRead();
		const BarRead r = ReadBar(static_cast<const uint8_t *>(m.pData), (int)m.RowPitch);
		ctx->Unmap(staging.Get(), 0);
		return r;
	};
	// Waits until the GPU has finished everything submitted so far on the device's immediate context.
	ComPtr<ID3D11Query> query;
	D3D11_QUERY_DESC qd = {D3D11_QUERY_EVENT, 0};
	if (SUCCEEDED(device->CreateQuery(&qd, &query))) {
		io.gpu_wait = [device, query]() {
			ComPtr<ID3D11DeviceContext> ctx;
			device->GetImmediateContext(&ctx);
			ctx->End(query.Get());
			ctx->Flush();
			BOOL done = FALSE;
			while (ctx->GetData(query.Get(), &done, sizeof(done), 0) != S_OK || !done)
				YieldProcessor();
		};
	} else {
		printf("  CreateQuery(D3D11_QUERY_EVENT) failed; no GPU wait figure\n");
	}
	return io;
}

amf::AMFContextPtr MakeContext(amf::AMF_MEMORY_TYPE memory, ID3D11Device *own_device, bool full)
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
	if (full || res != AMF_OK)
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
	printf("Inputs: %d BGRA %dx%d frames, %d px bar, bar centre of input i = %.1f + step x i, input pts = i x %lld;"
	       " steps 48, 64, 80, 96 px; gate: the %d px run has at least %d moved-bar interpolations\n",
	       kFrames, kWidth, kHeight, kBarWidth, BarCentreOf(0, 0), (long long)kFrameDuration, kGateStep, kGateMoved);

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

	// Cases: 0 DX11 AMF device, 1 DX12 AMF device, 2 DX11 own device. Patterns: 0 query only, 1 submit twice.
	const char *const case_labels[3] = {"DX11 engine, AMF device", "DX12 engine, AMF device", "DX11 engine, own device"};
	Summary sweep[3][2][kStepCount];
	bool case_pass[3] = {false, false, false};

	for (int c = 0; c < 3; ++c) {
		for (int variant = 0; variant < 2; ++variant) {
			for (int si = 0; si < kStepCount; ++si) {
				const int step = kSteps[si];
				const bool full = step == kGateStep || c == 2;
				Summary s;
				if (c < 2) {
					const amf::AMF_MEMORY_TYPE memory = c == 0 ? amf::AMF_MEMORY_DX11 : amf::AMF_MEMORY_DX12;
					const AMF_FRC_ENGINE engine = c == 0 ? FRC_ENGINE_DX11 : FRC_ENGINE_DX12;
					if (full)
						printf("\n== %s ==\n", case_labels[c]);
					amf::AMFContextPtr context = MakeContext(memory, nullptr, full);
					if (context == NULL)
						continue;
					s = RunFrc(case_labels[c], context, engine, variant == 1, step, full,
						   HostIo(context, memory, step));
					context->Terminate();
				} else {
					printf("\n== DX11 engine, own device, native textures ==\n");
					ComPtr<ID3D11Device> device;
					ComPtr<ID3D11DeviceContext> ctx;
					const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
					HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
								       D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2, D3D11_SDK_VERSION,
								       &device, nullptr, &ctx);
					if (FAILED(hr)) {
						printf("  D3D11CreateDevice failed: 0x%08lx\n", (unsigned long)hr);
						continue;
					}
					ComPtr<ID3D10Multithread> mt;
					if (SUCCEEDED(device.As(&mt)))
						mt->SetMultithreadProtected(TRUE);
					ComPtr<IDXGIDevice> dxgi_device;
					ComPtr<IDXGIAdapter> adapter;
					DXGI_ADAPTER_DESC desc = {};
					if (SUCCEEDED(device.As(&dxgi_device)) && SUCCEEDED(dxgi_device->GetAdapter(&adapter)))
						adapter->GetDesc(&desc);
					printf("  adapter: %ls\n", desc.Description);
					amf::AMFContextPtr context = MakeContext(amf::AMF_MEMORY_DX11, device.Get(), full);
					if (context == NULL)
						continue;
					std::vector<ComPtr<ID3D11Texture2D>> keep;
					s = RunFrc(case_labels[c], context, FRC_ENGINE_DX11, variant == 1, step, full,
						   NativeDx11Io(context, device.Get(), &keep, step));
					keep.clear();
					context->Terminate();
				}
				sweep[c][variant][si] = s;
				if (step == kGateStep && s.started && s.counts[kMoved] >= kGateMoved)
					case_pass[c] = true;
			}
		}
	}

	printf("\nRESULT DX11: %s\n", case_pass[0] ? "PASS" : "FAIL");
	printf("RESULT DX12: %s\n", case_pass[1] ? "PASS" : "FAIL");
	printf("RESULT DX11-native: %s\n", case_pass[2] ? "PASS" : "FAIL");

	printf("\nMotion sweep: in-between slots as moved/blend/repeat/other, per step in px\n");
	printf("  %-40s", "case, pattern");
	for (int si = 0; si < kStepCount; ++si)
		printf(" %10d", kSteps[si]);
	printf("\n");
	for (int c = 0; c < 3; ++c) {
		for (int variant = 0; variant < 2; ++variant) {
			char name[64];
			snprintf(name, sizeof(name), "%s, %s", case_labels[c], variant ? "submit twice" : "query only");
			printf("  %-40s", name);
			for (int si = 0; si < kStepCount; ++si) {
				const Summary &s = sweep[c][variant][si];
				char cell[32];
				if (s.started)
					snprintf(cell, sizeof(cell), "%d/%d/%d/%d", s.counts[kMoved], s.counts[kBlend],
						 s.counts[kRepeat], s.counts[kOther]);
				else
					snprintf(cell, sizeof(cell), "not run");
				printf(" %10s", cell);
			}
			printf("\n");
		}
	}
	return (case_pass[0] || case_pass[1]) ? 0 : 1;
}
