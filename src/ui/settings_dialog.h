// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QString>
#include <functional>
#include <vector>
#include "core/screenshot.h"

class KeyCaptureDialog;
class QLineEdit;
class QPushButton;

// The keys of the three screenshot actions and of Audio > Sync Test, in Qt's portable key text; empty = no key.
struct ScreenshotKeys {
	QString raw;
	QString processed;
	QString both;
	QString sync_test; // Audio > Sync Test (plan 10)
	bool operator==(const ScreenshotKeys &) const = default;
};

// File > Settings...: a group "Keys" with one row for each screenshot action and one for Audio > Sync Test (its name, the key it has now in a
// read-only field, and a Change... button that opens the KeyCaptureDialog), Reset to Defaults, OK and Cancel. OK keeps the
// keys the rows show, Cancel changes nothing.
class SettingsDialog : public QDialog {
	Q_OBJECT
public:
	// `window_uses` are the keys the window's other entries have (their portable text and plain titles); the rows' own
	// keys are added as the dialog changes.
	SettingsDialog(const ScreenshotKeys &keys, const std::vector<yavcu::KeyUse> &window_uses, QWidget *parent);

	ScreenshotKeys keys() const;
	// The names of the four actions, plain, in the order raw, processed, both, sync test.
	static QString ActionName(int row);

	// Checks: replaces what Change... does with the capture box (the box is run by exec() otherwise, which takes the
	// keyboard focus). The function drives the box and returns whether it was accepted.
	void setCaptureRunnerForCheck(std::function<bool(KeyCaptureDialog &)> runner) { runner_ = std::move(runner); }

private:
	void changeKey(int row);
	void showKey(int row);
	// The entry that has this key, the window's other entries and the dialog's other rows; `row` is the row asking.
	QString entryUsing(int row, const QString &portable_key) const;

	std::vector<yavcu::KeyUse> window_uses_;
	QString keys_[4];
	QLineEdit *fields_[4];
	QPushButton *change_[4];
	std::function<bool(KeyCaptureDialog &)> runner_;
};
