// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <thread>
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
std::mutex g_line_mutex; // the output thread's log function writes lines too

void Line(const char *text)
{
	std::lock_guard<std::mutex> lock(g_line_mutex);
	std::printf("%s\n", text);
	std::fflush(stdout);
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

int Finish()
{
	Line(g_failures ? "RESULT: FAIL" : "RESULT: PASS");
	std::lock_guard<std::mutex> lock(g_line_mutex);
	if (g_report)
		std::fclose(g_report);
	g_report = nullptr;
	return g_failures ? 1 : 0;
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

// Ends the process with a FAIL report when a stop() call has not returned after 10 seconds, so a
// deadlock shows up as a failed check instead of a hung test.
class StopWatchdog {
public:
	StopWatchdog() : done_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
	{
		thread_ = std::thread([this] {
			if (WaitForSingleObject(done_, 10000) == WAIT_TIMEOUT) {
				Check(false, "stop() returns (it had not returned after 10 seconds)");
				Line("RESULT: FAIL");
				TerminateProcess(GetCurrentProcess(), 3);
			}
		});
	}
	~StopWatchdog()
	{
		SetEvent(done_);
		thread_.join();
		CloseHandle(done_);
	}

private:
	HANDLE done_;
	std::thread thread_;
};

} // namespace

int RunSelfTest(const std::string &report_path)
{
	g_failures = 0;
	if (fopen_s(&g_report, report_path.c_str(), "w") != 0 || !g_report) {
		g_report = nullptr;
		std::printf("The report file %s could not be opened.\n", report_path.c_str());
		return 1;
	}

	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	Engine engine;
	std::string error;
	const bool started = engine.start(std::string(temp) + "yavcu-selftest.log",
					  std::string(temp) + "yavcu-selftest\\plugin_config", &error);
	if (!started)
		Line(("engine error: " + error).c_str());
	Check(started, "engine starts");
	if (!started)
		return Finish();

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
	stage.setLog([](const std::string &text) { Line(("output log: " + text).c_str()); });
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

	// 3 seconds of frames, with the calls the window makes at different moments.
	const uint64_t handoffs_before = engine.tap().handoffs();
	const IFrameSource::SourceLoss loss_before = engine.frames().loss();
	const StatsSnapshot before = stage.stats();
	PumpFor(750);
	stage.resize(320, 180);
	PumpFor(750);
	stage.requestRedraw();
	PumpFor(750);
	stage.setKeepAspect(false);
	PumpFor(750);
	const uint64_t handoffs = engine.tap().handoffs() - handoffs_before;
	const IFrameSource::SourceLoss loss_after = engine.frames().loss();
	const StatsSnapshot after = stage.stats(); // read before stop
	const uint64_t presented = after.presented - before.presented;
	const uint64_t dropped = after.dropped - before.dropped;

	std::snprintf(line, sizeof(line),
		      "3 seconds: %llu frames handed off, %llu presented, %llu dropped, %.1f fps, jitter %.2f ms, delay %.2f ms, "
		      "frame tap: %llu skipped, %llu late, %llu upstream gaps",
		      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)dropped,
		      after.fps, after.jitter_ms, after.delay_ms,
		      (unsigned long long)(loss_after.skipped - loss_before.skipped),
		      (unsigned long long)(loss_after.late - loss_before.late),
		      (unsigned long long)(loss_after.upstream_gaps - loss_before.upstream_gaps));
	Line(line);
	Check(handoffs >= 80 && handoffs <= 100, "about 90 frames are handed off in 3 seconds");
	Check(presented >= 75, "at least 75 frames are presented in 3 seconds");
	Check(dropped <= 5, "at most 5 frames are dropped");
	Check(presented + dropped <= handoffs + 2, "no frame is counted twice");
	Check(after.delay_ms < 50.0, "the mean delay from pickup to present is under 50 ms");

	// Recovery: tear the presenter down and build it again on the same window.
	stage.rebuild();
	PumpFor(1500);
	const StatsSnapshot rebuilt = stage.stats();
	const uint64_t presented_after_rebuild = rebuilt.presented - after.presented;
	const std::string last_error = stage.lastError();
	std::snprintf(line, sizeof(line), "after rebuild: %llu frames presented in 1.5 seconds, last error: \"%s\"",
		      (unsigned long long)presented_after_rebuild, last_error.c_str());
	Line(line);
	Check(presented_after_rebuild >= 30, "at least 30 frames are presented in the 1.5 seconds after a rebuild");
	Check(last_error.empty(), "the output reports no error after the rebuild");

	{
		StopWatchdog watchdog;
		stage.stop();
	}
	uint8_t bgra[4] = {0, 0, 0, 0};
	const bool read = stage.presenter().readPixel(8, 8, bgra);
	std::snprintf(line, sizeof(line), "pixel (8,8): B=%d G=%d R=%d", bgra[0], bgra[1], bgra[2]);
	Line(line);
	Check(read && Near(bgra[0], 64) && Near(bgra[1], 128) && Near(bgra[2], 192),
	      "the frame copied for presenting has the pattern's background colour (B 64, G 128, R 192)");

	// Stop during work: a resize and a rebuild are pending or running when stop() is called. The
	// first round calls stop() directly; the others first let the output thread get into the work
	// for 1 to 9 ms while this (the window's) thread does not process messages.
	bool restarted = true;
	uint64_t stop_ms = 0;
	for (DWORD round = 0; round < 10 && restarted; ++round) {
		restarted = stage.start(hwnd, &error);
		if (!restarted) {
			Line(("output error: " + error).c_str());
			break;
		}
		PumpFor(200);
		StopWatchdog watchdog;
		stage.resize(round % 2 ? 480 : 560, round % 2 ? 270 : 315);
		stage.rebuild();
		if (round)
			Sleep(round);
		const uint64_t stop_start = NowNs();
		stage.stop();
		const uint64_t ms = (NowNs() - stop_start) / 1'000'000ull;
		if (ms > stop_ms)
			stop_ms = ms;
	}
	Check(restarted, "the output starts again after each stop");
	std::snprintf(line, sizeof(line), "stop during a resize and a rebuild: longest of 10 rounds %llu ms",
		      (unsigned long long)stop_ms);
	Line(line);
	Check(stop_ms < 2000, "stop() during a resize and a rebuild returns within 2 seconds");

	// The test pattern at 60 fps for 3 seconds. A frame arrives every second engine tick, so a frame
	// published two ticks late reaches the output together with its successor, and the output, which
	// takes only the newest, drops it. That drop is printed but not yet required to be 0: a later plan
	// replaces the newest-only rule.
	if (restarted) {
		const bool started_60 = stage.start(hwnd, &error);
		if (!started_60)
			Line(("output error: " + error).c_str());
		Check(started_60, "the output starts for the 60 fps run");
		engine.setTestPattern(640, 360, 60);
		w = 0;
		h = 0;
		for (int i = 0; i < 150 && !engine.sourceSize(&w, &h); ++i)
			PumpFor(20);
		PumpFor(500); // settle
		const uint64_t handoffs_60_before = engine.tap().handoffs();
		const IFrameSource::SourceLoss loss_60_before = engine.frames().loss();
		const StatsSnapshot before_60 = stage.stats();
		PumpFor(3000);
		const uint64_t handoffs_60 = engine.tap().handoffs() - handoffs_60_before;
		const IFrameSource::SourceLoss loss_60 = engine.frames().loss();
		const StatsSnapshot after_60 = stage.stats();
		const uint64_t presented_60 = after_60.presented - before_60.presented;
		const uint64_t dropped_60 = after_60.dropped - before_60.dropped;
		const uint64_t skipped_60 = loss_60.skipped - loss_60_before.skipped;
		std::snprintf(line, sizeof(line),
			      "60 fps, 3 seconds: %llu frames handed off, %llu presented, %llu dropped by the output, %.1f fps, "
			      "jitter %.2f ms, delay %.2f ms, frame tap: %llu skipped, %llu late, %llu upstream gaps",
			      (unsigned long long)handoffs_60, (unsigned long long)presented_60,
			      (unsigned long long)dropped_60, after_60.fps, after_60.jitter_ms, after_60.delay_ms,
			      (unsigned long long)skipped_60, (unsigned long long)(loss_60.late - loss_60_before.late),
			      (unsigned long long)(loss_60.upstream_gaps - loss_60_before.upstream_gaps));
		Line(line);
		std::snprintf(line, sizeof(line), "60 fps: the output dropped none: %s (printed, not required yet)",
			      dropped_60 == 0 ? "yes" : "no");
		Line(line);
		Check(w == 640 && h == 360 && handoffs_60 >= 170 && handoffs_60 <= 190,
		      "about 180 frames are handed off in 3 seconds at 60 fps");
		Check(skipped_60 == 0, "the frame tap skips no frame at 60 fps");
		const uint64_t accounted = presented_60 + dropped_60;
		Check(accounted + 2 >= handoffs_60 && accounted <= handoffs_60 + 2,
		      "at 60 fps, frames presented plus dropped by the output equal the frames handed off (within 2)");
		StopWatchdog watchdog;
		stage.stop();
	}

	engine.clearCapture();
	engine.stop();
	DestroyWindow(hwnd);
	return Finish();
}

} // namespace yavcu
