// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_renderer.h"
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/clock.h"
#include "core/renderer.h"
#include "output/d3d11_presenter.h"
#include "output/output_stage.h"

namespace yavcu {
namespace {

using selftest::Check;
using selftest::Line;
using selftest::PumpFor;

// Waits at most timeout_ms until the stage has built more than `builds` times.
bool WaitForBuilds(OutputStage &stage, uint64_t builds, unsigned long timeout_ms)
{
	const uint64_t start = NowNs();
	while (stage.buildCount() <= builds) {
		if (NowNs() - start >= (uint64_t)timeout_ms * 1'000'000ull)
			return false;
		PumpFor(20);
	}
	return true;
}

// Takes every fallback the stage holds; *last gets the last reason.
int TakeFallbacks(OutputStage &stage, std::string *last)
{
	int count = 0;
	std::string reason;
	while (stage.takeRendererFallback(&reason)) {
		++count;
		*last = reason;
	}
	return count;
}

uint64_t PresentedIn(OutputStage &stage, unsigned long ms)
{
	const uint64_t before = stage.stats().presented;
	PumpFor(ms);
	return stage.stats().presented - before;
}

bool InUse(OutputStage &stage, Renderer renderer)
{
	return stage.rendererInUse() == renderer && std::string(stage.apiName()) == RendererName(renderer);
}

} // namespace

void CheckRendererFallback(IFrameSource &frames, HINSTANCE instance, Renderer renderer)
{
	const std::string name = RendererName(renderer);
	Line("renderer fallback (plan 16) on " + name);
	WNDCLASSW wc = {};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = instance;
	wc.lpszClassName = L"YavcuSelfTestRenderer";
	RegisterClassW(&wc);
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU self-test renderer", WS_POPUP, 720, 460, 640, 360,
				    nullptr, nullptr, instance, nullptr);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	OutputStage stage(frames, std::make_unique<D3D11Presenter>());
	std::mutex texts_mutex;
	std::vector<std::string> texts;
	stage.setLog([&](const std::string &text) {
		{
			std::lock_guard<std::mutex> lock(texts_mutex);
			texts.push_back(text);
		}
		Line("renderer output log: " + text);
	});

	// 1. The renderer fails at its device: the output starts on Direct3D 11 and gives the reason once.
	stage.failRendererForCheck(RendererFailPoint::Device);
	stage.setRenderer(renderer);
	std::string error;
	const bool started = stage.start(hwnd, &error);
	Check(started, "the output starts while " + name + " is made to fail at its device");
	if (!started) {
		Line("renderer output error: " + error);
		DestroyWindow(hwnd);
		return;
	}
	const uint64_t presented1 = PresentedIn(stage, 1000);
	std::string reason1;
	const int fallbacks1 = TakeFallbacks(stage, &reason1);
	Line("device failure: in use " + std::string(stage.apiName()) + ", fallbacks " + std::to_string(fallbacks1) + " (\"" +
	     reason1 + "\"), " + std::to_string(presented1) + " frames presented in 1 s");
	Check(InUse(stage, Renderer::D3D11), "device failure: the output runs on Direct3D 11");
	const std::string device_reason = name + " was made to fail by a check (0x80004005)";
	Check(fallbacks1 == 1 && reason1 == device_reason, "device failure: one fallback, with the reason \"" + device_reason + "\"");
	Check(presented1 >= 20, "device failure: frames are presented (at least 20 in 1 second)");

	// 2. Chosen again without the failure: the renderer, and no fallback.
	stage.failRendererForCheck(RendererFailPoint::None);
	uint64_t builds = stage.buildCount();
	stage.setRenderer(renderer);
	const bool rebuilt2 = WaitForBuilds(stage, builds, 3000);
	const uint64_t presented2 = PresentedIn(stage, 1000);
	std::string reason2;
	const int fallbacks2 = TakeFallbacks(stage, &reason2);
	Line("chosen again: built " + std::string(rebuilt2 ? "yes" : "no") + ", in use " + stage.apiName() + ", fallbacks " +
	     std::to_string(fallbacks2) + ", " + std::to_string(presented2) + " frames presented in 1 s");
	Check(rebuilt2 && InUse(stage, renderer) && fallbacks2 == 0,
	      "chosen again without the failure: the output runs on " + name + " and reports no fallback");
	Check(presented2 >= 20, "chosen again: frames are presented (at least 20 in 1 second)");

	// 3 and 4 are Direct3D 12's only (plan 19 decision 5): Direct3D 10 opens the capture's frames on its Direct3D 11 device.
	if (renderer == Renderer::D3D12) {
		// 3. Direct3D 12 builds but cannot open the frames: built again on Direct3D 11 at once (two builds), one fallback.
		stage.failRendererForCheck(RendererFailPoint::Frames);
		builds = stage.buildCount();
		stage.setRenderer(Renderer::D3D12);
		const bool rebuilt3 = WaitForBuilds(stage, builds + 1, 4000);
		const uint64_t presented3 = PresentedIn(stage, 1000);
		std::string reason3;
		const int fallbacks3 = TakeFallbacks(stage, &reason3);
		const std::string last_error = stage.lastError();
		Line("frames failure: built twice " + std::string(rebuilt3 ? "yes" : "no") + ", in use " + stage.apiName() +
		     ", fallbacks " + std::to_string(fallbacks3) + " (\"" + reason3 + "\"), " + std::to_string(presented3) +
		     " frames presented in 1 s, last error \"" + last_error + "\"");
		Check(rebuilt3 && InUse(stage, Renderer::D3D11), "frames failure: the output is built again on Direct3D 11");
		Check(fallbacks3 == 1 &&
			      reason3 == "The capture's frames could not be opened on Direct3D 12: a check made it fail (0x80004005)",
		      "frames failure: one fallback, with the reason about the capture's frames");
		Check(presented3 >= 20, "frames failure: frames are presented on Direct3D 11 (at least 20 in 1 second)");
		Check(last_error.empty(), "frames failure: no error remains once frames are presented on Direct3D 11");

		// 4. A rebuild, as after a device loss, stays on Direct3D 11: the frames are known not to open on Direct3D 12 (plan
		// decision 2).
		builds = stage.buildCount();
		stage.rebuild();
		const bool rebuilt4 = WaitForBuilds(stage, builds, 3000);
		PumpFor(500);
		std::string reason4;
		const int fallbacks4 = TakeFallbacks(stage, &reason4);
		Check(rebuilt4 && InUse(stage, Renderer::D3D11) && fallbacks4 == 0,
		      "a rebuild after the frames failure stays on Direct3D 11 and reports no new fallback");
	}

	stage.failRendererForCheck(RendererFailPoint::None);
	stage.stop();
	int fallback_lines = 0;
	{
		std::lock_guard<std::mutex> lock(texts_mutex);
		for (const std::string &t : texts)
			fallback_lines += t.rfind(name + " could not be used; the output uses Direct3D 11. Reason: ", 0) == 0 ? 1 : 0;
	}
	const int fallbacks = renderer == Renderer::D3D12 ? 2 : 1;
	Check(fallback_lines == fallbacks, renderer == Renderer::D3D12
						   ? "the log has one line for each of the two fallbacks, with its reason"
						   : "the log has one line for the fallback, with its reason");
	DestroyWindow(hwnd);
}

} // namespace yavcu
