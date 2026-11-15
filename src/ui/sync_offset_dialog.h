// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>

class QSpinBox;

// Audio > Sync Offset: a manual correction of the sound's delay in milliseconds, on top of the delay the
// program adds by itself for frame generation. Positive delays the sound.
class SyncOffsetDialog : public QDialog {
	Q_OBJECT
public:
	SyncOffsetDialog(int current_ms, QWidget *parent);
	int offsetMs() const;

private:
	QSpinBox *spin_;
};
