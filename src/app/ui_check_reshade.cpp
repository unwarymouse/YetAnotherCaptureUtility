// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's ReShade section (plan 24): the filter type "ReShade effect" in Video > Filters..., on the program's own test
// shaders (tests/reshade, copied into the check's own folder), by the keyboard's rules: names, the tab order, the Status.
#include <QAbstractSlider>
#include <QAction>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGroupBox>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTextCursor>
#include <algorithm>
#include <functional>
#include <string>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_filter_helpers.h"
#include "app/ui_check_sections.h"
#include "core/filter_rules.h"
#include "engine/engine.h"
#include "reshade/reshade_filter.h"
#include "ui/filter_panel.h"
#include "ui/filters_window.h"
#include "ui/main_window.h"

using check::Check;
using check::Line;
using check::RunFor;
using namespace yavcu;

namespace {

// A filter's settings without spaces, as CheckFilterPanel compacts them.
std::string Compact(std::string json)
{
	std::string out;
	for (const char c : json)
		if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
			out += c;
	return out;
}

// Runs the event loop until `done` holds or `timeout_ms` passed; whether it held.
bool WaitUntil(const std::function<bool()> &done, int timeout_ms)
{
	QElapsedTimer clock;
	clock.start();
	while (!done()) {
		if (clock.elapsed() >= timeout_ms)
			return false;
		RunFor(50);
	}
	return true;
}

// The test shaders (tests/reshade, also its subfolders) into <root>\Shaders and the tint texture the test effects read into
// <root>\Textures, as the engine check writes them.
bool WriteTestShaders(const QString &root)
{
	const QDir from(QStringLiteral(YAVCU_RESHADE_TESTS));
	const QDir shaders(QDir(root).filePath(QStringLiteral("Shaders")));
	if (!from.exists() || !QDir().mkpath(shaders.path()))
		return false;
	int files = 0;
	bool all = true;
	QDirIterator it(from.path(), QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		const QString file = it.next();
		const QString target = shaders.filePath(from.relativeFilePath(file));
		all = all && QDir().mkpath(QFileInfo(target).path());
		QFile::remove(target);
		all = all && QFile::copy(file, target);
		++files;
	}
	const QString textures = QDir(root).filePath(QStringLiteral("Textures"));
	if (!QDir().mkpath(textures))
		return false;
	QImage image(4, 4, QImage::Format_RGBA8888);
	image.fill(QColor(0, 128, 255, 255));
	return all && files > 0 && image.save(QDir(textures).filePath(QStringLiteral("yavcu_check_tint.png")), "PNG");
}

QStringList ItemTexts(const QListWidget &list)
{
	QStringList texts;
	for (int i = 0; i < list.count(); ++i)
		texts << list.item(i)->text();
	return texts;
}

QStringList ComboTexts(const QComboBox *box)
{
	QStringList texts;
	for (int i = 0; box && i < box->count(); ++i)
		texts << box->itemText(i);
	return texts;
}

// The panel's first control of the class T with the accessible name `name`.
template <typename T> T *Control(const FilterPanel &panel, const QString &name)
{
	for (QWidget *control : panel.controls())
		if (T *t = qobject_cast<T *>(control); t && control->accessibleName() == name)
			return t;
	return nullptr;
}

// The panel's Status (an info text named "Status: <text>").
QLabel *StatusLabel(const FilterPanel &panel)
{
	for (QWidget *control : panel.controls())
		if (QLabel *label = qobject_cast<QLabel *>(control); label && label->accessibleName().startsWith(QStringLiteral("Status: ")))
			return label;
	return nullptr;
}

QString StatusName(const FilterPanel &panel)
{
	const QLabel *status = StatusLabel(panel);
	return status ? status->accessibleName() : QStringLiteral("(no Status)");
}

// The controls as CheckFilterPanel prints them: "name (class)".
QString ControlsText(const FilterPanel &panel)
{
	QStringList names;
	for (QWidget *control : panel.controls())
		names << QStringLiteral("%1 (%2)").arg(control->accessibleName(), QString::fromLatin1(control->metaObject()->className()));
	return names.join(QStringLiteral(" | "));
}

// The controls' names in order, a name once where controls of one setting follow each other (a slider and its spin box).
QStringList ControlNames(const FilterPanel &panel)
{
	QStringList names;
	for (QWidget *control : panel.controls())
		if (names.isEmpty() || names.last() != control->accessibleName())
			names << control->accessibleName();
	return names;
}

bool InGroup(const QWidget *widget, const QString &title)
{
	for (const QWidget *w = widget; w; w = w->parentWidget())
		if (const QGroupBox *group = qobject_cast<const QGroupBox *>(w))
			return group->title() == title && group->accessibleName() == title;
	return false;
}

QJsonObject SettingsOf(const Engine &engine, uint64_t id)
{
	return QJsonDocument::fromJson(QByteArray::fromStdString(engine.filterSettingsJsonForCheck(id))).object();
}

// Chooses the entry of the combo box as a keyboard choice ends (currentIndexChanged); false without it.
bool Choose(QComboBox *box, const QString &text)
{
	const int index = box ? box->findText(text) : -1;
	if (index < 0)
		return false;
	box->setCurrentIndex(index);
	return true;
}

} // namespace

namespace uicheck {

void CheckReshadeFilter(Engine &engine, MainWindow &window, const QString &folder)
{
	Line(QStringLiteral("reshade filter (plan 24):"));
	// An early return (bug sweep 5's D13) leaves no window or filter, and the check's folder is not the last folder of the windows
	// made after this section (as at its end); the folder is forgotten after the filters go.
	struct ForgetLastFolder {
		~ForgetLastFolder() { SetReshadeLastFolder(std::string()); }
	} forget_last_folder;
	const LeaveFiltersClean leave_clean(engine, window);
	QElapsedTimer clock;
	clock.start();
	const std::vector<std::string> own = engine.sourceFilterNamesForCheck();
	const QString root = QDir(folder).filePath(QStringLiteral("reshade"));
	const QString shaders = QDir::toNativeSeparators(QDir(root).filePath(QStringLiteral("Shaders")));
	Check(WriteTestShaders(root), QStringLiteral("the program's test shaders and the tint texture are written to %1").arg(shaders));
	const QStringList effects = {QStringLiteral("None"),
				     QStringLiteral("Sub\\YavcuIncluded.fx"),
				     QStringLiteral("YavcuBroken.fx"),
				     QStringLiteral("YavcuCheck.fx"),
				     QStringLiteral("YavcuCompute.fx"),
				     QStringLiteral("YavcuDefines.fx"),
				     QStringLiteral("YavcuFrameCount.fx"),
				     QStringLiteral("YavcuFrames.fx"),
				     QStringLiteral("YavcuSettings.fx"),
				     QStringLiteral("YavcuStates.fx")};

	// The window, opened as CheckFilters opens it.
	QAction *video_entry = window.findChild<QAction *>(QStringLiteral("videoFilters"));
	if (video_entry)
		video_entry->trigger();
	RunFor(400);
	FiltersWindow *fw = window.filtersWindow(FilterKind::Video);
	Check(fw && fw->isVisible() && fw->list()->count() == 0, "Video > Filters... opens the window with no filter");
	if (!fw)
		return;
	FilterPanel *panel = fw->panel();
	QListWidget *list = fw->list();

	// 1. The Add menu.
	const QStringList types = EntryTexts(*fw->addMenu());
	QStringList sorted = types;
	std::sort(sorted.begin(), sorted.end(),
		  [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
	QAction *add_reshade = fw->findChild<QAction *>(QStringLiteral("addFilterType_yavcu_reshade_filter"));
	Check(add_reshade && WithoutAmpersand({add_reshade->text()}) == QStringList({QStringLiteral("ReShade effect")}) &&
		      types.contains(QStringLiteral("ReShade effect")) && types == sorted,
	      "the Add menu lists ReShade effect");
	if (!add_reshade)
		return;

	// 2. A new filter's panel.
	add_reshade->trigger();
	RunFor(500);
	const FilterRow first = engine.filters(FilterKind::Video).empty() ? FilterRow() : engine.filters(FilterKind::Video)[0];
	const uint64_t id = first.id;
	Line(QStringLiteral("  controls: %1").arg(ControlsText(*panel)));
	{
		const QList<QWidget *> controls = panel->controls();
		auto is = [&](int i, const char *cls, const QString &name) {
			return i < controls.size() && controls[i]->inherits(cls) && controls[i]->accessibleName() == name;
		};
		QLineEdit *path = controls.size() > 0 ? qobject_cast<QLineEdit *>(controls[0]) : nullptr;
		QComboBox *effect = controls.size() > 2 ? qobject_cast<QComboBox *>(controls[2]) : nullptr;
		QPlainTextEdit *definitions = controls.size() > 3 ? qobject_cast<QPlainTextEdit *>(controls[3]) : nullptr;
		QLabel *status = controls.size() > 4 ? qobject_cast<QLabel *>(controls[4]) : nullptr;
		const QStringList effect_items = ComboTexts(effect);
		Line(QStringLiteral("  Effect list: %1").arg(effect_items.join(QStringLiteral(" | "))));
		const bool right =
			id != 0 && ItemTexts(*list) == QStringList({QStringLiteral("ReShade effect")}) && list->currentRow() == 0 &&
			controls.size() == 5 && is(0, "QLineEdit", QStringLiteral("Shaders folder")) && path && path->isReadOnly() &&
			is(1, "QPushButton", QStringLiteral("Shaders folder: Browse")) && is(2, "QComboBox", QStringLiteral("Effect")) &&
			!effect_items.isEmpty() && effect_items.first() == QStringLiteral("None") &&
			(effect_items.size() == 1 || effect_items == effects) &&
			is(3, "QPlainTextEdit", QStringLiteral("Preprocessor definitions")) && definitions &&
			definitions->accessibleDescription() == QStringLiteral("One NAME=value per line, applied before compiling.") &&
			definitions->tabChangesFocus() && is(4, "QLabel", QStringLiteral("Status: No effect chosen")) && status &&
			IsTabStop(status, fw) && !Control<QComboBox>(*panel, QStringLiteral("Technique"));
		Check(right, "a new ReShade filter's panel shows the folder, the effect list, the definitions and its status, each named");
	}
	if (!id)
		return;

	// 3. The folder.
	{
		QJsonObject change;
		change.insert(QStringLiteral("shaders_folder"), shaders);
		engine.changeFilterSettings(id, QJsonDocument(change).toJson(QJsonDocument::Compact).toStdString());
		panel->reload();
		window.filtersChangedForCheck();
		RunFor(300);
		const QStringList items = ComboTexts(Control<QComboBox>(*panel, QStringLiteral("Effect")));
		Line(QStringLiteral("  Effect list: %1; [reshade] last_folder: %2")
			     .arg(items.join(QStringLiteral(" | ")), window.settings().reshade_last_folder));
		Check(items == effects && window.settings().reshade_last_folder == shaders,
		      "the folder lists its effects and becomes [reshade] last_folder");
	}

	// OBS's own refresh (Browse: the folder's modified callback returns true, and OBS's panel builds its rows again in a queued
	// call, not through FilterPanel::reload): the focus goes back to the folder row's control that had it. Without a folder
	// dialog: the path row's text set as Browse sets it, OBS's change signal (Changed, which every change in its panel emits
	// before the modified callback), then its queued refresh.
	{
		QStringList seen;
		bool kept = true;
		for (const QString &name : {QStringLiteral("Shaders folder"), QStringLiteral("Shaders folder: Browse")}) {
			QWidget *before = nullptr;
			for (QWidget *control : panel->controls())
				if (control->accessibleName() == name && !before)
					before = control;
			QLineEdit *path = Control<QLineEdit>(*panel, QStringLiteral("Shaders folder"));
			if (!before || !path || !panel->view()) {
				kept = false;
				seen << name + QStringLiteral(": not found");
				continue;
			}
			const QPointer<QWidget> old_control = before; // made again by the refresh
			const QMetaObject *old_class = before->metaObject();
			before->setFocus(Qt::OtherFocusReason);
			path->setText(shaders);
			QMetaObject::invokeMethod(panel->view(), "SignalChanged");
			QMetaObject::invokeMethod(panel->view(), "RefreshProperties", Qt::QueuedConnection);
			RunFor(300);
			QWidget *focus = fw->focusWidget();
			const bool back = !old_control && focus && panel->controls().contains(focus) && focus->accessibleName() == name &&
					  focus->metaObject() == old_class;
			kept = kept && back;
			seen << QStringLiteral("%1: on %2").arg(name, focus ? focus->accessibleName() : QStringLiteral("nothing"));
		}
		Check(kept, QStringLiteral("after OBS's own refresh of the rows the focus is back on the folder row's control (%1)")
				    .arg(seen.join(QStringLiteral("; "))));
	}

	// 4. An effect chosen: its settings.
	Choose(Control<QComboBox>(*panel, QStringLiteral("Effect")), QStringLiteral("YavcuSettings.fx"));
	const QString compiled_first = QStringLiteral("Status: Compiled: First look, 1 pass");
	const bool first_compiled = WaitUntil([&] { return StatusName(*panel) == compiled_first; }, 10000);
	Line(QStringLiteral("  %1").arg(StatusName(*panel)));
	Line(QStringLiteral("  controls: %1").arg(ControlsText(*panel)));
	{
		const QStringList names = ControlNames(*panel);
		const QStringList expected = {QStringLiteral("Shaders folder"),
					      QStringLiteral("Shaders folder: Browse"),
					      QStringLiteral("Effect"),
					      QStringLiteral("Technique"),
					      QStringLiteral("Amount"),
					      QStringLiteral("Invert"),
					      QStringLiteral("Steps"),
					      QStringLiteral("Free number"),
					      QStringLiteral("Mode"),
					      QStringLiteral("Pick"),
					      QStringLiteral("Tint: Select color"),
					      QStringLiteral("Glow: Select color"),
					      QStringLiteral("Offset X"),
					      QStringLiteral("Offset Y"),
					      QStringLiteral("Preprocessor definitions"),
					      compiled_first};
		QDoubleSpinBox *amount = Control<QDoubleSpinBox>(*panel, QStringLiteral("Amount"));
		QAbstractSlider *amount_slider = Control<QAbstractSlider>(*panel, QStringLiteral("Amount"));
		QCheckBox *invert = Control<QCheckBox>(*panel, QStringLiteral("Invert"));
		QSpinBox *steps = Control<QSpinBox>(*panel, QStringLiteral("Steps"));
		QDoubleSpinBox *free_number = Control<QDoubleSpinBox>(*panel, QStringLiteral("Free number"));
		QComboBox *mode = Control<QComboBox>(*panel, QStringLiteral("Mode"));
		QComboBox *pick = Control<QComboBox>(*panel, QStringLiteral("Pick"));
		QDoubleSpinBox *offset_x = Control<QDoubleSpinBox>(*panel, QStringLiteral("Offset X"));
		QDoubleSpinBox *offset_y = Control<QDoubleSpinBox>(*panel, QStringLiteral("Offset Y"));
		QComboBox *technique = Control<QComboBox>(*panel, QStringLiteral("Technique"));
		const bool right =
			first_compiled && names == expected && amount && amount_slider && InGroup(amount, QStringLiteral("Look")) &&
			InGroup(amount_slider, QStringLiteral("Look")) &&
			amount->accessibleDescription() == QStringLiteral("How strong the effect is.") && amount->value() == 1.25 &&
			invert && InGroup(invert, QStringLiteral("Look")) && invert->isChecked() && steps && !InGroup(steps, QStringLiteral("Look")) &&
			steps->value() == 4 && free_number && free_number->value() == 0.5 && mode &&
			ComboTexts(mode) == QStringList({QStringLiteral("Soft"), QStringLiteral("Hard"), QStringLiteral("Off")}) &&
			mode->currentText() == QStringLiteral("Hard") && mode->accessibleDescription() == QStringLiteral("Which curve is used.") &&
			pick && ComboTexts(pick) == QStringList({QStringLiteral("Left"), QStringLiteral("Right")}) &&
			pick->currentText() == QStringLiteral("Left") && offset_x && offset_x->value() == 0.25 && offset_y &&
			offset_y->value() == -0.5 && technique && technique->isVisibleTo(fw) &&
			ComboTexts(technique) == QStringList({QStringLiteral("First look"), QStringLiteral("Second")});
		Check(right, "the effect's settings are shown in the file's order with their labels, descriptions, groups and initial values");

		// 5. Names and the tab order.
		bool all_named = !panel->controls().isEmpty();
		for (QWidget *control : panel->controls())
			all_named = all_named && !control->accessibleName().isEmpty();
		QString where;
		const bool tab_order_right = TabOrderIs(ExpectedTabStops(*fw), &where); // worked out first: the text below shows `where`
		Check(all_named && tab_order_right,
		      QStringLiteral("the ReShade filter's settings are reached by Tab in order, as other filters' are%1")
			      .arg(where.isEmpty() ? QString() : QStringLiteral(": ") + where));

		// 6. An edit reaches the filter.
		if (amount)
			amount->setValue(0.5);
		const bool reached = WaitUntil(
			[&] { return Compact(engine.filterSettingsJsonForCheck(id)).find("\"YavcuSettings.fx|Amount\":0.5") != std::string::npos; },
			1000);
		Check(reached, QStringLiteral("a setting changed in the panel reaches the filter (%1)")
				       .arg(QString::fromStdString(Compact(engine.filterSettingsJsonForCheck(id)))));
	}

	// 7. The technique list.
	Choose(Control<QComboBox>(*panel, QStringLiteral("Technique")), QStringLiteral("Second"));
	const QString compiled_second = QStringLiteral("Status: Compiled: Second, 2 passes");
	const bool second = WaitUntil([&] { return StatusName(*panel) == compiled_second; }, 10000);
	Check(second, QStringLiteral("the technique list switches the technique (%1)").arg(StatusName(*panel)));

	// The Status follows the filter in place between rebuilds (a compile's "Compiling..." comes without one): a text and name the
	// filter does not have are replaced within a moment (FilterPanel::updateStatus), by the same label, which keeps the keyboard
	// focus. Both are set here (bug sweep 5's D1: with the text alone the name the check judged was never changed, so the line
	// passed with nothing put back).
	{
		QLabel *status = StatusLabel(*panel);
		const uint64_t rebuilds = ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id));
		if (status) {
			status->setFocus(Qt::OtherFocusReason);
			status->setText(QStringLiteral("Not the filter's"));
			status->setAccessibleName(QStringLiteral("Status: Not the filter's"));
		}
		RunFor(600);
		Line(QStringLiteral("  the Status after a text and name not the filter's: text \"%1\", name \"%2\"")
			     .arg(status ? status->text() : QStringLiteral("(no Status)"), status ? status->accessibleName() : QString()));
		Check(status && StatusLabel(*panel) == status && status->text() == QStringLiteral("Compiled: Second, 2 passes") &&
			      status->accessibleName() == compiled_second && fw->focusWidget() == status &&
			      ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id)) == rebuilds,
		      "the Status follows the filter in place, without a rebuild, and keeps the keyboard focus");
	}

	// 8. A broken effect, chosen while the Status has the focus: the rebuild keeps it there.
	{
		const uint64_t rebuilds = ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id));
		bool compiling_seen = false;
		Choose(Control<QComboBox>(*panel, QStringLiteral("Effect")), QStringLiteral("YavcuBroken.fx"));
		const QString failed = QStringLiteral("Status: Could not compile: YavcuBroken.fx(6, ");
		const bool broken = WaitUntil(
			[&] {
				compiling_seen = compiling_seen || StatusName(*panel) == QStringLiteral("Status: Compiling...");
				return StatusName(*panel).startsWith(failed);
			},
			10000);
		Line(QStringLiteral("  %1 (\"Compiling...\" %2 in the panel; %3 rebuild(s))")
			     .arg(StatusName(*panel), compiling_seen ? QStringLiteral("seen") : QStringLiteral("not seen"))
			     .arg(ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id)) - rebuilds));
		Check(broken, "a broken effect's status names its file and line");
		QWidget *focus = fw->focusWidget();
		Check(broken && ReshadeFilterPanelRebuildsForCheck(engine.filterSource(id)) > rebuilds && focus &&
			      focus == StatusLabel(*panel),
		      QStringLiteral("the keyboard focus stays on the Status through the panel's rebuild (on %1)")
			      .arg(focus ? focus->accessibleName() : QStringLiteral("nothing")));
	}

	// A rebuild while the Preprocessor definitions field has the focus: the cursor and the selection stay where they were.
	{
		QPlainTextEdit *definitions = Control<QPlainTextEdit>(*panel, QStringLiteral("Preprocessor definitions"));
		bool kept = false;
		QString seen = QStringLiteral("no field");
		if (definitions) {
			definitions->setFocus(Qt::OtherFocusReason);
			definitions->setPlainText(QStringLiteral("YAVCU_ONE=1\nYAVCU_TWO=2"));
			QTextCursor cursor = definitions->textCursor();
			cursor.setPosition(14);
			cursor.setPosition(17, QTextCursor::KeepAnchor);
			definitions->setTextCursor(cursor);
			RunFor(100);
			panel->reload(); // as the filter's update_properties does
			RunFor(200);
			QPlainTextEdit *after = Control<QPlainTextEdit>(*panel, QStringLiteral("Preprocessor definitions"));
			if (after) {
				seen = QStringLiteral("focus %1, anchor %2, position %3, text %4")
					       .arg(fw->focusWidget() == after ? QStringLiteral("on it") : QStringLiteral("elsewhere"))
					       .arg(after->textCursor().anchor())
					       .arg(after->textCursor().position())
					       .arg(after->toPlainText().replace(QLatin1Char('\n'), QStringLiteral("\\n")));
				kept = after != definitions && fw->focusWidget() == after && after->textCursor().anchor() == 14 &&
				       after->textCursor().position() == 17 &&
				       after->toPlainText() == QStringLiteral("YAVCU_ONE=1\nYAVCU_TWO=2");
			}
		}
		Check(kept, QStringLiteral("a rebuild keeps the focus and the cursor of the Preprocessor definitions field (%1)").arg(seen));
	}

	// 9. A second filter starts in the folder last used.
	add_reshade->trigger();
	RunFor(500);
	const std::vector<FilterRow> rows = engine.filters(FilterKind::Video);
	const uint64_t second_id = rows.size() == 2 ? rows[1].id : 0;
	const QString second_folder = SettingsOf(engine, second_id).value(QStringLiteral("shaders_folder")).toString();
	Check(second_id && second_folder == shaders,
	      QStringLiteral("a new ReShade filter starts in the folder last used (%1)").arg(second_folder));

	// 10. filters.json.
	window.saveNowForCheck();
	{
		QFile file(QDir(folder).filePath(QStringLiteral("filters.json")));
		QJsonArray entries;
		if (file.open(QIODevice::ReadOnly))
			entries = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("filters")).toArray();
		QStringList saved;
		int reshade = 0;
		QString first_effect;
		for (const QJsonValue &value : entries) {
			const QJsonObject entry = value.toObject();
			const QString type = entry.value(QStringLiteral("id")).toString();
			const QString effect = entry.value(QStringLiteral("settings")).toObject().value(QStringLiteral("effect")).toString();
			saved << QStringLiteral("%1 (%2, %3)").arg(entry.value(QStringLiteral("name")).toString(), type, effect);
			if (type == QLatin1String(kReshadeFilterId) && reshade++ == 0)
				first_effect = effect;
		}
		Line(QStringLiteral("  filters.json: %1").arg(saved.join(QStringLiteral(" | "))));
		Check(entries.size() == 2 && reshade == 2 && first_effect == QStringLiteral("YavcuBroken.fx"),
		      "the ReShade filters are saved to filters.json");
	}

	// 11. Both removed, the window closed.
	panel->showFilter(0, QString()); // the panel lets go of the filter before it goes
	for (const FilterRow &row : engine.filters(FilterKind::Video))
		engine.removeFilter(row.id);
	window.filtersChangedForCheck();
	if (QPushButton *close = fw->findChild<QPushButton *>(QStringLiteral("closeFilters")))
		close->click();
	RunFor(300);
	Check(engine.filters(FilterKind::Video).empty() && engine.sourceFilterNamesForCheck() == own &&
		      !window.filtersWindow(FilterKind::Video),
	      "with both removed and the window closed the source's filters are the program's own only");
	SetReshadeLastFolder(std::string()); // the check's folder is not the last folder of the windows made after this section
	Line(QStringLiteral("reshade filter section took %1 s").arg(clock.elapsed() / 1000.0, 0, 'f', 1));
}

} // namespace uicheck
