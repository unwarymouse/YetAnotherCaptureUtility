// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/settings_dialog.h"
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include "core/record_presets.h"
#include "core/screenshot.h"
#include "ui/key_capture_dialog.h"

namespace {

// Each row: the plain name of the action, the label with its access key (Ra&w: R is Reset to Defaults' key), the
// objects' names, and the default key.
struct Row {
	const char *name;
	const char *label;
	const char *field_object;
	const char *button_object;
	const char *default_key;
};
const Row kRows[SettingsDialog::kRowCount] = {
	{"Take Screenshot (Raw)", "Take Screenshot (Ra&w):", "keyRaw", "changeKeyRaw", yavcu::kDefaultKeyRaw},
	{"Take Screenshot (Processed)", "Take Screenshot (&Processed):", "keyProcessed", "changeKeyProcessed",
	 yavcu::kDefaultKeyProcessed},
	{"Take Screenshot (Both)", "Take Screenshot (&Both):", "keyBoth", "changeKeyBoth", yavcu::kDefaultKeyBoth},
	{"Sync Test", "&Sync Test:", "keySyncTest", "changeKeySyncTest", yavcu::kDefaultKeySyncTest},
	{"Video filters on/off", "&Video filters on/off:", "keyVideoFilters", "changeKeyVideoFilters",
	 yavcu::kDefaultKeyVideoFilters},
	{"Audio filters on/off", "&Audio filters on/off:", "keyAudioFilters", "changeKeyAudioFilters",
	 yavcu::kDefaultKeyAudioFilters},
	// Plan 27. R is Reset to Defaults' access key and S, A, V, B, P, W are taken, so this one is C.
	{"Start or stop recording", "Start or stop re&cording:", "keyRecord", "changeKeyRecord", yavcu::kDefaultKeyRecord},
};

} // namespace

QString SettingsDialog::ActionName(int row)
{
	return tr(kRows[row].name);
}

SettingsDialog::SettingsDialog(const ScreenshotKeys &keys, const std::vector<yavcu::KeyUse> &window_uses, QWidget *parent)
	: QDialog(parent), window_uses_(window_uses)
{
	setWindowTitle(tr("Settings"));
	keys_[0] = keys.raw;
	keys_[1] = keys.processed;
	keys_[2] = keys.both;
	keys_[3] = keys.sync_test;
	keys_[4] = keys.video_filters;
	keys_[5] = keys.audio_filters;
	keys_[6] = keys.record;
	runner_ = [](KeyCaptureDialog &box) { return box.exec() == QDialog::Accepted; };

	QVBoxLayout *layout = new QVBoxLayout(this);
	QGroupBox *group = new QGroupBox(tr("Keys"), this);
	group->setObjectName(QStringLiteral("screenshotKeys"));
	QGridLayout *grid = new QGridLayout(group);
	for (int row = 0; row < kRowCount; ++row) {
		QLabel *label = new QLabel(tr(kRows[row].label), group);
		fields_[row] = new QLineEdit(group);
		fields_[row]->setObjectName(QString::fromLatin1(kRows[row].field_object));
		fields_[row]->setReadOnly(true);
		fields_[row]->setAccessibleName(tr("Key for %1").arg(ActionName(row)));
		label->setBuddy(fields_[row]);
		change_[row] = new QPushButton(tr("Change..."), group);
		change_[row]->setObjectName(QString::fromLatin1(kRows[row].button_object));
		change_[row]->setAccessibleName(tr("Change the key for %1").arg(ActionName(row)));
		connect(change_[row], &QPushButton::clicked, this, [this, row] { changeKey(row); });
		grid->addWidget(label, row, 0);
		grid->addWidget(fields_[row], row, 1);
		grid->addWidget(change_[row], row, 2);
		showKey(row);
	}
	grid->setColumnStretch(1, 1);
	layout->addWidget(group);

	// Below the group: Reset to Defaults at the left, OK and Cancel at the right.
	QHBoxLayout *bottom = new QHBoxLayout();
	QPushButton *reset = new QPushButton(tr("&Reset to Defaults"), this);
	reset->setObjectName(QStringLiteral("resetKeys"));
	connect(reset, &QPushButton::clicked, this, [this] {
		for (int row = 0; row < kRowCount; ++row) {
			keys_[row] = QString::fromLatin1(kRows[row].default_key);
			showKey(row);
		}
	});
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	bottom->addWidget(reset);
	bottom->addStretch(1);
	bottom->addWidget(buttons);
	layout->addLayout(bottom);

	// Visual order: each row's field and button, then Reset to Defaults, OK, Cancel.
	QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
	QPushButton *cancel = buttons->button(QDialogButtonBox::Cancel);
	ok->setDefault(true);
	for (int row = 0; row < kRowCount; ++row) {
		setTabOrder(fields_[row], change_[row]);
		if (row + 1 < kRowCount)
			setTabOrder(change_[row], fields_[row + 1]);
	}
	setTabOrder(change_[kRowCount - 1], reset);
	setTabOrder(reset, ok);
	setTabOrder(ok, cancel);
	fields_[0]->setFocus();
}

ScreenshotKeys SettingsDialog::keys() const
{
	return {keys_[0], keys_[1], keys_[2], keys_[3], keys_[4], keys_[5], keys_[6]};
}

void SettingsDialog::showKey(int row)
{
	fields_[row]->setText(keys_[row].isEmpty() ? tr("None") : KeyCaptureDialog::ReadableKey(keys_[row]));
}

QString SettingsDialog::entryUsing(int row, const QString &portable_key) const
{
	std::vector<yavcu::KeyUse> uses = window_uses_;
	for (int other = 0; other < kRowCount; ++other)
		if (other != row)
			uses.push_back({keys_[other].toStdString(), ActionName(other).toStdString()});
	return QString::fromStdString(yavcu::KeyConflict(portable_key.toStdString(), uses));
}

void SettingsDialog::changeKey(int row)
{
	KeyCaptureDialog box(ActionName(row), [this, row](const QString &key) { return entryUsing(row, key); }, this);
	if (!runner_(box) || box.keyText().isEmpty())
		return;
	keys_[row] = box.keyText();
	showKey(row);
}
