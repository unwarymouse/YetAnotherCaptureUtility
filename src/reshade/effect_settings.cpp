// SPDX-License-Identifier: GPL-2.0-or-later
#include "reshade/effect_settings.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace yavcu {

namespace {

using reshadefx::annotation;
using reshadefx::type;

const annotation *Find(const std::vector<annotation> &list, const char *name)
{
	for (const annotation &a : list)
		if (a.name == name)
			return &a;
	return nullptr;
}

std::string Text(const std::vector<annotation> &list, const char *name)
{
	const annotation *a = Find(list, name);
	return a && a->type.base == type::t_string ? a->value.string_data : std::string();
}

bool Number(const std::vector<annotation> &list, const char *name, double *out)
{
	const annotation *a = Find(list, name);
	if (!a || !a->type.is_numeric())
		return false;
	*out = a->type.is_floating_point() ? (double)a->value.as_float[0]
	       : a->type.is_signed()       ? (double)a->value.as_int[0]
					   : (double)a->value.as_uint[0];
	return true;
}

bool Flag(const std::vector<annotation> &list, const char *name)
{
	double value = 0;
	return Number(list, name, &value) && value != 0;
}

// Component i of a constant, read as the type's own kind.
double Component(const type &t, const reshadefx::constant &c, unsigned i)
{
	return t.is_floating_point() ? (double)c.as_float[i] : t.is_signed() ? (double)c.as_int[i] : (double)c.as_uint[i];
}

// ui_items: entries separated by NUL characters (the effect writes "\0"); a trailing empty entry is left out.
std::vector<std::string> Items(const std::string &packed)
{
	std::vector<std::string> items;
	std::string item;
	for (const char c : packed) {
		if (c == '\0') {
			items.push_back(item);
			item.clear();
		} else {
			item += c;
		}
	}
	if (!item.empty())
		items.push_back(item);
	return items;
}

constexpr const char *kComponentNames[4] = {"X", "Y", "Z", "W"};
constexpr char kComponentKeys[4] = {'x', 'y', 'z', 'w'};

bool IsList(const std::string &ui_type)
{
	return ui_type == "combo" || ui_type == "list" || ui_type == "radio";
}

// A numeric scalar's control, also one component of a vector (plan decision 4).
EffectSetting Scalar(const reshadefx::uniform &u, std::string key, std::string label, const std::string &ui_type, double initial)
{
	EffectSetting s;
	s.key = std::move(key);
	s.label = std::move(label);
	s.tooltip = Text(u.annotations, "ui_tooltip");
	s.integer = !u.type.is_floating_point();
	s.default_value = initial;
	double min = 0, max = 0, step = 0;
	const bool has_min = Number(u.annotations, "ui_min", &min);
	const bool has_max = Number(u.annotations, "ui_max", &max);
	const bool has_step = Number(u.annotations, "ui_step", &step) && step > 0;
	if ((ui_type == "slider" || ui_type == "drag") && has_min && has_max && max > min) {
		s.kind = SettingKind::Slider;
		s.min = min;
		s.max = max;
		s.step = has_step ? step : s.integer ? 1.0 : (max - min) / 100.0;
	} else {
		s.kind = SettingKind::Number;
		s.min = has_min ? min : -kNumberRange;
		s.max = has_max && max > s.min ? max : kNumberRange;
		s.step = has_step ? step : s.integer ? 1.0 : 0.01;
	}
	if (s.integer)
		s.step = std::max(1.0, std::round(s.step));
	return s;
}

// Writes one 32-bit component in the uniform's own type; nothing outside the buffer.
void Put(std::vector<uint8_t> *bytes, size_t at, const type &t, double value)
{
	if (at + 4 > bytes->size())
		return;
	uint8_t *p = bytes->data() + at;
	if (t.is_floating_point()) {
		const float f = (float)value;
		std::memcpy(p, &f, 4);
	} else if (t.is_boolean()) {
		const uint32_t b = value != 0 ? 1u : 0u;
		std::memcpy(p, &b, 4);
	} else if (t.is_signed()) {
		const int32_t i = (int32_t)std::lround(value);
		std::memcpy(p, &i, 4);
	} else {
		const uint32_t v = value <= 0 ? 0u : (uint32_t)std::llround(value);
		std::memcpy(p, &v, 4);
	}
}

// Where component i (row by row for a matrix) of array element e lies: HLSL's constant buffer packing gives a matrix's rows and an
// array's elements 16-byte registers each (ReShade writes matrices row_major).
size_t Place(const reshadefx::uniform &u, unsigned e, unsigned i)
{
	if (u.type.is_matrix())
		return u.offset + (size_t)e * u.type.rows * 16 + (i / u.type.cols) * 16 + (i % u.type.cols) * 4;
	if (u.type.is_array())
		return u.offset + (size_t)e * 16 + (size_t)i * 4;
	return u.offset + (size_t)i * 4;
}

unsigned ComponentCount(const type &t)
{
	return std::min(16u, std::max(1u, t.rows) * std::max(1u, t.cols));
}

// A scalar or a vector (not a matrix, not an array): what settings and special uniforms are made of.
bool IsScalarOrVector(const reshadefx::uniform &u)
{
	return u.type.is_numeric() && !u.type.is_matrix() && !u.type.is_array();
}

bool IsColour(const reshadefx::uniform &u, const std::string &ui_type)
{
	return ui_type == "color" && u.type.is_floating_point() && u.type.is_vector() && (u.type.rows == 3 || u.type.rows == 4);
}

} // namespace

std::string SettingKey(const std::string &effect_key, const std::string &uniform, char component)
{
	std::string key = effect_key + "|" + uniform;
	if (component != 0) {
		key += '.';
		key += component;
	}
	return key;
}

int64_t ColourInt(const std::array<float, 4> &rgba)
{
	int64_t value = 0;
	for (int i = 0; i < 4; ++i)
		value |= (int64_t)std::lround(std::clamp(rgba[i], 0.0f, 1.0f) * 255.0f) << (8 * i);
	return value;
}

std::array<float, 4> ColourComponents(int64_t abgr)
{
	std::array<float, 4> c;
	for (int i = 0; i < 4; ++i)
		c[i] = (float)((abgr >> (8 * i)) & 0xFF) / 255.0f;
	return c;
}

std::vector<EffectSetting> EffectSettings(const reshadefx::effect_module &module, const std::string &effect_key)
{
	std::vector<EffectSetting> result;
	for (const reshadefx::uniform &u : module.uniforms) {
		const std::string ui_type = Text(u.annotations, "ui_type");
		if (!Text(u.annotations, "source").empty() || !u.type.is_numeric() || u.type.is_array() || u.type.is_matrix() ||
		    Flag(u.annotations, "hidden") || Flag(u.annotations, "noedit") || ui_type == "hidden")
			continue;
		const std::string ui_label = Text(u.annotations, "ui_label");
		const std::string label = ui_label.empty() ? u.name : ui_label;
		const auto initial = [&](unsigned i) { return u.has_initializer_value ? Component(u.type, u.initializer_value, i) : 0.0; };

		std::vector<EffectSetting> made;
		if (u.type.is_boolean() && u.type.is_scalar()) {
			EffectSetting s;
			s.kind = SettingKind::Tick;
			s.key = SettingKey(effect_key, u.name);
			s.label = label;
			s.tooltip = Text(u.annotations, "ui_tooltip");
			s.default_value = initial(0) != 0 ? 1.0 : 0.0;
			made.push_back(std::move(s));
		} else if (u.type.is_scalar() && IsList(ui_type) && !Items(Text(u.annotations, "ui_items")).empty()) {
			EffectSetting s;
			s.kind = SettingKind::List;
			s.key = SettingKey(effect_key, u.name);
			s.label = label;
			s.tooltip = Text(u.annotations, "ui_tooltip");
			s.items = Items(Text(u.annotations, "ui_items"));
			s.integer = true;
			s.min = 0;
			s.max = (double)s.items.size() - 1;
			s.step = 1;
			s.default_value = std::round(initial(0));
			made.push_back(std::move(s));
		} else if (IsColour(u, ui_type)) {
			EffectSetting s;
			s.kind = u.type.rows == 4 ? SettingKind::ColourAlpha : SettingKind::Colour;
			s.key = SettingKey(effect_key, u.name);
			s.label = label;
			s.tooltip = Text(u.annotations, "ui_tooltip");
			const std::array<float, 4> c = {(float)initial(0), (float)initial(1), (float)initial(2),
							u.type.rows == 4 ? (float)initial(3) : 1.0f};
			s.default_value = (double)ColourInt(c);
			made.push_back(std::move(s));
		} else if (u.type.is_scalar()) {
			made.push_back(Scalar(u, SettingKey(effect_key, u.name), label, ui_type, initial(0)));
		} else if (u.type.is_vector() && u.type.rows <= 4) {
			for (unsigned i = 0; i < u.type.rows; ++i)
				made.push_back(Scalar(u, SettingKey(effect_key, u.name, kComponentKeys[i]), label + " " + kComponentNames[i], ui_type,
						      initial(i)));
		}

		const std::string category = Text(u.annotations, "ui_category");
		if (category.empty() || made.empty()) {
			for (EffectSetting &s : made)
				result.push_back(std::move(s));
			continue;
		}
		const std::string group_key = effect_key + "|category:" + category;
		auto group = std::find_if(result.begin(), result.end(), [&](const EffectSetting &s) { return s.key == group_key; });
		if (group == result.end()) {
			EffectSetting g;
			g.kind = SettingKind::Group;
			g.key = group_key;
			g.label = category;
			result.push_back(std::move(g));
			group = result.end() - 1;
		}
		for (EffectSetting &s : made)
			group->children.push_back(std::move(s));
	}
	return result;
}

std::vector<uint8_t> UniformBytes(const reshadefx::effect_module &module, const std::string &effect_key, const SettingValues &values)
{
	std::vector<uint8_t> bytes((size_t)((module.total_uniform_size + 15) & ~15u), 0);
	const auto value_of = [&](const std::string &key, double *out) {
		const auto it = values.find(key);
		if (it == values.end())
			return false;
		*out = it->second;
		return true;
	};
	for (const reshadefx::uniform &u : module.uniforms) {
		if (u.has_initializer_value) {
			const unsigned n = ComponentCount(u.type);
			if (u.type.is_array()) {
				for (unsigned e = 0; e < u.initializer_value.array_data.size(); ++e)
					for (unsigned i = 0; i < n; ++i)
						Put(&bytes, Place(u, e, i), u.type, Component(u.type, u.initializer_value.array_data[e], i));
			} else {
				for (unsigned i = 0; i < n; ++i)
					Put(&bytes, Place(u, 0, i), u.type, Component(u.type, u.initializer_value, i));
			}
		}
		if (!IsScalarOrVector(u) || !Text(u.annotations, "source").empty())
			continue;
		double value = 0;
		if (IsColour(u, Text(u.annotations, "ui_type"))) {
			if (value_of(SettingKey(effect_key, u.name), &value)) {
				const std::array<float, 4> c = ColourComponents((int64_t)std::llround(value));
				for (unsigned i = 0; i < u.type.rows; ++i)
					Put(&bytes, Place(u, 0, i), u.type, c[i]);
			}
		} else if (u.type.is_scalar()) {
			if (value_of(SettingKey(effect_key, u.name), &value))
				Put(&bytes, Place(u, 0, 0), u.type, value);
		} else {
			for (unsigned i = 0; i < u.type.rows && i < 4; ++i)
				if (value_of(SettingKey(effect_key, u.name, kComponentKeys[i]), &value))
					Put(&bytes, Place(u, 0, i), u.type, value);
		}
	}
	return bytes;
}

SpecialSource SpecialOf(const reshadefx::uniform &uniform)
{
	const std::string source = Text(uniform.annotations, "source");
	if (source.empty())
		return SpecialSource::None;
	if (source == "timer")
		return SpecialSource::Timer;
	if (source == "frametime")
		return SpecialSource::FrameTime;
	if (source == "framecount")
		return SpecialSource::FrameCount;
	if (source == "random")
		return SpecialSource::Random;
	if (source == "pingpong")
		return SpecialSource::PingPong;
	if (source == "date")
		return SpecialSource::Date;
	return SpecialSource::Zero;
}

void WriteSpecialUniforms(const reshadefx::effect_module &module, const FrameValues &frame, SpecialState *state,
			  std::vector<uint8_t> *bytes)
{
	for (const reshadefx::uniform &u : module.uniforms) {
		const SpecialSource source = SpecialOf(u);
		if (source == SpecialSource::None || !IsScalarOrVector(u))
			continue;
		const unsigned n = u.type.rows;
		const auto put = [&](unsigned i, double value) { Put(bytes, Place(u, 0, i), u.type, value); };
		switch (source) {
		case SpecialSource::Timer:
			put(0, frame.timer_ms);
			break;
		case SpecialSource::FrameTime:
			put(0, frame.frame_time_ms);
			break;
		case SpecialSource::FrameCount:
			put(0, (double)frame.frame_count);
			break;
		case SpecialSource::Random: {
			double min = 0, max = 32767;
			Number(u.annotations, "min", &min);
			Number(u.annotations, "max", &max);
			const int64_t low = (int64_t)std::llround(min);
			const int64_t range = (int64_t)std::llround(max) - low + 1;
			const double value = range > 0 ? (double)(low + (int64_t)(state->random() % (uint64_t)range)) : (double)low;
			for (unsigned i = 0; i < n; ++i)
				put(i, value);
			break;
		}
		case SpecialSource::PingPong: {
			double min = 0, max = 1, step = 1;
			Number(u.annotations, "min", &min);
			Number(u.annotations, "max", &max);
			Number(u.annotations, "step", &step);
			std::array<float, 2> &s = state->pingpong.try_emplace(u.name, std::array<float, 2>{(float)min, 1.0f}).first->second;
			double value = (double)s[0] + (double)s[1] * step * frame.frame_time_ms / 1000.0;
			double direction = s[1];
			if (value > max) {
				value = max - (value - max);
				direction = -1;
			} else if (value < min) {
				value = min + (min - value);
				direction = 1;
			}
			value = std::clamp(value, std::min(min, max), std::max(min, max));
			s = {(float)value, (float)direction};
			put(0, value);
			if (n > 1)
				put(1, direction);
			break;
		}
		case SpecialSource::Date:
			for (unsigned i = 0; i < n && i < 4; ++i)
				put(i, (double)frame.date[i]);
			break;
		case SpecialSource::Zero:
			for (unsigned i = 0; i < n; ++i)
				put(i, 0);
			break;
		case SpecialSource::None:
			break;
		}
	}
}

} // namespace yavcu
