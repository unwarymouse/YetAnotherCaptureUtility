// SPDX-License-Identifier: GPL-2.0-or-later
#include <climits>
#include <QAction>
#include <QActionGroup>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QWidget>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/adaptive.h"
#include "core/settings.h"
#include "core/status_text.h"
#include "output/monitor.h"
#include "ui/main_window.h"
#include "ui/target_frame_rate_dialog.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {

// The monitor's rate from the one source the window and the output use (MonitorRefreshHz on the picture window).
double ScreenHz(const MainWindow &window)
{
	return window.monitorHzForCheck();
}

// The widgets of `visual` in the order Tab reaches them from the first one.
QList<QWidget *> TabChain(const QList<QWidget *> &visual)
{
	QList<QWidget *> chain;
	QWidget *w = visual.first();
	for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
		if (visual.contains(w) && !chain.contains(w))
			chain << w;
	return chain;
}

// The outcome of MeasurePresentGaps: when the generator became active (-1: it did not within the time) and the longest time the
// output's count of presented pictures stood still.
struct PresentGaps {
	int ready_ms = -1;
	qint64 max_gap_ms = 0;
};

// Watches the presented pictures for `limit_ms` from now, or, with `stop_when_active`, until the frame generator is active.
PresentGaps MeasurePresentGaps(const MainWindow &window, qint64 limit_ms, bool stop_when_active)
{
	PresentGaps result;
	QElapsedTimer clock;
	clock.start();
	quint64 counted = window.stats().presented;
	qint64 changed_ms = 0;
	for (;;) {
		const qint64 now = clock.elapsed();
		const quint64 presented = window.stats().presented;
		if (presented != counted) {
			counted = presented;
			result.max_gap_ms = qMax(result.max_gap_ms, now - changed_ms);
			changed_ms = now;
		}
		if (stop_when_active && window.frameGenerationActive()) {
			result.ready_ms = (int)now;
			break;
		}
		if (now > limit_ms)
			break;
		RunFor(25);
	}
	result.max_gap_ms = qMax(result.max_gap_ms, clock.elapsed() - changed_ms);
	return result;
}

} // namespace

// The notices recorded from position `from` on that contain `text`.
int NoticesWith(const MainWindow &window, int from, const QString &text)
{
	const QStringList notices = window.noticesForCheck();
	int n = 0;
	for (int i = from; i < notices.size(); ++i)
		n += notices[i].contains(text) ? 1 : 0;
	return n;
}

// The advanced status bar's seventh text, the Audio figure, as a number of ms; INT_MIN when it is not that text.
// (Plan 10: the bar has thirteen texts, the Sync figure being the last.)
int AudioFigureMs(const MainWindow &window)
{
	const QStringList t = window.advancedStatusTexts();
	const QRegularExpressionMatch m =
		QRegularExpression(QStringLiteral("^Audio ([+-]?\\d+) ms$")).match(t.size() == 13 ? t[6] : QString());
	return m.hasMatch() ? m.captured(1).toInt() : INT_MIN;
}

// Waits until Adaptive's D held still (within 0.5 ms) across two reads 600 ms apart, at most 20 times (bug sweep 5's D11): the
// Audio figure is written from the poll before (the bar is updated before the frame generation, main_window.cpp's poll) and moves
// only by 3 ms or more (applyAudioDelay), so while D still moves (10 ms a second as it shrinks after a start-up hitch) the figure
// and a D read at the same moment differ by more than the step. Returns whether D held still.
bool WaitForSteadyAdaptiveDelay(const MainWindow &window)
{
	double before = window.stats().adaptive_delay_ms;
	for (int i = 0; i < 20; ++i) {
		RunFor(600);
		const double now = window.stats().adaptive_delay_ms;
		if (qAbs(now - before) < 0.5)
			return true;
		before = now;
	}
	return false;
}

// The advanced status bar's sixth text, the Gen figure; empty while the bar is off.
QString GenFigure(const MainWindow &window)
{
	const QStringList t = window.advancedStatusTexts();
	return t.size() == 13 ? t[5] : QString();
}

void CheckAdaptive(MainWindow &window)
{
	// The submenu: Off, Auto, Always x2, Always x3, Always x4 (plan 9), Adaptive, Driver (plan 18), a separator, Target Frame Rate...,
	// a separator, Flow Scale and Performance Mode (plan 20).
	QMenu *framegen = window.findChild<QMenu *>(QStringLiteral("frameGen"));
	Check(framegen != nullptr, "Video > Frame Generation exists");
	if (!framegen)
		return;
	const QStringList expected = {QStringLiteral("&Off"), QStringLiteral("&Auto (x2 when the capture is at most half the monitor rate)"),
				      QStringLiteral("Always &x2"), QStringLiteral("Always x&3"), QStringLiteral("Always x&4"),
				      QStringLiteral("A&daptive (to the target frame rate)"), QStringLiteral("D&river (Fluid Motion Frames)"),
				      QStringLiteral("&Target Frame Rate..."),
					      QStringLiteral("Flow &Scale"), QStringLiteral("&Performance Mode")};
	const QStringList entries = EntryTexts(*framegen);
	Line(QStringLiteral("Frame Generation entries: %1").arg(WithoutAmpersand(entries).join(QStringLiteral(" | "))));
	Check(entries == expected, "Frame Generation holds Off, Auto, Always x2, Always x3, Always x4, Adaptive, Driver, Target "
				   "Frame Rate..., Flow Scale and Performance Mode, with the design's access keys");
	const QList<QAction *> actions = framegen->actions();
	Check(actions.size() == 12 && actions[7]->isSeparator() && actions[9]->isSeparator(),
	      "a separator stands between Driver and Target Frame Rate..., and one between Target Frame Rate... and Flow Scale");
	QStringList keys;
	Check(UniqueKeys(entries, &keys), "every Frame Generation entry has an access key and no two share one (3 and 4 for Always "
					  "x3 and x4, D for Adaptive, R for Driver, T for Target Frame Rate..., S for Flow Scale, P for Performance Mode)");
	Line(QStringLiteral("Frame Generation access keys: %1").arg(keys.join(QStringLiteral(", "))));
	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *adaptive = window.findChild<QAction *>(QStringLiteral("frameGen3"));
	QAction *target = window.findChild<QAction *>(QStringLiteral("targetFrameRate"));
	Check(off && adaptive && target && adaptive->isCheckable() && adaptive->actionGroup() &&
		      adaptive->actionGroup() == off->actionGroup() && adaptive->actionGroup()->isExclusive(),
	      "Adaptive (frameGen3) is a tick entry of the same exclusive group as Off, Auto and Always x2; Target Frame Rate... is "
	      "targetFrameRate");
	if (!off || !adaptive || !target)
		return;
	Check(window.settings().framegen_target_fps == 0 && !window.settings().framegen_adaptive_notice_shown,
	      "the target starts at the monitor's refresh rate and the Adaptive notice has not been shown");

	const int notices_before = (int)window.noticesForCheck().size();
	const QString notice = QString::fromStdString(AdaptiveNoticeText());

	// Plan 11: Adaptive chosen and, after 1 s (its cold compile runs: this check's cache folder is empty), turned off again. The
	// presents must keep going while the abandoned build runs on. (This first Adaptive records the notice, as the next one would.)
	adaptive->trigger();
	RunFor(1000);
	off->trigger();
	const PresentGaps off_gaps = MeasurePresentGaps(window, 1500, false);
	Line(QStringLiteral("Adaptive turned off 1 s into its first compile: longest time without a present in the next 1.5 s %1 ms")
		     .arg(off_gaps.max_gap_ms));
	Check(off_gaps.max_gap_ms <= 250, "turning Adaptive off while its shaders compile keeps the presents going (no gap above 250 ms)");

	// Adaptive chosen: the message, the setting, the tick and the notice, recorded once (no box opens in a check's window).
	window.clearMessagesForCheck();
	adaptive->trigger();
	const double hz = ScreenHz(window);
	const QString message = QString::fromStdString(AdaptiveMessage(0, hz));
	Line(QStringLiteral("monitor rate: %1 Hz by the output's source (MonitorRefreshHz), %2 Hz by Qt's screen; the desktop is composed "
			    "at %3 Hz (CompositionRefreshHz)")
		     .arg(hz, 0, 'f', 2)
		     .arg(window.screen() ? window.screen()->refreshRate() : 0.0, 0, 'f', 2)
		     .arg(CompositionRefreshHz(), 0, 'f', 2));
	Line(QStringLiteral("Adaptive chosen: messages \"%1\", Adaptive notices %2")
		     .arg(window.messagesForCheck().join(QStringLiteral(" | ")))
		     .arg(NoticesWith(window, notices_before, notice)));
	Check(window.messagesForCheck() == QStringList({message}), QStringLiteral("choosing Adaptive shows the message \"%1\"").arg(message));
	Check(window.settings().framegen_mode == FrameGenMode::Adaptive && adaptive->isChecked(),
	      "choosing Adaptive sets the setting and ticks the entry");
	Check(NoticesWith(window, notices_before, notice) == 1 && window.settings().framegen_adaptive_notice_shown,
	      "the first Adaptive records the notice \"Adaptive frame generation adds delay: ...\" once and sets its flag");

	// Running on the 30 fps test pattern (every picture new): the generator starts, the field and the Gen figure follow.
	// (a) While the generator's shaders compile, real frames keep being presented: the longest time the output's count of
	// presented pictures stood still is judged. (b) Adaptive starts: judged within 30 s (a hang limit), the time printed.
	const PresentGaps gaps = MeasurePresentGaps(window, 30000, true);
	const int ready_ms = gaps.ready_ms;
	const qint64 max_gap_ms = gaps.max_gap_ms;
	Line(QStringLiteral("Adaptive active %1 ms after it was chosen (-1: not within 30 s); longest time without a present meanwhile "
			    "%2 ms; error \"%3\"")
		     .arg(ready_ms)
		     .arg(max_gap_ms)
		     .arg(window.frameGenerationError()));
	Check(max_gap_ms <= 250, "while Adaptive prepares its generator, real frames keep being presented (no gap above 250 ms)");
	Check(ready_ms >= 0, "Adaptive frame generation starts on the test pattern (its shaders compiled ahead) within 30 seconds");
	QAction *advanced = window.findChild<QAction *>(QStringLiteral("advancedStatus"));
	Check(advanced != nullptr, "View > Advanced Status Bar exists");
	if (advanced)
		advanced->trigger();
	RunFor(3000);
	const QStringList status = window.statusTexts();
	const QString gen = GenFigure(window);
	Line(QStringLiteral("with Adaptive: status field \"%1\", Gen figure \"%2\"").arg(status.size() == 6 ? status[2] : QString(), gen));
	Check(status.size() == 6 && status[2] == QStringLiteral("Frame gen: adaptive"), "the frame generation field reads \"Frame gen: adaptive\"");
	const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("^Gen (\\d+) to (\\d+) fps (\\d+\\.\\d) ms$")).match(gen);
	Check(m.hasMatch() && m.captured(1).toInt() >= 28 && m.captured(1).toInt() <= 32,
	      "the Gen figure reads \"Gen <real> to <shown> fps <time> ms\" with a measured time (not \"--\"), the real rate being the "
	      "test pattern's 30 fps (within 2)");
	Check(m.hasMatch() && m.captured(3).toDouble() > 0.0 && qAbs(m.captured(2).toDouble() - hz) <= hz * 0.03,
	      QStringLiteral("the Gen figure's shown rate is the effective target, the monitor's rate of %1 Hz at the default target "
			     "(within 3 %), also when the desktop is composed faster, and its time is above 0")
		      .arg(hz, 0, 'f', 2));
	// The sound's delay follows D: with Sync Offset 0 the Audio figure is within 3 ms (the step the delay is changed in) of
	// D plus half a refresh, and above half a refresh. Read together once D holds still.
	const bool steady = WaitForSteadyAdaptiveDelay(window);
	const int audio_ms = AudioFigureMs(window);
	const double delay_ms = window.stats().adaptive_delay_ms;
	const int expected_audio_ms = AdaptiveAudioDelayMs(delay_ms, hz);
	Line(QStringLiteral("Audio figure %1 ms, Adaptive's rule from D %2 ms and %3 Hz: %4 ms, Sync Offset %5 ms; D held still %6")
		     .arg(audio_ms)
		     .arg(delay_ms, 0, 'f', 2)
		     .arg(hz, 0, 'f', 2)
		     .arg(expected_audio_ms)
		     .arg(window.settings().audio_sync_offset_ms)
		     .arg(steady ? QStringLiteral("yes") : QStringLiteral("no (not within 12 s)")));
	Check(window.settings().audio_sync_offset_ms == 0 && audio_ms != INT_MIN && qAbs(audio_ms - expected_audio_ms) <= 3 &&
		      audio_ms > 500.0 / hz,
	      "with Adaptive running, the Audio figure is D plus half a refresh within 3 ms, and above half a refresh");
	if (advanced)
		advanced->trigger(); // the bar off again, as the next section expects
	RunFor(200);

	// Off and Adaptive again: no second notice.
	off->trigger();
	RunFor(300);
	adaptive->trigger();
	RunFor(300);
	Check(NoticesWith(window, notices_before, notice) == 1, "the Adaptive notice is recorded once only");

	// The Target Frame Rate dialog, built as the window builds it and inspected without exec() or activation.
	{
		TargetFrameRateDialog dialog(0, &window);
		QRadioButton *monitor = dialog.findChild<QRadioButton *>(QStringLiteral("targetMonitor"));
		QRadioButton *custom = dialog.findChild<QRadioButton *>(QStringLiteral("targetCustom"));
		QSpinBox *fps = dialog.findChild<QSpinBox *>(QStringLiteral("targetFps"));
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		const bool found = monitor && custom && fps && ok && cancel;
		Check(found && dialog.windowTitle() == QStringLiteral("Target Frame Rate"),
		      "the Target Frame Rate dialog has its title, Monitor's refresh rate, Custom, the number field, OK and Cancel");
		if (found) {
			QLabel *label = nullptr;
			for (QLabel *l : dialog.findChildren<QLabel *>())
				if (l->buddy() == fps)
					label = l;
			Check(monitor->text() == QStringLiteral("Monitor's &refresh rate") && custom->text() == QStringLiteral("&Custom") && label &&
				      label->text() == QStringLiteral("&Frames per second:"),
			      "Monitor's refresh rate, Custom and Frames per second have their texts with access keys");
			Check(fps->accessibleName().contains(QStringLiteral("Frames per second")) &&
				      fps->accessibleDescription() == QStringLiteral("Enabled when Custom is chosen."),
			      "the number field's accessible name contains its label \"Frames per second\", its description says when it is enabled");
			QStringList dialog_keys;
			Check(label && UniqueKeys({monitor->text(), custom->text(), label->text()}, &dialog_keys),
			      "the Target Frame Rate dialog's access keys are unique");
			Line(QStringLiteral("Target Frame Rate dialog access keys: %1").arg(dialog_keys.join(QStringLiteral(", "))));
			Check(fps->minimum() == kTargetFpsMin && fps->maximum() == kTargetFpsMax && fps->singleStep() == 1 && fps->value() == 60,
			      "the number field ranges from 30 to 240 and shows 60 while the target is the monitor's rate");
			Check(monitor->isChecked() && !custom->isChecked() && !fps->isEnabled() && dialog.focusWidget() == monitor &&
				      dialog.targetFps() == 0,
			      "with the monitor's rate in effect, Monitor's refresh rate is chosen and has the focus, and the number field is "
			      "disabled");
			custom->setChecked(true);
			Check(fps->isEnabled() && dialog.targetFps() == 60, "choosing Custom enables the number field");
			fps->setValue(250);
			Check(fps->value() == 240, "the number field does not go above 240");
			Check(TabChain({monitor, custom, fps, ok, cancel}) == QList<QWidget *>({monitor, custom, fps, ok, cancel}),
			      "the Target Frame Rate dialog's tab order is Monitor's refresh rate, Custom, Frames per second, OK, Cancel");
			Check(ok->isDefault(), "OK is the Target Frame Rate dialog's default button (Enter accepts, Esc cancels)");
		}
		TargetFrameRateDialog custom_dialog(72, &window);
		QRadioButton *custom2 = custom_dialog.findChild<QRadioButton *>(QStringLiteral("targetCustom"));
		QSpinBox *fps2 = custom_dialog.findChild<QSpinBox *>(QStringLiteral("targetFps"));
		Check(custom2 && fps2 && custom2->isChecked() && fps2->isEnabled() && fps2->value() == 72 &&
			      custom_dialog.focusWidget() == custom2 && custom_dialog.targetFps() == 72,
		      "with a custom target of 72 in effect, Custom is chosen and has the focus, and the field shows 72");
	}

	// Applied through the window: the messages and the setting.
	window.clearMessagesForCheck();
	window.applyTargetFpsForCheck(72);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Target frame rate: 72 fps")}) &&
		      window.settings().framegen_target_fps == 72,
	      "a target of 72 shows the message \"Target frame rate: 72 fps\" and is in the settings");
	window.clearMessagesForCheck();
	window.applyTargetFpsForCheck(0);
	const QString monitor_message = QString::fromStdString(TargetFrameRateMessage(0, ScreenHz(window)));
	Check(window.messagesForCheck() == QStringList({monitor_message}) && window.settings().framegen_target_fps == 0,
	      QStringLiteral("the monitor's rate shows the message \"%1\" and is in the settings").arg(monitor_message));

	// The settings, with Adaptive, a target and the notice's flag, survive a save and a load unchanged. (A test-pattern window
	// does not write its settings file, so the round trip is made here.)
	window.applyTargetFpsForCheck(90);
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
		Settings loaded;
		const bool saved = dir.isValid() && SaveSettings(path, window.settings());
		const bool read = saved && LoadSettings(path, &loaded) == LoadResult::Loaded;
		Line(QStringLiteral("settings round trip: mode %1, target %2, Adaptive notice shown %3")
			     .arg(QString::fromLatin1(FrameGenModeName(loaded.framegen_mode)))
			     .arg(loaded.framegen_target_fps)
			     .arg(check::YesNo(loaded.framegen_adaptive_notice_shown)));
		Check(read && loaded == window.settings() && loaded.framegen_mode == FrameGenMode::Adaptive &&
			      loaded.framegen_target_fps == 90 && loaded.framegen_adaptive_notice_shown,
		      "the window's settings, Adaptive and its target included, survive a save and a load unchanged");
	}

	// Back to the defaults, so later sections are not affected.
	window.applyTargetFpsForCheck(0);
	off->trigger();
	RunFor(800);
	window.clearMessagesForCheck();
	if (advanced)
		advanced->trigger(); // the bar on for a moment: the Audio figure after Off
	RunFor(600);
	Line(QStringLiteral("after Off: Audio figure %1 ms").arg(AudioFigureMs(window)));
	Check(window.advancedStatusTexts().value(6) == QStringLiteral("Audio 0 ms"), "after Off the Audio figure reads \"Audio 0 ms\"");
	if (advanced)
		advanced->trigger();
	RunFor(200);
	Check(window.settings().framegen_mode == FrameGenMode::Off && window.settings().framegen_target_fps == 0 &&
		      !window.frameGenerationActive() && window.statusTexts().size() == 6 &&
		      window.statusTexts()[2] == QStringLiteral("Frame gen: off"),
	      "Off ends Adaptive: the settings end with frame generation off and the monitor's rate, the field reads \"Frame gen: off\"");
}

void CheckAdaptiveRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	// A window started with Adaptive and a target saved (as a saved yavcu.ini gives them) ticks Adaptive and keeps the target.
	// The notice comes from the menu choice only (decision 33): with its flag set, as after it was shown, and with the flag
	// still clear, as in a settings file that has Adaptive but never showed the notice, no notice is shown and the flag
	// stays as it was.
	for (const bool shown : {true, false}) {
		Settings with = settings;
		with.window_geometry.clear();
		with.framegen_mode = FrameGenMode::Adaptive;
		with.framegen_target_fps = 90;
		with.framegen_adaptive_notice_shown = shown;
		MainWindow fifth(engine, with, QString(), folder, true, true);
		fifth.show();
		RunFor(800);
		QAction *adaptive = fifth.findChild<QAction *>(QStringLiteral("frameGen3"));
		Line(QStringLiteral("window started with Adaptive, a target of 90 and the notice flag %1: entry ticked %2, target %3, "
				    "notices %4, flag now %5")
			     .arg(check::YesNo(shown))
			     .arg(check::YesNo(adaptive && adaptive->isChecked()))
			     .arg(fifth.settings().framegen_target_fps)
			     .arg(fifth.noticesForCheck().size())
			     .arg(check::YesNo(fifth.settings().framegen_adaptive_notice_shown)));
		Check(adaptive && adaptive->isChecked() && fifth.settings().framegen_mode == FrameGenMode::Adaptive &&
			      fifth.settings().framegen_target_fps == 90 && fifth.noticesForCheck().isEmpty() &&
			      fifth.settings().framegen_adaptive_notice_shown == shown,
		      QStringLiteral("a window started with Adaptive, a target of 90 and the notice flag %1 ticks Adaptive, keeps the "
				     "target, shows no notice and leaves the flag as it was")
			      .arg(shown ? QStringLiteral("set") : QStringLiteral("clear")));
		fifth.close();
	}
}

} // namespace uicheck
