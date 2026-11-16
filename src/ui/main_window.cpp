// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/main_window.h"
#include <windows.h>
#include <QAccessibilityHints>
#include <QAccessible>
#include <QAccessibleWidget>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDataStream>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QImage>
#include <QImageWriter>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QScreen>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleHints>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>
#include "app/capture_choice.h"
#include "core/adaptive.h"
#include "core/capture_defaults.h"
#include "core/capture_text.h"
#include "core/clock.h"
#include "core/crop.h"
#include "core/display_choice.h"
#include "core/frame_message.h"
#include "core/geometry.h"
#include "core/screenshot.h"
#include "core/sound_device.h"
#include "core/status_text.h"
#include "output/monitor.h"
#include "engine/engine.h"
#include "output/d3d11_presenter.h"
#include "output/output_stage.h"
#include "ui/crop_dialog.h"
#include "ui/device_dialog.h"
#include "ui/flow_layout.h"
#include "ui/key_capture_dialog.h"
#include "ui/scale_factor_dialog.h"
#include "ui/settings_dialog.h"
#include "ui/sharpness_dialog.h"
#include "ui/sync_offset_dialog.h"
#include "ui/target_frame_rate_dialog.h"
#include "ui/theme.h"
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

// The frame rectangle a saveGeometry() blob holds. Qt's format starts with the magic number
// 0x1D9D0CB, a major and a minor version, then the frame geometry (QDataStream version Qt_4_0).
// Read here so a saved position can be judged before restoreGeometry, which itself moves a window
// that would be lost onto a screen, keeping its size.
static bool SavedFrame(const QByteArray &geometry, QRect *frame)
{
	QDataStream stream(geometry);
	stream.setVersion(QDataStream::Qt_4_0);
	quint32 magic = 0;
	quint16 major = 0, minor = 0;
	stream >> magic >> major >> minor >> *frame;
	return stream.status() == QDataStream::Ok && magic == 0x1D9D0CB && major >= 1;
}

// True when less than half of the rectangle lies on the screens.
static bool MostlyOffScreen(const QRect &rect)
{
	const qint64 area = (qint64)rect.width() * rect.height();
	if (area <= 0)
		return true;
	qint64 on_screens = 0;
	for (const QScreen *screen : QGuiApplication::screens()) {
		const QRect part = rect.intersected(screen->geometry());
		on_screens += (qint64)part.width() * part.height();
	}
	return on_screens * 2 < area;
}

static yavcu::Rect ToRect(const QRect &rect)
{
	return {rect.x(), rect.y(), rect.width(), rect.height()};
}

// A key text from the settings: the same key in Qt's portable text when it is one key that may be an action's key, else
// empty with *readable false. An empty text is no key and reads fine.
static QString ReadKeyText(const QString &text, bool *readable)
{
	*readable = true;
	if (text.trimmed().isEmpty())
		return QString();
	const QKeySequence sequence = QKeySequence::fromString(text, QKeySequence::PortableText);
	if (sequence.count() != 1 || !KeyCaptureDialog::Accepts(sequence[0])) {
		*readable = false;
		return QString();
	}
	return sequence.toString(QKeySequence::PortableText);
}

// The screen the preference names; null when the preference is automatic. A missing Display 2 is the
// primary screen (see PreferredDisplayIndex).
static QScreen *PreferredScreen(int preferred)
{
	const QList<QScreen *> screens = QGuiApplication::screens();
	const int index = yavcu::PreferredDisplayIndex(preferred, (int)screens.size(),
						       (int)screens.indexOf(QGuiApplication::primaryScreen()));
	return index >= 0 ? screens[index] : nullptr;
}

namespace {

// The accessible interface of this window's status bar. It is the status bar's usual one (role StatusBar,
// the six fields as children) except for the name: that is the window's status bar readout, the current
// message and then, while the advanced bar is on, its twelve figures. A screen reader's "read status bar"
// command finds the status bar object and reads its name and its children, so this is how the figures
// reach it. The name is worked out when asked; no event announces a change of it.
class StatusBarAccessible : public QAccessibleWidget {
public:
	explicit StatusBarAccessible(QStatusBar *bar) : QAccessibleWidget(bar, QAccessible::StatusBar) {}

	QString text(QAccessible::Text text) const override
	{
		if (text == QAccessible::Name) {
			const MainWindow *window = qobject_cast<const MainWindow *>(widget()->parentWidget());
			return window ? window->statusBarReadout() : QString();
		}
		return QAccessibleWidget::text(text);
	}
};

// Qt asks the factories newest first, so this one comes before the one that makes the usual interface of
// a QStatusBar. Only the status bar of a MainWindow is taken.
QAccessibleInterface *StatusBarFactory(const QString &class_name, QObject *object)
{
	if (class_name != QLatin1String("QStatusBar") || !object || !object->isWidgetType())
		return nullptr;
	QStatusBar *bar = static_cast<QStatusBar *>(object);
	return qobject_cast<MainWindow *>(bar->parentWidget()) ? new StatusBarAccessible(bar) : nullptr;
}

} // namespace

MainWindow::MainWindow(Engine &engine, const Settings &settings, const QString &settings_path,
		       const QString &data_folder, bool test_pattern, bool show_without_activating)
	: engine_(engine),
	  settings_(settings),
	  settings_path_(settings_path),
	  data_folder_(data_folder),
	  test_pattern_(test_pattern),
	  checks_only_(show_without_activating)
{
	setWindowTitle(QStringLiteral("Yet Another Video Capture Utility"));
	// A screenshot key that is not one key (a hand-edited file) reads as its default, and the log says so.
	{
		struct Key {
			QString *text;
			const char *name;
			const char *fallback;
		};
		for (const Key &key : {Key{&settings_.key_screenshot_raw, "screenshot_raw", yavcu::kDefaultKeyRaw},
				       Key{&settings_.key_screenshot_processed, "screenshot_processed", yavcu::kDefaultKeyProcessed},
				       Key{&settings_.key_screenshot_both, "screenshot_both", yavcu::kDefaultKeyBoth}}) {
			bool readable = false;
			const QString text = ReadKeyText(*key.text, &readable);
			if (!readable) {
				logWarning(QStringLiteral("The key \"%1\" for %2 in the settings is not a key that can be used; the default %3 "
							  "is used.")
						   .arg(*key.text, QString::fromLatin1(key.name), QString::fromLatin1(key.fallback)));
				*key.text = QString::fromLatin1(key.fallback);
			} else {
				*key.text = text;
			}
		}
	}
	// Before the status bar exists, so no accessible interface of it was made the usual way (installing
	// the same factory again does nothing).
	QAccessible::installFactory(&StatusBarFactory);
	// Qt reads this when it creates the native window, which happens below (the output stage needs the
	// picture's handle); set later it would not apply to the first show.
	if (show_without_activating)
		setAttribute(Qt::WA_ShowWithoutActivating);

	// The central widget holds the picture stack and, below it, the advanced status bar (added in
	// buildAdvancedStatusBar). It is made the central widget here, before the video widget's native
	// window is created for the output stage, so no native window is reparented later.
	QWidget *central = new QWidget(this);
	QVBoxLayout *central_layout = new QVBoxLayout(central);
	central_layout->setContentsMargins(0, 0, 0, 0);
	central_layout->setSpacing(0);
	stack_ = new QStackedWidget(central);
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
	// The focus moves to the picture when it is shown (see showPicture). Its native window stays the
	// same: the swap chain is bound to it.
	video_->setFocusPolicy(Qt::ClickFocus);
	stack_->addWidget(message_);
	stack_->addWidget(video_);
	central_layout->addWidget(stack_, 1);
	setCentralWidget(central);
	focusCurrentPage(); // the message page is shown first

	buildMenus();
	checkScreenshotKeys();
	buildStatusBar();
	buildAdvancedStatusBar();
	statusBar()->setVisible(settings_.show_status_bar);
	// The theme was applied before this window (ApplyTheme); Windows high contrast is asked again when
	// the system's settings change: Qt's signals here, the window messages in nativeEvent. Queued, so
	// the theme is never switched inside Qt's own handling of the change.
	high_contrast_ = HighContrastInEffect();
	updateDarkModeAction();
	connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &MainWindow::checkHighContrast,
		Qt::QueuedConnection);
	connect(QGuiApplication::styleHints()->accessibility(), &QAccessibilityHints::contrastPreferenceChanged, this,
		&MainWindow::checkHighContrast, Qt::QueuedConnection);

	// The saved geometry is restored before the native window exists (created below for the output
	// stage), as Qt expects; one that lies mostly outside every screen is not used.
	QRect saved_frame;
	geometry_restored_ = !settings_.window_geometry.isEmpty() && SavedFrame(settings_.window_geometry, &saved_frame) &&
			     !MostlyOffScreen(saved_frame) && restoreGeometry(settings_.window_geometry) &&
			     !MostlyOffScreen(geometry());
	// A preferred display always wins over where the window was last.
	QScreen *preferred_screen = PreferredScreen(settings_.preferred_display);
	if (preferred_screen) {
		engine_.log("preferred display " + std::to_string(settings_.preferred_display) + ": " +
			    preferred_screen->name().toStdString());
	}

	stage_ = std::make_unique<OutputStage>(engine_.frames(), std::make_unique<D3D11Presenter>());
	stage_->setLog([&engine](const std::string &text) { engine.log(text); });
	std::string error;
	stage_ok_ = stage_->start(reinterpret_cast<void *>(video_->winId()), &error);
	stage_error_ = QString::fromStdString(error);
	stage_->setKeepAspect(settings_.keep_aspect);
	stage_->setVsync(settings_.vsync);
	stage_->setCrop(crop());
	stage_->setScaling(ScalingChoiceOf(settings_));
	connect(video_, &VideoWidget::pixelSizeChanged, this,
		[this](int w, int h) { stage_->resize((uint32_t)w, (uint32_t)h); });
	connect(video_, &VideoWidget::repaintNeeded, this, [this] { stage_->requestRedraw(); });
	connect(video_, &VideoWidget::doubleClicked, this, &MainWindow::toggleFullscreen);

	// The default size needs the window's screen and its frame size: after the output stage took the
	// picture's window handle, so the native window exists.
	if (!geometry_restored_)
		applyDefaultGeometry(preferred_screen); // null: the window's own screen, as before
	else if (preferred_screen)
		moveToScreen(preferred_screen, saved_frame);

	applySoundDevice();
	engine_.setVolume(settings_.volume_percent);
	engine_.setMuted(settings_.muted);
	engine_.setAudioDelayMs(settings_.audio_sync_offset_ms);
	applied_audio_delay_ms_ = settings_.audio_sync_offset_ms;

	save_timer_.setSingleShot(true);
	save_timer_.setInterval(500);
	connect(&save_timer_, &QTimer::timeout, this, &MainWindow::saveNow);
	poll_timer_.setInterval(250);
	connect(&poll_timer_, &QTimer::timeout, this, &MainWindow::poll);
	poll_timer_.start();
	if (settings_.advanced_status_bar)
		startAdvancedCycle();

	startCapture();
	updateFrameGeneration();
	// The cheap figures at once, not at the first poll.
	if (settings_.advanced_status_bar)
		updateAdvancedStatus(stage_->stats(), engine_.frames().loss().late);
	if (settings_.always_on_top)
		setAlwaysOnTop(true);
	// Writes the file soon after the start: a migration or a first start creates yavcu.ini at once, and a
	// folder that cannot be written is found (and said) now, not at the first change.
	if (!test_pattern_)
		scheduleSave();
}

MainWindow::~MainWindow()
{
	poll_timer_.stop();
	advanced_timer_.stop();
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
	QAction *settings_action = file->addAction(tr("Se&ttings..."));
	settings_action->setObjectName(QStringLiteral("settings"));
	connect(settings_action, &QAction::triggered, this, [this] {
		SettingsDialog dialog(screenshotKeys(), shortcutUses(), this);
		if (dialog.exec() != QDialog::Accepted)
			return;
		applyScreenshotKeys(dialog.keys());
	});
	file->addSeparator();
	QAction *exit_action = file->addAction(tr("E&xit"));
	exit_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
	connect(exit_action, &QAction::triggered, this, &QWidget::close);

	QMenu *view = menuBar()->addMenu(tr("&View"));
	fullscreen_action_ = view->addAction(tr("&Fullscreen"));
	fullscreen_action_->setObjectName(QStringLiteral("fullscreen"));
	fullscreen_action_->setCheckable(true);
	fullscreen_action_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Return)); // F11 is Take Screenshot (Raw)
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
		zoom->setObjectName(QStringLiteral("zoom%1").arg(percent));
		zoom->setShortcut(QKeySequence(Qt::ALT | keys[i]));
		connect(zoom, &QAction::triggered, this, [this, percent] { setZoom(percent); });
	}

	view->addSeparator();
	status_action_ = view->addAction(tr("Show &Status Bar"));
	status_action_->setCheckable(true);
	status_action_->setChecked(settings_.show_status_bar);
	connect(status_action_, &QAction::toggled, this, [this](bool on) {
		settings_.show_status_bar = on;
		if (!isFullScreen())
			statusBar()->setVisible(on);
		scheduleSave();
	});

	advanced_action_ = view->addAction(tr("&Advanced Status Bar"));
	advanced_action_->setObjectName(QStringLiteral("advancedStatus"));
	advanced_action_->setCheckable(true);
	advanced_action_->setChecked(settings_.advanced_status_bar);
	connect(advanced_action_, &QAction::toggled, this, [this](bool on) {
		settings_.advanced_status_bar = on;
		if (!isFullScreen())
			advanced_bar_->setVisible(on);
		if (on) {
			startAdvancedCycle();
			updateAdvancedStatus(stage_->stats(), engine_.frames().loss().late);
		} else {
			stopAdvancedCycle();
		}
		feedback(on ? tr("Advanced status bar on") : tr("Advanced status bar off"));
		scheduleSave();
	});

	dark_action_ = view->addAction(tr("&Dark Mode"));
	dark_action_->setObjectName(QStringLiteral("darkMode"));
	dark_action_->setCheckable(true);
	dark_action_->setChecked(settings_.dark_mode);
	dark_action_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D));
	dark_action_->setAutoRepeat(false); // holding the keys must not flip it back and forth
	connect(dark_action_, &QAction::toggled, this, [this](bool on) {
		settings_.dark_mode = on;
		ApplyTheme(on); // every open window follows at once
		feedback(on ? tr("Dark mode on") : tr("Dark mode off"));
		scheduleSave();
	});

	QMenu *display_menu = view->addMenu(tr("Preferred D&isplay"));
	display_menu->setObjectName(QStringLiteral("preferredDisplay"));
	QActionGroup *display_group = new QActionGroup(display_menu);
	display_group->setExclusive(true);
	const QString display_names[3] = {tr("&Automatic"), tr("Display &1 (primary)"), tr("Display &2")};
	for (int i = 0; i < 3; ++i) {
		QAction *choice = display_menu->addAction(display_names[i]);
		choice->setObjectName(QStringLiteral("preferredDisplay%1").arg(i));
		choice->setCheckable(true);
		display_group->addAction(choice);
		choice->setChecked(settings_.preferred_display == i);
		connect(choice, &QAction::triggered, this, [this, i] {
			settings_.preferred_display = i;
			// The window follows the choice at once; Automatic leaves it where it is.
			const bool there = i != 0 && showOnPreferredDisplay();
			feedback(i == 0 ? tr("Preferred display automatic")
				: there ? tr("Preferred display %1").arg(i)
					: tr("Preferred display %1, used at the next start").arg(i));
			scheduleSave();
		});
	}

	// The screenshots: their keys come from the settings and work in fullscreen (the actions are added to the window
	// below, with the others).
	view->addSeparator();
	const QString shot_titles[3] = {tr("Take Screenshot (&Raw)"), tr("Take Screenshot (&Processed)"),
					tr("Take Screenshot (&Both)")};
	const char *shot_objects[3] = {"screenshotRaw", "screenshotProcessed", "screenshotBoth"};
	const QString shot_keys[3] = {settings_.key_screenshot_raw, settings_.key_screenshot_processed,
				      settings_.key_screenshot_both};
	const bool shot_raw[3] = {true, false, true};
	const bool shot_processed[3] = {false, true, true};
	for (int i = 0; i < 3; ++i) {
		QAction *shot = view->addAction(shot_titles[i]);
		shot->setObjectName(QString::fromLatin1(shot_objects[i]));
		if (!shot_keys[i].isEmpty())
			shot->setShortcut(QKeySequence::fromString(shot_keys[i], QKeySequence::PortableText));
		shot->setAutoRepeat(false); // holding the key must not take one screenshot after another
		screenshot_actions_[i] = shot;
		const bool raw = shot_raw[i], processed = shot_processed[i];
		connect(shot, &QAction::triggered, this, [this, raw, processed] { takeScreenshot(raw, processed); });
	}

	QMenu *video = menuBar()->addMenu(tr("Vi&deo"));
	video->setObjectName(QStringLiteral("videoMenu"));
	QMenu *framegen_menu = video->addMenu(tr("Frame &Generation"));
	framegen_menu->setObjectName(QStringLiteral("frameGen"));
	QActionGroup *framegen_group = new QActionGroup(framegen_menu);
	framegen_group->setExclusive(true);
	const QString framegen_names[3] = {tr("&Off"), tr("&Auto (x2 when the capture is at most half the monitor rate)"),
					   tr("Always &x2")};
	const FrameGenMode framegen_modes[3] = {FrameGenMode::Off, FrameGenMode::Auto, FrameGenMode::Always};
	for (int i = 0; i < 3; ++i) {
		QAction *choice = framegen_menu->addAction(framegen_names[i]);
		choice->setObjectName(QStringLiteral("frameGen%1").arg(i));
		choice->setCheckable(true);
		framegen_group->addAction(choice);
		choice->setChecked(settings_.framegen_mode == framegen_modes[i]);
		const FrameGenMode mode = framegen_modes[i];
		connect(choice, &QAction::triggered, this, [this, mode] { applyFrameGenMode(mode); });
	}
	QAction *adaptive = framegen_menu->addAction(tr("A&daptive (to the target frame rate)"));
	adaptive->setObjectName(QStringLiteral("frameGen3"));
	adaptive->setCheckable(true);
	framegen_group->addAction(adaptive);
	adaptive->setChecked(settings_.framegen_mode == FrameGenMode::Adaptive);
	adaptive->setStatusTip(tr("The program's own frame generator shows the game at the target frame rate, a game frame later."));
	connect(adaptive, &QAction::triggered, this, [this] { applyFrameGenMode(FrameGenMode::Adaptive); });
	framegen_menu->addSeparator();
	QAction *target = framegen_menu->addAction(tr("&Target Frame Rate..."));
	target->setObjectName(QStringLiteral("targetFrameRate"));
	target->setStatusTip(tr("Choose the frame rate Adaptive frame generation shows."));
	connect(target, &QAction::triggered, this, [this] {
		TargetFrameRateDialog dialog(settings_.framegen_target_fps, this);
		if (dialog.exec() != QDialog::Accepted || dialog.targetFps() == settings_.framegen_target_fps)
			return;
		applyTargetFps(dialog.targetFps());
	});

	aspect_action_ = video->addAction(tr("&Keep Aspect Ratio"));
	aspect_action_->setObjectName(QStringLiteral("keepAspect"));
	aspect_action_->setCheckable(true);
	aspect_action_->setChecked(settings_.keep_aspect);
	connect(aspect_action_, &QAction::toggled, this, [this](bool on) {
		settings_.keep_aspect = on;
		stage_->setKeepAspect(on);
		scheduleSave();
	});

	QAction *vsync = video->addAction(tr("&VSync"));
	vsync->setObjectName(QStringLiteral("vsync"));
	vsync->setCheckable(true);
	vsync->setChecked(settings_.vsync);
	vsync->setStatusTip(tr("Present with the monitor's refresh. Frame generation always uses it."));
	connect(vsync, &QAction::toggled, this, [this](bool on) {
		settings_.vsync = on;
		stage_->setVsync(on);
		feedback(on ? tr("VSync on") : tr("VSync off"));
		scheduleSave();
		if (!on && settings_.framegen_mode != FrameGenMode::Off)
			showFrameGenVsyncNoticeOnce();
	});

	QAction *crop_action = video->addAction(tr("&Crop..."));
	crop_action->setObjectName(QStringLiteral("crop"));
	connect(crop_action, &QAction::triggered, this, [this] {
		CropDialog dialog(crop(), sourceSize(), this);
		if (dialog.exec() != QDialog::Accepted || dialog.crop() == crop())
			return;
		applyCrop(dialog.crop());
	});

	QMenu *scaling_menu = video->addMenu(tr("&Scaling"));
	scaling_menu->setObjectName(QStringLiteral("scaling"));
	QActionGroup *scaling_group = new QActionGroup(scaling_menu);
	scaling_group->setExclusive(true);
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const ScalingFilter filter = FilterAt(i);
		QAction *choice = scaling_menu->addAction(QString::fromLatin1(FilterInfo(filter).menu_text));
		choice->setObjectName(QStringLiteral("scaling%1").arg(i));
		choice->setCheckable(true);
		scaling_group->addAction(choice);
		choice->setChecked(settings_.scaling == filter);
		connect(choice, &QAction::triggered, this, [this, filter] { applyScalingFilter(filter); });
	}
	scaling_menu->addSeparator();
	sharpness_action_ = scaling_menu->addAction(tr("S&harpness..."));
	sharpness_action_->setObjectName(QStringLiteral("sharpness"));
	connect(sharpness_action_, &QAction::triggered, this, [this] {
		const int current = SharpnessOf(settings_, settings_.scaling);
		if (current < 0)
			return;
		SharpnessDialog dialog(current, QString::fromLatin1(FilterInfo(settings_.scaling).name), this);
		if (dialog.exec() != QDialog::Accepted || dialog.sharpness() == current)
			return;
		applySharpness(dialog.sharpness());
	});
	QAction *scale_factor = scaling_menu->addAction(tr("Scale Fac&tor..."));
	scale_factor->setObjectName(QStringLiteral("scaleFactor"));
	connect(scale_factor, &QAction::triggered, this, [this] {
		ScaleFactorDialog dialog(settings_.scale_mode, settings_.scale_percent, this);
		if (dialog.exec() != QDialog::Accepted)
			return;
		const bool same = dialog.mode() == settings_.scale_mode &&
				  (dialog.mode() == ScaleMode::Fit || dialog.percent() == settings_.scale_percent);
		if (!same)
			applyScaleFactor(dialog.mode(), dialog.percent());
	});
	updateSharpnessAction();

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
		feedback(on ? tr("Muted") : tr("Sound on, volume %1 %").arg(settings_.volume_percent));
		scheduleSave();
	});

	audio->addSeparator();
	QAction *sync_offset = audio->addAction(tr("&Sync Offset..."));
	sync_offset->setObjectName(QStringLiteral("syncOffset"));
	connect(sync_offset, &QAction::triggered, this, [this] {
		SyncOffsetDialog dialog(settings_.audio_sync_offset_ms, this);
		if (dialog.exec() != QDialog::Accepted || dialog.offsetMs() == settings_.audio_sync_offset_ms)
			return;
		settings_.audio_sync_offset_ms = dialog.offsetMs();
		applyAudioDelay(true);
		feedback(tr("Sync offset %1 ms").arg(settings_.audio_sync_offset_ms));
		scheduleSave();
	});

	QMenu *help = menuBar()->addMenu(tr("&Help"));
	QAction *about = help->addAction(tr("&About"));
	connect(about, &QAction::triggered, this, [this] {
		QMessageBox::about(this, tr("About"),
				   tr("Yet Another Video Capture Utility %1\n\n"
				      "A live viewer for capture cards, built on the OBS Studio engine (libobs).\n\n"
				      "Licence: GNU General Public License, version 2 or later.\n\n"
				      "Contains code from AMD FidelityFX FSR 1 and CAS (MIT licence), NVIDIA Image Scaling (MIT licence), "
				      "Qualcomm Snapdragon Game Super Resolution (BSD 3-clause licence), Anime4K by bloc97 (MIT licence) "
				      "and xBR by Hyllian (MIT licence). Their licence texts are in the folder third-party-licences "
				      "beside the program.")
					   .arg(QApplication::applicationVersion()));
	});
	QAction *log_folder = help->addAction(tr("Open &Log Folder"));
	connect(log_folder, &QAction::triggered, this,
		[this] { QDesktopServices::openUrl(QUrl::fromLocalFile(data_folder_)); });

	menus_ = {file, view, video, audio, help};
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
	// The capture field is a normal status bar widget, the others are permanent: QStatusBar hides
	// normal widgets while a temporary message shows, so a message such as "Muted" gets the capture
	// field's room and is shown in full. statusTexts() still reads it while it is hidden.
	capture_label_ = new QLabel(this);
	capture_label_->setAccessibleDescription(tr("Capture device and format"));
	statusBar()->addWidget(capture_label_, 1);
	output_label_ = make(tr("Output rate"));
	framegen_label_ = make(tr("Frame generation"));
	api_label_ = make(tr("Renderer"));
	delay_label_ = make(tr("Delay from capture pickup to screen"));
	dropped_label_ = make(tr("Dropped frames"));
	framegen_label_->setText(QStringLiteral("Frame gen: off"));
}

// The advanced status bar: a frame below the picture, one label per figure, in a layout that wraps onto
// more rows in a narrow window, so every figure stays visible. The frame takes its height from the
// picture area. The user cannot move it, and its own context menu is prevented; View > Advanced Status
// Bar is the one way to show and hide it.
void MainWindow::buildAdvancedStatusBar()
{
	advanced_bar_ = new QFrame(centralWidget());
	advanced_bar_->setObjectName(QStringLiteral("advancedStatusBar"));
	// A screen reader's "read status bar" command finds the status bar at the bottom of the window; the
	// figures reach it through that object's name (StatusBarAccessible). This name is for object navigation.
	advanced_bar_->setAccessibleName(tr("Advanced status bar"));
	advanced_bar_->setContextMenuPolicy(Qt::PreventContextMenu);
	advanced_bar_->setFocusPolicy(Qt::NoFocus);
	QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Minimum);
	policy.setHeightForWidth(true);
	advanced_bar_->setSizePolicy(policy);
	FlowLayout *flow = new FlowLayout(advanced_bar_);
	// Each label is as wide as the widest text it can show (the figures are clamped to 9999; the counts
	// and the scale are given five digits), so a changing figure neither moves the others nor changes the
	// number of rows.
	auto make = [this, flow](const QString &text, const QString &widest, const QString &description) {
		QLabel *label = new QLabel(text, advanced_bar_);
		label->setAccessibleDescription(description);
		label->setMinimumWidth(label->fontMetrics().horizontalAdvance(widest));
		flow->addWidget(label);
		return label;
	};
	adv_to_screen_ = make(QStringLiteral("To screen --"), QStringLiteral("To screen 9999 ms"),
			      tr("Time from capture pickup to the monitor, last 2 seconds"));
	adv_jitter_ = make(QStringLiteral("Jitter --"), QStringLiteral("Jitter 9999.9 ms"),
			   tr("Spread of the time between frames on the monitor, last 2 seconds"));
	adv_rate_ = make(QStringLiteral("In --"), QStringLiteral("In 9999.99 fps"),
			 tr("Frame rate of the source, from the capture timestamps"));
	adv_monitor_ = make(QStringLiteral("Monitor --"), QStringLiteral("Monitor 9999 Hz"),
			    tr("Refresh rate of the monitor the window is on"));
	adv_scale_ = make(QStringLiteral("Scale --"), QStringLiteral("Scale 99999 %"),
			  tr("Shown picture width against the captured width"));
	adv_gen_ = make(QStringLiteral("Gen off"), QStringLiteral("Gen 9999 to 9999 fps 9999.9 ms"),
			tr("Time the frame generator takes per frame; with Adaptive, the game's real rate and the rate shown first"));
	adv_audio_ = make(QStringLiteral("Audio 0 ms"), QStringLiteral("Audio +1000 ms"), tr("Delay applied to the sound"));
	adv_vsync_ = make(QStringLiteral("VSync on"), QStringLiteral("VSync on (frame gen)"), tr("Presenting with VSync"));
	adv_crop_ = make(QStringLiteral("Crop off"), QStringLiteral("Crop T9999 B9999 L9999 R9999"),
			 tr("Pixels cropped from each edge"));
	adv_late_ = make(QStringLiteral("Late 0"), QStringLiteral("Late 99999"),
			 tr("Frames whose copy arrived late since the capture started"));
	adv_unseen_ = make(QString::fromStdString(UnseenText(0, 0)), QStringLiteral("Unseen 99999"),
			   tr("Presents whose time on the screen could not be measured, last 2 seconds"));
	// The widest Filter text: every short name with the widest time.
	QString widest_filter;
	int widest_advance = -1;
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const QString text = QString::fromStdString(FilterText(FilterAt(i), 9999.9, 1));
		const int advance = fontMetrics().horizontalAdvance(text);
		if (advance > widest_advance) {
			widest_advance = advance;
			widest_filter = text;
		}
	}
	adv_filter_ = make(QString::fromStdString(FilterText(ScalingFilter::Bilinear, 0.0, 0)), widest_filter,
			   tr("Scaling filter in use and its graphics-card time per present"));
	static_cast<QVBoxLayout *>(centralWidget()->layout())->addWidget(advanced_bar_);
	advanced_bar_->setVisible(settings_.advanced_status_bar);
	advanced_timer_.setInterval(2000);
	connect(&advanced_timer_, &QTimer::timeout, this, &MainWindow::readAdvancedDisplayFigures);
}

void MainWindow::startAdvancedCycle()
{
	// Not in fullscreen, where the bar is hidden: leaving fullscreen starts the cycle again.
	if (!stage_ || isFullScreen())
		return;
	stage_->setDisplayTiming(true);
	stage_->setScalingTiming(true); // the Filter figure shows the scaling time; it is measured only while the bar is shown
	stage_->setGeneratorTiming(true); // the Gen figure's time with Adaptive, measured only while the bar is shown
	advanced_timer_.start();
}

void MainWindow::stopAdvancedCycle()
{
	advanced_timer_.stop();
	if (stage_) {
		stage_->setDisplayTiming(false);
		stage_->setScalingTiming(false);
		stage_->setGeneratorTiming(false);
	}
	// The figures of the cycle are not shown again when the bar returns before the first new one.
	adv_to_screen_->setText(QString::fromStdString(ToScreenText(0.0, 0)));
	adv_jitter_->setText(QString::fromStdString(ScreenJitterText(0.0, 0)));
	adv_unseen_->setText(QString::fromStdString(UnseenText(0, 0)));
}

// Every 2 seconds: shows the display figures gathered since the last time, then turns display timing on
// again, which starts them afresh.
void MainWindow::readAdvancedDisplayFigures()
{
	if (!stage_ || !settings_.advanced_status_bar)
		return;
	// The read and the restart below are two calls, so the few frames shown between them belong to neither
	// period. Nothing is counted twice.
	const StatsSnapshot s = stage_->stats();
	adv_to_screen_->setText(QString::fromStdString(ToScreenText(s.display_delay_ms, s.displayed)));
	adv_jitter_->setText(QString::fromStdString(ScreenJitterText(s.display_jitter_ms, s.displayed)));
	adv_unseen_->setText(QString::fromStdString(UnseenText(s.display_missed, s.displayed)));
	stage_->setDisplayTiming(true);
}

// The figures that cost nothing to read, set every poll while the bar is on.
void MainWindow::updateAdvancedStatus(const StatsSnapshot &s, quint64 late)
{
	const bool generating = frame_gen_wanted_ && stage_->frameGenerationActive();
	adv_rate_->setText(QString::fromStdString(CaptureRateText(stage_->captureIntervalNs())));
	adv_monitor_->setText(QString::fromStdString(MonitorText(monitorHz())));
	// The drawn picture's width, not the widget's: with Keep Aspect Ratio, a custom scale factor or Integer it differs.
	const Size cropped = CroppedSize(crop(), (int)source_w_, (int)source_h_);
	const qreal ratio = video_->devicePixelRatioF();
	const ScalingPlan plan = PlanScaling(Size{(int)source_w_, (int)source_h_}, crop(),
					     Size{qRound(video_->width() * ratio), qRound(video_->height() * ratio)},
					     settings_.keep_aspect, ScalingChoiceOf(settings_));
	adv_scale_->setText(QString::fromStdString(ScaleText(plan.target.w, cropped.w)));
	// With Adaptive: the game's real rate, the rate shown and the generator's time ("Gen 20 to 60 fps 1.2 ms").
	const bool adaptive_on = generating && requested_kind_ == GenerationKind::Adaptive;
	adv_gen_->setText(QString::fromStdString(adaptive_on ? AdaptiveGeneratorText(s.adaptive_real_fps, s.adaptive_shown_fps,
										     s.generator_ms, s.generator_timed)
							   : GeneratorText(generating, s.generate_ms)));
	adv_audio_->setText(QString::fromStdString(AudioDelayText(applied_audio_delay_ms_)));
	adv_vsync_->setText(QString::fromStdString(VsyncText(settings_.vsync, generating)));
	adv_crop_->setText(QString::fromStdString(
		CropText(settings_.crop_top, settings_.crop_bottom, settings_.crop_left, settings_.crop_right)));
	adv_late_->setText(QString::fromStdString(LateText(std::max<quint64>(late, late_at_start_) - late_at_start_)));
	adv_filter_->setText(QString::fromStdString(FilterText(s.scaling_filter, s.scaling_ms, s.scaling_timed)));
}

QStringList MainWindow::advancedStatusTexts() const
{
	if (!settings_.advanced_status_bar)
		return {};
	return {adv_to_screen_->text(), adv_jitter_->text(), adv_rate_->text(),  adv_monitor_->text(),
		adv_scale_->text(),     adv_gen_->text(),    adv_audio_->text(), adv_vsync_->text(),
		adv_crop_->text(),      adv_late_->text(),   adv_unseen_->text(), adv_filter_->text()};
}

QString MainWindow::statusBarReadout() const
{
	QStringList parts;
	const QString message = statusBar()->currentMessage();
	if (!message.isEmpty())
		parts << message;
	if (advancedStatusBarVisibleForCheck())
		parts << advancedStatusTexts();
	return parts.join(QStringLiteral(", "));
}

bool MainWindow::advancedStatusBarVisibleForCheck() const
{
	return advanced_bar_ && settings_.advanced_status_bar && advanced_bar_->isVisible();
}

void MainWindow::applyDefaultGeometry(QScreen *screen)
{
	if (!screen)
		screen = this->screen();
	if (!screen)
		screen = QGuiApplication::primaryScreen();
	if (!screen) {
		resize(1280, 780);
		return;
	}
	const QRect available = screen->availableGeometry();
	const QMargins frame = windowHandle() ? windowHandle()->frameMargins() : QMargins();
	const int frame_w = frame.left() + frame.right();
	const int frame_h = frame.top() + frame.bottom();
	// Menu bar and status bar take height from the client area; the picture area gets the rest. The
	// advanced bar's height depends on the picture's width (it wraps), and the width on the height left
	// for the picture: the bar's height at the width found is taken off, and the picture is sized again,
	// until the bar's height no longer grows.
	const int fixed_bars_h = menuBar()->sizeHint().height() + (settings_.show_status_bar ? statusBar()->sizeHint().height() : 0);
	const int max_picture_w = available.width() * 9 / 10 - frame_w;
	QSize picture;
	int advanced_h = 0;
	for (int pass = 0; pass < 8; ++pass) {
		const int max_picture_h = available.height() * 9 / 10 - frame_h - fixed_bars_h - advanced_h;
		// 1280x720, made smaller in its own aspect ratio when the screen is too small.
		const double scale = std::min({1.0, (double)max_picture_w / 1280.0, (double)max_picture_h / 720.0});
		picture = QSize(std::max(160, (int)(1280.0 * scale)), std::max(90, (int)(720.0 * scale)));
		const int needed = settings_.advanced_status_bar ? advanced_bar_->heightForWidth(picture.width()) : 0;
		if (needed <= advanced_h)
			break;
		advanced_h = needed;
	}
	const int bars_h = fixed_bars_h + (settings_.advanced_status_bar ? advanced_bar_->heightForWidth(picture.width()) : 0);
	resize(picture.width(), picture.height() + bars_h);
	QRect outer(QPoint(0, 0), size().grownBy(frame));
	outer.moveCenter(available.center());
	move(outer.topLeft()); // a window's position is that of its frame
}

// Moves a window whose saved geometry was just restored onto the target screen: its saved size and its
// offset inside the screen it was saved on are kept and clamped (core/display_choice.h). The result is a
// frame rectangle, placed absolutely once the native window exists (its frame margins are known); a
// window's position is that of its frame. A window saved maximized is moved by its saved frame; what
// un-maximizing gives afterwards is not verified.
void MainWindow::moveToScreen(QScreen *target, const QRect &saved_frame)
{
	std::vector<yavcu::Rect> screens;
	for (const QScreen *screen : QGuiApplication::screens())
		screens.push_back(ToRect(screen->geometry()));
	const int from_index = yavcu::ScreenHolding(ToRect(saved_frame), screens);
	const yavcu::Rect from = from_index >= 0 ? screens[from_index] : yavcu::Rect{};
	const yavcu::Rect placed = yavcu::PlaceOnDisplay(ToRect(saved_frame), from, ToRect(target->availableGeometry()));
	const QMargins frame = windowHandle() ? windowHandle()->frameMargins() : QMargins();
	resize(placed.w - frame.left() - frame.right(), placed.h - frame.top() - frame.bottom());
	move(placed.x, placed.y);
}

// The running window follows a changed preference: moved onto the preferred display the way the start
// does it (moveToScreen, from where the window is now). True when the window is on that display
// afterwards; false when there is no preference or the window is fullscreen or maximized, which stay
// where they are until the next start.
bool MainWindow::showOnPreferredDisplay()
{
	QScreen *target = PreferredScreen(settings_.preferred_display);
	if (!target || isFullScreen() || isMaximized())
		return false;
	if (target != screen())
		moveToScreen(target, frameGeometry());
	return true;
}

bool MainWindow::frameGenerationActive() const
{
	return stage_ && stage_->frameGenerationActive();
}

QString MainWindow::frameGenerationError() const
{
	return stage_ ? QString::fromStdString(stage_->frameGenerationError()) : QString();
}

// The text of the status bar's frame generation field.
QString MainWindow::frameGenerationText() const
{
	if (frame_gen_failed_)
		return QStringLiteral("Frame gen: failed");
	if (frame_gen_wanted_) {
		if (!stage_ || !stage_->frameGenerationActive())
			return QStringLiteral("Frame gen: starting");
		return requested_kind_ == GenerationKind::Adaptive ? QStringLiteral("Frame gen: adaptive") : QStringLiteral("Frame gen: x2");
	}
	return settings_.framegen_mode == FrameGenMode::Auto ? QStringLiteral("Frame gen: auto (idle)")
							     : QStringLiteral("Frame gen: off");
}

double MainWindow::monitorHz() const
{
	if (!monitor_hz_clock_.isValid() || monitor_hz_clock_.elapsed() >= 1000) {
		monitor_hz_ = monitorHzForCheck();
		monitor_hz_clock_.start();
	}
	return monitor_hz_;
}

double MainWindow::monitorHzForCheck() const
{
	return video_ ? MonitorRefreshHz(reinterpret_cast<void *>(video_->winId())) : 0.0;
}

// Called at every poll and when the mode or the target changes: asks the output stage for frame generation when the mode
// and the two rates say so (the capture rate from the capture timestamps, the monitor rate of the screen the window is on):
// AMD's x2 for Auto and Always x2, the program's own generator for Adaptive (with its target). Tells the owner once when it
// could not start, and keeps the field and the audio delay in step.
void MainWindow::updateFrameGeneration()
{
	if (!stage_ || !stage_ok_)
		return;
	const uint64_t interval_ns = stage_->captureIntervalNs();
	const double capture_fps = interval_ns ? 1e9 / (double)interval_ns : 0.0;
	const bool want = !frame_gen_failed_ && FrameGenActive(settings_.framegen_mode, capture_fps, monitorHz());
	const GenerationKind kind = !want ? GenerationKind::Off
				    : settings_.framegen_mode == FrameGenMode::Adaptive ? GenerationKind::Adaptive
											: GenerationKind::AmdX2;
	const int target = kind == GenerationKind::Adaptive ? settings_.framegen_target_fps : 0;
	if (kind != requested_kind_ || target != requested_target_) {
		requested_kind_ = kind;
		requested_target_ = target;
		frame_gen_wanted_ = kind != GenerationKind::Off;
		stage_->setGeneration(kind, target);
	}
	// A generator that could not start (no AMD driver, a shader that does not compile) or stopped: say it once and stop
	// trying until the mode is changed; the picture keeps showing without it, and the saved setting stays.
	const QString error = QString::fromStdString(stage_->frameGenerationError());
	if (frame_gen_wanted_ && !error.isEmpty()) {
		frame_gen_failed_ = true;
		frame_gen_wanted_ = false;
		requested_kind_ = GenerationKind::Off;
		requested_target_ = 0;
		stage_->setGeneration(GenerationKind::Off, 0);
		feedback(tr("Frame generation could not run: %1").arg(error));
	}
	framegen_label_->setText(frameGenerationText());
	applyAudioDelay(false);
}

void MainWindow::applyFrameGenMode(FrameGenMode mode)
{
	settings_.framegen_mode = mode;
	frame_gen_failed_ = false; // a changed mode is a new attempt
	updateFrameGeneration();
	feedback(mode == FrameGenMode::Off      ? tr("Frame generation off")
		 : mode == FrameGenMode::Auto   ? tr("Frame generation automatic")
		 : mode == FrameGenMode::Always ? tr("Frame generation always x2")
						: QString::fromStdString(AdaptiveMessage(settings_.framegen_target_fps, monitorHz())));
	scheduleSave();
	if (mode != FrameGenMode::Off)
		showFrameGenVsyncNoticeOnce();
	if (mode == FrameGenMode::Adaptive)
		showAdaptiveNoticeOnce();
}

void MainWindow::applyTargetFps(int target_fps)
{
	settings_.framegen_target_fps = ValidTargetFps(target_fps) ? target_fps : 0;
	updateFrameGeneration();
	feedback(QString::fromStdString(TargetFrameRateMessage(settings_.framegen_target_fps, monitorHz())));
	scheduleSave();
}

// The sound's delay: while generating, one monitor refresh plus 3 ms (AutomaticAudioDelayMs), plus the owner's
// Sync Offset. With Adaptive the automatic part is D plus half a refresh (AdaptiveAudioDelayMs), and it follows D in the
// same steps of at least 3 ms. Measured on 2026-11-15 at 1080p30 on a 60 Hz monitor: a real frame reaches the screen 46.3 ms
// after its pickup with generation and 26.2 ms without, 20.1 ms more (the capture card with the console off,
// its "No Signal" picture, one monitor, no other GPU load). For other monitors the one refresh
// follows from how the pair is presented (the in-between frame takes a refresh before the real frame) and the
// 3 ms is the remainder measured at 60 Hz. The figure still moves by up to one refresh with the phase between
// the capture and the monitor, so no fixed value is exact. The Present()-based added_delay_ms does not describe
// the screen and is not used. Without a known monitor rate: the 20 ms of a 60 Hz monitor. Changed in steps of
// at least 3 ms, so the sound is not touched for jitter; `force` applies any change (a mode or offset change).
void MainWindow::applyAudioDelay(bool force)
{
	const bool generating = frame_gen_wanted_ && stage_ && stage_->frameGenerationActive();
	int automatic = 0;
	if (generating) {
		// x2: one monitor refresh plus 3 ms. Adaptive (plan 8): its delay D plus half a refresh, following D as it changes
		// (core/adaptive.h; a starting rule that the controller's live measurement replaces).
		const double hz = monitorHz();
		automatic = requested_kind_ == GenerationKind::Adaptive ? AdaptiveAudioDelayMs(adaptive_delay_ms_, hz)
									: AutomaticAudioDelayMs(hz);
	}
	const int total = std::clamp(automatic + settings_.audio_sync_offset_ms, -1000, 1000);
	// Apply when generation just started or stopped, when forced (a changed Sync Offset), or when the
	// value moved by 3 ms or more.
	const bool changed_state = generating != audio_delay_has_auto_;
	if (total == applied_audio_delay_ms_ && !changed_state)
		return;
	if (!force && !changed_state && std::abs(total - applied_audio_delay_ms_) < 3)
		return;
	audio_delay_has_auto_ = generating;
	applied_audio_delay_ms_ = total;
	engine_.setAudioDelayMs(total);
}

void MainWindow::startCapture()
{
	if (stack_->currentWidget() == message_) {
		// Show at once that something happens, also when a dead device is tried again.
		showMessage(tr("Starting the capture..."));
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
	const IFrameSource::SourceLoss loss = engine_.frames().loss();
	source_lost_at_start_ = loss.skipped + loss.upstream_gaps;
	late_at_start_ = loss.late;

	// Without the output stage nothing consumes the frames: no capture.
	if (stage_ok_)
		createCapture();
	updateCaptureField(false);
}

void MainWindow::createCapture()
{
	if (test_pattern_) {
		settings_.device_id = QStringLiteral("test");
		settings_.device_name = QStringLiteral("YAVCU test pattern");
		settings_.resolution = QStringLiteral("640x360");
		settings_.frame_interval = 333333;
	} else if (settings_.device_id.isEmpty()) {
		first_start_choice_ran_ = true;
		if (!ChooseFirstCapture(engine_, QString(), &settings_))
			return; // no capture device: poll() says so
		scheduleSave();
	}
	// The canvas takes the chosen size first, so the new source is never drawn on the old canvas.
	// poll() still corrects it for the device default and for a card that delivers another size.
	int w = 0, h = 0;
	if (ParseResolution(settings_.resolution.toStdString(), &w, &h))
		engine_.setCanvasSize((uint32_t)w, (uint32_t)h);
	if (!first_capture_start_ns_)
		first_capture_start_ns_ = NowNs(); // after the first-start choice: the capture itself starts here
	if (test_pattern_)
		engine_.setTestPattern(640, 360, 30);
	else
		engine_.setCapture(ToConfig(settings_));
}

void MainWindow::updateCaptureField(bool flowing)
{
	if (!stage_ok_) {
		// No capture was tried: nothing could show it.
		const QString device = settings_.device_name.isEmpty() ? tr("No capture device") : settings_.device_name;
		capture_label_->setText(tr("%1, output unavailable").arg(device));
		return;
	}
	CaptureState state = CaptureState::Flowing;
	if (!flowing)
		state = !had_frames_ && capture_clock_.elapsed() <= 3000 ? CaptureState::Starting : CaptureState::NoSignal;
	capture_label_->setText(QString::fromStdString(
		CaptureLabel(settings_.device_name.toStdString(), state, (int)source_w_, (int)source_h_, shownInterval())));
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
	// A focus move held back while the menu was in use goes to the page that is current now.
	if (focus_pending_ && !menuInUse())
		focusCurrentPage();
	uint32_t w = 0, h = 0;
	if (engine_.sourceSize(&w, &h) && (w != source_w_ || h != source_h_)) {
		source_w_ = w;
		source_h_ = h;
		if (engine_.setCanvasSize(w, h) == CanvasChange::Changed)
			canvas_changed_ms_ = capture_clock_.elapsed();
	}

	const StatsSnapshot s = stage_->stats();
	adaptive_delay_ms_ = s.adaptive_delay_ms;
	// Scaling: a filter that could not be built, and the first fallback to Lanczos (both from the output's last
	// presents). A message box runs its own event loop, so it never opens from inside this poll: it is queued and
	// opens after the poll has returned (this poll goes on with a snapshot and a clock that would be stale after it).
	// A check's window records the text at once.
	if (scalingNoticeDue(s)) {
		if (checks_only_) {
			showDueScalingNotices(s);
		} else if (!scaling_notice_queued_) {
			scaling_notice_queued_ = true;
			QTimer::singleShot(0, this, [this] {
				showDueScalingNotices(stage_->stats());
				scaling_notice_queued_ = false;
			});
		}
	}
	// A screenshot that could not be saved waits here for a moment when no box may open; the box is posted, not opened here.
	if (!screenshot_failures_.isEmpty())
		queueScreenshotFailures();
	if (framegen_notice_pending_ || save_failure_pending_ || adaptive_notice_pending_)
		queueOlderNotices();
	const IFrameSource::SourceLoss loss = engine_.frames().loss();
	const quint64 source_lost = loss.skipped + loss.upstream_gaps;
	if (loss.device_lost || engine_.videoFailed())
		graphics_lost_ = true;
	const qint64 since_start_ms = capture_clock_.elapsed();
	if (!baseline_taken_ && since_start_ms >= 250 && since_start_ms - canvas_changed_ms_ >= 250) {
		baseline_taken_ = true;
		presented_at_start_ = s.presented;
		dropped_at_start_ = s.dropped;
		source_lost_at_start_ = source_lost;
		late_at_start_ = loss.late;
	}
	const uint64_t now = NowNs();
	const bool presented_recently = s.last_present_ns != 0 && now > s.last_present_ns &&
					now - s.last_present_ns < 1'000'000'000ull;
	const bool flowing = baseline_taken_ && presented_recently && s.presented > presented_at_start_;
	if (flowing)
		had_frames_ = true;
	const std::string output_error = stage_ok_ ? stage_->lastError() : std::string();

	if (graphics_lost_) {
		// Nothing can be shown any more; this message stays.
		showPicture(false, tr("The graphics device was reset. Close and restart the program."));
	} else if (!stage_ok_) {
		showPicture(false, tr("The Direct3D 11 output could not start.\n%1").arg(stage_error_));
	} else if (!output_error.empty() && !presented_recently) {
		showPicture(false, tr("The Direct3D 11 output stopped and is being restarted.\n%1")
					   .arg(QString::fromStdString(output_error)));
	} else if (settings_.device_id.isEmpty()) {
		showPicture(false, tr("No capture device was found.\nConnect one, then choose File > Capture Device."));
	} else if (had_frames_) {
		if (change_pending_) {
			// The first frames of a device change: its result, with the real picture size, is shown
			// instead of "Picture shown".
			change_pending_ = false;
			if (stack_->currentWidget() != video_) {
				stack_->setCurrentWidget(video_);
				focusCurrentPage();
			}
			feedback(deviceChangeText());
		} else {
			showPicture(true);
		}
		// A signal lost later keeps the last picture; the capture field reads "no signal".
		if (!flowing && !signal_lost_) {
			signal_lost_ = true;
			feedback(tr("Capture signal lost"));
		} else if (flowing && signal_lost_) {
			signal_lost_ = false;
			feedback(tr("Picture restored"));
		}
	} else if (since_start_ms > 3000) {
		showPicture(false, tr("No picture from %1.\n"
				      "The device may be missing, in use by another program (such as OBS), "
				      "or have no signal.\nChoose File > Capture Device to try again.")
					   .arg(settings_.device_name));
		// This message is the result of a device change that shows no frame. startCapture() put
		// "Starting the capture..." on the message page or left the picture page, so showPicture()
		// shows it again, also when the same failure text comes back after a retry.
		change_pending_ = false;
	}

	// Lost since the capture last started: frames the output stage dropped, frames the frame tap picked
	// up but could not publish, and frames lost before the tap. Late frames were shown: not counted.
	const quint64 dropped = (s.dropped - dropped_at_start_) + (source_lost - source_lost_at_start_);

	updateCaptureField(flowing);
	output_label_->setText(QStringLiteral("Out %1 fps").arg(qRound(s.fps)));
	api_label_->setText(QString::fromLatin1(stage_->apiName()));
	delay_label_->setText(QStringLiteral("Delay %1 ms").arg(s.delay_ms, 0, 'f', 1));
	dropped_label_->setText(QStringLiteral("Dropped %1").arg(dropped));
	if (settings_.advanced_status_bar)
		updateAdvancedStatus(s, loss.late);
	updateFrameGeneration();
}

void MainWindow::showPicture(bool picture, const QString &message)
{
	if (picture) {
		if (stack_->currentWidget() != video_) {
			stack_->setCurrentWidget(video_);
			focusCurrentPage();
			// Also the first picture after the start: it tells the user the capture works.
			feedback(tr("Picture shown"));
		}
		return;
	}
	if (message_->text() != message || stack_->currentWidget() != message_) {
		showMessage(message);
	}
}

void MainWindow::showMessage(const QString &text)
{
	if (message_->text() != text)
		message_->setText(text);
	if (stack_->currentWidget() != message_)
		stack_->setCurrentWidget(message_);
	focusCurrentPage();
}

bool MainWindow::menuInUse() const
{
	// A popup menu is open (a menu of the bar, its submenu, or the context menu), or the menu bar is
	// in its keyboard mode: it has the focus and a highlighted entry. When that mode ends Qt gives the
	// focus back to the widget that had it; if that widget was hidden meanwhile (the page switched),
	// the focus stays on the menu bar with no entry highlighted, and the menu is no longer in use.
	if (QApplication::activePopupWidget())
		return true;
	return focusWidget() == menuBar() && menuBar()->activeAction() != nullptr;
}

void MainWindow::focusCurrentPage()
{
	if (menuInUse()) {
		focus_pending_ = true; // poll() moves it once the menu is left
		return;
	}
	focus_pending_ = false;
	stack_->currentWidget()->setFocus();
}

void MainWindow::feedback(const QString &text)
{
	statusBar()->showMessage(text, 3000);
	if (checks_only_)
		messages_for_check_ << text;
}

void MainWindow::checkHighContrast()
{
	if (HighContrastOn() == high_contrast_)
		return;
	high_contrast_ = ApplyTheme(settings_.dark_mode); // the saved setting is left as it is
	updateDarkModeAction();
	feedback(high_contrast_ ? tr("Windows high contrast is on") : tr("Windows high contrast is off"));
}

void MainWindow::updateDarkModeAction()
{
	dark_action_->setEnabled(!high_contrast_);
	// An empty tooltip gives the entry its default one, its text.
	dark_action_->setToolTip(high_contrast_ ? tr("Windows high contrast is on; it decides the colours.") : QString());}

bool MainWindow::nativeEvent(const QByteArray &event_type, void *message, qintptr *result)
{
	const MSG *msg = static_cast<const MSG *>(message);
	if (msg->message == WM_SETTINGCHANGE || msg->message == WM_SYSCOLORCHANGE)
		QTimer::singleShot(0, this, &MainWindow::checkHighContrast); // after Qt has handled the change
	return QMainWindow::nativeEvent(event_type, message, result);
}

void MainWindow::applySoundDevice()
{
	// "default" is resolved to the Windows default device when the source's monitor is created; libobs
	// does not list it. A saved device that is no longer present falls back to it.
	std::vector<SoundDevice> listed;
	for (const AudioDevice &device : engine_.monitorDevices())
		listed.push_back({device.id, device.name});
	const SoundDevice chosen = ResolveSoundDevice(listed, settings_.monitor_id.toStdString());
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
			feedback(tr("Sound output: %1").arg(name));
			scheduleSave();
		});
	}
}

void MainWindow::changeVolume(int delta)
{
	settings_.volume_percent = qBound(0, settings_.volume_percent + delta, 100);
	engine_.setVolume(settings_.volume_percent);
	feedback(settings_.muted ? tr("Volume %1 %, muted").arg(settings_.volume_percent)
				 : tr("Volume %1 %").arg(settings_.volume_percent));
	scheduleSave();
}

void MainWindow::toggleFullscreen()
{
	if (isFullScreen()) {
		// showMaximized() and showNormal() without their show(), which may activate the window (see
		// below); the window is visible already.
		const Qt::WindowStates kept = windowState() & ~(Qt::WindowMinimized | Qt::WindowMaximized | Qt::WindowFullScreen);
		setWindowState(was_maximized_ ? kept | Qt::WindowMaximized : kept);
		menuBar()->show();
		statusBar()->setVisible(settings_.show_status_bar);
		advanced_bar_->setVisible(settings_.advanced_status_bar);
		if (settings_.advanced_status_bar)
			startAdvancedCycle();
		feedback(tr("Fullscreen off."));
	} else {
		was_maximized_ = isMaximized();
		normal_geometry_ = saveGeometry(); // what closing in fullscreen saves
		menuBar()->hide();
		statusBar()->hide();
		advanced_bar_->hide();
		// Nothing shows the figures in fullscreen, so nothing is measured for them. The setting stays.
		if (settings_.advanced_status_bar)
			stopAdvancedCycle();
		// showFullScreen() without its show and activateWindow(): fullscreen is asked for from the
		// window, so it is active already, and a check's window must not take the keyboard focus. A
		// state change of a visible window needs no show.
		setWindowState((windowState() & ~(Qt::WindowMinimized | Qt::WindowMaximized)) | Qt::WindowFullScreen);
		feedback(tr("Fullscreen on. Escape leaves fullscreen."));
	}
	fullscreen_action_->setChecked(isFullScreen());
}

void MainWindow::setAlwaysOnTop(bool on)
{
	// Qt's window flag would recreate the native windows and invalidate the swap chain.
	SetWindowPos(reinterpret_cast<HWND>(winId()), on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
		     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

Crop MainWindow::crop() const
{
	Crop crop; // by member name: the settings list top, bottom, left, right
	crop.top = settings_.crop_top;
	crop.bottom = settings_.crop_bottom;
	crop.left = settings_.crop_left;
	crop.right = settings_.crop_right;
	return crop;
}

void MainWindow::applyCrop(const Crop &crop)
{
	settings_.crop_top = crop.top;
	settings_.crop_bottom = crop.bottom;
	settings_.crop_left = crop.left;
	settings_.crop_right = crop.right;
	stage_->setCrop(crop);
	feedback(crop.none() ? tr("Crop off")
			     : tr("Crop top %1, bottom %2, left %3, right %4")
				       .arg(crop.top)
				       .arg(crop.bottom)
				       .arg(crop.left)
				       .arg(crop.right));
	scheduleSave();
}

void MainWindow::applyScalingFilter(ScalingFilter filter)
{
	settings_.scaling = filter;
	stage_->setScaling(ScalingChoiceOf(settings_));
	updateSharpnessAction();
	feedback(QString::fromStdString(ScalingMessage(filter)));
	scheduleSave();
}

void MainWindow::applySharpness(int sharpness)
{
	if (!FilterInfo(settings_.scaling).has_sharpness)
		return;
	SetSharpness(&settings_, settings_.scaling, sharpness);
	stage_->setScaling(ScalingChoiceOf(settings_));
	feedback(QString::fromStdString(SharpnessMessage(SharpnessOf(settings_, settings_.scaling), settings_.scaling)));
	scheduleSave();
}

void MainWindow::applyScaleFactor(ScaleMode mode, int percent)
{
	settings_.scale_mode = mode;
	if (mode == ScaleMode::Custom) // the percentage is kept while the mode is fit
		settings_.scale_percent = std::clamp(percent, kScalePercentMin, kScalePercentMax);
	stage_->setScaling(ScalingChoiceOf(settings_));
	feedback(QString::fromStdString(ScaleFactorMessage(mode, settings_.scale_percent)));
	scheduleSave();
}

void MainWindow::updateSharpnessAction()
{
	const bool has = FilterInfo(settings_.scaling).has_sharpness;
	sharpness_action_->setEnabled(has);
	sharpness_action_->setStatusTip(has ? tr("Set the sharpness of the chosen filter.")
					    : tr("The chosen filter has no sharpness setting."));
}

void MainWindow::failScalingFilterForCheck(int filter)
{
	if (stage_)
		stage_->failScalingFilterForCheck(filter);
}

bool MainWindow::scalingNoticeDue(const StatsSnapshot &s) const
{
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const uint32_t bit = ScalingBit(FilterAt(i));
		if ((s.scaling_failed & bit) && !(scaling_failures_shown_ & bit))
			return true;
	}
	return s.scaling_fell_back && !settings_.scaling_fallback_notice_shown;
}

void MainWindow::showDueScalingNotices(const StatsSnapshot &s)
{
	// One box at a time: the next one comes with a later poll.
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const uint32_t bit = ScalingBit(FilterAt(i));
		if ((s.scaling_failed & bit) && !(scaling_failures_shown_ & bit) && showScalingFailureNotice(FilterAt(i)) &&
		    !checks_only_)
			return;
	}
	if (s.scaling_fell_back)
		showScalingFallbackNoticeOnce();
}

// A box of the program is open (a dialog, another notice) or the menu is in use: a box that took the activation
// would close the menu under the user. The notice waits and the next poll tries again.
bool MainWindow::noticeMustWait() const
{
	return !checks_only_ && (QApplication::activeModalWidget() || menuInUse());
}

bool MainWindow::showScalingFallbackNoticeOnce()
{
	if (settings_.scaling_fallback_notice_shown || noticeMustWait())
		return false;
	settings_.scaling_fallback_notice_shown = true;
	scheduleSave();
	const QString title = tr("Scaling filter");
	const QString text = tr("This filter only enlarges the picture. While the picture is drawn smaller than the capture, "
				"Lanczos is used instead.\n\nThis message is shown once.");
	if (checks_only_)
		notices_for_check_ << text;
	else
		QMessageBox::information(this, title, text);
	return true;
}

bool MainWindow::showScalingFailureNotice(ScalingFilter filter)
{
	if (noticeMustWait())
		return false;
	scaling_failures_shown_ |= ScalingBit(filter);
	const QString title = tr("Scaling filter not available");
	const QString text = tr("The scaling filter %1 could not be started, so the picture is drawn with Bilinear instead. "
				"The log has the details. The setting is kept.\n\nThis message is shown once while the program runs.")
				     .arg(QString::fromLatin1(FilterInfo(filter).name));
	if (checks_only_)
		notices_for_check_ << text;
	else
		QMessageBox::warning(this, title, text);
	return true;
}

void MainWindow::setZoom(int percent)
{
	if (isFullScreen()) {
		feedback(tr("Zoom is not available in fullscreen"));
		return;
	}
	if (isMaximized()) {
		feedback(tr("Zoom is not available while the window is maximized"));
		return;
	}
	if (!source_w_ || !source_h_ || stack_->currentWidget() != video_) {
		feedback(tr("Zoom needs a picture first"));
		return;
	}
	const Size cropped = CroppedSize(crop(), (int)source_w_, (int)source_h_);
	const Size zoomed = ZoomedSize(cropped.w, cropped.h, percent);
	const qreal ratio = devicePixelRatioF();
	const QSize target(qRound(zoomed.w / ratio), qRound(zoomed.h / ratio));
	QSize wanted = size() + (target - stack_->size());
	// The advanced status bar's height depends on the width: its height at the new width comes on top of
	// the picture, instead of what it has now.
	if (advanced_bar_->isVisible())
		wanted.rheight() += advanced_bar_->heightForWidth(wanted.width()) - advanced_bar_->height();
	// The window stays within the available area of its screen: as large as it allows, and moved
	// back onto it where the new size would reach past an edge.
	if (const QScreen *screen = this->screen()) {
		const QRect available = screen->availableGeometry();
		const QMargins frame = windowHandle() ? windowHandle()->frameMargins() : QMargins();
		wanted = wanted.boundedTo(available.size().shrunkBy(frame));
		QRect outer(pos(), wanted.grownBy(frame)); // a window's position is that of its frame
		if (outer.right() > available.right())
			outer.moveRight(available.right());
		if (outer.bottom() > available.bottom())
			outer.moveBottom(available.bottom());
		if (outer.left() < available.left())
			outer.moveLeft(available.left());
		if (outer.top() < available.top())
			outer.moveTop(available.top());
		if (outer.topLeft() != pos())
			move(outer.topLeft());
	}
	resize(wanted);
	// The layout follows the new size through the event loop: what was achieved is known a moment
	// later.
	const int serial = ++zoom_serial_;
	QTimer::singleShot(100, this, [this, serial, percent, target] {
		if (serial != zoom_serial_)
			return; // a newer zoom was asked for
		const QSize reached = stack_->size();
		const int dw = reached.width() - target.width();
		const int dh = reached.height() - target.height();
		if (qAbs(dw) <= 1 && qAbs(dh) <= 1)
			feedback(tr("Zoom %1 %").arg(percent));
		else if (dw >= -1 && dh >= -1) // larger than asked for: the window's minimum size
			feedback(tr("Zoom %1 % is smaller than the window can be; the window is as small as it can be.")
					       .arg(percent));
		else
			feedback(tr("Zoom %1 % does not fit this screen; the window is as large as the screen allows.")
					       .arg(percent));
	});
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

bool MainWindow::captureFrameForCheck(std::vector<uint8_t> *bgra, uint32_t *width, uint32_t *height,
				      uint32_t timeout_ms)
{
	return stage_ok_ && stage_->captureFrame(bgra, width, height, timeout_ms);
}

void MainWindow::logWarning(const QString &text)
{
	engine_.log(text.toStdString());
	if (checks_only_)
		log_for_check_ << text;
}

// The keys the settings gave the screenshot actions, judged as the Change... box judges a key: one that another entry of the
// window has, or that an earlier screenshot action has, is not used. The action falls back to its default key, and when that
// is taken too, to no key; the log names the key and what has it. The actions were built with the keys as read.
void MainWindow::checkScreenshotKeys()
{
	QString *texts[3] = {&settings_.key_screenshot_raw, &settings_.key_screenshot_processed, &settings_.key_screenshot_both};
	const char *names[3] = {"screenshot_raw", "screenshot_processed", "screenshot_both"};
	const char *defaults[3] = {yavcu::kDefaultKeyRaw, yavcu::kDefaultKeyProcessed, yavcu::kDefaultKeyBoth};
	std::vector<yavcu::KeyUse> uses = shortcutUses();
	for (int i = 0; i < 3; ++i) {
		const QString user = QString::fromStdString(yavcu::KeyConflict(texts[i]->toStdString(), uses));
		if (!user.isEmpty()) {
			const QString taken = *texts[i];
			QString chosen = QString::fromLatin1(defaults[i]);
			const bool default_taken = !yavcu::KeyConflict(chosen.toStdString(), uses).empty();
			if (default_taken)
				chosen.clear();
			logWarning(QStringLiteral("The key \"%1\" for %2 in the settings is already used by %3; %4.")
					   .arg(taken, QString::fromLatin1(names[i]), user,
						default_taken ? QStringLiteral("the default %1 is used by another entry too, so the action has no key")
								      .arg(QString::fromLatin1(defaults[i]))
							      : QStringLiteral("the default %1 is used").arg(chosen)));
			*texts[i] = chosen;
			screenshot_actions_[i]->setShortcut(chosen.isEmpty() ? QKeySequence()
									     : QKeySequence::fromString(chosen, QKeySequence::PortableText));
		}
		uses.push_back({texts[i]->toStdString(), SettingsDialog::ActionName(i).toStdString()});
	}
}

ScreenshotKeys MainWindow::screenshotKeys() const
{
	return {settings_.key_screenshot_raw, settings_.key_screenshot_processed, settings_.key_screenshot_both};
}

void MainWindow::applyScreenshotKeys(const ScreenshotKeys &keys)
{
	const ScreenshotKeys before = screenshotKeys();
	if (keys == before)
		return;
	settings_.key_screenshot_raw = keys.raw;
	settings_.key_screenshot_processed = keys.processed;
	settings_.key_screenshot_both = keys.both;
	const QString now[3] = {keys.raw, keys.processed, keys.both};
	const QString was[3] = {before.raw, before.processed, before.both};
	int changed = 0, last_changed = 0;
	for (int i = 0; i < 3; ++i) {
		screenshot_actions_[i]->setShortcut(now[i].isEmpty() ? QKeySequence()
								     : QKeySequence::fromString(now[i], QKeySequence::PortableText));
		if (now[i] != was[i]) {
			++changed;
			last_changed = i;
		}
	}
	// One message: a later one would replace an earlier one on the status bar, so with several changed keys it names all three.
	auto readable = [&now](int i) { return KeyCaptureDialog::ReadableKey(now[i]).toStdString(); };
	if (changed > 1)
		feedback(QString::fromStdString(yavcu::KeysChangedText(readable(0), readable(1), readable(2))));
	else if (changed == 1)
		feedback(QString::fromStdString(
			yavcu::KeyChangedText(SettingsDialog::ActionName(last_changed).toStdString(), readable(last_changed))));
	// OK saves at once, not with the delay of the other settings.
	save_timer_.stop();
	saveNow();
}

std::vector<yavcu::KeyUse> MainWindow::shortcutUses() const
{
	std::vector<yavcu::KeyUse> uses;
	for (const QAction *action : findChildren<QAction *>()) {
		if (action->isSeparator() || action == screenshot_actions_[0] || action == screenshot_actions_[1] ||
		    action == screenshot_actions_[2])
			continue;
		const std::string title = yavcu::PlainEntryTitle(action->text().toStdString());
		for (const QKeySequence &shortcut : action->shortcuts())
			uses.push_back({shortcut.toString(QKeySequence::PortableText).toStdString(), title});
	}
	// A menu opens with Alt and the letter of its title.
	for (const QMenu *menu : menus_) {
		const QString text = menu->title();
		const qsizetype at = text.indexOf(QLatin1Char('&'));
		if (at >= 0 && at + 1 < text.size() && text.at(at + 1) != QLatin1Char('&'))
			uses.push_back({(QStringLiteral("Alt+") + text.at(at + 1).toUpper()).toStdString(),
					yavcu::PlainEntryTitle(text.toStdString())});
	}
	return uses;
}

// What a screenshot is as a file: the picture's bytes (B, G, R, A) as a JPEG, quality 95. Empty text when it was written,
// else the reason it was not. The file is made new: one that exists is never opened, and *taken says that was why.
static QString WriteJpeg(const std::vector<uint8_t> &bgra, uint32_t width, uint32_t height, const QString &path, bool *taken)
{
	*taken = false;
	// Qt's JPEG writer is a plugin that sits beside the program; the program says so when it is missing.
	if (!QImageWriter::supportedImageFormats().contains("jpg"))
		return QObject::tr("this installation of the program cannot write JPEG files");
	// RGB32 ignores the alpha byte: the file is opaque whatever the source's alpha.
	const QImage image(bgra.data(), (int)width, (int)height, (qsizetype)width * 4, QImage::Format_RGB32);
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
		*taken = QFileInfo::exists(path);
		return file.errorString();
	}
	QImageWriter writer(&file, "jpg");
	writer.setQuality(95);
	const bool written = writer.write(image);
	const QString reason = writer.errorString();
	file.close();
	if (written && file.error() == QFileDevice::NoError)
		return QString();
	QFile::remove(path); // no half file stays behind (this call made it)
	return reason.isEmpty() ? QObject::tr("the file could not be written") : reason;
}

void MainWindow::takeScreenshot(bool raw, bool processed)
{
	const QDateTime when = screenshot_time_for_check_.isValid() ? screenshot_time_for_check_ : QDateTime::currentDateTime();
	// With no picture yet (the message page is shown) there is nothing to take; a source that delivers no new frame within
	// 2 seconds counts as no picture too.
	OutputStage::FrameCapture capture;
	capture.want_raw = raw;
	capture.want_processed = processed;
	if (!stage_ok_ || stack_->currentWidget() != video_ || !stage_->captureFrames(&capture, 2000)) {
		feedback(QString::fromStdString(yavcu::NoScreenshotPictureText()));
		return;
	}

	struct Shot {
		yavcu::ScreenshotKind kind;
		const std::vector<uint8_t> *bgra;
		uint32_t width, height;
	};
	std::vector<Shot> shots;
	if (raw)
		shots.push_back({yavcu::ScreenshotKind::Raw, &capture.raw, capture.raw_width, capture.raw_height});
	if (processed)
		shots.push_back({yavcu::ScreenshotKind::Processed, &capture.processed, capture.processed_width, capture.processed_height});
	auto name_of = [&when](yavcu::ScreenshotKind kind, int serial) {
		const QDate day = when.date();
		const QTime time = when.time();
		return QString::fromStdString(yavcu::ScreenshotFileName(day.year(), day.month(), day.day(), time.hour(), time.minute(),
									time.second(), kind, serial));
	};
	auto failed = [this](const QString &name, const QString &reason) {
		reportScreenshotFailure(QString::fromStdString(yavcu::ScreenshotFailureText(name.toStdString(), reason.toStdString())));
	};

	// A check's window saves only into the folder its check gave it.
	QString folder = screenshot_folder_;
	if (folder.isEmpty() && !checks_only_)
		folder = QCoreApplication::applicationDirPath() + QStringLiteral("/screenshots");
	if (folder.isEmpty()) {
		failed(name_of(shots[0].kind, 1), tr("this check's window was given no folder to save into"));
		return;
	}
	if (!QDir().mkpath(folder)) {
		failed(name_of(shots[0].kind, 1), tr("the folder %1 could not be made").arg(QDir::toNativeSeparators(folder)));
		return;
	}
	const QDir dir(folder);
	QStringList saved;
	// The first serial for which no file of this screenshot exists (_2, _3, ... when names are taken in one second): the two
	// files of Both carry the same one.
	int first_serial = 1;
	for (; first_serial < 9999; ++first_serial) {
		bool free = true;
		for (const Shot &shot : shots)
			free = free && !dir.exists(name_of(shot.kind, first_serial));
		if (free)
			break;
	}
	for (const Shot &shot : shots) {
		// A name taken between the look and the write (the file is made new) raises the serial and tries again.
		for (int serial = first_serial;; ++serial) {
			const QString name = name_of(shot.kind, serial);
			bool taken = false;
			const QString reason = WriteJpeg(*shot.bgra, shot.width, shot.height, dir.filePath(name), &taken);
			if (reason.isEmpty()) {
				saved << name;
				break;
			}
			if (taken && serial < 9999)
				continue;
			failed(name, taken ? tr("there is no free file name") : reason);
			break;
		}
	}
	if (saved.size() == 2)
		feedback(QString::fromStdString(yavcu::ScreenshotsSavedText(saved[0].toStdString(), saved[1].toStdString())));
	else if (saved.size() == 1)
		feedback(QString::fromStdString(yavcu::ScreenshotSavedText(saved[0].toStdString())));
}

void MainWindow::reportScreenshotFailure(const QString &text)
{
	if (checks_only_) {
		notices_for_check_ << text;
		return;
	}
	screenshot_failures_ << text;
	queueScreenshotFailures();
}

void MainWindow::queueScreenshotFailures()
{
	if (screenshot_failure_queued_ || screenshot_failures_.isEmpty())
		return;
	screenshot_failure_queued_ = true;
	QTimer::singleShot(0, this, [this] {
		screenshot_failure_queued_ = false;
		showScreenshotFailure();
	});
}

void MainWindow::showScreenshotFailure()
{
	// Another box or dialog is open, or the menu is in use: the text waits and the next poll queues this again.
	if (screenshot_failures_.isEmpty() || noticeMustWait())
		return;
	const QString text = screenshot_failures_.takeFirst();
	QMessageBox::warning(this, tr("Screenshot"), text);
	queueScreenshotFailures(); // the next text, if any, in a box of its own
}

StatsSnapshot MainWindow::stats() const
{
	return stage_->stats();
}

uint64_t MainWindow::firstPresentNs() const
{
	return stage_ok_ ? stage_->firstPresentNs() : 0;
}

void MainWindow::setDisplayTimingForCheck(bool on)
{
	if (stage_)
		stage_->setDisplayTiming(on);
}

void MainWindow::setScalingTimingForCheck(bool on)
{
	if (stage_)
		stage_->setScalingTiming(on);
}

void MainWindow::setRepeatFiguresForCheck(bool on)
{
	if (stage_)
		stage_->setRepeatFigures(on);
}

void MainWindow::setGeneratorTimingForCheck(bool on)
{
	if (stage_)
		stage_->setGeneratorTiming(on);
}

void MainWindow::setAdaptiveRecordingForCheck(bool on)
{
	if (stage_)
		stage_->setAdaptiveRecording(on, -1);
}

void MainWindow::adaptiveScreenIntervalsForCheck(double refresh_ms, uint64_t *intervals, uint64_t *off_refresh) const
{
	*intervals = 0;
	*off_refresh = 0;
	if (!stage_)
		return;
	const OutputStage::AdaptiveRecords records = stage_->adaptiveRecords();
	const OutputStage::AdaptivePresentRecord *last = nullptr;
	for (const OutputStage::AdaptivePresentRecord &p : records.presents) {
		if (last && p.display_ns && last->display_ns) {
			++*intervals;
			if (std::fabs((double)(p.display_ns - last->display_ns) / 1e6 - refresh_ms) > 0.5)
				++*off_refresh;
		}
		last = &p;
	}
}

QString MainWindow::repeatErrorForCheck() const
{
	return stage_ ? QString::fromStdString(stage_->repeatError()) : QString();
}

std::vector<PaceRecord> MainWindow::paceTrace() const
{
	return stage_ ? stage_->paceTrace() : std::vector<PaceRecord>();
}

qint64 MainWindow::firstPictureMs() const
{
	const uint64_t first = firstPresentNs();
	if (!first || !first_capture_start_ns_ || first < first_capture_start_ns_)
		return -1;
	return (qint64)((first - first_capture_start_ns_) / 1'000'000ull);
}

uint64_t MainWindow::captureIntervalNs() const
{
	return stage_ok_ ? stage_->captureIntervalNs() : 0;
}

QString MainWindow::frameGenVsyncNoticeText()
{
	return tr("Frame generation always presents with VSync, so that its frames are evenly spaced. "
		  "While frame generation is on, turning VSync off in the Video menu does not change the picture.\n\n"
		  "This message is shown once.");
}

QString MainWindow::saveFailureNoticeText()
{
	return tr("The settings could not be saved. Check that the folder with yavcu.ini can be written to.\n\n"
		  "This message is shown once.");
}

void MainWindow::showFrameGenVsyncNoticeOnce()
{
	if (settings_.framegen_vsync_notice_shown || framegen_notice_pending_)
		return;
	if (checks_only_) {
		settings_.framegen_vsync_notice_shown = true;
		scheduleSave();
		notices_for_check_ << frameGenVsyncNoticeText();
		return;
	}
	// Posted: the box runs its own event loop, which a menu action's slot must not start. The setting is set when the
	// box opens.
	framegen_notice_pending_ = true;
	queueOlderNotices();
}

QString MainWindow::adaptiveNoticeText()
{
	return tr("%1\n\nThis message is shown once.").arg(QString::fromStdString(AdaptiveNoticeText()));
}

void MainWindow::showAdaptiveNoticeOnce()
{
	if (settings_.framegen_adaptive_notice_shown || adaptive_notice_pending_)
		return;
	if (checks_only_) {
		settings_.framegen_adaptive_notice_shown = true;
		scheduleSave();
		notices_for_check_ << adaptiveNoticeText();
		return;
	}
	// Posted: the box runs its own event loop, which a menu action's slot must not start. The setting is set when the box
	// opens; it waits while a menu or another box is open, behind the frame generation and VSync notice when both wait.
	adaptive_notice_pending_ = true;
	queueOlderNotices();
}

void MainWindow::queueOlderNotices()
{
	if (older_notice_queued_ || (!framegen_notice_pending_ && !save_failure_pending_ && !adaptive_notice_pending_))
		return;
	older_notice_queued_ = true;
	QTimer::singleShot(0, this, [this] {
		older_notice_queued_ = false;
		showOlderNotice();
	});
}

void MainWindow::openSaveFailureBox()
{
	// The one place that opens the box and sets its flags: it is shown once per run.
	save_failure_pending_ = false;
	save_failure_shown_ = true;
	QMessageBox::warning(this, tr("Settings not saved"), saveFailureNoticeText());
}

void MainWindow::showOlderNotice()
{
	// Another box or dialog is open, or the menu is in use: the notice waits and the next poll queues this again. A closing
	// window opens none (the one for a failed save has been handled by closeEvent's own save).
	if (closing_ || noticeMustWait())
		return;
	if (save_failure_pending_) {
		openSaveFailureBox();
	} else if (framegen_notice_pending_) {
		framegen_notice_pending_ = false;
		settings_.framegen_vsync_notice_shown = true;
		scheduleSave();
		QMessageBox::information(this, tr("Frame generation and VSync"), frameGenVsyncNoticeText());
	} else if (adaptive_notice_pending_) {
		adaptive_notice_pending_ = false;
		settings_.framegen_adaptive_notice_shown = true;
		scheduleSave();
		QMessageBox::information(this, tr("Adaptive frame generation"), adaptiveNoticeText());
	}
	queueOlderNotices(); // the other one, if it waits, in a box of its own
}

void MainWindow::scheduleSave()
{
	save_timer_.start();
}

void MainWindow::saveNow()
{
	if (test_pattern_ || settings_path_.isEmpty())
		return;
	// In fullscreen, the geometry the window had when fullscreen was entered.
	settings_.window_geometry = isFullScreen() ? normal_geometry_ : saveGeometry();
	if (!SaveSettings(settings_path_, settings_))
		showSaveFailureNoticeOnce();
}

// "The settings could not be saved.", once per run, in a message box: a status bar message would be
// replaced by the next one within seconds. In a check's window the text is recorded instead.
void MainWindow::showSaveFailureNoticeOnce()
{
	if (save_failure_shown_)
		return;
	if (checks_only_) {
		save_failure_shown_ = true;
		notices_for_check_ << saveFailureNoticeText();
		return;
	}
	if (closing_) {
		// The window closes: nothing posted would run, so the box opens now (also one that was waiting), unless another box
		// is open.
		if (QApplication::activeModalWidget())
			return;
		openSaveFailureBox();
		return;
	}
	if (save_failure_pending_)
		return;
	// Posted, and kept waiting while a menu or another box is open, so that boxes never stack and never close a menu.
	save_failure_pending_ = true;
	queueOlderNotices();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
	closing_ = true;
	poll_timer_.stop();
	save_timer_.stop();
	advanced_timer_.stop();
	stage_->setDisplayTiming(false);
	stage_->setScalingTiming(false);
	stage_->setGeneratorTiming(false);
	saveNow();
	save_timer_.stop(); // saveNow may have waited for an open message box; the window is closing
	closed_ns_ = NowNs(); // the output stops here: the end of what a check counts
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
