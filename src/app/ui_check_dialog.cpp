// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check_sections.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <vector>
#include "app/check_harness.h"
#include "engine/engine.h"
#include "ui/capture_source_dialog.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RectText;
using check::RunFor;

namespace uicheck {

void CheckCaptureSourceDialog(Engine &engine, MainWindow &window)
{
	const CaptureOptions all = engine.captureOptions({});
	std::vector<const ListItem *> enabled_devices;
	for (const ListItem &d : all.devices)
		if (!d.disabled)
			enabled_devices.push_back(&d);
	QStringList device_names;
	for (const ListItem *d : enabled_devices)
		device_names << QString::fromStdString(d->label);
	Line(QStringLiteral("capture devices: %1").arg(device_names.isEmpty() ? QStringLiteral("(none)")
									 : device_names.join(", ")));

	CaptureSourceDialog dialog(engine, Settings{}, &window);
	QComboBox *device = dialog.findChild<QComboBox *>("device");
	QComboBox *resolution = dialog.findChild<QComboBox *>("resolution");
	QComboBox *rate_list = dialog.findChild<QComboBox *>("rate");
	QComboBox *format = dialog.findChild<QComboBox *>("format");
	QCheckBox *custom_audio = dialog.findChild<QCheckBox *>("customAudio");
	QComboBox *audio_device = dialog.findChild<QComboBox *>("audioDevice");
	const bool found = device && resolution && rate_list && format && custom_audio && audio_device;
	Check(found, "the Capture Source dialog has the card page's six controls");
	if (found) {
		Check(device->count() == (int)enabled_devices.size(),
		      "the dialog lists every enabled capture device the engine reports");
		Check(resolution->count() >= 1 && resolution->itemText(0) == QStringLiteral("Device default"),
		      "the resolution list starts with \"Device default\"");
		bool named = !custom_audio->accessibleName().isEmpty();
		for (QComboBox *box : {device, resolution, rate_list, format, audio_device})
			named = named && !box->accessibleName().isEmpty();
		Check(named, "every control in the dialog has an accessible name");

		// Every list has a label with a mnemonic whose buddy is the list.
		const QList<QLabel *> labels = dialog.findChildren<QLabel *>();
		bool labelled = custom_audio->text().contains(QLatin1Char('&'));
		for (QComboBox *box : {device, resolution, rate_list, format, audio_device}) {
			bool has = false;
			for (QLabel *label : labels)
				has = has || (label->buddy() == box && label->text().contains(QLatin1Char('&')));
			labelled = labelled && has;
		}
		Check(labelled, "every control in the dialog has a label with a mnemonic");

		// Tab order: the six controls in visual order, then OK and Cancel.
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		const QList<QWidget *> visual = {device, resolution, rate_list, format, custom_audio, audio_device, ok, cancel};
		QList<QWidget *> chain;
		QWidget *w = device;
		for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
			if (visual.contains(w) && !chain.contains(w))
				chain << w;
		Check(ok && cancel && chain == visual, "the dialog's tab order follows the visual order, then OK and Cancel");

		const QString no_device_text =
			QStringLiteral("No capture device was found. Connect one and open this dialog again.");
		QLabel *no_device = dialog.findChild<QLabel *>(QStringLiteral("noDeviceMessage"));
		if (enabled_devices.empty()) {
			Check(no_device && !no_device->isHidden() && no_device->text() == no_device_text &&
				      dialog.accessibleDescription() == no_device_text,
			      "with no capture device the dialog shows the reason at the top and as its description");
			Check(!device->isEnabled() &&
				      device->accessibleDescription() == QStringLiteral("No capture device was found") &&
				      ok && !ok->isEnabled() && dialog.focusWidget() == cancel,
			      "with no capture device the device list is disabled and says \"No capture device was found\", "
			      "OK is disabled and Cancel has the focus");
		} else {
			Check(device->isEnabled() && device->accessibleDescription().isEmpty() && ok && ok->isEnabled(),
			      "with a capture device the device list and OK are enabled");
			Check(dialog.focusWidget() == device, "the device list has the focus when the dialog opens");
			Check((!no_device || no_device->isHidden()) && dialog.accessibleDescription().isEmpty(),
			      "with a capture device the dialog shows no \"No capture device\" message");
		}

		Line(QStringLiteral("audio devices in the dialog: %1").arg(audio_device->count()));
		if (audio_device->count() == 0) {
			Check(!custom_audio->isEnabled() && !custom_audio->isChecked() &&
				      custom_audio->accessibleDescription() == QStringLiteral("No other audio device was found"),
			      "with no audio device the check box is disabled, unticked, and says \"No other audio device "
			      "was found\"");
		} else {
			Check(custom_audio->isEnabled() && custom_audio->accessibleDescription().isEmpty(),
			      "with audio devices the check box is enabled");
			Check(!audio_device->isEnabled() && !audio_device->accessibleDescription().isEmpty(),
			      "the audio device list is disabled until the check box is ticked, and says why");
			custom_audio->setChecked(true);
			Check(audio_device->isEnabled() && audio_device->accessibleDescription().isEmpty(),
			      "ticking the check box enables the audio device list");
			custom_audio->setChecked(false);
		}

		if (!enabled_devices.empty()) {
			Check(dialog.config().device_id == enabled_devices[0]->value,
			      "the dialog starts on the first device when none is configured");
			Check(!dialog.deviceName().isEmpty(), "the dialog reports the chosen device's name");
		}

		// The device default has no rate or format to choose.
		if (resolution->count() >= 2)
			resolution->setCurrentIndex(1);
		resolution->setCurrentIndex(0);
		Check(dialog.config().resolution.empty(), "with \"Device default\" the dialog's choice has no resolution");
		Check(!rate_list->isEnabled() &&
			      rate_list->accessibleDescription() == QStringLiteral("Choose a resolution first") &&
			      !format->isEnabled() &&
			      format->accessibleDescription() == QStringLiteral("Choose a resolution first"),
		      "with \"Device default\" the rate and format lists are disabled and say \"Choose a resolution first\"");

		// The format list belongs to one rate: for each rate of the first resolution it must hold the
		// enabled formats the engine lists for that rate, in the same order.
		if (resolution->count() >= 2)
			resolution->setCurrentIndex(1);
		if (resolution->currentIndex() >= 1 && rate_list->count() >= 1) {
			bool all_match = rate_list->isEnabled();
			QStringList lines;
			for (int i = 0; i < rate_list->count(); ++i) {
				rate_list->setCurrentIndex(i);
				CaptureConfig partial;
				partial.device_id = device->currentData().toString().toStdString();
				partial.resolution = resolution->currentData().toString().toStdString();
				partial.frame_interval = rate_list->currentData().toLongLong();
				QStringList expected_labels, shown_labels;
				QList<int> expected_values, shown_values;
				for (const ListItem &f : engine.captureOptions(partial).video_formats) {
					if (f.disabled)
						continue;
					expected_labels << QString::fromStdString(f.label);
					expected_values << (int)f.int_value;
				}
				for (int j = 0; j < format->count(); ++j) {
					shown_labels << format->itemText(j);
					shown_values << format->itemData(j).toInt();
				}
				const bool match = shown_labels == expected_labels && shown_values == expected_values;
				lines << QStringLiteral("%1: %2 (%3)")
						 .arg(rate_list->itemText(i), shown_labels.join(", "),
						      match ? QStringLiteral("matches") : QStringLiteral("engine: ") + expected_labels.join(", "));
				all_match = all_match && match && format->isEnabled() == !expected_labels.isEmpty();
			}
			Line(QStringLiteral("formats for %1 on %2: %3")
				     .arg(resolution->currentText(), device->currentText(), lines.join("; ")));
			Check(all_match, "for each rate the format list holds the engine's enabled formats for that rate, "
					 "in the same order");
		} else {
			Line(QStringLiteral("skipped the format comparison: the first device lists no resolution with a rate"));
		}

		// The dialog keeps the engine's answers: choosing resolutions it has shown before asks nothing.
		if (resolution->count() >= 3) {
			const int opened_with = dialog.captureOptionsCalls();
			for (int pass = 0; pass < 2; ++pass) {
				resolution->setCurrentIndex(1);
				resolution->setCurrentIndex(2);
			}
			const int queries_before = dialog.captureOptionsCalls();
			resolution->setCurrentIndex(1);
			resolution->setCurrentIndex(2);
			const int again = dialog.captureOptionsCalls() - queries_before;
			Line(QStringLiteral("dialog engine queries: %1 before choosing resolutions, %2 after two rounds of %3 "
					    "and %4, %5 more for the same two again")
				     .arg(opened_with)
				     .arg(queries_before)
				     .arg(resolution->itemText(1), resolution->itemText(2))
				     .arg(again));
			Check(again == 0, "choosing the same resolutions again asks the engine nothing (the dialog keeps "
					  "the answers)");
		} else {
			Line(QStringLiteral("skipped the dialog cache check: fewer than two resolutions are listed"));
		}

		// Enter accepts and Esc cancels.
		dialog.setAttribute(Qt::WA_ShowWithoutActivating);
		auto press = [&dialog](int key) {
			dialog.show();
			RunFor(100);
			QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
			// The widget that has the focus when the dialog opens: the device list, or Cancel.
			QApplication::sendEvent(dialog.focusWidget() ? dialog.focusWidget() : &dialog, &event);
			RunFor(100);
		};
		// OK is disabled without a device, so Enter can only be checked with one.
		if (!enabled_devices.empty()) {
			dialog.setResult(QDialog::Rejected);
			press(Qt::Key_Return);
			Check(ok && ok->isDefault() && dialog.result() == QDialog::Accepted && !dialog.isVisible(),
			      "Enter accepts the dialog (OK is the default button)");
		}
		press(Qt::Key_Escape);
		Check(dialog.result() == QDialog::Rejected && !dialog.isVisible(), "Esc cancels the dialog");
	}
}

} // namespace uicheck
