// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check.h"
#include <QAccessible>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QFile>
#include <QLabel>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include "core/capture_defaults.h"
#include "core/settings.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "ui/device_dialog.h"
#include "ui/main_window.h"

using namespace yavcu;

namespace {

QFile *g_report = nullptr;
int g_failures = 0;
QStringList g_announcements; // screen reader announcements the window raised
QAccessible::UpdateHandler g_previous_handler = nullptr;

void Line(const QString &text)
{
	std::printf("%s\n", text.toUtf8().constData());
	if (g_report) {
		g_report->write(text.toUtf8());
		g_report->write("\n");
		g_report->flush();
	}
}

void Check(bool ok, const QString &what)
{
	Line(QStringLiteral("[%1] %2").arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), what));
	if (!ok)
		++g_failures;
}

void RunFor(int ms)
{
	QEventLoop loop;
	QTimer::singleShot(ms, &loop, &QEventLoop::quit);
	loop.exec();
}

// Records announcements instead of passing them to the platform, so the check does not talk over
// the owner's screen reader. Other events go to the previous handler; with none installed (the
// usual case) they are dropped, so the check also keeps them from the platform.
void RecordAnnouncements(QAccessibleEvent *event)
{
	if (event->type() == QAccessible::Announcement) {
		if (auto *announcement = dynamic_cast<QAccessibleAnnouncementEvent *>(event))
			g_announcements << announcement->message();
		return;
	}
	if (g_previous_handler)
		g_previous_handler(event);
}

int Finish()
{
	Line(g_failures ? QStringLiteral("RESULT: FAIL") : QStringLiteral("RESULT: PASS"));
	g_report = nullptr;
	QAccessible::installUpdateHandler(g_previous_handler);
	g_previous_handler = nullptr;
	return g_failures ? 1 : 0;
}

// Chooses the device's capture size and rate the way a first start does, skipping disabled entries.
void ChooseFormat(const Engine &engine, Settings *settings)
{
	CaptureConfig config;
	config.device_id = settings->device_id.toStdString();
	std::vector<std::string> resolutions;
	for (const ListItem &r : engine.captureOptions(config).resolutions)
		if (!r.disabled)
			resolutions.push_back(r.value);
	config.resolution = PickDefaultResolution(resolutions);
	std::vector<int64_t> intervals;
	if (!config.resolution.empty())
		for (const ListItem &r : engine.captureOptions(config).frame_intervals)
			if (!r.disabled)
				intervals.push_back(r.int_value);
	if (intervals.empty()) {
		Line(QStringLiteral("no enabled frame rate for %1; using the device default")
			     .arg(config.resolution.empty() ? QStringLiteral("any size")
							    : QString::fromStdString(config.resolution)));
		config.resolution.clear();
	}
	settings->resolution = QString::fromStdString(config.resolution);
	settings->frame_interval = PickDefaultInterval(intervals);
}

} // namespace

int RunUiCheck(Engine &engine, const UiCheckOptions &options)
{
	g_failures = 0;
	QFile report(options.report_path);
	if (!report.open(QIODevice::WriteOnly | QIODevice::Text)) {
		std::fprintf(stderr, "The report file %s could not be opened.\n", options.report_path.toUtf8().constData());
		return 1;
	}
	g_report = &report;
	g_announcements.clear();
	g_previous_handler = QAccessible::installUpdateHandler(&RecordAnnouncements);

	QTemporaryDir temp;
	Settings settings;
	settings.muted = true; // checks stay silent

	if (options.live) {
		const CaptureOptions all = engine.captureOptions({});
		for (const ListItem &device : all.devices) {
			if (device.disabled)
				continue;
			const QString name = QString::fromStdString(device.label);
			if (options.device_text.isEmpty() || name.contains(options.device_text, Qt::CaseInsensitive)) {
				settings.device_id = QString::fromStdString(device.value);
				settings.device_name = name;
				break;
			}
		}
		Check(!settings.device_id.isEmpty(),
		      QStringLiteral("a capture device matching \"%1\" is present").arg(options.device_text));
		if (settings.device_id.isEmpty())
			return Finish();
		ChooseFormat(engine, &settings);
		Line(QStringLiteral("device: %1, %2, interval %3")
			     .arg(settings.device_name, settings.resolution)
			     .arg(settings.frame_interval));
	}

	MainWindow window(engine, settings, temp.filePath("settings.json"), temp.path(), !options.live);
	window.setAttribute(Qt::WA_ShowWithoutActivating); // never take the keyboard focus from the owner
	window.show();
	RunFor(2000); // warm up
	const StatsSnapshot before = window.stats();
	const uint64_t skipped_before = engine.tap().skipped();
	RunFor(options.seconds * 1000);
	const StatsSnapshot after = window.stats();
	const quint64 presented = after.presented - before.presented;
	// Frames the output stage dropped plus frames the frame tap picked up but could not publish.
	const quint64 dropped = (after.dropped - before.dropped) + (engine.tap().skipped() - skipped_before);

	const QStringList status = window.statusTexts();
	Line(QStringLiteral("title: %1").arg(window.windowTitle()));
	Line(QStringLiteral("menus: %1").arg(window.menuTitles().join(", ")));
	Line(QStringLiteral("status: %1").arg(status.join(" | ")));
	Line(QStringLiteral("%1 seconds: %2 presented, %3 dropped, jitter %4 ms, delay %5 ms")
		     .arg(options.seconds)
		     .arg(presented)
		     .arg(dropped)
		     .arg(after.jitter_ms, 0, 'f', 2)
		     .arg(after.delay_ms, 0, 'f', 2));

	Check(window.windowTitle() == QStringLiteral("Yet Another Video Capture Utility"), "the window title is correct");
	Check(window.menuTitles() == QStringList({"File", "View", "Audio", "Help"}),
	      "the menus are File, View, Audio, Help");
	Check(status.size() == 6 && !status.contains(QString()), "none of the six status bar fields is empty");
	if (status.size() == 6) {
		Check(status[2] == QStringLiteral("Frame gen: off"), "the frame generation field reads \"Frame gen: off\"");
		Check(status[3] == QStringLiteral("Direct3D 11"), "the renderer field reads \"Direct3D 11\"");
	}

	const double rate = 10'000'000.0 / (double)window.settings().frame_interval;
	const double expected = rate * options.seconds;
	if (!options.live) {
		if (status.size() == 6)
			Check(status[0] == QStringLiteral("YAVCU test pattern, 360p 30"),
			      "the capture field reads \"YAVCU test pattern, 360p 30\"");
		Check((double)presented >= expected * 0.85, "at least 85 % of the expected frames were presented");
	} else {
		Check((double)presented >= expected * 0.9, "at least 90 % of the expected frames were presented");
		Check(dropped * 200 <= presented, "at most 0.5 % of the frames were dropped");
		Check(after.delay_ms <= 25.0, "the mean delay from pickup to present is at most 25 ms");
	}

	// The capture message: a screen reader must read the message itself, not a fixed name.
	QLabel *message = window.findChild<QLabel *>(QStringLiteral("captureMessage"));
	QAccessibleInterface *message_iface = message ? QAccessible::queryAccessibleInterface(message) : nullptr;
	const QString message_name = message_iface ? message_iface->text(QAccessible::Name) : QString();
	Line(QStringLiteral("capture message: text \"%1\", accessible name \"%2\"")
		     .arg(message ? message->text() : QStringLiteral("(missing)"), message_name));
	Check(message && message_name == message->text() && message_name != QStringLiteral("Capture status"),
	      "the capture message's accessible name is its text");

	Line(QStringLiteral("announcements since the start: %1").arg(g_announcements.join(" | ")));
	Check(g_announcements.contains(QStringLiteral("Picture shown")), "the first picture is announced as \"Picture shown\"");

	// View > Announce Status.
	QAction *announce =window.findChild<QAction *>(QStringLiteral("announceStatus"));
	Check(announce && announce->shortcut() == QKeySequence(Qt::Key_F10) && window.actions().contains(announce),
	      "View > Announce Status has the shortcut F10, also in fullscreen");
	g_announcements.clear();
	if (announce)
		announce->trigger();
	const QString status_text = window.statusAnnouncement();
	Line(QStringLiteral("status announcement: %1").arg(g_announcements.isEmpty() ? QStringLiteral("(none)")
										      : g_announcements.last()));
	Check(!g_announcements.isEmpty() && g_announcements.last() == status_text,
	      "Announce Status announces the status text");
	Check(status_text.contains(QStringLiteral("Direct3D 11")) && status_text.contains(QStringLiteral("Frame gen: off")),
	      "the status announcement names \"Direct3D 11\" and \"Frame gen: off\"");

	if (!options.live) {
		auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
		auto current_page = [stack] {
			return stack && stack->currentWidget() ? stack->currentWidget()->objectName() : QStringLiteral("(none)");
		};

		// A restart whose new capture delivers nothing must end on the "No picture" message, although
		// frames of the old capture were still presented just after the restart.
		g_announcements.clear();
		window.restartCaptureForCheck();
		RunFor(100);
		engine.clearCapture(); // the new capture is gone: no frame can come
		RunFor(3500);
		const QString dead_page = current_page();
		const QString dead_text = message ? message->text() : QString();
		const bool dead_announced = g_announcements.contains(dead_text);
		Line(QStringLiteral("restart without frames: current page %1, message \"%2\", announced %3")
			     .arg(dead_page, QString(dead_text).replace(QLatin1Char('\n'), QLatin1Char(' ')),
				  dead_announced ? QStringLiteral("yes") : QStringLiteral("no")));
		Check(dead_page == QStringLiteral("captureMessage") && dead_text.startsWith(QStringLiteral("No picture from")),
		      "a restart that delivers no frame shows \"No picture from ...\"");
		Check(dead_announced, "the \"No picture from ...\" message is announced");

		// Restarting again brings the picture back, from frames of the new capture.
		g_announcements.clear();
		const quint64 presented_before_restart = window.stats().presented;
		window.restartCaptureForCheck();
		RunFor(2000);
		const quint64 after_restart = window.stats().presented - presented_before_restart;
		const QString live_page = current_page();
		const QString capture_field = window.statusTexts().value(0);
		Line(QStringLiteral("restart with frames: %1 presented in 2 seconds, current page %2, capture field \"%3\", "
				    "announced: %4")
			     .arg(after_restart)
			     .arg(live_page, capture_field, g_announcements.join(" | ")));
		Check(live_page == QStringLiteral("capturePicture"), "the picture page is current after the second restart");
		Check((double)after_restart >= rate * 2 * 0.5, "frames were presented after the second restart");
		Check(capture_field == QStringLiteral("YAVCU test pattern, 360p 30"),
		      "the capture field reads \"YAVCU test pattern, 360p 30\" after the second restart");
		Check(g_announcements.value(0) == QStringLiteral("Starting the capture...") &&
			      g_announcements.contains(QStringLiteral("Picture shown")),
		      "a restart from the message announces \"Starting the capture...\", then \"Picture shown\"");
	}

	// File > Capture Device.
	QAction *device_action = window.findChild<QAction *>(QStringLiteral("captureDevice"));
	QAction *first_menu = window.menuBar()->actions().value(0);
	QMenu *file_menu = first_menu ? first_menu->menu() : nullptr;
	Check(device_action && device_action->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_D) &&
		      window.actions().contains(device_action) && file_menu && !file_menu->actions().isEmpty() &&
		      file_menu->actions().first() == device_action,
	      "File > Capture Device is the first File entry, with the shortcut Ctrl+D, also in fullscreen");
	if (device_action && !options.live) {
		// In test-pattern mode the entry must not open the dialog (or touch a device).
		bool dialog_opened = false;
		QTimer::singleShot(500, &window, [&dialog_opened] {
			if (QWidget *modal = QApplication::activeModalWidget()) {
				dialog_opened = true;
				modal->close();
			}
		});
		device_action->trigger();
		RunFor(700);
		Check(!dialog_opened && window.settings().device_id == QStringLiteral("test"),
		      "File > Capture Device does nothing in test-pattern mode");
	}

	// Audio > Volume Up, Volume Down and Mute. The test pattern has no sound: this proves the menu,
	// the settings and the announcements, not what is heard.
	{
		QAction *up = window.findChild<QAction *>("volumeUp");
		QAction *down = window.findChild<QAction *>("volumeDown");
		QAction *mute = window.findChild<QAction *>("mute");
		Check(up && down && mute, "the Audio menu has Volume Up, Volume Down and Mute");
		if (up && down && mute) {
			Check(up->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_Up) &&
				      down->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_Down) &&
				      mute->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_M) && window.actions().contains(up) &&
				      window.actions().contains(down) && window.actions().contains(mute),
			      "Volume Up, Volume Down and Mute have the shortcuts Ctrl+Up, Ctrl+Down and Ctrl+M, also in fullscreen");
			Check(mute->isChecked(), "Mute is ticked when the settings say muted");
			const int start = window.settings().volume_percent; // 100 in the check's settings
			g_announcements.clear();
			down->trigger();
			down->trigger();
			Check(window.settings().volume_percent == start - 10, "Volume Down lowers the volume by 5 each time");
			const QString lowered = QStringLiteral("Volume %1 %").arg(start - 10);
			Check(window.statusBar()->currentMessage() == lowered,
			      QStringLiteral("the status bar shows \"%1\"").arg(lowered));
			up->trigger();
			Check(window.settings().volume_percent == start - 5, "Volume Up raises the volume by 5");
			up->trigger();
			up->trigger();
			Check(window.settings().volume_percent == 100, "the volume stops at 100");
			Line(QStringLiteral("volume announcements: %1").arg(g_announcements.join(" | ")));
			Check(g_announcements == QStringList({"Volume 95 %", "Volume 90 %", "Volume 95 %", "Volume 100 %",
							      "Volume 100 %"}),
			      "every volume step is announced, also a repeat at the limit");
			mute->trigger();
			Check(!window.settings().muted, "Mute toggles the setting");
			Line(QStringLiteral("unmute announcement: %1").arg(g_announcements.value(g_announcements.size() - 1)));
			Check(g_announcements.value(g_announcements.size() - 1) == QStringLiteral("Sound on, volume 100 %") &&
				      window.statusBar()->currentMessage() == QStringLiteral("Sound on, volume 100 %"),
			      "unmuting shows and announces \"Sound on, volume 100 %\"");
			mute->trigger();
			Check(window.settings().muted, "Mute toggles back");
			Line(QStringLiteral("mute announcement: %1").arg(g_announcements.value(g_announcements.size() - 1)));
			Check(g_announcements.value(g_announcements.size() - 1) == QStringLiteral("Muted") &&
				      window.statusBar()->currentMessage() == QStringLiteral("Muted"),
			      "muting shows and announces \"Muted\"");
		}
	}

	// Audio > Output Device.
	{
		QMenu *devices = window.findChild<QMenu *>(QStringLiteral("outputDevice"));
		QAction *audio_menu = window.menuBar()->actions().value(2);
		Check(devices && audio_menu && audio_menu->menu() && !audio_menu->menu()->actions().isEmpty() &&
			      audio_menu->menu()->actions().first() == devices->menuAction(),
		      "Output Device is the first Audio entry, a submenu");
		if (devices) {
			emit devices->aboutToShow();
			const std::vector<AudioDevice> listed = engine.monitorDevices();
			QStringList names;
			for (const AudioDevice &d : listed)
				names << QString::fromStdString(d.name);
			Line(QStringLiteral("sound output devices: %1").arg(names.isEmpty() ? QStringLiteral("(none)")
										       : names.join(", ")));
			const QList<QAction *> entries = devices->actions();
			if (listed.empty()) {
				Check(entries.size() == 1 && !entries[0]->isEnabled() &&
					      entries[0]->text() == QStringLiteral("No sound output device"),
				      "with no sound output device the submenu shows one disabled entry \"No sound output device\"");
			} else {
				const QStringList expected_names = QStringList({QStringLiteral("Default")}) + names;
				Check(entries.size() == expected_names.size(),
				      "the Output Device submenu lists Default and every sound output device the engine reports");
				QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(devices);
				QStringList accessible;
				bool grouped = entries.size() == expected_names.size() && iface && iface->childCount() == entries.size();
				for (int i = 0; grouped && i < entries.size(); ++i) {
					QAccessibleInterface *child = iface->child(i);
					accessible << (child ? child->text(QAccessible::Name) : QString());
					grouped = entries[i]->isCheckable() && entries[i]->actionGroup() &&
						  entries[i]->actionGroup() == entries[0]->actionGroup() &&
						  entries[i]->actionGroup()->isExclusive();
				}
				Line(QStringLiteral("output device accessible names: %1").arg(accessible.join(" | ")));
				Check(grouped && accessible == expected_names,
				      "every Output Device entry is checkable, in one exclusive group, with the device name as its accessible name");
				int ticked = 0;
				for (QAction *entry : entries)
					ticked += entry->isChecked() ? 1 : 0;
				Check(ticked == 1 && !entries.isEmpty() && entries[0]->isChecked(),
				      "Default is ticked with the default settings");
			}
			if (!listed.empty() && entries.size() == (int)listed.size() + 1) {
				const QStringList expected_names = QStringList({QStringLiteral("Default")}) + names;
				g_announcements.clear();
				entries.value(1)->trigger();
				const QString chosen = QStringLiteral("Sound output: %1").arg(names[0]);
				Line(QStringLiteral("device announcement: %1").arg(g_announcements.value(g_announcements.size() - 1)));
				Check(window.settings().monitor_id == QString::fromStdString(listed[0].id) &&
					      window.settings().monitor_name == names[0] &&
					      g_announcements.value(g_announcements.size() - 1) == chosen,
				      "choosing a device stores it and announces \"Sound output: <name>\"");
				emit devices->aboutToShow(); // rebuilt: the old entries are gone
				Check(devices->actions().size() == expected_names.size() && devices->actions().value(1)->isChecked() &&
					      !devices->actions().value(0)->isChecked(),
				      "the chosen device is ticked when the submenu opens again");
				devices->actions().value(0)->trigger();
				Check(window.settings().monitor_id == QStringLiteral("default") &&
					      window.settings().monitor_name == QStringLiteral("Default") &&
					      g_announcements.value(g_announcements.size() - 1) == QStringLiteral("Sound output: Default"),
				      "choosing Default goes back to the default device");
			}
		}
	}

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

		DeviceDialog dialog(engine, CaptureConfig{}, &window);
		QComboBox *device = dialog.findChild<QComboBox *>("device");
		QComboBox *resolution = dialog.findChild<QComboBox *>("resolution");
		QComboBox *rate_list = dialog.findChild<QComboBox *>("rate");
		QComboBox *format = dialog.findChild<QComboBox *>("format");
		QCheckBox *custom_audio = dialog.findChild<QCheckBox *>("customAudio");
		QComboBox *audio_device = dialog.findChild<QComboBox *>("audioDevice");
		const bool found = device && resolution && rate_list && format && custom_audio && audio_device;
		Check(found, "the Capture Device dialog has its six controls");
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

			// Tab order: the six controls in visual order, then the buttons.
			const QList<QWidget *> visual = {device, resolution, rate_list, format, custom_audio, audio_device};
			QList<QWidget *> chain;
			QWidget *w = device;
			for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
				if (visual.contains(w) && !chain.contains(w))
					chain << w;
			Check(chain == visual, "the dialog's tab order follows the visual order");
			Check(dialog.focusWidget() == device, "the device list has the focus when the dialog opens");

			Check(!audio_device->isEnabled() && !audio_device->accessibleDescription().isEmpty(),
			      "the audio device list is disabled until the check box is ticked, and says why");
			custom_audio->setChecked(true);
			Check(audio_device->isEnabled() && audio_device->accessibleDescription().isEmpty(),
			      "ticking the check box enables the audio device list");
			custom_audio->setChecked(false);

			if (!enabled_devices.empty()) {
				Check(dialog.config().device_id == enabled_devices[0]->value,
				      "the dialog starts on the first device when none is configured");
				Check(!dialog.deviceName().isEmpty(), "the dialog reports the chosen device's name");
			}

			// The device default has no rate or format to choose.
			resolution->setCurrentIndex(0);
			Check(!rate_list->isEnabled() &&
				      rate_list->accessibleDescription() == QStringLiteral("Choose a resolution first") &&
				      !format->isEnabled() &&
				      format->accessibleDescription() == QStringLiteral("Choose a resolution first"),
			      "with \"Device default\" the rate and format lists are disabled and say \"Choose a resolution first\"");

			// The format list belongs to one rate: every rate must offer at least one format.
			if (resolution->count() >= 2) {
				int index = resolution->findText(QStringLiteral("1920x1080"));
				resolution->setCurrentIndex(index >= 1 ? index : 1);
			}
			if (resolution->currentIndex() >= 1 && rate_list->count() >= 2) {
				bool all_have_formats = true;
				QStringList counts;
				for (int i = 0; i < rate_list->count(); ++i) {
					rate_list->setCurrentIndex(i);
					counts << QStringLiteral("%1: %2").arg(rate_list->itemText(i)).arg(format->count());
					all_have_formats = all_have_formats && format->count() > 0;
				}
				Line(QStringLiteral("formats for %1 on %2: %3")
					     .arg(resolution->currentText(), device->currentText(), counts.join(", ")));
				Check(all_have_formats && rate_list->isEnabled() && format->isEnabled(),
				      "every rate offers at least one format");
			} else {
				Line(QStringLiteral("skipped \"every rate offers at least one format\": the first device lists "
						    "no resolution with at least two rates"));
			}

			// Enter accepts and Esc cancels.
			dialog.setAttribute(Qt::WA_ShowWithoutActivating);
			auto press = [&dialog, device](int key) {
				dialog.show();
				RunFor(100);
				QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
				QApplication::sendEvent(device, &event);
				RunFor(100);
			};
			QDialogButtonBox *buttons = dialog.findChild<QDialogButtonBox *>();
			dialog.setResult(QDialog::Rejected);
			press(Qt::Key_Return);
			Check(buttons && buttons->button(QDialogButtonBox::Ok)->isDefault() &&
				      dialog.result() == QDialog::Accepted && !dialog.isVisible(),
			      "Enter accepts the dialog (OK is the default button)");
			press(Qt::Key_Escape);
			Check(dialog.result() == QDialog::Rejected && !dialog.isVisible(), "Esc cancels the dialog");
		}
	}

	window.close();
	return Finish();
}
