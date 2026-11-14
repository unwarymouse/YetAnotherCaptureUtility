// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/main_window.h"
#include <windows.h>
#include <QAccessible>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QUrl>
#include "core/capture_defaults.h"
#include "core/capture_text.h"
#include "core/clock.h"
#include "core/geometry.h"
#include "core/sound_device.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/d3d11_presenter.h"
#include "output/output_stage.h"
#include "ui/device_dialog.h"
#include "ui/video_widget.h"

using namespace yavcu;

static CaptureConfig ToConfig(const Settings &s)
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

MainWindow::MainWindow(Engine &engine, const Settings &settings, const QString &settings_path,
		       const QString &data_folder, bool test_pattern)
	: engine_(engine),
	  settings_(settings),
	  settings_path_(settings_path),
	  data_folder_(data_folder),
	  test_pattern_(test_pattern)
{
	setWindowTitle(QStringLiteral("Yet Another Video Capture Utility"));

	stack_ = new QStackedWidget(this);
	stack_->setObjectName(QStringLiteral("pictureStack"));
	message_ = new QLabel(tr("Starting the capture..."), stack_);
	message_->setObjectName(QStringLiteral("captureMessage"));
	message_->setAlignment(Qt::AlignCenter);
	message_->setWordWrap(true);
	// The accessible name stays the label's text, so a screen reader reads the message itself.
	message_->setAccessibleDescription(tr("Capture status"));
	message_->setFocusPolicy(Qt::TabFocus);
	video_ = new VideoWidget(stack_);
	video_->setObjectName(QStringLiteral("capturePicture"));
	stack_->addWidget(message_);
	stack_->addWidget(video_);
	setCentralWidget(stack_);

	buildMenus();
	buildStatusBar();

	if (settings_.window_geometry.isEmpty() || !restoreGeometry(settings_.window_geometry))
		resize(1280, 780);
	statusBar()->setVisible(settings_.show_status_bar);

	stage_ = std::make_unique<OutputStage>(engine_.tap(), std::make_unique<D3D11Presenter>());
	stage_->setLog([&engine](const std::string &text) { engine.log(text); });
	std::string error;
	stage_ok_ = stage_->start(reinterpret_cast<void *>(video_->winId()), &error);
	stage_error_ = QString::fromStdString(error);
	stage_->setKeepAspect(settings_.keep_aspect);
	connect(video_, &VideoWidget::pixelSizeChanged, this,
		[this](int w, int h) { stage_->resize((uint32_t)w, (uint32_t)h); });
	connect(video_, &VideoWidget::repaintNeeded, this, [this] { stage_->requestRedraw(); });
	connect(video_, &VideoWidget::doubleClicked, this, &MainWindow::toggleFullscreen);

	applySoundDevice();
	engine_.setVolume(settings_.volume_percent);
	engine_.setMuted(settings_.muted);

	save_timer_.setSingleShot(true);
	save_timer_.setInterval(500);
	connect(&save_timer_, &QTimer::timeout, this, &MainWindow::saveNow);
	poll_timer_.setInterval(250);
	connect(&poll_timer_, &QTimer::timeout, this, &MainWindow::poll);
	poll_timer_.start();

	startCapture();
	if (settings_.always_on_top)
		setAlwaysOnTop(true);
}

MainWindow::~MainWindow()
{
	poll_timer_.stop();
	if (stage_)
		stage_->stop();
}

void MainWindow::buildMenus()
{
	QMenu *file = menuBar()->addMenu(tr("&File"));
	QAction *device_action = file->addAction(tr("Capture &Device..."));
	device_action->setObjectName(QStringLiteral("captureDevice"));
	device_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
	connect(device_action, &QAction::triggered, this, &MainWindow::chooseCaptureDevice);
	file->addSeparator();
	QAction *exit_action = file->addAction(tr("E&xit"));
	exit_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
	connect(exit_action, &QAction::triggered, this, &QWidget::close);

	QMenu *view = menuBar()->addMenu(tr("&View"));
	fullscreen_action_ = view->addAction(tr("&Fullscreen"));
	fullscreen_action_->setCheckable(true);
	fullscreen_action_->setShortcuts({QKeySequence(Qt::Key_F11), QKeySequence(Qt::ALT | Qt::Key_Return)});
	fullscreen_action_->setAutoRepeat(false); // holding the key must not flip it back and forth
	connect(fullscreen_action_, &QAction::triggered, this, &MainWindow::toggleFullscreen);

	on_top_action_ = view->addAction(tr("Always on &Top"));
	on_top_action_->setCheckable(true);
	on_top_action_->setChecked(settings_.always_on_top);
	connect(on_top_action_, &QAction::toggled, this, [this](bool on) {
		settings_.always_on_top = on;
		setAlwaysOnTop(on);
		scheduleSave();
	});

	view->addSeparator();
	const int zooms[3] = {50, 100, 200};
	const Qt::Key keys[3] = {Qt::Key_1, Qt::Key_2, Qt::Key_3};
	for (int i = 0; i < 3; ++i) {
		const int percent = zooms[i];
		QAction *zoom = view->addAction(tr("Zoom %1 %").arg(percent));
		zoom->setShortcut(QKeySequence(Qt::ALT | keys[i]));
		connect(zoom, &QAction::triggered, this, [this, percent] { setZoom(percent); });
	}

	view->addSeparator();
	aspect_action_ = view->addAction(tr("&Keep Aspect Ratio"));
	aspect_action_->setCheckable(true);
	aspect_action_->setChecked(settings_.keep_aspect);
	connect(aspect_action_, &QAction::toggled, this, [this](bool on) {
		settings_.keep_aspect = on;
		stage_->setKeepAspect(on);
		scheduleSave();
	});

	status_action_ = view->addAction(tr("Show &Status Bar"));
	status_action_->setCheckable(true);
	status_action_->setChecked(settings_.show_status_bar);
	connect(status_action_, &QAction::toggled, this, [this](bool on) {
		settings_.show_status_bar = on;
		if (!isFullScreen())
			statusBar()->setVisible(on);
		scheduleSave();
	});

	// F10 is taken from the menu bar on purpose; Alt still reaches the menu bar.
	QAction *announce_status = view->addAction(tr("&Announce Status"));
	announce_status->setObjectName(QStringLiteral("announceStatus"));
	announce_status->setShortcut(QKeySequence(Qt::Key_F10));
	connect(announce_status, &QAction::triggered, this, [this] { announceAlways(statusAnnouncement()); });

	QMenu *audio = menuBar()->addMenu(tr("&Audio"));
	QMenu *devices = audio->addMenu(tr("&Output Device"));
	devices->setObjectName(QStringLiteral("outputDevice"));
	connect(devices, &QMenu::aboutToShow, this, [this, devices] { rebuildOutputDevices(devices); });
	audio->addSeparator();
	QAction *volume_up = audio->addAction(tr("Volume &Up"));
	volume_up->setObjectName(QStringLiteral("volumeUp"));
	volume_up->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Up));
	connect(volume_up, &QAction::triggered, this, [this] { changeVolume(5); });
	QAction *volume_down = audio->addAction(tr("Volume &Down"));
	volume_down->setObjectName(QStringLiteral("volumeDown"));
	volume_down->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Down));
	connect(volume_down, &QAction::triggered, this, [this] { changeVolume(-5); });
	QAction *mute = audio->addAction(tr("&Mute"));
	mute->setObjectName(QStringLiteral("mute"));
	mute->setCheckable(true);
	mute->setChecked(settings_.muted);
	mute->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
	mute->setAutoRepeat(false); // holding Ctrl+M must not flip it back and forth
	connect(mute, &QAction::toggled, this, [this](bool on) {
		settings_.muted = on;
		engine_.setMuted(on);
		soundFeedback(on ? tr("Muted") : tr("Sound on, volume %1 %").arg(settings_.volume_percent));
		scheduleSave();
	});

	QMenu *help = menuBar()->addMenu(tr("&Help"));
	QAction *about = help->addAction(tr("&About"));
	connect(about, &QAction::triggered, this, [this] {
		QMessageBox::about(this, tr("About"),
				   tr("Yet Another Video Capture Utility %1\n\n"
				      "A live viewer for capture cards, built on the OBS Studio engine (libobs).\n\n"
				      "Licence: GNU General Public License, version 2 or later.")
					   .arg(QApplication::applicationVersion()));
	});
	QAction *log_folder = help->addAction(tr("Open &Log Folder"));
	connect(log_folder, &QAction::triggered, this,
		[this] { QDesktopServices::openUrl(QUrl::fromLocalFile(data_folder_)); });

	menus_ = {file, view, audio, help};
	// The menu bar is hidden in fullscreen; adding the actions to the window keeps their shortcuts alive.
	for (QMenu *menu : menus_)
		addActions(menu->actions());
}

void MainWindow::buildStatusBar()
{
	auto make = [this](const QString &description) {
		QLabel *label = new QLabel(this);
		label->setAccessibleDescription(description);
		statusBar()->addPermanentWidget(label);
		return label;
	};
	capture_label_ = make(tr("Capture device and format"));
	output_label_ = make(tr("Output rate"));
	framegen_label_ = make(tr("Frame generation"));
	api_label_ = make(tr("Renderer"));
	delay_label_ = make(tr("Delay from capture pickup to screen"));
	dropped_label_ = make(tr("Dropped frames"));
	framegen_label_->setText(QStringLiteral("Frame gen: off"));
}

void MainWindow::startCapture()
{
	// A new capture may lose its signal or come back with the same words as the last one.
	last_announcement_.clear();
	if (stack_->currentWidget() == message_) {
		// Say at once that something happens, also when a dead device is tried again.
		const QString starting = tr("Starting the capture...");
		message_->setText(starting);
		announce(starting);
	}

	// A restart always creates a new source, so no frame of the old one can follow.
	if (!test_pattern_ && engine_.hasSource())
		engine_.clearCapture();

	had_frames_ = false;
	signal_lost_ = false;
	baseline_taken_ = false;
	source_w_ = 0;
	source_h_ = 0;
	capture_clock_.start();
	canvas_changed_ms_ = 0;
	// Until poll() takes the real baseline, the dropped counter starts from here.
	const StatsSnapshot at_start = stage_ ? stage_->stats() : StatsSnapshot{};
	presented_at_start_ = at_start.presented;
	dropped_at_start_ = at_start.dropped;
	skipped_at_start_ = engine_.tap().skipped();

	if (test_pattern_) {
		settings_.device_id = QStringLiteral("test");
		settings_.device_name = QStringLiteral("YAVCU test pattern");
		settings_.resolution = QStringLiteral("640x360");
		settings_.frame_interval = 333333;
		engine_.setTestPattern(640, 360, 30);
		return;
	}

	if (settings_.device_id.isEmpty()) {
		// First start: the first device, 1920x1080 if offered (else its largest size), 30 fps.
		const CaptureOptions all = engine_.captureOptions({});
		if (all.devices.empty())
			return;
		// Disabled entries are the configured but unsupported ones: never pick them.
		const ListItem *device = nullptr;
		for (const ListItem &d : all.devices) {
			if (!d.disabled) {
				device = &d;
				break;
			}
		}
		if (!device)
			return;
		CaptureConfig config;
		config.device_id = device->value;
		std::vector<std::string> resolutions;
		for (const ListItem &r : engine_.captureOptions(config).resolutions)
			if (!r.disabled)
				resolutions.push_back(r.value);
		config.resolution = PickDefaultResolution(resolutions);
		std::vector<int64_t> intervals;
		if (!config.resolution.empty())
			for (const ListItem &r : engine_.captureOptions(config).frame_intervals)
				if (!r.disabled)
					intervals.push_back(r.int_value);
		if (intervals.empty()) {
			engine_.log("No enabled frame rate for " + (config.resolution.empty() ? std::string("any size")
												 : config.resolution) +
				    " on " + device->label + "; using the device default.");
			config.resolution.clear();
		}
		settings_.device_id = QString::fromStdString(config.device_id);
		settings_.device_name = QString::fromStdString(device->label);
		settings_.resolution = QString::fromStdString(config.resolution);
		settings_.frame_interval = PickDefaultInterval(intervals);
		scheduleSave();
	}
	engine_.setCapture(ToConfig(settings_));
}

void MainWindow::restartCaptureForCheck()
{
	startCapture();
}

void MainWindow::restartAsDeviceChangeForCheck()
{
	beginDeviceChange();
}

void MainWindow::beginDeviceChange()
{
	// The capture plugin opens the device later on its own thread, so the result is not known yet.
	change_pending_ = true;
	startCapture();
}

QString MainWindow::deviceChangeText() const
{
	QString text = tr("Capture device changed to %1, %2x%3")
			       .arg(settings_.device_name, QString::number(source_w_), QString::number(source_h_));
	const QString fps = QString::fromStdString(FpsText(shownInterval()));
	if (!fps.isEmpty())
		text += tr(" at %1 fps").arg(fps);
	return text;
}

qint64 MainWindow::shownInterval() const
{
	return settings_.resolution.isEmpty() ? 0 : settings_.frame_interval;
}

void MainWindow::chooseCaptureDevice()
{
	if (test_pattern_)
		return;
	DeviceDialog dialog(engine_, ToConfig(settings_), this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	const CaptureConfig chosen = dialog.config();
	if (chosen.device_id.empty())
		return;
	applyDeviceChoice(chosen, dialog.deviceName());
}

void MainWindow::chooseCaptureForCheck(const CaptureConfig &chosen, const QString &device_name)
{
	applyDeviceChoice(chosen, device_name);
}

void MainWindow::applyDeviceChoice(const CaptureConfig &chosen, const QString &device_name)
{
	settings_.device_id = QString::fromStdString(chosen.device_id);
	settings_.device_name = device_name;
	settings_.resolution = QString::fromStdString(chosen.resolution);
	settings_.frame_interval = chosen.frame_interval;
	settings_.video_format = chosen.video_format;
	settings_.use_custom_audio = chosen.use_custom_audio;
	settings_.audio_device_id = QString::fromStdString(chosen.audio_device_id);
	beginDeviceChange();
	scheduleSave();
}

void MainWindow::poll()
{
	uint32_t w = 0, h = 0;
	if (engine_.sourceSize(&w, &h) && (w != source_w_ || h != source_h_)) {
		source_w_ = w;
		source_h_ = h;
		engine_.setCanvasSize(w, h);
		canvas_changed_ms_ = capture_clock_.elapsed();
	}

	const StatsSnapshot s = stage_->stats();
	const qint64 since_start_ms = capture_clock_.elapsed();
	if (!baseline_taken_ && since_start_ms >= 250 && since_start_ms - canvas_changed_ms_ >= 250) {
		baseline_taken_ = true;
		presented_at_start_ = s.presented;
		dropped_at_start_ = s.dropped;
		skipped_at_start_ = engine_.tap().skipped();
	}
	const uint64_t now = NowNs();
	const bool presented_recently = s.last_present_ns != 0 && now > s.last_present_ns &&
					now - s.last_present_ns < 1'000'000'000ull;
	const bool flowing = baseline_taken_ && presented_recently && s.presented > presented_at_start_;
	if (flowing)
		had_frames_ = true;
	const std::string output_error = stage_ok_ ? stage_->lastError() : std::string();

	if (!stage_ok_) {
		showPicture(false, tr("The Direct3D 11 output could not start.\n%1").arg(stage_error_));
	} else if (!output_error.empty() && !presented_recently) {
		showPicture(false, tr("The Direct3D 11 output stopped and is being restarted.\n%1")
					   .arg(QString::fromStdString(output_error)));
	} else if (settings_.device_id.isEmpty()) {
		showPicture(false, tr("No capture device was found.\nConnect one, then choose File > Capture Device."));
	} else if (had_frames_) {
		if (change_pending_) {
			// The first frames of a device change: its result, with the real picture size, is said
			// instead of "Picture shown".
			change_pending_ = false;
			if (stack_->currentWidget() != video_)
				stack_->setCurrentWidget(video_);
			announceAlways(deviceChangeText());
		} else {
			showPicture(true);
		}
		// A signal lost later keeps the last picture; the capture field reads "no signal".
		if (!flowing && !signal_lost_) {
			signal_lost_ = true;
			announce(tr("Capture signal lost"));
		} else if (flowing && signal_lost_) {
			signal_lost_ = false;
			announce(tr("Picture restored"));
		}
	} else if (since_start_ms > 3000) {
		showPicture(false, tr("No picture from %1.\n"
				      "The device may be missing, in use by another program (such as OBS), "
				      "or have no signal.\nChoose File > Capture Device to try again.")
					   .arg(settings_.device_name));
		// This message is the result of a device change that shows no frame. startCapture() put
		// "Starting the capture..." on the message page or left the picture page, so showPicture()
		// announces it, also when the same failure text comes back after a retry.
		change_pending_ = false;
	}

	// Dropped since the capture last started: frames the output stage dropped plus frames the
	// frame tap picked up but could not publish.
	const quint64 dropped = (s.dropped - dropped_at_start_) + (engine_.tap().skipped() - skipped_at_start_);

	capture_label_->setText(QString::fromStdString(CaptureLabel(settings_.device_name.toStdString(),
								    flowing ? (int)source_w_ : 0,
								    flowing ? (int)source_h_ : 0, shownInterval())));
	output_label_->setText(QStringLiteral("Out %1 fps").arg(qRound(s.fps)));
	api_label_->setText(QString::fromLatin1(stage_->apiName()));
	delay_label_->setText(QStringLiteral("Delay %1 ms").arg(s.delay_ms, 0, 'f', 1));
	dropped_label_->setText(QStringLiteral("Dropped %1").arg(dropped));
}

void MainWindow::showPicture(bool picture, const QString &message)
{
	if (picture) {
		if (stack_->currentWidget() != video_) {
			stack_->setCurrentWidget(video_);
			last_announcement_.clear(); // the message is gone: the same message may come back
			// Also the first picture after the start: it tells a screen reader user the capture works.
			announce(tr("Picture shown"));
		}
		return;
	}
	const bool changed = message_->text() != message || stack_->currentWidget() != message_;
	if (message_->text() != message)
		message_->setText(message);
	if (stack_->currentWidget() != message_)
		stack_->setCurrentWidget(message_);
	if (changed)
		announce(message);
}

void MainWindow::announce(const QString &text)
{
	if (text == last_announcement_)
		return;
	last_announcement_ = text;
	QAccessibleAnnouncementEvent event(this, text);
	QAccessible::updateAccessibility(&event);
}

void MainWindow::announceAlways(const QString &text)
{
	last_announcement_.clear();
	announce(text);
}

void MainWindow::soundFeedback(const QString &text)
{
	statusBar()->showMessage(text, 2000);
	announceAlways(text); // also a repeat, such as Volume Up at 100 %
}

void MainWindow::applySoundDevice()
{
	// "default" is resolved to the Windows default device when the source's monitor is created; libobs
	// does not list it. A saved device that is no longer present falls back to it.
	std::vector<std::string> listed;
	for (const AudioDevice &device : engine_.monitorDevices())
		listed.push_back(device.id);
	const SoundDevice chosen = ResolveSoundDevice(listed, settings_.monitor_id.toStdString(),
						      settings_.monitor_name.toStdString());
	settings_.monitor_id = QString::fromStdString(chosen.id);
	settings_.monitor_name = QString::fromStdString(chosen.name);
	engine_.setMonitorDevice(chosen.name, chosen.id);
}

void MainWindow::rebuildOutputDevices(QMenu *menu)
{
	menu->clear();
	qDeleteAll(menu->findChildren<QActionGroup *>(Qt::FindDirectChildrenOnly));
	const std::vector<AudioDevice> listed = engine_.monitorDevices();
	if (listed.empty()) {
		menu->addAction(tr("No sound output device"))->setEnabled(false);
		return;
	}
	QList<AudioDevice> entries = {{tr("Default").toStdString(), "default"}};
	for (const AudioDevice &device : listed)
		entries << device;
	QActionGroup *group = new QActionGroup(menu);
	group->setExclusive(true);
	for (const AudioDevice &device : entries) {
		const QString name = QString::fromStdString(device.name);
		const QString id = QString::fromStdString(device.id);
		// "&&" keeps an ampersand in a device name from becoming a mnemonic; the accessible name stays the name.
		QAction *action = menu->addAction(QString(name).replace(QLatin1Char('&'), QStringLiteral("&&")));
		action->setCheckable(true);
		action->setChecked(id == settings_.monitor_id);
		group->addAction(action);
		connect(action, &QAction::triggered, this, [this, name, id] {
			settings_.monitor_name = name;
			settings_.monitor_id = id;
			engine_.setMonitorDevice(name.toStdString(), id.toStdString());
			announceAlways(tr("Sound output: %1").arg(name));
			scheduleSave();
		});
	}
}

void MainWindow::changeVolume(int delta)
{
	settings_.volume_percent = qBound(0, settings_.volume_percent + delta, 100);
	engine_.setVolume(settings_.volume_percent);
	soundFeedback(settings_.muted ? tr("Volume %1 %, muted").arg(settings_.volume_percent)
				      : tr("Volume %1 %").arg(settings_.volume_percent));
	scheduleSave();
}

QString MainWindow::statusAnnouncement() const
{
	return statusTexts().join(QStringLiteral(", "));
}

void MainWindow::toggleFullscreen()
{
	if (isFullScreen()) {
		if (was_maximized_)
			showMaximized();
		else
			showNormal();
		menuBar()->show();
		statusBar()->setVisible(settings_.show_status_bar);
	} else {
		was_maximized_ = isMaximized();
		menuBar()->hide();
		statusBar()->hide();
		showFullScreen();
	}
	fullscreen_action_->setChecked(isFullScreen());
}

void MainWindow::setAlwaysOnTop(bool on)
{
	// Qt's window flag would recreate the native windows and invalidate the swap chain.
	SetWindowPos(reinterpret_cast<HWND>(winId()), on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
		     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void MainWindow::setZoom(int percent)
{
	if (!source_w_ || !source_h_ || isFullScreen() || isMaximized())
		return;
	const Size zoomed = ZoomedSize((int)source_w_, (int)source_h_, percent);
	const qreal ratio = devicePixelRatioF();
	const QSize target(qRound(zoomed.w / ratio), qRound(zoomed.h / ratio));
	resize(size() + (target - stack_->size()));
}

void MainWindow::showNotice(const QString &text)
{
	statusBar()->showMessage(text, 10000);
}

QStringList MainWindow::menuTitles() const
{
	QStringList titles;
	for (QMenu *menu : menus_)
		titles << menu->title().remove(QLatin1Char('&'));
	return titles;
}

QStringList MainWindow::statusTexts() const
{
	return {capture_label_->text(), output_label_->text(), framegen_label_->text(),
		api_label_->text(),     delay_label_->text(),  dropped_label_->text()};
}

StatsSnapshot MainWindow::stats() const
{
	return stage_->stats();
}

void MainWindow::scheduleSave()
{
	save_timer_.start();
}

void MainWindow::saveNow()
{
	if (test_pattern_ || settings_path_.isEmpty())
		return;
	if (!isFullScreen())
		settings_.window_geometry = saveGeometry();
	if (!SaveSettings(settings_path_, settings_) && !save_failure_shown_) {
		save_failure_shown_ = true;
		const QString notice = tr("The settings could not be saved.");
		showNotice(notice);
		announce(notice);
	}
}

void MainWindow::closeEvent(QCloseEvent *event)
{
	poll_timer_.stop();
	save_timer_.stop();
	saveNow();
	stage_->stop();
	engine_.clearCapture();
	event->accept();
}

void MainWindow::contextMenuEvent(QContextMenuEvent *event)
{
	QMenu menu(this);
	for (QMenu *top : menus_)
		menu.addMenu(top);
	menu.exec(event->globalPos());
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && isFullScreen()) {
		toggleFullscreen();
		return;
	}
	QMainWindow::keyPressEvent(event);
}
