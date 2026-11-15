// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/shader_compile.h"
#include <cstdio>

namespace yavcu {

bool CompileShader(const std::string &source, const char *entry, const char *target, const D3D_SHADER_MACRO *defines,
		   ID3DInclude *include, const char *what, Microsoft::WRL::ComPtr<ID3DBlob> *blob, std::string *error)
{
	Microsoft::WRL::ComPtr<ID3DBlob> messages;
	const HRESULT hr = D3DCompile(source.data(), source.size(), nullptr, defines, include, entry, target, 0, 0,
				      blob->ReleaseAndGetAddressOf(), &messages);
	if (SUCCEEDED(hr))
		return true;
	if (error) {
		char head[256];
		std::snprintf(head, sizeof(head), "%s (0x%08lx)", what, (unsigned long)hr);
		*error = head;
		if (messages && messages->GetBufferSize()) {
			std::string text(static_cast<const char *>(messages->GetBufferPointer()), messages->GetBufferSize());
			while (!text.empty() && (text.back() == '\0' || text.back() == '\n' || text.back() == '\r'))
				text.pop_back();
			if (text.size() > 1000)
				text.resize(1000);
			*error += ": " + text;
		}
	}
	return false;
}

} // namespace yavcu
