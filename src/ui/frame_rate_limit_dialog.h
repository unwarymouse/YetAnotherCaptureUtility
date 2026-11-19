// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>

class QSpinBox;

// Video > Frame Rate Limit > Custom...: a number of frames per second, 1 to 240; OK and Cancel.
class FrameRateLimitDialog : public QDialog {
	Q_OBJECT
public:
	FrameRateLimitDialog(int fps, QWidget *parent); // the current limit; 0 starts the field at 20
	int fps() const;

private:
	QSpinBox *fps_;
};
