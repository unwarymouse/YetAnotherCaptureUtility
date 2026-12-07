// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): ReShade's own effect compiler (third_party/reshadefx, v6.8.0) run on one .fx file: the preprocessor
// with ReShade's standard macros and the filter's definitions, the parser and the HLSL code generator for shader model 5. No
// graphics device is needed; effect_runtime.h compiles the HLSL to bytecode and runs it.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>
#include <effect_module.hpp>

namespace yavcu {

// __RESHADE__ of the pinned compiler: ReShade 6.8.0 (plan decision 1).
constexpr int kReshadeVersion = 60800;

struct EffectSource {
	std::filesystem::path file;           // the .fx file
	std::filesystem::path shaders_folder; // the filter's Shaders folder: an include path; errors are named relative to it
	std::string definitions;              // the filter's Preprocessor definitions: NAME=value per line
	uint32_t width = 0;                   // BUFFER_WIDTH and BUFFER_HEIGHT: the source's size
	uint32_t height = 0;
};

struct PreprocessedEffect {
	bool ok = false;
	std::string text;   // the preprocessor's output: what the parser reads, and the filter's cache key (plan decision 6)
	std::string errors; // the preprocessor's messages, one per line
	std::filesystem::path shaders_folder;
};

struct CompiledEffect {
	bool ok = false;
	std::string errors;      // every message of the preprocessor and the parser, one per line, as ReShade writes them
	std::string first_error; // FirstError of errors; empty when ok
	reshadefx::effect_module module;
	// The HLSL of each entry point of module.entry_points, in its order (only what that entry point uses, its registers numbered
	// as its passes' texture_bindings, sampler_bindings and storage_bindings say).
	std::vector<std::pair<std::string, std::string>> hlsl;
};

// UTF-8 text to a path and back that never throw. MSVC's path(std::u8string) and path::u8string() throw std::system_error on text
// that is not UTF-8 (a name from a .fx file saved as Windows-1252) or a name that is not UTF-16; these put U+FFFD in its place, so
// such a name gives "was not found" rather than an exception on a libobs thread.
std::filesystem::path PathFromUtf8(const std::string &text);
std::string Utf8OfPath(const std::filesystem::path &path);

// NAME=value per line, the spaces around both taken off; "NAME" or "NAME=" alone is NAME=1. Empty lines and lines whose name is not
// an identifier are left out.
std::vector<std::pair<std::string, std::string>> ParseDefinitions(const std::string &text);
// The first line of errors that holds "error", with the shaders folder (compared without case, / and \ alike) taken off the front
// of its file name; empty when no line holds "error".
std::string FirstError(const std::string &errors, const std::filesystem::path &shaders_folder);

// The preprocessor with plan decision 8's macros and include paths.
PreprocessedEffect PreprocessEffect(const EffectSource &source);
// The parser and the HLSL generator (shader model 5, with #line directives so errors name the .fx files). A preprocessed effect
// that is not ok gives its errors.
CompiledEffect CompileEffect(const PreprocessedEffect &preprocessed);
CompiledEffect CompileEffect(const EffectSource &source);

// The .fx files under the folder and its subfolders, relative to it with backslashes, sorted case-insensitively; empty when the
// folder does not exist.
std::vector<std::string> EffectFiles(const std::filesystem::path &shaders_folder);
// <shaders folder>\..\Textures when it exists, else the shaders folder itself (the spec).
std::filesystem::path TexturesFolderOf(const std::filesystem::path &shaders_folder);

} // namespace yavcu
