// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): ReShade's effect compiler run on one .fx file (effect_compiler.h). Every function works on its arguments
// alone (no device, no global state), so any thread may call it.
#include "reshade/effect_compiler.h"
#include <effect_codegen.hpp>
#include <effect_parser.hpp>
#include <effect_preprocessor.hpp>
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <memory>
#include <system_error>

namespace yavcu {

namespace {

std::string Utf8(const std::filesystem::path &path)
{
	return Utf8OfPath(path);
}

std::string Trimmed(const std::string &s)
{
	const size_t first = s.find_first_not_of(" \t");
	if (first == std::string::npos)
		return std::string();
	const size_t last = s.find_last_not_of(" \t");
	return s.substr(first, last - first + 1);
}

bool IsIdentifier(const std::string &s)
{
	if (s.empty() || !(std::isalpha((unsigned char)s[0]) || s[0] == '_'))
		return false;
	return std::all_of(s.begin(), s.end(), [](char c) { return std::isalnum((unsigned char)c) || c == '_'; });
}

std::string Slashed(std::string s)
{
	std::replace(s.begin(), s.end(), '\\', '/');
	return s;
}

} // namespace

// Without MB_ERR_INVALID_CHARS and WC_ERR_INVALID_CHARS the conversions put U+FFFD for what they cannot convert (effect_compiler.h).
std::filesystem::path PathFromUtf8(const std::string &text)
{
	if (text.empty())
		return std::filesystem::path();
	const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
	std::wstring wide((size_t)std::max(n, 0), L'\0');
	if (n > 0)
		MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), wide.data(), n);
	return std::filesystem::path(std::move(wide));
}

std::string Utf8OfPath(const std::filesystem::path &path)
{
	const std::wstring &wide = path.native();
	if (wide.empty())
		return std::string();
	const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
	std::string text((size_t)std::max(n, 0), '\0');
	if (n > 0)
		WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), text.data(), n, nullptr, nullptr);
	return text;
}

std::vector<std::pair<std::string, std::string>> ParseDefinitions(const std::string &text)
{
	std::vector<std::pair<std::string, std::string>> out;
	size_t start = 0;
	while (start <= text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		std::string line = text.substr(start, end - start);
		line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
		start = end + 1;
		line = Trimmed(line);
		if (line.empty())
			continue;
		const size_t eq = line.find('=');
		const std::string name = Trimmed(line.substr(0, eq));
		std::string value = eq == std::string::npos ? std::string() : Trimmed(line.substr(eq + 1));
		if (!IsIdentifier(name))
			continue;
		if (value.empty())
			value = "1";
		out.emplace_back(name, value);
	}
	return out;
}

std::string FirstError(const std::string &errors, const std::filesystem::path &shaders_folder)
{
	std::string folder = Slashed(Utf8(shaders_folder));
	if (!folder.empty() && folder.back() != '/')
		folder += '/';
	size_t start = 0;
	while (start < errors.size()) {
		size_t end = errors.find('\n', start);
		if (end == std::string::npos)
			end = errors.size();
		std::string clean = errors.substr(start, end - start);
		start = end + 1;
		clean.erase(std::remove(clean.begin(), clean.end(), '\r'), clean.end());
		clean = Trimmed(clean);
		if (clean.find("error") == std::string::npos)
			continue;
		if (folder.size() > 1 && clean.size() > folder.size() &&
		    _strnicmp(Slashed(clean).c_str(), folder.c_str(), folder.size()) == 0)
			return clean.substr(folder.size());
		return clean;
	}
	return std::string();
}

PreprocessedEffect PreprocessEffect(const EffectSource &source)
{
	reshadefx::preprocessor pp;
	// ReShade's standard macros first: the preprocessor keeps the first definition of a name, so a definition cannot change them.
	pp.add_macro_definition("__RESHADE__", std::to_string(kReshadeVersion));
	pp.add_macro_definition("__RESHADE_PERMUTATION__", "0");
	pp.add_macro_definition("__RESHADE_PERFORMANCE_MODE__", "0");
	pp.add_macro_definition("__VENDOR__", "0");
	pp.add_macro_definition("__DEVICE__", "0");
	pp.add_macro_definition("__RENDERER__", "45056"); // 0xb000: Direct3D 11
	pp.add_macro_definition("__APPLICATION__", "0");
	pp.add_macro_definition("BUFFER_WIDTH", std::to_string(source.width));
	pp.add_macro_definition("BUFFER_HEIGHT", std::to_string(source.height));
	pp.add_macro_definition("BUFFER_RCP_WIDTH", "(1.0 / BUFFER_WIDTH)");
	pp.add_macro_definition("BUFFER_RCP_HEIGHT", "(1.0 / BUFFER_HEIGHT)");
	pp.add_macro_definition("BUFFER_COLOR_SPACE", "1"); // sRGB
	pp.add_macro_definition("BUFFER_COLOR_FORMAT", std::to_string((uint32_t)reshadefx::texture_format::rgba8));
	pp.add_macro_definition("BUFFER_COLOR_BIT_DEPTH", "8");
	// The filter's definitions, then the depth definitions ReShade's own settings start with, which a definition may change.
	for (const auto &[name, value] : ParseDefinitions(source.definitions))
		pp.add_macro_definition(name, value);
	pp.add_macro_definition("RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN", "0");
	pp.add_macro_definition("RESHADE_DEPTH_INPUT_IS_REVERSED", "1");
	pp.add_macro_definition("RESHADE_DEPTH_INPUT_IS_LOGARITHMIC", "0");
	pp.add_macro_definition("RESHADE_DEPTH_LINEARIZATION_FAR_PLANE", "1000.0");
	pp.add_include_path(source.file.parent_path());
	pp.add_include_path(source.shaders_folder);
	// ReShade's conversion macros for effects written for its older versions (runtime.cpp, load_effect).
	pp.append_string("#define tex2Doffset(s, coords, offset) tex2D(s, coords, offset)\n"
			 "#define tex2Dlodoffset(s, coords, offset) tex2Dlod(s, coords, offset)\n"
			 "#define tex2Dgather(s, t, c) tex2Dgather##c(s, t)\n"
			 "#define tex2Dgatheroffset(s, t, o, c) tex2Dgather##c(s, t, o)\n"
			 "#define tex2Dgather0 tex2DgatherR\n"
			 "#define tex2Dgather1 tex2DgatherG\n"
			 "#define tex2Dgather2 tex2DgatherB\n"
			 "#define tex2Dgather3 tex2DgatherA\n");
	PreprocessedEffect out;
	out.shaders_folder = source.shaders_folder;
	std::error_code ec;
	if (!std::filesystem::is_regular_file(source.file, ec)) {
		out.errors = Utf8(source.file) + "(1, 1): error: the effect file was not found\n";
		return out;
	}
	out.ok = pp.append_file(source.file);
	out.errors = pp.errors();
	if (out.ok)
		out.text = pp.output();
	return out;
}

CompiledEffect CompileEffect(const PreprocessedEffect &preprocessed)
{
	CompiledEffect out;
	out.errors = preprocessed.errors;
	if (preprocessed.ok) {
		// Shader model 5.0, #line directives (debug_info) so D3DCompile's errors name the .fx files too, uniforms in a buffer.
		std::unique_ptr<reshadefx::codegen> codegen(reshadefx::create_codegen_hlsl(50, true, false));
		reshadefx::parser parser;
		out.ok = parser.parse(preprocessed.text, codegen.get());
		out.errors += parser.errors();
		if (out.ok) {
			out.module = codegen->module();
			for (const auto &entry : out.module.entry_points) {
				std::string code, assembly, messages;
				if (!codegen->assemble_code_for_entry_point(entry.first, code, assembly, messages)) {
					out.errors += "error: " + entry.first + ": the code generator made no code for this entry point\n";
					out.ok = false;
					break;
				}
				out.hlsl.emplace_back(entry.first, std::move(code));
			}
		}
	}
	if (!out.ok) {
		out.first_error = FirstError(out.errors, preprocessed.shaders_folder);
		if (out.first_error.empty())
			out.first_error = "the effect could not be compiled, and the compiler gave no error";
		out.hlsl.clear();
	}
	return out;
}

CompiledEffect CompileEffect(const EffectSource &source)
{
	return CompileEffect(PreprocessEffect(source));
}

std::vector<std::string> EffectFiles(const std::filesystem::path &shaders_folder)
{
	std::vector<std::string> out;
	std::error_code ec;
	if (!std::filesystem::is_directory(shaders_folder, ec))
		return out;
	std::filesystem::recursive_directory_iterator it(shaders_folder, std::filesystem::directory_options::skip_permission_denied, ec);
	for (const std::filesystem::recursive_directory_iterator end; !ec && it != end; it.increment(ec)) {
		std::error_code file_ec;
		if (!it->is_regular_file(file_ec))
			continue;
		if (_stricmp(Utf8(it->path().extension()).c_str(), ".fx") != 0)
			continue;
		out.push_back(Utf8(it->path().lexically_relative(shaders_folder).make_preferred()));
	}
	std::sort(out.begin(), out.end(), [](const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
	return out;
}

std::filesystem::path TexturesFolderOf(const std::filesystem::path &shaders_folder)
{
	std::filesystem::path folder = shaders_folder;
	if (!folder.has_filename() && folder.has_relative_path())
		folder = folder.parent_path();
	const std::filesystem::path textures = (folder / ".." / "Textures").lexically_normal();
	std::error_code ec;
	if (std::filesystem::is_directory(textures, ec))
		return textures;
	return shaders_folder;
}

} // namespace yavcu
