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

	// The main stage's counts are taken from before the preview stage starts to after it has started and run (opening is inside
	// the judged period), and from before it stops to after it is destroyed and the preview source is off (closing is inside it).
	uint64_t close_handoffs_before = 0, close_skipped_before = 0;
	StatsSnapshot close_before;
	bool close_before_taken = false;
	engine.setPreviewFrames(true);
	{
		const uint64_t open_handoffs_before = tap.handoffs();
		const IFrameSource::SourceLoss open_loss_before = tap.loss();
		const StatsSnapshot open_main_before = main_stage.stats();
		OutputStage preview_stage(engine.previewFrames(), std::make_unique<D3D11Presenter>());
		preview_stage.setRenderer(main_stage.rendererInUse()); // the preview follows the main window (plan 16)
		std::string error;
		const bool started = preview_stage.start(hwnd, &error);
		if (!started)
			Line("preview output error: " + error);
		Check(started, "the preview's output stage starts on the preview source");
		if (started) {
			Check(preview_stage.rendererInUse() == main_stage.rendererInUse(),
			      "the preview's output runs on the main window's renderer");
			PumpFor(500);
			// The preview stage's own figures start here, once it runs (the first frames are its start-up).
			const uint64_t handoffs_before = tap.handoffs();
			const StatsSnapshot preview_before = preview_stage.stats();
			PumpFor(2000);
			const StatsSnapshot main_after = main_stage.stats();
			const StatsSnapshot preview_after = preview_stage.stats();
			const uint64_t open_handoffs = tap.handoffs() - open_handoffs_before;
			const uint64_t handoffs = tap.handoffs() - handoffs_before;
			const uint64_t skipped = tap.loss().skipped - open_loss_before.skipped;
			const uint64_t preview_presented = preview_after.presented - preview_before.presented;
			const uint64_t main_presented = main_after.presented - open_main_before.presented;
			const uint64_t main_dropped = main_after.dropped - open_main_before.dropped;
			const uint64_t main_limited = main_after.limited - open_main_before.limited;
			const uint64_t main_sum = main_presented + main_dropped + main_limited;
			std::snprintf(line, sizeof(line),
				      "preview open on the 30 fps pattern: %llu frames handed off by the tap in the 2 s the preview stage is judged "
				      "on, it presented %llu (%llu dropped); from before its start to after those 2 s (%llu handed off) the main "
				      "stage presented %llu, held back %llu, dropped %llu; %llu skipped by the tap",
				      (unsigned long long)handoffs, (unsigned long long)preview_presented,
				      (unsigned long long)(preview_after.dropped - preview_before.dropped), (unsigned long long)open_handoffs,
				      (unsigned long long)main_presented, (unsigned long long)main_limited, (unsigned long long)main_dropped,
				      (unsigned long long)skipped);
			Line(line);
			Check(handoffs >= 53 && preview_presented * 100 >= handoffs * 85,
			      "the preview stage presents the frames of the preview source (at least 85 % in 2 s)");
			Check(main_sum + 2 >= open_handoffs && main_sum <= open_handoffs + 2 && main_dropped <= 1,
			      "with the preview open the main stage still takes every frame, from before the preview started");
			close_handoffs_before = tap.handoffs();
			close_skipped_before = tap.skipped();
			close_before = main_stage.stats();
			close_before_taken = true;
			preview_stage.stop();
		}
	} // the preview stage is destroyed before its source is turned off
	engine.setPreviewFrames(false);
	DestroyWindow(hwnd);
	if (!close_before_taken) {
		close_handoffs_before = tap.handoffs();
		close_skipped_before = tap.skipped();
		close_before = main_stage.stats();
	}
	PumpFor(1500);
	const StatsSnapshot after = main_stage.stats();
	const uint64_t handoffs = tap.handoffs() - close_handoffs_before;
	const uint64_t skipped = tap.skipped() - close_skipped_before;
	const uint64_t presented = after.presented - close_before.presented;
	std::snprintf(line, sizeof(line),
		      "preview closed, from before its stop to 1.5 s after it is destroyed: %llu frames handed off by the tap, the main stage "
		      "presented %llu, dropped %llu, %llu skipped by the tap",
		      (unsigned long long)handoffs, (unsigned long long)presented,
		      (unsigned long long)(after.dropped - close_before.dropped), (unsigned long long)skipped);
	Line(line);
	Check(presented >= 41 && skipped == 0 && after.dropped - close_before.dropped <= 1,
	      "closing the preview costs the main stage no frame");
}

} // namespace yavcu::selftest
