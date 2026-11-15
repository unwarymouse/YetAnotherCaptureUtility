// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check_sections.h"
#include <QAccessible>
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <vector>
#include "app/check_harness.h"
#include "engine/engine.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RectText;
using check::RunFor;

namespace uicheck {

// The Audio entry of the menu bar, found by its title, not by its place.
static QAction *AudioMenuAction(MainWindow &window)
{
	for (QAction *a : window.menuBar()->actions())
		if (a->text().remove(QLatin1Char('&')) == QStringLiteral("Audio"))
			return a;
	return nullptr;
}

void CheckAudio(Engine &engine, MainWindow &window, bool live)
{
	// Audio > Volume Up, Volume Down and Mute. The test pattern has no sound: this proves the menu,
	// the settings and the status bar messages, not what is heard. With a real capture card an unmute
	// would play its sound and a device switch would move it, so live mode only looks at the menu.
	if (live) {
		QAction *audio_menu = AudioMenuAction(window);
		QAction *up = window.findChild<QAction *>("volumeUp");
		QAction *down = window.findChild<QAction *>("volumeDown");
		QAction *mute = window.findChild<QAction *>("mute");
		Check(audio_menu && audio_menu->menu() && up && down && mute,
		      "the Audio menu has Volume Up, Volume Down and Mute");
		Check(mute && mute->isChecked(), "Mute is ticked when the settings say muted");
	} else {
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
			Check(!mute->autoRepeat(), "holding Ctrl+M does not repeat Mute");
			QAction *fullscreen = nullptr;
			for (QAction *a : window.actions())
				if (a->shortcuts().contains(QKeySequence(Qt::ALT | Qt::Key_Return)))
					fullscreen = a;
			Check(fullscreen && !fullscreen->autoRepeat(), "holding Alt+Enter does not repeat Fullscreen");
			const int start = window.settings().volume_percent; // 100 in the check's settings
			window.clearMessagesForCheck();
			down->trigger();
			down->trigger();
			Check(window.settings().volume_percent == start - 10, "Volume Down lowers the volume by 5 each time");
			const QString lowered = QStringLiteral("Volume %1 %, muted").arg(start - 10);
			Check(window.statusBar()->currentMessage() == lowered,
			      QStringLiteral("the status bar shows \"%1\" while muted").arg(lowered));
			up->trigger();
			Check(window.settings().volume_percent == start - 5, "Volume Up raises the volume by 5");
			up->trigger();
			up->trigger();
			Check(window.settings().volume_percent == 100, "the volume stops at 100");
			Line(QStringLiteral("volume messages: %1").arg(window.messagesForCheck().join(" | ")));
			Check(window.messagesForCheck() == QStringList({"Volume 95 %, muted", "Volume 90 %, muted", "Volume 95 %, muted",
							      "Volume 100 %, muted", "Volume 100 %, muted"}),
			      "every volume step shows the message with \"muted\" while muted, also a repeat at the limit");
			mute->trigger();
			Check(!window.settings().muted, "Mute toggles the setting");
			Line(QStringLiteral("unmute message: %1").arg(window.messagesForCheck().value(window.messagesForCheck().size() - 1)));
			Check(window.messagesForCheck().value(window.messagesForCheck().size() - 1) == QStringLiteral("Sound on, volume 100 %") &&
				      window.statusBar()->currentMessage() == QStringLiteral("Sound on, volume 100 %"),
			      "unmuting shows the message \"Sound on, volume 100 %\"");
			window.clearMessagesForCheck();
			down->trigger();
			up->trigger();
			Line(QStringLiteral("volume messages with sound on: %1").arg(window.messagesForCheck().join(" | ")));
			Check(window.messagesForCheck() == QStringList({"Volume 95 %", "Volume 100 %"}) &&
				      window.statusBar()->currentMessage() == QStringLiteral("Volume 100 %"),
			      "with sound on a volume step shows the message \"Volume n %\" alone");
			mute->trigger();
			Check(window.settings().muted, "Mute toggles back");
			Line(QStringLiteral("mute message: %1").arg(window.messagesForCheck().value(window.messagesForCheck().size() - 1)));
			Check(window.messagesForCheck().value(window.messagesForCheck().size() - 1) == QStringLiteral("Muted") &&
				      window.statusBar()->currentMessage() == QStringLiteral("Muted"),
			      "muting shows the message \"Muted\"");

			// The clamp at 0.
			for (int i = 0; i < 21; ++i)
				down->trigger();
			const int bottom = window.settings().volume_percent;
			up->trigger();
			const int one_up = window.settings().volume_percent;
			Line(QStringLiteral("volume clamp: 21 x Volume Down from 100 gives %1, then Volume Up gives %2")
				     .arg(bottom)
				     .arg(one_up));
			Check(bottom == 0 && one_up == 5, "the volume stops at 0, and Volume Up from there gives 5");
			for (int i = 0; i < 20 && window.settings().volume_percent < 100; ++i)
				up->trigger();
			Check(window.settings().volume_percent == 100, "the volume is back at 100");
		}
	}

	// Audio > Output Device. Test-pattern mode only: choosing a device moves the sound.
	if (!live) {
		QMenu *devices = window.findChild<QMenu *>(QStringLiteral("outputDevice"));
		QAction *audio_menu = AudioMenuAction(window);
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
				window.clearMessagesForCheck();
				entries.value(1)->trigger();
				const QString chosen = QStringLiteral("Sound output: %1").arg(names[0]);
				Line(QStringLiteral("device message: %1").arg(window.messagesForCheck().value(window.messagesForCheck().size() - 1)));
				Check(window.settings().monitor_id == QString::fromStdString(listed[0].id) &&
					      window.settings().monitor_name == names[0] &&
					      window.messagesForCheck().value(window.messagesForCheck().size() - 1) == chosen,
				      "choosing a device stores it and shows the message \"Sound output: <name>\"");
				emit devices->aboutToShow(); // rebuilt: the old entries are gone
				Check(devices->actions().size() == expected_names.size() && devices->actions().value(1)->isChecked() &&
					      !devices->actions().value(0)->isChecked(),
				      "the chosen device is ticked when the submenu opens again");
				devices->actions().value(0)->trigger();
				Check(window.settings().monitor_id == QStringLiteral("default") &&
					      window.settings().monitor_name == QStringLiteral("Default") &&
					      window.messagesForCheck().value(window.messagesForCheck().size() - 1) == QStringLiteral("Sound output: Default"),
				      "choosing Default goes back to the default device");

				// The sound path itself: with the test pattern's silent audio, sound on, a device chosen
				// and Default again, then muted. The clean engine stop after the check is the assertion
				// that matters here (a monitor left behind crashes the shutdown).
				QAction *mute = window.findChild<QAction *>(QStringLiteral("mute"));
				if (mute && window.settings().muted) {
					engine.setTestPattern(640, 360, 30, true);
					RunFor(500);
					const quint64 presented_before_sound = window.stats().presented;
					mute->trigger(); // sound on
					RunFor(300);
					emit devices->aboutToShow();
					devices->actions().value(1)->trigger();
					RunFor(300);
					mute->trigger(); // muted again
					RunFor(300);
					devices->actions().value(0)->trigger(); // back to Default while muted
					const quint64 presented_with_sound = window.stats().presented - presented_before_sound;
					Line(QStringLiteral("sound path with silent audio: sound on, %1 chosen, muted, then Default; %2 frames "
							    "presented meanwhile")
						     .arg(names[0])
						     .arg(presented_with_sound));
					Check(window.settings().muted && window.settings().monitor_id == QStringLiteral("default") &&
						      presented_with_sound > 0,
					      "with silent audio, choosing a sound device while unmuted and muting again keeps the "
					      "picture flowing");
				} else {
					Line(QStringLiteral("sound path check skipped: %1")
						     .arg(mute ? QStringLiteral("the window is not muted at this point")
							       : QStringLiteral("Audio > Mute was not found")));
				}
			} else {
				Line(QStringLiteral("sound device choice and sound path checks skipped: %1")
					     .arg(listed.empty() ? QStringLiteral("no sound output device is listed")
								 : QStringLiteral("the submenu does not list Default and every device")));
			}
		}
	}
}

} // namespace uicheck
