// SPDX-License-Identifier: GPL-2.0-or-later
// The program's own window and display capture (plan 21): Windows Graphics Capture through OBS's libobs-winrt.dll, loaded at run
// time, so win-capture (which rewrites C:\ProgramData\obs-studio-hook when it loads) is never needed. The pattern follows OBS's
// window-capture.c (wc_tick, wc_render): the capture starts inside the graphics context in video_tick, at most once a second (less
// often while Windows Graphics Capture keeps refusing the same window or display), and is freed in video_render once it is no
// longer active, and in destroy through a graphics-thread task, not waited for, as OBS does. A minimized window keeps its last picture
// (decision 1).
//
// Threads: video_tick, video_render, the deferred update (libobs runs a video source's update at its next tick) and the
// destroy's task all run on libobs's graphics thread, and libobs-winrt delivers its frames on that thread too (its dispatcher
// queue is pumped there), so the capture handle needs no lock. get_width and get_height are called from any thread
// (Engine::sourceSize): they read sizes the graphics thread stores, never the capture handle, which that thread may free at any
// time.
#include "engine/window_capture.h"
#include <windows.h>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <obs-module.h>
#include "engine/window_list.h"

struct winrt_capture;

namespace yavcu {
namespace {

// The longest time between two tries of a window or display that Windows Graphics Capture refuses.
constexpr float kMaxRetrySeconds = 16.0f;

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

// libobs-winrt.dll from obs.dll's folder (libobs itself loads it from there for each graphics thread), loaded at the first use
// and kept until ReleaseWindowCapture after obs_shutdown. Plan 23: it must not stay loaded across a second start of the engine
// in the same process: C++/WinRT caches activation factories in the DLL's statics, made in the apartment of the graphics thread
// that obs_shutdown ends, and the next graphics thread's winrt_dispatcher_init would call such a stale factory and crash. With
// our reference dropped, libobs's own os_dlclose at the end of the graphics thread unloads it, so the next start gets it fresh.
std::mutex g_winrt_mutex;
std::atomic<bool> g_winrt_loaded{false};
HMODULE g_winrt_module = nullptr;
WinrtExports g_winrt;

const WinrtExports *Winrt()
{
	if (g_winrt_loaded.load(std::memory_order_acquire))
		return &g_winrt;
	std::lock_guard<std::mutex> lock(g_winrt_mutex);
	if (g_winrt_loaded.load(std::memory_order_relaxed))
		return &g_winrt;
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
	if (module) {
		x.supported = reinterpret_cast<decltype(x.supported)>(GetProcAddress(module, "winrt_capture_supported"));
		x.init_window = reinterpret_cast<decltype(x.init_window)>(GetProcAddress(module, "winrt_capture_init_window"));
		x.init_monitor = reinterpret_cast<decltype(x.init_monitor)>(GetProcAddress(module, "winrt_capture_init_monitor"));
		x.free_capture = reinterpret_cast<decltype(x.free_capture)>(GetProcAddress(module, "winrt_capture_free"));
		x.active = reinterpret_cast<decltype(x.active)>(GetProcAddress(module, "winrt_capture_active"));
		x.render = reinterpret_cast<decltype(x.render)>(GetProcAddress(module, "winrt_capture_render"));
		x.width = reinterpret_cast<decltype(x.width)>(GetProcAddress(module, "winrt_capture_width"));
		x.height = reinterpret_cast<decltype(x.height)>(GetProcAddress(module, "winrt_capture_height"));
	}
	g_winrt_module = module;
	g_winrt = x;
	g_winrt_loaded.store(true, std::memory_order_release);
	return &g_winrt;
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
	winrt_capture *capture = nullptr; // graphics thread (and create)
	float retry_in = 0.0f;
	// Task 2b: the window or display Windows Graphics Capture refused last (logged once for it), and the time to the next try,
	// which doubles after each refusal up to kMaxRetrySeconds (libobs-winrt logs every refusal itself), and is back at 1 s after
	// a capture starts or the settings change. Graphics thread (and create).
	const void *refused = nullptr;
	float retry_interval = 1.0f;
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
	c->retry_interval = 1.0f;
}

void *Create(obs_data_t *settings, obs_source_t *source)
{
	auto *c = new Capture;
	c->source = source;
	Update(c, settings);
	return c;
}

// The destroy's second half, on the graphics thread: libobs-winrt's FrameArrived handler runs there (from the message pump in
// libobs's graphics loop, outside the graphics context), so freeing the capture there cannot race a frame that is arriving.
void DestroyOnGraphics(void *data)
{
	auto *c = static_cast<Capture *>(data);
	obs_enter_graphics();
	FreeCapture(c);
	obs_leave_graphics();
	delete c;
}

// libobs calls destroy on its destruction thread, so the capture is freed in a graphics-thread task, not waited for, as OBS's
// window-capture.c and duplicator-monitor-capture.c do. Waiting would hang for good if the graphics thread had already stopped
// (a destroy during obs_shutdown, or while video is being reset), as libobs sets the wait's event only when the task runs; not
// waiting, the task runs at the graphics thread's next pass, or is dropped at shutdown (a harmless leak). A capture made right
// after (the engine's next source) lives alongside the old one until the task frees it.
void Destroy(void *data)
{
	obs_queue_task(OBS_TASK_GRAPHICS, DestroyOnGraphics, data, false);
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
	if (c->capture) {
		c->refused = nullptr;
		c->retry_interval = 1.0f;
		return;
	}
	// Refused (libobs-winrt has logged why): logged here once per window or display, not at every try.
	const void *target = c->display ? static_cast<const void *>(monitor) : static_cast<const void *>(c->window);
	if (target != c->refused) {
		c->refused = target;
		if (c->display)
			blog(LOG_WARNING, "window capture: Windows Graphics Capture refused display %d; it is tried again, less often each time",
			     c->monitor);
		else
			blog(LOG_WARNING,
			     "window capture: Windows Graphics Capture refused the window \"%s\" (handle %p); it is tried again, less often "
			     "each time",
			     WindowTitle(c->window).c_str(), static_cast<void *>(c->window));
	}
	c->retry_in = c->retry_interval;
	c->retry_interval = c->retry_interval * 2.0f < kMaxRetrySeconds ? c->retry_interval * 2.0f : kMaxRetrySeconds;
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

void ReleaseWindowCapture()
{
	std::lock_guard<std::mutex> lock(g_winrt_mutex);
	g_winrt_loaded.store(false, std::memory_order_release);
	g_winrt = WinrtExports{};
	if (g_winrt_module)
		FreeLibrary(g_winrt_module);
	g_winrt_module = nullptr;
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
