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
	float lambda;        // the cost of one pixel away from the predicted vector, in units of a block's mean-removed sum
	float t;             // splat: how much of their vectors the blocks move; warp: the moment between A (0) and B (1)
	uint cut_block_sad;  // smooth, repair, fill: a block matches badly above this mean-removed sum, whatever its own variation
	float agree;         // warp: two samples agree when red, green and blue differ by at most this in sum (levels of 255)
	uint cut_tenths;     // warp: a scene cut when more than this many tenths of the blocks match badly
	uint2 full_size;     // down: the input level's size; vote, repair, fill, splat, warp: the frame's size
	uint2 full_blocks;   // vote, repair, fill, splat, warp: the frame's block grid
	uint median_keep_margin; // smooth, repair: a vector replaces a block's own only if its mean-removed sum is at most this much worse
	uint stats_offset;   // smooth, repair, fill: where this direction's counts go in the stats (bytes)
	float poor_fraction; // smooth, repair, fill: a block matches badly above this fraction of its own variation...
	uint poor_floor;     // ...when its mean-removed sum is also above this
	int same_motion;     // vote, repair, fill, warp: two vectors are the same motion when they differ by at most this (across plus down)
	int background_sign; // repair, fill: 1 for the forward field, -1 for the backward field (the background vector's direction)
	int vote_reach;      // vote, mode, repair, fill, warp: the largest vector part the vote counts (its square is 2 reach + 1 wide)
	uint occluded_neighbours; // fill: a block lies inside an occluded area when at least this many of its 8 neighbours are not answered
};
// A field (forward: A's blocks, vectors from A to B; backward: B's blocks, vectors from B to A) holds per block: xy the
// vector, z its mean-removed sum (bits 0 to 15) and, in a finished field, the forward-backward check (bits 16 and up), w the
// brightness change (the matched block's mean minus the block's own, a float's bits).
Texture2D<float4> frame_a : register(t0);   // luma: the frame; warp: A
Texture2D<float4> frame_b : register(t1);   // warp: B
Texture2D<float> luma_a : register(t2);     // down: the larger level; search, refine, smooth, repair, fill: the brightness of the frame the field starts from
Texture2D<float> luma_b : register(t3);     // search, refine, smooth, repair, fill: the brightness of the frame the field goes to
Texture2D<int4> field_in : register(t4);    // refine: the smaller level's smoothed field; smooth: the level's field as matched (or smoothed once);
					    // vote, repair: this direction's smoothed field; fill: this direction's repaired field
Texture2D<int4> field_final : register(t5); // splat: the field whose blocks move; warp: the finished forward field
Texture2D<uint> keys_t : register(t6);      // warp: where A's blocks are at t (a block key per cell; none: kNoBlock)
Texture2D<uint> keys_back : register(t7);   // warp: where B's blocks are at t
ByteAddressBuffer stats_in : register(t8);  // warp: the counts (0: forward blocks that match badly, 4: all blocks) and 16: the background
Texture2D<int4> field_other : register(t9); // vote, repair: the other direction's smoothed field; fill: its repaired field; warp: the finished backward field
RWTexture2D<float> luma_out : register(u0);
RWTexture2D<int4> field_out : register(u1);
RWTexture2D<uint> keys_out : register(u2);
RWByteAddressBuffer stats_out : register(u3);
RWTexture2D<unorm float4> color_out : register(u4);
RWByteAddressBuffer votes : register(u5);   // vote, mode: one count per vector of the vote's square
SamplerState linear_clamp : register(s0);

static const uint kNoBlock = 0xffffffff;
static const uint kNoCount = 0xffffffff; // smooth: stats_offset of a level whose blocks are not counted
// A finished field's check of a block.
static const uint kConsistent = 0;   // the other direction's field moves the content back with the same motion
static const uint kInconsistent = 1; // it does not; the block keeps its own vector
static const uint kFilled = 2;       // it does not, and the block has no true match: it takes the background's vector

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

// Whether a match with the mean-removed sum `cost` is a bad one for a block of the variation `variation`: above
// cut_block_sad whatever the block, or above poor_floor and above poor_fraction of the block's own variation (a true match
// takes away most of a block's variation, an unrelated block little of it, whatever the picture's contrast).
bool MatchesBadly(uint cost, uint variation)
{
	return cost > cut_block_sad || (cost > poor_floor && (float)cost > poor_fraction * (float)variation);
}

// A vector's cost: its mean-removed sum plus lambda for each pixel it lies away from the predicted vector (the doubled
// vector of the block's parent at the smaller level; zero at the smallest level). Among equal matches the one nearest the
// prediction wins: the flat inside of a moving object keeps the motion its edges show at the smaller levels, and a flat area
// where nothing moves stays still.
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
	return (uint)f.z >> 16;
}

float FieldChange(int4 f)
{
	return asfloat(f.w);
}

// The background's vector from the stats' packed vote result (its count above its index in the vote's square); zero when
// no block voted.
int2 BackgroundOf(uint packed)
{
	if ((packed >> 15) == 0)
		return int2(0, 0);
	int side = 2 * vote_reach + 1;
	int index = (int)(packed & 0x7fffu);
	return int2(index % side, index / side) - vote_reach;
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

// The smallest level: zero, then every vector up to `search` pixels each way (row by row), is tried for each block; the
// prediction is zero and the first of equal costs wins. One loop, so that the cost's code is made once.
[numthreads(8, 8, 1)]
void cs_search(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= blocks.x || id.y >= blocks.y)
		return;
	int2 origin = int2(id.xy) * 8;
	int side = 2 * search + 1;
	int2 best_v = int2(0, 0);
	uint best_sad = 0;
	float best_change = 0.0;
	float best_cost = 1e30;
	[loop] for (int i = -1; i < side * side; ++i) {
		int2 v = int2(0, 0);
		if (i >= 0)
			v = int2(i % side, i / side) - search;
		float change;
		uint sad = BlockCost(origin, v, change);
		float cost = Cost(sad, v, int2(0, 0));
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
// brightness change are stored; at the frame's size the blocks that match badly are counted at stats_offset (all blocks
// after them) for the scene-cut rule (kNoCount: not counted).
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
	if (MatchesBadly(sad, BlockVariation(int2(id.xy) * 8)))
		stats_out.InterlockedAdd(stats_offset, 1u, ignored);
	stats_out.InterlockedAdd(stats_offset + 4, 1u, ignored);
}
)";

// The forward-backward check: the vote for the background's vector, and each field's blocks that have no true match.
const char kCheckKernels[] = R"(
// Whether the other direction's field answers a block's vector v: the place in the other frame where the block's centre
// goes (centre + v) is inside the frame, and the other field's block there has the opposite vector (the same motion back).
bool Answered(uint2 block, int2 v)
{
	float2 c = float2(block) * 8.0 + 4.0 + float2(v);
	if (any(c < 0.0) || any(c >= float2(full_size)))
		return false;
	return SameMotion(field_other.Load(int3(int2(c / 8.0), 0)).xy, -v);
}

// The vote: each forward block (field_in) that the backward field (field_other) answers counts once for its vector.
[numthreads(8, 8, 1)]
void cs_vote(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int2 v = field_in.Load(int3(id.xy, 0)).xy;
	if (!Answered(id.xy, v))
		return;
	int2 c = clamp(v, -vote_reach, vote_reach) + vote_reach;
	uint ignored;
	votes.InterlockedAdd((uint)(c.y * (2 * vote_reach + 1) + c.x) * 4u, 1u, ignored);
}

// The background's vector: the vector with the most votes, the most common motion of what both frames show (a two-frame
// picture cannot tell which of two layers is in front at an occlusion; the background is taken to be the layer that most
// of the picture shows). Kept in the stats at 16 as its count (17 bits) above its index (15 bits); of equal counts the
// larger index wins. One thread per vector of the vote's square.
[numthreads(8, 8, 1)]
void cs_mode(uint3 id : SV_DispatchThreadID)
{
	uint side = (uint)(2 * vote_reach + 1);
	if (id.x >= side || id.y >= side)
		return;
	uint index = id.y * side + id.x;
	uint count = votes.Load(index * 4u);
	if (count == 0)
		return;
	uint ignored;
	stats_out.InterlockedMax(16, (min(count, 0x1ffffu) << 15) | index, ignored);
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

// The forward-backward check, first stage, one direction: the repair. A block of the smoothed field (field_in; luma_a and
// luma_b: the brightness of the frame it starts from and of the one it goes to) whose vector the other direction's field
// (field_other: the backward field smoothed, for the forward repair; the forward field repaired, for the backward one) does
// not answer takes the best of its eight neighbours' vectors and the background's that the other field answers and that the
// block matches with well (not badly) or, outside an occluded area, nearly as well as with its own vector (within
// median_keep_margin; inside an occluded area, where at least occluded_neighbours of its neighbours are not answered, its
// own match is one won by chance). So a block at the corner or edge of a moving object (a block that straddles two motions
// matches neither well), given a wrong prediction by the smaller levels, gets its neighbours' motion back, and so does a
// block of a still background given a far vector. A block whose content has no match finds no such vector: those the
// other field answers do not match it. Counted at stats_offset + 8.
[numthreads(8, 8, 1)]
void cs_repair(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_in.Load(int3(id.xy, 0));
	if (!Answered(id.xy, f.xy)) {
		int2 origin = int2(id.xy) * 8;
		uint variation = BlockVariation(origin);
		bool occluded = UnansweredAround(id.xy) >= occluded_neighbours;
		uint own = FieldCost(f);
		int2 background = BackgroundOf(stats_out.Load(16)) * background_sign;
		int2 best_v = int2(0, 0);
		uint best_cost = 0xffffffffu;
		float best_change = 0.0;
		[loop] for (int i = 0; i < 9; ++i) {
			int2 v = background; // i = 4: the background's vector in place of the block's own
			if (i != 4)
				v = field_in.Load(int3(clamp(int2(id.xy) + int2(i % 3 - 1, i / 3 - 1), int2(0, 0), int2(full_blocks) - 1), 0)).xy;
			if (!Answered(id.xy, v))
				continue;
			float change;
			uint c = BlockCost(origin, v, change);
			if (c < best_cost && ((!occluded && c <= own + median_keep_margin) || !MatchesBadly(c, variation))) {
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

// The forward-backward check, second stage, one direction: the repaired field (field_in) against the other direction's
// repaired field (field_other), into the finished field. A block whose vector the other field answers is consistent: its
// content is seen in both frames. A block it does not answer:
// - takes the background's vector, consistent, when the other field answers that and the block matches it well;
// - takes the background's vector, marked filled, with no brightness change, when it has no true match: content that the
//   other frame covers or that leaves the frame (the place where it would go with the background's vector is outside the
//   frame, or shows something the other field moves otherwise, or something that does not look like it), which so does not
//   keep a vector it won by chance. No true match: the block matches badly, or it lies inside an occluded area (at least
//   occluded_neighbours of its eight neighbours are not answered either);
// - otherwise keeps its vector, marked inconsistent.
// Counted at stats_offset (not answered), + 4 (filled) and + 8 (repaired).
[numthreads(8, 8, 1)]
void cs_fill(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_in.Load(int3(id.xy, 0));
	uint cost = FieldCost(f);
	uint check = kConsistent;
	if (!Answered(id.xy, f.xy)) {
		uint ignored;
		stats_out.InterlockedAdd(stats_offset, 1u, ignored);
		int2 origin = int2(id.xy) * 8;
		uint variation = BlockVariation(origin);
		int2 background = BackgroundOf(stats_out.Load(16)) * background_sign;
		float change = 0.0;
		uint background_cost = 0xffffffffu;
		if (Answered(id.xy, background))
			background_cost = BlockCost(origin, background, change);
		if (background_cost != 0xffffffffu && !MatchesBadly(background_cost, variation)) {
			f = int4(background, 0, asint(change));
			cost = background_cost;
			stats_out.InterlockedAdd(stats_offset + 8, 1u, ignored);
		} else if (MatchesBadly(cost, variation) || UnansweredAround(id.xy) >= occluded_neighbours) {
			f.xy = background;
			f.w = asint(0.0);
			check = kFilled;
			stats_out.InterlockedAdd(stats_offset + 4, 1u, ignored);
		} else {
			check = kInconsistent;
		}
	}
	field_out[id.xy] = int4(f.xy, (int)(cost | (check << 16)), f.w);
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
	float2 centre = float2(id.xy) * 8.0 + 4.0 + t * float2(f.xy);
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

// The finished field's block under a position of its frame (clamped to the grid), and whether the position is inside it.
int4 FieldUnder(Texture2D<int4> field, float2 q, out bool inside)
{
	inside = all(q >= 0.0) && all(q < float2(full_size));
	return field.Load(int3(clamp(int2(floor(q / 8.0)), int2(0, 0), int2(full_blocks) - 1), 0));
}

static const int2 kCells[5] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};

// The picture at t. On a scene cut, A as it is. Otherwise each pixel p tries vectors from A to B: those of the A blocks at
// its cell and at the four cells beside it at t (the forward splat), those of the B blocks there (the backward splat,
// reversed), zero and the background's. For a vector v it takes a sample of A at p - t v and one of B at p + (1 - t) v,
// and asks where the content they show is seen: in A when the finished forward field moves A's block under the sample
// with v (within same_motion), in B when the finished backward field moves B's block under its sample back with v (a sample
// outside the frame is seen nowhere). Then:
// - seen in both (neither block filled): the two samples are compared once the brightness change is taken off (the change
//   of A's block, or of B's), and those that agree best are mixed by t, so a fade comes out as A plus t times the change;
// - covered, seen in A only: A's sample alone, with the vector of the A block that is there. Ranked: A's block filled (its
//   content has no match in B, whatever B's side says), then not answered by the backward field, then answered (B's side
//   misses it only because a block of B straddles two motions); within a rank the vector nearest the block's own wins;
// - uncovered, seen in B only: the same for B's sample and B's block.
// The order: samples seen in both that agree; covered or uncovered content (the better rank; at equal ranks the nearer
// frame's); samples seen in both that do not agree (mixed by t); then the best agreement of any vector mixed, or the
// nearer frame's sample. The first vector of the list wins a tie.
[numthreads(8, 8, 1)]
void cs_warp(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_size.x || id.y >= full_size.y)
		return;
	uint poor = stats_in.Load(0);
	uint counted = max(stats_in.Load(4), 1u);
	if (poor * 10u > counted * cut_tenths) {
		color_out[id.xy] = float4(frame_a.Load(int3(id.xy, 0)).rgb, 1.0);
		return;
	}
	float2 p = float2(id.xy) + 0.5;
	int2 cell = int2(id.xy) / 8;
	int2 background = BackgroundOf(stats_in.Load(16));
	float both_error = 1e30;
	float3 both_a = float3(0.0, 0.0, 0.0);
	float3 both_b = float3(0.0, 0.0, 0.0);
	float any_error = 1e30;
	float3 any_a = float3(0.0, 0.0, 0.0);
	float3 any_b = float3(0.0, 0.0, 0.0);
	int covered_rank = 1000; // 4 times the rank plus the distance from the block's own vector; 1000: none
	float3 covered_a = float3(0.0, 0.0, 0.0);
	int uncovered_rank = 1000;
	float3 uncovered_b = float3(0.0, 0.0, 0.0);
	[loop] for (int i = 0; i < 12; ++i) {
		int2 v = int2(0, 0);
		bool have = true;
		if (i < 5) {
			have = KeyVector(keys_t, field_final, cell + kCells[i], v);
		} else if (i < 10) {
			have = KeyVector(keys_back, field_other, cell + kCells[i - 5], v);
			v = -v;
		} else if (i == 11) {
			v = background;
		}
		if (!have)
			continue;
		float2 qa = p - t * float2(v);
		float2 qb = p + (1.0 - t) * float2(v);
		bool in_a, in_b;
		int4 fa = FieldUnder(field_final, qa, in_a);
		int4 fb = FieldUnder(field_other, qb, in_b);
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
			}
		} else {
			// Covered or uncovered: 4 times the rank (0 filled, 1 not answered, 2 answered) plus the distance from the
			// block's own vector.
			if (seen_a && (filled_a || !filled_b)) {
				int rank = 4 * (filled_a ? 0 : (FieldCheck(fa) == kInconsistent ? 1 : 2)) + abs(fa.x - v.x) + abs(fa.y - v.y);
				if (rank < covered_rank) {
					covered_rank = rank;
					covered_a = a;
				}
			}
			if (seen_b && (filled_b || !filled_a)) {
				int rank = 4 * (filled_b ? 0 : (FieldCheck(fb) == kInconsistent ? 1 : 2)) + abs(fb.x + v.x) + abs(fb.y + v.y);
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
		if (covered_rank / 4 != uncovered_rank / 4)
			covered = covered_rank / 4 < uncovered_rank / 4;
		else
			covered = t < 0.5;
		uncovered = !covered;
	}
	float3 colour;
	if (both_error * 255.0 <= agree)
		colour = lerp(both_a, both_b, t);
	else if (covered)
		colour = covered_a;
	else if (uncovered)
		colour = uncovered_b;
	else if (both_error < 1e30)
		colour = lerp(both_a, both_b, t);
	else if (any_error * 255.0 <= agree)
		colour = lerp(any_a, any_b, t);
	else
		colour = t < 0.5 ? any_a : any_b;
	color_out[id.xy] = float4(colour, 1.0);
}
)";

// The text handed to the compiler: the prelude and every kernel.
std::string GeneratorSource()
{
	return std::string(kGeneratorPrelude) + kMotionKernels + kCheckKernels + kFrameKernels;
}

// The stats buffer: 32-bit counts at these byte offsets (the shaders use the same numbers).
constexpr uint32_t kStatsPoor = 0;         // forward: the blocks that match badly, then all blocks (4)
constexpr uint32_t kStatsBackPoor = 8;     // backward: the same (12)
constexpr uint32_t kStatsBackground = 16;  // the vote's result: the background's count above its index
constexpr uint32_t kStatsChecked = 20;     // forward: the blocks the backward field does not answer, then those filled (24)
					   // and those repaired (28)
constexpr uint32_t kStatsBackChecked = 32; // backward: the same (36, 40)
constexpr uint32_t kStatsWords = 12;       // 48 bytes
constexpr uint32_t kNoCount = 0xffffffffu; // a smoothing whose level is not counted (the shaders' kNoCount)

// The vote's square: the largest vector part a field can have (the full search at the smallest level, then doubled and one
// more pixel at each larger level: 71 for 4 levels and 8 pixels) and the square's side.
constexpr int VoteReach()
{
	int reach = GeneratorSetting::kSearch;
	for (int k = 1; k < GeneratorSetting::kLevels; ++k)
		reach = 2 * reach + 1;
	return reach;
}
constexpr uint32_t kVoteSide = 2 * VoteReach() + 1;
static_assert(kVoteSide * kVoteSide < 0x8000, "the vote's index fits in 15 bits");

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
	uint32_t stats_offset;
	float poor_fraction;
	uint32_t poor_floor;
	int32_t same_motion;
	int32_t background_sign;
	int32_t vote_reach;
	uint32_t occluded_neighbours; // the last of 6 whole 16 byte rows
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
				  {"cs_refine", &refine_cs_}, {"cs_smooth", &smooth_cs_}, {"cs_vote", &vote_cs_},
				  {"cs_mode", &mode_cs_},     {"cs_repair", &repair_cs_}, {"cs_fill", &fill_cs_},
				  {"cs_splat", &splat_cs_},   {"cs_warp", &warp_cs_}};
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
	bd.ByteWidth = (UINT)sizeof(Constants);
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
	sb.ByteWidth = kStatsWords * 4;
	sb.Usage = D3D11_USAGE_DEFAULT;
	sb.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	sb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&sb, nullptr, &stats_);
	D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Format = DXGI_FORMAT_R32_TYPELESS;
	srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
	srv.BufferEx.FirstElement = 0;
	srv.BufferEx.NumElements = kStatsWords;
	srv.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device_->CreateShaderResourceView(stats_.Get(), &srv, &stats_srv_);
	D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.Format = DXGI_FORMAT_R32_TYPELESS;
	uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uav.Buffer.FirstElement = 0;
	uav.Buffer.NumElements = kStatsWords;
	uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
	if (SUCCEEDED(hr))
		hr = device_->CreateUnorderedAccessView(stats_.Get(), &uav, &stats_uav_);
	// The vote: one count per vector of its square.
	sb.ByteWidth = kVoteSide * kVoteSide * 4;
	sb.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	if (SUCCEEDED(hr))
		hr = device_->CreateBuffer(&sb, nullptr, &votes_);
	uav.Buffer.NumElements = kVoteSide * kVoteSide;
	if (SUCCEEDED(hr))
		hr = device_->CreateUnorderedAccessView(votes_.Get(), &uav, &votes_uav_);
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
	for (Levels *levels : {&field_, &field_smoothed_, &field_back_, &field_back_smoothed_, &field_scratch_})
		for (Texture &t : *levels)
			t = Texture{};
	field_repaired_ = Texture{};
	field_back_repaired_ = Texture{};
	field_final_ = Texture{};
	field_back_final_ = Texture{};
	keys_t_ = Texture{};
	keys_back_t_ = Texture{};
	output_ = Texture{};
	for (Timing &t : timing_)
		t = Timing{};
	timing_made_ = false; // timing_on_ stays: a switch, not an object
	timing_next_ = 0;
	timing_serial_ = time_serial_ = taken_serial_ = 0;
	warp_cs_.Reset();
	splat_cs_.Reset();
	fill_cs_.Reset();
	repair_cs_.Reset();
	mode_cs_.Reset();
	vote_cs_.Reset();
	votes_uav_.Reset();
	votes_.Reset();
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
	if (!makeTexture(&field_repaired_, b.w, b.h, DXGI_FORMAT_R32G32B32A32_SINT, error) ||
	    !makeTexture(&field_back_repaired_, b.w, b.h, DXGI_FORMAT_R32G32B32A32_SINT, error) ||
	    !makeTexture(&field_final_, b.w, b.h, DXGI_FORMAT_R32G32B32A32_SINT, error) ||
	    !makeTexture(&field_back_final_, b.w, b.h, DXGI_FORMAT_R32G32B32A32_SINT, error))
		return false;
	if (!makeTexture(&keys_t_, b.w, b.h, DXGI_FORMAT_R32_UINT, error) ||
	    !makeTexture(&keys_back_t_, b.w, b.h, DXGI_FORMAT_R32_UINT, error) ||
	    !makeTexture(&output_, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, error))
		return false;
	width_ = width;
	height_ = height;
	return true;
}

FrameGenerator::Constants FrameGenerator::levelConstants(int level) const
{
	static_assert(sizeof(Constants) == 96, "the shaders' GenData is 96 bytes");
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
	c.background_sign = 1;
	c.vote_reach = VoteReach();
	c.occluded_neighbours = GeneratorSetting::kOccludedNeighbours;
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
	context_->CSSetShaderResources(0, 10, bind.srv);
	context_->CSSetUnorderedAccessViews(0, 6, bind.uav, nullptr);
	context_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
	ID3D11ShaderResourceView *no_srv[10] = {};
	ID3D11UnorderedAccessView *no_uav[6] = {};
	context_->CSSetShaderResources(0, 10, no_srv);
	context_->CSSetUnorderedAccessViews(0, 6, no_uav, nullptr);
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
	const UINT zero[4] = {0, 0, 0, 0};
	context_->ClearUnorderedAccessViewUint(stats_uav_.Get(), zero);
	// The forward field (A's blocks, A to B) and the backward field (B's blocks, B to A), with the same kernels.
	motionField(luma_a_, luma_b_, field_, field_smoothed_, kStatsPoor);
	motionField(luma_b_, luma_a_, field_back_, field_back_smoothed_, kStatsBackPoor);
	// The forward-backward check: the vote for the background's vector, then each field's blocks against the other field.
	const Texture &forward = field_smoothed_[0];
	const Texture &backward = field_back_smoothed_[0];
	context_->ClearUnorderedAccessViewUint(votes_uav_.Get(), zero);
	{
		Bind vote;
		vote.srv[4] = forward.srv.Get();
		vote.srv[9] = backward.srv.Get();
		vote.uav[5] = votes_uav_.Get();
		dispatch(vote_cs_.Get(), levelConstants(0), vote, blocks_[0].w, blocks_[0].h);
		Bind mode;
		mode.uav[3] = stats_uav_.Get();
		mode.uav[5] = votes_uav_.Get();
		dispatch(mode_cs_.Get(), levelConstants(0), mode, kVoteSide, kVoteSide);
	}
	// The repair of the forward field against the backward one, then of the backward field against the repaired forward one
	// (whose far vectors of still background are gone by then); then the fill of each against the other's repaired field.
	checkField(repair_cs_.Get(), luma_a_[0], luma_b_[0], forward, backward, field_repaired_, 1, kStatsChecked);
	checkField(repair_cs_.Get(), luma_b_[0], luma_a_[0], backward, field_repaired_, field_back_repaired_, -1, kStatsBackChecked);
	checkField(fill_cs_.Get(), luma_a_[0], luma_b_[0], field_repaired_, field_back_repaired_, field_final_, 1, kStatsChecked);
	checkField(fill_cs_.Get(), luma_b_[0], luma_a_[0], field_back_repaired_, field_repaired_, field_back_final_, -1,
		   kStatsBackChecked);
	motion_key_ = pair_key;
	return true;
}

void FrameGenerator::motionField(const Levels &from, const Levels &to, const Levels &matched, const Levels &smoothed,
				 uint32_t stats_offset)
{
	// The full search at the smallest level, smoothed.
	const size_t top = GeneratorSetting::kLevels - 1;
	{
		Bind bind;
		bind.srv[2] = from[top].srv.Get();
		bind.srv[3] = to[top].srv.Get();
		bind.uav[1] = matched[top].uav.Get();
		dispatch(search_cs_.Get(), levelConstants((int)top), bind, blocks_[top].w, blocks_[top].h);
	}
	// Each level is smoothed into `smoothed`: the frame-size level once (its blocks that match badly counted), the smaller
	// levels kSmallLevelPasses times (through the scratch field, the last pass into `smoothed`).
	auto smooth = [&](size_t k) {
		if (k == 0) {
			smoothLevel(0, from[0], to[0], matched[0], smoothed[0], stats_offset);
			return;
		}
		const Texture *source = &matched[k];
		for (int pass = 0; pass < GeneratorSetting::kSmallLevelPasses; ++pass) {
			const Texture *target = (GeneratorSetting::kSmallLevelPasses - 1 - pass) % 2 == 0 ? &smoothed[k] : &field_scratch_[k];
			smoothLevel((int)k, from[k], to[k], *source, *target, kNoCount);
			source = target;
		}
	};
	smooth(top);
	// Refined at each larger level from the smoothed smaller one, and smoothed.
	for (size_t k = top; k-- > 0;) {
		Bind bind;
		bind.srv[2] = from[k].srv.Get();
		bind.srv[3] = to[k].srv.Get();
		bind.srv[4] = smoothed[k + 1].srv.Get();
		bind.uav[1] = matched[k].uav.Get();
		dispatch(refine_cs_.Get(), levelConstants((int)k), bind, blocks_[k].w, blocks_[k].h);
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

void FrameGenerator::checkField(ID3D11ComputeShader *shader, const Texture &from_luma, const Texture &to_luma, const Texture &own,
				const Texture &other, const Texture &out, int background_sign, uint32_t stats_offset)
{
	Constants c = levelConstants(0);
	c.background_sign = background_sign;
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
	if (!ready())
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
			v.check = (uint32_t)row[(size_t)x * 4 + 2] >> 16;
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
	if (!ready() || !ReadStats(device_.Get(), context_.Get(), stats_.Get(), words))
		return false;
	*poor = words[kStatsPoor / 4];
	*blocks = words[kStatsPoor / 4 + 1];
	return true;
}

bool FrameGenerator::readCheckFigures(CheckFigures *figures)
{
	uint32_t words[kStatsWords] = {};
	if (!ready() || !ReadStats(device_.Get(), context_.Get(), stats_.Get(), words))
		return false;
	const uint32_t packed = words[kStatsBackground / 4];
	figures->background_blocks = packed >> 15;
	figures->background_x = figures->background_blocks ? (int)((packed & 0x7fffu) % kVoteSide) - VoteReach() : 0;
	figures->background_y = figures->background_blocks ? (int)((packed & 0x7fffu) / kVoteSide) - VoteReach() : 0;
	figures->poor[0] = words[kStatsPoor / 4];
	figures->poor[1] = words[kStatsBackPoor / 4];
	for (size_t d = 0; d < 2; ++d) {
		const size_t base = (d == 0 ? kStatsChecked : kStatsBackChecked) / 4;
		figures->unanswered[d] = words[base];
		figures->filled[d] = words[base + 1];
		figures->repaired[d] = words[base + 2];
	}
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
	if (!ready() || !a || !b)
		return false;
	Timing *timing = beginTiming();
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
