// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the Audio menu, the status bar's volume control and the sync test (plan 10).
#include "ui/main_window.h"
#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QSignalBlocker>
#include "engine/engine.h"
#include "ui/sync_offset_dialog.h"
#include "ui/volume_control.h"

using namespace yavcu;

void MainWindow::buildAudioMenu()
{
	QMenu *audio = menuBar()->addMenu(tr("&Audio"));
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
		feedback(muted ? tr("Muted") : tr("Sound on, volume %1 %").arg(settings_.volume_percent));
	scheduleSave();
}
