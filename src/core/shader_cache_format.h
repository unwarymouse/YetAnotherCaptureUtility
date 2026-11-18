// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace yavcu {

// The shader cache (plan 11): the content key of a compiled shader and the bytes of its file on disk.

// FNV-1a 64: the offset basis, and a second basis (the first xor a constant) for the key's second hash.
inline constexpr uint64_t kFnvBasis = 14695981039346656037ull;
inline constexpr uint64_t kFnvBasis2 = 14695981039346656037ull ^ 0x9E3779B97F4A7C15ull;
// The format version, hashed into every key and written into every entry file.
inline constexpr uint32_t kShaderCacheVersion = 1;
// The size of an entry file's header in bytes.
inline constexpr size_t kShaderEntryHeader = 40;

uint64_t Fnv1a64(const void *data, size_t size, uint64_t basis = kFnvBasis);

// The key of one compiled shader: two independent 64-bit hashes of everything the bytecode depends on.
struct ShaderKey {
	uint64_t a = 0;
	uint64_t b = 0;
	bool operator==(const ShaderKey &) const = default;
	// 32 lowercase hex digits, a then b (16 each): the entry file's name without ".cso".
	std::string hex() const;
};

// Everything the bytecode depends on: the format version, the HLSL text, the entry point, the target profile,
// each define's name and value in order, the compile flags, a key for the files the source includes and the
// compiler's version.
struct ShaderKeyInputs {
	std::string_view source, entry, target;
	std::vector<std::pair<std::string, std::string>> defines;
	uint32_t flags = 0;
	std::string_view include_key, compiler_version;
};

// Hashes the inputs twice (the two bases). Every text field is hashed as its 64-bit length, then its bytes,
// so moving a character from one field to the next changes the key. The format version, the number of
// defines and the flags are hashed as 64-bit numbers. Numbers are little-endian.
ShaderKey MakeShaderKey(const ShaderKeyInputs &in);

// The entry file's bytes, little-endian: the magic "YVSC" (4 bytes), the version (uint32), the key's a and b
// (uint64 each), the bytecode's size (uint64), the FNV-1a 64 of the bytecode (uint64, the first basis), then
// the bytecode itself. The header is kShaderEntryHeader bytes.
std::vector<uint8_t> PackShaderEntry(const ShaderKey &key, const void *code, size_t size);

// Checks the magic, the version, the key, that the size equals the rest of the file and the checksum. On
// success it copies the bytecode into *code and returns true; otherwise it returns false and leaves *code alone.
bool UnpackShaderEntry(const std::vector<uint8_t> &file, const ShaderKey &expected, std::vector<uint8_t> *code);

// The indexes of the files whose time is more than max_age_s before now_s (a time in the future is kept).
// The default age is 90 days.
std::vector<size_t> FilesToPrune(const std::vector<int64_t> &last_write_s, int64_t now_s,
				 int64_t max_age_s = 90ll * 24 * 3600);

} // namespace yavcu
