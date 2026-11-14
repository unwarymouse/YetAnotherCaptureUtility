// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/device_dialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include "core/capture_defaults.h"
#include "core/capture_text.h"

using namespace yavcu;

static QComboBox *MakeCombo(QWidget *parent, const char *object_name, const QString &accessible_name)
{
	QComboBox *box = new QComboBox(parent);
	box->setObjectName(QString::fromLatin1(object_name));
	box->setAccessibleName(accessible_name);
	box->setSizeAdjustPolicy(QComboBox::AdjustToContents);
	return box;
}

// A disabled list says why in its accessible description; an enabled one has none.
static void SetAvailable(QComboBox *box, bool available, const QString &why_not)
{
	box->setEnabled(available);
	box->setAccessibleDescription(available ? QString() : why_not);
}

DeviceDialog::DeviceDialog(Engine &engine, const CaptureConfig &current, QWidget *parent)
	: QDialog(parent), engine_(engine), wanted_(current)
{
	setWindowTitle(tr("Capture Device"));

	device_ = MakeCombo(this, "device", tr("Device"));
	resolution_ = MakeCombo(this, "resolution", tr("Resolution"));
	rate_ = MakeCombo(this, "rate", tr("Frame rate"));
	format_ = MakeCombo(this, "format", tr("Video format"));
	custom_audio_ = new QCheckBox(tr("Use a different &audio device"), this);
	custom_audio_->setObjectName(QStringLiteral("customAudio"));
	custom_audio_->setAccessibleName(tr("Use a different audio device"));
	audio_device_ = MakeCombo(this, "audioDevice", tr("Audio device"));

	// A label with an '&' becomes its field's buddy, so each mnemonic moves to its list.
	QFormLayout *form = new QFormLayout;
	form->addRow(tr("&Device:"), device_);
	form->addRow(tr("&Resolution:"), resolution_);
	form->addRow(tr("&Frame rate:"), rate_);
	form->addRow(tr("&Video format:"), format_);
	form->addRow(custom_audio_);
	form->addRow(tr("A&udio device:"), audio_device_);

	// OK is the default button (Enter); Cancel answers Esc.
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->addLayout(form);
	layout->addWidget(buttons);

	// The tab order follows the visual order, top to bottom, then the buttons.
	setTabOrder(device_, resolution_);
	setTabOrder(resolution_, rate_);
	setTabOrder(rate_, format_);
	setTabOrder(format_, custom_audio_);
	setTabOrder(custom_audio_, audio_device_);
	setTabOrder(audio_device_, buttons);

	const CaptureOptions all = engine_.captureOptions({});
	for (const ListItem &d : all.devices)
		if (!d.disabled)
			device_->addItem(QString::fromStdString(d.label), QString::fromStdString(d.value));
	const int device_index = device_->findData(QString::fromStdString(wanted_.device_id));
	device_->setCurrentIndex(device_index >= 0 ? device_index : (device_->count() ? 0 : -1));

	for (const ListItem &a : all.audio_devices)
		audio_device_->addItem(QString::fromStdString(a.label), QString::fromStdString(a.value));
	const int audio_index = audio_device_->findData(QString::fromStdString(wanted_.audio_device_id));
	if (audio_index >= 0)
		audio_device_->setCurrentIndex(audio_index);
	custom_audio_->setChecked(wanted_.use_custom_audio);
	updateAudioAvailability();
	connect(custom_audio_, &QCheckBox::toggled, this, &DeviceDialog::updateAudioAvailability);

	reloadResolutions();

	connect(device_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = config();
		reloadResolutions();
	});
	connect(resolution_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = config();
		reloadRates();
	});
	connect(rate_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = config();
		reloadFormats();
	});

	device_->setFocus();
}

void DeviceDialog::updateAudioAvailability()
{
	SetAvailable(audio_device_, custom_audio_->isChecked(),
		     tr("Tick \"Use a different audio device\" first"));
}

void DeviceDialog::reloadResolutions()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	const CaptureOptions options = engine_.captureOptions(partial);
	{
		const QSignalBlocker blocker(resolution_);
		resolution_->clear();
		resolution_->addItem(tr("Device default"), QString());
		for (const ListItem &r : options.resolutions)
			if (!r.disabled)
				resolution_->addItem(QString::fromStdString(r.value), QString::fromStdString(r.value));
		const int index = resolution_->findData(QString::fromStdString(wanted_.resolution));
		resolution_->setCurrentIndex(index >= 0 ? index : 0);
	}
	SetAvailable(resolution_, device_->currentIndex() >= 0, tr("Choose a device first"));
	reloadRates();
}

void DeviceDialog::reloadRates()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	partial.resolution = resolution_->currentData().toString().toStdString();
	{
		const QSignalBlocker blocker(rate_);
		rate_->clear();
		// The engine lists no rate for the device default.
		if (!partial.resolution.empty()) {
			std::vector<int64_t> intervals;
			for (const ListItem &r : engine_.captureOptions(partial).frame_intervals) {
				if (r.disabled)
					continue;
				rate_->addItem(tr("%1 fps").arg(QString::fromStdString(FpsText(r.int_value))),
					       (qlonglong)r.int_value);
				intervals.push_back(r.int_value);
			}
			int rate_index = rate_->findData((qlonglong)wanted_.frame_interval);
			if (rate_index < 0)
				rate_index = rate_->findData((qlonglong)PickDefaultInterval(intervals));
			rate_->setCurrentIndex(rate_index >= 0 ? rate_index : (rate_->count() ? 0 : -1));
		}
	}
	if (partial.resolution.empty())
		SetAvailable(rate_, false, tr("Choose a resolution first"));
	else
		SetAvailable(rate_, rate_->count() > 0, tr("This resolution offers no frame rate"));
	reloadFormats();
}

void DeviceDialog::reloadFormats()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	partial.resolution = resolution_->currentData().toString().toStdString();
	const bool have_rate = rate_->currentIndex() >= 0;
	{
		const QSignalBlocker blocker(format_);
		format_->clear();
		// The format list belongs to one rate; without a rate there is nothing to choose.
		if (have_rate) {
			partial.frame_interval = rate_->currentData().toLongLong();
			for (const ListItem &f : engine_.captureOptions(partial).video_formats)
				if (!f.disabled)
					format_->addItem(QString::fromStdString(f.label), (int)f.int_value);
			const int format_index = format_->findData(wanted_.video_format);
			format_->setCurrentIndex(format_index >= 0 ? format_index : (format_->count() ? 0 : -1));
		}
	}
	if (partial.resolution.empty())
		SetAvailable(format_, false, tr("Choose a resolution first"));
	else if (!have_rate)
		SetAvailable(format_, false, tr("Choose a frame rate first"));
	else
		SetAvailable(format_, format_->count() > 0, tr("This frame rate offers no video format"));
}

CaptureConfig DeviceDialog::config() const
{
	CaptureConfig c;
	c.device_id = device_->currentData().toString().toStdString();
	c.resolution = resolution_->currentData().toString().toStdString();
	c.frame_interval = rate_->currentIndex() >= 0 ? rate_->currentData().toLongLong() : wanted_.frame_interval;
	c.video_format = format_->currentIndex() >= 0 ? format_->currentData().toInt() : 0;
	c.use_custom_audio = custom_audio_->isChecked();
	c.audio_device_id = audio_device_->currentData().toString().toStdString();
	return c;
}

QString DeviceDialog::deviceName() const
{
	return device_->currentText();
}
