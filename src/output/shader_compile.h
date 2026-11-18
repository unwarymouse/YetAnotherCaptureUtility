// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <memory>
#include <string>
#include <vector>

namespace yavcu {

// Compiles HLSL text with D3DCompile (no flags, as the presenter always did). On failure returns false and sets
// *error to "<what> (0x........)" followed by ": " and the compiler's messages (at most 1000 characters).
bool CompileShader(const std::string &source, const char *entry, const char *target, const D3D_SHADER_MACRO *defines,
		   ID3DInclude *include, const char *what, Microsoft::WRL::ComPtr<ID3DBlob> *blob, std::string *error);

// The text of an RCDATA resource of yavcu.exe (src/app/scaling_shaders.rc.in); false when it is missing. The
// resources are in yavcu.exe only: another program that links the output library (the frc check, for example) gets
// this clean failure, and not a crash, if it ever selects a filter whose shaders include such a file.
bool LoadShaderResource(const wchar_t *name, std::string *text);

// Serves #include "name" of HLSL from RCDATA resources of yavcu.exe, so third-party headers are compiled from the
// copies built into the program. An entry may replace one whole line of its file (it must be there exactly once)
// in the text that is served; the file itself is never changed.
class ResourceInclude final : public ID3DInclude {
public:
	struct Entry {
		const char *include_name;           // as written after #include, without a leading "./"
		const wchar_t *resource;            // the RCDATA resource's name
		const char *replace_line = nullptr; // a whole line to replace, or null
		const char *replacement = nullptr;
	};
	explicit ResourceInclude(std::vector<Entry> entries) : entries_(std::move(entries)) {}
	HRESULT __stdcall Open(D3D_INCLUDE_TYPE type, LPCSTR name, LPCVOID parent, LPCVOID *data, UINT *bytes) override;
	HRESULT __stdcall Close(LPCVOID data) override;
	// Why the last Open failed; empty when none did.
	const std::string &error() const { return error_; }
	// What the text of everything this handler can serve depends on, for the shader cache's key (plan 11): for each entry in
	// order, its include name, the resource's text (or "missing"), the replaced line and its replacement (each empty when
	// there is none), every piece as its decimal length, ':' and the text.
	std::string contentKey() const;

private:
	std::vector<Entry> entries_;
	std::vector<std::unique_ptr<std::string>> open_;
	std::string error_;
};

} // namespace yavcu
