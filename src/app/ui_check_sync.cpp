// SPDX-License-Identifier: GPL-2.0-or-later
// Live check: the sync test after the measuring period (plan 10). Printed, not judged.
#include <QString>
#include <QStringList>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/settings.h"
#include "core/sync_test.h"
#include "ui/main_window.h"

using check::Line;
using check::RunFor;

namespace uicheck {

void RunSyncMarks(MainWindow &window)
{
	const int volume = window.settings().volume_percent;
	// The checks are muted; the sync test needs the sound: half volume for the five beeps.
	window.setVolumeForCheck(50);
	window.setMutedForCheck(false);
	RunFor(1000);
	std::vector<double> gaps;
	for (int i = 1; i <= 5; ++i) {
		yavcu::SyncOutcome outcome;
		const bool ran = window.runSyncTestForCheck(&outcome);
		const QString refused = window.messagesForCheck().value(0, QStringLiteral("the test did not end within 5 s"));
		Line(QStringLiteral("sync %1: %2; %3")
			     .arg(i)
			     .arg(ran ? QString::fromStdString(yavcu::SyncMessage(outcome)) : refused)
			     .arg(ran ? window.syncDetailForCheck() : QStringLiteral("not run")));
		if (ran && outcome.result == yavcu::SyncResult::Measured)
			gaps.push_back(outcome.gap_ms);
		RunFor(3000);
	}
	QStringList texts;
	for (double g : gaps)
		texts << QString::number(g, 'f', 1);
	Line(QStringLiteral("sync: %1 of 5 measured, gaps %2 ms, median %3 ms (the sound's time minus the picture's: negative is "
			    "the sound early; printed, not judged)")
		     .arg(gaps.size())
		     .arg(texts.isEmpty() ? QStringLiteral("--") : texts.join(QStringLiteral(", ")))
		     .arg(gaps.empty() ? QStringLiteral("--") : QString::number(yavcu::MedianMs(gaps), 'f', 1)));
	window.setMutedForCheck(true);
	window.setVolumeForCheck(volume);
}

} // namespace uicheck
