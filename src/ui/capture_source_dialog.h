// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <map>
#include <string>
#include <tuple>
#include <vector>
#include "core/settings.h"
#include "core/window_match.h"
#include "engine/engine.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QRadioButton;
class QStackedWidget;

// File > Capture Source (plan 21): the capture card (device, resolution, frame rate, video format, audio input), a window, or a
// display. One page per choice. The card page's dependent lists are refilled whenever the device, the resolution or the frame rate
// changes, from the engine's answers, which are kept for the life of the dialog.
class CaptureSourceDialog : public QDialog {
	Q_OBJECT
public:
	CaptureSourceDialog(yavcu::Engine &engine, const yavcu::Settings &current, QWidget *parent = nullptr);

	yavcu::CaptureKind kind() const; // the choice as it stands
	// The card page's choice as it stands. A resolution that offers no enabled rate is returned as the device default (an empty
	// resolution).
	yavcu::CaptureConfig config() const;
	QString deviceName() const; // the chosen device's display name
	int captureOptionsCalls() const { return options_calls_; } // engine queries made so far (checks)
	// Writes the choice into the settings: the kind and the keys of the chosen page (the card's device, resolution, rate, format and
	// audio; the window and its ticks; the display, its pointer tick and its sound program). The other pages' keys stay as they are.
	void apply(yavcu::Settings *settings) const;

private:
	// The engine's lists for a partly chosen card configuration, asked once per device, resolution and rate.
	yavcu::CaptureOptions options(const yavcu::CaptureConfig &partial);
	yavcu::CaptureConfig selection() const; // what the card lists show, without the rule above
	void reloadResolutions(); // also reloads the rates and formats
	void reloadRates();       // also reloads the formats
	void reloadFormats();     // the formats offered for the selected rate
	void updateAudioAvailability();
	void buildCardPage(const yavcu::Settings &current);
	void buildWindowPage(const yavcu::Settings &current);
	void buildDisplayPage(const yavcu::Settings &current);
	// The window list again; the row that best matches `select` is chosen. When no open window matches it, `select` is the first
	// row (its row text and " (not open)"), chosen, so OK keeps it.
	void fillWindows(const yavcu::WindowTarget &select);
	yavcu::WindowTarget currentWindow() const; // the chosen row's window; empty without one
	void fillSoundPrograms(const std::string &select);    // the display page's sound list: "(none)", then the programs
	void kindChanged();                                   // the page, the description and OK follow the choice
	void updateOk();

	yavcu::Engine &engine_;
	yavcu::CaptureConfig wanted_; // what to select when the card lists are refilled
	bool capture_available_ = false; // Windows Graphics Capture is there: Window and Display can be chosen
	QRadioButton *card_choice_ = nullptr;
	QRadioButton *window_choice_ = nullptr;
	QRadioButton *display_choice_ = nullptr;
	QLabel *unavailable_ = nullptr; // "Window and display capture need Windows 10 version 1903 or later.", shown only then
	QStackedWidget *pages_ = nullptr;
	QComboBox *device_ = nullptr;
	QComboBox *resolution_ = nullptr;
	QComboBox *rate_ = nullptr;
	QComboBox *format_ = nullptr;
	QCheckBox *custom_audio_ = nullptr;
	QComboBox *audio_device_ = nullptr;
	QListWidget *window_list_ = nullptr;
	QPushButton *refresh_ = nullptr;
	QCheckBox *window_cursor_ = nullptr;
	QCheckBox *window_sound_ = nullptr;
	QListWidget *display_list_ = nullptr;
	QCheckBox *display_cursor_ = nullptr;
	QComboBox *display_sound_ = nullptr;
	std::vector<yavcu::WindowInfo> windows_; // the open windows' rows of the window list, in order
	// The saved window that is not open (fillWindows): the window list's first row while missing_window_shown_.
	yavcu::WindowTarget missing_window_;
	bool missing_window_shown_ = false;
	int missing_display_ = 0; // the saved display that is not connected: the display list's first row; 0: none
	QPushButton *ok_ = nullptr;
	QPushButton *cancel_ = nullptr;
	QLabel *no_device_ = nullptr; // "No capture device was found...", shown only then
	using OptionsKey = std::tuple<std::string, std::string, int64_t>; // device id, resolution, interval
	std::map<OptionsKey, yavcu::CaptureOptions> options_cache_;
	int options_calls_ = 0;
};
