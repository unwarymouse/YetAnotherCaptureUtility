// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the figures and switches the checks read
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <cmath>
#include <QStackedWidget>
#include <vector>
#include "engine/engine.h"
#include "output/output_stage.h"
#include "ui/volume_control.h"

using namespace yavcu;

StatsSnapshot MainWindow::stats() const
{
	return stage_->stats();
}

uint64_t MainWindow::firstPresentNs() const
{
	return stage_ok_ ? stage_->firstPresentNs() : 0;
}

// The same as the slider: the setting, the engine and the slider.
void MainWindow::setVolumeForCheck(int percent)
{
	settings_.volume_percent = percent;
	engine_.setVolume(percent);
	if (volume_control_)
		volume_control_->setVolume(percent);
	scheduleSave();
}

void MainWindow::setDisplayTimingForCheck(bool on)
{
	if (stage_)
		stage_->setDisplayTiming(on);
}

void MainWindow::setScalingTimingForCheck(bool on)
{
	if (stage_)
		stage_->setScalingTiming(on);
}

void MainWindow::setRepeatFiguresForCheck(bool on)
{
	if (stage_)
		stage_->setRepeatFigures(on);
}

void MainWindow::setGeneratorTimingForCheck(bool on)
{
	if (stage_)
		stage_->setGeneratorTiming(on);
}

void MainWindow::setAdaptiveRecordingForCheck(bool on)
{
	if (stage_)
		stage_->setAdaptiveRecording(on, -1);
}

void MainWindow::adaptiveScreenIntervalsForCheck(double refresh_ms, uint64_t *intervals, uint64_t *off_refresh) const
{
	*intervals = 0;
	*off_refresh = 0;
	if (!stage_)
		return;
	const OutputStage::AdaptiveRecords records = stage_->adaptiveRecords();
	for (const double interval_ms : records.screen_interval_ms) {
		++*intervals;
		if (std::fabs(interval_ms - refresh_ms) > 0.5)
			++*off_refresh;
	}
}

QString MainWindow::repeatErrorForCheck() const
{
	return stage_ ? QString::fromStdString(stage_->repeatError()) : QString();
}

std::vector<PaceRecord> MainWindow::paceTrace() const
{
	return stage_ ? stage_->paceTrace() : std::vector<PaceRecord>();
}

qint64 MainWindow::firstPictureMs() const
{
	const uint64_t first = firstPresentNs();
	if (!first || !first_capture_start_ns_ || first < first_capture_start_ns_)
		return -1;
	return (qint64)((first - first_capture_start_ns_) / 1'000'000ull);
}

uint64_t MainWindow::captureIntervalNs() const
{
	return stage_ok_ ? stage_->captureIntervalNs() : 0;
}

void MainWindow::focusPictureForCheck()
{
	focusCurrentPage();
}

bool MainWindow::pictureHasFocusForCheck() const
{
	QWidget *page = stack_->currentWidget();
	QWidget *focus = focusWidget(); // the window is never activated in a check
	return page && focus && (focus == page || page->isAncestorOf(focus));
}
