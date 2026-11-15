// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/shader_compile.h"
#include <cstdio>
#include <utility>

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

bool LoadShaderResource(const wchar_t *name, std::string *text)
{
	HMODULE module = GetModuleHandleW(nullptr);
	HRSRC found = FindResourceW(module, name, RT_RCDATA);
	if (!found)
		return false;
	HGLOBAL loaded = LoadResource(module, found);
	const void *data = loaded ? LockResource(loaded) : nullptr;
	const DWORD size = SizeofResource(module, found);
	if (!data || !size)
		return false;
	text->assign(static_cast<const char *>(data), size);
	return true;
}

namespace {

// Replaces the one line of `text` that equals `line` (a carriage return at its end ignored). False when there is not
// exactly one such line.
bool ReplaceLine(std::string *text, const char *line, const char *replacement)
{
	size_t found = std::string::npos, found_length = 0, start = 0;
	int count = 0;
	while (start <= text->size()) {
		size_t end = text->find('\n', start);
		if (end == std::string::npos)
			end = text->size();
		size_t stop = end;
		if (stop > start && (*text)[stop - 1] == '\r')
			--stop;
		if (text->compare(start, stop - start, line) == 0) {
			found = start;
			found_length = stop - start;
			++count;
		}
		if (end == text->size())
			break;
		start = end + 1;
	}
	if (count != 1)
		return false;
	text->replace(found, found_length, replacement);
	return true;
}

} // namespace

HRESULT ResourceInclude::Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID *data, UINT *bytes)
{
	std::string wanted = name ? name : "";
	if (wanted.rfind("./", 0) == 0)
		wanted.erase(0, 2);
	for (const Entry &e : entries_) {
		if (wanted != e.include_name)
			continue;
		auto text = std::make_unique<std::string>();
		if (!LoadShaderResource(e.resource, text.get())) {
			error_ = "The shader file " + wanted + " is missing from yavcu.exe.";
			return E_FAIL;
		}
		if (e.replace_line && !ReplaceLine(text.get(), e.replace_line, e.replacement)) {
			error_ = std::string("The line \"") + e.replace_line + "\" is not in " + wanted + " exactly once.";
			return E_FAIL;
		}
		*data = text->data();
		*bytes = (UINT)text->size();
		open_.push_back(std::move(text));
		return S_OK;
	}
	error_ = "No shader file is known for #include \"" + wanted + "\".";
	return E_FAIL;
}

HRESULT ResourceInclude::Close(LPCVOID data)
{
	for (auto it = open_.begin(); it != open_.end(); ++it)
		if ((*it)->data() == data) {
			open_.erase(it);
			break;
		}
	return S_OK;
}

} // namespace yavcu
