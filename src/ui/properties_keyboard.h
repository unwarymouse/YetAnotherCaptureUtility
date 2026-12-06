// SPDX-License-Identifier: GPL-2.0-or-later
// The keyboard and screen reader fixes of OBS's properties panel (obs-studio/shared/properties-view, OBSPropertiesView) that
// plan 15 to 24 made for the filter windows (ui/filter_panel.cpp) and plan 27's Recording Settings dialog shares: every control
// gets an accessible name from its property's description (the label OBS shows beside it) and its long description as the
// accessible description; the editable list's buttons, which OBS draws with theme icons this program does not have, get texts; an
// info text (OBS_TEXT_INFO) is a tab stop named "<row label>: <text>"; a multi-line text field passes Tab on; the mouse wheel
// never changes a value (it scrolls the panel). OBS's own headers stay out of this one: the panel is only named.
#pragma once
#include <QList>
#include <QString>

class OBSPropertiesView;
class QEvent;
class QLabel;
class QLayout;
class QObject;
class QWidget;

namespace yavcu {

// Makes OBS's panel ask Qt for the English texts of the keys of OBS's own translation (once; the program does not load OBS's
// translation files). Call before the first panel is built.
void InstallPanelTexts();

// The dynamic property that holds an info text's row label (FixPropertiesKeyboard), and the one that keys a control for the focus
// kept through a reload (ControlKeys).
inline constexpr const char *kInfoLabelProperty = "yavcuInfoLabel";

// The widget OBS's panel puts its rows in (QScrollArea::widget(); OBSPropertiesView hides it behind a private member of the same
// name). Null for a null view.
QWidget *Container(OBSPropertiesView *view);

// The widgets a Tab stops at in a layout of the panel, in their order on the screen: a form row by row (label, field, or the
// spanning item), other layouts item by item.
void CollectLayout(QLayout *layout, QList<QWidget *> *out);

// Keys that tell the controls apart across a reload, whatever their texts: an info text by its row label (its name holds its
// text, which a reload may change), any other control by its name; then its class, and a count among the controls with the same
// name and class before it.
QStringList ControlKeys(const QList<QWidget *> &controls);

// An info text's accessible name from its plain text (not read as HTML): "<row label>: <text>", or the text alone in a row
// without a label.
void NamePlainInfoText(QLabel *info);

// Applies the fixes to the controls the panel has made (call after every PropertiesRefreshed): the editable list's button texts,
// the info texts, the accessible names and descriptions, Tab leaving a multi-line field, and `wheel_filter` installed as the
// event filter of the spin boxes, sliders and combo boxes (its eventFilter calls IgnorePropertiesWheel).
void FixPropertiesKeyboard(OBSPropertiesView *view, QObject *wheel_filter);

// The wheel rule: a wheel event over a spin box, slider or combo box of the panel scrolls the panel and never changes the value.
// True when the event was handled.
bool IgnorePropertiesWheel(QObject *watched, QEvent *event);

} // namespace yavcu
