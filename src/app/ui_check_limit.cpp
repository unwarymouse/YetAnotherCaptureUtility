// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QDialogButtonBox>
#include <QList>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QWidget>
#include <cstdint>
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
} // namespace

void CheckFrameRateLimit(MainWindow &window)
{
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
	const int notices = window.messagesForCheck().size();
	Entry(window, "frameLimit10")->trigger();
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
	always->trigger();
	RunFor(300);
	const QString gen_message = window.messagesForCheck().value(window.messagesForCheck().size() - 1);
	Line(QStringLiteral("Always x2 with a limit on: message \"%1\", limit %2").arg(gen_message).arg(window.settings().frame_rate_limit));
	Check(OnlyTicked(window, "frameLimit0") && window.settings().frame_rate_limit == 0 &&
		      gen_message == QStringLiteral("Frame generation always x2; frame rate limit off"),
	      "choosing Always x2 turns the limit off, with the message \"Frame generation always x2; frame rate limit off\"");
	Entry(window, "frameLimit20")->trigger();
	RunFor(1000);
	const QString limit_message = window.messagesForCheck().value(window.messagesForCheck().size() - 1);
	Line(QStringLiteral("20 fps with Always x2 on: message \"%1\", frame generation active %2")
		     .arg(limit_message, check::YesNo(window.frameGenerationActive())));
	Check(gen_off->isChecked() && window.settings().framegen_mode == yavcu::FrameGenMode::Off &&
		      !window.frameGenerationActive() && limit_message == QStringLiteral("Frame rate limit 20 fps; frame generation off"),
	      "choosing 20 fps turns frame generation off, with the message \"Frame rate limit 20 fps; frame generation off\"");
	Check(OnlyTicked(window, "frameLimit20") && window.statusTexts().value(2) == QStringLiteral("Limit: 20 fps"),
	      "20 fps is ticked and the field reads \"Limit: 20 fps\"");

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

	Entry(window, "frameLimit0")->trigger();
	RunFor(500);
	Check(OnlyTicked(window, "frameLimit0") && window.settings().frame_rate_limit == 0 &&
		      window.statusTexts().value(2) == QStringLiteral("Frame gen: off") &&
		      window.messagesForCheck().value(window.messagesForCheck().size() - 1) == QStringLiteral("Frame rate limit off"),
	      "Off ends the limit: the setting 0, the field \"Frame gen: off\", the message \"Frame rate limit off\"");
}

} // namespace uicheck
