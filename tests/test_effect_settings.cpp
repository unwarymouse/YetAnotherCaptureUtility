// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): an effect's uniforms as the filter's settings, and the uniform buffer's bytes, on the program's own test
// shaders (tests/reshade), without a device.
#include "check.h"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>
#include "reshade/effect_compiler.h"
#include "reshade/effect_settings.h"

using namespace yavcu;

namespace {

const char *const kSettingsKey = "YavcuSettings.fx";

CompiledEffect Compile(const char *file, uint32_t w = 640, uint32_t h = 360)
{
	EffectSource source;
	source.file = std::filesystem::path(YAVCU_RESHADE_TESTS) / file;
	source.shaders_folder = std::filesystem::path(YAVCU_RESHADE_TESTS);
	source.width = w;
	source.height = h;
	return CompileEffect(source);
}

const reshadefx::uniform *UniformNamed(const reshadefx::effect_module &m, const std::string &name)
{
	for (const reshadefx::uniform &u : m.uniforms)
		if (u.name == name)
			return &u;
	return nullptr;
}

float FloatAt(const std::vector<uint8_t> &bytes, const reshadefx::effect_module &m, const char *name, unsigned i = 0)
{
	const reshadefx::uniform *u = UniformNamed(m, name);
	if (!u || u->offset + (i + 1) * 4 > bytes.size())
		return -12345.0f;
	float f = 0;
	std::memcpy(&f, bytes.data() + u->offset + i * 4, 4);
	return f;
}

int32_t IntAt(const std::vector<uint8_t> &bytes, const reshadefx::effect_module &m, const char *name)
{
	const reshadefx::uniform *u = UniformNamed(m, name);
	if (!u || u->offset + 4 > bytes.size())
		return -12345;
	int32_t v = 0;
	std::memcpy(&v, bytes.data() + u->offset, 4);
	return v;
}

bool Near(double a, double b)
{
	return std::fabs(a - b) < 1e-6;
}

// kind, key, label, tooltip, integer, min, max, step, default.
bool Is(const EffectSetting &s, SettingKind kind, const std::string &key, const std::string &label, const std::string &tooltip,
	bool integer, double min, double max, double step, double def)
{
	return s.kind == kind && s.key == key && s.label == label && s.tooltip == tooltip && s.integer == integer && Near(s.min, min) &&
	       Near(s.max, max) && Near(s.step, step) && Near(s.default_value, def);
}

} // namespace

TEST(effect_settings_follow_the_file_with_categories_as_groups)
{
	const CompiledEffect e = Compile("YavcuSettings.fx");
	CHECK(e.ok);
	const std::vector<EffectSetting> s = EffectSettings(e.module, kSettingsKey);
	CHECK_EQ(s.size(), (size_t)9);
	if (s.size() != 9)
		return;
	const std::string k = std::string(kSettingsKey) + "|";
	CHECK(Is(s[0], SettingKind::Group, k + "category:Look", "Look", "", false, 0, 0, 0, 0));
	CHECK_EQ(s[0].children.size(), (size_t)2);
	if (s[0].children.size() == 2) {
		CHECK(Is(s[0].children[0], SettingKind::Slider, k + "Amount", "Amount", "How strong the effect is.", false, 0, 2, 0.05, 1.25));
		CHECK(Is(s[0].children[1], SettingKind::Tick, k + "Invert", "Invert", "", false, 0, 0, 0, 1));
	}
	CHECK(Is(s[1], SettingKind::Slider, k + "Steps", "Steps", "", true, 1, 16, 1, 4));
	CHECK(Is(s[2], SettingKind::Number, k + "Free", "Free number", "", false, -1000000, 1000000, 0.01, 0.5));
	CHECK(Is(s[3], SettingKind::List, k + "Mode", "Mode", "Which curve is used.", true, 0, 2, 1, 1));
	CHECK((s[3].items == std::vector<std::string>{"Soft", "Hard", "Off"}));
	CHECK(Is(s[4], SettingKind::List, k + "Pick", "Pick", "", true, 0, 1, 1, 0));
	CHECK((s[4].items == std::vector<std::string>{"Left", "Right"}));
	CHECK(s[5].kind == SettingKind::Colour && s[5].key == k + "Tint" && s[5].label == "Tint" &&
	      s[5].default_value == (double)0xFF0080FF);
	CHECK(s[6].kind == SettingKind::ColourAlpha && s[6].key == k + "Glow" && s[6].label == "Glow" &&
	      s[6].default_value == (double)0x80FF0000);
	CHECK(Is(s[7], SettingKind::Slider, k + "Offset.x", "Offset X", "", false, -1, 1, 0.02, 0.25));
	CHECK(Is(s[8], SettingKind::Slider, k + "Offset.y", "Offset Y", "", false, -1, 1, 0.02, -0.5));
	for (const EffectSetting &x : s) {
		CHECK(x.key.find("Timer") == std::string::npos);
		CHECK(x.key.find("Frames") == std::string::npos);
		CHECK(x.key.find("Mouse") == std::string::npos);
	}
}

TEST(effect_settings_of_the_check_effect)
{
	const CompiledEffect e = Compile("YavcuCheck.fx");
	CHECK(e.ok);
	const std::vector<EffectSetting> s = EffectSettings(e.module, "YavcuCheck.fx");
	CHECK_EQ(s.size(), (size_t)1);
	if (s.size() == 1)
		CHECK(Is(s[0], SettingKind::Slider, "YavcuCheck.fx|Strength", "Strength", "How much of the texture's colour is mixed in.", false, 0,
			 1, 0.01, 0.5));
}

TEST(uniform_bytes_hold_the_initial_values)
{
	const CompiledEffect e = Compile("YavcuSettings.fx");
	CHECK(e.ok);
	const std::vector<uint8_t> b = UniformBytes(e.module, kSettingsKey, {});
	CHECK_EQ(b.size(), (size_t)((e.module.total_uniform_size + 15) & ~15u));
	CHECK(b.size() % 16 == 0);
	CHECK(Near(FloatAt(b, e.module, "Amount"), 1.25));
	CHECK_EQ(IntAt(b, e.module, "Steps"), 4);
	CHECK(Near(FloatAt(b, e.module, "Free"), 0.5));
	CHECK_EQ(IntAt(b, e.module, "Mode"), 1);
	CHECK_EQ(IntAt(b, e.module, "Pick"), 0);
	CHECK_EQ(IntAt(b, e.module, "Invert"), 1);
	CHECK(Near(FloatAt(b, e.module, "Tint", 0), 1) && Near(FloatAt(b, e.module, "Tint", 1), 0.5) && Near(FloatAt(b, e.module, "Tint", 2), 0));
	CHECK(Near(FloatAt(b, e.module, "Glow", 0), 0) && Near(FloatAt(b, e.module, "Glow", 1), 0) && Near(FloatAt(b, e.module, "Glow", 2), 1) &&
	      Near(FloatAt(b, e.module, "Glow", 3), 0.5));
	CHECK(Near(FloatAt(b, e.module, "Offset", 0), 0.25) && Near(FloatAt(b, e.module, "Offset", 1), -0.5));
	CHECK(Near(FloatAt(b, e.module, "Timer"), 0));
	CHECK_EQ(IntAt(b, e.module, "Frames"), 0);
	CHECK(Near(FloatAt(b, e.module, "Mouse", 0), 0) && Near(FloatAt(b, e.module, "Mouse", 1), 0));
}

TEST(uniform_bytes_take_the_filters_values)
{
	const CompiledEffect e = Compile("YavcuSettings.fx");
	CHECK(e.ok);
	const SettingValues values = {{"YavcuSettings.fx|Amount", 0.5},
				      {"YavcuSettings.fx|Steps", 7},
				      {"YavcuSettings.fx|Mode", 2},
				      {"YavcuSettings.fx|Invert", 0},
				      {"YavcuSettings.fx|Tint", (double)0xFF00FF00},
				      {"YavcuSettings.fx|Offset.y", 0.75},
				      {"OtherEffect.fx|Amount", 9}};
	const std::vector<uint8_t> b = UniformBytes(e.module, kSettingsKey, values);
	CHECK(Near(FloatAt(b, e.module, "Amount"), 0.5));
	CHECK_EQ(IntAt(b, e.module, "Steps"), 7);
	CHECK_EQ(IntAt(b, e.module, "Mode"), 2);
	CHECK_EQ(IntAt(b, e.module, "Invert"), 0);
	CHECK(Near(FloatAt(b, e.module, "Tint", 0), 0) && Near(FloatAt(b, e.module, "Tint", 1), 1) && Near(FloatAt(b, e.module, "Tint", 2), 0));
	CHECK(Near(FloatAt(b, e.module, "Offset", 0), 0.25) && Near(FloatAt(b, e.module, "Offset", 1), 0.75));
	// Every other uniform is as in the initial bytes.
	CHECK(Near(FloatAt(b, e.module, "Free"), 0.5));
	CHECK_EQ(IntAt(b, e.module, "Pick"), 0);
	CHECK(Near(FloatAt(b, e.module, "Glow", 2), 1) && Near(FloatAt(b, e.module, "Glow", 3), 0.5));
	CHECK(Near(FloatAt(b, e.module, "Timer"), 0));
	CHECK_EQ(IntAt(b, e.module, "Frames"), 0);
}

TEST(special_uniforms_are_found_and_written)
{
	const CompiledEffect e = Compile("YavcuSettings.fx");
	CHECK(e.ok);
	const reshadefx::uniform *timer = UniformNamed(e.module, "Timer");
	const reshadefx::uniform *frames = UniformNamed(e.module, "Frames");
	const reshadefx::uniform *mouse = UniformNamed(e.module, "Mouse");
	const reshadefx::uniform *amount = UniformNamed(e.module, "Amount");
	CHECK(timer && frames && mouse && amount);
	if (!timer || !frames || !mouse || !amount)
		return;
	CHECK(SpecialOf(*timer) == SpecialSource::Timer);
	CHECK(SpecialOf(*frames) == SpecialSource::FrameCount);
	CHECK(SpecialOf(*mouse) == SpecialSource::Zero);
	CHECK(SpecialOf(*amount) == SpecialSource::None);

	const std::vector<uint8_t> initial = UniformBytes(e.module, kSettingsKey, {});
	std::vector<uint8_t> b = initial;
	FrameValues frame;
	frame.timer_ms = 1234.5;
	frame.frame_count = 42;
	SpecialState state;
	WriteSpecialUniforms(e.module, frame, &state, &b);
	CHECK(Near(FloatAt(b, e.module, "Timer"), 1234.5));
	CHECK_EQ(IntAt(b, e.module, "Frames"), 42);
	CHECK(Near(FloatAt(b, e.module, "Mouse", 0), 0) && Near(FloatAt(b, e.module, "Mouse", 1), 0));
	// Every setting's bytes are unchanged.
	bool settings_same = b.size() == initial.size();
	for (const char *name : {"Amount", "Steps", "Free", "Mode", "Pick", "Invert", "Tint", "Glow", "Offset"}) {
		const reshadefx::uniform *u = UniformNamed(e.module, name);
		if (!u || !settings_same)
			continue;
		if (std::memcmp(b.data() + u->offset, initial.data() + u->offset, u->size) != 0)
			settings_same = false;
	}
	CHECK(settings_same);
}

TEST(colour_ints_round_trip)
{
	CHECK_EQ(ColourInt({1.0f, 0.5f, 0.0f, 1.0f}), (int64_t)0xFF0080FF);
	const std::array<float, 4> c = ColourComponents(0x80FF0000);
	CHECK(Near(c[0], 0) && Near(c[1], 0) && Near(c[2], 1) && Near(c[3], 128.0 / 255.0));
	CHECK_EQ(ColourInt({2.0f, -1.0f, 0.0f, 5.0f}), (int64_t)0xFF0000FF);
}
