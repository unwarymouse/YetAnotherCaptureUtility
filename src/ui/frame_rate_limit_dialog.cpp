// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/frame_rate_limit_dialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include "core/frame_limit.h"

FrameRateLimitDialog::FrameRateLimitDialog(int fps, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Frame Rate Limit"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QFormLayout *form = new QFormLayout();
	fps_ = new QSpinBox(this);
	fps_->setObjectName(QStringLiteral("frameLimitFps"));
	fps_->setRange(1, yavcu::kFrameLimitMax);
	fps_->setSingleStep(1);
	fps_->setSuffix(tr(" fps"));
	fps_->setValue(fps > 0 ? fps : yavcu::kFrameLimitCustomDefault);
	// The name contains the visible label "Frames per second".
	fps_->setAccessibleName(tr("Frames per second, frame rate limit"));
	QLabel *label = new QLabel(tr("&Frames per second:"), this);
	label->setBuddy(fps_);
	form->addRow(label, fps_);
	layout->addLayout(form);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(fps_, ok);
	setTabOrder(ok, cancel);
	fps_->setFocus();
	fps_->selectAll();
}

int FrameRateLimitDialog::fps() const
{
	return fps_->value();
}
