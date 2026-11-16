// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#include "output/compile_ahead.h"

namespace yavcu {

// The one fixed setting of the program's own frame generator (plan 8; not a user setting). Starting values, kept as long
// as the self-test's bench passes with them (HANDOFF.md, "The program's own frame generator"); changing one is the
// controller's decision, never an implementer's.
struct GeneratorSetting {
	static constexpr int kBlock = 8;                  // a block is 8 by 8 pixels at every level (the design)
	static constexpr int kLevels = 4;                 // the brightness pyramid: the frame and three halvings
	static constexpr int kSearch = 8;                 // the full search at the smallest level: up to 8 of its pixels each way
	static constexpr float kLambda = 4.0f;            // the cost of one pixel away from the predicted vector, in units of a block's mean-removed sum
	// The cost of a match is its mean-removed sum: each 8 by 8 block's own mean brightness is taken off, in A and in the
	// candidate block of B, before the absolute differences are added up, so that a change of brightness (a fade, a flash)
	// costs nothing. A block matches badly (the scene-cut rule, the poor-block figure, the forward-backward check) when that
	// sum is above kCutBlockSad (a mean of 20 levels of 255 a pixel) whatever the block, or above kPoorFloor (a mean of 1
	// level a pixel) and above kPoorFraction of the block's own variation (its mean-removed sum against a flat block): a true
	// match takes away most of a block's variation and an unrelated block little of it, whatever the picture's contrast.
	// (Mean-removed sums are much smaller than plain ones: an unrelated low-contrast picture costs a mean of about 3 levels a
	// pixel, so 20 levels alone would no longer see a scene cut.)
	static constexpr uint32_t kCutBlockSad = 20 * 64;
	static constexpr uint32_t kPoorFloor = 64;
	static constexpr float kPoorFraction = 0.5f;
	static constexpr uint32_t kCutTenths = 7;         // a scene cut: more than 7 tenths of the blocks match badly
	// Two samples agree when red, green and blue differ by at most 24 in sum, once the block's brightness change is taken
	// off the difference.
	static constexpr float kAgreeLevels = 24.0f;
	// The smoothing's 3 by 3 vector median replaces a block's own vector only if the block's mean-removed sum with the median
	// is at most this much worse than with its own vector: 48, three quarters of a level a pixel over the block's 64. A small
	// flat object (16 by 16 pixels, 2 by 2 blocks) matches itself exactly, and the median's zero costs it the variation of
	// the background it leaves (from about 80 on the bench), while a stray vector in a flat, noisy or ambiguous area costs
	// about what the median costs and is replaced. (It was 128 for plain sums.)
	static constexpr uint32_t kMedianKeepMargin = 48;
	// Two vectors are the same motion when they differ by at most 2 pixels (across plus down): the forward-backward check
	// of the two fields, and the frame's test of where the content of a sample is seen.
	static constexpr int kSameMotion = 2;
	// A block the other field does not answer lies inside an occluded area when at least 4 of its 8 neighbours are not
	// answered either: then a match better than kPoorFraction (but above kPoorFloor) is taken for one won by chance too.
	static constexpr int kOccludedNeighbours = 4;
	// Every level's field is smoothed before the next larger level refines it; the smaller levels (all but the frame's
	// size) twice, so that a flat area is filled from its border two blocks deep.
	static constexpr int kSmallLevelPasses = 2;
};

// One vector of a motion field: where the 8 by 8 block is in the other frame (pixels of the frame), the mean-removed sum
// of the brightness differences of that match (0 to 16320) and the block's brightness change.
struct MotionVector {
	// The forward-backward check of a finished field (the smoothed fields and the matching's own carry kConsistent).
	static constexpr uint32_t kConsistent = 0;   // the other direction's field moves the content back with the same motion
						     // (the block's own vector, or one the check's repair gave it)
	static constexpr uint32_t kInconsistent = 1; // it does not; the block keeps its own vector
	static constexpr uint32_t kFilled = 2;       // it does not and the block has no true match (it matches badly, or lies
						     // inside an occluded area): it takes the background's vector
	int x = 0;
	int y = 0;
	uint32_t sad = 0;
	float change = 0.0f; // the matched block's mean brightness minus the block's own (levels of 255)
	uint32_t check = kConsistent;
};

// The program's own frame generator (plan 8), written for this program. From two real frames A and B (8-bit BGRA textures
// of the captured size on the presenter's device) it computes one motion field per pair (hierarchical block matching on
// the brightness, then a smoothing pass) and, from it, the picture at any moment t between them. Each pair gets two fields
// from the same kernels, A to B and B to A, and each field's blocks are checked against the other's: content seen in both
// frames moves there and back with the same motion, content that one frame covers has no answer in the other. Compute
// shaders, shader model 5, compiled on a worker thread of its own (CompileAhead) when the generator starts, never inside a
// present. Every other call is made on the thread that owns the device context (the output thread, or the self-test's
// bench).
class FrameGenerator {
public:
	FrameGenerator() = default;
	~FrameGenerator() { release(); }
	FrameGenerator(const FrameGenerator &) = delete;
	FrameGenerator &operator=(const FrameGenerator &) = delete;

	// Starts compiling the shaders for `device` on the worker thread and returns at once; nothing happens when they are
	// built or being built for this device. The worker makes only the device's creation calls.
	void start(ID3D11Device *device, ID3D11DeviceContext *context);
	bool shadersReady() const;
	// Why the shaders could not be built; empty while they are being built, and when they were.
	std::string error() const;
	// The textures for frames of width x height. False, with *error, when one cannot be made. After start().
	bool resize(uint32_t width, uint32_t height, std::string *error);
	// The shaders are built and the textures made.
	bool ready() const;
	// Waits for the worker and releases everything; the next start() builds again.
	void release();

	// The motion fields of the pair (a, b), both frames of the resize() size. `pair_key` names the pair: the same non-zero
	// key as the last call reuses its fields (one pair of fields per pair); 0 always computes. False when not ready.
	bool computeMotion(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key);
	// Checks: the last forward field, finished (one vector per block of the frame, row by row), and its scene-cut figures
	// (the blocks that match badly, GeneratorSetting, and all blocks). Both wait for the graphics card.
	bool readMotion(std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h);
	bool readCutFigures(uint32_t *poor, uint32_t *blocks);
	// Checks: one of the last pair's fields: the finished forward field (readMotion's), the finished backward field (B's
	// blocks, vectors from B to A), each after the smoothing (before the forward-backward check), and the forward field
	// before the smoothing (the matching's own vectors). Waits for the graphics card.
	enum class Field { Forward, Backward, ForwardSmoothed, BackwardSmoothed, ForwardMatched };
	bool readField(Field which, std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h);
	// Checks: the forward-backward figures of the last pair: the background's vector (the most common vector of the forward
	// blocks the backward field answers) and how many blocks have it; for each direction (0 forward, 1 backward) the blocks
	// that match badly, those the other field does not answer, those of them repaired (a neighbour's vector or the
	// background's that the other field answers) and those that took the background's vector as content with no match.
	struct CheckFigures {
		int background_x = 0;
		int background_y = 0;
		uint32_t background_blocks = 0;
		uint32_t poor[2] = {};
		uint32_t unanswered[2] = {};
		uint32_t repaired[2] = {};
		uint32_t filled[2] = {};
	};
	bool readCheckFigures(CheckFigures *figures);

	// The picture at t (0 to 1) between a and b into output(): the pair's motion field first when pair_key is new (or 0),
	// then the frame. On a scene cut the picture is a as it is. False when not ready.
	bool makeFrame(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key, float t);
	// The last made frame: an R8G8B8A8 texture of the frame's size (the views read it as red, green, blue).
	ID3D11ShaderResourceView *output() const { return output_.srv.Get(); }
	ID3D11Texture2D *outputTexture() const { return output_.texture.Get(); }
	// The graphics-card time of each makeFrame (its motion field included when it made one), off by default, like the
	// scaling chain's timing: off, no timestamp query is begun, ended or polled, and the queries are made the first time it is
	// on. takeGpuTime: the newest time not taken yet, in ms; false when none came back. The switch survives release().
	void setTiming(bool on);
	bool takeGpuTime(double *ms);

private:
	struct Texture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
		Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
	};
	// What one dispatch reads (t0 to t9) and writes (u0 to u5).
	struct Bind {
		ID3D11ShaderResourceView *srv[10] = {};
		ID3D11UnorderedAccessView *uav[6] = {};
	};
	using Levels = std::array<Texture, GeneratorSetting::kLevels>;
	struct Extent {
		uint32_t w = 0;
		uint32_t h = 0;
	};
	struct Constants; // the shaders' GenData (frame_generator.cpp)
	struct Timing {
		Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
		Microsoft::WRL::ComPtr<ID3D11Query> begin;
		Microsoft::WRL::ComPtr<ID3D11Query> end;
		uint64_t serial = 0;
		bool pending = false;
	};
	// One direction's field, from the pyramid `from` to the pyramid `to`: the search at the smallest level, the refinement at
	// each larger one, each level matched into `matched` and smoothed into `smoothed` (which the next level refines); the
	// blocks of the frame-size level that match badly are counted at `stats_offset` of the stats.
	void motionField(const Levels &from, const Levels &to, const Levels &matched, const Levels &smoothed, uint32_t stats_offset);
	void smoothLevel(int level, const Texture &from, const Texture &to, const Texture &matched, const Texture &smoothed,
			 uint32_t stats_offset);
	// One stage of the forward-backward check (`shader`: the repair or the fill) of one direction's field `own` against the
	// other's, into `out` (`from_luma`, `to_luma`: the brightness of the frame `own` starts from and of the one it goes to;
	// `background_sign`: 1 forward, -1 backward).
	void checkField(ID3D11ComputeShader *shader, const Texture &from_luma, const Texture &to_luma, const Texture &own,
			const Texture &other, const Texture &out, int background_sign, uint32_t stats_offset);
	// Where a field's blocks are when they have moved `t` of their vectors, into `keys`: one block key per cell (kNoBlock
	// where none lands).
	void splatInto(const Texture &keys, const Texture &field, float t);
	bool readFieldTexture(const Texture &texture, std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h);
	Timing *beginTiming();
	void endTiming(Timing *timing);
	void pollTiming();

	void buildShaders(); // the worker thread's job
	bool makeTexture(Texture *texture, uint32_t width, uint32_t height, DXGI_FORMAT format, std::string *error);
	Constants levelConstants(int level) const;
	void dispatch(ID3D11ComputeShader *shader, const Constants &constants, const Bind &bind, uint32_t width, uint32_t height);

	static constexpr int kIdle = 0;
	static constexpr int kCompiling = 1;
	static constexpr int kBuilt = 2;
	static constexpr int kFailed = 3;
	std::atomic<int> state_{kIdle};
	std::string error_; // written by the worker before state_ becomes kFailed
	CompileAhead ahead_;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	// Made by the worker.
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> luma_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> down_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> search_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> refine_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> smooth_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> vote_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> mode_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> repair_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> fill_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> splat_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> warp_cs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> stats_; // raw: the counts and the background's vector (frame_generator.cpp, kStats...)
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> stats_srv_;
	Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> stats_uav_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> votes_; // raw: one count per vector of the vote's square
	Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> votes_uav_;
	// Made by resize().
	Levels luma_a_;
	Levels luma_b_;
	Levels field_;               // the forward field at each level (A to B), as matched
	Levels field_smoothed_;      // the same, smoothed (level 0: before the forward-backward check)
	Levels field_back_;          // the backward field at each level (B to A), as matched
	Levels field_back_smoothed_; // the same, smoothed
	Levels field_scratch_;       // between two smoothing passes of a smaller level (either direction)
	Texture field_repaired_;      // the forward field after the check's repair
	Texture field_back_repaired_; // the backward field after it
	Texture field_final_;       // the forward field, finished: checked against the backward field
	Texture field_back_final_;  // the backward field, finished
	Texture keys_t_;      // R32_UINT, a cell per block: A's blocks at the frame's t
	Texture keys_back_t_; // the same for B's blocks
	Texture output_;      // R8G8B8A8_UNORM, the frame's size
	bool timing_on_ = false;
	bool timing_made_ = false; // the queries were made since the last release()
	std::array<Timing, 4> timing_;
	std::size_t timing_next_ = 0;
	uint64_t timing_serial_ = 0;
	uint64_t time_serial_ = 0;
	uint64_t taken_serial_ = 0;
	double time_ms_ = 0.0;
	std::array<Extent, GeneratorSetting::kLevels> sizes_{};
	std::array<Extent, GeneratorSetting::kLevels> blocks_{};
	uint32_t width_ = 0;
	uint32_t height_ = 0;
	uint64_t motion_key_ = 0;
};

} // namespace yavcu
