// SPDX-License-Identifier: GPL-2.0-or-later
// UI check: the status bar's volume control (plan 10).
#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QSlider>
#include <QStatusBar>
#include <QToolButton>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "engine/engine.h"
#include "ui/main_window.h"
#include "ui/volume_control.h"

using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

void CheckVolumeControl(MainWindow &window, const yavcu::Engine &engine)
{
	VolumeControl *control = window.volumeControlForCheck();
	QAction *up = window.findChild<QAction *>(QStringLiteral("volumeUp"));
	QAction *mute_action = window.findChild<QAction *>(QStringLiteral("mute"));
	if (!control || !up || !mute_action) {
		Check(false, "the volume control, Volume Up and Mute exist");
		return;
	}
	QToolButton *button = control->muteButton();
	QSlider *slider = control->slider();
	// A message of an earlier section may still be showing; it hides the status bar's normal widgets, the control among them.
	window.statusBar()->clearMessage();
	RunFor(100);
	const QList<QLabel *> fields = StatusFields(window, engine.adapterName());
	Line(QStringLiteral("volume control: button \"%1\" checkable %2, slider \"%3\" %4 to %5 step %6 page %7, at x %8 (Out field at x %9)")
		     .arg(button->accessibleName())
		     .arg(check::YesNo(button->isCheckable()))
		     .arg(slider->accessibleName())
		     .arg(slider->minimum())
		     .arg(slider->maximum())
		     .arg(slider->singleStep())
		     .arg(slider->pageStep())
		     .arg(control->x())
		     .arg(fields.value(1) ? fields[1]->x() : -1));
	Check(button->accessibleName() == QStringLiteral("Mute") && button->isCheckable() &&
		      slider->accessibleName() == QStringLiteral("Volume") && slider->minimum() == 0 && slider->maximum() == 100 &&
		      slider->singleStep() == 1 && slider->pageStep() == 5,
	      "the mute button is a toggle named Mute and the slider is named Volume, 0 to 100 in steps of 1 and 5");
	Check(control->isVisible() && fields.value(1) && control->x() < fields[1]->x(),
	      "the volume control is on the status bar, before the five permanent fields");
	Line(QStringLiteral("volume control layout: status bar %1 px wide, control from x %2 to %3, slider from x %4 to %5 (width %6), Out field at x %7")
		     .arg(window.statusBar()->width())
		     .arg(control->geometry().left())
		     .arg(control->geometry().right())
		     .arg(slider->geometry().left())
		     .arg(slider->geometry().right())
		     .arg(slider->width())
		     .arg(fields.value(1) ? fields[1]->x() : -1));
	Check(fields.value(1) && control->geometry().right() < fields[1]->x() && control->rect().contains(slider->geometry()),
	      "at this width the control ends before the Out field and the slider lies inside the control");
	Check((button->focusPolicy() & Qt::TabFocus) && (slider->focusPolicy() & Qt::TabFocus),
	      "both the mute button and the slider are reachable with Tab");

	const int volume_before = window.settings().volume_percent;
	const bool muted_before = window.settings().muted;
	// The slider: the setting follows, no message.
	window.clearMessagesForCheck();
	slider->setValue(40);
	RunFor(100);
	Check(window.settings().volume_percent == 40 && window.messagesForCheck().isEmpty(),
	      "moving the slider sets the volume and shows no message");
	// Volume Up from the picture: the slider follows, the message shows.
	window.focusPictureForCheck();
	up->trigger();
	RunFor(100);
	Check(slider->value() == 45 && window.messagesForCheck().value(0).startsWith(QStringLiteral("Volume 45 %")),
	      "Volume Up moves the slider and shows its message");
	// While the slider has the focus, Volume Up changes it but shows no message, so the control does not hide. The message above
	// hides the control (a hidden widget cannot take the focus), so it is cleared first.
	window.statusBar()->clearMessage();
	RunFor(100);
	slider->setFocus();
	window.clearMessagesForCheck();
	up->trigger();
	RunFor(200);
	Check(slider->value() == 50 && window.messagesForCheck().isEmpty() && window.statusBar()->currentMessage().isEmpty() &&
		      control->isVisible(),
	      "with the focus on the slider, Volume Up moves it and shows no message (the control stays)");
	// Escape returns the focus to the picture.
	QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
	QApplication::sendEvent(slider, &escape);
	RunFor(50);
	Check(!control->isAncestorOf(window.focusWidget()) && window.pictureHasFocusForCheck(),
	      "Escape on the slider gives the focus back to the picture");
	// The mute button and the menu agree both ways; the button shows no message.
	window.clearMessagesForCheck();
	const bool was_muted = window.settings().muted;
	button->click();
	RunFor(100);
	Check(window.settings().muted == !was_muted && mute_action->isChecked() == !was_muted && button->isChecked() == !was_muted &&
		      window.messagesForCheck().isEmpty(),
	      "the mute button switches mute, the menu's tick follows, and no message shows");
	mute_action->trigger();
	RunFor(100);
	Check(window.settings().muted == was_muted && button->isChecked() == was_muted,
	      "Audio > Mute switches mute back and the button follows");
	// Audio > Sync Test (plan 10): the entry, its key, the refusals the test pattern allows to check.
	QAction *sync = window.findChild<QAction *>(QStringLiteral("syncTest"));
	Check(sync && sync->text() == QStringLiteral("Sync &Test") && sync->shortcut() == QKeySequence(Qt::Key_F9),
	      "Audio > Sync Test exists with the access key T and the key F9 (F8 until the filter toggles, 2026-11-20)");
	if (sync) {
		const bool muted_now = window.settings().muted;
		if (!muted_now)
			mute_action->trigger();
		window.clearMessagesForCheck();
		sync->trigger();
		RunFor(100);
		Check(window.messagesForCheck().value(0) == QStringLiteral("Sync test: unmute the sound first"),
		      "Sync Test while muted shows \"Sync test: unmute the sound first\" and does not run");
		// Any other message than the control's own takes the focus back to the picture: with the slider focused and the sound
		// muted, Sync Test shows its refusal (the message above hides the control, so it is cleared first).
		window.statusBar()->clearMessage();
		RunFor(100);
		slider->setFocus();
		if (!window.settings().muted)
			mute_action->trigger(); // its own message is not shown while the slider has the focus
		window.clearMessagesForCheck();
		sync->trigger();
		RunFor(100);
		Line(QStringLiteral("sync test refused with the slider focused: messages [%1], status bar \"%2\", picture has the focus %3")
			     .arg(window.messagesForCheck().join(QStringLiteral(" | ")), window.statusBar()->currentMessage())
			     .arg(check::YesNo(window.pictureHasFocusForCheck())));
		Check(window.messagesForCheck().value(0) == QStringLiteral("Sync test: unmute the sound first") &&
			      window.statusBar()->currentMessage() == QStringLiteral("Sync test: unmute the sound first") &&
			      window.pictureHasFocusForCheck(),
		      "with the slider focused and the sound muted, Sync Test shows its message and the focus is back on the picture");
		if (!muted_now)
			mute_action->trigger();
	}
	Check(window.advancedStatusTextsAlwaysForCheck().value(12) == QStringLiteral("Sync --"),
	      "the advanced status bar's last figure reads \"Sync --\" before the first sync test");
	// Put back what the check found (the checks stay silent).
	slider->setValue(volume_before);
	if (window.settings().muted != muted_before)
		mute_action->trigger();
	window.focusPictureForCheck();
	RunFor(100);
}

} // namespace uicheck
