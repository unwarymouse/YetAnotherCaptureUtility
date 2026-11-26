// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/generator_quality.h"

namespace yavcu {

// The one fixed setting of the program's own frame generator (plan 8; not a user setting). Starting values, kept as long
// as the self-test's bench passes with them (HANDOFF.md, "The program's own frame generator"); changing one is the
// controller's decision, never an implementer's. A block is 8 by 8 pixels at every level (the design): the shaders, the
// fields' sizes (resize) and the dispatches are written for that size, so it is no value here. The owner's two quality
// settings, Flow Scale and Performance Mode, are GeneratorQuality (plan 20, core/generator_quality.h), not values here.
struct GeneratorSetting {
	static constexpr int kLevels = 4;                 // the brightness pyramid: the frame and three halvings
	static constexpr int kSearch = 8;                 // the full search at the smallest level: up to 8 of its pixels each way
	static constexpr float kLambda = 4.0f;            // the cost of one pixel away from the predicted vector, in units of a block's mean-removed sum
	// The predicted vector: at each larger level the doubled vector of the block's parent; at the smallest level the block's
	// vector in the previous pair (scaled), a candidate too, when the pair starts at the frame the previous pair ended at and
	// that pair was no scene cut (temporal prediction: a steady scroll keeps its vector where the picture repeats, as a tile
	// map scrolled by more than half its period, whose alias nearer zero matches as well), zero otherwise.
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
	// Grain makes even a true match cost about the grain, and puts the grain into a block's variation too, so with grain
	// almost every block of a flat picture would match badly. The pair's noise cost is therefore measured: what a true match
	// costs in the pair apart from motion that is not a whole pixel. Of the forward blocks the backward field answers (every
	// other block across and down) and that vary at all (an own variation of at least kNoiseLeastVariation: black bars and
	// areas crushed to one level say nothing of the grain beside them), each block's mean-removed sum is taken against A moved
	// by the best of nine offsets of a half pixel or none (A mixed bilinearly, the sum scaled so that grain costs alike at
	// every offset), and the
	// noise cost is the median of these sums over the flattest of those blocks (the least own variation, by bins of half an
	// octave up to the bin that brings them to kFlatShare of the blocks or more). Grain costs every block alike; what motion
	// that is not a whole pixel leaves grows with a block's detail and mostly goes with the half-pixel offset. On the bench: 4
	// for pictures without grain moving whole pixels, 11 to 12 for them moving half pixels, 117 to 122 with grain of up to 4
	// levels in every channel (other grain in A and B), the same under letterbox bars over a quarter of the frame. At the
	// frame's size (the forward-backward check and its figures) a block matches badly only above kNoiseFactor times that cost
	// (kPoorFloor when that is more, kCutBlockSad whatever the block when that is more again), and a quarter matches well
	// within a quarter of that. With grain the true matches of 8 by 8 blocks cost the noise cost within about a tenth, while a
	// chance match over a low-contrast background costs only about half as much again, so the factor is close to 1.
	static constexpr float kNoiseFactor = 1.25f;
	// The blocks the noise cost is measured over vary at all: an own variation of at least kNoiseLeastVariation, an eighth of
	// a level a pixel on average, less than any grain gives (grain of one level up or down in every channel gives about 28).
	// A flatter block says nothing of the grain beside it: black bars (letterbox or pillarbox, a quarter of the frame for
	// 2.39:1 film in 16:9) or areas crushed to one level, which would otherwise be the flattest blocks by themselves and give
	// the figure of a picture without grain whatever the picture's grain (the letterboxed occlusion scene with grain).
	static constexpr uint32_t kNoiseLeastVariation = 8;
	// The flattest blocks are those of the flatness bins (half an octave of own variation each) up to the one that brings
	// them to kFlatShare of the blocks counted or more (more when that bin holds many).
	static constexpr float kFlatShare = 0.25f;
	// A scene cut: more than 7 tenths of the smallest level's blocks match badly, in the forward field and in the backward
	// field. A block of the smallest level covers 64 by 64 pixels of the frame, so grain and noise are averaged away there.
	static constexpr uint32_t kCutTenths = 7;
	// Two samples agree when red, green and blue differ by at most 24 in sum, once the block's brightness change is taken
	// off the difference; they agree well within 8. The frame takes samples that agree well before content it knows to be
	// covered or uncovered, and samples that only agree after it (two samples of a smooth area also agree within 24 by
	// chance, where blocks straddling an object's edge point at the wrong layer). With grain, two samples of the same content
	// differ by about the grain: they agree well within kAgreeNoise times the pair's noise cost per pixel (the noise cost / 64,
	// a brightness difference) when that is more than kAgreeWellLevels, but never more than kAgreeLevels. (Red, green and blue
	// in sum against a brightness: grain of each channel's own adds up over three channels and averages out in the brightness.)
	static constexpr float kAgreeLevels = 24.0f;
	static constexpr float kAgreeWellLevels = 8.0f;
	static constexpr float kAgreeNoise = 8.0f;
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
	// A block the other field answers is still taken as one with no true match when it matches badly, borders a block the
	// other field does not answer, and matches well in none of its four 4 by 4 quarters: within 0.25 of the quarter's own
	// variation (or a quarter of kPoorFloor). A block straddling an object's edge matches its part exactly and stays.
	static constexpr float kPartFraction = 0.25f;
	// The check's repair also gives a block a neighbour's vector (or zero, or a vector of the other field's blocks at its place
	// and around it, reversed) that the other field answers and that matches at least two of its 4 by 4 quarters exactly, and
	// more of them than its own vector does: within 0.1 of the quarter's own variation (with grain, within a quarter of
	// kNoiseFactor times the pair's noise cost). A block straddling an object's edge
	// with two rows of a contrasted background costs more with the object's vector than with a compromise vector, but matches
	// the object's part exactly with it; two quarters of unrelated content with detail match within a level by chance, not
	// within a tenth of their variation, and a quarter counts only when its own variation is above a quarter of the bad floor
	// (a flat quarter matches any flat place of the other frame).
	static constexpr float kExactFraction = 0.1f;
	// A block that straddles two motions (it borders a block of another motion and its own vector does not match all four of
	// its quarters well) gives each of its pixels a vector of its own, which the frame's test of where content is seen uses in
	// place of the block's: the vector among the block's own and its 8 neighbours' under which the 3 by 3 window around the
	// pixel matches (a half pixel of motion allowed for) within kWindowFactor times the window's share of the bad floor (9 / 64
	// of kPoorFloor, or of kNoiseFactor times the noise cost when that is more), and that the other frame's pixels there move
	// back with; else the block's fill vector, as content the other frame does not show. A window of 9 pixels spreads more
	// around its noise than a block of 64, hence twice the share.
	static constexpr float kWindowFactor = 2.0f;
	// Every level's field is smoothed before the next larger level refines it; the smaller levels (all but the frame's
	// size) twice, so that a flat area is filled from its border two blocks deep (at full quality; Performance Mode, plan 20,
	// uses kPerformanceSmallLevelPasses).
	static constexpr int kSmallLevelPasses = 2;
	// Performance Mode (plan 20, core/generator_quality.h): one pass at the smaller levels.
	static constexpr int kPerformanceSmallLevelPasses = 1;
	// A block with no true match takes the motion most of the area around it shows (two frames cannot tell which layer is in
	// front at an occlusion, so the background is taken to be what surrounds it): of a square of 9 by 9 positions 4 blocks
	// apart (33 by 33 blocks, about 260 pixels: larger than a moving object, so that a block beside one still sees mostly the
	// area around it), the consistent vector the most positions lie near (within kSameMotion: a background whose motion is
	// not a whole pixel is split between neighbouring vectors, a rigid object is not); when that square has none, of the
	// square twice as wide.
	static constexpr int kFillWindow = 9;
	static constexpr int kFillStride = 4;
	// The largest vector part a field can have: the full search at the smallest level, then doubled and one more pixel at each
	// larger level (71 pixels for 4 levels and 8 pixels).
	static constexpr int Reach()
	{
		int reach = kSearch;
		for (int k = 1; k < kLevels; ++k)
			reach = 2 * reach + 1;
		return reach;
	}
};

// One vector of a motion field: where the 8 by 8 block is in the other frame (pixels of the frame), the mean-removed sum
// of the brightness differences of that match (0 to 16320) and the block's brightness change.
struct MotionVector {
	// The forward-backward check of a finished field (the smoothed fields and the matching's own carry kConsistent).
	static constexpr uint32_t kConsistent = 0;   // the other direction's field moves the content back with the same motion
						     // (the block's own vector, or one the check's repair gave it)
	static constexpr uint32_t kInconsistent = 1; // it does not; the block keeps its own vector
	static constexpr uint32_t kFilled = 2;       // it does not and the block has no true match (it matches badly, or lies
						     // inside an occluded area): it takes the motion of the background beside it
	int x = 0;
	int y = 0;
	uint32_t sad = 0;
	float change = 0.0f; // the matched block's mean brightness minus the block's own (levels of 255)
	uint32_t check = kConsistent;
};

// The program's own frame generator (plan 8), written for this program. From two real frames A and B (8-bit BGRA textures
// of the captured size on the presenter's device) it computes two motion fields per pair, A to B and B to A, with the same
// kernels (hierarchical block matching on the brightness, each level smoothed) and, from them, the picture at any moment t
// between them. Each field's blocks are checked against the other's: content seen in both frames moves there and back with
// the same motion, content that one frame covers has no answer in the other. Compute
// shaders, shader model 5, built when the generator starts on the compile worker the program shares
// (SharedCompileWorker, plan 11), never inside a present; their bytecode comes from the shader cache when it is there.
// release() never waits for that build: the build finishes alone, and what it made goes with it. Every other call is made
// on the thread that owns the device context (the output thread, or the self-test's bench).
class FrameGenerator {
public:
	FrameGenerator() = default;
	~FrameGenerator() { release(); }
	FrameGenerator(const FrameGenerator &) = delete;
	FrameGenerator &operator=(const FrameGenerator &) = delete;

	// Starts building the shaders for `device` on the shared compile worker and returns at once; nothing happens when they
	// are built, being built or failed for this device. The worker makes only the device's creation calls.
	void start(ID3D11Device *device, ID3D11DeviceContext *context);
	bool shadersReady() const;
	// Why the shaders could not be built; empty while they are being built, and when they were.
	std::string error() const;
	// The textures for frames of width x height. False, with *error, when one cannot be made. After start().
	bool resize(uint32_t width, uint32_t height, std::string *error);
	// The shaders are built and the textures made.
	bool ready() const;
	// Releases everything and returns at once: a build still running is let go of (it finishes on the worker, saves its
	// bytecode to the cache and is released there). The next start() builds again.
	void release();

	// The motion fields of the pair (a, b), both frames of the resize() size. `pair_key` names the pair: the same non-zero
	// key as the last call reuses its fields (one pair of fields per pair); 0 always computes. False when not ready.
	bool computeMotion(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key);
	// The key of the pair of the frames with ids a_id and b_id. It tells the generator which frames a pair is made of: a pair
	// follows the previous one (and takes its motion as a prediction) only when its A is the frame the previous pair's B was,
	// which the views cannot tell (a presenter's texture slot is refilled with another frame). Never 0 for b_id above 0.
	static constexpr uint64_t PairKey(uint64_t a_id, uint64_t b_id) { return (a_id << 32) | (b_id & 0xffffffffull); }
	// Forgets the last pair (its B is let go and the next pair follows none): when Adaptive stops.
	void forgetPair();
	// Flow Scale and Performance Mode (plan 20). Applied to the next pair whose fields are computed; a change forgets the last
	// pair (as forgetPair) and its cached fields, so the next makeFrame computes them anew, also for the same pair key. An
	// unchanged value does nothing. Kept across release() and resize(), as the timing switch. Called on the thread that
	// calls makeFrame (the output thread), as the other members' rules say.
	void setQuality(const GeneratorQuality &quality);
	const GeneratorQuality &quality() const { return quality_; }
	// Checks: the last forward field, finished (one vector per block of the frame, row by row), and its figures at the
	// frame's size (the blocks that match badly, GeneratorSetting, and all blocks; the scene-cut rule's own figures are in
	// CheckFigures). Both wait for the graphics card.
	bool readMotion(std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h);
	bool readCutFigures(uint32_t *poor, uint32_t *blocks);
	// Checks: one of the last pair's fields: the finished forward field (readMotion's), the finished backward field (B's
	// blocks, vectors from B to A), each after the smoothing (before the forward-backward check), and the forward field
	// before the smoothing (the matching's own vectors). Waits for the graphics card.
	enum class Field { Forward, Backward, ForwardSmoothed, BackwardSmoothed, ForwardMatched };
	bool readField(Field which, std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h);
	// Checks: the last pair's figures, for each direction (0 forward, 1 backward): the frame-size blocks that match badly
	// (with the pair's noise); the scene-cut rule's figures (the smallest level's blocks that match badly, and all its blocks)
	// and whether the pair is a cut; the blocks the other field does not answer after the repair (or answers only by chance),
	// those repaired (a neighbour's vector or zero that the other field answers) and those filled (no true match: the motion
	// of the background beside them); and the pair's noise cost (GeneratorSetting::kNoiseFactor).
	struct CheckFigures {
		uint32_t poor[2] = {};
		uint32_t cut_poor[2] = {};
		uint32_t cut_blocks[2] = {};
		bool cut = false;
		uint32_t unanswered[2] = {};
		uint32_t repaired[2] = {};
		uint32_t filled[2] = {};
		uint32_t noise = 0;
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
	// on. takeGpuTime: the newest time not taken yet, in ms, and (new_pair, when given) whether that makeFrame computed its
	// pair's motion fields; false when none came back. The switch survives release().
	void setTiming(bool on);
	bool takeGpuTime(double *ms, bool *new_pair = nullptr);
	// Checks: how many timestamp queries the timing has begun since the generator was made (none while the timing is off).
	uint64_t timingQueriesBegun() const { return timing_begun_; }

private:
	struct Texture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
		Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
	};
	// What one dispatch reads (t0 to t13) and writes (u0 to u6).
	static constexpr UINT kShaderInputs = 14;
	static constexpr UINT kShaderOutputs = 7;
	struct Bind {
		ID3D11ShaderResourceView *srv[kShaderInputs] = {};
		ID3D11UnorderedAccessView *uav[kShaderOutputs] = {};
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
		bool new_pair = false; // its makeFrame computed the pair's motion fields
	};
	// One direction's full search at the smallest level, from the pyramid `from` to the pyramid `to`, into `matched`;
	// `follows`: the pair starts at the frame the previous pair ended at, whose finished field of the same direction is
	// `previous` (the temporal prediction, cs_search; the stats must still hold that pair's counts).
	void searchField(const Levels &from, const Levels &to, const Levels &matched, const Texture &previous, bool follows);
	// One direction's field after its search (searchField): the smallest level smoothed, then the refinement at each larger
	// one, each level matched into `matched` and smoothed into `smoothed` (which the next level refines); the smallest level's
	// blocks that match badly are counted at `cut_offset` of the stats (for the scene-cut rule).
	void motionField(const Levels &from, const Levels &to, const Levels &matched, const Levels &smoothed, uint32_t cut_offset);
	// The pair's noise cost into the stats (the shaders' kStatsNoise), from the smoothed fields of the frame's size.
	void measureNoise();
	// The layer of each pixel of one direction's finished field `field` (cs_layers; `from_luma`, `to_luma`: the brightness of
	// the frame it starts from and of the one it goes to) into `layers`, and its blocks' alternate entries into `alternates`.
	void layerField(const Texture &from_luma, const Texture &to_luma, const Texture &field, const Texture &layers,
			const Texture &alternates);
	// The forward-backward check of one direction's pixel layers (cs_layer_check: `layers` and `alternates` as layerField made
	// them, against the other direction's finished field `other`, its layers `other_layers` and alternates `other_alternates`)
	// into `checked`.
	void checkLayers(const Texture &layers, const Texture &alternates, const Texture &other, const Texture &other_layers,
			 const Texture &other_alternates, const Texture &checked);
	void smoothLevel(int level, const Texture &from, const Texture &to, const Texture &matched, const Texture &smoothed,
			 uint32_t stats_offset);
	// One stage of the forward-backward check (`shader`: the repair, the answer or the fill) of one direction's field `own`
	// against the other's, into `out` (`from_luma`, `to_luma`: the brightness of the frame `own` starts from and of the one it
	// goes to).
	void checkField(ID3D11ComputeShader *shader, const Texture &from_luma, const Texture &to_luma, const Texture &own,
			const Texture &other, const Texture &out, uint32_t stats_offset);
	// Where a field's blocks are when they have moved `t` of their vectors, into `keys`: one block key per cell (kNoBlock
	// where none lands).
	void splatInto(const Texture &keys, const Texture &field, float t);
	bool readFieldTexture(const Texture &texture, std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h);
	Timing *beginTiming();
	void endTiming(Timing *timing);
	void pollTiming();

	bool makeTexture(Texture *texture, uint32_t width, uint32_t height, DXGI_FORMAT format, std::string *error);
	Constants levelConstants(int level) const;
	void dispatch(ID3D11ComputeShader *shader, const Constants &constants, const Bind &bind, uint32_t width, uint32_t height);

	static constexpr int kIdle = 0;
	static constexpr int kCompiling = 1;
	static constexpr int kBuilt = 2;
	static constexpr int kFailed = 3;
	static constexpr std::size_t kKernelCount = 14; // GeneratorKernelNames(): its table and adopt()'s are checked against it
	// What one build makes (plan 11): written by the shared compile worker (RunBuild), taken by the generator on its own thread
	// once `state` is kBuilt (adopt). A generator that is released lets go of it; a build still running then finishes alone,
	// saves its bytecode to the cache, and its objects are released with it. `state` is the only point the two threads meet:
	// the worker stores it last, and the generator reads the objects only after it has seen kBuilt (or the error after kFailed).
	struct Build {
		Microsoft::WRL::ComPtr<ID3D11Device> device;
		std::atomic<int> state{kCompiling};
		std::string error; // written before state becomes kFailed
		std::array<Microsoft::WRL::ComPtr<ID3D11ComputeShader>, kKernelCount> shaders; // GeneratorKernelNames() order
		Microsoft::WRL::ComPtr<ID3D11Buffer> constants, stats, noise_bins;
		Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> stats_srv;
		Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> stats_uav, noise_bins_uav;
	};
	// The worker's job: the shaders and buffers, into `build`. It returns early, leaving the state kCompiling, when the shared
	// worker is stopping (the program ends).
	static void RunBuild(const std::shared_ptr<Build> &build);
	void adopt(); // owner thread: once the build is kBuilt, copies its objects into the members below (once)
	bool usable(); // owner thread: adopt(), then whether the shaders are adopted and the textures made
	std::shared_ptr<Build> build_;
	bool adopted_ = false;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	// The build's objects, once adopted.
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> luma_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> down_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> search_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> refine_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> smooth_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> noise_vote_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> noise_pick_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> repair_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> answer_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> fill_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> layers_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> layer_check_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> splat_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> warp_cs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> stats_; // raw: the counts (frame_generator.cpp, kStats...)
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> stats_srv_;
	Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> stats_uav_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> noise_bins_; // raw: the histograms of the noise measurement (kNoiseWords counts)
	Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> noise_bins_uav_;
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
	Texture field_checked_;       // the forward field after the check's answer (blocks with no true match marked)
	Texture field_back_checked_;  // the backward field after it
	Texture field_final_;       // the forward field, finished: checked against the backward field
	Texture field_back_final_;  // the backward field, finished
	Texture layers_matched_;      // R8_UINT, the frame's size: the forward field's layer of each pixel of A (cs_layers)
	Texture layers_back_matched_; // the backward field's layer of each pixel of B
	Texture layers_;            // the same after their forward-backward check (cs_layer_check): what the warp reads
	Texture layers_back_;
	Texture alternates_;        // the forward field's alternate entries, ten a block (a grid ten times as wide)
	Texture alternates_back_;   // the backward field's
	Texture keys_t_;      // R32_UINT, a cell per block: A's blocks at the frame's t
	Texture keys_back_t_; // the same for B's blocks
	Texture output_;      // R8G8B8A8_UNORM, the frame's size
	bool timing_on_ = false;
	GeneratorQuality quality_;
	int small_level_passes_ = GeneratorSetting::kSmallLevelPasses; // the smaller levels' smoothing passes (setQuality)
	bool timing_made_ = false; // the queries were made since the last release()
	std::array<Timing, 4> timing_;
	std::size_t timing_next_ = 0;
	uint64_t timing_serial_ = 0;
	uint64_t time_serial_ = 0;
	uint64_t taken_serial_ = 0;
	uint64_t timing_begun_ = 0; // timestamp queries begun (timingQueriesBegun)
	double time_ms_ = 0.0;
	bool time_new_pair_ = false; // the newest time's frame computed its pair's motion fields
	std::array<Extent, GeneratorSetting::kLevels> sizes_{};
	std::array<Extent, GeneratorSetting::kLevels> blocks_{};
	uint32_t width_ = 0;
	uint32_t height_ = 0;
	uint64_t motion_key_ = 0;
	// The B and the key of the last pair whose fields were computed, held (so that no other view can take B's place) only to
	// tell whether the next pair starts at it: the same view and, when both pairs have keys, the frame id (PairKey) of this
	// pair's A is the one of the last pair's B. Empty before the first pair, after forgetPair(), resize() and release().
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> previous_b_;
	uint64_t previous_key_ = 0;
};

// The generator's 14 kernels (their entry points), in the order a build makes them.
const std::vector<const char *> &GeneratorKernelNames();
// Warming (plan 11): queues a job on the shared compile worker, at below-normal thread priority, that loads or compiles the
// generator's kernels to bytecode only (no device), so that a later start() finds them all in the shader cache. A start()
// that comes before warming has ended waits for it on the same worker. Returns at once; one warm job at a time.
void WarmGeneratorShaders();
// Checks: waits until the shared compile worker has no job waiting or running, at most timeout_ms; true when it has none.
bool GeneratorWarmIdleForCheck(uint32_t timeout_ms);

} // namespace yavcu
