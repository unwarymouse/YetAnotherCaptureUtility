// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/target_frame_rate_dialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include "core/adaptive.h"

TargetFrameRateDialog::TargetFrameRateDialog(int target_fps, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Target Frame Rate"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	// The two choices are auto-exclusive radio buttons (same parent); their texts are their accessible names.
	monitor_ = new QRadioButton(tr("Monitor's &refresh rate"), this);
	monitor_->setObjectName(QStringLiteral("targetMonitor"));
	custom_ = new QRadioButton(tr("&Custom"), this);
	custom_->setObjectName(QStringLiteral("targetCustom"));
	layout->addWidget(monitor_);
	layout->addWidget(custom_);
	QFormLayout *form = new QFormLayout();
	fps_ = new QSpinBox(this);
	fps_->setObjectName(QStringLiteral("targetFps"));
	fps_->setRange(yavcu::kTargetFpsMin, yavcu::kTargetFpsMax);
	fps_->setSingleStep(1);
	fps_->setSuffix(tr(" fps"));
	const bool custom = yavcu::ValidTargetFps(target_fps) && target_fps > 0;
	fps_->setValue(custom ? target_fps : 60);
	// The name contains the visible label "Frames per second" (what a screen reader or a speech command goes by).
	fps_->setAccessibleName(tr("Frames per second, custom target frame rate"));
	// It is out of the Tab order while disabled; a screen reader reads why.
	fps_->setAccessibleDescription(tr("Enabled when Custom is chosen."));
	QLabel *label = new QLabel(tr("&Frames per second:"), this);
	label->setBuddy(fps_);
	form->addRow(label, fps_);
	layout->addLayout(form);
	monitor_->setChecked(!custom);
	custom_->setChecked(custom);
	fps_->setEnabled(custom);
	connect(custom_, &QRadioButton::toggled, fps_, &QSpinBox::setEnabled);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(monitor_, custom_);
	setTabOrder(custom_, fps_);
	setTabOrder(fps_, ok);
	setTabOrder(ok, cancel);
	// The first field is the choice in effect.
	(custom ? custom_ : monitor_)->setFocus();
}

int TargetFrameRateDialog::targetFps() const
{
	return custom_->isChecked() ? fps_->value() : 0;
}
