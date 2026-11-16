// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/scaling_chain.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "output/scaling_hlsl.h"
#include "output/shader_compile.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// The presenter's shader before plan 7, moved here unchanged: one triangle that covers the viewport; the picture
// is sampled with bilinear filtering. The crop moves the sampled area: uv_scale_offset is the scale (xy) and the
// offset (zw) of the texture coordinate. uv_min_max (minimum u and v in xy, maximum u and v in zw) keeps the
// sampling half a texel inside the crop, so that an enlarged picture does not mix in the row or column that was
// cut away.
const char kBilinearShader[] = R"(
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

// Nearest (also Integer) and Sharp Bilinear, after kPassPrelude.
const char kOwnShaders[] = R"(
float4 ps_nearest(float4 svpos : SV_Position) : SV_Target
{
	return float4(src.Load(int3(ClampTexel(int2(floor(InputPos(svpos.xy)))), 0)).rgb, 1);
}

// Hard pixel edges at the whole multiples params.xy, bilinear in the rest: inside each source pixel the position
// stays on the pixel's colour for all but the outer 1 / (2 n) of it, where it moves on to the neighbour linearly.
// With n = 1 this is plain bilinear filtering.
float4 ps_sharp(float4 svpos : SV_Position) : SV_Target
{
	float2 texel = InputPos(svpos.xy);
	float2 prescale = params.xy;
	float2 region = 0.5 - 0.5 / prescale;
	float2 dist = frac(texel) - 0.5;
	float2 f = (dist - clamp(dist, -region, region)) * prescale + 0.5;
	float2 pos = clamp(floor(texel) + f, readable.xy + 0.5, readable.zw - 0.5);
	float2 size;
	src.GetDimensions(size.x, size.y);
	return float4(src.SampleLevel(linear_clamp, pos / size, 0).rgb, 1);
}

static const float kPi = 3.14159265358979;

// sinc(x) sinc(x / 3) for |x| < 3, else 0 (core/scaling.cpp's LanczosWeight in single precision).
float LanczosWeight(float x)
{
	x = abs(x);
	if (x < 1e-5)
		return 1.0;
	if (x >= 3.0)
		return 0.0;
	float px = kPi * x;
	return 3.0 * sin(px) * sin(px / 3.0) / (px * px);
}

// Horizontal Lanczos, 3 lobes, the kernel widened params.x times; the output keeps the input's rows. The taps are
// every input pixel whose centre is less than 3 widened lobes away; positions outside the readable part repeat
// its edge; the weights are normalised.
float4 ps_lanczos_h(float4 svpos : SV_Position) : SV_Target
{
	float2 p = InputPos(svpos.xy);
	float k = params.x;
	int y = clamp(int(floor(p.y)), int(readable.y), int(readable.w) - 1);
	int x0 = int(floor(p.x - 3.0 * k - 0.5));
	int x1 = int(ceil(p.x + 3.0 * k - 0.5));
	float3 sum = 0;
	float weights = 0;
	[loop] for (int x = x0; x <= x1; ++x) {
		float w = LanczosWeight((x + 0.5 - p.x) / k);
		sum += w * src.Load(int3(clamp(x, int(readable.x), int(readable.z) - 1), y, 0)).rgb;
		weights += w;
	}
	return float4(sum / weights, 1);
}

// The same, vertical.
float4 ps_lanczos_v(float4 svpos : SV_Position) : SV_Target
{
	float2 p = InputPos(svpos.xy);
	float k = params.x;
	int x = clamp(int(floor(p.x)), int(readable.x), int(readable.z) - 1);
	int y0 = int(floor(p.y - 3.0 * k - 0.5));
	int y1 = int(ceil(p.y + 3.0 * k - 0.5));
	float3 sum = 0;
	float weights = 0;
	[loop] for (int y = y0; y <= y1; ++y) {
		float w = LanczosWeight((y + 0.5 - p.y) / k);
		sum += w * src.Load(int3(x, clamp(y, int(readable.y), int(readable.w) - 1), 0)).rgb;
		weights += w;
	}
	return float4(sum / weights, 1);
}
)";

bool Fail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		std::snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

struct PassConstants {
	float in_part[4];
	float readable[4];
	float out_size[2];
	float out_origin[2];
	float params[4];
};
static_assert(sizeof(PassConstants) == 64);

DXGI_FORMAT FormatOf(PassKind kind)
{
	switch (kind) {
	case PassKind::LanczosH:
	case PassKind::Anime4K:
	case PassKind::Xbr:
		return DXGI_FORMAT_R16G16B16A16_FLOAT;
	default:
		return DXGI_FORMAT_B8G8R8A8_UNORM;
	}
}

void Update(ID3D11DeviceContext *context, ID3D11Buffer *buffer, const void *data, size_t bytes)
{
	D3D11_MAPPED_SUBRESOURCE mapped;
	// A failed Map on a dynamic buffer means the device is lost: the draw goes ahead with the previous contents
	// and the following Present reports the failure.
	if (SUCCEEDED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		std::memcpy(mapped.pData, data, bytes);
		context->Unmap(buffer, 0);
	}
}

} // namespace

const char kPassPrelude[] = R"(
cbuffer PassData : register(b0) // "Pass" is a reserved word of HLSL
{
	float4 in_part;    // x, y, w, h: the part of the input, in its pixels, that maps onto the whole output
	float4 readable;   // x0, y0, x1, y1: the input pixels that may be read; x1 and y1 are not included
	float2 out_size;   // the output's size in pixels
	float2 out_origin; // the output's top left corner in the render target
	float4 params;     // per pass: Sharp Bilinear's whole multiples (xy), the Lanczos kernel's widening (x)
};
Texture2D<float4> src : register(t0);
SamplerState linear_clamp : register(s0);
SamplerState point_clamp : register(s1);

float4 vs_pass(uint id : SV_VertexID) : SV_Position
{
	float2 base_uv = float2((id << 1) & 2, id & 2);
	return float4(base_uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// The input position (input pixels; pixel k's centre is at k + 0.5) of the centre of the output pixel at svpos.
float2 InputPos(float2 svpos)
{
	return in_part.xy + (svpos - out_origin) * in_part.zw / out_size;
}

// A texel position moved inside the readable part.
int2 ClampTexel(int2 t)
{
	return clamp(t, int2(readable.xy), int2(readable.zw) - 1);
}

// The output pixel of svpos, counted from the output's corner.
uint2 OutputPixel(float2 svpos)
{
	return uint2(svpos - out_origin);
}
)";

bool ScalingChain::init(ID3D11Device *device, ID3D11DeviceContext *context, std::string *error)
{
	release();
	device_ = device;
	context_ = context;
	auto fail = [this, error](const char *what, HRESULT hr) {
		release();
		return Fail(error, what, hr);
	};
	const std::string bilinear(kBilinearShader, sizeof(kBilinearShader) - 1);
	ComPtr<ID3DBlob> blob;
	if (!CompileShader(bilinear, "vs", "vs_5_0", nullptr, nullptr, "Could not compile the vertex shader", &blob, error)) {
		release();
		return false;
	}
	HRESULT hr = device_->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &bilinear_vs_);
	if (FAILED(hr))
		return fail("Could not create the vertex shader", hr);
	if (!CompileShader(bilinear, "ps", "ps_5_0", nullptr, nullptr, "Could not compile the pixel shader", &blob, error)) {
		release();
		return false;
	}
	hr = device_->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &bilinear_ps_);
	if (FAILED(hr))
		return fail("Could not create the pixel shader", hr);
	const std::string prelude(kPassPrelude);
	if (!CompileShader(prelude, "vs_pass", "vs_5_0", nullptr, nullptr, "Could not compile the scaling vertex shader", &blob,
			   error)) {
		release();
		return false;
	}
	hr = device_->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &pass_vs_);
	if (FAILED(hr))
		return fail("Could not create the scaling vertex shader", hr);

	D3D11_SAMPLER_DESC smp = {};
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	smp.MaxLOD = D3D11_FLOAT32_MAX;
	hr = device_->CreateSamplerState(&smp, &linear_clamp_);
	if (FAILED(hr))
		return fail("Could not create the sampler", hr);
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
	hr = device_->CreateSamplerState(&smp, &point_clamp_);
	if (FAILED(hr))
		return fail("Could not create the point sampler", hr);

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
	bd.ByteWidth = 64;
	hr = device_->CreateBuffer(&bd, nullptr, &pass_buffer_);
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&bd, nullptr, &filter_buffer_);
	if (FAILED(hr))
		return fail("Could not create the scaling constant buffers", hr);

	built_ = ScalingBit(ScalingFilter::Bilinear); // drawn from the start, the fallback of every other filter
	return true;
}

void ScalingChain::createTimingQueries()
{
	// Timing is optional: a slot whose queries cannot be made is never used.
	timing_queries_made_ = true;
	for (Timing &t : timing_) {
		D3D11_QUERY_DESC qd = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
		ComPtr<ID3D11Query> disjoint, begin, end;
		if (FAILED(device_->CreateQuery(&qd, &disjoint)))
			continue;
		qd.Query = D3D11_QUERY_TIMESTAMP;
		if (FAILED(device_->CreateQuery(&qd, &begin)) || FAILED(device_->CreateQuery(&qd, &end)))
			continue;
		t.disjoint = disjoint;
		t.begin = begin;
		t.end = end;
	}
}

void ScalingChain::setTiming(bool on)
{
	if (on == timing_on_)
		return;
	if (on) {
		if (!device_)
			return; // not built: the next call after init() tries again
		if (!timing_queries_made_)
			createTimingQueries();
		// What was measured before the timing was switched off is not read: it belongs to older draws.
		for (Timing &t : timing_)
			t.pending = false;
	}
	timing_on_ = on;
}

void ScalingChain::release()
{
	ahead_.cancelAndWait(); // no job may write what is released below
	textures_.clear();
	for (Texture &t : copy_textures_)
		t = Texture{};
	outputs_.clear();
	for (Texture &t : anime4k_textures_)
		t = Texture{};
	nis_output_ = Texture{};
	for (auto &ps : anime4k_ps_)
		ps.Reset();
	xbr_ps_.Reset();
	sgsr_ps_.Reset();
	nis_buffer_.Reset();
	nis_coef_usm_.Reset();
	nis_coef_scale_.Reset();
	nis_cs_.Reset();
	rcas_ps_.Reset();
	easu_ps_.Reset();
	cas_ps_.Reset();
	lanczos_v_ps_.Reset();
	lanczos_h_ps_.Reset();
	sharp_ps_.Reset();
	nearest_ps_.Reset();
	filter_buffer_.Reset();
	pass_buffer_.Reset();
	pass_vs_.Reset();
	point_clamp_.Reset();
	linear_clamp_.Reset();
	crop_buffer_.Reset();
	bilinear_ps_.Reset();
	bilinear_vs_.Reset();
	for (Timing &t : timing_)
		t = Timing{};
	timing_next_ = 0;
	timing_on_ = false;
	timing_queries_made_ = false;
	timing_serial_ = time_serial_ = taken_serial_ = 0;
	built_ = 0;
	failed_ = 0;
	reported_ = 0;
	for (std::string &text : fail_text_)
		text.clear();
	context_.Reset();
	device_.Reset();
}

void ScalingChain::failForCheck(int filter)
{
	if (filter == fail_for_check_)
		return;
	fail_for_check_ = filter;
	if (filter >= 0 && filter < kScalingFilterCount)
		built_.fetch_and(~ScalingBit((ScalingFilter)filter)); // the next prepareAhead goes through the build, and fails
}

void ScalingChain::prepareAhead(ScalingFilter filter)
{
	const uint32_t bit = ScalingBit(filter);
	if (!device_ || (built_ & bit) || (failed_ & bit) || ahead_.busy((int)filter))
		return;
	ahead_.submit((int)filter, [this, filter] {
		const uint32_t own = ScalingBit(filter);
		// The bits again, on the worker: a job of the same filter can end between the test above and the submit. Built or
		// failed by then, nothing is done (a failed filter is not built again, and its text, which a reader may hold since it
		// saw the bit, is not written again).
		if ((built_ | failed_) & own)
			return;
		std::string text;
		if (build(filter, &text)) {
			built_ |= own;
		} else {
			fail_text_[(size_t)filter] = text; // before the bit: the reader takes the text only after seeing the bit
			failed_ |= own;
		}
	});
}

ScalingChain::State ScalingChain::stateOf(ScalingFilter filter, std::string *error)
{
	const uint32_t bit = ScalingBit(filter);
	if (failed_ & bit) {
		if (!(reported_ & bit)) {
			reported_ |= bit;
			if (error)
				*error = fail_text_[(size_t)filter];
		}
		return State::Failed;
	}
	return (built_ & bit) ? State::Ready : State::Pending;
}

bool ScalingChain::prepare(ScalingFilter filter, std::string *error)
{
	prepareAhead(filter);
	ahead_.waitIdle(60'000);
	return stateOf(filter, error) == State::Ready;
}

bool ScalingChain::build(ScalingFilter filter, std::string *error)
{
	if ((int)filter == fail_for_check_) {
		if (error)
			*error = "The check made this filter fail to build.";
		return false;
	}
	std::string text;
	bool ok = true;
	switch (filter) {
	case ScalingFilter::Bilinear:
		break;
	case ScalingFilter::Nearest:
	case ScalingFilter::Integer:
		ok = buildOwn(&nearest_ps_, "ps_nearest", "Could not compile the Nearest shader", &text);
		break;
	case ScalingFilter::SharpBilinear:
		ok = buildOwn(&sharp_ps_, "ps_sharp", "Could not compile the Sharp Bilinear shader", &text);
		break;
	case ScalingFilter::Lanczos:
		ok = buildLanczos(&text);
		break;
	case ScalingFilter::BilinearCas:
		ok = buildCas(&text);
		break;
	case ScalingFilter::Fsr1:
		ok = buildFsr(&text);
		break;
	case ScalingFilter::Nis:
		// The scaler's result is copied into the output pixel for pixel by the Nearest shader.
		ok = buildOwn(&nearest_ps_, "ps_nearest", "Could not compile the Nearest shader", &text) && buildNis(&text);
		break;
	case ScalingFilter::Sgsr:
		ok = buildSgsr(&text);
		break;
	case ScalingFilter::Anime4K:
		ok = buildLanczos(&text) && buildAnime4K(&text);
		break;
	case ScalingFilter::Xbr:
		ok = buildLanczos(&text) && buildXbr(&text);
		break;
	}
	if (!ok && error)
		*error = text;
	return ok;
}

bool ScalingChain::buildOwn(ComPtr<ID3D11PixelShader> *shader, const char *entry, const char *what, std::string *error)
{
	return makePixelShader(std::string(kPassPrelude) + kOwnShaders, what, entry, nullptr, nullptr, shader, error);
}

bool ScalingChain::buildLanczos(std::string *error)
{
	return buildOwn(&lanczos_h_ps_, "ps_lanczos_h", "Could not compile the horizontal Lanczos shader", error) &&
	       buildOwn(&lanczos_v_ps_, "ps_lanczos_v", "Could not compile the vertical Lanczos shader", error);
}

bool ScalingChain::makePixelShader(const std::string &source, const char *what, const char *entry,
				   const D3D_SHADER_MACRO *defines, ID3DInclude *include, ComPtr<ID3D11PixelShader> *shader,
				   std::string *error)
{
	if (*shader)
		return true;
	ComPtr<ID3DBlob> blob;
	if (!CompileShader(source, entry, "ps_5_0", defines, include, what, &blob, error))
		return false;
	const HRESULT hr = device_->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
						      shader->ReleaseAndGetAddressOf());
	return SUCCEEDED(hr) || Fail(error, what, hr);
}

bool ScalingChain::makeComputeShader(const std::string &source, const char *what, const char *entry,
				     const D3D_SHADER_MACRO *defines, ID3DInclude *include, ComPtr<ID3D11ComputeShader> *shader,
				     std::string *error)
{
	if (*shader)
		return true;
	ComPtr<ID3DBlob> blob;
	if (!CompileShader(source, entry, "cs_5_0", defines, include, what, &blob, error))
		return false;
	const HRESULT hr = device_->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
							shader->ReleaseAndGetAddressOf());
	return SUCCEEDED(hr) || Fail(error, what, hr);
}

bool ScalingChain::ensureTexture(Texture *t, Size size, DXGI_FORMAT format, bool unordered, std::string *error)
{
	if (t->texture && t->size == size && t->format == format && (t->uav != nullptr) == unordered)
		return true;
	*t = Texture{};
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = (UINT)size.w;
	td.Height = (UINT)size.h;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = format;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (unordered ? D3D11_BIND_UNORDERED_ACCESS : D3D11_BIND_RENDER_TARGET);
	HRESULT hr = device_->CreateTexture2D(&td, nullptr, &t->texture);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(t->texture.Get(), nullptr, &t->srv);
	if (SUCCEEDED(hr))
		hr = unordered ? device_->CreateUnorderedAccessView(t->texture.Get(), nullptr, &t->uav)
			       : device_->CreateRenderTargetView(t->texture.Get(), nullptr, &t->rtv);
	if (FAILED(hr)) {
		*t = Texture{};
		return Fail(error, "Could not create a scaling texture", hr);
	}
	t->size = size;
	t->format = format;
	++textures_made_;
	return true;
}

void ScalingChain::setPassConstants(const ScalingPass &pass, const Rect &viewport, float param0, float param1)
{
	PassConstants c = {};
	c.in_part[0] = (float)pass.input.x;
	c.in_part[1] = (float)pass.input.y;
	c.in_part[2] = (float)pass.input.w;
	c.in_part[3] = (float)pass.input.h;
	c.readable[0] = (float)pass.readable.x;
	c.readable[1] = (float)pass.readable.y;
	c.readable[2] = (float)(pass.readable.x + pass.readable.w);
	c.readable[3] = (float)(pass.readable.y + pass.readable.h);
	c.out_size[0] = (float)pass.output.w;
	c.out_size[1] = (float)pass.output.h;
	c.out_origin[0] = (float)viewport.x;
	c.out_origin[1] = (float)viewport.y;
	c.params[0] = param0;
	c.params[1] = param1;
	Update(context_.Get(), pass_buffer_.Get(), &c, sizeof(c));
}

void ScalingChain::setFilterConstants(const void *data, size_t bytes)
{
	float block[16] = {};
	std::memcpy(block, data, std::min(bytes, sizeof(block)));
	Update(context_.Get(), filter_buffer_.Get(), block, sizeof(block));
}

void ScalingChain::drawPass(ID3D11PixelShader *shader, ID3D11ShaderResourceView *const *inputs, UINT input_count,
			    ID3D11RenderTargetView *output, const Rect &viewport)
{
	context_->OMSetRenderTargets(1, &output, nullptr);
	const D3D11_VIEWPORT vp = {(float)viewport.x, (float)viewport.y, (float)viewport.w, (float)viewport.h, 0.0f, 1.0f};
	context_->RSSetViewports(1, &vp);
	context_->IASetInputLayout(nullptr);
	context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context_->VSSetShader(pass_vs_.Get(), nullptr, 0);
	context_->PSSetShader(shader, nullptr, 0);
	ID3D11Buffer *buffers[2] = {pass_buffer_.Get(), filter_buffer_.Get()};
	context_->PSSetConstantBuffers(0, 2, buffers);
	ID3D11SamplerState *samplers[2] = {linear_clamp_.Get(), point_clamp_.Get()};
	context_->PSSetSamplers(0, 2, samplers);
	context_->PSSetShaderResources(0, input_count, inputs);
	context_->Draw(3, 0);
	unbind(input_count);
}

void ScalingChain::unbind(UINT inputs)
{
	ID3D11ShaderResourceView *none[8] = {};
	context_->PSSetShaderResources(0, std::min<UINT>(inputs, 8), none);
	context_->OMSetRenderTargets(0, nullptr, nullptr);
}

void ScalingChain::drawBilinear(const ScalingPass &pass, const PassIo &io)
{
	// The presenter's draw before plan 7: the sampled part as a scale and offset of the texture coordinate and its
	// half-texel bounds. With nothing cut off these are CropUv and CropUvBounds of the crop, bit for bit.
	const float fw = (float)io.input_size.w;
	const float fh = (float)io.input_size.h;
	const float values[8] = {(float)pass.input.w / fw,
				 (float)pass.input.h / fh,
				 (float)pass.input.x / fw,
				 (float)pass.input.y / fh,
				 ((float)pass.readable.x + 0.5f) / fw,
				 ((float)pass.readable.y + 0.5f) / fh,
				 ((float)(pass.readable.x + pass.readable.w) - 0.5f) / fw,
				 ((float)(pass.readable.y + pass.readable.h) - 0.5f) / fh};
	Update(context_.Get(), crop_buffer_.Get(), values, sizeof(values));
	ID3D11RenderTargetView *output = io.output;
	context_->OMSetRenderTargets(1, &output, nullptr);
	context_->VSSetConstantBuffers(0, 1, crop_buffer_.GetAddressOf());
	context_->PSSetConstantBuffers(0, 1, crop_buffer_.GetAddressOf());
	const D3D11_VIEWPORT vp = {(float)io.viewport.x, (float)io.viewport.y, (float)io.viewport.w, (float)io.viewport.h, 0.0f, 1.0f};
	context_->RSSetViewports(1, &vp);
	context_->IASetInputLayout(nullptr);
	context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context_->VSSetShader(bilinear_vs_.Get(), nullptr, 0);
	context_->PSSetShader(bilinear_ps_.Get(), nullptr, 0);
	ID3D11ShaderResourceView *input = io.input;
	context_->PSSetShaderResources(0, 1, &input);
	context_->PSSetSamplers(0, 1, linear_clamp_.GetAddressOf());
	context_->Draw(3, 0);
	unbind(1);
}

bool ScalingChain::runPass(const ScalingPlan &plan, const ScalingPass &pass, const PassIo &io, std::string *error)
{
	switch (pass.kind) {
	case PassKind::Bilinear:
		drawBilinear(pass, io);
		return true;
	case PassKind::CopySource: {
		const D3D11_BOX box = {(UINT)pass.input.x, (UINT)pass.input.y, 0, (UINT)(pass.input.x + pass.input.w),
				       (UINT)(pass.input.y + pass.input.h), 1};
		context_->CopySubresourceRegion(io.output_resource, 0, 0, 0, 0, io.input_resource, 0, &box);
		return true;
	}
	case PassKind::Nearest:
		setPassConstants(pass, io.viewport, 0.0f, 0.0f);
		drawPass(nearest_ps_.Get(), &io.input, 1, io.output, io.viewport);
		return true;
	case PassKind::SharpBilinear:
		setPassConstants(pass, io.viewport, (float)plan.sharp_prescale.w, (float)plan.sharp_prescale.h);
		drawPass(sharp_ps_.Get(), &io.input, 1, io.output, io.viewport);
		return true;
	case PassKind::LanczosH:
		setPassConstants(pass, io.viewport, pass.kernel_scale, 0.0f);
		drawPass(lanczos_h_ps_.Get(), &io.input, 1, io.output, io.viewport);
		return true;
	case PassKind::LanczosV:
		setPassConstants(pass, io.viewport, pass.kernel_scale, 0.0f);
		drawPass(lanczos_v_ps_.Get(), &io.input, 1, io.output, io.viewport);
		return true;
	case PassKind::Cas:
		return runCas(pass, io, plan.filter_parameter);
	case PassKind::FsrEasu:
		return runFsrEasu(pass, io);
	case PassKind::FsrRcas:
		return runFsrRcas(pass, io, plan.filter_parameter);
	case PassKind::Nis:
		return runNis(pass, io, plan.filter_parameter, error);
	case PassKind::Sgsr:
		return runSgsr(pass, io, plan.filter_parameter);
	case PassKind::Anime4K:
		return runAnime4K(pass, io, error);
	case PassKind::Xbr:
		return runXbr(pass, io);
	}
	return false;
}

bool ScalingChain::draw(ID3D11ShaderResourceView *frame, Size frame_size, const ScalingPlan &plan,
			ID3D11RenderTargetView *target, std::string *error)
{
	if (plan.passes.empty() || !frame || !target || !device_)
		return true;
	ComPtr<ID3D11Resource> frame_resource;
	frame->GetResource(&frame_resource);
	const size_t count = plan.passes.size();
	if (textures_.size() < count - 1)
		textures_.resize(count - 1);
	if (outputs_.size() < count - 1)
		outputs_.resize(count - 1);
	// Every texture first: a plan that cannot get one draws nothing.
	for (size_t i = 0; i + 1 < count; ++i) {
		DXGI_FORMAT format = FormatOf(plan.passes[i].kind);
		Texture *texture = &textures_[i];
		if (plan.passes[i].kind == PassKind::CopySource) {
			// A copy keeps the frame's own format (CopySubresourceRegion needs the same one).
			ComPtr<ID3D11Texture2D> frame_texture;
			D3D11_TEXTURE2D_DESC desc = {};
			if (SUCCEEDED(frame_resource.As(&frame_texture))) {
				frame_texture->GetDesc(&desc);
				format = desc.Format;
			}
			texture = &copyTexture(format);
		}
		if (!ensureTexture(texture, plan.passes[i].output, format, false, error)) {
			failed_ |= ScalingBit(plan.used);
			return false;
		}
		outputs_[i] = texture;
	}
	Timing *timing = beginTiming(plan.used);
	bool ok = true;
	for (size_t i = 0; i < count && ok; ++i) {
		const bool last = i + 1 == count;
		PassIo io;
		io.input = i == 0 ? frame : outputs_[i - 1]->srv.Get();
		io.input_resource = i == 0 ? frame_resource.Get() : outputs_[i - 1]->texture.Get();
		io.input_size = i == 0 ? frame_size : outputs_[i - 1]->size;
		io.output = last ? target : outputs_[i]->rtv.Get();
		io.output_resource = last ? nullptr : outputs_[i]->texture.Get();
		io.viewport = last ? plan.visible : Rect{0, 0, plan.passes[i].output.w, plan.passes[i].output.h};
		ok = runPass(plan, plan.passes[i], io, error);
	}
	endTiming(timing);
	if (!ok)
		failed_ |= ScalingBit(plan.used);
	return ok;
}

ScalingChain::Texture &ScalingChain::copyTexture(DXGI_FORMAT format)
{
	// One per source format: Adaptive frame generation's source alternates between the real frames (BGRA) and the made ones
	// (RGBA), which must not make a texture per present. A third format replaces the one used least recently.
	for (std::size_t i = 0; i < copy_textures_.size(); ++i)
		if (copy_textures_[i].texture && copy_textures_[i].format == format) {
			copy_last_ = i;
			return copy_textures_[i];
		}
	for (std::size_t i = 0; i < copy_textures_.size(); ++i)
		if (!copy_textures_[i].texture) {
			copy_last_ = i;
			return copy_textures_[i];
		}
	copy_last_ = (copy_last_ + 1) % copy_textures_.size();
	return copy_textures_[copy_last_];
}

ScalingChain::Timing *ScalingChain::beginTiming(ScalingFilter filter)
{
	if (!timing_on_)
		return nullptr;
	pollTiming();
	// A slot whose queries could not be made is skipped; timing stops only when no slot has queries.
	for (size_t i = 0; i < timing_.size() && !timing_[timing_next_ % timing_.size()].disjoint; ++i)
		++timing_next_;
	Timing &t = timing_[timing_next_ % timing_.size()];
	if (!t.disjoint || t.pending)
		return nullptr; // the slot's result has not come back yet: this draw is not timed
	++timing_next_;
	t.filter = filter;
	t.serial = ++timing_serial_;
	context_->Begin(t.disjoint.Get());
	context_->End(t.begin.Get());
	return &t;
}

void ScalingChain::endTiming(Timing *t)
{
	if (!t)
		return;
	context_->End(t->end.Get());
	context_->End(t->disjoint.Get());
	t->pending = true;
}

void ScalingChain::pollTiming()
{
	for (Timing &t : timing_) {
		if (!t.pending)
			continue;
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
		UINT64 begin = 0, end = 0;
		if (context_->GetData(t.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
		    context_->GetData(t.begin.Get(), &begin, sizeof(begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
		    context_->GetData(t.end.Get(), &end, sizeof(end), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
			continue;
		t.pending = false;
		if (disjoint.Disjoint || disjoint.Frequency == 0 || end < begin || t.serial <= time_serial_)
			continue;
		time_serial_ = t.serial;
		time_filter_ = t.filter;
		time_ms_ = (double)(end - begin) * 1000.0 / (double)disjoint.Frequency;
	}
}

bool ScalingChain::takeGpuTime(ScalingFilter *filter, double *ms)
{
	if (!context_ || !timing_on_)
		return false;
	pollTiming();
	if (time_serial_ <= taken_serial_)
		return false;
	taken_serial_ = time_serial_;
	*filter = time_filter_;
	*ms = time_ms_;
	return true;
}

} // namespace yavcu
