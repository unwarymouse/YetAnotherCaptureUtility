// SPDX-License-Identifier: GPL-2.0-or-later
// The preprocessor test effect (plan 24): ReShade's standard macros, and definitions from the filter's settings choose the
// technique.
#if __RESHADE__ != 60800 || BUFFER_COLOR_BIT_DEPTH != 8 || RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN != 0 || BUFFER_COLOR_SPACE != 1
	#error "the standard macros are not ReShade 6.8.0's"
#endif
#ifndef YAVCU_LEVEL
	#define YAVCU_LEVEL 1
#endif
#include "YavcuCommon.fxh"

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };

float4 ShowPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuBackBuffer, texcoord) * float4(BUFFER_RCP_WIDTH * BUFFER_WIDTH, BUFFER_RCP_HEIGHT * BUFFER_HEIGHT, 1.0, 1.0);
}

#if YAVCU_LEVEL == 2 && RESHADE_DEPTH_INPUT_IS_REVERSED == 0
technique LevelTwoNotReversed
#elif YAVCU_LEVEL == 2
technique LevelTwo
#else
technique LevelOne
#endif
{
	pass { VertexShader = YavcuFullscreenVS; PixelShader = ShowPS; }
}
