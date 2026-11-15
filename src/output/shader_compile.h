// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <string>

namespace yavcu {

// Compiles HLSL text with D3DCompile (no flags, as the presenter always did). On failure returns false and sets
// *error to "<what> (0x........)" followed by ": " and the compiler's messages (at most 1000 characters).
bool CompileShader(const std::string &source, const char *entry, const char *target, const D3D_SHADER_MACRO *defines,
		   ID3DInclude *include, const char *what, Microsoft::WRL::ComPtr<ID3DBlob> *blob, std::string *error);

} // namespace yavcu
