// SPDX-License-Identifier: GPL-2.0-or-later
// The program's own frame generator (plan 8), written for this program: no third-party code.
#include "output/frame_generator.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include "output/compile_ahead.h"
#include "output/frame_generator_hlsl.h"
#include "output/shader_cache.h"
#include "output/shader_compile.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

namespace {

// The stats buffer: 32-bit counts at these byte offsets (the shaders use the same numbers).
constexpr uint32_t kStatsPoor = 0;         // forward, the frame's size (counted by the check's answer, with the pair's
					   // noise): the blocks that match badly, then all blocks (4)
constexpr uint32_t kStatsBackPoor = 8;     // backward: the same (12)
constexpr uint32_t kStatsCut = 16;         // forward, the smallest level (the scene-cut rule): the same (20)
constexpr uint32_t kStatsBackCut = 24;     // backward, the smallest level: the same (28)
constexpr uint32_t kStatsChecked = 32;     // forward: the blocks the backward field does not answer after the repair, then
					   // those filled (36) and those repaired (40)
constexpr uint32_t kStatsBackChecked = 44; // backward: the same (48, 52)
constexpr uint32_t kStatsNoise = 56;       // the pair's noise cost (cs_noise_pick)
constexpr uint32_t kStatsWords = 16;       // 64 bytes
constexpr uint32_t kNoCount = 0xffffffffu; // a smoothing whose level is not counted (the shaders' kNoCount)
constexpr uint32_t kNoiseWords = 32 + 32 * 128; // the noise measurement's histograms (the shaders' kNoiseWords)
constexpr uint32_t kRepairCandidates = 18; // the vectors the check's repair tries for a block (cs_repair)
constexpr uint32_t kCandidateVectors = 9;  // the vectors cs_layers offers a pixel (the shaders' kCandidateVectors)
constexpr uint32_t kAlternates = kCandidateVectors + 1; // alternate entries a block (cs_layers; the shaders' kAlternates)
// cs_layers' group of 64 threads: thread i below kCandidateVectors * 4 takes one candidate's quarter, and thread 63 takes the
// fill vector, so the quarters must leave thread 63 idle (the shaders' kCandidateVectors is this one).
static_assert(kCandidateVectors * 4 < 64, "cs_layers' thread 63 must be left idle by the candidates' quarters");
static_assert(kStatsNoise + 4 <= kStatsWords * 4, "the stats hold the noise cost");

// The warp ranks a covered or uncovered sample as (kSameMotion + 1) times its class (0 to 2) plus a distance of at most
// kSameMotion, below its "none" mark of 1000.
static_assert(GeneratorSetting::kSameMotion >= 0 && 3 * GeneratorSetting::kSameMotion + 2 < 1000,
	      "the warp's ranks stay below its none mark");
static_assert(GeneratorSetting::kFillWindow % 2 == 1, "a fill window is centred on its block");

bool Fail(std::string *error, const char *what, HRESULT hr)
{
	if (error) {
		char text[256];
		std::snprintf(text, sizeof(text), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = text;
	}
	return false;
}

// The kernels in the order a build makes them (the members adopt() fills follow it). At namespace scope, made before the
// program's shared compile worker, so that it outlives a job still running at the program's end.
constexpr const char *kKernelTable[] = {"cs_luma", "cs_down", "cs_search", "cs_refine", "cs_smooth", "cs_noise_vote",
					"cs_noise_pick", "cs_repair", "cs_answer", "cs_fill", "cs_layers", "cs_layer_check",
					"cs_splat", "cs_warp"};
const std::vector<const char *> kKernelNames(std::begin(kKernelTable), std::end(kKernelTable));

// The warm job's key on the shared worker: one warm job at a time.
constexpr int kWarmKey = 0;

// Every build its own key (from 1), so that a new build queues behind an abandoned one instead of being dropped as a
// duplicate of it.
int NextBuildKey()
{
	static std::atomic<int> next{0};
	return ++next;
}

} // namespace

const std::vector<const char *> &GeneratorKernelNames()
{
	return kKernelNames;
}

void WarmGeneratorShaders()
{
	SharedCompileWorker().submit(kWarmKey, [] {
		// Below normal for this job only: the worker's later jobs (a generator's build) run at the priority it had.
		const int old = GetThreadPriority(GetCurrentThread());
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
		// With a warm cache each kernel is a file read. A failure is not told here: the build that needs the kernel tells it.
		const std::string source = GeneratorSource();
		for (const char *entry : GeneratorKernelNames()) {
			if (SharedCompileWorker().stopping())
				break; // the program ends: it waits only for the kernel that was being compiled
			ComPtr<ID3DBlob> blob;
			std::string text;
			CompileShader(source, entry, "cs_5_0", nullptr, nullptr, "Could not warm the frame generator's shader", &blob,
				      &text);
		}
		SetThreadPriority(GetCurrentThread(), old);
	});
}

bool GeneratorWarmIdleForCheck(uint32_t timeout_ms)
{
	return SharedCompileWorker().waitIdle(timeout_ms);
}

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
	uint32_t stats_offset;
	float poor_fraction;
	uint32_t poor_floor;
	int32_t same_motion;
	int32_t fill_window;
	int32_t fill_stride;
	uint32_t occluded_neighbours;
	float part_fraction;
	float agree_well;
	float agree_noise;
	float noise_factor;
	float exact_fraction;
	uint32_t repair_candidates;
	uint32_t layer_candidates;
	float window_factor;
	float temporal_scale;
	uint32_t noise_least_variation;
	float flat_share;
	uint32_t half_pixel;    // layers: 1 tries the nine half-pixel offsets of a pixel's window, 0 the plain one (Performance Mode)
	uint32_t refine_expand; // refine: 1 takes the parent's doubled vector as it is (a level below the flow scale's), 0 refines
	uint32_t row_end[3];    // not in GenData: the buffer is a whole number of 16 byte rows
};

void FrameGenerator::start(ID3D11Device *device, ID3D11DeviceContext *context)
{
	if (build_ && device_.Get() == device)
		return;
	release();
	device_ = device;
	context_ = context;
	build_ = std::make_shared<Build>();
	build_->device = device;
	SharedCompileWorker().submit(NextBuildKey(), [b = build_] { RunBuild(b); });
}

bool FrameGenerator::shadersReady() const
{
	return build_ && build_->state == kBuilt;
}

std::string FrameGenerator::error() const
{
	return build_ && build_->state == kFailed ? build_->error : std::string();
}

bool FrameGenerator::ready() const
{
	return shadersReady() && width_ > 0;
}

void FrameGenerator::adopt()
{
	if (adopted_ || !shadersReady())
		return;
	// The worker stored kBuilt after everything below: these objects are complete, and the worker no longer writes them.
	const Build &b = *build_;
	ComPtr<ID3D11ComputeShader> *const kernels[] = {&luma_cs_, &down_cs_, &search_cs_, &refine_cs_, &smooth_cs_,
							&noise_vote_cs_, &noise_pick_cs_, &repair_cs_, &answer_cs_, &fill_cs_,
							&layers_cs_, &layer_check_cs_, &splat_cs_, &warp_cs_}; // GeneratorKernelNames() order
	static_assert(sizeof(kernels) / sizeof(kernels[0]) == kKernelCount, "one member per kernel");
	for (size_t i = 0; i < kKernelCount; ++i)
		*kernels[i] = b.shaders[i];
	constants_ = b.constants;
	linear_clamp_ = b.linear_clamp;
	stats_ = b.stats;
	stats_srv_ = b.stats_srv;
	stats_uav_ = b.stats_uav;
	noise_bins_ = b.noise_bins;
	noise_bins_uav_ = b.noise_bins_uav;
	adopted_ = true;
}

bool FrameGenerator::usable()
{
	adopt();
	return adopted_ && width_ > 0;
}

void FrameGenerator::RunBuild(const std::shared_ptr<Build> &build)
{
	ID3D11Device *const device = build->device.Get();
	const std::string source = GeneratorSource();
	std::string text;
	static_assert(std::size(kKernelTable) == kKernelCount, "one name per kernel");
	const std::vector<const char *> &names = GeneratorKernelNames();
	for (size_t i = 0; i < kKernelCount; ++i) {
		// The program ends: it waits only for the kernel that was being compiled. The build stays kCompiling and is never
		// adopted.
		if (SharedCompileWorker().stopping())
			return;
		// The generator let this build go (the job's own copy is the only owner) and the cache is off: nobody adopts the
		// shaders and nothing is saved, so the rest of the compile is wasted and would only delay the next build. With the
		// cache on, an abandoned build goes on so that its bytecode is saved.
		if (build.use_count() == 1 && ShaderCacheFolder().empty())
			return;
		ComPtr<ID3DBlob> blob;
		const std::string what = std::string("Could not compile the frame generator's shader ") + names[i];
		if (!CompileShader(source, names[i], "cs_5_0", nullptr, nullptr, what.c_str(), &blob, &text)) {
			build->error = text;
			build->state = kFailed;
			return;
		}
		const HRESULT hr = device->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
							       build->shaders[i].ReleaseAndGetAddressOf());
		if (FAILED(hr)) {
			Fail(&text, "Could not create the frame generator's shader", hr);
			build->error = text;
			build->state = kFailed;
			return;
		}
	}
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = (UINT)sizeof(Constants);
	bd.Usage = D3D11_USAGE_DYNAMIC;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	HRESULT hr = device->CreateBuffer(&bd, nullptr, &build->constants);
	D3D11_SAMPLER_DESC sd = {};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.MaxLOD = D3D11_FLOAT32_MAX;
	if (SUCCEEDED(hr))
		hr = device->CreateSamplerState(&sd, &build->linear_clamp);
	D3D11_BUFFER_DESC sb = {};
	sb.ByteWidth = kStatsWords * 4;
	sb.Usage = D3D11_USAGE_DEFAULT;
	sb.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	sb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
	if (SUCCEEDED(hr))
		hr = device->CreateBuffer(&sb, nullptr, &build->stats);
	D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Format = DXGI_FORMAT_R32_TYPELESS;
	srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
	srv.BufferEx.FirstElement = 0;
	srv.BufferEx.NumElements = kStatsWords;
	srv.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device->CreateShaderResourceView(build->stats.Get(), &srv, &build->stats_srv);
	D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.Format = DXGI_FORMAT_R32_TYPELESS;
	uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uav.Buffer.FirstElement = 0;
	uav.Buffer.NumElements = kStatsWords;
	uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device->CreateUnorderedAccessView(build->stats.Get(), &uav, &build->stats_uav);
	D3D11_BUFFER_DESC nb = sb;
	nb.ByteWidth = kNoiseWords * 4;
	nb.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	if (SUCCEEDED(hr))
		hr = device->CreateBuffer(&nb, nullptr, &build->noise_bins);
	uav.Buffer.NumElements = kNoiseWords;
	if (SUCCEEDED(hr))
		hr = device->CreateUnorderedAccessView(build->noise_bins.Get(), &uav, &build->noise_bins_uav);
	if (FAILED(hr)) {
		Fail(&text, "Could not create the frame generator's buffers", hr);
		build->error = text;
		build->state = kFailed;
		return;
	}
	build->state = kBuilt; // last: the generator reads the objects once it sees this
}

void FrameGenerator::release()
{
	// A build still running keeps its own reference: it finishes on the worker, saves its bytecode to the cache, and what it
	// made is released with it there. Nothing here waits for it.
	build_.reset();
	adopted_ = false;
	for (Texture &t : luma_a_)
		t = Texture{};
	for (Texture &t : luma_b_)
		t = Texture{};
	for (Levels *levels : {&field_, &field_smoothed_, &field_back_, &field_back_smoothed_, &field_scratch_})
		for (Texture &t : *levels)
			t = Texture{};
	for (Texture *texture : {&field_repaired_, &field_back_repaired_, &field_checked_, &field_back_checked_, &field_final_,
				 &field_back_final_, &layers_matched_, &layers_back_matched_, &layers_, &layers_back_, &alternates_,
				 &alternates_back_, &keys_t_, &keys_back_t_, &output_})
		*texture = Texture{};
	for (Timing &t : timing_)
		t = Timing{};
	timing_made_ = false; // timing_on_ stays: a switch, not an object
	timing_next_ = 0;
	timing_serial_ = time_serial_ = taken_serial_ = 0;
	warp_cs_.Reset();
	splat_cs_.Reset();
	layer_check_cs_.Reset();
	layers_cs_.Reset();
	fill_cs_.Reset();
	answer_cs_.Reset();
	repair_cs_.Reset();
	noise_pick_cs_.Reset();
	noise_vote_cs_.Reset();
	noise_bins_uav_.Reset();
	noise_bins_.Reset();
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
	width_ = height_ = 0;
	motion_key_ = 0;
	forgetPair();
}

void FrameGenerator::forgetPair()
{
	previous_b_.Reset();
	previous_key_ = 0;
}

void FrameGenerator::setQuality(const GeneratorQuality &quality)
{
	if (quality == quality_)
		return;
	quality_ = quality;
	small_level_passes_ =
		quality.performance ? GeneratorSetting::kPerformanceSmallLevelPasses : GeneratorSetting::kSmallLevelPasses;
	motion_key_ = 0; // the cached fields were made with the old setting
	forgetPair();    // and the next pair takes no prediction from them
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
	adopt();
	if (!device_ || !width || !height) {
		if (error)
			*error = "The frame generator has no device or no frame size.";
		return false;
	}
	if (width_ == width && height_ == height && field_final_.texture)
		return true;
	width_ = height_ = 0;
	motion_key_ = 0;
	forgetPair(); // the fields are made again: no pair before the next one
	uint32_t w = width, h = height;
	for (int k = 0; k < GeneratorSetting::kLevels; ++k) {
		sizes_[(size_t)k] = Extent{w, h};
		blocks_[(size_t)k] = Extent{(w + 7) / 8, (h + 7) / 8};
		const Extent b = blocks_[(size_t)k];
		if (!makeTexture(&luma_a_[(size_t)k], w, h, DXGI_FORMAT_R32_FLOAT, error) ||
		    !makeTexture(&luma_b_[(size_t)k], w, h, DXGI_FORMAT_R32_FLOAT, error))
			return false;
		for (Levels *levels : {&field_, &field_smoothed_, &field_back_, &field_back_smoothed_, &field_scratch_})
			if (!makeTexture(&(*levels)[(size_t)k], b.w, b.h, DXGI_FORMAT_R32G32B32A32_SINT, error))
				return false;
		w = (w + 1) / 2;
		h = (h + 1) / 2;
	}
	const Extent b = blocks_[0];
	for (Texture *field : {&field_repaired_, &field_back_repaired_, &field_checked_, &field_back_checked_, &field_final_,
			       &field_back_final_})
		if (!makeTexture(field, b.w, b.h, DXGI_FORMAT_R32G32B32A32_SINT, error))
			return false;
	if (!makeTexture(&layers_matched_, width, height, DXGI_FORMAT_R8_UINT, error) ||
	    !makeTexture(&layers_back_matched_, width, height, DXGI_FORMAT_R8_UINT, error) ||
	    !makeTexture(&layers_, width, height, DXGI_FORMAT_R8_UINT, error) ||
	    !makeTexture(&layers_back_, width, height, DXGI_FORMAT_R8_UINT, error) ||
	    !makeTexture(&alternates_, b.w * kAlternates, b.h, DXGI_FORMAT_R32G32B32A32_SINT, error) ||
	    !makeTexture(&alternates_back_, b.w * kAlternates, b.h, DXGI_FORMAT_R32G32B32A32_SINT, error) ||
	    !makeTexture(&keys_t_, b.w, b.h, DXGI_FORMAT_R32_UINT, error) ||
	    !makeTexture(&keys_back_t_, b.w, b.h, DXGI_FORMAT_R32_UINT, error) ||
	    !makeTexture(&output_, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, error))
		return false;
	width_ = width;
	height_ = height;
	return true;
}

FrameGenerator::Constants FrameGenerator::levelConstants(int level) const
{
	static_assert(sizeof(Constants) == 160, "the shaders' GenData is 148 bytes, in 10 rows of 16");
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
	c.stats_offset = kStatsPoor;
	c.poor_fraction = GeneratorSetting::kPoorFraction;
	c.poor_floor = GeneratorSetting::kPoorFloor;
	c.same_motion = GeneratorSetting::kSameMotion;
	c.fill_window = GeneratorSetting::kFillWindow;
	c.fill_stride = GeneratorSetting::kFillStride;
	c.occluded_neighbours = GeneratorSetting::kOccludedNeighbours;
	c.part_fraction = GeneratorSetting::kPartFraction;
	c.agree_well = GeneratorSetting::kAgreeWellLevels;
	c.agree_noise = GeneratorSetting::kAgreeNoise;
	c.noise_factor = GeneratorSetting::kNoiseFactor;
	c.exact_fraction = GeneratorSetting::kExactFraction;
	c.repair_candidates = kRepairCandidates;
	c.layer_candidates = kCandidateVectors;
	c.window_factor = GeneratorSetting::kWindowFactor;
	c.temporal_scale = 0.0f; // the search's own (computeMotion)
	c.noise_least_variation = GeneratorSetting::kNoiseLeastVariation;
	c.flat_share = GeneratorSetting::kFlatShare;
	c.half_pixel = quality_.performance ? 0u : 1u;
	c.refine_expand = 0u;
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
	context_->CSSetShaderResources(0, kShaderInputs, bind.srv);
	context_->CSSetUnorderedAccessViews(0, kShaderOutputs, bind.uav, nullptr);
	context_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
	ID3D11ShaderResourceView *no_srv[kShaderInputs] = {};
	ID3D11UnorderedAccessView *no_uav[kShaderOutputs] = {};
	context_->CSSetShaderResources(0, kShaderInputs, no_srv);
	context_->CSSetUnorderedAccessViews(0, kShaderOutputs, no_uav, nullptr);
	context_->CSSetShader(nullptr, nullptr, 0);
}

bool FrameGenerator::computeMotion(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key)
{
	if (!usable() || !a || !b)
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
	// The full search at the smallest level of the forward field (A's blocks, A to B) and of the backward field (B's blocks,
	// B to A), with the temporal prediction when this pair starts at the frame the previous pair ended at: the previous pair's
	// finished fields and counts (whether it was a scene cut) are still there, so the searches run before the stats are cleared.
	// Keys name the frames (PairKey), so that a slot's view refilled with another frame is not taken for the last B.
	const bool same_frame = pair_key == 0 || previous_key_ == 0 || (pair_key >> 32) == (previous_key_ & 0xffffffffull);
	const bool follows = previous_b_ && previous_b_.Get() == a && same_frame;
	searchField(luma_a_, luma_b_, field_, field_final_, follows);
	searchField(luma_b_, luma_a_, field_back_, field_back_final_, follows);
	previous_b_ = b;
	previous_key_ = pair_key;
	const UINT zero[4] = {0, 0, 0, 0};
	context_->ClearUnorderedAccessViewUint(stats_uav_.Get(), zero);
	// Both fields smoothed and refined to the frame's size, with the same kernels.
	motionField(luma_a_, luma_b_, field_, field_smoothed_, kStatsCut);
	motionField(luma_b_, luma_a_, field_back_, field_back_smoothed_, kStatsBackCut);
	measureNoise();
	// The forward-backward check (with the pair's noise): the repair of the forward field against the backward one, then of
	// the backward field against the repaired forward one (whose far vectors of still background are gone by then); the
	// answer of each repaired field against the other (which counts the frame-size blocks that match badly); then the fill of
	// each field's blocks with no true match (from its own checked field).
	const Texture &forward = field_smoothed_[0];
	const Texture &backward = field_back_smoothed_[0];
	checkField(repair_cs_.Get(), luma_a_[0], luma_b_[0], forward, backward, field_repaired_, kStatsChecked);
	checkField(repair_cs_.Get(), luma_b_[0], luma_a_[0], backward, field_repaired_, field_back_repaired_, kStatsBackChecked);
	checkField(answer_cs_.Get(), luma_a_[0], luma_b_[0], field_repaired_, field_back_repaired_, field_checked_, kStatsChecked);
	checkField(answer_cs_.Get(), luma_b_[0], luma_a_[0], field_back_repaired_, field_repaired_, field_back_checked_,
		   kStatsBackChecked);
	checkField(fill_cs_.Get(), luma_a_[0], luma_b_[0], field_checked_, field_back_checked_, field_final_, kStatsChecked);
	checkField(fill_cs_.Get(), luma_b_[0], luma_a_[0], field_back_checked_, field_checked_, field_back_final_, kStatsBackChecked);
	// The layer of each pixel of A in the forward field and of B in the backward field (the blocks that straddle two motions),
	// then their forward-backward check.
	layerField(luma_a_[0], luma_b_[0], field_final_, layers_matched_, alternates_);
	layerField(luma_b_[0], luma_a_[0], field_back_final_, layers_back_matched_, alternates_back_);
	checkLayers(layers_matched_, alternates_, field_back_final_, layers_back_matched_, alternates_back_, layers_);
	checkLayers(layers_back_matched_, alternates_back_, field_final_, layers_matched_, alternates_, layers_back_);
	motion_key_ = pair_key;
	return true;
}

void FrameGenerator::searchField(const Levels &from, const Levels &to, const Levels &matched, const Texture &previous,
				 bool follows)
{
	const size_t top = GeneratorSetting::kLevels - 1;
	Constants c = levelConstants((int)top);
	// The previous pair's vectors are in pixels of the frame; the smallest level's are 2^(levels - 1) times smaller.
	c.temporal_scale = follows ? 1.0f / (float)(1 << (GeneratorSetting::kLevels - 1)) : 0.0f;
	Bind bind;
	bind.srv[2] = from[top].srv.Get();
	bind.srv[3] = to[top].srv.Get();
	bind.srv[5] = previous.srv.Get();
	bind.srv[8] = stats_srv_.Get();
	bind.uav[1] = matched[top].uav.Get();
	dispatch(search_cs_.Get(), c, bind, blocks_[top].w, blocks_[top].h);
}

void FrameGenerator::motionField(const Levels &from, const Levels &to, const Levels &matched, const Levels &smoothed,
				 uint32_t cut_offset)
{
	// The smallest level's matched field (searchField), smoothed.
	const size_t top = GeneratorSetting::kLevels - 1;
	// Flow Scale (plan 20): the search stops at this level; each level below it is the expansion of the one above (cs_refine
	// with refine_expand: the parent's doubled vector as it is, with this level's mean-removed sum and brightness change).
	// The smallest level is searched and smoothed whatever the flow scale (the scene-cut rule's counts are unchanged), and
	// the frame's size is always smoothed once, so its fields and all that follows them keep their meaning.
	const size_t stop = (size_t)FlowScaleStopLevel(quality_.flow_scale);
	// Each level is smoothed into `smoothed`: the frame-size level once (its blocks that match badly are counted later, by
	// the check's answer, once the pair's noise is known), the smaller levels small_level_passes_ times (kSmallLevelPasses,
	// or kPerformanceSmallLevelPasses in Performance Mode; through the scratch field, the last pass into `smoothed`; at the
	// smallest level the last pass counts the scene-cut rule's figures at cut_offset).
	// In Performance Mode the level-3 scene-cut counts come from a field smoothed once instead of twice (a slight change to
	// the cut judgement, part of the design).
	const int passes = small_level_passes_;
	auto smooth = [&](size_t k) {
		if (k == 0) {
			smoothLevel(0, from[0], to[0], matched[0], smoothed[0], kNoCount);
			return;
		}
		const Texture *source = &matched[k];
		for (int pass = 0; pass < passes; ++pass) {
			const bool last = pass == passes - 1;
			const Texture *target = (passes - 1 - pass) % 2 == 0 ? &smoothed[k] : &field_scratch_[k];
			smoothLevel((int)k, from[k], to[k], *source, *target, last && k == top ? cut_offset : kNoCount);
			source = target;
		}
	};
	smooth(top);
	// Refined (or, below the flow scale's level, expanded) at each larger level from the smoothed smaller one, and smoothed.
	for (size_t k = top; k-- > 0;) {
		const bool expand = k < stop;
		Constants c = levelConstants((int)k);
		c.refine_expand = expand ? 1u : 0u;
		Bind bind;
		bind.srv[2] = from[k].srv.Get();
		bind.srv[3] = to[k].srv.Get();
		bind.srv[4] = smoothed[k + 1].srv.Get();
		// A skipped smaller level is its expansion, smoothed already; the frame's size is always smoothed once.
		bind.uav[1] = expand && k > 0 ? smoothed[k].uav.Get() : matched[k].uav.Get();
		dispatch(refine_cs_.Get(), c, bind, blocks_[k].w, blocks_[k].h);
		if (!expand || k == 0)
			smooth(k);
	}
}

void FrameGenerator::smoothLevel(int level, const Texture &from, const Texture &to, const Texture &matched,
				 const Texture &smoothed, uint32_t stats_offset)
{
	Constants c = levelConstants(level);
	c.stats_offset = stats_offset;
	Bind bind;
	bind.srv[2] = from.srv.Get();
	bind.srv[3] = to.srv.Get();
	bind.srv[4] = matched.srv.Get();
	bind.uav[1] = smoothed.uav.Get();
	bind.uav[3] = stats_uav_.Get();
	dispatch(smooth_cs_.Get(), c, bind, blocks_[(size_t)level].w, blocks_[(size_t)level].h);
}

void FrameGenerator::measureNoise()
{
	// The forward blocks the backward field answers (both smoothed) by their flatness, with histograms of their costs; then
	// the median cost of the flattest of them.
	const UINT zero[4] = {0, 0, 0, 0};
	context_->ClearUnorderedAccessViewUint(noise_bins_uav_.Get(), zero);
	Bind vote;
	vote.srv[2] = luma_a_[0].srv.Get();
	vote.srv[3] = luma_b_[0].srv.Get();
	vote.srv[4] = field_smoothed_[0].srv.Get();
	vote.srv[9] = field_back_smoothed_[0].srv.Get();
	vote.uav[5] = noise_bins_uav_.Get();
	dispatch(noise_vote_cs_.Get(), levelConstants(0), vote, (blocks_[0].w + 1) / 2, (blocks_[0].h + 1) / 2); // every other block
	Bind pick;
	pick.uav[3] = stats_uav_.Get();
	pick.uav[5] = noise_bins_uav_.Get();
	dispatch(noise_pick_cs_.Get(), levelConstants(0), pick, 1, 1);
}

void FrameGenerator::layerField(const Texture &from_luma, const Texture &to_luma, const Texture &field, const Texture &layers,
				const Texture &alternates)
{
	Bind bind;
	bind.srv[2] = from_luma.srv.Get();
	bind.srv[3] = to_luma.srv.Get();
	bind.srv[4] = field.srv.Get();
	bind.uav[1] = alternates.uav.Get();
	bind.uav[3] = stats_uav_.Get();
	bind.uav[6] = layers.uav.Get();
	dispatch(layers_cs_.Get(), levelConstants(0), bind, width_, height_);
}

void FrameGenerator::checkLayers(const Texture &layers, const Texture &alternates, const Texture &other, const Texture &other_layers,
				 const Texture &other_alternates, const Texture &checked)
{
	Bind bind;
	bind.srv[9] = other.srv.Get();
	bind.srv[10] = layers.srv.Get();
	bind.srv[11] = alternates.srv.Get();
	bind.srv[12] = other_layers.srv.Get();
	bind.srv[13] = other_alternates.srv.Get();
	bind.uav[6] = checked.uav.Get();
	dispatch(layer_check_cs_.Get(), levelConstants(0), bind, width_, height_);
}

void FrameGenerator::checkField(ID3D11ComputeShader *shader, const Texture &from_luma, const Texture &to_luma, const Texture &own,
				const Texture &other, const Texture &out, uint32_t stats_offset)
{
	Constants c = levelConstants(0);
	c.stats_offset = stats_offset;
	Bind bind;
	bind.srv[2] = from_luma.srv.Get();
	bind.srv[3] = to_luma.srv.Get();
	bind.srv[4] = own.srv.Get();
	bind.srv[9] = other.srv.Get();
	bind.uav[1] = out.uav.Get();
	bind.uav[3] = stats_uav_.Get();
	dispatch(shader, c, bind, blocks_[0].w, blocks_[0].h);
}

bool FrameGenerator::readMotion(std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h)
{
	return readField(Field::Forward, field, blocks_w, blocks_h);
}

bool FrameGenerator::readField(Field which, std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h)
{
	if (!usable())
		return false;
	switch (which) {
	case Field::Forward:
		return readFieldTexture(field_final_, field, blocks_w, blocks_h);
	case Field::Backward:
		return readFieldTexture(field_back_final_, field, blocks_w, blocks_h);
	case Field::ForwardSmoothed:
		return readFieldTexture(field_smoothed_[0], field, blocks_w, blocks_h);
	case Field::BackwardSmoothed:
		return readFieldTexture(field_back_smoothed_[0], field, blocks_w, blocks_h);
	case Field::ForwardMatched:
		return readFieldTexture(field_[0], field, blocks_w, blocks_h);
	}
	return false;
}

bool FrameGenerator::readFieldTexture(const Texture &texture, std::vector<MotionVector> *field, uint32_t *blocks_w,
				      uint32_t *blocks_h)
{
	D3D11_TEXTURE2D_DESC td = {};
	texture.texture->GetDesc(&td);
	td.BindFlags = 0;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging)))
		return false;
	context_->CopyResource(staging.Get(), texture.texture.Get());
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
			v.sad = (uint32_t)row[(size_t)x * 4 + 2] & 0xffffu;
			v.check = ((uint32_t)row[(size_t)x * 4 + 2] >> 16) & 3u;
			std::memcpy(&v.change, &row[(size_t)x * 4 + 3], sizeof(v.change));
		}
	}
	context_->Unmap(staging.Get(), 0);
	*blocks_w = td.Width;
	*blocks_h = td.Height;
	return true;
}

namespace {

// The stats buffer read back (kStatsWords counts); false when it cannot be.
bool ReadStats(ID3D11Device *device, ID3D11DeviceContext *context, ID3D11Buffer *stats, uint32_t *words)
{
	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = kStatsWords * 4;
	bd.Usage = D3D11_USAGE_STAGING;
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Buffer> staging;
	if (FAILED(device->CreateBuffer(&bd, nullptr, &staging)))
		return false;
	context->CopyResource(staging.Get(), stats);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	std::memcpy(words, mapped.pData, kStatsWords * 4);
	context->Unmap(staging.Get(), 0);
	return true;
}

} // namespace

bool FrameGenerator::readCutFigures(uint32_t *poor, uint32_t *blocks)
{
	uint32_t words[kStatsWords] = {};
	if (!usable() || !ReadStats(device_.Get(), context_.Get(), stats_.Get(), words))
		return false;
	*poor = words[kStatsPoor / 4];
	*blocks = words[kStatsPoor / 4 + 1];
	return true;
}

bool FrameGenerator::readCheckFigures(CheckFigures *figures)
{
	uint32_t words[kStatsWords] = {};
	if (!usable() || !ReadStats(device_.Get(), context_.Get(), stats_.Get(), words))
		return false;
	figures->poor[0] = words[kStatsPoor / 4];
	figures->poor[1] = words[kStatsBackPoor / 4];
	figures->cut = true;
	for (size_t d = 0; d < 2; ++d) {
		const size_t cut = (d == 0 ? kStatsCut : kStatsBackCut) / 4;
		figures->cut_poor[d] = words[cut];
		figures->cut_blocks[d] = words[cut + 1];
		// The shaders' rule (SceneCut in frame_generator_hlsl.cpp).
		figures->cut = figures->cut && figures->cut_poor[d] * 10u > std::max(figures->cut_blocks[d], 1u) * GeneratorSetting::kCutTenths;
	}
	for (size_t d = 0; d < 2; ++d) {
		const size_t base = (d == 0 ? kStatsChecked : kStatsBackChecked) / 4;
		figures->unanswered[d] = words[base];
		figures->filled[d] = words[base + 1];
		figures->repaired[d] = words[base + 2];
	}
	figures->noise = words[kStatsNoise / 4];
	return true;
}

void FrameGenerator::splatInto(const Texture &keys, const Texture &field, float t)
{
	const UINT none[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
	context_->ClearUnorderedAccessViewUint(keys.uav.Get(), none);
	Constants c = levelConstants(0);
	c.t = t;
	Bind bind;
	bind.srv[5] = field.srv.Get();
	bind.uav[2] = keys.uav.Get();
	dispatch(splat_cs_.Get(), c, bind, blocks_[0].w, blocks_[0].h);
}

bool FrameGenerator::makeFrame(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key, float t)
{
	if (!usable() || !a || !b)
		return false;
	Timing *timing = beginTiming();
	if (timing)
		timing->new_pair = pair_key == 0 || pair_key != motion_key_; // computeMotion's rule: it computes the fields
	const bool ok = computeMotion(a, b, pair_key);
	if (ok) {
		// A's blocks at t, and B's blocks at t (they move 1 - t of their vectors back towards A).
		splatInto(keys_t_, field_final_, t);
		splatInto(keys_back_t_, field_back_final_, 1.0f - t);
		Constants c = levelConstants(0);
		c.t = t;
		Bind bind;
		bind.srv[0] = a;
		bind.srv[1] = b;
		bind.srv[5] = field_final_.srv.Get();
		bind.srv[6] = keys_t_.srv.Get();
		bind.srv[7] = keys_back_t_.srv.Get();
		bind.srv[8] = stats_srv_.Get();
		bind.srv[9] = field_back_final_.srv.Get();
		bind.srv[10] = layers_.srv.Get();
		bind.srv[11] = alternates_.srv.Get();
		bind.srv[12] = layers_back_.srv.Get();
		bind.srv[13] = alternates_back_.srv.Get();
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
	// A slot whose queries could not be made is skipped; timing stops only when no slot has queries.
	for (size_t i = 0; i < timing_.size() && !timing_[timing_next_ % timing_.size()].disjoint; ++i)
		++timing_next_;
	Timing &t = timing_[timing_next_ % timing_.size()];
	if (!t.disjoint || t.pending)
		return nullptr; // its result has not come back yet: this frame is not timed
	++timing_next_;
	t.serial = ++timing_serial_;
	context_->Begin(t.disjoint.Get());
	context_->End(t.begin.Get());
	++timing_begun_;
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
		time_new_pair_ = t.new_pair;
	}
}

bool FrameGenerator::takeGpuTime(double *ms, bool *new_pair)
{
	if (!timing_on_ || !context_)
		return false;
	pollTiming();
	if (time_serial_ <= taken_serial_)
		return false;
	taken_serial_ = time_serial_;
	*ms = time_ms_;
	if (new_pair)
		*new_pair = time_new_pair_;
	return true;
}

} // namespace yavcu
