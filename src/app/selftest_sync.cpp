// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_sync.h"
#include <cstdio>
#include <string>
#include "app/selftest_common.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/output_stage.h"

namespace yavcu {

using selftest::Check;
using selftest::Line;
using selftest::PumpFor;

namespace {

struct Mode {
	const char *name;
	GenerationKind kind;
	int multiplier;
};

} // namespace

void CheckSyncMark(OutputStage &stage, Engine &engine)
{
	Line("The sync test's mark on the output stage: the test pattern with sound at 30 fps and 640x360");
	engine.setTestPattern(640, 360, 30, true);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == 640 && h == 360); ++i)
		PumpFor(20);
	engine.setCanvasSize(640, 360);
	const Mode modes[] = {{"off", GenerationKind::Off, 0},
			      {"x2", GenerationKind::AmdX2, 0},
			      {"Adaptive", GenerationKind::Adaptive, 0},
			      {"x3", GenerationKind::Adaptive, 3}};
	for (const Mode &mode : modes) {
		stage.setGeneration(mode.kind, 0, mode.multiplier);
		bool active = mode.kind == GenerationKind::Off;
		for (int waited = 0; !active && waited <= 10000; waited += 20) {
			PumpFor(20);
			active = stage.frameGenerationActive();
		}
		char line[400];
		if (!active) {
			std::snprintf(line, sizeof(line), "sync mark, %s: frame generation did not start (not judged): %s", mode.name,
				      stage.frameGenerationError().c_str());
			Line(line);
			continue;
		}
		PumpFor(1000);
		stage.watchSyncMark();
		const bool armed = engine.tap().armSyncMark();
		OutputStage::SyncSeen seen;
		for (int waited = 0; waited <= 2500; waited += 20) {
			PumpFor(20);
			seen = stage.syncSeen();
			if (seen.display_ns || seen.missed)
				break;
		}
		const FrameTap::SyncMark mark = engine.tap().syncMark();
		stage.stopSyncWatch();
		engine.tap().cancelSyncMark();
		std::snprintf(line, sizeof(line),
			      "sync mark, %s: armed %s, frame - beep %.1f ms, beep done %s, gray frame picked up %s, present %u, "
			      "screen time %s, display - pickup %.1f ms, missed %s, gray level %d",
			      mode.name, armed ? "yes" : "no",
			      mark.frame_ns >= mark.beep_ns && mark.beep_ns ? (double)(mark.frame_ns - mark.beep_ns) / 1e6 : -1.0,
			      mark.beep_done ? "yes" : "no", seen.pickup_ns ? "yes" : "no", seen.present_count,
			      seen.display_ns ? "yes" : "no",
			      seen.display_ns && seen.pickup_ns ? ((double)seen.display_ns - (double)seen.pickup_ns) / 1e6 : -1.0,
			      seen.missed ? "yes" : "no", seen.gray_level);
		Line(line);
		const std::string name = std::string("sync mark, ") + mode.name + ": ";
		Check(armed && mark.beep_ns && mark.frame_ns >= mark.beep_ns && mark.frame_ns - mark.beep_ns <= 34'000'000,
		      name + "the gray frame is the first at or after the beep's time (within one frame interval)");
		Check(seen.pickup_ns && seen.present_count && seen.display_ns && !seen.missed,
		      name + "the gray frame's present and its time on the screen are measured");
		// The screen time is of a present after the marked frame's pickup, within a quarter of a second (a later present
		// counted by mistake, or a time from another clock, would not fit).
		Check(seen.pickup_ns && seen.display_ns > seen.pickup_ns && seen.display_ns - seen.pickup_ns <= 250'000'000,
		      name + "the gray frame reaches the screen after its pickup, within 250 ms");
		if (mode.kind == GenerationKind::Off)
			Check(seen.gray_level >= 45 && seen.gray_level <= 51, name + "the marked picture is gray (48 within 3)");
	}
	stage.setGeneration(GenerationKind::Off, 0);
	PumpFor(300);
	engine.setTestPattern(640, 360, 30);
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == 640 && h == 360); ++i)
		PumpFor(20);
}

} // namespace yavcu
