/*
   Hyllian's xBR-lv2 Shader

   Copyright (C) 2011-2022 Hyllian - sergiogdb@gmail.com

   Permission is hereby granted, free of charge, to any person obtaining a
   copy of this software and associated documentation files (the
   "Software"), to deal in the Software without restriction, including
   without limitation the rights to use, copy, modify, merge, publish,
   distribute, sublicense, and/or sell copies of the Software, and to permit
   persons to whom the Software is furnished to do so, subject to the
   following conditions:

   The above copyright notice and this permission notice shall be included in
   all copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
   THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
   FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
   DEALINGS IN THE SOFTWARE.

   Incorporates some of the ideas from SABR shader. Thanks to Joshua Street.
*/

// Ported to HLSL (Shader Model 5) for YAVCU from edge-smoothing/xbr/shaders/xbr-lv2-standalone.slang of
// https://github.com/libretro/slang-shaders at commit 259ff81f4b8d63800bdaa752e3f05df3e3df3761, with the parameters
// at their defaults and drawn at exactly twice the source. The licence above (the original's) applies to this file.

cbuffer Xbr : register(b1)
{
	float4 SourceSize; // width, height, 1 / width, 1 / height of the source copy (params.SourceSize)
	float4 OutputSize; // the same of the output, twice the source (params.OutputSize)
};
Texture2D<float4> Source : register(t0);
SamplerState point_clamp : register(s1); // the preset's filter_linear0 = false

// The #pragma parameter defaults.
static const float XBR_EQ_THRESHOLD = 0.32;
static const float XBR_LV2_COEFFICIENT = 0.30;
static const float XBR_BLENDING = 1.0;

#define CORNER_C
#define lv2_cf (XBR_LV2_COEFFICIENT + 2.0)

static const float4 Ao = float4( 1.0, -1.0, -1.0, 1.0 );
static const float4 Bo = float4( 1.0,  1.0, -1.0,-1.0 );
static const float4 Co = float4( 1.5,  0.5, -0.5, 0.5 );
static const float4 Ax = float4( 1.0, -1.0, -1.0, 1.0 );
static const float4 Bx = float4( 0.5,  2.0, -0.5,-2.0 );
static const float4 Cx = float4( 1.0,  1.0, -0.5, 0.0 );
static const float4 Ay = float4( 1.0, -1.0, -1.0, 1.0 );
static const float4 By = float4( 2.0,  0.5, -2.0,-0.5 );
static const float4 Cy = float4( 2.0,  0.0, -1.0, 0.5 );
static const float4 Ci = float4(0.25, 0.25, 0.25, 0.25);

static const float3 v2f = float3( 65536, 256, 1); // vec to float encode
static const float3 Y = float3(0.2627, 0.6780, 0.0593);

// Return if A components are less than or equal B ones.
float4 LTE(float4 A, float4 B)
{
	return step(A, B);
}

// Return if A components are less than B ones.
float4 LT(float4 A, float4 B)
{
	return float4((A < B));
}

// Return logically inverted vector components. BEWARE: Only works with 0.0 or 1.0 components.
float4 NOT(float4 A)
{
	return (float4(1.0, 1.0, 1.0, 1.0) - A);
}

// Compare two vectors and return their components are different.
float4 diff(float4 A, float4 B)
{
	return float4((A != B));
}

float dist(float3 A, float3 B)
{
	return dot(abs(A-B), Y);
}

// Calculate color distance between two vectors of four pixels
float4 dist4(float4x3 A, float4x3 B)
{
	return float4(dist(A[0],B[0]), dist(A[1],B[1]), dist(A[2],B[2]), dist(A[3],B[3]));
}

// Tests if color components are under a threshold. In this case they are considered 'equal'.
float4 eq(float4x3 A, float4x3 B)
{
	return (step(dist4(A, B), (float4)(XBR_EQ_THRESHOLD)));
}

// Determine if two vector components are NOT equal based on a threshold.
float4 neq(float4x3 A, float4x3 B)
{
	return (float4(1.0, 1.0, 1.0, 1.0) - eq(A, B));
}

// Calculate weighted distance among pixels in some directions.
float4 weighted_distance(float4x3 a, float4x3 b, float4x3 c, float4x3 d, float4x3 e, float4x3 f, float4x3 g, float4x3 h)
{
	return (dist4(a,b) + dist4(a,c) + dist4(d,e) + dist4(d,f) + 4.0*dist4(g,h));
}


float4 ps_xbr(float4 svpos : SV_Position) : SV_Target
{
	// The original's vertex stage, for this pixel: TexCoord is the pixel's centre in 0..1 of the output.
	// The one deliberate difference from the original: its vertex stage multiplies TexCoord by 1.0001 (line 146 of the
	// .slang), which is left out here. That factor scales the position in source texels, so its drift grows with the
	// source width: the right half of source texel k is drawn at (k + 0.75) * 1.0001, which lies in texel k + 1 from
	// k = 2500, so a source wider than about 2500 pixels (a 2560 or a 3840 wide one) would read the wrong
	// neighbourhood in its right part. At exactly twice the source every output pixel's centre is a quarter of a
	// source pixel from a texel edge, so the factor is not needed.
	float2 texCoord = svpos.xy * OutputSize.zw;
	float aa_factor = 2.0 * OutputSize.z * SourceSize.x;
	float dx = SourceSize.z;
	float dy = SourceSize.w;
	float4 t1 = texCoord.xxxy + float4(-dx, 0, dx, -2.0 * dy); // A1 B1 C1
	float4 t2 = texCoord.xxxy + float4(-dx, 0, dx, -dy);       //  A  B  C
	float4 t3 = texCoord.xxxy + float4(-dx, 0, dx, 0);         //  D  E  F
	float4 t4 = texCoord.xxxy + float4(-dx, 0, dx, dy);        //  G  H  I
	float4 t5 = texCoord.xxxy + float4(-dx, 0, dx, 2.0 * dy);  // G5 H5 I5
	float4 t6 = texCoord.xyyy + float4(-2.0 * dx, -dy, 0, dy); // A0 D0 G0
	float4 t7 = texCoord.xyyy + float4(2.0 * dx, -dy, 0, dy);  // C4 F4 I4

	float4 edri, edr, edr_l, edr_u, px; // px = pixel, edr = edge detection rule
	float4 irlv0, irlv1, irlv2l, irlv2u;
	float4 fx, fx_l, fx_u; // inequations of straight lines.
	float3 res1, res2;
	float4 fx45i, fx45, fx30, fx60;

	float2 fp  = frac(texCoord*SourceSize.xy);

	float3 A1 = Source.SampleLevel(point_clamp, t1.xw, 0).xyz;
	float3 B1 = Source.SampleLevel(point_clamp, t1.yw, 0).xyz;
	float3 C1 = Source.SampleLevel(point_clamp, t1.zw, 0).xyz;
	float3 A  = Source.SampleLevel(point_clamp, t2.xw, 0).xyz;
	float3 B  = Source.SampleLevel(point_clamp, t2.yw, 0).xyz;
	float3 C  = Source.SampleLevel(point_clamp, t2.zw, 0).xyz;
	float3 D  = Source.SampleLevel(point_clamp, t3.xw, 0).xyz;
	float3 E  = Source.SampleLevel(point_clamp, t3.yw, 0).xyz;
	float3 F  = Source.SampleLevel(point_clamp, t3.zw, 0).xyz;
	float3 G  = Source.SampleLevel(point_clamp, t4.xw, 0).xyz;
	float3 H  = Source.SampleLevel(point_clamp, t4.yw, 0).xyz;
	float3 I  = Source.SampleLevel(point_clamp, t4.zw, 0).xyz;
	float3 G5 = Source.SampleLevel(point_clamp, t5.xw, 0).xyz;
	float3 H5 = Source.SampleLevel(point_clamp, t5.yw, 0).xyz;
	float3 I5 = Source.SampleLevel(point_clamp, t5.zw, 0).xyz;
	float3 A0 = Source.SampleLevel(point_clamp, t6.xy, 0).xyz;
	float3 D0 = Source.SampleLevel(point_clamp, t6.xz, 0).xyz;
	float3 G0 = Source.SampleLevel(point_clamp, t6.xw, 0).xyz;
	float3 C4 = Source.SampleLevel(point_clamp, t7.xy, 0).xyz;
	float3 F4 = Source.SampleLevel(point_clamp, t7.xz, 0).xyz;
	float3 I4 = Source.SampleLevel(point_clamp, t7.xw, 0).xyz;

	float4x3 b  = float4x3(B, D, H, F);
	float4x3 c  = float4x3(C, A, G, I);
	float4x3 d  = float4x3(D, H, F, B);
	float4x3 e  = float4x3(E, E, E, E);
	float4x3 f  = float4x3(F, B, D, H);
	float4x3 g  = float4x3(G, I, C, A);
	float4x3 h  = float4x3(H, F, B, D);
	float4x3 i  = float4x3(I, C, A, G);

	float4x3 i4 = float4x3(I4, C1, A0, G5);
	float4x3 i5 = float4x3(I5, C4, A1, G0);
	float4x3 h5 = float4x3(H5, F4, B1, D0);
	float4x3 f4 = float4x3(F4, B1, D0, H5);

	float4 b_   = mul(b, v2f);
	float4 c_   = mul(c, v2f);
	float4 d_   = b_.yzwx;
	float4 e_   = mul(e, v2f);
	float4 f_   = b_.wxyz;
	float4 g_   = c_.zwxy;
	float4 h_   = b_.zwxy;
	float4 i_   = c_.wxyz;

	float4 i4_  = mul(i4, v2f);
	float4 i5_  = mul(i5, v2f);
	float4 h5_  = mul(h5, v2f);
	float4 f4_  = h5_.yzwx;

	// These inequations define the line below which interpolation occurs.
	fx    = ( Ao*fp.y + Bo*fp.x );
	fx_l  = ( Ax*fp.y + Bx*fp.x );
	fx_u  = ( Ay*fp.y + By*fp.x );

	irlv0 = diff(e_,f_) * diff(e_,h_);
	irlv1 = irlv0;

#ifdef CORNER_B
	irlv1      = saturate(irlv0 * ( neq(f,b) * neq(h,d) + eq(e,i) * neq(f,i4) * neq(h,i5) + eq(e,g) + eq(e,c) ) );
#endif
#ifdef CORNER_C
	irlv1     = saturate(irlv0  * ( neq(f,b) * neq(f,c) + neq(h,d) * neq(h,g) + eq(e,i) * (neq(f,f4) * neq(f,i4) + neq(h,h5) * neq(h,i5)) + eq(e,g) + eq(e,c)) );
#endif

	irlv2l = diff(e_,g_) * diff( d_, g_);
	irlv2u = diff(e_,c_) * diff( b_, c_);

	if (XBR_BLENDING == 1.0) {
		float4 delta  = (float4)(aa_factor);
		float4 deltaL = float4(0.5, 1.0, 0.5, 1.0) * aa_factor;
		float4 deltaU = deltaL.yxwz;

		fx45i = saturate( 0.5 + (fx   - Co - Ci) / delta  );
		fx45  = saturate( 0.5 + (fx   - Co     ) / delta  );
		fx30  = saturate( 0.5 + (fx_l - Cx     ) / deltaL );
		fx60  = saturate( 0.5 + (fx_u - Cy     ) / deltaU );
	}
	else {
		fx45i = LT( Co + Ci, fx   );
		fx45  = LT(      Co, fx   );
		fx30  = LT(      Cx, fx_l );
		fx60  = LT(      Cy, fx_u );
	}

	float4 wd1 = weighted_distance( e, c,  g, i, h5, f4, h, f);
	float4 wd2 = weighted_distance( h, d, i5, f, i4,  b, e, i);

	float4 d_fg = dist4(f, g);
	float4 d_hc = dist4(h, c);

	edri      = LTE(wd1, wd2) * irlv0;
	edr       = LT( wd1, wd2) * irlv1 * NOT(edri.yzwx * edri.wxyz);
	edr_l     = LTE( lv2_cf * d_fg, d_hc ) * irlv2l * edr * (NOT(edri.yzwx) * eq(e, c));
	edr_u     = LTE( lv2_cf * d_hc, d_fg ) * irlv2u * edr * (NOT(edri.wxyz) * eq(e, g));

	fx45i = edri   * fx45i;
	fx45  = edr    * fx45;
	fx30  = edr_l  * fx30;
	fx60  = edr_u  * fx60;

	px = LTE(dist4(e,f), dist4(e,h));

	float4 maximos = max(max(fx30, fx60), max(fx45, fx45i));

	res1 = lerp(E, lerp(H, F, px.x), maximos.x);
	res2 = lerp(E, lerp(B, D, px.z), maximos.z);

	float3 res1a = lerp(res1, res2, step(dist(E, res1), dist(E, res2)));

	res1 = lerp(E, lerp(F, B, px.y), maximos.y);
	res2 = lerp(E, lerp(D, H, px.w), maximos.w);

	float3 res1b = lerp(res1, res2, step(dist(E, res1), dist(E, res2)));

	float3 res = lerp(res1a, res1b, step(dist(E, res1a), dist(E, res1b)));

	return float4(res, 1.0);
}
