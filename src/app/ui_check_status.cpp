// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QFrame>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QSize>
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

// The eleven labels of the bar, in their order.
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
	Check(bar->contextMenuPolicy() == Qt::PreventContextMenu && BarLabels(*bar).size() == 11,
	      "the bar has no context menu of its own and holds eleven labels");
	const QRect geometry_before = window.geometry();
	const bool fullscreen_before = window.isFullScreen();

	Check(!window.advancedStatusBarVisibleForCheck() && window.advancedStatusTexts().isEmpty(),
	      "at the start the bar is hidden and has no texts");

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
	RunFor(100);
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
	Check(t.size() == 11, "the bar has eleven texts");
	if (t.size() == 11) {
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
		const int expected_hz = window.screen() ? qRound(window.screen()->refreshRate()) : 0;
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
	}
	const QStringList six_during = window.statusTexts();
	Check(six_during.size() == 6 && six_during[1].startsWith(QStringLiteral("Out ")) && !six_during.contains(QString()),
	      "the six ordinary status fields are still six, none of them empty, the second one an \"Out ...\" text");

	// All eleven figures are visible and inside the bar, in the window as it is and in a narrow one, where the
	// bar wraps onto more rows.
	int inside = 0, rows_wide = 0;
	MeasureBar(*bar, &inside, &rows_wide);
	Line(QStringLiteral("bar %1 in a window of %2: %3 of 11 labels visible and inside it, %4 rows")
		     .arg(SizeText(bar->size()), SizeText(window.size()))
		     .arg(inside)
		     .arg(rows_wide));
	Check(inside == 11, "all eleven labels are visible and lie inside the bar");
	{
		const QRect keep = window.geometry();
		window.resize(420, keep.height()); // 420 device-independent pixels; the window is not activated
		RunFor(200);
		int inside_narrow = 0, rows_narrow = 0;
		MeasureBar(*bar, &inside_narrow, &rows_narrow);
		Line(QStringLiteral("narrow window %1 (asked for 420 wide): bar %2, %3 of 11 labels visible and inside it, %4 rows (%5 before)")
			     .arg(SizeText(window.size()), SizeText(bar->size()))
			     .arg(inside_narrow)
			     .arg(rows_narrow)
			     .arg(rows_wide));
		Check(inside_narrow == 11, "in a narrow window all eleven labels are visible and lie inside the bar");
		Check(rows_narrow > rows_wide || rows_narrow >= 2, "in a narrow window the bar has more rows than before, or at least 2");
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
		fullscreen->trigger();
		RunFor(300);
		Line(QStringLiteral("fullscreen: bar hidden %1, after leaving visible %2")
			     .arg(check::YesNo(hidden), check::YesNo(window.advancedStatusBarVisibleForCheck())));
		Check(hidden && !window.isFullScreen() && window.advancedStatusBarVisibleForCheck(),
		      "the bar is hidden in fullscreen and comes back when fullscreen ends");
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
}

} // namespace uicheck
