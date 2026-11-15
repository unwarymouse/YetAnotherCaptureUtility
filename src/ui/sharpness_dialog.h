// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QString>

class QSpinBox;

// Video > Scaling > Sharpness: the sharpness of the chosen filter, 0 to 100 (higher is sharper). One number field,
// OK and Cancel.
class SharpnessDialog : public QDialog {
	Q_OBJECT
public:
	SharpnessDialog(int current, const QString &filter_name, QWidget *parent);
	int sharpness() const;

private:
	QSpinBox *spin_;
};
