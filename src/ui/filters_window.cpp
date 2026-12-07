// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/filters_window.h"
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include "engine/engine.h"
#include "ui/filter_panel.h"
#include "ui/key_capture_dialog.h"
#include "ui/main_window.h"
#include "ui/window_shared.h"

using namespace yavcu;

namespace {

QString Q(const std::string &text)
{
	return QString::fromStdString(text);
}

// The controls' texts with an access key, in one place: the window shows them and AccessKeyTexts lists them.
const char *const kListText = QT_TRANSLATE_NOOP("FiltersWindow", "&Filters:");
const char *const kAddText = QT_TRANSLATE_NOOP("FiltersWindow", "&Add");
const char *const kRemoveText = QT_TRANSLATE_NOOP("FiltersWindow", "&Remove");
const char *const kUpText = QT_TRANSLATE_NOOP("FiltersWindow", "Move &Up");
const char *const kDownText = QT_TRANSLATE_NOOP("FiltersWindow", "Move Do&wn");
// The spec's "Try &Again" would share A with &Add.
const char *const kRetryText = QT_TRANSLATE_NOOP("FiltersWindow", "Try A&gain");
const char *const kDefaultsText = QT_TRANSLATE_NOOP("FiltersWindow", "&Defaults");

} // namespace

QStringList FiltersWindow::AccessKeyTexts()
{
	return {tr(kListText), tr(kAddText), tr(kRemoveText), tr(kUpText), tr(kDownText), tr(kRetryText), tr(kDefaultsText)};
}

FiltersWindow::FiltersWindow(MainWindow &owner, Engine &engine, FilterKind kind, bool checks_only)
	: QWidget(&owner, Qt::Window), owner_(owner), engine_(engine), kind_(kind), checks_only_(checks_only)
{
	const bool video = kind == FilterKind::Video;
	setWindowTitle(video ? tr("Video Filters - Yet Another Video Capture Utility")
			     : tr("Audio Filters - Yet Another Video Capture Utility"));
	setObjectName(video ? QStringLiteral("videoFiltersWindow") : QStringLiteral("audioFiltersWindow"));
	if (checks_only)
		setAttribute(Qt::WA_ShowWithoutActivating); // a check's window never takes the keyboard focus

	// While the kind is off (F7, F8): a tab stop before the list, so the reason the filters do nothing is found by Tab (and read
	// by a screen reader there), as the panel's note.
	off_note_ = new QLabel(this);
	off_note_->setObjectName(QStringLiteral("filtersOffNote"));
	off_note_->setWordWrap(true);
	off_note_->setTextInteractionFlags(Qt::TextSelectableByKeyboard);
	off_note_->setFocusPolicy(Qt::TabFocus);
	off_note_->hide();
	QLabel *list_label = new QLabel(tr(kListText), this);
	list_ = new QListWidget(this);
	list_->setObjectName(QStringLiteral("filterList"));
	list_->setAccessibleName(video ? tr("Video filters") : tr("Audio filters"));
	list_->setSelectionMode(QAbstractItemView::SingleSelection);
	list_->setEditTriggers(QAbstractItemView::EditKeyPressed); // F2
	list_->installEventFilter(this);
	list_label->setBuddy(list_);

	add_ = new QPushButton(tr(kAddText), this);
	add_->setObjectName(QStringLiteral("addFilter"));
	add_menu_ = new QMenu(add_);
	add_menu_->setObjectName(QStringLiteral("addFilterMenu"));
	for (const FilterType &type : engine_.filterTypes(kind_)) {
		QString text = Q(type.name);
		text.replace(QLatin1Char('&'), QStringLiteral("&&"));
		QAction *action = add_menu_->addAction(text);
		action->setObjectName(QStringLiteral("addFilterType_") + Q(type.id));
		const std::string id = type.id;
		connect(action, &QAction::triggered, this, [this, id] { addFilter(id); });
	}
	if (add_menu_->isEmpty())
		add_menu_->addAction(tr("No filter types are loaded"))->setEnabled(false);
	add_->setMenu(add_menu_);
	remove_ = new QPushButton(tr(kRemoveText), this);
	remove_->setObjectName(QStringLiteral("removeFilter"));
	up_ = new QPushButton(tr(kUpText), this);
	up_->setObjectName(QStringLiteral("moveFilterUp"));
	down_ = new QPushButton(tr(kDownText), this);
	down_->setObjectName(QStringLiteral("moveFilterDown"));
	retry_ =new QPushButton(tr(kRetryText), this);
	retry_->setObjectName(QStringLiteral("retryFilter"));
	retry_->hide();
	panel_ = new FilterPanel(engine_, this);
	defaults_ = new QPushButton(tr(kDefaultsText), this);
	defaults_->setObjectName(QStringLiteral("filterDefaults"));
	close_ = new QPushButton(tr("Close"), this);
	close_->setObjectName(QStringLiteral("closeFilters"));
	// Return in a panel's text field must not press a button.
	for (QPushButton *button : {add_, remove_, up_, down_, retry_, defaults_, close_})
		button->setAutoDefault(false);

	QHBoxLayout *list_buttons = new QHBoxLayout;
	for (QPushButton *button : {add_, remove_, up_, down_, retry_})
		list_buttons->addWidget(button);
	list_buttons->addStretch(1);
	QVBoxLayout *left = new QVBoxLayout;
	left->addWidget(off_note_);
	left->addWidget(list_label);
	left->addWidget(list_, 1);
	left->addLayout(list_buttons);
	QHBoxLayout *panel_buttons = new QHBoxLayout;
	panel_buttons->addWidget(defaults_);
	panel_buttons->addStretch(1);
	QVBoxLayout *right = new QVBoxLayout;
	right->addWidget(new QLabel(tr("Settings:"), this));
	right->addWidget(panel_, 1);
	right->addLayout(panel_buttons);
	QHBoxLayout *columns = new QHBoxLayout;
	columns->addLayout(left, 2);
	columns->addLayout(right, 3);
	QHBoxLayout *bottom = new QHBoxLayout;
	bottom->addStretch(1);
	bottom->addWidget(close_);
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->addLayout(columns, 1);
	layout->addLayout(bottom);

	connect(list_, &QListWidget::currentRowChanged, this, [this] { currentChanged(); });
	connect(list_, &QListWidget::itemChanged, this, &FiltersWindow::itemChanged);
	connect(remove_, &QPushButton::clicked, this, &FiltersWindow::removeCurrent);
	connect(up_, &QPushButton::clicked, this, [this] { moveCurrent(-1); });
	connect(down_, &QPushButton::clicked, this, [this] { moveCurrent(1); });
	connect(retry_, &QPushButton::clicked, this, &FiltersWindow::retryCurrent);
	connect(defaults_, &QPushButton::clicked, this, &FiltersWindow::resetCurrent);
	connect(close_, &QPushButton::clicked, this, &QWidget::close);
	connect(panel_, &FilterPanel::rebuilt, this, &FiltersWindow::fixTabOrder);
	connect(panel_, &FilterPanel::settingsChanged, this, [this] { owner_.filtersChanged(); });
	// F7 and F8 work here too: the main window's entries, not copies, so the tick and the engine stay one.
	for (const FilterKind each : {FilterKind::Video, FilterKind::Audio})
		if (QAction *toggle = owner_.filtersOnAction(each))
			addAction(toggle);

	setMinimumSize(640, 400);
	QRect saved_frame;
	const QByteArray &geometry =
		video ? owner_.settings_.filters.video_window_geometry : owner_.settings_.filters.audio_window_geometry;
	if (!RestoreGeometryOnScreen(*this, geometry, &saved_frame))
		resize(900, 540);
	updateOffNote();
	refresh();
	list_->setFocus();
}

void FiltersWindow::updateOffNote()
{
	const bool off = !engine_.filtersOn(kind_);
	if (off) {
		const QString key = owner_.filtersOnKey(kind_);
		const QString by_key = key.isEmpty() ? QString() : tr("%1 or ").arg(KeyCaptureDialog::ReadableKey(key));
		off_note_->setText(kind_ == FilterKind::Video
					   ? tr("All video filters are off (%1Video > Filters Enabled turns them on).").arg(by_key)
					   : tr("All audio filters are off (%1Audio > Filters Enabled turns them on).").arg(by_key));
	}
	// Qt would move the focus on to the next tab stop without a word; the list takes it, as for a button that goes.
	if (!off && focusWidget() == off_note_)
		list_->setFocus();
	off_note_->setVisible(off);
}

const FilterRow *FiltersWindow::currentRow() const
{
	const int row = list_->currentRow();
	return row >= 0 && row < (int)rows_.size() ? &rows_[(size_t)row] : nullptr;
}

void FiltersWindow::refresh(uint64_t select)
{
	if (!select && currentRow())
		select = currentRow()->id;
	rows_ = engine_.filters(kind_);
	int current = rows_.empty() ? -1 : 0;
	{
		const QSignalBlocker block(list_);
		list_->clear();
		for (size_t i = 0; i < rows_.size(); ++i) {
			const FilterRow &row = rows_[i];
			QListWidgetItem *item = new QListWidgetItem(Q(FilterRowText(row)));
			if (row.state == FilterState::Ready) {
				item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
				item->setCheckState(row.enabled ? Qt::Checked : Qt::Unchecked);
			} else {
				// Greyed, but it can still be selected, moved and removed.
				item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
				item->setForeground(palette().brush(QPalette::Disabled, QPalette::Text));
			}
			list_->addItem(item);
			if (row.id == select)
				current = (int)i;
		}
		list_->setCurrentRow(current);
	}
	currentChanged();
}

QString FiltersWindow::noteFor(const FilterRow *row)
{
	if (!row)
		return tr("No filter is selected.");
	if (row->state == FilterState::NotAvailable)
		return tr("This filter's plugin is not loaded, so its settings cannot be shown here. They are kept, and the filter works "
			  "again once its plugin loads.");
	if (row->state == FilterState::HeldBack)
		return tr("This filter closed the program while it was being set up, so it is not used. Its settings are kept. Try Again "
			  "sets it up again.");
	return QString();
}

void FiltersWindow::currentChanged()
{
	const FilterRow *row = currentRow();
	const uint64_t id = row && row->state == FilterState::Ready ? row->id : 0;
	// The same filter keeps its panel (and the keyboard focus in it).
	if (id == 0 || panel_->filterId() != id)
		panel_->showFilter(id, noteFor(row));
	updateButtons();
	fixTabOrder();
}

void FiltersWindow::updateButtons()
{
	const FilterRow *row = currentRow();
	const int index = list_->currentRow();
	// Qt moves the keyboard focus on to the next tab stop when the widget that has it is disabled or hidden (into the panel, for
	// one), without a word. So a button that is about to go gives the focus to the list first, as Try Again does.
	auto set_enabled = [this](QPushButton *button, bool enabled) {
		if (!enabled && focusWidget() == button)
			list_->setFocus();
		button->setEnabled(enabled);
	};
	set_enabled(remove_, row != nullptr);
	set_enabled(up_, row && index > 0);
	set_enabled(down_, row && index + 1 < (int)rows_.size());
	const bool show_retry = row && row->state == FilterState::HeldBack;
	if (!show_retry && focusWidget() == retry_)
		list_->setFocus();
	retry_->setVisible(show_retry);
	set_enabled(defaults_, row && row->state == FilterState::Ready);
}

// The list, the buttons under it, the panel top to bottom (its note while that shows instead), Defaults, Close. The panel's
// controls are made again whenever OBS's panel refreshes, after the window's other widgets, so the order is set again each time
// (FilterPanel::rebuilt). A hidden widget in the order is skipped by Tab.
void FiltersWindow::fixTabOrder()
{
	QList<QWidget *> order = {off_note_, list_, add_, remove_, up_, down_, retry_, panel_->note()};
	order += panel_->controls();
	order << defaults_ << close_;
	for (int i = 0; i + 1 < order.size(); ++i)
		setTabOrder(order[i], order[i + 1]);
}

void FiltersWindow::addFilter(const std::string &type_id)
{
	const uint64_t id = engine_.addFilter(kind_, type_id);
	if (!id) {
		// Not a crash (that has its own notice at the next start): nothing was added, and the user is told so.
		tellFailure(tr("The filter type %1 could not be added.").arg(Q(engine_.filterTypeName(type_id))));
		return;
	}
	owner_.filtersChanged();
	refresh(id);
	// The new row is current; with the focus in the list a screen reader reads its name.
	list_->setFocus();
}

void FiltersWindow::tellFailure(const QString &text)
{
	owner_.feedback(text); // also on the main window's status bar
	if (checks_only_) {
		owner_.notices_for_check_ << text;
		return;
	}
	// Posted: this runs inside a button's or a menu entry's slot.
	QTimer::singleShot(0, this, [this, text] { QMessageBox::warning(this, tr("Filters"), text); });
}

void FiltersWindow::removeCurrent()
{
	const FilterRow *row = currentRow();
	if (!row)
		return;
	const FilterRow chosen = *row;
	const int index = list_->currentRow();
	QMessageBox box(QMessageBox::Question, tr("Remove Filter"), tr("Remove the filter %1?").arg(Q(chosen.name)),
			QMessageBox::Yes | QMessageBox::No, this);
	box.setDefaultButton(QMessageBox::No);
	if (checks_only_)
		box.setAttribute(Qt::WA_ShowWithoutActivating);
	if (box.exec() != QMessageBox::Yes)
		return;
	if (panel_->filterId() == chosen.id)
		panel_->showFilter(0, noteFor(nullptr)); // the panel lets go of the filter before it goes
	engine_.removeFilter(chosen.id);
	if (chosen.state == FilterState::HeldBack)
		owner_.forgetCrashedFilter(kind_, Q(chosen.name));
	owner_.filtersChanged();
	// The row that takes its place becomes current (the one above when it was the last).
	const std::vector<FilterRow> after = engine_.filters(kind_);
	refresh(after.empty() ? 0 : after[std::min((size_t)index, after.size() - 1)].id);
}

void FiltersWindow::moveCurrent(int delta)
{
	const FilterRow *row = currentRow();
	if (!row)
		return;
	const uint64_t id = row->id;
	if (!engine_.moveFilter(id, delta))
		return;
	owner_.filtersChanged();
	refresh(id);
}

void FiltersWindow::retryCurrent()
{
	const FilterRow *row = currentRow();
	if (!row || row->state != FilterState::HeldBack)
		return;
	const FilterRow chosen = *row;
	// Under the crash guard (step "set up"): if it closes the program again, it is held back again at the next start.
	const bool ok = engine_.retryFilter(chosen.id);
	if (ok) {
		owner_.forgetCrashedFilter(kind_, Q(chosen.name));
		owner_.filtersChanged();
	}
	refresh(chosen.id);
	if (ok)
		list_->setFocus(); // Try Again is hidden now
	else
		tellFailure(tr("The filter %1 could not be set up.").arg(Q(chosen.name)));
}

void FiltersWindow::resetCurrent()
{
	const FilterRow *row = currentRow();
	if (!row || row->state != FilterState::Ready)
		return;
	// filters.json changes only when the filter took the reset.
	if (engine_.resetFilterSettings(row->id))
		owner_.filtersChanged();
	panel_->reload();
}

void FiltersWindow::itemChanged(QListWidgetItem *item)
{
	const int index = list_->row(item);
	if (index < 0 || index >= (int)rows_.size())
		return;
	FilterRow &row = rows_[(size_t)index];
	if (row.state != FilterState::Ready)
		return;
	const bool ticked = item->checkState() == Qt::Checked;
	if (ticked != row.enabled) {
		engine_.setFilterEnabled(row.id, ticked);
		row.enabled = ticked;
		owner_.filtersChanged();
	}
	const std::string text = item->text().toStdString();
	if (text == row.name)
		return;
	// A rename (F2): trimmed; an empty name is refused without a word, one another filter has with a message.
	const std::string name = TrimmedFilterName(text);
	std::vector<std::string> others;
	for (const FilterRow &other : rows_)
		if (other.id != row.id)
			others.push_back(other.name);
	const bool taken = !name.empty() && FilterNameTaken(others, name);
	if (!name.empty() && !taken && engine_.renameFilter(row.id, name)) {
		row.name = name;
		owner_.filtersChanged();
	}
	{
		const QSignalBlocker block(list_);
		item->setText(Q(row.name));
	}
	if (taken)
		refuseName(Q(name));
}

void FiltersWindow::refuseName(const QString &name)
{
	const QString text = tr("A filter named %1 is already in the list.").arg(name);
	if (checks_only_) {
		owner_.notices_for_check_ << text;
		return;
	}
	// Posted: this runs inside the list's commit of the edited text.
	QTimer::singleShot(0, this, [this, text] { QMessageBox::warning(this, tr("Rename Filter"), text); });
}

bool FiltersWindow::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == list_ && event->type() == QEvent::KeyPress) {
		const QKeyEvent *key = static_cast<QKeyEvent *>(event);
		const Qt::KeyboardModifiers modifiers = key->modifiers() & ~Qt::KeypadModifier;
		if (modifiers == Qt::ControlModifier && key->key() == Qt::Key_Up) {
			moveCurrent(-1);
			return true;
		}
		if (modifiers == Qt::ControlModifier && key->key() == Qt::Key_Down) {
			moveCurrent(1);
			return true;
		}
		if (modifiers == Qt::NoModifier && key->key() == Qt::Key_Delete) {
			removeCurrent();
			return true;
		}
		if (modifiers == Qt::NoModifier && key->key() == Qt::Key_Escape) {
			close();
			return true;
		}
	}
	return QWidget::eventFilter(watched, event);
}

void FiltersWindow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
		close();
		return;
	}
	QWidget::keyPressEvent(event);
}

void FiltersWindow::storeGeometry()
{
	QByteArray &geometry =
		kind_ == FilterKind::Video ? owner_.settings_.filters.video_window_geometry : owner_.settings_.filters.audio_window_geometry;
	geometry = saveGeometry();
}

void FiltersWindow::closeEvent(QCloseEvent *event)
{
	storeGeometry();
	owner_.scheduleSave();
	event->accept();
}
