// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's section of Video > Frame Generation > Driver (plan 18).
#include <QAction>
#include <QActionGroup>
#include <QElapsedTimer>
#include <QMenu>
#include <QString>
#include <QStringList>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/renderer.h"
#include "core/settings.h"
#include "core/status_text.h"
#include "output/output_stage.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;
using check::YesNo;

namespace uicheck {

namespace {

// Leaves frame generation Off, no limit, the window not fullscreen and Direct3D 11 in use on every way out of the section.
struct DriverGuard {
	MainWindow &window;
	~DriverGuard()
	{
		QAction *fullscreen = window.findChild<QAction *>(QStringLiteral("fullscreen"));
		if (fullscreen && window.isFullScreen())
			fullscreen->trigger();
		if (window.settings().frame_rate_limit != 0)
			window.applyFrameRateLimitForCheck(0);
		QAction *gen_off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
		if (gen_off && window.settings().framegen_mode != FrameGenMode::Off)
			gen_off->trigger();
		QAction *d3d11 = window.findChild<QAction *>(QStringLiteral("renderer11"));
		if (d3d11 && window.settings().renderer != Renderer::D3D11)
			d3d11->trigger();
	}
};

QString FrameGenField(const MainWindow &window)
{
	return window.statusTexts().value(2);
}

// Chooses a renderer's entry and waits (at most 6 s) for its message "Renderer: <name>".
bool ChooseRenderer(MainWindow &window, const char *object, const QString &name)
{
	QAction *entry = window.findChild<QAction *>(QString::fromLatin1(object));
	if (!entry)
		return false;
	window.clearMessagesForCheck();
	entry->trigger();
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < 6000 && !window.messagesForCheck().contains(QStringLiteral("Renderer: ") + name))
		RunFor(100);
	RunFor(300); // the next poll carries the tip and the field
	return window.messagesForCheck().contains(QStringLiteral("Renderer: ") + name);
}

} // namespace

void CheckDriverMode(MainWindow &window)
{
	DriverGuard guard{window};
	QMenu *framegen = window.findChild<QMenu *>(QStringLiteral("frameGen"));
	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *adaptive = window.findChild<QAction *>(QStringLiteral("frameGen3"));
	QAction *driver = window.findChild<QAction *>(QStringLiteral("frameGen6"));
	QAction *fullscreen = window.findChild<QAction *>(QStringLiteral("fullscreen"));
	QAction *vsync = window.findChild<QAction *>(QStringLiteral("vsync"));
	OutputStage *stage = window.stageForCheck();
	Check(framegen && off && adaptive && driver && fullscreen && vsync && stage,
	      "Driver (frameGen6), Fullscreen, VSync and the output stage exist");
	if (!framegen || !off || !adaptive || !driver || !fullscreen || !vsync || !stage)
		return;

	// 1. Its place, text, group and status tip, and the access keys of the submenu.
	const QList<QAction *> actions = framegen->actions();
	const QStringList entries = EntryTexts(*framegen);
	QStringList keys;
	const bool keys_unique = UniqueKeys(entries, &keys);
	Line(QStringLiteral("Driver entry: text \"%1\", position %2 (Adaptive %3), checkable %4, same group as Off %5, access keys %6")
		     .arg(driver->text())
		     .arg(actions.indexOf(driver))
		     .arg(actions.indexOf(adaptive))
		     .arg(YesNo(driver->isCheckable()))
		     .arg(YesNo(driver->actionGroup() == off->actionGroup()))
		     .arg(keys.join(QStringLiteral(", "))));
	Check(actions.indexOf(driver) == actions.indexOf(adaptive) + 1,
	      "Driver (frameGen6) follows Adaptive (frameGen3) in the Frame Generation submenu");
	Check(driver->text() == QStringLiteral("D&river (Fluid Motion Frames)"),
	      "the entry reads \"Driver (Fluid Motion Frames)\" with the access key R");
	Check(driver->isCheckable() && driver->actionGroup() && driver->actionGroup() == off->actionGroup() &&
		      driver->actionGroup()->isExclusive(),
	      "Driver is a tick entry of the same exclusive group as Off and Adaptive");
	Check(driver->statusTip() == QStringLiteral("Show real frames in fullscreen with VSync off, for AMD Fluid Motion Frames turned "
						    "on in AMD Software."),
	      "Driver's status tip reads \"Show real frames in fullscreen with VSync off, for AMD Fluid Motion Frames turned on in "
	      "AMD Software.\"");
	Check(keys_unique, "every Frame Generation entry still has an access key and no two share one");
	Check(!window.isFullScreen() && window.settings().frame_rate_limit == 0 && window.settings().framegen_mode == FrameGenMode::Off,
	      "the section starts with the window not fullscreen, no limit and frame generation Off");

	// 2. Choosing it: the message, the setting, the tick, its notice once, and none of the VSync and Adaptive notices.
	const QString driver_notice = QString::fromStdString(DriverNoticeText());
	const QString vsync_notice = QStringLiteral("Frame generation always presents with VSync");
	const QString adaptive_notice = QString::fromStdString(AdaptiveNoticeText());
	const int vsync_before = NoticesWith(window, 0, vsync_notice);
	const int adaptive_before = NoticesWith(window, 0, adaptive_notice);
	Check(NoticesWith(window, 0, driver_notice) == 0 && !window.settings().framegen_driver_notice_shown,
	      "the Driver notice has not been shown before the section");
	// The frame generation and VSync notice's flag is cleared for the choice, so that only the Driver exception can keep that
	// notice away (the flag is put back after the choice). The Adaptive notice's flag is cleared likewise: it is set by the sections
	// before this one, and with it set "no Adaptive notice" could not fail.
	const bool vsync_flag_at_start = window.settings().framegen_vsync_notice_shown;
	const bool adaptive_flag_at_start = window.settings().framegen_adaptive_notice_shown;
	window.setFrameGenVsyncNoticeShownForCheck(false);
	window.setAdaptiveNoticeShownForCheck(false);
	window.clearMessagesForCheck();
	driver->trigger();
	RunFor(300);
	const bool vsync_flag_after_choice = window.settings().framegen_vsync_notice_shown;
	const bool adaptive_flag_after_choice = window.settings().framegen_adaptive_notice_shown;
	window.setFrameGenVsyncNoticeShownForCheck(vsync_flag_at_start);
	window.setAdaptiveNoticeShownForCheck(adaptive_flag_at_start);
	const int driver_notices = NoticesWith(window, 0, QStringLiteral("Driver frame generation shows real frames"));
	Line(QStringLiteral("Driver chosen: messages \"%1\", mode %2, Driver notices %3 (flag %4), VSync notices %5 before and %6 after, "
			    "Adaptive notices %7 before and %8 after")
		     .arg(window.messagesForCheck().join(QStringLiteral(" | ")))
		     .arg((int)window.settings().framegen_mode)
		     .arg(driver_notices)
		     .arg(YesNo(window.settings().framegen_driver_notice_shown))
		     .arg(vsync_before)
		     .arg(NoticesWith(window, 0, vsync_notice))
		     .arg(adaptive_before)
		     .arg(NoticesWith(window, 0, adaptive_notice)));
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Frame generation driver")}) &&
		      window.settings().framegen_mode == FrameGenMode::Driver && driver->isChecked(),
	      "choosing Driver shows the message \"Frame generation driver\", sets the setting and ticks the entry");
	Check(driver_notices == 1 && window.settings().framegen_driver_notice_shown,
	      "the Driver notice (\"Driver frame generation shows real frames ...\") was recorded once and its flag is set");
	Check(NoticesWith(window, 0, vsync_notice) == vsync_before && !vsync_flag_after_choice &&
		      NoticesWith(window, 0, adaptive_notice) == adaptive_before && !adaptive_flag_after_choice,
	      "choosing Driver records no frame generation and VSync notice and no Adaptive notice (both flags were cleared before)");

	// 3. In a window: the field asks for fullscreen, and the stage does not present for the driver.
	Line(QStringLiteral("Driver in the window: field \"%1\", driver presents %2, fullscreen %3")
		     .arg(FrameGenField(window), YesNo(stage->driverPresentForCheck()), YesNo(window.isFullScreen())));
	Check(FrameGenField(window) == QStringLiteral("Driver: fullscreen needed") && !stage->driverPresentForCheck(),
	      "in a window the field reads \"Driver: fullscreen needed\" and the output stage has no driver presents");

	// 4. Fullscreen on (the window's own path, as the other fullscreen checks): VSync off presents, frames flow.
	fullscreen->trigger();
	RunFor(800);
	const quint64 presented_before = window.stats().presented;
	RunFor(1000);
	const quint64 presented = window.stats().presented - presented_before;
	const bool vsync_in_fullscreen = stage->lastPresentVsyncForCheck();
	Line(QStringLiteral("Driver in fullscreen: fullscreen %1, driver presents %2, last present with VSync %3, field \"%4\", %5 frames "
			    "presented in 1 second")
		     .arg(YesNo(window.isFullScreen()), YesNo(stage->driverPresentForCheck()), YesNo(vsync_in_fullscreen),
			  window.frameGenerationTextForCheck())
		     .arg(presented));
	Check(window.isFullScreen() && stage->driverPresentForCheck(), "in fullscreen the output stage has driver presents");
	Check(!vsync_in_fullscreen, "in fullscreen the last present was made with VSync off");
	Check(presented >= 20, "frames flow in fullscreen with driver presents (at least 20 presented in 1 second)");
	Check(window.frameGenerationTextForCheck() == QStringLiteral("Driver: on"),
	      "in fullscreen the frame generation field's text reads \"Driver: on\" (the status bar is hidden)");

	// 5. Fullscreen off: no driver presents, the field asks for fullscreen again.
	fullscreen->trigger();
	RunFor(800);
	Line(QStringLiteral("Driver after fullscreen: fullscreen %1, driver presents %2, last present with VSync %3, field \"%4\"")
		     .arg(YesNo(window.isFullScreen()), YesNo(stage->driverPresentForCheck()), YesNo(stage->lastPresentVsyncForCheck()),
			  FrameGenField(window)));
	Check(!window.isFullScreen() && !stage->driverPresentForCheck() && stage->lastPresentVsyncForCheck(),
	      "after leaving fullscreen the output stage has no driver presents and presents with VSync again");
	Check(FrameGenField(window) == QStringLiteral("Driver: fullscreen needed"),
	      "after leaving fullscreen the field reads \"Driver: fullscreen needed\"");

	// The VSync entry with Driver chosen: turned off and on, it records no frame generation and VSync notice. The notice's flag is
	// cleared for this, so that only the Driver exception can keep the notice away (the flag is put back afterwards).
	const bool vsync_flag = window.settings().framegen_vsync_notice_shown;
	window.setFrameGenVsyncNoticeShownForCheck(false);
	const int vsync_notices_before = NoticesWith(window, 0, vsync_notice);
	vsync->trigger();
	RunFor(300);
	vsync->trigger();
	RunFor(300);
	const int vsync_notices_after = NoticesWith(window, 0, vsync_notice);
	Line(QStringLiteral("VSync off and on with Driver chosen: VSync notices %1 before and %2 after, VSync setting %3")
		     .arg(vsync_notices_before)
		     .arg(vsync_notices_after)
		     .arg(YesNo(window.settings().vsync)));
	Check(vsync_notices_after == vsync_notices_before && !window.settings().framegen_vsync_notice_shown && window.settings().vsync &&
		      vsync->isChecked(),
	      "with Driver chosen, turning VSync off and on records no frame generation and VSync notice");
	window.setFrameGenVsyncNoticeShownForCheck(vsync_flag);

	// 6. The exclusion with the limit: a limit turns Driver off, Driver turns the limit off, with the existing messages.
	window.clearMessagesForCheck();
	window.applyFrameRateLimitForCheck(10);
	RunFor(300);
	const QString limit_message = window.messagesForCheck().value(window.messagesForCheck().size() - 1);
	Line(QStringLiteral("Limit 10 fps with Driver chosen: message \"%1\", mode %2, Off ticked %3, driver presents %4")
		     .arg(limit_message)
		     .arg((int)window.settings().framegen_mode)
		     .arg(YesNo(off->isChecked()), YesNo(stage->driverPresentForCheck())));
	Check(window.settings().framegen_mode == FrameGenMode::Off && off->isChecked() && window.settings().frame_rate_limit == 10 &&
		      limit_message == QStringLiteral("Frame rate limit 10 fps; frame generation off") && !stage->driverPresentForCheck(),
	      "choosing a limit turns Driver off, with the message \"Frame rate limit 10 fps; frame generation off\", and the stage has no "
	      "driver presents");
	window.clearMessagesForCheck();
	driver->trigger();
	RunFor(300);
	const QString driver_message = window.messagesForCheck().value(window.messagesForCheck().size() - 1);
	Line(QStringLiteral("Driver chosen with a limit on: message \"%1\", mode %2, limit %3")
		     .arg(driver_message)
		     .arg((int)window.settings().framegen_mode)
		     .arg(window.settings().frame_rate_limit));
	Check(window.settings().framegen_mode == FrameGenMode::Driver && window.settings().frame_rate_limit == 0 &&
		      driver_message == QStringLiteral("Frame generation driver; frame rate limit off"),
	      "choosing Driver turns the limit off, with the message \"Frame generation driver; frame rate limit off\"");

	// 6b. The same exclusion in fullscreen: a limit turns Driver off, the driver presents stop and VSync is back on.
	fullscreen->trigger();
	RunFor(800);
	const bool fs_driver_before = window.isFullScreen() && stage->driverPresentForCheck();
	window.applyFrameRateLimitForCheck(10);
	RunFor(500);
	Line(QStringLiteral("Limit 10 fps with Driver chosen in fullscreen: driver presents on before %1, mode %2, Off ticked %3, driver "
			    "presents %4, last present with VSync %5")
		     .arg(YesNo(fs_driver_before))
		     .arg((int)window.settings().framegen_mode)
		     .arg(YesNo(off->isChecked()), YesNo(stage->driverPresentForCheck()), YesNo(stage->lastPresentVsyncForCheck())));
	Check(fs_driver_before, "in fullscreen with Driver chosen the output stage has driver presents before the limit");
	Check(window.settings().framegen_mode == FrameGenMode::Off && off->isChecked() && window.settings().frame_rate_limit == 10 &&
		      !stage->driverPresentForCheck() && stage->lastPresentVsyncForCheck(),
	      "in fullscreen a limit turns Driver off: the mode is Off, the stage has no driver presents and the last present used VSync");
	fullscreen->trigger();
	RunFor(800);
	window.applyFrameRateLimitForCheck(0);
	RunFor(300);
	Check(!window.isFullScreen() && window.settings().frame_rate_limit == 0 && window.settings().framegen_mode == FrameGenMode::Off,
	      "after the fullscreen case the window is not fullscreen, the limit is back to 0 and frame generation is Off");

	// 7. Choosing it again records no second notice; then Off, no limit.
	off->trigger();
	RunFor(300);
	driver->trigger();
	RunFor(300);
	const int notices_after_second = NoticesWith(window, 0, QStringLiteral("Driver frame generation shows real frames"));
	Line(QStringLiteral("Driver chosen a second time: Driver notices %1").arg(notices_after_second));
	Check(notices_after_second == 1, "choosing Driver again records no second notice");
	off->trigger();
	RunFor(300);

	// 8. On Direct3D 10 (plan 19): Driver does not work there. The field says so, the entry's status tip says so, fullscreen gives
	// no driver presents; back on Direct3D 11 the field and the tip are the normal ones.
	const QString normal_tip = driver->statusTip();
	const QString d3d10_tip = QString::fromStdString(DriverNotOnD3D10Tip());
	const bool on_d3d10 = ChooseRenderer(window, "renderer10", QStringLiteral("Direct3D 10"));
	driver->trigger();
	RunFor(500);
	Line(QStringLiteral("Driver on Direct3D 10: renderer chosen %1, field \"%2\", status tip \"%3\", driver presents %4")
		     .arg(YesNo(on_d3d10), FrameGenField(window), driver->statusTip(), YesNo(stage->driverPresentForCheck())));
	Check(on_d3d10 && window.settings().framegen_mode == FrameGenMode::Driver &&
		      FrameGenField(window) == QStringLiteral("Driver: not on Direct3D 10") && driver->statusTip() == d3d10_tip &&
		      d3d10_tip == QStringLiteral("AMD Fluid Motion Frames does not work with Direct3D 10. Choose Direct3D 11 or 12 in Video > "
						  "Renderer to use it."),
	      "with Direct3D 10 in use and Driver chosen the field reads \"Driver: not on Direct3D 10\" and the entry's status tip is the "
	      "Direct3D 10 text");
	fullscreen->trigger();
	RunFor(800);
	Line(QStringLiteral("Driver on Direct3D 10 in fullscreen: fullscreen %1, driver presents %2, field \"%3\"")
		     .arg(YesNo(window.isFullScreen()), YesNo(stage->driverPresentForCheck()), window.frameGenerationTextForCheck()));
	Check(window.isFullScreen() && !stage->driverPresentForCheck() &&
		      window.frameGenerationTextForCheck() == QStringLiteral("Driver: not on Direct3D 10"),
	      "on Direct3D 10 in fullscreen the output stage has no driver presents and the field still reads \"Driver: not on Direct3D 10\"");
	fullscreen->trigger();
	RunFor(800);
	const bool back_on_d3d11 = ChooseRenderer(window, "renderer11", QStringLiteral("Direct3D 11"));
	Line(QStringLiteral("Driver back on Direct3D 11: renderer chosen %1, fullscreen %2, field \"%3\", status tip \"%4\"")
		     .arg(YesNo(back_on_d3d11), YesNo(window.isFullScreen()), FrameGenField(window), driver->statusTip()));
	Check(back_on_d3d11 && !window.isFullScreen() && FrameGenField(window) == QStringLiteral("Driver: fullscreen needed") &&
		      driver->statusTip() == normal_tip && !normal_tip.isEmpty() && normal_tip != d3d10_tip,
	      "back on Direct3D 11 the field reads \"Driver: fullscreen needed\" and the entry has its normal status tip again");
	off->trigger();
	RunFor(300);
	Line(QStringLiteral("Driver section end: mode %1, limit %2, fullscreen %3, driver presents %4")
		     .arg((int)window.settings().framegen_mode)
		     .arg(window.settings().frame_rate_limit)
		     .arg(YesNo(window.isFullScreen()), YesNo(stage->driverPresentForCheck())));
	Check(window.settings().framegen_mode == FrameGenMode::Off && window.settings().frame_rate_limit == 0 && !window.isFullScreen() &&
		      !stage->driverPresentForCheck(),
	      "the section leaves frame generation Off, no limit, the window not fullscreen and no driver presents");
}

} // namespace uicheck
