// SPDX-License-Identifier: GPL-2.0-or-later
// The program's own frame generator (plan 8), written for this program: no third-party code.
#include "output/frame_generator.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "output/shader_compile.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// The resources and helpers every kernel shares.
const char kGeneratorPrelude[] = R"(
cbuffer GenData : register(b0) // "Pass" is a reserved word of HLSL; this buffer is named for the generator
{
	uint2 size;          // the level's size in pixels (down: the output level's)
	uint2 blocks;        // the level's block grid, 8 by 8 pixels a block
	uint2 coarse_blocks; // refine: the block grid of the next smaller level
	int search;          // search: the full search's range, in pixels of the level
	float lambda;        // the cost of one pixel away from the predicted vector, in units of a block's sum of differences
	float t;             // splat, warp: the moment between A (0) and B (1)
	uint cut_block_sad;  // smooth: a block matches badly above this sum of brightness differences
	float agree;         // warp: two samples agree when red, green and blue differ by at most this in sum (levels of 255)
	uint cut_tenths;     // warp: a scene cut when more than this many tenths of the blocks match badly
	uint2 full_size;     // down: the input level's size; warp: the frame's size
	uint2 full_blocks;   // splat, warp: the frame's block grid
	uint median_keep_margin; // smooth: the median replaces a block's own vector only if its sum of differences is at most this much worse
};
Texture2D<float4> frame_a : register(t0);   // luma: the frame; warp: A
Texture2D<float4> frame_b : register(t1);   // warp: B
Texture2D<float> luma_a : register(t2);     // down: the larger level; search, refine, smooth: A's brightness
Texture2D<float> luma_b : register(t3);     // search, refine, smooth: B's brightness
Texture2D<int4> field_in : register(t4);    // refine: the smaller level's field; smooth: the frame-size field
Texture2D<int4> field_final : register(t5); // splat, warp: the smoothed field (xy: the vector, z: its sum of differences)
Texture2D<uint> keys_t : register(t6);      // warp: where A's blocks are at t (a block key per cell; none: kNoBlock)
Texture2D<uint> keys_b : register(t7);      // warp: where A's blocks are in B
ByteAddressBuffer stats_in : register(t8);  // warp: 0: blocks that match badly, 4: all blocks
RWTexture2D<float> luma_out : register(u0);
RWTexture2D<int4> field_out : register(u1);
RWTexture2D<uint> keys_out : register(u2);
RWByteAddressBuffer stats_out : register(u3);
RWTexture2D<unorm float4> color_out : register(u4);
SamplerState linear_clamp : register(s0);

static const uint kNoBlock = 0xffffffff;

// The sum of the absolute brightness differences between the 8 by 8 block at `origin` of A's level and the block at
// origin + v of B's level. Positions are clamped to the level (a block at the edge repeats its last column or row).
uint BlockSad(int2 origin, int2 v)
{
	int2 last = int2(size) - 1;
	float sum = 0.0;
	[unroll] for (int y = 0; y < 8; ++y) {
		[unroll] for (int x = 0; x < 8; ++x) {
			int2 p = min(origin + int2(x, y), last);
			int2 q = clamp(p + v, int2(0, 0), last);
			sum += abs(luma_a.Load(int3(p, 0)) - luma_b.Load(int3(q, 0)));
		}
	}
	return (uint)(sum + 0.5);
}

// A vector's cost: its sum of differences plus lambda for each pixel it lies away from the predicted vector (the doubled
// vector of the block's parent at the smaller level; zero at the smallest level). Among equal matches the one nearest the
// prediction wins: the flat inside of a moving object keeps the motion its edges show at the smaller levels, and a flat area
// where nothing moves stays still.
float Cost(uint sad, int2 v, int2 predicted)
{
	return (float)sad + lambda * (float)(abs(v.x - predicted.x) + abs(v.y - predicted.y));
}
)";

// The motion field: brightness, the pyramid, the search, the refinement and the smoothing.
const char kMotionKernels[] = R"(
// The brightness of a frame (0 to 255) at its full size.
[numthreads(8, 8, 1)]
void cs_luma(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= size.x || id.y >= size.y)
		return;
	float3 c = frame_a.Load(int3(id.xy, 0)).rgb;
	luma_out[id.xy] = dot(c, float3(0.299, 0.587, 0.114)) * 255.0;
}

// A level half the size of the one before it (full_size): the mean of each 2 by 2 square.
[numthreads(8, 8, 1)]
void cs_down(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= size.x || id.y >= size.y)
		return;
	int2 p = int2(id.xy) * 2;
	int2 last = int2(full_size) - 1;
	float s = luma_a.Load(int3(min(p, last), 0)) + luma_a.Load(int3(min(p + int2(1, 0), last), 0)) +
		  luma_a.Load(int3(min(p + int2(0, 1), last), 0)) + luma_a.Load(int3(min(p + int2(1, 1), last), 0));
	luma_out[id.xy] = s * 0.25;
}

// The smallest level: every vector up to `search` pixels each way is tried for each block (the prediction is zero).
[numthreads(8, 8, 1)]
void cs_search(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 origin = int2(id.xy) * 8;
	int2 best_v = int2(0, 0);
	uint best_sad = BlockSad(origin, best_v);
	float best_cost = Cost(best_sad, best_v, int2(0, 0));
	[loop] for (int dy = -search; dy <= search; ++dy) {
		[loop] for (int dx = -search; dx <= search; ++dx) {
			int2 v = int2(dx, dy);
			uint sad = BlockSad(origin, v);
			float cost = Cost(sad, v, int2(0, 0));
			if (cost < best_cost) {
				best_cost = cost;
				best_sad = sad;
				best_v = v;
			}
		}
	}
	field_out[id.xy] = int4(best_v, (int)best_sad, 0);
}

static const int2 kNeighbours[5] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};

// A larger level: the doubled vectors of the block's parent at the smaller level and of the parent's four neighbours, and
// zero, are tried; the best is then moved by one pixel in each direction where that is better. The parent's doubled vector
// is the prediction.
[numthreads(8, 8, 1)]
void cs_refine(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 origin = int2(id.xy) * 8;
	int2 parent = min(int2(id.xy) / 2, int2(coarse_blocks) - 1);
	int2 predicted = field_in.Load(int3(parent, 0)).xy * 2;
	int2 best_v = int2(0, 0);
	uint best_sad = BlockSad(origin, best_v);
	float best_cost = Cost(best_sad, best_v, predicted);
	[unroll] for (int i = 0; i < 5; ++i) {
		int2 c = clamp(parent + kNeighbours[i], int2(0, 0), int2(coarse_blocks) - 1);
		int2 v = field_in.Load(int3(c, 0)).xy * 2;
		uint sad = BlockSad(origin, v);
		float cost = Cost(sad, v, predicted);
		if (cost < best_cost) {
			best_cost = cost;
			best_sad = sad;
			best_v = v;
		}
	}
	int2 centre = best_v;
	[loop] for (int dy = -1; dy <= 1; ++dy) {
		[loop] for (int dx = -1; dx <= 1; ++dx) {
			if (dx == 0 && dy == 0)
				continue;
			int2 v = centre + int2(dx, dy);
			uint sad = BlockSad(origin, v);
			float cost = Cost(sad, v, predicted);
			if (cost < best_cost) {
				best_cost = cost;
				best_sad = sad;
				best_v = v;
			}
		}
	}
	field_out[id.xy] = int4(best_v, (int)best_sad, 0);
}

// The field at the frame's size, smoothed: each block takes the vector median of its 3 by 3 neighbourhood (the vector whose
// distances to the other eight add up to the least; its own on a tie), which removes stray vectors and keeps edges. The
// median replaces the block's own vector only if its plain sum of differences (no length penalty) for this block is at
// most median_keep_margin worse than the own vector's: a small object of 2 by 2 blocks has a far better own match than the
// median's vector (that of the background around it), while a stray vector in a flat or ambiguous area matches about as
// well as the median and is replaced. The kept vector's sum of differences is the figure stored, and the blocks that match
// badly are counted for the scene-cut rule.
[numthreads(8, 8, 1)]
void cs_smooth(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 v[9];
	[unroll] for (int y = 0; y < 3; ++y) {
		[unroll] for (int x = 0; x < 3; ++x) {
			int2 c = clamp(int2(id.xy) + int2(x - 1, y - 1), int2(0, 0), int2(blocks) - 1);
			v[y * 3 + x] = field_in.Load(int3(c, 0)).xy;
		}
	}
	int best = 4;
	int best_sum = 0x7fffffff;
	[unroll] for (int i = 0; i < 9; ++i) {
		int sum = 0;
		[unroll] for (int j = 0; j < 9; ++j)
			sum += abs(v[i].x - v[j].x) + abs(v[i].y - v[j].y);
		if (sum < best_sum || (sum == best_sum && i == 4)) {
			best_sum = sum;
			best = i;
		}
	}
	int2 chosen = v[4];
	uint sad = BlockSad(int2(id.xy) * 8, chosen);
	if (best != 4 && any(v[best] != v[4])) {
		uint median_sad = BlockSad(int2(id.xy) * 8, v[best]);
		if (median_sad <= sad + median_keep_margin) {
			chosen = v[best];
			sad = median_sad;
		}
	}
	field_out[id.xy] = int4(chosen, (int)sad, 0);
	uint ignored;
	stats_out.InterlockedAdd(0, sad > cut_block_sad ? 1u : 0u, ignored);
	stats_out.InterlockedAdd(4, 1u, ignored);
}
)";

// The frame at t: the splat and the warp.
const char kFrameKernels[] = R"(
// A block key's vector: the smoothed field's vector of the block the key names, and its sum of differences; false for an
// empty cell.
bool KeyVector(uint key, out int2 v, out uint sad)
{
	v = int2(0, 0);
	sad = 0;
	if (key == kNoBlock)
		return false;
	uint index = key & 0xfffffu;
	int2 block = int2(index % full_blocks.x, index / full_blocks.x);
	int4 f = field_final.Load(int3(block, 0));
	v = f.xy;
	sad = (uint)f.z;
	return true;
}

// Where A's blocks are at the moment t (t = 1: where they are in B): each block's centre moves by t of its vector and the
// block claims the cell under it. Of the blocks that claim one cell, the one whose match is best wins (the content that is
// still there in B; a block whose content is being covered matches badly). A key is the block's sum of differences (a
// quarter of it, at most 4095) above its index (20 bits), so the smallest key is the best match.
[numthreads(8, 8, 1)]
void cs_splat(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_final.Load(int3(id.xy, 0));
	float2 centre = float2(id.xy) * 8.0 + 4.0 + t * float2(f.xy);
	int2 cell = int2(floor(centre / 8.0));
	if (cell.x < 0 || cell.y < 0 || cell.x >= (int)full_blocks.x || cell.y >= (int)full_blocks.y)
		return;
	uint key = (min((uint)f.z >> 2, 4095u) << 20) | ((id.y * full_blocks.x + id.x) & 0xfffffu);
	uint ignored;
	InterlockedMin(keys_out[uint2(cell)], key, ignored);
}

// A sample of a frame at a position in pixels (pixel k's centre at k + 0.5): bilinear, clamped at the edges.
float3 SampleAt(Texture2D<float4> tex, float2 p)
{
	return tex.SampleLevel(linear_clamp, p / float2(full_size), 0).rgb;
}

// A's motion at a position of A: the smoothed vector of the block under it.
int2 FieldAt(float2 p)
{
	int2 b = clamp(int2(floor(p / 8.0)), int2(0, 0), int2(full_blocks) - 1);
	return field_final.Load(int3(b, 0)).xy;
}

bool Fits(int2 a, int2 b)
{
	return abs(a.x - b.x) + abs(a.y - b.y) <= 2;
}

// B's side at a position of B: newly visible there (no block of A lands on it), or moved there with v.
bool FitsInB(float2 p, int2 v)
{
	int2 c = clamp(int2(floor(p / 8.0)), int2(0, 0), int2(full_blocks) - 1);
	int2 w;
	uint sad;
	if (!KeyVector(keys_b.Load(int3(c, 0)), w, sad))
		return true;
	return Fits(w, v);
}

static const int2 kCells[5] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};

// The picture at t. On a scene cut, A as it is. Otherwise each pixel tries the vectors of its cell at t and of the four
// cells beside it, and zero: a sample of A moved back by t of the vector and a sample of B moved forward by 1 - t of it. The
// vector whose two samples agree best wins (the first on a tie: the cell's own). Samples that agree are mixed by t. Where
// they do not (something appears or disappears), the sample that agrees with the motion found wins: A's if A's block there
// moves with the vector, B's if B's content there is newly visible or moved there with it; otherwise the nearer frame's.
[numthreads(8, 8, 1)]
void cs_warp(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_size.x || id.y >= full_size.y)
		return;
	uint poor = stats_in.Load(0);
	uint all = max(stats_in.Load(4), 1u);
	if (poor * 10u > all * cut_tenths) {
		color_out[id.xy] = float4(frame_a.Load(int3(id.xy, 0)).rgb, 1.0);
		return;
	}
	float2 centre = float2(id.xy) + 0.5;
	int2 cell = int2(id.xy) / 8;
	float best_error = 1e30;
	int2 best_v = int2(0, 0);
	float3 best_a = float3(0.0, 0.0, 0.0);
	float3 best_b = float3(0.0, 0.0, 0.0);
	[unroll] for (int i = 0; i < 6; ++i) {
		int2 v = int2(0, 0);
		uint sad = 0;
		bool have = true;
		if (i < 5) {
			int2 c = clamp(cell + kCells[i], int2(0, 0), int2(full_blocks) - 1);
			have = KeyVector(keys_t.Load(int3(c, 0)), v, sad);
		}
		if (have) {
			float3 a = SampleAt(frame_a, centre - t * float2(v));
			float3 b = SampleAt(frame_b, centre + (1.0 - t) * float2(v));
			float3 d = abs(a - b);
			float e = d.r + d.g + d.b;
			if (e < best_error) {
				best_error = e;
				best_v = v;
				best_a = a;
				best_b = b;
			}
		}
	}
	float3 colour;
	if (best_error * 255.0 <= agree) {
		colour = lerp(best_a, best_b, t);
	} else {
		bool a_fits = Fits(FieldAt(centre - t * float2(best_v)), best_v);
		bool b_fits = FitsInB(centre + (1.0 - t) * float2(best_v), best_v);
		if (a_fits && !b_fits)
			colour = best_a;
		else if (b_fits && !a_fits)
			colour = best_b;
		else
			colour = t < 0.5 ? best_a : best_b;
	}
	color_out[id.xy] = float4(colour, 1.0);
}
)";

// The text handed to the compiler: the prelude and every kernel.
std::string GeneratorSource()
{
	return std::string(kGeneratorPrelude) + kMotionKernels + kFrameKernels;
}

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

// The shaders' GenData, field for field.
struct FrameGenerator::Constants {
	uint32_t size[2];
	uint32_t blocks[2];
	uint32_t coarse_blocks[2];
	int32_t search;
	float lambda;
	float t;
	uint32_t cut_block_sad;
	float agree;
	uint32_t cut_tenths;
	uint32_t full_size[2];
	uint32_t full_blocks[2];
	uint32_t median_keep_margin;
	uint32_t padding[3]; // a constant buffer is a whole number of 16 byte rows
};

void FrameGenerator::start(ID3D11Device *device, ID3D11DeviceContext *context)
{
	if (device_.Get() == device && state_ != kIdle)
		return;
	release();
	device_ = device;
	context_ = context;
	state_ = kCompiling;
	ahead_.submit(0, [this] { buildShaders(); });
}

bool FrameGenerator::shadersReady() const
{
	return state_ == kBuilt;
}

std::string FrameGenerator::error() const
{
	return state_ == kFailed ? error_ : std::string();
}

bool FrameGenerator::ready() const
{
	return state_ == kBuilt && width_ > 0;
}

void FrameGenerator::buildShaders()
{
	const std::string source = GeneratorSource();
	struct Kernel {
		const char *entry;
		ComPtr<ID3D11ComputeShader> *shader;
	};
	const Kernel kernels[] = {{"cs_luma", &luma_cs_},     {"cs_down", &down_cs_},   {"cs_search", &search_cs_},
				  {"cs_refine", &refine_cs_}, {"cs_smooth", &smooth_cs_}, {"cs_splat", &splat_cs_},
				  {"cs_warp", &warp_cs_}};
	std::string text;
	for (const Kernel &k : kernels) {
		ComPtr<ID3DBlob> blob;
		const std::string what = std::string("Could not compile the frame generator's shader ") + k.entry;
		if (!CompileShader(source, k.entry, "cs_5_0", nullptr, nullptr, what.c_str(), &blob, &text)) {
			error_ = text;
			state_ = kFailed;
			return;
		}
		const HRESULT hr = device_->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
								k.shader->ReleaseAndGetAddressOf());
		if (FAILED(hr)) {
			Fail(&text, "Could not create the frame generator's shader", hr);
			error_ = text;
			state_ = kFailed;
			return;
		}
	}
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 80;
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	HRESULT hr = device_->CreateBuffer(&bd, nullptr, &constants_);
	D3D11_SAMPLER_DESC sd = {};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.MaxLOD = D3D11_FLOAT32_MAX;
	if (SUCCEEDED(hr))
		hr = device_->CreateSamplerState(&sd, &linear_clamp_);
	D3D11_BUFFER_DESC sb = {};
	sb.ByteWidth = 16;
	sb.Usage = D3D11_USAGE_DEFAULT;
	sb.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	sb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&sb, nullptr, &stats_);
	D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Format = DXGI_FORMAT_R32_TYPELESS;
	srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
	srv.BufferEx.FirstElement = 0;
	srv.BufferEx.NumElements = 4;
	srv.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(stats_.Get(), &srv, &stats_srv_);
	D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.Format = DXGI_FORMAT_R32_TYPELESS;
	uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uav.Buffer.FirstElement = 0;
	uav.Buffer.NumElements = 4;
	uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device_->CreateUnorderedAccessView(stats_.Get(), &uav, &stats_uav_);
	if (FAILED(hr)) {
		Fail(&text, "Could not create the frame generator's buffers", hr);
		error_ = text;
		state_ = kFailed;
		return;
	}
	state_ = kBuilt;
}

void FrameGenerator::release()
{
	ahead_.cancelAndWait(); // no job may write what is released below
	for (Texture &t : luma_a_)
		t = Texture{};
	for (Texture &t : luma_b_)
		t = Texture{};
	for (Texture &t : field_)
		t = Texture{};
	field_final_ = Texture{};
	keys_t_ = Texture{};
	keys_b_ = Texture{};
	output_ = Texture{};
	for (Timing &t : timing_)
		t = Timing{};
	timing_made_ = false; // timing_on_ stays: a switch, not an object
	timing_next_ = 0;
	timing_serial_ = time_serial_ = taken_serial_ = 0;
	warp_cs_.Reset();
	splat_cs_.Reset();
	stats_uav_.Reset();
	stats_srv_.Reset();
	stats_.Reset();
	linear_clamp_.Reset();
	constants_.Reset();
	smooth_cs_.Reset();
	refine_cs_.Reset();
	search_cs_.Reset();
	down_cs_.Reset();
	luma_cs_.Reset();
	context_.Reset();
	device_.Reset();
	error_.clear();
	state_ = kIdle;
	width_ = height_ = 0;
	motion_key_ = 0;
}

bool FrameGenerator::makeTexture(Texture *t, uint32_t width, uint32_t height, DXGI_FORMAT format, std::string *error)
{
	*t = Texture{};
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = std::max(width, 1u);
	td.Height = std::max(height, 1u);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = format;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	HRESULT hr = device_->CreateTexture2D(&td, nullptr, &t->texture);
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(t->texture.Get(), nullptr, &t->srv);
	if (SUCCEEDED(hr))
		hr = device_->CreateUnorderedAccessView(t->texture.Get(), nullptr, &t->uav);
	if (FAILED(hr)) {
		*t = Texture{};
		return Fail(error, "Could not create a frame generator texture", hr);
	}
	return true;
}

bool FrameGenerator::resize(uint32_t width, uint32_t height, std::string *error)
{
	if (!device_ || !width || !height) {
		if (error)
			*error = "The frame generator has no device or no frame size.";
		return false;
	}
	if (width_ == width && height_ == height && field_final_.texture)
		return true;
	width_ = height_ = 0;
	motion_key_ = 0;
	uint32_t w = width, h = height;
	for (int k = 0; k < GeneratorSetting::kLevels; ++k) {
		sizes_[(size_t)k] = Extent{w, h};
		blocks_[(size_t)k] = Extent{(w + 7) / 8, (h + 7) / 8};
		if (!makeTexture(&luma_a_[(size_t)k], w, h, DXGI_FORMAT_R32_FLOAT, error) ||
		    !makeTexture(&luma_b_[(size_t)k], w, h, DXGI_FORMAT_R32_FLOAT, error) ||
		    !makeTexture(&field_[(size_t)k], blocks_[(size_t)k].w, blocks_[(size_t)k].h, DXGI_FORMAT_R32G32B32A32_SINT, error))
			return false;
		w = (w + 1) / 2;
		h = (h + 1) / 2;
	}
	if (!makeTexture(&field_final_, blocks_[0].w, blocks_[0].h, DXGI_FORMAT_R32G32B32A32_SINT, error))
		return false;
	if (!makeTexture(&keys_t_, blocks_[0].w, blocks_[0].h, DXGI_FORMAT_R32_UINT, error) ||
	    !makeTexture(&keys_b_, blocks_[0].w, blocks_[0].h, DXGI_FORMAT_R32_UINT, error) ||
	    !makeTexture(&output_, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, error))
		return false;
	width_ = width;
	height_ = height;
	return true;
}

FrameGenerator::Constants FrameGenerator::levelConstants(int level) const
{
	static_assert(sizeof(Constants) == 80, "the shaders' GenData is 80 bytes");
	Constants c = {};
	const size_t k = (size_t)level;
	c.size[0] = sizes_[k].w;
	c.size[1] = sizes_[k].h;
	c.blocks[0] = blocks_[k].w;
	c.blocks[1] = blocks_[k].h;
	if (level + 1 < GeneratorSetting::kLevels) {
		c.coarse_blocks[0] = blocks_[k + 1].w;
		c.coarse_blocks[1] = blocks_[k + 1].h;
	}
	c.search = GeneratorSetting::kSearch;
	c.lambda = GeneratorSetting::kLambda;
	c.t = 0.0f;
	c.cut_block_sad = GeneratorSetting::kCutBlockSad;
	c.agree = GeneratorSetting::kAgreeLevels;
	c.cut_tenths = GeneratorSetting::kCutTenths;
	c.full_size[0] = width_;
	c.full_size[1] = height_;
	c.full_blocks[0] = blocks_[0].w;
	c.full_blocks[1] = blocks_[0].h;
	c.median_keep_margin = GeneratorSetting::kMedianKeepMargin;
	return c;
}

void FrameGenerator::dispatch(ID3D11ComputeShader *shader, const Constants &constants, const Bind &bind, uint32_t width,
			      uint32_t height)
{
	D3D11_MAPPED_SUBRESOURCE mapped;
	// A failed Map on a dynamic buffer means the device is lost: the dispatch goes ahead with the old contents and the next
	// Present reports the failure.
	if (SUCCEEDED(context_->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		std::memcpy(mapped.pData, &constants, sizeof(constants));
		context_->Unmap(constants_.Get(), 0);
	}
	context_->CSSetShader(shader, nullptr, 0);
	context_->CSSetConstantBuffers(0, 1, constants_.GetAddressOf());
	context_->CSSetSamplers(0, 1, linear_clamp_.GetAddressOf());
	context_->CSSetShaderResources(0, 9, bind.srv);
	context_->CSSetUnorderedAccessViews(0, 5, bind.uav, nullptr);
	context_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
	ID3D11ShaderResourceView *no_srv[9] = {};
	ID3D11UnorderedAccessView *no_uav[5] = {};
	context_->CSSetShaderResources(0, 9, no_srv);
	context_->CSSetUnorderedAccessViews(0, 5, no_uav, nullptr);
	context_->CSSetShader(nullptr, nullptr, 0);
}

bool FrameGenerator::computeMotion(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key)
{
	if (!ready() || !a || !b)
		return false;
	if (pair_key != 0 && pair_key == motion_key_)
		return true; // one field per pair
	// The brightness pyramids of A and B.
	ID3D11ShaderResourceView *frames[2] = {a, b};
	for (int f = 0; f < 2; ++f) {
		std::array<Texture, GeneratorSetting::kLevels> &luma = f == 0 ? luma_a_ : luma_b_;
		Bind bind;
		bind.srv[0] = frames[f];
		bind.uav[0] = luma[0].uav.Get();
		dispatch(luma_cs_.Get(), levelConstants(0), bind, sizes_[0].w, sizes_[0].h);
		for (int k = 1; k < GeneratorSetting::kLevels; ++k) {
			Constants c = levelConstants(k);
			c.full_size[0] = sizes_[(size_t)k - 1].w;
			c.full_size[1] = sizes_[(size_t)k - 1].h;
			Bind down;
			down.srv[2] = luma[(size_t)k - 1].srv.Get();
			down.uav[0] = luma[(size_t)k].uav.Get();
			dispatch(down_cs_.Get(), c, down, sizes_[(size_t)k].w, sizes_[(size_t)k].h);
		}
	}
	// The full search at the smallest level.
	const int top = GeneratorSetting::kLevels - 1;
	{
		Bind bind;
		bind.srv[2] = luma_a_[(size_t)top].srv.Get();
		bind.srv[3] = luma_b_[(size_t)top].srv.Get();
		bind.uav[1] = field_[(size_t)top].uav.Get();
		dispatch(search_cs_.Get(), levelConstants(top), bind, blocks_[(size_t)top].w, blocks_[(size_t)top].h);
	}
	// Refined at each larger level.
	for (int k = top - 1; k >= 0; --k) {
		Bind bind;
		bind.srv[2] = luma_a_[(size_t)k].srv.Get();
		bind.srv[3] = luma_b_[(size_t)k].srv.Get();
		bind.srv[4] = field_[(size_t)k + 1].srv.Get();
		bind.uav[1] = field_[(size_t)k].uav.Get();
		dispatch(refine_cs_.Get(), levelConstants(k), bind, blocks_[(size_t)k].w, blocks_[(size_t)k].h);
	}
	// Smoothed at the frame's size; the blocks that match badly are counted.
	const UINT zero[4] = {0, 0, 0, 0};
	context_->ClearUnorderedAccessViewUint(stats_uav_.Get(), zero);
	{
		Bind bind;
		bind.srv[2] = luma_a_[0].srv.Get();
		bind.srv[3] = luma_b_[0].srv.Get();
		bind.srv[4] = field_[0].srv.Get();
		bind.uav[1] = field_final_.uav.Get();
		bind.uav[3] = stats_uav_.Get();
		dispatch(smooth_cs_.Get(), levelConstants(0), bind, blocks_[0].w, blocks_[0].h);
	}
	// Where A's blocks are in B (the field at t = 1), for the frames' choice where samples disagree.
	splatInto(keys_b_, 1.0f);
	motion_key_ = pair_key;
	return true;
}

bool FrameGenerator::readMotion(std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h)
{
	if (!ready())
		return false;
	D3D11_TEXTURE2D_DESC td = {};
	field_final_.texture->GetDesc(&td);
	td.BindFlags = 0;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging)))
		return false;
	context_->CopyResource(staging.Get(), field_final_.texture.Get());
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	field->resize((size_t)td.Width * td.Height);
	for (UINT y = 0; y < td.Height; ++y) {
		const int32_t *row =
			reinterpret_cast<const int32_t *>(static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y);
		for (UINT x = 0; x < td.Width; ++x) {
			MotionVector &v = (*field)[(size_t)y * td.Width + x];
			v.x = row[(size_t)x * 4 + 0];
			v.y = row[(size_t)x * 4 + 1];
			v.sad = (uint32_t)row[(size_t)x * 4 + 2];
		}
	}
	context_->Unmap(staging.Get(), 0);
	*blocks_w = td.Width;
	*blocks_h = td.Height;
	return true;
}

bool FrameGenerator::readCutFigures(uint32_t *poor, uint32_t *blocks)
{
	if (!ready())
		return false;
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 16;
	bd.Usage = D3D11_USAGE_STAGING;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Buffer> staging;
	if (FAILED(device_->CreateBuffer(&bd, nullptr, &staging)))
		return false;
	context_->CopyResource(staging.Get(), stats_.Get());
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	const uint32_t *v = static_cast<const uint32_t *>(mapped.pData);
	*poor = v[0];
	*blocks = v[1];
	context_->Unmap(staging.Get(), 0);
	return true;
}

void FrameGenerator::splatInto(const Texture &keys, float t)
{
	const UINT none[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
	context_->ClearUnorderedAccessViewUint(keys.uav.Get(), none);
	Constants c = levelConstants(0);
	c.t = t;
	Bind bind;
	bind.srv[5] = field_final_.srv.Get();
	bind.uav[2] = keys.uav.Get();
	dispatch(splat_cs_.Get(), c, bind, blocks_[0].w, blocks_[0].h);
}

bool FrameGenerator::makeFrame(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key, float t)
{
	if (!ready() || !a || !b)
		return false;
	Timing *timing = beginTiming();
	const bool ok = computeMotion(a, b, pair_key);
	if (ok) {
		splatInto(keys_t_, t);
		Constants c = levelConstants(0);
		c.t = t;
		Bind bind;
		bind.srv[0] = a;
		bind.srv[1] = b;
		bind.srv[5] = field_final_.srv.Get();
		bind.srv[6] = keys_t_.srv.Get();
		bind.srv[7] = keys_b_.srv.Get();
		bind.srv[8] = stats_srv_.Get();
		bind.uav[4] = output_.uav.Get();
		dispatch(warp_cs_.Get(), c, bind, width_, height_);
	}
	endTiming(timing);
	return ok;
}

void FrameGenerator::setTiming(bool on)
{
	if (on == timing_on_)
		return;
	timing_on_ = on;
	for (Timing &t : timing_)
		t.pending = false; // what was measured before the switch belongs to older frames
}

FrameGenerator::Timing *FrameGenerator::beginTiming()
{
	if (!timing_on_ || !device_)
		return nullptr;
	if (!timing_made_) {
		// Optional: a slot whose queries cannot be made is never used.
		timing_made_ = true;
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
	pollTiming();
	Timing &t = timing_[timing_next_ % timing_.size()];
	if (!t.disjoint || t.pending)
		return nullptr; // its result has not come back yet: this frame is not timed
	++timing_next_;
	t.serial = ++timing_serial_;
	context_->Begin(t.disjoint.Get());
	context_->End(t.begin.Get());
	return &t;
}

void FrameGenerator::endTiming(Timing *t)
{
	if (!t)
		return;
	context_->End(t->end.Get());
	context_->End(t->disjoint.Get());
	t->pending = true;
}

void FrameGenerator::pollTiming()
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
		time_ms_ = (double)(end - begin) * 1000.0 / (double)disjoint.Frequency;
	}
}

bool FrameGenerator::takeGpuTime(double *ms)
{
	if (!timing_on_ || !context_)
		return false;
	pollTiming();
	if (time_serial_ <= taken_serial_)
		return false;
	taken_serial_ = time_serial_;
	*ms = time_ms_;
	return true;
}

} // namespace yavcu
