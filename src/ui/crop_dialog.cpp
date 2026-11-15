// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/crop_dialog.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

CropDialog::CropDialog(const yavcu::Crop &current, QSize source, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Crop"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QFormLayout *form = new QFormLayout();

	// One row: the label's text is the spin box's buddy; the accessible name says the unit.
	auto make = [this, form](const QString &label_text, const char *object_name, const QString &accessible_name,
				 int value) {
		QSpinBox *spin = new QSpinBox(this);
		spin->setObjectName(QString::fromLatin1(object_name));
		spin->setRange(0, yavcu::kCropMax);
		spin->setSingleStep(2);
		spin->setSuffix(tr(" px"));
		spin->setValue(value);
		spin->setAccessibleName(accessible_name);
		QLabel *label = new QLabel(label_text, this);
		label->setBuddy(spin);
		form->addRow(label, spin);
		return spin;
	};
	top_ = make(tr("&Top:"), "cropTop", tr("Crop top in pixels"), current.top);
	bottom_ = make(tr("&Bottom:"), "cropBottom", tr("Crop bottom in pixels"), current.bottom);
	left_ = make(tr("&Left:"), "cropLeft", tr("Crop left in pixels"), current.left);
	right_ = make(tr("&Right:"), "cropRight", tr("Crop right in pixels"), current.right);
	layout->addLayout(form);

	QLabel *hint = new QLabel(source.width() > 0 && source.height() > 0
					  ? tr("The captured picture is %1 x %2.").arg(source.width()).arg(source.height())
					  : tr("No picture yet; the values are kept for the next one."),
				  this);
	hint->setObjectName(QStringLiteral("cropHint"));
	hint->setWordWrap(true);
	layout->addWidget(hint);
	// The hint is no control and gets no focus: as the dialog's description a screen reader reads it when
	// the dialog opens.
	setAccessibleDescription(hint->text());

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	// "Re&set": R is the Right field's key.
	QPushButton *reset = buttons->addButton(tr("Re&set"), QDialogButtonBox::ResetRole);
	reset->setObjectName(QStringLiteral("cropReset"));
	reset->setAccessibleName(tr("Reset all four crop values to 0"));
	connect(reset, &QPushButton::clicked, this, [this] {
		top_->setValue(0);
		bottom_->setValue(0);
		left_->setValue(0);
		right_->setValue(0);
	});
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);

	// Visual order: the four fields, then Reset, OK, Cancel.
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	setTabOrder(top_, bottom_);
	setTabOrder(bottom_, left_);
	setTabOrder(left_, right_);
	setTabOrder(right_, reset);
	setTabOrder(reset, ok);
	setTabOrder(ok, cancel);
	top_->setFocus();
}

yavcu::Crop CropDialog::crop() const
{
	yavcu::Crop crop;
	crop.left = left_->value();
	crop.top = top_->value();
	crop.right = right_->value();
	crop.bottom = bottom_->value();
	return crop;
}
