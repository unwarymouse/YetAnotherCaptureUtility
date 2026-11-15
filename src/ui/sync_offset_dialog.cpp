// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/sync_offset_dialog.h"
#include <QDialogButtonBox>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

SyncOffsetDialog::SyncOffsetDialog(int current_ms, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Sync Offset"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QLabel *label = new QLabel(tr("&Audio delay in milliseconds (positive delays the sound, negative plays it earlier):"), this);
	label->setWordWrap(true);
	spin_ = new QSpinBox(this);
	spin_->setObjectName(QStringLiteral("syncOffsetValue"));
	spin_->setRange(-1000, 1000);
	spin_->setSingleStep(5);
	spin_->setSuffix(tr(" ms"));
	spin_->setValue(current_ms);
	label->setBuddy(spin_); // the label's text is the spin box's accessible name
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(label);
	layout->addWidget(spin_);
	layout->addWidget(buttons);
	spin_->setFocus();
}

int SyncOffsetDialog::offsetMs() const
{
	return spin_->value();
}
