// SPDX-License-Identifier: GPL-2.0-or-later
// The settings test effect (plan 24): one uniform of each kind the filter turns into a setting, in a known order, three special
// uniforms and two techniques.
#include "YavcuCommon.fxh"

uniform float Amount < ui_type = "slider"; ui_min = 0.0; ui_max = 2.0; ui_step = 0.05; ui_label = "Amount"; ui_tooltip = "How strong the effect is."; ui_category = "Look"; > = 1.25;
uniform int Steps < ui_type = "drag"; ui_min = 1; ui_max = 16; ui_label = "Steps"; > = 4;
uniform float Free < ui_label = "Free number"; > = 0.5;
uniform int Mode < ui_type = "combo"; ui_items = "Soft\0Hard\0Off\0"; ui_label = "Mode"; ui_tooltip = "Which curve is used."; > = 1;
uniform int Pick < ui_type = "radio"; ui_items = "Left\0Right\0"; > = 0;
uniform bool Invert < ui_label = "Invert"; ui_category = "Look"; > = true;
uniform float3 Tint < ui_type = "color"; ui_label = "Tint"; > = float3(1.0, 0.5, 0.0);
uniform float4 Glow < ui_type = "color"; ui_label = "Glow"; > = float4(0.0, 0.0, 1.0, 0.5);
uniform float2 Offset < ui_type = "slider"; ui_min = -1.0; ui_max = 1.0; ui_label = "Offset"; > = float2(0.25, -0.5);
uniform float Timer < source = "timer"; >;
uniform int Frames < source = "framecount"; >;
uniform float2 Mouse < source = "mousepoint"; >;

texture YavcuBackBufferTex : COLOR;
sampler YavcuBackBuffer { Texture = YavcuBackBufferTex; };

float4 FirstPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	float3 c = tex2D(YavcuBackBuffer, texcoord + Offset * 0.0).rgb * Amount;
	if (Invert)
		c = 1.0 - c;
	return float4(c * Tint + Glow.rgb * Glow.a + Free * Steps * 0.0 + (Mode + Pick) * 0.0 + (Timer + Frames + Mouse.x) * 0.0, 1.0);
}

float4 SecondPS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target
{
	return tex2D(YavcuBackBuffer, texcoord);
}

technique First < ui_label = "First look"; >
{
	pass { VertexShader = YavcuFullscreenVS; PixelShader = FirstPS; }
}

technique Second
{
	pass One { VertexShader = YavcuFullscreenVS; PixelShader = SecondPS; }
	pass Two { VertexShader = YavcuFullscreenVS; PixelShader = SecondPS; }
}
