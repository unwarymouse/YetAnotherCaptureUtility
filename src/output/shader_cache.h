// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include "core/shader_cache_format.h"

namespace yavcu {

// The shader cache on disk (plan 11): compiled bytecode in one file per shader (core/shader_cache_format.h), used by
// CompileShader. A failure of the cache never stops a compile: the shader is compiled each time instead. Every call may
// be made from any thread.

// Where the cache tells its problems. Set it before the first compile; it may be empty. Messages that come while it is
// empty are kept and given to it when it is set.
void SetShaderCacheLog(std::function<void(const std::string &)> log);

// Sets the folder (created when missing) and prunes it: files not used for 90 days are deleted. An empty folder turns the
// cache off. A folder that cannot be made or written turns the cache off too, and says so once in the log.
void SetShaderCacheFolder(const std::wstring &folder);
std::wstring ShaderCacheFolder(); // empty: off

// The file version of the loaded d3dcompiler_47.dll as "a.b.c.d"; empty when it cannot be read. Read once.
std::string ShaderCompilerVersion();

// A hit fills *blob and sets the file's last-write time to now (so a file in use is not pruned); a missing or damaged
// entry is a miss. A damaged one is told once in the log.
bool LoadCachedShader(const ShaderKey &key, Microsoft::WRL::ComPtr<ID3DBlob> *blob);
// Writes the entry to a temporary file and renames it over the final name, so no reader sees half an entry.
void SaveCachedShader(const ShaderKey &key, ID3DBlob *blob);

struct ShaderCacheCounts {
	uint64_t hits = 0, misses = 0, bad = 0, saved = 0, save_failed = 0;
};
// The counts since the program started, for the checks.
ShaderCacheCounts ShaderCacheCountsForCheck();
size_t ShaderCacheEntriesForCheck(); // the .cso files in the folder (0 when off)

} // namespace yavcu
