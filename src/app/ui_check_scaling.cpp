// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QActionGroup>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QWidget>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/scaling.h"
#include "core/settings.h"
#include "core/status_text.h"
#include "ui/main_window.h"
#include "ui/scale_factor_dialog.h"
#include "ui/sharpness_dialog.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {

const QString kFallbackText = QStringLiteral(
	"This filter only enlarges the picture. While the picture is drawn smaller than the capture, Lanczos is used instead.");

QAction *Entry(MainWindow &window, ScalingFilter filter)
{
	return window.findChild<QAction *>(QStringLiteral("scaling%1").arg((int)filter));
}

// Whether the filter's entry exists and is ticked (a missing entry fails the check that asks, it does not crash it).
bool Ticked(MainWindow &window, ScalingFilter filter)
{
	const QAction *entry = Entry(window, filter);
	return entry && entry->isChecked();
}

bool Matches(const QString &text, const QString &pattern)
{
	return QRegularExpression(QStringLiteral("^(?:%1)$").arg(pattern)).match(text).hasMatch();
}

// The advanced status bar's twelfth text; empty while the bar is off. (Plan 10: the bar has thirteen texts, the Sync figure last.)
QString FilterFigure(const MainWindow &window)
{
	const QStringList t = window.advancedStatusTexts();
	return t.size() == 13 ? t[11] : QString();
}

// Chooses a filter as its menu entry does and waits for the output's next presents.
void Choose(MainWindow &window, ScalingFilter filter, int wait_ms)
{
	if (QAction *entry = Entry(window, filter))
		entry->trigger();
	RunFor(wait_ms);
}

// The next presented picture: whether its four corners are black and whether its centre is.
bool CornersAndCentre(MainWindow &window, bool *corners_black, bool *centre_black, QString *described)
{
	std::vector<uint8_t> bgra;
	uint32_t w = 0, h = 0;
	if (!window.captureFrameForCheck(&bgra, &w, &h, 3000) || !w || !h)
		return false;
	auto black = [&](uint32_t x, uint32_t y) {
		const uint8_t *p = bgra.data() + ((size_t)y * w + x) * 4;
		return p[0] <= 3 && p[1] <= 3 && p[2] <= 3;
	};
	*corners_black = black(0, 0) && black(w - 1, 0) && black(0, h - 1) && black(w - 1, h - 1);
	*centre_black = black(w / 2, h / 2);
	*described = QStringLiteral("%1x%2, corners black %3, centre black %4")
			     .arg(w)
			     .arg(h)
			     .arg(check::YesNo(*corners_black), check::YesNo(*centre_black));
	return true;
}

} // namespace

void CheckScaling(MainWindow &window)
{
	// The submenu: its place, its entries, their access keys and ticks.
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *scaling = window.findChild<QMenu *>(QStringLiteral("scaling"));
	// Plan 15 put a separator and Filters... after it, the filter toggles (2026-11-20) Filters Enabled after those: Scaling is the
	// last entry before them.
	const QList<QAction *> video_actions = video ? video->actions() : QList<QAction *>();
	const qsizetype scaling_at = scaling ? video_actions.indexOf(scaling->menuAction()) : -1;
	Check(video && scaling && scaling_at >= 0 && scaling_at == video_actions.size() - 4 &&
		      video_actions[scaling_at + 1]->isSeparator() &&
		      video_actions[scaling_at + 2]->objectName() == QStringLiteral("videoFilters") &&
		      video_actions[scaling_at + 3]->objectName() == QStringLiteral("videoFiltersEnabled"),
	      "Video > Scaling is the last entry of Video before the separator, Filters... and Filters Enabled, after Crop...");
	if (!scaling)
		return;
	Check(scaling->menuAction()->text() == QStringLiteral("&Scaling"), "the submenu's title is \"&Scaling\" (access key S)");
	// The design's titles, written out here (not taken from the table the menu is built from).
	const QStringList expected = {QStringLiteral("&Bilinear"),       QStringLiteral("&Nearest"),
				      QStringLiteral("&Integer"),        QStringLiteral("&Sharp Bilinear"),
				      QStringLiteral("&Lanczos"),        QStringLiteral("Bilinear + &CAS"),
				      QStringLiteral("AMD &FSR 1"),      QStringLiteral("N&VIDIA Image Scaling"),
				      QStringLiteral("S&GSR"),           QStringLiteral("&Anime4K"),
				      QStringLiteral("&xBR"),            QStringLiteral("S&harpness..."),
				      QStringLiteral("Scale Fac&tor...")};
	const QStringList entries = EntryTexts(*scaling);
	Line(QStringLiteral("Scaling entries: %1").arg(WithoutAmpersand(entries).join(QStringLiteral(" | "))));
	Check(entries == expected, "Scaling holds the eleven filters in the design's order, then Sharpness... and Scale Factor..., "
				   "with the design's access keys");
	const QList<QAction *> actions = scaling->actions();
	Check(actions.size() == kScalingFilterCount + 3 && actions[kScalingFilterCount]->isSeparator(),
	      "a separator stands between the filters and Sharpness...");
	QStringList keys;
	Check(UniqueKeys(entries, &keys), "every Scaling entry has an access key and no two share one");
	Line(QStringLiteral("Scaling access keys: %1").arg(keys.join(QStringLiteral(", "))));
	bool checkable = true;
	int ticked = 0;
	QActionGroup *group = nullptr;
	for (int i = 0; i < kScalingFilterCount; ++i) {
		QAction *a = Entry(window, FilterAt(i));
		checkable = checkable && a && a->isCheckable() && a->actionGroup() && (!group || a->actionGroup() == group);
		if (a && !group)
			group = a->actionGroup();
		ticked += a && a->isChecked() ? 1 : 0;
	}
	Check(checkable && group && group->isExclusive(), "the eleven filters are tick entries of one exclusive group");
	Check(ticked == 1 && Ticked(window, ScalingFilter::Bilinear) && window.settings().scaling == ScalingFilter::Bilinear,
	      "exactly one filter is ticked at the start: Bilinear, the default");
	QAction *sharpness = window.findChild<QAction *>(QStringLiteral("sharpness"));
	QAction *scale_factor = window.findChild<QAction *>(QStringLiteral("scaleFactor"));
	Check(sharpness && scale_factor, "Sharpness... (sharpness) and Scale Factor... (scaleFactor) exist");
	if (!sharpness || !scale_factor)
		return;

	// Each filter in turn at 100 % (never shrunk, whatever the window's size): its message, the setting, the tick,
	// and Sharpness... enabled only for the four filters with sharpness.
	window.clearMessagesForCheck();
	window.applyScaleFactorForCheck(ScaleMode::Custom, 100);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Scale factor 100 %")}), "Custom 100 % shows the message \"Scale factor 100 %\"");
	bool messages_ok = true, settings_ok = true, ticks_ok = true, sharpness_ok = true;
	for (int i = 0; i < kScalingFilterCount; ++i) {
		const ScalingFilter f = FilterAt(i);
		window.clearMessagesForCheck();
		Choose(window, f, 150);
		const QString message = QString::fromStdString(ScalingMessage(f));
		messages_ok = messages_ok && window.messagesForCheck() == QStringList({message});
		settings_ok = settings_ok && window.settings().scaling == f;
		ticks_ok = ticks_ok && Ticked(window, f);
		const bool has = FilterInfo(f).has_sharpness;
		const QString tip = has ? QStringLiteral("Set the sharpness of the chosen filter.")
					: QStringLiteral("The chosen filter has no sharpness setting.");
		sharpness_ok = sharpness_ok && sharpness->isEnabled() == has && sharpness->statusTip() == tip;
		Line(QStringLiteral("chose %1: message \"%2\", Sharpness... %3, status tip \"%4\"")
			     .arg(QString::fromLatin1(FilterInfo(f).name), window.messagesForCheck().join(QStringLiteral(" | ")),
				  sharpness->isEnabled() ? QStringLiteral("enabled") : QStringLiteral("disabled"), sharpness->statusTip()));
	}
	Check(messages_ok, "choosing each filter shows the message \"Scaling: <name>\"");
	Check(settings_ok && ticks_ok, "choosing each filter sets the setting and ticks its entry");
	Check(sharpness_ok, "Sharpness... is enabled only for Bilinear + CAS, AMD FSR 1, NVIDIA Image Scaling and SGSR; otherwise "
			    "its status tip says the chosen filter has no sharpness");

	// The Filter figure: the twelfth text of the advanced status bar, the filter in use and its time.
	QAction *advanced = window.findChild<QAction *>(QStringLiteral("advancedStatus"));
	Check(advanced != nullptr, "View > Advanced Status Bar exists");
	if (!advanced) {
		// Bilinear and fit back, as at the section's end (bug sweep 5's D13): the loop above left the last filter at 100 %.
		window.applyScaleFactorForCheck(ScaleMode::Fit, 100);
		Choose(window, ScalingFilter::Bilinear, 300);
		return;
	}
	Choose(window, ScalingFilter::Bilinear, 100);
	advanced->trigger();
	RunFor(2500);
	Line(QStringLiteral("Filter figure with Bilinear: \"%1\"").arg(FilterFigure(window)));
	Check(Matches(FilterFigure(window), QStringLiteral("Filter Bilinear \\d+\\.\\d ms")),
	      "with Bilinear the Filter figure reads \"Filter Bilinear <time> ms\"");
	Choose(window, ScalingFilter::Nearest, 1500);
	Line(QStringLiteral("Filter figure with Nearest: \"%1\"").arg(FilterFigure(window)));
	Check(Matches(FilterFigure(window), QStringLiteral("Filter Nearest \\d+\\.\\d ms")),
	      "with Nearest the Filter figure reads \"Filter Nearest <time> ms\"");
	const QString readout = window.statusBarReadout();
	// Plan 10: the Sync figure is the bar's last text, so the Filter figure is followed by it and by nothing else.
	const QString sync_figure = window.advancedStatusTexts().value(12);
	Check(!FilterFigure(window).isEmpty() && !sync_figure.isEmpty() &&
		      readout.endsWith(FilterFigure(window) + QStringLiteral(", ") + sync_figure),
	      "the Filter figure is not empty and is the last part of the status bar's accessible name but the Sync figure");

	// A filter that cannot be built (made to fail by the check, through the normal path): Bilinear is drawn, a
	// message box names the filter once per run, the setting is kept.
	const int before_failure = (int)window.noticesForCheck().size();
	window.clearMessagesForCheck();
	window.failScalingFilterForCheck((int)ScalingFilter::SharpBilinear);
	Choose(window, ScalingFilter::SharpBilinear, 800);
	const int failure_notices = NoticesWith(window, before_failure, QStringLiteral("Sharp Bilinear could not be started"));
	Line(QStringLiteral("Sharp Bilinear made to fail: %1 notice(s), Filter figure \"%2\", setting %3")
		     .arg(failure_notices)
		     .arg(FilterFigure(window), QString::fromLatin1(FilterInfo(window.settings().scaling).name)));
	Check(failure_notices == 1 && NoticesWith(window, before_failure, QStringLiteral("Bilinear instead")) == 1,
	      "a filter that cannot be built records one message box that names it and says Bilinear is used");
	Check(FilterFigure(window).startsWith(QStringLiteral("Filter Bilinear")) && window.settings().scaling == ScalingFilter::SharpBilinear,
	      "while the filter cannot be built Bilinear is in use and the setting is kept");
	Choose(window, ScalingFilter::Bilinear, 300);
	Choose(window, ScalingFilter::SharpBilinear, 600);
	Check(NoticesWith(window, before_failure, QStringLiteral("Sharp Bilinear could not be started")) == 1,
	      "the message box of a filter that cannot be built comes once per run");
	// A notice never makes the poll announce a lost signal: the frames kept flowing through all of it.
	const QStringList failure_messages = window.messagesForCheck();
	Line(QStringLiteral("status bar messages since the failure was set: %1").arg(failure_messages.join(QStringLiteral(" | "))));
	Check(!failure_messages.contains(QStringLiteral("Capture signal lost")) &&
		      !failure_messages.contains(QStringLiteral("Picture restored")),
	      "while a notice about a scaling filter is recorded and frames flow, no \"Capture signal lost\" or \"Picture restored\" is shown");
	window.failScalingFilterForCheck(-1);

	// The fallback: Integer at 50 % is shrunk, so Lanczos is used; the notice is recorded once, also for another
	// filter that falls back later.
	const int before_fallback = (int)window.noticesForCheck().size();
	Check(!window.settings().scaling_fallback_notice_shown, "the fallback notice has not been shown at the start");
	window.applyScaleFactorForCheck(ScaleMode::Custom, 50);
	Choose(window, ScalingFilter::Integer, 800);
	Line(QStringLiteral("Integer at 50 %: Filter figure \"%1\", fallback notices %2")
		     .arg(FilterFigure(window))
		     .arg(NoticesWith(window, before_fallback, kFallbackText)));
	Check(FilterFigure(window).startsWith(QStringLiteral("Filter Lanczos")) && Ticked(window, ScalingFilter::Integer),
	      "Integer shrunk uses Lanczos: the Filter figure shows Lanczos, the menu keeps Integer ticked");
	Check(NoticesWith(window, before_fallback, kFallbackText) == 1 && window.settings().scaling_fallback_notice_shown,
	      "the first fallback records the notice \"This filter only enlarges the picture. ...\" and sets its flag");
	Choose(window, ScalingFilter::Fsr1, 800);
	Check(FilterFigure(window).startsWith(QStringLiteral("Filter Lanczos")) && NoticesWith(window, before_fallback, kFallbackText) == 1,
	      "AMD FSR 1 shrunk falls back too, and the notice is not recorded again");
	advanced->trigger(); // the bar off again, as the next section expects
	RunFor(200);

	// Sharpness, remembered per filter.
	window.applyScaleFactorForCheck(ScaleMode::Custom, 100);
	Choose(window, ScalingFilter::BilinearCas, 200);
	window.clearMessagesForCheck();
	window.applySharpnessForCheck(70);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Sharpness 70 for Bilinear + CAS")}) &&
		      window.settings().sharpness_bilinear_cas == 70,
	      "Sharpness 70 for Bilinear + CAS shows its message and is saved in the settings");
	Choose(window, ScalingFilter::Fsr1, 200);
	window.clearMessagesForCheck();
	window.applySharpnessForCheck(100);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Sharpness 100 for AMD FSR 1")}) &&
		      window.settings().sharpness_fsr1 == 100 && window.settings().sharpness_bilinear_cas == 70,
	      "Sharpness 100 for AMD FSR 1 is kept apart from Bilinear + CAS's value");
	Check(SharpnessOf(window.settings(), ScalingFilter::BilinearCas) == 70, "each filter remembers its own sharpness");

	// The Sharpness dialog, built as the window builds it and inspected without exec() or activation.
	{
		SharpnessDialog dialog(70, QStringLiteral("Bilinear + CAS"), &window);
		QSpinBox *spin = dialog.findChild<QSpinBox *>(QStringLiteral("sharpnessValue"));
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		Check(spin && ok && cancel && dialog.windowTitle() == QStringLiteral("Sharpness"),
		      "the Sharpness dialog has its title, the number field, OK and Cancel");
		if (spin && ok && cancel) {
			QLabel *label = nullptr;
			for (QLabel *l : dialog.findChildren<QLabel *>())
				if (l->buddy() == spin)
					label = l;
			Check(label && !AccessKey(label->text()).isEmpty() && label->text().contains(QStringLiteral("Bilinear + CAS")),
			      "the Sharpness field has a label with an access key that names the filter, as its buddy");
			Check(!spin->accessibleName().isEmpty(), "the Sharpness field has an accessible name");
			Check(spin->minimum() == 0 && spin->maximum() == 100 && spin->value() == 70 && dialog.sharpness() == 70,
			      "the Sharpness field ranges from 0 to 100 and starts with the filter's value");
			QList<QWidget *> chain;
			const QList<QWidget *> visual = {spin, ok, cancel};
			QWidget *w = spin;
			for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
				if (visual.contains(w) && !chain.contains(w))
					chain << w;
			Check(chain == visual, "the Sharpness dialog's tab order is the field, OK, Cancel");
			Check(ok->isDefault() && dialog.focusWidget() == spin, "OK is the default button and the field has the focus");
		}
	}

	// The Scale Factor dialog.
	{
		ScaleFactorDialog dialog(ScaleMode::Fit, 150, &window);
		QRadioButton *fit = dialog.findChild<QRadioButton *>(QStringLiteral("scaleFit"));
		QRadioButton *custom = dialog.findChild<QRadioButton *>(QStringLiteral("scaleCustom"));
		QSpinBox *percent = dialog.findChild<QSpinBox *>(QStringLiteral("scalePercent"));
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		const bool found = fit && custom && percent && ok && cancel;
		Check(found && dialog.windowTitle() == QStringLiteral("Scale Factor"),
		      "the Scale Factor dialog has its title, Fit the window, Custom, the percentage, OK and Cancel");
		if (found) {
			QLabel *label = nullptr;
			for (QLabel *l : dialog.findChildren<QLabel *>())
				if (l->buddy() == percent)
					label = l;
			Check(fit->text() == QStringLiteral("&Fit the window") && custom->text() == QStringLiteral("&Custom") && label &&
				      label->text() == QStringLiteral("&Percentage:") && percent->accessibleName().contains(QStringLiteral("Percentage")) &&
				      percent->accessibleDescription() == QStringLiteral("Enabled when Custom is chosen."),
			      "Fit the window, Custom and Percentage have their texts with access keys; the field has an accessible name that "
			      "contains \"Percentage\" and the description \"Enabled when Custom is chosen.\"");
			QStringList dialog_keys;
			Check(label && UniqueKeys({fit->text(), custom->text(), label->text()}, &dialog_keys),
			      "the Scale Factor dialog's access keys are unique");
			Line(QStringLiteral("Scale Factor dialog access keys: %1").arg(dialog_keys.join(QStringLiteral(", "))));
			Check(percent->minimum() == 25 && percent->maximum() == 800 && percent->singleStep() == 5 && percent->value() == 150,
			      "the percentage ranges from 25 to 800 in steps of 5 and starts with the kept value");
			Check(fit->isChecked() && !custom->isChecked() && !percent->isEnabled() && dialog.focusWidget() == fit,
			      "with fit in effect, Fit the window is chosen and has the focus, and the percentage is disabled");
			custom->setChecked(true);
			Check(percent->isEnabled() && dialog.mode() == ScaleMode::Custom && dialog.percent() == 150,
			      "choosing Custom enables the percentage");
			QList<QWidget *> chain;
			const QList<QWidget *> visual = {fit, custom, percent, ok, cancel};
			QWidget *w = fit;
			for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
				if (visual.contains(w) && !chain.contains(w))
					chain << w;
			Check(chain == visual, "the Scale Factor dialog's tab order is Fit the window, Custom, Percentage, OK, Cancel");
			Check(ok->isDefault(), "OK is the Scale Factor dialog's default button");
		}
		ScaleFactorDialog custom_dialog(ScaleMode::Custom, 300, &window);
		QRadioButton *custom2 = custom_dialog.findChild<QRadioButton *>(QStringLiteral("scaleCustom"));
		QSpinBox *percent2 = custom_dialog.findChild<QSpinBox *>(QStringLiteral("scalePercent"));
		Check(custom2 && percent2 && custom2->isChecked() && percent2->isEnabled() && custom_dialog.focusWidget() == custom2,
		      "with a custom factor in effect, Custom is chosen and has the focus, and the percentage is enabled");
	}

	// Scale factors applied: 300 % cuts the edges off (no black corners), 50 % leaves black around the picture.
	window.clearMessagesForCheck();
	window.applyScaleFactorForCheck(ScaleMode::Custom, 300);
	RunFor(400);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Scale factor 300 %")}) &&
		      window.settings().scale_mode == ScaleMode::Custom && window.settings().scale_percent == 300,
	      "Custom 300 % shows the message \"Scale factor 300 %\" and is in the settings");
	bool corners_black = true, centre_black = true;
	QString described;
	bool captured = CornersAndCentre(window, &corners_black, &centre_black, &described);
	Line(QStringLiteral("presented picture at 300 %: %1").arg(described));
	Check(captured && !corners_black && !centre_black, "at 300 % the picture fills the window: its edges are cut off");

	// The settings, with a filter, sharpness values and a custom factor, survive a save and a load unchanged. (A
	// test-pattern window does not write its settings file, so the round trip is made here.)
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
		Settings loaded;
		const bool saved = dir.isValid() && SaveSettings(path, window.settings());
		const bool read = saved && LoadSettings(path, &loaded) == LoadResult::Loaded;
		Line(QStringLiteral("settings round trip: filter %1, mode %2, percent %3, sharpness CAS %4 FSR %5")
			     .arg(QString::fromLatin1(FilterInfo(loaded.scaling).ini_value), QString::fromLatin1(ScaleModeName(loaded.scale_mode)))
			     .arg(loaded.scale_percent)
			     .arg(loaded.sharpness_bilinear_cas)
			     .arg(loaded.sharpness_fsr1));
		Check(read && loaded == window.settings(), "the window's settings, scaling included, survive a save and a load unchanged");
	}

	window.clearMessagesForCheck();
	window.applyScaleFactorForCheck(ScaleMode::Custom, 50);
	RunFor(400);
	captured = CornersAndCentre(window, &corners_black, &centre_black, &described);
	Line(QStringLiteral("presented picture at 50 %: %1").arg(described));
	const QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
	const qreal ratio = stack ? stack->devicePixelRatioF() : 1.0;
	if (stack && stack->width() * ratio > 330 && stack->height() * ratio > 190)
		Check(captured && corners_black && !centre_black, "at 50 % the picture is drawn smaller with black around it");
	else
		Line(QStringLiteral("at 50 % the black around the picture is not judged: the picture area is too small"));
	window.clearMessagesForCheck();
	window.applyScaleFactorForCheck(ScaleMode::Fit, 100);
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Scale factor: fit the window")}) &&
		      window.settings().scale_mode == ScaleMode::Fit && window.settings().scale_percent == 50,
	      "Fit shows the message \"Scale factor: fit the window\" and keeps the custom percentage");

	// Back to the defaults, so later sections are not affected.
	window.applyScaleFactorForCheck(ScaleMode::Custom, 100);
	window.applyScaleFactorForCheck(ScaleMode::Fit, 100);
	Choose(window, ScalingFilter::BilinearCas, 100);
	window.applySharpnessForCheck(kDefaultSharpnessCas);
	Choose(window, ScalingFilter::Fsr1, 100);
	window.applySharpnessForCheck(kDefaultSharpnessFsr1);
	Choose(window, ScalingFilter::Nearest, 100);
	Check(!sharpness->isEnabled() && sharpness->statusTip() == QStringLiteral("The chosen filter has no sharpness setting."),
	      "with Nearest chosen Sharpness... is disabled with its status tip");
	Choose(window, ScalingFilter::Bilinear, 300);
	window.clearMessagesForCheck();
	Check(window.settings().scaling == ScalingFilter::Bilinear && window.settings().scale_mode == ScaleMode::Fit &&
		      window.settings().scale_percent == 100 && window.settings().sharpness_bilinear_cas == kDefaultSharpnessCas &&
		      window.settings().sharpness_fsr1 == kDefaultSharpnessFsr1 && !window.settings().advanced_status_bar,
	      "the settings end with Bilinear, fit, the default sharpness values and the advanced bar off");
}

void CheckScalingRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	// A window started with scaling settings (as a saved yavcu.ini gives them) shows them in the menu.
	Settings with = settings;
	with.window_geometry.clear();
	with.scaling = ScalingFilter::Nis;
	with.scale_mode = ScaleMode::Custom;
	with.scale_percent = 150;
	with.sharpness_nis = 30;
	MainWindow fourth(engine, with, QString(), folder, true, true);
	fourth.show();
	RunFor(800);
	QAction *nis = fourth.findChild<QAction *>(QStringLiteral("scaling%1").arg((int)ScalingFilter::Nis));
	QAction *sharpness = fourth.findChild<QAction *>(QStringLiteral("sharpness"));
	Line(QStringLiteral("window started with NIS, custom 150 %, sharpness 30: entry ticked %1, Sharpness... %2")
		     .arg(check::YesNo(nis && nis->isChecked()), sharpness && sharpness->isEnabled() ? QStringLiteral("enabled")
												   : QStringLiteral("disabled")));
	Check(nis && nis->isChecked() && sharpness && sharpness->isEnabled() && fourth.settings().scaling == ScalingFilter::Nis &&
		      fourth.settings().scale_mode == ScaleMode::Custom && fourth.settings().scale_percent == 150 &&
		      fourth.settings().sharpness_nis == 30,
	      "a window started with saved scaling settings ticks the saved filter and keeps the factor and the sharpness");
	fourth.close();
}

} // namespace uicheck
