// SPDX-License-Identifier: GPL-2.0-or-later
// Adaptive frame generation on the output stage (moved out of selftest_framegen.cpp in plan 9; plan 9 adds x3 and x4).
#include "app/selftest_adaptive.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "app/selftest_common.h"
#include "core/adaptive.h"
#include "engine/engine.h"
#include "output/output_stage.h"

namespace yavcu {
namespace {

using namespace selftest;

constexpr uint32_t kAdaptiveW = 1280;
constexpr uint32_t kAdaptiveH = 720;
constexpr uint32_t kGameStep = 24; // the bar's step per game frame
constexpr int kProbeRow = 540;     // a row through the pattern's bar (it fills the lower half)

// What the records of one scenario show.
struct AdaptiveFigures {
	uint64_t presents = 0;
	uint64_t made = 0;
	uint64_t real = 0;
	uint64_t held = 0;    // presents of the same picture as the one before
	uint64_t hitches = 0;
	uint64_t checked = 0; // presents whose bar was compared with its place
	double worst = 0.0;   // the largest distance from that place, pixels
	// The timing: consecutive presents' frame times and, where display timing saw both, their screen times, against one
	// refresh (the largest difference, ms).
	uint64_t frame_pairs = 0;
	uint64_t frame_off = 0;   // frame-time intervals more than 0.5 ms from a whole number of refreshes
	uint64_t frame_multi = 0; // frame-time intervals of two refreshes or more (the swap chain signalled a refresh late)
	double worst_frame_ms = 0.0; // the largest distance of a frame-time interval from a whole number of refreshes
	double late_max_ms = 0.0;    // the latest the output thread woke for a refresh (the wake minus the refresh time)
	uint64_t screen_pairs = 0;
	uint64_t screen_off = 0;
	double worst_screen_ms = 0.0;
	uint64_t screen_counted = 0; // the screen intervals the stage counted as the screen times arrived (the live check's count)
	// The steps: consecutive new pictures whose bar step was compared with the step their two moments call for.
	uint64_t steps = 0;
	double worst_step = 0.0;
	double delay_before_hitch_ms = -1.0; // D at the last present before the first hitch
	double delay_after_hitch_ms = -1.0;  // the largest D from the first hitch on
	double longest_wait_ms = -1.0;       // the longest wait a new frame's arrival made for D (the hitch's, in its scenario)
	double median_wait_ms = -1.0;        // the median of those waits: the game's regular wait
	uint64_t moment_back = 0;            // presents whose moment is before the previous present's (never expected)
	uint64_t hitches_real = 0;           // presents of a hitch that showed a real frame as it is (the last picture held)
	// What the output thread pays per captured picture: the time acquire() took (the copy out of the ring and the start of
	// the comparison with the previous picture, which is not waited for).
	std::size_t acquires = 0;
	double acquire_median_ms = 0.0;
	double acquire_max_ms = 0.0;
	// Repeat results not back yet at a present: the most, and the presents with at least one.
	uint32_t pending_max = 0;
	uint64_t pending_presents = 0;
};

// The figures of one scenario's records (refresh_ms: one monitor refresh).
//
// The bar's place for a present: its pair's bar positions (the kept frames' records, by capture time) mixed by the present's
// t. The bar's step from one new picture to the next is compared with the step the two moments shown call for: the bar at
// a moment is interpolated by capture time between the two kept frames around it (a real frame's moment is its capture
// time), so the snap to a real frame, D's change and the jitter of the capture times are in the expected step and only the
// pictures' own error is left; a t that does not follow the capture times is not. Pairs across the bar's wrap at the right
// edge (a jump of more than two steps) are left out. The timing: consecutive presents' frame times lie whole refreshes apart
// (a moment taken late does not), and their screen times one refresh apart (a missed refresh; printed only).
AdaptiveFigures Analyse(const OutputStage::AdaptiveRecords &records, double refresh_ms)
{
	std::map<uint64_t, double> bar_at; // every kept frame by capture time; -1 where its row was not read
	AdaptiveFigures a;
	a.screen_counted = records.screen_interval_ms.size();
	std::vector<double> waits;
	for (const OutputStage::AdaptiveFrameRecord &f : records.frames) {
		bar_at[f.capture_ns] = f.probe_x;
		a.longest_wait_ms = std::max(a.longest_wait_ms, f.wait_ms);
		if (f.wait_ms >= 0.0)
			waits.push_back(f.wait_ms);
	}
	if (!waits.empty()) {
		std::sort(waits.begin(), waits.end());
		a.median_wait_ms = waits[waits.size() / 2];
	}
	auto bar_of_pair = [&](uint64_t capture_ns, double *x) {
		const auto it = bar_at.find(capture_ns);
		if (it == bar_at.end() || it->second < 0.0)
			return false;
		*x = it->second;
		return true;
	};
	// The bar at moment s, from the two kept frames around it (both read, no wrap between them).
	auto bar_at_moment = [&](uint64_t s, double *x) {
		const auto next = bar_at.lower_bound(s);
		if (next != bar_at.end() && next->first == s) {
			*x = next->second;
			return next->second >= 0.0;
		}
		if (next == bar_at.end() || next == bar_at.begin())
			return false;
		const auto previous = std::prev(next);
		if (previous->second < 0.0 || next->second < 0.0 || std::fabs(next->second - previous->second) > 2.0 * kGameStep)
			return false;
		*x = previous->second + (next->second - previous->second) * (double)(s - previous->first) /
						 (double)(next->first - previous->first);
		return true;
	};
	bool have_previous = false;
	double previous_x = 0.0;
	double previous_expected = 0.0;
	bool hitch_seen = false;
	bool have_moment = false;
	uint64_t last_moment_ns = 0;
	const OutputStage::AdaptivePresentRecord *last = nullptr;
	for (const OutputStage::AdaptivePresentRecord &p : records.presents) {
		++a.presents;
		if (p.kind == AdaptiveKind::Between)
			++a.made;
		else if (p.kind == AdaptiveKind::Real)
			++a.real;
		if (!p.new_picture)
			++a.held;
		if (p.kind != AdaptiveKind::Nothing) {
			if (have_moment && p.moment_ns < last_moment_ns)
				++a.moment_back;
			have_moment = true;
			last_moment_ns = p.moment_ns;
		}
		if (p.hitch) {
			++a.hitches;
			if (p.kind == AdaptiveKind::Real)
				++a.hitches_real;
			hitch_seen = true;
		}
		if (hitch_seen)
			a.delay_after_hitch_ms = std::max(a.delay_after_hitch_ms, p.delay_ms);
		else
			a.delay_before_hitch_ms = p.delay_ms;
		a.pending_max = std::max(a.pending_max, p.pending);
		a.late_max_ms = std::max(a.late_max_ms, p.late_ms);
		if (p.pending)
			++a.pending_presents;
		if (last) {
			++a.frame_pairs;
			// A frame time is the time of the refresh its present is for: the intervals are whole refreshes, more than one when the
			// swap chain signalled a refresh late (after a present the compositor held).
			const double interval = (double)(p.frame_ns - last->frame_ns) / 1e6;
			const double refreshes = refresh_ms > 0.0 ? std::max(1.0, std::round(interval / refresh_ms)) : 1.0;
			const double frame_off = std::fabs(interval - refreshes * refresh_ms);
			a.worst_frame_ms = std::max(a.worst_frame_ms, frame_off);
			if (frame_off > 0.5)
				++a.frame_off;
			if (refreshes >= 2.0)
				++a.frame_multi;
			if (p.display_ns && last->display_ns) {
				++a.screen_pairs;
				const double screen_off = std::fabs((double)(p.display_ns - last->display_ns) / 1e6 - refresh_ms);
				a.worst_screen_ms = std::max(a.worst_screen_ms, screen_off);
				if (screen_off > 0.5)
					++a.screen_off;
			}
		}
		last = &p;
		double xa = 0.0, xb = 0.0;
		const bool shown = p.kind != AdaptiveKind::Nothing && p.new_picture && p.probe_x >= 0.0;
		if (shown && bar_of_pair(p.a_capture_ns, &xa) && bar_of_pair(p.b_capture_ns, &xb) && std::fabs(xb - xa) <= 2.0 * kGameStep) {
			a.worst = std::max(a.worst, std::fabs(p.probe_x - (xa + (xb - xa) * p.t)));
			++a.checked;
		}
		double expected = 0.0;
		const bool known = shown && bar_at_moment(p.moment_ns, &expected);
		if (known && have_previous) {
			const double moved = p.probe_x - previous_x;
			const double called_for = expected - previous_expected;
			if (std::fabs(moved) <= 2.0 * kGameStep && std::fabs(called_for) <= 2.0 * kGameStep) {
				a.worst_step = std::max(a.worst_step, std::fabs(moved - called_for));
				++a.steps;
			}
		}
		have_previous = known;
		previous_x = p.probe_x;
		previous_expected = expected;
	}
	std::vector<double> acquire = records.acquire_ms;
	std::sort(acquire.begin(), acquire.end());
	a.acquires = acquire.size();
	if (!acquire.empty()) {
		a.acquire_median_ms = acquire[acquire.size() / 2];
		a.acquire_max_ms = acquire.back();
	}
	return a;
}

// The test pattern at 1280x720 and 60 fps with `motion`, the canvas at that size, 2.5 seconds to settle (the timeline needs
// about half a second for the game's rate, D its first window of 2 seconds), then measure_ms with display timing and
// Adaptive's records. False when the pattern did not report its size.
bool RunScenario(OutputStage &stage, Engine &engine, const TestPatternMotion &motion, uint32_t measure_ms, StatsSnapshot *after,
		 OutputStage::AdaptiveRecords *records)
{
	engine.setTestPattern(kAdaptiveW, kAdaptiveH, 60, false, motion);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == kAdaptiveW && h == kAdaptiveH); ++i)
		PumpFor(20);
	engine.setCanvasSize(kAdaptiveW, kAdaptiveH);
	PumpFor(2500);
	stage.setDisplayTiming(true);
	stage.setAdaptiveRecording(true, kProbeRow);
	PumpFor(measure_ms);
	*after = stage.stats();
	*records = stage.adaptiveRecords();
	stage.setAdaptiveRecording(false, -1);
	stage.setDisplayTiming(false);
	return w == kAdaptiveW && h == kAdaptiveH;
}

// The judged lines of one scenario: game_fps the game's rate; `sized` whether the pattern reported its size.
void JudgeScenario(const char *name, const StatsSnapshot &s, const AdaptiveFigures &a, double monitor_hz, double game_fps, bool sized)
{
	const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
	char line[1200];
	std::snprintf(line, sizeof(line),
		      "Adaptive, %s: real %.1f fps, shown %.1f fps, D %.1f ms (mean %.1f), generator %.3f ms (%llu timed; the frames "
		      "that computed their pair's fields: median %.3f ms, largest %.3f ms, %llu timed); %llu "
		      "presents: %llu made, %llu real, %llu held, %llu hitches; display: interval %.2f ms (one refresh %.2f ms), %llu "
		      "missed of %llu; timing: %llu frame intervals (%llu of two refreshes or more, %llu off the refreshes by more than "
		      "0.5 ms), the largest difference from whole refreshes %.2f ms, woken at most %.2f ms late, %llu screen "
		      "intervals (%llu off), %.2f ms; bar positions: %llu checked, the largest distance from its place %.2f pixel; "
		      "steps: %llu compared with the steps the moments call for, the largest difference %.2f pixel",
		      name, s.adaptive_real_fps, s.adaptive_shown_fps, s.adaptive_delay_ms, s.adaptive_delay_mean_ms, s.generator_ms,
		      (unsigned long long)s.generator_timed, s.generator_new_pair_median_ms, s.generator_new_pair_max_ms,
		      (unsigned long long)s.generator_new_pair_timed, (unsigned long long)a.presents, (unsigned long long)a.made,
		      (unsigned long long)a.real, (unsigned long long)a.held, (unsigned long long)a.hitches, s.display_interval_ms,
		      refresh_ms, (unsigned long long)s.display_missed, (unsigned long long)s.displayed,
		      (unsigned long long)a.frame_pairs, (unsigned long long)a.frame_multi, (unsigned long long)a.frame_off,
		      a.worst_frame_ms, a.late_max_ms, (unsigned long long)a.screen_pairs, (unsigned long long)a.screen_off,
		      a.worst_screen_ms,
		      (unsigned long long)a.checked, a.worst, (unsigned long long)a.steps, a.worst_step);
	Line(line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: acquire() (printed, not judged): %zu pictures, median %.3f ms, max %.3f ms; "
		      "repeat results not back yet at a present: at most %u, at %llu of %llu presents", name, a.acquires,
		      a.acquire_median_ms, a.acquire_max_ms, a.pending_max, (unsigned long long)a.pending_presents,
		      (unsigned long long)a.presents);
	Line(line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: the game's real rate reads %.0f fps (within 1)", name, game_fps);
	Check(sized && std::fabs(s.adaptive_real_fps - game_fps) <= 1.0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: one frame is shown per monitor refresh (the mean interval on the screen "
		      "within 0.5 ms of one refresh, at least 99 %% of the presents seen)", name);
	Check(sized && refresh_ms > 0.0 && s.displayed >= 30 && std::fabs(s.display_interval_ms - refresh_ms) <= 0.5 &&
		      s.display_missed * 100 <= s.displayed,
	      line);
	// The program's own part is judged: each frame time is the time of the refresh its present is for, so the intervals are
	// whole refreshes (a thread that took its refresh late, the bug this line found, gave 22.6, 15.7 and 11.7 ms). Whether
	// each present reached the screen at the next refresh also depends on the graphics card and the compositor (a missed
	// refresh with the output thread on time was measured on 2026-11-16; after one the swap chain may signal the next refresh
	// a refresh late, which makes a frame interval of two refreshes), so the screen intervals are printed here and judged by
	// the live check (the owner's decision of plan 7 for lines that depend on the compositor).
	std::snprintf(line, sizeof(line), "Adaptive, %s: on the screen %llu intervals between presents, %llu missed refreshes (an "
		      "interval more than 0.5 ms from one refresh), the largest difference %.2f ms (printed, not judged: a missed refresh "
		      "by the graphics card or the compositor; the live check judges the screen)", name,
		      (unsigned long long)a.screen_pairs, (unsigned long long)a.screen_off, a.worst_screen_ms);
	Line(line);
	// The live check counts the screen intervals as the screen times arrive (OutputStage::AdaptiveRecords::screen_interval_ms),
	// over the whole period, from the first recorded present on; here the records' own pairs are counted too. The two are the
	// same intervals, so the two counts are equal (a screen time is put in both under one lock).
	std::snprintf(line, sizeof(line), "Adaptive, %s: the stage counted %llu screen intervals as the screen times arrived, the "
		      "records' presents give %llu (equal)", name, (unsigned long long)a.screen_counted,
		      (unsigned long long)a.screen_pairs);
	Check(sized && a.screen_pairs >= 30 && a.screen_counted == a.screen_pairs, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: the presents' frame times are the refreshes' own (each interval within 0.5 "
		      "ms of a whole number of refreshes, one unless the swap chain signalled a refresh late)", name);
	Check(sized && refresh_ms > 0.0 && a.frame_pairs >= 30 && a.worst_frame_ms <= 0.5, line);
	// The refresh times do not show how late the thread took its refreshes (RefreshTime keeps them on the grid): that is
	// judged here, so that a stall of the output thread stays visible.
	std::snprintf(line, sizeof(line), "Adaptive, %s: the output thread woke for each refresh at most 4 ms late (the wake minus the "
		      "refresh time)", name);
	Check(sized && a.presents >= 30 && a.late_max_ms <= 4.0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: frames are made between the game's frames", name);
	Check(sized && a.made > 0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: the bar is where its real frames and the moment shown put it, within 1 "
		      "pixel", name);
	Check(sized && a.checked >= 30 && a.worst <= 1.0, line);
	std::snprintf(line, sizeof(line), "Adaptive, %s: each step of the bar is the step its two moments call for (the real "
		      "frames' bar by capture time), within 1 pixel", name);
	Check(sized && a.steps >= 30 && a.worst_step <= 1.0, line);
}

// The scaling chain under Adaptive: FSR 1 copies its source first, and Adaptive's source alternates between the real frames
// (BGRA) and the made ones (RGBA); the chain must make no texture per present for that. The picture is drawn larger (a back
// buffer of 1920x1080 for the 1280x720 pattern) so that FSR 1 is used, and screenshots asked for meanwhile put real frames
// between the made ones. Leaves Bilinear and the 640x360 back buffer.
void CheckAdaptiveScalingTextures(OutputStage &stage)
{
	ScalingChoice fsr;
	fsr.filter = ScalingFilter::Fsr1;
	stage.resize(1920, 1080);
	stage.setScaling(fsr);
	bool used = false;
	for (int waited = 0; waited < 5000 && !used; waited += 50) {
		PumpFor(50);
		used = stage.stats().scaling_filter == ScalingFilter::Fsr1;
	}
	// The first presents with the filter are past, a real frame among them (a screenshot asks for one), so that the chain has
	// drawn both formats before the textures are counted.
	PumpFor(200);
	{
		std::vector<uint8_t> pixels;
		uint32_t width = 0, height = 0;
		stage.captureFrame(&pixels, &width, &height, 1000);
	}
	PumpFor(200);
	stage.setAdaptiveRecording(true, -1);
	const uint64_t made_before = stage.scalingTexturesMade();
	int captures = 0;
	for (int i = 0; i < 4; ++i) {
		PumpFor(350);
		std::vector<uint8_t> pixels;
		uint32_t width = 0, height = 0;
		if (stage.captureFrame(&pixels, &width, &height, 1000))
			++captures;
	}
	PumpFor(300);
	const uint64_t made_after = stage.scalingTexturesMade();
	const StatsSnapshot s = stage.stats();
	const OutputStage::AdaptiveRecords records = stage.adaptiveRecords();
	stage.setAdaptiveRecording(false, -1);
	uint64_t made = 0, real = 0;
	for (const OutputStage::AdaptivePresentRecord &p : records.presents) {
		if (p.kind == AdaptiveKind::Between)
			++made;
		else
			++real;
	}
	char line[400];
	std::snprintf(line, sizeof(line), "Adaptive with FSR 1 drawing larger: the filter %s, %llu presents (%llu made, %llu real or "
		      "the newest picture), %d screenshots taken, %llu textures made by the scaling chain in those 2 seconds",
		      used ? "in use" : "not in use", (unsigned long long)records.presents.size(), (unsigned long long)made,
		      (unsigned long long)real, captures, (unsigned long long)(made_after - made_before));
	Line(line);
	Check(used && s.scaling_filter == ScalingFilter::Fsr1 && made > 0 && real > 0 && made_after == made_before,
	      "with Adaptive and FSR 1 the scaling chain makes no texture in 2 seconds of steady presents of made and real frames");
	stage.setScaling(ScalingChoice{});
	stage.resize(640, 360);
	PumpFor(300);
}

// x3 and x4 (plan 9) on Adaptive's machinery: the target is the multiplier times the game's rate, held to the monitor's rate.
// Each scenario's target, hold and rate shown are judged against what the multiplier calls for at this monitor's rate; where
// the target is the monitor's rate the scenario is judged as Adaptive's are (JudgeScenario: one frame per refresh, the frame
// times the refreshes' own, the bar where its frames and moment put it, the steps). Below the monitor's rate the frame times
// lie on the target's own grid, which JudgeScenario's refresh lines do not describe: there frames made is judged, the rest
// printed. Called while Adaptive runs; leaves Adaptive at the monitor's rate (no multiplier).
void CheckMultipliers(OutputStage &stage, Engine &engine, double monitor_hz)
{
	Line("x3 and x4 frame generation on the output stage: the test pattern at 60 fps and 1280x720 carrying a slower game");
	const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
	struct Scenario {
		int multiplier;
		uint32_t repeats; // each game frame this many times in the 60 fps pattern
		double game_fps;
		const char *name;
	};
	const Scenario scenarios[] = {
		{3, 3, 20.0, "x3, a 20 fps game in the 60 fps pattern"},
		{4, 3, 20.0, "x4, a 20 fps game in the 60 fps pattern"},
		{4, 4, 15.0, "x4, a 15 fps game in the 60 fps pattern"},
		{3, 4, 15.0, "x3, a 15 fps game in the 60 fps pattern"},
	};
	for (const Scenario &c : scenarios) {
		stage.setGeneration(GenerationKind::Adaptive, 0, c.multiplier);
		TestPatternMotion motion;
		motion.step = kGameStep;
		motion.repeats = {c.repeats};
		StatsSnapshot s;
		OutputStage::AdaptiveRecords records;
		const bool sized = RunScenario(stage, engine, motion, 2500, &s, &records);
		const AdaptiveFigures a = Analyse(records, refresh_ms);
		const double wanted = c.multiplier * c.game_fps;
		const bool held = monitor_hz > 0.0 && wanted > monitor_hz * 1.005;
		const double expected = monitor_hz > 0.0 ? std::min(wanted, monitor_hz) : wanted;
		const bool at_monitor_rate = monitor_hz > 0.0 && expected >= monitor_hz * 0.995;
		char line[600];
		std::snprintf(line, sizeof(line), "%s: real %.1f fps, the stage's target %.2f fps (held %s), shown %.1f fps, D %.1f ms; "
			      "%d times %.0f is %.0f, the monitor %.2f Hz: expected %.2f fps, held %s; %llu presents, %llu made",
			      c.name, s.adaptive_real_fps, s.adaptive_target_fps, s.adaptive_held ? "yes" : "no", s.adaptive_shown_fps,
			      s.adaptive_delay_ms, c.multiplier, c.game_fps, wanted, monitor_hz, expected, held ? "yes" : "no",
			      (unsigned long long)a.presents, (unsigned long long)a.made);
		Line(line);
		std::snprintf(line, sizeof(line), "%s: the target is %.2f fps, %d times the game's rate%s, and the stage reports the hold "
			      "as %s", c.name, expected, c.multiplier, held ? " held to the monitor's rate" : "", held ? "held" : "not held");
		Check(sized && std::fabs(s.adaptive_target_fps - expected) <= 0.01 && s.adaptive_held == held, line);
		std::snprintf(line, sizeof(line), "%s: the rate shown is %.0f fps (within 1)", c.name, expected);
		Check(sized && std::fabs(s.adaptive_shown_fps - expected) <= 1.0, line);
		if (at_monitor_rate) {
			JudgeScenario(c.name, s, a, monitor_hz, c.game_fps, sized);
		} else {
			std::snprintf(line, sizeof(line), "%s: frames are made between the game's frames", c.name);
			Check(sized && a.made > 0, line);
			std::snprintf(line, sizeof(line), "%s: below the monitor's rate the frame times lie on the target's grid; the bar's "
				      "largest distance from its place %.2f pixel over %llu presents (printed, not judged)", c.name, a.worst,
				      (unsigned long long)a.checked);
			Line(line);
		}
	}
	stage.setGeneration(GenerationKind::Adaptive, 0);
}

} // namespace

void CheckAdaptiveOnStage(OutputStage &stage, Engine &engine, double monitor_hz)
{
	Line("Adaptive frame generation on the output stage: the test pattern at 60 fps and 1280x720 carrying a slower game");
	TestPatternMotion twenty;
	twenty.step = kGameStep;
	twenty.repeats = {3};
	engine.setTestPattern(kAdaptiveW, kAdaptiveH, 60, false, twenty);
	uint32_t w = 0, h = 0;
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == kAdaptiveW && h == kAdaptiveH); ++i)
		PumpFor(20);
	engine.setCanvasSize(kAdaptiveW, kAdaptiveH);
	stage.setGeneratorTiming(true);
	stage.setGeneration(GenerationKind::Adaptive, 0);
	int ready_ms = -1;
	for (int waited = 0; waited <= 10000; waited += 20) {
		if (stage.frameGenerationActive()) {
			ready_ms = waited;
			break;
		}
		PumpFor(20);
	}
	const std::string error = stage.frameGenerationError();
	char line[400];
	std::snprintf(line, sizeof(line), "Adaptive was active %d ms after it was asked for (-1: not within 10 s)%s%s", ready_ms,
		      error.empty() ? "" : "; error: ", error.c_str());
	Line(line);
	Check(ready_ms >= 0, "Adaptive frame generation starts (its shaders compiled ahead, its textures made) within 10 seconds");
	if (ready_ms >= 0) {
		const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
		StatsSnapshot s;
		OutputStage::AdaptiveRecords records;
		// A 20 fps game: each picture three times. At 60 Hz the bar moves a third of its 24-pixel step per refresh.
		bool sized = RunScenario(stage, engine, twenty, 3000, &s, &records);
		AdaptiveFigures a = Analyse(records, refresh_ms);
		JudgeScenario("a 20 fps game in the 60 fps pattern", s, a, monitor_hz, 20.0, sized);
		Check(sized && s.generator_timed > 0 && s.generator_ms <= 8.0,
		      "with Adaptive the generator takes at most 8 ms of graphics-card time per made frame at 1280x720");
		// A 30 fps game: each picture twice; half a step per refresh.
		TestPatternMotion thirty = twenty;
		thirty.repeats = {2};
		sized = RunScenario(stage, engine, thirty, 2500, &s, &records);
		a = Analyse(records, refresh_ms);
		JudgeScenario("a 30 fps game in the 60 fps pattern", s, a, monitor_hz, 30.0, sized);
		// Uneven repeats: 2, 3, 2, 3 (24 new frames a second, 33 and 50 ms apart): the positions follow the capture times
		// (the steps against the moments' steps by capture time).
		TestPatternMotion uneven = twenty;
		uneven.repeats = {2, 3};
		sized = RunScenario(stage, engine, uneven, 2500, &s, &records);
		a = Analyse(records, refresh_ms);
		JudgeScenario("uneven repeats (2, 3, 2, 3) in the 60 fps pattern", s, a, monitor_hz, 24.0, sized);
		// A hitch: after 3.5 seconds of the pattern (inside the measured window) nothing comes for 50 ms.
		TestPatternMotion hitch = twenty;
		hitch.hitch_after = 210;
		hitch.hitch_ms = 50;
		sized = RunScenario(stage, engine, hitch, 3000, &s, &records);
		a = Analyse(records, refresh_ms);
		// Judged as the owner's decision of 2026-11-16 states it (D from the wait 9 in 10 new frames arrive within, not the
		// longest wait): during the hitch the last real picture is shown (held) and the moment never goes back, and one hitch
		// does not raise D to cover itself: after it D is still within the regular wait's range (the median wait of the
		// scenario's new frames, plus the generator's allowance and 15 ms for the jitter of the test pattern's frame times).
		// This replaces the rule "D at least the hitch's wait plus the allowance" of Task 6 fix 1b, itself a replacement of
		// decision 39's "D grows by at least 30 ms".
		const double allowance_ms = (double)kGeneratorAllowanceNs / 1e6;
		const double regular_limit_ms = a.median_wait_ms + allowance_ms + 15.0;
		std::snprintf(line, sizeof(line), "Adaptive, a hitch of 50 ms in a 20 fps game: %llu frame times with a hitch (%llu showing "
			      "a real frame as it is), %llu held presents, %llu presents whose moment went back; the hitch's wait %.1f ms, the "
			      "regular wait %.1f ms, D %.1f ms before it and up to %.1f ms after it (within the regular wait plus the %.0f ms "
			      "allowance and 15 ms: %.1f ms)", (unsigned long long)a.hitches, (unsigned long long)a.hitches_real,
			      (unsigned long long)a.held, (unsigned long long)a.moment_back, a.longest_wait_ms, a.median_wait_ms,
			      a.delay_before_hitch_ms, a.delay_after_hitch_ms, allowance_ms, regular_limit_ms);
		Line(line);
		Check(sized && a.hitches >= 1 && a.hitches_real == a.hitches,
		      "a hitch shows the last real picture (every frame time of the hitch shows a real frame as it is)");
		Check(sized && a.moment_back == 0, "the moment shown never goes back across a hitch");
		// The hitch's wait is seen (about 100 ms: the 50 ms gap of the game and the 50 ms hitch, against about 50 ms without it),
		// and D does not cover it.
		Check(sized && a.longest_wait_ms > 80.0 && a.delay_after_hitch_ms <= regular_limit_ms,
		      "after one hitch D stays within the regular wait's range (it does not rise to cover the hitch's wait)");
		// The capture source opened again at the same size (File > Capture Device, 30 to 60 fps at 1080p): the new pattern's
		// capture times start again near 0, as a DirectShow source's stream time does, while the size, and so the history, is
		// kept. The timeline starts again with the new clock and Adaptive goes on making frames.
		TestPatternMotion reopened = twenty;
		reopened.clock_from_start = true;
		sized = RunScenario(stage, engine, reopened, 2500, &s, &records);
		a = Analyse(records, refresh_ms);
		JudgeScenario("a 20 fps game after the source was opened again at the same size (its clock starting again near 0)", s, a,
			      monitor_hz, 20.0, sized);
		CheckMultipliers(stage, engine, monitor_hz);
		CheckAdaptiveScalingTextures(stage);
	}
	stage.setGeneration(GenerationKind::Off, 0);
	stage.setGeneratorTiming(false);
	engine.setTestPattern(640, 360, 30);
	for (int i = 0; i < 150 && !(engine.sourceSize(&w, &h) && w == 640 && h == 360); ++i)
		PumpFor(20);
	engine.setCanvasSize(640, 360);
	PumpFor(700);
}


} // namespace yavcu
