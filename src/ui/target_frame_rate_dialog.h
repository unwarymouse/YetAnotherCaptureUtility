// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>

class QRadioButton;
class QSpinBox;

// Video > Frame Generation > Target Frame Rate: "Monitor's refresh rate" (the default) or "Custom" with a number of frames
// per second, 30 to 240, enabled only with Custom. OK and Cancel. The pattern of Scale Factor....
class TargetFrameRateDialog : public QDialog {
	Q_OBJECT
public:
	TargetFrameRateDialog(int target_fps, QWidget *parent); // 0: the monitor's refresh rate
	int targetFps() const;                                   // 0 with Monitor's refresh rate, else the number

private:
	QRadioButton *monitor_;
	QRadioButton *custom_;
	QSpinBox *fps_;
};
