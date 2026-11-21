// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/renderer.h"

namespace yavcu {

const char *RendererIniValue(Renderer renderer)
{
	return renderer == Renderer::D3D12 ? "d3d12" : "d3d11";
}

bool ParseRenderer(const std::string &text, Renderer *renderer)
{
	if (text == "d3d11") {
		*renderer = Renderer::D3D11;
		return true;
	}
	if (text == "d3d12") {
		*renderer = Renderer::D3D12;
		return true;
	}
	return false;
}

const char *RendererName(Renderer renderer)
{
	return renderer == Renderer::D3D12 ? "Direct3D 12" : "Direct3D 11";
}

std::string RendererFallbackNoticeText(const std::string &reason)
{
	return "Direct3D 12 could not be used, so the picture is drawn with Direct3D 11.\n\nReason: " + reason +
	       "\n\nThe program tries Direct3D 12 again at the next start, or when you choose it again in Video > Renderer.";
}

const char *RendererFallbackNoticeTitle()
{
	return "Direct3D 12 not used";
}

} // namespace yavcu
