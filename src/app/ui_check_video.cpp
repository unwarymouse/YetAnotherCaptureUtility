// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPoint>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <QWindow>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/crop.h"
#include "core/frame_stats.h"
#include "core/geometry.h"
#include "ui/crop_dialog.h"
#include "ui/main_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

// The access key of a menu text or label: the letter after the first single '&', lower case; empty when
// there is none.
QString AccessKey(const QString &text)
{
	for (int i = 0; i + 1 < text.size(); ++i) {
		if (text[i] != QLatin1Char('&'))
			continue;
		if (text[i + 1] == QLatin1Char('&')) {
			++i;
			continue;
		}
		return text.mid(i + 1, 1).toLower();
	}
	return QString();
}

// True when every text has an access key and no two share one; *keys gets "text: key" for each.
bool UniqueKeys(const QStringList &texts, QStringList *keys)
{
	bool ok = true;
	QStringList seen;
	for (const QString &text : texts) {
		const QString key = AccessKey(text);
		QString plain = text;
		plain.remove(QLatin1Char('&'));
		keys->append(QStringLiteral("%1: %2").arg(plain, key.isEmpty() ? QStringLiteral("(none)") : key.toUpper()));
		if (key.isEmpty() || seen.contains(key))
			ok = false;
		seen << key;
	}
	return ok;
}

// The texts of a menu's entries, separators left out.
QStringList EntryTexts(const QMenu &menu)
{
	QStringList texts;
	for (const QAction *a : menu.actions())
		if (!a->isSeparator())
			texts << a->text();
	return texts;
}

QStringList WithoutAmpersand(QStringList texts)
{
	for (QString &t : texts)
		t.remove(QLatin1Char('&'));
	return texts;
}

namespace {

// What View > Zoom 100 % should show for a picture of source_w x source_h with the crop applied:
// as the window sizes itself (the zoomed, cropped picture in device-independent pixels against the
// picture area now), the screen's available area and the window's minimum size. "Zoom 100 %" when it
// fits; *target gets the size the picture area should reach then.
QString ExpectedZoom100(MainWindow &window, const Crop &crop, QSize *target)
{
	const QSize source = window.sourceSize();
	const Size cropped = CroppedSize(crop, source.width(), source.height());
	const Size zoomed = ZoomedSize(cropped.w, cropped.h, 100);
	const qreal ratio = window.devicePixelRatioF();
	*target = QSize(qRound(zoomed.w / ratio), qRound(zoomed.h / ratio));
	const QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
	const QSize wanted = window.size() + (*target - (stack ? stack->size() : QSize()));
	const QMargins frame = window.windowHandle() ? window.windowHandle()->frameMargins() : QMargins();
	const QSize room = window.screen() ? window.screen()->availableGeometry().size().shrunkBy(frame) : QSize();
	if (wanted.width() > room.width() || wanted.height() > room.height())
		return QStringLiteral("Zoom 100 % does not fit this screen; the window is as large as the screen allows.");
	if (wanted.width() < window.minimumWidth() || wanted.height() < window.minimumHeight())
		return QStringLiteral("Zoom 100 % is smaller than the window can be; the window is as small as it can be.");
	return QStringLiteral("Zoom 100 %");
}

// The number of near-white pixels in the lower quarter of the next presented picture; -1 when no
// picture was captured.
int WhiteInLowerQuarter(MainWindow &window)
{
	std::vector<uint8_t> bgra;
	uint32_t width = 0, height = 0;
	if (!window.captureFrameForCheck(&bgra, &width, &height, 3000) || !width || !height)
		return -1;
	int white = 0;
	for (uint32_t y = height - height / 4; y < height; ++y)
		for (uint32_t x = 0; x < width; ++x) {
			const uint8_t *p = bgra.data() + ((size_t)y * width + x) * 4;
			if (p[0] > 230 && p[1] > 230 && p[2] > 230)
				++white;
		}
	return white;
}

// Zooms to 100 % and checks the message and the picture area's size for the crop now set.
void CheckZoom100(MainWindow &window, const Crop &crop, const QString &label)
{
	QAction *zoom100 = window.findChild<QAction *>(QStringLiteral("zoom100"));
	QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
	if (!zoom100 || !stack) {
		Check(false, label + QStringLiteral(": Zoom 100 % and the picture area exist"));
		return;
	}
	QSize target;
	const QString expected = ExpectedZoom100(window, crop, &target);
	window.clearMessagesForCheck();
	zoom100->trigger();
	RunFor(400);
	const QSize reached = stack->size();
	Line(QStringLiteral("%1: Zoom 100 % message \"%2\" (expected \"%3\"), picture area %4x%5 (wanted %6x%7)")
		     .arg(label, window.messagesForCheck().join(QStringLiteral(" | ")), expected)
		     .arg(reached.width())
		     .arg(reached.height())
		     .arg(target.width())
		     .arg(target.height()));
	Check(window.messagesForCheck() == QStringList({expected}), label + QStringLiteral(": Zoom 100 % says what the screen allows"));
	if (expected == QStringLiteral("Zoom 100 %"))
		Check(qAbs(reached.width() - target.width()) <= 1 && qAbs(reached.height() - target.height()) <= 1,
		      label + QStringLiteral(": the picture area has the size of the cropped picture at 100 %"));
	else
		Line(label + QStringLiteral(": the size is not checked, the screen is too small or the window cannot be this small"));
	check::CheckPictureSize(window, label + QStringLiteral(": "));
}

} // namespace

void CheckVideoMenu(MainWindow &window)
{
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	Check(video != nullptr, "the Video menu exists");
	if (!video)
		return;
	Check(video->title().remove(QLatin1Char('&')) == QStringLiteral("Video"), "the Video menu's title is \"Video\"");
	const QStringList entries = WithoutAmpersand(EntryTexts(*video));
	Line(QStringLiteral("Video menu entries: %1").arg(entries.join(QStringLiteral(" | "))));
	Check(entries == QStringList({QStringLiteral("Frame Generation"), QStringLiteral("Frame Rate Limit"),
				      QStringLiteral("Keep Aspect Ratio"), QStringLiteral("VSync"), QStringLiteral("Renderer"),
				      QStringLiteral("Preferred GPU"), QStringLiteral("Deinterlacing"), QStringLiteral("Crop..."), QStringLiteral("Scaling"), QStringLiteral("Filters..."),
				      QStringLiteral("Filters Enabled")}),
	      "Video holds Frame Generation, Frame Rate Limit, Keep Aspect Ratio, VSync, Renderer, Preferred GPU, Deinterlacing, Crop..., Scaling, Filters... and "
	      "Filters Enabled, in this order");

	// Access keys: the Video entries, and the menu bar's titles.
	QStringList keys;
	Check(UniqueKeys(EntryTexts(*video), &keys), "every Video entry has an access key and no two share one");
	Line(QStringLiteral("Video access keys: %1").arg(keys.join(QStringLiteral(", "))));
	QStringList bar_titles, bar_keys;
	QMenu *view = nullptr;
	for (QAction *a : window.menuBar()->actions()) {
		bar_titles << a->text();
		if (a->text().remove(QLatin1Char('&')) == QStringLiteral("View"))
			view = a->menu();
	}
	Check(bar_titles.size() == 5 && UniqueKeys(bar_titles, &bar_keys),
	      "the menu bar's five titles each have an access key and no two share one");
	Line(QStringLiteral("menu bar access keys: %1").arg(bar_keys.join(QStringLiteral(", "))));

	// Frame Generation's submenu is in Video; View has neither moved entry any more.
	QMenu *framegen = window.findChild<QMenu *>(QStringLiteral("frameGen"));
	Check(framegen && video->actions().contains(framegen->menuAction()), "the Frame Generation submenu is an entry of Video");
	bool view_has_moved = view == nullptr;
	if (view)
		for (const QString &text : WithoutAmpersand(EntryTexts(*view)))
			if (text == QStringLiteral("Frame Generation") || text == QStringLiteral("Keep Aspect Ratio"))
				view_has_moved = true;
	Check(view && !view_has_moved, "View has no Frame Generation and no Keep Aspect Ratio entry any more");
	QAction *aspect = window.findChild<QAction *>(QStringLiteral("keepAspect"));
	Check(aspect && video->actions().contains(aspect), "Keep Aspect Ratio (keepAspect) is an entry of Video");

	// VSync: ticked by default, off and on again shown as messages, the picture keeps flowing, the setting follows.
	QAction *vsync = window.findChild<QAction *>(QStringLiteral("vsync"));
	Check(vsync && vsync->isCheckable() && vsync->isChecked() && window.settings().vsync,
	      "VSync is a tick entry and starts ticked, as the settings' default says");
	if (vsync) {
		window.clearMessagesForCheck();
		const quint64 before = window.stats().presented;
		vsync->trigger();
		RunFor(1000);
		const quint64 grown = window.stats().presented - before;
		Line(QStringLiteral("VSync off: message \"%1\", setting vsync %2, %3 frames presented in 1 second")
			     .arg(window.messagesForCheck().join(QStringLiteral(" | ")), check::YesNo(window.settings().vsync))
			     .arg(grown));
		Check(window.messagesForCheck() == QStringList({QStringLiteral("VSync off")}) && !window.settings().vsync && !vsync->isChecked(),
		      "VSync off shows the message \"VSync off\", unticks the entry and the setting");
		Check(grown >= 20, "frames still flow one second after VSync off (at least 20 presented)");
		window.clearMessagesForCheck();
		vsync->trigger();
		RunFor(300);
		Check(window.messagesForCheck() == QStringList({QStringLiteral("VSync on")}) && window.settings().vsync && vsync->isChecked(),
		      "VSync on again shows the message \"VSync on\" and ticks the entry and the setting");

		// The one-time notice that frame generation always uses VSync. The frame generation section ran before
		// this one and turned frame generation on, so the notice has been recorded once; the window made for a
		// check records it instead of opening a message box.
		const QStringList notices = window.noticesForCheck();
		Line(QStringLiteral("notices recorded so far: %1; notice flag %2")
			     .arg(notices.size())
			     .arg(check::YesNo(window.settings().framegen_vsync_notice_shown)));
		// Counted by its text: the frame rate limit section before this one records notices of its own (plan 12).
		const QString vsync_notice = QStringLiteral("Frame generation always presents with VSync");
		Check(NoticesWith(window, 0, vsync_notice) == 1 && window.settings().framegen_vsync_notice_shown,
		      "the notice that frame generation uses VSync was recorded once and its flag is set");
		const int notices_before = (int)notices.size();
		QAction *always = window.findChild<QAction *>(QStringLiteral("frameGen2"));
		QAction *gen_off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
		Check(always && gen_off, "the Frame Generation entries frameGen2 and frameGen0 exist");
		if (always && gen_off) {
			always->trigger();
			window.clearMessagesForCheck();
			vsync->trigger();
			RunFor(300);
			Line(QStringLiteral("VSync off with frame generation Always x2: message \"%1\", notices %2")
				     .arg(window.messagesForCheck().join(QStringLiteral(" | ")))
				     .arg(window.noticesForCheck().size()));
			// Without AMD's runtime x2 cannot run (frame generation is not on), and the poll adds "Frame generation could not run:
			// ..." to the messages (bug sweep 5's D12): skipped on such a PC, with the reason, as CheckFrameGeneration does.
			if (const QString missing = AmdRuntimeMissing(window); !missing.isEmpty())
				Line(QStringLiteral("VSync off with frame generation Always x2: the message line is skipped, x2 could not run: %1")
					     .arg(missing));
			else
				Check(window.messagesForCheck() == QStringList({QStringLiteral("VSync off")}) && !window.settings().vsync,
				      "VSync off with frame generation on shows the message \"VSync off\"");
			Check(NoticesWith(window, 0, vsync_notice) == 1 && (int)window.noticesForCheck().size() == notices_before,
			      "the notice is shown once only");
			window.clearMessagesForCheck();
			vsync->trigger();
			RunFor(300);
			Check(window.messagesForCheck() == QStringList({QStringLiteral("VSync on")}) && window.settings().vsync,
			      "VSync on again with frame generation on shows the message \"VSync on\"");
			gen_off->trigger();
			RunFor(300);
		}
	}

	// The Crop dialog, built as the window builds it and inspected without exec() or activation.
	Check(window.findChild<QAction *>(QStringLiteral("crop")) != nullptr, "Video > Crop... exists");
	{
		Crop start;
		start.top = 2;
		start.bottom = 4;
		start.left = 6;
		start.right = 8;
		CropDialog dialog(start, window.sourceSize(), &window);
		QSpinBox *top = dialog.findChild<QSpinBox *>(QStringLiteral("cropTop"));
		QSpinBox *bottom = dialog.findChild<QSpinBox *>(QStringLiteral("cropBottom"));
		QSpinBox *left = dialog.findChild<QSpinBox *>(QStringLiteral("cropLeft"));
		QSpinBox *right = dialog.findChild<QSpinBox *>(QStringLiteral("cropRight"));
		QPushButton *reset = dialog.findChild<QPushButton *>(QStringLiteral("cropReset"));
		QDialogButtonBox *box = dialog.findChild<QDialogButtonBox *>();
		QPushButton *ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
		QPushButton *cancel = box ? box->button(QDialogButtonBox::Cancel) : nullptr;
		const bool found = top && bottom && left && right && reset && ok && cancel;
		Check(found, "the Crop dialog has the four fields, Reset, OK and Cancel");
		if (found) {
			const std::vector<QSpinBox *> spins = {top, bottom, left, right};
			bool named = !reset->accessibleName().isEmpty() && !ok->text().isEmpty() && !cancel->text().isEmpty();
			bool range = true, labelled = true;
			QStringList dialog_keys;
			const QList<QLabel *> labels = dialog.findChildren<QLabel *>();
			for (QSpinBox *spin : spins) {
				named = named && !spin->accessibleName().isEmpty();
				range = range && spin->minimum() == 0 && spin->maximum() == 8192;
				bool has = false;
				for (QLabel *label : labels)
					if (label->buddy() == spin && !AccessKey(label->text()).isEmpty()) {
						has = true;
						dialog_keys << label->text();
					}
				labelled = labelled && has;
			}
			Check(named, "every control in the Crop dialog has an accessible name");
			Check(labelled, "each Crop field has a label with an access key that is its buddy");
			Check(range, "each Crop field ranges from 0 to 8192");
			Check(top->value() == 2 && bottom->value() == 4 && left->value() == 6 && right->value() == 8 &&
				      dialog.crop().top == 2 && dialog.crop().bottom == 4 && dialog.crop().left == 6 &&
				      dialog.crop().right == 8,
			      "the dialog starts with the crop it was given, each value in its own field");

			// The four labels and the buttons that have an access key must not share one.
			dialog_keys << reset->text() << ok->text() << cancel->text();
			QStringList seen, listed;
			bool unique = true;
			for (const QString &text : dialog_keys) {
				const QString key = AccessKey(text);
				if (key.isEmpty())
					continue;
				QString plain = text;
				plain.remove(QLatin1Char('&'));
				plain.remove(QLatin1Char(':'));
				listed << QStringLiteral("%1: %2").arg(plain, key.toUpper());
				unique = unique && !seen.contains(key);
				seen << key;
			}
			Check(unique && !AccessKey(reset->text()).isEmpty(), "the Crop dialog's access keys are unique and Reset has one");
			Line(QStringLiteral("Crop dialog access keys: %1").arg(listed.join(QStringLiteral(", "))));

			const QList<QWidget *> visual = {top, bottom, left, right, reset, ok, cancel};
			QList<QWidget *> chain;
			QWidget *w = top;
			for (int i = 0; i < 64 && chain.size() < visual.size(); ++i, w = w->nextInFocusChain())
				if (visual.contains(w) && !chain.contains(w))
					chain << w;
			Check(chain == visual, "the Crop dialog's tab order is Top, Bottom, Left, Right, Reset, OK, Cancel");
			Check(ok->isDefault(), "OK is the Crop dialog's default button");

			const QLabel *hint = dialog.findChild<QLabel *>(QStringLiteral("cropHint"));
			const QSize source = window.sourceSize();
			const QString expected_hint = QStringLiteral("The captured picture is %1 x %2.").arg(source.width()).arg(source.height());
			Line(QStringLiteral("Crop dialog hint: \"%1\"").arg(hint ? hint->text() : QString()));
			Check(hint && hint->text() == expected_hint && hint->text().contains(QStringLiteral("640 x 360")) &&
				      dialog.accessibleDescription() == hint->text(),
			      "the Crop dialog's hint names the source size \"640 x 360\" and is the dialog's description");

			// Reset sets all four to 0 and leaves the dialog open. The dialog is shown without
			// activating it, so the owner's window keeps the keyboard focus.
			dialog.setAttribute(Qt::WA_ShowWithoutActivating);
			dialog.show();
			RunFor(100);
			reset->click();
			RunFor(50);
			Check(top->value() == 0 && bottom->value() == 0 && left->value() == 0 && right->value() == 0 &&
				      dialog.crop().none(),
			      "Reset sets all four Crop fields to 0");
			Check(dialog.isVisible(),
			      "Reset leaves the Crop dialog open");
			dialog.reject();
		}
	}

	// A crop applied through the window, as the dialog's OK applies it.
	{
		QWidget *stack = window.findChild<QWidget *>(QStringLiteral("pictureStack"));
		Check(stack != nullptr, "the picture area exists");
		const QSize source = window.sourceSize();
		const QSize size_before = window.size(); // Zoom 100 % changes the window; the later sections need it as it was
		const QPoint pos_before = window.pos();
		Check(source == QSize(640, 360), "the test pattern's source size is 640x360");
		CheckZoom100(window, Crop{}, QStringLiteral("no crop"));
		// The detector first: the white bar of the test pattern is always in the lower quarter.
		const int white_before = WhiteInLowerQuarter(window);
		Line(QStringLiteral("white pixels in the lower quarter of the uncropped picture: %1").arg(white_before));
		Check(white_before > 0, "without a crop the lower quarter of the presented picture holds the white bar");

		Crop bottom;
		bottom.bottom = 180;
		window.clearMessagesForCheck();
		window.applyCropForCheck(bottom);
		RunFor(300);
		Line(QStringLiteral("Crop bottom 180: message \"%1\"; settings top %2, bottom %3, left %4, right %5")
			     .arg(window.messagesForCheck().join(QStringLiteral(" | ")))
			     .arg(window.settings().crop_top)
			     .arg(window.settings().crop_bottom)
			     .arg(window.settings().crop_left)
			     .arg(window.settings().crop_right));
		Check(window.messagesForCheck() == QStringList({QStringLiteral("Crop top 0, bottom 180, left 0, right 0")}),
		      "a crop of 180 at the bottom shows the message \"Crop top 0, bottom 180, left 0, right 0\"");
		Check(window.settings().crop_top == 0 && window.settings().crop_bottom == 180 && window.settings().crop_left == 0 &&
			      window.settings().crop_right == 0 && window.crop().bottom == 180,
		      "the settings hold the crop");
		CheckZoom100(window, bottom, QStringLiteral("crop bottom 180"));
		const int white_cropped = WhiteInLowerQuarter(window);
		Line(QStringLiteral("white pixels in the lower quarter of the cropped picture: %1").arg(white_cropped));
		Check(white_cropped == 0, "with the lower half cropped away no white pixel is in the presented picture's lower quarter");

		// Four different values: each lands in its own member through the window.
		Crop four;
		four.left = 2;
		four.top = 4;
		four.right = 6;
		four.bottom = 8;
		window.clearMessagesForCheck();
		window.applyCropForCheck(four);
		RunFor(300);
		Line(QStringLiteral("Crop left 2, top 4, right 6, bottom 8: message \"%1\"").arg(window.messagesForCheck().join(QStringLiteral(" | "))));
		Check(window.settings().crop_left == 2 && window.settings().crop_top == 4 && window.settings().crop_right == 6 &&
			      window.settings().crop_bottom == 8,
		      "the settings hold four different crop values, each in its own member");
		Check(window.crop().left == 2 && window.crop().top == 4 && window.crop().right == 6 && window.crop().bottom == 8,
		      "the window's crop holds the same four values by member");
		Check(window.messagesForCheck() == QStringList({QStringLiteral("Crop top 4, bottom 8, left 2, right 6")}),
		      "the four values show the message \"Crop top 4, bottom 8, left 2, right 6\"");

		window.clearMessagesForCheck();
		window.applyCropForCheck(Crop{});
		RunFor(300);
		Check(window.messagesForCheck() == QStringList({QStringLiteral("Crop off")}) && window.crop().none(),
		      "removing the crop shows the message \"Crop off\"");
		CheckZoom100(window, Crop{}, QStringLiteral("crop off again"));
		window.resize(size_before);
		window.move(pos_before);
		RunFor(300);
	}

	// Later sections must not be affected: VSync on, no crop. The test-pattern window does not write a
	// settings file (its save is off), so the window's own settings are what is read.
	Check(window.settings().vsync && window.settings().crop_top == 0 && window.settings().crop_bottom == 0 &&
		      window.settings().crop_left == 0 && window.settings().crop_right == 0,
	      "the settings end with VSync on and no crop");
}

} // namespace uicheck
