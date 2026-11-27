// SPDX-License-Identifier: GPL-2.0-or-later
// The include test effect (plan 24): YavcuCommon.fxh comes from the shaders folder, YavcuBeside.fxh from this effect's own folder.
#include "YavcuCommon.fxh"
#include "YavcuBeside.fxh"

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };

float4 IncludedPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuBackBuffer, texcoord) * YAVCU_BESIDE_FACTOR;
}

technique YavcuIncluded { pass { VertexShader = YavcuFullscreenVS; PixelShader = IncludedPS; } }
