// SPDX-License-Identifier: GPL-2.0-or-later
// Anime4K Upscale CNN x2 (M) by bloc97 and contributors (MIT): the hand port third_party/anime4k/
// Anime4K_Upscale_CNN_x2_M.hlsl, nine pixel shaders run in the original's order. Passes 0 to 7 work at the size of
// the copied source part, on 16-bit float textures; pass 8 writes exactly twice that size into the plan's texture,
// which the plan's Lanczos passes then bring to the target.
#include "output/scaling_chain.h"
#include <string>
#include "output/shader_compile.h"

namespace yavcu {

bool ScalingChain::buildAnime4K(std::string *error)
{
	if (anime4k_ps_[8])
		return true;
	std::string source;
	if (!LoadShaderResource(L"YAVCU_ANIME4K", &source)) {
		if (error)
			*error = "The Anime4K shader is missing from yavcu.exe.";
		return false;
	}
	for (int i = 0; i < 9; ++i) {
		const std::string entry = "ps_pass" + std::to_string(i);
		if (!makePixelShader(source, "Could not compile the Anime4K shader", entry.c_str(), nullptr, nullptr,
				     &anime4k_ps_[(size_t)i], error))
			return false;
	}
	return true;
}

bool ScalingChain::runAnime4K(const ScalingPass &pass, const PassIo &io, std::string *error)
{
	const Size size = io.input_size; // the copied source part
	for (Texture &t : anime4k_textures_)
		if (!ensureTexture(&t, size, DXGI_FORMAT_R16G16B16A16_FLOAT, false, error))
			return false;
	const float constants[4] = {(float)size.w, (float)size.h, (float)pass.output.w, (float)pass.output.h};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f); // not read by the port; b0 stays valid
	const Rect at_size{0, 0, size.w, size.h};
	// Passes 0 to 6: each reads the one before (pass 0 the source part) and writes its own texture.
	ID3D11ShaderResourceView *in = io.input;
	for (size_t i = 0; i < 7; ++i) {
		drawPass(anime4k_ps_[i].Get(), &in, 1, anime4k_textures_[i].rtv.Get(), at_size);
		in = anime4k_textures_[i].srv.Get();
	}
	// Pass 7 reads all seven.
	ID3D11ShaderResourceView *all[7];
	for (size_t i = 0; i < 7; ++i)
		all[i] = anime4k_textures_[i].srv.Get();
	drawPass(anime4k_ps_[7].Get(), all, 7, anime4k_textures_[7].rtv.Get(), at_size);
	// Pass 8: the source part and conv2d_last_tf, into the plan's texture of twice the size.
	ID3D11ShaderResourceView *last[2] = {io.input, anime4k_textures_[7].srv.Get()};
	drawPass(anime4k_ps_[8].Get(), last, 2, io.output, io.viewport);
	return true;
}

} // namespace yavcu
