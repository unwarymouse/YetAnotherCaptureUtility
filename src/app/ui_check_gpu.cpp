// SPDX-License-Identifier: GPL-2.0-or-later
// The ui check's Video > Preferred GPU section (plan 23). A check never restarts or closes the program and never changes the
// saved GPU: a check's window records the restart question and answers it with the answer the check sets, and a Yes only counts.
#include <QAction>
#include <QActionGroup>
#include <QElapsedTimer>
#include <QLabel>
#include <QMenu>
#include <QString>
#include <QStringList>
#include <string>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/gpu_choice.h"
#include "core/settings.h"
#include "engine/adapters.h"
#include "engine/engine.h"
#include "ui/main_window.h"
#include "ui/preview_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {
namespace {

QString Q(const std::string &text)
{
	return QString::fromStdString(text);
}

QString Question(const std::string &name)
{
	return Q(GpuQuestionTitle()) + QStringLiteral(": ") + Q(GpuRestartQuestion(name));
}

// The window's messages about the preferred GPU: a new window's own messages ("Picture shown") come at their own time.
QStringList GpuMessages(const MainWindow &window)
{
	return window.messagesForCheck().filter(QStringLiteral("preferred GPU"));
}

QAction *Entry(const MainWindow &window, int number)
{
	return window.findChild<QAction *>(Q(GpuEntryObjectName(number)));
}

} // namespace

void CheckPreferredGpu(Engine &engine, MainWindow &window)
{
	QElapsedTimer clock;
	clock.start();
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *renderer = window.findChild<QMenu *>(QStringLiteral("renderer"));
	QMenu *menu = window.findChild<QMenu *>(QStringLiteral("preferredGpu"));
	if (!video || !renderer || !menu) {
		Check(false, "Video > Preferred GPU (preferredGpu) exists");
		return;
	}

	// 1. The place, the adapters and the entries.
	const std::vector<DxgiAdapter> adapters = ListAdapters();
	for (size_t i = 0; i < adapters.size(); ++i)
		Line(QStringLiteral("adapter %1: %2 (DXGI %3)").arg(i + 1).arg(Q(adapters[i].written_name)).arg(adapters[i].dxgi_index));
	const QList<QAction *> actions = video->actions();
	const int at = (int)actions.indexOf(renderer->menuAction());
	Check(at >= 0 && at + 1 < actions.size() && actions[at + 1] == menu->menuAction() &&
		      menu->title() == QStringLiteral("&Preferred GPU") && menu->statusTip() == Q(PreferredGpuStatusTip()),
	      "Video > &Preferred GPU (preferredGpu) comes right after Renderer, with its status tip");
	Check(!adapters.empty(), "at least one graphics adapter is listed");
	QStringList expected_objects{QStringLiteral("gpuAutomatic")};
	QStringList expected_texts{Q(GpuAutomaticText())};
	for (size_t i = 0; i < adapters.size(); ++i) {
		expected_objects << Q(GpuEntryObjectName((int)i + 1));
		expected_texts << Q(GpuEntryText((int)i + 1, adapters[i].written_name));
	}
	QStringList objects;
	bool checkable = true;
	QActionGroup *group = nullptr;
	bool one_group = true;
	for (QAction *a : menu->actions()) {
		objects << a->objectName();
		checkable = checkable && a->isCheckable();
		if (!group)
			group = a->actionGroup();
		one_group = one_group && a->actionGroup() == group;
	}
	const QStringList texts = EntryTexts(*menu);
	QStringList keys;
	const bool unique = UniqueKeys(texts, &keys);
	Line(QStringLiteral("Preferred GPU entries: %1; access keys: %2").arg(texts.join(QStringLiteral(" | ")), keys.join(QStringLiteral(", "))));
	Check(objects == expected_objects && texts == expected_texts,
	      "Preferred GPU holds Automatic and one entry for each listed adapter, in order, with their texts");
	Check(checkable && one_group && group && group->isExclusive(), "the Preferred GPU entries are exclusive tick entries");
	QStringList key_letters;
	for (const QString &k : keys)
		key_letters << k.section(QStringLiteral(": "), -1);
	QStringList expected_keys{QStringLiteral("A")};
	for (size_t i = 0; i < adapters.size() && i < 9; ++i)
		expected_keys << QString::number(i + 1);
	Check(unique && key_letters == expected_keys,
	      "the Preferred GPU entries' access keys are Automatic's A, then 1, 2, ... and no two share one");
	QAction *automatic = Entry(window, 0);
	Check(automatic && automatic->isChecked() && window.settings().gpu.isEmpty(),
	      "Automatic is ticked at the start and the saved GPU is empty");

	// 2. The renderer field names the GPU; its text stays the renderer.
	QLabel *field = window.findChild<QLabel *>(QStringLiteral("rendererField"));
	const QString engine_name = Q(engine.adapterName());
	QString first_name;
	for (const DxgiAdapter &a : adapters)
		if (a.dxgi_index == 0)
			first_name = Q(a.written_name);
	Line(QStringLiteral("the engine's adapter: %1 (DXGI %2)").arg(engine_name).arg(engine.adapterIndex()));
	Check(field && field->toolTip() == Q(GpuFieldTip(engine.adapterName())) &&
		      field->accessibleDescription() == Q(GpuFieldDescription(engine.adapterName())),
	      "the Renderer field's tooltip and accessible description name the GPU in use");
	Check(!first_name.isEmpty() && engine_name == first_name && engine.adapterIndex() == 0,
	      "the engine runs on the written name of DXGI adapter 0 (Automatic)");
	const QStringList status = window.statusTexts();
	Check(status.size() == 6 && status[3] == QStringLiteral("Direct3D 11"), "the Renderer field's text is still the renderer");

	// 3. The preview has no entry of its own.
	window.setPreviewOpen(true, false);
	RunFor(800);
	PreviewWindow *preview = window.previewWindow();
	Check(preview && preview->findChild<QMenu *>(QStringLiteral("preferredGpu")) == nullptr,
	      "the preview's menus have no Preferred GPU entry");
	window.setPreviewOpen(false);
	RunFor(300);

	if (adapters.empty() || !Entry(window, 1))
		return;
	const std::string name1 = adapters[0].written_name;
	const uint32_t adapter_before = engine.adapterIndex();

	// 4. A choice answered No (the default).
	QAction *gpu1 = Entry(window, 1);
	window.clearMessagesForCheck();
	gpu1->trigger();
	RunFor(200);
	Check(window.gpuQuestionsForCheck() == QStringList{Question(name1)}, "gpu1 asks \"Preferred GPU: Restart now to use <its name>?\" once");
	Check(window.messagesForCheck() == QStringList{Q(GpuNextStartMessage())},
	      "No says \"The preferred GPU is used at the next start.\"");
	Check(window.settings().gpu == Q(name1) && gpu1->isChecked() && !automatic->isChecked(),
	      "the choice is in the settings and ticked");
	Check(window.restartRequestsForCheck() == 0 && engine.adapterIndex() == adapter_before && window.isVisible(),
	      "No restarts nothing: the engine's adapter is unchanged and the window is shown");

	// 5. The ticked entry chosen again does nothing.
	window.clearMessagesForCheck();
	gpu1->trigger();
	RunFor(200);
	Check(window.gpuQuestionsForCheck().size() == 1 && window.messagesForCheck().isEmpty() && window.settings().gpu == Q(name1) &&
		      window.restartRequestsForCheck() == 0,
	      "the ticked entry chosen again asks nothing and says nothing");

	// 6. A Yes (needs a second adapter) only counts in a check's window.
	if (adapters.size() >= 2) {
		const std::string name2 = adapters[1].written_name;
		QAction *gpu2 = Entry(window, 2);
		window.setGpuAnswerForCheck(true);
		window.clearMessagesForCheck();
		gpu2->trigger();
		RunFor(200);
		const quint64 presented_before = window.stats().presented;
		RunFor(500);
		const quint64 grown = window.stats().presented - presented_before;
		window.setGpuAnswerForCheck(false);
		Check(window.gpuQuestionsForCheck().size() == 2 && window.gpuQuestionsForCheck()[1] == Question(name2) &&
			      window.restartRequestsForCheck() == 1 && window.messagesForCheck().isEmpty() && window.settings().gpu == Q(name2) &&
			      window.isVisible() && grown > 0,
		      "Yes in a check's window counts the restart and restarts nothing");
		Line(QStringLiteral("frames presented in 500 ms after the Yes: %1").arg(grown));
	} else {
		Line(QStringLiteral("the Yes answer: skipped, one graphics adapter"));
	}

	// 7. Back to Automatic.
	const int questions = window.gpuQuestionsForCheck().size();
	window.clearMessagesForCheck();
	automatic->trigger();
	RunFor(200);
	const QStringList asked = window.gpuQuestionsForCheck();
	Check(asked.size() == questions + 1 && asked.last() == Question(std::string()) &&
		      asked.last() == QStringLiteral("Preferred GPU: Restart now to use the first GPU?") &&
		      window.messagesForCheck() == QStringList{Q(GpuNextStartMessage())} && window.settings().gpu.isEmpty() &&
		      automatic->isChecked(),
	      "Automatic asks \"Restart now to use the first GPU?\", says the message, empties the setting and is ticked");
	Line(QStringLiteral("Preferred GPU section took %1 s").arg(clock.elapsed() / 1000.0, 0, 'f', 1));
}

void CheckGpuRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	QElapsedTimer clock;
	clock.start();
	const std::vector<DxgiAdapter> adapters = ListAdapters();
	if (adapters.empty()) {
		Check(false, "a graphics adapter is listed");
		return;
	}
	// A saved name that is listed ticks its entry, with no notice.
	const size_t row = adapters.size() >= 2 ? 1 : 0;
	{
		Settings with = settings;
		with.window_geometry.clear();
		with.gpu = Q(adapters[row].written_name);
		MainWindow restored(engine, with, QString(), folder, true, true);
		restored.show();
		RunFor(500);
		const QAction *entry = Entry(restored, (int)row + 1);
		const QAction *automatic = Entry(restored, 0);
		Line(QStringLiteral("window started with the GPU %1: entry ticked %2, Automatic ticked %3, notices %4")
			     .arg(with.gpu, check::YesNo(entry && entry->isChecked()), check::YesNo(automatic && automatic->isChecked()))
			     .arg(restored.noticesForCheck().size()));
		Check(entry && entry->isChecked() && automatic && !automatic->isChecked() && restored.settings().gpu == with.gpu &&
			      restored.noticesForCheck().isEmpty(),
		      "a window started with a listed GPU ticks its entry and shows no notice");
		// This window saves nothing (no settings path): a Yes restarts nothing and says the choice cannot be kept.
		if (automatic && entry && entry->isChecked()) {
			restored.setGpuAnswerForCheck(true);
			restored.clearMessagesForCheck();
			Entry(restored, 0)->trigger();
			RunFor(200);
			Check(restored.gpuQuestionsForCheck() == QStringList{Question(std::string())} &&
				      restored.noticesForCheck() == QStringList{Q(GpuCannotKeepText())} &&
				      restored.restartRequestsForCheck() == 0 && GpuMessages(restored).isEmpty() && restored.isVisible(),
			      "with saving off, a Yes restarts nothing and says \"The settings cannot be saved in this run, so the preferred GPU "
			      "cannot be kept. ...\"");
		}
		restored.close();
	}
	// A saved name that is not listed ticks Automatic, keeps the setting, and its notice is shown once.
	{
		const QString missing = QStringLiteral("YAVCU check: a GPU that is not there");
		Settings with = settings;
		with.window_geometry.clear();
		with.gpu = missing;
		MainWindow restored(engine, with, QString(), folder, true, true);
		restored.show();
		RunFor(500);
		const QAction *automatic = Entry(restored, 0);
		Check(automatic && automatic->isChecked() && restored.settings().gpu == missing,
		      "a window started with a GPU that is not there ticks Automatic and keeps the saved name");
		const GpuDecision decision = ChooseGpu(ListAdapters(), missing.toStdString());
		restored.noteGpuNotice(Q(decision.notice));
		restored.noteGpuNotice(Q(decision.notice));
		const QString expected =
			QStringLiteral("The preferred GPU YAVCU check: a GPU that is not there was not found; the first GPU is used.");
		Check(restored.noticesForCheck().count(expected) == 1 && restored.noticesForCheck().size() == 1,
		      "the missing GPU's notice is recorded exactly once, however often it is given");
		// Automatic chosen while it is ticked only for the missing name: the name is cleared, nothing is asked.
		restored.clearMessagesForCheck();
		Entry(restored, 0)->trigger();
		RunFor(200);
		Line(QStringLiteral("Automatic chosen for the missing GPU: saved GPU \"%1\", questions %2, messages: %3")
			     .arg(restored.settings().gpu)
			     .arg(restored.gpuQuestionsForCheck().size())
			     .arg(restored.messagesForCheck().join(QStringLiteral(" | "))));
		Check(restored.settings().gpu.isEmpty() && restored.gpuQuestionsForCheck().isEmpty() &&
			      GpuMessages(restored) == QStringList{Q(GpuAutomaticSetMessage())} &&
			      restored.restartRequestsForCheck() == 0 && Entry(restored, 0)->isChecked(),
		      "Automatic chosen for a missing GPU clears the saved name, asks nothing and says \"The preferred GPU is set to Automatic.\"");
		// With saving off, a No says the choice cannot be kept instead of "used at the next start".
		restored.clearMessagesForCheck();
		Entry(restored, 1)->trigger();
		RunFor(200);
		Line(QStringLiteral("gpu1 answered No with saving off: questions: %1; notices: %2; messages: %3; restarts %4")
			     .arg(restored.gpuQuestionsForCheck().join(QStringLiteral(" | ")), restored.noticesForCheck().join(QStringLiteral(" | ")),
				  restored.messagesForCheck().join(QStringLiteral(" | ")))
			     .arg(restored.restartRequestsForCheck()));
		Check(restored.gpuQuestionsForCheck() == QStringList{Question(adapters[0].written_name)} &&
			      restored.noticesForCheck().size() == 2 && restored.noticesForCheck()[1] == Q(GpuCannotKeepText()) &&
			      GpuMessages(restored).isEmpty() && restored.restartRequestsForCheck() == 0,
		      "with saving off, a No says the choice cannot be kept and not that it is used at the next start");
		restored.close();
	}
	Line(QStringLiteral("Preferred GPU restored section took %1 s").arg(clock.elapsed() / 1000.0, 0, 'f', 1));
}

} // namespace uicheck
