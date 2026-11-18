// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_shader_cache.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include "app/selftest_common.h"
#include "output/shader_cache.h"
#include "output/shader_compile.h"

namespace yavcu {

using selftest::Check;
using selftest::Line;

namespace {
const char kProbe[] = "RWTexture2D<float4> o : register(u0);\n[numthreads(8, 8, 1)] void cs(uint3 id : SV_DispatchThreadID) "
		      "{ o[id.xy] = float4(id.x, id.y, 0, 1); }\n";
}

void CheckShaderCache()
{
	Line("The shader cache (plan 11), on a folder of its own");
	const std::wstring kept = ShaderCacheFolder();
	wchar_t temp[MAX_PATH];
	GetTempPathW(MAX_PATH, temp);
	const std::wstring folder = std::wstring(temp) + L"yavcu-selftest-cache-basics-" + std::to_wstring(GetCurrentProcessId());
	std::error_code ec;
	std::filesystem::remove_all(folder, ec);
	SetShaderCacheFolder(folder);
	const ShaderCacheCounts c0 = ShaderCacheCountsForCheck();
	Microsoft::WRL::ComPtr<ID3DBlob> first, second, third;
	std::string error;
	const bool compiled = CompileShader(kProbe, "cs", "cs_5_0", nullptr, nullptr, "probe", &first, &error);
	const ShaderCacheCounts c1 = ShaderCacheCountsForCheck();
	const bool again = CompileShader(kProbe, "cs", "cs_5_0", nullptr, nullptr, "probe", &second, &error);
	const ShaderCacheCounts c2 = ShaderCacheCountsForCheck();
	const bool same = compiled && again && first->GetBufferSize() == second->GetBufferSize() &&
			  std::memcmp(first->GetBufferPointer(), second->GetBufferPointer(), first->GetBufferSize()) == 0;
	char line[300];
	std::snprintf(line, sizeof(line), "shader cache: compiler %s; first compile: misses %llu, saved %llu; second: hits %llu; entries %zu",
		      ShaderCompilerVersion().c_str(), (unsigned long long)(c1.misses - c0.misses),
		      (unsigned long long)(c1.saved - c0.saved), (unsigned long long)(c2.hits - c1.hits), ShaderCacheEntriesForCheck());
	Line(line);
	Check(c1.misses - c0.misses == 1 && c1.saved - c0.saved == 1 && ShaderCacheEntriesForCheck() == 1,
	      "the first compile of a shader misses the cache and saves one entry");
	Check(c2.hits - c1.hits == 1 && same, "the second compile of the same shader is a cache hit with the same bytecode");
	// A damaged entry: one byte of its bytecode changed. It is compiled again and replaced.
	for (const auto &f : std::filesystem::directory_iterator(folder)) {
		std::fstream file(f.path(), std::ios::in | std::ios::out | std::ios::binary);
		file.seekp(45);
		file.put('\x5a');
	}
	const ShaderCacheCounts c3 = ShaderCacheCountsForCheck();
	const bool third_ok = CompileShader(kProbe, "cs", "cs_5_0", nullptr, nullptr, "probe", &third, &error);
	const ShaderCacheCounts c4 = ShaderCacheCountsForCheck();
	Check(third_ok && c4.bad - c3.bad == 1 && c4.saved - c3.saved == 1 && third->GetBufferSize() == first->GetBufferSize() &&
		      std::memcmp(third->GetBufferPointer(), first->GetBufferPointer(), first->GetBufferSize()) == 0,
	      "a damaged entry is not used: the shader is compiled again and the entry replaced");
	SetShaderCacheFolder(kept);
	std::filesystem::remove_all(folder, ec);
}

} // namespace yavcu
