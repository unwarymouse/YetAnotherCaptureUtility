// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/scale_factor_dialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

ScaleFactorDialog::ScaleFactorDialog(yavcu::ScaleMode mode, int percent, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Scale Factor"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	// The two choices are auto-exclusive radio buttons (same parent); their texts are their accessible names.
	fit_ = new QRadioButton(tr("&Fit the window"), this);
	fit_->setObjectName(QStringLiteral("scaleFit"));
	custom_ = new QRadioButton(tr("&Custom"), this);
	custom_->setObjectName(QStringLiteral("scaleCustom"));
	layout->addWidget(fit_);
	layout->addWidget(custom_);
	QFormLayout *form = new QFormLayout();
	percent_ = new QSpinBox(this);
	percent_->setObjectName(QStringLiteral("scalePercent"));
	percent_->setRange(yavcu::kScalePercentMin, yavcu::kScalePercentMax);
	percent_->setSingleStep(yavcu::kScalePercentStep);
	percent_->setSuffix(tr(" %"));
	percent_->setValue(percent);
	// The name contains the visible label "Percentage" (what a screen reader or a speech command goes by).
	percent_->setAccessibleName(tr("Percentage, custom scale factor in percent of the captured size"));
	// It is out of the Tab order while disabled; a screen reader reads why.
	percent_->setAccessibleDescription(tr("Enabled when Custom is chosen."));
	QLabel *label = new QLabel(tr("&Percentage:"), this);
	label->setBuddy(percent_);
	form->addRow(label, percent_);
	layout->addLayout(form);
	const bool custom = mode == yavcu::ScaleMode::Custom;
	fit_->setChecked(!custom);
	custom_->setChecked(custom);
	percent_->setEnabled(custom);
	connect(custom_, &QRadioButton::toggled, percent_, &QSpinBox::setEnabled);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(fit_, custom_);
	setTabOrder(custom_, percent_);
	setTabOrder(percent_, ok);
	setTabOrder(ok, cancel);
	// The first field is the choice in effect.
	(custom ? custom_ : fit_)->setFocus();
}

yavcu::ScaleMode ScaleFactorDialog::mode() const
{
	return custom_->isChecked() ? yavcu::ScaleMode::Custom : yavcu::ScaleMode::Fit;
}

int ScaleFactorDialog::percent() const
{
	return percent_->value();
}
