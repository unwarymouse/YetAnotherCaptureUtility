// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the menu bar: every menu and its actions
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <QActionGroup>
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFrame>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>
#include "core/gpu_choice.h"
#include "core/record_presets.h"
#include "core/renderer.h"
#include "engine/adapters.h"
#include "engine/engine.h"
#include "output/output_stage.h"
#include "reshade/reshade_filter.h"
#include "ui/crop_dialog.h"
#include "ui/filters_window.h"
#include "ui/plugins_dialog.h"
#include "ui/preview_window.h"
#include "ui/record_dialog.h"
#include "ui/settings_dialog.h"
#include "ui/theme.h"
#include "ui/video_menu.h"

using namespace yavcu;

void MainWindow::buildMenus()
{
	QMenu *file = menuBar()->addMenu(tr("&File"));
	QAction *source_action = file->addAction(tr("Capture &Source..."));
	source_action->setObjectName(QStringLiteral("captureSource"));
	source_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
	connect(source_action, &QAction::triggered, this, &MainWindow::chooseCaptureSource);
	// Plan 27: File > Start Recording (Ctrl+R) and Recording Settings.... The key comes from the settings (the Settings dialog's
	// seventh row); holding it must not stop the recording at once.
	record_action_ = file->addAction(tr(RecordStartText()));
	record_action_->setObjectName(QStringLiteral("record"));
	if (!settings_.key_record.isEmpty())
		record_action_->setShortcut(QKeySequence::fromString(settings_.key_record, QKeySequence::PortableText));
	record_action_->setAutoRepeat(false);
	connect(record_action_, &QAction::triggered, this, &MainWindow::toggleRecording);
	record_settings_action_ = file->addAction(tr(RecordSettingsMenuText()));
	record_settings_action_->setObjectName(QStringLiteral("recordSettings"));
	connect(record_settings_action_, &QAction::triggered, this, [this] {
		if (engine_.recording())
			return; // the entry is greyed while recording; a key cannot reach it, but a check may
		RecordDialog dialog(settings_, engine_, this);
		if (dialog.exec() != QDialog::Accepted)
			return;
		dialog.apply(&settings_);
		scheduleSave();
	});
	QAction *settings_action = file->addAction(tr("Se&ttings..."));
	settings_action->setObjectName(QStringLiteral("settings"));
	connect(settings_action, &QAction::triggered, this, [this] {
		SettingsDialog dialog(screenshotKeys(), shortcutUses(), this);
		if (dialog.exec() != QDialog::Accepted)
			return;
		applyScreenshotKeys(dialog.keys());
	});
	buildProfileMenu(file); // plan 25: File > Profile, before the separator above Exit
	file->addSeparator();
	QAction *exit_action = file->addAction(tr("E&xit"));
	exit_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
	// Posted: the close may ask the closing question (plan 25), and a menu action's slot must not start a box's event loop.
	connect(exit_action, &QAction::triggered, this, [this] {
		QTimer::singleShot(0, this, [this] {
			if (!closing_)
				close();
		});
	});

	QMenu *view = menuBar()->addMenu(tr("&View"));
	fullscreen_action_ = view->addAction(tr("&Fullscreen"));
	fullscreen_action_->setObjectName(QStringLiteral("fullscreen"));
	fullscreen_action_->setCheckable(true);
	fullscreen_action_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Return)); // F11 is Take Screenshot (Raw)
	fullscreen_action_->setAutoRepeat(false); // holding the key must not flip it back and forth
	connect(fullscreen_action_, &QAction::triggered, this, &MainWindow::toggleFullscreen);

	on_top_action_ = view->addAction(tr("Always on &Top"));
	on_top_action_->setObjectName(QStringLiteral("alwaysOnTop"));
	on_top_action_->setCheckable(true);
	on_top_action_->setChecked(settings_.always_on_top);
	connect(on_top_action_, &QAction::toggled, this, [this](bool on) {
		settings_.always_on_top = on;
		setAlwaysOnTop(on);
		scheduleSave();
		if (on)
			showOnTopClickNoticeOnce(); // a click on the picture goes to the focused program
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
		// The volume control is in the status bar: a hidden one must not keep the keyboard focus (with the picture shown no
		// other control takes it, so Tab would go nowhere and the arrow keys would change the volume unseen).
		if (!on && volumeControlHasFocus())
			focusCurrentPage();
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

	// Plan 13: a second window with the same capture and video settings of its own.
	preview_action_ = view->addAction(tr("Pre&view Window"));
	preview_action_->setObjectName(QStringLiteral("previewWindow"));
	preview_action_->setCheckable(true);
	preview_action_->setStatusTip(tr("Show the capture in a second window with video settings of its own."));
	connect(preview_action_, &QAction::triggered, this, [this](bool on) { setPreviewOpen(on); });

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
	const VideoMenuActions actions = mainVideoActions();
	AddFrameGenMenu(video, settings_, actions);
	AddFrameLimitMenu(video, settings_, actions);

	aspect_action_ = video->addAction(tr("&Keep Aspect Ratio"));
	aspect_action_->setObjectName(QStringLiteral("keepAspect"));
	aspect_action_->setCheckable(true);
	aspect_action_->setChecked(settings_.keep_aspect);
	connect(aspect_action_, &QAction::toggled, this, [this](bool on) {
		settings_.keep_aspect = on;
		stage_->setKeepAspect(on);
		if (preview_)
			preview_->followKeepAspect(on);
		scheduleSave();
	});

	AddVsyncAction(video, settings_, actions);

	// Plan 16: Video > Renderer, the main window's only (the preview follows it).
	QMenu *renderer_menu = video->addMenu(tr("&Renderer"));
	renderer_menu->setObjectName(QStringLiteral("renderer"));
	renderer_menu->setStatusTip(tr("Choose the graphics interface that draws the picture."));
	// The entry in the parent menu shows its action's status tip, not the menu's own: both carry it (as File > Profile does).
	renderer_menu->menuAction()->setStatusTip(renderer_menu->statusTip());
	QActionGroup *renderer_group = new QActionGroup(renderer_menu);
	renderer_group->setExclusive(true);
	const struct {
		Renderer renderer;
		const char *object;
		QString text;
	} renderer_entries[] = {
		{Renderer::D3D10, "renderer10", tr("Direct3D 1&0")},
		{Renderer::D3D11, "renderer11", tr("Direct3D 1&1")},
		{Renderer::D3D12, "renderer12", tr("Direct3D 1&2")},
	};
	for (const auto &entry : renderer_entries) {
		QAction *choice = renderer_menu->addAction(entry.text);
		choice->setObjectName(QString::fromLatin1(entry.object));
		choice->setCheckable(true);
		choice->setChecked(settings_.renderer == entry.renderer);
		renderer_group->addAction(choice);
		const Renderer renderer = entry.renderer;
		connect(choice, &QAction::triggered, this, [this, renderer] { applyRenderer(renderer); });
	}

	// Plan 23: Video > Preferred GPU, the main window's only (the preview uses the engine's adapter too). Taken at the next start.
	QMenu *gpu_menu = video->addMenu(QString::fromStdString(PreferredGpuMenuText()));
	gpu_menu->setObjectName(QStringLiteral("preferredGpu"));
	gpu_menu->setStatusTip(QString::fromStdString(PreferredGpuStatusTip()));
	gpu_menu->menuAction()->setStatusTip(gpu_menu->statusTip()); // what the Video menu's entry shows
	QActionGroup *gpu_group = new QActionGroup(gpu_menu);
	gpu_group->setExclusive(true);
	gpu_names_.clear();
	for (const DxgiAdapter &a : ListAdapters())
		gpu_names_.push_back(a.written_name);
	const int saved = FindAdapter(gpu_names_, settings_.gpu.toStdString());
	gpu_ticked_ = saved + 1; // 0: Automatic, also for a saved name that is missing
	for (int number = 0; number <= (int)gpu_names_.size(); ++number) {
		const QString text = number == 0 ? QString::fromStdString(GpuAutomaticText())
						 : QString::fromStdString(GpuEntryText(number, gpu_names_[(size_t)number - 1]));
		QAction *choice = gpu_menu->addAction(text);
		choice->setObjectName(QString::fromStdString(GpuEntryObjectName(number)));
		choice->setCheckable(true);
		choice->setChecked(number == gpu_ticked_);
		gpu_group->addAction(choice);
		connect(choice, &QAction::triggered, this, [this, number] { applyPreferredGpu(number); });
	}

	addDeinterlaceMenu(video); // plan 26: after Preferred GPU, before Crop...
	QAction *crop_action = video->addAction(tr("&Crop..."));
	crop_action->setObjectName(QStringLiteral("crop"));
	connect(crop_action, &QAction::triggered, this, [this] {
		CropDialog dialog(crop(), sourceSize(), this);
		if (dialog.exec() != QDialog::Accepted || dialog.crop() == crop())
			return;
		applyCrop(dialog.crop());
	});

	AddScalingMenu(video, settings_, actions, &sharpness_action_);
	updateSharpnessAction();

	// Plan 15: the capture's video filters. The preview's menus do not get the entry: there is one filter chain, on the capture.
	video->addSeparator();
	QAction *video_filters = video->addAction(tr("&Filters..."));
	video_filters->setObjectName(QStringLiteral("videoFilters"));
	video_filters->setStatusTip(tr("Add, change and order the video filters of the capture."));
	connect(video_filters, &QAction::triggered, this, [this] { openFiltersWindow(FilterKind::Video); });
	video_filters_on_action_ = addFiltersOnAction(video, FilterKind::Video);

	QMenu *audio = buildAudioMenu();

	QMenu *help = menuBar()->addMenu(tr("&Help"));
	help->setObjectName(QStringLiteral("helpMenu"));
	QAction *about = help->addAction(tr("&About"));
	connect(about, &QAction::triggered, this, [this] {
		QMessageBox::about(this, tr("About"),
				   tr("Yet Another Video Capture Utility %1\n\n"
				      "A live viewer for capture cards, built on the OBS Studio engine (libobs).\n\n"
				      "Licence: GNU General Public License, version 2 or later.\n\n"
				      "Contains code from AMD FidelityFX FSR 1 and CAS (MIT licence), NVIDIA Image Scaling (MIT licence), "
				      "Qualcomm Snapdragon Game Super Resolution (BSD 3-clause licence), Anime4K by bloc97 (MIT licence), "
				      "xBR by Hyllian (MIT licence) and OBS Studio's properties panel (GNU General Public License, version 2 or later). "
				      "Their licence texts are in the folder third-party-licences "
				      "beside the program.")
					   .arg(QApplication::applicationVersion()));
	});
	QAction *plugins = help->addAction(tr("&Plugins..."));
	plugins->setObjectName(QStringLiteral("plugins"));
	connect(plugins, &QAction::triggered, this, [this] {
		PluginsDialog dialog(engine_.plugins(), settings_.plugins, this);
		if (checks_only_)
			dialog.setAttribute(Qt::WA_ShowWithoutActivating); // a check's window never takes the keyboard focus
		if (dialog.exec() != QDialog::Accepted)
			return;
		const yavcu::PluginSettings chosen = dialog.pluginSettings();
		if (chosen == settings_.plugins)
			return;
		applyPluginSettings(chosen);
	});
	QAction *log_folder = help->addAction(tr("Open &Log Folder"));
	connect(log_folder, &QAction::triggered, this,
		[this] { QDesktopServices::openUrl(QUrl::fromLocalFile(data_folder_)); });

	menus_ = {file, view, video, audio, help};
	// The menu bar is hidden in fullscreen; adding the actions to the window keeps their shortcuts alive.
	for (QMenu *menu : menus_)
		addActions(menu->actions());
}

void MainWindow::applyPluginSettings(const yavcu::PluginSettings &plugins)
{
	settings_.plugins = plugins;
	scheduleSave();
	feedback(tr("Plugin changes apply when the program starts again."));
}

void MainWindow::openFiltersWindow(FilterKind kind)
{
	QPointer<FiltersWindow> &window = kind == FilterKind::Video ? video_filters_ : audio_filters_;
	if (!window) {
		window = new FiltersWindow(*this, engine_, kind, checks_only_);
		window->setAttribute(Qt::WA_DeleteOnClose);
		window->show(); // without being activated in a check's window (its constructor's attribute)
		return;
	}
	if (window->isMinimized())
		window->setWindowState(window->windowState() & ~Qt::WindowMinimized); // show() alone leaves it minimized
	window->show();
	// A check's window never raises or activates its windows (they stay in the background).
	if (!checks_only_) {
		window->raise();
		window->activateWindow();
	}
}

FiltersWindow *MainWindow::filtersWindow(FilterKind kind) const
{
	return kind == FilterKind::Video ? video_filters_.data() : audio_filters_.data();
}

void MainWindow::filtersChanged()
{
	filters_dirty_ = true;
	takeReshadeLastFolder();
	scheduleSave();
}

void MainWindow::takeReshadeLastFolder()
{
	// Plan 24: the Shaders folder last used in a ReShade filter is kept in the settings ([reshade] last_folder). It is taken
	// here and again before each save: OBS's panel reports a changed folder before the folder's own callback records it.
	const QString last = QString::fromStdString(yavcu::ReshadeLastFolder());
	// The program's own shaders folder is the start folder again at the next start, so it is not written (plan 25); an
	// earlier folder written before is cleared then, or the next start would begin there.
	if (last.isEmpty())
		return;
	const bool program_folder = !reshade_program_shaders_.isEmpty() &&
				    QDir::cleanPath(QDir::fromNativeSeparators(last))
					    .compare(QDir::cleanPath(QDir::fromNativeSeparators(reshade_program_shaders_)), Qt::CaseInsensitive) == 0;
	settings_.reshade_last_folder = program_folder ? QString() : last;
}

void MainWindow::forgetCrashedFilter(FilterKind kind, const QString &name)
{
	std::vector<std::string> crashed;
	for (const QString &item : settings_.filters.crashed)
		crashed.push_back(item.toStdString());
	settings_.filters.crashed.clear();
	for (const std::string &item : WithoutCrashedFilter(crashed, kind, name.toStdString()))
		settings_.filters.crashed.append(QString::fromStdString(item));
	scheduleSave();
}

// The owner's request (2026-11-20): F7 and F8 turn all video or all audio filters off and on at once, for a before and after.
// A tick entry right after the kind's Filters..., ticked at every start (the choice is not saved).
QAction *MainWindow::addFiltersOnAction(QMenu *menu, FilterKind kind)
{
	const bool video = kind == FilterKind::Video;
	QAction *action = menu->addAction(tr("Filters &Enabled"));
	action->setObjectName(video ? QStringLiteral("videoFiltersEnabled") : QStringLiteral("audioFiltersEnabled"));
	action->setCheckable(true);
	action->setChecked(engine_.filtersOn(kind));
	const QString key = video ? settings_.key_video_filters : settings_.key_audio_filters;
	if (!key.isEmpty())
		action->setShortcut(QKeySequence::fromString(key, QKeySequence::PortableText));
	action->setAutoRepeat(false); // holding the key must not flip it back and forth
	action->setStatusTip(video ? tr("Turn all video filters off and on, for a before and after.")
				   : tr("Turn all audio filters off and on, for a before and after."));
	connect(action, &QAction::toggled, this, [this, kind](bool on) { applyFiltersOn(kind, on); });
	return action;
}

void MainWindow::applyFiltersOn(FilterKind kind, bool on)
{
	engine_.setFiltersOn(kind, on);
	const bool video = kind == FilterKind::Video;
	feedback(video ? (on ? tr("Video filters on") : tr("Video filters off"))
		       : (on ? tr("Audio filters on") : tr("Audio filters off")));
	if (FiltersWindow *window = filtersWindow(kind))
		window->updateOffNote();
}

QString MainWindow::filtersOnKey(FilterKind kind) const
{
	return kind == FilterKind::Video ? settings_.key_video_filters : settings_.key_audio_filters;
}

void MainWindow::closeFilterWindows()
{
	if (video_filters_)
		video_filters_->close();
	if (audio_filters_)
		audio_filters_->close();
}
