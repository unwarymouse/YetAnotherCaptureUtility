// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/key_capture_dialog.h"
#include <QKeyEvent>
#include <QLabel>
#include <QVBoxLayout>
#include "core/screenshot.h"
#include "core/status_text.h"

namespace {

// What a Qt key is for the rule of core/screenshot.h. A modifier, a lock key and a key without a name (no key at all,
// or a dead key waiting for the next one) are not keys of their own.
yavcu::KeyClass ClassOf(int key)
{
	switch (key) {
	case Qt::Key_Escape:
		return yavcu::KeyClass::Escape;
	case Qt::Key_Tab:
	case Qt::Key_Backtab:
		return yavcu::KeyClass::Tab;
	case Qt::Key_Return:
	case Qt::Key_Enter:
		return yavcu::KeyClass::Enter;
	case Qt::Key_Space:
		return yavcu::KeyClass::Space;
	case Qt::Key_F4:
		return yavcu::KeyClass::F4;
	case Qt::Key_F10:
		return yavcu::KeyClass::F10;
	case Qt::Key_Menu:
		return yavcu::KeyClass::ContextMenu;
	case Qt::Key_Left:
	case Qt::Key_Right:
	case Qt::Key_Up:
	case Qt::Key_Down:
	case Qt::Key_Home:
	case Qt::Key_End:
	case Qt::Key_PageUp:
	case Qt::Key_PageDown:
	case Qt::Key_Insert:
	case Qt::Key_Delete:
	case Qt::Key_Backspace:
		return yavcu::KeyClass::Navigation;
	case Qt::Key_Control:
	case Qt::Key_Shift:
	case Qt::Key_Alt:
	case Qt::Key_AltGr:
	case Qt::Key_Meta:
	case Qt::Key_Super_L:
	case Qt::Key_Super_R:
	case Qt::Key_CapsLock:
	case Qt::Key_NumLock:
	case Qt::Key_ScrollLock:
	case Qt::Key_unknown:
		return yavcu::KeyClass::Modifier;
	default:
		break;
	}
	if (key >= Qt::Key_Dead_Grave && key <= Qt::Key_Dead_Longsolidusoverlay)
		return yavcu::KeyClass::Modifier;
	if (key >= Qt::Key_0 && key <= Qt::Key_9)
		return yavcu::KeyClass::Digit;
	switch (key) {
	case Qt::Key_Exclam:
	case Qt::Key_At:
	case Qt::Key_NumberSign:
	case Qt::Key_Dollar:
	case Qt::Key_Percent:
	case Qt::Key_AsciiCircum:
	case Qt::Key_Ampersand:
	case Qt::Key_Asterisk:
	case Qt::Key_ParenLeft:
	case Qt::Key_ParenRight:
		return yavcu::KeyClass::Digit; // Shift and a digit key on a US keyboard (other layouts differ)
	default:
		break;
	}
	// A key below 0x01000000 is a printable character (Qt gives a letter or a digit of any alphabet its Unicode value, A to Z
	// and Latin-1 letters, Cyrillic and Greek letters and so on): a letter, or another digit or number.
	if (key > 0 && key < 0x01000000) {
		const char32_t character = static_cast<char32_t>(key);
		if (QChar::isLetter(character))
			return yavcu::KeyClass::Letter;
		if (QChar::isLetterOrNumber(character))
			return yavcu::KeyClass::Digit;
	}
	return yavcu::KeyClass::Other;
}

} // namespace

KeyCaptureDialog::KeyCaptureDialog(const QString &action_name, EntryUsing entry_using, QWidget *parent)
	: QDialog(parent), action_name_(action_name), entry_using_(std::move(entry_using))
{
	setWindowTitle(tr("Change Key"));
	QVBoxLayout *layout = new QVBoxLayout(this);
	text_ = new QLabel(tr("Press the new key for %1. Esc cancels.").arg(action_name), this);
	text_->setObjectName(QStringLiteral("keyCaptureText"));
	text_->setWordWrap(true);
	// The text is no control, but it holds the keyboard focus so that a screen reader reads it when the box opens (and
	// reads the refusal when it changes); it takes no key itself, every key press goes to the box.
	text_->setFocusPolicy(Qt::StrongFocus);
	layout->addWidget(text_);
	text_->setFocus();
}

QString KeyCaptureDialog::ReadableKey(const QString &portable_key)
{
	return QKeySequence::fromString(portable_key, QKeySequence::PortableText).toString(QKeySequence::NativeText);
}

QString KeyCaptureDialog::shownText() const
{
	return text_->text();
}

namespace {

const Qt::KeyboardModifiers kUsedModifiers = Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier;

yavcu::KeyPress PressOf(int key, Qt::KeyboardModifiers modifiers)
{
	yavcu::KeyPress press;
	press.key = ClassOf(key);
	press.ctrl = modifiers.testFlag(Qt::ControlModifier);
	press.shift = modifiers.testFlag(Qt::ShiftModifier);
	press.alt = modifiers.testFlag(Qt::AltModifier);
	press.meta = modifiers.testFlag(Qt::MetaModifier);
	return press;
}

} // namespace

bool KeyCaptureDialog::Accepts(QKeyCombination combination)
{
	return yavcu::ShortcutAccepted(PressOf(combination.key(), combination.keyboardModifiers() & kUsedModifiers));
}

void KeyCaptureDialog::keyPressEvent(QKeyEvent *event)
{
	const int key = event->key();
	const Qt::KeyboardModifiers modifiers = event->modifiers() & kUsedModifiers;
	const yavcu::KeyPress press = PressOf(key, modifiers);
	if (press.key == yavcu::KeyClass::Escape && !press.ctrl && !press.shift && !press.alt && !press.meta) {
		reject();
		return;
	}
	// Alt+F4 closes a window: here it closes the box, as Esc does, and is never taken as the key.
	if (press.key == yavcu::KeyClass::F4 && press.alt && !press.meta) {
		reject();
		return;
	}
	if (!yavcu::ShortcutAccepted(press) || event->isAutoRepeat()) {
		event->ignore(); // the box goes on waiting; the key keeps its usual meaning
		return;
	}
	// The keypad's Enter and the main Enter are one key here (Qt matches them as different keys).
	const int stored = key == Qt::Key_Enter ? (int)Qt::Key_Return : key;
	const QString text = QKeySequence(QKeyCombination(modifiers, Qt::Key(stored))).toString(QKeySequence::PortableText);
	// (no Windows key can be in `modifiers` here: such a press was refused above)
	const QString user = entry_using_ ? entry_using_(text) : QString();
	if (!user.isEmpty()) {
		text_->setText(QString::fromStdString(yavcu::KeyInUseText(ReadableKey(text).toStdString(), user.toStdString())) +
			       QLatin1Char(' ') + tr("Press another key for %1. Esc cancels.").arg(action_name_));
		event->accept();
		return;
	}
	key_text_ = text;
	event->accept();
	accept();
}
