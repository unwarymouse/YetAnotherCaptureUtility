// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check.h"
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QLabel>
#include <QScreen>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>
#include "app/capture_choice.h"
#include "app/check_harness.h"
#include "app/foreground_watch.h"
#include "app/ui_check_sections.h"
#include "core/adaptive.h"
#include "core/capture_text.h"
#include "core/check_rules.h"
#include "core/clock.h"
#include "core/framegen.h"
#include "core/generator_quality.h"
#include "core/pace_catch_up.h"
#include "core/pace_trace.h"
#include "core/scaling.h"
#include "core/settings.h"
#include "core/status_text.h"
#include "engine/adapters.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/frame_generator.h"
#include "output/monitor.h"
#include "output/output_stage.h"
#include "output/shader_cache.h"
#include "ui/main_window.h"
#include "ui/preview_window.h"
#include "ui/theme.h"
#include "ui/window_shared.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RectText;
using check::RunFor;

namespace {

// The names of the filters in a mask of StatsSnapshot::scaling_failed; "none" for an empty one.
QString FailedFilters(uint32_t mask)
{
	QStringList names;
	for (int i = 0; i < yavcu::kScalingFilterCount; ++i)
		if (mask & yavcu::ScalingBit(yavcu::FilterAt(i)))
			names << QString::fromLatin1(yavcu::FilterInfo(yavcu::FilterAt(i)).name);
	return names.isEmpty() ? QStringLiteral("none") : names.join(QStringLiteral(", "));
}

// The live check's distribution of the repeat figures (plan 8): from it the controller sets the noise threshold on the
// owner's console (repeats should sit at 0 or near it, the game's new frames above the threshold).
QString RepeatFiguresLine(const StatsSnapshot &s)
{
	QStringList repeats, news;
	for (int i = 0; i < kRepeatBins; ++i) {
		repeats << QStringLiteral("%1: %2").arg(QString::fromLatin1(RepeatBinName(i))).arg(s.repeat_bins[(size_t)i]);
		news << QStringLiteral("%1: %2").arg(QString::fromLatin1(RepeatBinName(i))).arg(s.new_bins[(size_t)i]);
	}
	return QStringLiteral("repeat figures: %1 pictures compared; each picture's largest block difference as a mean of its pixels "
			      "in levels of 255; repeats: %2; new frames: %3; the threshold is %4 levels (a block counts as changed "
			      "above it)")
		.arg(s.repeat_compared)
		.arg(repeats.join(QStringLiteral(", ")), news.join(QStringLiteral(", ")))
		.arg(kRepeatThresholdLevels, 0, 'f', 1);
}

// The live check's Adaptive lines (plan 8), also for x3 and x4 (plan 9: the same judged lines; multiplier is 3 or 4 for them,
// 0 for Adaptive, and only the target's text and one printed line differ). Judged: one frame shown per refresh of the desktop's composition; no frame dropped by the output; the
// added delay at most D plus one refresh, judged against Off's path (a real frame on the screen 1 to 2 refreshes plus 1 ms
// after its pickup): the mean pickup to screen (the pickup of the moment each present shows) at most the mean D plus 3
// refreshes plus 5 ms, the 5 ms for the time from the pickup to the output thread and the generator's own. Starting limits:
// the controller's live runs replace them. The generator's time is judged as x2's is, when frames were made. A "refresh" here
// is one period of the desktop's composition (CompositionRefreshHz): Adaptive presents once per composition refresh, its
// grid follows it and the screen times come from the swap chain's frame statistics, which count in it. It is the panel's
// rate (MonitorRefreshHz, which the target is held to) only where the two agree (a 60 Hz panel on a desktop composed at 60 Hz);
// on a slower panel (42 Hz here) the panel's rate would be the wrong clock. Both are printed. intervals and off_refresh are
// the screen intervals between successive presents over the whole period (counted as the screen times arrive,
// MainWindow::adaptiveScreenIntervalsForCheck).
void JudgeAdaptive(const StatsSnapshot &before, const StatsSnapshot &after, double panel_hz, quint64 stage_dropped,
		   int target_fps, uint64_t intervals, uint64_t off_refresh, int multiplier,
		   const yavcu::GeneratorQuality &quality)
{
	const double composition_hz = CompositionRefreshHz();
	const double monitor_hz = composition_hz > 0.0 ? composition_hz : panel_hz;
	const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
	const quint64 made = after.generated - before.generated;
	Line(QStringLiteral("adaptive: target %1, the game's real rate %2 fps, shown %3 fps, D %4 ms (mean %5 ms over the period), "
			    "generator %6 ms per made frame (%7 measured; flow scale %8 %, performance mode %9), %10 frames made in the period, "
			    "%11 frame times with a hitch since Adaptive started, %12 repeats and %13 new frames since Adaptive started; monitor "
			    "%14 Hz (MonitorRefreshHz), desktop composed at %15 Hz (CompositionRefreshHz)")
		     .arg(multiplier ? QStringLiteral("x%1 (%1 times the game's rate, held to the monitor's rate)").arg(multiplier)
				     : target_fps > 0 ? QStringLiteral("%1 fps").arg(target_fps)
						      : QStringLiteral("the monitor's refresh rate"))
		     .arg(after.adaptive_real_fps, 0, 'f', 1)
		     .arg(after.adaptive_shown_fps, 0, 'f', 1)
		     .arg(after.adaptive_delay_ms, 0, 'f', 1)
		     .arg(after.adaptive_delay_mean_ms, 0, 'f', 1)
		     .arg(after.generator_ms, 0, 'f', 3)
		     .arg(after.generator_timed)
		     .arg(quality.flow_scale)
		     .arg(quality.performance ? QStringLiteral("on") : QStringLiteral("off"))
		     .arg(made)
		     .arg(after.adaptive_hitches)
		     .arg(after.adaptive_repeats)
		     .arg(after.adaptive_new_frames)
		     .arg(panel_hz, 0, 'f', 2)
		     .arg(composition_hz, 0, 'f', 2));
	if (multiplier)
		Line(QStringLiteral("x%1: frames made for %2 fps, held to the monitor's rate: %3; the Gen figure reads \"%4\" (printed, "
				    "not judged)")
			     .arg(multiplier)
			     .arg(after.adaptive_target_fps, 0, 'f', 2)
			     .arg(check::YesNo(after.adaptive_held))
			     .arg(QString::fromStdString(MultipliedGeneratorText(after.adaptive_real_fps, multiplier,
										 after.adaptive_shown_fps, after.adaptive_held,
										 after.generator_ms, after.generator_timed))));
	// The mean above is mostly frames made from fields already made; a frame that computed its pair's motion fields is the
	// costly one on the output thread's present path.
	Line(QStringLiteral("adaptive: the made frames that computed their pair's motion fields took a median of %1 ms and at most %2 "
			    "ms of graphics-card time (the last %3 of %4 measured since Adaptive started; printed, not judged)")
		     .arg(after.generator_new_pair_median_ms, 0, 'f', 3)
		     .arg(after.generator_new_pair_max_ms, 0, 'f', 3)
		     .arg(std::min<uint64_t>(after.generator_new_pair_timed, FrameStats::kSamples))
		     .arg(after.generator_new_pair_timed));
	Check(refresh_ms > 0.0 && after.displayed > 0 && std::abs(after.display_interval_ms - refresh_ms) <= 0.5 &&
		      after.display_missed * 100 <= after.displayed,
	      QStringLiteral("with Adaptive one frame is shown per refresh of the desktop's composition (the mean interval on the screen %1 ms, within "
			     "0.5 ms of %2 ms; at least 99 % of the presents seen: %3 of %4 missed)")
		      .arg(after.display_interval_ms, 0, 'f', 2)
		      .arg(refresh_ms, 0, 'f', 2)
		      .arg(after.display_missed)
		      .arg(after.displayed));
	Line(QStringLiteral("with Adaptive %1 of %2 screen intervals (all the successive presents of the measuring period, counted as "
			    "their screen times arrived) are more than 0.5 ms from one refresh of the desktop's composition, %3 ms (a "
			    "refresh shown twice or missed)")
		     .arg(off_refresh)
		     .arg(intervals)
		     .arg(refresh_ms, 0, 'f', 2));
	Check(intervals > 0 && off_refresh * 100 <= intervals,
	      "with Adaptive at most 1 % of the screen intervals are more than 0.5 ms from one refresh of the desktop's composition");
	Check(stage_dropped == 0, QStringLiteral("with Adaptive the output dropped no frame in the measuring period (%1 dropped)")
					  .arg(stage_dropped));
	const double limit_ms = after.adaptive_delay_mean_ms + 3.0 * refresh_ms + 5.0;
	Line(QStringLiteral("with Adaptive the mean pickup to screen is %1 ms; the limit is the mean D plus 3 refreshes of the desktop's "
			    "composition plus 5 ms, %2 ms")
		     .arg(after.display_delay_ms, 0, 'f', 2)
		     .arg(limit_ms, 0, 'f', 2));
	Check(after.display_delay_ms > 0.0 && after.display_delay_ms <= limit_ms,
	      "with Adaptive the added delay is at most D plus one refresh of the desktop's composition (the mean pickup to screen at most the mean D "
	      "plus 3 refreshes plus 5 ms)");
	if (made > 0)
		Check(after.generator_timed > 0 && after.generator_ms <= 8.0,
		      "with Adaptive the generator took at most 8 ms of graphics-card time per made frame");
	else
		Line(QStringLiteral("with Adaptive no frame was made in the period (the game showed fewer than 10 new frames a second, "
				    "or a still picture): the generator's time is not judged"));
}

// Live, with a requested rate: the enabled rate of the chosen resolution closest to fps.
void ChooseRate(Engine &engine, int fps, Settings *settings)
{
	if (settings->resolution.isEmpty()) {
		Line(QStringLiteral("requested %1 fps: the device lists no enabled rate, so the capture uses the device default")
			     .arg(fps));
		return;
	}
	CaptureConfig config;
	config.device_id = settings->device_id.toStdString();
	config.resolution = settings->resolution.toStdString();
	std::vector<int64_t> intervals;
	for (const ListItem &r : engine.captureOptions(config).frame_intervals)
		if (!r.disabled)
			intervals.push_back(r.int_value);
	const std::optional<int64_t> picked = PickIntervalNearFps(intervals, fps);
	if (!picked) {
		Line(QStringLiteral("requested %1 fps: %2 has no enabled rate now; the first-start choice's rate stays")
			     .arg(fps)
			     .arg(settings->resolution));
		return;
	}
	settings->frame_interval = *picked;
	const QString got = QString::fromStdString(FpsText(*picked));
	Line(QStringLiteral("requested %1 fps: chose %2 fps (interval %3) at %4").arg(fps).arg(got).arg(*picked).arg(settings->resolution));
	if (std::fabs(10'000'000.0 / (double)*picked - fps) > 1.0)
		Line(QStringLiteral("the closest enabled rate, %1 fps, differs from the requested %2 fps by more than 1 fps; "
				    "the check carries on at %1 fps")
			     .arg(got)
			     .arg(fps));
}

// Live check: the pacing trace of the measuring period, as a companion file of the report and as "pace:"
// information lines (not checks).
void ReportPaceTrace(const std::vector<PaceRecord> &trace, const QString &report_path)
{
	for (const std::string &line : PaceSummaryLines(SummarizePace(trace)))
		Line(QString::fromStdString(line));
	const QString path = report_path + QStringLiteral(".pace.csv");
	const std::string csv = PaceCsv(trace);
	QFile file(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
	    file.write(csv.data(), (qint64)csv.size()) == (qint64)csv.size()) {
		Line(QStringLiteral("pace: %1 records written to %2").arg(trace.size()).arg(path));
	} else {
		Line(QStringLiteral("pace: the trace could not be written to %1").arg(path));
	}
}

} // namespace

int RunUiCheck(Engine &engine, const UiCheckOptions &options)
{
	if (!check::Open(options.report_path))
		return 1;
	const ForegroundWatch foreground_watch;
	// The checks that build.bat runs: a window that goes fullscreen is moved to a display that is not the owner's primary one
	// first, the last such in Qt's list, when there is more than one display (window_shared.h); back when the check ends.
	struct FullscreenScreenGuard {
		~FullscreenScreenGuard() { SetCheckFullscreenScreen(nullptr); }
	} fullscreen_screen_guard;
	if (!options.live) {
		const QList<QScreen *> screens = QGuiApplication::screens();
		QScreen *target = nullptr;
		for (auto it = screens.crbegin(); it != screens.crend() && !target; ++it)
			if (*it != QGuiApplication::primaryScreen())
				target = *it;
		SetCheckFullscreenScreen(target);
		if (target)
			Line(QStringLiteral("fullscreen display of the check: %1, %2 (the last of the %3 displays that is not the primary; a "
					    "window that goes fullscreen is moved there first and goes back where it was when it leaves)")
				     .arg(target->name(), RectText(target->geometry()))
				     .arg(screens.size()));
		else
			Line(QStringLiteral("fullscreen display of the check: the window's own (one display)"));
	}

	QTemporaryDir temp;
	// Bug sweep 5's D14: without its folder the sections would write their files (filters.json, the ReShade shaders, the profile
	// folders) beside the program, the working directory, and read the owner's real filters.json and yavcu.ini there.
	if (!temp.isValid()) {
		Check(false, QStringLiteral("a temporary folder for the check was made (%1)").arg(temp.errorString()));
		return check::Finish();
	}
	// The shader cache (plan 11): the test-pattern check has a temporary folder of its own, kept for the run (the live check's
	// folder, beside the program, is set in main.cpp), so the owner's cache is neither read nor written.
	// A build may still be saving into it when the check ends: the guard (below the windows' scope, so after them) waits for the
	// shared worker to be idle and gives the folder back before the temporary directory is deleted.
	struct CacheFolderGuard {
		bool set = false;
		~CacheFolderGuard()
		{
			if (!set)
				return;
			yavcu::GeneratorWarmIdleForCheck(30000);
			yavcu::SetShaderCacheFolder(std::wstring());
		}
	} cache_guard;
	if (!options.live && temp.isValid()) {
		yavcu::SetShaderCacheFolder(QDir::toNativeSeparators(temp.filePath(QStringLiteral("shader-cache"))).toStdWString());
		cache_guard.set = true;
	}
	Settings settings;
	settings.muted = true; // checks stay silent
	const QString made_up_sound_device = QStringLiteral("{yavcu-check-made-up-sound-device}");
	if (!options.live) {
		// A saved sound device that is not present: the window must fall back to "default".
		settings.monitor_id = made_up_sound_device;
		settings.monitor_name = QStringLiteral("Made-up sound device");
	}

	// Plan 21 and 22: the first (topmost) open window whose title contains the text; console windows are passed over, because the
	// title of the one the check was started from often holds its command line, the text included, and it is usually the topmost.
	const auto find_window_by_text = [&engine](const QString &text, WindowInfo *out) {
		const std::vector<WindowInfo> open_windows = engine.windows();
		for (const WindowInfo &w : open_windows) {
			if (w.target.window_class == "ConsoleWindowClass" || w.target.window_class == "CASCADIA_HOSTING_WINDOW_CLASS")
				continue;
			if (QString::fromStdString(w.target.title).contains(text, Qt::CaseInsensitive)) {
				*out = w;
				return true;
			}
		}
		return false;
	};
	if (options.live && options.game) {
		// Plan 22: a game in the place of the device: any fullscreen game, or the first window whose title contains the text, with
		// the game's sound. The capture starts when the hook reports in (the measuring period below waits for it).
		settings.capture_kind = CaptureKind::Game;
		settings.window_sound = true;
		if (options.game_text.isEmpty()) {
			Line(QStringLiteral("game: any fullscreen"));
			settings.game_mode = GameMode::Any;
		} else {
			WindowInfo found;
			const bool ok = find_window_by_text(options.game_text, &found);
			if (ok)
				Line(QStringLiteral("game: %1").arg(QString::fromStdString(WindowRowText(found.target))));
			else
				Line(QStringLiteral("game: none matches \"%1\"").arg(options.game_text));
			Check(ok, QStringLiteral("a window whose title contains \"%1\" is open").arg(options.game_text));
			if (!ok)
				return check::Finish();
			settings.game_mode = GameMode::Window;
			settings.window_title = QString::fromStdString(found.target.title);
			settings.window_class = QString::fromStdString(found.target.window_class);
			settings.window_exe = QString::fromStdString(found.target.exe);
		}
	} else if (options.live && !options.window_text.isEmpty()) {
		// Plan 21: a window in the place of the device, the first (topmost) whose title contains the text, with its program's sound.
		// The frame figures below are judged as for a card; a window has no chosen size or rate, so the capture's own timestamps give
		// the rate.
		WindowInfo found_window;
		const bool found = find_window_by_text(options.window_text, &found_window);
		if (found)
			Line(QStringLiteral("window: %1").arg(QString::fromStdString(WindowRowText(found_window.target))));
		else
			Line(QStringLiteral("window: none matches \"%1\"").arg(options.window_text));
		Check(found, QStringLiteral("a window whose title contains \"%1\" is open").arg(options.window_text));
		if (!found)
			return check::Finish();
		settings.capture_kind = CaptureKind::Window;
		settings.window_title = QString::fromStdString(found_window.target.title);
		settings.window_class = QString::fromStdString(found_window.target.window_class);
		settings.window_exe = QString::fromStdString(found_window.target.exe);
		settings.window_sound = true;
	} else if (options.live) {
		// The first-start choice the window itself makes, for the device asked for.
		const bool chosen = ChooseFirstCapture(engine, options.device_text, &settings);
		Check(chosen, QStringLiteral("a capture device matching \"%1\" is present").arg(options.device_text));
		if (!chosen)
			return check::Finish();
		if (options.fps > 0)
			ChooseRate(engine, options.fps, &settings);
		Line(QStringLiteral("device: %1, %2, interval %3")
			     .arg(settings.device_name,
				  settings.resolution.isEmpty() ? QStringLiteral("device default (no enabled rate)")
								: settings.resolution)
			     .arg(settings.frame_interval));
	}

	// As at a normal start, the plugin that closed the program is in the window's crashed list (main.cpp's engine options
	// hold yavcu-test-crash back the same way).
	if (options.test_plugins)
		settings.plugins.crashed = QStringList({QStringLiteral("yavcu-test-crash")});
	settings.framegen_mode = options.live ? options.framegen : yavcu::FrameGenMode::Off;
	if (options.live) {
		settings.preferred_display = options.display;
		settings.scaling = options.scaling;
		settings.framegen_target_fps = options.target_fps;
		settings.frame_rate_limit = options.frame_rate_limit;
		settings.renderer = options.renderer;
		settings.gpu = options.gpu_name;
		settings.framegen_quality = yavcu::GeneratorQuality{options.flow_scale, options.performance};
	}
	// The check's settings choose the theme before the window is constructed, as the normal start does.
	ApplyTheme(settings.dark_mode);
	// Never take the keyboard focus from the owner.
	MainWindow window(engine, settings, temp.filePath("yavcu.ini"), temp.path(), !options.live, true);
	window.setFiltersFile(temp.filePath(QStringLiteral("filters.json"))); // plan 15: the check's own file
	window.show();
	// The preview opens before the warm-up, so the measuring period runs with both windows (plan 13).
	if (options.live && options.preview)
		window.setPreviewOpen(true);
	// The live check warms the generator's shaders as the viewer does; the test-pattern check does not (its cold-compile line
	// needs an empty cache).
	if (options.live)
		window.warmShaders();
	// The window's own fullscreen (plan 18): entered before the warm-up, left after the period's figures are read.
	QAction *fullscreen_action = options.live && options.fullscreen ? window.findChild<QAction *>(QStringLiteral("fullscreen")) : nullptr;
	if (options.live && options.fullscreen) {
		Check(fullscreen_action != nullptr, "View > Fullscreen exists (--fullscreen)");
		if (fullscreen_action)
			fullscreen_action->trigger();
	}
	RunFor(2000); // warm up
	// A game (plan 22) is captured once its hook reports in: about 2 s after the start for a game that is already running, about
	// 8 s for one started afterwards (OBS's own timings). The measuring period starts when it has (at most 30 seconds are waited);
	// a game that never hooks is reported below.
	if (options.live && options.game) {
		const uint64_t hook_wait_start_ns = NowNs();
		while (!engine.gameHooked() && NowNs() - hook_wait_start_ns < 30'000'000'000ull)
			RunFor(100);
		Line(QStringLiteral("the game was hooked %1 s after the warm-up (hooked: %2)")
			     .arg((double)(NowNs() - hook_wait_start_ns) / 1e9, 0, 'f', 1)
			     .arg(check::YesNo(engine.gameHooked())));
		RunFor(1000);
	}
	// Adaptive, x3 and x4 start about 7 seconds after they are asked for (their shaders compile on a worker thread; real frames are shown
	// meanwhile): the measuring period starts when the generator runs (at most 30 seconds are waited), then 2 seconds more for D
	// to settle. A generator that never starts is reported by the frame generation check below.
	if (options.live && yavcu::UsesOwnGenerator(options.framegen)) {
		const uint64_t wait_start_ns = NowNs();
		while (!window.frameGenerationActive() && NowNs() - wait_start_ns < 30'000'000'000ull)
			RunFor(100);
		Line(QStringLiteral("the program's own generator started %1 s after the warm-up (running: %2)")
			     .arg((double)(NowNs() - wait_start_ns) / 1e9, 0, 'f', 1)
			     .arg(check::YesNo(window.frameGenerationActive())));
		RunFor(2000);
	}
	window.setDisplayTimingForCheck(true); // the display figures cover the period that starts here
	window.setScalingTimingForCheck(true); // the scaling line below prints the time
	window.setGeneratorTimingForCheck(true); // the adaptive line prints and judges the generator's time
	// The repeat figures of the period (plan 8), in live runs with frame generation Off, Adaptive, x3 or x4 (with x2 the
	// comparison would change its timing).
	const bool repeat_figures = options.live && (options.framegen == yavcu::FrameGenMode::Off ||
						     yavcu::UsesOwnGenerator(options.framegen));
	if (repeat_figures)
		window.setRepeatFiguresForCheck(true);
	const bool adaptive_check = options.live && yavcu::UsesOwnGenerator(options.framegen);
	if (adaptive_check)
		window.setAdaptiveRecordingForCheck(true); // the screen intervals of the whole period
	const uint64_t period_start_ns = NowNs();
	const StatsSnapshot before = window.stats();
	const IFrameSource::SourceLoss loss_before = engine.frames().loss();
	const uint64_t handoffs_before = engine.tap().handoffs();
	const bool preview_check = options.live && options.preview;
	const StatsSnapshot preview_before = preview_check && window.previewWindow() ? window.previewWindow()->stats() : StatsSnapshot();
	const IFrameSource::SourceLoss preview_loss_before = preview_check ? engine.previewFrames().loss() : IFrameSource::SourceLoss();
	// Plan 27: --record starts the recording with the period (High, MKV, into the check's own folder in %TEMP%).
	uicheck::LiveRecording live_record(engine);
	if (options.live && options.record)
		live_record.start(window, options.record_encoder);
	RunFor(options.seconds * 1000);
	const uint64_t period_end_ns = NowNs();
	const StatsSnapshot after = window.stats();
	const bool fullscreen_at_end = window.isFullScreen();
	// A game (plan 22): whether it was hooked at the end of the period, and the title the capture field names.
	const bool game_hooked_at_end = options.live && options.game && engine.gameHooked();
	const QString game_title_at_end = options.live && options.game ? QString::fromStdString(engine.captureName()) : QString();
	// Driver presents at the end of the period (plan 18): on, and the last present without VSync.
	const bool driver_at_end = window.stageForCheck() && window.stageForCheck()->driverPresentForCheck();
	const bool vsync_at_end = window.stageForCheck() && window.stageForCheck()->lastPresentVsyncForCheck();
	const bool preview_open_at_end = preview_check && window.previewWindow();
	const StatsSnapshot preview_after = preview_open_at_end ? window.previewWindow()->stats() : StatsSnapshot();
	const IFrameSource::SourceLoss preview_loss_after = preview_check ? engine.previewFrames().loss() : IFrameSource::SourceLoss();
	const QString repeat_error = repeat_figures ? window.repeatErrorForCheck() : QString(); // before the figures are switched off
	uint64_t screen_intervals = 0, screen_off_refresh = 0;
	if (adaptive_check) {
		const double composition_hz = CompositionRefreshHz();
		const double hz = composition_hz > 0.0 ? composition_hz : window.monitorHzForCheck();
		window.adaptiveScreenIntervalsForCheck(hz > 0.0 ? 1000.0 / hz : 0.0, &screen_intervals, &screen_off_refresh);
		window.setAdaptiveRecordingForCheck(false);
	}
	window.setDisplayTimingForCheck(false);
	window.setScalingTimingForCheck(false);
	window.setGeneratorTimingForCheck(false);
	if (repeat_figures)
		window.setRepeatFiguresForCheck(false);
	// The pacing trace of the period (a later section may turn display timing on again, which clears it).
	const std::vector<PaceRecord> pace_trace = options.live ? window.paceTrace() : std::vector<PaceRecord>();
	// The preview closes here, after the main window's recordings above are read and switched off (its close must not fall
	// inside them) and before the window does; the sections that follow the period run as they always do.
	if (preview_check && window.previewWindow()) {
		window.setPreviewOpen(false);
		RunFor(200); // the closed preview is deleted once its own event has returned
	}
	const IFrameSource::SourceLoss loss_after = engine.frames().loss();
	// The period's figures are all read: the recording stops here, or after the sync tests (they run during it).
	if (options.live && options.record && !options.sync_test)
		live_record.finish(options.seconds, false);
	const quint64 presented = after.presented - before.presented;
	// Frames the output stage dropped plus frames the frame tap picked up but could not publish.
	const quint64 stage_dropped = after.dropped - before.dropped;
	// Frames the frame rate limit held back (plan 12): they reached the output and were not shown on purpose.
	const quint64 limited = after.limited - before.limited;
	const quint64 tap_skipped = loss_after.skipped - loss_before.skipped;
	const quint64 handoffs = engine.tap().handoffs() - handoffs_before;
	const quint64 tap_late = loss_after.late - loss_before.late;
	const quint64 upstream_gaps = loss_after.upstream_gaps - loss_before.upstream_gaps;
	const quint64 dropped = stage_dropped + tap_skipped;
	IFrameSource::SourceLoss period_loss;
	period_loss.skipped = tap_skipped;
	period_loss.late = tap_late;
	period_loss.upstream_gaps = upstream_gaps;
	// Back to a window before the checks that read the status bar (fullscreen hides it).
	if (fullscreen_action && window.isFullScreen()) {
		fullscreen_action->trigger();
		RunFor(500);
	}

	const QStringList status = window.statusTexts();
	Line(QStringLiteral("title: %1").arg(window.windowTitle()));
	Line(QStringLiteral("menus: %1").arg(window.menuTitles().join(", ")));
	Line(QStringLiteral("status: %1").arg(status.join(" | ")));
	if (options.live && options.game) {
		Line(QStringLiteral("game hooked at the end of the period: %1, title: %2")
			     .arg(check::YesNo(game_hooked_at_end), game_title_at_end));
		Check(game_hooked_at_end, "a game was hooked during the measuring period");
	}
	Line(QStringLiteral("%1 seconds: %2 handed off, %3 presented, %4 dropped%9, jitter %5 ms, delay %6 ms, "
			    "frame tap: %7 skipped, %8 late")
		     .arg(options.seconds)
		     .arg(handoffs)
		     .arg(presented)
		     .arg(dropped)
		     .arg(after.jitter_ms, 0, 'f', 2)
		     .arg(after.delay_ms, 0, 'f', 2)
		     .arg(tap_skipped)
		     .arg(tap_late)
		     .arg(options.live && options.frame_rate_limit > 0 ? QStringLiteral(", %1 held back by the limit").arg(limited)
								       : QString()));
	Line(check::DisplayLine(after));
	if (options.live)
		ReportPaceTrace(pace_trace, options.report_path);
	Line(check::LossLine(QStringLiteral(" in the %1 seconds").arg(options.seconds), handoffs, presented, stage_dropped,
			     period_loss));
	if (preview_check) {
		const quint64 preview_presented = preview_after.presented - preview_before.presented;
		// "dropped" is the preview's output stage only; the frames its source refused or replaced before that are the last figure.
		Line(QStringLiteral("preview: %1 presented, %2 dropped, %3 held back, %4 fps, delay %5 ms, %6 skipped before the preview's output")
			     .arg(preview_presented)
			     .arg(preview_after.dropped - preview_before.dropped)
			     .arg(preview_after.limited - preview_before.limited)
			     .arg(preview_after.fps, 0, 'f', 2)
			     .arg(preview_after.delay_ms, 0, 'f', 2)
			     .arg(preview_loss_after.skipped - preview_loss_before.skipped));
		Check(preview_open_at_end && (double)preview_presented >= 0.5 * (double)presented,
		      "the preview showed the capture during the measuring period");
	}
	if (options.live) {
		Line(QStringLiteral("frame generation: mode %1%7, active %2, %3 generated, added delay %4 ms, generator %5 ms per frame, "
				    "output %6 fps")
			     .arg(QString::fromLatin1(yavcu::FrameGenModeName(options.framegen)),
				  window.frameGenerationActive() ? QStringLiteral("yes") : QStringLiteral("no"))
			     .arg(after.generated - before.generated)
			     .arg(after.added_delay_ms, 0, 'f', 2)
			     .arg(after.generate_ms, 0, 'f', 2)
			     .arg(after.fps, 0, 'f', 2)
			     .arg(options.frame_rate_limit > 0 ? QStringLiteral(", limit %1 fps").arg(options.frame_rate_limit)
							       : QString()));
		{
			const yavcu::GeneratorQuality asked{options.flow_scale, options.performance};
			const yavcu::GeneratorQuality in_stage =
				window.stageForCheck() ? window.stageForCheck()->generatorQuality() : yavcu::GeneratorQuality{-1, false};
			Line(QStringLiteral("generator quality: flow scale %1 %, performance mode %2 (the stage's: flow scale %3 %, "
					    "performance mode %4)")
				     .arg(asked.flow_scale)
				     .arg(asked.performance ? QStringLiteral("on") : QStringLiteral("off"))
				     .arg(in_stage.flow_scale)
				     .arg(in_stage.performance ? QStringLiteral("on") : QStringLiteral("off")));
			Check(asked == in_stage, "the window's output stage has the generator quality asked for");
		}
		if (options.fullscreen) {
			Line(QStringLiteral("fullscreen: %1").arg(check::YesNo(fullscreen_at_end)));
			Check(fullscreen_at_end, "the window was fullscreen during the measuring period");
			if (options.framegen == yavcu::FrameGenMode::Driver) {
				Line(QStringLiteral("driver presents at the end of the period: %1, last present with VSync %2")
					     .arg(check::YesNo(driver_at_end), check::YesNo(vsync_at_end)));
				Check(driver_at_end && !vsync_at_end, "Driver presents ran during the period with VSync off");
			}
		}
		Line(QStringLiteral("scaling: chosen %1, in use %2 (fallback to Lanczos: %3), %4 ms per present on the graphics card "
				    "(%5 presents measured), filters that could not be built: %6")
			     .arg(QString::fromLatin1(yavcu::FilterInfo(options.scaling).name),
				  QString::fromLatin1(yavcu::FilterInfo(after.scaling_filter).name), check::YesNo(after.scaling_fell_back))
			     .arg(after.scaling_ms, 0, 'f', 3)
			     .arg(after.scaling_timed)
			     .arg(FailedFilters(after.scaling_failed)));
		if (repeat_figures && !repeat_error.isEmpty())
			Line(QStringLiteral("repeat detection failed: %1").arg(repeat_error));
		else if (repeat_figures)
			Line(RepeatFiguresLine(after));
		else
			Line(QStringLiteral("repeat figures: not measured (with x2 frame generation the comparison would change its timing)"));
	}
	if (!options.live)
		Check(tap_skipped == 0, "the frame tap skipped no frame in the measuring period");

	// The frame-count rule of the capture checks (core/check_rules.h), also run on the test pattern so
	// its path is exercised here. The rate is the chosen one; for the device default it is taken from
	// the capture timestamps. Counted from the first picture, or the start of the measuring period if
	// that is later, to the end of the measuring period.
	double figures_hz = 0.0;
	const uint64_t first_present_ns = window.firstPresentNs();
	const uint64_t counted_from_ns = std::max(first_present_ns, period_start_ns);
	const double counted_s = first_present_ns && period_end_ns > counted_from_ns
					 ? (double)(period_end_ns - counted_from_ns) / 1e9
					 : 0.0;
	{
		FrameCountFigures figures;
		const bool chosen_rate = !window.settings().resolution.isEmpty() && window.settings().frame_interval > 0;
		figures.chosen_fps = chosen_rate ? 10'000'000.0 / (double)window.settings().frame_interval : 0.0;
		figures.timestamp_interval_ns = window.captureIntervalNs();
		figures.first_picture_ms = window.firstPictureMs();
		figures.counted_s = counted_s;
		figures.presented = presented;
		figures.output_dropped = stage_dropped;
		figures.limited = limited;
		figures.limit_fps = options.live ? (double)options.frame_rate_limit : 0.0;
		figures.skipped = tap_skipped;
		figures.upstream_gaps = upstream_gaps;
		check::MonitorOf(window, &figures.monitor, &figures.refresh_hz);
		figures_hz = figures.refresh_hz;
		// Frame generation forced on a monitor that cannot show twice the capture rate: its output
		// drops are not judged.
		// Adaptive, x3 and x4 present once per refresh and never double the output: their drops are judged.
		figures.output_drops_expected = options.live && !yavcu::UsesOwnGenerator(options.framegen) &&
							window.frameGenerationActive() && figures.chosen_fps > 0.0 &&
							figures.refresh_hz < figures.chosen_fps * 2.0 * 0.97;
		figures.min_share = 0.9;
		figures.judge_loss = true;
		figures.spec_verdict = options.live && options.seconds >= 600;
		check::Report(JudgeFrameCounts(figures, std::string()));
	}
	if (options.live && options.frame_rate_limit > 0) {
		// The shown rate: real frames presented over the counted time (from the first picture or the period's start).
		const double shown_fps = counted_s > 0.0 ? (double)presented / counted_s : 0.0;
		const double capture_fps = window.captureIntervalNs() ? 1e9 / (double)window.captureIntervalNs() : 0.0;
		Line(QStringLiteral("frame rate limit: %1 fps; shown %2 fps of a %3 fps capture; %4 frames held back")
			     .arg(options.frame_rate_limit)
			     .arg(shown_fps, 0, 'f', 2)
			     .arg(capture_fps, 0, 'f', 2)
			     .arg(limited));
		if (capture_fps > 0.0 && options.frame_rate_limit < capture_fps * 0.97)
			Check(std::abs(shown_fps - options.frame_rate_limit) <= options.frame_rate_limit * 0.05,
			      QStringLiteral("with a limit of %1 fps the shown rate is within 5 % of it").arg(options.frame_rate_limit));
		else if (capture_fps <= 0.0)
			Line(QStringLiteral("the capture rate is not known: the rate is not judged"));
		else
			Line(QStringLiteral("the limit is at or above the capture rate: every frame is shown, the rate is not judged"));
	}
	// The presented picture as evidence, beside the report.
	check::CheckPresentedPicture(window, options.report_path + QStringLiteral(".png"), QString());
	if (options.live) {
		Line(QStringLiteral("dropped in the %1 seconds: %2 by the output stage, %3 skipped by the frame tap")
			     .arg(options.seconds)
			     .arg(stage_dropped)
			     .arg(tap_skipped));
		const QScreen *screen = window.screen();
		const QRect area = screen ? screen->geometry() : QRect();
		Line(QStringLiteral("window on monitor: %1%2, %3x%4 at (%5,%6), refresh rate %7 Hz, scale %8")
			     .arg(screen ? screen->name() : QStringLiteral("(unknown)"),
				  screen && screen == QApplication::primaryScreen() ? QStringLiteral(" (primary)") : QString())
			     .arg(area.width())
			     .arg(area.height())
			     .arg(area.x())
			     .arg(area.y())
			     .arg(screen ? screen->refreshRate() : 0.0, 0, 'f', 2)
			     .arg(screen ? screen->devicePixelRatio() : 0.0, 0, 'f', 2));
	}

	Check(window.windowTitle() == QStringLiteral("Yet Another Video Capture Utility"), "the window title is correct");
	Check(window.menuTitles() == QStringList({"File", "View", "Video", "Audio", "Help"}),
	      "the menus are File, View, Video, Audio, Help");
	Check(status.size() == 6 && !status.contains(QString()), "none of the six status bar fields is empty");
	if (status.size() == 6) {
		if (options.live && options.frame_rate_limit > 0)
			Check(status[2] == QStringLiteral("Limit: %1 fps").arg(options.frame_rate_limit),
			      "the frame generation field reads \"Limit: N fps\"");
		else if (!options.live || options.framegen == yavcu::FrameGenMode::Off)
			Check(status[2] == QStringLiteral("Frame gen: off"), "the frame generation field reads \"Frame gen: off\"");
		const yavcu::Renderer asked = options.live ? options.renderer : yavcu::Renderer::D3D11;
		const QString asked_name = QString::fromLatin1(yavcu::RendererName(asked));
		if (options.live)
			Line(QStringLiteral("renderer: asked %1, in use %2").arg(asked_name, status[3]));
		Check(status[3] == asked_name,
		      QStringLiteral("the renderer field reads \"%1\" (the renderer asked for, no fallback)").arg(asked_name));
	}
	// Plan 23: the GPU the whole program runs on. main started the engine on the adapter asked for (--gpu); the engine reads back
	// the adapter libobs's device is on, so this proves where it really runs.
	if (options.live) {
		const std::vector<DxgiAdapter> adapters = ListAdapters();
		QString expected_name;
		if (options.gpu_number == 0) {
			for (const DxgiAdapter &a : adapters)
				if (a.dxgi_index == kFirstAdapter) {
					expected_name = QString::fromStdString(a.written_name);
					break;
				}
		} else if (options.gpu_number <= (int)adapters.size()) {
			expected_name = QString::fromStdString(adapters[(size_t)options.gpu_number - 1].written_name);
		}
		Line(QStringLiteral("gpu: %1 (DXGI adapter %2; asked: %3)")
			     .arg(QString::fromStdString(engine.adapterName()))
			     .arg(engine.adapterIndex())
			     .arg(options.gpu_asked));
		Check(!expected_name.isEmpty() && QString::fromStdString(engine.adapterName()) == expected_name,
		      "the engine runs on the GPU asked for");
		const QString tick_object = QString::fromStdString(GpuEntryObjectName(options.gpu_number));
		const QAction *ticked = window.findChild<QAction *>(tick_object);
		Check(ticked && ticked->isChecked(), QStringLiteral("Video > Preferred GPU has the asked entry (%1) ticked").arg(tick_object));
	}

	// The default size: the check's settings hold no window geometry.
	const QRect default_frame = window.frameGeometry();
	{
		const QScreen *screen = window.screen();
		const QRect available = screen ? screen->availableGeometry() : QRect();
		const QRect frame = default_frame;
		QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
		Line(QStringLiteral("default size: window frame %1, picture area %2x%3, screen available %4")
			     .arg(RectText(frame))
			     .arg(stack ? stack->width() : 0)
			     .arg(stack ? stack->height() : 0)
			     .arg(RectText(available)));
		Check(available.isValid() && available.contains(frame),
		      "with no saved geometry the window's frame fits inside the available geometry of its screen");
	}
	if (!options.live) {
		Line(QStringLiteral("sound device after a made-up saved id: %1 (%2)")
			     .arg(window.settings().monitor_id, window.settings().monitor_name));
		Check(window.settings().monitor_id == QStringLiteral("default") &&
			      window.settings().monitor_name == QStringLiteral("Default"),
		      "a saved sound device that is not present falls back to \"default\"");
	}

	// The expected count needs the rate that was chosen; with the device default it is not known.
	const bool rate_known = !window.settings().resolution.isEmpty() && window.settings().frame_interval > 0;
	const double rate = rate_known ? 10'000'000.0 / (double)window.settings().frame_interval : 0.0;
	const double expected = rate * options.seconds;
	if (!options.live) {
		if (status.size() == 6)
			Check(status[0] == QStringLiteral("YAVCU test pattern, 360p 30"),
			      "the capture field reads \"YAVCU test pattern, 360p 30\"");
		Check((double)presented >= expected * 0.85, "at least 85 % of the expected frames were presented");
	} else {
		// The frame counts are judged by the frame-count rule above.
		const double monitor_hz = figures_hz;
		const bool expect_generating = yavcu::FrameGenActive(options.framegen, rate, monitor_hz);
		const bool can_show = monitor_hz >= rate * 2.0 * 0.97;
		if (options.framegen != yavcu::FrameGenMode::Off) {
			const QString fg_message =
				QStringLiteral("frame generation is %1 (mode %2, capture %3 fps, monitor %4 Hz)%5")
					.arg(expect_generating ? QStringLiteral("active") : QStringLiteral("idle"),
					     QString::fromLatin1(yavcu::FrameGenModeName(options.framegen)))
					.arg(rate, 0, 'f', 2)
					.arg(monitor_hz, 0, 'f', 2)
					.arg(window.frameGenerationError().isEmpty() ? QString()
									     : QStringLiteral(": ") + window.frameGenerationError());
			Check(window.frameGenerationActive() == expect_generating, fg_message);
		}
		if (window.frameGenerationActive() && yavcu::UsesOwnGenerator(options.framegen)) {
			// The panel's rate as the output reads it (the target is held to it); Qt's figure when that is not known. The
			// judged rate is the composition rate (see JudgeAdaptive).
			const double panel_hz = window.monitorHzForCheck();
			JudgeAdaptive(before, after, panel_hz > 0.0 ? panel_hz : monitor_hz, stage_dropped, options.target_fps,
				      screen_intervals, screen_off_refresh, yavcu::FrameGenMultiplier(options.framegen),
				      yavcu::GeneratorQuality{options.flow_scale, options.performance});
		} else if (window.frameGenerationActive()) {
			const quint64 generated = after.generated - before.generated;
			Check(generated * 10 >= presented * 9, "in-between frames were presented for at least 90 % of the real frames");
			Check(after.generate_ms <= 8.0, "the generator took at most 8 ms per frame");
			if (can_show) {
				Line(QStringLiteral("pickup to present %1 ms, %2 ms between the two presents of a pair (Present() "
						    "timings, printed, not judged: they do not describe the screen)")
					     .arg(after.delay_ms, 0, 'f', 2)
					     .arg(after.added_delay_ms, 0, 'f', 2));
				Line(QStringLiteral("pickup to screen %1 ms with frame generation; the target is at most 58 ms "
						    "(25 ms plus 33 ms)")
					     .arg(after.display_delay_ms, 0, 'f', 2));
				Check(after.display_delay_ms > 0.0 && after.display_delay_ms <= 58.0,
				      "with frame generation the mean time from pickup to the screen is at most 58 ms");
				const quint64 display_off_ns =
					PaceCatchUp::DisplayOffRemainingNs(after.catch_up_display_off_since_ns, NowNs());
				const QString display_state =
					display_off_ns ? QStringLiteral("off for %1 s more").arg((display_off_ns + 999'999'999ull) / 1'000'000'000ull)
						       : QStringLiteral("on");
				Line(QStringLiteral("catch-up: %1 in-between frames left out (%2 since the window was made), "
						    "%3 did not hold since the window was made, limit now %4 ms; display rule: %5 left out "
						    "(%8 since the window was made), %6 did not hold since the window was made, limit %7 ms, %9")
					     .arg(after.generation_skips - before.generation_skips)
					     .arg(after.generation_skips)
					     .arg(after.generation_skips_wasted)
					     .arg((double)after.catch_up_limit_ns / 1e6, 0, 'f', 0)
					     .arg(after.generation_skips_display - before.generation_skips_display)
					     .arg(after.generation_skips_display_wasted)
					     .arg((double)after.catch_up_display_limit_ns / 1e6, 0, 'f', 1)
					     .arg(after.generation_skips_display)
					     .arg(display_state));
				Line(QStringLiteral("catch-up, the longer look: %1 skips that held were followed by another within 2.5 times the interval between skips (2.5 s at the starting 1 s) and "
						    "counted as not held, since the window was made")
					     .arg(after.generation_skips_repeated - before.generation_skips_repeated));
				{
					// The compositor's side: from a real present's end to the screen, 2 refreshes normally, 3 when
					// it holds a frame more (measured with the console on, 2026-11-15). Counted in the periods of the
					// desktop's composition, as the catch-up's display rule does (the screen times are DXGI's frame
					// statistics, which run on the composition's clock; a 42 Hz panel composed at 60 Hz has 16.67 ms ones).
					const PaceSummary pace = SummarizePace(pace_trace);
					const double composition_hz = CompositionRefreshHz();
					const double leg_hz = composition_hz > 0.0 ? composition_hz : monitor_hz;
					const double leg_limit_ms = leg_hz > 0.0 ? 2.5 * 1000.0 / leg_hz : 0.0;
					const double leg_ms = (double)pace.two.present_to_display_median_ns / 1e6;
					if (pace.two.with_display >= 30) {
						Line(QStringLiteral("present end to screen: the median of %1 real presents is %2 ms; below 2.5 "
								    "refreshes of the desktop's composition (%3 ms)")
							     .arg(pace.two.with_display)
							     .arg(leg_ms, 0, 'f', 2)
							     .arg(leg_limit_ms, 0, 'f', 2));
						Check(leg_ms < leg_limit_ms,
						      "with frame generation the median time from a real present's end to the screen is "
						      "below 2.5 refreshes of the desktop's composition (the compositor holds no extra frame)");
					} else {
						Line(QStringLiteral("present end to screen is not judged: fewer than 30 real presents have a "
								    "screen time"));
					}
				}
				// Judged on the screen, not on the Present() calls: those return unevenly (the wait before
				// each present) while the frames reach the screen evenly.
				const double refresh_ms = monitor_hz > 0.0 ? 1000.0 / monitor_hz : 0.0;
				Line(QStringLiteral("present interval jitter %1 ms (printed, not judged); one monitor refresh %2 ms")
					     .arg(after.jitter_ms, 0, 'f', 2)
					     .arg(refresh_ms, 0, 'f', 2));
				Check(after.display_delay_ms > 0.0 && after.display_delay_ms <= 3.0 * refresh_ms + 5.0,
				      QStringLiteral("with frame generation the mean time from pickup to the screen is at most 3 "
						     "monitor refreshes plus 5 ms (%1 ms; the limit is for a mean over at least one "
						     "drift cycle between the capture and the monitor)")
					      .arg(3.0 * refresh_ms + 5.0, 0, 'f', 2));
				Check(after.displayed > 0 && after.display_missed * 100 <= after.displayed,
				      "the display time of at least 99 % of the presents was seen");
				// The generated output has twice the capture rate, whatever the monitor's rate.
				const double output_interval_ms = 1000.0 / (rate * 2.0);
				Check(std::abs(after.display_interval_ms - output_interval_ms) <= 0.5,
				      "on the screen the presents are half a capture interval apart in the mean (within 0.5 ms)");
				if (std::abs(monitor_hz - rate * 2.0) <= rate * 2.0 * 0.03)
					Check(after.display_jitter_ms <= 2.0, "on the screen the interval jitter is at most 2 ms standard deviation");
				else
					Line(QStringLiteral("on the screen the interval jitter is %1 ms (printed, not judged: the monitor's "
							    "rate is not twice the capture rate, so the frames cannot be evenly spaced)")
						     .arg(after.display_jitter_ms, 0, 'f', 2));
				Check(std::abs(after.fps - rate * 2.0) <= rate * 2.0 * 0.05, "the output rate is within 5 % of twice the capture rate");
			} else {
				Line(QStringLiteral("frame generation is forced on a monitor that cannot show twice the capture rate "
						    "(%1 Hz for %2 fps): output loss, delay, jitter and output rate are not judged")
					     .arg(monitor_hz, 0, 'f', 2)
					     .arg(rate, 0, 'f', 2));
			}
		} else {
			// Off, or Auto with the rates saying idle: the plain rule.
			Check(after.delay_ms <= 25.0, "the mean delay from pickup to present is at most 25 ms");
		}
	}

	// The capture message: a screen reader must read the message itself, not a fixed name.
	QLabel *message = window.findChild<QLabel *>(QStringLiteral("captureMessage"));
	QAccessibleInterface *message_iface = message ? QAccessible::queryAccessibleInterface(message) : nullptr;
	const QString message_name = message_iface ? message_iface->text(QAccessible::Name) : QString();
	Line(QStringLiteral("capture message: text \"%1\", accessible name \"%2\"")
		     .arg(message ? message->text() : QStringLiteral("(missing)"), message_name));
	Check(message && message_name == message->text() && message_name != QStringLiteral("Capture status"),
	      "the capture message's accessible name is its text");

	Line(QStringLiteral("messages since the start: %1").arg(window.messagesForCheck().join(" | ")));
	Check(window.messagesForCheck().contains(QStringLiteral("Picture shown")),
	      "the first picture shows the message \"Picture shown\"");

	// The program has no View > Announce Status; F10 is the key of Take Screenshot (Both) and of no other action.
	QStringList f10_owners;
	for (const QAction *action : window.findChildren<QAction *>())
		for (const QKeySequence &shortcut : action->shortcuts())
			if (shortcut == QKeySequence(Qt::Key_F10))
				f10_owners << action->objectName();
	Check(!window.findChild<QAction *>(QStringLiteral("announceStatus")), "View has no action \"announceStatus\"");
	Check(f10_owners == QStringList({QStringLiteral("screenshotBoth")}),
	      "F10 is the key of Take Screenshot (Both) and of no other action");

	// Plan 10: the sync test after the measuring period, once every figure and judged line of the period has been taken (the loss,
	// handoff and frame count figures, the status bar, the messages "Picture shown" check), so its gray frames and beeps touch
	// none of them; it clears the recorded messages and leaves the sound muted at the volume it found. The restarts, the
	// audio checks and the dialog checks that follow do not read the period.
	if (options.live && options.sync_test)
		uicheck::RunSyncMarks(window);
	if (options.live && options.record && options.sync_test)
		live_record.finish(0, true);

	if (!options.live)
		uicheck::CheckWindowBehaviour(engine, window, message, rate);

	uicheck::CheckCaptureSourceEntry(window, options.live);

	uicheck::CheckAudio(engine, window, options.live);

	uicheck::CheckCaptureSourceDialog(engine, window);

	if (!options.live)
		uicheck::CheckWindowCaptureSource(engine, window);

	if (!options.live)
		uicheck::CheckGameCaptureSource(engine, window, options.game_target_path);

	if (!options.live) {
		uicheck::CheckFrameGeneration(window);
		uicheck::CheckFrameRateLimit(window);
		uicheck::CheckPreviewWindow(window);
		uicheck::CheckPlugins(engine, window, options.test_plugins);
		uicheck::CheckFilterPanel(engine, options.test_plugins);
		uicheck::CheckFilters(engine, window, options.test_plugins, temp.path());
		uicheck::CheckFilterToggles(engine, window);
		uicheck::CheckReshadeFilter(engine, window, temp.path());
		uicheck::CheckVideoMenu(window);
		uicheck::CheckDeinterlace(engine, window);
		uicheck::CheckRenderer(window);
		uicheck::CheckPreferredGpu(engine, window);
		uicheck::CheckScaling(window);
		uicheck::CheckScreenshots(engine, window);
		uicheck::CheckAdaptive(window);
		uicheck::CheckMultipliers(window);
		uicheck::CheckDriverMode(window);
		uicheck::CheckGeneratorQuality(window);
		uicheck::CheckAdvancedStatusBar(window);
		uicheck::CheckTheme(window, engine, options.report_path);
		uicheck::CheckVolumeControl(window, engine);
		uicheck::CheckStatusMessage(window, engine, options.report_path);
		uicheck::CheckHighContrast(window);
		uicheck::CheckPictureClicks(window);
		{
			QElapsedTimer record_clock;
			record_clock.start();
			uicheck::CheckRecording(engine, window, temp.path());
			const qint64 record_ms = record_clock.elapsed();
			Line(QStringLiteral("the recording section took %1 ms").arg(record_ms));
			Check(record_ms <= 20000, "the recording section takes at most 20 seconds");
		}
	}

	// Live only, after the measuring period: restarts on the same device, then the dialog's list query
	// while frames flow.
	if (options.live) {
		uicheck::CheckRestarts(engine, window);
		uicheck::CheckEnumeration(engine, window);
	}

	if (!options.live) {
		const IFrameSource::SourceLoss loss = engine.frames().loss();
		Line(QStringLiteral("frame loss at the end: %1 skipped, %2 late, %3 upstream gaps, graphics device lost: %4")
			     .arg(loss.skipped)
			     .arg(loss.late)
			     .arg(loss.upstream_gaps)
			     .arg(loss.device_lost ? QStringLiteral("yes") : QStringLiteral("no")));
		Check(loss.skipped == 0 && !loss.device_lost, "the frame tap skipped no frame during the check");
	}

	window.close();
	if (!options.live)
		Check(!QFile::exists(temp.filePath("yavcu.ini")),
		      "the check's window saved no settings file (nothing is saved from a check's window)");

	// A saved geometry that lies entirely off every screen is replaced by the default size.
	if (!options.live) {
		uicheck::CheckOffScreenGeometry(engine, settings, temp.path(), default_frame);
		uicheck::CheckAdvancedBarDefaultSize(engine, settings, temp.path());
		uicheck::CheckScalingRestored(engine, settings, temp.path());
		uicheck::CheckScreenshotKeysRestored(engine, settings, temp.path());
		uicheck::CheckAdaptiveRestored(engine, settings, temp.path());
		uicheck::CheckMultipliersRestored(engine, settings, temp.path());
		uicheck::CheckGeneratorQualityRestored(engine, settings, temp.path());
		uicheck::CheckRendererRestored(engine, settings, temp.path());
		uicheck::CheckGpuRestored(engine, settings, temp.path());
		uicheck::CheckProfiles(engine, settings, temp.path());
	}

	Line(QStringLiteral("announcement events during the check: %1 (accessibility active: %2)")
		     .arg(check::AnnouncementEvents())
		     .arg(check::YesNo(QAccessible::isActive())));
	Check(check::AnnouncementEvents() == 0, "the program sent no announcement to a screen reader");

	RunFor(100); // deliver the last foreground events
	check::CheckForeground(foreground_watch);
	return check::Finish();
}
