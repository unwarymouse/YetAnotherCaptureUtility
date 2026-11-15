// SPDX-License-Identifier: GPL-2.0-or-later
// Bilinear + CAS and AMD FSR 1. The algorithms are AMD's (third_party/fidelityfx-cas and third_party/fidelityfx-fsr,
// MIT); these wrappers only define the callbacks the headers ask for and call their setup and filter functions,
// one output pixel per pixel-shader invocation.
#include "output/scaling_chain.h"
#include <string>
#include "output/scaling_hlsl.h"
#include "output/shader_compile.h"

namespace yavcu {

namespace {

// After kPassPrelude. CAS sharpens the Bilinear pass's result at the output size (no scaling).
const char kCasShader[] = R"(
#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"
cbuffer Cas : register(b1)
{
	float4 cas; // x: the sharpness, 0 to 1
};
AF3 CasLoad(ASU2 p) { return src.Load(int3(ClampTexel(int2(p)), 0)).rgb; }
void CasInput(inout AF1 r, inout AF1 g, inout AF1 b) {}
#include "ffx_cas.h"

float4 ps_cas(float4 svpos : SV_Position) : SV_Target
{
	AU4 const0, const1;
	CasSetup(const0, const1, cas.x, out_size.x, out_size.y, out_size.x, out_size.y);
	AF3 c;
	CasFilter(c.r, c.g, c.b, OutputPixel(svpos.xy), const0, const1, true);
	return float4(c, 1);
}
)";

// After kPassPrelude. EASU from the copied source part to the output size, then RCAS at the output size.
const char kFsrShader[] = R"(
#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"
cbuffer Fsr : register(b1)
{
	float4 fsr_easu; // EASU: the input part's width and height, the source copy's width and height
	float4 fsr_more; // EASU: the input part's offset in the copy (xy); RCAS: its sharpness in stops (z)
};
#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return src.GatherRed(linear_clamp, p); }
AF4 FsrEasuGF(AF2 p) { return src.GatherGreen(linear_clamp, p); }
AF4 FsrEasuBF(AF2 p) { return src.GatherBlue(linear_clamp, p); }
#define FSR_RCAS_F 1
AF4 FsrRcasLoadF(ASU2 p) { return src.Load(int3(ClampTexel(int2(p)), 0)); }
void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}
#include "ffx_fsr1.h"

float4 ps_easu(float4 svpos : SV_Position) : SV_Target
{
	AU4 con0, con1, con2, con3;
	FsrEasuConOffset(con0, con1, con2, con3, fsr_easu.x, fsr_easu.y, fsr_easu.z, fsr_easu.w, out_size.x, out_size.y,
			 fsr_more.x, fsr_more.y);
	AF3 c;
	FsrEasuF(c, OutputPixel(svpos.xy), con0, con1, con2, con3);
	return float4(c, 1);
}

float4 ps_rcas(float4 svpos : SV_Position) : SV_Target
{
	AU4 con;
	FsrRcasCon(con, fsr_more.z);
	AF3 c;
	FsrRcasF(c.r, c.g, c.b, OutputPixel(svpos.xy), con);
	return float4(c, 1);
}
)";

} // namespace

bool ScalingChain::buildCas(std::string *error)
{
	if (cas_ps_)
		return true;
	ResourceInclude include({{"ffx_a.h", L"YAVCU_CAS_FFX_A"}, {"ffx_cas.h", L"YAVCU_CAS_FFX_CAS"}});
	if (makePixelShader(std::string(kPassPrelude) + kCasShader, "Could not compile the CAS shader", "ps_cas", nullptr,
			    &include, &cas_ps_, error))
		return true;
	if (error && !include.error().empty())
		*error += " " + include.error();
	return false;
}

bool ScalingChain::buildFsr(std::string *error)
{
	if (easu_ps_ && rcas_ps_)
		return true;
	ResourceInclude include({{"ffx_a.h", L"YAVCU_FSR_FFX_A"}, {"ffx_fsr1.h", L"YAVCU_FSR_FFX_FSR1"}});
	const std::string source = std::string(kPassPrelude) + kFsrShader;
	if (makePixelShader(source, "Could not compile the FSR 1 EASU shader", "ps_easu", nullptr, &include, &easu_ps_, error) &&
	    makePixelShader(source, "Could not compile the FSR 1 RCAS shader", "ps_rcas", nullptr, &include, &rcas_ps_, error))
		return true;
	if (error && !include.error().empty())
		*error += " " + include.error();
	return false;
}

bool ScalingChain::runCas(const ScalingPass &pass, const PassIo &io, float sharpness)
{
	const float constants[4] = {sharpness, 0.0f, 0.0f, 0.0f};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f);
	drawPass(cas_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

bool ScalingChain::runFsrEasu(const ScalingPass &pass, const PassIo &io)
{
	const float constants[8] = {(float)pass.input.w, (float)pass.input.h, (float)io.input_size.w, (float)io.input_size.h,
				    (float)pass.input.x, (float)pass.input.y, 0.0f, 0.0f};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f);
	drawPass(easu_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

bool ScalingChain::runFsrRcas(const ScalingPass &pass, const PassIo &io, float stops)
{
	const float constants[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, stops, 0.0f};
	setFilterConstants(constants, sizeof(constants));
	setPassConstants(pass, io.viewport, 0.0f, 0.0f);
	drawPass(rcas_ps_.Get(), &io.input, 1, io.output, io.viewport);
	return true;
}

} // namespace yavcu
