// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the Audio menu, the status bar's volume control and the sync test (plan 10).
#include "ui/main_window.h"
#include <QAction>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QMenu>
#include <QMenuBar>
#include <QSignalBlocker>
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/output_stage.h"
#include "ui/sync_offset_dialog.h"
#include "ui/volume_control.h"

using namespace yavcu;

QMenu *MainWindow::buildAudioMenu()
{
	QMenu *audio = menuBar()->addMenu(tr("&Audio"));
	audio->setObjectName(QStringLiteral("audioMenu"));
	QMenu *devices = audio->addMenu(tr("&Output Device"));
	devices->setObjectName(QStringLiteral("outputDevice"));
	connect(devices, &QMenu::aboutToShow, this, [this, devices] { rebuildOutputDevices(devices); });
	audio->addSeparator();
	QAction *volume_up = audio->addAction(tr("Volume &Up"));
	volume_up->setObjectName(QStringLiteral("volumeUp"));
	volume_up->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Up));
	connect(volume_up, &QAction::triggered, this, [this] { changeVolume(5); });
	QAction *volume_down = audio->addAction(tr("Volume &Down"));
	volume_down->setObjectName(QStringLiteral("volumeDown"));
	volume_down->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Down));
	connect(volume_down, &QAction::triggered, this, [this] { changeVolume(-5); });
	QAction *mute = audio->addAction(tr("&Mute"));
	mute->setObjectName(QStringLiteral("mute"));
	mute->setCheckable(true);
	mute->setChecked(settings_.muted);
	mute->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
	mute->setAutoRepeat(false); // holding Ctrl+M must not flip it back and forth
	connect(mute, &QAction::toggled, this, [this](bool on) { applyMute(on, true); });
	mute_action_ = mute;

	audio->addSeparator();
	QAction *sync_offset = audio->addAction(tr("&Sync Offset..."));
	sync_offset->setObjectName(QStringLiteral("syncOffset"));
	connect(sync_offset, &QAction::triggered, this, [this] {
		SyncOffsetDialog dialog(settings_.audio_sync_offset_ms, this);
		if (dialog.exec() != QDialog::Accepted || dialog.offsetMs() == settings_.audio_sync_offset_ms)
			return;
		settings_.audio_sync_offset_ms = dialog.offsetMs();
		applyAudioDelay(true);
		feedback(tr("Sync offset %1 ms").arg(settings_.audio_sync_offset_ms));
		scheduleSave();
	});
	// Audio > Sync Test (plan 10): a gray frame and a beep, measured at the screen and at the sound device.
	sync_action_ = audio->addAction(tr("Sync &Test"));
	sync_action_->setObjectName(QStringLiteral("syncTest"));
	if (!settings_.key_sync_test.isEmpty())
		sync_action_->setShortcut(QKeySequence::fromString(settings_.key_sync_test, QKeySequence::PortableText));
	sync_action_->setAutoRepeat(false);
	connect(sync_action_, &QAction::triggered, this, &MainWindow::startSyncTest);
	sync_timer_.setSingleShot(true);
	sync_timer_.setInterval(2500);
	connect(&sync_timer_, &QTimer::timeout, this, &MainWindow::finishSyncTest);
	// Plan 15: the capture's audio filters.
	audio->addSeparator();
	QAction *audio_filters = audio->addAction(tr("&Filters..."));
	audio_filters->setObjectName(QStringLiteral("audioFilters"));
	audio_filters->setStatusTip(tr("Add, change and order the audio filters of the capture."));
	connect(audio_filters, &QAction::triggered, this, [this] { openFiltersWindow(FilterKind::Audio); });
	audio_filters_on_action_ = addFiltersOnAction(audio, FilterKind::Audio);
	return audio;
}

// Mute on or off: the setting, the engine, the menu's tick and the button agree; with_message shows "Muted" or "Sound on,
// volume N %" (the menu and Ctrl+M do; the button does not, its icon shows it).
void MainWindow::applyMute(bool muted, bool with_message)
{
	settings_.muted = muted;
	engine_.setMuted(muted);
	if (mute_action_ && mute_action_->isChecked() != muted) {
		const QSignalBlocker block(mute_action_);
		mute_action_->setChecked(muted);
	}
	if (volume_control_)
		volume_control_->setMuted(muted);
	if (with_message)
		feedback(muted ? tr("Muted") : tr("Sound on, volume %1 %").arg(settings_.volume_percent), true);
	scheduleSave();
}

void MainWindow::startSyncTest()
{
	if (sync_running_)
		return; // a second press of the key while a test runs is ignored
	if (!stage_ || !engine_.hasSource() || source_w_ == 0) {
		feedback(QString::fromStdString(SyncRefusalMessage(SyncRefusal::NoPicture)));
		return;
	}
	if (settings_.muted) {
		feedback(QString::fromStdString(SyncRefusalMessage(SyncRefusal::Muted)));
		return;
	}
	sync_recorder_ = std::make_unique<LoopbackRecorder>();
	std::string error;
	if (!sync_recorder_->start(settings_.monitor_id.toStdString(), 3000, &error)) {
		logWarning(QStringLiteral("Sync test: the sound device \"%1\" could not be recorded: %2")
				   .arg(settings_.monitor_name, QString::fromStdString(error)));
		sync_recorder_.reset();
		feedback(QString::fromStdString(SyncRefusalMessage(SyncRefusal::NoRecorder)));
		return;
	}
	// The order is cancel, watch, arm. The cancel lets the arm succeed after an earlier test that gave up. The watch comes before
	// the arm so that the new gray frame is not missed. A gray frame chosen in the tick just before the cancel can still be
	// published; that is rare, because a mark's frame is chosen about 150 to 200 ms after the arm and the cancel comes at 2.5 s.
	engine_.tap().cancelSyncMark();
	stage_->watchSyncMark();
	engine_.tap().armSyncMark();
	sync_running_ = true;
	sync_timer_.start();
}

void MainWindow::finishSyncTest()
{
	if (!sync_running_)
		return;
	sync_running_ = false;
	sync_recorder_->stop();
	const TimedSamples samples = sync_recorder_->take();
	const double device_period_ms = sync_recorder_->devicePeriodMs();
	const double stream_latency_ms = sync_recorder_->streamLatencyMs();
	sync_recorder_.reset();
	const FrameTap::SyncMark mark = engine_.tap().syncMark();
	engine_.tap().cancelSyncMark();
	OutputStage::SyncSeen seen;
	if (stage_) {
		seen = stage_->syncSeen();
		stage_->stopSyncWatch();
	}
	size_t start = 0;
	const uint64_t heard_ns = FindBeepStart(samples.mono, samples.rate, &start) ? SampleTimeNs(samples, start) : 0;
	const SyncOutcome outcome = EvaluateSync({mark.beep_ns, mark.frame_ns, seen.missed ? 0 : seen.display_ns, heard_ns});
	sync_last_ = outcome;
	has_sync_last_ = true;
	sync_detail_ = QStringLiteral("beep at %1 ns, gray frame at %2 ns (%3 ms after), screen time %4 ns (present %5%6), "
				      "beep heard at %7 ns (%8 samples at %9 Hz in %10 packets), device period %11 ms, stream latency %12 ms, "
				      "gap %13 ms")
			       .arg(mark.beep_ns)
			       .arg(mark.frame_ns)
			       .arg(mark.frame_ns >= mark.beep_ns && mark.beep_ns ? (double)(mark.frame_ns - mark.beep_ns) / 1e6 : -1.0, 0,
				    'f', 1)
			       .arg(seen.display_ns)
			       .arg(seen.present_count)
			       .arg(seen.missed ? QStringLiteral(", missed") : QString())
			       .arg(heard_ns)
			       .arg(samples.mono.size())
			       .arg(samples.rate)
			       .arg(samples.anchors.size())
			       .arg(device_period_ms, 0, 'f', 1)
			       .arg(stream_latency_ms, 0, 'f', 1)
			       .arg(outcome.result == SyncResult::Measured ? QString::number(outcome.gap_ms, 'f', 1) : QStringLiteral("--"));
	engine_.log("Sync test: " + sync_detail_.toStdString() + "; " + SyncMessage(outcome));
	feedback(QString::fromStdString(SyncMessage(outcome)));
}

// Ends a test that runs, without a result or a message: the window closes.
void MainWindow::abortSyncTest()
{
	sync_timer_.stop();
	sync_running_ = false;
	sync_recorder_.reset();
	engine_.tap().cancelSyncMark();
	if (stage_)
		stage_->stopSyncWatch();
}

// Checks: starts a test and waits for it, at most 5 s; false when it was refused.
bool MainWindow::runSyncTestForCheck(SyncOutcome *out)
{
	clearMessagesForCheck();
	startSyncTest();
	if (!sync_running_)
		return false;
	QElapsedTimer waited;
	waited.start();
	while (sync_running_ && waited.elapsed() < 5000)
		QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
	if (sync_running_) {
		abortSyncTest();
		return false; // no result within 5 s
	}
	if (out)
		*out = sync_last_;
	return true;
}
