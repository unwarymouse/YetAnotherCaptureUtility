// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_gpu.h"
#include <dxgi.h>
#include <wrl/client.h>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "app/selftest_framegen.h"
#include "engine/adapters.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/d3d11_presenter.h"
#include "output/output_stage.h"

namespace yavcu {

using namespace selftest;

namespace {

// The output stage on the other adapter's engine, on a window of its own: the 30 fps pattern at 640x360 for 3 seconds with
// display timing, then the presented picture.
void CheckOutputOn(Engine &other, const DxgiAdapter &row, HINSTANCE instance)
{
	WNDCLASSW wc = {};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = instance;
	wc.lpszClassName = L"YavcuSelfTestOtherAdapter";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU self-test on the other adapter", WS_POPUP, 720,
				    60, 640, 360, nullptr, nullptr, instance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);

	{
		OutputStage stage(other.tap(), std::make_unique<D3D11Presenter>(row.dxgi_index));
		stage.setLog([](const std::string &text) { Line("output log on the other adapter: " + text); });
		std::string error;
		const bool started = stage.start(hwnd, &error);
		if (!started)
			Line("output error on the other adapter: " + error);
		Check(started, "the output starts on the other adapter");
		if (started) {
			other.setTestPattern(640, 360, 30);
			uint32_t w = 0, h = 0;
			for (int i = 0; i < 150 && !other.sourceSize(&w, &h); ++i)
				PumpFor(20);
			other.setCanvasSize(640, 360);
			PumpFor(500); // settle after the canvas change

			const uint64_t handoffs_before = other.tap().handoffs();
			const IFrameSource::SourceLoss loss_before = other.frames().loss();
			stage.setDisplayTiming(true);
			const StatsSnapshot before = stage.stats();
			PumpFor(3000);
			const uint64_t handoffs = other.tap().handoffs() - handoffs_before;
			const IFrameSource::SourceLoss loss_after = other.frames().loss();
			const StatsSnapshot after = stage.stats();
			stage.setDisplayTiming(false);
			const uint64_t presented = after.presented - before.presented;
			const uint64_t dropped = after.dropped - before.dropped;
			char line[512];
			std::snprintf(line, sizeof(line),
				      "on the other adapter, 3 seconds: %llu frames handed off, %llu presented, %llu dropped, %.1f fps, "
				      "jitter %.2f ms, delay %.2f ms",
				      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)dropped,
				      after.fps, after.jitter_ms, after.delay_ms);
			Line(line);
			LossLine("3 seconds at 30 fps on the other adapter", handoffs, presented, dropped, loss_before, loss_after);
			DisplayLine("3 seconds at 30 fps on the other adapter", after);
			Check(handoffs >= 80 && handoffs <= 100, "on the other adapter, about 90 frames are handed off in 3 seconds");
			Check(presented >= 75, "on the other adapter, at least 75 frames are presented in 3 seconds");
			Check(dropped <= 5, "on the other adapter, at most 5 frames are dropped");
			Check(presented + dropped <= handoffs + 2, "on the other adapter, no frame is counted twice");
			CheckPresentedPicture(stage);
		}
		stage.stop();
	}
	DestroyWindow(hwnd);
	UnregisterClassW(wc.lpszClassName, instance);
}

} // namespace

void CheckOtherAdapter(HINSTANCE instance)
{
	const ULONGLONG section_start = GetTickCount64();
	const std::vector<DxgiAdapter> list = ListAdapters();
	char line[512];
	std::snprintf(line, sizeof(line), "adapters: %zu", list.size());
	Line(line);
	for (size_t i = 0; i < list.size(); ++i) {
		std::snprintf(line, sizeof(line), "  %zu %s (DXGI %u)", i + 1, list[i].written_name.c_str(), list[i].dxgi_index);
		Line(line);
	}
	const DxgiAdapter *found = nullptr;
	for (const DxgiAdapter &a : list)
		if (a.dxgi_index != kFirstAdapter) {
			found = &a;
			break;
		}
	if (!found) {
		Line("the run on the other adapter is skipped: this PC has one adapter");
		return;
	}
	const DxgiAdapter row = *found;
	Line("the run on the other adapter: " + row.written_name + " (DXGI " + std::to_string(row.dxgi_index) + ")");

	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	{
		Engine other;
		other.setAdapter(row.dxgi_index);
		std::string error;
		const bool started = other.start(std::string(temp) + "yavcu-selftest-gpu.log",
						 std::string(temp) + "yavcu-selftest\\plugin_config", &error);
		if (!started)
			Line("engine error on the other adapter: " + error);
		Check(started, "the engine starts on the other adapter (" + row.written_name + ")");
		if (started) {
			Check(other.adapterName() == row.written_name && other.adapterIndex() == row.dxgi_index,
			      "the engine runs on the other adapter (" + other.adapterName() + ")");
			CheckOutputOn(other, row, instance);
			other.clearCapture();
			other.stop();
		}
	}

	Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
	const bool opened = OpenAdapter(row.dxgi_index, &adapter);
	Check(opened, "the other adapter opens for the generator bench");
	if (opened)
		CheckGeneratorBenchOn(adapter.Get(), row.written_name);

	std::snprintf(line, sizeof(line), "the run on the other adapter took %.1f s",
		      (double)(GetTickCount64() - section_start) / 1000.0);
	Line(line);
}

} // namespace yavcu
