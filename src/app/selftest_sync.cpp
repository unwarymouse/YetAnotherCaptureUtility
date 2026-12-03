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
		// Off first, until the mode before has stopped (bug sweep 5's D9): frameGenerationActive() is true for any kind, so the
		// wait below could read the mode before's true at its first poll and judge the next mode's mark on that mode's presents.
		stage.setGeneration(GenerationKind::Off, 0);
		bool stopped = !stage.frameGenerationActive();
		for (int waited = 0; !stopped && waited <= 2000; waited += 20) {
			PumpFor(20);
			stopped = !stage.frameGenerationActive();
		}
		stage.setGeneration(mode.kind, 0, mode.multiplier);
		bool active = mode.kind == GenerationKind::Off;
		for (int waited = 0; !active && waited <= 10000; waited += 20) {
			PumpFor(20);
			active = stage.frameGenerationActive();
		}
		char line[400];
		const std::string name = std::string("sync mark, ") + mode.name + ": ";
		if (!stopped)
			Check(false, name + "the mode before it stops within 2 s of Off");
		if (!active) {
			// AMD's x2 is not judged (it needs AMD's runtime); the program's own generator (Adaptive, x3) runs on every renderer
			// the self-test runs, so its not starting is a failure (bug sweep 5's D9: it was not judged either).
			std::snprintf(line, sizeof(line), "sync mark, %s: frame generation did not start (%s): %s", mode.name,
				      mode.kind == GenerationKind::Adaptive ? "judged" : "not judged", stage.frameGenerationError().c_str());
			Line(line);
			if (mode.kind == GenerationKind::Adaptive)
				Check(false, name + "frame generation starts within 10 s");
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
