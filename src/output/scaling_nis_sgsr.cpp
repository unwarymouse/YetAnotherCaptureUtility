// SPDX-License-Identifier: GPL-2.0-or-later
// NVIDIA Image Scaling (third_party/nvidia-image-scaling, MIT) and Qualcomm SGSR 1 (third_party/snapdragon-gsr,
// BSD 3-clause). NIS runs NVIDIA's own NIS_Main.hlsl (a compute shader) with the constants and coefficient tables
// of NIS_Config.h; SGSR runs a pixel-shader wrapper that defines the callbacks sgsr1_mobile.h asks for.
#include "output/scaling_chain.h"
#include <cstdio>
#include <cstring>
#include <string>
#include "output/scaling_hlsl.h"
#include "output/shader_compile.h"
// NVIDIA's header is compiled as it is; its own warnings (for example a structure padded for alignment) are not
// this program's.
#pragma warning(push, 0)
#include "NIS_Config.h"
#pragma warning(pop)

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// After kPassPrelude. SGSR samples the copied source part with gathers; the edge sharpness comes from b1.
const char kSgsrShader[] = R"(
#define SGSR_MOBILE 1
cbuffer Sgsr : register(b1)
{
	float4 sgsr_viewport; // 1 / width, 1 / height, width, height of the source copy (SGSR's ViewportInfo)
	float4 sgsr_more;     // x: the edge sharpness, 1 to 2
};
#define sgsr_edge_sharpness (sgsr_more.x)
half4 SGSRRH(float2 p) { return src.GatherRed(linear_clamp, p); }
half4 SGSRGH(float2 p) { return src.GatherGreen(linear_clamp, p); }
half4 SGSRBH(float2 p) { return src.GatherBlue(linear_clamp, p); }
half4 SGSRAH(float2 p) { return src.GatherAlpha(linear_clamp, p); }
half4 SGSRRGBH(float2 p) { return src.SampleLevel(linear_clamp, p, 0); }
half4 SGSRH(float2 p, uint channel)
{
	if (channel == 0)
		return SGSRRH(p);
	if (channel == 1)
		return SGSRGH(p);
	if (channel == 2)
		return SGSRBH(p);
	return SGSRAH(p);
}
#include "sgsr1_mobile.h"

float4 ps_sgsr(float4 svpos : SV_Position) : SV_Target
{
	half4 color = half4(0, 0, 0, 1);
	SgsrYuvH(color, InputPos(svpos.xy) / sgsr_viewport.zw, sgsr_viewport);
	return float4(color.rgb, 1);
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

} // namespace

bool ScalingChain::buildNis(std::string *error)
{
	if (nis_cs_)
		return true;
	std::string main_source;
	if (!LoadShaderResource(L"YAVCU_NIS_MAIN", &main_source)) {
		if (error)
			*error = "The NVIDIA Image Scaling shader is missing from yavcu.exe.";
		return false;
	}
	// The block sizes of NVIDIA's DX11 sample for upscaling on any graphics card.
	NISOptimizer optimizer(true, NISGPUArchitecture::NVIDIA_Generic);
	nis_block_w_ = optimizer.GetOptimalBlockWidth();
	nis_block_h_ = optimizer.GetOptimalBlockHeight();
	const std::string block_w = std::to_string(nis_block_w_);
	const std::string block_h = std::to_string(nis_block_h_);
	const std::string group = std::to_string(optimizer.GetOptimalThreadGroupSize());
	const D3D_SHADER_MACRO defines[] = {{"NIS_SCALER", "1"},
					    {"NIS_HDR_MODE", "0"},
					    {"NIS_BLOCK_WIDTH", block_w.c_str()},
					    {"NIS_BLOCK_HEIGHT", block_h.c_str()},
					    {"NIS_THREAD_GROUP_SIZE", group.c_str()},
					    {"NIS_USE_HALF_PRECISION", "0"},
					    {"NIS_VIEWPORT_SUPPORT", "0"},
					    {nullptr, nullptr}};
	ResourceInclude include({{"NIS_Scaler.h", L"YAVCU_NIS_SCALER"}});
	if (!makeComputeShader(main_source, "Could not compile the NVIDIA Image Scaling shader", "main", defines, &include,
			       &nis_cs_, error)) {
		if (error && !include.error().empty())
			*error += " " + include.error();
		return false;
	}
	// The two coefficient tables as 2x64 textures of four floats per texel, as NVIDIA's DX11 sample makes them.
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = (UINT)(kFilterSize / 4);
	td.Height = (UINT)kPhaseCount;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_IMMUTABLE;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const UINT pitch = (UINT)(kFilterSize * sizeof(float));
	const D3D11_SUBRESOURCE_DATA scale_data = {coef_scale, pitch, 0};
	const D3D11_SUBRESOURCE_DATA usm_data = {coef_usm, pitch, 0};
	ComPtr<ID3D11Texture2D> scale, usm;
	HRESULT hr = device_->CreateTexture2D(&td, &scale_data, &scale);
	if (SUCCEEDED(hr))
		hr = device_->CreateTexture2D(&td, &usm_data, &usm);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(scale.Get(), nullptr, &nis_coef_scale_);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(usm.Get(), nullptr, &nis_coef_usm_);
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = (UINT)sizeof(NISConfig);
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&bd, nullptr, &nis_buffer_);
	if (FAILED(hr)) {
		nis_cs_.Reset();
		return Fail(error, "Could not create the NVIDIA Image Scaling tables", hr);
	}
	return true;
}

bool ScalingChain::runNis(const ScalingPass &pass, const PassIo &io, float sharpness, std::string *error)
{
	if (!ensureTexture(&nis_output_, pass.output, DXGI_FORMAT_R8G8B8A8_UNORM, true, error))
		return false;
	NISConfig config = {};
	// NVScalerUpdateConfig returns false for a zero-sized viewport (before it sets the scale) and outside 1x to 2x
	// (after it has set every field). Above 2x the scaler's source tiles only get smaller than at 2x, so the
	// constants are used there too (a decision of plan 7); the planning function never asks NIS to shrink.
	const bool in_documented_range =
		NVScalerUpdateConfig(config, sharpness, 0, 0, (uint32_t)io.input_size.w, (uint32_t)io.input_size.h,
				     (uint32_t)io.input_size.w, (uint32_t)io.input_size.h, 0, 0, (uint32_t)pass.output.w,
				     (uint32_t)pass.output.h, (uint32_t)pass.output.w, (uint32_t)pass.output.h, NISHDRMode::None);
	if (!in_documented_range && (config.kScaleX == 0.0f || config.kScaleY == 0.0f)) {
		if (error)
			*error = "NVIDIA Image Scaling was given a picture without a size.";
		return false;
	}
	if (config.kScaleX > 1.0f || config.kScaleY > 1.0f) {
		if (error)
			*error = "NVIDIA Image Scaling was asked to shrink the picture.";
		return false;
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	const HRESULT mapped_hr = context_->Map(nis_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
	if (FAILED(mapped_hr))
		return Fail(error, "Could not update the NVIDIA Image Scaling constants", mapped_hr);
	std::memcpy(mapped.pData, &config, sizeof(config));
	context_->Unmap(nis_buffer_.Get(), 0);
	ID3D11ShaderResourceView *inputs[3] = {io.input, nis_coef_scale_.Get(), nis_coef_usm_.Get()};
	ID3D11UnorderedAccessView *uav = nis_output_.uav.Get();
	context_->CSSetShader(nis_cs_.Get(), nullptr, 0);
	context_->CSSetShaderResources(0, 3, inputs);
	context_->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
	context_->CSSetSamplers(0, 1, linear_clamp_.GetAddressOf());
	context_->CSSetConstantBuffers(0, 1, nis_buffer_.GetAddressOf());
	context_->Dispatch(((UINT)pass.output.w + nis_block_w_ - 1) / nis_block_w_,
			   ((UINT)pass.output.h + nis_block_h_ - 1) / nis_block_h_, 1);
	ID3D11ShaderResourceView *no_inputs[3] = {};
	ID3D11UnorderedAccessView *no_uav = nullptr;
	context_->CSSetShaderResources(0, 3, no_inputs);
	context_->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
	context_->CSSetShader(nullptr, nullptr, 0);
	// The scaler's result, pixel for pixel, into the output at the pass's viewport.
	ScalingPass copy;
	copy.kind = PassKind::Nearest;
	copy.output = pass.output;
	copy.input = RectF{0.0, 0.0, (double)pass.output.w, (double)pass.output.h};
	copy.readable = Rect{0, 0, pass.output.w, pass.output.h};
	setPassConstants(copy, io.viewport, 0.0f, 0.0f);
	ID3D11ShaderResourceView *result = nis_output_.srv.Get();
	drawPass(nearest_ps_.Get(), &result, 1, io.output, io.viewport);
	return true;
}

bool ScalingChain::buildSgsr(std::string *error)
{
	if (sgsr_ps_)
		return true;
	ResourceInclude include({{"sgsr1_mobile.h", L"YAVCU_SGSR1_MOBILE", "#define EdgeSharpness 2.0",
				  "#define EdgeSharpness sgsr_edge_sharpness"}});
	if (makePixelShader(std::string(kPassPrelude) + kSgsrShader, "Could not compile the SGSR shader", "ps_sgsr", nullptr,
			    &include, &sgsr_ps_, error))
		return true;
	if (error && !include.error().empty())
		*error += " " + include.error();
	return false;
}

bool ScalingChain::runSgsr(const ScalingPass &pass, const PassIo &io, float edge_sharpness)
{
	const float w = (float)io.input_size.w;
	const float h = (float)io.input_size.h;
	const float constants[8] = {1.0f / w, 1.0f / h, w, h, edge_sharpness, 0.0f, 0.0f, 0.0f};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f);
	drawPass(sgsr_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

} // namespace yavcu
