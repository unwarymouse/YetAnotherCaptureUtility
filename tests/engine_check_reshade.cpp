// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's ReShade sections (plan 24, engine_check_reshade.h). The runtime runs on a Direct3D 11 device of the check's
// own (no window), on the program's own test effects in tests/reshade, copied to a temporary folder.
#include "engine_check_reshade.h"
#include "engine_check_common.h"
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <QColor>
#include <QImage>
#include <QString>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <vector>
#include "reshade/effect_compiler.h"
#include "reshade/effect_runtime.h"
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
	if (!yavcu::CompileEntryPoints(e->compiled, shaders, &e->code, &e->error))
		return false;
	if (!e->runtime.create(d->device.Get(), e->compiled, e->code, std::string(), kWidth, kHeight, yavcu::TexturesFolderOf(shaders),
			       &e->error))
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
