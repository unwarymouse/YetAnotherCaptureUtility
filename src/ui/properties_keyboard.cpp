// SPDX-License-Identifier: GPL-2.0-or-later
// Moved out of ui/filter_panel.cpp in plan 27 (task 4) so the Recording Settings dialog's Advanced panel has the same fixes.
#include "ui/properties_keyboard.h"
#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStringList>
#include <QTextDocumentFragment>
#include <QTranslator>
#include <cstring>
#include <utility>
// OBS's panel and libobs, at OBS's own warning level (the program's /W4 is for its own code).
#pragma warning(push, 3)
#include <obs.h>
#include <properties-view.hpp>
#pragma warning(pop)

namespace yavcu {

namespace {

// The texts OBS's panel asks Qt for by the keys of OBS's own translation, which this program does not load: the English texts
// of obs-studio/frontend/data/locale/en-US.ini for every key properties-view.cpp passes to tr(). Other texts pass through.
class PanelTexts final : public QTranslator {
public:
	using QTranslator::QTranslator;
	bool isEmpty() const override { return false; }
	QString translate(const char *, const char *source, const char *, int) const override
	{
		static const std::pair<const char *, const char *> kTexts[] = {
			{"Basic.PropertiesView.FPS.Rational", "Rational FPS Values"},
			{"Basic.PropertiesView.FPS.Simple", "Simple FPS Values"},
			{"Basic.PropertiesView.FPS.ValidFPSRanges", "Valid FPS Ranges:"},
			{"Basic.PropertiesView.UrlButton.OpenUrl", "Open URL"},
			{"Basic.PropertiesView.UrlButton.Text", "Open this link in your default web browser?"},
			{"Basic.PropertiesView.UrlButton.Text.Url", "URL: %1"},
			{"Basic.PropertiesWindow.AddDir", "Add Directory"},
			{"Basic.PropertiesWindow.AddEditableListDir", "Add directory to '%1'"},
			{"Basic.PropertiesWindow.AddEditableListEntry", "Add entry to '%1'"},
			{"Basic.PropertiesWindow.AddEditableListFiles", "Add files to '%1'"},
			{"Basic.PropertiesWindow.AddFiles", "Add Files"},
			{"Basic.PropertiesWindow.AddURL", "Add Path/URL"},
			{"Basic.PropertiesWindow.AutoSelectFormat", "%1 (autoselect: %2)"},
			{"Basic.PropertiesWindow.EditEditableListEntry", "Edit entry from '%1'"},
			{"Basic.PropertiesWindow.NoProperties", "No properties available"},
			{"Basic.PropertiesWindow.SelectColor", "Select color"},
			{"Basic.PropertiesWindow.SelectFont", "Select font"},
			{"Basic.PropertiesWindow.SelectFont.WindowTitle", "Pick a Font"},
			{"Basic.Settings.Video.Denominator", "Denominator"},
			{"Basic.Settings.Video.Numerator", "Numerator"},
		};
		if (!source)
			return QString();
		for (const auto &[key, text] : kTexts)
			if (std::strcmp(source, key) == 0)
				return QString::fromUtf8(text);
		return QString();
	}
};

// OBS's editable list draws its buttons with these theme icons (properties-view.cpp, NewButton).
const std::pair<const char *, const char *> kIconTexts[] = {
	{"icon-plus", "Add"}, {"icon-trash", "Remove"}, {"icon-gear", "Edit"}, {"icon-up", "Move Up"}, {"icon-down", "Move Down"}};

QString Plain(QString text)
{
	text.remove(QLatin1Char('&'));
	text = text.trimmed();
	if (text.endsWith(QLatin1Char(':')))
		text.chop(1);
	return text.trimmed();
}

// A form row's label: a QLabel, or the widget OBS puts a label and a help icon in.
QString LabelText(QLayoutItem *item)
{
	QWidget *widget = item ? item->widget() : nullptr;
	if (!widget)
		return QString();
	if (QLabel *label = qobject_cast<QLabel *>(widget))
		return Plain(label->text());
	if (QLayout *inner = widget->layout()) {
		for (int i = 0; i < inner->count(); ++i) {
			QLabel *label = qobject_cast<QLabel *>(inner->itemAt(i)->widget());
			if (label && !label->text().isEmpty())
				return Plain(label->text());
		}
	}
	return QString();
}

bool IsControl(QWidget *widget)
{
	return (widget->focusPolicy() & Qt::TabFocus) && !widget->isHidden() && !widget->focusProxy();
}

// Widgets whose children are their own (a spin box's line edit, a combo box's list): not searched further.
bool IsLeaf(QWidget *widget)
{
	return qobject_cast<QAbstractButton *>(widget) || qobject_cast<QAbstractSpinBox *>(widget) ||
	       qobject_cast<QComboBox *>(widget) || qobject_cast<QAbstractSlider *>(widget) ||
	       qobject_cast<QAbstractScrollArea *>(widget) || qobject_cast<QLineEdit *>(widget);
}

void CollectWidget(QWidget *widget, QList<QWidget *> *out)
{
	if (IsControl(widget))
		out->append(widget);
	if (!IsLeaf(widget) && widget->layout())
		CollectLayout(widget->layout(), out);
}

void CollectItem(QLayoutItem *item, QList<QWidget *> *out)
{
	if (!item)
		return;
	if (item->widget())
		CollectWidget(item->widget(), out);
	else if (item->layout())
		CollectLayout(item->layout(), out);
}

// A form row's spanning item (OBS's group, its "No properties available"), or null. QFormLayout::itemAt gives a spanning item
// for the field role too, so a row with one has no label and no field of its own.
QLayoutItem *SpanOf(QFormLayout *form, int row)
{
	return form->itemAt(row, QFormLayout::SpanningRole);
}

} // namespace

// In the order on the screen: a form row by row (label, field, or the spanning item), other layouts item by item.
void CollectLayout(QLayout *layout, QList<QWidget *> *out)
{
	if (QFormLayout *form = qobject_cast<QFormLayout *>(layout)) {
		for (int row = 0; row < form->rowCount(); ++row) {
			if (QLayoutItem *span = SpanOf(form, row)) {
				CollectItem(span, out);
				continue;
			}
			CollectItem(form->itemAt(row, QFormLayout::LabelRole), out);
			CollectItem(form->itemAt(row, QFormLayout::FieldRole), out);
		}
		return;
	}
	for (int i = 0; i < layout->count(); ++i)
		CollectItem(layout->itemAt(i), out);
}

namespace {

// A control's name: its row's label; a button's own text after it ("Color: Select color"), or alone in a row without a label (a
// check box); a group's title. The long description (OBS's tooltip) becomes the accessible description.
void NameControls(const QList<QWidget *> &controls, const QString &label)
{
	for (QWidget *control : controls) {
		if (control->accessibleName().isEmpty()) {
			QString own;
			if (QAbstractButton *button = qobject_cast<QAbstractButton *>(control))
				own = Plain(button->text());
			else if (QGroupBox *group = qobject_cast<QGroupBox *>(control))
				own = Plain(group->title());
			QString name = label.isEmpty() ? own : own.isEmpty() ? label : label + QStringLiteral(": ") + own;
			if (name.isEmpty())
				name = Plain(control->toolTip());
			control->setAccessibleName(name);
		}
		if (control->accessibleDescription().isEmpty() && !control->toolTip().isEmpty() &&
		    control->toolTip() != control->accessibleName())
			control->setAccessibleDescription(control->toolTip());
	}
}

void NameRows(QFormLayout *form)
{
	for (int row = 0; row < form->rowCount(); ++row) {
		QLayoutItem *label = form->itemAt(row, QFormLayout::LabelRole);
		QLayoutItem *field = form->itemAt(row, QFormLayout::FieldRole);
		QLayoutItem *span = SpanOf(form, row);
		if (field && !span) {
			QList<QWidget *> controls;
			CollectItem(field, &controls);
			NameControls(controls, LabelText(label));
		}
		if (!span)
			continue;
		if (QGroupBox *group = qobject_cast<QGroupBox *>(span->widget())) {
			// A group (OBS_PROPERTY_GROUP): its title names it (OBS names every group "group"), its rows name their own
			// controls.
			if (group->accessibleName().isEmpty() || group->accessibleName() == QStringLiteral("group"))
				group->setAccessibleName(Plain(group->title()));
			if (QFormLayout *inner = qobject_cast<QFormLayout *>(group->layout()))
				NameRows(inner);
			continue;
		}
		QList<QWidget *> controls;
		CollectItem(span, &controls);
		NameControls(controls, QString());
	}
}

// An info text's accessible name: "<row label>: <text>", or the text alone in a row without a label.
void NameInfoText(QLabel *info)
{
	const QString label = info->property(kInfoLabelProperty).toString();
	const QString text = QTextDocumentFragment::fromHtml(info->text()).toPlainText().trimmed();
	info->setAccessibleName(label.isEmpty() ? text : label + QStringLiteral(": ") + text);
}

// OBS's info text (OBS_TEXT_INFO) is a label in a row's field. Plan 24: a tab stop, selectable by keyboard and named
// "<row label>: <text>", so Tab reaches it and a screen reader reads it there (the ReShade filter's Status).
void FixInfoTexts(QFormLayout *form)
{
	for (int row = 0; row < form->rowCount(); ++row) {
		QLayoutItem *span = SpanOf(form, row);
		QLayoutItem *field = span ? nullptr : form->itemAt(row, QFormLayout::FieldRole);
		if (QLabel *info = field ? qobject_cast<QLabel *>(field->widget()) : nullptr) {
			// The flags first: QLabel sets its own focus policy from them (click focus for selectable text).
			info->setTextInteractionFlags(info->textInteractionFlags() | Qt::TextSelectableByKeyboard);
			info->setFocusPolicy(Qt::TabFocus);
			info->setProperty(kInfoLabelProperty, LabelText(form->itemAt(row, QFormLayout::LabelRole)));
			NameInfoText(info);
		}
		if (QGroupBox *group = span ? qobject_cast<QGroupBox *>(span->widget()) : nullptr)
			if (QFormLayout *inner = qobject_cast<QFormLayout *>(group->layout()))
				FixInfoTexts(inner);
	}
}

} // namespace

void InstallPanelTexts()
{
	static PanelTexts *texts = nullptr;
	if (texts || !QCoreApplication::instance())
		return;
	texts = new PanelTexts(QCoreApplication::instance());
	QCoreApplication::installTranslator(texts);
}

// The same for a plain-text label (the ReShade filter's Status, the final review's M6): its text as it is, not read as HTML.
void NamePlainInfoText(QLabel *info)
{
	const QString label = info->property(kInfoLabelProperty).toString();
	const QString text = info->text().trimmed();
	info->setAccessibleName(label.isEmpty() ? text : label + QStringLiteral(": ") + text);
}

// Keys that tell the controls apart across a reload, whatever their texts: an info text by its row label (its name holds its
// text, which a reload may change: the ReShade filter's Status), any other control by its name; then its class, and a count
// among the controls with the same name and class before it.
QStringList ControlKeys(const QList<QWidget *> &controls)
{
	QStringList keys;
	for (QWidget *control : controls) {
		const QVariant label = control->property(kInfoLabelProperty);
		const QString base = (label.isValid() ? QStringLiteral("info:") + label.toString() : control->accessibleName()) +
				     QLatin1Char('|') + QString::fromLatin1(control->metaObject()->className());
		int same = 0;
		for (const QString &key : keys)
			if (key.section(QLatin1Char('#'), 0, -2) == base)
				++same;
		keys << base + QLatin1Char('#') + QString::number(same);
	}
	return keys;
}

// The widget OBS's panel puts its rows in (QScrollArea::widget(); OBSPropertiesView hides it behind a private member of the
// same name).
QWidget *Container(OBSPropertiesView *view)
{
	return view ? static_cast<QScrollArea *>(view)->widget() : nullptr;
}

void FixPropertiesKeyboard(OBSPropertiesView *view, QObject *wheel_filter)
{
	QWidget *container = Container(view);
	QFormLayout *form = container ? qobject_cast<QFormLayout *>(container->layout()) : nullptr;
	if (!form)
		return;
	for (QPushButton *button : container->findChildren<QPushButton *>()) {
		if (!button->text().isEmpty() || !button->icon().isNull())
			continue;
		const QString classes = button->property("class").toString();
		for (const auto &[icon, text] : kIconTexts) {
			if (classes.contains(QLatin1String(icon))) {
				button->setText(QCoreApplication::translate("FilterPanel", text));
				break;
			}
		}
	}
	FixInfoTexts(form);
	NameRows(form);
	QList<QWidget *> controls;
	if (container->layout())
		CollectLayout(container->layout(), &controls);
	for (QWidget *control : controls) {
		if (QPlainTextEdit *edit = qobject_cast<QPlainTextEdit *>(control))
			edit->setTabChangesFocus(true); // plan 24: Tab leaves a multi-line field
		if (wheel_filter && (qobject_cast<QAbstractSpinBox *>(control) || qobject_cast<QAbstractSlider *>(control) ||
				     qobject_cast<QComboBox *>(control)))
			control->installEventFilter(wheel_filter);
	}
}

bool IgnorePropertiesWheel(QObject *watched, QEvent *event)
{
	if (event->type() != QEvent::Wheel)
		return false;
	// The panel the control is in; a control of no panel keeps its wheel.
	for (QObject *object = watched; object; object = object->parent()) {
		if (OBSPropertiesView *view = qobject_cast<OBSPropertiesView *>(object)) {
			// The wheel scrolls the panel; it never changes the value under the mouse.
			QCoreApplication::sendEvent(view->verticalScrollBar(), event);
			return true;
		}
	}
	return false;
}

} // namespace yavcu
