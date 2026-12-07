// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's ReShade sections (plan 24, engine_check_reshade.h). The runtime runs on a Direct3D 11 device of the check's
// own (no window), and the filter on the engine's test pattern, on the program's own test effects in tests/reshade, copied to a
// temporary folder.
#include "engine_check_reshade.h"
#include "engine_check_common.h"
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <QColor>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <thread>
#include <vector>
#include "core/filter_rules.h"
#include "engine/engine.h"
#include "engine/filter_chain.h"
#include "engine/frame_tap.h"
#include "reshade/effect_compiler.h"
#include "reshade/effect_runtime.h"
#include "reshade/reshade_filter.h"
#include "reshade/effect_settings.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t kWidth = 64;
constexpr uint32_t kHeight = 32;

// A path from UTF-8 text.
std::filesystem::path Utf8Path(const std::string &text)
{
	return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

bool Near(int value, int expected, int within)
{
	return std::abs(value - expected) <= within;
}

double MsSince(std::chrono::steady_clock::time_point start)
{
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

struct Device {
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<ID3D11Texture2D> input, output, staging;
};

bool MakeDevice(Device *d)
{
	const D3D_FEATURE_LEVEL level_11_0 = D3D_FEATURE_LEVEL_11_0;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level_11_0, 1, D3D11_SDK_VERSION, &d->device, nullptr,
				     &d->context)))
		return false;
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = kWidth;
	desc.Height = kHeight;
	desc.MipLevels = desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	// The test pattern's colour.
	std::vector<uint8_t> pixels((size_t)kWidth * kHeight * 4);
	for (size_t i = 0; i < pixels.size(); i += 4) {
		pixels[i] = 192;
		pixels[i + 1] = 128;
		pixels[i + 2] = 64;
		pixels[i + 3] = 255;
	}
	const D3D11_SUBRESOURCE_DATA initial = {pixels.data(), kWidth * 4, 0};
	if (FAILED(d->device->CreateTexture2D(&desc, &initial, &d->input)) || FAILED(d->device->CreateTexture2D(&desc, nullptr, &d->output)))
		return false;
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	return SUCCEEDED(d->device->CreateTexture2D(&desc, nullptr, &d->staging));
}

bool ReadPixel(Device *d, uint8_t out[4])
{
	d->context->CopyResource(d->staging.Get(), d->output.Get());
	D3D11_MAPPED_SUBRESOURCE mapped = {};
	if (FAILED(d->context->Map(d->staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	const uint8_t *p = (const uint8_t *)mapped.pData + 8 * mapped.RowPitch + 8 * 4;
	for (int i = 0; i < 4; ++i)
		out[i] = p[i];
	d->context->Unmap(d->staging.Get(), 0);
	return true;
}

// One test effect from the work folder's Shaders, compiled and made on the device.
struct Effect {
	yavcu::CompiledEffect compiled;
	yavcu::EffectBytecode code;
	yavcu::EffectRuntime runtime;
	std::string error;
	bool ok = false;
};

bool Make(Device *d, const std::filesystem::path &shaders, const std::string &file, const yavcu::SettingValues &values, Effect *e)
{
	yavcu::EffectSource source;
	source.file = shaders / file;
	source.shaders_folder = shaders;
	source.width = kWidth;
	source.height = kHeight;
	e->compiled = yavcu::CompileEffect(source);
	e->ok = false;
	if (!e->compiled.ok) {
		e->error = e->compiled.first_error;
		return false;
	}
	if (!yavcu::CompileEntryPoints(e->compiled, shaders, &e->code, &e->error) ||
	    !yavcu::PrepareEffectData(e->compiled, yavcu::TexturesFolderOf(shaders), &e->code, &e->error))
		return false;
	if (!e->runtime.create(d->device.Get(), e->compiled, e->code, std::string(), kWidth, kHeight, &e->error))
		return false;
	e->runtime.setUniforms(yavcu::UniformBytes(e->compiled.module, file, values));
	e->ok = true;
	return true;
}

bool Render(Device *d, const std::string &file, Effect *e, uint32_t frame_count, uint8_t out[4])
{
	out[0] = out[1] = out[2] = out[3] = 0;
	bool ok = e->ok;
	if (ok) {
		yavcu::FrameValues frame;
		frame.frame_count = frame_count;
		frame.timer_ms = 16.0 * frame_count;
		frame.frame_time_ms = 16.0;
		ok = e->runtime.render(d->context.Get(), d->input.Get(), d->output.Get(), frame) && ReadPixel(d, out);
		if (!ok)
			e->error = "the render failed";
	}
	std::string what = ok ? "compiled, " + e->runtime.techniqueName() + ", " + std::to_string(e->runtime.passCount()) + " passes"
			      : e->error;
	std::printf("  %s: %s, (8,8) R=%d G=%d B=%d A=%d\n", file.c_str(), what.c_str(), out[0], out[1], out[2], out[3]);
	return ok;
}

bool Run(Device *d, const std::filesystem::path &shaders, const std::string &file, const yavcu::SettingValues &values,
	 uint32_t frame_count, uint8_t out[4])
{
	Effect e;
	Make(d, shaders, file, values, &e);
	return Render(d, file, &e, frame_count, out);
}

bool IsColour(const uint8_t c[4], int r, int g, int b, int within)
{
	return Near(c[0], r, within) && Near(c[1], g, within) && Near(c[2], b, within);
}

} // namespace

bool CopyTestShaders(const std::string &to)
{
	const std::filesystem::path from = Utf8Path(YAVCU_RESHADE_TESTS);
	const std::filesystem::path target = Utf8Path(to) / "Shaders";
	std::error_code ec;
	std::filesystem::create_directories(target, ec);
	bool all = !ec;
	int files = 0;
	std::filesystem::recursive_directory_iterator it(from, ec);
	if (ec)
		return false;
	for (const std::filesystem::recursive_directory_iterator end; it != end; it.increment(ec)) {
		if (ec)
			return false;
		const std::filesystem::path relative = it->path().lexically_relative(from);
		std::error_code copy_ec;
		if (it->is_directory(copy_ec)) {
			std::filesystem::create_directories(target / relative, copy_ec);
		} else {
			std::filesystem::copy_file(it->path(), target / relative, std::filesystem::copy_options::overwrite_existing, copy_ec);
			++files;
		}
		if (copy_ec)
			all = false;
	}
	return all && files > 0;
}

bool WriteTintTexture(const std::string &folder)
{
	const std::filesystem::path textures = Utf8Path(folder) / "Textures";
	std::error_code ec;
	std::filesystem::create_directories(textures, ec);
	if (ec)
		return false;
	QImage image(4, 4, QImage::Format_RGBA8888);
	image.fill(QColor(0, 128, 255, 255));
	return image.save(QString::fromStdWString((textures / "yavcu_check_tint.png").wstring()), "PNG");
}

void CheckReshadeRuntime(const std::string &temp)
{
	std::printf("reshade runtime (plan 24)\n");
	const auto section_start = std::chrono::steady_clock::now();
	const std::filesystem::path work = Utf8Path(temp) / "yavcu-engine-check-reshade";
	std::error_code ec;
	std::filesystem::remove_all(work, ec);
	const std::filesystem::path shaders = work / "Shaders";
	const std::u8string work_u8 = work.u8string();
	const std::string work_text(work_u8.begin(), work_u8.end());
	Check(CopyTestShaders(work_text) && WriteTintTexture(work_text),
	      "the check's shaders and its texture are written to a temporary folder");

	Device d;
	const bool device_ok = MakeDevice(&d);
	Check(device_ok, "the check makes its own Direct3D 11 device (feature level 11.0) and its textures");
	if (device_ok) {
		uint8_t c[4];
		Run(&d, shaders, "YavcuCheck.fx", {}, 1, c);
		Check(IsColour(c, 96, 128, 160, 2) && c[3] == 255,
		      "the runtime runs two passes through a half-size render target with a texture from the textures folder (Strength 0.5: "
		      "halfway to the texture's colour)");
		Run(&d, shaders, "YavcuCheck.fx", {{"YavcuCheck.fx|Strength", 1.0}}, 1, c);
		Check(IsColour(c, 0, 128, 255, 2), "a uniform's value from the settings reaches the passes");
		Run(&d, shaders, "YavcuCompute.fx", {}, 1, c);
		Check(IsColour(c, 64, 128, 191, 2), "a compute pass writes a storage texture that a pixel pass then reads");
		Run(&d, shaders, "YavcuStates.fx", {}, 1, c);
		Check(IsColour(c, 255, 192, 128, 2),
		      "a cleared render target, its generated mip level and additive blending give the expected sum");
		{
			Effect frames;
			Make(&d, shaders, "YavcuFrames.fx", {}, &frames);
			uint8_t first[4], second[4];
			const bool rendered = Render(&d, "YavcuFrames.fx", &frames, 1, first) && Render(&d, "YavcuFrames.fx", &frames, 2, second);
			Check(rendered && first[0] == 1 && second[0] == 2, "the framecount uniform is written each frame");
		}
		{
			std::filesystem::remove(work / "Textures" / "yavcu_check_tint.png", ec);
			Effect missing;
			Make(&d, shaders, "YavcuCheck.fx", {}, &missing);
			std::printf("  YavcuCheck.fx without its texture: %s\n", missing.ok ? "made" : missing.error.c_str());
			Check(!missing.ok && missing.error.find("yavcu_check_tint.png") != std::string::npos &&
				      missing.error.find("was not found") != std::string::npos,
			      "a missing source= texture is an error that names the file");
		}
		{
			// Written here, not in tests/reshade, and removed at once: the compile of every test effect below is not for it.
			const std::filesystem::path huge_file = shaders / "YavcuHuge.fx";
			{
				std::ofstream fx(huge_file, std::ios::binary);
				fx << "#include \"YavcuCommon.fxh\"\n"
				      "texture YavcuHugeTex { Width = 100000; Height = 100000; Format = RGBA8; };\n"
				      "sampler YavcuHuge { Texture = YavcuHugeTex; };\n"
				      "float4 HugePS(float4 position : SV_Position, float2 texcoord : TEXCOORD) : SV_Target\n"
				      "{\n\treturn tex2D(YavcuHuge, texcoord);\n}\n"
				      "technique YavcuHuge { pass { VertexShader = YavcuFullscreenVS; PixelShader = HugePS; } }\n";
			}
			Effect huge;
			Make(&d, shaders, "YavcuHuge.fx", {}, &huge);
			std::filesystem::remove(huge_file, ec);
			std::printf("  YavcuHuge.fx: %s\n", huge.ok ? "made" : huge.error.c_str());
			Check(!huge.ok && huge.error.find("YavcuHugeTex") != std::string::npos && huge.error.find("16384") != std::string::npos,
			      "a texture larger than Direct3D 11 allows is an error that names it, before anything is allocated");
		}
	}

	// D3DCompile of every test effect but the broken one (no device): the time is printed, not judged.
	{
		bool all = true;
		int count = 0;
		double compile_ms = 0;
		for (const std::string &file : yavcu::EffectFiles(shaders)) {
			if (file == "YavcuBroken.fx")
				continue;
			yavcu::EffectSource source;
			source.file = shaders / Utf8Path(file);
			source.shaders_folder = shaders;
			source.width = kWidth;
			source.height = kHeight;
			const yavcu::CompiledEffect compiled = yavcu::CompileEffect(source);
			yavcu::EffectBytecode code;
			std::string error = compiled.first_error;
			const auto start = std::chrono::steady_clock::now();
			const bool ok = compiled.ok && yavcu::CompileEntryPoints(compiled, shaders, &code, &error);
			compile_ms += MsSince(start);
			if (!ok) {
				std::printf("  %s: %s\n", file.c_str(), error.c_str());
				all = false;
			}
			++count;
		}
		std::printf("  D3DCompile of %d test effects: %.1f ms\n", count, compile_ms);
		Check(all && count > 0, "every test effect but YavcuBroken.fx compiles to bytecode with D3DCompile");
	}
	std::filesystem::remove_all(work, ec);
	std::printf("reshade runtime (plan 24): %.1f s\n", MsSince(section_start) / 1000.0);
}

namespace {

bool StartsWith(const std::string &text, const std::string &start)
{
	return text.compare(0, start.size(), start) == 0;
}

// BGRA within `within` of B, G, R.
bool IsBgr(const uint8_t c[4], int b, int g, int r, int within)
{
	return Near(c[0], b, within) && Near(c[1], g, within) && Near(c[2], r, within);
}

bool SameBgr(const uint8_t a[4], const uint8_t b[4], int within)
{
	return IsBgr(a, b[0], b[1], b[2], within);
}

// The same JSON object: the same keys and values in any order (a saved file writes its keys sorted).
bool SameJson(const std::string &a, const std::string &b)
{
	const QJsonDocument x = QJsonDocument::fromJson(QByteArray::fromStdString(a));
	const QJsonDocument y = QJsonDocument::fromJson(QByteArray::fromStdString(b));
	return x.isObject() && y.isObject() && x.object() == y.object();
}

std::string ReadFileText(const std::filesystem::path &path)
{
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

} // namespace

void CheckReshadeFilter(yavcu::Engine &engine, yavcu::FrameTap &tap, const std::string &temp)
{
	using yavcu::FilterKind;
	std::printf("reshade filter (plan 24)\n");
	const auto section_start = std::chrono::steady_clock::now();
	WaitFor([&] {
		uint32_t w = 0, h = 0;
		return engine.sourceSize(&w, &h) && w == 640 && h == 360;
	}, 3000);
	const std::filesystem::path work = Utf8Path(temp) / "yavcu-engine-check-reshade-filter";
	std::error_code ec;
	std::filesystem::remove_all(work, ec);
	const std::u8string work_u8 = work.u8string();
	const std::string work_text(work_u8.begin(), work_u8.end());
	const std::string shaders = work_text + "\\Shaders";
	Check(CopyTestShaders(work_text) && WriteTintTexture(work_text),
	      "the filter check's shaders and its texture are written to a temporary folder");

	auto drain = [&] {
		yavcu::FrameMessage m;
		while (tap.pop(&m)) {
		}
	};
	// The pixel (8, 8) of the newest frame (BGRA), after 300 ms of taking the published frames (as plan 15's block).
	auto pixel = [&](uint8_t out[4]) {
		WaitFor([&] { drain(); return false; }, 300);
		return engine.canvasPixelForCheck(8, 8, out);
	};
	uint64_t id = 0;
	auto status = [&] { return yavcu::ReshadeFilterStatus(engine.filterSource(id)); };
	auto print_pixel = [](const char *what, const uint8_t c[4]) {
		std::printf("  %s: (8,8) B=%d G=%d R=%d\n", what, c[0], c[1], c[2]);
	};

	// 1. The type.
	{
		bool listed = false;
		for (const yavcu::FilterType &t : engine.filterTypes(FilterKind::Video))
			listed = listed || t.id == yavcu::kReshadeFilterId;
		Check(engine.hasSourceType("yavcu_reshade_filter") && yavcu::FilterChain::typeName("yavcu_reshade_filter") == "ReShade effect" &&
			      listed,
		      "the ReShade effect filter type is registered and listed among the video filter types");
	}

	// 2. No effect.
	uint8_t plain[4] = {}, none[4] = {};
	const bool read_plain = pixel(plain);
	id = engine.addFilter(FilterKind::Video, "yavcu_reshade_filter");
	const bool no_effect = id && WaitFor([&] { drain(); return status() == "No effect chosen"; }, 2000);
	const bool read_none = pixel(none);
	print_pixel("without a filter", plain);
	print_pixel("without an effect", none);
	Check(read_plain && no_effect && read_none && SameBgr(none, plain, 3),
	      "a ReShade filter without an effect passes the picture through unchanged");

	// 3. YavcuCheck.fx at its default Strength.
	uint8_t mixed[4] = {};
	const auto compile_start = std::chrono::steady_clock::now();
	engine.changeFilterSettings(id, "{\"shaders_folder\": \"" + JsonText(shaders) + "\", \"effect\": \"YavcuCheck.fx\"}");
	bool compiled = WaitFor([&] { drain(); return StartsWith(status(), "Compiled:"); }, 10000);
	std::printf("  status after %.0f ms: %s\n", MsSince(compile_start), status().c_str());
	compiled = compiled && status() == "Compiled: YavcuCheck, 2 passes";
	const bool read_mixed = pixel(mixed);
	print_pixel("YavcuCheck.fx, Strength 0.5", mixed);
	Check(compiled && read_mixed && IsBgr(mixed, 160, 128, 96, 3),
	      "with YavcuCheck.fx at its default Strength the picture is mixed halfway with the texture's colour");

	// 4. A setting without a recompile.
	uint8_t full[4] = {};
	const uint64_t compiles_before = yavcu::ReshadeFilterCompilesForCheck(engine.filterSource(id));
	engine.changeFilterSettings(id, "{\"YavcuCheck.fx|Strength\": 1.0}");
	const bool read_full = pixel(full);
	const uint64_t compiles_after = yavcu::ReshadeFilterCompilesForCheck(engine.filterSource(id));
	print_pixel("Strength 1.0", full);
	std::printf("  compiles: %llu before, %llu after\n", (unsigned long long)compiles_before, (unsigned long long)compiles_after);
	Check(read_full && IsBgr(full, 255, 128, 0, 3) && compiles_before > 0 && compiles_after == compiles_before,
	      "a changed setting takes effect at the next frame, without a recompile");

	// 4b. A recompile whose result is the same leaves an open panel alone: a definition the effect does not use (twice, there and
	// back) recompiles it, and a panel built before is not asked to build itself again.
	{
		const std::string built = yavcu::ReshadeFilterPanelStatusForCheck(engine.filterSource(id));
		const uint64_t rebuilds = yavcu::ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id));
		const uint64_t results = yavcu::ReshadeFilterResultsForCheck(engine.filterSource(id));
		engine.changeFilterSettings(id, "{\"definitions\": \"YAVCU_UNUSED=1\"}");
		WaitFor([&] { drain(); return false; }, 1500);
		const uint64_t results_unused = yavcu::ReshadeFilterResultsForCheck(engine.filterSource(id));
		engine.changeFilterSettings(id, "{\"definitions\": \"\"}");
		WaitFor([&] { drain(); return false; }, 1500);
		const uint64_t results_back = yavcu::ReshadeFilterResultsForCheck(engine.filterSource(id));
		const uint64_t rebuilds_after = yavcu::ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id));
		std::printf("  the panel built before: %s; compile results %llu, %llu with the unused definition, %llu without; panel rebuilds %llu before, %llu after\n",
			    built.c_str(), (unsigned long long)results, (unsigned long long)results_unused,
			    (unsigned long long)results_back, (unsigned long long)rebuilds,
			    (unsigned long long)rebuilds_after);
		Check(built == "Compiled: YavcuCheck, 2 passes" && results_unused > results && results_back > results_unused &&
			      rebuilds_after == rebuilds &&
			      status() == "Compiled: YavcuCheck, 2 passes",
		      "a recompile with the same result (and its Compiling... status) does not rebuild an open panel");
	}

	// 5. A filter after it.
	{
		uint8_t graded[4] = {};
		const uint64_t color = engine.addFilter(FilterKind::Video, "color_filter_v2");
		engine.changeFilterSettings(color, "{\"gamma\":1.0}");
		const bool read_graded = pixel(graded);
		print_pixel("with Color Correction after it", graded);
		bool differs = false;
		for (int i = 0; i < 3; ++i)
			differs = differs || std::abs((int)graded[i] - (int)full[i]) > 8;
		drain();
		int frames = 0;
		bool rising = true;
		uint64_t last_serial = 0;
		WaitFor([&] {
			yavcu::FrameMessage m;
			while (tap.pop(&m)) {
				rising = rising && (frames == 0 || m.serial > last_serial);
				last_serial = m.serial;
				++frames;
			}
			return frames >= 30;
		}, 1500);
		std::printf("  frames in order after it: %d (%s)\n", frames, rising ? "serials rising" : "serials not rising");
		Check(color && read_graded && differs && frames >= 30 && rising,
		      "libobs draws on after the ReShade filter: a filter after it still changes the picture and frames keep coming in order");
		engine.removeFilter(color);
	}

	// 6. F7.
	{
		uint8_t off[4] = {}, on[4] = {};
		engine.setFiltersOn(FilterKind::Video, false);
		const bool read_off = pixel(off);
		engine.setFiltersOn(FilterKind::Video, true);
		const bool read_on = WaitFor([&] { return pixel(on) && SameBgr(on, full, 3); }, 3000);
		print_pixel("video filters off", off);
		print_pixel("video filters on again", on);
		Check(read_off && SameBgr(off, plain, 3) && read_on, "Filters Enabled turns the ReShade filter off and on with the others");
	}

	// 7. Saved and loaded.
	{
		const std::filesystem::path file = work / "filters.json";
		const std::u8string file_u8 = file.u8string();
		const std::string file_text(file_u8.begin(), file_u8.end());
		const std::string settings_before = engine.filterSettingsJsonForCheck(id);
		const bool saved = engine.saveFilters(file_text);
		const std::string text = ReadFileText(file);
		yavcu::FilterSetup setup;
		setup.file_path = file_text;
		bool kept = false;
		const bool loaded = engine.loadFilters(setup, &kept) == yavcu::FilterFileStatus::Loaded;
		const std::vector<yavcu::FilterRow> rows = engine.filters(FilterKind::Video);
		id = rows.size() == 1 ? rows[0].id : 0;
		const bool loaded_compiled =
			id && WaitFor([&] { drain(); return status() == "Compiled: YavcuCheck, 2 passes"; }, 10000);
		std::printf("  the loaded filter: %s\n", status().c_str());
		uint8_t again[4] = {};
		const bool read_again = pixel(again);
		print_pixel("the loaded filter", again);
		const std::string settings_after = engine.filterSettingsJsonForCheck(id);
		std::printf("  saved %s, %s in the file, loaded %s, settings %s\n", saved ? "yes" : "no",
			    text.find("YavcuCheck.fx|Strength") != std::string::npos ? "the setting is" : "the setting is not",
			    loaded ? "yes" : "no", SameJson(settings_after, settings_before) ? "the same" : "different");
		if (!SameJson(settings_after, settings_before))
			std::printf("  before: %s\n  after: %s\n", settings_before.c_str(), settings_after.c_str());
		Check(saved && text.find("yavcu_reshade_filter") != std::string::npos &&
			      text.find("YavcuCheck.fx|Strength") != std::string::npos && loaded && loaded_compiled &&
			      SameJson(settings_after, settings_before) && read_again && SameBgr(again, full, 3),
		      "the ReShade filter is saved and loaded like any filter, its effect and settings with it");
	}

	// 8. A broken effect.
	{
		const std::string built = yavcu::ReshadeFilterPanelStatusForCheck(engine.filterSource(id)); // an open panel
		const uint64_t rebuilds = yavcu::ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id));
		engine.changeFilterSettings(id, "{\"effect\": \"YavcuBroken.fx\"}");
		const bool failed = WaitFor([&] { drain(); return StartsWith(status(), "Could not compile: YavcuBroken.fx(6, "); }, 10000);
		const std::string text = status();
		uint8_t broken[4] = {};
		const bool read_broken = pixel(broken);
		std::printf("  status: %s\n", text.c_str());
		print_pixel("YavcuBroken.fx", broken);
		Check(failed && text.find("error") != std::string::npos && read_broken && SameBgr(broken, plain, 3),
		      "a broken effect gives the Could not compile: status and leaves the picture unchanged");
		const uint64_t rebuilds_after = yavcu::ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id));
		const std::string rebuilt = yavcu::ReshadeFilterPanelStatusForCheck(engine.filterSource(id));
		std::printf("  panel rebuilds %llu before, %llu after; the panel built then: %s\n", (unsigned long long)rebuilds,
			    (unsigned long long)rebuilds_after, rebuilt.c_str());
		Check(built == "Compiled: YavcuCheck, 2 passes" && rebuilds_after == rebuilds + 1 && rebuilt == text,
		      "a result with other rows (the broken effect has no settings) rebuilds an open panel once, and the panel then "
		      "shows the new status");
	}

	// 9. Definitions.
	{
		engine.changeFilterSettings(id, "{\"effect\": \"YavcuDefines.fx\", \"definitions\": \"YAVCU_LEVEL=2\"}");
		const bool level_two = WaitFor([&] { drain(); return status() == "Compiled: LevelTwo, 1 pass"; }, 10000);
		std::printf("  status: %s\n", status().c_str());
		Check(level_two, "the filter's definitions reach the preprocessor");
	}

	// 10. The cache.
	{
		const uint64_t c = yavcu::ReshadeFilterCompilesForCheck(engine.filterSource(id));
		engine.changeFilterSettings(id, "{\"effect\": \"YavcuCheck.fx\", \"definitions\": \"\"}");
		const bool again = WaitFor([&] { drain(); return status() == "Compiled: YavcuCheck, 2 passes"; }, 10000);
		const uint64_t after = yavcu::ReshadeFilterCompilesForCheck(engine.filterSource(id));
		std::printf("  compiles: %llu before, %llu after\n", (unsigned long long)c, (unsigned long long)after);
		Check(again && after == c, "an effect compiled before in the filter's life comes from its cache");
	}

	// 10b. The crash guard (the final review's I1): the filter loaded again with plan 15's marker; a change of the effect, with
	// the worker held up by the check's delay, returns at once and leaves the marker on disk until the compile and the runtime's
	// creation are done.
	const std::filesystem::path marker = work / "filter_loading.txt";
	auto marker_there = [&] {
		std::error_code exists_ec;
		return std::filesystem::exists(marker, exists_ec);
	};
	{
		const std::filesystem::path file = work / "guard.json";
		const std::u8string file_u8 = file.u8string();
		const std::u8string marker_u8 = marker.u8string();
		const bool saved = engine.saveFilters(std::string(file_u8.begin(), file_u8.end()));
		yavcu::FilterSetup setup;
		setup.file_path = std::string(file_u8.begin(), file_u8.end());
		setup.marker_path = std::string(marker_u8.begin(), marker_u8.end());
		bool kept = false;
		const bool loaded = engine.loadFilters(setup, &kept) == yavcu::FilterFileStatus::Loaded;
		const std::vector<yavcu::FilterRow> rows = engine.filters(FilterKind::Video);
		id = rows.size() == 1 ? rows[0].id : 0;
		const bool ready = id && WaitFor([&] { drain(); return status() == "Compiled: YavcuCheck, 2 passes"; }, 10000) &&
				   WaitFor([&] { drain(); return !marker_there(); }, 6000);
		yavcu::SetReshadeCompileDelayForCheck(1500);
		const auto step_start = std::chrono::steady_clock::now();
		engine.changeFilterSettings(id, "{\"effect\": \"YavcuStates.fx\"}");
		const double step_ms = MsSince(step_start);
		WaitFor([&] { drain(); return false; }, 700);
		const bool held = marker_there() && status() == "Compiling..." && yavcu::ReshadeFilterBusy(engine.filterSource(id));
		std::string status_when_gone;
		const bool gone = WaitFor([&] {
			drain();
			if (marker_there())
				return false;
			status_when_gone = status();
			return true;
		}, 10000);
		const bool idle = !yavcu::ReshadeFilterBusy(engine.filterSource(id));
		yavcu::SetReshadeCompileDelayForCheck(0);
		uint8_t states[4] = {};
		const bool read_states = pixel(states);
		std::printf("  guarded load: saved %s, loaded %s, ready %s; the change returned after %.0f ms; after 700 ms the marker %s "
			    "(%s); the status when it went: %s\n",
			    saved ? "yes" : "no", loaded ? "yes" : "no", ready ? "yes" : "no", step_ms, held ? "was kept" : "was not kept",
			    status().c_str(), status_when_gone.c_str());
		print_pixel("YavcuStates.fx", states);
		Check(saved && loaded && ready && step_ms < 1000 && held && gone && StartsWith(status_when_gone, "Compiled:") && idle &&
			      read_states && !SameBgr(states, plain, 3),
		      "a step on a ReShade filter returns at once and keeps plan 15's crash marker until the filter's compile and its "
		      "runtime's creation are done");
	}

	// 10c. The Status while the filter is not drawn (the final review's M1): unticked, a change of its effect still compiles.
	{
		engine.setFilterEnabled(id, false);
		engine.changeFilterSettings(id, "{\"effect\": \"YavcuBroken.fx\"}");
		const bool failed = WaitFor([&] { drain(); return StartsWith(status(), "Could not compile: YavcuBroken.fx(6, "); }, 10000);
		const std::string failed_text = status();
		engine.changeFilterSettings(id, "{\"effect\": \"YavcuFrames.fx\"}");
		const bool unticked_compiled = WaitFor([&] { drain(); return StartsWith(status(), "Compiled:"); }, 10000);
		const bool cleared = WaitFor([&] { drain(); return !marker_there(); }, 6000);
		uint8_t unticked[4] = {};
		const bool read_unticked = pixel(unticked);
		std::printf("  unticked: %s, then %s; the marker %s\n", failed_text.c_str(), status().c_str(),
			    cleared ? "went" : "stayed");
		print_pixel("unticked", unticked);
		Check(failed && unticked_compiled && cleared && read_unticked && SameBgr(unticked, plain, 3),
		      "with the filter unticked (not drawn) a change of its effect still compiles: the Status reaches Could not compile: "
		      "and then Compiled:, and the picture stays unchanged");
		engine.setFilterEnabled(id, true);
	}

	// 10d. Defaults (the final review's M3, set on the window's thread: R3): the effect goes, the folder stays as a user value.
	{
		engine.resetFilterSettings(id);
		const bool none_now = WaitFor([&] { drain(); return status() == "No effect chosen"; }, 5000);
		const QJsonObject after = QJsonDocument::fromJson(QByteArray::fromStdString(engine.filterSettingsJsonForCheck(id))).object();
		const std::string folder_after = after.value(QStringLiteral("shaders_folder")).toString().toStdString();
		std::printf("  after Defaults: %s, folder %s\n", status().c_str(), folder_after.c_str());
		Check(none_now && folder_after == yavcu::ReshadeLastFolder() && !folder_after.empty() && !after.contains(QStringLiteral("effect")),
		      "Defaults clears the effect and keeps the last folder in the filter's settings (saved to filters.json)");
	}

	// 10e. A Technique change while the filter is not drawn (bug sweep 5's C1): the Status names the technique of the effect
	// chosen now, never one of the effect drawn before, and it is the drawn runtime's own Status again when the technique comes
	// back to the one drawn. YavcuSettings.fx has the techniques First ("First look", 1 pass) and Second (2 passes).
	{
		const uint64_t results = yavcu::ReshadeFilterResultsForCheck(engine.filterSource(id));
		engine.changeFilterSettings(id, "{\"effect\": \"YavcuSettings.fx\", \"technique\": \"First\"}");
		// Drawn: the filter took the compile's result and made its runtime, whose own Status this is.
		const bool drawn = WaitFor([&] {
			drain();
			return yavcu::ReshadeFilterResultsForCheck(engine.filterSource(id)) > results &&
			       !yavcu::ReshadeFilterBusy(engine.filterSource(id)) && status() == "Compiled: First look, 1 pass";
		}, 10000);
		engine.setFilterEnabled(id, false);
		WaitFor([&] { drain(); return false; }, 200);
		// There and back while not drawn.
		engine.changeFilterSettings(id, "{\"technique\": \"Second\"}");
		const bool second = WaitFor([&] { drain(); return status() == "Compiled: Second, 2 passes"; }, 3000);
		engine.changeFilterSettings(id, "{\"technique\": \"First\"}");
		WaitFor([&] { drain(); return false; }, 500);
		const std::string back = status();
		// Another effect compiled while not drawn (its result stays with the compile worker), then a technique chosen: the Status is
		// the new effect's, not a technique of YavcuSettings.fx (whose first is "First look").
		engine.changeFilterSettings(id, "{\"effect\": \"YavcuCheck.fx\"}");
		const bool other = WaitFor([&] { drain(); return status() == "Compiled: YavcuCheck, 2 passes"; }, 10000);
		engine.changeFilterSettings(id, "{\"technique\": \"YavcuCheck\"}");
		WaitFor([&] { drain(); return false; }, 500);
		const std::string other_technique = status();
		engine.setFilterEnabled(id, true);
		std::printf("  drawn with First %s; not drawn: Second %s, back on First: %s; YavcuCheck.fx %s, its technique chosen: %s\n",
			    drawn ? "yes" : "no", second ? "yes" : "no", back.c_str(), other ? "compiled" : "not compiled",
			    other_technique.c_str());
		Check(drawn && second && back == "Compiled: First look, 1 pass",
		      "with the filter not drawn, a technique changed there and back gives the drawn runtime's own Status again");
		Check(other && other_technique == "Compiled: YavcuCheck, 2 passes",
		      "with the filter not drawn, a technique chosen after another effect compiled names that effect's technique, not one "
		      "of the effect drawn before");
	}

	// 11. Removed.
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
		for (const yavcu::FilterRow &row : engine.filters(kind))
			engine.removeFilter(row.id);
	Check(engine.sourceFilterNamesForCheck() == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep"}) &&
		      engine.filters(FilterKind::Video).empty(),
	      "removing the ReShade filter leaves the program's own filters only");
	std::filesystem::remove_all(work, ec);

	// 12. The owner's folder.
	PrintOwnerShaders();
	std::printf("reshade filter (plan 24): %.1f s\n", MsSince(section_start) / 1000.0);
}

void PrintOwnerShaders()
{
	std::string folder_text = "C:\\Program Files (x86)\\Steam\\steamapps\\common\\DARK SOULS REMASTERED\\reshade-shaders\\Shaders";
	char *env = nullptr;
	size_t env_size = 0;
	if (_dupenv_s(&env, &env_size, "YAVCU_RESHADE_SHADERS") == 0 && env) {
		if (*env)
			folder_text = env;
		std::free(env);
	}
	const std::filesystem::path folder = Utf8Path(folder_text);
	std::error_code ec;
	if (!std::filesystem::is_directory(folder, ec)) {
		std::printf("owner's shaders: %s is not on this PC (printed only)\n", folder_text.c_str());
		return;
	}
	std::printf("owner's shaders (printed, not judged): %s\n", folder_text.c_str());
	const auto start = std::chrono::steady_clock::now();
	const std::vector<std::string> files = yavcu::EffectFiles(folder);
	std::vector<std::string> lines(files.size());
	std::vector<char> ok(files.size(), 0);
	std::atomic<size_t> next{0};
	auto work = [&] {
		for (size_t i = next++; i < files.size(); i = next++) {
			const auto file_start = std::chrono::steady_clock::now();
			yavcu::EffectSource source;
			source.file = folder / Utf8Path(files[i]);
			source.shaders_folder = folder;
			source.width = 1920;
			source.height = 1080;
			const yavcu::CompiledEffect compiled = yavcu::CompileEffect(source);
			std::string error = compiled.first_error;
			yavcu::EffectBytecode code;
			const bool done = compiled.ok && yavcu::CompileEntryPoints(compiled, folder, &code, &error);
			std::ostringstream line;
			line << "  " << files[i] << ": ";
			if (done) {
				line << "compiled";
				for (const reshadefx::technique &t : compiled.module.techniques) {
					std::string label = t.name;
					for (const reshadefx::annotation &a : t.annotations)
						if (a.name == "ui_label" && !a.value.string_data.empty())
							label = a.value.string_data;
					line << ", " << label << " (" << t.passes.size() << (t.passes.size() == 1 ? " pass)" : " passes)");
				}
				char ms[32];
				std::snprintf(ms, sizeof(ms), " in %.0f ms", MsSince(file_start));
				line << ms;
				ok[i] = 1;
			} else {
				line << "could not compile: " << (error.empty() ? std::string("(no message)") : error);
			}
			lines[i] = line.str();
		}
	};
	const unsigned threads = std::max(1u, std::min<unsigned>(std::thread::hardware_concurrency(), (unsigned)files.size()));
	std::vector<std::thread> pool;
	for (unsigned t = 0; t < threads; ++t)
		pool.emplace_back(work);
	for (std::thread &t : pool)
		t.join();
	size_t compiled_count = 0;
	for (size_t i = 0; i < files.size(); ++i) {
		std::printf("%s\n", lines[i].c_str());
		compiled_count += ok[i] ? 1 : 0;
	}
	std::printf("  %zu of %zu compiled in %.0f ms\n", compiled_count, files.size(), MsSince(start));
}
