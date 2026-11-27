// SPDX-License-Identifier: GPL-2.0-or-later
// The pass state test effect (plan 24): a cleared render target with two mip levels, its mipmaps, and additive blending onto the
// picture.
#include "YavcuCommon.fxh"

texture YavcuSmallTex { Width = 16; Height = 16; Format = RGBA8; MipLevels = 2; };
sampler YavcuSmall { Texture = YavcuSmallTex; };

float4 GreyPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return float4(0.25, 0.25, 0.25, 1.0);
}

float4 AddPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return float4(tex2Dlod(YavcuSmall, float4(texcoord, 0.0, 1.0)).rgb, 0.0);
}

technique YavcuStates
{
	pass Grey { VertexShader = YavcuFullscreenVS; PixelShader = GreyPS; RenderTarget = YavcuSmallTex; ClearRenderTargets = true; }
	pass Add { VertexShader = YavcuFullscreenVS; PixelShader = AddPS; BlendEnable = true; SrcBlend = ONE; DestBlend = ONE; }
}
