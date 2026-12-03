// SPDX-License-Identifier: GPL-2.0-or-later
// The Video menu's entries the main window and the preview window share (plan 13); the code moved from
// main_window_menus.cpp, main_window_video.cpp and their dialogs' call sites.
#include "ui/video_menu.h"
#include <QActionGroup>
#include <QCoreApplication>
#include <iterator>
#include "core/frame_limit.h"
#include "core/status_text.h"
#include "ui/frame_rate_limit_dialog.h"
#include "ui/scale_factor_dialog.h"
#include "ui/sharpness_dialog.h"
#include "ui/target_frame_rate_dialog.h"

using namespace yavcu;

// The texts keep the main window's translation context.
static QString tr(const char *text)
{
	return QCoreApplication::translate("MainWindow", text);
}

QMenu *AddFrameGenMenu(QMenu *video, const Settings &s, const VideoMenuActions &a)
{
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
		choice->setChecked(s.framegen_mode == framegen_modes[i]);
		const FrameGenMode mode = framegen_modes[i];
		QObject::connect(choice, &QAction::triggered, video, [a, mode] { a.frame_gen(mode); });
	}
	// Always x3 and Always x4 (plan 9): the program's own generator at 3 or 4 times the game's rate, held to the monitor's.
	for (const int n : {3, 4}) {
		const FrameGenMode mode = n == 3 ? FrameGenMode::X3 : FrameGenMode::X4;
		QAction *fixed = framegen_menu->addAction(n == 3 ? tr("Always x&3") : tr("Always x&4"));
		fixed->setObjectName(QStringLiteral("frameGen%1").arg(n + 1)); // frameGen4, frameGen5
		fixed->setCheckable(true);
		framegen_group->addAction(fixed);
		fixed->setChecked(s.framegen_mode == mode);
		fixed->setStatusTip(n == 3 ? tr("The program's own frame generator shows three frames for each of the game's, at most the "
						 "monitor's refresh rate, a game frame later.")
					   : tr("The program's own frame generator shows four frames for each of the game's, at most the "
						 "monitor's refresh rate, a game frame later."));
		QObject::connect(fixed, &QAction::triggered, video, [a, mode] { a.frame_gen(mode); });
	}
	QAction *adaptive = framegen_menu->addAction(tr("A&daptive (to the target frame rate)"));
	adaptive->setObjectName(QStringLiteral("frameGen3"));
	adaptive->setCheckable(true);
	framegen_group->addAction(adaptive);
	adaptive->setChecked(s.framegen_mode == FrameGenMode::Adaptive);
	adaptive->setStatusTip(tr("The program's own frame generator shows the game at the target frame rate, a game frame later."));
	QObject::connect(adaptive, &QAction::triggered, video, [a] { a.frame_gen(FrameGenMode::Adaptive); });
	// Driver (plan 18): real frames in fullscreen with VSync off, for AMD Fluid Motion Frames.
	QAction *driver = framegen_menu->addAction(tr("D&river (Fluid Motion Frames)"));
	driver->setObjectName(QStringLiteral("frameGen6"));
	driver->setCheckable(true);
	framegen_group->addAction(driver);
	driver->setChecked(s.framegen_mode == FrameGenMode::Driver);
	driver->setStatusTip(tr("Show real frames in fullscreen with VSync off, for AMD Fluid Motion Frames turned on in AMD Software."));
	driver->setProperty("normalTip", driver->statusTip()); // UpdateDriverTip puts it back after Direct3D 10
	QObject::connect(driver, &QAction::triggered, video, [a] { a.frame_gen(FrameGenMode::Driver); });
	framegen_menu->addSeparator();
	QAction *target = framegen_menu->addAction(tr("&Target Frame Rate..."));
	target->setObjectName(QStringLiteral("targetFrameRate"));
	target->setStatusTip(tr("Choose the frame rate Adaptive frame generation shows."));
	QObject::connect(target, &QAction::triggered, video, [a] { a.target_fps(); });
	// Plan 20: the program's own generator's quality, Lossless Scaling's names; kept and unused with Off, Auto, Always x2 and
	// Driver (the status tips say where they apply).
	framegen_menu->addSeparator();
	QMenu *flow = framegen_menu->addMenu(tr("Flow &Scale"));
	flow->setObjectName(QStringLiteral("flowScale"));
	flow->setStatusTip(tr("The resolution the program's own frame generator measures motion at. Lower is faster and misses small "
			      "moving details. Used by Adaptive, x3 and x4."));
	flow->menuAction()->setStatusTip(flow->statusTip()); // the parent menu's entry shows its action's tip, not the menu's
	QActionGroup *flow_group = new QActionGroup(flow);
	flow_group->setExclusive(true);
	for (const int percent : kFlowScales) {
		QAction *choice = flow->addAction(QString::fromStdString(FlowScaleMenuText(percent)));
		choice->setObjectName(QString::fromStdString(FlowScaleObjectName(percent)));
		choice->setCheckable(true);
		flow_group->addAction(choice);
		choice->setChecked(s.framegen_quality.flow_scale == percent);
		QObject::connect(choice, &QAction::triggered, video, [a, percent] { a.flow_scale(percent); });
	}
	QAction *performance = framegen_menu->addAction(tr("&Performance Mode"));
	performance->setObjectName(QStringLiteral("performanceMode"));
	performance->setCheckable(true);
	performance->setChecked(s.framegen_quality.performance);
	performance->setStatusTip(tr("Fewer refinement passes in the program's own frame generator: faster, slightly rougher. Used "
				     "by Adaptive, x3 and x4."));
	// triggered, not toggled: a tick set by TickGeneratorQuality does not choose anything.
	QObject::connect(performance, &QAction::triggered, video, [a](bool on) { a.performance(on); });
	return framegen_menu;
}

// Video > Frame Rate Limit (plan 12): at most N new pictures a second; exclusive with frame generation.
QMenu *AddFrameLimitMenu(QMenu *video, const Settings &s, const VideoMenuActions &a)
{
	QMenu *limit_menu = video->addMenu(tr("Frame Rate &Limit"));
	limit_menu->setObjectName(QStringLiteral("frameRateLimit"));
	QActionGroup *limit_group = new QActionGroup(limit_menu);
	limit_group->setExclusive(true);
	QAction *limit_off = limit_menu->addAction(tr("&Off"));
	limit_off->setObjectName(QStringLiteral("frameLimit0"));
	limit_off->setCheckable(true);
	limit_group->addAction(limit_off);
	QObject::connect(limit_off, &QAction::triggered, video, [a] { a.frame_limit(0); });
	const QString preset_names[5] = {tr("1&0 fps"), tr("1&5 fps"), tr("&20 fps"), tr("2&4 fps"), tr("&30 fps")};
	for (int i = 0; i < 5; ++i) {
		const int fps = kFrameLimitPresets[(size_t)i];
		QAction *preset = limit_menu->addAction(preset_names[i]);
		preset->setObjectName(QStringLiteral("frameLimit%1").arg(fps));
		preset->setCheckable(true);
		limit_group->addAction(preset);
		QObject::connect(preset, &QAction::triggered, video, [a, fps] { a.frame_limit(fps); });
	}
	limit_menu->addSeparator();
	QAction *limit_custom = limit_menu->addAction(tr("&Custom..."));
	limit_custom->setObjectName(QStringLiteral("frameLimitCustom"));
	limit_custom->setCheckable(true); // ticked while a value that is no preset is in effect
	limit_custom->setStatusTip(tr("Choose any frame rate limit from 1 to 240 frames a second."));
	limit_group->addAction(limit_custom);
	// The caller puts the tick back when the dialog is cancelled or unchanged (the group ticked Custom... on the click).
	QObject::connect(limit_custom, &QAction::triggered, video, [a] { a.frame_limit_custom(); });
	limit_menu->setStatusTip(tr("Show at most this many new pictures a second. Turns frame generation off."));
	limit_menu->menuAction()->setStatusTip(limit_menu->statusTip()); // the parent menu's entry shows its action's tip
	TickFrameLimit(limit_menu, s.frame_rate_limit);
	return limit_menu;
}

QAction *AddVsyncAction(QMenu *video, const Settings &s, const VideoMenuActions &a)
{
	QAction *vsync = video->addAction(tr("&VSync"));
	vsync->setObjectName(QStringLiteral("vsync"));
	vsync->setCheckable(true);
	vsync->setChecked(s.vsync);
	vsync->setStatusTip(tr("Present with the monitor's refresh. Frame generation always uses it."));
	QObject::connect(vsync, &QAction::toggled, video, [a](bool on) { a.vsync(on); });
	return vsync;
}

QMenu *AddScalingMenu(QMenu *video, const Settings &s, const VideoMenuActions &a, QAction **sharpness_action)
{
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
		choice->setChecked(s.scaling == filter);
		QObject::connect(choice, &QAction::triggered, video, [a, filter] { a.scaling(filter); });
	}
	scaling_menu->addSeparator();
	QAction *sharpness = scaling_menu->addAction(tr("S&harpness..."));
	sharpness->setObjectName(QStringLiteral("sharpness"));
	QObject::connect(sharpness, &QAction::triggered, video, [a] { a.sharpness(); });
	QAction *scale_factor = scaling_menu->addAction(tr("Scale Fac&tor..."));
	scale_factor->setObjectName(QStringLiteral("scaleFactor"));
	QObject::connect(scale_factor, &QAction::triggered, video, [a] { a.scale_factor(); });
	if (sharpness_action)
		*sharpness_action = sharpness;
	return scaling_menu;
}

void TickFrameLimit(QObject *root, int fps)
{
	const QString name = fps <= 0              ? QStringLiteral("frameLimit0")
			     : IsFrameLimitPreset(fps) ? QStringLiteral("frameLimit%1").arg(fps)
						       : QStringLiteral("frameLimitCustom");
	if (QAction *action = root->findChild<QAction *>(name))
		action->setChecked(true);
}

void TickGeneratorQuality(QObject *root, const GeneratorQuality &quality)
{
	if (QAction *flow = root->findChild<QAction *>(QString::fromStdString(FlowScaleObjectName(quality.flow_scale))))
		flow->setChecked(true);
	if (QAction *performance = root->findChild<QAction *>(QStringLiteral("performanceMode")))
		performance->setChecked(quality.performance);
}

void TickFrameGen(QObject *root, FrameGenMode mode)
{
	static const char *const names[7] = {"frameGen0", "frameGen1", "frameGen2", "frameGen3", "frameGen4", "frameGen5", "frameGen6"};
	// The object names follow FrameGenMode's values: Off 0, Auto 1, Always 2, Adaptive 3, X3 4, X4 5, Driver 6.
	if ((unsigned)mode >= std::size(names))
		return;
	if (QAction *action = root->findChild<QAction *>(QString::fromLatin1(names[(int)mode])))
		action->setChecked(true);
}

void UpdateDriverTip(QObject *root, bool on_d3d10)
{
	QAction *driver = root->findChild<QAction *>(QStringLiteral("frameGen6"));
	if (!driver)
		return;
	const QString tip = on_d3d10 ? QString::fromStdString(DriverNotOnD3D10Tip()) : driver->property("normalTip").toString();
	if (driver->statusTip() != tip)
		driver->setStatusTip(tip);
}

void UpdateSharpnessAction(QAction *sharpness, ScalingFilter filter)
{
	const bool has = FilterInfo(filter).has_sharpness;
	sharpness->setEnabled(has);
	sharpness->setStatusTip(has ? tr("Set the sharpness of the chosen filter.")
				    : tr("The chosen filter has no sharpness setting."));
}

bool AskTargetFps(QWidget *parent, int current, int *chosen)
{
	TargetFrameRateDialog dialog(current, parent);
	if (dialog.exec() != QDialog::Accepted || dialog.targetFps() == current)
		return false;
	*chosen = dialog.targetFps();
	return true;
}

bool AskFrameLimit(QWidget *parent, int current, int *chosen)
{
	FrameRateLimitDialog dialog(current, parent);
	if (dialog.exec() != QDialog::Accepted || dialog.fps() == current)
		return false;
	*chosen = dialog.fps();
	return true;
}

bool AskSharpness(QWidget *parent, const Settings &s, int *chosen)
{
	const int current = SharpnessOf(s, s.scaling);
	if (current < 0)
		return false;
	SharpnessDialog dialog(current, QString::fromLatin1(FilterInfo(s.scaling).name), parent);
	if (dialog.exec() != QDialog::Accepted || dialog.sharpness() == current)
		return false;
	*chosen = dialog.sharpness();
	return true;
}

bool AskScaleFactor(QWidget *parent, const Settings &s, ScaleMode *mode, int *percent)
{
	ScaleFactorDialog dialog(s.scale_mode, s.scale_percent, parent);
	if (dialog.exec() != QDialog::Accepted)
		return false;
	const bool same = dialog.mode() == s.scale_mode &&
			  (dialog.mode() == ScaleMode::Fit || dialog.percent() == s.scale_percent);
	if (same)
		return false;
	*mode = dialog.mode();
	*percent = dialog.percent();
	return true;
}
