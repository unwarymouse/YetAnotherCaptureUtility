// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_shader_cache.h"
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "output/compile_ahead.h"
#include "output/frame_generator.h"
#include "output/shader_cache.h"
#include "output/shader_compile.h"

namespace yavcu {

using selftest::Check;
using selftest::Line;

using Microsoft::WRL::ComPtr;

namespace {
const char kProbe[] = "RWTexture2D<float4> o : register(u0);\n[numthreads(8, 8, 1)] void cs(uint3 id : SV_DispatchThreadID) "
		      "{ o[id.xy] = float4(id.x, id.y, 0, 1); }\n";

// A folder of this check's own in the temporary folder, empty.
std::wstring FreshFolder(const wchar_t *name)
{
	wchar_t temp[MAX_PATH];
	GetTempPathW(MAX_PATH, temp);
	const std::wstring folder = std::wstring(temp) + name + std::to_wstring(GetCurrentProcessId());
	std::error_code ec;
	std::filesystem::remove_all(folder, ec);
	return folder;
}

double NowMs()
{
	LARGE_INTEGER now, frequency;
	QueryPerformanceCounter(&now);
	QueryPerformanceFrequency(&frequency);
	return (double)now.QuadPart * 1000.0 / (double)frequency.QuadPart;
}

// Starts the generator and waits for its shaders, at most 30 s: true when built, *ms the time from the start.
bool StartAndWait(FrameGenerator &generator, ID3D11Device *device, ID3D11DeviceContext *context, double *ms)
{
	const double from = NowMs();
	generator.start(device, context);
	while (!generator.shadersReady() && generator.error().empty() && NowMs() - from < 30000.0)
		Sleep(1);
	*ms = NowMs() - from;
	return generator.shadersReady();
}

// A 64 by 64 BGRA texture, white in the columns from `left` to before `right`, black elsewhere.
ComPtr<ID3D11ShaderResourceView> BarTexture(ID3D11Device *device, uint32_t left, uint32_t right)
{
	std::vector<uint32_t> pixels(64 * 64);
	for (uint32_t y = 0; y < 64; ++y)
		for (uint32_t x = 0; x < 64; ++x)
			pixels[(size_t)y * 64 + x] = x >= left && x < right ? 0xffffffffu : 0xff000000u;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = td.Height = 64;
	td.MipLevels = td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const D3D11_SUBRESOURCE_DATA data = {pixels.data(), 64 * 4, 0};
	ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> view;
	if (SUCCEEDED(device->CreateTexture2D(&td, &data, &texture)))
		device->CreateShaderResourceView(texture.Get(), nullptr, &view);
	return view;
}

// The generator's frame halfway between a and b (64 by 64), read back; empty when it could not be made.
std::vector<uint8_t> MadeFrame(FrameGenerator &generator, ID3D11Device *device, ID3D11DeviceContext *context,
			       ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b)
{
	std::string error;
	if (!a || !b || !generator.resize(64, 64, &error) || !generator.makeFrame(a, b, 1, 0.5f) || !generator.outputTexture())
		return {};
	D3D11_TEXTURE2D_DESC td = {};
	generator.outputTexture()->GetDesc(&td);
	td.BindFlags = 0;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(device->CreateTexture2D(&td, nullptr, &staging)))
		return {};
	context->CopyResource(staging.Get(), generator.outputTexture());
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return {};
	std::vector<uint8_t> bytes((size_t)td.Width * td.Height * 4);
	for (UINT y = 0; y < td.Height; ++y)
		std::memcpy(bytes.data() + (size_t)y * td.Width * 4, static_cast<const uint8_t *>(mapped.pData) + (size_t)mapped.RowPitch * y,
			    (size_t)td.Width * 4);
	context->Unmap(staging.Get(), 0);
	return bytes;
}

// The frame generator and the cache (plan 11), on a device of its own and a folder of its own for each part: its 14 kernels
// compiled and saved; built again from the cache quickly and making the same frame; a release during a running compile
// that does not wait, while that compile still saves; warming. The cache folder is switched only while the shared compile
// worker is idle, so that no build saves into a folder another part counts.
void CheckGeneratorCache()
{
	const char *const kCold = "with an empty cache the generator's 14 kernels are compiled and saved";
	const char *const kWarmRestart = "after a release the generator is built again from the cache in under 500 ms";
	const char *const kSameFrame = "a generator built from the cache makes the same frame as one compiled";
	const char *const kAbandon = "a release during a running compile returns in under 100 ms";
	const char *const kAbandonSaved = "the abandoned compile still saved its 14 entries";
	const char *const kWarmed = "after warming, the generator is built in under 500 ms";
	const char *const kOff = "with the cache off, starts and releases during a compile do not queue whole compiles behind each other";
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
				     D3D11_SDK_VERSION, &device, nullptr, &context))) {
		Line("generator and the cache: D3D11CreateDevice failed");
		for (const char *what : {kCold, kWarmRestart, kSameFrame, kAbandon, kAbandonSaved, kWarmed, kOff})
			Check(false, what);
		return;
	}
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(device.As(&multithread)))
		multithread->SetMultithreadProtected(TRUE);
	const ComPtr<ID3D11ShaderResourceView> a = BarTexture(device.Get(), 0, 32); // the left half white
	const ComPtr<ID3D11ShaderResourceView> b = BarTexture(device.Get(), 4, 36); // the same, 4 pixels to the right
	FrameGenerator generator; // after the device: released before it
	char line[500];
	std::error_code ec;

	// Cold: an empty folder; the frame of the compiled generator is kept.
	const bool idle_before_cold = GeneratorWarmIdleForCheck(30000);
	const std::wstring cold_folder = FreshFolder(L"yavcu-selftest-cache-generator-");
	SetShaderCacheFolder(cold_folder);
	double cold_ms = 0.0;
	const bool cold_built = StartAndWait(generator, device.Get(), context.Get(), &cold_ms);
	const size_t cold_entries = ShaderCacheEntriesForCheck();
	unsigned long long cold_bytes = 0;
	for (const auto &f : std::filesystem::directory_iterator(cold_folder, ec))
		if (f.is_regular_file(ec))
			cold_bytes += f.file_size(ec);
	std::snprintf(line, sizeof(line),
		      "generator, empty cache: %s in %.0f ms, %zu entries saved, %llu bytes in the folder; the shared worker idle before "
		      "it (judged here): %s%s%s",
		      cold_built ? "built" : "not built", cold_ms, cold_entries, cold_bytes, idle_before_cold ? "yes" : "no",
		      generator.error().empty() ? "" : "; ", generator.error().c_str());
	Line(line);
	Check(idle_before_cold && cold_built && cold_entries == 14, kCold);
	const std::vector<uint8_t> compiled_frame = MadeFrame(generator, device.Get(), context.Get(), a.Get(), b.Get());

	// Warm restart: the same folder, now full.
	generator.release();
	double warm_ms = 0.0;
	const bool warm_built = StartAndWait(generator, device.Get(), context.Get(), &warm_ms);
	std::snprintf(line, sizeof(line), "generator after a release, from the cache: %s in %.1f ms", warm_built ? "built" : "not built",
		      warm_ms);
	Line(line);
	Check(warm_built && warm_ms < 500.0, kWarmRestart);

	// The same frame from the cache's bytecode as from the compiled one.
	const std::vector<uint8_t> cached_frame = MadeFrame(generator, device.Get(), context.Get(), a.Get(), b.Get());
	size_t differ = 0;
	for (size_t i = 0; i < compiled_frame.size() && i < cached_frame.size(); ++i)
		differ += compiled_frame[i] != cached_frame[i] ? 1 : 0;
	std::snprintf(line, sizeof(line), "generator frame (64x64, t 0.5): compiled %zu bytes, from the cache %zu bytes, %zu bytes differ",
		      compiled_frame.size(), cached_frame.size(), differ);
	Line(line);
	Check(!compiled_frame.empty() && compiled_frame.size() == cached_frame.size() && differ == 0, kSameFrame);

	// Abandon: a fresh empty folder; the release comes while the cold compile runs.
	const bool idle_before_abandon = GeneratorWarmIdleForCheck(30000);
	const std::wstring abandon_folder = FreshFolder(L"yavcu-selftest-cache-abandon-");
	SetShaderCacheFolder(abandon_folder);
	generator.release();
	generator.start(device.Get(), context.Get());
	Sleep(300);
	const bool was_compiling = !generator.shadersReady() && generator.error().empty();
	const double release_from = NowMs();
	generator.release();
	const double release_ms = NowMs() - release_from;
	const bool idle = GeneratorWarmIdleForCheck(30000);
	const size_t abandon_entries = ShaderCacheEntriesForCheck();
	std::snprintf(line, sizeof(line),
		      "generator released 300 ms into a cold compile (%s): returned in %.2f ms; the compile then %s, %zu entries saved; "
		      "the shared worker idle before it (judged here): %s",
		      was_compiling ? "still compiling" : "no longer compiling", release_ms, idle ? "ended" : "did not end within 30 s",
		      abandon_entries, idle_before_abandon ? "yes" : "no");
	Line(line);
	Check(was_compiling && release_ms < 100.0, kAbandon);
	Check(idle_before_abandon && idle && abandon_entries == 14, kAbandonSaved);

	// Warming: a fresh empty folder, warmed, then a start.
	const std::wstring warm_folder = FreshFolder(L"yavcu-selftest-cache-warming-");
	SetShaderCacheFolder(warm_folder);
	const double warming_from = NowMs();
	WarmGeneratorShaders();
	const bool warmed = GeneratorWarmIdleForCheck(30000);
	const double warming_ms = NowMs() - warming_from;
	const size_t warmed_entries = ShaderCacheEntriesForCheck();
	double after_warming_ms = 0.0;
	const bool after_warming_built = StartAndWait(generator, device.Get(), context.Get(), &after_warming_ms);
	generator.release();
	const bool idle_at_end = GeneratorWarmIdleForCheck(30000); // before the caller gives the folder back
	std::snprintf(line, sizeof(line),
		      "generator warming on an empty cache: %s in %.0f ms, %zu entries; then %s in %.1f ms; the shared worker idle "
		      "after its release (judged here): %s",
		      warmed ? "ended" : "did not end", warming_ms, warmed_entries, after_warming_built ? "built" : "not built",
		      after_warming_ms, idle_at_end ? "yes" : "no");
	Line(line);
	Check(warmed && after_warming_built && after_warming_ms < 500.0 && idle_at_end, kWarmed);

	// Cache off: a build the generator let go of stops at its next kernel (nothing would be saved), so starts and releases
	// during a compile do not queue whole compiles behind each other.
	SetShaderCacheFolder(std::wstring());
	generator.start(device.Get(), context.Get());
	Sleep(300);
	generator.release();
	generator.start(device.Get(), context.Get());
	Sleep(300);
	generator.release();
	double off_ms = 0.0;
	const bool off_built = StartAndWait(generator, device.Get(), context.Get(), &off_ms); // the third start
	generator.release();
	const bool idle_off = GeneratorWarmIdleForCheck(30000); // before the folder is given back
	std::snprintf(line, sizeof(line),
		      "generator with the cache off, started and released twice 300 ms into a compile, then started: %s in %.0f ms; "
		      "the cold build measured earlier took %.0f ms, limit 1.6 times that; the shared worker idle after it (judged "
		      "here): %s",
		      off_built ? "built" : "not built", off_ms, cold_ms, idle_off ? "yes" : "no");
	Line(line);
	Check(off_built && idle_off && off_ms < 1.6 * cold_ms, kOff);
	SetShaderCacheFolder(warm_folder);

	for (const std::wstring &folder : {cold_folder, abandon_folder, warm_folder})
		std::filesystem::remove_all(folder, ec);
}

// A compile worker that ends during a job of several steps waits only for the step that runs (the program's end, plan 11:
// the generator's build and warming ask stopping() between kernels), and a job still queued then never starts. On a
// worker of its own, not the shared one.
void CheckWorkerStop()
{
	auto worker = std::make_unique<CompileAhead>();
	CompileAhead *const w = worker.get();
	std::atomic<bool> started{false}, queued_ran{false};
	std::atomic<int> steps{0};
	worker->submit(1, [w, &started, &steps] {
		started = true;
		for (int i = 0; i < 14; ++i) {
			if (w->stopping())
				return;
			Sleep(15);
			++steps;
		}
	});
	worker->submit(2, [&queued_ran] { queued_ran = true; });
	const double wait_from = NowMs();
	while (!started && NowMs() - wait_from < 5000.0)
		Sleep(1);
	Sleep(120);
	const double from = NowMs();
	worker.reset();
	const double end_ms = NowMs() - from;
	char line[300];
	std::snprintf(line, sizeof(line),
		      "compile worker ended 120 ms into a job of 14 steps of 15 ms: %s; its end took %.1f ms, %d of 14 steps done, "
		      "the queued job %s",
		      started ? "the job had started" : "the job had not started", end_ms, steps.load(),
		      queued_ran ? "ran" : "did not start");
	Line(line);
	Check(started && end_ms < 100.0 && steps < 14 && !queued_ran,
	      "a compile worker that ends during a job waits only for the step that runs, and a queued job does not start");
}
} // namespace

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
	// A damaged entry: one byte of its bytecode changed. It is compiled again and replaced. The folder is read with an error code
	// (bug sweep 5's D16): a folder that could not be made would throw, ending the self-test with no RESULT line and the run's
	// cache folder not given back; the lines above and below fail instead.
	std::error_code list_ec;
	for (std::filesystem::directory_iterator it(folder, list_ec), end; !list_ec && it != end; it.increment(list_ec)) {
		std::fstream file(it->path(), std::ios::in | std::ios::out | std::ios::binary);
		file.seekp(45);
		file.put('\x5a');
	}
	const ShaderCacheCounts c3 = ShaderCacheCountsForCheck();
	const bool third_ok = CompileShader(kProbe, "cs", "cs_5_0", nullptr, nullptr, "probe", &third, &error);
	const ShaderCacheCounts c4 = ShaderCacheCountsForCheck();
	Check(third_ok && c4.bad - c3.bad == 1 && c4.saved - c3.saved == 1 && third->GetBufferSize() == first->GetBufferSize() &&
		      std::memcmp(third->GetBufferPointer(), first->GetBufferPointer(), first->GetBufferSize()) == 0,
	      "a damaged entry is not used: the shader is compiled again and the entry replaced");
	CheckGeneratorCache(); // on folders of its own
	CheckWorkerStop();
	SetShaderCacheFolder(kept);
	std::filesystem::remove_all(folder, ec);
}

} // namespace yavcu
