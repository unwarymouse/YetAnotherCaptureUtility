// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/volume_control.h"
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QSizePolicy>
#include <QSlider>
#include <QStyle>
#include <QToolButton>

VolumeControl::VolumeControl(QWidget *parent) : QWidget(parent)
{
	QHBoxLayout *layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);
	mute_ = new QToolButton(this);
	mute_->setObjectName(QStringLiteral("muteButton"));
	mute_->setCheckable(true);
	mute_->setAutoRaise(true);
	mute_->setAccessibleName(tr("Mute"));
	mute_->setToolTip(tr("Mute (Ctrl+M)"));
	mute_->setFocusPolicy(Qt::TabFocus);
	slider_ = new QSlider(Qt::Horizontal, this);
	slider_->setObjectName(QStringLiteral("volumeSlider"));
	slider_->setRange(0, 100);
	slider_->setSingleStep(1);
	slider_->setPageStep(5);
	// About 100 pixels wide; on a narrow status bar it shrinks to 40 so the control never overlaps the fields beside it.
	slider_->setMinimumWidth(40);
	slider_->setMaximumWidth(100);
	slider_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	slider_->setAccessibleName(tr("Volume"));
	slider_->setToolTip(tr("Volume (Ctrl+Up, Ctrl+Down)"));
	slider_->setFocusPolicy(Qt::StrongFocus);
	layout->addWidget(mute_);
	layout->addWidget(slider_);
	mute_->installEventFilter(this);
	slider_->installEventFilter(this);
	connect(slider_, &QSlider::valueChanged, this, [this](int value) {
		if (!setting_)
			emit volumeChosen(value);
	});
	connect(mute_, &QToolButton::toggled, this, [this](bool on) {
		updateIcon();
		if (!setting_)
			emit muteChosen(on);
	});
	updateIcon();
}

void VolumeControl::setVolume(int percent)
{
	setting_ = true;
	slider_->setValue(percent);
	setting_ = false;
}

void VolumeControl::setMuted(bool muted)
{
	setting_ = true;
	mute_->setChecked(muted);
	setting_ = false;
	updateIcon();
}

int VolumeControl::volume() const
{
	return slider_->value();
}

bool VolumeControl::muted() const
{
	return mute_->isChecked();
}

bool VolumeControl::eventFilter(QObject *watched, QEvent *event)
{
	if ((watched == mute_ || watched == slider_) && event->type() == QEvent::KeyPress &&
	    static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
		emit leaveRequested();
		return true;
	}
	return QWidget::eventFilter(watched, event);
}

void VolumeControl::updateIcon()
{
	mute_->setIcon(style()->standardIcon(mute_->isChecked() ? QStyle::SP_MediaVolumeMuted : QStyle::SP_MediaVolume));
}
