// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's filter sections (plan 15): OBS's properties panel with the program's fixes, and (Task 5) the filter windows.
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QScrollBar>
#include <QWheelEvent>
#include <string>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/filter_rules.h"
#include "engine/engine.h"
#include "ui/filter_panel.h"

using check::Check;
using check::Line;
using check::RunFor;
using namespace yavcu;

namespace {

// A filter's settings without spaces, so a test of their text does not depend on libobs's JSON layout.
std::string Compact(std::string json)
{
	std::string out;
	for (const char c : json)
		if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
			out += c;
	return out;
}

// The panel's Gamma controls (Color Correction's gamma is a slider with a spin box).
void GammaControls(const FilterPanel &panel, QDoubleSpinBox **spin, QAbstractSlider **slider)
{
	*spin = nullptr;
	*slider = nullptr;
	for (QWidget *control : panel.controls()) {
		if (control->accessibleName() != QStringLiteral("Gamma"))
			continue;
		if (QDoubleSpinBox *s = qobject_cast<QDoubleSpinBox *>(control))
			*spin = s;
		if (QAbstractSlider *s = qobject_cast<QAbstractSlider *>(control))
			*slider = s;
	}
}

// A turn of the wheel over the widget (negative: towards the user, which scrolls down and moves a combo box to its next entry).
void Wheel(QWidget *target, int delta = -120)
{
	const QPointF inside(5, 5);
	QWheelEvent wheel(inside, target->mapToGlobal(inside), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
			  Qt::NoScrollPhase, false);
	QApplication::sendEvent(target, &wheel);
}

} // namespace

namespace uicheck {

void CheckFilterPanel(Engine &engine, bool test_plugins)
{
	Line(QStringLiteral("filter panel:"));
	const uint64_t id = engine.addFilter(FilterKind::Video, "color_filter_v2");
	Check(id != 0, "a Color Correction filter is added through the engine");
	if (!id)
		return;
	FilterPanel panel(engine);
	panel.setAttribute(Qt::WA_ShowWithoutActivating); // a check's window never takes the keyboard focus
	panel.resize(640, 520);
	panel.show();
	panel.showFilter(id, QString());
	RunFor(500); // OBS's panel builds its controls in a queued call
	const QList<QWidget *> controls = panel.controls();
	QStringList names;
	bool all_named = !controls.isEmpty();
	for (QWidget *control : controls) {
		names << QStringLiteral("%1 (%2)").arg(control->accessibleName(), QString::fromLatin1(control->metaObject()->className()));
		all_named = all_named && !control->accessibleName().isEmpty();
	}
	Line(QStringLiteral("  controls: %1").arg(names.join(QStringLiteral(" | "))));
	Check(all_named, "every control of Color Correction's panel has an accessible name");
	Check(panel.view() && panel.view()->objectName() == QStringLiteral("filterSettings") &&
		      panel.view()->accessibleName() == QStringLiteral("Filter settings") && panel.view()->focusPolicy() == Qt::NoFocus,
	      "the panel is filterSettings, named Filter settings, and is no tab stop itself");
	QDoubleSpinBox *gamma = nullptr;
	QAbstractSlider *gamma_slider = nullptr;
	GammaControls(panel, &gamma, &gamma_slider);
	Check(gamma && gamma_slider, "the Gamma property has a slider and a spin box, both named Gamma");
	if (gamma && gamma_slider) {
		// OBS's own spin boxes and sliders ignore the wheel without the keyboard focus, and a check's window never has it, so
		// this line shows only that; the panel's own filter is tested on a plain combo box below.
		const double spin_before = gamma->value();
		const int slider_before = gamma_slider->value();
		Wheel(gamma);
		Wheel(gamma_slider);
		Check(!gamma->hasFocus() && !gamma_slider->hasFocus() && gamma->value() == spin_before &&
			      gamma_slider->value() == slider_before,
		      "the mouse wheel changes neither Gamma control (OBS's own widgets ignore it without the focus, which neither has)");
		gamma->setValue(1.0);
		RunFor(100);
		const std::string json = Compact(engine.filterSettingsJsonForCheck(id));
		Line(QStringLiteral("  settings after Gamma 1.0: %1").arg(QString::fromStdString(json)));
		Check(json.find("\"gamma\":1.0") != std::string::npos, "a value set in the panel reaches the filter at once");
	}
	// Defaults through the engine, and the panel built again from the filter.
	engine.resetFilterSettings(id);
	panel.reload();
	RunFor(500);
	GammaControls(panel, &gamma, &gamma_slider);
	Check(gamma && gamma->value() == 0.0 && Compact(engine.filterSettingsJsonForCheck(id)).find("gamma") == std::string::npos,
	      "after the reset the panel shows Gamma 0 and the filter holds no gamma of its own");
	// The wheel on a control that takes it without the focus: a plain combo box (Chroma Key's key colour type). Its entry must not
	// change; the panel scrolls instead, when it has room to.
	const uint64_t chroma = engine.addFilter(FilterKind::Video, "chroma_key_filter_v2");
	Check(chroma != 0, "a Chroma Key filter is added through the engine");
	if (chroma) {
		panel.setFixedSize(640, 200); // short enough for the panel to scroll
		panel.showFilter(chroma, QString());
		RunFor(500);
		QComboBox *key_type = nullptr;
		for (QWidget *control : panel.controls())
			if (control->accessibleName() == QStringLiteral("Key Color Type"))
				key_type = qobject_cast<QComboBox *>(control);
		Check(key_type != nullptr, "Chroma Key's Key Color Type is a combo box named Key Color Type");
		QAbstractScrollArea *area = qobject_cast<QAbstractScrollArea *>(panel.view());
		if (key_type && area) {
			int changes = 0;
			QObject::connect(&panel, &FilterPanel::settingsChanged, [&changes] { ++changes; });
			const int index_before = key_type->currentIndex();
			const int scroll_before = area->verticalScrollBar()->value();
			Wheel(key_type);
			Line(QStringLiteral("  Key Color Type entry %1 -> %2, panel scroll %3 -> %4 (range 0 to %5, panel %6 high)")
				     .arg(index_before)
				     .arg(key_type->currentIndex())
				     .arg(scroll_before)
				     .arg(area->verticalScrollBar()->value())
				     .arg(area->verticalScrollBar()->maximum())
				     .arg(panel.height()));
			Check(key_type->currentIndex() == index_before && changes == 0,
			      "the mouse wheel over a combo box without the focus changes neither its entry nor the filter");
			Check(area->verticalScrollBar()->maximum() > 0 && area->verticalScrollBar()->value() > scroll_before,
			      "the mouse wheel over a control scrolls the panel instead");
		}
		panel.setMinimumSize(0, 0);
		panel.setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
		panel.resize(640, 520);
		panel.showFilter(0, QString());
		engine.removeFilter(chroma);
	}
	// A filter without settings (the test plugin's): OBS's text for it, through the program's translator.
	if (test_plugins) {
		const uint64_t plain = engine.addFilter(FilterKind::Video, "yavcu_test_filter");
		panel.showFilter(plain, QString());
		RunFor(500);
		QStringList texts;
		for (QLabel *label : panel.findChildren<QLabel *>())
			if (label->isVisibleTo(&panel))
				texts << label->text();
		Check(texts.contains(QStringLiteral("No properties available")),
		      QStringLiteral("a filter without settings shows OBS's \"No properties available\" (labels: %1)")
			      .arg(texts.join(QStringLiteral(" | "))));
		panel.showFilter(0, QString());
		engine.removeFilter(plain);
	}
	// A panel that still shows a filter after it was removed: an edit there reaches nothing and breaks nothing.
	const uint64_t doomed = engine.addFilter(FilterKind::Video, "color_filter_v2");
	if (doomed) {
		panel.showFilter(doomed, QString());
		RunFor(500);
		QDoubleSpinBox *doomed_gamma = nullptr;
		QAbstractSlider *doomed_slider = nullptr;
		GammaControls(panel, &doomed_gamma, &doomed_slider);
		engine.removeFilter(doomed);
		int changes = 0;
		QObject::connect(&panel, &FilterPanel::settingsChanged, [&changes] { ++changes; });
		if (doomed_gamma)
			doomed_gamma->setValue(2.0);
		RunFor(100);
		Check(doomed_gamma && changes == 0 && engine.filterSettingsJsonForCheck(doomed).find("gamma") == std::string::npos &&
			      !panel.takeSettings("{\"gamma\":2.0}"),
		      "an edit in the panel after its filter was removed breaks nothing and reaches no filter");
	}
	panel.showFilter(0, QStringLiteral("No filter is selected."));
	RunFor(100);
	Check(panel.note()->isVisibleTo(&panel) && panel.note()->text() == QStringLiteral("No filter is selected.") &&
		      panel.controls().isEmpty() && !panel.view(),
	      "without a filter the panel shows its note and no control");
	engine.removeFilter(id);
}

} // namespace uicheck
