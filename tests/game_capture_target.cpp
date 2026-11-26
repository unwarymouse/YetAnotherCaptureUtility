// SPDX-License-Identifier: GPL-2.0-or-later
// Plan 22: the engine check's game. A 320x200 window (class YavcuGameTarget, title "YAVCU game target") whose Direct3D 11 flip-model
// swap chain is cleared to RGB(255, 128, 0) and presented with VSync 60 times a second, until the window is closed or, with
// --seconds N, N seconds have passed. It is shown without activation, so it does not take the keyboard focus from the user.
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <cstdlib>
#include <cwchar>

namespace {

constexpr wchar_t kClass[] = L"YavcuGameTarget";
constexpr wchar_t kTitle[] = L"YAVCU game target";
constexpr UINT kWidth = 320;
constexpr UINT kHeight = 200;

LRESULT CALLBACK TargetWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	switch (message) {
	case WM_ERASEBKGND:
		return 1;
	case WM_MOUSEACTIVATE:
		return MA_NOACTIVATE;
	case WM_CLOSE:
		// Not destroyed here: wmain releases the swap chain and the device first, then destroys the window.
		PostQuitMessage(0);
		return 0;
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	default:
		return DefWindowProcW(hwnd, message, wparam, lparam);
	}
}

// A top-level window with a 320x200 client area in pixels (the process is per-monitor DPI aware), shown without activation.
HWND MakeWindow()
{
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = TargetWindowProc;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.lpszClassName = kClass;
	if (!RegisterClassExW(&wc))
		return nullptr;
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, kClass, kTitle, WS_OVERLAPPEDWINDOW, 140, 140, 400, 300, nullptr, nullptr,
				    GetModuleHandleW(nullptr), nullptr);
	if (!hwnd)
		return nullptr;
	RECT window_rect = {}, client_rect = {};
	GetWindowRect(hwnd, &window_rect);
	GetClientRect(hwnd, &client_rect);
	const int frame_w = (window_rect.right - window_rect.left) - client_rect.right;
	const int frame_h = (window_rect.bottom - window_rect.top) - client_rect.bottom;
	SetWindowPos(hwnd, nullptr, 0, 0, (int)kWidth + frame_w, (int)kHeight + frame_h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	return hwnd;
}

template <typename T> void Release(T *&p)
{
	if (p) {
		p->Release();
		p = nullptr;
	}
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
	double seconds = 0.0; // 0: until the window is closed
	for (int i = 1; i + 1 < argc; ++i)
		if (std::wcscmp(argv[i], L"--seconds") == 0)
			seconds = std::wcstod(argv[i + 1], nullptr);
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	HWND hwnd = MakeWindow();
	if (!hwnd)
		return 1;

	ID3D11Device *device = nullptr;
	ID3D11DeviceContext *context = nullptr;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 1,
				     D3D11_SDK_VERSION, &device, nullptr, &context)))
		return 2;
	IDXGIDevice *dxgi_device = nullptr;
	IDXGIAdapter *adapter = nullptr;
	IDXGIFactory2 *factory = nullptr;
	IDXGISwapChain1 *swap = nullptr;
	ID3D11Texture2D *back = nullptr;
	ID3D11RenderTargetView *view = nullptr;
	int code = 0;
	DXGI_SWAP_CHAIN_DESC1 desc = {};
	desc.Width = kWidth;
	desc.Height = kHeight;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = 2;
	desc.Scaling = DXGI_SCALING_STRETCH;
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	if (FAILED(device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&dxgi_device))) ||
	    FAILED(dxgi_device->GetAdapter(&adapter)) ||
	    FAILED(adapter->GetParent(__uuidof(IDXGIFactory2), reinterpret_cast<void **>(&factory))) ||
	    FAILED(factory->CreateSwapChainForHwnd(device, hwnd, &desc, nullptr, nullptr, &swap)) ||
	    FAILED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&back))) ||
	    FAILED(device->CreateRenderTargetView(back, nullptr, &view))) {
		code = 3;
	}

	if (code == 0) {
		const float colour[4] = {1.0f, 128.0f / 255.0f, 0.0f, 1.0f}; // RGB(255, 128, 0)
		LARGE_INTEGER frequency, start, now;
		QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&start);
		const LONGLONG frame_ticks = frequency.QuadPart / 60;
		LONGLONG next = start.QuadPart;
		bool quit = false;
		while (!quit) {
			MSG msg;
			while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
				if (msg.message == WM_QUIT)
					quit = true;
				TranslateMessage(&msg);
				DispatchMessageW(&msg);
			}
			if (quit)
				break;
			QueryPerformanceCounter(&now);
			if (seconds > 0.0 && (double)(now.QuadPart - start.QuadPart) / (double)frequency.QuadPart >= seconds)
				break; // as on WM_CLOSE, the window is destroyed after the swap chain and the device are released
			// 60 pictures a second: a display faster than 60 Hz would otherwise take more with VSync on.
			if (now.QuadPart < next) {
				const DWORD wait_ms = (DWORD)((next - now.QuadPart) * 1000 / frequency.QuadPart);
				MsgWaitForMultipleObjects(0, nullptr, FALSE, wait_ms, QS_ALLINPUT);
				continue;
			}
			next += frame_ticks;
			if (next < now.QuadPart)
				next = now.QuadPart + frame_ticks; // fell behind: start the count again
			// A flip-model swap chain unbinds the back buffer at each Present, so it is bound again every frame.
			context->OMSetRenderTargets(1, &view, nullptr);
			context->ClearRenderTargetView(view, colour);
			swap->Present(1, 0);
		}
	}

	if (context)
		context->ClearState();
	Release(view);
	Release(back);
	Release(swap);
	Release(factory);
	Release(adapter);
	Release(dxgi_device);
	Release(context);
	Release(device);
	if (hwnd)
		DestroyWindow(hwnd);
	return code;
}
