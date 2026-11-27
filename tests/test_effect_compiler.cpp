// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): the effect compiler on the program's own test shaders (tests/reshade), without a device.
#include "check.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>
#include "reshade/effect_compiler.h"

using namespace yavcu;

namespace {

std::filesystem::path Tests()
{
	return std::filesystem::path(YAVCU_RESHADE_TESTS);
}

CompiledEffect Compile(const char *file, const std::string &definitions = std::string(), uint32_t w = 640, uint32_t h = 360)
{
	EffectSource source;
	source.file = Tests() / file;
	source.shaders_folder = Tests();
	source.definitions = definitions;
	source.width = w;
	source.height = h;
	return CompileEffect(source);
}

const reshadefx::texture *TextureNamed(const reshadefx::effect_module &m, const std::string &name)
{
	for (const reshadefx::texture &t : m.textures)
		if (t.name == name)
			return &t;
	return nullptr;
}

} // namespace

TEST(effect_compiler_compiles_the_check_effect)
{
	const CompiledEffect e = Compile("YavcuCheck.fx");
	CHECK(e.ok);
	CHECK(e.first_error.empty());
	CHECK_EQ(e.module.techniques.size(), (size_t)1);
	if (e.module.techniques.size() != 1)
		return;
	const reshadefx::technique &t = e.module.techniques[0];
	CHECK(t.name == "YavcuCheck");
	CHECK_EQ(t.passes.size(), (size_t)2);
	const reshadefx::texture *half = TextureNamed(e.module, "YavcuHalfTex");
	const reshadefx::texture *colour = TextureNamed(e.module, "YavcuBackBufferTex");
	const reshadefx::texture *tint = TextureNamed(e.module, "YavcuTintTex");
	CHECK(half && half->width == 320 && half->height == 180); // BUFFER_WIDTH / 2 at 640x360
	CHECK(colour && colour->semantic == "COLOR");
	CHECK(tint && !tint->annotations.empty() && tint->annotations[0].name == "source" &&
	      tint->annotations[0].value.string_data == "yavcu_check_tint.png");
	if (half && t.passes.size() == 2) {
		CHECK(t.passes[0].render_target_names[0] == half->unique_name);
		CHECK(t.passes[1].render_target_names[0].empty()); // the back buffer
	}
	CHECK_EQ(e.module.uniforms.size(), (size_t)1);
	CHECK(!e.module.uniforms.empty() && e.module.uniforms[0].name == "Strength");
	// One HLSL text per entry point, for shader model 5 (a constant buffer and Texture2D objects, not SM3 samplers).
	CHECK_EQ(e.hlsl.size(), e.module.entry_points.size());
	CHECK_EQ(e.hlsl.size(), (size_t)3);
	for (const auto &[name, code] : e.hlsl)
		CHECK(!code.empty() && (name == "YavcuFullscreenVS" || code.find("Texture2D") != std::string::npos));
	bool cbuffer = false;
	for (const auto &[name, code] : e.hlsl)
		cbuffer = cbuffer || code.find("cbuffer _Globals") != std::string::npos;
	CHECK(cbuffer);
}

TEST(effect_compiler_takes_definitions_and_keeps_the_standard_macros)
{
	auto technique = [](const CompiledEffect &e) {
		return e.ok && e.module.techniques.size() == 1 ? e.module.techniques[0].name : std::string("(not compiled: ") + e.first_error + ")";
	};
	CHECK(technique(Compile("YavcuDefines.fx")) == "LevelOne");
	CHECK(technique(Compile("YavcuDefines.fx", "YAVCU_LEVEL=2")) == "LevelTwo");
	CHECK(technique(Compile("YavcuDefines.fx", "YAVCU_LEVEL = 2\nRESHADE_DEPTH_INPUT_IS_REVERSED=0\n")) == "LevelTwoNotReversed");
	// A definition cannot change ReShade's own macros (the file's #error would stop it).
	CHECK(technique(Compile("YavcuDefines.fx", "__RESHADE__=1\nBUFFER_COLOR_BIT_DEPTH=10")) == "LevelOne");
}

TEST(effect_compiler_finds_includes_in_the_effects_folder_and_the_shaders_folder)
{
	const CompiledEffect e = Compile("Sub/YavcuIncluded.fx");
	CHECK(e.ok);
	CHECK(e.ok && e.module.techniques.size() == 1 && e.module.techniques[0].name == "YavcuIncluded");
}

TEST(effect_compiler_names_the_first_error_with_its_file_and_line)
{
	const CompiledEffect e = Compile("YavcuBroken.fx");
	CHECK(!e.ok);
	CHECK(e.first_error.rfind("YavcuBroken.fx(6, ", 0) == 0);
	CHECK(e.first_error.find("error") != std::string::npos);
	CHECK(e.first_error.find('\n') == std::string::npos);
	const CompiledEffect missing = Compile("NoSuchEffect.fx");
	CHECK(!missing.ok && !missing.first_error.empty());
}

TEST(effect_compiler_parses_definitions)
{
	const auto d = ParseDefinitions(" A=1\n B = two \n\nC\r\n=bad\n9X=1\nD=\n");
	const std::vector<std::pair<std::string, std::string>> want = {{"A", "1"}, {"B", "two"}, {"C", "1"}, {"D", "1"}};
	CHECK(d == want);
	CHECK(ParseDefinitions("").empty());
}

TEST(effect_compiler_first_error_is_relative_to_the_shaders_folder)
{
	const std::string errors = "Q:\\fx\\Shaders\\SweetFX\\CAS.fx(3, 1): warning X3206: something\n"
				   "Q:\\fx\\Shaders\\SweetFX\\CAS.fx(12, 3): error X3004: undeclared identifier 'x'\n"
				   "Q:\\fx\\Shaders\\Other.fx(1, 1): error X3000: later\n";
	CHECK(FirstError(errors, "Q:\\fx\\Shaders") == "SweetFX\\CAS.fx(12, 3): error X3004: undeclared identifier 'x'");
	CHECK(FirstError(errors, "q:/fx/shaders/") == "SweetFX\\CAS.fx(12, 3): error X3004: undeclared identifier 'x'");
	CHECK(FirstError("C:\\elsewhere\\A.fx(1, 1): error X1: e\n", "Q:\\fx\\Shaders") == "C:\\elsewhere\\A.fx(1, 1): error X1: e");
	CHECK(FirstError("warning only\n", "Q:\\fx").empty());
}

TEST(effect_compiler_lists_the_effects_and_the_textures_folder)
{
	const std::vector<std::string> files = EffectFiles(Tests());
	// Only .fx files (not .fxh), subfolders included, relative with backslashes, sorted case-insensitively.
	CHECK(!files.empty() && files[0] == "Sub\\YavcuIncluded.fx");
	CHECK(std::find(files.begin(), files.end(), "YavcuCheck.fx") != files.end());
	CHECK(std::find(files.begin(), files.end(), "YavcuCommon.fxh") == files.end());
	CHECK(std::is_sorted(files.begin(), files.end(), [](const std::string &a, const std::string &b) {
		return _stricmp(a.c_str(), b.c_str()) < 0;
	}));
	CHECK(EffectFiles(Tests() / "no such folder").empty());
	QTemporaryDir dir;
	const std::filesystem::path root = dir.path().toStdWString();
	std::filesystem::create_directories(root / "Shaders");
	CHECK(TexturesFolderOf(root / "Shaders") == root / "Shaders"); // no Textures beside it
	std::filesystem::create_directories(root / "Textures");
	CHECK(TexturesFolderOf(root / "Shaders") == root / "Textures");
}
