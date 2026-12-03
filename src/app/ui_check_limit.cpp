// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QDialogButtonBox>
#include <QList>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QWidget>
#include <cstdint>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/frame_stats.h"
#include "core/settings.h"
#include "ui/frame_rate_limit_dialog.h"
#include "ui/main_window.h"

using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {
QAction *Entry(MainWindow &window, const char *name)
{
	return window.findChild<QAction *>(QString::fromLatin1(name));
}
bool OnlyTicked(MainWindow &window, const char *name)
{
	static const char *const names[] = {"frameLimit0",  "frameLimit10", "frameLimit15",    "frameLimit20",
					    "frameLimit24", "frameLimit30", "frameLimitCustom"};
	for (const char *n : names) {
		QAction *a = Entry(window, n);
		if (!a || a->isChecked() != (QString::fromLatin1(n) == QString::fromLatin1(name)))
			return false;
	}
	return true;
}

// Leaves the limit Off and frame generation Off on every way out of the section, so an early return never leaves the later
// sections running limited.
struct LimitOffGuard {
	MainWindow &window;
	~LimitOffGuard()
	{
		if (window.settings().frame_rate_limit != 0)
			window.applyFrameRateLimitForCheck(0);
		QAction *gen_off = Entry(window, "frameGen0");
		if (gen_off && window.settings().framegen_mode != yavcu::FrameGenMode::Off)
			gen_off->trigger();
	}
};
} // namespace

void CheckFrameRateLimit(MainWindow &window)
{
	LimitOffGuard leave_off{window};
	// The submenu: its place right after Frame Generation, its entries in order, their access keys.
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *limit_menu = window.findChild<QMenu *>(QStringLiteral("frameRateLimit"));
	Check(video && limit_menu, "Video > Frame Rate Limit exists");
	if (!video || !limit_menu)
		return;
	QStringList video_entries = EntryTexts(*video);
	const int gen_at = video_entries.indexOf(QStringLiteral("Frame &Generation"));
	Check(gen_at >= 0 && video_entries.value(gen_at + 1) == QStringLiteral("Frame Rate &Limit"),
	      "Frame Rate Limit follows Frame Generation in the Video menu, with the access key L");
	QStringList keys;
	Check(UniqueKeys(video_entries, &keys), "the Video menu's access keys are unique with Frame Rate Limit");
	const QStringList entries = EntryTexts(*limit_menu);
	Line(QStringLiteral("Frame Rate Limit entries: %1").arg(WithoutAmpersand(entries).join(QStringLiteral(" | "))));
	Check(entries == QStringList({"&Off", "1&0 fps", "1&5 fps", "&20 fps", "2&4 fps", "&30 fps", "&Custom..."}),
	      "Frame Rate Limit holds Off, 10, 15, 20, 24 and 30 fps and Custom..., with the design's access keys");
	Check(UniqueKeys(entries, &keys), "every Frame Rate Limit entry has an access key and no two share one");
	Check(OnlyTicked(window, "frameLimit0") && window.statusTexts().value(2) == QStringLiteral("Frame gen: off"),
	      "the check starts with the limit Off ticked and the field reading \"Frame gen: off\"");

	// 10 fps on the 30 fps test pattern.
	QAction *limit_10 = Entry(window, "frameLimit10");
	QAction *limit_20 = Entry(window, "frameLimit20");
	QAction *limit_off = Entry(window, "frameLimit0");
	Check(limit_10 && limit_20 && limit_off, "the Off, 10 fps and 20 fps entries of Frame Rate Limit exist");
	if (!limit_10 || !limit_20 || !limit_off)
		return;
	const int notices = window.messagesForCheck().size();
	limit_10->trigger();
	RunFor(500);
	const yavcu::StatsSnapshot before = window.stats();
	RunFor(3000);
	const yavcu::StatsSnapshot after = window.stats();
	const uint64_t presented = after.presented - before.presented;
	const uint64_t limited = after.limited - before.limited;
	Line(QStringLiteral("limit 10 on the 30 fps pattern, 3 s: %1 presented, %2 held back, status field \"%3\", messages: %4")
		     .arg(presented)
		     .arg(limited)
		     .arg(window.statusTexts().value(2), window.messagesForCheck().mid(notices).join(QStringLiteral(" | "))));
	Check(presented >= 27 && presented <= 33 && limited >= 50, "a limit of 10 presents 9 to 11 frames a second");
	Check(OnlyTicked(window, "frameLimit10") && window.settings().frame_rate_limit == 10,
	      "choosing 10 fps ticks it and sets the setting");
	Check(window.messagesForCheck().contains(QStringLiteral("Frame rate limit 10 fps")), "the message reads \"Frame rate limit 10 fps\"");
	Check(window.statusTexts().value(2) == QStringLiteral("Limit: 10 fps"), "the field reads \"Limit: 10 fps\"");

	// A frame generation entry turns the limit off; a limit turns frame generation off.
	QAction *always = Entry(window, "frameGen2");
	QAction *gen_off = Entry(window, "frameGen0");
	Check(always && gen_off, "Frame Generation's Off and Always x2 exist");
	if (!always || !gen_off)
		return;
	const int notices_from = (int)window.noticesForCheck().size();
	always->trigger();
	RunFor(300);
	const QString gen_message = window.messagesForCheck().value(window.messagesForCheck().size() - 1);
	Line(QStringLiteral("Always x2 with a limit on: message \"%1\", limit %2").arg(gen_message).arg(window.settings().frame_rate_limit));
	// Without AMD's runtime x2 cannot run, and the poll after it adds "Frame generation could not run: ..." after the message
	// judged here (bug sweep 5's D12): skipped on such a PC, with the reason, as CheckFrameGeneration does.
	if (const QString missing = AmdRuntimeMissing(window); !missing.isEmpty())
		Line(QStringLiteral("Always x2 with a limit on: the message line is skipped, x2 could not run: %1").arg(missing));
	else
		Check(OnlyTicked(window, "frameLimit0") && window.settings().frame_rate_limit == 0 &&
			      gen_message == QStringLiteral("Frame generation always x2; frame rate limit off"),
		      "choosing Always x2 turns the limit off, with the message \"Frame generation always x2; frame rate limit off\"");
	limit_20->trigger();
	RunFor(1000);
	const QString limit_message = window.messagesForCheck().value(window.messagesForCheck().size() - 1);
	Line(QStringLiteral("20 fps with Always x2 on: message \"%1\", frame generation active %2")
		     .arg(limit_message, check::YesNo(window.frameGenerationActive())));
	Check(gen_off->isChecked() && window.settings().framegen_mode == yavcu::FrameGenMode::Off &&
		      !window.frameGenerationActive() && limit_message == QStringLiteral("Frame rate limit 20 fps; frame generation off"),
	      "choosing 20 fps turns frame generation off, with the message \"Frame rate limit 20 fps; frame generation off\"");
	Check(OnlyTicked(window, "frameLimit20") && window.statusTexts().value(2) == QStringLiteral("Limit: 20 fps"),
	      "20 fps is ticked and the field reads \"Limit: 20 fps\"");
	// The owner's wish (2026-11-19): each direction is told once in a box (recorded in a check's window), and its status bar
	// message stays 10 seconds instead of 3.
	RunFor(3500); // 4.5 s after the limit was chosen
	const QString still_shown = window.statusBar()->currentMessage();
	Line(QStringLiteral("4.5 s after 20 fps turned frame generation off the status bar shows \"%1\"").arg(still_shown));
	Check(still_shown == QStringLiteral("Frame rate limit 20 fps; frame generation off"),
	      "the message that the limit turned frame generation off is still shown after 4.5 s (it stays 10 s)");
	const int gen_off_notices = NoticesWith(window, notices_from, QStringLiteral("Frame generation was turned off"));
	const int limit_off_notices = NoticesWith(window, notices_from, QStringLiteral("The frame rate limit was turned off"));
	always->trigger();
	RunFor(300);
	limit_20->trigger();
	RunFor(500);
	Line(QStringLiteral("notices: limit turned frame generation off %1, then %2 after a second round; frame generation turned the "
			    "limit off %3, then %4")
		     .arg(gen_off_notices)
		     .arg(NoticesWith(window, notices_from, QStringLiteral("Frame generation was turned off")))
		     .arg(limit_off_notices)
		     .arg(NoticesWith(window, notices_from, QStringLiteral("The frame rate limit was turned off"))));
	Check(gen_off_notices == 1 && limit_off_notices == 1, "each direction of the exclusion records its notice once");
	Check(NoticesWith(window, notices_from, QStringLiteral("Frame generation was turned off")) == 1 &&
		      NoticesWith(window, notices_from, QStringLiteral("The frame rate limit was turned off")) == 1,
	      "a second round of the exclusion records no notice again");
	Check(window.settings().limit_framegen_off_notice_shown && window.settings().framegen_limit_off_notice_shown,
	      "both notices are marked shown in the settings");

	// Custom...: the dialog's controls, and values through what its OK does.
	{
		FrameRateLimitDialog dialog(20, &window);
		QSpinBox *field = dialog.findChild<QSpinBox *>(QStringLiteral("frameLimitFps"));
		QDialogButtonBox *buttons = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
		Check(field && ok && cancel, "the Custom dialog has the field, OK and Cancel");
		if (field && ok && cancel) {
			Check(field->minimum() == 1 && field->maximum() == 240 && field->value() == 20,
			      "the field ranges from 1 to 240 and starts with the current limit");
			Check(field->accessibleName().contains(QStringLiteral("Frames per second")),
			      "the field's accessible name contains its label \"Frames per second\"");
			Check(ok->isDefault(), "OK is the Custom dialog's default button");
			// The spin box's own line edit sits between it and OK in the chain, so only the visible controls are compared.
			const QList<QWidget *> visual = {field, ok, cancel};
			QList<QWidget *> chain;
			QWidget *w = field;
			for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
				if (visual.contains(w) && !chain.contains(w))
					chain << w;
			Check(chain == visual, "the Custom dialog's tab order is the field, OK, Cancel");
		}
		FrameRateLimitDialog empty(0, &window);
		QSpinBox *empty_field = empty.findChild<QSpinBox *>(QStringLiteral("frameLimitFps"));
		Check(empty_field && empty_field->value() == 20, "with the limit off, the field starts at 20");
	}
	window.applyFrameRateLimitForCheck(25);
	RunFor(200);
	Check(OnlyTicked(window, "frameLimitCustom") && window.statusTexts().value(2) == QStringLiteral("Limit: 25 fps"),
	      "a custom 25 ticks Custom... and the field reads \"Limit: 25 fps\"");
	window.applyFrameRateLimitForCheck(15);
	RunFor(200);
	Check(OnlyTicked(window, "frameLimit15"), "a custom value equal to a preset (15) ticks that preset");
	// Kept across a restart: the check's window does not write its settings file, so the round trip is made here (as the
	// scaling section does).
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
		yavcu::Settings loaded;
		const bool saved = dir.isValid() && yavcu::SaveSettings(path, window.settings());
		const bool read = saved && yavcu::LoadSettings(path, &loaded) == yavcu::LoadResult::Loaded;
		Check(read && loaded.frame_rate_limit == 15, "the limit is kept across a restart (the settings' round trip reads 15)");
	}

	// A limit of 1 fps presents once a second: the stream still counts as flowing (no "Capture signal lost", no "no signal" in
	// the capture field), and a screenshot request is answered at once, not after the next due frame.
	{
		const int first_notice = window.messagesForCheck().size();
		window.applyFrameRateLimitForCheck(1);
		RunFor(300);
		int samples = 0, no_signal_samples = 0;
		QElapsedTimer sampling;
		sampling.start();
		while (sampling.elapsed() < 3000) {
			RunFor(100);
			++samples;
			if (window.statusTexts().value(0).endsWith(QStringLiteral(", no signal")))
				++no_signal_samples;
		}
		const QStringList notices_at_1 = window.messagesForCheck().mid(first_notice);
		const yavcu::StatsSnapshot at_1 = window.stats();
		std::vector<uint8_t> bgra;
		uint32_t width = 0, height = 0;
		QElapsedTimer shot;
		shot.start();
		const bool captured = window.captureFrameForCheck(&bgra, &width, &height, 3000);
		const qint64 shot_ms = shot.elapsed();
		Line(QStringLiteral("limit 1, %1 samples over 3 s: %2 reading no signal, messages: %3, field \"%4\", %5 held back; "
				    "screenshot %6 in %7 ms (%8x%9)")
			     .arg(samples)
			     .arg(no_signal_samples)
			     .arg(notices_at_1.join(QStringLiteral(" | ")), window.statusTexts().value(0))
			     .arg(at_1.limited)
			     .arg(captured ? QStringLiteral("taken") : QStringLiteral("not taken"))
			     .arg(shot_ms)
			     .arg(width)
			     .arg(height));
		Check(!notices_at_1.contains(QStringLiteral("Capture signal lost")) && no_signal_samples == 0,
		      "with a limit of 1 fps the stream still counts as flowing: no \"Capture signal lost\" and no \"no signal\" in "
		      "the capture field over 3 seconds");
		Check(captured && width > 0 && height > 0 && shot_ms <= 500,
		      "with a limit of 1 fps a screenshot request is answered within 500 ms, not after the next due frame");
		window.applyFrameRateLimitForCheck(15); // back to the limit this section had, for the Off below
		RunFor(300);
	}

	limit_off->trigger();
	RunFor(500);
	Check(OnlyTicked(window, "frameLimit0") && window.settings().frame_rate_limit == 0 &&
		      window.statusTexts().value(2) == QStringLiteral("Frame gen: off") &&
		      window.messagesForCheck().value(window.messagesForCheck().size() - 1) == QStringLiteral("Frame rate limit off"),
	      "Off ends the limit: the setting 0, the field \"Frame gen: off\", the message \"Frame rate limit off\"");
}

} // namespace uicheck
