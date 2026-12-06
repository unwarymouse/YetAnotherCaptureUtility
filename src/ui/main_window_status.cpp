// SPDX-License-Identifier: GPL-2.0-or-later
// MainWindow: the status bar and the advanced status bar
// (split out of main_window.cpp in plan 9).
#include "ui/main_window.h"
#include <QFrame>
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QStackedWidget>
#include <QStatusBar>
#include <QVBoxLayout>
#include <algorithm>
#include "core/crop.h"
#include "core/gpu_choice.h"
#include "core/status_text.h"
#include "engine/engine.h"
#include "output/output_stage.h"
#include "ui/flow_layout.h"
#include "ui/video_widget.h"
#include "ui/volume_control.h"

using namespace yavcu;

namespace {

// The capture field: when the status bar is too narrow it gives way first and is cut with an ellipsis. text() stays the full
// text (statusTexts() and the accessible name read it); only the drawing is cut.
class ElidedLabel : public QLabel {
public:
	explicit ElidedLabel(QWidget *parent) : QLabel(parent)
	{
		setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	}
	QSize minimumSizeHint() const override { return QSize(0, QLabel::minimumSizeHint().height()); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		const QRect area = contentsRect();
		const QString shown = fontMetrics().elidedText(text(), Qt::ElideRight, area.width());
		// The full text as the tooltip while the text is cut, none otherwise.
		const QString tip = shown == text() ? QString() : text();
		if (toolTip() != tip)
			setToolTip(tip);
		style()->drawItemText(&painter, area, alignment(), palette(), isEnabled(), shown, foregroundRole());
	}
};

} // namespace

void MainWindow::buildStatusBar()
{
	// No size grip: it takes about 20 pixels of the bar that a message needs. The window still resizes from its edges and
	// corners, and with the keyboard (Alt+Space, Size) like any window.
	statusBar()->setSizeGripEnabled(false);
	auto make = [this](const QString &description) {
		QLabel *label = new QLabel(this);
		label->setAccessibleDescription(description);
		statusBar()->addPermanentWidget(label);
		return label;
	};
	// The capture field is a normal status bar widget, the others are permanent: QStatusBar hides
	// normal widgets while a temporary message shows, so a message such as "Muted" gets the capture
	// field's room and is shown in full. statusTexts() still reads it while it is hidden.
	capture_label_ = new ElidedLabel(this);
	capture_label_->setAccessibleDescription(tr("Capture source and format"));
	statusBar()->addWidget(capture_label_, 1);
	// The volume control (plan 10): a normal widget, like the capture field, so it gives its room to a 3-second message and
	// sits just before the permanent fields (the capture field's stretch pushes it there).
	volume_control_ = new VolumeControl(this);
	volume_control_->setObjectName(QStringLiteral("volumeControl"));
	volume_control_->setVolume(settings_.volume_percent);
	volume_control_->setMuted(settings_.muted);
	statusBar()->addWidget(volume_control_, 0);
	connect(volume_control_, &VolumeControl::volumeChosen, this, [this](int percent) {
		settings_.volume_percent = percent;
		engine_.setVolume(percent);
		scheduleSave();
	});
	connect(volume_control_, &VolumeControl::muteChosen, this, [this](bool muted) { applyMute(muted, false); });
	connect(volume_control_, &VolumeControl::leaveRequested, this, [this] { focusCurrentPage(); });
	// Plan 27: REC h:mm:ss, shown only while a recording runs (updateRecordUi), once a second.
	record_label_ = make(tr("Recording"));
	record_label_->setObjectName(QStringLiteral("recordField"));
	record_label_->hide();
	record_timer_.setInterval(1000);
	record_timer_.setTimerType(Qt::PreciseTimer); // a coarse timer may fire up to 5 % early and show the second before
	connect(&record_timer_, &QTimer::timeout, this, &MainWindow::updateRecordUi);
	output_label_ = make(tr("Output rate"));
	framegen_label_ = make(tr("Frame generation"));
	api_label_ = make(tr("Renderer"));
	// Plan 23: the adapter in use, on the renderer field (the advanced bar has no GPU field); its text stays the renderer.
	api_label_->setObjectName(QStringLiteral("rendererField"));
	api_label_->setToolTip(QString::fromStdString(GpuFieldTip(engine_.adapterName())));
	api_label_->setAccessibleDescription(QString::fromStdString(GpuFieldDescription(engine_.adapterName())));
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
	adv_sync_ = make(QStringLiteral("Sync --"), QStringLiteral("Sync -1000 ms"),
			 tr("Sound minus picture at the last sync test (Audio > Sync Test); negative: the sound is early"));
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
	// With Adaptive: the game's real rate, the rate shown and the generator's time ("Gen 20 to 60 fps 1.2 ms"); with x3 and
	// x4 the multiplier and the hold too ("Gen 30 x3, held to 60 fps 2.1 ms").
	const bool adaptive_on = generating && requested_.kind == GenerationKind::Adaptive;
	const std::string gen_text =
		!adaptive_on ? GeneratorText(generating, s.generate_ms)
		: requested_.multiplier ? MultipliedGeneratorText(s.adaptive_real_fps, requested_.multiplier, s.adaptive_shown_fps,
								  s.adaptive_held, s.generator_ms, s.generator_timed)
					: AdaptiveGeneratorText(s.adaptive_real_fps, s.adaptive_shown_fps, s.generator_ms, s.generator_timed);
	adv_gen_->setText(QString::fromStdString(gen_text));
	adv_audio_->setText(QString::fromStdString(AudioDelayText(applied_audio_delay_ms_)));
	adv_vsync_->setText(QString::fromStdString(VsyncText(settings_.vsync, generating)));
	adv_crop_->setText(QString::fromStdString(
		CropText(settings_.crop_top, settings_.crop_bottom, settings_.crop_left, settings_.crop_right)));
	adv_late_->setText(QString::fromStdString(LateText(std::max<quint64>(late, late_at_start_) - late_at_start_)));
	adv_filter_->setText(QString::fromStdString(FilterText(s.scaling_filter, s.scaling_ms, s.scaling_timed)));
	adv_sync_->setText(QString::fromStdString(SyncFigureText(has_sync_last_ ? &sync_last_ : nullptr)));
}

QStringList MainWindow::advancedStatusTexts() const
{
	if (!settings_.advanced_status_bar)
		return {};
	return advancedStatusTextsAlwaysForCheck();
}

// The Sync figure is the last one, so the figures that checks read by position keep their places.
QStringList MainWindow::advancedStatusTextsAlwaysForCheck() const
{
	return {adv_to_screen_->text(), adv_jitter_->text(), adv_rate_->text(),   adv_monitor_->text(), adv_scale_->text(),
		adv_gen_->text(),       adv_audio_->text(),  adv_vsync_->text(),  adv_crop_->text(),    adv_late_->text(),
		adv_unseen_->text(),    adv_filter_->text(), adv_sync_->text()};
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
