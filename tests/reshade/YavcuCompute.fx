// SPDX-License-Identifier: GPL-2.0-or-later
// The compute test effect (plan 24): a compute pass fills a storage texture, a pixel pass shows it.
#include "YavcuCommon.fxh"

texture YavcuComputeTex { Width = 8; Height = 8; Format = RGBA8; };
sampler YavcuComputeSampler { Texture = YavcuComputeTex; };
storage YavcuComputeStore { Texture = YavcuComputeTex; };

void FillCS(uint3 id : SV_DispatchThreadID)
{
	tex2Dstore(YavcuComputeStore, int2(id.xy), float4(0.25, 0.5, 0.75, 1.0));
}

float4 ShowPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuComputeSampler, float2(0.5, 0.5));
}

technique YavcuCompute
{
	pass Fill { ComputeShader = FillCS<8, 8>; DispatchSizeX = 1; DispatchSizeY = 1; }
	pass Show { VertexShader = YavcuFullscreenVS; PixelShader = ShowPS; }
}
