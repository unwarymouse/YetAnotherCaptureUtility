// SPDX-License-Identifier: GPL-2.0-or-later
// The check's test effect (plan 24): two passes, a render target of half the picture's size, a uniform from a setting and a
// texture loaded from the textures folder (source=). The picture's colour is mixed with the texture's by Strength.
#include "YavcuCommon.fxh"

uniform float Strength < ui_type = "slider"; ui_min = 0.0; ui_max = 1.0; ui_label = "Strength"; ui_tooltip = "How much of the texture's colour is mixed in."; > = 0.5;

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };
texture YavcuTintTex < source = "yavcu_check_tint.png"; > { Width = 4; Height = 4; Format = RGBA8; };
sampler YavcuTint { Texture = YavcuTintTex; };
texture YavcuHalfTex { Width = BUFFER_WIDTH / 2; Height = BUFFER_HEIGHT / 2; Format = RGBA8; };
sampler YavcuHalf { Texture = YavcuHalfTex; };

float4 MixPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return lerp(tex2D(YavcuBackBuffer, texcoord), tex2D(YavcuTint, float2(0.5, 0.5)), Strength);
}

float4 BackPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuHalf, texcoord);
}

technique YavcuCheck
{
	pass Mix { VertexShader = YavcuFullscreenVS; PixelShader = MixPS; RenderTarget = YavcuHalfTex; }
	pass Back { VertexShader = YavcuFullscreenVS; PixelShader = BackPS; }
}
