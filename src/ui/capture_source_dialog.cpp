// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/capture_source_dialog.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
#include "core/capture_defaults.h"
#include "core/capture_text.h"

using namespace yavcu;

static QComboBox *MakeCombo(QWidget *parent, const char *object_name, const QString &accessible_name)
{
	QComboBox *box = new QComboBox(parent);
	box->setObjectName(QString::fromLatin1(object_name));
	box->setAccessibleName(accessible_name);
	box->setSizeAdjustPolicy(QComboBox::AdjustToContents);
	return box;
}

// A disabled list says why in its accessible description; an enabled one has none.
static void SetAvailable(QComboBox *box, bool available, const QString &why_not)
{
	box->setEnabled(available);
	box->setAccessibleDescription(available ? QString() : why_not);
}

// The card page's choice from the settings.
static CaptureConfig CardConfig(const Settings &s)
{
	CaptureConfig c;
	c.device_id = s.device_id.toStdString();
	c.resolution = s.resolution.toStdString();
	c.frame_interval = s.frame_interval;
	c.video_format = s.video_format;
	c.use_custom_audio = s.use_custom_audio;
	c.audio_device_id = s.audio_device_id.toStdString();
	return c;
}

static QCheckBox *MakeCheck(QWidget *parent, const char *object_name, const QString &text, const QString &accessible_name)
{
	QCheckBox *box = new QCheckBox(text, parent);
	box->setObjectName(QString::fromLatin1(object_name));
	box->setAccessibleName(accessible_name);
	return box;
}

static QRadioButton *MakeChoice(QWidget *parent, const char *object_name, const QString &text, const QString &accessible_name)
{
	QRadioButton *button = new QRadioButton(text, parent);
	button->setObjectName(QString::fromLatin1(object_name));
	button->setAccessibleName(accessible_name);
	return button;
}

// A list of rows that is wide enough for a window's title and its program.
static QListWidget *MakeList(QWidget *parent, const char *object_name, const QString &accessible_name)
{
	QListWidget *list = new QListWidget(parent);
	list->setObjectName(QString::fromLatin1(object_name));
	list->setAccessibleName(accessible_name);
	list->setSelectionMode(QAbstractItemView::SingleSelection);
	const QFontMetrics metrics = list->fontMetrics();
	list->setMinimumWidth(metrics.horizontalAdvance(QLatin1Char('x')) * 60);
	list->setMinimumHeight(metrics.height() * 8);
	return list;
}

CaptureSourceDialog::CaptureSourceDialog(Engine &engine, const Settings &current, QWidget *parent)
	: QDialog(parent), engine_(engine), wanted_(CardConfig(current))
{
	setWindowTitle(tr("Capture Source"));
	capture_available_ = engine.windowCaptureAvailable();
	game_available_ = engine.gameCaptureAvailable();

	card_choice_ = MakeChoice(this, "cardChoice", tr("&Capture card"), tr("Capture card"));
	window_choice_ = MakeChoice(this, "windowChoice", tr("&Window"), tr("Window"));
	display_choice_ = MakeChoice(this, "displayChoice", tr("&Display"), tr("Display"));
	game_choice_ = MakeChoice(this, "gameChoice", tr("&Game"), tr("Game"));
	QButtonGroup *choices = new QButtonGroup(this);
	choices->addButton(card_choice_);
	choices->addButton(window_choice_);
	choices->addButton(display_choice_);
	choices->addButton(game_choice_);
	// Without Windows Graphics Capture the two choices are greyed, and a line says why (also as the buttons' description: the
	// description of a disabled button alone is skipped by Tab).
	unavailable_ = new QLabel(tr("Window and display capture need Windows 10 version 1903 or later."), this);
	unavailable_->setObjectName(QStringLiteral("unavailableMessage"));
	unavailable_->setWordWrap(true);
	unavailable_->setVisible(!capture_available_);
	for (QRadioButton *button : {window_choice_, display_choice_}) {
		button->setEnabled(capture_available_);
		button->setAccessibleDescription(capture_available_ ? QString() : unavailable_->text());
	}
	// Without the game capture plugin the Game choice is greyed too, and the engine's reason is the line (and the button's description).
	game_unavailable_ = new QLabel(QString::fromStdString(engine.gameCaptureError()), this);
	game_unavailable_->setObjectName(QStringLiteral("gameUnavailableMessage"));
	game_unavailable_->setWordWrap(true);
	game_unavailable_->setVisible(!game_available_);
	game_choice_->setEnabled(game_available_);
	game_choice_->setAccessibleDescription(game_available_ ? QString() : game_unavailable_->text());

	pages_ = new QStackedWidget(this);
	buildCardPage(current);
	buildWindowPage(current);
	buildDisplayPage(current);
	buildGamePage(current);

	// OK is the default button (Enter); Cancel answers Esc.
	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	ok_ = buttons->button(QDialogButtonBox::Ok);
	cancel_ = buttons->button(QDialogButtonBox::Cancel);

	QHBoxLayout *choice_row = new QHBoxLayout;
	choice_row->addWidget(card_choice_);
	choice_row->addWidget(window_choice_);
	choice_row->addWidget(display_choice_);
	choice_row->addWidget(game_choice_);
	choice_row->addStretch(1);
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->addLayout(choice_row);
	layout->addWidget(unavailable_);
	layout->addWidget(game_unavailable_);
	layout->addWidget(pages_);
	layout->addWidget(buttons);

	// The tab order follows the visual order, top to bottom: the choices, the controls of the shown page, then OK and Cancel (the
	// controls of a page that is not shown are skipped).
	const QList<QWidget *> order = {card_choice_, window_choice_, display_choice_, game_choice_, device_, resolution_, rate_, format_,
					custom_audio_, audio_device_, window_list_, refresh_, window_cursor_, window_sound_, display_list_,
					display_cursor_, display_sound_, game_any_, game_window_, game_list_, game_refresh_, game_cursor_,
					game_anticheat_, game_sound_, ok_, cancel_};
	for (qsizetype i = 0; i + 1 < order.size(); ++i)
		setTabOrder(order[i], order[i + 1]);

	CaptureKind chosen = current.capture_kind;
	if (chosen == CaptureKind::Game ? !game_available_ : chosen != CaptureKind::Card && !capture_available_)
		chosen = CaptureKind::Card;
	(chosen == CaptureKind::Window    ? window_choice_
	 : chosen == CaptureKind::Display ? display_choice_
	 : chosen == CaptureKind::Game    ? game_choice_
					  : card_choice_)
		->setChecked(true);
	connect(card_choice_, &QRadioButton::toggled, this, &CaptureSourceDialog::kindChanged);
	connect(window_choice_, &QRadioButton::toggled, this, &CaptureSourceDialog::kindChanged);
	connect(display_choice_, &QRadioButton::toggled, this, &CaptureSourceDialog::kindChanged);
	connect(game_choice_, &QRadioButton::toggled, this, &CaptureSourceDialog::kindChanged);
	kindChanged();

	// The first control of the chosen page has the focus; its choices are one Shift+Tab or their access keys away.
	if (chosen == CaptureKind::Window)
		window_list_->setFocus();
	else if (chosen == CaptureKind::Display)
		display_list_->setFocus();
	else if (chosen == CaptureKind::Game)
		(game_window_->isChecked() ? game_list_ : static_cast<QWidget *>(game_any_))->setFocus();
	else if (device_->count() > 0)
		device_->setFocus();
	else
		cancel_->setFocus();
}

CaptureKind CaptureSourceDialog::kind() const
{
	if (window_choice_->isChecked())
		return CaptureKind::Window;
	if (game_choice_->isChecked())
		return CaptureKind::Game;
	return display_choice_->isChecked() ? CaptureKind::Display : CaptureKind::Card;
}

void CaptureSourceDialog::kindChanged()
{
	const CaptureKind chosen = kind();
	pages_->setCurrentIndex(chosen == CaptureKind::Card ? 0 : chosen == CaptureKind::Window ? 1 : chosen == CaptureKind::Display ? 2 : 3);
	// The card page's reason for having no device is the dialog's description only while that page is shown.
	setAccessibleDescription(chosen == CaptureKind::Card && device_->count() == 0 ? no_device_->text() : QString());
	updateOk();
}

void CaptureSourceDialog::updateOk()
{
	if (!ok_)
		return;
	switch (kind()) {
	case CaptureKind::Card:
		ok_->setEnabled(device_->count() > 0); // there is nothing to accept without a device
		break;
	case CaptureKind::Window:
		ok_->setEnabled(window_list_->currentRow() >= 0);
		break;
	case CaptureKind::Game:
		// Any fullscreen game needs no window; a specific window needs a row.
		ok_->setEnabled(!game_window_->isChecked() || game_list_->currentRow() >= 0);
		break;
	case CaptureKind::Display:
		ok_->setEnabled(display_list_->currentRow() >= 0);
		break;
	}
}

void CaptureSourceDialog::buildCardPage(const Settings &)
{
	QWidget *page = new QWidget(pages_);
	pages_->addWidget(page);

	// Shown at the top only when there is no capture device (see below).
	no_device_ = new QLabel(tr("No capture device was found. Connect one and open this dialog again."), page);
	no_device_->setObjectName(QStringLiteral("noDeviceMessage"));
	no_device_->setWordWrap(true);

	device_ = MakeCombo(page, "device", tr("Device"));
	resolution_ = MakeCombo(page, "resolution", tr("Resolution"));
	rate_ = MakeCombo(page, "rate", tr("Frame rate"));
	format_ = MakeCombo(page, "format", tr("Video format"));
	custom_audio_ = MakeCheck(page, "customAudio", tr("Use a different &audio device"), tr("Use a different audio device"));
	audio_device_ = MakeCombo(page, "audioDevice", tr("Audio device"));

	// A label with an '&' becomes its field's buddy, so each mnemonic moves to its list. The device's access key is E, because D
	// is the Display choice's.
	QFormLayout *form = new QFormLayout;
	form->addRow(tr("D&evice:"), device_);
	form->addRow(tr("&Resolution:"), resolution_);
	form->addRow(tr("&Frame rate:"), rate_);
	form->addRow(tr("&Video format:"), format_);
	form->addRow(custom_audio_);
	form->addRow(tr("A&udio device:"), audio_device_);

	QVBoxLayout *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(no_device_);
	layout->addLayout(form);

	const CaptureOptions all = options({});
	for (const ListItem &d : all.devices)
		if (!d.disabled)
			device_->addItem(QString::fromStdString(d.label), QString::fromStdString(d.value));
	const int device_index = device_->findData(QString::fromStdString(wanted_.device_id));
	device_->setCurrentIndex(device_index >= 0 ? device_index : (device_->count() ? 0 : -1));
	const bool have_device = device_->count() > 0;
	SetAvailable(device_, have_device, tr("No capture device was found"));
	// The disabled list's description alone is skipped by Tab: say it at the top and as the dialog's own
	// description (kindChanged).
	no_device_->setVisible(!have_device);

	for (const ListItem &a : all.audio_devices)
		audio_device_->addItem(QString::fromStdString(a.label), QString::fromStdString(a.value));
	const int audio_index = audio_device_->findData(QString::fromStdString(wanted_.audio_device_id));
	if (audio_index >= 0)
		audio_device_->setCurrentIndex(audio_index);
	// Ticked with no device to choose, the capture plugin would switch the audio off.
	const bool have_audio = audio_device_->count() > 0;
	custom_audio_->setChecked(have_audio && wanted_.use_custom_audio);
	custom_audio_->setEnabled(have_audio);
	custom_audio_->setAccessibleDescription(have_audio ? QString() : tr("No other audio device was found"));
	updateAudioAvailability();
	connect(custom_audio_, &QCheckBox::toggled, this, &CaptureSourceDialog::updateAudioAvailability);

	reloadResolutions();

	connect(device_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = selection();
		reloadResolutions();
	});
	connect(resolution_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = selection();
		reloadRates();
	});
	connect(rate_, &QComboBox::currentIndexChanged, this, [this] {
		wanted_ = selection();
		reloadFormats();
	});
}

void CaptureSourceDialog::buildWindowPage(const Settings &current)
{
	QWidget *page = new QWidget(pages_);
	pages_->addWidget(page);
	window_list_ = MakeList(page, "windowList", tr("Windows"));
	refresh_ = new QPushButton(tr("&Refresh"), page);
	refresh_->setObjectName(QStringLiteral("refresh"));
	refresh_->setAccessibleName(tr("Refresh"));
	window_cursor_ = MakeCheck(page, "windowCursor", tr("Capture the mouse &pointer"), tr("Capture the mouse pointer"));
	window_cursor_->setChecked(current.capture_cursor);
	window_sound_ = MakeCheck(page, "windowSound", tr("Include the window's &sound"), tr("Include the window's sound"));
	window_sound_->setChecked(current.window_sound);

	QHBoxLayout *refresh_row = new QHBoxLayout;
	refresh_row->addWidget(refresh_);
	refresh_row->addStretch(1);
	QVBoxLayout *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(window_list_, 1);
	layout->addLayout(refresh_row);
	layout->addWidget(window_cursor_);
	layout->addWidget(window_sound_);

	WindowTarget saved;
	saved.title = current.window_title.toStdString();
	saved.window_class = current.window_class.toStdString();
	saved.exe = current.window_exe.toStdString();
	fillWindows(window_list_, window_rows_, saved);
	connect(window_list_, &QListWidget::currentRowChanged, this, [this] { updateOk(); });
	connect(refresh_, &QPushButton::clicked, this,
		[this] { fillWindows(window_list_, window_rows_, currentWindow(window_list_, window_rows_)); });
}

void CaptureSourceDialog::buildDisplayPage(const Settings &current)
{
	QWidget *page = new QWidget(pages_);
	pages_->addWidget(page);
	display_list_ = MakeList(page, "displayList", tr("Displays"));
	display_list_->setMinimumWidth(0);
	display_cursor_ = MakeCheck(page, "displayCursor", tr("Capture the mouse &pointer"), tr("Capture the mouse pointer"));
	display_cursor_->setChecked(current.capture_cursor);
	display_sound_ = MakeCombo(page, "displaySound", tr("Sound from a program"));

	QFormLayout *form = new QFormLayout;
	form->addRow(tr("Sound &from a program:"), display_sound_);
	QVBoxLayout *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(display_list_, 1);
	layout->addWidget(display_cursor_);
	layout->addLayout(form);

	const std::vector<std::string> displays = engine_.displays();
	// The saved display is not connected: it stays as the first row, chosen, so OK keeps it (the engine tries it again each
	// second).
	if (current.capture_display > (int)displays.size()) {
		missing_display_ = current.capture_display;
		display_list_->addItem(tr("Display %1 (not connected)").arg(missing_display_));
	}
	for (const std::string &row : displays)
		display_list_->addItem(QString::fromStdString(row));
	if (missing_display_)
		display_list_->setCurrentRow(0);
	else if (!displays.empty())
		display_list_->setCurrentRow(std::clamp(current.capture_display, 1, (int)displays.size()) - 1);
	display_list_->setAccessibleDescription(displays.empty() ? tr("No display was found") : QString());
	fillSoundPrograms(current.display_sound_window.toStdString());
	connect(display_list_, &QListWidget::currentRowChanged, this, [this] { updateOk(); });
}

void CaptureSourceDialog::buildGamePage(const Settings &current)
{
	QWidget *page = new QWidget(pages_);
	pages_->addWidget(page);
	// The access key of "A specific window" is I: W is the Window choice's.
	game_any_ = MakeChoice(page, "gameAny", tr("Any &fullscreen game"), tr("Any fullscreen game"));
	game_window_ = MakeChoice(page, "gameWindow", tr("A specific w&indow:"), tr("A specific window"));
	QButtonGroup *modes = new QButtonGroup(this);
	modes->addButton(game_any_);
	modes->addButton(game_window_);
	game_list_ = MakeList(page, "gameWindowList", tr("Game windows"));
	game_refresh_ = new QPushButton(tr("&Refresh"), page);
	game_refresh_->setObjectName(QStringLiteral("gameRefresh"));
	game_refresh_->setAccessibleName(tr("Refresh"));
	game_cursor_ = MakeCheck(page, "gameCursor", tr("Capture the mouse &pointer"), tr("Capture the mouse pointer"));
	game_cursor_->setChecked(current.capture_cursor);
	game_anticheat_ = MakeCheck(page, "gameAnticheat", tr("Use the &anti-cheat compatibility hook"),
				    tr("Use the anti-cheat compatibility hook"));
	game_anticheat_->setChecked(current.game_anticheat);
	game_sound_ = MakeCheck(page, "gameSound", tr("Include the game's &sound"), tr("Include the game's sound"));
	game_sound_->setChecked(current.window_sound);
	hook_line_ = new QLabel(QString::fromStdString(HookLineText(engine_.installedHookPresent())), page);
	hook_line_->setObjectName(QStringLiteral("hookLine"));
	hook_line_->setWordWrap(true);

	QHBoxLayout *refresh_row = new QHBoxLayout;
	refresh_row->addWidget(game_refresh_);
	refresh_row->addStretch(1);
	QVBoxLayout *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(game_any_);
	layout->addWidget(game_window_);
	layout->addWidget(game_list_, 1);
	layout->addLayout(refresh_row);
	layout->addWidget(game_cursor_);
	layout->addWidget(game_anticheat_);
	layout->addWidget(game_sound_);
	layout->addWidget(hook_line_);

	// The window of the Window page is the saved one for both pages (the settings hold one window).
	WindowTarget saved;
	saved.title = current.window_title.toStdString();
	saved.window_class = current.window_class.toStdString();
	saved.exe = current.window_exe.toStdString();
	fillWindows(game_list_, game_rows_, saved);
	(current.game_mode == GameMode::Window ? game_window_ : game_any_)->setChecked(true);
	gameModeChanged();
	connect(game_window_, &QRadioButton::toggled, this, [this] {
		gameModeChanged();
		updateOk();
	});
	connect(game_list_, &QListWidget::currentRowChanged, this, [this] { updateOk(); });
	connect(game_refresh_, &QPushButton::clicked, this, [this] {
		fillWindows(game_list_, game_rows_, currentWindow(game_list_, game_rows_));
		gameModeChanged();
	});
}

void CaptureSourceDialog::gameModeChanged()
{
	// A disabled list says why in its accessible description (the description of a disabled control alone is skipped by Tab).
	const bool specific = game_window_->isChecked();
	game_list_->setEnabled(specific);
	if (!specific)
		game_list_->setAccessibleDescription(tr("Choose \"A specific window\" first"));
	else
		game_list_->setAccessibleDescription(windowListDescription(game_rows_));
}

QString CaptureSourceDialog::windowListDescription(const WindowRows &rows)
{
	// Said also when the saved window that is not open is the list's one row: no window that can be captured is open.
	return rows.windows.empty() ? tr("No window that can be captured is open") : QString();
}

void CaptureSourceDialog::fillWindows(QListWidget *list, WindowRows &rows, const WindowTarget &select)
{
	rows.windows = engine_.windows();
	// An empty target (nothing was saved) matches no window: the first row is chosen then.
	const bool saved = !select.title.empty() || !select.exe.empty();
	const int best = saved ? BestWindow(rows.windows, select) : -1;
	// A saved window that is not open stays as the first row, chosen, so OK keeps it (the engine waits for it).
	rows.missing_shown = saved && best < 0;
	rows.missing = rows.missing_shown ? select : WindowTarget();
	{
		const QSignalBlocker blocker(list);
		list->clear();
		if (rows.missing_shown)
			list->addItem(tr("%1 (not open)").arg(QString::fromStdString(WindowRowText(select))));
		for (const WindowInfo &w : rows.windows)
			list->addItem(QString::fromStdString(WindowRowText(w.target)));
		list->setCurrentRow(rows.missing_shown ? 0 : best >= 0 ? best : (rows.windows.empty() ? -1 : 0));
	}
	list->setAccessibleDescription(windowListDescription(rows));
	updateOk();
}

WindowTarget CaptureSourceDialog::currentWindow(const QListWidget *list, const WindowRows &rows)
{
	int row = list->currentRow();
	if (rows.missing_shown) {
		if (row == 0)
			return rows.missing;
		--row;
	}
	return row >= 0 && (size_t)row < rows.windows.size() ? rows.windows[(size_t)row].target : WindowTarget();
}

void CaptureSourceDialog::fillSoundPrograms(const std::string &select)
{
	const QSignalBlocker blocker(display_sound_);
	display_sound_->clear();
	display_sound_->addItem(tr("(none)"), QString());
	for (const ListItem &program : engine_.soundPrograms())
		if (!program.value.empty())
			display_sound_->addItem(QString::fromStdString(program.label), QString::fromStdString(program.value));
	if (select.empty())
		return;
	int index = display_sound_->findData(QString::fromStdString(select));
	if (index < 0) {
		// The saved program plays no sound now: it stays in the list, so choosing OK does not lose it.
		WindowTarget target;
		const QString row = ParseObsWindowText(select, &target) ? QString::fromStdString(WindowRowText(target))
									: QString::fromStdString(select);
		display_sound_->addItem(row, QString::fromStdString(select));
		index = display_sound_->count() - 1;
	}
	display_sound_->setCurrentIndex(index);
}

void CaptureSourceDialog::apply(Settings *s) const
{
	const CaptureKind chosen = kind();
	s->capture_kind = chosen;
	if (chosen == CaptureKind::Card) {
		const CaptureConfig c = config();
		s->device_id = QString::fromStdString(c.device_id);
		s->device_name = deviceName();
		s->resolution = QString::fromStdString(c.resolution);
		s->frame_interval = c.frame_interval;
		s->video_format = c.video_format;
		s->use_custom_audio = c.use_custom_audio;
		s->audio_device_id = QString::fromStdString(c.audio_device_id);
	} else if (chosen == CaptureKind::Window) {
		const WindowTarget target = currentWindow(window_list_, window_rows_);
		s->window_title = QString::fromStdString(target.title);
		s->window_class = QString::fromStdString(target.window_class);
		s->window_exe = QString::fromStdString(target.exe);
		s->capture_cursor = window_cursor_->isChecked();
		s->window_sound = window_sound_->isChecked();
	} else if (chosen == CaptureKind::Game) {
		s->game_mode = game_window_->isChecked() ? GameMode::Window : GameMode::Any;
		if (s->game_mode == GameMode::Window) {
			// Any fullscreen game leaves the saved window as it is.
			const WindowTarget target = currentWindow(game_list_, game_rows_);
			s->window_title = QString::fromStdString(target.title);
			s->window_class = QString::fromStdString(target.window_class);
			s->window_exe = QString::fromStdString(target.exe);
		}
		s->capture_cursor = game_cursor_->isChecked();
		s->game_anticheat = game_anticheat_->isChecked();
		s->window_sound = game_sound_->isChecked();
	} else {
		const int row = display_list_->currentRow();
		if (missing_display_)
			s->capture_display = row <= 0 ? missing_display_ : row; // the connected displays follow the first row
		else
			s->capture_display = std::max(1, row + 1);
		s->capture_cursor = display_cursor_->isChecked();
		s->display_sound_window = display_sound_->currentData().toString();
	}
}

void CaptureSourceDialog::updateAudioAvailability()
{
	// With no audio device to choose, the list is unavailable for the check box's own reason.
	if (audio_device_->count() == 0)
		SetAvailable(audio_device_, false, tr("No other audio device was found"));
	else
		SetAvailable(audio_device_, custom_audio_->isChecked(), tr("Tick \"Use a different audio device\" first"));
}

void CaptureSourceDialog::reloadResolutions()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	const CaptureOptions found = options(partial);
	{
		const QSignalBlocker blocker(resolution_);
		resolution_->clear();
		resolution_->addItem(tr("Device default"), QString());
		for (const ListItem &r : found.resolutions)
			if (!r.disabled)
				resolution_->addItem(QString::fromStdString(r.value), QString::fromStdString(r.value));
		const int index = resolution_->findData(QString::fromStdString(wanted_.resolution));
		resolution_->setCurrentIndex(index >= 0 ? index : 0);
	}
	SetAvailable(resolution_, device_->currentIndex() >= 0, tr("Choose a device first"));
	reloadRates();
}

void CaptureSourceDialog::reloadRates()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	partial.resolution = resolution_->currentData().toString().toStdString();
	{
		const QSignalBlocker blocker(rate_);
		rate_->clear();
		// The engine lists no rate for the device default.
		if (!partial.resolution.empty()) {
			std::vector<int64_t> intervals;
			for (const ListItem &r : options(partial).frame_intervals) {
				if (r.disabled)
					continue;
				rate_->addItem(tr("%1 fps").arg(QString::fromStdString(FpsText(r.int_value))),
					       (qlonglong)r.int_value);
				intervals.push_back(r.int_value);
			}
			int rate_index = rate_->findData((qlonglong)wanted_.frame_interval);
			if (rate_index < 0)
				rate_index = rate_->findData((qlonglong)PickDefaultInterval(intervals));
			rate_->setCurrentIndex(rate_index >= 0 ? rate_index : (rate_->count() ? 0 : -1));
		}
	}
	if (partial.resolution.empty())
		SetAvailable(rate_, false, tr("Choose a resolution first"));
	else
		SetAvailable(rate_, rate_->count() > 0,
			     tr("This resolution offers no frame rate; the device default is used"));
	reloadFormats();
}

void CaptureSourceDialog::reloadFormats()
{
	CaptureConfig partial;
	partial.device_id = device_->currentData().toString().toStdString();
	partial.resolution = resolution_->currentData().toString().toStdString();
	const bool have_rate = rate_->currentIndex() >= 0;
	{
		const QSignalBlocker blocker(format_);
		format_->clear();
		// The format list belongs to one rate; without a rate there is nothing to choose.
		if (have_rate) {
			partial.frame_interval = rate_->currentData().toLongLong();
			for (const ListItem &f : options(partial).video_formats)
				if (!f.disabled)
					format_->addItem(QString::fromStdString(f.label), (int)f.int_value);
			const int format_index = format_->findData(wanted_.video_format);
			format_->setCurrentIndex(format_index >= 0 ? format_index : (format_->count() ? 0 : -1));
		}
	}
	if (!have_rate) {
		// Without a rate the format list is unavailable for the rate list's own reason.
		const QString why = rate_->accessibleDescription();
		SetAvailable(format_, false, why.isEmpty() ? tr("Choose a frame rate first") : why);
	} else {
		SetAvailable(format_, format_->count() > 0, tr("This frame rate offers no video format"));
	}
}

CaptureOptions CaptureSourceDialog::options(const CaptureConfig &partial)
{
	// Each engine query holds the UI thread (about 135 ms on a real card), so every answer is kept for
	// the life of the dialog. The dialog's queries set only the device, the resolution and the rate.
	const OptionsKey key{partial.device_id, partial.resolution, partial.frame_interval};
	auto found = options_cache_.find(key);
	if (found == options_cache_.end()) {
		++options_calls_;
		found = options_cache_.emplace(key, engine_.captureOptions(partial)).first;
	}
	return found->second;
}

CaptureConfig CaptureSourceDialog::config() const
{
	CaptureConfig c = selection();
	// A resolution without an enabled rate cannot be asked for: the device default is used.
	if (rate_->count() == 0)
		c.resolution.clear();
	return c;
}

CaptureConfig CaptureSourceDialog::selection() const
{
	CaptureConfig c;
	c.device_id = device_->currentData().toString().toStdString();
	c.resolution = resolution_->currentData().toString().toStdString();
	c.frame_interval = rate_->currentIndex() >= 0 ? rate_->currentData().toLongLong() : wanted_.frame_interval;
	c.video_format = format_->currentIndex() >= 0 ? format_->currentData().toInt() : 0;
	c.use_custom_audio = custom_audio_->isChecked();
	c.audio_device_id = audio_device_->currentData().toString().toStdString();
	return c;
}

QString CaptureSourceDialog::deviceName() const
{
	return device_->currentText();
}
