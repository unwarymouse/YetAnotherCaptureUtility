// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>

class QSlider;
class QToolButton;

// The status bar's volume control (plan 10): a mute button (a speaker icon, crossed out when muted; a toggle named "Mute")
// and a slider named "Volume", 0 to 100 % (arrow keys 1, Page Up and Down 5, Home and End 0 and 100), about 100 logical
// pixels wide. Both are reachable with Tab; Escape on either asks to leave (leaveRequested). setVolume and setMuted show a
// value without emitting anything; the user's changes emit volumeChosen and muteChosen.
class VolumeControl : public QWidget {
	Q_OBJECT
public:
	explicit VolumeControl(QWidget *parent);
	void setVolume(int percent);
	void setMuted(bool muted);
	int volume() const;
	bool muted() const;
	QToolButton *muteButton() const { return mute_; }
	QSlider *slider() const { return slider_; }

signals:
	void volumeChosen(int percent);
	void muteChosen(bool muted);
	void leaveRequested();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void updateIcon();
	QToolButton *mute_ = nullptr;
	QSlider *slider_ = nullptr;
	bool setting_ = false; // a value is being shown, not chosen
};
