// SPDX-License-Identifier: GPL-2.0-or-later
// The broken test effect (plan 24): a syntax error on line 6, for the "Could not compile:" status.
#include "YavcuCommon.fxh"
float4 BrokenPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return float4(1.0, 0.0, 0.0, 1.0) +;
}
technique YavcuBroken { pass { VertexShader = YavcuFullscreenVS; PixelShader = BrokenPS; } }
