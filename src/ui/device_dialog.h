// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include "engine/engine.h"

class QCheckBox;
class QComboBox;

// File > Capture Device: device, resolution, frame rate, video format, audio input.
// The dependent lists are refilled from the engine whenever the device, the
// resolution or the frame rate changes.
class DeviceDialog : public QDialog {
	Q_OBJECT
public:
	DeviceDialog(yavcu::Engine &engine, const yavcu::CaptureConfig &current, QWidget *parent = nullptr);

	yavcu::CaptureConfig config() const; // the choice as it stands
	QString deviceName() const;          // the chosen device's display name

private:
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
};
