// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QKeySequence>
#include <QString>
#include <functional>

class QLabel;

// The small box that File > Settings > Change... opens: "Press the new key for <action>. Esc cancels." The next key
// press, with its Ctrl, Shift and Alt, becomes the key if the rule for shortcut keys accepts it (core/screenshot.h) and
// no other entry has it. A key that is not accepted is ignored (Esc, Tab, Enter and Space alone keep working the dialog,
// and Esc closes it; Alt+F4 closes it too; Alt+Space, Alt+Tab, Alt+Esc, Ctrl+Esc, Ctrl+Shift+Esc and any key with the
// Windows key held are ignored, as Windows uses them; so are a letter (of any alphabet), a digit, an arrow key, Home,
// End, Page Up, Page Down, Insert, Delete and Backspace without Ctrl or Alt, Shift+Tab, the Applications key and
// Shift+F10, which move through the window or open its context menu); a key that another entry has is refused and the
// box says so and stays open. The box has no control that takes keys.
class KeyCaptureDialog : public QDialog {
	Q_OBJECT
public:
	// `entry_using` gives the plain title of the entry that has a key (its portable text), empty when none has it.
	using EntryUsing = std::function<QString(const QString &portable_key)>;
	KeyCaptureDialog(const QString &action_name, EntryUsing entry_using, QWidget *parent);

	// The key taken, in Qt's portable key text; empty until one was taken.
	QString keyText() const { return key_text_; }
	// The key as the user reads it (QKeySequence::NativeText).
	static QString ReadableKey(const QString &portable_key);
	// Whether a key (one key with its modifiers) may become the key of an action: the rule of core/screenshot.h.
	static bool Accepts(QKeyCombination combination);
	// What the box shows: the instruction, or the refusal of the last key.
	QString shownText() const;

protected:
	void keyPressEvent(QKeyEvent *event) override;

private:
	QLabel *text_;
	QString action_name_;
	EntryUsing entry_using_;
	QString key_text_;
};
