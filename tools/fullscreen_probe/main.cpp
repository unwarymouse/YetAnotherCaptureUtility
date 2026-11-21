// SPDX-License-Identifier: GPL-2.0-or-later
// Plan 18, task 1: which swap chain setups Windows flips straight to the screen on this PC (no composition: about one refresh less
// from Present to the screen). Usage: fullscreen_probe [display]; 1 is the primary display (the default), 2 the first display that is
// not the primary one (the program's rule for "display 2"). It uses a Direct3D 11 device on adapter 0 and the program's swap chain (flip
// discard, 3 BGRA buffers, the frame-latency object at latency 1, tearing allowed when the system allows it); each setup presents for
// 3 s with VSync and 1 s with VSync off. Setups: 1 a 640x400 window on the display (the composed baseline); 2 a borderless window
// covering the display with a child window covering it, the swap chain on the child (the program's fullscreen today), the window shown
// without activation; 2b setup 2 with the window activated and in the foreground; 3 a borderless window covering the display, the swap
// chain on it, not activated; 3b setup 3 activated and in the foreground; 3c setup 3b with DXGI_SCALING_NONE; 4 setup 3b in exclusive
// fullscreen; 4b setup 4 without the frame-latency object; 4c setup 4b without the tearing flag; 5 exclusive fullscreen tried on a
// child window like setup 2's. Straight to the screen: the median Present-to-screen time with VSync at least 0.7 refresh below setup
// 1's (plan 18 decision 1); "not measurable" when the setup was not made or fewer than 60 presents were seen (in it or in setup 1).
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

LARGE_INTEGER g_freq;

double QpcMs(LONGLONG ticks)
{
	return (double)ticks * 1000.0 / (double)g_freq.QuadPart;
}

LONGLONG Now()
{
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart;
}

void Pump()
{
	MSG msg;
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
}

LRESULT CALLBACK ProbeProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

double Median(std::vector<double> v)
{
	if (v.empty())
		return -1.0;
	std::sort(v.begin(), v.end());
	return v[v.size() / 2];
}

struct Figures {
	bool made = false;
	std::string error;
	double median_ms = -1.0;  // Present to screen, VSync on
	double mean_ms = -1.0;
	int seen = 0;              // presents whose screen time was seen
	double refresh_ms = -1.0;  // median interval between consecutive screen times
	double off_median_ms = -1.0; // Present to screen, VSync off
	int off_presents = 0;
	std::string media;         // IDXGISwapChainMedia's figures after the VSync phase (informational only)
	std::string mode;          // the display mode while in exclusive fullscreen
};

const char *CompositionName(DXGI_FRAME_PRESENTATION_MODE mode)
{
	switch (mode) {
	case DXGI_FRAME_PRESENTATION_MODE_COMPOSED:
		return "composed";
	case DXGI_FRAME_PRESENTATION_MODE_OVERLAY:
		return "overlay";
	case DXGI_FRAME_PRESENTATION_MODE_NONE:
		return "none";
	case DXGI_FRAME_PRESENTATION_MODE_COMPOSITION_FAILURE:
		return "composition failure";
	}
	return "?";
}

// Presents for `ms` milliseconds (VSync on or off) and collects the Present-to-screen times. When `media` is not null, it gets the
// swap chain's media statistics as text after the loop (informational only; no verdict uses them).
void Measure(ID3D11Device *device, ID3D11DeviceContext *context, IDXGISwapChain1 *swap, HANDLE waitable, bool tearing,
	     bool vsync, int ms, std::vector<double> *latencies, std::vector<double> *intervals, int *presents,
	     std::string *media)
{
	ComPtr<ID3D11Texture2D> back;
	ComPtr<ID3D11RenderTargetView> target;
	std::map<UINT, LONGLONG> sent; // present count -> QPC just before Present
	UINT last_seen = 0;
	LONGLONG last_sync = 0;
	const LONGLONG end = Now() + (LONGLONG)ms * g_freq.QuadPart / 1000;
	int frame = 0;
	while (Now() < end) {
		Pump();
		if (waitable)
			WaitForSingleObjectEx(waitable, 1000, FALSE);
		if (!target) {
			if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&back))) ||
			    FAILED(device->CreateRenderTargetView(back.Get(), nullptr, &target)))
				return;
		}
		const float colour[4] = {0.1f, (float)(frame % 60) / 60.0f, 0.3f, 1.0f};
		context->ClearRenderTargetView(target.Get(), colour);
		const LONGLONG before = Now();
		const HRESULT hr = swap->Present(vsync ? 1 : 0, !vsync && tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
		++frame;
		UINT count = 0;
		if (SUCCEEDED(hr) && SUCCEEDED(swap->GetLastPresentCount(&count))) {
			sent[count] = before;
			++*presents;
		}
		DXGI_FRAME_STATISTICS fs = {};
		if (SUCCEEDED(swap->GetFrameStatistics(&fs)) && fs.SyncQPCTime.QuadPart > 0 && fs.PresentCount != last_seen) {
			const auto it = sent.find(fs.PresentCount);
			if (it != sent.end())
				latencies->push_back(QpcMs(fs.SyncQPCTime.QuadPart - it->second));
			if (last_seen != 0 && fs.PresentCount == last_seen + 1 && intervals)
				intervals->push_back(QpcMs(fs.SyncQPCTime.QuadPart - last_sync));
			last_seen = fs.PresentCount;
			last_sync = fs.SyncQPCTime.QuadPart;
		}
	}
	if (!media)
		return;
	ComPtr<IDXGISwapChainMedia> swap_media;
	DXGI_FRAME_STATISTICS_MEDIA stats = {};
	char text[200];
	HRESULT hr = swap->QueryInterface(IID_PPV_ARGS(&swap_media));
	if (FAILED(hr)) {
		snprintf(text, sizeof(text), "IDXGISwapChainMedia not available (0x%08lx)", (unsigned long)hr);
	} else {
		hr = swap_media->GetFrameStatisticsMedia(&stats);
		snprintf(text, sizeof(text), "CompositionMode %d (%s), PresentCount %u, GetFrameStatisticsMedia 0x%08lx",
			 (int)stats.CompositionMode, CompositionName(stats.CompositionMode), stats.PresentCount, (unsigned long)hr);
	}
	*media = text;
}

// One setup: a swap chain on `target_window`; exclusive asks for SetFullscreenState(TRUE) first.
Figures RunSetup(ID3D11Device *device, ID3D11DeviceContext *context, IDXGIFactory2 *factory, HWND target_window, bool exclusive,
		 bool tearing, bool latency_object = true, DXGI_SCALING scaling = DXGI_SCALING_STRETCH)
{
	Figures f;
	RECT rc = {};
	GetClientRect(target_window, &rc);
	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = (UINT)std::max<LONG>(rc.right - rc.left, 8);
	sd.Height = (UINT)std::max<LONG>(rc.bottom - rc.top, 8);
	sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = 3;
	sd.Scaling = scaling;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	sd.Flags = (tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) |
		   (latency_object ? DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT : 0);
	ComPtr<IDXGISwapChain1> swap;
	HRESULT hr = factory->CreateSwapChainForHwnd(device, target_window, &sd, nullptr, nullptr, &swap);
	if (FAILED(hr)) {
		char text[96];
		snprintf(text, sizeof(text), "the swap chain was not made (0x%08lx)", (unsigned long)hr);
		f.error = text;
		return f;
	}
	factory->MakeWindowAssociation(target_window, DXGI_MWA_NO_ALT_ENTER);
	if (exclusive) {
		hr = swap->SetFullscreenState(TRUE, nullptr);
		if (SUCCEEDED(hr))
			hr = swap->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, sd.Flags);
		if (FAILED(hr)) {
			char text[96];
			snprintf(text, sizeof(text), "exclusive fullscreen failed (0x%08lx)", (unsigned long)hr);
			f.error = text;
			swap->SetFullscreenState(FALSE, nullptr);
			swap.Reset();
			context->ClearState();
			context->Flush(); // the failed swap chain goes now, not at some later flush
			return f;
		}
		Sleep(1000); // the mode switch settles
		ComPtr<IDXGIOutput> output;
		DXGI_OUTPUT_DESC od = {};
		DEVMODEW dm = {};
		dm.dmSize = sizeof(dm);
		if (SUCCEEDED(swap->GetContainingOutput(&output)) && SUCCEEDED(output->GetDesc(&od)) &&
		    EnumDisplaySettingsW(od.DeviceName, ENUM_CURRENT_SETTINGS, &dm)) {
			char text[96];
			snprintf(text, sizeof(text), "%lux%lu at %lu Hz", dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency);
			f.mode = text;
		}
	}
	ComPtr<IDXGISwapChain2> swap2;
	HANDLE waitable = nullptr;
	ComPtr<IDXGIDevice1> device1;
	if (latency_object) {
		if (SUCCEEDED(swap.As(&swap2))) {
			swap2->SetMaximumFrameLatency(1);
			waitable = swap2->GetFrameLatencyWaitableObject();
		}
	} else if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&device1)))) {
		device1->SetMaximumFrameLatency(1); // without the waitable object the device's queue limit throttles Present
	}
	std::vector<double> latencies, intervals, off;
	int presents = 0, off_presents = 0;
	Measure(device, context, swap.Get(), waitable, tearing, true, 3000, &latencies, &intervals, &presents, &f.media);
	Measure(device, context, swap.Get(), waitable, tearing, false, 1000, &off, nullptr, &off_presents, nullptr);
	if (exclusive) {
		BOOL still = FALSE;
		swap->GetFullscreenState(&still, nullptr);
		if (!still)
			f.error = "exclusive fullscreen was lost during the measurement";
		swap->SetFullscreenState(FALSE, nullptr);
	}
	if (waitable)
		CloseHandle(waitable);
	if (device1)
		device1->SetMaximumFrameLatency(3); // the device's default again
	swap2.Reset();
	swap.Reset(); // the swap chain goes before the context is flushed, so that the next setup starts clean
	context->ClearState();
	context->Flush();
	f.made = f.error.empty();
	f.median_ms = Median(latencies);
	double sum = 0.0;
	for (double v : latencies)
		sum += v;
	f.mean_ms = latencies.empty() ? -1.0 : sum / (double)latencies.size();
	f.seen = (int)latencies.size();
	f.refresh_ms = Median(intervals);
	f.off_median_ms = Median(off);
	f.off_presents = off_presents;
	return f;
}

void Print(const char *name, const Figures &f)
{
	if (!f.error.empty() && f.seen == 0) {
		std::printf("%s: FAIL (%s)\n", name, f.error.c_str());
		return;
	}
	std::printf("%s: %s; VSync on: Present to screen median %.2f ms, mean %.2f ms, %d presents seen, refresh %.3f ms; VSync off: "
		    "median %.2f ms over %d presents%s%s; media statistics (informational): %s\n",
		    name, f.error.empty() ? "made" : f.error.c_str(), f.median_ms, f.mean_ms, f.seen, f.refresh_ms, f.off_median_ms,
		    f.off_presents, f.mode.empty() ? "" : "; exclusive mode ", f.mode.c_str(), f.media.c_str());
}

// "yes" or "no" by plan 18 decision 1's rule; "not measurable" when the setup was not made or fewer than 60 presents were seen (in the
// setup or in the baseline).
const char *Verdict(const Figures &f, const Figures &baseline)
{
	if (!f.made || f.seen < 60 || baseline.seen < 60)
		return "not measurable";
	const double refresh = baseline.refresh_ms > 0.0 ? baseline.refresh_ms : 16.667;
	return f.median_ms <= baseline.median_ms - 0.7 * refresh ? "yes" : "no";
}

// Brings `w` to the foreground (exclusive fullscreen is refused, 0x887a0022, for a window that is not the foreground one). Windows may
// refuse SetForegroundWindow to a process that has not had the last input; a tap of the Alt key lifts that for this call.
void ForceForeground(HWND w)
{
	for (int attempt = 0; attempt < 5 && GetForegroundWindow() != w; ++attempt) {
		keybd_event(VK_MENU, 0, 0, 0);
		keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
		SetForegroundWindow(w);
		Pump();
		Sleep(200);
	}
}

struct Monitor {
	HMONITOR handle = nullptr;
	RECT rect = {};
	bool primary = false;
	std::wstring device; // the display's name, like \\.\DISPLAY1
};

BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM param)
{
	MONITORINFOEXW info = {};
	info.cbSize = sizeof(info);
	if (!GetMonitorInfoW(monitor, &info))
		return TRUE;
	Monitor m;
	m.handle = monitor;
	m.rect = info.rcMonitor;
	m.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
	m.device = info.szDevice;
	((std::vector<Monitor> *)param)->push_back(m);
	return TRUE;
}

// The program's rule for "display N" (core/display_choice.cpp, PreferredDisplayIndex): 1 is the primary display, 2 the first display that
// is not the primary one (in the order EnumDisplayMonitors gives, which is Qt's order after the primary one), or the primary one when there
// is no other. Returns the index into `monitors`, or -1.
int ChooseMonitor(int preferred, const std::vector<Monitor> &monitors)
{
	int primary = -1;
	for (int i = 0; i < (int)monitors.size(); ++i)
		if (monitors[i].primary)
			primary = i;
	if (primary < 0)
		return -1;
	if (preferred == 1)
		return primary;
	if (preferred == 2) {
		for (int i = 0; i < (int)monitors.size(); ++i)
			if (i != primary)
				return i;
		return primary;
	}
	return -1;
}

// Lists every display with its current desktop mode and its display device and monitor strings, then every DXGI adapter with its
// outputs, and says where the chosen display sits.
void PrintDisplayDiagnostics(IDXGIFactory2 *factory, const std::vector<Monitor> &monitors, int chosen)
{
	std::printf("monitors (EnumDisplayMonitors order):\n");
	for (int i = 0; i < (int)monitors.size(); ++i) {
		const Monitor &m = monitors[i];
		std::printf("  %d%s: %ls, desktop rectangle %ld,%ld to %ld,%ld (%ldx%ld)\n", i + 1, m.primary ? " (primary)" : "",
			    m.device.c_str(), m.rect.left, m.rect.top, m.rect.right, m.rect.bottom, m.rect.right - m.rect.left,
			    m.rect.bottom - m.rect.top);
		DEVMODEW dm = {};
		dm.dmSize = sizeof(dm);
		if (EnumDisplaySettingsW(m.device.c_str(), ENUM_CURRENT_SETTINGS, &dm))
			std::printf("      current desktop mode%s: %lux%lu at %lu Hz\n", i == chosen ? " (the chosen display)" : "",
				    dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency);
		DISPLAY_DEVICEW adapter_device = {};
		adapter_device.cb = sizeof(adapter_device);
		for (DWORD n = 0; EnumDisplayDevicesW(nullptr, n, &adapter_device, 0); ++n) {
			if (m.device == adapter_device.DeviceName) {
				std::printf("      display device string: %ls (state flags 0x%08lx, id %ls)\n", adapter_device.DeviceString,
					    adapter_device.StateFlags, adapter_device.DeviceID);
				break;
			}
			adapter_device.cb = sizeof(adapter_device);
		}
		DISPLAY_DEVICEW monitor_device = {};
		monitor_device.cb = sizeof(monitor_device);
		if (EnumDisplayDevicesW(m.device.c_str(), 0, &monitor_device, 0))
			std::printf("      monitor string: %ls (id %ls)\n", monitor_device.DeviceString, monitor_device.DeviceID);
	}
	std::printf("DXGI adapters:\n");
	std::string where = "not an output of any DXGI adapter";
	ComPtr<IDXGIAdapter1> adapter;
	for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
		DXGI_ADAPTER_DESC1 d = {};
		adapter->GetDesc1(&d);
		std::printf("  adapter %u: %ls (vendor 0x%04x, device 0x%04x, flags 0x%x)\n", a, d.Description, d.VendorId, d.DeviceId, d.Flags);
		ComPtr<IDXGIOutput> output;
		for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
			DXGI_OUTPUT_DESC od = {};
			output->GetDesc(&od);
			std::printf("    output %u: %ls, desktop rectangle %ld,%ld to %ld,%ld, attached: %s\n", o, od.DeviceName,
				    od.DesktopCoordinates.left, od.DesktopCoordinates.top, od.DesktopCoordinates.right,
				    od.DesktopCoordinates.bottom, od.AttachedToDesktop ? "yes" : "no");
			if (chosen >= 0 && od.Monitor == monitors[chosen].handle) {
				char text[160];
				snprintf(text, sizeof(text), "output %u of adapter %u", o, a);
				where = text;
			}
			output.Reset();
		}
		adapter.Reset();
	}
	std::printf("the chosen display (%ls) is %s\n", chosen >= 0 ? monitors[chosen].device.c_str() : L"none", where.c_str());
}

} // namespace

int main(int argc, char **argv)
{
	int display = 1;
	if (argc > 1)
		display = std::atoi(argv[1]);
	if (display != 1 && display != 2) {
		std::printf("usage: fullscreen_probe [display]   (1 = the primary display, the default; 2 = the next display)\nRESULT: FAIL\n");
		return 1;
	}
	QueryPerformanceFrequency(&g_freq);
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	ComPtr<IDXGIFactory2> factory;
	ComPtr<IDXGIAdapter1> adapter;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters1(0, &adapter))) {
		std::printf("No DXGI factory or adapter.\nRESULT: FAIL\n");
		return 1;
	}
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
	if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
				     D3D11_SDK_VERSION, &device, nullptr, &context))) {
		std::printf("No Direct3D 11 device.\nRESULT: FAIL\n");
		return 1;
	}
	ComPtr<IDXGIFactory5> factory5;
	BOOL allow = FALSE;
	const bool tearing = SUCCEEDED(factory.As(&factory5)) &&
			     SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow))) && allow;
	DXGI_ADAPTER_DESC1 desc = {};
	adapter->GetDesc1(&desc);
	std::vector<Monitor> monitors;
	EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, (LPARAM)&monitors);
	const int chosen = ChooseMonitor(display, monitors);
	if (chosen < 0) {
		std::printf("No display found.\nRESULT: FAIL\n");
		return 1;
	}
	if (display == 2 && monitors[chosen].primary)
		std::printf("There is no second display; the primary display is used (the program's rule).\n");
	const RECT screen = monitors[chosen].rect;
	const int sw = screen.right - screen.left, sh = screen.bottom - screen.top;
	std::printf("adapter 0: %ls; display %d (%ls) %dx%d; tearing allowed: %s\n", desc.Description, display,
		    monitors[chosen].device.c_str(), sw, sh, tearing ? "yes" : "no");
	PrintDisplayDiagnostics(factory.Get(), monitors, chosen);

	const HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSW wc = {};
	wc.lpfnWndProc = ProbeProc;
	wc.hInstance = instance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.lpszClassName = L"YavcuFullscreenProbe";
	RegisterClassW(&wc);
	// A borderless window covering the display; activated, it is also brought to the foreground (and says whether that worked).
	auto popup = [&](bool activate) {
		HWND w = CreateWindowExW(0, wc.lpszClassName, L"YAVCU fullscreen probe", WS_POPUP, screen.left, screen.top, sw, sh,
					 nullptr, nullptr, instance, nullptr);
		ShowWindow(w, activate ? SW_SHOW : SW_SHOWNOACTIVATE);
		if (activate)
			ForceForeground(w);
		Pump();
		Sleep(500);
		Pump();
		if (activate)
			std::printf("  (the window is activated; in the foreground: %s)\n", GetForegroundWindow() == w ? "yes" : "no");
		return w;
	};
	auto child_of = [&](HWND parent) {
		HWND c = CreateWindowExW(0, wc.lpszClassName, L"child", WS_CHILD | WS_VISIBLE, 0, 0, sw, sh, parent, nullptr, instance,
					 nullptr);
		Pump();
		return c;
	};
	auto run = [&](HWND w, bool exclusive, bool tearing_allowed, bool latency_object = true,
		       DXGI_SCALING scaling = DXGI_SCALING_STRETCH) {
		return RunSetup(device.Get(), context.Get(), factory.Get(), w, exclusive, tearing_allowed, latency_object, scaling);
	};

	// 1. The composed baseline.
	HWND window = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU fullscreen probe", WS_OVERLAPPEDWINDOW, screen.left + 100,
				      screen.top + 100, 640, 400, nullptr, nullptr, instance, nullptr);
	ShowWindow(window, SW_SHOWNOACTIVATE);
	Pump();
	const Figures baseline = run(window, false, tearing);
	DestroyWindow(window);
	Print("1 window", baseline);

	// 2. Today's fullscreen: the swap chain on a child covering a borderless window that covers the display (not activated).
	HWND parent = popup(false);
	const Figures child_full = run(child_of(parent), false, tearing);
	Print("2 child fullscreen", child_full);
	DestroyWindow(parent);
	Pump();

	// 2b. Setup 2 with the window activated and in the foreground, as the program's fullscreen is.
	parent = popup(true);
	const Figures child_full_active = run(child_of(parent), false, tearing);
	Print("2b child fullscreen, activated", child_full_active);
	DestroyWindow(parent);
	Pump();

	// 3. The swap chain on the borderless window itself (not activated).
	HWND top = popup(false);
	const Figures top_full = run(top, false, tearing);
	Print("3 top-level fullscreen", top_full);
	DestroyWindow(top);
	Pump();

	// 3b. Setup 3 with the window activated and in the foreground.
	top = popup(true);
	const Figures top_full_active = run(top, false, tearing);
	Print("3b top-level fullscreen, activated", top_full_active);
	DestroyWindow(top);
	Pump();

	// 3c. Setup 3b with DXGI_SCALING_NONE.
	top = popup(true);
	const Figures top_full_none = run(top, false, tearing, true, DXGI_SCALING_NONE);
	Print("3c top-level fullscreen, activated, scaling none", top_full_none);
	DestroyWindow(top);
	Pump();

	std::printf("Exclusive fullscreen next: the screen may go black and this window takes the keyboard focus for about 8 s. "
		    "Starting in 5 s.\n");
	std::fflush(stdout);
	Sleep(5000);
	// 4. Exclusive on a top-level window.
	HWND top_ex = popup(true);
	const Figures top_exclusive = run(top_ex, true, tearing);
	Print("4 exclusive top-level", top_exclusive);
	DestroyWindow(top_ex);
	// 4b. Exclusive on a top-level window, the swap chain without the frame-latency waitable object.
	HWND top_ex2 = popup(true);
	const Figures top_exclusive_plain = run(top_ex2, true, tearing, false);
	Print("4b exclusive top-level without the latency object", top_exclusive_plain);
	DestroyWindow(top_ex2);
	// 4c. As 4b and without the tearing flag as well (exclusive fullscreen does not take tearing presents).
	HWND top_ex3 = popup(true);
	const Figures top_exclusive_plain_vsync = run(top_ex3, true, false, false);
	Print("4c exclusive top-level without the latency object and without tearing", top_exclusive_plain_vsync);
	DestroyWindow(top_ex3);
	// 5. Exclusive on a child window like setup 2's.
	parent = popup(true);
	const Figures child_exclusive = run(child_of(parent), true, tearing);
	Print("5 exclusive child", child_exclusive);
	DestroyWindow(parent);
	Pump();

	std::printf("summary: child fullscreen straight to the screen: %s\n", Verdict(child_full, baseline));
	std::printf("summary: top-level fullscreen straight to the screen: %s\n", Verdict(top_full, baseline));
	std::printf("summary: exclusive on the top-level window: %s, straight to the screen: %s\n",
		    top_exclusive.made ? "PASS" : "FAIL", Verdict(top_exclusive, baseline));
	std::printf("summary: exclusive on the child window: %s, straight to the screen: %s\n", child_exclusive.made ? "PASS" : "FAIL",
		    Verdict(child_exclusive, baseline));
	std::printf("summary: exclusive on the top-level window without the latency object: %s, straight to the screen: %s\n",
		    top_exclusive_plain.made ? "PASS" : "FAIL", Verdict(top_exclusive_plain, baseline));
	std::printf("summary: exclusive on the top-level window without the latency object and without tearing: %s, straight to the "
		    "screen: %s\n",
		    top_exclusive_plain_vsync.made ? "PASS" : "FAIL", Verdict(top_exclusive_plain_vsync, baseline));
	std::printf("summary: child fullscreen, activated, straight to the screen: %s\n", Verdict(child_full_active, baseline));
	std::printf("summary: top-level fullscreen, activated, straight to the screen: %s\n", Verdict(top_full_active, baseline));
	std::printf("summary: top-level fullscreen, activated, scaling none, straight to the screen: %s\n",
		    Verdict(top_full_none, baseline));
	std::printf("RESULT: done\n");
	return 0;
}
