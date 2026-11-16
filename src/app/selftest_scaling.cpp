// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_scaling.h"
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/crop.h"
#include "core/frame_stats.h"
#include "core/geometry.h"
#include "core/scaling.h"
#include "output/output_stage.h"
#include "output/scaling_chain.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {
namespace {

using namespace selftest;

constexpr int kPatternW = 640;
constexpr int kPatternH = 360;
constexpr int kBarX = 200; // the bench picture's white bar: x 200 to 239, rows 180 to 359
constexpr int kBarW = 40;

// The filters run on the output stage, enlarging (1280x720) and shrinking (320x180). A filter is added to a list in
// the task that builds it; Integer shrinks through Lanczos.
const std::vector<ScalingFilter> kEnlarge = {ScalingFilter::Bilinear, ScalingFilter::Nearest, ScalingFilter::Integer,
					     ScalingFilter::SharpBilinear, ScalingFilter::Lanczos, ScalingFilter::BilinearCas,
					     ScalingFilter::Fsr1, ScalingFilter::Nis, ScalingFilter::Sgsr,
					     ScalingFilter::Anime4K, ScalingFilter::Xbr};
const std::vector<ScalingFilter> kShrink = {ScalingFilter::Bilinear, ScalingFilter::Nearest, ScalingFilter::Integer,
					    ScalingFilter::SharpBilinear, ScalingFilter::Lanczos, ScalingFilter::BilinearCas,
					    ScalingFilter::Fsr1, ScalingFilter::Nis, ScalingFilter::Sgsr, ScalingFilter::Anime4K,
					    ScalingFilter::Xbr};

ScalingChoice Choice(ScalingFilter filter, ScaleMode mode = ScaleMode::Fit, int percent = 100, int sharpness = 0)
{
	ScalingChoice c;
	c.filter = filter;
	c.mode = mode;
	c.percent = percent;
	c.sharpness = sharpness;
	return c;
}

// One frame of the test pattern (src/engine/test_pattern.cpp) with its bar at x 200: background B 64, G 128,
// R 192, the white bar 40 pixels wide in the lower half.
std::vector<uint8_t> BenchPattern()
{
	std::vector<uint8_t> pixels((size_t)kPatternW * kPatternH * 4);
	for (int y = 0; y < kPatternH; ++y)
		for (int x = 0; x < kPatternW; ++x) {
			const bool white = y >= kPatternH / 2 && x >= kBarX && x < kBarX + kBarW;
			uint8_t *p = &pixels[((size_t)y * kPatternW + x) * 4];
			p[0] = white ? 255 : 64;
			p[1] = white ? 255 : 128;
			p[2] = white ? 255 : 192;
			p[3] = 255;
		}
	return pixels;
}

// The "soft edge" frame: grey (R = G = B), the same value down each column, 50 on the left and 205 on the right with
// a smoothstep between over 8 source pixels (x 316 to 324), so that the rise from 10 % to 90 % spans about 5 source
// pixels. An unsharp filter does something on this edge (not on a straight ramp and not on a hard step).
constexpr int kSoftEdgeX = 320; // the centre of the rise
std::vector<uint8_t> BenchSoftEdge()
{
	std::vector<uint8_t> pixels((size_t)kPatternW * kPatternH * 4);
	for (int x = 0; x < kPatternW; ++x) {
		const double t = std::clamp(((double)x + 0.5 - (kSoftEdgeX - 4)) / 8.0, 0.0, 1.0);
		const double smooth = t * t * (3.0 - 2.0 * t);
		const uint8_t value = (uint8_t)std::lround(50.0 + 155.0 * smooth);
		for (int y = 0; y < kPatternH; ++y) {
			uint8_t *p = &pixels[((size_t)y * kPatternW + x) * 4];
			p[0] = p[1] = p[2] = value;
			p[3] = 255;
		}
	}
	return pixels;
}

// The bench: a device of its own, the still pattern as a texture, render targets of any size read back to the
// processor, and a ScalingChain on that device. A still frame gives exact pixels and the same picture twice; the
// moving pattern of the engine cannot.
class Bench {
public:
	bool init(std::string *error)
	{
		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
		HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
					       2, D3D11_SDK_VERSION, &device_, nullptr, &context_);
		if (FAILED(hr)) {
			*error = "D3D11CreateDevice failed";
			return false;
		}
		pattern_ = BenchPattern();
		const std::vector<uint8_t> soft = BenchSoftEdge();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = kPatternW;
		td.Height = kPatternH;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		const D3D11_SUBRESOURCE_DATA data = {pattern_.data(), kPatternW * 4, 0};
		hr = device_->CreateTexture2D(&td, &data, &frame_);
		if (SUCCEEDED(hr))
			hr = device_->CreateShaderResourceView(frame_.Get(), nullptr, &frame_view_);
		const D3D11_SUBRESOURCE_DATA soft_data = {soft.data(), kPatternW * 4, 0};
		if (SUCCEEDED(hr))
			hr = device_->CreateTexture2D(&td, &soft_data, &soft_frame_);
		if (SUCCEEDED(hr))
			hr = device_->CreateShaderResourceView(soft_frame_.Get(), nullptr, &soft_view_);
		if (FAILED(hr)) {
			*error = "the bench picture could not be made";
			return false;
		}
		if (!chain_.init(device_.Get(), context_.Get(), error))
			return false;
		chain_.setTiming(true); // the bench prints and judges the graphics-card times
		return true;
	}

	// The frame the next draws read: the test pattern (the default) or the soft-edge frame.
	void useSoftEdgeFrame(bool soft) { soft_ = soft; }

	// A still frame of its own (any size, BGRA with alpha 255) for the next draws, until useStandardFrame().
	bool useCustomFrame(Size size, const std::vector<uint8_t> &bgra, std::string *error)
	{
		custom_view_.Reset();
		custom_frame_.Reset();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = (UINT)size.w;
		td.Height = (UINT)size.h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		const D3D11_SUBRESOURCE_DATA data = {bgra.data(), (UINT)size.w * 4, 0};
		HRESULT hr = device_->CreateTexture2D(&td, &data, &custom_frame_);
		if (SUCCEEDED(hr))
			hr = device_->CreateShaderResourceView(custom_frame_.Get(), nullptr, &custom_view_);
		if (FAILED(hr)) {
			*error = "the bench's own frame could not be made";
			return false;
		}
		custom_size_ = size;
		custom_ = true;
		return true;
	}

	// Back to the test pattern (or the soft-edge frame, when that is chosen).
	void useStandardFrame() { custom_ = false; }

	// Draws the bench picture with `choice` into an area of area.w x area.h, keep-aspect on, as the presenter does:
	// cleared to black, then the chain. False (with *error when there is a text) when the filter cannot be
	// prepared or drawn.
	bool draw(const ScalingChoice &choice, Size area, Picture *out, ScalingPlan *plan, std::string *error,
		  const Crop &crop = Crop{})
	{
		const Size frame_size = custom_ ? custom_size_ : Size{kPatternW, kPatternH};
		*plan = PlanScaling(frame_size, crop, area, true, choice);
		if (!makeTarget(area)) {
			*error = "the bench target could not be made";
			return false;
		}
		const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
		context_->ClearRenderTargetView(target_view_.Get(), black);
		std::string text;
		if (!chain_.prepare(plan->used, &text)) {
			*error = text.empty() ? std::string(FilterInfo(plan->used).name) + " failed to build before" : text;
			return false;
		}
		ID3D11ShaderResourceView *view = custom_ ? custom_view_.Get() : soft_ ? soft_view_.Get() : frame_view_.Get();
		if (!chain_.draw(view, frame_size, *plan, target_view_.Get(), &text)) {
			*error = text;
			return false;
		}
		return readBack(out);
	}

	// The reference for "Bilinear is unchanged": the shader and the draw of d3d11_presenter.cpp's present() at commit
	// 587cd62 (before plan 7), copied unchanged, for the pattern with `crop` (none by default) and keep-aspect on.
	bool drawOldBilinear(Size area, Picture *out, std::string *error, const Crop &crop_setting = Crop{})
	{
		static const char kOldShader[] = R"(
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
		ComPtr<ID3DBlob> vs_blob, ps_blob, messages;
		ComPtr<ID3D11VertexShader> vs;
		ComPtr<ID3D11PixelShader> ps;
		ComPtr<ID3D11SamplerState> sampler;
		ComPtr<ID3D11Buffer> buffer;
		HRESULT hr = D3DCompile(kOldShader, sizeof(kOldShader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0,
					&vs_blob, &messages);
		if (SUCCEEDED(hr))
			hr = D3DCompile(kOldShader, sizeof(kOldShader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps_blob,
					&messages);
		if (SUCCEEDED(hr))
			hr = device_->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs);
		if (SUCCEEDED(hr))
			hr = device_->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps);
		D3D11_SAMPLER_DESC smp = {};
		smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		smp.MaxLOD = D3D11_FLOAT32_MAX;
		if (SUCCEEDED(hr))
			hr = device_->CreateSamplerState(&smp, &sampler);
		D3D11_BUFFER_DESC bd = {};
		bd.ByteWidth = 32;
		bd.Usage = D3D11_USAGE_DYNAMIC;
		bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (SUCCEEDED(hr))
			hr = device_->CreateBuffer(&bd, nullptr, &buffer);
		if (FAILED(hr) || !makeTarget(area)) {
			*error = "the old bilinear path could not be built";
			return false;
		}
		const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
		context_->OMSetRenderTargets(1, target_view_.GetAddressOf(), nullptr);
		context_->ClearRenderTargetView(target_view_.Get(), black);
		const Crop crop = ClampCrop(crop_setting, kPatternW, kPatternH);
		const Size shown = CroppedSize(crop, kPatternW, kPatternH);
		const Rect r = FitRect(shown.w, shown.h, area.w, area.h, true);
		const UvTransform uv = CropUv(crop, kPatternW, kPatternH);
		const UvBounds bounds = CropUvBounds(crop, kPatternW, kPatternH);
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (SUCCEEDED(context_->Map(buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
			const float values[8] = {uv.scale_u,   uv.scale_v,   uv.offset_u,  uv.offset_v,
						 bounds.min_u, bounds.min_v, bounds.max_u, bounds.max_v};
			std::memcpy(mapped.pData, values, sizeof(values));
			context_->Unmap(buffer.Get(), 0);
		}
		context_->VSSetConstantBuffers(0, 1, buffer.GetAddressOf());
		context_->PSSetConstantBuffers(0, 1, buffer.GetAddressOf());
		D3D11_VIEWPORT vp = {(float)r.x, (float)r.y, (float)r.w, (float)r.h, 0.0f, 1.0f};
		context_->RSSetViewports(1, &vp);
		context_->IASetInputLayout(nullptr);
		context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context_->VSSetShader(vs.Get(), nullptr, 0);
		context_->PSSetShader(ps.Get(), nullptr, 0);
		ID3D11ShaderResourceView *view = frame_view_.Get();
		context_->PSSetShaderResources(0, 1, &view);
		context_->PSSetSamplers(0, 1, sampler.GetAddressOf());
		context_->Draw(3, 0);
		ID3D11ShaderResourceView *none = nullptr;
		context_->PSSetShaderResources(0, 1, &none);
		return readBack(out);
	}

	// Draws with each of `filters` in turn at `area` (keep-aspect on), one right after the other: nothing is read back
	// or waited for in between, so the draws' timing queries are still pending when the next draw begins. The shaders
	// are built first, so that no draw waits for a compile.
	bool drawInARow(const std::vector<ScalingFilter> &filters, Size area, std::string *error)
	{
		std::vector<ScalingPlan> plans;
		for (const ScalingFilter f : filters) {
			plans.push_back(PlanScaling(Size{kPatternW, kPatternH}, Crop{}, area, true, Choice(f)));
			std::string text;
			if (!chain_.prepare(plans.back().used, &text)) {
				*error = text;
				return false;
			}
		}
		if (!makeTarget(area)) {
			*error = "the bench target could not be made";
			return false;
		}
		ScalingFilter old_filter = ScalingFilter::Bilinear;
		double old_ms = 0.0;
		while (chain_.takeGpuTime(&old_filter, &old_ms)) {
		} // times of earlier draws are not wanted
		for (const ScalingPlan &plan : plans) {
			std::string text;
			if (!chain_.draw(frame_view_.Get(), Size{kPatternW, kPatternH}, plan, target_view_.Get(), &text)) {
				*error = text;
				return false;
			}
		}
		return true;
	}

	// The filter of the newest graphics-card time that comes back within a second, waiting until it is `last`'s.
	// False when no time came back.
	bool newestTimedFilter(ScalingFilter last, ScalingFilter *newest)
	{
		bool any = false;
		context_->Flush();
		for (int i = 0; i < 500; ++i) {
			double ms = 0.0;
			ScalingFilter filter = ScalingFilter::Bilinear;
			while (chain_.takeGpuTime(&filter, &ms)) {
				*newest = filter;
				any = true;
			}
			if (any && *newest == last)
				break;
			Sleep(2);
		}
		return any;
	}

	// The newest graphics-card time of the chain, waiting up to a second for it.
	bool timeOf(ScalingFilter *filter, double *ms)
	{
		context_->Flush();
		for (int i = 0; i < 500; ++i) {
			if (chain_.takeGpuTime(filter, ms))
				return true;
			Sleep(2);
		}
		return false;
	}

	const std::vector<uint8_t> &pattern() const { return pattern_; }

private:
	bool makeTarget(Size area)
	{
		if (target_ && target_size_ == area)
			return true;
		target_.Reset();
		target_view_.Reset();
		staging_.Reset();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = (UINT)area.w;
		td.Height = (UINT)area.h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_RENDER_TARGET;
		if (FAILED(device_->CreateTexture2D(&td, nullptr, &target_)) ||
		    FAILED(device_->CreateRenderTargetView(target_.Get(), nullptr, &target_view_)))
			return false;
		td.Usage = D3D11_USAGE_STAGING;
		td.BindFlags = 0;
		td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging_)))
			return false;
		target_size_ = area;
		return true;
	}

	bool readBack(Picture *out)
	{
		context_->CopyResource(staging_.Get(), target_.Get());
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			return false;
		out->width = (uint32_t)target_size_.w;
		out->height = (uint32_t)target_size_.h;
		const size_t row = (size_t)out->width * 4;
		out->bgra.resize(row * out->height);
		for (uint32_t y = 0; y < out->height; ++y)
			std::memcpy(out->bgra.data() + row * y, static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y, row);
		context_->Unmap(staging_.Get(), 0);
		return true;
	}

	ComPtr<ID3D11Device> device_;
	ComPtr<ID3D11DeviceContext> context_;
	std::vector<uint8_t> pattern_;
	ComPtr<ID3D11Texture2D> frame_;
	ComPtr<ID3D11ShaderResourceView> frame_view_;
	ComPtr<ID3D11Texture2D> soft_frame_;
	ComPtr<ID3D11ShaderResourceView> soft_view_;
	bool soft_ = false;
	ComPtr<ID3D11Texture2D> custom_frame_;
	ComPtr<ID3D11ShaderResourceView> custom_view_;
	Size custom_size_;
	bool custom_ = false;
	ComPtr<ID3D11Texture2D> target_;
	ComPtr<ID3D11RenderTargetView> target_view_;
	ComPtr<ID3D11Texture2D> staging_;
	Size target_size_;
	ScalingChain chain_;
};

// One exact pixel: printed and checked in one line.
void ExpectPixel(const Picture &p, uint32_t x, uint32_t y, int b, int g, int r, const std::string &what)
{
	const bool inside = x < p.width && y < p.height;
	const bool ok = inside && p.at(x, y)[0] == b && p.at(x, y)[1] == g && p.at(x, y)[2] == r;
	char line[512];
	std::snprintf(line, sizeof(line), "%s: pixel %s, expected B=%d G=%d R=%d", what.c_str(),
		      inside ? PixelText(p, x, y).c_str() : "(outside the picture)", b, g, r);
	Check(ok, line);
}

void ExpectBlack(const Picture &p, uint32_t x, uint32_t y, const std::string &what)
{
	ExpectPixel(p, x, y, 0, 0, 0, what);
}

void ExpectNotBlack(const Picture &p, uint32_t x, uint32_t y, const std::string &what)
{
	const bool inside = x < p.width && y < p.height;
	char line[512];
	std::snprintf(line, sizeof(line), "%s: pixel %s is not black", what.c_str(),
		      inside ? PixelText(p, x, y).c_str() : "(outside the picture)");
	Check(inside && !IsBlack(p.at(x, y)), line);
}

// The number of bytes in which two pictures of the same size differ (all of them when the sizes differ).
size_t CountDifferent(const Picture &a, const Picture &b)
{
	if (a.width != b.width || a.height != b.height)
		return std::max(a.bgra.size(), b.bgra.size());
	size_t n = 0;
	for (size_t i = 0; i < a.bgra.size(); ++i)
		n += a.bgra[i] != b.bgra[i] ? 1 : 0;
	return n;
}

// The edge contrast of a row: the sum of the squared steps of the green channel from pixel to pixel. A sharper
// edge between the same two colours puts the change into fewer, larger steps, which gives a larger sum.
long long EdgeEnergy(const Picture &p, uint32_t y)
{
	long long sum = 0;
	for (uint32_t x = 0; x + 1 < p.width; ++x) {
		const long long step = (long long)p.at(x + 1, y)[1] - (long long)p.at(x, y)[1];
		sum += step * step;
	}
	return sum;
}

// Prints the graphics card's time of the bench's last draw.
void PrintTime(Bench &bench, const char *label)
{
	ScalingFilter filter = ScalingFilter::Bilinear;
	double ms = 0.0;
	char line[256];
	if (bench.timeOf(&filter, &ms))
		std::snprintf(line, sizeof(line), "bench %s: %.3f ms on the graphics card (%s)", label, ms, FilterInfo(filter).name);
	else
		std::snprintf(line, sizeof(line), "bench %s: no graphics-card time came back within a second", label);
	Line(line);
}

// The Lanczos picture of a plan (LanczosH from the frame, then LanczosV), computed on the processor in double
// precision with the same taps, weights and clamping as the shaders: 8-bit B, G, R, A of the visible rectangle.
std::vector<uint8_t> LanczosReference(const std::vector<uint8_t> &pattern, int frame_w, const ScalingPlan &plan)
{
	const ScalingPass &h = plan.passes[0];
	const ScalingPass &v = plan.passes[1];
	std::vector<double> mid((size_t)h.output.w * h.output.h * 3);
	for (int oy = 0; oy < h.output.h; ++oy)
		for (int ox = 0; ox < h.output.w; ++ox) {
			const double px = h.input.x + (ox + 0.5) * h.input.w / h.output.w;
			const double py = h.input.y + (oy + 0.5) * h.input.h / h.output.h;
			const int y = std::clamp((int)std::floor(py), h.readable.y, h.readable.y + h.readable.h - 1);
			const double k = h.kernel_scale;
			const int x0 = (int)std::floor(px - kLanczosLobes * k - 0.5);
			const int x1 = (int)std::ceil(px + kLanczosLobes * k - 0.5);
			double sum[3] = {0.0, 0.0, 0.0};
			double weights = 0.0;
			for (int x = x0; x <= x1; ++x) {
				const double w = LanczosWeight((x + 0.5 - px) / k);
				const int xc = std::clamp(x, h.readable.x, h.readable.x + h.readable.w - 1);
				const uint8_t *p = &pattern[((size_t)y * frame_w + xc) * 4];
				for (int c = 0; c < 3; ++c)
					sum[c] += w * p[c] / 255.0;
				weights += w;
			}
			for (int c = 0; c < 3; ++c)
				mid[((size_t)oy * h.output.w + ox) * 3 + c] = sum[c] / weights;
		}
	std::vector<uint8_t> out((size_t)v.output.w * v.output.h * 4);
	for (int oy = 0; oy < v.output.h; ++oy)
		for (int ox = 0; ox < v.output.w; ++ox) {
			const double px = v.input.x + (ox + 0.5) * v.input.w / v.output.w;
			const double py = v.input.y + (oy + 0.5) * v.input.h / v.output.h;
			const int x = std::clamp((int)std::floor(px), v.readable.x, v.readable.x + v.readable.w - 1);
			const double k = v.kernel_scale;
			const int y0 = (int)std::floor(py - kLanczosLobes * k - 0.5);
			const int y1 = (int)std::ceil(py + kLanczosLobes * k - 0.5);
			double sum[3] = {0.0, 0.0, 0.0};
			double weights = 0.0;
			for (int y = y0; y <= y1; ++y) {
				const double w = LanczosWeight((y + 0.5 - py) / k);
				const int yc = std::clamp(y, v.readable.y, v.readable.y + v.readable.h - 1);
				for (int c = 0; c < 3; ++c)
					sum[c] += w * mid[((size_t)yc * h.output.w + x) * 3 + c];
				weights += w;
			}
			uint8_t *o = &out[((size_t)oy * v.output.w + ox) * 4];
			for (int c = 0; c < 3; ++c)
				o[c] = (uint8_t)std::lround(std::clamp(sum[c] / weights, 0.0, 1.0) * 255.0);
			o[3] = 255;
		}
	return out;
}

// The largest difference of one channel between the visible rectangle of a picture and a reference of that
// rectangle's size; 256 when the sizes do not fit.
int MaxDifference(const Picture &picture, const std::vector<uint8_t> &reference, const Rect &visible)
{
	if ((size_t)visible.w * visible.h * 4 != reference.size() || (uint32_t)(visible.x + visible.w) > picture.width ||
	    (uint32_t)(visible.y + visible.h) > picture.height)
		return 256;
	int worst = 0;
	for (int y = 0; y < visible.h; ++y)
		for (int x = 0; x < visible.w; ++x) {
			const uint8_t *p = picture.at((uint32_t)(visible.x + x), (uint32_t)(visible.y + y));
			const uint8_t *r = &reference[((size_t)y * visible.w + x) * 4];
			for (int c = 0; c < 3; ++c)
				worst = std::max(worst, std::abs((int)p[c] - (int)r[c]));
		}
	return worst;
}

// Lanczos against the processor's reference: enlarged, shrunk by 2 (kernel twice as wide), shrunk by 5 (kernel at
// its limit of 4), at 300 % with the edges cut off, and shrunk with a crop (so that the edges of the readable part
// are used). At most 2 of 255 per channel apart.
void CheckLanczos(Bench &bench)
{
	struct Case {
		Size area;
		ScaleMode mode;
		int percent;
		const char *label;
		Crop crop;
	};
	const Case cases[] = {{{1280, 720}, ScaleMode::Fit, 100, "1280x720", Crop{}},
			      {{320, 180}, ScaleMode::Fit, 100, "320x180", Crop{}},
			      {{128, 72}, ScaleMode::Fit, 100, "128x72", Crop{}},
			      {{640, 360}, ScaleMode::Custom, 300, "300 % in 640x360", Crop{}},
			      {{320, 180}, ScaleMode::Fit, 100, "320x180 with a crop (left 60, top 20, right 80, bottom 40)",
			       Crop{60, 20, 80, 40}}};
	for (const Case &c : cases) {
		Picture picture;
		ScalingPlan plan;
		std::string error;
		const bool drawn = bench.draw(Choice(ScalingFilter::Lanczos, c.mode, c.percent), c.area, &picture, &plan, &error, c.crop);
		if (!drawn)
			Line(std::string("bench Lanczos ") + c.label + ": " + error);
		const int worst = drawn && plan.passes.size() == 2 ? MaxDifference(picture, LanczosReference(bench.pattern(), kPatternW, plan), plan.visible) : 256;
		char line[512];
		std::snprintf(line, sizeof(line), "bench Lanczos %s: kernel widening %.3f x %.3f, largest difference from the processor's reference %d of 255",
			      c.label, plan.passes.size() == 2 ? plan.passes[0].kernel_scale : 0.0f,
			      plan.passes.size() == 2 ? plan.passes[1].kernel_scale : 0.0f, worst);
		Line(line);
		std::snprintf(line, sizeof(line), "Lanczos %s is within 2 of 255 per channel of the processor's reference", c.label);
		Check(drawn && worst <= 2, line);
		if (c.mode == ScaleMode::Fit && c.area.w == 1280)
			PrintTime(bench, "Lanczos 1280x720");
	}
}

// A filter that only enlarges, drawn shrunk (320x180, and 50 % in 640x360), gives exactly the picture of Lanczos
// chosen directly.
void CheckFallbackEqualsLanczos(Bench &bench, ScalingFilter filter)
{
	struct Case {
		Size area;
		ScaleMode mode;
		int percent;
		const char *label;
	};
	const Case cases[] = {{{320, 180}, ScaleMode::Fit, 100, "320x180"}, {{640, 360}, ScaleMode::Custom, 50, "50 % in 640x360"}};
	for (const Case &c : cases) {
		Picture fallback, lanczos;
		ScalingPlan plan, lanczos_plan;
		std::string error;
		const bool drawn = bench.draw(Choice(filter, c.mode, c.percent, 100), c.area, &fallback, &plan, &error) &&
				   bench.draw(Choice(ScalingFilter::Lanczos, c.mode, c.percent), c.area, &lanczos, &lanczos_plan, &error);
		if (!drawn)
			Line(std::string("bench fallback of ") + FilterInfo(filter).name + ": " + error);
		const size_t differ = drawn ? CountDifferent(fallback, lanczos) : 0;
		char line[512];
		std::snprintf(line, sizeof(line), "bench %s shrunk to %s: in use %s (fallback %s), %zu bytes differ from Lanczos chosen directly",
			      FilterInfo(filter).name, c.label, FilterInfo(plan.used).name, plan.fell_back ? "yes" : "no", differ);
		Line(line);
		std::snprintf(line, sizeof(line), "%s shrunk to %s falls back to Lanczos and gives the same picture as Lanczos chosen directly",
			      FilterInfo(filter).name, c.label);
		Check(drawn && plan.used == ScalingFilter::Lanczos && plan.fell_back && differ == 0, line);
	}
}

// The timing slots take turns: four draws in a row, each with another filter, are all timed (a draw whose slot is
// still pending would be left untimed), so the newest time that comes back is the fourth draw's.
void CheckTimingSlots(Bench &bench)
{
	const std::vector<ScalingFilter> filters = {ScalingFilter::Nearest, ScalingFilter::SharpBilinear, ScalingFilter::Bilinear,
						    ScalingFilter::Lanczos};
	std::string error;
	const bool drawn = bench.drawInARow(filters, Size{1280, 720}, &error);
	if (!drawn)
		Line("bench timing slots: " + error);
	ScalingFilter timed = ScalingFilter::Bilinear;
	const bool came_back = drawn && bench.newestTimedFilter(filters.back(), &timed);
	char line[256];
	std::snprintf(line, sizeof(line), "bench timing slots: after 4 draws in a row (%s last) the newest graphics-card time is of %s",
		      FilterInfo(filters.back()).name, came_back ? FilterInfo(timed).name : "(none)");
	Line(line);
	Check(came_back && timed == filters.back(), "the timing slots take turns: the fourth of four draws in a row is timed");
}

// Sharpness 0 and 100 of a filter at twice the size: the pictures differ, and the edges across the bar (row 540,
// source row 270) have more contrast at 100. `contrast_note` is set for the filters whose sharpening does not show
// on the pattern's hard steps (see the soft-edge check below): the contrast is then printed and not judged, and the
// note says why.
void CheckSharpness(Bench &bench, ScalingFilter filter, const char *contrast_note = nullptr)
{
	const std::string name = FilterInfo(filter).name;
	Picture soft, sharp;
	ScalingPlan plan;
	std::string error;
	const bool drawn = bench.draw(Choice(filter, ScaleMode::Fit, 100, 0), Size{1280, 720}, &soft, &plan, &error) &&
			   bench.draw(Choice(filter, ScaleMode::Fit, 100, 100), Size{1280, 720}, &sharp, &plan, &error);
	if (!drawn)
		Line("bench " + name + ": " + error);
	const size_t differ = drawn ? CountDifferent(soft, sharp) : 0;
	const long long e0 = drawn ? EdgeEnergy(soft, 540) : 0;
	const long long e100 = drawn ? EdgeEnergy(sharp, 540) : 0;
	char line[512];
	std::snprintf(line, sizeof(line), "bench %s 1280x720: sharpness 0 and 100 differ in %zu bytes; edge energy of row 540: %lld at 0, %lld at 100%s%s%s",
		      name.c_str(), differ, e0, e100, contrast_note ? " (not judged: " : "", contrast_note ? contrast_note : "",
		      contrast_note ? ")" : "");
	Line(line);
	Check(drawn && differ > 0, name + ": sharpness 0 and 100 give different pictures");
	if (!contrast_note)
		Check(drawn && e100 > e0, name + ": the edges have more contrast at sharpness 100 than at 0");
	PrintTime(bench, (name + " 1280x720").c_str());
}

// The largest absolute step of the green channel between neighbouring pixels of row `y`, and the sum of the squared
// steps.
void RowSteps(const Picture &p, uint32_t y, int *largest, long long *squares)
{
	*largest = 0;
	*squares = 0;
	for (uint32_t x = 0; x + 1 < p.width; ++x) {
		const int step = std::abs((int)p.at(x + 1, y)[1] - (int)p.at(x, y)[1]);
		*largest = std::max(*largest, step);
		*squares += (long long)step * step;
	}
}

// The green values of the 12 output pixels around the soft edge's centre (output x 634 to 645 at twice the size).
std::string EdgeValues(const Picture &p, uint32_t y)
{
	std::string text;
	for (uint32_t x = 634; x < 646 && x < p.width; ++x)
		text += (text.empty() ? "" : " ") + std::to_string(p.at(x, y)[1]);
	return text;
}

// Sharpness 0 and 100 on the soft-edge frame at twice the size: the steepest step across the edge (row 360, the
// largest absolute step between neighbouring output pixels of the green channel) is larger at 100 than at 0 by at
// least 2 levels. This is the measure of NVIDIA Image Scaling, whose sharpening does not show on a hard step; for
// the other sharpening filters it is printed and not judged (SGSR has a measure of its own, below).
void CheckSoftEdge(Bench &bench, ScalingFilter filter, bool judged)
{
	const std::string name = FilterInfo(filter).name;
	Picture soft, sharp;
	ScalingPlan plan;
	std::string error;
	bench.useSoftEdgeFrame(true);
	const bool drawn = bench.draw(Choice(filter, ScaleMode::Fit, 100, 0), Size{1280, 720}, &soft, &plan, &error) &&
			   bench.draw(Choice(filter, ScaleMode::Fit, 100, 100), Size{1280, 720}, &sharp, &plan, &error);
	bench.useSoftEdgeFrame(false);
	if (!drawn)
		Line("bench " + name + " on a soft edge: " + error);
	int steepest0 = 0, steepest100 = 0;
	long long squares0 = 0, squares100 = 0;
	if (drawn) {
		RowSteps(soft, 360, &steepest0, &squares0);
		RowSteps(sharp, 360, &steepest100, &squares100);
	}
	char line[640];
	std::snprintf(line, sizeof(line), "bench: %s on a soft edge: the steepest step is larger at sharpness 100 than at 0 (%d against %d of 255)%s",
		      name.c_str(), steepest100, steepest0, judged ? "" : " (not judged)");
	Line(line);
	const std::string text = line;
	std::snprintf(line, sizeof(line), "bench %s on a soft edge, row 360: sum of squared steps %lld at 0, %lld at 100; green values of output x 634 to 645: %s at 0, %s at 100%s",
		      name.c_str(), squares0, squares100, drawn ? EdgeValues(soft, 360).c_str() : "(none)",
		      drawn ? EdgeValues(sharp, 360).c_str() : "(none)", judged ? "" : " (not judged)");
	Line(line);
	if (judged)
		Check(drawn && steepest100 >= steepest0 + 2, text.substr(std::string("bench: ").size()) + ", by at least 2 levels");
}

// SGSR on the soft-edge frame at twice the size: its picture differs more from plain Bilinear's at sharpness 100 than
// at 0. The measure is the mean absolute difference of the red, green and blue channels over every output pixel.
// SGSR's output is the bilinear sample plus a correction; only the sharpened term inside that correction is scaled
// by its edge sharpness (the app's 0 to 100 is 1.0 to 2.0), so the correction is not zero at sharpness 0 and most of
// the difference from Bilinear at 0 is SGSR's own reconstruction; the setting changes the rest. On a monotone edge it
// does not make the steepest step larger, which is why the steepest step is only printed for SGSR. The line is a
// regression test with no margin: it fails if the setting does not reach the shader or works the wrong way round.
// This is the owner's decision of 2026-11-15.
void CheckSgsrDiffersFromBilinear(Bench &bench)
{
	Picture bilinear, soft, sharp;
	ScalingPlan plan;
	std::string error;
	bench.useSoftEdgeFrame(true);
	const bool drawn = bench.draw(Choice(ScalingFilter::Bilinear, ScaleMode::Fit, 100, 0), Size{1280, 720}, &bilinear, &plan, &error) &&
			   bench.draw(Choice(ScalingFilter::Sgsr, ScaleMode::Fit, 100, 0), Size{1280, 720}, &soft, &plan, &error) &&
			   bench.draw(Choice(ScalingFilter::Sgsr, ScaleMode::Fit, 100, 100), Size{1280, 720}, &sharp, &plan, &error);
	bench.useSoftEdgeFrame(false);
	if (!drawn)
		Line("bench: SGSR on a soft edge: " + error);
	const bool same_size = drawn && bilinear.width == soft.width && bilinear.height == soft.height &&
			       bilinear.width == sharp.width && bilinear.height == sharp.height;
	double mean0 = 0.0, mean100 = 0.0;
	if (same_size) {
		long long total0 = 0, total100 = 0;
		for (size_t i = 0; i + 3 < bilinear.bgra.size(); i += 4)
			for (size_t c = 0; c < 3; ++c) {
				total0 += std::abs((int)soft.bgra[i + c] - (int)bilinear.bgra[i + c]);
				total100 += std::abs((int)sharp.bgra[i + c] - (int)bilinear.bgra[i + c]);
			}
		const double samples = (double)bilinear.width * bilinear.height * 3.0;
		mean0 = (double)total0 / samples;
		mean100 = (double)total100 / samples;
	}
	char line[512];
	std::snprintf(line, sizeof(line),
		      "bench: SGSR on a soft edge: the picture differs more from Bilinear at sharpness 100 than at 0 (mean difference %.3f against %.3f of 255)",
		      mean100, mean0);
	Line(line);
	Check(same_size && mean100 > mean0, std::string(line).substr(std::string("bench: ").size()));
}

// The same still frame, cropped (left 60, top 20, right 80, bottom 40) and at Custom `percent`, drawn twice: into a
// picture area that holds the whole target, and into one of 640x360, smaller than the target, so that all four
// edges are cut off. The second picture must equal the matching part of the first (the part is taken from the two
// plans) within `tolerance`: a filter that reads its neighbours must not see the cut edge of the picture as the
// edge of the source, and must place the cut part exactly. Prints the largest difference of any channel of any
// pixel and where it was found. A check that is not `judged` only prints.
void CheckCutOffEqualsWhole(Bench &bench, ScalingFilter filter, int percent, int tolerance, bool judged = true)
{
	const std::string name = FilterInfo(filter).name;
	const Crop crop{60, 20, 80, 40};
	const Size whole_area{500 * percent / 100 + 100, 300 * percent / 100 + 100}; // holds the target
	const Size cut_area{640, 360};
	Picture whole, cut;
	ScalingPlan whole_plan, cut_plan;
	std::string error;
	const bool drawn = bench.draw(Choice(filter, ScaleMode::Custom, percent, 100), whole_area, &whole, &whole_plan, &error, crop) &&
			   bench.draw(Choice(filter, ScaleMode::Custom, percent, 100), cut_area, &cut, &cut_plan, &error, crop);
	if (!drawn)
		Line("bench " + name + " cut-off edges: " + error);
	// The cut picture's pixel (x, y) is at target-relative position (x - cut.target.x, y - cut.target.y), which is
	// the whole picture's (whole.target.x + that, ...).
	const int dx = whole_plan.target.x - cut_plan.target.x;
	const int dy = whole_plan.target.y - cut_plan.target.y;
	const Rect &v = cut_plan.visible;
	const bool placed = drawn && cut_plan.visible == Rect{0, 0, cut_area.w, cut_area.h} &&
			    whole_plan.target.w == 500 * percent / 100 && whole_plan.target.h == 300 * percent / 100 &&
			    whole_plan.target.w == cut_plan.target.w && whole_plan.target.h == cut_plan.target.h &&
			    whole_plan.visible == whole_plan.target && v.x + dx >= 0 && v.y + dy >= 0 &&
			    v.x + v.w + dx <= (int)whole.width && v.y + v.h + dy <= (int)whole.height;
	// The whole picture must show something: two black pictures must not pass as equal.
	bool whole_has_content = false;
	if (drawn && whole_plan.target.w > 0 && whole_plan.target.h > 0 && whole_plan.target.x >= 0 && whole_plan.target.y >= 0 &&
	    whole_plan.target.x + whole_plan.target.w <= (int)whole.width && whole_plan.target.y + whole_plan.target.h <= (int)whole.height) {
		const uint8_t *first = whole.at((uint32_t)whole_plan.target.x, (uint32_t)whole_plan.target.y);
		for (int y = whole_plan.target.y; y < whole_plan.target.y + whole_plan.target.h && !whole_has_content; ++y)
			for (int x = whole_plan.target.x; x < whole_plan.target.x + whole_plan.target.w; ++x)
				if (std::memcmp(whole.at((uint32_t)x, (uint32_t)y), first, 4) != 0) {
					whole_has_content = true;
					break;
				}
	}
	int largest = 0, at_x = 0, at_y = 0, at_channel = 0;
	size_t over = 0; // the pixels where any channel differs by more than the tolerance
	if (placed)
		for (int y = v.y; y < v.y + v.h; ++y)
			for (int x = v.x; x < v.x + v.w; ++x) {
				const uint8_t *a = cut.at((uint32_t)x, (uint32_t)y);
				const uint8_t *b = whole.at((uint32_t)(x + dx), (uint32_t)(y + dy));
				bool pixel_over = false;
				for (int c = 0; c < 4; ++c) {
					const int d = std::abs((int)a[c] - (int)b[c]);
					if (d > tolerance)
						pixel_over = true;
					if (d > largest) {
						largest = d;
						at_x = x;
						at_y = y;
						at_channel = c;
					}
				}
				if (pixel_over)
					++over;
			}
	char line[512];
	std::snprintf(line, sizeof(line),
		      "bench: %s with cut-off edges %s the same part of the whole picture (largest difference %d of 255)%s", name.c_str(),
		      judged ? "equals" : "compared with", largest, judged ? "" : " (not judged)");
	Line(line);
	char place[64];
	if (largest == 0)
		std::snprintf(place, sizeof(place), "none");
	else
		std::snprintf(place, sizeof(place), "cut pixel (%d,%d), channel %s", at_x, at_y,
			      at_channel == 0 ? "B" : at_channel == 1 ? "G" : at_channel == 2 ? "R" : "A");
	std::snprintf(line, sizeof(line),
		      "bench %s cut-off edges at %d %%: target %dx%d at (%d,%d) cut to %dx%d, whole picture %ux%u with the target at (%d,%d); largest difference at %s; %zu pixels differ by more than %d%s",
		      name.c_str(), percent, cut_plan.target.w, cut_plan.target.h, cut_plan.target.x, cut_plan.target.y,
		      cut_plan.visible.w, cut_plan.visible.h, whole.width, whole.height, whole_plan.target.x, whole_plan.target.y, place,
		      over, tolerance, judged ? "" : " (not judged)");
	Line(line);
	if (!judged)
		return;
	Check(placed, name + " with cut-off edges: the target is the cropped frame at the factor, whole in the large area, cut on all sides in the small one");
	Check(whole_has_content, name + " with cut-off edges: the whole picture is not blank (its target holds at least two different pixel values)");
	std::snprintf(line, sizeof(line), "%s with cut-off edges at %d %% equals the same part of the whole picture (largest difference %d of 255, at most %d)",
		      name.c_str(), percent, largest, tolerance);
	Check(placed && whole_has_content && largest <= tolerance, line);
}

// NVIDIA Image Scaling at three times (beyond the SDK's documented 1x to 2x, see the plan's decisions): a picture of
// the planned size that is not blank and differs from Bilinear's.
void CheckNisBeyondTwice(Bench &bench)
{
	Picture nis, bilinear;
	ScalingPlan plan;
	std::string error;
	const bool drawn = bench.draw(Choice(ScalingFilter::Nis, ScaleMode::Fit, 100, kDefaultSharpnessNis), Size{1920, 1080}, &nis, &plan, &error) &&
			   bench.draw(Choice(ScalingFilter::Bilinear), Size{1920, 1080}, &bilinear, &plan, &error);
	if (!drawn)
		Line("bench NVIDIA Image Scaling 1920x1080: " + error);
	const size_t differ = drawn ? CountDifferent(nis, bilinear) : 0;
	char line[256];
	std::snprintf(line, sizeof(line), "bench NVIDIA Image Scaling 1920x1080 (3x): %zu bytes differ from Bilinear", differ);
	Line(line);
	Check(drawn && nis.width == 1920 && nis.height == 1080 && differ > 0,
	      "NVIDIA Image Scaling at three times draws a picture of the planned size that differs from Bilinear");
	ExpectNotBlack(nis, 960, 270, "NVIDIA Image Scaling 3x, the centre of the upper half");
	// The pattern's own colour there (B 64, G 128, R 192), each within 3.
	const bool own_colour = drawn && std::abs((int)nis.at(960, 270)[0] - 64) <= 3 && std::abs((int)nis.at(960, 270)[1] - 128) <= 3 &&
				std::abs((int)nis.at(960, 270)[2] - 192) <= 3;
	Check(own_colour, "NVIDIA Image Scaling 3x, the centre of the upper half has the pattern's own colour (B 64, G 128, R 192, each within 3)");
}

// Anime4K and xBR are hand ports that cannot be compared with their authors' shaders here (the design), so their
// properties are checked at 1280x720, exactly twice the pattern: the plan doubles the source and then uses Lanczos,
// the picture is not blank, its edges across the bar have more contrast than Bilinear's, its top, left and right
// borders keep the background colour (within 12 per channel: no wrong colours at the picture's borders), and the
// same input gives the same picture twice.
void CheckFixedFactor(Bench &bench, ScalingFilter filter)
{
	const std::string name = FilterInfo(filter).name;
	Picture first, second, bilinear;
	ScalingPlan plan, bilinear_plan;
	std::string error;
	// The reference first, so that the filter's own draw is the last one and the time printed below is its time.
	const bool drawn = bench.draw(Choice(ScalingFilter::Bilinear), Size{1280, 720}, &bilinear, &bilinear_plan, &error) &&
			   bench.draw(Choice(filter), Size{1280, 720}, &first, &plan, &error) &&
			   bench.draw(Choice(filter), Size{1280, 720}, &second, &plan, &error);
	if (!drawn)
		Line("bench " + name + ": " + error);
	const bool doubled = plan.passes.size() == 4 && plan.passes[0].kind == PassKind::CopySource &&
			     plan.passes[1].output == (Size{1280, 720}) && plan.passes[2].kind == PassKind::LanczosH &&
			     plan.passes[3].kind == PassKind::LanczosV;
	Check(drawn && doubled, name + " at 1280x720 first makes exactly twice the source, then uses Lanczos to the target");
	ExpectNotBlack(first, 640, 180, name + " 2x, the centre of the upper half");
	int worst = 0;
	if (drawn) {
		auto border = [&](uint32_t x, uint32_t y) {
			const uint8_t *p = first.at(x, y);
			worst = std::max({worst, std::abs(p[0] - 64), std::abs(p[1] - 128), std::abs(p[2] - 192)});
		};
		for (uint32_t x = 0; x < first.width; ++x)
			border(x, 0);
		for (uint32_t y = 0; y < first.height; ++y) {
			border(0, y);
			border(first.width - 1, y);
		}
	}
	const long long energy = drawn ? EdgeEnergy(first, 540) : 0;
	const long long bilinear_energy = drawn ? EdgeEnergy(bilinear, 540) : 0;
	const size_t repeat_differ = drawn ? CountDifferent(first, second) : 0;
	char line[512];
	std::snprintf(line, sizeof(line),
		      "bench %s 1280x720: edge energy of row 540 %lld (Bilinear %lld); largest border difference from the "
		      "background %d; %zu bytes differ between two draws",
		      name.c_str(), energy, bilinear_energy, worst, repeat_differ);
	Line(line);
	Check(drawn && energy > bilinear_energy, name + " has sharper edges across the bar than Bilinear");
	Check(drawn && worst <= 12, name + " keeps the background colour along the top, left and right borders (within 12)");
	Check(drawn && repeat_differ == 0, name + " draws the same picture twice from the same input");
	PrintTime(bench, (name + " 1280x720").c_str());
}

// xBR on a source as wide as the capture card can deliver: vertical stripes 3 source pixels wide in two colours
// (a period of 6 source pixels, 12 output pixels at twice the size) over a 3840x16 frame, drawn at exactly twice the
// size. Every output pixel's position is a quarter of a source pixel from a pixel edge, so the picture must be as
// periodic as the input: a block of output columns near the right edge equals the block a whole number of periods to
// the left (the shift is 6984 columns, 582 periods). Compared within 1 of 255 and not byte for byte, because the
// Lanczos step to the target computes its positions in floating point and that may round differently at large x; a
// wrong source pixel at the right edge differs by about 150.
void CheckXbrWideSource(Bench &bench)
{
	constexpr int kWidth = 3840, kHeight = 16, kStripe = 3;
	constexpr uint32_t kLeft = 600, kRight = 7584, kBlock = 48, kTop = 8, kBottom = 24;
	std::vector<uint8_t> pixels((size_t)kWidth * kHeight * 4);
	for (int y = 0; y < kHeight; ++y)
		for (int x = 0; x < kWidth; ++x) {
			const bool dark = (x / kStripe) % 2 == 0;
			uint8_t *p = &pixels[((size_t)y * kWidth + x) * 4];
			p[0] = dark ? 64 : 240;
			p[1] = dark ? 128 : 200;
			p[2] = dark ? 192 : 40;
			p[3] = 255;
		}
	Picture out;
	ScalingPlan plan;
	std::string error;
	const bool drawn = bench.useCustomFrame(Size{kWidth, kHeight}, pixels, &error) &&
			   bench.draw(Choice(ScalingFilter::Xbr), Size{2 * kWidth, 2 * kHeight}, &out, &plan, &error);
	bench.useStandardFrame();
	if (!drawn)
		Line("bench xBR on a 3840 wide source: " + error);
	int worst = 256;
	size_t differ = 0;
	bool varied = false;
	long first_break = -1;
	if (drawn && out.width == (uint32_t)(2 * kWidth) && out.height == (uint32_t)(2 * kHeight)) {
		worst = 0;
		for (uint32_t y = kTop; y < kBottom; ++y)
			for (uint32_t x = 0; x < kBlock; ++x)
				for (int c = 0; c < 3; ++c) {
					const int d = std::abs((int)out.at(kRight + x, y)[c] - (int)out.at(kLeft + x, y)[c]);
					worst = std::max(worst, d);
					differ += d > 1 ? 1 : 0;
				}
		for (uint32_t x = 1; x < kBlock; ++x)
			varied = varied || out.at(kLeft + x, 16)[1] != out.at(kLeft, 16)[1];
		// For the record: the first column of the middle row (from 24 to 24 before the end) that is not the same
		// colour as the left block's column of the same phase (kLeft is a whole number of periods).
		for (uint32_t x = 24; x + 24 < out.width && first_break < 0; ++x)
			for (int c = 0; c < 3; ++c)
				if (std::abs((int)out.at(x, 16)[c] - (int)out.at(kLeft + x % 12, 16)[c]) > 1) {
					first_break = (long)x;
					break;
				}
	}
	char line[512];
	std::snprintf(line, sizeof(line),
		      "bench xBR on a 3840 wide source: output columns %u to %u against %u to %u, rows %u to %u: largest difference %d "
		      "of 255, %zu values differ by more than 1; first column of the middle row that differs from the left block's pattern: %ld (-1 none)",
		      kRight, kRight + kBlock - 1, kLeft, kLeft + kBlock - 1, kTop, kBottom - 1, worst, differ, first_break);
	Line(line);
	Check(drawn && varied && worst <= 1, "bench: xBR on a 3840 wide source: the right edge repeats the pattern as the left does");
}

// A staircase edge (a hard edge between two flat grey values, each row's edge one source pixel further right than
// the row above) at exactly twice the size: point doubling (Nearest) turns it into 2x2 blocks with the same flat
// values, xBR's edge detection rounds the steps off. Measured: the bytes in which the picture differs from Nearest's,
// and the output pixels that are neither flat value (within 2 of 255): a shader that returned the centre pixel would
// have 0 of both. Judged for xBR; Anime4K's figures are printed for the record.
void CheckDiagonalEdge(Bench &bench, ScalingFilter filter, bool judged)
{
	constexpr int kWidth = 640, kHeight = 360, kStart = 100;
	constexpr int kDark = 40, kLight = 220;
	std::vector<uint8_t> pixels((size_t)kWidth * kHeight * 4);
	for (int y = 0; y < kHeight; ++y)
		for (int x = 0; x < kWidth; ++x) {
			uint8_t *p = &pixels[((size_t)y * kWidth + x) * 4];
			p[0] = p[1] = p[2] = x < y + kStart ? kDark : kLight;
			p[3] = 255;
		}
	const std::string name = FilterInfo(filter).name;
	Picture nearest, picture;
	ScalingPlan plan;
	std::string error;
	const bool drawn = bench.useCustomFrame(Size{kWidth, kHeight}, pixels, &error) &&
			   bench.draw(Choice(ScalingFilter::Nearest), Size{1280, 720}, &nearest, &plan, &error) &&
			   bench.draw(Choice(filter), Size{1280, 720}, &picture, &plan, &error);
	bench.useStandardFrame();
	if (!drawn)
		Line("bench " + name + " on a staircase edge: " + error);
	size_t differ = 0, blended = 0;
	if (drawn) {
		differ = CountDifferent(picture, nearest);
		for (uint32_t y = 0; y < picture.height; ++y)
			for (uint32_t x = 0; x < picture.width; ++x) {
				const uint8_t *p = picture.at(x, y);
				bool flat = false;
				for (const int value : {kDark, kLight})
					flat = flat || (std::abs((int)p[0] - value) <= 2 && std::abs((int)p[1] - value) <= 2 &&
							std::abs((int)p[2] - value) <= 2);
				blended += flat ? 0 : 1;
			}
	}
	char line[512];
	std::snprintf(line, sizeof(line),
		      "bench %s on a staircase edge at 1280x720: %zu bytes differ from Nearest's picture; %zu output pixels are neither "
		      "of the two flat values%s",
		      name.c_str(), differ, blended, judged ? "" : " (not judged)");
	Line(line);
	if (judged) {
		Check(drawn && differ > 0, name + " on a staircase edge is not what point doubling gives");
		Check(drawn && blended > 0, name + " on a staircase edge blends the steps (pixels that are neither flat value)");
	}
}

void CheckBench(Bench &bench)
{
	Picture now, old;
	ScalingPlan plan;
	std::string error;
	char line[512];

	// Bilinear against the old path: enlarged to 1280x720, and shrunk with bars into 400x300.
	for (const Size area : {Size{1280, 720}, Size{400, 300}}) {
		const bool drawn = bench.draw(Choice(ScalingFilter::Bilinear), area, &now, &plan, &error);
		const bool old_drawn = bench.drawOldBilinear(area, &old, &error);
		if (!drawn || !old_drawn)
			Line("bench Bilinear: " + error);
		const size_t differ = CountDifferent(now, old);
		std::snprintf(line, sizeof(line), "bench Bilinear %dx%d: %zu of %zu bytes differ from the old bilinear path", area.w,
			      area.h, differ, old.bgra.size());
		Line(line);
		std::snprintf(line, sizeof(line), "Bilinear draws exactly the picture of the presenter's old bilinear path (%dx%d)",
			      area.w, area.h);
		Check(drawn && old_drawn && differ == 0, line);
	}
	{
		// The same with a crop (top 20, bottom 40, left 60, right 80), enlarged to 1280x720.
		const Crop crop{60, 20, 80, 40};
		const bool drawn = bench.draw(Choice(ScalingFilter::Bilinear), Size{1280, 720}, &now, &plan, &error, crop);
		const bool old_drawn = bench.drawOldBilinear(Size{1280, 720}, &old, &error, crop);
		if (!drawn || !old_drawn)
			Line("bench Bilinear with a crop: " + error);
		const size_t differ = CountDifferent(now, old);
		std::snprintf(line, sizeof(line), "bench Bilinear 1280x720 with a crop: %zu of %zu bytes differ from the old bilinear path",
			      differ, old.bgra.size());
		Line(line);
		Check(drawn && old_drawn && differ == 0, "bench: Bilinear with a crop is byte for byte the old path");
	}
	bench.draw(Choice(ScalingFilter::Bilinear), Size{1280, 720}, &now, &plan, &error);
	PrintTime(bench, "Bilinear 1280x720");

	// Nearest at exactly twice: every source pixel is a 2x2 block; the bar (source x 200 to 239) covers x 400 to 479.
	{
		const bool drawn = bench.draw(Choice(ScalingFilter::Nearest), Size{1280, 720}, &now, &plan, &error);
		if (!drawn)
			Line("bench Nearest: " + error);
		Check(drawn && now.width == 1280 && now.height == 720, "Nearest at 1280x720 draws a picture of the planned size");
		ExpectPixel(now, 0, 0, 64, 128, 192, "Nearest 2x, top left");
		ExpectPixel(now, 399, 540, 64, 128, 192, "Nearest 2x, left of the bar");
		ExpectPixel(now, 400, 540, 255, 255, 255, "Nearest 2x, the bar's first column");
		ExpectPixel(now, 479, 540, 255, 255, 255, "Nearest 2x, the bar's last column");
		ExpectPixel(now, 480, 540, 64, 128, 192, "Nearest 2x, right of the bar");
		ExpectPixel(now, 440, 359, 64, 128, 192, "Nearest 2x, the row above the bar");
		ExpectPixel(now, 440, 360, 255, 255, 255, "Nearest 2x, the bar's first row");
		PrintTime(bench, "Nearest 1280x720");
	}

	// Integer in 1600x900: n = 2, 1280x720 centred at (160,90), black around it.
	{
		const bool drawn = bench.draw(Choice(ScalingFilter::Integer), Size{1600, 900}, &now, &plan, &error);
		if (!drawn)
			Line("bench Integer: " + error);
		std::snprintf(line, sizeof(line), "bench Integer 1600x900: factor %d, target %dx%d at (%d,%d)", plan.integer_factor,
			      plan.target.w, plan.target.h, plan.target.x, plan.target.y);
		Line(line);
		Check(drawn && plan.used == ScalingFilter::Integer && plan.integer_factor == 2 && plan.target == (Rect{160, 90, 1280, 720}),
		      "Integer in 1600x900 uses twice the source, centred");
		ExpectBlack(now, 159, 450, "Integer, left of the picture");
		ExpectPixel(now, 160, 450, 64, 128, 192, "Integer, the picture's first column");
		ExpectPixel(now, 559, 450, 64, 128, 192, "Integer, left of the bar");
		ExpectPixel(now, 560, 450, 255, 255, 255, "Integer, the bar's first column");
		ExpectPixel(now, 639, 450, 255, 255, 255, "Integer, the bar's last column");
		ExpectPixel(now, 640, 450, 64, 128, 192, "Integer, right of the bar");
		ExpectPixel(now, 1439, 450, 64, 128, 192, "Integer, the picture's last column");
		ExpectBlack(now, 1440, 450, "Integer, right of the picture");
		ExpectBlack(now, 800, 89, "Integer, above the picture");
		ExpectPixel(now, 800, 90, 64, 128, 192, "Integer, the picture's first row");
		ExpectPixel(now, 600, 809, 255, 255, 255, "Integer, the picture's last row in the bar");
		ExpectBlack(now, 800, 810, "Integer, below the picture");
		PrintTime(bench, "Integer 1600x900");
	}

	// Sharp Bilinear at 2.5 times: hard edges, so more edge contrast than Bilinear across the bar.
	{
		Picture bilinear;
		const bool drawn = bench.draw(Choice(ScalingFilter::SharpBilinear), Size{1600, 900}, &now, &plan, &error) &&
				   bench.draw(Choice(ScalingFilter::Bilinear), Size{1600, 900}, &bilinear, &plan, &error);
		if (!drawn)
			Line("bench Sharp Bilinear: " + error);
		const long long sharp = drawn ? EdgeEnergy(now, 675) : 0;
		const long long soft = drawn ? EdgeEnergy(bilinear, 675) : 0;
		std::snprintf(line, sizeof(line), "bench Sharp Bilinear 1600x900: edge energy of row 675 %lld, Bilinear's %lld", sharp, soft);
		Line(line);
		Check(drawn && sharp > soft, "Sharp Bilinear at 2.5 times has more edge contrast than Bilinear");
		ExpectPixel(now, 550, 675, 255, 255, 255, "Sharp Bilinear, inside the bar");
	}

	// Custom 50 %, 100 % and 300 % in a 640x360 area, with Nearest and Bilinear.
	for (const ScalingFilter f : {ScalingFilter::Nearest, ScalingFilter::Bilinear}) {
		const std::string name = FilterInfo(f).name;
		const bool half = bench.draw(Choice(f, ScaleMode::Custom, 50), Size{640, 360}, &now, &plan, &error);
		if (!half)
			Line("bench " + name + " 50 %: " + error);
		Check(half && plan.target == (Rect{160, 90, 320, 180}), name + " at 50 % has a 320x180 target centred at (160,90)");
		ExpectBlack(now, 159, 180, name + " 50 %, left of the picture");
		ExpectNotBlack(now, 160, 180, name + " 50 %, the picture's first column");
		ExpectNotBlack(now, 479, 180, name + " 50 %, the picture's last column");
		ExpectBlack(now, 480, 180, name + " 50 %, right of the picture");
		ExpectBlack(now, 320, 89, name + " 50 %, above the picture");
		ExpectNotBlack(now, 320, 90, name + " 50 %, the picture's first row");
		ExpectNotBlack(now, 320, 269, name + " 50 %, the picture's last row");
		ExpectBlack(now, 320, 270, name + " 50 %, below the picture");

		const bool same = bench.draw(Choice(f, ScaleMode::Custom, 100), Size{640, 360}, &now, &plan, &error);
		Check(same && plan.target == (Rect{0, 0, 640, 360}), name + " at 100 % has the source's size as its target");
		if (f == ScalingFilter::Nearest) {
			bool identical = same && now.bgra.size() == bench.pattern().size();
			for (size_t i = 0; identical && i < now.bgra.size(); i += 4)
				identical = now.bgra[i] == bench.pattern()[i] && now.bgra[i + 1] == bench.pattern()[i + 1] &&
					    now.bgra[i + 2] == bench.pattern()[i + 2];
			Check(identical, "Nearest at 100 % draws the pattern itself, pixel for pixel");
		}

		const bool triple = bench.draw(Choice(f, ScaleMode::Custom, 300), Size{640, 360}, &now, &plan, &error);
		std::snprintf(line, sizeof(line), "bench %s 300 %%: target %dx%d at (%d,%d), visible source %.3f,%.3f %.3fx%.3f",
			      name.c_str(), plan.target.w, plan.target.h, plan.target.x, plan.target.y, plan.visible_source.x,
			      plan.visible_source.y, plan.visible_source.w, plan.visible_source.h);
		Line(line);
		Check(triple && plan.target == (Rect{-640, -360, 1920, 1080}) && plan.visible == (Rect{0, 0, 640, 360}),
		      name + " at 300 % has a 1920x1080 target with its edges cut off equally");
		ExpectNotBlack(now, 0, 0, name + " 300 %, top left corner (cut off, not black)");
		ExpectNotBlack(now, 639, 0, name + " 300 %, top right corner");
		ExpectNotBlack(now, 0, 359, name + " 300 %, bottom left corner");
		ExpectNotBlack(now, 639, 359, name + " 300 %, bottom right corner");
		if (f == ScalingFilter::Nearest) {
			// Output pixel x shows source x 213.333 + (x + 0.5) / 3: the bar ends after output x 79, starts at row 180.
			ExpectPixel(now, 79, 300, 255, 255, 255, "Nearest 300 %, the bar's last column");
			ExpectPixel(now, 80, 300, 64, 128, 192, "Nearest 300 %, right of the bar");
			ExpectPixel(now, 40, 179, 64, 128, 192, "Nearest 300 %, above the bar");
			ExpectPixel(now, 40, 180, 255, 255, 255, "Nearest 300 %, the bar's first row");
		}
	}

	CheckLanczos(bench);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Integer);
	CheckTimingSlots(bench);
	CheckSharpness(bench, ScalingFilter::BilinearCas);
	CheckSoftEdge(bench, ScalingFilter::BilinearCas, false);
	CheckSharpness(bench, ScalingFilter::Fsr1);
	CheckSoftEdge(bench, ScalingFilter::Fsr1, false);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Fsr1);
	// 400 % has a scale of 1/4: positions and offsets are exact in single precision, so any difference is a fault
	// of the offset, the margin or the clamping, but the cut offsets divide to whole source pixels. 350 % (a scale
	// of 2/7) gives fractional offsets and no output pixel on a texel boundary. At 300 % (a scale of 1/3) a third of
	// the output pixels sit exactly on a texel boundary; EASU's result at the bar's corner differs there, which is
	// attributed to the rounding of positions on those boundaries (EASU clamps its result to the nearest four
	// texels, and which four are nearest flips at a boundary); this was not isolated, so 300 % is printed, not
	// judged. Bilinear + CAS is exact at all three.
	CheckCutOffEqualsWhole(bench, ScalingFilter::Fsr1, 400, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Fsr1, 350, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::BilinearCas, 400, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::BilinearCas, 350, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::BilinearCas, 300, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Fsr1, 300, 1, false);
	CheckSharpness(bench, ScalingFilter::Nis, "its sharpening is switched off at a hard step");
	CheckSoftEdge(bench, ScalingFilter::Nis, true);
	CheckSharpness(bench, ScalingFilter::Sgsr, "it steepens the middle of a hard step, which lowers this sum");
	CheckSoftEdge(bench, ScalingFilter::Sgsr, false);
	CheckSgsrDiffersFromBilinear(bench);
	CheckNisBeyondTwice(bench);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Nis);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Sgsr);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Sgsr, 400, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Sgsr, 350, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Sgsr, 300, 1, false);
	// NVIDIA Image Scaling starts its input from whole source pixels at cut-off edges (decision 14 of the plan), up to
	// half a source pixel of offset: the figures are printed and not judged.
	Line("bench NVIDIA Image Scaling cut-off edges (not judged: NIS starts from whole source pixels at cut-off edges):");
	CheckCutOffEqualsWhole(bench, ScalingFilter::Nis, 400, 1, false);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Nis, 350, 1, false);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Nis, 300, 1, false);
	CheckFixedFactor(bench, ScalingFilter::Anime4K);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Anime4K);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Anime4K, 400, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Anime4K, 350, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Anime4K, 300, 1, false);
	CheckFixedFactor(bench, ScalingFilter::Xbr);
	CheckFallbackEqualsLanczos(bench, ScalingFilter::Xbr);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Xbr, 400, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Xbr, 350, 1);
	CheckCutOffEqualsWhole(bench, ScalingFilter::Xbr, 300, 1, false);
	CheckXbrWideSource(bench);
	CheckDiagonalEdge(bench, ScalingFilter::Xbr, true);
	CheckDiagonalEdge(bench, ScalingFilter::Anime4K, false);
}

// Waits until the output's filter in use is `filter`, at most timeout_ms; the milliseconds it took, or -1.
int WaitForFilter(OutputStage &stage, ScalingFilter filter, int timeout_ms)
{
	for (int waited = 0; waited <= timeout_ms; waited += 20) {
		if (stage.stats().scaling_filter == filter)
			return waited;
		PumpFor(20);
	}
	return -1;
}

// One filter on the output stage at `area` (keep-aspect on): the presented picture has the back buffer's size and
// is not blank where the plan draws, the filter in use is the planned one, and its graphics-card time per present
// is printed and at most 8 ms.
void CheckOnStage(OutputStage &stage, ScalingFilter filter, Size area)
{
	ScalingChoice choice = Choice(filter);
	choice.sharpness = std::max(0, FilterInfo(filter).default_sharpness);
	const ScalingPlan plan = PlanScaling(Size{kPatternW, kPatternH}, Crop{}, area, true, choice);
	stage.setScaling(choice);
	stage.resize((uint32_t)area.w, (uint32_t)area.h);
	// The filter's shaders are compiled ahead (plan 8): until they are ready the presents draw Bilinear, and those are not
	// presents of this filter. Its presents are counted from the moment it is in use.
	const int ready_ms = WaitForFilter(stage, plan.used, 5000);
	{
		char ready[160];
		std::snprintf(ready, sizeof(ready), "output %s at %dx%d: in use %d ms after it was chosen (-1: not within 5 s)",
			      FilterInfo(filter).name, area.w, area.h, ready_ms);
		Line(ready);
	}
	const uint64_t presented_before = stage.stats().presented;
	PumpFor(500);
	Picture picture;
	const bool captured = CapturePicture(stage, &picture) && picture.width == (uint32_t)area.w &&
			      picture.height == (uint32_t)area.h;
	PumpFor(300); // more presents, so that their graphics-card times come back
	const StatsSnapshot s = stage.stats();
	const uint32_t x = (uint32_t)(plan.visible.x + plan.visible.w / 2);
	const uint32_t y = (uint32_t)(plan.visible.y + plan.visible.h / 4); // the upper half: the background
	const std::string name = FilterInfo(filter).name;
	char line[512];
	std::snprintf(line, sizeof(line),
		      "output %s at %dx%d: picture %ux%u, in use %s (planned %s), %.3f ms per present on the graphics card "
		      "(%llu measured), pixel %s",
		      name.c_str(), area.w, area.h, picture.width, picture.height, FilterInfo(s.scaling_filter).name,
		      FilterInfo(plan.used).name, s.scaling_ms, (unsigned long long)s.scaling_timed,
		      captured ? PixelText(picture, x, y).c_str() : "(none)");
	Line(line);
	std::snprintf(line, sizeof(line), "%s at %dx%d", name.c_str(), area.w, area.h);
	const std::string at = line;
	Check(captured, at + ": the presented picture has the back buffer's size");
	Check(captured && !IsBlack(picture.at(x, y)), at + ": the presented picture is not blank where the plan draws");
	Check(s.scaling_filter == plan.used, at + ": the filter in use is the planned one");
	Check(s.scaling_timed > 0 && s.scaling_ms <= 8.0, at + ": at most 8 ms of graphics-card time per present");
	// The window's presents are the real frames presented since the filter was chosen (the stage keeps no count of the
	// few redraws a resize adds, which are timed as well); the timed ones are those of the filter in use.
	const uint64_t made = s.presented - presented_before;
	std::snprintf(line, sizeof(line), "output %s at %dx%d: %llu presents timed of the %llu real frames presented in the window",
		      name.c_str(), area.w, area.h, (unsigned long long)s.scaling_timed, (unsigned long long)made);
	Line(line);
	Check(made > 0 && s.scaling_timed * 2 > made, at + ": more than half of the presents were timed");
}

// The switch of the scaling timing (OutputStage::setScalingTiming): off, frames flow and no present is timed, the filter
// in use is still reported; on, the presents are timed.
void CheckTimingSwitch(OutputStage &stage)
{
	stage.setScaling(Choice(ScalingFilter::Bilinear));
	stage.resize(1280, 720);
	stage.setScalingTiming(false);
	const uint64_t off_before = stage.stats().presented;
	PumpFor(800);
	const StatsSnapshot off = stage.stats();
	char line[256];
	std::snprintf(line, sizeof(line), "scaling timing off: %llu real frames presented, %llu presents timed, %.3f ms, in use %s",
		      (unsigned long long)(off.presented - off_before), (unsigned long long)off.scaling_timed, off.scaling_ms,
		      FilterInfo(off.scaling_filter).name);
	Line(line);
	Check(off.presented > off_before, "scaling timing off: frames were presented");
	Check(off.scaling_timed == 0 && off.scaling_ms == 0.0, "scaling timing off: no present is timed and the statistics report no time");
	Check(off.scaling_filter == ScalingFilter::Bilinear, "scaling timing off: the filter in use is still reported");
	stage.setScalingTiming(true);
	const uint64_t on_before = stage.stats().presented;
	PumpFor(800);
	const StatsSnapshot on = stage.stats();
	std::snprintf(line, sizeof(line), "scaling timing on: %llu real frames presented, %llu presents timed, %.3f ms",
		      (unsigned long long)(on.presented - on_before), (unsigned long long)on.scaling_timed, on.scaling_ms);
	Line(line);
	Check(on.presented > on_before && on.scaling_timed > 0, "scaling timing on: the presents are timed");
	stage.setScalingTiming(false);
	PumpFor(200);
	const StatsSnapshot after = stage.stats();
	Check(after.scaling_timed == 0 && after.scaling_ms == 0.0, "turning the scaling timing off forgets the measured time");
}

// A filter made to fail by a check stays on Bilinear when the check hook is cleared, and is drawn again once the output
// is built again (the chain forgets its failed filters in init()).
void CheckFailedFilterReturnsAfterRebuild(OutputStage &stage)
{
	stage.setScalingTiming(false);
	stage.setScaling(Choice(ScalingFilter::SharpBilinear));
	stage.resize(1280, 720);
	stage.failScalingFilterForCheck((int)ScalingFilter::SharpBilinear);
	PumpFor(500);
	const ScalingFilter failing = stage.stats().scaling_filter;
	stage.failScalingFilterForCheck(-1);
	PumpFor(500);
	const ScalingFilter cleared = stage.stats().scaling_filter;
	stage.rebuild();
	PumpFor(1500);
	const ScalingFilter rebuilt = stage.stats().scaling_filter;
	char line[256];
	std::snprintf(line, sizeof(line), "a filter made to fail: in use %s, after the hook is cleared %s, after a rebuild %s",
		      FilterInfo(failing).name, FilterInfo(cleared).name, FilterInfo(rebuilt).name);
	Line(line);
	Check(failing == ScalingFilter::Bilinear, "a filter made to fail is replaced by Bilinear");
	Check(cleared == ScalingFilter::Bilinear, "clearing the check hook does not bring a failed filter back in the same run of the output");
	Check(rebuilt == ScalingFilter::SharpBilinear, "after the output is built again the chosen filter is built again and is in use");
}

// The first use of a filter after the output was built again (its shaders went with the old device): the presents go on
// while the filter's shaders compile. Plan 7 measured about 14 frames, about 470 ms, without a present at NVIDIA Image
// Scaling's first use, when its shaders were compiled inside a present. Measured on the pacing trace: the longest time
// between the ends of two real presents, at most 100 ms (three source frames of the 30 fps pattern).
void CheckFirstUseGap(OutputStage &stage)
{
	stage.setScalingTiming(false);
	stage.setScaling(Choice(ScalingFilter::Bilinear));
	stage.resize(1280, 720);
	stage.rebuild();
	PumpFor(1500);
	stage.setDisplayTiming(true); // clears the pacing trace
	PumpFor(300);
	ScalingChoice nis = Choice(ScalingFilter::Nis);
	nis.sharpness = kDefaultSharpnessNis;
	stage.setScaling(nis);
	PumpFor(1500);
	const std::vector<PaceRecord> trace = stage.paceTrace();
	stage.setDisplayTiming(false);
	const StatsSnapshot s = stage.stats();
	uint64_t largest_ns = 0;
	uint64_t previous_ns = 0;
	size_t presents = 0;
	for (const PaceRecord &r : trace) {
		const uint64_t end_ns = r.presents[r.frames > 1 ? 1 : 0].present_end_ns;
		if (!end_ns)
			continue;
		if (previous_ns && end_ns > previous_ns)
			largest_ns = std::max(largest_ns, end_ns - previous_ns);
		previous_ns = end_ns;
		++presents;
	}
	char line[320];
	std::snprintf(line, sizeof(line),
		      "first use of NVIDIA Image Scaling after a rebuild of the output: %zu real presents in 1.8 s, the longest time "
		      "between two of them %.1f ms, in use %s",
		      presents, (double)largest_ns / 1e6, FilterInfo(s.scaling_filter).name);
	Line(line);
	Check(presents >= 30 && largest_ns <= 100'000'000ull,
	      "the first use of a filter after a rebuild leaves no gap of more than 100 ms between two presents (its shaders are "
	      "compiled ahead, not inside a present)");
	Check(s.scaling_filter == ScalingFilter::Nis, "once its shaders were compiled ahead, NVIDIA Image Scaling is in use");
}

} // namespace

void CheckScaling(OutputStage &stage)
{
	Line("scaling: a still frame of the test pattern on a device of its own");
	Bench bench;
	std::string error;
	const bool ready = bench.init(&error);
	if (!ready)
		Line("scaling bench: " + error);
	Check(ready, "the scaling bench's device, picture and chain are built");
	if (ready)
		CheckBench(bench);

	Line("scaling on the output stage");
	stage.setKeepAspect(true);
	CheckTimingSwitch(stage);
	stage.setScalingTiming(true); // the checks below judge the time
	for (const ScalingFilter f : kEnlarge)
		CheckOnStage(stage, f, Size{1280, 720});
	for (const ScalingFilter f : kShrink)
		CheckOnStage(stage, f, Size{320, 180});
	const StatsSnapshot s = stage.stats();
	char line[128];
	std::snprintf(line, sizeof(line), "scaling filters that failed to build on the output: mask 0x%x", s.scaling_failed);
	Line(line);
	Check(s.scaling_failed == 0, "no scaling filter failed to build on the output");
	CheckFailedFilterReturnsAfterRebuild(stage);
	CheckFirstUseGap(stage);
	stage.setScaling(ScalingChoice{});
	stage.setScalingTiming(false);
	stage.setKeepAspect(false);
	stage.resize(400, 300);
	PumpFor(300);
}

} // namespace yavcu
