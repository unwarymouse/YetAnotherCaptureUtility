// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/shader_cache_format.h"
#include <cstdio>
#include <cstring>

namespace yavcu {

uint64_t Fnv1a64(const void *data, size_t size, uint64_t basis)
{
	const auto *p = static_cast<const uint8_t *>(data);
	uint64_t h = basis;
	for (size_t i = 0; i < size; ++i) {
		h ^= p[i];
		h *= 1099511628211ull;
	}
	return h;
}

std::string ShaderKey::hex() const
{
	char text[33];
	std::snprintf(text, sizeof(text), "%016llx%016llx", (unsigned long long)a, (unsigned long long)b);
	return text;
}

namespace {

struct KeyHash {
	uint64_t a = kFnvBasis;
	uint64_t b = kFnvBasis2;
	void bytes(const void *data, size_t size)
	{
		const auto *p = static_cast<const uint8_t *>(data);
		for (size_t i = 0; i < size; ++i) {
			a = (a ^ p[i]) * 1099511628211ull;
			b = (b ^ p[i]) * 1099511628211ull;
		}
	}
	void field(std::string_view text)
	{
		const uint64_t length = text.size();
		bytes(&length, sizeof(length));
		bytes(text.data(), text.size());
	}
	void number(uint64_t value) { bytes(&value, sizeof(value)); }
};

void Put32(std::vector<uint8_t> *out, uint32_t v)
{
	for (int i = 0; i < 4; ++i)
		out->push_back((uint8_t)(v >> (8 * i)));
}

void Put64(std::vector<uint8_t> *out, uint64_t v)
{
	for (int i = 0; i < 8; ++i)
		out->push_back((uint8_t)(v >> (8 * i)));
}

uint64_t Get(const std::vector<uint8_t> &in, size_t at, int bytes)
{
	uint64_t v = 0;
	for (int i = 0; i < bytes; ++i)
		v |= (uint64_t)in[at + i] << (8 * i);
	return v;
}

} // namespace

ShaderKey MakeShaderKey(const ShaderKeyInputs &in)
{
	KeyHash h;
	h.number(kShaderCacheVersion);
	h.field(in.source);
	h.field(in.entry);
	h.field(in.target);
	h.number(in.defines.size());
	for (const auto &d : in.defines) {
		h.field(d.first);
		h.field(d.second);
	}
	h.number(in.flags);
	h.field(in.include_key);
	h.field(in.compiler_version);
	return ShaderKey{h.a, h.b};
}

std::vector<uint8_t> PackShaderEntry(const ShaderKey &key, const void *code, size_t size)
{
	std::vector<uint8_t> out;
	out.reserve(kShaderEntryHeader + size);
	out.insert(out.end(), {'Y', 'V', 'S', 'C'});
	Put32(&out, kShaderCacheVersion);
	Put64(&out, key.a);
	Put64(&out, key.b);
	Put64(&out, size);
	Put64(&out, Fnv1a64(code, size));
	const auto *p = static_cast<const uint8_t *>(code);
	out.insert(out.end(), p, p + size);
	return out;
}

bool UnpackShaderEntry(const std::vector<uint8_t> &file, const ShaderKey &expected, std::vector<uint8_t> *code)
{
	if (file.size() < kShaderEntryHeader || std::memcmp(file.data(), "YVSC", 4) != 0)
		return false;
	if (Get(file, 4, 4) != kShaderCacheVersion || Get(file, 8, 8) != expected.a || Get(file, 16, 8) != expected.b)
		return false;
	const uint64_t size = Get(file, 24, 8);
	if (size != file.size() - kShaderEntryHeader)
		return false;
	if (Get(file, 32, 8) != Fnv1a64(file.data() + kShaderEntryHeader, (size_t)size))
		return false;
	code->assign(file.begin() + kShaderEntryHeader, file.end());
	return true;
}

std::vector<size_t> FilesToPrune(const std::vector<int64_t> &last_write_s, int64_t now_s, int64_t max_age_s)
{
	std::vector<size_t> out;
	for (size_t i = 0; i < last_write_s.size(); ++i)
		if (last_write_s[i] < now_s - max_age_s)
			out.push_back(i);
	return out;
}

} // namespace yavcu
