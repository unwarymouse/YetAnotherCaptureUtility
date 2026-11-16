// SPDX-License-Identifier: GPL-2.0-or-later
// The program's own frame generator's shaders (plan 8), written for this program: no third-party code. HLSL text,
// compiled with FXC (cs_5_0) on the generator's worker thread; the C++ is in frame_generator.cpp.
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
	uint poor_floor;     // ...when its mean-removed sum is also above this
	int same_motion;     // repair, answer, warp: two vectors are the same motion when they differ by at most this (across plus down)
	int fill_window;     // fill: the side, in positions (an odd number), of the square where a fill vector is looked for...
	int fill_stride;     // ...and the spacing of its positions in blocks (twice that for the wider square looked at next)
	uint occluded_neighbours; // answer: a block lies inside an occluded area when at least this many of its 8 neighbours are not answered
	float part_fraction; // answer: a quarter of a block matches well within this fraction of its own variation
	float agree_well;    // warp: two samples agree well when they differ by at most this (as agree)
	uint2 padding;
};
// A field (forward: A's blocks, vectors from A to B; backward: B's blocks, vectors from B to A) holds per block: xy the
// vector, z its mean-removed sum (bits 0 to 15) and, in a checked or finished field, the forward-backward check (bits 16 and
// 17), w the brightness change (the matched block's mean minus the block's own, a float's bits).
Texture2D<float4> frame_a : register(t0);   // luma: the frame; warp: A
Texture2D<float4> frame_b : register(t1);   // warp: B
Texture2D<float> luma_a : register(t2);     // down: the larger level; search, refine, smooth, repair, answer, fill: the brightness of the frame the field starts from
Texture2D<float> luma_b : register(t3);     // search, refine, smooth, repair, answer, fill: the brightness of the frame the field goes to
Texture2D<int4> field_in : register(t4);    // refine: the smaller level's smoothed field; smooth: the level's field as matched (or smoothed once);
					    // repair: this direction's smoothed field; answer: its repaired field; fill: its checked field
Texture2D<int4> field_final : register(t5); // splat: the field whose blocks move; warp: the finished forward field
Texture2D<uint> keys_t : register(t6);      // warp: where A's blocks are at t (a block key per cell; none: kNoBlock)
Texture2D<uint> keys_back : register(t7);   // warp: where B's blocks are at t
ByteAddressBuffer stats_in : register(t8);  // warp: the counts (kStats...)
Texture2D<int4> field_other : register(t9); // repair: the other direction's field (smoothed or repaired); answer: its repaired field;
					    // warp: the finished backward field
RWTexture2D<float> luma_out : register(u0);
RWTexture2D<int4> field_out : register(u1);
RWTexture2D<uint> keys_out : register(u2);
RWByteAddressBuffer stats_out : register(u3);
RWTexture2D<unorm float4> color_out : register(u4);
SamplerState linear_clamp : register(s0);

static const uint kNoBlock = 0xffffffff;
static const uint kNoCount = 0xffffffff; // smooth: stats_offset of a level whose blocks are not counted
// The stats (byte offsets; frame_generator.cpp has the same numbers): the scene-cut rule's counts, the smallest level's blocks
// that match badly and all its blocks, for the forward field and for the backward field.
static const uint kStatsCut = 16;
static const uint kStatsBackCut = 24;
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
// brightness change are stored; the blocks that match badly are counted at stats_offset (all blocks after them; kNoCount:
// not counted): at the frame's size for the figures, at the smallest level (its last pass) for the scene-cut rule.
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

// The forward-backward check, first stage, one direction: the repair. A block of the smoothed field (field_in; luma_a and
// luma_b: the brightness of the frame it starts from and of the one it goes to) whose vector the other direction's field
// (field_other: the backward field smoothed, for the forward repair; the forward field repaired, for the backward one) does
// not answer takes the best of its eight neighbours' vectors and zero that the other field answers and that the block
// matches with well (not badly) or, outside an occluded area, nearly as well as with its own vector (within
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
		int2 best_v = int2(0, 0);
		uint best_cost = 0xffffffffu;
		float best_change = 0.0;
		[loop] for (int i = 0; i < 9; ++i) {
			int2 v = int2(0, 0); // i = 4: zero in place of the block's own vector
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

// Which 4 by 4 quarters of the block at `origin` match with v (bit k: quarter k, left to right, top to bottom): the quarter's
// mean-removed sum (its own means taken off) at most a quarter of poor_floor, or at most `fraction` of the quarter's own
// variation. A block that straddles two motions matches one of them only in part.
uint QuarterMask(int2 origin, int2 v, float fraction)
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
		if (cost <= max((float)poor_floor / 4.0, fraction * variation))
			mask |= 1u << k;
	}
	return mask;
}

// Whether some quarter of the block matches well with v (within part_fraction of its variation): a block that straddles two
// motions matches one of them exactly in part; a block whose content has no match matches nowhere.
bool PartlyMatches(int2 origin, int2 v)
{
	return QuarterMask(origin, v, part_fraction) != 0;
}

// The forward-backward check, second stage, one direction: the answer. The repaired field (field_in) against the other
// direction's repaired field (field_other), into the checked field. A block whose vector the other field answers is
// consistent: its content is seen in both frames, unless it matches badly, borders a block the other field does not answer
// and matches well in no quarter (PartlyMatches): a block that B covers, given a chance vector near the occluder's, which the
// occluder's edge happens to answer (a block that straddles an object's edge matches in part and stays consistent). A block
// the other field does not answer has no true match when it matches badly or lies inside an occluded area (at least
// occluded_neighbours of its eight neighbours are not answered either): content that the other frame covers, or that leaves
// the frame. A block with no true match waits for its fill vector (kNoMatch); any other block the other field does not answer
// keeps its vector, inconsistent. Counted at stats_offset (not answered, or answered by chance).
[numthreads(8, 8, 1)]
void cs_answer(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= full_blocks.x || id.y >= full_blocks.y)
		return;
	int4 f = field_in.Load(int3(id.xy, 0));
	uint cost = FieldCost(f);
	bool bad = MatchesBadly(cost, BlockVariation(int2(id.xy) * 8));
	uint around = UnansweredAround(id.xy);
	uint check = kConsistent;
	if (!Answered(id.xy, f.xy))
		check = (bad || around >= occluded_neighbours) ? kNoMatch : kInconsistent;
	else if (bad && around > 0 && !PartlyMatches(int2(id.xy) * 8, f.xy))
		check = kNoMatch;
	if (check != kConsistent) {
		uint ignored;
		stats_out.InterlockedAdd(stats_offset, 1u, ignored);
	}
	field_out[id.xy] = int4(f.xy, (int)(cost | (check << 16)), f.w);
}

// The vector most of this field's consistent blocks share in a square of fill_window x fill_window positions `stride` blocks
// apart, centred on `block` (whole vectors compared; at most 8 different ones counted, each found in its own pass over the
// square). Returns how many positions have it (0: none) and the vector in `mode`.
uint WindowMode(int2 block, int stride, out int2 mode)
{
	int2 counted[8] = {int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0), int2(0, 0)};
	uint counted_n = 0;
	uint best = 0;
	mode = int2(0, 0);
	int reach = fill_window / 2;
	int positions = fill_window * fill_window;
	[loop] for (uint round = 0; round < 8; ++round) {
		bool found = false;
		int2 first = int2(0, 0);
		uint count = 0;
		[loop] for (int i = 0; i < positions; ++i) {
			int2 p = block + (int2(i % fill_window, i / fill_window) - reach) * stride;
			if (any(p < 0) || any(p >= int2(full_blocks)))
				continue;
			int4 f = field_in.Load(int3(p, 0));
			if (FieldCheck(f) != kConsistent)
				continue;
			bool done = false;
			[unroll] for (uint k = 0; k < 8; ++k)
				done = done || (k < counted_n && all(f.xy == counted[k]));
			if (done)
				continue;
			if (!found) {
				found = true;
				first = f.xy;
				count = 1;
			} else if (all(f.xy == first)) {
				++count;
			}
		}
		if (!found)
			break;
		[unroll] for (uint k = 0; k < 8; ++k) {
			if (k == counted_n)
				counted[k] = first;
		}
		++counted_n;
		if (count > best) {
			best = count;
			mode = first;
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
	int2 fill;
	if (WindowMode(block, fill_stride, fill) > 0)
		return fill;
	if (WindowMode(block, 2 * fill_stride, fill) > 0)
		return fill;
	return int2(0, 0);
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

// The finished field's block under a position of its frame (clamped to the grid), and whether the position is inside it.
int4 FieldUnder(Texture2D<int4> field, float2 q, out bool inside)
{
	inside = all(q >= 0.0) && all(q < float2(full_size));
	return field.Load(int3(clamp(int2(floor(q / 8.0)), int2(0, 0), int2(full_blocks) - 1), 0));
}

static const int2 kCells[5] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};

// Whether the pair is a scene cut: more than cut_tenths tenths of the smallest level's blocks match badly in the forward field
// and in the backward field. At the smallest level a block covers 64 by 64 pixels of the frame, so grain and noise are
// averaged away and only the picture's own content is compared; and a cut from a flat picture to a textured one is seen
// from B's side, whose textured blocks match nothing in the flat picture, and from A's, whose flat blocks cost the variation
// of the flattest place of B they can reach.
bool SceneCut()
{
	return stats_in.Load(kStatsCut) * 10u > max(stats_in.Load(kStatsCut + 4), 1u) * cut_tenths &&
	       stats_in.Load(kStatsBackCut) * 10u > max(stats_in.Load(kStatsBackCut + 4), 1u) * cut_tenths;
}

// A pixel's candidate vector i (from A to B; cs_warp): 0 to 4, the A blocks at its cell and the four cells beside it at t
// (the forward splat); 5 to 9, the B blocks there (the backward splat), reversed; 10, zero; 11 and 12, the vectors of A's
// block and of B's block (reversed) under the pixel itself (the fill vector of a block with no true match is the motion of the
// background around it, so the content under p offers it there). False for an empty cell.
bool CandidateVector(int i, float2 p, int2 cell, out int2 v)
{
	v = int2(0, 0);
	bool inside;
	if (i < 5)
		return KeyVector(keys_t, field_final, cell + kCells[i], v);
	if (i < 10) {
		bool have = KeyVector(keys_back, field_other, cell + kCells[i - 5], v);
		v = -v;
		return have;
	}
	if (i == 11)
		v = FieldUnder(field_final, p, inside).xy;
	else if (i == 12)
		v = -FieldUnder(field_other, p, inside).xy;
	return true;
}

// The best agreement (in levels of 255, red, green and blue in sum, the moving content's brightness change taken off) between
// a sample `seen` of one frame at q and content of the other frame that some candidate vector w other than v moves onto q:
// from_a, B's sample `seen` at q against A at q - w, where A's block there moves with w; otherwise A's sample `seen` at q
// against B at q + w, where B's block there moves back with w. 1e30 when no candidate gives one.
float OtherMotionAgreement(float2 p, int2 cell, int2 v, float2 q, float3 seen, bool from_a)
{
	float best = 1e30;
	[loop] for (int i = 0; i < 13; ++i) {
		int2 w;
		if (!CandidateVector(i, p, cell, w) || SameMotion(w, v))
			continue;
		bool inside;
		if (from_a) {
			float2 r = q - float2(w);
			int4 f = FieldUnder(field_final, r, inside);
			if (!inside || !SameMotion(f.xy, w))
				continue;
			float3 d = abs(seen - SampleAt(frame_a, r) - FieldChange(f) / 255.0);
			best = min(best, (d.r + d.g + d.b) * 255.0);
		} else {
			float2 r = q + float2(w);
			int4 f = FieldUnder(field_other, r, inside);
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
// A when the finished forward field moves A's block under the sample with v (within same_motion), in B when the finished
// backward field moves B's block under its sample back with v (a sample outside the frame is seen nowhere). Then:
// - seen in both (neither block filled): the two samples are compared once the brightness change is taken off (the change
//   of A's block, or of B's), and those that agree best are mixed by t, so a fade comes out as A plus t times the change;
// - covered, seen in A only: A's sample alone, with the vector of the A block that is there. Ranked: A's block filled (its
//   content has no match in B, whatever B's side says), then not answered by the backward field, then answered (B's side
//   misses it only because a block of B straddles two motions); within a rank the vector nearest the block's own wins;
// - uncovered, seen in B only: the same for B's sample and B's block.
// The order: samples seen in both that agree well (within agree_well: true content seen in both frames agrees almost
// exactly); covered or uncovered content of a block that is filled or that the other field does not answer (the better rank;
// at equal ranks the nearer frame's); samples seen in both that agree (within agree: two samples of a smooth area also agree
// that loosely by chance, where blocks that straddle an object's edge point at the wrong layer); covered or uncovered content
// of answered blocks; samples seen in both that do not agree; then the best agreement of any vector mixed, or the nearer
// frame's sample. The first vector of the list wins a tie. Samples seen in both that do not agree happen at an object's edge where a
// block straddles two motions and gives the sample of the other one; the pixel then decides (OtherMotionAgreement): when B's
// sample is content that another candidate motion brings from A, A's content is covered there and A's sample is shown; when
// A's sample is content that another motion takes on into B, B's content was uncovered and B's sample is shown (the better
// agreement of the two, when within agree); otherwise the two are mixed by t.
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
	[loop] for (int i = 0; i < 13; ++i) {
		int2 v;
		if (!CandidateVector(i, p, cell, v))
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
	if (both_error * 255.0 <= agree_well) {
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
