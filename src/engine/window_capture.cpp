// SPDX-License-Identifier: GPL-2.0-or-later
// The program's own window and display capture (plan 21): Windows Graphics Capture through OBS's libobs-winrt.dll, loaded at run
// time, so win-capture (which rewrites C:\ProgramData\obs-studio-hook when it loads) is never needed. The pattern follows OBS's
// window-capture.c (wc_tick, wc_render): the capture starts inside the graphics context in video_tick, at most once a second, and
// is freed in video_render once it is no longer active. A minimized window keeps its last picture (decision 1).
//
// Threads: video_tick, video_render and the deferred update (libobs runs a video source's update at its next tick) all run on
// libobs's graphics thread, and libobs-winrt delivers its frames on that thread too (its dispatcher queue is pumped there), so
// the capture handle needs no lock. get_width and get_height are called from any thread (Engine::sourceSize): they read sizes
// the graphics thread stores, never the capture handle, which that thread may free at any time.
#include "engine/window_capture.h"
#include <windows.h>
#include <atomic>
#include <cstring>
#include <string>
#include <obs-module.h>
#include "engine/window_list.h"

struct winrt_capture;

namespace yavcu {
namespace {

// libobs-winrt.dll's exports (obs-studio/libobs-winrt/winrt-capture.h).
struct WinrtExports {
	BOOL (*supported)() = nullptr;
	winrt_capture *(*init_window)(BOOL cursor, HWND window, BOOL client_area, BOOL force_sdr) = nullptr;
	winrt_capture *(*init_monitor)(BOOL cursor, HMONITOR monitor, BOOL force_sdr) = nullptr;
	void (*free_capture)(winrt_capture *capture) = nullptr;
	BOOL (*active)(const winrt_capture *capture) = nullptr;
	void (*render)(winrt_capture *capture) = nullptr;
	uint32_t (*width)(const winrt_capture *capture) = nullptr;
	uint32_t (*height)(const winrt_capture *capture) = nullptr;
};

// libobs-winrt.dll from obs.dll's folder (libobs itself has loaded it from there for its graphics thread); loaded once and
// never unloaded while the program runs.
const WinrtExports *Winrt()
{
	static const WinrtExports exports = [] {
		WinrtExports x;
		std::wstring path = L"libobs-winrt.dll";
		wchar_t obs_path[MAX_PATH] = {};
		HMODULE obs = GetModuleHandleW(L"obs.dll");
		const DWORD length = obs ? GetModuleFileNameW(obs, obs_path, MAX_PATH) : 0;
		if (length > 0 && length < MAX_PATH) {
			std::wstring folder(obs_path, length);
			folder.resize(folder.find_last_of(L'\\') + 1);
			path = folder + path;
		}
		HMODULE module = LoadLibraryW(path.c_str());
		if (!module)
			return x;
		x.supported = reinterpret_cast<decltype(x.supported)>(GetProcAddress(module, "winrt_capture_supported"));
		x.init_window = reinterpret_cast<decltype(x.init_window)>(GetProcAddress(module, "winrt_capture_init_window"));
		x.init_monitor = reinterpret_cast<decltype(x.init_monitor)>(GetProcAddress(module, "winrt_capture_init_monitor"));
		x.free_capture = reinterpret_cast<decltype(x.free_capture)>(GetProcAddress(module, "winrt_capture_free"));
		x.active = reinterpret_cast<decltype(x.active)>(GetProcAddress(module, "winrt_capture_active"));
		x.render = reinterpret_cast<decltype(x.render)>(GetProcAddress(module, "winrt_capture_render"));
		x.width = reinterpret_cast<decltype(x.width)>(GetProcAddress(module, "winrt_capture_width"));
		x.height = reinterpret_cast<decltype(x.height)>(GetProcAddress(module, "winrt_capture_height"));
		return x;
	}();
	return &exports;
}

bool Complete(const WinrtExports *x)
{
	return x->supported && x->init_window && x->init_monitor && x->free_capture && x->active && x->render && x->width &&
	       x->height;
}

struct Capture {
	obs_source_t *source = nullptr;
	bool display = false;
	HWND window = nullptr;
	int monitor = 1;
	bool cursor = true;
	winrt_capture *capture = nullptr; // graphics thread (and create and destroy)
	float retry_in = 0.0f;
	std::atomic<uint32_t> width{0}; // of the newest picture; 0 without a capture (any thread)
	std::atomic<uint32_t> height{0};
};

void FreeCapture(Capture *c) // inside the graphics context
{
	if (c->capture) {
		Winrt()->free_capture(c->capture);
		c->capture = nullptr;
	}
	c->width = 0;
	c->height = 0;
}

void StoreSize(Capture *c)
{
	c->width = c->capture ? Winrt()->width(c->capture) : 0;
	c->height = c->capture ? Winrt()->height(c->capture) : 0;
}

void Update(void *data, obs_data_t *settings)
{
	auto *c = static_cast<Capture *>(data);
	obs_enter_graphics();
	FreeCapture(c);
	obs_leave_graphics();
	c->display = std::strcmp(obs_data_get_string(settings, "kind"), "display") == 0;
	c->window = reinterpret_cast<HWND>(static_cast<intptr_t>(obs_data_get_int(settings, "hwnd")));
	c->monitor = (int)obs_data_get_int(settings, "monitor");
	c->cursor = obs_data_get_bool(settings, "cursor");
	c->retry_in = 0.0f;
}

void *Create(obs_data_t *settings, obs_source_t *source)
{
	auto *c = new Capture;
	c->source = source;
	Update(c, settings);
	return c;
}

void Destroy(void *data)
{
	auto *c = static_cast<Capture *>(data);
	obs_enter_graphics();
	FreeCapture(c);
	obs_leave_graphics();
	delete c;
}

void Tick(void *data, float seconds)
{
	auto *c = static_cast<Capture *>(data);
	if (!Complete(Winrt()))
		return;
	if (!c->display && c->window && !IsWindow(c->window)) {
		obs_enter_graphics();
		FreeCapture(c);
		obs_leave_graphics();
		c->window = nullptr; // the engine's window watch finds it again (decision 4)
	}
	if (c->capture) {
		StoreSize(c);
		return;
	}
	if (!c->display && !c->window)
		return;
	c->retry_in -= seconds;
	if (c->retry_in > 0.0f)
		return;
	c->retry_in = 1.0f;
	HMONITOR monitor = c->display ? DisplayMonitor(c->monitor) : nullptr;
	if (c->display && !monitor)
		return; // no such display (now): tried again in a second
	obs_enter_graphics();
	c->capture = c->display ? Winrt()->init_monitor(c->cursor, monitor, TRUE)
				: Winrt()->init_window(c->cursor, c->window, TRUE, TRUE);
	obs_leave_graphics();
}

void Render(void *data, gs_effect_t *)
{
	auto *c = static_cast<Capture *>(data);
	if (!c->capture)
		return;
	if (Winrt()->active(c->capture)) {
		Winrt()->render(c->capture);
		StoreSize(c);
	} else {
		FreeCapture(c); // video_render runs inside the graphics context
	}
}

uint32_t Width(void *data)
{
	return static_cast<Capture *>(data)->width.load();
}

uint32_t Height(void *data)
{
	return static_cast<Capture *>(data)->height.load();
}

const char *Name(void *)
{
	return "YAVCU window capture";
}

} // namespace

bool WindowCaptureAvailable()
{
	const WinrtExports *x = Winrt();
	return Complete(x) && x->supported();
}

void RegisterWindowCapture()
{
	obs_source_info info = {};
	info.id = kWindowCaptureId;
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB;
	info.get_name = Name;
	info.create = Create;
	info.destroy = Destroy;
	info.update = Update;
	info.video_tick = Tick;
	info.video_render = Render;
	info.get_width = Width;
	info.get_height = Height;
	obs_register_source(&info);
}

} // namespace yavcu
