// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QToolBar>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/frame_stats.h"
#include "ui/main_window.h"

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

} // namespace

void CheckAdvancedStatusBar(MainWindow &window)
{
	QAction *advanced = window.findChild<QAction *>(QStringLiteral("advancedStatus"));
	QToolBar *bar = window.findChild<QToolBar *>(QStringLiteral("advancedStatusBar"));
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

	// The bar cannot be moved, floated or hidden by any route other than the entry.
	Check(!bar->isMovable() && !bar->isFloatable() && bar->contextMenuPolicy() == Qt::PreventContextMenu,
	      "the bar is not movable, not floatable and has no context menu of its own");

	Check(!window.advancedStatusBarVisibleForCheck() && window.advancedStatusTexts().isEmpty(),
	      "at the start the bar is hidden and has no texts");
	const QStringList six_before = window.statusTexts();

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
		Check(t[3].startsWith(QStringLiteral("Monitor ")), "the fourth text starts with \"Monitor \"");
		Check(t[4].startsWith(QStringLiteral("Scale ")) && t[4] != QStringLiteral("Scale --"), "the fifth text starts with \"Scale \" and has a number");
		Check(t[5] == QStringLiteral("Gen off"), "the sixth text is \"Gen off\"");
		Check(Matches(t[6], QStringLiteral("Audio (?:\\+\\d+|-\\d+|0) ms")), "the seventh text is an \"Audio ... ms\" text with its sign");
		Check(t[7] == QStringLiteral("VSync on"), "the eighth text is \"VSync on\"");
		Check(t[8] == QStringLiteral("Crop off"), "the ninth text is \"Crop off\"");
		Check(Matches(t[9], QStringLiteral("Late \\d+")), "the tenth text is \"Late <number>\"");
		Check(Matches(t[10], QStringLiteral("Unseen \\d+")), "the eleventh text is \"Unseen <number>\"");
	}
	const QStringList six_during = window.statusTexts();
	Check(six_during.size() == 6 && six_during[1].startsWith(QStringLiteral("Out ")) &&
		      six_during[0].isEmpty() == six_before[0].isEmpty(),
	      "the six ordinary status fields are still six and of the same form");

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
}

} // namespace uicheck
