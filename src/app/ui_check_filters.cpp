// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's filter sections (plan 15): OBS's properties panel with the program's fixes, and (Task 5) the filter windows.
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_filter_helpers.h"
#include "app/ui_check_sections.h"
#include "core/filter_rules.h"
#include "engine/engine.h"
#include "ui/filter_panel.h"
#include "ui/filters_window.h"
#include "ui/main_window.h"
#include "ui/preview_window.h"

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

void Press(QWidget *target, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier, const QString &text = QString())
{
	QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
	QApplication::sendEvent(target, &press);
	QKeyEvent release(QEvent::KeyRelease, key, modifiers, text);
	QApplication::sendEvent(target, &release);
}

// B, G, R of the pixel (8, 8) of the next frame a window presents.
bool Pixel(const std::vector<uint8_t> &bgra, uint32_t width, uint32_t height, uint8_t out[3])
{
	if (width < 16 || height < 16 || bgra.size() < (size_t)width * height * 4)
		return false;
	const uint8_t *p = bgra.data() + ((size_t)8 * width + 8) * 4;
	out[0] = p[0];
	out[1] = p[1];
	out[2] = p[2];
	return true;
}

bool MainPixel(MainWindow &window, uint8_t out[3])
{
	std::vector<uint8_t> bgra;
	uint32_t width = 0, height = 0;
	return window.captureFrameForCheck(&bgra, &width, &height, 3000) && Pixel(bgra, width, height, out);
}

bool PreviewPixel(PreviewWindow &preview, uint8_t out[3])
{
	std::vector<uint8_t> bgra;
	uint32_t width = 0, height = 0;
	return preview.captureFrameForCheck(&bgra, &width, &height, 3000) && Pixel(bgra, width, height, out);
}

bool Differs(const uint8_t *a, const uint8_t *b, int by)
{
	for (int i = 0; i < 3; ++i)
		if (std::abs((int)a[i] - (int)b[i]) > by)
			return true;
	return false;
}

QString Bgr(const uint8_t *p)
{
	return QStringLiteral("B=%1 G=%2 R=%3").arg(p[0]).arg(p[1]).arg(p[2]);
}

QStringList ItemTexts(const QListWidget &list)
{
	QStringList texts;
	for (int i = 0; i < list.count(); ++i)
		texts << list.item(i)->text();
	return texts;
}

QDoubleSpinBox *GammaSpin(FiltersWindow &window)
{
	QDoubleSpinBox *spin = nullptr;
	QAbstractSlider *slider = nullptr;
	GammaControls(*window.panel(), &spin, &slider);
	return spin;
}

struct BoxSeen {
	bool seen = false;
	QString text;
	bool no_default = false;
};

// The row at `index` of a kind's list; a row with id 0 when there is none, so that a failed Add gives a FAIL line and not a crash.
FilterRow RowAt(const Engine &engine, FilterKind kind, size_t index)
{
	const std::vector<FilterRow> rows = engine.filters(kind);
	if (index < rows.size())
		return rows[index];
	FilterRow none;
	none.enabled = false;
	return none;
}

// Space on a button, as a keyboard user presses it: the button's click comes with the key's release.
void PressSpace(QWidget *target)
{
	Press(target, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
}

// Delete on the list (or Space on `button`, when one is given); the Remove box that opens is answered with `answer`. A box still
// open after 5 s gets No, so the check cannot hang; neither timer acts once this has returned.
BoxSeen AnswerRemoveBox(QListWidget *list, QMessageBox::StandardButton answer, QWidget *button = nullptr)
{
	const std::shared_ptr<BoxSeen> seen = std::make_shared<BoxSeen>();
	const std::shared_ptr<bool> done = std::make_shared<bool>(false);
	QTimer::singleShot(300, list, [seen, done, answer] {
		QMessageBox *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
		if (*done || !box)
			return;
		seen->seen = true;
		seen->text = box->text();
		seen->no_default = box->defaultButton() == box->button(QMessageBox::No);
		if (QAbstractButton *button = box->button(answer))
			button->click();
	});
	QTimer::singleShot(5000, list, [done] {
		if (*done)
			return;
		if (QMessageBox *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
			if (QAbstractButton *no = box->button(QMessageBox::No))
				no->click();
	});
	if (button)
		PressSpace(button);
	else
		Press(list, Qt::Key_Delete);
	*done = true;
	return *seen;
}

// F2 on the current row, the text typed into the editor, Return. False when no editor opened.
bool RenameByKeyboard(QListWidget *list, const QString &text)
{
	Press(list, Qt::Key_F2);
	RunFor(50);
	QLineEdit *editor = list->findChild<QLineEdit *>();
	if (!editor || !editor->isVisible())
		return false;
	editor->setText(text);
	Press(editor, Qt::Key_Return);
	RunFor(150); // the editor is deleted later
	return true;
}

QStringList SavedNames(const QString &path)
{
	QFile file(path);
	QStringList names;
	if (!file.open(QIODevice::ReadOnly))
		return names;
	for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("filters")).toArray())
		names << value.toObject().value(QStringLiteral("name")).toString();
	return names;
}

std::vector<std::string> Names(std::initializer_list<const char *> names)
{
	return std::vector<std::string>(names.begin(), names.end());
}

// The filters on the source in the order applied, for the report.
QString SourceText(const Engine &engine)
{
	QStringList names;
	for (const std::string &name : engine.sourceFilterNamesForCheck())
		names << QString::fromStdString(name);
	return names.join(QStringLiteral(" | "));
}

void RemoveAllFilters(Engine &engine)
{
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
		for (const FilterRow &row : engine.filters(kind))
			engine.removeFilter(row.id);
}

} // namespace

namespace uicheck {

LeaveFiltersClean::~LeaveFiltersClean()
{
	bool closed = false;
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio}) {
		if (FiltersWindow *w = window_.filtersWindow(kind)) {
			w->panel()->showFilter(0, QString()); // the panel lets go of its filter before the filter goes
			w->close();
			closed = true;
		}
	}
	if (closed)
		RunFor(300);
	bool removed = false;
	for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio}) {
		for (const FilterRow &row : engine_.filters(kind)) {
			engine_.removeFilter(row.id);
			removed = true;
		}
	}
	if (removed)
		window_.filtersChangedForCheck();
	if (!window_.settings().filters.crashed.isEmpty()) {
		FilterSettings filters = window_.settings().filters;
		filters.crashed.clear();
		window_.setFilterSettingsForCheck(filters);
	}
	if (closed || removed)
		Line(QStringLiteral("  the section left %1%2%3; closed and removed")
			     .arg(closed ? QStringLiteral("a filter window") : QString(), closed && removed ? QStringLiteral(" and ") : QString(),
				  removed ? QStringLiteral("filters") : QString()));
}

bool IsTabStop(QWidget *widget, QWidget *window)
{
	return (widget->focusPolicy() & Qt::TabFocus) && widget->isVisibleTo(window) && widget->isEnabled() && !widget->focusProxy();
}

QWidget *NextTabStop(QWidget *from)
{
	for (QWidget *w = from->nextInFocusChain(); w && w != from; w = w->nextInFocusChain())
		if (IsTabStop(w, from->window()))
			return w;
	return nullptr;
}

// The stops Tab should go through, from the list to Close: the list, the enabled buttons, Try Again when it shows, the panel's
// note when it shows (instead of the settings), the panel's enabled controls top to bottom, Defaults when enabled, Close.
QList<QWidget *> ExpectedTabStops(FiltersWindow &window)
{
	QList<QWidget *> stops;
	auto add = [&](QWidget *w) {
		if (w && IsTabStop(w, &window))
			stops << w;
	};
	add(window.list());
	for (const char *name : {"addFilter", "removeFilter", "moveFilterUp", "moveFilterDown", "retryFilter"})
		add(window.findChild<QPushButton *>(QLatin1String(name)));
	add(window.panel()->note());
	for (QWidget *control : window.panel()->controls())
		add(control);
	add(window.findChild<QPushButton *>(QStringLiteral("filterDefaults")));
	add(window.findChild<QPushButton *>(QStringLiteral("closeFilters")));
	return stops;
}

bool TabOrderIs(const QList<QWidget *> &stops, QString *where)
{
	for (int i = 0; i + 1 < stops.size(); ++i) {
		QWidget *next = NextTabStop(stops[i]);
		if (next != stops[i + 1]) {
			*where = QStringLiteral("after %1 (%2) comes %3")
					 .arg(stops[i]->objectName(), stops[i]->accessibleName(),
					      next ? QStringLiteral("%1 (%2)").arg(next->objectName(), next->accessibleName()) : QStringLiteral("nothing"));
			return false;
		}
	}
	return true;
}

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
			// Disconnected at the end of this block (bug sweep 5's D15): the connection lives as long as the panel, and `changes`
			// only as long as the block.
			const QMetaObject::Connection counting =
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
			QObject::disconnect(counting);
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
		const QMetaObject::Connection counting =
			QObject::connect(&panel, &FilterPanel::settingsChanged, [&changes] { ++changes; }); // disconnected below (D15)
		if (doomed_gamma)
			doomed_gamma->setValue(2.0);
		RunFor(100);
		Check(doomed_gamma && changes == 0 && engine.filterSettingsJsonForCheck(doomed).find("gamma") == std::string::npos &&
			      !panel.takeSettings("{\"gamma\":2.0}"),
		      "an edit in the panel after its filter was removed breaks nothing and reaches no filter");
		QObject::disconnect(counting);
	}
	panel.showFilter(0, QStringLiteral("No filter is selected."));
	RunFor(100);
	Check(panel.note()->isVisibleTo(&panel) && panel.note()->text() == QStringLiteral("No filter is selected.") &&
		      panel.controls().isEmpty() && !panel.view(),
	      "without a filter the panel shows its note and no control");
	engine.removeFilter(id);
}

void CheckFilters(Engine &engine, MainWindow &window, bool test_plugins, const QString &folder)
{
	Line(QStringLiteral("filter windows:"));
	const LeaveFiltersClean leave_clean(engine, window); // an early return leaves no window, filter or held-back entry
	// 0. The program's own filters on the source, before any of the user's: the frame tap, and the sync beep when the source has
	// sound (the frame tap attaches it exactly then). The Audio section has left the test pattern with its silent sound.
	const std::vector<std::string> own = engine.sourceFilterNamesForCheck();
	const bool has_sound = own == Names({"YAVCU frame tap", "YAVCU sync beep"});
	Line(QStringLiteral("  on the source at the start: %1 (the source %2 sound)")
		     .arg(SourceText(engine), has_sound ? QStringLiteral("has") : QStringLiteral("has no")));
	Check(engine.filters(FilterKind::Video).empty() && engine.filters(FilterKind::Audio).empty() &&
		      (has_sound || own == Names({"YAVCU frame tap"})),
	      "at the start no filter of the user's is set and only the program's own are on the source");
	// 1. The entries: last in Video and in Audio but for Filters Enabled (2026-11-20, CheckFilterToggles) after each, with an
	// access key no other entry of the menu has.
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *audio = window.findChild<QMenu *>(QStringLiteral("audioMenu"));
	QAction *video_entry = window.findChild<QAction *>(QStringLiteral("videoFilters"));
	QAction *audio_entry = window.findChild<QAction *>(QStringLiteral("audioFilters"));
	// Each condition is worked out before its line's text, which shows the keys it found (the order in which a call's arguments
	// are evaluated is not fixed).
	QStringList video_keys, audio_keys;
	auto last_but_toggle = [](const QStringList &texts) {
		return texts.size() >= 2 && texts[texts.size() - 2] == QStringLiteral("&Filters...") &&
		       texts.last() == QStringLiteral("Filters &Enabled");
	};
	const bool video_last = video && video_entry && last_but_toggle(EntryTexts(*video)) && video->actions().contains(video_entry) &&
				UniqueKeys(EntryTexts(*video), &video_keys);
	Check(video_last, QStringLiteral("Video > Filters... (videoFilters) is the Video menu's last entry but Filters Enabled after it, "
					 "with its own access key (%1)")
				  .arg(video_keys.join(QStringLiteral(", "))));
	const bool audio_last = audio && audio_entry && last_but_toggle(EntryTexts(*audio)) && audio->actions().contains(audio_entry) &&
				UniqueKeys(EntryTexts(*audio), &audio_keys);
	Check(audio_last, QStringLiteral("Audio > Filters... (audioFilters) is the Audio menu's last entry but Filters Enabled after it, "
					 "with its own access key (%1)")
				  .arg(audio_keys.join(QStringLiteral(", "))));
	if (!video_entry || !audio_entry)
		return;

	// 2. Opening, once per kind.
	video_entry->trigger();
	RunFor(400);
	FiltersWindow *fw = window.filtersWindow(FilterKind::Video);
	Check(fw && fw->isVisible() && fw->windowTitle() == QStringLiteral("Video Filters - Yet Another Video Capture Utility"),
	      "Video > Filters... opens the window \"Video Filters - Yet Another Video Capture Utility\"");
	if (!fw)
		return;
	video_entry->trigger();
	RunFor(200);
	Check(window.filtersWindow(FilterKind::Video) == fw && window.findChildren<FiltersWindow *>().size() == 1,
	      "opening it again raises the same window");

	// 3. Its controls.
	QListWidget *list = fw->list();
	QPushButton *add = fw->findChild<QPushButton *>(QStringLiteral("addFilter"));
	QPushButton *remove = fw->findChild<QPushButton *>(QStringLiteral("removeFilter"));
	QPushButton *up = fw->findChild<QPushButton *>(QStringLiteral("moveFilterUp"));
	QPushButton *down = fw->findChild<QPushButton *>(QStringLiteral("moveFilterDown"));
	QPushButton *retry = fw->findChild<QPushButton *>(QStringLiteral("retryFilter"));
	QPushButton *defaults = fw->findChild<QPushButton *>(QStringLiteral("filterDefaults"));
	QPushButton *close = fw->findChild<QPushButton *>(QStringLiteral("closeFilters"));
	QLabel *list_label = nullptr;
	for (QLabel *label : fw->findChildren<QLabel *>())
		if (label->buddy() == list)
			list_label = label;
	const bool all = list && add && remove && up && down && retry && defaults && close && list_label;
	Check(all, "the window has its list, its label, Add, Remove, Move Up, Move Down, Try Again, Defaults and Close");
	if (!all)
		return;
	QStringList window_keys;
	const bool texts_right =
		list_label->text() == QStringLiteral("&Filters:") && add->text() == QStringLiteral("&Add") &&
		remove->text() == QStringLiteral("&Remove") && up->text() == QStringLiteral("Move &Up") &&
		down->text() == QStringLiteral("Move Do&wn") && retry->text() == QStringLiteral("Try A&gain") &&
		defaults->text() == QStringLiteral("&Defaults") && close->text() == QStringLiteral("Close") &&
		UniqueKeys({list_label->text(), add->text(), remove->text(), up->text(), down->text(), retry->text(), defaults->text()},
			   &window_keys);
	Check(texts_right, QStringLiteral("the window's texts and their access keys (%1)").arg(window_keys.join(QStringLiteral(", "))));
	Check(list->objectName() == QStringLiteral("filterList") && list->accessibleName() == QStringLiteral("Video filters") &&
		      list->count() == 0 && retry->isHidden() && fw->focusWidget() == list,
	      "the list (filterList, \"Video filters\") is empty, Try Again is hidden, the focus starts in the list");

	// 4. The Add menu.
	const QStringList types = EntryTexts(*fw->addMenu());
	Line(QStringLiteral("  Add menu: %1").arg(types.join(QStringLiteral(" | "))));
	QStringList sorted = types;
	std::sort(sorted.begin(), sorted.end(),
		  [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
	const bool none_hidden = !types.contains(QStringLiteral("YAVCU frame tap")) && !types.contains(QStringLiteral("YAVCU sync beep")) &&
				 !types.contains(QStringLiteral("YAVCU filter timer"));
	Check(types == sorted && types.contains(QStringLiteral("Color Correction")) && types.contains(QStringLiteral("Sharpen")) &&
		      none_hidden && !types.contains(QStringLiteral("Noise Suppression")) &&
		      (!test_plugins || types.contains(QStringLiteral("YAVCU test filter"))),
	      "the Add menu lists the video filter types sorted by name (the test plugin's included), not the program's own");
	QAction *add_color = fw->findChild<QAction *>(QStringLiteral("addFilterType_color_filter_v2"));
	Check(add_color != nullptr, "Color Correction's entry is addFilterType_color_filter_v2");
	if (!add_color)
		return;

	// 5. Add: a new filter is named after its type, " 2" when that is taken, and selected, with the focus in the list.
	add->setFocus();
	const bool add_focused = fw->focusWidget() == add;
	add_color->trigger();
	RunFor(400);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Color Correction")}) && list->currentRow() == 0 &&
		      list->item(0)->checkState() == Qt::Checked,
	      "Add > Color Correction adds a ticked row \"Color Correction\" and selects it");
	Check(add_focused && fw->focusWidget() == list, "after Add the keyboard focus is in the list, on the new row");
	add_color->trigger();
	RunFor(400);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Color Correction"), QStringLiteral("Color Correction 2")}) &&
		      list->currentRow() == 1,
	      "a second one is named \"Color Correction 2\" and selected");
	// A third filter: the test plugin's when the check has it, else Sharpen.
	const QString third_type = test_plugins ? QStringLiteral("yavcu_test_filter") : QStringLiteral("sharpness_filter_v2");
	const QString third_name = test_plugins ? QStringLiteral("YAVCU test filter") : QStringLiteral("Sharpen");
	QAction *add_third = fw->findChild<QAction *>(QStringLiteral("addFilterType_") + third_type);
	if (add_third)
		add_third->trigger();
	RunFor(400);
	Check(add_third && list->count() == 3 && list->item(2)->text() == third_name,
	      QStringLiteral("%1 is added from the Add menu").arg(third_name));

	// 6. The panel of the selected filter: its controls named, the tab order.
	list->setCurrentRow(1);
	RunFor(500);
	QDoubleSpinBox *gamma = GammaSpin(*fw);
	bool all_named = !fw->panel()->controls().isEmpty();
	for (QWidget *control : fw->panel()->controls())
		all_named = all_named && !control->accessibleName().isEmpty();
	Check(gamma && all_named, "the selected filter's panel shows its controls, each with an accessible name");
	QString where;
	const bool tab_order_right = TabOrderIs(ExpectedTabStops(*fw), &where); // worked out first: the text below shows `where`
	Check(tab_order_right,
	      QStringLiteral("Tab goes from the list through the buttons, the panel top to bottom, Defaults and Close%1")
		      .arg(where.isEmpty() ? QString() : QStringLiteral(": ") + where));
	if (!gamma)
		return;

	// 7. A value changes the picture at once, in the main window and in the preview.
	uint8_t plain[3] = {}, graded[3] = {}, preview_graded[3] = {}, untick[3] = {};
	const bool read_plain = MainPixel(window, plain);
	gamma->setValue(1.0);
	RunFor(400);
	const bool read_graded = MainPixel(window, graded);
	window.setPreviewOpen(true);
	RunFor(1500);
	PreviewWindow *preview = window.previewWindow();
	const bool read_preview = preview && PreviewPixel(*preview, preview_graded);
	QMenu *preview_video = preview ? preview->findChild<QMenu *>(QStringLiteral("videoMenu")) : nullptr;
	Check(preview_video && !EntryTexts(*preview_video).contains(QStringLiteral("&Filters...")),
	      "the preview's Video menu has no Filters... entry (there is one filter chain, on the capture)");
	window.setPreviewOpen(false);
	RunFor(300);
	Line(QStringLiteral("  pixel (8,8): %1 without, %2 with Gamma 1.0, %3 in the preview")
		     .arg(Bgr(plain), Bgr(graded), Bgr(preview_graded)));
	Check(read_plain && read_graded && Differs(plain, graded, 8), "Gamma 1.0 in the panel changes the main window's picture at once");
	// The same filtered colour as the main window's (bug sweep 5's D8: any other colour, a black picture or the filter applied
	// twice, differed from the unfiltered one too); both read the pattern's flat background.
	Check(read_preview && read_graded && Differs(plain, preview_graded, 8) && !Differs(graded, preview_graded, 8),
	      "the preview shows the filtered picture too, the main window's colour");

	// 8. Space toggles the current row's tick: off restores the picture.
	Press(list, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
	RunFor(400);
	const bool read_untick = MainPixel(window, untick);
	const FilterRow unticked = RowAt(engine, FilterKind::Video, 1);
	Check(list->count() > 1 && list->item(1)->checkState() == Qt::Unchecked && unticked.id != 0 && !unticked.enabled && read_untick &&
		      !Differs(plain, untick, 3),
	      "Space unticks the row: the filter is off and the picture is as without it");
	Press(list, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
	RunFor(200);
	const FilterRow reticked = RowAt(engine, FilterKind::Video, 1);
	Check(list->count() > 1 && list->item(1)->checkState() == Qt::Checked && reticked.id != 0 && reticked.enabled,
	      "Space ticks it again");

	// 9. F2 renames; a name in use is refused with a message.
	const bool renamed = RenameByKeyboard(list, QStringLiteral("Gamma Up"));
	Check(renamed && list->count() > 1 && list->item(1)->text() == QStringLiteral("Gamma Up") &&
		      RowAt(engine, FilterKind::Video, 1).name == "Gamma Up",
	      "F2, a new name and Return rename the filter");
	const int notices_from = (int)window.noticesForCheck().size();
	Check(RenameByKeyboard(list, QStringLiteral("Color Correction")) && list->item(1)->text() == QStringLiteral("Gamma Up") &&
		      NoticesWith(window, notices_from, QStringLiteral("A filter named Color Correction is already in the list.")) == 1,
	      "a name another filter has is refused, with the message");

	// 10. Moves: Ctrl+Up and Move Down; the program's own filters stay first on the source.
	std::vector<std::string> tail = {third_name.toStdString()}; // the third filter, last on the source until it is removed
	auto on_source = [&](std::initializer_list<const char *> head) {
		std::vector<std::string> expected = own;
		const std::vector<std::string> users = Names(head);
		expected.insert(expected.end(), users.begin(), users.end());
		expected.insert(expected.end(), tail.begin(), tail.end());
		return engine.sourceFilterNamesForCheck() == expected;
	};
	Press(list, Qt::Key_Up, Qt::ControlModifier);
	RunFor(200);
	Line(QStringLiteral("  on the source after Ctrl+Up: %1").arg(SourceText(engine)));
	Check(list->currentRow() == 0 && list->item(0)->text() == QStringLiteral("Gamma Up") &&
		      on_source({"Gamma Up", "Color Correction"}),
	      "Ctrl+Up moves Gamma Up first, after the program's own filters on the source");
	Press(list, Qt::Key_Up, Qt::ControlModifier);
	RunFor(100);
	Check(list->currentRow() == 0 && on_source({"Gamma Up", "Color Correction"}), "Ctrl+Up on the first row changes nothing");
	down->click();
	RunFor(200);
	Check(list->currentRow() == 1 && list->item(1)->text() == QStringLiteral("Gamma Up") &&
		      on_source({"Color Correction", "Gamma Up"}),
	      "Move Down moves it back");

	// 11. Defaults: the filter's own values go.
	defaults->click();
	RunFor(500);
	gamma = GammaSpin(*fw);
	const FilterRow defaulted = RowAt(engine, FilterKind::Video, 1);
	Check(gamma && gamma->value() == 0.0 && defaulted.id != 0 &&
		      Compact(engine.filterSettingsJsonForCheck(defaulted.id)).find("gamma") == std::string::npos,
	      "Defaults puts Gamma back to 0");

	// 11a. A button that goes grey while it has the keyboard focus hands the focus to the list (Qt would move it on to the next tab
	// stop, once into the panel). The window is a check's, never active, so the focus is put on the button with setFocus(), which the
	// window keeps as its focus widget (focusWidget()); Space is a real key event on the button (its release clicks it).
	// Move Down: the row Gamma Up goes down to the last place, where Move Down goes grey.
	list->setCurrentRow(1);
	RunFor(200);
	down->setFocus();
	const bool down_focused = fw->focusWidget() == down;
	for (int i = 0; i < 5 && list->currentRow() + 1 < list->count(); ++i) {
		PressSpace(down);
		RunFor(150);
	}
	Check(down_focused && list->currentRow() == list->count() - 1 && !down->isEnabled() && fw->focusWidget() == list,
	      "Space on Move Down until the last row: Move Down goes grey and the focus is in the list, not in the panel");
	// Move Up: the same row up to the first place, where Move Up goes grey.
	up->setFocus();
	const bool up_focused = fw->focusWidget() == up;
	for (int i = 0; i < 5 && list->currentRow() > 0; ++i) {
		PressSpace(up);
		RunFor(150);
	}
	Check(up_focused && list->currentRow() == 0 && !up->isEnabled() && fw->focusWidget() == list,
	      "Space on Move Up until the first row: Move Up goes grey and the focus is in the list, not on Move Down");
	// The list is as it was (Gamma Up second) for the rest of the section.
	Press(list, Qt::Key_Down, Qt::ControlModifier);
	RunFor(200);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Color Correction"), QStringLiteral("Gamma Up"), third_name}) &&
		      list->currentRow() == 1 && on_source({"Color Correction", "Gamma Up"}),
	      "after those moves the filters are in the order they had, on the list and on the source");

	// 12. Remove with its box: No keeps the filter; Yes removes it and selects the row above.
	const int last = list->count() - 1; // the third filter
	list->setCurrentRow(last);
	RunFor(200);
	const QString last_name = list->item(last)->text();
	const BoxSeen no = AnswerRemoveBox(list, QMessageBox::No);
	Check(no.seen && no.no_default && no.text == QStringLiteral("Remove the filter %1?").arg(last_name) && list->count() == last + 1,
	      QStringLiteral("Delete asks \"Remove the filter %1?\" with No as the default; No keeps it").arg(last_name));
	const BoxSeen yes = AnswerRemoveBox(list, QMessageBox::Yes);
	Check(yes.seen && list->count() == last && list->currentRow() == last - 1,
	      "Yes removes it and the row above becomes current");
	tail.clear();

	// 13. filters.json: written about half a second after the last change.
	RunFor(900);
	const QString file = QDir(folder).filePath(QStringLiteral("filters.json"));
	Check(SavedNames(file) == QStringList({QStringLiteral("Color Correction"), QStringLiteral("Gamma Up")}),
	      QStringLiteral("filters.json holds the list (%1)").arg(SavedNames(file).join(QStringLiteral(", "))));

	// 14. Escape closes the window; its place is kept; it opens again with the same list.
	Press(list, Qt::Key_Escape);
	RunFor(300);
	Check(!window.filtersWindow(FilterKind::Video) && !window.settings().filters.video_window_geometry.isEmpty(),
	      "Escape closes the window and its geometry is kept ([filters] video_window_geometry)");
	video_entry->trigger();
	RunFor(400);
	fw = window.filtersWindow(FilterKind::Video);
	Check(fw && ItemTexts(*fw->list()) == QStringList({QStringLiteral("Color Correction"), QStringLiteral("Gamma Up")}),
	      "opened again it lists the same filters");
	if (fw)
		fw->findChild<QPushButton *>(QStringLiteral("closeFilters"))->click();
	RunFor(300);

	// 15. The audio window: its own types; an audio filter is attached after the video filters on a source with sound, and on one
	// without sound it is listed but not attached.
	audio_entry->trigger();
	RunFor(400);
	FiltersWindow *aw = window.filtersWindow(FilterKind::Audio);
	const QStringList audio_types = aw ? EntryTexts(*aw->addMenu()) : QStringList();
	Line(QStringLiteral("  audio Add menu: %1").arg(audio_types.join(QStringLiteral(" | "))));
	Check(aw && aw->windowTitle() == QStringLiteral("Audio Filters - Yet Another Video Capture Utility") &&
		      aw->list()->accessibleName() == QStringLiteral("Audio filters") &&
		      audio_types.contains(QStringLiteral("Noise Suppression")) && !audio_types.contains(QStringLiteral("Color Correction")),
	      "Audio > Filters... opens \"Audio Filters - ...\" with the audio filter types");
	QAction *add_noise = aw ? aw->findChild<QAction *>(QStringLiteral("addFilterType_noise_suppress_filter_v2")) : nullptr;
	if (add_noise)
		add_noise->trigger();
	RunFor(400);
	Line(QStringLiteral("  on the source with Noise Suppression: %1").arg(SourceText(engine)));
	if (has_sound)
		Check(aw && ItemTexts(*aw->list()) == QStringList({QStringLiteral("Noise Suppression")}) &&
			      on_source({"Color Correction", "Gamma Up", "Noise Suppression"}),
		      "Noise Suppression is added to the audio list; on this source with sound it follows the video filters");
	else
		Check(aw && ItemTexts(*aw->list()) == QStringList({QStringLiteral("Noise Suppression")}) &&
			      on_source({"Color Correction", "Gamma Up"}),
		      "Noise Suppression is added to the audio list; on a source without sound it is not attached");
	if (aw)
		Press(aw->list(), Qt::Key_Escape);
	RunFor(300);

	// 16. Rows that are not set up: a type that is not registered, and a filter held back by [filters] crashed.
	RemoveAllFilters(engine);
	const QString made = QDir(folder).filePath(QStringLiteral("filters-held.json"));
	{
		QFile out(made);
		const bool written = out.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
				     out.write(R"({"filters": [
        {"id": "yavcu_no_such_filter", "versioned_id": "yavcu_no_such_filter", "name": "Gone", "enabled": true,
         "settings": {}, "private_settings": {"yavcu_kind": "video"}},
        {"id": "sharpness_filter", "versioned_id": "sharpness_filter_v2", "name": "Held Sharpen", "enabled": true,
         "settings": {}, "private_settings": {"yavcu_kind": "video"}}]}
)") > 0;
		Check(written, "a filters file with an unknown type and a held-back Sharpen is written");
	}
	FilterSettings held_settings = window.settings().filters;
	held_settings.crashed = QStringList({QStringLiteral("video:Held Sharpen")});
	window.setFilterSettingsForCheck(held_settings);
	FilterSetup setup;
	setup.file_path = made.toStdString();
	setup.crashed = {"video:Held Sharpen"};
	bool kept = false;
	engine.loadFilters(setup, &kept);
	video_entry->trigger();
	RunFor(500);
	fw = window.filtersWindow(FilterKind::Video);
	if (!fw)
		return;
	list = fw->list();
	retry = fw->findChild<QPushButton *>(QStringLiteral("retryFilter"));
	defaults = fw->findChild<QPushButton *>(QStringLiteral("filterDefaults"));
	const QColor grey = fw->palette().color(QPalette::Disabled, QPalette::Text);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Gone (not available)"),
					      QStringLiteral("Held Sharpen (closed the program while starting)")}) &&
		      list->item(0)->foreground().color() == grey && list->item(1)->foreground().color() == grey &&
		      !list->item(0)->data(Qt::CheckStateRole).isValid() && !list->item(1)->data(Qt::CheckStateRole).isValid(),
	      "a filter of an unknown type and a held-back filter are greyed rows without a tick, named as the spec says");
	list->setCurrentRow(0);
	RunFor(300);
	Check(fw->panel()->note()->isVisibleTo(fw) && fw->panel()->controls().isEmpty() && !defaults->isEnabled() && retry->isHidden(),
	      "the row not available has no settings panel, Defaults is off, Try Again is hidden");
	QLabel *note = fw->panel()->note();
	QString note_where;
	const bool note_order = TabOrderIs(ExpectedTabStops(*fw), &note_where);
	Check(note_order && NextTabStop(fw->findChild<QPushButton *>(QStringLiteral("moveFilterDown"))) == note &&
		      note->objectName() == QStringLiteral("filterPanelNote") && note->text().startsWith(QStringLiteral("This filter's plugin is not loaded")) &&
		      (note->textInteractionFlags() & Qt::TextSelectableByKeyboard),
	      QStringLiteral("on the row not available Tab goes from Move Down to the panel's note (\"This filter's plugin is not loaded ...\"), "
			     "selectable by keyboard, and on to Close%1")
		      .arg(note_where.isEmpty() ? QString() : QStringLiteral(": ") + note_where));
	Press(list, Qt::Key_F2);
	RunFor(100);
	Check(!list->findChild<QLineEdit *>(), "F2 does not rename a greyed row");
	Press(list, Qt::Key_Down, Qt::ControlModifier);
	RunFor(200);
	Check(list->currentRow() == 1 && list->item(1)->text() == QStringLiteral("Gone (not available)"), "a greyed row can be moved");
	list->setCurrentRow(0);
	RunFor(300);
	Check(!retry->isHidden() && NextTabStop(fw->findChild<QPushButton *>(QStringLiteral("moveFilterDown"))) == retry,
	      "on the held-back row Try Again shows, after Move Down in the tab order");
	Check(NextTabStop(retry) == note && note->text().startsWith(QStringLiteral("This filter closed the program while it was being set up")),
	      "and after Try Again Tab goes to the panel's note (\"This filter closed the program while it was being set up ...\")");
	retry->click();
	RunFor(500);
	Check(list->item(0)->text() == QStringLiteral("Held Sharpen") && list->item(0)->checkState() == Qt::Checked &&
		      window.settings().filters.crashed.isEmpty() && retry->isHidden(),
	      "Try Again sets the held-back filter up and takes it off [filters] crashed");
	list->setCurrentRow(1);
	RunFor(200);
	AnswerRemoveBox(list, QMessageBox::Yes);
	Check(ItemTexts(*list) == QStringList({QStringLiteral("Held Sharpen")}), "a greyed row can be removed");
	// Remove of the only row by Space on the button: Remove goes grey, and the focus is in the list (Qt would have put it on Close).
	QPushButton *remove_button = fw->findChild<QPushButton *>(QStringLiteral("removeFilter"));
	if (remove_button) {
		list->setCurrentRow(0);
		RunFor(200);
		remove_button->setFocus();
		const bool remove_focused = fw->focusWidget() == remove_button;
		const BoxSeen by_button = AnswerRemoveBox(list, QMessageBox::Yes, remove_button);
		RunFor(200);
		Check(remove_focused && by_button.seen && list->count() == 0 && !remove_button->isEnabled() && fw->focusWidget() == list,
		      "Space on Remove with the only row, the box answered Yes: the list is empty, Remove is grey and the focus is in the list");
	}
	fw->findChild<QPushButton *>(QStringLiteral("closeFilters"))->click();
	RunFor(300);

	// 17. The notices: each recorded once.
	const int from = (int)window.noticesForCheck().size();
	FilterMarker marker;
	marker.kind = FilterKind::Video;
	marker.name = "Crash Test";
	marker.type_id = "yavcu_test_crash_filter";
	marker.step = FilterStep::SetUp;
	window.noteFilterCrash(marker, QStringLiteral("YAVCU test crash filter"));
	marker.step = FilterStep::Add;
	window.noteFilterCrash(marker, QStringLiteral("YAVCU test crash filter"));
	marker.step = FilterStep::Change;
	window.noteFilterCrash(marker, QStringLiteral("YAVCU test crash filter"));
	window.noteFilterFileUnreadable(true);
	RunFor(100);
	Check(NoticesWith(window, from, QStringLiteral("closed the program while it was being set up, so it is not used")) == 1 &&
		      NoticesWith(window, from, QStringLiteral("The filter type YAVCU test crash filter closed the program while it was added.")) == 1 &&
		      NoticesWith(window, from, QStringLiteral("closed the program when its settings were changed")) == 1 &&
		      NoticesWith(window, from, QStringLiteral("filters.json could not be read")) == 1,
	      "each filter notice is recorded once");

	RemoveAllFilters(engine);
	Line(QStringLiteral("  on the source at the end: %1").arg(SourceText(engine)));
	Check(engine.filters(FilterKind::Video).empty() && engine.filters(FilterKind::Audio).empty() &&
		      engine.sourceFilterNamesForCheck() == own && !window.filtersWindow(FilterKind::Video) &&
		      !window.filtersWindow(FilterKind::Audio),
	      "the section leaves no filter and no filter window");
}

void CheckFilterToggles(Engine &engine, MainWindow &window)
{
	Line(QStringLiteral("filter toggles (F7, F8):"));
	const LeaveFiltersClean leave_clean(engine, window); // an early return leaves no window or filter
	const std::vector<std::string> own = engine.sourceFilterNamesForCheck();
	struct Kind {
		FilterKind kind;
		const char *menu;
		const char *window_entry;
		const char *toggle;
		Qt::Key key;
		const char *name;  // "video" or "audio"
		const char *title; // "Video" or "Audio"
	};
	const Kind kinds[2] = {{FilterKind::Video, "videoMenu", "videoFilters", "videoFiltersEnabled", Qt::Key_F7, "video", "Video"},
			       {FilterKind::Audio, "audioMenu", "audioFilters", "audioFiltersEnabled", Qt::Key_F8, "audio", "Audio"}};
	QAction *toggles[2] = {window.findChild<QAction *>(QLatin1String(kinds[0].toggle)),
			       window.findChild<QAction *>(QLatin1String(kinds[1].toggle))};
	for (const Kind &k : kinds) {
		QMenu *menu = window.findChild<QMenu *>(QLatin1String(k.menu));
		QAction *entry = window.findChild<QAction *>(QLatin1String(k.window_entry));
		QAction *toggle = window.findChild<QAction *>(QLatin1String(k.toggle));
		const QList<QAction *> actions = menu ? menu->actions() : QList<QAction *>();
		const qsizetype at = entry ? actions.indexOf(entry) : -1;
		QStringList keys;
		const bool unique = menu && UniqueKeys(EntryTexts(*menu), &keys);
		const bool right = toggle && at >= 0 && at + 1 < actions.size() && actions[at + 1] == toggle &&
				   toggle->text() == QStringLiteral("Filters &Enabled") && AccessKey(toggle->text()) == QStringLiteral("e") &&
				   toggle->isCheckable() && toggle->isChecked() && toggle->shortcut() == QKeySequence(k.key) &&
				   !toggle->autoRepeat() && window.actions().contains(toggle) && engine.filtersOn(k.kind) && unique;
		Check(right, QStringLiteral("%1 > Filters Enabled (%2) comes right after Filters..., a ticked tick entry with the access key E "
					    "and the key %3, added to the window too (%4)")
				     .arg(QLatin1String(k.title), QLatin1String(k.toggle), QKeySequence(k.key).toString(),
					  keys.join(QStringLiteral(", "))));
	}
	if (!toggles[0] || !toggles[1])
		return;

	for (int i = 0; i < 2; ++i) {
		const Kind &k = kinds[i];
		QAction *toggle = toggles[i];
		QAction *entry = window.findChild<QAction *>(QLatin1String(k.window_entry));
		if (!entry)
			return;
		entry->trigger();
		RunFor(400);
		FiltersWindow *fw = window.filtersWindow(k.kind);
		if (!fw)
			return;
		QLabel *note = fw->offNote();
		QListWidget *list = fw->list();
		Check(note && note->objectName() == QStringLiteral("filtersOffNote") && !note->isVisibleTo(fw) &&
			      fw->actions().contains(toggles[0]) && fw->actions().contains(toggles[1]),
		      QStringLiteral("the %1 filter window has no line while its filters are on, and both Filters Enabled entries (so F7 and F8 "
				     "work there too)")
			      .arg(QLatin1String(k.name)));
		if (!note)
			return;
		// A filter of the kind, so the source shows the toggle.
		const uint64_t id = k.kind == FilterKind::Video ? engine.addFilter(k.kind, "color_filter_v2")
								: engine.addFilter(k.kind, "noise_suppress_filter_v2");
		fw->refresh(id);
		RunFor(200);
		const std::vector<std::string> with_filter = engine.sourceFilterNamesForCheck();
		// The toggled list must hold the new filter, or the off and on lines below would pass with nothing toggled: always for
		// video, for audio when the source has sound (the program's own filters include the sync beep; Noise Suppression is not
		// attached to a source without sound).
		const bool own_has_beep = std::find(own.begin(), own.end(), std::string("YAVCU sync beep")) != own.end();
		if (k.kind == FilterKind::Video || own_has_beep)
			Check(with_filter.size() == own.size() + 1,
			      QStringLiteral("the %1 filter just added is on the source before it is toggled (%2 names, the program's own %3)")
				      .arg(QLatin1String(k.name))
				      .arg(with_filter.size())
				      .arg(own.size()));
		else
			Line(QStringLiteral("  the source has no sound, so no audio filter is on it to toggle (the audio half has nothing to "
					    "take off)"));

		// Off.
		window.clearMessagesForCheck();
		toggle->trigger();
		RunFor(200);
		const QString off_message = QStringLiteral("%1 filters off").arg(QLatin1String(k.title));
		const QString note_text = QStringLiteral("All %1 filters are off (%2 or %3 > Filters Enabled turns them on).")
						  .arg(QLatin1String(k.name), QKeySequence(k.key).toString(), QLatin1String(k.title));
		Line(QStringLiteral("  %1 off: messages %2; the line \"%3\"; on the source %4")
			     .arg(QLatin1String(k.name), window.messagesForCheck().join(QStringLiteral(" | ")), note->text(), SourceText(engine)));
		Check(!toggle->isChecked() && !engine.filtersOn(k.kind) && window.messagesForCheck() == QStringList({off_message}) &&
			      engine.sourceFilterNamesForCheck() == own,
		      QStringLiteral("unticking %1 > Filters Enabled says \"%2\" and takes the %3 filter off the source")
			      .arg(QLatin1String(k.title), off_message, QLatin1String(k.name)));
		const std::vector<FilterRow> rows_off = engine.filters(k.kind);
		Check(note->isVisibleTo(fw) && note->text() == note_text && (note->textInteractionFlags() & Qt::TextSelectableByKeyboard) &&
			      IsTabStop(note, fw) && NextTabStop(note) == list && rows_off.size() == 1 && rows_off[0].enabled &&
			      list->count() == 1 && list->item(0)->checkState() == Qt::Checked,
		      QStringLiteral("the window shows \"%1\", a tab stop selectable by keyboard just before the list; the row keeps its tick")
			      .arg(note_text));
		// Without a key the line leaves out "F7 or " (the line follows a key change at once).
		ScreenshotKeys keys = window.screenshotKeys();
		const ScreenshotKeys keys_before = keys;
		(k.kind == FilterKind::Video ? keys.video_filters : keys.audio_filters).clear();
		window.applyScreenshotKeysForCheck(keys);
		const QString keyless = note->text();
		window.applyScreenshotKeysForCheck(keys_before);
		Check(keyless == QStringLiteral("All %1 filters are off (%2 > Filters Enabled turns them on).")
					 .arg(QLatin1String(k.name), QLatin1String(k.title)) &&
			      note->text() == note_text,
		      QStringLiteral("with no key the line reads \"%1\"; with the key back it names it again").arg(keyless));

		// On again, with the keyboard focus on the line: the list takes it.
		note->setFocus();
		const bool note_focused = fw->focusWidget() == note;
		window.clearMessagesForCheck();
		toggle->trigger();
		RunFor(200);
		const QString on_message = QStringLiteral("%1 filters on").arg(QLatin1String(k.title));
		Line(QStringLiteral("  %1 on: messages %2; on the source %3")
			     .arg(QLatin1String(k.name), window.messagesForCheck().join(QStringLiteral(" | ")), SourceText(engine)));
		Check(toggle->isChecked() && engine.filtersOn(k.kind) && window.messagesForCheck() == QStringList({on_message}) &&
			      engine.sourceFilterNamesForCheck() == with_filter,
		      QStringLiteral("ticking it again says \"%1\" and puts the filter back on the source as it was").arg(on_message));
		Check(!note->isVisibleTo(fw) && note_focused && fw->focusWidget() == list,
		      "the line goes, and the keyboard focus it had is in the list");
		// The window (and its panel, which shows the filter) closes before the filter goes.
		Press(list, Qt::Key_Escape);
		RunFor(300);
		engine.removeFilter(id);
	}
	Check(engine.filtersOn(FilterKind::Video) && engine.filtersOn(FilterKind::Audio) && toggles[0]->isChecked() &&
		      toggles[1]->isChecked() && engine.sourceFilterNamesForCheck() == own && !window.filtersWindow(FilterKind::Video) &&
		      !window.filtersWindow(FilterKind::Audio),
	      "the section leaves both kinds on, no filter and no filter window");
}

} // namespace uicheck
