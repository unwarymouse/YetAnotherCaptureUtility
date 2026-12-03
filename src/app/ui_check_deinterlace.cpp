// SPDX-License-Identifier: GPL-2.0-or-later
// The ui check's Video > Deinterlacing section (plan 26).
#include <QAction>
#include <QActionGroup>
#include <QElapsedTimer>
#include <QListWidget>
#include <QMenu>
#include <QRadioButton>
#include <QString>
#include <QStringList>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/deinterlace.h"
#include "core/frame_stats.h"
#include "engine/engine.h"
#include "ui/capture_source_dialog.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

void CheckDeinterlace(Engine &engine, MainWindow &window)
{
	Line(QStringLiteral("deinterlacing (plan 26)"));
	QElapsedTimer section;
	section.start();
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *menu = window.findChild<QMenu *>(QStringLiteral("deinterlaceMenu"));
	QMenu *gpu = window.findChild<QMenu *>(QStringLiteral("preferredGpu"));
	QAction *crop = window.findChild<QAction *>(QStringLiteral("crop"));
	const QList<QAction *> video_actions = video ? video->actions() : QList<QAction *>();
	const qsizetype at = menu ? video_actions.indexOf(menu->menuAction()) : -1;
	Check(video && menu && gpu && crop && at > 0 && at + 1 < video_actions.size() &&
		      video_actions[at - 1] == gpu->menuAction() && video_actions[at + 1] == crop,
	      "Video > Deinterlacing (deinterlaceMenu) comes after Preferred GPU and before Crop...");
	if (!menu)
		return;
	Check(menu->menuAction()->text() == QStringLiteral("&Deinterlacing") &&
		      menu->statusTip() == QString::fromLatin1(DeinterlaceMenuStatusTip()) &&
		      menu->menuAction()->statusTip() == menu->statusTip(),
	      "the submenu's title is \"&Deinterlacing\" and its status tip is the spec's, on the Video menu's entry too");

	// The entries: the nine modes, a separator, the two field orders.
	QStringList expected;
	for (const DeinterlaceMode mode : kDeinterlaceModes)
		expected << QString::fromLatin1(DeinterlaceMenuText(mode));
	for (const FieldOrder order : kFieldOrders)
		expected << QString::fromLatin1(FieldOrderMenuText(order));
	const QStringList texts = EntryTexts(*menu);
	Line(QStringLiteral("Deinterlacing entries: %1").arg(texts.join(QStringLiteral(" | "))));
	const QList<QAction *> actions = menu->actions();
	Check(texts == expected && actions.size() == 12 && actions[9]->isSeparator(),
	      "the submenu holds Off, Discard, Retro, Blend, Blend 2x, Linear, Linear 2x, Yadif, Yadif 2x, a separator, Top Field First "
	      "and Bottom Field First");
	QStringList keys;
	Check(UniqueKeys(texts, &keys), "every Deinterlacing entry has an access key and no two share one");
	Line(QStringLiteral("Deinterlacing access keys: %1").arg(keys.join(QStringLiteral(", "))));
	bool named = true, groups = true, tips = true;
	QActionGroup *mode_group = nullptr;
	QActionGroup *order_group = nullptr;
	for (const DeinterlaceMode mode : kDeinterlaceModes) {
		QAction *a = window.findChild<QAction *>(QString::fromLatin1(DeinterlaceObjectName(mode)));
		named = named && a && a->isCheckable();
		if (!a)
			continue;
		mode_group = mode_group ? mode_group : a->actionGroup();
		groups = groups && a->actionGroup() && a->actionGroup() == mode_group && mode_group->isExclusive();
		tips = tips && a->statusTip() == QString::fromLatin1(DeinterlaceStatusTip(mode));
	}
	for (const FieldOrder order : kFieldOrders) {
		QAction *a = window.findChild<QAction *>(QString::fromLatin1(FieldOrderObjectName(order)));
		named = named && a && a->isCheckable();
		if (!a)
			continue;
		order_group = order_group ? order_group : a->actionGroup();
		groups = groups && a->actionGroup() && a->actionGroup() == order_group && order_group->isExclusive();
		tips = tips && a->statusTip() == QString::fromLatin1(FieldOrderStatusTip(order));
	}
	Check(named && groups && mode_group != order_group, "every entry is named and checkable; the modes and the orders are two exclusive groups");
	Check(tips, "every entry has the spec's status tip");
	if (!named)
		return;
	auto entry = [&](const char *object) { return window.findChild<QAction *>(QString::fromLatin1(object)); };
	Check(entry("deinterlaceOff")->isChecked() && entry("fieldOrderTop")->isChecked() && menu->menuAction()->isEnabled(),
	      "at the start Off and Top Field First are ticked, and the submenu is enabled with the test pattern");

	// Retro: ticked, its message, the source follows, the notice once.
	window.setDeinterlaceNoticeShownForCheck(false);
	const QString notice = QString::fromLatin1(DeinterlaceNoticeText());
	const qsizetype notices_before = window.noticesForCheck().count(notice);
	window.clearMessagesForCheck();
	entry("deinterlaceRetro")->trigger();
	RunFor(200);
	DeinterlaceMode mode = DeinterlaceMode::Off;
	FieldOrder order = FieldOrder::Top;
	const bool read = engine.deinterlaceForCheck(&mode, &order);
	Line(QStringLiteral("Retro chosen: messages \"%1\", the source's mode %2")
		     .arg(window.messagesForCheck().join(QStringLiteral(" | ")), QString::fromLatin1(DeinterlaceModeName(mode))));
	Check(entry("deinterlaceRetro")->isChecked() && !entry("deinterlaceOff")->isChecked() &&
		      window.settings().deinterlace == DeinterlaceMode::Retro &&
		      window.messagesForCheck().contains(QStringLiteral("Deinterlacing: Retro")) && read && mode == DeinterlaceMode::Retro,
	      "Retro is ticked, set, says \"Deinterlacing: Retro\" and reaches the engine's source");
	Check(window.noticesForCheck().count(notice) == notices_before + 1 && window.settings().deinterlace_notice_shown,
	      "the first mode other than Off records the deinterlacing notice once and sets its flag");
	entry("deinterlaceYadif")->trigger();
	RunFor(200);
	Check(window.noticesForCheck().count(notice) == notices_before + 1 && window.settings().deinterlace == DeinterlaceMode::Yadif,
	      "a second mode records no second notice");

	// The field order.
	window.clearMessagesForCheck();
	entry("fieldOrderBottom")->trigger();
	RunFor(200);
	Check(entry("fieldOrderBottom")->isChecked() && window.settings().field_order == FieldOrder::Bottom &&
		      window.messagesForCheck().contains(QStringLiteral("Field order: bottom first")) &&
		      engine.deinterlaceForCheck(&mode, &order) && order == FieldOrder::Bottom,
	      "Bottom Field First is ticked, set, says \"Field order: bottom first\" and reaches the source");
	entry("fieldOrderTop")->trigger();
	RunFor(100);

	// Retro on the interlaced pattern: about 60 pictures a second from 30 frames.
	window.setInterlacedPatternForCheck(true);
	entry("deinterlaceRetro")->trigger();
	window.restartCaptureForCheck();
	RunFor(1000);
	const StatsSnapshot before = window.stats();
	RunFor(2000);
	const StatsSnapshot after = window.stats();
	const double per_second = (double)(after.presented - before.presented) / 2.0;
	Line(QStringLiteral("Retro on the interlaced 30 fps pattern: %1 pictures presented a second").arg(per_second, 0, 'f', 1));
	Check(per_second >= 54.0, "with Retro on the interlaced 30 fps pattern the window presents at least 54 pictures a second");

	// Greyed with display capture, back with the test pattern, the choice kept.
	if (engine.windowCaptureAvailable()) {
		CaptureSourceDialog *dialog = window.captureSourceDialogForCheck();
		dialog->show();
		RunFor(100);
		auto *display_choice = dialog->findChild<QRadioButton *>(QStringLiteral("displayChoice"));
		auto *display_list = dialog->findChild<QListWidget *>(QStringLiteral("displayList"));
		if (display_choice && display_list) {
			display_choice->setChecked(true);
			if (display_list->currentRow() < 0 && display_list->count() > 0)
				display_list->setCurrentRow(0);
			dialog->accept();
			RunFor(800);
			const bool greyed = !menu->menuAction()->isEnabled();
			const bool display_mode = engine.deinterlaceForCheck(&mode, &order);
			Line(QStringLiteral("display capture: the submenu %1, the source's mode %2")
				     .arg(greyed ? QStringLiteral("greyed") : QStringLiteral("enabled"),
					  QString::fromLatin1(DeinterlaceModeName(mode))));
			Check(greyed && display_mode && mode == DeinterlaceMode::Off && window.settings().deinterlace == DeinterlaceMode::Retro,
			      "with display capture the submenu is greyed, the display source gets no mode, and the setting stays Retro");
		} else {
			Check(false, "the Capture Source dialog has the display choice and list");
		}
		window.useTestPatternForCheck();
		RunFor(800);
		Check(menu->menuAction()->isEnabled() && engine.deinterlaceForCheck(&mode, &order) && mode == DeinterlaceMode::Retro,
		      "back on the test pattern the submenu is enabled again and the new source gets Retro");
		delete window.captureSourceDialogForCheck(); // makes a new dialog and deletes the one before; this one goes too
	} else {
		Line(QStringLiteral("display capture is not available: the greyed submenu is not checked"));
	}

	// Back to Off, the top field first and the plain pattern.
	window.setInterlacedPatternForCheck(false);
	entry("deinterlaceOff")->trigger();
	window.restartCaptureForCheck();
	RunFor(500);
	Line(QStringLiteral("deinterlacing section: %1 ms").arg(section.elapsed()));
}

} // namespace uicheck
