// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/renderer.h"
#include <string>

using yavcu::ParseRenderer;
using yavcu::Renderer;
using yavcu::RendererFallbackNoticeText;
using yavcu::RendererFallbackNoticeTitle;
using yavcu::RendererIniValue;
using yavcu::RendererName;

TEST(renderer_ini_values_and_names)
{
	CHECK(std::string(RendererIniValue(Renderer::D3D11)) == "d3d11");
	CHECK(std::string(RendererIniValue(Renderer::D3D12)) == "d3d12");
	CHECK(std::string(RendererName(Renderer::D3D11)) == "Direct3D 11");
	CHECK(std::string(RendererName(Renderer::D3D12)) == "Direct3D 12");
}

TEST(renderer_parse_takes_only_the_two_values)
{
	Renderer r = Renderer::D3D11;
	CHECK(ParseRenderer("d3d12", &r) && r == Renderer::D3D12);
	CHECK(ParseRenderer("d3d11", &r) && r == Renderer::D3D11);
	for (const char *bad : {"D3D12", "d3d10", "12", "", " d3d12", "direct3d 12"}) {
		r = Renderer::D3D12;
		CHECK(!ParseRenderer(bad, &r));
		CHECK(r == Renderer::D3D12); // unchanged
	}
}

TEST(renderer_fallback_notice)
{
	CHECK(RendererFallbackNoticeText("Could not create the Direct3D 12 device (0x887a0004)") ==
	      "Direct3D 12 could not be used, so the picture is drawn with Direct3D 11.\n\n"
	      "Reason: Could not create the Direct3D 12 device (0x887a0004)\n\n"
	      "The program tries Direct3D 12 again at the next start, or when you choose it again in Video > Renderer.");
	CHECK(std::string(RendererFallbackNoticeTitle()) == "Direct3D 12 not used");
}
