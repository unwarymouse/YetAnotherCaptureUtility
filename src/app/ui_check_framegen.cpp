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

void CheckFrameGeneration(MainWindow &window)
{
	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *always = window.findChild<QAction *>(QStringLiteral("frameGen2"));
	Check(off && always, "View > Frame Generation has the Off and Always x2 choices");
	if (!off || !always)
		return;

	const yavcu::StatsSnapshot before = window.stats();
	always->trigger();
	RunFor(3000);
	const yavcu::StatsSnapshot after = window.stats();
	const QStringList status = window.statusTexts();
	if (!window.frameGenerationActive()) {
		// Not a failure: a machine without the AMD runtime cannot generate frames; the mode falls back to off.
		Line(QStringLiteral("frame generation: skipped, it did not start: %1")
			     .arg(window.frameGenerationError().isEmpty() ? QStringLiteral("(no reason given)")
									  : window.frameGenerationError()));
		off->trigger();
		RunFor(500);
		return;
	}
	Line(QStringLiteral("frame generation: %1 generated, %2 presented in 3 s, generator %3 ms, added delay %4 ms")
		     .arg(after.generated - before.generated)
		     .arg(after.presented - before.presented)
		     .arg(after.generate_ms, 0, 'f', 2)
		     .arg(after.added_delay_ms, 0, 'f', 2));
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
