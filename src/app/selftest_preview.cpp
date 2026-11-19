// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_preview.h"
#include <windows.h>
#include <cstdio>
#include <memory>
#include <string>
#include "app/selftest_common.h"
#include "core/frame_message.h"
#include "core/frame_stats.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/d3d11_presenter.h"
#include "output/output_stage.h"

namespace yavcu::selftest {

void CheckPreviewStage(Engine &engine, OutputStage &main_stage)
{
	char line[512];
	FrameTap &tap = engine.tap();

	// A window of its own, like the self-test's: the same class, no activation.
	WNDCLASSW wc = {};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"YavcuSelfTest";
	RegisterClassW(&wc); // the self-test has registered it already; that is not an error here
	HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"YAVCU self-test preview", WS_POPUP, 720, 60, 320,
				    180, nullptr, nullptr, wc.hInstance, nullptr);
	Check(hwnd != nullptr, "the preview check's window is created");
	if (!hwnd)
		return;
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);

	engine.setPreviewFrames(true);
	{
		OutputStage preview_stage(engine.previewFrames(), std::make_unique<D3D11Presenter>());
		std::string error;
		const bool started = preview_stage.start(hwnd, &error);
		if (!started)
			Line("preview output error: " + error);
		Check(started, "the preview's output stage starts on the preview source");
		if (started) {
			PumpFor(500);
			const uint64_t handoffs_before = tap.handoffs();
			const IFrameSource::SourceLoss loss_before = tap.loss();
			const StatsSnapshot main_before = main_stage.stats();
			const StatsSnapshot preview_before = preview_stage.stats();
			PumpFor(3000);
			const StatsSnapshot main_after = main_stage.stats();
			const StatsSnapshot preview_after = preview_stage.stats();
			const uint64_t handoffs = tap.handoffs() - handoffs_before;
			const uint64_t skipped = tap.loss().skipped - loss_before.skipped;
			const uint64_t preview_presented = preview_after.presented - preview_before.presented;
			const uint64_t main_presented = main_after.presented - main_before.presented;
			const uint64_t main_dropped = main_after.dropped - main_before.dropped;
			const uint64_t main_limited = main_after.limited - main_before.limited;
			const uint64_t main_sum = main_presented + main_dropped + main_limited;
			std::snprintf(line, sizeof(line),
				      "preview open on the 30 fps pattern, 3 s: %llu frames handed off by the tap; the preview stage presented %llu "
				      "(%llu dropped); the main stage presented %llu, held back %llu, dropped %llu; %llu skipped by the tap",
				      (unsigned long long)handoffs, (unsigned long long)preview_presented,
				      (unsigned long long)(preview_after.dropped - preview_before.dropped), (unsigned long long)main_presented,
				      (unsigned long long)main_limited, (unsigned long long)main_dropped, (unsigned long long)skipped);
			Line(line);
			Check(handoffs >= 80 && preview_presented * 100 >= handoffs * 85,
			      "the preview stage presents the frames of the preview source (at least 85 % in 3 s)");
			Check(main_sum + 2 >= handoffs && main_sum <= handoffs + 2 && main_dropped <= 1,
			      "with the preview open the main stage still takes every frame");
			preview_stage.stop();
		}
	} // the preview stage is destroyed before its source is turned off
	engine.setPreviewFrames(false);
	DestroyWindow(hwnd);

	const uint64_t handoffs_before = tap.handoffs();
	const uint64_t skipped_before = tap.skipped();
	const StatsSnapshot before = main_stage.stats();
	PumpFor(2000);
	const StatsSnapshot after = main_stage.stats();
	const uint64_t handoffs = tap.handoffs() - handoffs_before;
	const uint64_t skipped = tap.skipped() - skipped_before;
	const uint64_t presented = after.presented - before.presented;
	std::snprintf(line, sizeof(line),
		      "preview closed, 2 s: %llu frames handed off by the tap, the main stage presented %llu, dropped %llu, %llu skipped by "
		      "the tap",
		      (unsigned long long)handoffs, (unsigned long long)presented, (unsigned long long)(after.dropped - before.dropped),
		      (unsigned long long)skipped);
	Line(line);
	Check(presented >= 55 && skipped == 0 && after.dropped - before.dropped <= 1, "closing the preview costs the main stage no frame");
}

} // namespace yavcu::selftest
