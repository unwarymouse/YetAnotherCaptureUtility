// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/repeat_detector.h"
#include <cstdio>
#include <cstring>
#include "output/shader_compile.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// One group of 8 by 8 threads per block: each thread adds its pixel's brightness difference (0 to 255) to the block's sum;
// the first thread then adds the block to the figures.
const char kRepeatShader[] = R"(
cbuffer RepeatData : register(b0)
{
	uint2 size;     // the pictures' size in pixels
	uint threshold; // a block counts as changed above this sum of brightness differences
	uint unused;
};
Texture2D<float4> current : register(t0);
Texture2D<float4> previous : register(t1);
RWByteAddressBuffer figures : register(u0); // 0: blocks, 4: the largest block figure, 8: blocks above the threshold
groupshared uint g_sum;

uint Brightness(float3 c)
{
	return (uint)(dot(c, float3(0.299, 0.587, 0.114)) * 255.0 + 0.5);
}

[numthreads(8, 8, 1)]
void cs_blockdiff(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
	if (index == 0)
		g_sum = 0;
	GroupMemoryBarrierWithGroupSync();
	uint2 p = group.xy * 8 + local.xy;
	if (p.x < size.x && p.y < size.y) {
		uint a = Brightness(current.Load(int3(p, 0)).rgb);
		uint b = Brightness(previous.Load(int3(p, 0)).rgb);
		InterlockedAdd(g_sum, a > b ? a - b : b - a);
	}
	GroupMemoryBarrierWithGroupSync();
	if (index == 0) {
		uint ignored;
		figures.InterlockedAdd(0, 1u, ignored);
		figures.InterlockedMax(4, g_sum, ignored);
		figures.InterlockedAdd(8, g_sum > threshold ? 1u : 0u, ignored);
	}
}
)";

std::string HrText(const char *what, HRESULT hr)
{
	char text[256];
	std::snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
	return text;
}

} // namespace

void RepeatDetector::start(ID3D11Device *device, ID3D11DeviceContext *context)
{
	if (device_.Get() == device && state_ != kIdle)
		return;
	release();
	device_ = device;
	context_ = context;
	state_ = kCompiling;
	ahead_.submit(0, [this] { build(); });
}

bool RepeatDetector::ready() const
{
	return state_ == kBuilt;
}

std::string RepeatDetector::error() const
{
	return state_ == kFailed ? error_ : std::string();
}

void RepeatDetector::build()
{
	ComPtr<ID3DBlob> blob;
	std::string text;
	if (!CompileShader(kRepeatShader, "cs_blockdiff", "cs_5_0", nullptr, nullptr, "Could not compile the repeat detection shader",
			   &blob, &text)) {
		error_ = text;
		state_ = kFailed;
		return;
	}
	HRESULT hr = device_->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &cs_);
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 16;
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&bd, nullptr, &constants_);
	D3D11_BUFFER_DESC fb = {};
	fb.ByteWidth = 16;
	fb.Usage = D3D11_USAGE_DEFAULT;
	fb.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	fb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&fb, nullptr, &figures_);
	D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.Format = DXGI_FORMAT_R32_TYPELESS;
	uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uav.Buffer.FirstElement = 0;
	uav.Buffer.NumElements = 4;
	uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device_->CreateUnorderedAccessView(figures_.Get(), &uav, &figures_uav_);
	D3D11_BUFFER_DESC sb = {};
	sb.ByteWidth = 16;
	sb.Usage = D3D11_USAGE_STAGING;
	sb.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&sb, nullptr, &staging_);
	for (ComPtr<ID3D11Buffer> &staging : pending_staging_)
		if (SUCCEEDED(hr))
			hr = device_->CreateBuffer(&sb, nullptr, &staging);
	if (FAILED(hr)) {
		error_ = HrText("Could not create the repeat detection's shader or buffers", hr);
		state_ = kFailed;
		return;
	}
	state_ = kBuilt;
}

void RepeatDetector::release()
{
	ahead_.cancelAndWait();
	for (ComPtr<ID3D11Buffer> &staging : pending_staging_)
		staging.Reset();
	pending_first_ = 0;
	pending_count_ = 0;
	staging_.Reset();
	figures_uav_.Reset();
	figures_.Reset();
	constants_.Reset();
	cs_.Reset();
	context_.Reset();
	device_.Reset();
	error_.clear();
	state_ = kIdle;
}

bool RepeatDetector::compare(ID3D11ShaderResourceView *current, ID3D11ShaderResourceView *previous, uint32_t width,
			     uint32_t height, BlockDiffFigures *figures)
{
	if (pending_count_ || !dispatchInto(current, previous, width, height, staging_.Get()))
		return false;
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	const uint32_t *v = static_cast<const uint32_t *>(mapped.pData);
	figures->blocks = v[0];
	figures->largest = v[1];
	figures->changed = v[2];
	context_->Unmap(staging_.Get(), 0);
	return true;
}

bool RepeatDetector::issue(ID3D11ShaderResourceView *current, ID3D11ShaderResourceView *previous, uint32_t width,
			   uint32_t height)
{
	if (pending_count_ >= kMaxPending)
		return false;
	ID3D11Buffer *staging = pending_staging_[(pending_first_ + pending_count_) % kMaxPending].Get();
	if (!dispatchInto(current, previous, width, height, staging))
		return false;
	++pending_count_;
	context_->Flush(); // the graphics card starts on it now, not at the next present
	return true;
}

RepeatDetector::Poll RepeatDetector::poll(BlockDiffFigures *figures, bool wait)
{
	if (!pending_count_)
		return Poll::None;
	ID3D11Buffer *staging = pending_staging_[pending_first_].Get();
	D3D11_MAPPED_SUBRESOURCE mapped;
	const HRESULT hr = context_->Map(staging, 0, D3D11_MAP_READ, wait ? 0 : D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
	if (hr == DXGI_ERROR_WAS_STILL_DRAWING)
		return Poll::Pending;
	pending_first_ = (pending_first_ + 1) % kMaxPending;
	--pending_count_;
	if (FAILED(hr))
		return Poll::Failed;
	const uint32_t *v = static_cast<const uint32_t *>(mapped.pData);
	figures->blocks = v[0];
	figures->largest = v[1];
	figures->changed = v[2];
	context_->Unmap(staging, 0);
	return Poll::Ready;
}

bool RepeatDetector::dispatchInto(ID3D11ShaderResourceView *current, ID3D11ShaderResourceView *previous, uint32_t width,
				  uint32_t height, ID3D11Buffer *staging)
{
	if (!ready() || !current || !previous || !width || !height || !staging)
		return false;
	const uint32_t constants[4] = {width, height, BlockThreshold(kRepeatThresholdLevels), 0};
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
		return false;
	std::memcpy(mapped.pData, constants, sizeof(constants));
	context_->Unmap(constants_.Get(), 0);
	const UINT zero[4] = {0, 0, 0, 0};
	context_->ClearUnorderedAccessViewUint(figures_uav_.Get(), zero);
	ID3D11ShaderResourceView *inputs[2] = {current, previous};
	context_->CSSetShader(cs_.Get(), nullptr, 0);
	context_->CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
	context_->CSSetShaderResources(0, 2, inputs);
	context_->CSSetUnorderedAccessViews(0, 1, figures_uav_.GetAddressOf(), nullptr);
	context_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
	ID3D11ShaderResourceView *no_inputs[2] = {};
	ID3D11UnorderedAccessView *no_uav = nullptr;
	context_->CSSetShaderResources(0, 2, no_inputs);
	context_->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
	context_->CSSetShader(nullptr, nullptr, 0);
	// The next dispatch clears and writes the same buffer: the copy before it takes this one's figures (commands run in order).
	context_->CopyResource(staging, figures_.Get());
	return true;
}

} // namespace yavcu
