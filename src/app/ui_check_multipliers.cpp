// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's section of Always x3 and Always x4 (plan 9).
#include <climits>
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QRegularExpression>
#include <QTemporaryDir>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/adaptive.h"
#include "core/settings.h"
#include "core/status_text.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {

// The Gen figure of a multiplier: "Gen <real> x<n> to <shown> fps <time> ms", or "..., held to ..." when held. The real rate
// within 2 of real_fps, the shown rate within 3 % of shown_fps, a measured time above 0.
bool GenFigureFits(const QString &gen, int multiplier, bool held, double real_fps, double shown_fps)
{
	const QString pattern = QStringLiteral("^Gen (\\d+) x%1%2 (\\d+) fps (\\d+\\.\\d) ms$")
					.arg(multiplier)
					.arg(held ? QStringLiteral(", held to") : QStringLiteral(" to"));
	const QRegularExpressionMatch m = QRegularExpression(pattern).match(gen);
	return m.hasMatch() && qAbs(m.captured(1).toDouble() - real_fps) <= 2.0 &&
	       qAbs(m.captured(2).toDouble() - shown_fps) <= shown_fps * 0.03 && m.captured(3).toDouble() > 0.0;
}

} // namespace

void CheckMultipliers(MainWindow &window)
{
	QMenu *framegen = window.findChild<QMenu *>(QStringLiteral("frameGen"));
	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *x2 = window.findChild<QAction *>(QStringLiteral("frameGen2"));
	QAction *adaptive = window.findChild<QAction *>(QStringLiteral("frameGen3"));
	QAction *x3 = window.findChild<QAction *>(QStringLiteral("frameGen4"));
	QAction *x4 = window.findChild<QAction *>(QStringLiteral("frameGen5"));
	Check(framegen && off && x2 && adaptive && x3 && x4,
	      "Always x3 (frameGen4) and Always x4 (frameGen5) exist beside Off, Always x2 and Adaptive");
	if (!framegen || !off || !x2 || !adaptive || !x3 || !x4)
		return;
	const QList<QAction *> actions = framegen->actions();
	Check(actions.indexOf(x3) == actions.indexOf(x2) + 1 && actions.indexOf(x4) == actions.indexOf(x3) + 1 &&
		      actions.indexOf(adaptive) == actions.indexOf(x4) + 1,
	      "Always x3 and Always x4 follow Always x2 in that order, and Adaptive follows them");
	Check(x3->text() == QStringLiteral("Always x&3") && x4->text() == QStringLiteral("Always x&4"),
	      "the entries read \"Always x3\" and \"Always x4\", with the access keys 3 and 4");
	Check(x3->isCheckable() && x4->isCheckable() && x3->actionGroup() == off->actionGroup() &&
		      x4->actionGroup() == off->actionGroup(),
	      "Always x3 and Always x4 are tick entries of the frame generation group");
	Check(!x3->statusTip().isEmpty() && !x4->statusTip().isEmpty(), "Always x3 and Always x4 have a status tip");
	Check(window.settings().framegen_adaptive_notice_shown, "the Adaptive notice's flag is set (CheckAdaptive recorded it)");

	// x3 chosen: the message, the setting and the tick; no notice, Adaptive's was shown already.
	const QString notice = QString::fromStdString(AdaptiveNoticeText());
	const int notices_before = (int)window.noticesForCheck().size();
	window.clearMessagesForCheck();
	x3->trigger();
	Line(QStringLiteral("Always x3 chosen: messages \"%1\"").arg(window.messagesForCheck().join(QStringLiteral(" | "))));
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Frame generation always x3")}) &&
		      window.settings().framegen_mode == FrameGenMode::X3 && x3->isChecked(),
	      "choosing Always x3 shows the message \"Frame generation always x3\", sets the setting and ticks the entry");
	Check(NoticesWith(window, notices_before, notice) == 0, "after Adaptive's notice was shown, Always x3 shows none");

	// x3 running on the 30 fps test pattern (every picture new): 3 x 30 = 90 fps, held to the monitor's rate below 89.5 Hz.
	int ready_ms = -1;
	for (int waited = 0; waited <= 30000; waited += 25) {
		if (window.frameGenerationActive()) {
			ready_ms = waited;
			break;
		}
		RunFor(25);
	}
	Line(QStringLiteral("Always x3 active %1 ms after it was chosen (-1: not within 30 s); error \"%2\"")
		     .arg(ready_ms)
		     .arg(window.frameGenerationError()));
	Check(ready_ms >= 0, "Always x3 starts the program's own generator on the test pattern within 30 seconds");
	// Plan 11: Adaptive's build saved the kernels to this check's cache folder, so x3 loads them from there.
	Check(ready_ms >= 0 && ready_ms <= 2000, "Always x3 starts from the shader cache within 2 seconds");
	QAction *advanced = window.findChild<QAction *>(QStringLiteral("advancedStatus"));
	Check(advanced != nullptr, "View > Advanced Status Bar exists");
	if (advanced)
		advanced->trigger();
	RunFor(3000);
	const double hz = window.monitorHzForCheck();
	const bool held3 = 90.0 > hz * 1.005;
	const double shown3 = hz > 0.0 ? qMin(90.0, hz) : 90.0;
	const QStringList status = window.statusTexts();
	QString gen = GenFigure(window);
	StatsSnapshot s = window.stats();
	Line(QStringLiteral("with Always x3: status field \"%1\", Gen figure \"%2\", the stage's target %3 fps (held %4), monitor %5 Hz")
		     .arg(status.size() == 6 ? status[2] : QString(), gen)
		     .arg(s.adaptive_target_fps, 0, 'f', 2)
		     .arg(check::YesNo(s.adaptive_held))
		     .arg(hz, 0, 'f', 2));
	Check(status.size() == 6 && status[2] == QStringLiteral("Frame gen: x3"), "the frame generation field reads \"Frame gen: x3\"");
	Check(GenFigureFits(gen, 3, held3, 30.0, shown3),
	      QStringLiteral("the Gen figure reads \"Gen 30 x3%1 %2 fps <time> ms\" (the real rate within 2, the shown rate within 3 %, "
			     "a measured time)")
		      .arg(held3 ? QStringLiteral(", held to") : QStringLiteral(" to"))
		      .arg(shown3, 0, 'f', 0));
	Check(qAbs(s.adaptive_target_fps - shown3) <= 0.01 && s.adaptive_held == held3,
	      "the stage's target is 3 times the test pattern's 30 fps held to the monitor's rate, and its hold is reported");
	// The Audio figure and D read together once D holds still (bug sweep 5's D11, WaitForSteadyAdaptiveDelay).
	const bool steady = WaitForSteadyAdaptiveDelay(window);
	const int audio_ms = AudioFigureMs(window);
	const double delay_ms = window.stats().adaptive_delay_ms;
	const int expected_audio_ms = AdaptiveAudioDelayMs(delay_ms, hz);
	Line(QStringLiteral("Audio figure %1 ms, Adaptive's rule from D %2 ms: %3 ms; D held still %4")
		     .arg(audio_ms)
		     .arg(delay_ms, 0, 'f', 2)
		     .arg(expected_audio_ms)
		     .arg(steady ? QStringLiteral("yes") : QStringLiteral("no (not within 12 s)")));
	Check(audio_ms != INT_MIN && qAbs(audio_ms - expected_audio_ms) <= 3,
	      "with Always x3 the Audio figure follows D as with Adaptive (D plus half a refresh, within 3 ms)");

	// x4 while x3 runs: only the multiplier changes, the generator keeps running.
	window.clearMessagesForCheck();
	x4->trigger();
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Frame generation always x4")}) &&
		      window.settings().framegen_mode == FrameGenMode::X4 && x4->isChecked(),
	      "choosing Always x4 shows the message \"Frame generation always x4\", sets the setting and ticks the entry");
	bool stayed = true;
	for (int waited = 0; waited < 1500; waited += 50) {
		stayed = stayed && window.frameGenerationActive();
		RunFor(50);
	}
	Check(stayed, "from Always x3 to Always x4 the generator keeps running (it is not started again)");
	const bool held4 = 120.0 > hz * 1.005;
	const double shown4 = hz > 0.0 ? qMin(120.0, hz) : 120.0;
	gen = GenFigure(window);
	s = window.stats();
	Line(QStringLiteral("with Always x4: status field \"%1\", Gen figure \"%2\", the stage's target %3 fps (held %4)")
		     .arg(window.statusTexts().value(2), gen)
		     .arg(s.adaptive_target_fps, 0, 'f', 2)
		     .arg(check::YesNo(s.adaptive_held)));
	Check(window.statusTexts().value(2) == QStringLiteral("Frame gen: x4") && GenFigureFits(gen, 4, held4, 30.0, shown4) &&
		      qAbs(s.adaptive_target_fps - shown4) <= 0.01 && s.adaptive_held == held4,
	      "with Always x4 the field reads \"Frame gen: x4\", the Gen figure names x4 and its hold, and the stage's target is 4 times "
	      "30 fps held to the monitor's rate");

	// Target Frame Rate... while x4 runs: the value is saved for Adaptive, the message says x3 and x4 do not use it, the target
	// stays the multiplier's.
	window.clearMessagesForCheck();
	window.applyTargetFpsForCheck(72);
	RunFor(500);
	const QString unused = QString::fromStdString(TargetFrameRateUnusedMessage());
	Check(window.messagesForCheck() == QStringList({unused}) && window.settings().framegen_target_fps == 72 &&
		      qAbs(window.stats().adaptive_target_fps - shown4) <= 0.01,
	      QStringLiteral("a target of 72 while Always x4 runs is saved, shows the message \"%1\" and leaves x4's target as it is")
		      .arg(unused));

	// The settings, with x4 and the target, survive a save and a load unchanged.
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
		Settings loaded;
		const bool saved = dir.isValid() && SaveSettings(path, window.settings());
		const bool read = saved && LoadSettings(path, &loaded) == LoadResult::Loaded;
		Check(read && loaded == window.settings() && loaded.framegen_mode == FrameGenMode::X4 && loaded.framegen_target_fps == 72,
		      "the window's settings, Always x4 and the target included, survive a save and a load unchanged");
	}

	// Back to the defaults, so later sections are not affected.
	window.applyTargetFpsForCheck(0);
	if (advanced)
		advanced->trigger();
	off->trigger();
	RunFor(800);
	window.clearMessagesForCheck();
	Check(window.settings().framegen_mode == FrameGenMode::Off && window.settings().framegen_target_fps == 0 &&
		      !window.frameGenerationActive() && window.statusTexts().value(2) == QStringLiteral("Frame gen: off"),
	      "Off ends Always x4: the settings end with frame generation off, the field reads \"Frame gen: off\"");
}

void CheckMultipliersRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	// Windows started with x3 and with x4 (as a saved yavcu.ini gives them) tick their entry; the notice comes from the menu
	// choice only, so none is shown and the flag stays clear.
	const FrameGenMode modes[2] = {FrameGenMode::X3, FrameGenMode::X4};
	const QString names[2] = {QStringLiteral("frameGen4"), QStringLiteral("frameGen5")};
	for (int i = 0; i < 2; ++i) {
		Settings with = settings;
		with.window_geometry.clear();
		with.framegen_mode = modes[i];
		with.framegen_adaptive_notice_shown = false;
		MainWindow restored(engine, with, QString(), folder, true, true);
		restored.show();
		RunFor(800);
		QAction *entry = restored.findChild<QAction *>(names[i]);
		Check(entry && entry->isChecked() && restored.settings().framegen_mode == modes[i] &&
			      restored.noticesForCheck().isEmpty() && !restored.settings().framegen_adaptive_notice_shown,
		      QStringLiteral("a window started with %1 ticks its entry and shows no notice")
			      .arg(QString::fromLatin1(FrameGenModeName(modes[i]))));
		restored.close();
	}
	// The notice once across x3, x4 and Adaptive: a window whose flag is clear records it at the first of them only.
	Settings with = settings;
	with.window_geometry.clear();
	with.framegen_mode = FrameGenMode::Off;
	with.framegen_adaptive_notice_shown = false;
	MainWindow fresh(engine, with, QString(), folder, true, true);
	fresh.show();
	RunFor(800);
	QAction *off = fresh.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *adaptive = fresh.findChild<QAction *>(QStringLiteral("frameGen3"));
	QAction *x3 = fresh.findChild<QAction *>(QStringLiteral("frameGen4"));
	QAction *x4 = fresh.findChild<QAction *>(QStringLiteral("frameGen5"));
	if (off && adaptive && x3 && x4) {
		const QString notice = QString::fromStdString(AdaptiveNoticeText());
		x4->trigger();
		RunFor(300);
		const int after_x4 = NoticesWith(fresh, 0, notice);
		x3->trigger();
		RunFor(300);
		adaptive->trigger();
		RunFor(300);
		Line(QStringLiteral("notice once across the three: after Always x4 %1, after Always x3 and Adaptive %2")
			     .arg(after_x4)
			     .arg(NoticesWith(fresh, 0, notice)));
		Check(after_x4 == 1 && NoticesWith(fresh, 0, notice) == 1 && fresh.settings().framegen_adaptive_notice_shown,
		      "Always x4 chosen first records the Adaptive notice once; Always x3 and Adaptive after it record none");
		off->trigger();
		RunFor(300);
	} else {
		Check(false, "the fresh window has Off, Adaptive, Always x3 and Always x4");
	}
	fresh.close();
}

} // namespace uicheck
