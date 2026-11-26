// SPDX-License-Identifier: GPL-2.0-or-later
// The program's own frame generator's shaders (plan 8), written for this program: no third-party code. HLSL text,
// compiled with FXC (cs_5_0) on the generator's worker thread; the C++ is in frame_generator.cpp.
//
// The kernels in the order they run (the binding names below; "own": the direction being worked on, A to B or B to A):
//
//   kernel          grid             reads                                              writes
//   For each new pair (FrameGenerator::computeMotion):
//   cs_luma         pixels, A and B  frame_a: the frame                                 luma_out: its brightness (level 0)
//   cs_down         pixels, x3 each  luma_a: the larger level                           luma_out: the next smaller level
//   cs_search       blocks, level 3  luma_a, luma_b; field_final, stats_in: the         field_out: the level's matched field
//                   (both fields)    previous pair's finished field and counts
//   (the stats are cleared here)
//   cs_smooth       blocks, each     luma_a, luma_b; field_in: the level's matched      field_out: the level smoothed;
//                   level            (or once smoothed) field                           stats_out: level 3's cut counts
//   cs_refine       blocks, levels   luma_a, luma_b; field_in: the smaller level        field_out: the level's matched field
//                   2 to 0           smoothed                                           (cs_smooth, cs_refine alternate);
//                                                                                       or, below the flow scale's level, the
//                                                                                       parent's doubled vector (plan 20)
//   cs_noise_vote   every 2nd block  luma_a, luma_b; field_in, field_other: both        noise_bins: the histograms
//                                    fields smoothed
//   cs_noise_pick   one group        noise_bins                                         stats_out: the pair's noise cost
//   cs_repair       blocks, own      luma_a, luma_b; field_in: own smoothed;            field_out: own repaired; stats_out
//                                    field_other: the other smoothed or repaired
//   cs_answer       blocks, own      field_in: own repaired; field_other: the other's   field_out: own checked; stats_out
//   cs_fill         blocks, own      field_in: own checked                              field_out: own finished; stats_out
//   cs_layers       pixels, own      luma_a, luma_b; field_in: own finished             layer_out: each pixel's layer;
//                                                                                       field_out: the alternate entries
//   cs_layer_check  pixels, own      field_other: the other finished; layers_t,         layer_out: own layers checked
//                                    alternates_t (own), layers_back, alternates_back
//   For each frame at t (FrameGenerator::makeFrame):
//   cs_splat        blocks, A and B  field_final: the field whose blocks move           keys_out: the block at each cell at t
//   cs_warp         pixels           frame_a, frame_b; field_final, field_other: both   color_out: the frame at t
//                                    finished; keys_t, keys_back; stats_in; the four
//                                    layer and alternate textures
#include "output/frame_generator_hlsl.h"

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
	float lambda;        // the cost of one pixel away from the predicted vector, in units of a block's mean-removed sum
	float t;             // splat: how much of their vectors the blocks move; warp: the moment between A (0) and B (1)
	uint cut_block_sad;  // smooth, repair, answer: a block matches badly above this mean-removed sum, whatever its own variation
	float agree;         // warp: two samples agree when red, green and blue differ by at most this in sum (levels of 255)
	uint cut_tenths;     // warp: a scene cut when more than this many tenths of the smallest level's blocks match badly, in both fields
	uint2 full_size;     // down: the input level's size; repair, answer, fill, splat, warp: the frame's size
	uint2 full_blocks;   // repair, answer, fill, splat, warp: the frame's block grid
	uint median_keep_margin; // smooth, repair: a vector replaces a block's own only if its mean-removed sum is at most this much worse
	uint stats_offset;   // smooth, repair, answer, fill: where this direction's counts go in the stats (bytes)
	float poor_fraction; // smooth, repair, answer: a block matches badly above this fraction of its own variation...
	uint poor_floor;     // ...when its mean-removed sum is also above this (and above noise_factor times the pair's noise cost)
	int same_motion;     // repair, answer, warp: two vectors are the same motion when they differ by at most this (across plus down)
	int fill_window;     // fill: the side, in positions (an odd number), of the square where a fill vector is looked for...
	int fill_stride;     // ...and the spacing of its positions in blocks (twice that for the wider square looked at next)
	uint occluded_neighbours; // answer: a block lies inside an occluded area when at least this many of its 8 neighbours are not answered
	float part_fraction; // answer: a quarter of a block matches well within this fraction of its own variation
	float agree_well;    // warp: two samples agree well when they differ by at most this (as agree)...
	float agree_noise;   // ...or by at most this times the pair's noise per pixel (its noise cost / 64), at most agree
	float noise_factor;  // repair, answer: a block matches badly only above this times the pair's noise cost (PairNoise; a
			     // quarter of a block matches well within a quarter of it)
	float exact_fraction; // repair, layers: a quarter of a block matches exactly within this fraction of its own variation
	// The number of passes of two loops, in the constants rather than in the shader text: the compiler takes many times as long
	// over a loop whose count it knows.
	uint repair_candidates; // repair: the vectors a block tries (kRepairCandidates; at most 18, its array's size)
	uint layer_candidates;  // layers: the vectors a pixel tries (kCandidateVectors; at most the shader's kCandidateVectors)
	float window_factor;    // layers: a pixel's 3 by 3 window matches within this many times its share of BadFloor
	float temporal_scale;   // search: the previous pair's vectors (pixels of the frame) times this are the smallest level's; 0:
				// the pair does not follow one (no temporal prediction)
	uint noise_least_variation; // noise_vote: a block counts for the pair's noise only with at least this own variation
	float flat_share;           // noise_pick: the noise is the median cost of the flattest blocks, at least this share of them
	uint half_pixel;    // layers: 1 tries the nine half-pixel offsets of a pixel's window, 0 the plain one (Performance Mode)
	uint refine_expand; // refine: 1 takes the parent's doubled vector as it is (a level below the flow scale's), 0 refines
};
// A field (forward: A's blocks, vectors from A to B; backward: B's blocks, vectors from B to A) holds per block: xy the
// vector, z its mean-removed sum (bits 0 to 15) and, in a checked or finished field, the forward-backward check (bits 16 and
// 17), w the brightness change (the matched block's mean minus the block's own, a float's bits).
Texture2D<float4> frame_a : register(t0);   // luma: the frame; warp: A
Texture2D<float4> frame_b : register(t1);   // warp: B
Texture2D<float> luma_a : register(t2);     // down: the larger level; search, refine, smooth, noise_vote, repair, answer, fill, layers: the
					    // brightness of the frame the field starts from
Texture2D<float> luma_b : register(t3);     // search, refine, smooth, repair, answer, fill, layers: the brightness of the frame the field goes to
Texture2D<int4> field_in : register(t4);    // refine: the smaller level's smoothed field; smooth: the level's field as matched (or smoothed once);
					    // noise_vote: the forward field smoothed; repair: this direction's smoothed field; answer: its repaired
					    // field; fill: its checked field; layers: its finished field
Texture2D<int4> field_final : register(t5); // search: the previous pair's finished field of the same direction; splat: the field
					    // whose blocks move; warp: the finished forward field
Texture2D<uint> keys_t : register(t6);      // warp: where A's blocks are at t (a block key per cell; none: kNoBlock)
Texture2D<uint> keys_back : register(t7);   // warp: where B's blocks are at t
ByteAddressBuffer stats_in : register(t8);  // search: the previous pair's counts (kStats...); warp: this pair's
Texture2D<int4> field_other : register(t9); // noise_vote: the backward field smoothed; repair: the other direction's field (smoothed or
					    // repaired); answer: its repaired field; warp: the finished backward field
Texture2D<uint> layers_t : register(t10);          // warp: the forward field's layer of each pixel of A (cs_layers)
Texture2D<int4> alternates_t : register(t11);      // warp: the forward field's alternate entries (cs_layers)
Texture2D<uint> layers_back : register(t12);       // warp: the backward field's layer of each pixel of B
Texture2D<int4> alternates_back : register(t13);   // warp: the backward field's alternate entries
RWTexture2D<float> luma_out : register(u0);
RWTexture2D<int4> field_out : register(u1);        // layers: the alternate entries, kAlternates a block
RWTexture2D<uint> keys_out : register(u2);
RWByteAddressBuffer stats_out : register(u3);
RWTexture2D<unorm float4> color_out : register(u4);
RWByteAddressBuffer noise_bins : register(u5); // noise_vote, noise_pick: the histograms of the noise measurement (kNoiseWords counts)
RWTexture2D<uint> layer_out : register(u6);        // layers: the layer of each pixel
SamplerState linear_clamp : register(s0);

static const uint kNoBlock = 0xffffffff;
static const uint kNoCount = 0xffffffff; // smooth: stats_offset of a level whose blocks are not counted
// The stats (byte offsets; frame_generator.cpp has the same numbers): the frame-size blocks that match badly and all blocks
// (kStatsPoor forward, kStatsBackPoor backward; counted by cs_answer); the scene-cut rule's counts, the smallest level's blocks
// that match badly and all its blocks (kStatsCut, kStatsBackCut); the check's counts (kStatsChecked, kStatsBackChecked); the
// pair's noise cost (kStatsNoise).
static const uint kStatsPoor = 0;
static const uint kStatsBackPoor = 8;
static const uint kStatsCut = 16;
static const uint kStatsBackCut = 24;
static const uint kStatsChecked = 32;
static const uint kStatsNoise = 56;
// The pair's noise: the forward blocks the backward field answers that have some variation (noise_least_variation), counted
// by their own variation in kFlatnessBins bins half an octave wide (FlatnessBin; the first kFlatnessBins words), and for each
// of those bins a histogram of their costs, kNoiseBins bins of kNoiseBinWidth (the last one holds everything above). The noise
// is taken from the flattest flat_share of them (GeneratorSetting has both values and why).
static const uint kFlatnessBins = 32;
static const uint kNoiseBins = 128;
static const uint kNoiseBinWidth = 8;
static const uint kNoiseWords = kFlatnessBins + kFlatnessBins * kNoiseBins; // frame_generator.cpp has the same number
// A field's check of a block.
static const uint kConsistent = 0;   // the other direction's field moves the content back with the same motion
static const uint kInconsistent = 1; // it does not; the block keeps its own vector
static const uint kFilled = 2;       // it does not, and the block has no true match: it takes a fill vector (cs_fill)
static const uint kNoMatch = 3;      // between cs_answer and cs_fill: a block with no true match, waiting for its fill vector

// The mean-removed sum of the absolute brightness differences between the 8 by 8 block at `origin` of luma_a's level and
// the block at origin + v of luma_b's level: each block's own mean is taken off before the differences are added up, so a
// change of brightness (a fade, a flash, a light) costs nothing. `change` is luma_b's block mean minus luma_a's (the mean of
// the differences). Positions are clamped to the level (a block at the edge repeats its last column or row).
uint BlockCost(int2 origin, int2 v, out float change)
{
	int2 last = int2(size) - 1;
	float d[64];
	float sum = 0.0;
	[unroll] for (int y = 0; y < 8; ++y) {
		[unroll] for (int x = 0; x < 8; ++x) {
			int2 p = min(origin + int2(x, y), last);
			int2 q = clamp(p + v, int2(0, 0), last);
			float e = luma_b.Load(int3(q, 0)) - luma_a.Load(int3(p, 0));
			d[y * 8 + x] = e;
			sum += e;
		}
	}
	change = sum * (1.0 / 64.0);
	float s = 0.0;
	[unroll] for (int i = 0; i < 64; ++i)
		s += abs(d[i] - change);
	return (uint)(s + 0.5);
}

// A block's own variation: the mean-removed sum of luma_a's 8 by 8 block at `origin` against a flat block.
uint BlockVariation(int2 origin)
{
	int2 last = int2(size) - 1;
	float l[64];
	float sum = 0.0;
	[unroll] for (int y = 0; y < 8; ++y) {
		[unroll] for (int x = 0; x < 8; ++x) {
			float e = luma_a.Load(int3(min(origin + int2(x, y), last), 0));
			l[y * 8 + x] = e;
			sum += e;
		}
	}
	float mean = sum * (1.0 / 64.0);
	float s = 0.0;
	[unroll] for (int i = 0; i < 64; ++i)
		s += abs(l[i] - mean);
	return (uint)(s + 0.5);
}

// The least cost of a bad match in a pair whose true matches cost about `noise` (the pair's noise cost, PairNoise: what a true
// match costs apart from motion that is not a whole pixel; on the bench 4 for pictures without grain moving whole pixels, 11 to
// 12 for them moving half pixels): poor_floor, or noise_factor times the noise when that is more.
float BadFloor(uint noise)
{
	return max((float)poor_floor, noise_factor * (float)noise);
}

// Whether a match with the mean-removed sum `cost` is a bad one for a block of the variation `variation` in a pair whose noise
// cost is `noise`: above cut_block_sad (or BadFloor, when that is more) whatever the block, or above BadFloor and above
// poor_fraction of the block's own variation (a true match takes away most of a block's variation, an unrelated block little
// of it, whatever the picture's contrast). Grain makes even a true match cost about the noise and puts the noise into the
// block's variation too, so without BadFloor every block of a grainy flat picture would match badly.
bool MatchesBadly(uint cost, uint variation, uint noise)
{
	float floor_cost = BadFloor(noise);
	return (float)cost > max((float)cut_block_sad, floor_cost) ||
	       ((float)cost > floor_cost && (float)cost > poor_fraction * (float)variation);
}

// The pair's noise cost (cs_noise_pick), from the stats as a kernel that writes them reads them.
uint PairNoise()
{
	return stats_out.Load(kStatsNoise);
}

// Whether the pair whose counts stats_in holds is a scene cut (warp: this pair; search: the previous one): more than
// cut_tenths tenths of the smallest level's blocks match badly in the forward field and in the backward field. At the smallest
// level a block covers 64 by 64 pixels of the frame, so grain and noise are averaged away and only the picture's own content
// is compared; and a cut from a flat picture to a textured one is seen from B's side, whose textured blocks match nothing in
// the flat picture, and from A's, whose flat blocks cost the variation of the flattest place of B they can reach.
bool SceneCut()
{
	return stats_in.Load(kStatsCut) * 10u > max(stats_in.Load(kStatsCut + 4), 1u) * cut_tenths &&
	       stats_in.Load(kStatsBackCut) * 10u > max(stats_in.Load(kStatsBackCut + 4), 1u) * cut_tenths;
}

// A vector's cost: its mean-removed sum plus lambda for each pixel it lies away from the predicted vector (the doubled
// vector of the block's parent at the smaller level; at the smallest level the block's vector in the previous pair, or zero:
// cs_search). Among equal matches the one nearest the prediction wins: the flat inside of a moving object keeps the motion
// its edges show at the smaller levels, a flat area where nothing moves stays still, and a steady motion keeps its vector.
float Cost(uint sad, int2 v, int2 predicted)
{
	return (float)sad + lambda * (float)(abs(v.x - predicted.x) + abs(v.y - predicted.y));
}

bool SameMotion(int2 a, int2 b)
{
	return abs(a.x - b.x) + abs(a.y - b.y) <= same_motion;
}

uint FieldCost(int4 f)
{
	return (uint)f.z & 0xffffu;
}

uint FieldCheck(int4 f)
{
	return ((uint)f.z >> 16) & 3u;
}

float FieldChange(int4 f)
{
	return asfloat(f.w);
}

// A block's centre in pixels of the frame, inside the frame (the last row or column of a frame whose size is not a whole
// number of blocks has its centre beyond the frame's edge: there it is moved to the edge's last pixel).
float2 BlockCentre(uint2 block)
{
	return min(float2(block) * 8.0 + 4.0, float2(full_size) - 0.5);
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

// The smallest level: the prediction, zero, then every vector up to `search` pixels each way (row by row), is tried for
// each block; the first of equal costs wins. The prediction (temporal): when the pair follows the previous one (it starts at
// the frame the previous pair ended at: temporal_scale above 0) and that pair was no scene cut (its counts are still in the
// stats, stats_in: the searches run before they are cleared), the block's vector in the previous pair's finished field of the
// same direction (field_final: the frame-size block under this block's centre), scaled to this level and held to the
// search's range; zero otherwise, as for the first pair of every scene. A steady motion so keeps its vector also where the
// picture repeats (a tile map scrolled by more than half its period: an alias nearer zero matches as well). One loop, so
// that the cost's code is made once.
[numthreads(8, 8, 1)]
void cs_search(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 origin = int2(id.xy) * 8;
	int side = 2 * search + 1;
	int2 predicted = int2(0, 0);
	if (temporal_scale > 0.0 && !SceneCut()) {
		uint2 under = min(uint2((float2(origin) + 4.0) / temporal_scale / 8.0), full_blocks - 1u);
		predicted = clamp(int2(round(float2(field_final.Load(int3(under, 0)).xy) * temporal_scale)), -search, search);
	}
	int2 best_v = int2(0, 0);
	uint best_sad = 0;
	float best_change = 0.0;
	float best_cost = 1e30;
	[loop] for (int i = -2; i < side * side; ++i) {
		int2 v = predicted;
		if (i == -1)
			v = int2(0, 0);
		else if (i >= 0)
			v = int2(i % side, i / side) - search;
		float change;
		uint sad = BlockCost(origin, v, change);
		float cost = Cost(sad, v, predicted);
		if (cost < best_cost) {
			best_cost = cost;
			best_sad = sad;
			best_change = change;
			best_v = v;
		}
	}
	field_out[id.xy] = int4(best_v, (int)best_sad, asint(best_change));
}

static const int2 kNeighbours[5] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};
static const int2 kSteps[8] = {int2(-1, -1), int2(0, -1), int2(1, -1), int2(-1, 0), int2(1, 0), int2(-1, 1), int2(0, 1), int2(1, 1)};

// A larger level: zero and the doubled vectors of the block's parent at the smaller level (smoothed) and of the parent's
// four neighbours are tried; the best is then moved by one pixel in each direction where that is better (the first of equal
// costs wins). The parent's doubled vector is the prediction. One loop over the 14 candidates.
[numthreads(8, 8, 1)]
void cs_refine(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 origin = int2(id.xy) * 8;
	int2 parent = min(int2(id.xy) / 2, int2(coarse_blocks) - 1);
	int2 predicted = field_in.Load(int3(parent, 0)).xy * 2;
	// Flow Scale below 100 % (plan 20): a level below the one the motion search stops at takes its parent's doubled vector as
	// it is, without candidates; its mean-removed sum and brightness change are this level's (the frame-size smoothing, the
	// check and the layers read them).
	if (refine_expand != 0u) {
		float expanded_change;
		uint expanded_sad = BlockCost(origin, predicted, expanded_change);
		field_out[id.xy] = int4(predicted, (int)expanded_sad, asint(expanded_change));
		return;
	}
	int2 best_v = int2(0, 0);
	uint best_sad = 0;
	float best_change = 0.0;
	float best_cost = 1e30;
	int2 centre = int2(0, 0);
	[loop] for (int i = 0; i < 14; ++i) {
		int2 v = int2(0, 0);
		if (i >= 1 && i < 6) {
			v = field_in.Load(int3(clamp(parent + kNeighbours[i - 1], int2(0, 0), int2(coarse_blocks) - 1), 0)).xy * 2;
		} else if (i >= 6) {
			if (i == 6)
				centre = best_v;
			v = centre + kSteps[i - 6];
		}
		float change;
		uint sad = BlockCost(origin, v, change);
		float cost = Cost(sad, v, predicted);
		if (cost < best_cost) {
			best_cost = cost;
			best_sad = sad;
			best_change = change;
			best_v = v;
		}
	}
	field_out[id.xy] = int4(best_v, (int)best_sad, asint(best_change));
}

// A level's field, smoothed (every level, before the next larger level refines it): each block takes the vector median
// of its 3 by 3 neighbourhood (the vector whose distances to the other eight add up to the least; its own on a tie), which
// removes stray vectors and keeps edges. The median replaces the block's own vector only if its mean-removed sum (no length
// penalty) for this block is at most median_keep_margin worse than the own vector's (the matching's figure): a small object
// of 2 by 2 blocks matches itself far better than with the median's vector (that of the background around it), while a
// stray vector in a flat, noisy or ambiguous area matches about as well as the median and is replaced. Smoothing every
// level matters because a mean-removed sum cannot tell flat places of different brightness apart: at the small levels a
// flat area takes chance vectors, and the flat blocks of each larger level keep the prediction they are given, so a chance
// vector left at a small level becomes a whole area of wrong vectors at the frame's size. The kept vector's sum and
// brightness change are stored; the blocks that match badly are counted at stats_offset (all blocks after them; kNoCount:
// not counted): at the smallest level (its last pass) for the scene-cut rule, where a block covers 64 by 64 pixels of the
// frame and grain is averaged away (so the pair's noise, not known yet, is not needed there).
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
	int4 own = field_in.Load(int3(id.xy, 0));
	int2 chosen = own.xy;
	uint sad = FieldCost(own);
	float change = FieldChange(own);
	if (any(v[best] != chosen)) {
		float median_change;
		uint median_sad = BlockCost(int2(id.xy) * 8, v[best], median_change);
		if (median_sad <= sad + median_keep_margin) {
			chosen = v[best];
			sad = median_sad;
			change = median_change;
		}
	}
	field_out[id.xy] = int4(chosen, (int)sad, asint(change));
	if (stats_offset == kNoCount)
		return;
	uint ignored;
	if (MatchesBadly(sad, BlockVariation(int2(id.xy) * 8), 0))
		stats_out.InterlockedAdd(stats_offset, 1u, ignored);
	stats_out.InterlockedAdd(stats_offset + 4, 1u, ignored);
}
)";

// The forward-backward check: the repair, the answer of each block, and the fill vectors of the blocks that have no true match.
const char kCheckKernels[] = R"(
// Whether the other direction's field answers a block's vector v: the place in the other frame where the block's centre
// goes (centre + v) is inside the frame, and the other field's block there has the opposite vector (the same motion back).
bool Answered(uint2 block, int2 v)
{
	float2 c = BlockCentre(block) + float2(v);
	if (any(c < 0.0) || any(c >= float2(full_size)))
		return false;
	return SameMotion(field_other.Load(int3(int2(c / 8.0), 0)).xy, -v);
}

// How many of a block's 8 neighbours the other direction's field does not answer.
uint UnansweredAround(uint2 block)
{
	uint count = 0;
	[unroll] for (int i = 0; i < 9; ++i) {
		int2 n = int2(block) + int2(i % 3 - 1, i / 3 - 1);
		if (i == 4 || any(n < 0) || any(n >= int2(full_blocks)))
			continue;
		count += Answered(uint2(n), field_in.Load(int3(n, 0)).xy) ? 0u : 1u;
	}
	return count;
}

// A block's flatness bin for the noise measurement: half an octave of its own variation a bin, bin b from 4 (2^(b/2) - 1) up
// to 4 (2^((b+1)/2) - 1) (0: below 1.7; 8: 60 to 86; 16: 1020 to 1444), at most kFlatnessBins - 1.
uint FlatnessBin(uint variation)
{
	return min((uint)(2.0 * log2(1.0 + (float)variation / 4.0)), kFlatnessBins - 1u);
}

// What the match of the 8 by 8 block at `origin` of luma_a with v costs once motion that is not a whole pixel is allowed for
// (the noise measurement): luma_b's block at origin + v against luma_a's block moved by each of nine offsets of a half pixel or
// none, across and down (luma_a mixed bilinearly), mean-removed; the least of the nine, each first scaled by sqrt(2 / (1 + w)),
// w the sum of the squares of the mix's weights (1 with no offset, a half with an offset one way, a quarter with both), so
// that grain, which the mix of luma_a lessens, costs alike at every offset. Two passes over the block: the sums (luma_b's and
// luma_a's moved by each whole pixel up to one each way), then the nine sums of differences.
float HalfPixelCost(int2 origin, int2 v)
{
	int2 last = int2(size) - 1;
	float sum_b = 0.0;
	float sum_a[9] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
	[loop] for (int i = 0; i < 64; ++i) {
		int2 p = min(origin + int2(i % 8, i / 8), last);
		sum_b += luma_b.Load(int3(clamp(p + v, int2(0, 0), last), 0));
		[unroll] for (int k = 0; k < 9; ++k)
			sum_a[k] += luma_a.Load(int3(clamp(p + int2(k % 3 - 1, k / 3 - 1), int2(0, 0), last), 0));
	}
	// Offset s (ox, oy in half pixels, -1 to 1) mixes the whole shifts (0 or ox, 0 or oy) evenly.
	float mean_d[9];
	[unroll] for (int s = 0; s < 9; ++s) {
		int ox = s % 3 - 1;
		int oy = s / 3 - 1;
		float a = (sum_a[4] + sum_a[4 + ox] + sum_a[4 + 3 * oy] + sum_a[4 + ox + 3 * oy]) * 0.25;
		mean_d[s] = (sum_b - a) / 64.0;
	}
	float cost[9] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
	[loop] for (int j = 0; j < 64; ++j) {
		int2 p = min(origin + int2(j % 8, j / 8), last);
		float b = luma_b.Load(int3(clamp(p + v, int2(0, 0), last), 0));
		float n[9];
		[unroll] for (int k = 0; k < 9; ++k)
			n[k] = luma_a.Load(int3(clamp(p + int2(k % 3 - 1, k / 3 - 1), int2(0, 0), last), 0));
		[unroll] for (int s = 0; s < 9; ++s) {
			int ox = s % 3 - 1;
			int oy = s / 3 - 1;
			float a = (n[4] + n[4 + ox] + n[4 + 3 * oy] + n[4 + ox + 3 * oy]) * 0.25;
			cost[s] += abs(b - a - mean_d[s]);
		}
	}
	float best = 1e30;
	[unroll] for (int t = 0; t < 9; ++t) {
		int axes = (t % 3 != 1 ? 1 : 0) + (t / 3 != 1 ? 1 : 0); // offsets of a half pixel: 0, 1 or 2
		float weights = axes == 0 ? 1.0 : (axes == 1 ? 0.5 : 0.25);
		best = min(best, cost[t] * sqrt(2.0 / (1.0 + weights)));
	}
	return best;
}

// The pair's noise, first pass, over a quarter of the blocks (every other block across and down: plenty for a median, a quarter
// of the work): each forward block of the smoothed field (field_in; luma_a and luma_b: A's brightness and B's) that the
// backward field (field_other) answers and whose own variation is at least noise_least_variation is counted in its flatness
// bin, and its cost with motion that is not a whole pixel allowed for (HalfPixelCost) in that bin's histogram of costs. One
// thread a block of the quarter.
[numthreads(8, 8, 1)]
void cs_noise_vote(uint3 thread : SV_DispatchThreadID)
{
	uint2 id = thread.xy * 2u;
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_in.Load(int3(id.xy, 0));
	if (!Answered(id.xy, f.xy))
		return;
	int2 origin = int2(id.xy) * 8;
	uint variation = BlockVariation(origin);
	if (variation < noise_least_variation)
		return;
	uint flatness = FlatnessBin(variation);
	uint cost = (uint)(HalfPixelCost(origin, f.xy) + 0.5);
	uint ignored;
	noise_bins.InterlockedAdd(flatness * 4u, 1u, ignored);
	noise_bins.InterlockedAdd((kFlatnessBins + flatness * kNoiseBins + min(cost / kNoiseBinWidth, kNoiseBins - 1u)) * 4u, 1u,
				  ignored);
}

// The pair's noise, second pass (one group, a thread per cost bin): the flattest blocks are those of the flatness bins up to
// the one that brings their count to flat_share of all counted (at least that share, more when that bin holds many; none
// counted, a picture with no variation anywhere: 0); the median of their costs (placed inside its bin in proportion to the
// count before it) goes into the stats at kStatsNoise: what a true match costs in this pair apart from motion that is not a
// whole pixel. Grain costs every block alike, flat or not; motion that is not a whole pixel
// (bilinear detail does not match whole-pixel blocks) is mostly allowed for by HalfPixelCost, and what it leaves grows with
// a block's detail, least in the flattest blocks. So the figure is about the grain's own cost with grain, and near nothing for
// pictures without grain, moving by whole pixels or not (on the bench 4 and 11 to 12).
groupshared uint gs_noise_counts[kNoiseBins];

[numthreads(128, 1, 1)]
void cs_noise_pick(uint3 id : SV_GroupThreadID)
{
	uint total = 0;
	[loop] for (uint f = 0; f < kFlatnessBins; ++f)
		total += noise_bins.Load(f * 4u);
	uint last = 0;
	uint flat = 0;
	[loop] for (uint g = 0; g < kFlatnessBins; ++g) {
		last = g;
		flat += noise_bins.Load(g * 4u);
		if ((float)flat >= flat_share * (float)total)
			break;
	}
	uint count = 0;
	[loop] for (uint h = 0; h <= last; ++h)
		count += noise_bins.Load((kFlatnessBins + h * kNoiseBins + id.x) * 4u);
	gs_noise_counts[id.x] = count;
	GroupMemoryBarrierWithGroupSync();
	if (id.x != 0)
		return;
	float half_count = (float)flat * 0.5;
	uint seen = 0;
	float noise = 0.0;
	[loop] for (uint k = 0; k < kNoiseBins; ++k) {
		uint in_bin = gs_noise_counts[k];
		if ((float)(seen + in_bin) >= half_count && in_bin > 0) {
			noise = ((float)k + (half_count - (float)seen) / (float)in_bin) * (float)kNoiseBinWidth;
			break;
		}
		seen += in_bin;
	}
	stats_out.Store(kStatsNoise, flat > 0 ? (uint)noise : 0u);
}

// Which 4 by 4 quarters of the block at `origin` match with v (bit k: quarter k, left to right, top to bottom): the quarter's
// mean-removed sum (its own means taken off) at most `floor_cost`, or at most `fraction` of the quarter's own variation, in a
// quarter whose own variation is above `least_variation`. A block that straddles two motions matches one of them only in part.
uint QuarterMask(int2 origin, int2 v, float fraction, float floor_cost, float least_variation)
{
	int2 last = int2(size) - 1;
	uint mask = 0;
	[unroll] for (int k = 0; k < 4; ++k) {
		float a[16];
		float d[16];
		float sum_a = 0.0;
		float sum_d = 0.0;
		[unroll] for (int i = 0; i < 16; ++i) {
			int2 p = min(origin + int2((k % 2) * 4 + i % 4, (k / 2) * 4 + i / 4), last);
			int2 q = clamp(p + v, int2(0, 0), last);
			a[i] = luma_a.Load(int3(p, 0));
			d[i] = luma_b.Load(int3(q, 0)) - a[i];
			sum_a += a[i];
			sum_d += d[i];
		}
		float mean_a = sum_a / 16.0;
		float mean_d = sum_d / 16.0;
		float cost = 0.0;
		float variation = 0.0;
		[unroll] for (int j = 0; j < 16; ++j) {
			cost += abs(d[j] - mean_d);
			variation += abs(a[j] - mean_a);
		}
		if (variation > least_variation && cost <= max(floor_cost, fraction * variation))
			mask |= 1u << k;
	}
	return mask;
}

// Whether some quarter of the block matches well with v (within part_fraction of its variation, or a quarter of BadFloor in
// a pair whose noise cost is `noise`): a block that straddles two motions matches one of them exactly in part; a block whose
// content has no match matches nowhere.
bool PartlyMatches(int2 origin, int2 v, uint noise)
{
	return QuarterMask(origin, v, part_fraction, BadFloor(noise) / 4.0, -1.0) != 0;
}

// The least own variation of a quarter that can match exactly: a quarter of BadFloor (the variation of a quarter with some
// detail, above what grain alone gives it). A flat quarter matches any flat place of the other frame "exactly", whatever
// its content.
float ExactLeastVariation(uint noise)
{
	return BadFloor(noise) / 4.0;
}

// How many quarters of the block match exactly with v: quarters with detail (ExactLeastVariation) whose cost is within
// exact_fraction of the quarter's variation, or within a quarter of noise_factor times the pair's noise cost (no floor for
// pictures without grain): the part of a straddling block that moves with v. Two quarters of unrelated content with detail
// can match within a level by chance, never exactly.
uint ExactParts(int2 origin, int2 v, uint noise)
{
	return countbits(QuarterMask(origin, v, exact_fraction, noise_factor * (float)noise / 4.0, ExactLeastVariation(noise)));
}

// The vectors cs_repair tries for a block: its 8 neighbours' and zero, then the other field's 9 at its place and around it
// (the size of its array; frame_generator.cpp has the same number, passed as repair_candidates).
static const int kRepairCandidates = 18;

// The forward-backward check, first stage, one direction: the repair. A block of the smoothed field (field_in; luma_a and
// luma_b: the brightness of the frame it starts from and of the one it goes to) whose vector the other direction's field
// (field_other: the backward field smoothed, for the forward repair; the forward field repaired, for the backward one) does
// not answer takes the best of its eight neighbours' vectors, zero, and the other field's vectors at the block's place and
// around it reversed (the motion of the content the other frame shows there: the vectors the smaller levels hand on at an
// object's edge or over a smooth area may all be wrong while the other field has the object's), each tried once, that the
// other field answers and that the block matches with well (not badly) or, outside an occluded area, nearly as well as with
// its own vector (within
// median_keep_margin; inside an occluded area, where at least occluded_neighbours of its neighbours are not answered, its
// own match is one won by chance). So a block at the corner or edge of a moving object (a block that straddles two motions
// matches neither well), given a wrong prediction by the smaller levels, gets its neighbours' motion back, and so does a
// block of a still background given a far vector. A block whose content has no match finds no such vector: those the
// other field answers do not match it. A block the other field does answer but whose match costs more than BadFloor (not a
// clean match) takes such a vector only when it matches well and costs at least median_keep_margin less than its own: a
// block whose refinement was never offered its true vector (the vectors the smaller levels hand on at an object's edge are
// the other layer's) keeps a chance vector, and a chance vector of covered content in the other frame can answer it. Either
// block, inside an occluded area too, also takes a vector that matches at least two of its quarters exactly and more of them
// than its own vector does (ExactParts): a block straddling an object's edge with two rows of a contrasted background costs
// more with the object's vector than with a compromise between the two motions (the rows outweigh the rest), but matches
// the object's part exactly with it; beside content one frame covers, most of such a block's neighbours are not answered.
// Counted at stats_offset + 8.
[numthreads(8, 8, 1)]
void cs_repair(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_in.Load(int3(id.xy, 0));
	uint own = FieldCost(f);
	uint noise = PairNoise();
	bool answered = Answered(id.xy, f.xy);
	if (!answered || (float)own > BadFloor(noise)) {
		int2 origin = int2(id.xy) * 8;
		uint variation = BlockVariation(origin);
		bool occluded = !answered && UnansweredAround(id.xy) >= occluded_neighbours;
		// The quarters the block's own vector matches exactly.
		uint own_parts = ExactParts(origin, f.xy, noise);
		int2 best_v = int2(0, 0);
		uint best_cost = 0xffffffffu;
		float best_change = 0.0;
		// The candidates: the 8 neighbours' vectors and zero (in place of the block's own vector, i = 4), then the other
		// direction's vectors reversed at the block's place and around it; each tried once.
		int2 candidates[kRepairCandidates];
		[unroll] for (int j = 0; j < 9; ++j) {
			int2 n = clamp(int2(id.xy) + int2(j % 3 - 1, j / 3 - 1), int2(0, 0), int2(full_blocks) - 1);
			candidates[j] = j == 4 ? int2(0, 0) : field_in.Load(int3(n, 0)).xy;
			candidates[9 + j] = -field_other.Load(int3(n, 0)).xy;
		}
		// The count from the constants, at most the array's size (an index past a local array's end is undefined).
		[loop] for (int i = 0; i < (int)min(repair_candidates, (uint)kRepairCandidates); ++i) {
			int2 v = candidates[i];
			bool tried = false;
			[loop] for (int k = 0; k < i; ++k)
				tried = tried || all(candidates[k] == v);
			if (tried || !Answered(id.xy, v))
				continue;
			float change;
			uint c = BlockCost(origin, v, change);
			bool good = !MatchesBadly(c, variation, noise);
			bool better = answered ? (good && c + median_keep_margin <= own)
					       : ((!occluded && c <= own + median_keep_margin) || good);
			if (!better) {
				uint parts = ExactParts(origin, v, noise);
				better = parts >= 2 && parts > own_parts;
			}
			if (c < best_cost && better) {
				best_cost = c;
				best_v = v;
				best_change = change;
			}
		}
		if (best_cost != 0xffffffffu) {
			f = int4(best_v, (int)best_cost, asint(best_change));
			uint ignored;
			stats_out.InterlockedAdd(stats_offset + 8, 1u, ignored);
		}
	}
	field_out[id.xy] = f;
}

// The forward-backward check, second stage, one direction: the answer. The repaired field (field_in) against the other
// direction's repaired field (field_other), into the checked field. A block whose vector the other field answers is
// consistent: its content is seen in both frames, unless it matches badly, borders a block the other field does not answer
// and matches well in no quarter (PartlyMatches): a block that B covers, given a chance vector (or the occluder's), which a
// block of B straddling the occluder's edge happens to answer (a block that straddles an object's edge matches in part and
// stays consistent). A block
// the other field does not answer has no true match when it matches badly or lies inside an occluded area (at least
// occluded_neighbours of its eight neighbours are not answered either): content that the other frame covers, or that leaves
// the frame. A block with no true match waits for its fill vector (kNoMatch); any other block the other field does not answer
// keeps its vector, inconsistent. "Matches badly" with the pair's noise (PairNoise). Counted at stats_offset (not answered,
// or answered only by chance); the blocks that match badly, and all blocks, at kStatsPoor (forward) or kStatsBackPoor.
[numthreads(8, 8, 1)]
void cs_answer(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_in.Load(int3(id.xy, 0));
	uint cost = FieldCost(f);
	uint noise = PairNoise();
	bool bad = MatchesBadly(cost, BlockVariation(int2(id.xy) * 8), noise);
	uint around = UnansweredAround(id.xy);
	uint check = kConsistent;
	if (!Answered(id.xy, f.xy))
		check = (bad || around >= occluded_neighbours) ? kNoMatch : kInconsistent;
	else if (bad && around > 0 && !PartlyMatches(int2(id.xy) * 8, f.xy, noise))
		check = kNoMatch;
	uint ignored;
	if (check != kConsistent)
		stats_out.InterlockedAdd(stats_offset, 1u, ignored);
	uint poor_offset = stats_offset == kStatsChecked ? kStatsPoor : kStatsBackPoor;
	if (bad)
		stats_out.InterlockedAdd(poor_offset, 1u, ignored);
	stats_out.InterlockedAdd(poor_offset + 4, 1u, ignored);
	field_out[id.xy] = int4(f.xy, (int)(cost | (check << 16)), f.w);
}

// The vector most of this field's consistent blocks lie near in a square of fill_window x fill_window positions `stride` blocks
// apart, centred on `block`. The first 8 different vectors of the square's consistent positions (in scan order) are the
// candidates; each counts the positions whose vector is within same_motion of it (its cluster), and the candidate with the
// largest cluster wins (on a tie the one more positions have exactly, then the first). A background whose motion is not a
// whole pixel, or that zooms or turns, is split between neighbouring vectors and a rigid object is not: counting clusters
// keeps the background together, and the later different vectors still count in the clusters of the candidates near them.
// Two passes over the square, the candidates' counts held in registers (unrolled, never indexed at run time). Returns the
// cluster's size (0: none) and the vector in `mode`.
uint WindowMode(int2 block, int stride, out int2 mode)
{
	int2 candidates[8] = {int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0)};
	uint near_count[8] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
	uint exact_count[8] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
	uint n = 0;
	mode = int2(0, 0);
	int reach = fill_window / 2;
	int positions = fill_window * fill_window;
	[loop] for (int i = 0; i < positions && n < 8; ++i) {
		int2 p = block + (int2(i % fill_window, i / fill_window) - reach) * stride;
		if (any(p < 0) || any(p >= int2(full_blocks)))
			continue;
		int4 f = field_in.Load(int3(p, 0));
		if (FieldCheck(f) != kConsistent)
			continue;
		bool seen = false;
		[unroll] for (uint k = 0; k < 8; ++k)
			seen = seen || (k < n && all(f.xy == candidates[k]));
		if (seen)
			continue;
		[unroll] for (uint m = 0; m < 8; ++m) {
			if (m == n)
				candidates[m] = f.xy;
		}
		++n;
	}
	if (n == 0)
		return 0;
	[loop] for (int j = 0; j < positions; ++j) {
		int2 q = block + (int2(j % fill_window, j / fill_window) - reach) * stride;
		if (any(q < 0) || any(q >= int2(full_blocks)))
			continue;
		int4 g = field_in.Load(int3(q, 0));
		if (FieldCheck(g) != kConsistent)
			continue;
		[unroll] for (uint k = 0; k < 8; ++k) {
			near_count[k] += (k < n && SameMotion(g.xy, candidates[k])) ? 1u : 0u;
			exact_count[k] += (k < n && all(g.xy == candidates[k])) ? 1u : 0u;
		}
	}
	uint best = 0;
	uint best_exact = 0;
	[unroll] for (uint k = 0; k < 8; ++k) {
		if (k < n && (near_count[k] > best || (near_count[k] == best && exact_count[k] > best_exact))) {
			best = near_count[k];
			best_exact = exact_count[k];
			mode = candidates[k];
		}
	}
	return best;
}

// The fill vector of a block with no true match: the motion most of the area around it shows. A two-frame picture cannot
// tell which of two layers is in front at an occlusion (the background covered by an object, or the object sliding under the
// background, explain both frames alike), so the background is taken to be the layer that most of the area around the block
// shows: the most common consistent vector of this field in a square of fill_window x fill_window positions fill_stride
// blocks apart (an area larger than a moving object, so that a block beside the object still sees mostly what surrounds
// it); when that square has none, the same square twice as wide; zero when nothing near is consistent. Local, so two
// motions of the picture each keep their own background, and nothing flips between pairs.
int2 LocalFill(int2 block)
{
	int2 fill = int2(0, 0);
	int stride = fill_stride;
	[loop] for (int square = 0; square < 2; ++square) { // one copy of WindowMode: the compiler takes long over each
		int2 mode;
		if (WindowMode(block, stride, mode) > 0) {
			fill = mode;
			break;
		}
		stride *= 2;
	}
	return fill;
}

// The forward-backward check, third stage, one direction: the fill. Each block of the checked field (field_in) with no true
// match takes its fill vector (LocalFill), marked filled, with that vector's mean-removed sum and no brightness change;
// every other block is kept as it is. Counted at stats_offset + 4.
[numthreads(8, 8, 1)]
void cs_fill(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_in.Load(int3(id.xy, 0));
	uint cost = FieldCost(f);
	uint check = FieldCheck(f);
	if (check == kNoMatch) {
		int2 fill = LocalFill(int2(id.xy));
		float change;
		cost = BlockCost(int2(id.xy) * 8, fill, change);
		f = int4(fill, 0, asint(0.0));
		check = kFilled;
		uint ignored;
		stats_out.InterlockedAdd(stats_offset + 4, 1u, ignored);
	}
	field_out[id.xy] = int4(f.xy, (int)(cost | (check << 16)), f.w);
}

// The layer of a pixel (cs_layers), and where the warp finds its entry (PixelEntry): kLayerBlock, or 1 + one of the block's
// kCandidateVectors candidates (alternate entry 0 to kCandidateVectors - 1), or kLayerFilled (the last alternate entry).
static const uint kLayerBlock = 0;         // the block's own entry as it is (a block that does not straddle two motions)
static const int kCandidateVectors = 9;    // the block's own vector and its 8 neighbours' (kSteps)
static const uint kLayerFilled = 1 + kCandidateVectors; // none fits: content the other frame does not show (the fill vector)
static const int kAlternates = kCandidateVectors + 1;   // alternate entries a block (cs_layers' field_out is that many times as
							 // wide as the grid)

// How badly the 3 by 3 window around `pixel` of luma_a matches luma_b moved by the vector v, the brightness change `change`
// taken off: the sum of the absolute differences of its 9 brightnesses from luma_b sampled bilinearly at the places v takes them
// to, moved together by the best of nine offsets (a half pixel or none, across and down), so that content whose motion is
// within half a pixel of v matches too (Performance Mode, plan 20: the plain offset only). `plain` gets the sum with no offset.
float WindowMismatch(int2 pixel, int2 v, float change, out float plain)
{
	int2 last = int2(full_size) - 1;
	float b[25]; // luma_b's 5 by 5 around pixel + v
	[unroll] for (int i = 0; i < 25; ++i)
		b[i] = luma_b.Load(int3(clamp(pixel + v + int2(i % 5 - 2, i / 5 - 2), int2(0, 0), last), 0));
	float a[9];
	[unroll] for (int k = 0; k < 9; ++k)
		a[k] = luma_a.Load(int3(clamp(pixel + int2(k % 3 - 1, k / 3 - 1), int2(0, 0), last), 0)) + change;
	float best = 1e30;
	plain = 0.0;
	[unroll] for (int s = 0; s < 9; ++s) {
		// In Performance Mode (plan 20) only the plain offset (s = 4); s is known in each unrolled pass, so the test folds
		// away for s = 4.
		if (half_pixel != 0u || s == 4) {
			// The offset in half pixels, -1 to 1 each way; a sample at window position k lies between b's columns c0 and
			// c0 + 1 (rows r0 and r0 + 1), each weighted a half for an offset, or at c0 (r0) alone for none.
			int ox = s % 3 - 1;
			int oy = s / 3 - 1;
			float sum = 0.0;
			[unroll] for (int k = 0; k < 9; ++k) {
				int c0 = 2 + k % 3 - 1 + (ox < 0 ? -1 : 0);
				int r0 = 2 + k / 3 - 1 + (oy < 0 ? -1 : 0);
				float wx = ox != 0 ? 0.5 : 0.0;
				float wy = oy != 0 ? 0.5 : 0.0;
				float top = lerp(b[r0 * 5 + c0], b[r0 * 5 + min(c0 + 1, 4)], wx);
				float bottom = lerp(b[min(r0 + 1, 4) * 5 + c0], b[min(r0 + 1, 4) * 5 + min(c0 + 1, 4)], wx);
				sum += abs(a[k] - lerp(top, bottom, wy));
			}
			best = min(best, sum);
			if (s == 4)
				plain = sum;
		}
	}
	return best;
}

groupshared int4 gs_entries[kCandidateVectors]; // the block's own entry (0) and its 8 neighbours' (1 to 8; kSteps)
groupshared uint gs_inside[kCandidateVectors];  // whether that block lies inside the grid
groupshared uint gs_well;                       // the quarters the block's own vector matches well
groupshared int2 gs_fill;                       // the block's fill vector
groupshared float gs_a[64];                     // the block's brightnesses
groupshared float gs_d[kCandidateVectors * 64]; // their differences with each candidate vector
groupshared float gs_quarter_change[kCandidateVectors * 4]; // each candidate's brightness change in each quarter
groupshared uint gs_quarter_exact[kCandidateVectors * 4];   // whether it matches that quarter exactly

// The layer of each pixel of a finished field's frame (one group a block, one thread a pixel; field_in: the finished field;
// luma_a and luma_b: the brightness of the frame it starts from and of the one it goes to), so that the warp can tell where a
// pixel's content is seen by the motion of the pixel, not of its block. A block straddling an object's edge off the block grid
// holds two motions, and covered or uncovered content as well, under one vector (the object's, the background's, or a
// compromise). A block that borders a block of another motion (not within same_motion) and whose own vector does not match all
// four of its quarters well (PartlyMatches' rule) offers each of its pixels its own vector and every other vector of its 8
// neighbours (each vector once, from the entry that the check found most consistent: consistent, then inconsistent, then
// filled; then the one whose match costs least); a pixel takes the one under which the 3 by 3 window around it matches best
// (WindowMismatch, Performance Mode, plan 20: the plain offset only; on a tie the least plain sum, then the first), if that is
// at most window_factor times the window's share of BadFloor (9 of its 64 pixels); when none matches that well, the block's
// fill vector (LocalFill) marked filled: content the other frame does not show there (cs_layer_check then checks each pixel's
// vector against the other frame). A vector's
// brightness change is that of the neighbour of the same motion whose match costs least (a block of one motion, as a rule; a
// block straddling an edge has a brightness change of neither part); for the block's own vector when no neighbour has its
// motion, that of the block's quarters it matches exactly (ExactParts' rule: quarters with detail, within exact_fraction of the
// quarter's variation or a quarter of noise_factor times the pair's noise cost), else its entry's own. Into field_out the
// block's kAlternates entries; into layer_out each pixel's layer (kLayerBlock for every pixel of any other block).
[numthreads(8, 8, 1)]
void cs_layers(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
	int2 block = int2(group.xy);
	int2 origin = block * 8;
	int2 pixel = origin + int2(local.xy);
	int2 last = int2(full_size) - 1;
	uint noise = PairNoise();
	if (index < (uint)kCandidateVectors) {
		int2 n = index == 0 ? block : block + kSteps[index - 1];
		gs_inside[index] = (all(n >= 0) && all(n < int2(full_blocks))) ? 1u : 0u;
		gs_entries[index] = field_in.Load(int3(clamp(n, int2(0, 0), int2(full_blocks) - 1), 0));
	}
	GroupMemoryBarrierWithGroupSync();
	int4 own = gs_entries[0];
	bool edge = false;
	[unroll] for (int e = 1; e < kCandidateVectors; ++e)
		edge = edge || (gs_inside[e] != 0u && !SameMotion(gs_entries[e].xy, own.xy));
	if (!edge) { // the same for every thread of the group, so no thread waits at a barrier below for one that has returned
		if (all(pixel <= last))
			layer_out[pixel] = kLayerBlock;
		return;
	}
	if (index == 9)
		gs_well = QuarterMask(origin, own.xy, part_fraction, BadFloor(noise) / 4.0, -1.0);
	// Which entries offer their vector: inside the grid, and no other entry of the same vector found more consistent (or as
	// consistent with a match that costs less, or as much and earlier). Each entry's brightness change: that of the neighbour of
	// the same motion whose match costs least (a block of one motion, as a rule); none for the block's own vector when no
	// neighbour has its motion.
	bool offers[kCandidateVectors];
	float neighbour_change[kCandidateVectors];
	bool have_change[kCandidateVectors];
	[unroll] for (int c = 0; c < kCandidateVectors; ++c) {
		bool first = gs_inside[c] != 0u;
		uint least = 0xffffffffu;
		neighbour_change[c] = 0.0;
		have_change[c] = false;
		[unroll] for (int o = 0; o < kCandidateVectors; ++o) {
			uint check_o = FieldCheck(gs_entries[o]);
			uint check_c = FieldCheck(gs_entries[c]);
			uint cost_o = FieldCost(gs_entries[o]);
			uint cost_c = FieldCost(gs_entries[c]);
			bool better = check_o < check_c || (check_o == check_c && (cost_o < cost_c || (cost_o == cost_c && o < c)));
			first = first && !(o != c && gs_inside[o] != 0u && all(gs_entries[o].xy == gs_entries[c].xy) && better);
			if (o > 0 && gs_inside[o] != 0u && SameMotion(gs_entries[o].xy, gs_entries[c].xy) && cost_o < least) {
				least = cost_o;
				neighbour_change[c] = FieldChange(gs_entries[o]);
				have_change[c] = true;
			}
		}
		offers[c] = first;
	}
	GroupMemoryBarrierWithGroupSync();
	if (gs_well == 15u) { // the own vector matches every quarter well: not a block that straddles two motions (every thread)
		if (all(pixel <= last))
			layer_out[pixel] = kLayerBlock;
		return;
	}
	float a = luma_a.Load(int3(min(pixel, last), 0));
	gs_a[index] = a;
	[unroll] for (int d = 0; d < kCandidateVectors; ++d)
		gs_d[d * 64 + index] = luma_b.Load(int3(clamp(pixel + gs_entries[d].xy, int2(0, 0), last), 0)) - a;
	GroupMemoryBarrierWithGroupSync();
	if (index < (uint)kCandidateVectors * 4u) {
		int k = (int)index % 4;
		int base = (int)index / 4 * 64;
		float sum_a = 0.0;
		float sum_d = 0.0;
		[unroll] for (int i = 0; i < 16; ++i) {
			int p = ((k / 2) * 4 + i / 4) * 8 + (k % 2) * 4 + i % 4;
			sum_a += gs_a[p];
			sum_d += gs_d[base + p];
		}
		float mean_a = sum_a / 16.0;
		float mean_d = sum_d / 16.0;
		float cost = 0.0;
		float variation = 0.0;
		[unroll] for (int j = 0; j < 16; ++j) {
			int p = ((k / 2) * 4 + j / 4) * 8 + (k % 2) * 4 + j % 4;
			cost += abs(gs_d[base + p] - mean_d);
			variation += abs(gs_a[p] - mean_a);
		}
		gs_quarter_change[index] = mean_d;
		// ExactParts' rule: a quarter with detail (ExactLeastVariation) within exact_fraction of its variation or the noise's floor.
		gs_quarter_exact[index] = variation > ExactLeastVariation(noise) &&
					  cost <= max(noise_factor * (float)noise / 4.0, exact_fraction * variation) ? 1u : 0u;
	} else if (index == 63u) {
		// The fill vector (two window scans whose loops wait on their loads) only for a block that straddles two motions, on a
		// thread the quarters leave idle (kCandidateVectors * 4 < 64: frame_generator.cpp checks it); the barrier below
		// publishes it before thread 0 writes the alternate entries.
		gs_fill = LocalFill(block);
	}
	GroupMemoryBarrierWithGroupSync();
	if (any(pixel > last))
		return;
	float limit = window_factor * 9.0 * BadFloor(noise) / 64.0;
	float changes[kCandidateVectors];
	uint layer = kLayerFilled;
	float best = 1e30;
	float best_plain = 1e30;
	// The count from the constants, at most the arrays' size (an index past a local array's end is undefined).
	[loop] for (int v = 0; v < (int)min(layer_candidates, (uint)kCandidateVectors); ++v) {
		float sum = 0.0;
		uint exact = 0;
		[unroll] for (int q = 0; q < 4; ++q) {
			sum += gs_quarter_exact[v * 4 + q] != 0u ? gs_quarter_change[v * 4 + q] : 0.0;
			exact += gs_quarter_exact[v * 4 + q];
		}
		changes[v] = have_change[v] ? neighbour_change[v] : (exact > 0 ? sum / (float)exact : FieldChange(own));
		if (!offers[v])
			continue;
		float plain;
		float mismatch = WindowMismatch(pixel, gs_entries[v].xy, changes[v], plain);
		if (mismatch <= limit && (mismatch < best || (mismatch == best && plain < best_plain))) {
			best = mismatch;
			best_plain = plain;
			layer = 1u + (uint)v;
		}
	}
	layer_out[pixel] = layer;
	if (index == 0) {
		int x = block.x * kAlternates;
		[unroll] for (int w = 0; w < kCandidateVectors; ++w)
			field_out[int2(x + w, block.y)] = int4(gs_entries[w].xy, gs_entries[w].z, asint(changes[w]));
		field_out[int2(x + kCandidateVectors, block.y)] = int4(gs_fill, (int)(kFilled << 16), asint(0.0));
	}
}

// The entry of a finished field (`layers` and `alternates`: its pixels' layers and its blocks' alternate entries, cs_layers)
// under a position of its frame, clamped to the frame, and whether the position is inside it: the entry of the pixel's layer
// (the block's own entry for kLayerBlock).
int4 PixelEntry(Texture2D<int4> field, Texture2D<uint> layers, Texture2D<int4> alternates, float2 q, out bool inside)
{
	inside = all(q >= 0.0) && all(q < float2(full_size));
	int2 block = clamp(int2(floor(q / 8.0)), int2(0, 0), int2(full_blocks) - 1);
	uint layer = layers.Load(int3(clamp(int2(floor(q)), int2(0, 0), int2(full_size) - 1), 0));
	int4 entry;
	if (layer == kLayerBlock)
		entry = field.Load(int3(block, 0));
	else
		entry = alternates.Load(int3(block.x * kAlternates + (int)layer - 1, block.y, 0));
	return entry;
}

// The forward-backward check of the pixels cs_layers gave a vector (one thread a pixel; layers_t and alternates_t: this
// direction's layers as cs_layers made them and its alternate entries; field_other, layers_back and alternates_back: the
// other direction's finished field, its layers as cs_layers made them and its alternate entries), into layer_out. A pixel
// whose vector v takes it inside the other frame, where neither the other direction's entry under that place nor the entry a
// pixel across or down from it moves back with v (within same_motion), is content the other frame does not show there: it is
// filled (a 3 by 3 window of content that one frame covers can match some neighbour's vector by chance, most easily on a
// smooth area, but the other frame's pixels there do not move back with it). Every other pixel keeps its layer.
static const int2 kCross[5] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};

[numthreads(8, 8, 1)]
void cs_layer_check(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_size.x || id.y >= full_size.y)
		return;
	uint layer = layers_t.Load(int3(id.xy, 0));
	if (layer == kLayerBlock || layer == kLayerFilled) {
		layer_out[id.xy] = layer;
		return;
	}
	int2 block = int2(id.xy) / 8;
	int2 v = alternates_t.Load(int3(block.x * kAlternates + (int)layer - 1, block.y, 0)).xy;
	float2 q = float2(id.xy) + 0.5 + float2(v);
	bool answered = false;
	bool inside = false;
	[unroll] for (int i = 0; i < 5; ++i) {
		bool in_frame;
		int4 back = PixelEntry(field_other, layers_back, alternates_back, q + float2(kCross[i]), in_frame);
		inside = inside || (i == 0 && in_frame);
		answered = answered || (in_frame && SameMotion(back.xy, -v));
	}
	layer_out[id.xy] = (inside && !answered) ? kLayerFilled : layer;
}
)";

// The frame at t: the splats and the warp.
const char kFrameKernels[] = R"(
// A cell's block key: the vector, in `field`, of the block the key names; false for an empty cell.
bool KeyVector(Texture2D<uint> keys, Texture2D<int4> field, int2 cell, out int2 v)
{
	v = int2(0, 0);
	uint key = keys.Load(int3(clamp(cell, int2(0, 0), int2(full_blocks) - 1), 0));
	if (key == kNoBlock)
		return false;
	uint index = key & 0xfffffu;
	v = field.Load(int3(int2(index % full_blocks.x, index / full_blocks.x), 0)).xy;
	return true;
}

// Where a finished field's blocks are when they have moved t of their vectors (the forward field at the frame's t: A's
// blocks at that moment; the backward field at 1 - t: B's blocks at it): each block's centre moves and the block claims
// the cell under it. Of the blocks that claim one cell, the one whose match is best wins (content seen in both frames; a
// block the forward-backward check did not find consistent loses to any that it did). A key is the block's rank (a quarter
// of its mean-removed sum, at most 4094; 4095 for a block not found consistent) above its index (20 bits), so the
// smallest key wins.
[numthreads(8, 8, 1)]
void cs_splat(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_final.Load(int3(id.xy, 0));
	float2 centre = BlockCentre(id.xy) + t * float2(f.xy);
	int2 cell = int2(floor(centre / 8.0));
	if (cell.x < 0 || cell.y < 0 || cell.x >= (int)full_blocks.x || cell.y >= (int)full_blocks.y)
		return;
	uint rank = FieldCheck(f) == kConsistent ? min(FieldCost(f) >> 2, 4094u) : 4095u;
	uint key = (rank << 20) | ((id.y * full_blocks.x + id.x) & 0xfffffu);
	uint ignored;
	InterlockedMin(keys_out[uint2(cell)], key, ignored);
}

// A sample of a frame at a position in pixels (pixel k's centre at k + 0.5): bilinear, clamped at the edges.
float3 SampleAt(Texture2D<float4> tex, float2 p)
{
	return tex.SampleLevel(linear_clamp, p / float2(full_size), 0).rgb;
}


// The finished forward field's entry under a position of A (PixelEntry), and the finished backward field's under one of B.
int4 ForwardUnder(float2 q, out bool inside)
{
	return PixelEntry(field_final, layers_t, alternates_t, q, inside);
}

int4 BackwardUnder(float2 q, out bool inside)
{
	return PixelEntry(field_other, layers_back, alternates_back, q, inside);
}

// The cells whose splatted blocks offer a pixel their vectors: its own, the four beside it, then the four at its corners.
static const int kCellCount = 9;
static const int2 kCells[kCellCount] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1), int2(-1, -1), int2(1, -1),
				       int2(-1, 1), int2(1, 1)};
static const int kCandidates = 2 * kCellCount + 3; // CandidateVector's count

// A pixel's candidate vector i (from A to B; cs_warp), kCandidates of them: first the A blocks at t at its cell and the
// eight cells around it (kCells; the forward splat); then the B blocks there (the backward splat), reversed; then zero; then
// the vectors of A's entry and of B's entry (reversed) under the pixel itself (PixelEntry: the fill vector of a block with no
// true match is the motion of the background around it, so the content under p offers it there, and a pixel of a block that
// straddles two motions offers its own). The corner cells matter beside an
// object's corner, where a block that straddles the object's edge carries the background's vector and the nearest block of
// the object lands diagonally. False for an empty cell.
bool CandidateVector(int i, float2 p, int2 cell, out int2 v)
{
	v = int2(0, 0);
	bool inside;
	if (i < kCellCount)
		return KeyVector(keys_t, field_final, cell + kCells[i], v);
	if (i < 2 * kCellCount) {
		bool have = KeyVector(keys_back, field_other, cell + kCells[i - kCellCount], v);
		v = -v;
		return have;
	}
	if (i == 2 * kCellCount + 1)
		v = ForwardUnder(p, inside).xy;
	else if (i == 2 * kCellCount + 2)
		v = -BackwardUnder(p, inside).xy;
	return true;
}

// The best agreement (in levels of 255, red, green and blue in sum, the moving content's brightness change taken off) between
// a sample `seen` of one frame at q and content of the other frame that some candidate vector w other than v moves onto q:
// from_a, B's sample `seen` at q against A at q - w, where A's entry there (PixelEntry) moves with w; otherwise A's sample
// `seen` at q against B at q + w, where B's entry there moves back with w. 1e30 when no candidate gives one.
float OtherMotionAgreement(float2 p, int2 cell, int2 v, float2 q, float3 seen, bool from_a)
{
	float best = 1e30;
	[loop] for (int i = 0; i < kCandidates; ++i) {
		int2 w;
		if (!CandidateVector(i, p, cell, w) || SameMotion(w, v))
			continue;
		bool inside;
		if (from_a) {
			float2 r = q - float2(w);
			int4 f = ForwardUnder(r, inside);
			if (!inside || !SameMotion(f.xy, w))
				continue;
			float3 d = abs(seen - SampleAt(frame_a, r) - FieldChange(f) / 255.0);
			best = min(best, (d.r + d.g + d.b) * 255.0);
		} else {
			float2 r = q + float2(w);
			int4 f = BackwardUnder(r, inside);
			if (!inside || !SameMotion(f.xy, -w))
				continue;
			float3 d = abs(SampleAt(frame_b, r) - seen + FieldChange(f) / 255.0);
			best = min(best, (d.r + d.g + d.b) * 255.0);
		}
	}
	return best;
}

// The picture at t. On a scene cut, A as it is. Otherwise each pixel p tries its candidate vectors (CandidateVector). For a
// vector v it takes a sample of A at p - t v and one of B at p + (1 - t) v, and asks where the content they show is seen: in
// A when the finished forward field's entry under the sample (PixelEntry: the pixel's own in a block that straddles two
// motions, its block's elsewhere) moves with v (within same_motion), in B when the finished backward field's entry under
// its sample moves back with v (a sample outside the frame is seen nowhere). Then:
// - seen in both (neither block filled): the two samples are compared once the brightness change is taken off (the change
//   of A's block, or of B's), and those that agree best are mixed by t, so a fade comes out as A plus t times the change;
// - covered, seen in A only: A's sample alone, with the vector of the A block that is there. Ranked: A's block filled (its
//   content has no match in B, whatever B's side says), then not answered by the backward field, then answered (B's side
//   misses it only because a block of B straddles two motions); within a rank the vector nearest the block's own wins;
// - uncovered, seen in B only: the same for B's sample and B's block.
// The order: samples seen in both that agree well (within agree_well, or more with grain: true content seen in both frames
// agrees almost exactly, or within the grain); covered or uncovered content of a block that is filled or that the other
// field does not answer (the better rank; at equal ranks the nearer frame's); samples seen in both that agree (within agree:
// two samples of a smooth area also agree that loosely by chance, where blocks that straddle an object's edge point at the
// wrong layer); covered or uncovered content of answered blocks; samples seen in both that do not agree; then the best
// agreement of any vector mixed, or the nearer frame's sample. The first vector of the list wins a tie. Samples seen in both
// that do not agree happen at an object's edge where a block straddles two motions and gives the sample of the other one;
// the pixel then decides (OtherMotionAgreement): when B's sample is content that another candidate motion brings from A, A's
// content is covered there and A's sample is shown; when A's sample is content that another motion takes on into B, B's
// content was uncovered and B's sample is shown (the better agreement of the two, when within agree); otherwise the two are
// mixed by t.
[numthreads(8, 8, 1)]
void cs_warp(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_size.x || id.y >= full_size.y)
		return;
	if (SceneCut()) {
		color_out[id.xy] = float4(frame_a.Load(int3(id.xy, 0)).rgb, 1.0);
		return;
	}
	float2 p = float2(id.xy) + 0.5;
	int2 cell = int2(id.xy) / 8;
	int rank_step = same_motion + 1; // a rank is rank_step times the class plus a distance of at most same_motion
	// Two samples agree well within agree_well, or with grain within agree_noise times the pair's noise per pixel (at most
	// agree): two grainy samples of the same content differ by about the grain.
	float agree_well_now = min(agree, max(agree_well, agree_noise * (float)stats_in.Load(kStatsNoise) / 64.0));
	float both_error = 1e30;
	float3 both_a = float3(0.0, 0.0, 0.0);
	float3 both_b = float3(0.0, 0.0, 0.0);
	int2 both_v = int2(0, 0);
	float any_error = 1e30;
	float3 any_a = float3(0.0, 0.0, 0.0);
	float3 any_b = float3(0.0, 0.0, 0.0);
	int covered_rank = 1000; // rank_step times the class plus the distance from the block's own vector; 1000: none
	float3 covered_a = float3(0.0, 0.0, 0.0);
	int uncovered_rank = 1000;
	float3 uncovered_b = float3(0.0, 0.0, 0.0);
	[loop] for (int i = 0; i < kCandidates; ++i) {
		int2 v;
		if (!CandidateVector(i, p, cell, v))
			continue;
		float2 qa = p - t * float2(v);
		float2 qb = p + (1.0 - t) * float2(v);
		bool in_a, in_b;
		int4 fa = ForwardUnder(qa, in_a);
		int4 fb = BackwardUnder(qb, in_b);
		bool seen_a = in_a && SameMotion(fa.xy, v);
		bool seen_b = in_b && SameMotion(fb.xy, -v);
		bool filled_a = seen_a && FieldCheck(fa) == kFilled;
		bool filled_b = seen_b && FieldCheck(fb) == kFilled;
		float change = seen_a ? FieldChange(fa) : (seen_b ? -FieldChange(fb) : 0.0);
		float3 a = SampleAt(frame_a, qa);
		float3 b = SampleAt(frame_b, qb);
		float3 d = abs(b - a - change / 255.0);
		float e = d.r + d.g + d.b;
		if (seen_a && seen_b && !filled_a && !filled_b) {
			if (e < both_error) {
				both_error = e;
				both_a = a;
				both_b = b;
				both_v = v;
			}
		} else {
			// Covered or uncovered: rank_step times the class (0 filled, 1 not answered, 2 answered) plus the distance
			// from the block's own vector (at most same_motion, since the block moves with v).
			if (seen_a && (filled_a || !filled_b)) {
				int rank = rank_step * (filled_a ? 0 : (FieldCheck(fa) == kInconsistent ? 1 : 2)) + abs(fa.x - v.x) + abs(fa.y - v.y);
				if (rank < covered_rank) {
					covered_rank = rank;
					covered_a = a;
				}
			}
			if (seen_b && (filled_b || !filled_a)) {
				int rank = rank_step * (filled_b ? 0 : (FieldCheck(fb) == kInconsistent ? 1 : 2)) + abs(fb.x + v.x) + abs(fb.y + v.y);
				if (rank < uncovered_rank) {
					uncovered_rank = rank;
					uncovered_b = b;
				}
			}
		}
		if (e < any_error) {
			any_error = e;
			any_a = a;
			any_b = b;
		}
	}
	bool covered = covered_rank < 1000;
	bool uncovered = uncovered_rank < 1000;
	if (covered && uncovered) {
		// Both kinds: the better rank, at equal ranks the nearer frame's.
		if (covered_rank / rank_step != uncovered_rank / rank_step)
			covered = covered_rank / rank_step < uncovered_rank / rank_step;
		else
			covered = t < 0.5;
		uncovered = !covered;
	}
	float3 colour;
	bool single = covered || uncovered;
	int single_class = covered ? covered_rank / rank_step : (uncovered ? uncovered_rank / rank_step : 3);
	float3 single_colour = covered ? covered_a : uncovered_b;
	if (both_error * 255.0 <= agree_well_now) {
		colour = lerp(both_a, both_b, t);
	} else if (single && single_class <= 1) {
		colour = single_colour;
	} else if (both_error * 255.0 <= agree) {
		colour = lerp(both_a, both_b, t);
	} else if (single) {
		colour = single_colour;
	} else if (both_error < 1e30) {
		float2 qa = p - t * float2(both_v);
		float2 qb = p + (1.0 - t) * float2(both_v);
		float hidden_in_b = OtherMotionAgreement(p, cell, both_v, qb, both_b, true);
		float hidden_in_a = OtherMotionAgreement(p, cell, both_v, qa, both_a, false);
		if (hidden_in_b <= agree && hidden_in_b <= hidden_in_a)
			colour = both_a;
		else if (hidden_in_a <= agree)
			colour = both_b;
		else
			colour = lerp(both_a, both_b, t);
	} else if (any_error * 255.0 <= agree) {
		colour = lerp(any_a, any_b, t);
	} else {
		colour = t < 0.5 ? any_a : any_b;
	}
	color_out[id.xy] = float4(colour, 1.0);
}
)";

} // namespace

// The text handed to the compiler: the prelude and every kernel.
std::string GeneratorSource()
{
	return std::string(kGeneratorPrelude) + kMotionKernels + kCheckKernels + kFrameKernels;
}

} // namespace yavcu
