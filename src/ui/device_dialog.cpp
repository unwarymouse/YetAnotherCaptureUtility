// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/device_dialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QAccessible>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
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

	// Shown at the top only when there is no capture device (see below and showEvent).
	no_device_ = new QLabel(tr("No capture device was found. Connect one and open this dialog again."), this);
	no_device_->setObjectName(QStringLiteral("noDeviceMessage"));
	no_device_->setWordWrap(true);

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
	layout->addWidget(no_device_);
	layout->addLayout(form);
	layout->addWidget(buttons);

	ok_ = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);

	// The tab order follows the visual order, top to bottom, then OK and Cancel.
	setTabOrder(device_, resolution_);
	setTabOrder(resolution_, rate_);
	setTabOrder(rate_, format_);
	setTabOrder(format_, custom_audio_);
	setTabOrder(custom_audio_, audio_device_);
	setTabOrder(audio_device_, ok_);
	setTabOrder(ok_, cancel);

	const CaptureOptions all = options({});
	for (const ListItem &d : all.devices)
		if (!d.disabled)
			device_->addItem(QString::fromStdString(d.label), QString::fromStdString(d.value));
	const int device_index = device_->findData(QString::fromStdString(wanted_.device_id));
	device_->setCurrentIndex(device_index >= 0 ? device_index : (device_->count() ? 0 : -1));
	const bool have_device = device_->count() > 0;
	SetAvailable(device_, have_device, tr("No capture device was found"));
	ok_->setEnabled(have_device); // there is nothing to accept
	// The disabled list's description alone is skipped by Tab: say it at the top and as the dialog's own
	// description, and announce it when the dialog opens.
	no_device_->setVisible(!have_device);
	setAccessibleDescription(have_device ? QString() : no_device_->text());

	for (const ListItem &a : all.audio_devices)
		audio_device_->addItem(QString::fromStdString(a.label), QString::fromStdString(a.value));
	const int audio_index = audio_device_->findData(QString::fromStdString(wanted_.audio_device_id));
	if (audio_index >= 0)
		audio_device_->setCurrentIndex(audio_index);
	// Ticked with no device to choose, the capture plugin would switch the audio off.
	const bool have_audio = audio_device_->count() > 0;
	custom_audio_->setChecked(have_audio && wanted_.use_custom_audio);
	custom_audio_->setEnabled(have_audio);
	custom_audio_->setAccessibleDescription(have_audio ? QString() : tr("No other audio device was found"));
	updateAudioAvailability();
	connect(custom_audio_, &QCheckBox::toggled, this, &DeviceDialog::updateAudioAvailability);

	reloadResolutions();

	connect(device_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = selection();
		reloadResolutions();
	});
	connect(resolution_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = selection();
		reloadRates();
	});
	connect(rate_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = selection();
		reloadFormats();
	});

	if (have_device)
		device_->setFocus();
	else
		cancel->setFocus();
}

void DeviceDialog::updateAudioAvailability()
{
	// With no audio device to choose, the list is unavailable for the check box's own reason.
	if (audio_device_->count() == 0)
		SetAvailable(audio_device_, false, tr("No other audio device was found"));
	else
		SetAvailable(audio_device_, custom_audio_->isChecked(), tr("Tick \"Use a different audio device\" first"));
}

void DeviceDialog::reloadResolutions()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	const CaptureOptions found = options(partial);
	{
		const QSignalBlocker blocker(resolution_);
		resolution_->clear();
		resolution_->addItem(tr("Device default"), QString());
		for (const ListItem &r : found.resolutions)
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
			for (const ListItem &r : options(partial).frame_intervals) {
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
		SetAvailable(rate_, rate_->count() > 0,
			     tr("This resolution offers no frame rate; the device default is used"));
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
			for (const ListItem &f : options(partial).video_formats)
				if (!f.disabled)
					format_->addItem(QString::fromStdString(f.label), (int)f.int_value);
			const int format_index = format_->findData(wanted_.video_format);
			format_->setCurrentIndex(format_index >= 0 ? format_index : (format_->count() ? 0 : -1));
		}
	}
	if (!have_rate) {
		// Without a rate the format list is unavailable for the rate list's own reason.
		const QString why = rate_->accessibleDescription();
		SetAvailable(format_, false, why.isEmpty() ? tr("Choose a frame rate first") : why);
	} else {
		SetAvailable(format_, format_->count() > 0, tr("This frame rate offers no video format"));
	}
}

void DeviceDialog::showEvent(QShowEvent *event)
{
	QDialog::showEvent(event);
	if (device_->count() == 0) {
		QAccessibleAnnouncementEvent announcement(this, no_device_->text());
		QAccessible::updateAccessibility(&announcement);
	}
}

CaptureOptions DeviceDialog::options(const CaptureConfig &partial)
{
	// Each engine query holds the UI thread (about 135 ms on a real card), so every answer is kept for
	// the life of the dialog. The dialog's queries set only the device, the resolution and the rate.
	const OptionsKey key{partial.device_id, partial.resolution, partial.frame_interval};
	auto found = options_cache_.find(key);
	if (found == options_cache_.end()) {
		++options_calls_;
		found = options_cache_.emplace(key, engine_.captureOptions(partial)).first;
	}
	return found->second;
}

CaptureConfig DeviceDialog::config() const
{
	CaptureConfig c = selection();
	// A resolution without an enabled rate cannot be asked for: the device default is used.
	if (rate_->count() == 0)
		c.resolution.clear();
	return c;
}

CaptureConfig DeviceDialog::selection() const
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
