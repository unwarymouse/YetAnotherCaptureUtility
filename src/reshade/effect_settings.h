// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): an effect's uniforms as the filter's settings (one per uniform with UI annotations, plan decision 4),
// and the uniform buffer's bytes from the uniforms' initial values, the filter's values and the special uniforms. Pure: no libobs,
// no device. reshade_filter.cpp turns the settings into OBS properties.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <vector>
#include <effect_module.hpp>

namespace yavcu {

// The range of a number field without ui_min and ui_max.
constexpr double kNumberRange = 1000000.0;

enum class SettingKind { Slider, Number, List, Tick, Colour, ColourAlpha, Group };

struct EffectSetting {
	SettingKind kind = SettingKind::Number;
	std::string key;      // SettingKey: "<effect>|<uniform>", a component "<effect>|<uniform>.x"; a group "<effect>|category:<name>"
	std::string label;    // ui_label, else the uniform's name; a component "<label> X" (Y, Z, W); a group its category
	std::string tooltip;  // ui_tooltip: the property's long description; empty: none
	bool integer = false; // Slider and Number: an int property (an int or uint uniform), else a float one
	double min = 0;
	double max = 0;
	double step = 0;
	std::vector<std::string> items; // List: ui_items, in order (value 0, 1, ...)
	double default_value = 0;       // the uniform's initial value: a tick 0 or 1, a list its index, a colour its ABGR int
	std::vector<EffectSetting> children; // Group: its settings in the file's order
};

// "<effect key>|<uniform>", with ".<component>" when component is not 0.
std::string SettingKey(const std::string &effect_key, const std::string &uniform, char component = 0);
// The settings of a compiled effect in the file's order, a category's group where its first uniform is.
std::vector<EffectSetting> EffectSettings(const reshadefx::effect_module &module, const std::string &effect_key);

// The filter's own values by setting key: a number, a tick 0 or 1, a list's index, a colour's ABGR int.
using SettingValues = std::map<std::string, double>;
// The uniform buffer, (total_uniform_size + 15) & ~15 bytes: every uniform's initial value (HLSL's constant buffer packing: 16-byte
// rows for matrices and array elements), then the filter's values for the effect's settings; special uniforms stay 0 here.
std::vector<uint8_t> UniformBytes(const reshadefx::effect_module &module, const std::string &effect_key, const SettingValues &values);

// A uniform's source annotation (plan decision 15). None: no source (a setting or a plain uniform); Zero: a source the program
// leaves at 0 (mouse, keys, overlay and unknown ones).
enum class SpecialSource { None, Timer, FrameTime, FrameCount, Random, PingPong, Date, Zero };
SpecialSource SpecialOf(const reshadefx::uniform &uniform);

struct FrameValues {
	double timer_ms = 0;      // since the runtime was made
	double frame_time_ms = 0; // since the last render
	uint32_t frame_count = 0; // renders so far, from 1
	int32_t date[4] = {};     // year, month, day, seconds since midnight
};
// What the special uniforms keep from frame to frame.
struct SpecialState {
	std::mt19937 random{1u};
	std::map<std::string, std::array<float, 2>> pingpong; // by uniform name: the value and its direction
};
// Writes every special uniform of the module into bytes (UniformBytes's layout), each in its uniform's own type.
void WriteSpecialUniforms(const reshadefx::effect_module &module, const FrameValues &frame, SpecialState *state,
			  std::vector<uint8_t> *bytes);

// OBS's colour int (0xAABBGGRR) from components 0..1 (clamped), and back.
int64_t ColourInt(const std::array<float, 4> &rgba);
std::array<float, 4> ColourComponents(int64_t abgr);

} // namespace yavcu
