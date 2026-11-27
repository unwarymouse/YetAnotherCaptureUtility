// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QList>
#include <QPointer>
#include <QString>
#include <QWidget>
#include <cstdint>
#include <string>

class OBSPropertiesView;
class QLabel;
class QTimer;
class QVBoxLayout;

namespace yavcu {
class Engine;
}

// The settings of one filter (plan 15): OBS's properties panel (obs-studio/shared/properties-view, OBSPropertiesView) on a copy
// of the filter's settings, with this program's fixes: every control gets an accessible name from its property's description
// (the label OBS shows beside it) and its long description as the accessible description; the mouse wheel never changes a value
// (it scrolls the panel); the editable list's buttons, which OBS draws with theme icons this program does not have, get texts;
// the panel itself is no tab stop; an info text (OBS_TEXT_INFO) is a tab stop named "<row label>: <text>" and a multi-line text
// field passes Tab on (plan 24). A rebuild of the rows (a reload, or OBS's own refresh after a property's modified callback)
// keeps the keyboard focus on the same control, and the cursor of a text field where it was. A ReShade filter's Status follows
// the filter between rebuilds (plan 24: "Compiling..." comes without one). Every change goes at once to
// Engine::changeFilterSettings (the crash guard's step "change").
class FilterPanel : public QWidget {
	Q_OBJECT
public:
	explicit FilterPanel(yavcu::Engine &engine, QWidget *parent = nullptr);
	~FilterPanel() override;
	// Shows the settings of the filter (it must be set up: Engine::filterSource), or, for 0, the note instead.
	void showFilter(uint64_t id, const QString &note);
	uint64_t filterId() const { return id_; }
	// Builds the panel again from the filter's settings now (after Defaults, or when the filter asks: update_properties).
	void reload();
	// The panel's controls (the widgets a Tab stops at) in their order on the screen, top to bottom and left to right; empty
	// while the note shows or before OBS's panel has built them (it does so in a queued call; rebuilt() follows).
	QList<QWidget *> controls() const;
	// The note (why there are no settings), shown instead of OBS's panel: a tab stop, its text selectable by keyboard.
	QLabel *note() const { return note_; }
	QWidget *view() const; // OBS's panel while a filter's settings show; null otherwise
	// For the panel's update callback (file-local in filter_panel.cpp): whether this panel shows the filter source, and the
	// settings it changed, as JSON.
	bool showsSource(const void *source) const;
	// Hands the settings to the engine; true (and settingsChanged) only when the engine applied them.
	bool takeSettings(const std::string &settings_json);

signals:
	void rebuilt();         // the controls were made (again)
	void settingsChanged(); // a setting was changed in the panel and the filter took it

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void build();
	void fixControls();
	void disconnectSource();
	void syncCopy();
	// Where the keyboard focus is in the rows: the control's index, its key (ControlKeys in filter_panel.cpp) and, for a text
	// field, its cursor's anchor and position (-1: none). index -1: the focus is not in the rows.
	struct FocusSpot {
		int index = -1;
		QString key;
		int anchor = -1;
		int position = -1;
	};
	FocusSpot focusSpot() const;
	void restoreFocus(const FocusSpot &spot);
	void updateStatus();

	yavcu::Engine &engine_;
	uint64_t id_ = 0;
	QVBoxLayout *layout_ = nullptr;
	QLabel *note_ = nullptr;
	OBSPropertiesView *view_ = nullptr;
	void *signal_source_ = nullptr; // obs_source_t * (one reference) whose update_properties signal is connected
	std::string last_sent_;         // the copy's JSON as the filter last took it (or as the copy was made)
	FocusSpot pending_focus_; // reload(): where the focus was before the rows were made again
	FocusSpot changed_focus_; // where it was at the last change in the panel (before OBS's own refresh, which may follow it)
	bool reloading_ = false;  // inside reload()'s ReloadProperties
	QTimer *status_timer_ = nullptr;  // runs while a ReShade filter shows
	QPointer<QLabel> status_label_;   // that filter's Status
};
