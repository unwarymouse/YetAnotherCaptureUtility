// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAccessible>
#include <QAction>
#include <QFrame>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QSize>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <QWindow>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/frame_stats.h"
#include "core/geometry.h"
#include "ui/main_window.h"

using yavcu::FitRect;
using yavcu::Rect;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {

// The access key of a menu text: the letter after the first single '&', lower case; empty when none.
QString KeyOf(const QString &text)
{
	for (int i = 0; i + 1 < text.size(); ++i) {
		if (text[i] != QLatin1Char('&'))
			continue;
		if (text[i + 1] == QLatin1Char('&')) {
			++i;
			continue;
		}
		return text.mid(i + 1, 1).toLower();
	}
	return QString();
}

bool Matches(const QString &text, const QString &pattern)
{
	return QRegularExpression(QStringLiteral("^(?:%1)$").arg(pattern)).match(text).hasMatch();
}

// The thirteen labels of the bar, in their order (plan 10: the Sync figure).
QList<QLabel *> BarLabels(const QFrame &bar)
{
	return bar.findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly);
}

// How many labels are visible and lie fully inside the bar's rectangle, and the number of rows (the number of
// distinct label y positions).
void MeasureBar(const QFrame &bar, int *inside, int *rows)
{
	*inside = 0;
	QSet<int> ys;
	for (const QLabel *label : BarLabels(bar)) {
		if (label->isVisible() && bar.rect().contains(label->geometry()))
			++*inside;
		ys.insert(label->geometry().y());
	}
	*rows = (int)ys.size();
}

// The place of each label of the bar.
QList<QRect> LabelGeometries(const QFrame &bar)
{
	QList<QRect> places;
	for (const QLabel *label : BarLabels(bar))
		places << label->geometry();
	return places;
}

// The status bar's accessible name, as a screen reader asks for it.
QString AccessibleName(QAccessibleInterface *iface)
{
	return iface ? iface->text(QAccessible::Name) : QString();
}

// True when each text occurs in the name, in this order, each after the one before.
bool ContainsInOrder(const QString &name, const QStringList &texts)
{
	qsizetype from = 0;
	for (const QString &text : texts) {
		const qsizetype at = name.indexOf(text, from);
		if (at < 0)
			return false;
		from = at + text.size();
	}
	return true;
}

bool ContainsAny(const QString &name, const QStringList &texts)
{
	for (const QString &text : texts)
		if (name.contains(text))
			return true;
	return false;
}

QString SizeText(const QSize &size)
{
	return QStringLiteral("%1x%2").arg(size.width()).arg(size.height());
}

// What View > Zoom 100 % should give for the test pattern with the bar on: the picture area gets exactly the
// source size (the window grows or shrinks by the difference); false when the screen is too small for it or
// the window cannot be that small, as the Zoom checks of the Video section judge it.
bool Zoom100Fits(MainWindow &window, const QWidget &stack, QSize *target)
{
	const QSize source = window.sourceSize();
	const qreal ratio = window.devicePixelRatioF();
	*target = QSize(qRound(source.width() / ratio), qRound(source.height() / ratio));
	const QSize wanted = window.size() + (*target - stack.size());
	const QMargins frame = window.windowHandle() ? window.windowHandle()->frameMargins() : QMargins();
	const QSize room = window.screen() ? window.screen()->availableGeometry().size().shrunkBy(frame) : QSize();
	return wanted.width() <= room.width() && wanted.height() <= room.height() && wanted.width() >= window.minimumWidth() &&
	       wanted.height() >= window.minimumHeight();
}

} // namespace

void CheckAdvancedStatusBar(MainWindow &window)
{
	QAction *advanced = window.findChild<QAction *>(QStringLiteral("advancedStatus"));
	QFrame *bar = window.findChild<QFrame *>(QStringLiteral("advancedStatusBar"));
	Check(advanced && bar, "View > Advanced Status Bar (advancedStatus) and the bar (advancedStatusBar) exist");
	if (!advanced || !bar)
		return;

	// The entry: in View, directly after Show Status Bar, with an access key no other View entry has.
	QMenu *view = nullptr;
	for (QAction *a : window.menuBar()->actions())
		if (a->text().remove(QLatin1Char('&')) == QStringLiteral("View"))
			view = a->menu();
	Check(view != nullptr, "the View menu exists");
	if (!view)
		return;
	QStringList texts;
	int status_index = -1, advanced_index = -1, same_key = 0;
	for (QAction *a : view->actions()) {
		if (a->isSeparator())
			continue;
		if (a->text().remove(QLatin1Char('&')) == QStringLiteral("Show Status Bar"))
			status_index = texts.size();
		if (a == advanced)
			advanced_index = texts.size();
		texts << a->text();
	}
	for (const QString &t : texts)
		if (KeyOf(t) == KeyOf(advanced->text()))
			++same_key;
	Line(QStringLiteral("View entries: %1").arg(texts.join(QStringLiteral(" | "))));
	Check(advanced->text() == QStringLiteral("&Advanced Status Bar") && KeyOf(advanced->text()) == QStringLiteral("a") && same_key == 1,
	      "the entry is \"Advanced Status Bar\" with the access key A, which no other View entry has");
	Check(status_index >= 0 && advanced_index == status_index + 1, "the entry is directly after Show Status Bar");
	Check(advanced->isCheckable() && !advanced->isChecked() && !window.settings().advanced_status_bar,
	      "the entry is a tick entry and starts unticked, as the setting's default says");

	// The bar cannot be moved or hidden by any route other than the entry.
	Check(bar->contextMenuPolicy() == Qt::PreventContextMenu && BarLabels(*bar).size() == 13, // plan 10: the Sync figure
	      "the bar has no context menu of its own and holds thirteen labels");
	const QRect geometry_before = window.geometry();
	const bool fullscreen_before = window.isFullScreen();

	Check(!window.advancedStatusBarVisibleForCheck() && window.advancedStatusTexts().isEmpty(),
	      "at the start the bar is hidden and has no texts");

	// A screen reader's "read status bar" command reads the status bar's accessible name and its children.
	// With the bar off the name is the message alone, as Qt's own interface gives it; the six fields are
	// children.
	QStatusBar *status_bar = window.statusBar();
	QAccessibleInterface *status_iface = QAccessible::queryAccessibleInterface(status_bar);
	const QString probe_message = QStringLiteral("Readout check message");
	status_bar->showMessage(probe_message, 0);
	const QString name_off_message = AccessibleName(status_iface);
	status_bar->clearMessage();
	const QString name_off_plain = AccessibleName(status_iface);
	QStringList child_names;
	for (int i = 0; status_iface && i < status_iface->childCount(); ++i)
		child_names << AccessibleName(status_iface->child(i));
	const QStringList six = window.statusTexts();
	bool six_are_children = six.size() == 6;
	for (const QString &field : six)
		six_are_children = six_are_children && child_names.contains(field);
	Line(QStringLiteral("status bar accessible name with the bar off: \"%1\" with a message showing, \"%2\" without; "
			    "role %3, %4 children")
		     .arg(name_off_message, name_off_plain)
		     .arg(status_iface ? (int)status_iface->role() : -1)
		     .arg(child_names.size()));
	Check(status_iface && status_iface->role() == QAccessible::StatusBar && name_off_message == probe_message &&
		      name_off_plain.isEmpty(),
	      "with the bar off the status bar's accessible name is its message alone (empty without one), its role StatusBar");
	Check(six_are_children, "the six ordinary fields are accessible children of the status bar");

	// With the bar off the window must not touch the display timing: a check's own timing runs undisturbed
	// for longer than the 2 second cycle (which would restart the figures).
	{
		window.setDisplayTimingForCheck(true);
		RunFor(1000);
		const quint64 first = window.stats().displayed;
		RunFor(2500);
		const quint64 second = window.stats().displayed;
		window.setDisplayTimingForCheck(false);
		Line(QStringLiteral("bar off, display timing on by the check: %1 frames displayed after 1 s, %2 after 3.5 s")
			     .arg(first)
			     .arg(second));
		Check(second >= first + 40, "with the bar off the display figures are never restarted by the window");
	}

	// On: the message, the setting, the bar.
	window.clearMessagesForCheck();
	advanced->trigger();
	// At once, before any poll: the figures that cost nothing are filled in, the ones of the cycle say "--".
	const QStringList at_once = window.advancedStatusTexts();
	RunFor(100);
	const QList<QRect> places_at_start = LabelGeometries(*bar);
	Line(QStringLiteral("advanced texts at once: %1").arg(at_once.join(QStringLiteral(" | "))));
	Check(at_once.size() == 13 && at_once[0] == QStringLiteral("To screen --") && at_once[1] == QStringLiteral("Jitter --") &&
		      at_once[10] == QStringLiteral("Unseen --") && Matches(at_once[3], QStringLiteral("Monitor \\d+ Hz")) &&
		      at_once[7] == QStringLiteral("VSync on") && at_once[8] == QStringLiteral("Crop off") &&
		      at_once[11].startsWith(QStringLiteral("Filter ")) && at_once[12] == QStringLiteral("Sync --"),
	      "turning it on fills the cheap figures at once and shows \"--\" for the display figures, including Unseen; "
	      "the twelfth (Filter) is filled and the thirteenth (Sync) reads \"Sync --\"");
	Line(QStringLiteral("Advanced Status Bar on: message \"%1\", setting %2, bar visible %3")
		     .arg(window.messagesForCheck().join(QStringLiteral(" | ")), check::YesNo(window.settings().advanced_status_bar),
			  check::YesNo(window.advancedStatusBarVisibleForCheck())));
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Advanced status bar on")}),
	      "turning it on shows the message \"Advanced status bar on\"");
	Check(window.settings().advanced_status_bar && advanced->isChecked() && window.advancedStatusBarVisibleForCheck(),
	      "turning it on sets the setting, ticks the entry and shows the bar");

	RunFor(3000);
	const QStringList t = window.advancedStatusTexts();
	Line(QStringLiteral("advanced texts after 3 seconds: %1").arg(t.join(QStringLiteral(" | "))));
	Check(t.size() == 13, "the bar has thirteen texts"); // plan 10: the Sync figure
	if (t.size() == 13) {
		bool none_empty = true;
		for (const QString &s : t)
			none_empty = none_empty && !s.trimmed().isEmpty();
		Check(none_empty, "no text of the bar is empty");
		const QString number = QStringLiteral("\\d+(?:\\.\\d+)?");
		Check(Matches(t[0], QStringLiteral("To screen %1 ms").arg(number)), "the first text is \"To screen <number> ms\"");
		Check(Matches(t[1], QStringLiteral("Jitter %1 ms").arg(number)), "the second text is \"Jitter <number> ms\"");
		const QRegularExpressionMatch rate = QRegularExpression(QStringLiteral("^In (\\d+\\.\\d\\d) fps$")).match(t[2]);
		Check(rate.hasMatch() && qAbs(rate.captured(1).toDouble() - 30.0) <= 0.5, "the third text is \"In <rate> fps\" with the rate within 0.5 of 30");
		// Monitor: the rounded refresh rate of the screen the window is on.
		const QRegularExpressionMatch monitor = QRegularExpression(QStringLiteral("^Monitor (\\d+) Hz$")).match(t[3]);
		const int expected_hz = qRound(window.monitorHzForCheck());
		Line(QStringLiteral("Monitor: shown \"%1\", the window's screen has %2 Hz").arg(t[3]).arg(expected_hz));
		Check(monitor.hasMatch() && monitor.captured(1).toInt() == expected_hz,
		      "the fourth text is \"Monitor <n> Hz\" with n the rounded refresh rate of the window's screen");
		// Scale: the drawn picture's width (the test pattern is 640x360, no crop) against 640, in percent.
		const QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
		const qreal ratio = stack ? stack->devicePixelRatioF() : 1.0;
		const int device_w = stack ? qRound(stack->width() * ratio) : 0;
		const int device_h = stack ? qRound(stack->height() * ratio) : 0;
		const Rect drawn = FitRect(640, 360, device_w, device_h, window.settings().keep_aspect);
		const int expected_scale = qRound(100.0 * drawn.w / 640.0);
		const QRegularExpressionMatch scale = QRegularExpression(QStringLiteral("^Scale (\\d+) %$")).match(t[4]);
		Line(QStringLiteral("Scale: shown \"%1\", computed %2 % (picture area %3x%4 device pixels, drawn width %5, keep aspect %6)")
			     .arg(t[4])
			     .arg(expected_scale)
			     .arg(device_w)
			     .arg(device_h)
			     .arg(drawn.w)
			     .arg(check::YesNo(window.settings().keep_aspect)));
		Check(scale.hasMatch() && qAbs(scale.captured(1).toInt() - expected_scale) <= 1,
		      "the fifth text is \"Scale <n> %\" with n within 1 of the drawn width over 640");
		Check(t[5] == QStringLiteral("Gen off"), "the sixth text is \"Gen off\"");
		Check(t[6] == QStringLiteral("Audio 0 ms"), "the seventh text is \"Audio 0 ms\" (no frame generation, no sync offset here)");
		Check(t[7] == QStringLiteral("VSync on"), "the eighth text is \"VSync on\"");
		Check(t[8] == QStringLiteral("Crop off"), "the ninth text is \"Crop off\"");
		Check(Matches(t[9], QStringLiteral("Late \\d+")), "the tenth text is \"Late <number>\"");
		Check(Matches(t[10], QStringLiteral("Unseen \\d+")), "the eleventh text is \"Unseen <number>\" (a number, not \"--\", after 3 seconds)");
		Check(Matches(t[11], QStringLiteral("Filter Bilinear \\d+\\.\\d ms")),
		      "the twelfth text is \"Filter Bilinear <time> ms\" (the filter in use, measured, after 3 seconds)");
		Check(t[12] == QStringLiteral("Sync --"), "the thirteenth text is \"Sync --\" (no sync test has run)");
	}
	// The figures are part of the status bar's accessible name, after the message, in their order.
	if (t.size() == 13) {
		const QString name_plain = AccessibleName(status_iface);
		status_bar->showMessage(probe_message, 0);
		const QString name_message = AccessibleName(status_iface);
		status_bar->clearMessage();
		Line(QStringLiteral("status bar accessible name with the bar on: \"%1\"").arg(name_message));
		Check(ContainsInOrder(name_plain, t) && name_plain == t.join(QStringLiteral(", ")),
		      "with the bar on the status bar's accessible name holds all thirteen texts in their order, separated by \", \"");
		Check(name_message.startsWith(probe_message + QStringLiteral(", ")) &&
			      ContainsInOrder(name_message.mid(probe_message.size()), t),
		      "with a message showing the name is the message, then the thirteen texts in their order");
		QStringList child_names_on;
		for (int i = 0; status_iface && i < status_iface->childCount(); ++i)
			child_names_on << AccessibleName(status_iface->child(i));
		bool six_still = six.size() == 6;
		for (const QString &field : window.statusTexts())
			six_still = six_still && child_names_on.contains(field);
		Check(six_still && status_iface->role() == QAccessible::StatusBar,
		      "with the bar on the six ordinary fields are still children of the status bar, whose role is StatusBar");
	}
	const QStringList six_during = window.statusTexts();
	Check(six_during.size() == 6 && six_during[1].startsWith(QStringLiteral("Out ")) && !six_during.contains(QString()),
	      "the six ordinary status fields are still six, none of them empty, the second one an \"Out ...\" text");

	// Each label has room for its widest text, so the figures coming in moved nothing and changed no row.
	{
		const QList<QRect> places_now = LabelGeometries(*bar);
		Line(QStringLiteral("label places at the start and after 3 seconds are the same: %1")
			     .arg(check::YesNo(places_now == places_at_start)));
		Check(places_now.size() == 13 && places_now == places_at_start,
		      "the figures coming in neither move nor resize any label of the bar");
	}

	// All thirteen figures are visible and inside the bar, in the window as it is and in a narrow one, where the
	// bar wraps onto more rows.
	int inside = 0, rows_wide = 0;
	MeasureBar(*bar, &inside, &rows_wide);
	Line(QStringLiteral("bar %1 in a window of %2: %3 of 13 labels visible and inside it, %4 rows")
		     .arg(SizeText(bar->size()), SizeText(window.size()))
		     .arg(inside)
		     .arg(rows_wide));
	Check(inside == 13, "all thirteen labels are visible and lie inside the bar");
	{
		const QRect keep = window.geometry();
		window.resize(420, keep.height()); // 420 device-independent pixels; the window is not activated
		RunFor(200);
		int inside_narrow = 0, rows_narrow = 0;
		MeasureBar(*bar, &inside_narrow, &rows_narrow);
		Line(QStringLiteral("narrow window %1 (asked for 420 wide): bar %2, %3 of 13 labels visible and inside it, %4 rows (%5 before)")
			     .arg(SizeText(window.size()), SizeText(bar->size()))
			     .arg(inside_narrow)
			     .arg(rows_narrow)
			     .arg(rows_wide));
		Check(inside_narrow == 13, "in a narrow window all thirteen labels are visible and lie inside the bar");
		// 420 pixels cannot hold the thirteen labels in one row: a bar that did not wrap would have one row (and
		// labels outside it), so at least 2 rows and a height that follows the width show the wrapping.
		Check(rows_narrow >= 2 && rows_narrow >= rows_wide, "in a narrow window the bar wraps onto at least 2 rows, and no fewer than in the wide one");
		Check(bar->height() == bar->heightForWidth(bar->width()),
		      "the bar's height is the one its width calls for (heightForWidth)");
		window.setGeometry(keep);
		RunFor(200);
		Check(window.geometry() == keep, "the window's geometry is restored after the narrow window");
	}

	// View > Zoom 100 % with the bar on: the picture area (not the whole centre) gets the zoomed picture's size,
	// and the bar's height comes on top.
	if (QAction *zoom100 = window.findChild<QAction *>(QStringLiteral("zoom100"))) {
		const QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
		const QRect keep = window.geometry();
		QSize target;
		const bool fits = stack && Zoom100Fits(window, *stack, &target);
		zoom100->trigger();
		RunFor(400);
		const QSize reached = stack ? stack->size() : QSize();
		Line(QStringLiteral("Zoom 100 % with the bar on: picture area %1 (wanted %2, %3), bar %4")
			     .arg(SizeText(reached), SizeText(target), fits ? QStringLiteral("fits") : QStringLiteral("not checked: the screen is too small or the window cannot be this small"),
				  SizeText(bar->size())));
		if (fits)
			Check(qAbs(reached.width() - target.width()) <= 1 && qAbs(reached.height() - target.height()) <= 1,
			      "with the bar on, Zoom 100 % gives a picture area of the picture's size");
		window.setGeometry(keep);
		RunFor(200);
	} else {
		Check(false, "the Zoom 100 % entry exists");
	}

	// Fullscreen hides the bar and leaving brings it back, as the status bar.
	QAction *fullscreen = window.findChild<QAction *>(QStringLiteral("fullscreen"));
	if (fullscreen) {
		fullscreen->trigger();
		RunFor(300);
		const bool hidden = !window.advancedStatusBarVisibleForCheck() && window.isFullScreen();
		// Nothing shows the figures in fullscreen: the display timing is paused there, the setting stays on, and
		// the status bar's name has no figures (the status bar is hidden too).
		const quint64 fs_shown_before = window.stats().displayed;
		RunFor(2500);
		const quint64 fs_shown_after = window.stats().displayed;
		const bool setting_stays = window.settings().advanced_status_bar && advanced->isChecked();
		const bool name_without_figures = !ContainsAny(AccessibleName(status_iface), t);
		fullscreen->trigger();
		RunFor(300);
		// Back from fullscreen the cycle runs again: the display figures count afresh and grow.
		const quint64 back_before = window.stats().displayed;
		RunFor(1200);
		const quint64 back_after = window.stats().displayed;
		Line(QStringLiteral("fullscreen: bar hidden %1, after leaving visible %2; frames displayed %3 then %4 in fullscreen, "
				    "%5 then %6 after leaving")
			     .arg(check::YesNo(hidden), check::YesNo(window.advancedStatusBarVisibleForCheck()))
			     .arg(fs_shown_before)
			     .arg(fs_shown_after)
			     .arg(back_before)
			     .arg(back_after));
		Check(hidden && !window.isFullScreen() && window.advancedStatusBarVisibleForCheck(),
		      "the bar is hidden in fullscreen and comes back when fullscreen ends");
		Check(fs_shown_after == fs_shown_before && setting_stays && name_without_figures,
		      "in fullscreen the display timing is paused, the setting stays on and the status bar's name has no figures");
		Check(back_after > back_before, "after leaving fullscreen the display timing runs again");
	} else {
		Check(false, "the Fullscreen entry exists");
	}

	// Off again: the message, the setting, the bar, and the display timing stops.
	window.clearMessagesForCheck();
	advanced->trigger();
	RunFor(100);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Advanced status bar off")}),
	      "turning it off shows the message \"Advanced status bar off\"");
	Check(!window.settings().advanced_status_bar && !advanced->isChecked() && !window.advancedStatusBarVisibleForCheck() &&
		      window.advancedStatusTexts().isEmpty(),
	      "turning it off clears the setting, unticks the entry, hides the bar and empties the texts");
	status_bar->showMessage(probe_message, 0);
	const QString name_off_again = AccessibleName(status_iface);
	status_bar->clearMessage();
	Check(name_off_again == probe_message && !ContainsAny(name_off_again, t),
	      "with the bar off again the status bar's accessible name is the message alone, with none of the figures");
	RunFor(300);
	const quint64 before = window.stats().displayed;
	RunFor(2500);
	Check(window.stats().displayed == before, "with the bar off again the display timing is off");
	Check(window.statusTexts().size() == 6, "the six ordinary status fields are still six at the end");
	Line(QStringLiteral("window geometry before %1 and after %2 (fullscreen %3 and %4)")
		     .arg(check::RectText(geometry_before), check::RectText(window.geometry()), check::YesNo(fullscreen_before),
			  check::YesNo(window.isFullScreen())));
	Check(window.geometry() == geometry_before && window.isFullScreen() == fullscreen_before,
	      "the section leaves the window's geometry and fullscreen state as they were");
	Check(check::AnnouncementEvents() == 0, "the section sent no announcement to a screen reader");
}

} // namespace uicheck
