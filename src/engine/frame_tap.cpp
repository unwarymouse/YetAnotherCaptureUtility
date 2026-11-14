// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/frame_tap.h"
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <mutex>
#include <obs.h>
#include <graphics/graphics.h>
#include "core/clock.h"
#include "core/spsc_queue.h"

using Microsoft::WRL::ComPtr;

namespace yavcu {

struct FrameTap::Impl {
	// Graphics thread only.
	uint64_t seen_serial = 0; // frames picked up from the source
	uint64_t sent_serial = 0; // the last one published
	uint64_t capture_ts = 0;
	uint64_t pickup_ns = 0;
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<ID3D11Query> query;
	std::array<ComPtr<ID3D11Texture2D>, kRingSlots> textures;
	uint32_t next_slot = 0;

	// Shared with the output thread.
	std::mutex ring_mutex;
	RingInfo ring;
	SpscQueue<FrameMessage, 16> queue;
	HANDLE event = nullptr;
	std::atomic<uint64_t> handoffs{0};

	// Owner thread.
	obs_source_t *filter = nullptr;
	obs_source_t *attached = nullptr;
	bool installed = false;

	void closeRing() // caller holds ring_mutex
	{
		for (uint32_t i = 0; i < kRingSlots; ++i) {
			if (ring.handles[i])
				CloseHandle(static_cast<HANDLE>(ring.handles[i]));
			ring.handles[i] = nullptr;
			textures[i].Reset();
		}
		ring.width = 0;
		ring.height = 0;
	}

	void releaseDevice() // graphics context held, or libobs is shutting the device down
	{
		std::lock_guard<std::mutex> lock(ring_mutex);
		closeRing();
		query.Reset();
		context.Reset();
		device.Reset();
	}

	bool ensureDevice()
	{
		if (device)
			return true;
		ID3D11Device *raw = static_cast<ID3D11Device *>(gs_get_device_obj());
		if (!raw)
			return false;
		ComPtr<ID3D11DeviceContext> immediate;
		ComPtr<ID3D11Query> event_query;
		raw->GetImmediateContext(&immediate);
		D3D11_QUERY_DESC qd = {D3D11_QUERY_EVENT, 0};
		if (FAILED(raw->CreateQuery(&qd, &event_query))) {
			blog(LOG_ERROR, "YAVCU frame tap: could not create the copy query");
			return false;
		}
		device = raw;
		context = immediate;
		query = event_query;
		return true;
	}

	bool ensureRing(uint32_t width, uint32_t height)
	{
		if (textures[0] && ring.width == width && ring.height == height)
			return true;
		std::lock_guard<std::mutex> lock(ring_mutex);
		closeRing();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = width;
		td.Height = height;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
		td.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED;
		for (uint32_t i = 0; i < kRingSlots; ++i) {
			ComPtr<IDXGIResource1> resource;
			HANDLE handle = nullptr;
			if (FAILED(device->CreateTexture2D(&td, nullptr, &textures[i])) ||
			    FAILED(textures[i].As(&resource)) ||
			    FAILED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr, &handle))) {
				blog(LOG_ERROR, "YAVCU frame tap: could not create shared texture %u (%ux%u)", i, width,
				     height);
				closeRing();
				return false;
			}
			ring.handles[i] = handle;
		}
		ring.width = width;
		ring.height = height;
		++ring.generation;
		next_slot = 0;
		return true;
	}
};

namespace {

FrameTap::Impl *g_tap = nullptr; // one tap per process

const char *TapName(void *)
{
	return "YAVCU frame tap";
}

void *TapCreate(obs_data_t *, obs_source_t *)
{
	return g_tap;
}

void TapDestroy(void *) {}

// Runs on the graphics thread during the tick, once for each newly selected frame.
obs_source_frame *TapFilterVideo(void *data, obs_source_frame *frame)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(data);
	if (d && frame) {
		d->capture_ts = frame->timestamp;
		d->pickup_ns = NowNs();
		++d->seen_serial;
	}
	return frame;
}

// Runs on the graphics thread, inside the graphics context, after the main texture is drawn.
void OnMainRendered(void *param)
{
	FrameTap::Impl *d = static_cast<FrameTap::Impl *>(param);
	if (d->seen_serial == d->sent_serial)
		return;
	gs_texture_t *main = obs_get_main_texture();
	if (!main)
		return;
	ID3D11Texture2D *src = static_cast<ID3D11Texture2D *>(gs_texture_get_obj(main));
	if (!src || !d->ensureDevice())
		return;
	D3D11_TEXTURE2D_DESC sd;
	src->GetDesc(&sd);
	if (!d->ensureRing(sd.Width, sd.Height))
		return;

	const uint32_t slot = d->next_slot;
	d->next_slot = (slot + 1) % kRingSlots;
	d->context->CopyResource(d->textures[slot].Get(), src);
	d->context->End(d->query.Get());
	d->context->Flush();
	// Wait until the GPU has finished the copy, so the other device reads a complete frame.
	const uint64_t deadline = NowNs() + 8'000'000ull;
	BOOL done = FALSE;
	while (d->context->GetData(d->query.Get(), &done, sizeof(done), 0) != S_OK || !done) {
		if (NowNs() > deadline)
			break;
		YieldProcessor();
	}

	d->sent_serial = d->seen_serial;
	if (!done)
		return; // the copy did not finish in time: never hand out a half-written slot

	FrameMessage message;
	message.ring_generation = d->ring.generation;
	message.slot = slot;
	message.width = sd.Width;
	message.height = sd.Height;
	message.serial = d->seen_serial;
	message.capture_ts_ns = d->capture_ts;
	message.pickup_ns = d->pickup_ns;
	if (d->queue.push(message)) {
		++d->handoffs;
		SetEvent(d->event);
	}
}

void OnDeviceLossRelease(void *data)
{
	static_cast<FrameTap::Impl *>(data)->releaseDevice();
}

void OnDeviceLossRebuild(void *, void *) {} // the device is fetched again on the next frame

} // namespace

FrameTap::FrameTap() : d(std::make_unique<Impl>())
{
	d->event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

FrameTap::~FrameTap()
{
	uninstall();
	CloseHandle(d->event);
}

bool FrameTap::pop(FrameMessage *message)
{
	return d->queue.pop(*message);
}

void *FrameTap::frameEvent() const
{
	return d->event;
}

void FrameTap::withRing(const std::function<void(const RingInfo &)> &fn)
{
	std::lock_guard<std::mutex> lock(d->ring_mutex);
	fn(d->ring);
}

uint64_t FrameTap::handoffs() const
{
	return d->handoffs.load();
}

void FrameTap::install()
{
	if (d->installed)
		return;
	g_tap = d.get();

	obs_source_info info = {};
	info.id = "yavcu_frame_tap";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_CAP_DISABLED; // hidden from every list
	info.get_name = TapName;
	info.create = TapCreate;
	info.destroy = TapDestroy;
	info.filter_video = TapFilterVideo;
	obs_register_source(&info);

	d->filter = obs_source_create_private("yavcu_frame_tap", "YAVCU frame tap", nullptr);
	if (!d->filter)
		blog(LOG_ERROR, "YAVCU frame tap: could not create the filter");
	obs_add_main_rendered_callback(OnMainRendered, d.get());

	gs_device_loss loss = {OnDeviceLossRelease, OnDeviceLossRebuild, d.get()};
	obs_enter_graphics();
	gs_register_loss_callbacks(&loss);
	obs_leave_graphics();
	d->installed = true;
}

void FrameTap::uninstall()
{
	if (!d->installed)
		return;
	detach();
	// Once this returns the graphics thread is not inside OnMainRendered and will not call it again.
	obs_remove_main_rendered_callback(OnMainRendered, d.get());
	obs_enter_graphics();
	gs_unregister_loss_callbacks(d.get());
	d->releaseDevice();
	obs_leave_graphics();
	if (d->filter) {
		obs_source_release(d->filter);
		d->filter = nullptr;
	}
	g_tap = nullptr;
	d->installed = false;
}

void FrameTap::attachTo(void *source)
{
	detach();
	if (!d->filter || !source)
		return;
	d->attached = static_cast<obs_source_t *>(source);
	obs_source_filter_add(d->attached, d->filter);
}

void FrameTap::detach()
{
	// obs_source_filter_remove takes the filter mutex the tick holds while it runs the filters, so
	// TapFilterVideo is not called for this source after it returns.
	if (d->attached && d->filter)
		obs_source_filter_remove(d->attached, d->filter);
	d->attached = nullptr;
}

} // namespace yavcu
