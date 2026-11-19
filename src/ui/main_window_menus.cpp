// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the menu bar: every menu and its actions
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <QActionGroup>
#include <QApplication>
#include <QDesktopServices>
#include <QFrame>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QUrl>
#include "core/frame_limit.h"
#include "engine/engine.h"
#include "output/output_stage.h"
#include "ui/crop_dialog.h"
#include "ui/frame_rate_limit_dialog.h"
#include "ui/scale_factor_dialog.h"
#include "ui/settings_dialog.h"
#include "ui/sharpness_dialog.h"
#include "ui/target_frame_rate_dialog.h"
#include "ui/theme.h"

using namespace yavcu;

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
	// Always x3 and Always x4 (plan 9): the program's own generator at 3 or 4 times the game's rate, held to the monitor's.
	for (const int n : {3, 4}) {
		const FrameGenMode mode = n == 3 ? FrameGenMode::X3 : FrameGenMode::X4;
		QAction *fixed = framegen_menu->addAction(n == 3 ? tr("Always x&3") : tr("Always x&4"));
		fixed->setObjectName(QStringLiteral("frameGen%1").arg(n + 1)); // frameGen4, frameGen5
		fixed->setCheckable(true);
		framegen_group->addAction(fixed);
		fixed->setChecked(settings_.framegen_mode == mode);
		fixed->setStatusTip(n == 3 ? tr("The program's own frame generator shows three frames for each of the game's, at most the "
						 "monitor's refresh rate, a game frame later.")
					   : tr("The program's own frame generator shows four frames for each of the game's, at most the "
						 "monitor's refresh rate, a game frame later."));
		connect(fixed, &QAction::triggered, this, [this, mode] { applyFrameGenMode(mode); });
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

	// Video > Frame Rate Limit (plan 12): at most N new pictures a second; exclusive with frame generation.
	QMenu *limit_menu = video->addMenu(tr("Frame Rate &Limit"));
	limit_menu->setObjectName(QStringLiteral("frameRateLimit"));
	QActionGroup *limit_group = new QActionGroup(limit_menu);
	limit_group->setExclusive(true);
	QAction *limit_off = limit_menu->addAction(tr("&Off"));
	limit_off->setObjectName(QStringLiteral("frameLimit0"));
	limit_off->setCheckable(true);
	limit_group->addAction(limit_off);
	connect(limit_off, &QAction::triggered, this, [this] { applyFrameRateLimit(0); });
	const QString preset_names[5] = {tr("1&0 fps"), tr("1&5 fps"), tr("&20 fps"), tr("2&4 fps"), tr("&30 fps")};
	for (int i = 0; i < 5; ++i) {
		const int fps = kFrameLimitPresets[(size_t)i];
		QAction *preset = limit_menu->addAction(preset_names[i]);
		preset->setObjectName(QStringLiteral("frameLimit%1").arg(fps));
		preset->setCheckable(true);
		limit_group->addAction(preset);
		connect(preset, &QAction::triggered, this, [this, fps] { applyFrameRateLimit(fps); });
	}
	limit_menu->addSeparator();
	QAction *limit_custom = limit_menu->addAction(tr("&Custom..."));
	limit_custom->setObjectName(QStringLiteral("frameLimitCustom"));
	limit_custom->setCheckable(true); // ticked while a value that is no preset is in effect
	limit_custom->setStatusTip(tr("Choose any frame rate limit from 1 to 240 frames a second."));
	limit_group->addAction(limit_custom);
	connect(limit_custom, &QAction::triggered, this, [this] {
		FrameRateLimitDialog dialog(settings_.frame_rate_limit, this);
		if (dialog.exec() == QDialog::Accepted && dialog.fps() != settings_.frame_rate_limit)
			applyFrameRateLimit(dialog.fps());
		else
			syncFrameLimitActions(); // the group ticked Custom... on the click: put the tick back
	});
	limit_menu->setStatusTip(tr("Show at most this many new pictures a second. Turns frame generation off."));
	syncFrameLimitActions();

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

	QMenu *audio = buildAudioMenu();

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
