// SPDX-License-Identifier: GPL-2.0-or-later
// ReShade effects (plan 24): a compiled effect run on a Direct3D 11 device (effect_runtime.h), as ReShade's own
// runtime::render_technique runs a technique. CompileEntryPoints uses no device and no global state, so a worker thread may call
// it, and so may PrepareEffectData; create and render are for the thread that owns the device's immediate context (libobs's graphics thread in the filter).
#include "reshade/effect_runtime.h"
#include "reshade/effect_compiler.h"
#include "reshade/effect_settings.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <QImage>
#include <QImageReader>
#include <QString>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <system_error>

namespace yavcu {

using Microsoft::WRL::ComPtr;

namespace {

// The runtime's last pass (plan decision 12): the back buffer into the output with alpha 1.
const char kOutputShader[] = R"(
Texture2D<float4> back_buffer : register(t0);
void vs_main(uint id : SV_VertexID, out float4 position : SV_Position)
{
	const float2 t = float2(id == 2 ? 2.0 : 0.0, id == 1 ? 2.0 : 0.0);
	position = float4(t * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float4 ps_main(float4 position : SV_Position) : SV_Target
{
	return float4(back_buffer.Load(int3(position.xy, 0)).rgb, 1.0);
}
)";

std::string Hex(HRESULT hr)
{
	char text[16];
	std::snprintf(text, sizeof(text), "0x%08lX", (unsigned long)hr);
	return text;
}

std::string Failed(const std::string &what, HRESULT hr)
{
	return what + " failed (" + Hex(hr) + ")";
}

std::string Utf8(const std::filesystem::path &path)
{
	return Utf8OfPath(path); // never throws (effect_compiler.h)
}

std::string BlobText(ID3DBlob *blob)
{
	if (!blob || blob->GetBufferSize() == 0)
		return std::string();
	return std::string((const char *)blob->GetBufferPointer(), strnlen((const char *)blob->GetBufferPointer(), blob->GetBufferSize()));
}

const reshadefx::annotation *FindAnnotation(const std::vector<reshadefx::annotation> &annotations, const char *name)
{
	for (const reshadefx::annotation &a : annotations)
		if (a.name == name)
			return &a;
	return nullptr;
}

// The bytes of one texel of a format ReShade's effects can declare (0: not one of them).
uint32_t BytesPerTexel(reshadefx::texture_format format)
{
	using F = reshadefx::texture_format;
	switch (format) {
	case F::r8:
		return 1;
	case F::r16f:
	case F::r16:
	case F::rg8:
		return 2;
	case F::r32f:
	case F::r32u:
	case F::r32i:
	case F::rg16f:
	case F::rg16:
	case F::rgba8:
	case F::rgb10a2:
	case F::rg11b10f:
		return 4;
	case F::rg32f:
	case F::rgba16f:
	case F::rgba16:
		return 8;
	case F::rgba32f:
	case F::rgba32u:
	case F::rgba32i:
		return 16;
	default:
		return 0;
	}
}

D3D11_BLEND ColourFactor(reshadefx::blend_factor factor)
{
	using B = reshadefx::blend_factor;
	switch (factor) {
	case B::zero:
		return D3D11_BLEND_ZERO;
	case B::one:
		return D3D11_BLEND_ONE;
	case B::source_color:
		return D3D11_BLEND_SRC_COLOR;
	case B::one_minus_source_color:
		return D3D11_BLEND_INV_SRC_COLOR;
	case B::dest_color:
		return D3D11_BLEND_DEST_COLOR;
	case B::one_minus_dest_color:
		return D3D11_BLEND_INV_DEST_COLOR;
	case B::source_alpha:
		return D3D11_BLEND_SRC_ALPHA;
	case B::one_minus_source_alpha:
		return D3D11_BLEND_INV_SRC_ALPHA;
	case B::dest_alpha:
		return D3D11_BLEND_DEST_ALPHA;
	case B::one_minus_dest_alpha:
		return D3D11_BLEND_INV_DEST_ALPHA;
	}
	return D3D11_BLEND_ONE;
}

// D3D11 takes no colour factor for alpha: a colour factor becomes its alpha one.
D3D11_BLEND AlphaFactor(reshadefx::blend_factor factor)
{
	switch (const D3D11_BLEND blend = ColourFactor(factor)) {
	case D3D11_BLEND_SRC_COLOR:
		return D3D11_BLEND_SRC_ALPHA;
	case D3D11_BLEND_INV_SRC_COLOR:
		return D3D11_BLEND_INV_SRC_ALPHA;
	case D3D11_BLEND_DEST_COLOR:
		return D3D11_BLEND_DEST_ALPHA;
	case D3D11_BLEND_INV_DEST_COLOR:
		return D3D11_BLEND_INV_DEST_ALPHA;
	default:
		return blend;
	}
}

D3D11_STENCIL_OP StencilOp(reshadefx::stencil_op op)
{
	using S = reshadefx::stencil_op;
	switch (op) {
	case S::zero:
		return D3D11_STENCIL_OP_ZERO;
	case S::keep:
		return D3D11_STENCIL_OP_KEEP;
	case S::replace:
		return D3D11_STENCIL_OP_REPLACE;
	case S::increment_saturate:
		return D3D11_STENCIL_OP_INCR_SAT;
	case S::decrement_saturate:
		return D3D11_STENCIL_OP_DECR_SAT;
	case S::invert:
		return D3D11_STENCIL_OP_INVERT;
	case S::increment:
		return D3D11_STENCIL_OP_INCR;
	case S::decrement:
		return D3D11_STENCIL_OP_DECR;
	}
	return D3D11_STENCIL_OP_KEEP;
}

// A source= file: in the textures folder, else in its subfolders (sorted; plan decision 14). Empty when not found.
std::filesystem::path FindTextureFile(const std::filesystem::path &folder, const std::string &file)
{
	const std::filesystem::path name = PathFromUtf8(file); // the .fx file's text may not be UTF-8: no exception (effect_compiler.h)
	std::error_code ec;
	if (std::filesystem::is_regular_file(folder / name, ec))
		return folder / name;
	std::vector<std::filesystem::path> folders;
	std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, ec);
	for (const std::filesystem::recursive_directory_iterator end; !ec && it != end; it.increment(ec)) {
		std::error_code dir_ec;
		if (it->is_directory(dir_ec))
			folders.push_back(it->path());
	}
	std::sort(folders.begin(), folders.end(),
		  [](const std::filesystem::path &a, const std::filesystem::path &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
	for (const std::filesystem::path &sub : folders) {
		std::error_code file_ec;
		if (std::filesystem::is_regular_file(sub / name, file_ec))
			return sub / name;
	}
	return std::filesystem::path();
}

// The most vertices a pass may draw: one per texel of the largest texture Direct3D 11 allows. An effect may draw a point per pixel
// (a histogram, a scatter), so the cap is well above a full-screen triangle's 3, but a count from a typo (or a negative one, which
// the parser keeps as a huge unsigned number) would keep the graphics card busy long enough for Windows to reset it.
constexpr uint64_t kMaxVertices = (uint64_t)D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION * D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;

// What the parser accepts but Direct3D 11 does not, checked before anything is allocated: the parser takes any positive Width,
// Height and MipLevels and any VertexCount and DispatchSize, so `Width = 100000; Height = 100000;` would ask the graphics thread for
// a 40 GB buffer of zeros (and QImage::scaled for a picture it cannot make). Empty when the effect is within the limits; else the
// Status's text after "Could not compile: ". PrepareEffectData checks it on the worker, create again (it may be called alone).
std::string EffectLimitsError(const reshadefx::effect_module &module)
{
	const uint32_t max_size = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;
	const std::string size_text = std::to_string(max_size) + " x " + std::to_string(max_size);
	for (const reshadefx::texture &info : module.textures) {
		if (!info.semantic.empty()) // COLOR and DEPTH are the picture's size, not the file's
			continue;
		if (info.width == 0 || info.height == 0 || info.width > max_size || info.height > max_size)
			return info.name + ": its size (" + std::to_string(info.width) + " x " + std::to_string(info.height) +
			       ") is not between 1 x 1 and " + size_text + ", the most Direct3D 11 allows";
		if (info.levels > D3D11_REQ_MIP_LEVELS)
			return info.name + ": its MipLevels (" + std::to_string(info.levels) + ") is more than " +
			       std::to_string(D3D11_REQ_MIP_LEVELS) + ", the most Direct3D 11 allows";
	}
	for (const reshadefx::technique &tech : module.techniques)
		for (const reshadefx::pass &info : tech.passes) {
			const std::string pass_name = tech.name + ": " + (info.name.empty() ? std::string("a pass") : info.name);
			if (!info.cs_entry_point.empty()) {
				const uint32_t max_groups = D3D11_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
				if (info.viewport_width > max_groups || info.viewport_height > max_groups || info.viewport_dispatch_z > max_groups)
					return pass_name + ": its DispatchSize (" + std::to_string(info.viewport_width) + ", " +
					       std::to_string(info.viewport_height) + ", " + std::to_string(info.viewport_dispatch_z) +
					       ") is more than " + std::to_string(max_groups) + ", the most Direct3D 11 allows";
				continue;
			}
			if (info.num_vertices > kMaxVertices)
				return pass_name + ": its VertexCount (" + std::to_string(info.num_vertices) + ") is more than " +
				       std::to_string(kMaxVertices) + ", the most the program draws";
			if (info.viewport_width > max_size || info.viewport_height > max_size)
				return pass_name + ": its viewport (" + std::to_string(info.viewport_width) + " x " +
				       std::to_string(info.viewport_height) + ") is larger than " + size_text + ", the most Direct3D 11 allows";
		}
	return std::string();
}

// The output pass's bytecode, compiled once for the process (a function-local static: the first caller compiles it, any thread,
// and the others wait for it). PrepareEffectData calls it on the worker, so create on the graphics thread finds it made.
struct OutputBytecode {
	std::string vs, ps;
	std::string error; // empty when both compiled
};

const OutputBytecode &OutputShaderBytecode()
{
	static const OutputBytecode code = [] {
		OutputBytecode out;
		ComPtr<ID3DBlob> vs, ps, messages;
		HRESULT hr = D3DCompile(kOutputShader, sizeof(kOutputShader) - 1, nullptr, nullptr, nullptr, "vs_main", "vs_5_0",
					D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &vs, &messages);
		if (SUCCEEDED(hr))
			hr = D3DCompile(kOutputShader, sizeof(kOutputShader) - 1, nullptr, nullptr, nullptr, "ps_main", "ps_5_0",
					D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &ps, &messages);
		if (FAILED(hr) || !vs || !ps) {
			out.error = Failed("the program's output pass: D3DCompile", hr) + " " + BlobText(messages.Get());
			return out;
		}
		out.vs.assign((const char *)vs->GetBufferPointer(), vs->GetBufferSize());
		out.ps.assign((const char *)ps->GetBufferPointer(), ps->GetBufferSize());
		return out;
	}();
	return code;
}

// The channels of a texture format a source= picture can fill (0: none).
uint32_t SourceChannels(reshadefx::texture_format format)
{
	using F = reshadefx::texture_format;
	return format == F::rgba8 ? 4u : format == F::rg8 ? 2u : format == F::r8 ? 1u : 0u;
}

struct Texture {
	std::string name;
	reshadefx::texture_format format = reshadefx::texture_format::unknown;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t levels = 1;
	ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> srv[2]; // the linear view, the sRGB view (RGBA8 only)
	ComPtr<ID3D11RenderTargetView> rtv[2];
	std::vector<ComPtr<ID3D11UnorderedAccessView>> uav; // per mip level
	bool generate_mips = false;              // levels > 1 and D3D11_RESOURCE_MISC_GENERATE_MIPS

	ID3D11ShaderResourceView *view(bool srgb) const { return srgb && srv[1] ? srv[1].Get() : srv[0].Get(); }
	ID3D11RenderTargetView *target(bool srgb) const { return srgb && rtv[1] ? rtv[1].Get() : rtv[0].Get(); }
};

struct Pass {
	bool compute = false;
	ComPtr<ID3D11VertexShader> vs;
	ComPtr<ID3D11PixelShader> ps;
	ComPtr<ID3D11ComputeShader> cs;
	ComPtr<ID3D11BlendState> blend;
	ComPtr<ID3D11DepthStencilState> depth_stencil;
	std::vector<std::pair<UINT, ID3D11SamplerState *>> samplers;
	std::vector<std::pair<UINT, ID3D11ShaderResourceView *>> views;
	std::vector<std::pair<UINT, ID3D11UnorderedAccessView *>> uavs;
	std::vector<ID3D11RenderTargetView *> targets;
	std::vector<const Texture *> mip_textures; // written textures whose mipmaps are generated after the pass
	bool writes_back_buffer = false;
	bool clear_targets = false;
	bool stencil = false; // the pass uses the stencil buffer (stencil enabled at the picture's size)
	UINT stencil_reference = 0;
	D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
	UINT vertices = 3;
	UINT viewport_width = 0;
	UINT viewport_height = 0;
	UINT dispatch[3] = {1, 1, 1};
};

} // namespace

bool CompileEntryPoints(const CompiledEffect &effect, const std::filesystem::path &shaders_folder, EffectBytecode *out,
			std::string *error, const std::function<bool()> &keep_going)
{
	out->code.clear();
	if (!effect.ok) {
		*error = effect.first_error;
		return false;
	}
	for (const auto &[name, hlsl] : effect.hlsl) {
		if (keep_going && !keep_going()) {
			error->clear();
			out->code.clear();
			return false;
		}
		const char *profile = nullptr;
		for (const auto &entry : effect.module.entry_points)
			if (entry.first == name)
				profile = entry.second == reshadefx::shader_type::vertex    ? "vs_5_0"
					  : entry.second == reshadefx::shader_type::pixel   ? "ps_5_0"
					  : entry.second == reshadefx::shader_type::compute ? "cs_5_0"
											    : nullptr;
		if (!profile) {
			*error = name + ": the entry point is not a vertex, pixel or compute shader";
			out->code.clear();
			return false;
		}
		ComPtr<ID3DBlob> blob, messages;
		const HRESULT hr = D3DCompile(hlsl.data(), hlsl.size(), nullptr, nullptr, nullptr, name.c_str(), profile,
					      D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &messages);
		if (FAILED(hr) || !blob) {
			*error = FirstError(BlobText(messages.Get()), shaders_folder);
			if (error->empty())
				*error = name + ": D3DCompile failed (" + Hex(hr) + ")";
			out->code.clear();
			return false;
		}
		out->code.emplace_back(name, std::string((const char *)blob->GetBufferPointer(), blob->GetBufferSize()));
	}
	return true;
}

bool PrepareEffectData(const CompiledEffect &effect, const std::filesystem::path &textures_folder, EffectBytecode *out,
		       std::string *error, const std::function<bool()> &keep_going)
{
	out->textures.clear();
	if (const OutputBytecode &output = OutputShaderBytecode(); !output.error.empty()) {
		*error = output.error;
		return false;
	}
	if (std::string limits = EffectLimitsError(effect.module); !limits.empty()) {
		*error = std::move(limits);
		return false;
	}
	for (const reshadefx::texture &info : effect.module.textures) {
		if (keep_going && !keep_going()) {
			error->clear();
			out->textures.clear();
			return false;
		}
		const reshadefx::annotation *source = FindAnnotation(info.annotations, "source");
		// create reports the textures it cannot make (a semantic, another type, no format).
		if (!source || !info.semantic.empty() || info.type != reshadefx::texture_type::texture_2d ||
		    info.format == reshadefx::texture_format::unknown)
			continue;
		const std::string &file = source->value.string_data;
		const std::filesystem::path path = FindTextureFile(textures_folder, file);
		if (path.empty()) {
			*error = info.name + ": " + file + " was not found in " + Utf8(textures_folder);
			return false;
		}
		const uint32_t channels = SourceChannels(info.format);
		if (channels == 0) {
			*error = info.name + ": " + file + " cannot be loaded into a texture of format " + std::to_string((unsigned)info.format);
			return false;
		}
		QImageReader reader(QString::fromStdWString(path.wstring()));
		QImage image = reader.read();
		if (image.isNull()) {
			*error = info.name + ": " + file + ": " + reader.errorString().toStdString();
			return false;
		}
		image = image.convertToFormat(QImage::Format_RGBA8888);
		const uint32_t width = std::max(1u, info.width);
		const uint32_t height = std::max(1u, info.height);
		if (!image.isNull() && ((uint32_t)image.width() != width || (uint32_t)image.height() != height))
			image = image.scaled((int)width, (int)height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		// QImage gives a null picture (no exception) when it cannot allocate one; the rows below must not be read from it.
		if (image.isNull() || (uint32_t)image.width() != width || (uint32_t)image.height() != height) {
			*error = info.name + ": " + file + " could not be scaled to the texture's size (" + std::to_string(width) + " x " +
				 std::to_string(height) + ")";
			return false;
		}
		EffectTextureData data;
		data.name = info.unique_name;
		data.width = width;
		data.height = height;
		data.channels = channels;
		data.pixels.resize((size_t)width * height * channels);
		for (uint32_t y = 0; y < height; ++y) {
			const uint8_t *row = image.constScanLine((int)y);
			uint8_t *to = data.pixels.data() + (size_t)y * width * channels;
			for (uint32_t x = 0; x < width; ++x)
				std::memcpy(to + (size_t)x * channels, row + (size_t)x * 4, channels);
		}
		out->textures.push_back(std::move(data));
	}
	return true;
}

struct EffectRuntime::Impl {
	ComPtr<ID3D11Device> device;
	reshadefx::effect_module module;
	std::string technique_name;
	uint32_t width = 0;
	uint32_t height = 0;

	std::vector<Texture> textures; // the effect's own (not COLOR and DEPTH)
	Texture back_buffer;
	Texture colour; // COLOR: the copy of the back buffer the passes sample
	ComPtr<ID3D11Texture2D> depth;
	ComPtr<ID3D11ShaderResourceView> depth_srv;
	ComPtr<ID3D11Texture2D> stencil;
	ComPtr<ID3D11DepthStencilView> stencil_dsv;
	std::map<size_t, ComPtr<ID3D11SamplerState>> samplers; // by index in module.samplers
	ComPtr<ID3D11RasterizerState> rasterizer;
	ComPtr<ID3D11Buffer> uniform_buffer; // none when the effect has no uniforms
	std::vector<uint8_t> uniforms;
	std::vector<uint8_t> frame_uniforms; // the copy the special uniforms are written into
	SpecialState special;
	std::vector<Pass> passes;

	ComPtr<ID3D11VertexShader> output_vs;
	ComPtr<ID3D11PixelShader> output_ps;
	ComPtr<ID3D11Texture2D> output_texture; // the output whose view is cached (held, so its address is not reused)
	ComPtr<ID3D11RenderTargetView> output_rtv;

	bool makeTexture(Texture *t, uint32_t bind, bool storage, std::string *error);
	bool makeBackBuffer(Texture *t, std::string *error);
	bool fillSource(Texture *t, const EffectTextureData &data, ID3D11DeviceContext *context, std::string *error);
	bool makeOutputShaders(std::string *error);
	const Texture *findTexture(const std::string &unique_name, const reshadefx::texture **info) const;
	ID3D11SamplerState *sampler(size_t index, std::string *error);
};

bool EffectRuntime::Impl::makeTexture(Texture *t, uint32_t bind, bool storage, std::string *error)
{
	const bool rgba8 = t->format == reshadefx::texture_format::rgba8;
	const DXGI_FORMAT view_format = rgba8 ? DXGI_FORMAT_R8G8B8A8_UNORM : (DXGI_FORMAT)t->format;
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = t->width;
	desc.Height = t->height;
	desc.MipLevels = t->levels;
	desc.ArraySize = 1;
	desc.Format = rgba8 ? DXGI_FORMAT_R8G8B8A8_TYPELESS : view_format;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | bind;
	if (storage)
		desc.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
	if (t->levels > 1) {
		// Mipmaps are generated where the format allows it (ReShade's effects may name integer formats too).
		UINT support = 0;
		if (SUCCEEDED(device->CheckFormatSupport(view_format, &support)) && (support & D3D11_FORMAT_SUPPORT_MIP_AUTOGEN)) {
			desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
			desc.MiscFlags |= D3D11_RESOURCE_MISC_GENERATE_MIPS;
			t->generate_mips = true;
		}
	}
	// Zeros at first, as a texture an effect has not written yet.
	const uint32_t texel = BytesPerTexel(t->format);
	std::vector<uint8_t> zeros((size_t)t->width * t->height * texel);
	std::vector<D3D11_SUBRESOURCE_DATA> initial(t->levels);
	for (uint32_t level = 0; level < t->levels; ++level) {
		initial[level].pSysMem = zeros.data();
		initial[level].SysMemPitch = std::max(1u, t->width >> level) * texel;
	}
	HRESULT hr = device->CreateTexture2D(&desc, texel ? initial.data() : nullptr, &t->texture);
	if (FAILED(hr)) {
		*error = t->name + ": " + Failed("CreateTexture2D", hr);
		return false;
	}
	for (int srgb = 0; srgb < (rgba8 ? 2 : 1); ++srgb) {
		const DXGI_FORMAT format = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : view_format;
		D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Format = format;
		srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MipLevels = t->levels;
		hr = device->CreateShaderResourceView(t->texture.Get(), &srv, &t->srv[srgb]);
		if (FAILED(hr)) {
			*error = t->name + ": " + Failed("CreateShaderResourceView", hr);
			return false;
		}
		if (desc.BindFlags & D3D11_BIND_RENDER_TARGET) {
			D3D11_RENDER_TARGET_VIEW_DESC rtv = {};
			rtv.Format = format;
			rtv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
			hr = device->CreateRenderTargetView(t->texture.Get(), &rtv, &t->rtv[srgb]);
			if (FAILED(hr)) {
				*error = t->name + ": " + Failed("CreateRenderTargetView", hr);
				return false;
			}
		}
	}
	if (storage) {
		for (uint32_t level = 0; level < t->levels; ++level) {
			D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
			uav.Format = view_format;
			uav.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
			uav.Texture2D.MipSlice = level;
			ComPtr<ID3D11UnorderedAccessView> view;
			hr = device->CreateUnorderedAccessView(t->texture.Get(), &uav, &view);
			if (FAILED(hr)) {
				*error = t->name + ": " + Failed("CreateUnorderedAccessView", hr);
				return false;
			}
			t->uav.push_back(view);
		}
	}
	return true;
}

bool EffectRuntime::Impl::makeBackBuffer(Texture *t, std::string *error)
{
	t->format = reshadefx::texture_format::rgba8;
	t->width = width;
	t->height = height;
	t->levels = 1;
	return makeTexture(t, D3D11_BIND_RENDER_TARGET, false, error);
}

bool EffectRuntime::Impl::fillSource(Texture *t, const EffectTextureData &data, ID3D11DeviceContext *context, std::string *error)
{
	if (data.width != t->width || data.height != t->height || data.channels == 0 ||
	    data.pixels.size() != (size_t)data.width * data.height * data.channels) {
		*error = t->name + ": its picture was not prepared at the texture's size";
		return false;
	}
	context->UpdateSubresource(t->texture.Get(), 0, nullptr, data.pixels.data(), t->width * data.channels, 0);
	if (t->generate_mips)
		context->GenerateMips(t->srv[0].Get());
	return true;
}

bool EffectRuntime::Impl::makeOutputShaders(std::string *error)
{
	const OutputBytecode &code = OutputShaderBytecode();
	if (!code.error.empty()) {
		*error = code.error;
		return false;
	}
	HRESULT hr = device->CreateVertexShader(code.vs.data(), code.vs.size(), nullptr, &output_vs);
	if (SUCCEEDED(hr))
		hr = device->CreatePixelShader(code.ps.data(), code.ps.size(), nullptr, &output_ps);
	if (FAILED(hr)) {
		*error = Failed("the program's output pass: creating its shaders", hr);
		return false;
	}
	return true;
}

const Texture *EffectRuntime::Impl::findTexture(const std::string &unique_name, const reshadefx::texture **info) const
{
	*info = nullptr;
	for (const reshadefx::texture &t : module.textures)
		if (t.unique_name == unique_name)
			*info = &t;
	if (!*info)
		return nullptr;
	if ((*info)->semantic == "COLOR")
		return &colour;
	for (const Texture &t : textures)
		if (t.name == (*info)->unique_name)
			return &t;
	return nullptr;
}

ID3D11SamplerState *EffectRuntime::Impl::sampler(size_t index, std::string *error)
{
	if (const auto it = samplers.find(index); it != samplers.end())
		return it->second.Get();
	if (index >= module.samplers.size()) {
		*error = "the effect names a sampler it does not have";
		return nullptr;
	}
	const reshadefx::sampler &s = module.samplers[index];
	D3D11_SAMPLER_DESC desc = {};
	desc.Filter = (D3D11_FILTER)s.filter; // ReShade's values are D3D11's
	desc.AddressU = (D3D11_TEXTURE_ADDRESS_MODE)s.address_u;
	desc.AddressV = (D3D11_TEXTURE_ADDRESS_MODE)s.address_v;
	desc.AddressW = (D3D11_TEXTURE_ADDRESS_MODE)s.address_w;
	desc.MipLODBias = s.lod_bias;
	desc.MinLOD = s.min_lod;
	desc.MaxLOD = s.max_lod;
	desc.MaxAnisotropy = 16;
	desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
	ComPtr<ID3D11SamplerState> state;
	const HRESULT hr = device->CreateSamplerState(&desc, &state);
	if (FAILED(hr)) {
		*error = s.name + ": " + Failed("CreateSamplerState", hr);
		return nullptr;
	}
	samplers[index] = state;
	return state.Get();
}

EffectRuntime::EffectRuntime() : d(std::make_unique<Impl>()) {}

EffectRuntime::~EffectRuntime() = default;

bool EffectRuntime::create(ID3D11Device *device, const CompiledEffect &effect, const EffectBytecode &code, const std::string &technique,
			   uint32_t width, uint32_t height, std::string *error)
{
	// Everything of an earlier effect goes, the special uniforms' state (random, pingpong) included.
	d = std::make_unique<Impl>();
	Impl &r = *d;
	const auto fail = [&](const std::string &text) {
		*error = text;
		d = std::make_unique<Impl>();
		return false;
	};
	if (!device || width == 0 || height == 0)
		return fail("the runtime was given no device or an empty picture");
	if (!effect.ok)
		return fail(effect.first_error);
	if (std::string limits = EffectLimitsError(effect.module); !limits.empty())
		return fail(limits);
	r.device = device;
	r.module = effect.module;
	r.width = width;
	r.height = height;
	if (r.module.techniques.empty())
		return fail("the effect has no technique");
	const reshadefx::technique *tech = &r.module.techniques[0];
	for (const reshadefx::technique &t : r.module.techniques)
		if (!technique.empty() && t.name == technique) {
			tech = &t;
			break;
		}
	const reshadefx::annotation *label = FindAnnotation(tech->annotations, "ui_label");
	r.technique_name = label && !label->value.string_data.empty() ? label->value.string_data : tech->name;

	ComPtr<ID3D11DeviceContext> context;
	device->GetImmediateContext(&context);
	std::string text;
	if (!r.makeBackBuffer(&r.back_buffer, &text) || !r.makeBackBuffer(&r.colour, &text))
		return fail(text);
	r.back_buffer.name = "the back buffer";
	r.colour.name = "COLOR";

	// DEPTH: one texel of 0 (the program has no depth buffer).
	{
		const float zero = 0.0f;
		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = desc.Height = desc.MipLevels = desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R32_FLOAT;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_DEFAULT;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		const D3D11_SUBRESOURCE_DATA initial = {&zero, sizeof(zero), 0};
		HRESULT hr = device->CreateTexture2D(&desc, &initial, &r.depth);
		if (SUCCEEDED(hr))
			hr = device->CreateShaderResourceView(r.depth.Get(), nullptr, &r.depth_srv);
		if (FAILED(hr))
			return fail(Failed("DEPTH: CreateTexture2D", hr));
	}

	// The effect's textures, by unique name.
	r.textures.reserve(r.module.textures.size());
	for (const reshadefx::texture &info : r.module.textures) {
		if (info.semantic == "COLOR" || info.semantic == "DEPTH")
			continue;
		if (!info.semantic.empty())
			return fail(info.name + ": the semantic " + info.semantic + " is not one the program has");
		if (info.type != reshadefx::texture_type::texture_2d)
			return fail(info.name + ": the texture is not two-dimensional, which the program does not support");
		if (info.format == reshadefx::texture_format::unknown)
			return fail(info.name + ": the texture has no format");
		Texture t;
		t.name = info.unique_name;
		t.format = info.format;
		t.width = info.width;
		t.height = info.height;
		t.levels = std::max<uint32_t>(1u, info.levels);
		if (!r.makeTexture(&t, info.render_target ? D3D11_BIND_RENDER_TARGET : 0, info.storage_access, &text)) {
			// The error names the texture by its name in the file.
			if (text.compare(0, t.name.size(), t.name) == 0)
				text = info.name + text.substr(t.name.size());
			return fail(text);
		}
		if (FindAnnotation(info.annotations, "source")) {
			const EffectTextureData *data = nullptr;
			for (const EffectTextureData &prepared : code.textures)
				if (prepared.name == info.unique_name)
					data = &prepared;
			if (!data)
				return fail(info.name + ": its source= picture was not prepared (PrepareEffectData)");
			Texture named = t;
			named.name = info.name;
			if (!r.fillSource(&named, *data, context.Get(), &text))
				return fail(text);
		}
		r.textures.push_back(std::move(t));
	}

	// The passes of the technique.
	if (!r.makeOutputShaders(&text))
		return fail(text);
	const auto bytecode = [&](const std::string &name) -> const std::string * {
		for (const auto &entry : code.code)
			if (entry.first == name)
				return &entry.second;
		return nullptr;
	};
	bool needs_stencil = false;
	r.passes.reserve(tech->passes.size());
	for (const reshadefx::pass &info : tech->passes) {
		Pass p;
		HRESULT hr = S_OK;
		const std::string pass_name = info.name.empty() ? std::string("a pass") : info.name;
		if (!info.cs_entry_point.empty()) {
			if (device->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0)
				return fail("the effect has compute passes, which need a Direct3D 11.0 graphics card");
			const std::string *cs = bytecode(info.cs_entry_point);
			if (!cs)
				return fail(info.cs_entry_point + ": the entry point has no bytecode");
			p.compute = true;
			hr = device->CreateComputeShader(cs->data(), cs->size(), nullptr, &p.cs);
			if (FAILED(hr))
				return fail(info.cs_entry_point + ": " + Failed("CreateComputeShader", hr));
			p.dispatch[0] = std::max(1u, info.viewport_width);
			p.dispatch[1] = std::max(1u, info.viewport_height);
			p.dispatch[2] = std::max(1u, info.viewport_dispatch_z);
		} else {
			const std::string *vs = bytecode(info.vs_entry_point);
			if (!vs)
				return fail(info.vs_entry_point + ": the entry point has no bytecode");
			hr = device->CreateVertexShader(vs->data(), vs->size(), nullptr, &p.vs);
			if (FAILED(hr))
				return fail(info.vs_entry_point + ": " + Failed("CreateVertexShader", hr));
			if (!info.ps_entry_point.empty()) {
				const std::string *ps = bytecode(info.ps_entry_point);
				if (!ps)
					return fail(info.ps_entry_point + ": the entry point has no bytecode");
				hr = device->CreatePixelShader(ps->data(), ps->size(), nullptr, &p.ps);
				if (FAILED(hr))
					return fail(info.ps_entry_point + ": " + Failed("CreatePixelShader", hr));
			}
			// The targets: the back buffer, or the named textures.
			if (info.render_target_names[0].empty()) {
				p.targets.push_back(r.back_buffer.target(info.srgb_write_enable));
				p.writes_back_buffer = true;
				p.viewport_width = width;
				p.viewport_height = height;
			} else {
				for (const std::string &target_name : info.render_target_names) {
					if (target_name.empty())
						break;
					const reshadefx::texture *target_info = nullptr;
					const Texture *target = r.findTexture(target_name, &target_info);
					if (!target || !target->rtv[0])
						return fail(pass_name + ": the render target " + target_name + " is not a texture the pass can write");
					p.targets.push_back(target->target(info.srgb_write_enable));
					if (p.viewport_width == 0) {
						p.viewport_width = target->width;
						p.viewport_height = target->height;
					}
					if (info.generate_mipmaps && target->generate_mips)
						p.mip_textures.push_back(target);
				}
			}
			if (info.viewport_width != 0 && info.viewport_height != 0) {
				p.viewport_width = info.viewport_width;
				p.viewport_height = info.viewport_height;
			}
			p.clear_targets = info.clear_render_targets;
			p.topology = (D3D11_PRIMITIVE_TOPOLOGY)info.topology; // the same values
			p.vertices = info.num_vertices;
			p.stencil = info.stencil_enable && p.viewport_width == width && p.viewport_height == height;
			needs_stencil = needs_stencil || p.stencil;
			p.stencil_reference = info.stencil_reference_value;

			D3D11_BLEND_DESC blend = {};
			blend.IndependentBlendEnable = TRUE;
			for (int i = 0; i < 8; ++i) {
				D3D11_RENDER_TARGET_BLEND_DESC &t = blend.RenderTarget[i];
				t.BlendEnable = info.blend_enable[i];
				t.SrcBlend = ColourFactor(info.source_color_blend_factor[i]);
				t.DestBlend = ColourFactor(info.dest_color_blend_factor[i]);
				t.BlendOp = (D3D11_BLEND_OP)info.color_blend_op[i]; // the same values
				t.SrcBlendAlpha = AlphaFactor(info.source_alpha_blend_factor[i]);
				t.DestBlendAlpha = AlphaFactor(info.dest_alpha_blend_factor[i]);
				t.BlendOpAlpha = (D3D11_BLEND_OP)info.alpha_blend_op[i];
				t.RenderTargetWriteMask = info.render_target_write_mask[i];
			}
			hr = device->CreateBlendState(&blend, &p.blend);
			if (FAILED(hr))
				return fail(pass_name + ": " + Failed("CreateBlendState", hr));
			D3D11_DEPTH_STENCIL_DESC ds = {};
			ds.DepthEnable = FALSE;
			ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
			ds.DepthFunc = D3D11_COMPARISON_ALWAYS;
			ds.StencilEnable = info.stencil_enable;
			ds.StencilReadMask = info.stencil_read_mask;
			ds.StencilWriteMask = info.stencil_write_mask;
			ds.FrontFace.StencilFunc = (D3D11_COMPARISON_FUNC)((int)info.stencil_comparison_func + 1);
			ds.FrontFace.StencilPassOp = StencilOp(info.stencil_pass_op);
			ds.FrontFace.StencilFailOp = StencilOp(info.stencil_fail_op);
			ds.FrontFace.StencilDepthFailOp = StencilOp(info.stencil_depth_fail_op);
			ds.BackFace = ds.FrontFace;
			hr = device->CreateDepthStencilState(&ds, &p.depth_stencil);
			if (FAILED(hr))
				return fail(pass_name + ": " + Failed("CreateDepthStencilState", hr));
		}
		// Samplers, texture views and storages at their registers.
		for (const reshadefx::sampler_binding &b : info.sampler_bindings) {
			ID3D11SamplerState *state = r.sampler(b.index, &text);
			if (!state)
				return fail(text);
			p.samplers.emplace_back(b.entry_point_binding, state);
		}
		for (const reshadefx::texture_binding &b : info.texture_bindings) {
			if (b.index >= r.module.samplers.size())
				return fail(pass_name + ": the pass names a sampler the effect does not have");
			const std::string &texture_name = r.module.samplers[b.index].texture_name;
			const reshadefx::texture *texture_info = nullptr;
			const Texture *t = r.findTexture(texture_name, &texture_info);
			ID3D11ShaderResourceView *view = nullptr;
			if (texture_info && texture_info->semantic == "DEPTH")
				view = r.depth_srv.Get();
			else if (t)
				view = t->view(b.srgb);
			if (!view)
				return fail(pass_name + ": the texture " + texture_name + " is not one the effect has");
			p.views.emplace_back(b.entry_point_binding, view);
		}
		for (const reshadefx::storage_binding &b : info.storage_bindings) {
			if (b.index >= r.module.storages.size())
				return fail(pass_name + ": the pass names a storage the effect does not have");
			const reshadefx::storage &s = r.module.storages[b.index];
			const reshadefx::texture *texture_info = nullptr;
			const Texture *t = r.findTexture(s.texture_name, &texture_info);
			if (!t || s.level >= t->uav.size())
				return fail(pass_name + ": the storage " + s.name + " has no texture the pass can write");
			p.uavs.emplace_back(b.entry_point_binding, t->uav[s.level].Get());
			if (info.generate_mipmaps && t->generate_mips &&
			    std::find(p.mip_textures.begin(), p.mip_textures.end(), t) == p.mip_textures.end())
				p.mip_textures.push_back(t);
		}
		r.passes.push_back(std::move(p));
	}

	if (needs_stencil) {
		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = width;
		desc.Height = height;
		desc.MipLevels = desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_DEFAULT;
		desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		HRESULT hr = device->CreateTexture2D(&desc, nullptr, &r.stencil);
		if (SUCCEEDED(hr))
			hr = device->CreateDepthStencilView(r.stencil.Get(), nullptr, &r.stencil_dsv);
		if (FAILED(hr))
			return fail(Failed("the stencil buffer: CreateTexture2D", hr));
	}
	{
		D3D11_RASTERIZER_DESC desc = {};
		desc.FillMode = D3D11_FILL_SOLID;
		desc.CullMode = D3D11_CULL_NONE;
		desc.DepthClipEnable = TRUE;
		const HRESULT hr = device->CreateRasterizerState(&desc, &r.rasterizer);
		if (FAILED(hr))
			return fail(Failed("CreateRasterizerState", hr));
	}
	// The uniform buffer, only when the effect has uniforms (a buffer of no bytes cannot be made).
	if (r.module.total_uniform_size > 0) {
		D3D11_BUFFER_DESC desc = {};
		desc.ByteWidth = (r.module.total_uniform_size + 15) & ~15u;
		desc.Usage = D3D11_USAGE_DYNAMIC;
		desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		const HRESULT hr = device->CreateBuffer(&desc, nullptr, &r.uniform_buffer);
		if (FAILED(hr))
			return fail(Failed("the uniform buffer: CreateBuffer", hr));
		r.uniforms.assign(desc.ByteWidth, 0);
	}
	return true;
}

void EffectRuntime::setUniforms(const std::vector<uint8_t> &bytes)
{
	if (d->uniforms.empty())
		return;
	std::fill(d->uniforms.begin(), d->uniforms.end(), (uint8_t)0);
	std::memcpy(d->uniforms.data(), bytes.data(), std::min(bytes.size(), d->uniforms.size()));
}

bool EffectRuntime::render(ID3D11DeviceContext *context, ID3D11Texture2D *input, ID3D11Texture2D *output, const FrameValues &frame)
{
	Impl &r = *d;
	if (!r.device || !context || !input || !output)
		return false;
	D3D11_TEXTURE2D_DESC in_desc = {}, out_desc = {};
	input->GetDesc(&in_desc);
	output->GetDesc(&out_desc);
	if (in_desc.Width != r.width || in_desc.Height != r.height || out_desc.Width != r.width || out_desc.Height != r.height)
		return false;
	if (r.output_texture.Get() != output) {
		r.output_rtv.Reset();
		r.output_texture = output;
		D3D11_RENDER_TARGET_VIEW_DESC rtv = {};
		rtv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		rtv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
		if (FAILED(r.device->CreateRenderTargetView(output, &rtv, &r.output_rtv))) {
			r.output_texture.Reset();
			return false;
		}
	}

	// The uniforms: the settings' bytes, the special uniforms written over a copy.
	ID3D11Buffer *buffer = r.uniform_buffer.Get();
	if (buffer) {
		r.frame_uniforms = r.uniforms;
		WriteSpecialUniforms(r.module, frame, &r.special, &r.frame_uniforms);
		D3D11_MAPPED_SUBRESOURCE mapped = {};
		if (FAILED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
			return false;
		std::memcpy(mapped.pData, r.frame_uniforms.data(), std::min<size_t>(r.frame_uniforms.size(), r.uniforms.size()));
		context->Unmap(buffer, 0);
	}

	context->CopyResource(r.back_buffer.texture.Get(), input);
	context->CopyResource(r.colour.texture.Get(), input);
	ID3D11ShaderResourceView *const no_views[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT] = {};
	ID3D11UnorderedAccessView *const no_uavs[64] = {}; // D3D11.1's UAV slot count
	bool back_buffer_written = false;
	bool stencil_cleared = false;
	for (const Pass &p : r.passes) {
		// COLOR follows what the passes wrote to the back buffer.
		if (back_buffer_written) {
			context->CopyResource(r.colour.texture.Get(), r.back_buffer.texture.Get());
			back_buffer_written = false;
		}
		if (p.compute) {
			context->CSSetShader(p.cs.Get(), nullptr, 0);
			context->CSSetConstantBuffers(0, 1, &buffer);
			UINT max_view = 0, max_uav = 0;
			for (const auto &[slot, state] : p.samplers)
				context->CSSetSamplers(slot, 1, &state);
			for (const auto &[slot, view] : p.views) {
				context->CSSetShaderResources(slot, 1, &view);
				max_view = std::max(max_view, slot + 1);
			}
			for (const auto &[slot, uav] : p.uavs) {
				context->CSSetUnorderedAccessViews(slot, 1, &uav, nullptr);
				max_uav = std::max(max_uav, slot + 1);
			}
			context->Dispatch(p.dispatch[0], p.dispatch[1], p.dispatch[2]);
			if (max_view)
				context->CSSetShaderResources(0, max_view, no_views);
			if (max_uav)
				context->CSSetUnorderedAccessViews(0, max_uav, no_uavs, nullptr);
		} else {
			context->VSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, no_views);
			context->PSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, no_views);
			if (p.clear_targets) {
				const float zero[4] = {};
				for (ID3D11RenderTargetView *target : p.targets)
					context->ClearRenderTargetView(target, zero);
			}
			ID3D11DepthStencilView *dsv = nullptr;
			if (p.stencil && r.stencil_dsv) {
				dsv = r.stencil_dsv.Get();
				if (!stencil_cleared) {
					context->ClearDepthStencilView(dsv, D3D11_CLEAR_STENCIL, 1.0f, 0);
					stencil_cleared = true;
				}
			}
			context->OMSetRenderTargets((UINT)p.targets.size(), p.targets.data(), dsv);
			context->OMSetBlendState(p.blend.Get(), nullptr, 0xFFFFFFFF);
			context->OMSetDepthStencilState(p.depth_stencil.Get(), p.stencil_reference);
			context->RSSetState(r.rasterizer.Get());
			const D3D11_VIEWPORT viewport = {0.0f, 0.0f, (float)p.viewport_width, (float)p.viewport_height, 0.0f, 1.0f};
			context->RSSetViewports(1, &viewport);
			context->IASetInputLayout(nullptr);
			context->IASetPrimitiveTopology(p.topology);
			context->VSSetShader(p.vs.Get(), nullptr, 0);
			context->PSSetShader(p.ps.Get(), nullptr, 0);
			context->VSSetConstantBuffers(0, 1, &buffer);
			context->PSSetConstantBuffers(0, 1, &buffer);
			for (const auto &[slot, state] : p.samplers) {
				context->VSSetSamplers(slot, 1, &state);
				context->PSSetSamplers(slot, 1, &state);
			}
			for (const auto &[slot, view] : p.views) {
				context->VSSetShaderResources(slot, 1, &view);
				context->PSSetShaderResources(slot, 1, &view);
			}
			context->Draw(p.vertices, 0);
			context->OMSetRenderTargets(0, nullptr, nullptr);
			if (p.writes_back_buffer)
				back_buffer_written = true;
		}
		for (const Texture *t : p.mip_textures)
			context->GenerateMips(t->srv[0].Get());
	}

	// The program's output pass: the back buffer into the output, alpha 1.
	context->VSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, no_views);
	context->PSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, no_views);
	ID3D11RenderTargetView *const output_rtv = r.output_rtv.Get();
	context->OMSetRenderTargets(1, &output_rtv, nullptr);
	context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	context->OMSetDepthStencilState(nullptr, 0);
	context->RSSetState(r.rasterizer.Get());
	const D3D11_VIEWPORT viewport = {0.0f, 0.0f, (float)r.width, (float)r.height, 0.0f, 1.0f};
	context->RSSetViewports(1, &viewport);
	context->IASetInputLayout(nullptr);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->VSSetShader(r.output_vs.Get(), nullptr, 0);
	context->PSSetShader(r.output_ps.Get(), nullptr, 0);
	ID3D11ShaderResourceView *const back_view = r.back_buffer.srv[0].Get();
	context->PSSetShaderResources(0, 1, &back_view);
	context->Draw(3, 0);
	context->ClearState();
	return true;
}

ID3D11Device *EffectRuntime::device() const
{
	return d->device.Get();
}

const std::string &EffectRuntime::techniqueName() const
{
	return d->technique_name;
}

size_t EffectRuntime::passCount() const
{
	return d->passes.size();
}

} // namespace yavcu
