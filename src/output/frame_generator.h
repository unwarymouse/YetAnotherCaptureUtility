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
	static constexpr float kLambda = 4.0f;            // the cost of one pixel away from the predicted vector, in units of a block's sum of differences
	static constexpr uint32_t kCutBlockSad = 20 * 64; // a block matches badly above a mean of 20 levels of 255 per pixel
	static constexpr uint32_t kCutTenths = 7;         // a scene cut: more than 7 tenths of the blocks match badly
	static constexpr float kAgreeLevels = 24.0f;      // two samples agree when red, green and blue differ by at most 24 in sum
	// The smoothing's 3 by 3 vector median replaces a block's own vector only if the block's plain sum of differences with the
	// median is at most this much worse than with its own vector: 128, 2 levels a pixel on average over the block's 64. A real
	// small object (16 by 16 pixels, 2 by 2 blocks) has a far better own match than the median's zero, while a stray vector in
	// a flat or ambiguous area has about the same sum as the median and is replaced.
	static constexpr uint32_t kMedianKeepMargin = 128;
};

// One vector of the motion field: where the 8 by 8 block of A is in B (pixels of the frame), and the sum of the brightness
// differences of that match (0 to 16320).
struct MotionVector {
	int x = 0;
	int y = 0;
	uint32_t sad = 0;
};

// The program's own frame generator (plan 8), written for this program. From two real frames A and B (8-bit BGRA textures
// of the captured size on the presenter's device) it computes one motion field per pair (hierarchical block matching on
// the brightness, then a smoothing pass) and, from it, the picture at any moment t between them. Compute shaders,
// shader model 5, compiled on a worker thread of its own (CompileAhead) when the generator starts, never inside a present.
// Every other call is made on the thread that owns the device context (the output thread, or the self-test's bench).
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

	// The motion field of the pair (a, b), both frames of the resize() size. `pair_key` names the pair: the same non-zero
	// key as the last call reuses its field (one field per pair); 0 always computes. False when not ready.
	bool computeMotion(ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, uint64_t pair_key);
	// Checks: the last field (one vector per block of the frame, row by row) and its scene-cut figures (the blocks whose
	// mean brightness difference is above 20 levels, and all blocks). Both wait for the graphics card.
	bool readMotion(std::vector<MotionVector> *field, uint32_t *blocks_w, uint32_t *blocks_h);
	bool readCutFigures(uint32_t *poor, uint32_t *blocks);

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
	// What one dispatch reads (t0 to t8) and writes (u0 to u4).
	struct Bind {
		ID3D11ShaderResourceView *srv[9] = {};
		ID3D11UnorderedAccessView *uav[5] = {};
	};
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
	// Where A's blocks are at t, into `keys`: one block key per cell (kNoBlock where none lands).
	void splatInto(const Texture &keys, float t);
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
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> splat_cs_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> warp_cs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> stats_; // 16 bytes, raw: blocks that match badly, all blocks
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> stats_srv_;
	Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> stats_uav_;
	// Made by resize().
	std::array<Texture, GeneratorSetting::kLevels> luma_a_;
	std::array<Texture, GeneratorSetting::kLevels> luma_b_;
	std::array<Texture, GeneratorSetting::kLevels> field_;
	Texture field_final_;
	Texture keys_t_;  // R32_UINT, a cell per block: A's blocks at the frame's t
	Texture keys_b_;  // the same at t = 1 (where A's blocks are in B), once per pair
	Texture output_;  // R8G8B8A8_UNORM, the frame's size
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
