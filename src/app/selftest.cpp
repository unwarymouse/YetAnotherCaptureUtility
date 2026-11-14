// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include "core/clock.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/d3d11_presenter.h"
#include "output/monitor.h"
#include "output/output_stage.h"

namespace yavcu {
namespace {

FILE *g_report = nullptr;
int g_failures = 0;

void Line(const char *text)
{
	std::printf("%s\n", text);
	if (g_report) {
		std::fprintf(g_report, "%s\n", text);
		std::fflush(g_report);
	}
}

void Check(bool ok, const char *what)
{
	char line[512];
	std::snprintf(line, sizeof(line), "[%s] %s", ok ? "PASS" : "FAIL", what);
	Line(line);
	if (!ok)
		++g_failures;
}

void PumpFor(DWORD ms)
{
	const DWORD start = GetTickCount();
	while (GetTickCount() - start < ms) {
		MSG msg;
		while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
		Sleep(5);
	}
}

bool Near(int value, int target)
{
	return std::abs(value - target) <= 3;
}

} // namespace

int RunSelfTest(const std::string &report_path)
{
	g_failures = 0;
	fopen_s(&g_report, report_path.c_str(), "w");

	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	Engine engine;
	std::string error;
	const bool started = engine.start(std::string(temp) + "yavcu-selftest.log",
					  std::string(temp) + "yavcu-selftest\\plugin_config", &error);
	if (!started)
		Line(("engine error: " + error).c_str());
	Check(started, "engine starts");
	if (!started) {
		Line("RESULT: FAIL");
		if (g_report)
			std::fclose(g_report);
		return 1;
	}

	WNDCLASSW wc = {};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"YavcuSelfTest";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"YAVCU self-test", WS_POPUP, 60, 60, 640, 360, nullptr,
				    nullptr, wc.hInstance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);

	char line[256];
	std::snprintf(line, sizeof(line), "monitor refresh rate: %.0f Hz", MonitorRefreshHz(hwnd));
	Line(line);

	OutputStage stage(engine.tap(), std::make_unique<D3D11Presenter>());
	const bool stage_ok = stage.start(hwnd, &error);
	if (!stage_ok)
		Line(("output error: " + error).c_str());
	Check(stage_ok, "Direct3D 11 output starts");

	engine.setTestPattern(640, 360, 30);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !engine.sourceSize(&w, &h); ++i)
		PumpFor(20);
	Check(w == 640 && h == 360, "the test pattern reports 640x360");
	engine.setCanvasSize(640, 360);
	PumpFor(500); // settle after the canvas change

	const uint64_t handoffs_before = engine.tap().handoffs();
	const StatsSnapshot before = stage.stats();
	PumpFor(3000);
	const uint64_t handoffs = engine.tap().handoffs() - handoffs_before;
	const StatsSnapshot after = stage.stats(); // read before stop
	const uint64_t presented = after.presented - before.presented;
	const uint64_t dropped = after.dropped - before.dropped;

	std::snprintf(line, sizeof(line),
		      "3 seconds: %llu frames handed off, %llu presented, %llu dropped, %.1f fps, jitter %.2f ms, delay %.2f ms",
		      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)dropped,
		      after.fps, after.jitter_ms, after.delay_ms);
	Line(line);
	Check(handoffs >= 80 && handoffs <= 100, "about 90 frames are handed off in 3 seconds");
	Check(presented >= 75, "at least 75 frames are presented in 3 seconds");
	Check(dropped <= 5, "at most 5 frames are dropped");
	Check(after.delay_ms < 50.0, "the mean delay from pickup to present is under 50 ms");

	stage.stop();
	uint8_t bgra[4] = {0, 0, 0, 0};
	const bool read = stage.presenter().readPixel(8, 8, bgra);
	std::snprintf(line, sizeof(line), "pixel (8,8): B=%d G=%d R=%d", bgra[0], bgra[1], bgra[2]);
	Line(line);
	Check(read && Near(bgra[0], 64) && Near(bgra[1], 128) && Near(bgra[2], 192),
	      "the presented picture has the pattern's background colour (B 64, G 128, R 192)");

	engine.clearCapture();
	engine.stop();
	DestroyWindow(hwnd);

	Line(g_failures ? "RESULT: FAIL" : "RESULT: PASS");
	if (g_report)
		std::fclose(g_report);
	g_report = nullptr;
	return g_failures ? 1 : 0;
}

} // namespace yavcu
