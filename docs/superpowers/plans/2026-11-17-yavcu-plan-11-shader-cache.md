# Shader Cache Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Compiled shaders are kept on disk (`shader-cache` beside `yavcu.exe`), so Adaptive, x3 and x4 start in about 10 ms instead of about 7 s; the frame generator's build no longer blocks a release; the viewer warms the generator's shaders at start.

**Architecture:** A pure core unit (`core/shader_cache_format`) makes the content key and the entry file's bytes. `output/shader_cache` owns the folder, load/save, pruning and counters. `CompileShader`, the one function every compile goes through, looks in the cache first and saves after a compile. The frame generator's build writes into a `std::shared_ptr<Build>` on one compile worker shared by the program, so `release()` just lets go; a warm job compiles the generator's kernels to bytecode at below-normal priority when the viewer starts.

**Tech Stack:** C++20, MSVC `/W4`, D3DCompile / Direct3D 11, Win32 file APIs (`MoveFileExW`, `GetFileVersionInfoW`, `SetFileTime`), Qt 6 (only in the window and the checks), the repo's unit framework (`tests/check.h`), the app's own checks.

**Spec:** `docs/superpowers/specs/2026-11-17-shader-cache-design.md`. Every statement in it is binding; read it before starting a task.

## Global Constraints

- Work on branch `plan-11-shader-cache`; never commit to or switch to `master`.
- Windows 10, MSVC, `/W4` with no warnings, C++20. LF line endings. Every C++ file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
- Nothing under `obs-studio/` is touched; OBS headers only under `src/engine/`.
- Implementers do not run the live or first-run check. Never run `run.bat` or the normal viewer; never touch `%APPDATA%\YetAnotherVideoCaptureUtility`, `dist\bin\64bit\yavcu.ini` or `dist\bin\64bit\shader-cache` (the owner's cache).
- The cache folder: the viewer `shader-cache` beside `yavcu.exe`; the self-test and the UI check a temporary folder of their own; the live and first-run checks `shader-cache-checks` beside `yavcu.exe`; the frc and engine checks: cache off. No check reads or writes the owner's folder.
- Key: two FNV-1a 64 hashes (offset bases 14695981039346656037 and 14695981039346656037 ^ 0x9E3779B97F4A7C15, prime 1099511628211) over length-prefixed fields: format version 1, HLSL text, entry, target, each define's name and value in order, flags, include key, compiler version. File: `<a as 16 hex digits><b as 16 hex digits>.cso`, header 40 bytes: magic `YVSC` (4 bytes), version uint32 1, key a, key b, size uint64, FNV-1a 64 (first basis) of the bytecode; then the bytecode. Little-endian.
- A hit sets the file's last-write time to now; files older than 90 days are deleted at start. Failures (folder, save, a bad entry) are logged once per run each and never stop a compile.
- The program sends no announcement to a screen reader. Do not weaken or remove an existing check or tolerance; where this plan changes one, the step says why and what stays judged.
- Known results that are not the implementer's to fix: the `engine` suite fails on `audio_monitor_init_wasapi ... 8889000A`; load-dependent `selftest`/`ui` lines (the generator shaders ready within 10 s, generator timing, the catch-up's median lag, the frame tap's skipped line, focus lines) may fail once: rerun that entry once and report both runs. Any other failing line is the implementer's.
- Commit messages end with `Co-Authored-By: Claude <model> <noreply@anthropic.com>` with the implementer's own model name.
- Comments in plain full sentences, tabs, the surrounding code's style. New files go into `src/CMakeLists.txt` / `tests/CMakeLists.txt` next to their neighbours.

### Commands (PowerShell, repository root `<repo>`)

- Full build and all checks: `.\build.bat`. Reports: `build\app\selftest-report.txt`, `build\app\ui-check-report.txt`.
- Fast unit loop:
  ```powershell
  . .\scripts\env.ps1
  & $CMake --build build\app --config RelWithDebInfo --target yavcu_tests
  $env:PATH = "$PWD\dist\bin\64bit;$env:PATH"; .\build\app\tests\RelWithDebInfo\yavcu_tests.exe shader_cache
  ```
- One ctest entry again: `. .\scripts\env.ps1; & $CTest --test-dir build\app -C RelWithDebInfo -R '^ui$' --output-on-failure`.

---

## File structure

| File | Task | Responsibility |
| --- | --- | --- |
| `src/core/shader_cache_format.h`, `.cpp` (new) | 1 | Fnv1a64, ShaderKey, MakeShaderKey, PackShaderEntry, UnpackShaderEntry, FilesToPrune. Pure. |
| `tests/test_shader_cache_format.cpp` (new) | 1 | Their unit tests. |
| `src/output/shader_cache.h`, `.cpp` (new) | 2 | The folder, load and save, pruning, the compiler version, the log, counters for checks. |
| `src/output/shader_compile.h`, `.cpp` | 2 | CompileShader uses the cache; ResourceInclude::contentKey(). |
| `src/app/main.cpp`, `src/app/selftest.cpp`, `src/app/ui_check.cpp`, `src/app/first_run_check.cpp` | 2 | Each mode sets its folder. |
| `src/app/selftest_shader_cache.h`, `.cpp` (new) | 2, 3 | The self-test section of the cache. |
| `src/output/compile_ahead.h`, `.cpp` | 3 | SharedCompileWorker(). |
| `src/output/frame_generator.h`, `.cpp` | 3 | The Build object, release without waiting, GeneratorKernelNames(), WarmGeneratorShaders(). |
| `src/output/d3d11_presenter.cpp`, `.h` | 3 | The generator's deferred release goes away. |
| `src/ui/main_window.h`, `.cpp`, `src/app/viewer.cpp` | 4 | warmShaders() at the viewer's start (and the live check's). |
| `src/app/ui_check_adaptive.cpp`, `ui_check_multipliers.cpp`, `ui_check.cpp` | 4 | UI lines: off during a cold compile; x3 from the cache within 2 s. |
| `HANDOFF.md` | 4 | Plan 11's paragraph, owner step 51, follow-up (2) done. |

---

### Task 1: The key and the entry format (`core/shader_cache_format`)

**Files:** Create `src/core/shader_cache_format.h`, `src/core/shader_cache_format.cpp`, `tests/test_shader_cache_format.cpp`; modify `src/CMakeLists.txt` (yavcu_core, after `core/sync_test.*`), `tests/CMakeLists.txt` (after `test_sync_test.cpp`).

**Interfaces (produces):**
```cpp
namespace yavcu {
inline constexpr uint64_t kFnvBasis = 14695981039346656037ull;
inline constexpr uint64_t kFnvBasis2 = 14695981039346656037ull ^ 0x9E3779B97F4A7C15ull;
inline constexpr uint32_t kShaderCacheVersion = 1;
inline constexpr size_t kShaderEntryHeader = 40;
uint64_t Fnv1a64(const void *data, size_t size, uint64_t basis = kFnvBasis);
struct ShaderKey { uint64_t a = 0; uint64_t b = 0; bool operator==(const ShaderKey &) const = default; std::string hex() const; };
struct ShaderKeyInputs {
	std::string_view source, entry, target;
	std::vector<std::pair<std::string, std::string>> defines;
	uint32_t flags = 0;
	std::string_view include_key, compiler_version;
};
ShaderKey MakeShaderKey(const ShaderKeyInputs &in);
std::vector<uint8_t> PackShaderEntry(const ShaderKey &key, const void *code, size_t size);
bool UnpackShaderEntry(const std::vector<uint8_t> &file, const ShaderKey &expected, std::vector<uint8_t> *code);
std::vector<size_t> FilesToPrune(const std::vector<int64_t> &last_write_s, int64_t now_s, int64_t max_age_s = 90ll * 24 * 3600);
}
```

- [ ] **Step 1: Failing tests** `tests/test_shader_cache_format.cpp`:

```cpp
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
```

Add it to `tests/CMakeLists.txt` after `test_sync_test.cpp`.

- [ ] **Step 2: Run to see it fail** (fast loop, `shader_cache`): the header is missing.

- [ ] **Step 3: Header** `src/core/shader_cache_format.h` with the interface above; comments: what the key covers (the spec's list), that every field is hashed as its 64-bit length then its bytes, the file layout (the Global Constraints' header), that `UnpackShaderEntry` checks the magic, the version, the key, the size equal to the rest of the file and the checksum, and that `FilesToPrune` returns the indexes whose time is more than `max_age_s` before `now_s` (a time in the future is kept).

- [ ] **Step 4: Implementation** `src/core/shader_cache_format.cpp`:

```cpp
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
```

- [ ] **Step 5: Run the tests** (fast loop, `shader_cache`): `5 tests, 0 failures`. Then `.\build.bat` as in the Commands.

- [ ] **Step 6: Commit** — `git add src/core/shader_cache_format.* tests/test_shader_cache_format.cpp src/CMakeLists.txt tests/CMakeLists.txt`; message "Shader cache: the content key and the entry file's format (core/shader_cache_format)".

---

### Task 2: The cache on disk, used by CompileShader; each mode's folder

**Files:** Create `src/output/shader_cache.h`, `src/output/shader_cache.cpp`, `src/app/selftest_shader_cache.h`, `src/app/selftest_shader_cache.cpp`; modify `src/output/shader_compile.h`, `.cpp`, `src/CMakeLists.txt` (yavcu_output: the new files, link `version`), `src/app/main.cpp`, `src/app/selftest.cpp`, `src/app/ui_check.cpp`, `src/app/first_run_check.cpp`.

**Interfaces (produces):**
```cpp
// output/shader_cache.h
namespace yavcu {
void SetShaderCacheLog(std::function<void(const std::string &)> log); // before the first compile; may be empty
// Sets the folder (created when missing) and prunes it (files older than 90 days). Empty: the cache is off. A folder that
// cannot be made or written turns the cache off and logs it once.
void SetShaderCacheFolder(const std::wstring &folder);
std::wstring ShaderCacheFolder(); // empty: off
std::string ShaderCompilerVersion(); // the file version of the loaded d3dcompiler_47.dll ("" unknown); read once
bool LoadCachedShader(const ShaderKey &key, Microsoft::WRL::ComPtr<ID3DBlob> *blob);
void SaveCachedShader(const ShaderKey &key, ID3DBlob *blob);
struct ShaderCacheCounts { uint64_t hits = 0, misses = 0, bad = 0, saved = 0, save_failed = 0; };
ShaderCacheCounts ShaderCacheCountsForCheck();
size_t ShaderCacheEntriesForCheck(); // .cso files in the folder
}
// output/shader_compile.h: ResourceInclude gains
std::string contentKey() const; // each entry's name, resource text (or "missing"), replaced line and replacement, length-prefixed
```

- [ ] **Step 1: The self-test section first.** `src/app/selftest_shader_cache.h` declares `void CheckShaderCache();` (comment: the cache's basics on a folder of its own; restores the self-test's folder). `src/app/selftest_shader_cache.cpp`:

```cpp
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
```

Call it in `selftest.cpp` right after the engine has started (before the first section that compiles). Add the files to the `yavcu` executable's list.

- [ ] **Step 2: Build to see it fail** (the header is missing).

- [ ] **Step 3: `output/shader_cache.cpp`.** Implement the interface:
  - State in an anonymous namespace: `std::mutex g_mutex` (guards the folder and the logged-once flags), `std::wstring g_folder`, `std::function<void(const std::string&)> g_log`, `std::atomic<uint64_t>` counters, `bool g_logged_folder, g_logged_save, g_logged_bad`.
  - `SetShaderCacheFolder`: empty → off. Else `CreateDirectoryW` (an existing folder is fine), then write and delete a probe file `write-test.tmp`; if either fails: log once "The shader cache folder <path> cannot be written (error N); shaders are compiled each time." and turn the cache off. Then prune: list `*.cso` (FindFirstFileW), convert each last-write FILETIME to Unix seconds, `FilesToPrune(times, now)`, `DeleteFileW` each; count deleted and log "The shader cache removed N entries unused for 90 days." when N > 0.
  - `ShaderCompilerVersion`: once (a function-local static): `GetModuleHandleW(L"d3dcompiler_47.dll")` (load it with `LoadLibraryW` if not loaded yet), `GetModuleFileNameW`, `GetFileVersionInfoSizeW` / `GetFileVersionInfoW` / `VerQueryValueW(L"\\")` → "a.b.c.d" from `dwFileVersionMS/LS`; "" when any step fails.
  - `LoadCachedShader`: off → false. Read `<folder>\<key.hex()>.cso` whole (CreateFileW, share read); missing → ++misses, false. `UnpackShaderEntry` false → ++bad, log once "The shader cache entry <name> is damaged; it is compiled again.", ++misses, false. Else `D3DCreateBlob(size)`, copy, `SetFileTime` (last-write = now) on a handle opened with `FILE_WRITE_ATTRIBUTES`, ++hits, true.
  - `SaveCachedShader`: off → nothing. `PackShaderEntry`; write to `<name>.<pid>.<counter>.tmp`, then `MoveFileExW(tmp, final, MOVEFILE_REPLACE_EXISTING)`; failure → delete the temporary file, ++save_failed, log once "The shader cache could not save an entry (error N)."; success → ++saved.
  - `ShaderCacheEntriesForCheck`: count `*.cso` in the folder (0 when off).
  Add `output/shader_cache.h output/shader_cache.cpp` to `yavcu_output` and `version` to its PRIVATE link libraries.

- [ ] **Step 4: `CompileShader` and `ResourceInclude::contentKey`.** In `shader_compile.cpp`:

```cpp
bool CompileShader(const std::string &source, const char *entry, const char *target, const D3D_SHADER_MACRO *defines,
		   ID3DInclude *include, const char *what, Microsoft::WRL::ComPtr<ID3DBlob> *blob, std::string *error)
{
	// The cache (plan 11): only when the include handler's text is known (none, or a ResourceInclude).
	const ResourceInclude *resource_include = include ? dynamic_cast<const ResourceInclude *>(include) : nullptr;
	const bool cacheable = !ShaderCacheFolder().empty() && (!include || resource_include);
	ShaderKey key;
	if (cacheable) {
		ShaderKeyInputs in;
		in.source = source;
		in.entry = entry;
		in.target = target;
		for (const D3D_SHADER_MACRO *d = defines; d && d->Name; ++d)
			in.defines.emplace_back(d->Name, d->Definition ? d->Definition : "");
		const std::string include_key = resource_include ? resource_include->contentKey() : std::string();
		const std::string version = ShaderCompilerVersion();
		in.include_key = include_key;
		in.compiler_version = version;
		key = MakeShaderKey(in);
		if (LoadCachedShader(key, blob))
			return true;
	}
	Microsoft::WRL::ComPtr<ID3DBlob> messages;
	const HRESULT hr = D3DCompile(source.data(), source.size(), nullptr, defines, include, entry, target, 0, 0,
				      blob->ReleaseAndGetAddressOf(), &messages);
	if (SUCCEEDED(hr)) {
		if (cacheable)
			SaveCachedShader(key, blob->Get());
		return true;
	}
	... (the existing error text, unchanged)
}
```

Note: `ShaderKeyInputs` holds string_views: keep `include_key` and `version` alive until `MakeShaderKey` returns (as above). `ResourceInclude::contentKey()` concatenates, for each entry in order, each of `include_name`, the resource's text (`LoadShaderResource`, or the word `missing`), `replace_line` (or empty) and `replacement` (or empty), each as its decimal length, ':' and the text.

- [ ] **Step 5: Each mode's folder.** In `main.cpp`, a helper `std::wstring ExeFolder()` (the code of `SetWorkingDirectoryToExe` without the change of directory; make `SetWorkingDirectoryToExe` use it). After `SetWorkingDirectoryToExe()`:
  - `SetShaderCacheLog` is set where the engine's log is available in each mode (the viewer, the checks); before that, an empty log only means the first messages are not logged: set it as early as the mode's engine exists, and say in a comment that messages before it are dropped.
  - Viewer: `SetShaderCacheFolder(ExeFolder() + L"\\shader-cache")`.
  - Live check and first-run check: `SetShaderCacheFolder(ExeFolder() + L"\\shader-cache-checks")`.
  - Self-test (`RunSelfTest`, before its first compile): a temporary folder `%TEMP%\yavcu-selftest-cache-<pid>`, removed at the self-test's end; UI check (`RunUiCheck`, test pattern only): a `QTemporaryDir` subfolder kept for the check's run.
  - The frc check and the engine check do not call it (off).

- [ ] **Step 6: Build and run.** `.\build.bat`. Expected: the new self-test lines pass (paste them and the `shader cache:` line); the self-test's time (printed at its end) is a few seconds shorter than before (its later generator starts are cache hits: report the time and the "shaders compiled ahead ... in N ms" line); every other line as before.

- [ ] **Step 7: Commit** — the files above; message "Shader cache on disk: CompileShader loads and saves compiled shaders; each mode its own folder".

---

### Task 3: The generator's build on a shared worker; release without waiting; warming

**Files:** Modify `src/output/compile_ahead.h`, `.cpp`, `src/output/frame_generator.h`, `.cpp`, `src/output/d3d11_presenter.h`, `.cpp`, `src/app/selftest_shader_cache.h`, `.cpp`, `src/app/selftest.cpp`.

**Interfaces (produces):**
```cpp
CompileAhead &SharedCompileWorker(); // compile_ahead.h: one worker for the program, ends with it
// frame_generator.h
const std::vector<const char *> &GeneratorKernelNames(); // the 14 entry points, in build order
void WarmGeneratorShaders(); // queues a below-normal-priority job that compiles them to bytecode (cache), no device
bool GeneratorWarmIdleForCheck(uint32_t timeout_ms); // SharedCompileWorker().waitIdle(timeout_ms)
```

- [ ] **Step 1: Self-test lines first.** Extend `CheckShaderCache` (Task 2) with a device of its own (`D3D11CreateDevice`, hardware, as the generator bench in `selftest_framegen.cpp` makes one; read it for the pattern) and a fresh temporary folder (as in Task 2):
  1. Cold: `FrameGenerator g; g.start(dev, ctx);` wait for `shadersReady()` (≤ 30 s); print the time; `ShaderCacheEntriesForCheck() == 14`. Check "with an empty cache the generator's 14 kernels are compiled and saved".
  2. Warm restart: `g.release();` then time `g.start(...)` to `shadersReady()`; Check "after a release the generator is built again from the cache in under 500 ms" (print the time).
  3. Same frames: `g.resize(64, 64, &e)`; two 64x64 BGRA textures (A: left half white, B: shifted 4 px); `makeFrame(a, b, 1, 0.5f)`; read `output()` back (a staging copy); keep the bytes; `release()`, start again from the cache, resize, `makeFrame` the same; Check "a generator built from the cache makes the same frame as one compiled" (byte for byte).
  4. Abandon: a fresh empty folder; `g.release(); g.start(...)`; after 300 ms (the compile runs), time `g.release()`: Check "a release during a running compile returns in under 100 ms"; then `GeneratorWarmIdleForCheck(30000)` and Check "the abandoned compile still saved its 14 entries".
  5. Warming: a fresh empty folder; `WarmGeneratorShaders(); GeneratorWarmIdleForCheck(30000)`; then time a `start()` to `shadersReady()`: Check "after warming, the generator is built in under 500 ms".
  Restore the self-test's folder at the end.

- [ ] **Step 2: Build to see it fail** (`WarmGeneratorShaders` does not exist).

- [ ] **Step 3: The shared worker.** `compile_ahead.h/.cpp`:

```cpp
// One worker shared by the program (plan 11): the frame generator's builds and its warming run here, so a generator that is
// released never waits for a compile. It lives until the program ends (a function-local static); at the program's end it
// waits for the job that runs.
CompileAhead &SharedCompileWorker();
```
```cpp
CompileAhead &SharedCompileWorker()
{
	static CompileAhead worker;
	return worker;
}
```

- [ ] **Step 4: The generator's Build.** In `frame_generator.h`, remove `CompileAhead ahead_;`, `std::atomic<int> state_` and `std::string error_` and add:

```cpp
	// What one build makes (plan 11): written by the shared compile worker (RunBuild), taken by the generator on its own thread
	// once `state` is kBuilt (adopt). A generator that is released lets go of it; a build still running then finishes alone,
	// saves its bytecode to the cache, and its objects are released with it.
	struct Build {
		Microsoft::WRL::ComPtr<ID3D11Device> device;
		std::atomic<int> state{kCompiling};
		std::string error; // written before state becomes kFailed
		std::vector<Microsoft::WRL::ComPtr<ID3D11ComputeShader>> shaders; // GeneratorKernelNames() order
		Microsoft::WRL::ComPtr<ID3D11Buffer> constants, stats, noise_bins;
		Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_clamp;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> stats_srv;
		Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> stats_uav, noise_bins_uav;
	};
	static void RunBuild(const std::shared_ptr<Build> &build); // the worker's job: buildShaders' work, into `build`
	void adopt(); // owner thread: once the build is kBuilt, copies its objects into the members below (once)
	std::shared_ptr<Build> build_;
	bool adopted_ = false;
```

(Move the `kIdle..kFailed` constants above `Build`.) In `frame_generator.cpp`:
  - `GeneratorKernelNames()` returns the 14 names in today's `kernels[]` order (`cs_luma` … `cs_warp`).
  - `RunBuild` is today's `buildShaders()` with every write going to `build->...` (`build->shaders[i]` for the kernels, in the names' order; the buffers and views as today), `build->device` for the creation calls, `build->error` then `build->state = kFailed` on a failure, `build->state = kBuilt` at the end.
  - `start(device, context)`: `if (build_ && device_.Get() == device) return; release(); device_ = device; context_ = context; build_ = std::make_shared<Build>(); build_->device = device; build_->shaders.resize(GeneratorKernelNames().size()); SharedCompileWorker().submit(NextBuildKey(), [b = build_] { RunBuild(b); });` where `NextBuildKey()` returns a rising positive int from a static `std::atomic<int>` (every build its own key, so a new build queues behind an abandoned one instead of being dropped as a duplicate).
  - `shadersReady()`: `build_ && build_->state == kBuilt`. `error()`: `build_ && build_->state == kFailed ? build_->error : ""`. `ready()`: `shadersReady() && width_ > 0`.
  - `adopt()`: when `!adopted_ && shadersReady()`: `luma_cs_ = build_->shaders[0]` … `warp_cs_ = build_->shaders[13]`, the buffers and views, `adopted_ = true`. Call `adopt()` at the top of `resize()` and of every non-const public function that uses the shaders (computeMotion, makeFrame, the read… functions): find each by the members it uses.
  - `release()`: `build_.reset(); adopted_ = false;` instead of `ahead_.cancelAndWait()`, then everything it releases today. Remove `buildShaders()`.
  - `WarmGeneratorShaders()`: `SharedCompileWorker().submit(kWarmKey /* 0: one warm job at a time */, [] { const int old = GetThreadPriority(GetCurrentThread()); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); const std::string source = GeneratorSource(); for (const char *e : GeneratorKernelNames()) { Microsoft::WRL::ComPtr<ID3DBlob> blob; std::string text; CompileShader(source, e, "cs_5_0", nullptr, nullptr, "Could not warm the frame generator's shader", &blob, &text); } SetThreadPriority(GetCurrentThread(), old); });` (comment: with a warm cache each is a file read; a failure is not reported here: the build reports it).
  - Update the class comment (the worker is shared; release does not wait).

- [ ] **Step 5: The presenter.** In `d3d11_presenter.cpp`, `releaseGenerator()` releases at once (the generator no longer waits); remove `generator_release_due_` and its handling in `releaseFinishedCompiles()` (the detector's stays). Update the comments.

- [ ] **Step 6: Build and run.** `.\build.bat`. Expected: the five new lines pass (paste them with the printed times); every generator line of the self-test (the bench, Adaptive on the stage, x3/x4, the sync section) as before; the UI check as before. Report the self-test's time.

- [ ] **Step 7: Commit** — message "Frame generator: builds on one shared worker, release does not wait, warming; self-test lines".

---

### Task 4: Warming at the viewer's start; UI lines; HANDOFF

**Files:** Modify `src/ui/main_window.h`, `.cpp`, `src/app/viewer.cpp`, `src/app/ui_check.cpp`, `src/app/ui_check_adaptive.cpp`, `src/app/ui_check_multipliers.cpp`, `HANDOFF.md`.

- [ ] **Step 1: UI lines first.**
  - In `ui_check_adaptive.cpp`, before the existing first choice of Adaptive: choose Adaptive, wait 1000 ms (its cold compile runs: the UI check's folder is empty), choose Off, and measure, from the moment Off was chosen for 1500 ms, the longest time without a present, the same way the existing "while Adaptive prepares its generator" line measures it (extract that measurement into a small helper in the file and use it for both; do not copy it). Line with the figure; Check "turning Adaptive off while its shaders compile keeps the presents going (no gap above 250 ms)". Then the existing section runs unchanged (its "within 30 seconds" line now also covers waiting behind the abandoned build, which saves to the cache).
  - In `ui_check_multipliers.cpp`, where Always x3 is first chosen: the existing line prints the ms; add Check "Always x3 starts from the shader cache within 2 seconds" on that figure (Adaptive's build saved the kernels before). The existing 30 s line stays.

- [ ] **Step 2: Build to see the new lines** (they may already pass or fail; record).

- [ ] **Step 3: Warming.** `MainWindow::warmShaders()` (public; comment: queues the generator's kernels on the shared worker, plan 11) calls `WarmGeneratorShaders()`. `viewer.cpp` calls `window.warmShaders()` after `window.show()`. `ui_check.cpp` calls it after `window.show()` when `options.live` (the live check warms as the viewer does; the test-pattern UI check does not, its cold line needs an empty cache).

- [ ] **Step 4: Build and run.** `.\build.bat`, `ui` twice. Expected: the two new lines pass (paste them); everything else as before.

- [ ] **Step 5: HANDOFF.** A plan 11 paragraph after the state paragraph (built on `plan-11-shader-cache`, not merged; spec and plan; the measurement: D3DCompile 6.0 s against 12 ms for the driver; what the owner gets; the folder beside `yavcu.exe`, safe to delete; the checks' folders; the last full build's figures; the self-test's new lines and times). Owner step 51: "After this update, the first start of the viewer warms the generator's shaders in the background (about 7 s). Choose Adaptive (Alt+D, G, D): 'Frame gen: starting' then 'Frame gen: adaptive'; note how long. Off, then Adaptive again: it should start at once. Close the viewer, start it again, choose Adaptive: at once. Report the times. The folder shader-cache beside yavcu.exe can be deleted at any time; the next start compiles again." In "Next plans" item 0b, mark follow-up (2) done in plan 11. Check HANDOFF for control characters (`python -c "import re;s=open('HANDOFF.md',encoding='utf-8').read();print(len(re.findall(r'[\x00-\x08\x0b\x0c\x0e-\x1f]',s)))"` prints 0).

- [ ] **Step 6: Commit** — message "Viewer warms the generator's shaders at start; UI lines; HANDOFF for plan 11".

---

## Decisions made in this plan
- An include handler that is not a `ResourceInclude` is never cached (its text cannot be known); today every include is one.
- The scaling chain and repeat detection keep their own workers (spec); only the generator moves to the shared one.
- Every build gets its own worker key, so a new build after an abandoned one waits behind it (it then finds the kernels in the cache) instead of being dropped as a duplicate.
- The presenter's deferred release of the generator is removed: it existed only because a release waited for the compiler.
- The test-pattern UI check does not warm (its cold-compile line needs an empty cache); the live check warms like the viewer.
