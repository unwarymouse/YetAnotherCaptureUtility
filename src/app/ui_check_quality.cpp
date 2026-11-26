// SPDX-License-Identifier: GPL-2.0-or-later
// The UI check's section of Video > Frame Generation > Flow Scale and Performance Mode (plan 20).
#include <QAction>
#include <QActionGroup>
#include <QElapsedTimer>
#include <QMenu>
#include <QPointer>
#include <QString>
#include <QStringList>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/generator_quality.h"
#include "core/settings.h"
#include "output/output_stage.h"
#include "ui/main_window.h"
#include "ui/preview_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {

namespace {

const char kFlowScaleTip[] = "The resolution the program's own frame generator measures motion at. Lower is faster and misses small "
			     "moving details. Used by Adaptive, x3 and x4.";
const char kPerformanceTip[] = "Fewer refinement passes in the program's own frame generator: faster, slightly rougher. Used by "
			       "Adaptive, x3 and x4.";

GeneratorQuality Quality(int flow_scale, bool performance)
{
	GeneratorQuality quality;
	quality.flow_scale = flow_scale;
	quality.performance = performance;
	return quality;
}

QString Describe(const GeneratorQuality &quality)
{
	return QStringLiteral("%1 %2").arg(quality.flow_scale).arg(quality.performance ? QStringLiteral("performance") : QStringLiteral("normal"));
}

// The entries' ticks as TickGeneratorQuality sets them, found under `root`: flow scale 100, 50 and 25, then Performance Mode.
bool TicksAre(QObject &root, const GeneratorQuality &quality)
{
	for (const int percent : kFlowScales) {
		QAction *entry = root.findChild<QAction *>(QString::fromStdString(FlowScaleObjectName(percent)));
		if (!entry || entry->isChecked() != (percent == quality.flow_scale))
			return false;
	}
	QAction *performance = root.findChild<QAction *>(QStringLiteral("performanceMode"));
	return performance && performance->isChecked() == quality.performance;
}

// The actions of the Flow Scale and Performance Mode entries under `root`, with their texts and tips: false when one is missing
// or reads otherwise.
bool EntriesRead(QObject &root)
{
	QMenu *flow = root.findChild<QMenu *>(QStringLiteral("flowScale"));
	QAction *performance = root.findChild<QAction *>(QStringLiteral("performanceMode"));
	if (!flow || !performance || flow->menuAction()->text() != QStringLiteral("Flow &Scale") ||
	    flow->statusTip() != QString::fromLatin1(kFlowScaleTip) || performance->text() != QStringLiteral("&Performance Mode") ||
	    performance->statusTip() != QString::fromLatin1(kPerformanceTip) || !performance->isCheckable())
		return false;
	const QStringList texts = {QStringLiteral("1&00 %"), QStringLiteral("&50 %"), QStringLiteral("&25 %")};
	const QStringList names = {QStringLiteral("flowScale100"), QStringLiteral("flowScale50"), QStringLiteral("flowScale25")};
	for (int i = 0; i < 3; ++i) {
		QAction *entry = flow->findChild<QAction *>(names[i]);
		if (!entry || entry->text() != texts[i] || !entry->isCheckable() || !entry->actionGroup() ||
		    !entry->actionGroup()->isExclusive())
			return false;
	}
	return true;
}

// Leaves Off, flow scale 100 %, Performance Mode off and the preview closed on every way out of the section.
struct QualityGuard {
	MainWindow &window;
	~QualityGuard()
	{
		if (window.previewWindow()) {
			window.setPreviewOpen(false);
			RunFor(200);
		}
		QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
		if (off && window.settings().framegen_mode != FrameGenMode::Off)
			off->trigger();
		QAction *flow = window.findChild<QAction *>(QStringLiteral("flowScale100"));
		if (flow && window.settings().framegen_quality.flow_scale != 100)
			flow->trigger();
		QAction *performance = window.findChild<QAction *>(QStringLiteral("performanceMode"));
		if (performance && window.settings().framegen_quality.performance)
			performance->trigger();
		window.clearMessagesForCheck();
	}
};

} // namespace

void CheckGeneratorQuality(MainWindow &window)
{
	QualityGuard guard{window};
	QMenu *framegen = window.findChild<QMenu *>(QStringLiteral("frameGen"));
	QMenu *flow = window.findChild<QMenu *>(QStringLiteral("flowScale"));
	QAction *performance = window.findChild<QAction *>(QStringLiteral("performanceMode"));
	QAction *off = window.findChild<QAction *>(QStringLiteral("frameGen0"));
	QAction *adaptive = window.findChild<QAction *>(QStringLiteral("frameGen3"));
	OutputStage *stage = window.stageForCheck();
	Check(framegen && flow && performance && off && adaptive && stage,
	      "Flow Scale (flowScale), Performance Mode (performanceMode), Off, Adaptive and the output stage exist");
	if (!framegen || !flow || !performance || !off || !adaptive || !stage)
		return;

	// 1. The place, texts, keys, tips and ticks.
	const QList<QAction *> actions = framegen->actions();
	const int target_at = actions.indexOf(window.findChild<QAction *>(QStringLiteral("targetFrameRate")));
	Check(target_at >= 0 && actions.size() == 12 && actions[target_at + 1]->isSeparator() &&
		      actions[target_at + 2] == flow->menuAction() && actions[target_at + 3] == performance,
	      "Frame Generation holds, after Target Frame Rate..., a separator, Flow Scale and Performance Mode");
	Check(EntriesRead(window),
	      "Flow Scale reads \"Flow &Scale\" with the entries \"1&00 %\", \"&50 %\" and \"&25 %\" (one exclusive group of tick entries), "
	      "Performance Mode reads \"&Performance Mode\" (a tick entry), and both have their status tips");
	QStringList keys;
	Check(UniqueKeys(EntryTexts(*framegen), &keys), "Frame Generation's access keys stay unique with S and P added");
	Line(QStringLiteral("Frame Generation access keys with Flow Scale and Performance Mode: %1").arg(keys.join(QStringLiteral(", "))));
	QStringList flow_keys;
	Check(UniqueKeys(EntryTexts(*flow), &flow_keys) && flow_keys.size() == 3,
	      "the Flow Scale entries have the access keys 0, 5 and 2, no two alike");
	Check(TicksAre(window, GeneratorQuality{}) && window.settings().framegen_quality == GeneratorQuality{} &&
		      stage->generatorQuality() == GeneratorQuality{},
	      "the section starts with flow scale 100 % ticked, Performance Mode unticked, and the setting and the stage at the defaults");

	// 2. The choices with frame generation Off: message, setting, tick and stage; the mode stays Off.
	struct Step {
		const char *object;
		const char *message;
		GeneratorQuality expected;
	};
	const Step steps[] = {{"flowScale50", "Flow scale 50 %", Quality(50, false)},
			      {"flowScale25", "Flow scale 25 %", Quality(25, false)},
			      {"performanceMode", "Performance mode on", Quality(25, true)},
			      {"performanceMode", "Performance mode off", Quality(25, false)},
			      {"flowScale100", "Flow scale 100 %", Quality(100, false)}};
	for (const Step &step : steps) {
		QAction *entry = window.findChild<QAction *>(QString::fromLatin1(step.object));
		if (!entry)
			continue;
		window.clearMessagesForCheck();
		entry->trigger();
		RunFor(150);
		Line(QStringLiteral("%1 chosen: messages \"%2\", setting %3, stage %4")
			     .arg(QString::fromLatin1(step.object), window.messagesForCheck().join(QStringLiteral(" | ")),
				  Describe(window.settings().framegen_quality), Describe(stage->generatorQuality())));
		Check(window.messagesForCheck() == QStringList({QString::fromLatin1(step.message)}) &&
			      window.settings().framegen_quality == step.expected && TicksAre(window, step.expected) &&
			      stage->generatorQuality() == step.expected && window.settings().framegen_mode == FrameGenMode::Off,
		      QStringLiteral("%1 shows the message \"%2\", sets the setting, ticks the entries and reaches the stage (%3); the mode stays Off")
			      .arg(QString::fromLatin1(step.object), QString::fromLatin1(step.message), Describe(step.expected)));
	}

	// 3. Taking effect at once: Adaptive runs, the quality changes under it, and it keeps making frames.
	adaptive->trigger();
	int ready_ms = -1;
	for (int waited = 0; waited <= 30000; waited += 25) {
		if (window.frameGenerationActive()) {
			ready_ms = waited;
			break;
		}
		RunFor(25);
	}
	Check(ready_ms >= 0, "Adaptive starts the program's own generator on the test pattern within 30 seconds");
	if (ready_ms >= 0) {
		QAction *flow25 = window.findChild<QAction *>(QStringLiteral("flowScale25"));
		if (flow25)
			flow25->trigger();
		performance->trigger();
		const uint64_t generated_before = window.stats().generated;
		bool stayed = true;
		for (int waited = 0; waited < 1000; waited += 50) {
			stayed = stayed && window.frameGenerationActive();
			RunFor(50);
		}
		const uint64_t made = window.stats().generated - generated_before;
		Line(QStringLiteral("Adaptive with flow scale 25 % and Performance Mode: %1 generated frames in 1 s, active throughout: %2")
			     .arg(made)
			     .arg(check::YesNo(stayed)));
		Check(flow25 && stayed && made > 0 && stage->generatorQuality() == Quality(25, true) &&
			      window.settings().framegen_quality == Quality(25, true),
		      "changing the flow scale and Performance Mode while Adaptive runs keeps the generator running and the frames coming");
		QAction *flow100 = window.findChild<QAction *>(QStringLiteral("flowScale100"));
		if (flow100)
			flow100->trigger();
		performance->trigger();
		RunFor(300);
	}
	off->trigger();
	RunFor(800);
	Check(window.settings().framegen_quality == GeneratorQuality{} && TicksAre(window, GeneratorQuality{}) &&
		      window.settings().framegen_mode == FrameGenMode::Off && !window.frameGenerationActive(),
	      "the section's own changes are undone: flow scale 100 %, Performance Mode off, frame generation Off");

	// 4. The preview: the same entries and tips, its own settings, Copy Settings from Main Window.
	QAction *open = window.findChild<QAction *>(QStringLiteral("previewWindow"));
	Check(open != nullptr, "View > Preview Window exists");
	if (!open)
		return;
	open->trigger();
	RunFor(500);
	PreviewWindow *preview = window.previewWindow();
	Check(preview != nullptr, "the preview opens");
	if (!preview)
		return;
	{
		const GeneratorQuality own = window.settings().preview.framegen_quality;
		Check(EntriesRead(*preview) && TicksAre(*preview, own) && preview->generatorQualityForCheck() == own,
		      "the preview has Flow Scale and Performance Mode with the same texts and tips, ticked from its own settings");

		QAction *p_flow25 = preview->findChild<QAction *>(QStringLiteral("flowScale25"));
		QAction *p_performance = preview->findChild<QAction *>(QStringLiteral("performanceMode"));
		QAction *p_flow50 = preview->findChild<QAction *>(QStringLiteral("flowScale50"));
		QAction *p_flow100 = preview->findChild<QAction *>(QStringLiteral("flowScale100"));
		QAction *copy = preview->findChild<QAction *>(QStringLiteral("copyFromMain"));
		QAction *m_flow50 = window.findChild<QAction *>(QStringLiteral("flowScale50"));
		QAction *m_flow100 = window.findChild<QAction *>(QStringLiteral("flowScale100"));
		Check(p_flow25 && p_performance && p_flow50 && p_flow100 && copy && m_flow50 && m_flow100,
		      "the preview's flowScale25, flowScale50, flowScale100, performanceMode and copyFromMain exist");
		if (p_flow25 && p_performance && p_flow50 && p_flow100 && copy && m_flow50 && m_flow100) {
			if (preview->generatorQualityForCheck() != GeneratorQuality{}) {
				p_flow100->trigger();
				if (window.settings().preview.framegen_quality.performance)
					p_performance->trigger();
			}
			window.clearMessagesForCheck();
			p_flow25->trigger();
			RunFor(150);
			Check(window.messagesForCheck() == QStringList({QStringLiteral("Preview: Flow scale 25 %")}) &&
				      window.settings().preview.framegen_quality.flow_scale == 25 &&
				      window.settings().framegen_quality == GeneratorQuality{} &&
				      preview->generatorQualityForCheck() == Quality(25, false),
			      "the preview's flowScale25 shows \"Preview: Flow scale 25 %\", sets the preview's setting and its stage, and leaves the "
			      "main window's alone");
			window.clearMessagesForCheck();
			p_performance->trigger();
			RunFor(150);
			Check(window.messagesForCheck() == QStringList({QStringLiteral("Preview: Performance mode on")}) &&
				      window.settings().preview.framegen_quality == Quality(25, true) &&
				      window.settings().framegen_quality == GeneratorQuality{} &&
				      preview->generatorQualityForCheck() == Quality(25, true),
			      "the preview's performanceMode shows \"Preview: Performance mode on\", sets the preview's setting and its stage, "
			      "and leaves the main window's alone");

			m_flow50->trigger();
			RunFor(150);
			copy->trigger();
			RunFor(200);
			Check(window.settings().preview.framegen_quality == window.settings().framegen_quality &&
				      window.settings().framegen_quality == Quality(50, false) && TicksAre(*preview, Quality(50, false)) &&
				      preview->generatorQualityForCheck() == Quality(50, false),
			      "Copy Settings from Main Window copies the main window's flow scale and Performance Mode: the preview's setting, "
			      "ticks and stage read 50 % and off");
			m_flow100->trigger();
			RunFor(150);
			p_flow100->trigger();
			RunFor(150);
		}
	}
	if (QAction *close = preview->findChild<QAction *>(QStringLiteral("closePreview"))) {
		QPointer<PreviewWindow> closed = preview;
		close->trigger();
		RunFor(300);
		Check(closed.isNull() && !window.previewWindow(), "the preview closes");
	}
}

void CheckGeneratorQualityRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	Settings with = settings;
	with.window_geometry.clear();
	with.framegen_mode = FrameGenMode::Off;
	with.framegen_quality = Quality(25, true);
	with.preview.initialized = false;
	with.preview.open = false;
	MainWindow restored(engine, with, QString(), folder, true, true);
	restored.show();
	RunFor(800);
	OutputStage *stage = restored.stageForCheck();
	Check(TicksAre(restored, Quality(25, true)) && restored.settings().framegen_quality == Quality(25, true) && stage &&
		      stage->generatorQuality() == Quality(25, true),
	      "a window started with flow scale 25 % and Performance Mode ticks both entries and gives the stage the setting");
	QAction *open = restored.findChild<QAction *>(QStringLiteral("previewWindow"));
	if (open) {
		open->trigger();
		RunFor(500);
	}
	PreviewWindow *preview = restored.previewWindow();
	Check(preview && restored.settings().preview.framegen_quality == Quality(25, true) &&
		      TicksAre(*preview, Quality(25, true)) && preview->generatorQualityForCheck() == Quality(25, true),
	      "its preview, opened for the first time, copied the setting: its setting, ticks and stage read 25 % and Performance Mode on");
	if (preview) {
		restored.setPreviewOpen(false);
		RunFor(200);
	}
	restored.close();
}

} // namespace uicheck
