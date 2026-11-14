// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include "engine/engine.h"

class QCheckBox;
class QComboBox;
class QPushButton;

// File > Capture Device: device, resolution, frame rate, video format, audio input.
// The dependent lists are refilled from the engine whenever the device, the
// resolution or the frame rate changes.
class DeviceDialog : public QDialog {
	Q_OBJECT
public:
	DeviceDialog(yavcu::Engine &engine, const yavcu::CaptureConfig &current, QWidget *parent = nullptr);

	// The choice as it stands. A resolution that offers no enabled rate is returned as the device
	// default (an empty resolution).
	yavcu::CaptureConfig config() const;
	QString deviceName() const; // the chosen device's display name

private:
	yavcu::CaptureConfig selection() const; // what the lists show, without the rule above
	void reloadResolutions(); // also reloads the rates and formats
	void reloadRates();       // also reloads the formats
	void reloadFormats();     // the formats offered for the selected rate
	void updateAudioAvailability();

	yavcu::Engine &engine_;
	yavcu::CaptureConfig wanted_; // what to select when the lists are refilled
	QComboBox *device_ = nullptr;
	QComboBox *resolution_ = nullptr;
	QComboBox *rate_ = nullptr;
	QComboBox *format_ = nullptr;
	QCheckBox *custom_audio_ = nullptr;
	QComboBox *audio_device_ = nullptr;
	QPushButton *ok_ = nullptr;
};
