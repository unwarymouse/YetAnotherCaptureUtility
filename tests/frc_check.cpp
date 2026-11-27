// SPDX-License-Identifier: GPL-2.0-or-later
// Checks AmfFrc on the real GPU: 12 inputs with a bar that moves 48 px each; from the second input on the
// generated frame must show the bar between the bars of its two neighbours. Exit 0 passes (or skips: no AMF
// runtime on this machine), 1 fails.
#include <windows.h>
#include <d3d11.h>
#include <d3d10.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <vector>
#include "core/foreground_guard.h"
#include "output/amf_frc.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kWidth = 1920;
constexpr int kHeight = 1080;
constexpr int kBar = 64;
constexpr int kStep = 48;
constexpr int kFrames = 12;
constexpr int64_t kDuration = 333333; // 30 fps in 100 ns units

double BarCentre(int frame)
{
	return 200.0 + kStep * frame + kBar / 2.0 - 0.5;
}

ComPtr<ID3D11Texture2D> MakeFrame(ID3D11Device *device, int frame)
{
	std::vector<uint8_t> pixels((size_t)kWidth * kHeight * 4, 0);
	const int left = 200 + kStep * frame;
	for (int y = 0; y < kHeight; ++y)
		for (int x = left; x < left + kBar; ++x) {
			uint8_t *p = &pixels[((size_t)y * kWidth + x) * 4];
			p[0] = p[1] = p[2] = 255;
			p[3] = 255;
		}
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
	device->CreateTexture2D(&d, &init, &tex);
	return tex;
}

struct RowStats {
	double centre = -1.0; // centre of the bright pixels, -1 when none
	int bright = 0;       // width of the run of bright pixels (red > 200)
	int mid = 0;          // mid-grey pixels (red 64..192): a blend has them, a crisp bar does not
};

// Measures the middle row.
RowStats ReadBarCentre(ID3D11Device *device, ID3D11Texture2D *tex)
{
	RowStats r;
	D3D11_TEXTURE2D_DESC d;
	tex->GetDesc(&d);
	d.ArraySize = 1;
	d.MipLevels = 1;
	d.Usage = D3D11_USAGE_STAGING;
	d.BindFlags = 0;
	d.MiscFlags = 0;
	d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device->CreateTexture2D(&d, nullptr, &staging)))
		return r;
	ComPtr<ID3D11DeviceContext> ctx;
	device->GetImmediateContext(&ctx);
	ctx->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, tex, 0, nullptr);
	D3D11_MAPPED_SUBRESOURCE m;
	if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m)))
		return r;
	const uint8_t *row = static_cast<const uint8_t *>(m.pData) + (size_t)m.RowPitch * (kHeight / 2);
	double sum = 0.0;
	int count = 0;
	for (int x = 0; x < kWidth; ++x) {
		const int red = row[x * 4 + 2];
		if (red > 128) {
			sum += x;
			++count;
		}
		if (red > 200)
			++r.bright;
		if (red >= 64 && red <= 192)
			++r.mid;
	}
	ctx->Unmap(staging.Get(), 0);
	r.centre = count ? sum / count : -1.0;
	return r;
}

yavcu::ForegroundGuard *g_guard = nullptr; // the check's foreground guard, ended by Result
bool g_guard_failed = false;

// The end of the check: the foreground guard's line and its check, then "RESULT: " and the text (printf's format); a window of the
// check that became the foreground window makes the result FAIL.
void Result(const char *format, ...)
{
	if (g_guard) {
		const yavcu::ForegroundGuard::Result guard = g_guard->finish();
		std::printf("%s\n[%s] %s\n", guard.line.c_str(), guard.passed ? "PASS" : "FAIL", yavcu::ForegroundGuard::kCheckText);
		g_guard_failed = !guard.passed;
		g_guard = nullptr;
	}
	char text[1024];
	va_list args;
	va_start(args, format);
	std::vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	if (g_guard_failed)
		std::printf("RESULT: FAIL (a window of the check became the foreground window; without that: %s)\n", text);
	else
		std::printf("RESULT: %s\n", text);
}

int Run()
{
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> ctx;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
				     D3D11_SDK_VERSION, &device, nullptr, &ctx))) {
		Result("FAIL (no Direct3D 11 device)");
		return 1;
	}
	ComPtr<ID3D10Multithread> mt;
	if (SUCCEEDED(device.As(&mt)))
		mt->SetMultithreadProtected(TRUE);

	yavcu::AmfFrc frc;
	std::string error;
	if (!frc.init(device.Get(), kWidth, kHeight, &error)) {
		if (error.find("amfrt64.dll") != std::string::npos) {
			Result("SKIPPED (%s)", error.c_str());
			return 0;
		}
		Result("FAIL (init: %s)", error.c_str());
		return 1;
	}

	int in_between = 0;
	int matched = 0;
	double worst_ms = 0.0;
	std::vector<ComPtr<ID3D11Texture2D>> keep; // the inputs stay alive for the whole run
	for (int i = 0; i < kFrames; ++i) {
		ComPtr<ID3D11Texture2D> in = MakeFrame(device.Get(), i);
		if (!in) {
			Result("FAIL (input %d could not be created)", i);
			return 1;
		}
		keep.push_back(in);
		ID3D11Texture2D *between = nullptr;
		if (!frc.process(in.Get(), (int64_t)i * kDuration, kDuration, &between, &error)) {
			Result("FAIL (process %d: %s)", i, error.c_str());
			return 1;
		}
		worst_ms = std::fmax(worst_ms, frc.lastProcessMs());
		if (i == 0) {
			if (between) {
				Result("FAIL (the first input produced an in-between frame)");
				return 1;
			}
			continue;
		}
		if (!between) {
			std::printf("input %2d: no in-between frame\n", i);
			continue;
		}
		++in_between;
		const RowStats row = ReadBarCentre(device.Get(), between);
		const double centre = row.centre;
		const double expected = (BarCentre(i - 1) + BarCentre(i)) / 2.0;
		const bool ok = centre >= 0.0 && std::fabs(centre - expected) <= 12.0 && std::abs(row.bright - kBar) <= 12 &&
				row.mid < 16;
		matched += ok ? 1 : 0;
		std::printf("input %2d: in-between bar centre %.1f, expected %.1f, bright width %d, mid %d, %s, %.2f ms\n", i, centre, expected,
			    row.bright, row.mid, ok ? "moved" : "not moved", frc.lastProcessMs());
	}
	frc.shutdown();
	std::printf("in-between frames %d of %d, bar between its neighbours in %d (need at least 8); slowest process %.2f ms\n",
		    in_between, kFrames - 1, matched, worst_ms);
	const bool pass = matched >= 8;
	Result("%s", pass ? "PASS" : "FAIL");
	return pass ? 0 : 1;
}

} // namespace

int main()
{
	// The check stays in the background: its guard watches the whole run.
	yavcu::ForegroundGuard guard;
	g_guard = &guard;
	const int code = Run();
	return g_guard_failed ? 1 : code;
}
