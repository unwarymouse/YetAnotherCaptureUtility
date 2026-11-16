// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdint>
#include <string>
#include "core/adaptive.h"
#include "output/compile_ahead.h"

namespace yavcu {

// Repeat detection (plan 8): the block-difference figures of one captured picture against the one before it, on the graphics
// card (blocks of 8 by 8 pixels, the sum of each block's brightness differences; core/adaptive.h), read back at once. Its
// compute shader (shader model 5) is compiled ahead on a worker thread of its own when it starts. Every other call is made
// on the thread that owns the device context.
class RepeatDetector {
public:
	RepeatDetector() = default;
	~RepeatDetector() { release(); }
	RepeatDetector(const RepeatDetector &) = delete;
	RepeatDetector &operator=(const RepeatDetector &) = delete;

	// Starts compiling its shader for `device` (nothing when it is built or being built for this device); returns at once.
	void start(ID3D11Device *device, ID3D11DeviceContext *context);
	bool ready() const;
	std::string error() const; // why it could not be built; empty otherwise
	void release();
	// The figures of `current` against `previous` (8-bit frames of width x height): one dispatch, then a read-back that waits
	// for the graphics card. False when it is not ready or the read-back failed.
	bool compare(ID3D11ShaderResourceView *current, ID3D11ShaderResourceView *previous, uint32_t width, uint32_t height,
		     BlockDiffFigures *figures);

private:
	void build(); // the worker thread's job

	static constexpr int kIdle = 0;
	static constexpr int kCompiling = 1;
	static constexpr int kBuilt = 2;
	static constexpr int kFailed = 3;
	std::atomic<int> state_{kIdle};
	std::string error_; // written by the worker before state_ becomes kFailed
	CompileAhead ahead_;
	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> cs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> figures_; // 16 bytes, raw: blocks, the largest figure, blocks above the threshold
	Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> figures_uav_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> staging_;
};

} // namespace yavcu
