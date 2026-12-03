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
	// The spec's texts (docs/superpowers/specs/2026-12-02-deinterlacing-design.md), written out here, not taken from the table the
	// menu is built from (bug sweep 5's D7: compared with that table, a wrong order, tip or text passed).
	const QString menu_tip = QStringLiteral("Turn an interlaced picture (480i, 576i) into whole pictures, as old consoles send over "
						"composite or S-Video. Capture devices only.");
	Check(menu->menuAction()->text() == QStringLiteral("&Deinterlacing") && menu->statusTip() == menu_tip &&
		      menu->menuAction()->statusTip() == menu_tip,
	      "the submenu's title is \"&Deinterlacing\" and its status tip is the spec's, on the Video menu's entry too");

	// The entries: the nine modes, a separator, the two field orders, each with its object name and status tip.
	struct SpecEntry {
		const char *text;
		const char *object;
		const char *tip;
	};
	const SpecEntry spec[] = {
		{"&Off", "deinterlaceOff", "No deinterlacing: the picture as the device sends it."},
		{"&Discard", "deinterlaceDiscard", "One field of each frame, its lines doubled: sharp, half the vertical detail."},
		{"&Retro", "deinterlaceRetro", "Each field as its own sharp picture, twice the frame rate: for old consoles."},
		{"&Blend", "deinterlaceBlend", "The two fields of each frame blended into one picture."},
		{"Blend &2x", "deinterlaceBlend2x", "Each field blended with the one before it, twice the frame rate."},
		{"&Linear", "deinterlaceLinear", "One field of each frame, the missing lines filled in between its own."},
		{"Li&near 2x", "deinterlaceLinear2x", "Each field with its missing lines filled in, twice the frame rate."},
		{"&Yadif", "deinterlaceYadif", "The missing lines filled in from both fields and their motion: smooth, for real interlaced video."},
		{"Yadi&f 2x", "deinterlaceYadif2x", "Yadif with each field as its own picture, twice the frame rate."},
		{"&Top Field First", "fieldOrderTop", "The field with the first line comes first in time, as with most capture devices."},
		{"Botto&m Field First", "fieldOrderBottom", "The other field comes first in time: try it when motion judders."},
	};
	constexpr int kModes = 9; // the first nine entries of `spec`; the field orders follow the separator
	QStringList expected;
	for (const SpecEntry &e : spec)
		expected << QString::fromLatin1(e.text);
	const QStringList texts = EntryTexts(*menu);
	Line(QStringLiteral("Deinterlacing entries: %1").arg(texts.join(QStringLiteral(" | "))));
	const QList<QAction *> actions = menu->actions();
	Check(texts == expected && actions.size() == 12 && actions[9]->isSeparator(),
	      "the submenu holds Off, Discard, Retro, Blend, Blend 2x, Linear, Linear 2x, Yadif, Yadif 2x, a separator, Top Field First "
	      "and Bottom Field First");
	QStringList keys;
	Check(UniqueKeys(texts, &keys), "every Deinterlacing entry has an access key and no two share one");
	Line(QStringLiteral("Deinterlacing access keys: %1").arg(keys.join(QStringLiteral(", "))));
	// Each spec entry's object: named and checkable, in its place (the separator skipped), in its exclusive group, with the spec's
	// tip.
	bool named = true, in_place = actions.size() == 12, groups = true, tips = true;
	QActionGroup *mode_group = nullptr;
	QActionGroup *order_group = nullptr;
	for (int i = 0; i < 11; ++i) {
		QAction *a = window.findChild<QAction *>(QString::fromLatin1(spec[i].object));
		named = named && a && a->isCheckable();
		if (!a)
			continue;
		in_place = in_place && actions[i < kModes ? i : i + 1] == a;
		QActionGroup *&group = i < kModes ? mode_group : order_group;
		group = group ? group : a->actionGroup();
		groups = groups && a->actionGroup() && a->actionGroup() == group && group->isExclusive();
		tips = tips && a->statusTip() == QString::fromLatin1(spec[i].tip);
	}
	Check(named && in_place && groups && mode_group != order_group,
	      "every entry is named as the spec says, checkable and in its place; the modes and the orders are two exclusive groups");
	Check(tips, "every entry has the spec's status tip");
	if (!named)
		return;
	auto entry = [&](const char *object) { return window.findChild<QAction *>(QString::fromLatin1(object)); };
	Check(entry("deinterlaceOff")->isChecked() && entry("fieldOrderTop")->isChecked() && menu->menuAction()->isEnabled(),
	      "at the start Off and Top Field First are ticked, and the submenu is enabled with the test pattern");

	// Retro: ticked, its message, the source follows, the notice once.
	window.setDeinterlaceNoticeShownForCheck(false);
	const QString notice = QStringLiteral(
		"Deinterlacing is for a capture device that sends an interlaced picture (480i or 576i), as old consoles do over composite "
		"or S-Video. On a progressive picture it lowers the detail. The 2x modes show each field as its own picture, so 30 frames "
		"a second become 60. This message is shown once."); // the spec's, written out (D7)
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
