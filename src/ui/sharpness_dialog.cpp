// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/sharpness_dialog.h"
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

SharpnessDialog::SharpnessDialog(int current, const QString &filter_name, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Sharpness"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QLabel *label = new QLabel(tr("&Sharpness for %1 (0 to 100, higher is sharper):").arg(filter_name), this);
	label->setWordWrap(true);
	spin_ = new QSpinBox(this);
	spin_->setObjectName(QStringLiteral("sharpnessValue"));
	spin_->setRange(0, 100);
	spin_->setSingleStep(5);
	spin_->setValue(current);
	spin_->setAccessibleName(tr("Sharpness for %1, 0 to 100").arg(filter_name));
	label->setBuddy(spin_);
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(label);
	layout->addWidget(spin_);
	layout->addWidget(buttons);
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(spin_, ok);
	setTabOrder(ok, cancel);
	spin_->setFocus();
}

int SharpnessDialog::sharpness() const
{
	return spin_->value();
}
