// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <cstring>
#include <string>
#include <vector>
#include "core/shader_cache_format.h"

using namespace yavcu;

namespace {
ShaderKeyInputs Base()
{
	ShaderKeyInputs in;
	in.source = "float4 main() : SV_Target { return 1; }";
	in.entry = "main";
	in.target = "ps_5_0";
	in.defines = {{"A", "1"}, {"B", "2"}};
	in.flags = 0;
	in.include_key = "inc";
	in.compiler_version = "10.0.19041.1";
	return in;
}
} // namespace

TEST(shader_cache_fnv)
{
	CHECK_EQ(Fnv1a64("", 0), kFnvBasis);
	CHECK_EQ(Fnv1a64("a", 1), 0xaf63dc4c8601ec8cull); // the published FNV-1a 64 of "a"
	CHECK(Fnv1a64("a", 1, kFnvBasis2) != Fnv1a64("a", 1));
}

TEST(shader_cache_key_inputs)
{
	const ShaderKey base = MakeShaderKey(Base());
	CHECK(base == MakeShaderKey(Base()));
	CHECK_EQ(base.hex().size(), (size_t)32);
	std::vector<ShaderKeyInputs> changed(8, Base());
	changed[0].source = "float4 main() : SV_Target { return 0; }";
	changed[1].entry = "main2";
	changed[2].target = "ps_4_0";
	changed[3].defines = {{"A", "1"}, {"B", "3"}};
	changed[4].defines = {{"A", "1"}, {"C", "2"}};
	changed[5].flags = 1;
	changed[6].include_key = "inc2";
	changed[7].compiler_version = "10.0.19041.2";
	for (const ShaderKeyInputs &in : changed)
		CHECK(!(MakeShaderKey(in) == base));
	// Length prefixes: moving a character between fields changes the key.
	ShaderKeyInputs x = Base(), y = Base();
	x.entry = "ma"; x.target = "inps_5_0";
	y.entry = "main"; y.target = "ps_5_0";
	CHECK(!(MakeShaderKey(x) == MakeShaderKey(y)));
}

TEST(shader_cache_entry_round_trip)
{
	const ShaderKey key = MakeShaderKey(Base());
	const std::vector<uint8_t> code = {1, 2, 3, 4, 5, 250};
	const std::vector<uint8_t> file = PackShaderEntry(key, code.data(), code.size());
	CHECK_EQ(file.size(), kShaderEntryHeader + code.size());
	CHECK(std::memcmp(file.data(), "YVSC", 4) == 0);
	std::vector<uint8_t> back;
	CHECK(UnpackShaderEntry(file, key, &back));
	CHECK(back == code);
}

TEST(shader_cache_entry_rejects)
{
	const ShaderKey key = MakeShaderKey(Base());
	const std::vector<uint8_t> code = {9, 8, 7, 6};
	const std::vector<uint8_t> good = PackShaderEntry(key, code.data(), code.size());
	std::vector<uint8_t> out;
	std::vector<uint8_t> bad = good;
	bad[0] = 'X';
	CHECK(!UnpackShaderEntry(bad, key, &out)); // magic
	bad = good;
	bad.pop_back();
	CHECK(!UnpackShaderEntry(bad, key, &out)); // short
	bad = good;
	bad.push_back(0);
	CHECK(!UnpackShaderEntry(bad, key, &out)); // longer than the size says
	bad = good;
	bad[kShaderEntryHeader] ^= 0xff;
	CHECK(!UnpackShaderEntry(bad, key, &out)); // checksum
	bad = good;
	bad[4] = 2;
	CHECK(!UnpackShaderEntry(bad, key, &out)); // version
	ShaderKey other = key;
	other.b ^= 1;
	CHECK(!UnpackShaderEntry(good, other, &out)); // not this key's file
	CHECK(!UnpackShaderEntry(std::vector<uint8_t>(), key, &out));
}

TEST(shader_cache_prune)
{
	const int64_t day = 24 * 3600, now = 1'000'000'000;
	const std::vector<int64_t> times = {now, now - 89 * day, now - 90 * day - 1, now - 400 * day, now + day};
	const std::vector<size_t> old = FilesToPrune(times, now);
	CHECK(old == (std::vector<size_t>{2, 3}));
}
