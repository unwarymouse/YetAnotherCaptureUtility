// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include "core/scaling.h"

class QRadioButton;
class QSpinBox;

// Video > Scaling > Scale Factor: "Fit the window" (the default) or "Custom" with a percentage of the captured size,
// 25 to 800 in steps of 5, enabled only with Custom. OK and Cancel.
class ScaleFactorDialog : public QDialog {
	Q_OBJECT
public:
	ScaleFactorDialog(yavcu::ScaleMode mode, int percent, QWidget *parent);
	yavcu::ScaleMode mode() const;
	int percent() const;

private:
	QRadioButton *fit_;
	QRadioButton *custom_;
	QSpinBox *percent_;
};
