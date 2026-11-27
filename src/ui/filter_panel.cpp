// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/filter_panel.h"
#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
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
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QTranslator>
#include <QVBoxLayout>
#include <algorithm>
#include <cstring>
#include <utility>
#include "engine/engine.h"
#include "reshade/reshade_filter.h"
// OBS's panel and libobs, at OBS's own warning level (the program's /W4 is for its own code).
#pragma warning(push, 3)
#include <obs.h>
#include <properties-view.hpp>
#pragma warning(pop)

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

void InstallPanelTexts()
{
	static PanelTexts *texts = nullptr;
	if (texts || !QCoreApplication::instance())
		return;
	texts = new PanelTexts(QCoreApplication::instance());
	QCoreApplication::installTranslator(texts);
}

// OBS's editable list draws its buttons with these theme icons (properties-view.cpp, NewButton).
const std::pair<const char *, const char *> kIconTexts[] = {
	{"icon-plus", "Add"}, {"icon-trash", "Remove"}, {"icon-gear", "Edit"}, {"icon-up", "Move Up"}, {"icon-down", "Move Down"}};

// The panel's copy of the filter's settings: the type's defaults (already in the copy) with the filter's own values on them.
void FillCopy(obs_source_t *source, obs_data_t *copy)
{
	obs_data_clear(copy); // the user values only; the defaults stay
	obs_data_t *live = obs_source_get_settings(source);
	obs_data_apply(copy, live);
	yavcu::ApplyReshadeDefaults(source, copy); // plan 24: an effect's settings default to the effect's values
	obs_data_release(live);
}

std::string JsonOf(obs_data_t *data)
{
	const char *json = data ? obs_data_get_json(data) : nullptr;
	return json ? json : "{}";
}

QList<FilterPanel *> &Panels()
{
	static QList<FilterPanel *> panels;
	return panels;
}

// OBS's "visual update" callback: called at once on every change, with the panel's copy of the settings.
void OnPanelChange(void *source, obs_data_t *settings)
{
	for (FilterPanel *panel : Panels()) {
		if (panel->showsSource(source)) {
			panel->takeSettings(JsonOf(settings));
			return;
		}
	}
}

// A filter asks for its panel to be built again (obs_source_update_properties); the signal may come from any thread.
void OnUpdateProperties(void *data, calldata_t *)
{
	FilterPanel *panel = static_cast<FilterPanel *>(data);
	QMetaObject::invokeMethod(panel, [panel] { panel->reload(); }, Qt::QueuedConnection);
}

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

void CollectLayout(QLayout *layout, QList<QWidget *> *out);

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

// The dynamic property that holds an info text's row label (FixInfoTexts), and the one that keys a control for the focus kept
// through a reload (FilterPanel::reload): the row label of an info text, whose name changes with its text, else its name.
constexpr const char *kInfoLabelProperty = "yavcuInfoLabel";

// An info text's accessible name: "<row label>: <text>", or the text alone in a row without a label.
void NameInfoText(QLabel *info)
{
	const QString label = info->property(kInfoLabelProperty).toString();
	const QString text = QTextDocumentFragment::fromHtml(info->text()).toPlainText().trimmed();
	info->setAccessibleName(label.isEmpty() ? text : label + QStringLiteral(": ") + text);
}

// The same for a plain-text label (the ReShade filter's Status, the final review's M6): its text as it is, not read as HTML.
void NamePlainInfoText(QLabel *info)
{
	const QString label = info->property(kInfoLabelProperty).toString();
	const QString text = info->text().trimmed();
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

} // namespace

FilterPanel::FilterPanel(yavcu::Engine &engine, QWidget *parent) : QWidget(parent), engine_(engine)
{
	InstallPanelTexts();
	Panels().append(this);
	layout_ = new QVBoxLayout(this);
	layout_->setContentsMargins(0, 0, 0, 0);
	note_ = new QLabel(tr("No filter is selected."), this);
	note_->setObjectName(QStringLiteral("filterPanelNote"));
	note_->setWordWrap(true);
	note_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
	// A tab stop where the panel is, so the reason a row has no settings is found by Tab (and read by a screen reader there).
	note_->setTextInteractionFlags(Qt::TextSelectableByKeyboard);
	note_->setFocusPolicy(Qt::TabFocus);
	layout_->addWidget(note_, 1);
	status_timer_ = new QTimer(this);
	status_timer_->setInterval(200);
	connect(status_timer_, &QTimer::timeout, this, &FilterPanel::updateStatus);
}

FilterPanel::~FilterPanel()
{
	disconnectSource();
	Panels().removeAll(this);
}

void FilterPanel::showFilter(uint64_t id, const QString &note)
{
	id_ = id;
	if (!note.isEmpty())
		note_->setText(note);
	build();
}

void FilterPanel::reload()
{
	obs_source_t *source = id_ ? engine_.filterSource(id_) : nullptr;
	if (!view_ || !source || source != signal_source_) {
		build();
		return;
	}
	// As OBS's filters window does (OBSBasicFilters, ReloadProperties of the same view): the view stays, so the scroll position
	// stays; the keyboard focus is put back on the control that had it once the controls are made again.
	// The window's focus widget, not the application's: the focus is kept also while the window is not active (the owner is in
	// a game while a compile ends, or a check's window, which is never active).
	pending_focus_ = focusSpot();
	obs_data_t *copy = view_->GetSettings();
	FillCopy(source, copy);
	last_sent_ = JsonOf(copy);
	reloading_ = true;
	view_->ReloadProperties();
	reloading_ = false;
	pending_focus_ = FocusSpot();
}

FilterPanel::FocusSpot FilterPanel::focusSpot() const
{
	FocusSpot spot;
	QWidget *focus = window()->focusWidget();
	if (!focus)
		return spot;
	const QList<QWidget *> list = controls();
	for (int i = 0; i < list.size(); ++i) {
		if (list[i] != focus && !list[i]->isAncestorOf(focus))
			continue;
		spot.index = i;
		spot.key = ControlKeys(list)[i];
		if (QPlainTextEdit *edit = qobject_cast<QPlainTextEdit *>(list[i])) {
			spot.anchor = edit->textCursor().anchor();
			spot.position = edit->textCursor().position();
		} else if (QLineEdit *line = qobject_cast<QLineEdit *>(list[i])) {
			spot.position = line->cursorPosition();
			spot.anchor = !line->hasSelectedText()		    ? spot.position
				      : line->selectionStart() == spot.position ? line->selectionEnd()
										: line->selectionStart();
		}
		break;
	}
	return spot;
}

QWidget *FilterPanel::view() const
{
	return view_;
}

bool FilterPanel::showsSource(const void *source) const
{
	return id_ && source && engine_.filterSource(id_) == source;
}

bool FilterPanel::takeSettings(const std::string &settings_json)
{
	// Only a change the engine applied is reported (it does nothing when it is not running, the filter is not set up or the
	// settings do not parse).
	if (!engine_.changeFilterSettings(id_, settings_json))
		return false;
	last_sent_ = settings_json;
	emit settingsChanged();
	return true;
}

void FilterPanel::syncCopy()
{
	obs_source_t *source = id_ ? engine_.filterSource(id_) : nullptr;
	if (!view_ || !source || source != signal_source_)
		return;
	obs_data_t *copy = view_->GetSettings();
	if (JsonOf(copy) != last_sent_)
		return; // an edit the filter did not take: keep it
	FillCopy(source, copy);
	last_sent_ = JsonOf(copy);
}

QList<QWidget *> FilterPanel::controls() const
{
	QList<QWidget *> out;
	QWidget *container = Container(view_);
	if (container && container->layout())
		CollectLayout(container->layout(), &out);
	return out;
}

void FilterPanel::build()
{
	disconnectSource();
	if (view_) {
		view_->hide();
		view_->deleteLater();
		view_ = nullptr;
	}
	status_label_.clear();
	status_timer_->stop();
	changed_focus_ = FocusSpot();
	obs_source_t *source = id_ ? engine_.filterSource(id_) : nullptr;
	note_->setVisible(source == nullptr);
	if (!source) {
		emit rebuilt();
		return;
	}
	// A copy: the type's defaults with the filter's own values on them. The panel writes into it; the filter's settings change
	// only in Engine::changeFilterSettings, under the crash guard.
	obs_data_t *settings = obs_get_source_defaults(obs_source_get_id(source));
	if (!settings)
		settings = obs_data_create();
	FillCopy(source, settings);
	last_sent_ = JsonOf(settings);
	view_ = new OBSPropertiesView(OBSData(settings), source, (PropertiesReloadCallback)obs_source_properties, nullptr,
				      OnPanelChange);
	obs_data_release(settings);
	view_->SetDeferrable(false); // every change applies at once
	view_->setObjectName(QStringLiteral("filterSettings"));
	view_->setAccessibleName(tr("Filter settings"));
	// The scroll area is no tab stop: Tab goes from control to control (and still scrolls each into view).
	view_->setFocusPolicy(Qt::NoFocus);
	layout_->addWidget(view_, 1);
	// An old view may still have a refresh queued when a new one replaces it: only the current view's signals count.
	connect(view_, &OBSPropertiesView::PropertiesRefreshed, this, [this, v = view_] {
		if (v != view_)
			return;
		fixControls();
		// OBS calls the visual update callback before a property's modified callback, so what that callback wrote into the
		// copy has not gone to the filter yet: send it now when the copy differs from what the filter was last given.
		const std::string json = JsonOf(view_->GetSettings());
		if (json != last_sent_)
			takeSettings(json);
		// A reload puts the focus back where it was then. OBS's own refresh (queued after a change whose modified callback
		// returns true, such as the ReShade filter's folder after Browse) does so only for some controls (not a path's row): there
		// the focus goes back to where it was at that change, unless OBS has put it into the new rows itself. (A reload does not
		// use the change's: the focus may have left the rows since.)
		const FocusSpot changed = std::exchange(changed_focus_, FocusSpot());
		if (reloading_) {
			restoreFocus(pending_focus_);
		} else if (changed.index >= 0) {
			QWidget *focus = window()->focusWidget();
			QWidget *container = Container(view_);
			if (!focus || !container || !container->isAncestorOf(focus))
				restoreFocus(changed);
		}
		emit rebuilt();
	});
	// Every change in the panel (OBS's Changed, before a modified callback and the refresh it may queue): where the focus is.
	connect(view_, &OBSPropertiesView::Changed, this, [this, v = view_] {
		if (v == view_)
			changed_focus_ = focusSpot();
	});
	const char *type = obs_source_get_unversioned_id(source);
	if (type && std::strcmp(type, yavcu::kReshadeFilterId) == 0)
		status_timer_->start();
	signal_source_ = obs_source_get_ref(source);
	signal_handler_connect(obs_source_get_signal_handler(source), "update_properties", OnUpdateProperties, this);
}

void FilterPanel::fixControls()
{
	QWidget *container = Container(view_);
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
	status_label_.clear();
	for (QWidget *control : controls()) {
		if (QPlainTextEdit *edit = qobject_cast<QPlainTextEdit *>(control))
			edit->setTabChangesFocus(true); // plan 24: Tab leaves a multi-line field
		if (QLabel *info = qobject_cast<QLabel *>(control))
			if (status_timer_->isActive() && info->property(kInfoLabelProperty).toString() == QStringLiteral("Status")) {
				status_label_ = info;
				// A compiler message with < or & is shown and named as it is, not taken for rich text (the final review's M6).
				info->setTextFormat(Qt::PlainText);
				NamePlainInfoText(info);
			}
		if (qobject_cast<QAbstractSpinBox *>(control) || qobject_cast<QAbstractSlider *>(control) ||
		    qobject_cast<QComboBox *>(control))
			control->installEventFilter(this);
		// A property's button runs the filter's own code on the live source (obs_property_button_clicked), outside the
		// engine's "change" guard (decision 8): it may write settings of its own. After OBS's own handler (connected first), take
		// the filter's settings into the copy, so the next edit does not send the old values back. OBS refreshes the panel when
		// the button's callback returns true; the copy is reloaded in either case.
		if (QPushButton *button = qobject_cast<QPushButton *>(control))
			connect(button, &QPushButton::clicked, this, [this, v = view_] {
				if (v == view_)
					syncCopy();
			});
	}
}

void FilterPanel::restoreFocus(const FocusSpot &spot)
{
	if (spot.index < 0)
		return;
	const QList<QWidget *> list = controls();
	const int found = ControlKeys(list).indexOf(spot.key);
	QWidget *target = found >= 0 ? list[found] : spot.index < list.size() ? list[spot.index] : nullptr;
	if (!target)
		return;
	target->setFocus(Qt::OtherFocusReason);
	// The same text field: its cursor (and selection) where it was, so typing goes on there.
	if (found < 0 || spot.position < 0)
		return;
	if (QPlainTextEdit *edit = qobject_cast<QPlainTextEdit *>(target)) {
		const int end = edit->document()->characterCount() - 1;
		QTextCursor cursor = edit->textCursor();
		cursor.setPosition(std::clamp(spot.anchor, 0, end));
		cursor.setPosition(std::clamp(spot.position, 0, end), QTextCursor::KeepAnchor);
		edit->setTextCursor(cursor);
	} else if (QLineEdit *line = qobject_cast<QLineEdit *>(target)) {
		const int end = (int)line->text().size();
		const int anchor = std::clamp(spot.anchor, 0, end);
		const int position = std::clamp(spot.position, 0, end);
		if (anchor == position)
			line->setCursorPosition(position);
		else
			line->setSelection(anchor, position - anchor); // a negative length selects backwards, the cursor at `position`
	}
}

// The Status of the ReShade filter shown, as the filter has it now: a rebuild comes only when the panel's rows or the final status
// change, so "Compiling..." (and the status after it, when it is the one shown before) is put into the label here. Its text and
// name change in place; the keyboard focus stays where it is.
void FilterPanel::updateStatus()
{
	obs_source_t *source = id_ ? engine_.filterSource(id_) : nullptr;
	if (!status_label_ || !source || source != signal_source_)
		return;
	const QString status = QString::fromStdString(yavcu::ReshadeFilterStatus(source));
	if (status.isEmpty() || status_label_->text() == status)
		return;
	status_label_->setText(status);
	NamePlainInfoText(status_label_);
}

bool FilterPanel::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::Wheel && view_) {
		// The wheel scrolls the panel; it never changes the value under the mouse.
		QCoreApplication::sendEvent(view_->verticalScrollBar(), event);
		return true;
	}
	return QWidget::eventFilter(watched, event);
}

void FilterPanel::disconnectSource()
{
	if (!signal_source_)
		return;
	obs_source_t *source = static_cast<obs_source_t *>(signal_source_);
	signal_handler_disconnect(obs_source_get_signal_handler(source), "update_properties", OnUpdateProperties, this);
	obs_source_release(source);
	signal_source_ = nullptr;
}
