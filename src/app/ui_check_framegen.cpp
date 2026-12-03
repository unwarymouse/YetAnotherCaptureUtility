// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QString>
#include <QStringList>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/frame_stats.h"
#include "ui/main_window.h"

using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

QString AmdRuntimeMissing(const MainWindow &window)
{
	const QString runtime = QStringLiteral("amfrt64.dll");
	const QString error = window.frameGenerationError();
	if (error.contains(runtime))
		return error;
	for (const QString &message : window.messagesForCheck())
		if (message.startsWith(QStringLiteral("Frame generation could not run: ")) && message.contains(runtime))
			return message;
	return QString();
}

void CheckFrameGeneration(MainWindow &window)
{
	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *always = window.findChild<QAction *>(QStringLiteral("frameGen2"));
	Check(off && always, "Video > Frame Generation has the Off and Always x2 choices");
	if (!off || !always)
		return;

	const yavcu::StatsSnapshot before = window.stats();
	always->trigger();
	RunFor(500); // the generator starts; then the display figures cover the remaining 2.5 seconds
	window.setDisplayTimingForCheck(true);
	RunFor(2500);
	const yavcu::StatsSnapshot after = window.stats();
	window.setDisplayTimingForCheck(false);
	const QStringList status = window.statusTexts();
	if (!window.frameGenerationActive()) {
		// Skipped only when the AMD runtime is not installed; any other reason is a real failure. The reason is the window's
		// message when the stage's error is gone (bug sweep 5's D12: the window turns the generation off after the failure, which
		// clears the stage's error, so this skip read no reason and failed).
		QString error = window.frameGenerationError();
		for (const QString &message : window.messagesForCheck())
			if (error.isEmpty() && message.startsWith(QStringLiteral("Frame generation could not run: ")))
				error = message;
		const QString missing = AmdRuntimeMissing(window);
		if (!missing.isEmpty())
			Line(QStringLiteral("frame generation: skipped, it did not start: %1").arg(missing));
		else
			Check(false, QStringLiteral("frame generation started after Always x2 (it did not: %1)")
					     .arg(error.isEmpty() ? QStringLiteral("(no reason given)") : error));
		off->trigger();
		RunFor(500);
		return;
	}
	Line(QStringLiteral("frame generation, whole 3 s: %1 generated, %2 presented, generator %3 ms, added delay %4 ms")
		     .arg(after.generated - before.generated)
		     .arg(after.presented - before.presented)
		     .arg(after.generate_ms, 0, 'f', 2)
		     .arg(after.added_delay_ms, 0, 'f', 2));
	Line(QStringLiteral("frame generation, last 2.5 s: ") + check::DisplayLine(after));
	Check(after.generated > before.generated + 30, "frame generation presented in-between frames (more than 30 in 3 s)");
	Check(status.size() == 6 && status[2] == QStringLiteral("Frame gen: x2"), "the frame generation field reads \"Frame gen: x2\"");
	Check(after.presented > before.presented + 30, "the real frames kept flowing with frame generation on");

	off->trigger();
	RunFor(1500);
	const yavcu::StatsSnapshot stopped = window.stats();
	RunFor(1500);
	const yavcu::StatsSnapshot later = window.stats();
	Check(!window.frameGenerationActive(), "Off stops frame generation");
	Check(window.statusTexts().size() == 6 && window.statusTexts()[2] == QStringLiteral("Frame gen: off"),
	      "the frame generation field reads \"Frame gen: off\" again");
	Check(later.generated == stopped.generated, "no in-between frames after Off");
	Check(later.presented > stopped.presented + 15, "the picture still flows after Off");
}

} // namespace uicheck
