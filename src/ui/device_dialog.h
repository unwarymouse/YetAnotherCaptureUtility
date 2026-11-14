// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <map>
#include <string>
#include <tuple>
#include "engine/engine.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

// File > Capture Device: device, resolution, frame rate, video format, audio input.
// The dependent lists are refilled whenever the device, the resolution or the
// frame rate changes, from the engine's answers, which are kept for the life of
// the dialog.
class DeviceDialog : public QDialog {
	Q_OBJECT
public:
	DeviceDialog(yavcu::Engine &engine, const yavcu::CaptureConfig &current, QWidget *parent = nullptr);

	// The choice as it stands. A resolution that offers no enabled rate is returned as the device
	// default (an empty resolution).
	yavcu::CaptureConfig config() const;
	QString deviceName() const; // the chosen device's display name
	int captureOptionsCalls() const { return options_calls_; } // engine queries made so far (checks)

protected:
	void showEvent(QShowEvent *event) override; // announces when there is no capture device

private:
	// The engine's lists for a partly chosen configuration, asked once per device, resolution and rate.
	yavcu::CaptureOptions options(const yavcu::CaptureConfig &partial);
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
	QLabel *no_device_ = nullptr; // "No capture device was found...", shown only then
	using OptionsKey = std::tuple<std::string, std::string, int64_t>; // device id, resolution, interval
	std::map<OptionsKey, yavcu::CaptureOptions> options_cache_;
	int options_calls_ = 0;
};
