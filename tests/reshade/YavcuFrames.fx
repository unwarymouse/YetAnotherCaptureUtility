// SPDX-License-Identifier: GPL-2.0-or-later
// The special uniform test effect (plan 24): the frame count in the red channel.
#include "YavcuCommon.fxh"

uniform int Frames < source = "framecount"; >;

float4 FramesPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return float4((Frames % 256) / 255.0, 0.0, 0.0, 1.0);
}

technique YavcuFrames { pass { VertexShader = YavcuFullscreenVS; PixelShader = FramesPS; } }
