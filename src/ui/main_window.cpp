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
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QScreen>
#include <QSessionManager>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleHints>
#include <QVBoxLayout>
#include <QWindow>
#include <algorithm>
#include <vector>
#include "app/capture_choice.h"
#include "core/capture_defaults.h"
#include "core/capture_text.h"
#include "core/clock.h"
#include "core/crop.h"
#include "core/display_choice.h"
#include "core/frame_message.h"
#include "core/geometry.h"
#include "core/profiles.h"
#include "core/window_match.h"
#include "core/sound_device.h"
#include "engine/engine.h"
#include "output/d3d11_presenter.h"
#include "output/frame_generator.h"
#include "output/output_stage.h"
#include "reshade/reshade_filter.h"
#include "ui/capture_source_dialog.h"
#include "ui/profile_name_dialog.h"
#include "ui/filters_window.h"
#include "ui/key_capture_dialog.h"
#include "ui/preview_window.h"
#include "ui/theme.h"
#include "ui/video_widget.h"
#include "ui/volume_control.h"
#include "ui/window_shared.h"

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
	c.kind = s.capture_kind;
	c.window.title = s.window_title.toStdString();
	c.window.window_class = s.window_class.toStdString();
	c.window.exe = s.window_exe.toStdString();
	c.display = s.capture_display;
	c.cursor = s.capture_cursor;
	c.window_sound = s.window_sound;
	c.display_sound_window = s.display_sound_window.toStdString();
	c.game_mode = s.game_mode;
	c.game_anticheat = s.game_anticheat;
	return c;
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
// message and then, while the advanced bar is on, its thirteen figures. A screen reader's "read status bar"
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
	  pattern_source_(test_pattern),
	  checks_only_(show_without_activating)
{
	setWindowTitle(QStringLiteral("Yet Another Video Capture Utility"));
	yavcu::SetReshadeLastFolder(settings_.reshade_last_folder.toStdString()); // plan 24
	// A screenshot key, the Sync Test key, a filter toggle's key or the recording key that is not one key (a hand-edited file) reads
	// as its default, and the log says so.
	{
		struct Key {
			QString *text;
			const char *name;
			const char *fallback;
		};
		for (const Key &key : {Key{&settings_.key_screenshot_raw, "screenshot_raw", yavcu::kDefaultKeyRaw},
				       Key{&settings_.key_screenshot_processed, "screenshot_processed", yavcu::kDefaultKeyProcessed},
				       Key{&settings_.key_screenshot_both, "screenshot_both", yavcu::kDefaultKeyBoth},
				       Key{&settings_.key_sync_test, "sync_test", yavcu::kDefaultKeySyncTest},
				       Key{&settings_.key_video_filters, "video_filters", yavcu::kDefaultKeyVideoFilters},
				       Key{&settings_.key_audio_filters, "audio_filters", yavcu::kDefaultKeyAudioFilters},
				       Key{&settings_.key_record, "record", yavcu::kDefaultKeyRecord}}) {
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
	geometry_restored_ = RestoreGeometryOnScreen(*this, settings_.window_geometry, &saved_frame);
	// A preferred display always wins over where the window was last.
	QScreen *preferred_screen = PreferredScreen(settings_.preferred_display);
	if (preferred_screen) {
		engine_.log("preferred display " + std::to_string(settings_.preferred_display) + ": " +
			    preferred_screen->name().toStdString());
	}

	stage_ = std::make_unique<OutputStage>(engine_.frames(), std::make_unique<D3D11Presenter>(engine_.adapterIndex()));
	stage_->setLog([&engine](const std::string &text) { engine.log(text); });
	std::string error;
	stage_->setRenderer(settings_.renderer);
	stage_ok_ = stage_->start(reinterpret_cast<void *>(video_->winId()), &error);
	stage_error_ = QString::fromStdString(error);
	stage_->setKeepAspect(settings_.keep_aspect);
	stage_->setVsync(settings_.vsync);
	stage_->setFrameRateLimit(settings_.frame_rate_limit);
	stage_->setCrop(crop());
	stage_->setScaling(ScalingChoiceOf(settings_));
	stage_->setGeneratorQuality(settings_.framegen_quality);
	connect(video_, &VideoWidget::pixelSizeChanged, this,
		[this](int w, int h) { stage_->resize((uint32_t)w, (uint32_t)h); });
	connect(video_, &VideoWidget::repaintNeeded, this, [this] { stage_->requestRedraw(); });
	connect(video_, &VideoWidget::doubleClicked, this, &MainWindow::toggleFullscreen);
	setUpPictureClicks();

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
	engine_.setDeinterlace(settings_.deinterlace, settings_.field_order); // plan 26: before the first capture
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
	// The preview reopens when it was open at the end of the last run; a check's window never opens it from the settings. Posted,
	// so it opens after this window is shown: this window comes first, and the preview's default place follows its final position.
	if (settings_.preview.open && !checks_only_) {
		QTimer::singleShot(0, this, [this] {
			if (!closing_ && settings_.preview.open)
				setPreviewOpen(true, false); // this window keeps the keyboard focus
		});
	}
	// Windows logoff or shutdown. WM_QUERYENDSESSION may arrive inside the nested loop of a dialog of the preview (the Ask*
	// helpers keep theirs on the stack, parented to the preview), so nothing is destroyed here: deleting the preview would delete
	// that dialog from inside its own loop. The logoff may also be cancelled, and then nothing may have been torn down. The
	// preview's window state goes into the settings, preview.open stays as it is, and the settings are written at once.
	// session_ending_ makes a close of the preview that Qt does later keep preview.open too. A cancelled logoff ends it
	// (WM_ENDSESSION with FALSE, nativeEvent).
	connect(qApp, &QGuiApplication::commitDataRequest, this, [this](QSessionManager &) {
		session_ending_ = true;
		if (preview_)
			preview_->storeWindowForSession();
		for (FiltersWindow *filters : {video_filters_.data(), audio_filters_.data()})
			if (filters)
				filters->storeGeometry(); // an open filter window keeps its place too
		saveNow();
	});
}

MainWindow::~MainWindow()
{
	shutDownPreview(); // its output stage stops before this window's (closeEvent has done it when the window was closed)
	poll_timer_.stop();
	advanced_timer_.stop();
	abortSyncTest();
	if (stage_)
		stage_->stop();
}

void MainWindow::warmShaders()
{
	WarmGeneratorShaders();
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

void MainWindow::startCapture()
{
	if (stack_->currentWidget() == message_) {
		// Show at once that something happens, also when a dead device is tried again.
		showMessage(tr("Starting the capture..."));
	}

	// A running sync test ends here without a result and without a message (abortSyncTest, not finishSyncTest): its beep and its
	// gray frame belong to the source that is about to be replaced, so no figure could be read from them.
	if (sync_running_)
		abortSyncTest();

	// A restart always creates a new source, so no frame of the old one can follow.
	if (!pattern_source_ && engine_.hasSource())
		engine_.clearCapture();
	// The new source may run at another rate: the old one's intervals would otherwise lead the recording's rate, Auto frame
	// generation and the rate shown until the 256 samples were replaced (seconds). Both outputs read the same capture.
	if (stage_)
		stage_->clearCaptureIntervals();
	if (preview_)
		preview_->followCaptureRestart();

	had_frames_ = false;
	signal_lost_ = false;
	baseline_taken_ = false;
	source_w_ = 0;
	source_h_ = 0;
	size_pending_w_ = 0;
	size_pending_h_ = 0;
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
	updateDeinterlaceMenu(); // plan 26: the capture kind may have changed
	// A recording the engine ended for the new source is said now and the menu says Start Recording at once, not at the next
	// poll: a Ctrl+R in between would have started a new recording where a stop was meant.
	takeRecordingEnds();
}

void MainWindow::createCapture()
{
	if (pattern_source_) {
		settings_.device_id = QStringLiteral("test");
		settings_.device_name = QStringLiteral("YAVCU test pattern");
		settings_.resolution = QStringLiteral("640x360");
		settings_.frame_interval = 333333;
	} else if (settings_.capture_kind == CaptureKind::Card && settings_.device_id.isEmpty()) {
		first_start_choice_ran_ = true;
		if (!ChooseFirstCapture(engine_, QString(), &settings_))
			return; // no capture device: poll() says so
		scheduleSave();
	}
	// The canvas takes the chosen size first, so the new source is never drawn on the old canvas.
	// poll() still corrects it for the device default and for a card that delivers another size, and sets it for a window or a
	// display (whose size is not known before the capture runs).
	int w = 0, h = 0;
	if ((pattern_source_ || settings_.capture_kind == CaptureKind::Card) &&
	    ParseResolution(settings_.resolution.toStdString(), &w, &h))
		engine_.setCanvasSize((uint32_t)w, (uint32_t)h);
	if (!first_capture_start_ns_)
		first_capture_start_ns_ = NowNs(); // after the first-start choice: the capture itself starts here
	if (pattern_source_) {
		TestPatternMotion motion;
		motion.interlaced = interlaced_pattern_for_check_; // plan 26
		engine_.setTestPattern(640, 360, 30, false, motion);
	} else {
		engine_.setCapture(ToConfig(settings_));
	}
}

QString MainWindow::captureName() const
{
	if (!pattern_source_ && settings_.capture_kind != CaptureKind::Card) {
		const QString name = QString::fromStdString(engine_.captureName());
		if (!name.isEmpty())
			return name;
		if (settings_.capture_kind == CaptureKind::Display)
			return tr("Display %1").arg(settings_.capture_display);
		return settings_.window_title;
	}
	return settings_.device_name;
}

void MainWindow::updateCaptureField(bool flowing)
{
	if (!stage_ok_) {
		// No capture was tried: nothing could show it.
		const QString device = captureName().isEmpty() ? tr("No capture device") : captureName();
		capture_label_->setText(tr("%1, output unavailable").arg(device));
		return;
	}
	CaptureState state = CaptureState::Flowing;
	if (!flowing)
		state = !had_frames_ && capture_clock_.elapsed() <= 3000 ? CaptureState::Starting : CaptureState::NoSignal;
	capture_label_->setText(QString::fromStdString(
		CaptureLabel(captureName().toStdString(), state, (int)source_w_, (int)source_h_, shownInterval())));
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
	if (!pattern_source_ && settings_.capture_kind != CaptureKind::Card)
		return tr("Capture source changed to %1, %2x%3").arg(captureName(), QString::number(source_w_), QString::number(source_h_));
	QString text = tr("Capture device changed to %1, %2x%3")
			       .arg(settings_.device_name, QString::number(source_w_), QString::number(source_h_));
	const QString fps = QString::fromStdString(FpsText(shownInterval()));
	if (!fps.isEmpty())
		text += tr(" at %1 fps").arg(fps);
	return text;
}

qint64 MainWindow::shownInterval() const
{
	// A window or a display has no rate of its own to show.
	if (!pattern_source_ && settings_.capture_kind != CaptureKind::Card)
		return 0;
	return settings_.resolution.isEmpty() ? 0 : settings_.frame_interval;
}

void MainWindow::chooseCaptureSource()
{
	if (test_pattern_)
		return;
	CaptureSourceDialog dialog(engine_, settings_, this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	applyCaptureSource(dialog);
}

CaptureSourceDialog *MainWindow::captureSourceDialogForCheck()
{
	delete check_source_dialog_;
	check_source_dialog_ = new CaptureSourceDialog(engine_, settings_, this);
	check_source_dialog_->setAttribute(Qt::WA_ShowWithoutActivating);
	connect(check_source_dialog_, &QDialog::accepted, this, [this] {
		if (check_source_dialog_)
			applyCaptureSource(*check_source_dialog_);
	});
	return check_source_dialog_;
}

void MainWindow::useTestPatternForCheck()
{
	if (!test_pattern_)
		return;
	settings_.capture_kind = CaptureKind::Card;
	pattern_source_ = true;
	startCapture();
}

void MainWindow::applyCaptureSource(const CaptureSourceDialog &dialog)
{
	// A card choice without a device cannot be applied (the dialog's OK is disabled then).
	if (dialog.kind() == CaptureKind::Card && dialog.config().device_id.empty())
		return;
	// OK with nothing changed leaves a working capture alone: a restart creates a new source, which would end a running
	// recording. The dialog changes only capture fields, so the whole settings compare as every field it can change. A capture
	// that shows no picture (no frames since its start, or its signal lost) is still restarted: OK is how it is tried again.
	Settings chosen = settings_;
	dialog.apply(&chosen);
	const bool chosen_pattern = test_pattern_ && chosen.capture_kind == CaptureKind::Card;
	if (chosen == settings_ && chosen_pattern == pattern_source_ && had_frames_ && !signal_lost_)
		return;
	settings_ = chosen;
	pattern_source_ = chosen_pattern;
	beginDeviceChange();
	scheduleSave();
	// The sound of a window and of a game is the program's own sound source (plan 21's notice, kept as it is).
	if ((settings_.capture_kind == CaptureKind::Window || settings_.capture_kind == CaptureKind::Game) && settings_.window_sound)
		showWindowSoundNoticeOnce();
}

void MainWindow::chooseCaptureForCheck(const CaptureConfig &chosen, const QString &device_name)
{
	applyDeviceChoice(chosen, device_name);
}

void MainWindow::applyDeviceChoice(const CaptureConfig &chosen, const QString &device_name)
{
	settings_.capture_kind = CaptureKind::Card;
	pattern_source_ = test_pattern_;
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
	engine_.updateWindowCapture(); // a window capture whose window closed or opened again (at most once a second)
	// A focus move held back while the menu was in use goes to the page that is current now.
	if (focus_pending_ && !menuInUse())
		focusCurrentPage();
	uint32_t w = 0, h = 0;
	if (engine_.sourceSize(&w, &h)) {
		// A captured window's size changes at each step of a drag on its edge: a new size is applied only once it has held for
		// 500 ms, so the canvas is not rebuilt at every step. The first size of a capture, and a card's or a display's size, are
		// applied at once.
		const bool changed = w != source_w_ || h != source_h_;
		const bool settle = (settings_.capture_kind == CaptureKind::Window || settings_.capture_kind == CaptureKind::Game) &&
				    source_w_ && source_h_;
		const qint64 now_ms = capture_clock_.elapsed();
		if (!changed) {
			size_pending_w_ = 0; // back to the size applied: a change under way is forgotten
			size_pending_h_ = 0;
		} else if (settle && (w != size_pending_w_ || h != size_pending_h_)) {
			size_pending_w_ = w; // a new size: it is applied once it has held for 500 ms
			size_pending_h_ = h;
			size_pending_ms_ = now_ms;
		}
		if (changed && (!settle || now_ms - size_pending_ms_ >= 500)) {
			source_w_ = w;
			source_h_ = h;
			size_pending_w_ = 0;
			size_pending_h_ = 0;
			if (engine_.setCanvasSize(w, h) == CanvasChange::Changed)
				canvas_changed_ms_ = capture_clock_.elapsed();
		}
	}

	const StatsSnapshot s = stage_->stats();
	// Plans 16 and 19: a fallback from Direct3D 12 or 10 (its box once per run, queued) and the message of a renderer choice.
	std::string fallback;
	Renderer fallback_failed = Renderer::D3D12;
	while (stage_->takeRendererFallback(&fallback, &fallback_failed))
		noteRendererFallback(fallback_failed, QString::fromStdString(fallback));
	updateRendererMessage();
	takeRecordingEnds(); // plan 27: a recording the engine ended (a source or size change) or libobs stopped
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
	// A notice that had to wait (a box or the menu was open) is queued again; queueOlderNotices checks every pending notice itself.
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
	// Frames are flowing when one was presented in the last second or, with a frame rate limit, when frames reached the output
	// (presented or held back) since the last poll or within the last second: at 1 fps the limit presents once a second, so the
	// presents alone would show a stream that runs as lost.
	const bool presented_recently = output_flow_.presentedRecently(s, NowNs());
	const bool flowing = baseline_taken_ && presented_recently && s.presented > presented_at_start_;
	if (flowing)
		had_frames_ = true;
	const std::string output_error = stage_ok_ ? stage_->lastError() : std::string();
	const std::string game_waiting = settings_.capture_kind == CaptureKind::Game && !pattern_source_ ? engine_.gameWaitingText()
												   : std::string();

	if (graphics_lost_) {
		// Nothing can be shown any more; this message stays.
		showPicture(false, tr("The graphics device was reset. Close and restart the program."));
	} else if (!stage_ok_) {
		showPicture(false, tr("The %1 output could not start.\n%2").arg(QString::fromLatin1(stage_->apiName()), stage_error_));
	} else if (!output_error.empty() && !presented_recently) {
		showPicture(false, tr("The %1 output stopped and is being restarted.\n%2")
					   .arg(QString::fromLatin1(stage_->apiName()), QString::fromStdString(output_error)));
	} else if (settings_.capture_kind == CaptureKind::Card && settings_.device_id.isEmpty()) {
		showPicture(false, tr("No capture device was found.\nConnect one, then choose File > Capture Source."));
	} else if (settings_.capture_kind == CaptureKind::Window && !pattern_source_ && engine_.windowWaiting()) {
		// The window is not open (or closed): the engine looks for it again every second and the picture comes back by itself.
		showPicture(false, tr("The window %1 is not open; waiting for it.").arg(captureName()));
	} else if (!game_waiting.empty()) {
		// No game is hooked (yet, or any more): the hook reports in by itself and the picture comes back.
		showPicture(false, QString::fromStdString(game_waiting));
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
		if (settings_.capture_kind == CaptureKind::Card || pattern_source_)
			showPicture(false, tr("No picture from %1.\n"
					      "The device may be missing, in use by another program (such as OBS), "
					      "or have no signal.\nChoose File > Capture Source to try again.")
						   .arg(settings_.device_name));
		else if (settings_.capture_kind == CaptureKind::Game && !engine_.gameCaptureAvailable())
			// The saved Game choice cannot run: the plugin did not load, and the engine says why.
			showPicture(false, tr("%1\nChoose File > Capture Source.").arg(QString::fromStdString(engine_.gameCaptureError())));
		else
			showPicture(false, tr("No picture from %1.\n"
					      "The source may have closed, or be protected from capture.\n"
					      "Choose File > Capture Source to try again.")
						   .arg(captureName()));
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
	if (preview_ && preview_->menuInUse())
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

// The keyboard focus is on the volume control's button or slider. A check's window is never activated, so there the window's
// own focus widget counts; otherwise the application's.
bool MainWindow::volumeControlHasFocus() const
{
	QWidget *focus = checks_only_ ? focusWidget() : QApplication::focusWidget();
	return volume_control_ && focus && volume_control_->isAncestorOf(focus);
}

void MainWindow::feedback(const QString &text, bool about_volume, int timeout_ms)
{
	// While the keyboard focus is on the volume control, the control's own messages (volume and mute) are not shown: a message
	// hides the status bar's normal widgets, and the focused control shows the change itself (plan 10). Any other message takes
	// the focus back to the picture first and is shown as usual, so the control may hide under it without holding the focus.
	if (volumeControlHasFocus()) {
		if (about_volume)
			return;
		focusCurrentPage();
	}
	statusBar()->showMessage(text, timeout_ms);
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
	// The logoff or shutdown was cancelled (by another program or the owner): the session goes on (commitDataRequest).
	if (msg->message == WM_ENDSESSION && !msg->wParam)
		session_ending_ = false;
	// The logoff or shutdown goes ahead: Windows may end the process soon after this message, before closeEvent, so a running
	// recording is finished here (an MP4 left without its index cannot be played). Not at WM_QUERYENDSESSION: that one may still
	// be cancelled, and the recording should then go on. finishRecording does nothing when no recording runs, so a later
	// closeEvent's call is harmless.
	if (msg->message == WM_ENDSESSION && msg->wParam)
		finishRecording();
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
	if (volume_control_)
		volume_control_->setVolume(settings_.volume_percent);
	feedback(settings_.muted ? tr("Volume %1 %, muted").arg(settings_.volume_percent)
				 : tr("Volume %1 %").arg(settings_.volume_percent),
		 true);
	scheduleSave();
}

void MainWindow::toggleFullscreen()
{
	if (isFullScreen()) {
		fullscreen_state_.leave(*this); // without a show(), which may activate the window
		menuBar()->show();
		statusBar()->setVisible(settings_.show_status_bar);
		advanced_bar_->setVisible(settings_.advanced_status_bar);
		if (settings_.advanced_status_bar)
			startAdvancedCycle();
		feedback(tr("Fullscreen off."));
	} else {
		fullscreen_state_.remember(*this);
		menuBar()->hide();
		statusBar()->hide();
		advanced_bar_->hide();
		// Nothing shows the figures in fullscreen, so nothing is measured for them. The setting stays.
		if (settings_.advanced_status_bar)
			stopAdvancedCycle();
		// Without showFullScreen()'s show and activateWindow(): a check's window must not take the keyboard focus.
		fullscreen_state_.enter(*this);
		feedback(tr("Fullscreen on. Escape leaves fullscreen."));
	}
	fullscreen_action_->setChecked(isFullScreen());
	// Driver presents with VSync off in fullscreen only; the field says whether it is on (plan 18).
	updateDriverPresent();
	framegen_label_->setText(frameGenerationText());
}

void MainWindow::setAlwaysOnTop(bool on)
{
	// Qt's window flag would recreate the native windows and invalidate the swap chain.
	SetWindowPos(reinterpret_cast<HWND>(winId()), on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
		     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	updateClickWatch(); // clicks on the picture while another program has the focus (main_window_click.cpp)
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
	QStringList texts = {capture_label_->text()};
	if (!record_label_->isHidden())
		texts << record_label_->text(); // plan 27: only while a recording runs
	texts << output_label_->text() << framegen_label_->text() << api_label_->text() << delay_label_->text()
	      << dropped_label_->text();
	return texts;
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

void MainWindow::scheduleSave()
{
	save_timer_.start();
}

bool MainWindow::saveNow()
{
	const bool saved = writeSettingsAndFilters();
	updateProfileState(); // plan 25: the unsaved mark after each settings and filters save
	return saved;
}

bool MainWindow::writeSettingsAndFilters()
{
	if (profile_loaded_)
		return false; // plan 25: the files are a loaded profile's
	// filters.json (plan 15) first: it is saved also in a check's window and in test-pattern mode, to the file it was given.
	if (filters_dirty_ && !filters_path_.isEmpty()) {
		// The flag stays set when the write failed, so the next save (the close-time one) tries again.
		if (engine_.saveFilters(filters_path_.toStdString()))
			filters_dirty_ = false;
		else
			showSaveFailureNoticeOnce();
	}
	if (test_pattern_ || settings_path_.isEmpty())
		return false;
	// In fullscreen, the geometry the window had when fullscreen was entered.
	settings_.window_geometry = fullscreen_state_.geometryToSave(*this);
	takeReshadeLastFolder();
	if (!SaveSettings(settings_path_, settings_)) {
		showSaveFailureNoticeOnce();
		return false;
	}
	return true;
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

void MainWindow::setPreviewOpen(bool open, bool activate)
{
	if (!open) {
		// The same path as the preview's own close button: its closeEvent stops it and previewClosed() follows.
		if (preview_)
			preview_->close();
		preview_action_->setChecked(false);
		return;
	}
	if (!preview_) {
		preview_ = std::make_unique<PreviewWindow>(*this, engine_, checks_only_ || !activate);
		connect(preview_.get(), &PreviewWindow::closedByUser, this, &MainWindow::previewClosed);
		preview_->show(); // without being activated for a check's window or a reopening at start-up (its constructor's attribute)
		settings_.preview.open = true;
		feedback(tr("Preview window open"));
		scheduleSave();
	}
	preview_action_->setChecked(true);
}

void MainWindow::shutDownPreview()
{
	if (preview_)
		preview_->shutDown();
	preview_.reset();
	closed_preview_.reset();
	if (preview_action_)
		preview_action_->setChecked(false);
}

void MainWindow::previewClosed()
{
	// Called from inside the preview's closeEvent: the window is deleted once that event has returned, never inside it.
	if (!preview_)
		return;
	closed_preview_ = std::move(preview_);
	QTimer::singleShot(0, this, [this] { closed_preview_.reset(); });
	preview_action_->setChecked(false);
	feedback(tr("Preview window closed"));
	scheduleSave();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
	// Plan 25: the unsaved changes of the profile in use are asked about before anything closes. Not when Windows ends the session
	// (the working state is saved as before) or after a profile was loaded (the files are the profile's). Cancel keeps the window
	// open, and a Preferred GPU restart that asked for the close is cancelled with it.
	if (!closing_ && !session_ending_ && !no_closing_question_ && !profile_loaded_) {
		const ProfileAnswer answer = profileChangesAnswer();
		if (answer == ProfileAnswer::Cancel || (answer == ProfileAnswer::Save && !writeProfile(settings_.profile))) {
			restart_requested_ = false;
			event->ignore();
			return;
		}
	}
	closing_ = true;
	// A recording is finished before the settings are saved and the program quits (plan 27).
	finishRecording();
	record_timer_.stop();
	// The preview stops before this window's output stage does; Settings::preview.open stays as it was, so it reopens at the
	// next start, and its geometry is in the settings saved below. It is hidden, not deleted (~MainWindow deletes it): when
	// Windows ends the session, Qt closes the windows from inside the loop of whatever dialog is open, and a dialog of the
	// preview (on the stack, its child) would be deleted from inside its own loop.
	if (preview_) {
		preview_->shutDown();
		preview_->hide();
	}
	if (preview_action_)
		preview_action_->setChecked(false);
	closeFilterWindows(); // their geometry goes into the settings saved below (plan 15)
	if (profile_dialog_)
		profile_dialog_->close();
	poll_timer_.stop();
	save_timer_.stop();
	advanced_timer_.stop();
	abortSyncTest(); // a running sync test stops before the stage does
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
