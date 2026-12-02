// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): a compiled effect run on a Direct3D 11 device. The HLSL of effect_compiler.h compiled with D3DCompile
// (shader model 5), the effect's textures, samplers and uniform buffer, and one technique's passes from an input picture into an
// output picture (alpha 1). It runs on the device it is given: libobs's in the filter (reshade_filter.h, between two
// SwapDeviceContextState calls), the engine check's own in its check.
#pragma once
#include <d3d11.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace yavcu {

struct CompiledEffect;
struct FrameValues;

// A source= texture's picture, read and scaled to the texture's size (PrepareEffectData): width x height texels of `channels` bytes
// each (4 for RGBA8, 2 for RG8, 1 for R8).
struct EffectTextureData {
	std::string name; // the texture's unique name (reshadefx::texture::unique_name)
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t channels = 0;
	std::vector<uint8_t> pixels;
};
// What EffectRuntime::create needs besides the compiled effect, all made off the graphics thread: the bytecode of each entry point
// (vs_5_0, ps_5_0 or cs_5_0, in the order of CompiledEffect::hlsl) and the pictures of the source= textures.
struct EffectBytecode {
	std::vector<std::pair<std::string, std::string>> code;
	std::vector<EffectTextureData> textures;
};
// D3DCompile of every entry point (D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1, as ReShade's own default). False
// with *error: FirstError of D3DCompile's messages (relative to the shaders folder); no device is needed. keep_going (when given)
// is asked before each entry point: false stops the work (false, *error empty), so a filter being destroyed does not wait for the
// rest of a long compile.
bool CompileEntryPoints(const CompiledEffect &effect, const std::filesystem::path &shaders_folder, EffectBytecode *out,
			std::string *error, const std::function<bool()> &keep_going = {});
// Finds every source= texture in textures_folder or its subfolders (sorted; plan decision 14), reads it with QImageReader and scales
// it to the texture's size, into out->textures; also compiles the runtime's own output pass once for the process. No device; a
// worker thread may call it. False with *error (the Status's text after "Could not compile: "). keep_going as in
// CompileEntryPoints, asked before each texture.
bool PrepareEffectData(const CompiledEffect &effect, const std::filesystem::path &textures_folder, EffectBytecode *out,
		       std::string *error, const std::function<bool()> &keep_going = {});

class EffectRuntime {
public:
	EffectRuntime();
	~EffectRuntime();
	EffectRuntime(const EffectRuntime &) = delete;
	EffectRuntime &operator=(const EffectRuntime &) = delete;

	// Makes everything for the technique named `technique` (empty or not found: the first) at width x height: the shaders, the
	// back buffer and its copy for COLOR, a 1x1 DEPTH of 0, the effect's textures (source= ones filled from code.textures, which
	// PrepareEffectData made), samplers, states and the uniform buffer. Only Direct3D objects are made and filled here: no file is
	// read and nothing is compiled. False with *error (the Status's text after "Could not compile: ").
	// create drops whatever an earlier create made before it knows whether the new effect works, so the filter makes a new
	// EffectRuntime for each new effect and swaps it in only when create succeeded.
	bool create(ID3D11Device *device, const CompiledEffect &effect, const EffectBytecode &code, const std::string &technique,
		    uint32_t width, uint32_t height, std::string *error);
	// The uniform buffer's bytes (UniformBytes); the special uniforms are written over a copy at each render.
	void setUniforms(const std::vector<uint8_t> &bytes);
	// Runs the technique: input (width x height, R8G8B8A8 TYPELESS or UNORM) into output (the same). Ends with the context's
	// ClearState: a caller that shares the context swaps its own state around this (the filter does).
	bool render(ID3D11DeviceContext *context, ID3D11Texture2D *input, ID3D11Texture2D *output, const FrameValues &frame);

	ID3D11Device *device() const;
	const std::string &techniqueName() const; // the technique run: its ui_label, else its name (the Status's)
	size_t passCount() const;

private:
	struct Impl;
	std::unique_ptr<Impl> d;
};

} // namespace yavcu
