// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QMap>
#include <QString>
#include "core/settings.h"
#include "engine/engine.h"

class OBSPropertiesView;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

// File > Recording Settings... (plan 27): the folder, the format, the encoder and the quality of a recording, and for the quality
// Advanced the encoder's own settings in OBS's properties panel (obs-studio/shared/properties-view) with the same keyboard fixes
// as the filter windows (ui/properties_keyboard.h). The encoder list holds the encoders the PC has (Engine::recordEncoderAvailable;
// x264 always); a saved encoder the PC does not have is replaced by x264 here at once. Each encoder's edited settings are kept
// until OK. No geometry is stored: the dialog takes its size hint.
class RecordDialog : public QDialog {
	Q_OBJECT
public:
	RecordDialog(const yavcu::Settings &settings, yavcu::Engine &engine, QWidget *parent = nullptr);
	~RecordDialog() override;

	// Writes the five record fields: the folder (as typed, trimmed), the format, the encoder, the quality and the Advanced
	// settings (the JSON of every encoder whose panel was shown, besides those saved before).
	void apply(yavcu::Settings *settings) const;
	// Checks: the Advanced panel's view (OBS's OBSPropertiesView); null unless the quality is Advanced.
	QWidget *propertiesViewForCheck() const;

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	yavcu::RecordEncoder currentEncoder() const;
	yavcu::RecordQuality currentQuality() const;
	void browse();
	void updateQuality();
	// Builds the panel for the selected encoder from its saved JSON (or from its defaults), keeping the edits of the one shown.
	void showPanel(bool defaults);
	void hidePanel();
	void keepPanelSettings(); // the shown panel's settings into advanced_
	QString panelJson() const;
	void fixTabOrder();

	yavcu::Engine &engine_;
	QLineEdit *folder_ = nullptr;
	QPushButton *browse_ = nullptr;
	QComboBox *format_ = nullptr;
	QComboBox *encoder_ = nullptr;
	QComboBox *quality_ = nullptr;
	QLabel *lossless_note_ = nullptr;
	QWidget *advanced_box_ = nullptr; // the panel and Defaults
	QVBoxLayout *advanced_layout_ = nullptr;
	QPushButton *defaults_ = nullptr;
	QDialogButtonBox *buttons_ = nullptr;
	OBSPropertiesView *view_ = nullptr;
	QString panel_encoder_;              // the ini value of the encoder whose panel shows
	QMap<QString, QString> advanced_;    // the encoders' settings JSON, by ini value: the saved ones, then the edited ones
};
