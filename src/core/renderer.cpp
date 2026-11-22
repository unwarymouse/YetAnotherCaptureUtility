// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/renderer.h"

namespace yavcu {

const char *RendererIniValue(Renderer renderer)
{
	switch (renderer) {
	case Renderer::D3D10:
		return "d3d10";
	case Renderer::D3D12:
		return "d3d12";
	case Renderer::D3D11:
		break;
	}
	return "d3d11";
}

bool ParseRenderer(const std::string &text, Renderer *renderer)
{
	if (text == "d3d10") {
		*renderer = Renderer::D3D10;
		return true;
	}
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
	switch (renderer) {
	case Renderer::D3D10:
		return "Direct3D 10";
	case Renderer::D3D12:
		return "Direct3D 12";
	case Renderer::D3D11:
		break;
	}
	return "Direct3D 11";
}

std::string RendererFallbackNoticeText(Renderer failed, const std::string &reason)
{
	const std::string name = RendererName(failed);
	return name + " could not be used, so the picture is drawn with Direct3D 11.\n\nReason: " + reason + "\n\nThe program tries " +
	       name + " again at the next start, or when you choose it again in Video > Renderer.";
}

const char *RendererFallbackNoticeTitle(Renderer failed)
{
	switch (failed) {
	case Renderer::D3D10:
		return "Direct3D 10 not used";
	case Renderer::D3D12:
		return "Direct3D 12 not used";
	case Renderer::D3D11:
		break;
	}
	return "Direct3D 11 not used";
}

} // namespace yavcu
