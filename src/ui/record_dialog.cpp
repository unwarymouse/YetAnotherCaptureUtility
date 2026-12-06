// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/record_dialog.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/properties_keyboard.h"
// OBS's panel and libobs, at OBS's own warning level (the program's /W4 is for its own code).
#pragma warning(push, 3)
#include <obs.h>
#include <properties-view.hpp>
#pragma warning(pop)

using namespace yavcu;

namespace {

// The settings JSON of OBS's data; "{}" for none.
QString JsonOf(obs_data_t *data)
{
	const char *json = data ? obs_data_get_json(data) : nullptr;
	return QString::fromUtf8(json ? json : "{}");
}

QString IniOf(RecordEncoder encoder)
{
	return QString::fromLatin1(RecordEncoderIniValue(encoder));
}

} // namespace

RecordDialog::RecordDialog(const Settings &settings, Engine &engine, QWidget *parent)
	: QDialog(parent), advanced_(settings.record_advanced)
{
	InstallPanelTexts();
	setObjectName(QStringLiteral("recordDialog"));
	setWindowTitle(QString::fromUtf8(RecordSettingsTitle()));
	QVBoxLayout *layout = new QVBoxLayout(this);
	QFormLayout *form = new QFormLayout();
	layout->addLayout(form);

	folder_ = new QLineEdit(settings.record_folder, this);
	folder_->setObjectName(QStringLiteral("recordFolder"));
	folder_->setPlaceholderText(QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)));
	browse_ = new QPushButton(tr("&Browse..."), this);
	browse_->setObjectName(QStringLiteral("recordBrowse"));
	connect(browse_, &QPushButton::clicked, this, &RecordDialog::browse);
	QLabel *folder_label = new QLabel(tr("&Folder:"), this);
	folder_label->setBuddy(folder_);
	QHBoxLayout *folder_row = new QHBoxLayout();
	folder_row->addWidget(folder_, 1);
	folder_row->addWidget(browse_);
	form->addRow(folder_label, folder_row);

	format_ = new QComboBox(this);
	format_->setObjectName(QStringLiteral("recordFormat"));
	for (RecordFormat format : AllRecordFormats())
		format_->addItem(QString::fromUtf8(RecordFormatText(format)), (int)format);
	format_->setCurrentIndex(std::max(0, format_->findData((int)settings.record_format)));
	form->addRow(tr("F&ormat:"), format_);

	// x264 is the fallback of a missing encoder (spec), so it is always listed; the saved encoder is listed only when the PC has it.
	encoder_ = new QComboBox(this);
	encoder_->setObjectName(QStringLiteral("recordEncoder"));
	for (RecordEncoder encoder : AllRecordEncoders())
		if (encoder == RecordEncoder::X264 || engine.recordEncoderAvailable(encoder))
			encoder_->addItem(QString::fromUtf8(RecordEncoderText(encoder)), (int)encoder);
	// A saved encoder the PC does not have shows x264, chosen by its data and not by its place in the list.
	{
		int chosen = encoder_->findData((int)settings.record_encoder);
		if (chosen < 0)
			chosen = encoder_->findData((int)RecordEncoder::X264);
		encoder_->setCurrentIndex(std::max(0, chosen));
	}
	form->addRow(tr("&Encoder:"), encoder_);

	quality_ = new QComboBox(this);
	quality_->setObjectName(QStringLiteral("recordQuality"));
	for (RecordQuality quality : AllRecordQualities())
		quality_->addItem(QString::fromUtf8(RecordQualityText(quality)), (int)quality);
	quality_->setCurrentIndex(std::max(0, quality_->findData((int)settings.record_quality)));
	form->addRow(tr("&Quality:"), quality_);

	// A tab stop whose text can be selected by keyboard, so a screen reader finds and reads it.
	lossless_note_ = new QLabel(QString::fromUtf8(RecordLosslessNote()), this);
	lossless_note_->setObjectName(QStringLiteral("recordLosslessNote"));
	lossless_note_->setWordWrap(true);
	lossless_note_->setTextInteractionFlags(Qt::TextSelectableByKeyboard | Qt::TextSelectableByMouse);
	lossless_note_->setFocusPolicy(Qt::StrongFocus); // after the flags: QLabel sets its own policy from them
	form->addRow(lossless_note_);

	advanced_box_ = new QWidget(this);
	advanced_layout_ = new QVBoxLayout(advanced_box_);
	advanced_layout_->setContentsMargins(0, 0, 0, 0);
	defaults_ = new QPushButton(tr("&Defaults"), advanced_box_);
	defaults_->setObjectName(QStringLiteral("recordDefaults"));
	connect(defaults_, &QPushButton::clicked, this, [this] { showPanel(true); });
	advanced_layout_->addWidget(defaults_, 0, Qt::AlignLeft);
	layout->addWidget(advanced_box_, 1);

	buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons_);

	connect(quality_, &QComboBox::currentIndexChanged, this, [this] { updateQuality(); });
	connect(encoder_, &QComboBox::currentIndexChanged, this, [this] {
		if (currentQuality() == RecordQuality::Advanced)
			showPanel(false);
	});
	// Wide enough for a folder path and the panel's long labels; the size itself is never stored.
	setMinimumWidth(fontMetrics().averageCharWidth() * 70);
	updateQuality();
	fixTabOrder();
	folder_->setFocus();
}

RecordDialog::~RecordDialog() = default;

RecordEncoder RecordDialog::currentEncoder() const
{
	return (RecordEncoder)encoder_->currentData().toInt();
}

RecordQuality RecordDialog::currentQuality() const
{
	return (RecordQuality)quality_->currentData().toInt();
}

void RecordDialog::browse()
{
	QString current = folder_->text().trimmed();
	if (current.isEmpty())
		current = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
	const QString chosen = QFileDialog::getExistingDirectory(this, tr("Recording Folder"), current);
	if (!chosen.isEmpty())
		folder_->setText(QDir::toNativeSeparators(chosen));
}

// The Lossless note and the disabled Format with Lossless, the panel with Advanced.
void RecordDialog::updateQuality()
{
	const RecordQuality quality = currentQuality();
	lossless_note_->setVisible(quality == RecordQuality::Lossless);
	format_->setEnabled(quality != RecordQuality::Lossless);
	if (quality == RecordQuality::Advanced) {
		advanced_box_->show();
		if (!view_)
			showPanel(false);
	} else {
		hidePanel();
		advanced_box_->hide();
	}
	fixTabOrder();
}

QString RecordDialog::panelJson() const
{
	return view_ ? JsonOf(view_->GetSettings()) : QString();
}

void RecordDialog::keepPanelSettings()
{
	if (view_ && !panel_encoder_.isEmpty())
		advanced_.insert(panel_encoder_, panelJson());
}

void RecordDialog::hidePanel()
{
	keepPanelSettings();
	if (view_) {
		view_->hide();
		view_->deleteLater();
		view_ = nullptr;
	}
	panel_encoder_.clear();
}

void RecordDialog::showPanel(bool defaults)
{
	const RecordEncoder encoder = currentEncoder();
	const QString ini = IniOf(encoder);
	if (!defaults)
		keepPanelSettings(); // the settings of the encoder being left
	if (view_) {
		view_->hide();
		view_->deleteLater();
		view_ = nullptr;
	}
	panel_encoder_ = ini;
	// The encoder's defaults with its saved settings on them (not with Defaults).
	const char *id = RecordEncoderId(encoder);
	obs_data_t *encoder_data = obs_encoder_defaults(id);
	if (!encoder_data)
		encoder_data = obs_data_create();
	if (defaults) {
		advanced_.remove(ini);
	} else if (advanced_.contains(ini)) {
		obs_data_t *saved = obs_data_create_from_json(advanced_.value(ini).toUtf8().constData());
		if (saved) {
			obs_data_apply(encoder_data, saved);
			obs_data_release(saved);
		}
	}
	view_ = new OBSPropertiesView(OBSData(encoder_data), id, (PropertiesReloadCallback)obs_get_encoder_properties, 170);
	obs_data_release(encoder_data);
	view_->SetDeferrable(false); // every change applies at once
	view_->setObjectName(QStringLiteral("recordAdvanced"));
	view_->setAccessibleName(tr("Encoder settings"));
	// The scroll area is no tab stop: Tab goes from control to control (and still scrolls each into view).
	view_->setFocusPolicy(Qt::NoFocus);
	view_->setMinimumHeight(fontMetrics().height() * 14);
	advanced_layout_->insertWidget(0, view_, 1);
	// An old view may still have a refresh queued when a new one replaces it: only the current view's signals count.
	connect(view_, &OBSPropertiesView::PropertiesRefreshed, this, [this, v = view_] {
		if (v != view_)
			return;
		FixPropertiesKeyboard(view_, this);
		fixTabOrder();
		if (isVisible())
			resize(size().expandedTo(sizeHint()));
	});
	fixTabOrder();
	if (isVisible())
		resize(size().expandedTo(sizeHint()));
}

// Folder, Browse, Format, Encoder, Quality, the Lossless note, the panel's controls, Defaults, OK, Cancel (hidden ones are skipped
// by Tab). OBS makes the panel's controls after the dialog's own widgets, so the order is set again after every refresh.
void RecordDialog::fixTabOrder()
{
	QList<QWidget *> chain{folder_, browse_, format_, encoder_, quality_, lossless_note_};
	if (QWidget *container = Container(view_))
		if (container->layout())
			CollectLayout(container->layout(), &chain);
	chain << defaults_ << buttons_->button(QDialogButtonBox::Ok) << buttons_->button(QDialogButtonBox::Cancel);
	for (int i = 0; i + 1 < chain.size(); ++i)
		QWidget::setTabOrder(chain[i], chain[i + 1]);
}

bool RecordDialog::eventFilter(QObject *watched, QEvent *event)
{
	if (IgnorePropertiesWheel(watched, event))
		return true;
	return QDialog::eventFilter(watched, event);
}

QWidget *RecordDialog::propertiesViewForCheck() const
{
	return view_;
}

void RecordDialog::apply(Settings *settings) const
{
	settings->record_folder = folder_->text().trimmed();
	settings->record_format = (RecordFormat)format_->currentData().toInt();
	settings->record_encoder = currentEncoder();
	settings->record_quality = currentQuality();
	QMap<QString, QString> advanced = advanced_;
	if (view_ && !panel_encoder_.isEmpty())
		advanced.insert(panel_encoder_, panelJson());
	settings->record_advanced = advanced;
}
