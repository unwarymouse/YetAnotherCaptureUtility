// SPDX-License-Identifier: GPL-2.0-or-later
// xBR level 2 by Hyllian (MIT): the hand port third_party/xbr/xbr_lv2_2x.hlsl, one pixel shader that draws the
// copied source part at exactly twice its size with point sampling; the plan's Lanczos passes bring it to the target.
#include "output/scaling_chain.h"
#include <string>
#include "output/shader_compile.h"

namespace yavcu {

bool ScalingChain::buildXbr(std::string *error)
{
	if (xbr_ps_)
		return true;
	std::string source;
	if (!LoadShaderResource(L"YAVCU_XBR", &source)) {
		if (error)
			*error = "The xBR shader is missing from yavcu.exe.";
		return false;
	}
	return makePixelShader(source, "Could not compile the xBR shader", "ps_xbr", nullptr, nullptr, &xbr_ps_, error);
}

bool ScalingChain::runXbr(const ScalingPass &pass, const PassIo &io)
{
	const float sw = (float)io.input_size.w;
	const float sh = (float)io.input_size.h;
	const float ow = (float)pass.output.w;
	const float oh = (float)pass.output.h;
	const float constants[8] = {sw, sh, 1.0f / sw, 1.0f / sh, ow, oh, 1.0f / ow, 1.0f / oh};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f); // not read by the port; b0 stays valid
	drawPass(xbr_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

} // namespace yavcu
