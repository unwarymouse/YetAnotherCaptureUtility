// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "core/scaling.h"
#include "output/compile_ahead.h"

namespace yavcu {

// Draws the captured frame into a render target as a ScalingPlan says (core/scaling.h), on the presenter's device
// and immediate context. A filter's shaders are built ahead on the chain's worker thread (CompileAhead, plan 8): when the
// presenter asks (prepareAhead: the filter was chosen, the output was built again), never inside a draw; Bilinear's (the
// presenter's shader before plan 7) at init. The textures between passes are kept and made again when a size changes. The
// graphics card's time of each draw is measured with timestamp queries and read back a few presents later, never waited
// for, and only while the timing is switched on (setTiming). Every call is made on one thread (the output thread, or the
// self-test's bench thread); the worker only compiles and makes objects with the device, one filter at a time, and a
// filter's objects are read only after its bit in built_ is set (see plan 8, Task 2). The definitions are in
// scaling_chain.cpp and, per group of filters, scaling_amd.cpp, scaling_nis_sgsr.cpp, scaling_anime4k.cpp and scaling_xbr.cpp.
class ScalingChain {
public:
	ScalingChain() = default;
	~ScalingChain() { release(); }
	ScalingChain(const ScalingChain &) = delete;
	ScalingChain &operator=(const ScalingChain &) = delete;

	// Builds what every plan needs: the bilinear shader, the samplers, the constant buffers, the vertex shader of
	// the other passes. False, with *error, when the bilinear path cannot be built (the presenter's init fails then).
	// Forgets which filters failed before. Bilinear is Ready afterwards.
	bool init(ID3D11Device *device, ID3D11DeviceContext *context, std::string *error);
	// Waits for the worker, then releases everything.
	void release();

	enum class State { Ready, Pending, Failed };
	// Starts building `filter` on the worker thread unless it is built, has failed or is being built; returns at once.
	// Does nothing before init().
	void prepareAhead(ScalingFilter filter);
	// Whether `filter` can be drawn now; never compiles. Pending: being built ahead, or not asked for yet (call
	// prepareAhead). Failed: the first such answer for a filter sets *error to why; later ones leave it untouched, until init().
	State stateOf(ScalingFilter filter, std::string *error);
	// The synchronous form, for the self-test's bench: builds `filter` if needed and waits for the worker (at most 60 s).
	// True when it can be drawn; the first false for a filter sets *error, later calls return false without a text, until init().
	bool prepare(ScalingFilter filter, std::string *error);
	// Draws `frame` (the whole captured texture, frame_size) as `plan` says into `target`, which the caller has
	// cleared to black; plan.used must be Ready. False, with *error, when a texture of the plan cannot be made: nothing
	// has been drawn then, and the filter counts as failed.
	bool draw(ID3D11ShaderResourceView *frame, Size frame_size, const ScalingPlan &plan, ID3D11RenderTargetView *target,
		  std::string *error);
	// The newest graphics-card time of a draw that has not been taken yet: its filter and its time in ms. False when
	// no new one has come back.
	bool takeGpuTime(ScalingFilter *filter, double *ms);
	// Checks: `filter` (an int value of ScalingFilter; -1 none) fails whenever it is built, with the text "The check made
	// this filter fail to build.", through the normal failure path, until this is called with -1 (the choice survives
	// init()). With -1 a filter that has already failed stays failed: only init() lets it be built again.
	void failForCheck(int filter);
	// True when the device was removed or reset (GetDeviceRemovedReason fails): a draw that failed then failed because of
	// the device, not the filter, and the present's own failure leads to the rebuild.
	bool deviceRemoved() const { return device_ && FAILED(device_->GetDeviceRemovedReason()); }
	// Whether the draws are timed (off after init and release). Off, no timestamp query is begun, ended or polled and
	// takeGpuTime has nothing; the queries are made the first time it is turned on (after init), so nothing is
	// allocated for timing until someone reads the time. Turning it on forgets draws still waiting for their result.
	void setTiming(bool on);
	// Checks: the textures the chain has created since it was made (every pass texture, every filter's own). From any thread.
	uint64_t texturesMade() const { return textures_made_; }

private:
	// A texture between passes and its views.
	struct Texture {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
		Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
		Size size;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	};
	// What one pass reads and writes.
	struct PassIo {
		ID3D11ShaderResourceView *input = nullptr; // the frame for the first pass, else the previous pass's texture
		ID3D11Resource *input_resource = nullptr;  // the same as a resource (CopySource copies from it)
		Size input_size;                           // the whole input texture's size
		ID3D11RenderTargetView *output = nullptr;  // the pass's texture, or the target for the last pass
		ID3D11Resource *output_resource = nullptr; // the pass's texture; null for the last pass
		Rect viewport;                             // where the pass draws: `visible` for the last pass, else the whole texture
	};
	// One set of timestamp queries; a slot is used again once its result has been read.
	struct Timing {
		Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
		Microsoft::WRL::ComPtr<ID3D11Query> begin;
		Microsoft::WRL::ComPtr<ID3D11Query> end;
		ScalingFilter filter = ScalingFilter::Bilinear;
		uint64_t serial = 0;
		bool pending = false;
	};

	// The worker's job for one filter: compiles and makes its shaders and tables. True when it can be drawn.
	bool build(ScalingFilter filter, std::string *error);
	bool ensureTexture(Texture *texture, Size size, DXGI_FORMAT format, bool unordered, std::string *error);
	bool makePixelShader(const std::string &source, const char *what, const char *entry, const D3D_SHADER_MACRO *defines,
			     ID3DInclude *include, Microsoft::WRL::ComPtr<ID3D11PixelShader> *shader, std::string *error);
	bool makeComputeShader(const std::string &source, const char *what, const char *entry, const D3D_SHADER_MACRO *defines,
			       ID3DInclude *include, Microsoft::WRL::ComPtr<ID3D11ComputeShader> *shader, std::string *error);
	// The Pass constant buffer (b0) for `pass` drawn at `viewport`, with the two pass parameters.
	void setPassConstants(const ScalingPass &pass, const Rect &viewport, float param0, float param1);
	// A filter's own constants (b1), at most 64 bytes.
	void setFilterConstants(const void *data, size_t bytes);
	// One full-viewport triangle with pass_vs_ and `shader`, the inputs at t0.., both constant buffers and both samplers.
	void drawPass(ID3D11PixelShader *shader, ID3D11ShaderResourceView *const *inputs, UINT input_count,
		      ID3D11RenderTargetView *output, const Rect &viewport);
	void unbind(UINT inputs); // clears the shader resources and the render target the last pass bound
	bool runPass(const ScalingPlan &plan, const ScalingPass &pass, const PassIo &io, std::string *error);
	void drawBilinear(const ScalingPass &pass, const PassIo &io);
	void createTimingQueries(); // optional: a slot whose queries cannot be made is never used
	Timing *beginTiming(ScalingFilter filter);
	void endTiming(Timing *timing);
	void pollTiming();

	// Built here (scaling_chain.cpp).
	bool buildOwn(Microsoft::WRL::ComPtr<ID3D11PixelShader> *shader, const char *entry, const char *what, std::string *error);
	bool buildLanczos(std::string *error); // Task 3
	// Built in scaling_amd.cpp (Task 5): Bilinear + CAS, and FSR 1's EASU and RCAS.
	bool buildCas(std::string *error);
	bool buildFsr(std::string *error);
	bool runCas(const ScalingPass &pass, const PassIo &io, float sharpness);
	bool runFsrEasu(const ScalingPass &pass, const PassIo &io);
	bool runFsrRcas(const ScalingPass &pass, const PassIo &io, float stops);
	// Built in scaling_nis_sgsr.cpp (Task 6).
	bool buildNis(std::string *error);
	bool buildSgsr(std::string *error);
	bool runNis(const ScalingPass &pass, const PassIo &io, float sharpness, std::string *error);
	bool runSgsr(const ScalingPass &pass, const PassIo &io, float edge_sharpness);
	// Built in scaling_anime4k.cpp (Task 7) and scaling_xbr.cpp (Task 8).
	bool buildAnime4K(std::string *error);
	bool runAnime4K(const ScalingPass &pass, const PassIo &io, std::string *error);
	bool buildXbr(std::string *error);
	bool runXbr(const ScalingPass &pass, const PassIo &io);

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	// The bilinear path: the presenter's shader before plan 7, unchanged, with its 32-byte constant buffer.
	Microsoft::WRL::ComPtr<ID3D11VertexShader> bilinear_vs_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> bilinear_ps_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> crop_buffer_;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp_; // also the bilinear path's sampler
	Microsoft::WRL::ComPtr<ID3D11SamplerState> point_clamp_;
	// Every other pass: the shared vertex shader and the two constant buffers (b0 Pass, b1 the filter's own).
	Microsoft::WRL::ComPtr<ID3D11VertexShader> pass_vs_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> pass_buffer_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> filter_buffer_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> nearest_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> sharp_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> lanczos_h_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> lanczos_v_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> cas_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> easu_ps_;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> rcas_ps_;
	Microsoft::WRL::ComPtr<ID3D11ComputeShader> nis_cs_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> nis_coef_scale_;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> nis_coef_usm_;
	Microsoft::WRL::ComPtr<ID3D11Buffer> nis_buffer_; // NISConfig, 256 bytes
	uint32_t nis_block_w_ = 32;
	uint32_t nis_block_h_ = 24;
	Texture nis_output_; // the scaler's result (an unordered access texture), copied into the output
	Microsoft::WRL::ComPtr<ID3D11PixelShader> sgsr_ps_;
	std::array<Microsoft::WRL::ComPtr<ID3D11PixelShader>, 9> anime4k_ps_;
	std::array<Texture, 8> anime4k_textures_; // conv2d_tf, conv2d_1_tf .. conv2d_6_tf, conv2d_last_tf
	Microsoft::WRL::ComPtr<ID3D11PixelShader> xbr_ps_;
	std::vector<Texture> textures_; // one per pass output except the last (a CopySource pass uses copy_textures_)
	std::array<Texture, 2> copy_textures_; // a CopySource pass's output, one per source format (copyTexture)
	std::size_t copy_last_ = 0;            // the one used last
	std::vector<Texture *> outputs_;       // draw(): each pass's output texture
	Texture &copyTexture(DXGI_FORMAT format);
	std::atomic<uint64_t> textures_made_{0};
	// Compile ahead (plan 8): the worker, and what it has done. built_ and failed_ hold ScalingBit of each filter; a job
	// writes its filter's text into fail_text_ before it sets the filter's bit in failed_. reported_ (calling thread only):
	// the failures stateOf has passed on.
	CompileAhead ahead_;
	std::atomic<uint32_t> built_{0};
	std::atomic<uint32_t> failed_{0};
	std::array<std::string, kScalingFilterCount> fail_text_;
	uint32_t reported_ = 0;
	std::atomic<int> fail_for_check_{-1};
	bool timing_on_ = false;
	bool timing_queries_made_ = false; // createTimingQueries ran since init
	std::array<Timing, 4> timing_;
	std::size_t timing_next_ = 0;
	uint64_t timing_serial_ = 0;     // the serial of the newest draw that was timed
	uint64_t time_serial_ = 0;       // the serial of the newest time read back
	uint64_t taken_serial_ = 0;      // the serial of the last time takeGpuTime returned
	ScalingFilter time_filter_ = ScalingFilter::Bilinear;
	double time_ms_ = 0.0;
};

} // namespace yavcu
