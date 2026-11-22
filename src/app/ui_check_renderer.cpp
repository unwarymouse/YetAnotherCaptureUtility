// SPDX-License-Identifier: GPL-2.0-or-later
// The ui check's Video > Renderer section (plan 16).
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
#include "engine/engine.h"
#include "ui/main_window.h"
#include "ui/preview_window.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {
namespace {

// Waits at most timeout_ms for a status message that starts with "Renderer: "; returns the messages since the last clear.
QStringList WaitForRendererMessage(MainWindow &window, int timeout_ms)
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < timeout_ms) {
		RunFor(100);
		for (const QString &m : window.messagesForCheck())
			if (m.startsWith(QStringLiteral("Renderer: ")))
				return window.messagesForCheck();
	}
	return window.messagesForCheck();
}

QString RendererField(const MainWindow &window)
{
	const QStringList status = window.statusTexts();
	return status.size() == 6 ? status[3] : QString();
}

QString PreviewRenderer(MainWindow &window)
{
	PreviewWindow *preview = window.previewWindow();
	return preview ? preview->rendererForCheck() : QStringLiteral("(no preview)");
}

int FallbackNotices(const MainWindow &window)
{
	return NoticesWith(window, 0, QStringLiteral("Direct3D 12 could not be used"));
}

// Chooses an entry and waits for its message; one line with what followed.
QStringList Choose(MainWindow &window, QAction *entry, const QString &label)
{
	window.clearMessagesForCheck();
	entry->trigger();
	const QStringList messages = WaitForRendererMessage(window, 6000);
	Line(QStringLiteral("%1: messages \"%2\", field %3, preview %4, setting %5, fallback notices %6")
		     .arg(label, messages.join(QStringLiteral(" | ")), RendererField(window), PreviewRenderer(window),
			  QString::fromLatin1(RendererIniValue(window.settings().renderer)))
		     .arg(FallbackNotices(window)));
	return messages;
}

} // namespace

void CheckRenderer(MainWindow &window)
{
	QMenu *video = window.findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *menu = window.findChild<QMenu *>(QStringLiteral("renderer"));
	QAction *d3d10 = window.findChild<QAction *>(QStringLiteral("renderer10"));
	QAction *d3d11 = window.findChild<QAction *>(QStringLiteral("renderer11"));
	QAction *d3d12 = window.findChild<QAction *>(QStringLiteral("renderer12"));
	QAction *vsync = window.findChild<QAction *>(QStringLiteral("vsync"));
	if (!video || !menu || !d3d10 || !d3d11 || !d3d12 || !vsync) {
		Check(false, "Video > Renderer (renderer) and its entries renderer10, renderer11 and renderer12 exist");
		return;
	}
	const QList<QAction *> entries = video->actions();
	const int at = (int)entries.indexOf(menu->menuAction());
	Check(at > 0 && entries[at - 1] == vsync && menu->title() == QStringLiteral("&Renderer"),
	      "Video > &Renderer (renderer) comes right after VSync");
	Check(menu->statusTip() == QStringLiteral("Choose the graphics interface that draws the picture."),
	      "the Renderer submenu's status tip is \"Choose the graphics interface that draws the picture.\"");
	const QStringList texts = EntryTexts(*menu);
	QStringList keys;
	const bool unique = UniqueKeys(texts, &keys);
	Line(QStringLiteral("Renderer entries: %1; access keys: %2").arg(texts.join(QStringLiteral(" | ")), keys.join(QStringLiteral(", "))));
	Check(texts == QStringList({QStringLiteral("Direct3D 1&0"), QStringLiteral("Direct3D 1&1"), QStringLiteral("Direct3D 1&2")}) &&
		      unique && keys == QStringList({QStringLiteral("Direct3D 10: 0"), QStringLiteral("Direct3D 11: 1"), QStringLiteral("Direct3D 12: 2")}),
	      "Renderer holds Direct3D 1&0, Direct3D 1&1 and Direct3D 1&2 in this order, with the access keys 0, 1 and 2");
	Check(d3d10->isCheckable() && d3d11->isCheckable() && d3d12->isCheckable() && d3d11->actionGroup() &&
		      d3d10->actionGroup() == d3d11->actionGroup() && d3d11->actionGroup() == d3d12->actionGroup() &&
		      d3d11->actionGroup()->isExclusive(),
	      "the three entries are exclusive tick entries");
	Check(d3d11->isChecked() && !d3d10->isChecked() && !d3d12->isChecked() && window.settings().renderer == Renderer::D3D11 &&
		      RendererField(window) == QStringLiteral("Direct3D 11"),
	      "Direct3D 11 is ticked at the start, as the settings' default, and the Renderer field reads \"Direct3D 11\"");

	// The preview: no entry of its own; it follows the main window.
	window.setPreviewOpen(true, false);
	RunFor(1500);
	PreviewWindow *preview = window.previewWindow();
	bool preview_entry = false;
	if (preview)
		preview_entry = preview->findChild<QMenu *>(QStringLiteral("renderer")) != nullptr;
	Check(preview && !preview_entry && PreviewRenderer(window) == QStringLiteral("Direct3D 11"),
	      "the preview opens on Direct3D 11 and its menus have no Renderer entry");

	// Direct3D 12.
	QStringList messages = Choose(window, d3d12, QStringLiteral("Direct3D 12"));
	const quint64 before = window.stats().presented;
	RunFor(1000);
	const quint64 grown = window.stats().presented - before;
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 12")) && d3d12->isChecked() &&
		      window.settings().renderer == Renderer::D3D12 && RendererField(window) == QStringLiteral("Direct3D 12"),
	      "Direct3D 12: the message \"Renderer: Direct3D 12\", the tick, the setting and the Renderer field");
	Check(PreviewRenderer(window) == QStringLiteral("Direct3D 12"), "the preview follows to Direct3D 12");
	Check(grown >= 20, QStringLiteral("frames flow on Direct3D 12 (%1 presented in 1 second, at least 20)").arg(grown));
	Check(FallbackNotices(window) == 0, "no fallback notice was recorded on Direct3D 12");

	// The ticked entry chosen again while it is in use does nothing.
	window.clearMessagesForCheck();
	const quint64 presented_before = window.stats().presented;
	d3d12->trigger();
	RunFor(2000);
	Check(window.messagesForCheck().isEmpty() && RendererField(window) == QStringLiteral("Direct3D 12") &&
		      window.stats().presented > presented_before,
	      "Direct3D 12 chosen again while in use does nothing (no message, still Direct3D 12, frames flowing)");

	// Direct3D 10 (plan 19): from Direct3D 12, the picture is processed on Direct3D 11 and a Direct3D 10.1 swap chain presents it.
	messages = Choose(window, d3d10, QStringLiteral("Direct3D 10"));
	const quint64 before10 = window.stats().presented;
	RunFor(1000);
	const quint64 grown10 = window.stats().presented - before10;
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 10")) && d3d10->isChecked() &&
		      window.settings().renderer == Renderer::D3D10 && RendererField(window) == QStringLiteral("Direct3D 10"),
	      "Direct3D 10: the message \"Renderer: Direct3D 10\", the tick, the setting and the Renderer field");
	Check(PreviewRenderer(window) == QStringLiteral("Direct3D 10"), "the preview follows to Direct3D 10");
	Check(grown10 >= 20, QStringLiteral("frames flow on Direct3D 10 (%1 presented in 1 second, at least 20)").arg(grown10));
	Check(NoticesWith(window, 0, QStringLiteral("Direct3D 10 could not be used")) == 0 && FallbackNotices(window) == 0,
	      "no fallback notice was recorded on Direct3D 10");

	// A fallback: back to Direct3D 11, then Direct3D 12 made to fail at its device in both windows.
	messages = Choose(window, d3d11, QStringLiteral("Direct3D 11 again"));
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 11")) && RendererField(window) == QStringLiteral("Direct3D 11") &&
		      PreviewRenderer(window) == QStringLiteral("Direct3D 11"),
	      "Direct3D 11 again: its message, the Renderer field and the preview");
	window.failRendererForCheck(RendererFailPoint::Device);
	// The preview's builds before the choice: its half of the check below needs a build of its own after the choice, not the
	// state of before.
	PreviewWindow *open_preview = window.previewWindow();
	const uint64_t preview_builds = open_preview ? open_preview->buildCountForCheck() : 0;
	messages = Choose(window, d3d12, QStringLiteral("Direct3D 12 made to fail"));
	RunFor(1000); // the preview's fallback is taken at its own poll
	const bool same_preview = open_preview && window.previewWindow() == open_preview;
	const uint64_t preview_builds_after = same_preview ? open_preview->buildCountForCheck() : 0;
	Line(QStringLiteral("the preview's output builds: %1 before the choice, %2 after it").arg(preview_builds).arg(preview_builds_after));
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 11")) && d3d12->isChecked() &&
		      window.settings().renderer == Renderer::D3D12 && RendererField(window) == QStringLiteral("Direct3D 11") &&
		      same_preview && preview_builds_after > preview_builds && PreviewRenderer(window) == QStringLiteral("Direct3D 11"),
	      "a fallback: the message names Direct3D 11, the tick and the setting stay Direct3D 12, the field and the preview (built "
	      "again after the choice) read Direct3D 11");
	const QString expected_notice =
		QString::fromStdString(RendererFallbackNoticeText(Renderer::D3D12, "Direct3D 12 was made to fail by a check (0x80004005)"));
	Check(FallbackNotices(window) == 1 && window.noticesForCheck().contains(expected_notice),
	      "the fallback notice was recorded once for both windows, with its reason");

	// Chosen again without the failure: Direct3D 12 again (the ticked entry, the renderer in use differs).
	window.failRendererForCheck(RendererFailPoint::None);
	messages = Choose(window, d3d12, QStringLiteral("Direct3D 12 chosen again"));
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 12")) && RendererField(window) == QStringLiteral("Direct3D 12") &&
		      PreviewRenderer(window) == QStringLiteral("Direct3D 12"),
	      "the ticked Direct3D 12 chosen again after the fallback builds Direct3D 12 in both windows");

	// A second fallback in the same run is not shown again.
	Choose(window, d3d11, QStringLiteral("Direct3D 11 before the second fallback"));
	window.failRendererForCheck(RendererFailPoint::Device);
	messages = Choose(window, d3d12, QStringLiteral("the second fallback"));
	RunFor(1000);
	Check(messages.contains(QStringLiteral("Renderer: Direct3D 11")) && RendererField(window) == QStringLiteral("Direct3D 11") &&
		      FallbackNotices(window) == 1,
	      "a second fallback in the same run (its message names Direct3D 11) records no second notice");

	// Leaves Direct3D 11, no failure, the preview closed.
	window.failRendererForCheck(RendererFailPoint::None);
	Choose(window, d3d11, QStringLiteral("Direct3D 11 at the end"));
	window.setPreviewOpen(false);
	RunFor(300);
	Check(window.settings().renderer == Renderer::D3D11 && RendererField(window) == QStringLiteral("Direct3D 11") &&
		      d3d11->isChecked(),
	      "the section leaves Direct3D 11 ticked and in use");
}

void CheckRendererRestored(Engine &engine, const Settings &settings, const QString &folder)
{
	// A window started with Direct3D 12 or Direct3D 10 (as a saved yavcu.ini gives it) ticks its entry, builds that renderer and
	// shows no notice. A check's window saves nothing, so the file itself is checked by the first-run check's second run.
	const struct {
		Renderer renderer;
		const char *object;
		const char *name;
	} cases[] = {{Renderer::D3D12, "renderer12", "Direct3D 12"}, {Renderer::D3D10, "renderer10", "Direct3D 10"}};
	for (const auto &c : cases) {
		Settings with = settings;
		with.window_geometry.clear();
		with.renderer = c.renderer;
		MainWindow restored(engine, with, QString(), folder, true, true);
		restored.show();
		RunFor(1500);
		const QAction *entry = restored.findChild<QAction *>(QString::fromLatin1(c.object));
		const QAction *d3d11 = restored.findChild<QAction *>(QStringLiteral("renderer11"));
		const QString name = QString::fromLatin1(c.name);
		Line(QStringLiteral("window started with %1: entry ticked %2, Direct3D 11 ticked %3, field %4, notices %5")
			     .arg(name, check::YesNo(entry && entry->isChecked()), check::YesNo(d3d11 && d3d11->isChecked()), RendererField(restored))
			     .arg(restored.noticesForCheck().size()));
		Check(entry && entry->isChecked() && d3d11 && !d3d11->isChecked() && restored.settings().renderer == c.renderer &&
			      RendererField(restored) == name && restored.noticesForCheck().isEmpty(),
		      QStringLiteral("a window started with %1 ticks its entry, builds %1 and shows no notice").arg(name));
		restored.close();
	}
}

} // namespace uicheck
