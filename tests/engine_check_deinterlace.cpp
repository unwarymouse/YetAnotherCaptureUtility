// SPDX-License-Identifier: GPL-2.0-or-later
// The engine check's deinterlacing sections (plan 26; engine_check_deinterlace.h).
#include "engine_check_deinterlace.h"
#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>
#include "core/deinterlace.h"
#include "core/frame_message.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "engine_check_common.h"

using yavcu::DeinterlaceMode;
using yavcu::FieldOrder;

namespace {

// What the tap published while the check consumed it for `ms`: the messages, and the growth of the tap's counters.
struct Run {
	std::vector<yavcu::FrameMessage> messages;
	uint64_t skipped = 0;
	uint64_t cancelled = 0;
	uint64_t gaps = 0;
};

void Drain(yavcu::FrameTap &tap)
{
	yavcu::FrameMessage m;
	while (tap.pop(&m)) {
	}
}

Run Consume(yavcu::FrameTap &tap, DWORD ms)
{
	Run run;
	const yavcu::IFrameSource::SourceLoss before = tap.loss();
	const DWORD start = GetTickCount();
	yavcu::FrameMessage m;
	while (GetTickCount() - start < ms) {
		while (tap.pop(&m))
			run.messages.push_back(m);
		Sleep(2);
	}
	const yavcu::IFrameSource::SourceLoss after = tap.loss();
	run.skipped = after.skipped - before.skipped;
	run.cancelled = after.cancelled - before.cancelled;
	run.gaps = after.upstream_gaps - before.upstream_gaps;
	return run;
}

// The interlaced pattern at 640x360 and 30 fps on a 640x360 canvas, with `mode` and `order`, settled for 300 ms.
void Start(yavcu::Engine &engine, yavcu::FrameTap &tap, DeinterlaceMode mode, FieldOrder order, bool with_audio = false)
{
	engine.setDeinterlace(mode, order);
	yavcu::TestPatternMotion motion;
	motion.interlaced = true;
	engine.setTestPattern(640, 360, 30, with_audio, motion);
	engine.setCanvasSize(640, 360);
	WaitFor([&] {
		uint32_t w = 0, h = 0;
		return engine.sourceSize(&w, &h) && w == 640 && h == 360;
	}, 3000);
	WaitFor([&] { Drain(tap); return false; }, 300);
}

} // namespace

void CheckDeinterlaceOneField(yavcu::Engine &engine, yavcu::FrameTap &tap)
{
	std::printf("deinterlacing, one field (plan 26)\n");
	const DWORD section_start = GetTickCount();
	// The choice reaches the source, and a new source gets it too.
	Start(engine, tap, DeinterlaceMode::Yadif, FieldOrder::Bottom);
	DeinterlaceMode mode = DeinterlaceMode::Off;
	FieldOrder order = FieldOrder::Top;
	const bool read = engine.deinterlaceForCheck(&mode, &order);
	std::printf("the source's mode after Yadif, bottom first: %s, %s\n", yavcu::DeinterlaceModeName(mode),
		    yavcu::FieldOrderIniValue(order));
	Check(read && mode == DeinterlaceMode::Yadif && order == FieldOrder::Bottom,
	      "a new test pattern source gets the deinterlacing chosen before it (Yadif, bottom field first)");
	engine.setDeinterlace(DeinterlaceMode::Discard, FieldOrder::Top);
	Check(engine.deinterlaceForCheck(&mode, &order) && mode == DeinterlaceMode::Discard && order == FieldOrder::Top,
	      "a choice reaches the running source at once (Discard, top field first)");

	// Off and each one-field mode: one picture per source frame (30 fps for 1.5 s: about 45), nothing skipped or cancelled.
	for (const DeinterlaceMode m : {DeinterlaceMode::Off, DeinterlaceMode::Discard, DeinterlaceMode::Blend, DeinterlaceMode::Linear,
					DeinterlaceMode::Yadif}) {
		Start(engine, tap, m, FieldOrder::Top);
		const uint64_t fields_before = tap.secondFieldsForCheck();
		const Run run = Consume(tap, 1500);
		const uint64_t fields = tap.secondFieldsForCheck() - fields_before;
		std::printf("%s: %zu frames in 1.5 s, %llu second fields, %llu skipped, %llu cancelled, %llu upstream gaps\n",
			    yavcu::DeinterlaceModeName(m), run.messages.size(), (unsigned long long)fields, (unsigned long long)run.skipped,
			    (unsigned long long)run.cancelled, (unsigned long long)run.gaps);
		Check(run.messages.size() >= 40 && run.messages.size() <= 50 && fields == 0 && run.skipped == 0 && run.cancelled == 0 &&
			      run.gaps <= 2,
		      (std::string(yavcu::DeinterlaceModeName(m)) +
		       ": one picture per source frame (40 to 50 in 1.5 s at 30 fps), no second field, nothing skipped or cancelled, at "
		       "most 2 upstream gaps")
			      .c_str());
	}
	engine.setDeinterlace(DeinterlaceMode::Off, FieldOrder::Top);
	std::printf("deinterlacing, one field: %lu ms\n", GetTickCount() - section_start);
}
