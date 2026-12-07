// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/amf_frc.h"
#include <memory>
#include <windows.h>
#include <d3d11.h>
#include <array>
#include <cstdio>
#pragma warning(push, 0)
#include "public/include/core/Factory.h"
#include "public/include/core/Context.h"
#include "public/include/core/Surface.h"
#include "public/include/core/Trace.h"
#include "public/include/core/Variant.h"
#include "public/include/core/Version.h"
#include "public/include/components/Component.h"
#include "public/include/components/FRC.h"
#pragma warning(pop)

namespace yavcu {
namespace {

bool Fail(std::string *error, const char *what, AMF_RESULT result)
{
	if (error) {
		char text[160];
		std::snprintf(text, sizeof(text), "%s (AMF result %d)", what, (int)result);
		*error = text;
	}
	return false;
}

double NowMs()
{
	static const LARGE_INTEGER freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f;
	}();
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

} // namespace

struct AmfFrc::Impl {
	HMODULE dll = nullptr;
	amf::AMFFactory *factory = nullptr;
	amf::AMFContextPtr context;
	amf::AMFComponentPtr component;
	// Kept so the conversion's history never refers to a surface that was released.
	std::array<amf::AMFSurfacePtr, 3> inputs;
	size_t next_input = 0;
	amf::AMFSurfacePtr between; // keeps the returned texture alive until the next call
	uint64_t frames = 0;
	double last_ms = 0.0;
};

AmfFrc::AmfFrc() : d_(std::make_unique<Impl>()) {}

AmfFrc::~AmfFrc()
{
	shutdown();
}

void AmfFrc::shutdown()
{
	d_->between = nullptr;
	for (auto &s : d_->inputs)
		s = nullptr;
	d_->next_input = 0;
	d_->frames = 0;
	if (d_->component) {
		d_->component->Terminate();
		d_->component = nullptr;
	}
	if (d_->context) {
		d_->context->Terminate();
		d_->context = nullptr;
	}
	d_->factory = nullptr;
	if (d_->dll) {
		FreeLibrary(d_->dll);
		d_->dll = nullptr;
	}
}

bool AmfFrc::running() const
{
	return d_->component != nullptr;
}

double AmfFrc::lastProcessMs() const
{
	return d_->last_ms;
}

bool AmfFrc::init(ID3D11Device *device, uint32_t width, uint32_t height, std::string *error)
{
	shutdown();
	auto fail = [this](std::string *e, const char *what, AMF_RESULT r) {
		const bool result = Fail(e, what, r);
		shutdown();
		return result;
	};
	d_->dll = LoadLibraryW(AMF_DLL_NAME);
	if (!d_->dll) {
		if (error)
			*error = "The AMD AMF runtime (amfrt64.dll) is not installed. Frame generation needs an AMD graphics driver.";
		return false;
	}
	auto init_fn = (AMFInit_Fn)GetProcAddress(d_->dll, AMF_INIT_FUNCTION_NAME);
	auto version_fn = (AMFQueryVersion_Fn)GetProcAddress(d_->dll, AMF_QUERY_VERSION_FUNCTION_NAME);
	if (!init_fn || !version_fn)
		return fail(error, "The AMD AMF runtime is damaged: AMFInit or AMFQueryVersion is missing", AMF_FAIL);
	amf_uint64 runtime = 0;
	version_fn(&runtime);
	AMF_RESULT res = init_fn(AMF_FULL_VERSION, &d_->factory);
	if (res != AMF_OK || !d_->factory)
		res = init_fn(runtime, &d_->factory); // the runtime's own version, when the headers' is newer
	if (res != AMF_OK || !d_->factory)
		return fail(error, "AMFInit failed", res);
	res = d_->factory->CreateContext(&d_->context);
	if (res != AMF_OK)
		return fail(error, "AMF could not create its context", res);
	res = d_->context->InitDX11(device);
	if (res != AMF_OK)
		return fail(error, "AMF could not use the Direct3D 11 device", res);
	res = d_->factory->CreateComponent(d_->context, AMFFRC, &d_->component);
	if (res != AMF_OK || !d_->component)
		return fail(error, "AMF could not create the frame rate conversion", res);

	struct Prop {
		const wchar_t *name;
		amf::AMFVariant value;
	};
	const Prop props[] = {
		{AMF_FRC_ENGINE_TYPE, amf::AMFVariant((amf_int64)FRC_ENGINE_DX11)},
		{AMF_FRC_MODE, amf::AMFVariant((amf_int64)FRC_x2_PRESENT)},
		{AMF_FRC_ENABLE_FALLBACK, amf::AMFVariant(false)},
		{AMF_FRC_INDICATOR, amf::AMFVariant(false)},
		{AMF_FRC_PROFILE, amf::AMFVariant((amf_int64)FRC_PROFILE_HIGH)},
		{AMF_FRC_MV_SEARCH_MODE, amf::AMFVariant((amf_int64)FRC_MV_SEARCH_NATIVE)},
		{AMF_FRC_USE_FUTURE_FRAME, amf::AMFVariant(false)},
	};
	for (const Prop &p : props) {
		res = d_->component->SetProperty(p.name, static_cast<const amf::AMFVariantStruct &>(p.value));
		if (res != AMF_OK)
			return fail(error, "AMF refused a frame rate conversion setting", res);
	}
	res = d_->component->Init(amf::AMF_SURFACE_BGRA, (amf_int32)width, (amf_int32)height);
	if (res != AMF_OK)
		return fail(error, "AMF could not start the frame rate conversion", res);
	return true;
}

bool AmfFrc::process(ID3D11Texture2D *frame, int64_t pts, int64_t duration, ID3D11Texture2D **between, std::string *error)
{
	*between = nullptr;
	if (!d_->component)
		return Fail(error, "The frame rate conversion is not running", AMF_NOT_INITIALIZED);
	const double start = NowMs();
	amf::AMFSurfacePtr input;
	AMF_RESULT res = d_->context->CreateSurfaceFromDX11Native(frame, &input, nullptr);
	if (res != AMF_OK || !input) {
		Fail(error, "AMF could not use the frame texture", res);
		shutdown();
		return false;
	}
	input->SetPts(pts);
	input->SetDuration(duration);
	d_->inputs[d_->next_input++ % d_->inputs.size()] = input;

	// Collects up to four waiting outputs. AMF returns AMF_REPEAT with a surface while more are
	// waiting; a null surface ends the list. Only the first one of the second pass is kept.
	auto query_outputs = [&](amf::AMFSurfacePtr *keep_first) {
		for (int call = 0; call < 4; ++call) {
			amf::AMFDataPtr data;
			const AMF_RESULT query = d_->component->QueryOutput(&data);
			if (query != AMF_OK && query != AMF_REPEAT && query != AMF_EOF && query != AMF_NEED_MORE_INPUT) {
				Fail(error, "AMF could not return a frame", query);
				shutdown();
				return false;
			}
			if (data == nullptr)
				break;
			if (keep_first && call == 0)
				*keep_first = amf::AMFSurfacePtr(data);
		}
		return true;
	};

	amf::AMFSurfacePtr in_between;
	for (int pass = 0; pass < 2; ++pass) {
		// AMF_INPUT_FULL is back-pressure, not an error: the AMF FRC guide says to stop submitting
		// briefly and keep taking outputs. The outputs taken here belong to earlier frames, so
		// they are let go. The retries are few and do not sleep, because this runs on the thread
		// that presents; if the queue is still full, this frame simply gets no in-between picture.
		for (int attempt = 0; attempt < 3; ++attempt) {
			res = d_->component->SubmitInput(input);
			if (res != AMF_INPUT_FULL)
				break;
			if (!query_outputs(nullptr))
				return false;
		}
		if (res != AMF_OK && res != AMF_NEED_MORE_INPUT && res != AMF_INPUT_FULL) {
			Fail(error, "AMF refused a frame", res);
			shutdown();
			return false;
		}
		const bool keep = pass == 1 && d_->frames >= 1 && res != AMF_INPUT_FULL;
		if (!query_outputs(keep ? std::addressof(in_between) : nullptr))
			return false;
	}
	++d_->frames;
	d_->between = in_between;
	if (in_between && in_between->GetPlanesCount() > 0)
		*between = static_cast<ID3D11Texture2D *>(in_between->GetPlaneAt(0)->GetNative());
	d_->last_ms = NowMs() - start;
	return true;
}

} // namespace yavcu
