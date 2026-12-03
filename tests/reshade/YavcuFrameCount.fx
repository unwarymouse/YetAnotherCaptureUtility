// SPDX-License-Identifier: GPL-2.0-or-later
// The deinterlacing check's animated effect (plan 26, the final review): the picture passed through unchanged, except a block of 16
// by 16 pixels in the top-left corner whose red follows the frame count, so the picture differs at every frame of the canvas, as with
// an effect that uses timer, framecount or random.
#include "YavcuCommon.fxh"

uniform int Frames < source = "framecount"; >;

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };

float4 FrameCountPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	if (position.x < 16.0 && position.y < 16.0)
		return float4((Frames % 256) / 255.0, 0.0, 0.0, 1.0);
	return tex2D(YavcuBackBuffer, texcoord);
}

technique YavcuFrameCount { pass { VertexShader = YavcuFullscreenVS; PixelShader = FrameCountPS; } }
