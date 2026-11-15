// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QSize>
#include "core/crop.h"

class QSpinBox;

// Video > Crop: the pixels trimmed from each edge of the captured picture. Four number fields (Top,
// Bottom, Left, Right), Reset (all four to 0), OK and Cancel.
class CropDialog : public QDialog {
	Q_OBJECT
public:
	CropDialog(const yavcu::Crop &current, QSize source, QWidget *parent);
	yavcu::Crop crop() const;

private:
	QSpinBox *top_;
	QSpinBox *bottom_;
	QSpinBox *left_;
	QSpinBox *right_;
};
