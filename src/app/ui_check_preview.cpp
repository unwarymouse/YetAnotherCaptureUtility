// SPDX-License-Identifier: GPL-2.0-or-later
#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include "app/check_harness.h"
#include "app/ui_check_sections.h"
#include "core/crop.h"
#include "core/frame_stats.h"
#include "core/settings.h"
#include "ui/main_window.h"
#include "ui/preview_window.h"

using check::Check;
using check::RunFor;

namespace uicheck {

namespace {

QAction *Entry(QObject &root, const char *name)
{
	return root.findChild<QAction *>(QString::fromLatin1(name));
}

// Leaves the preview closed, both windows' limits Off and frame generation Off on every way out of the section, so an early
// return never leaves the later sections with a second output or a limit.
struct PreviewOffGuard {
	MainWindow &window;
	~PreviewOffGuard()
	{
		if (PreviewWindow *preview = window.previewWindow()) {
			if (QAction *off = Entry(*preview, "frameLimit0"))
				off->trigger();
			if (QAction *off = Entry(*preview, "frameGen0"))
				off->trigger();
			window.setPreviewOpen(false);
			RunFor(200); // the closed preview is deleted once its own event has returned
		}
		if (window.settings().frame_rate_limit != 0)
			window.applyFrameRateLimitForCheck(0);
		QAction *gen_off = Entry(window, "frameGen0");
		if (gen_off && window.settings().framegen_mode != yavcu::FrameGenMode::Off)
			gen_off->trigger();
	}
};

// The picture in a captured back buffer: the rows and columns that are not the black around it, measured through its centre,
// and the colours of 8 points along its third row (the first rows may be blended with the black).
struct PictureFigures {
	bool ok = false;
	int top = 0, bottom = 0, left = 0, right = 0; // inclusive
	int colours[8][3] = {};
	double aspect() const { return bottom > top ? (double)(right - left + 1) / (double)(bottom - top + 1) : 0.0; }
};

PictureFigures Measure(const std::vector<uint8_t> &bgra, uint32_t width, uint32_t height)
{
	PictureFigures f;
	if (width < 16 || height < 16 || bgra.size() < (size_t)width * height * 4)
		return f;
	auto lit = [&](int x, int y) {
		const uint8_t *p = bgra.data() + ((size_t)y * width + (size_t)x) * 4;
		return p[0] + p[1] + p[2] > 96;
	};
	const int cx = (int)width / 2, cy = (int)height / 2;
	f.top = 0;
	while (f.top < (int)height && !lit(cx, f.top))
		++f.top;
	f.bottom = (int)height - 1;
	while (f.bottom > f.top && !lit(cx, f.bottom))
		--f.bottom;
	f.left = 0;
	while (f.left < (int)width && !lit(f.left, cy))
		++f.left;
	f.right = (int)width - 1;
	while (f.right > f.left && !lit(f.right, cy))
		--f.right;
	if (f.top >= (int)height || f.left >= (int)width || f.bottom - f.top < 8 || f.right - f.left < 16)
		return f;
	const int row = f.top + 2;
	for (int i = 0; i < 8; ++i) {
		const int x = f.left + (int)((double)(f.right - f.left) * (i + 0.5) / 8.0);
		const uint8_t *p = bgra.data() + ((size_t)row * width + (size_t)x) * 4;
		for (int c = 0; c < 3; ++c)
			f.colours[i][c] = p[c];
	}
	f.ok = true;
	return f;
}

// The largest difference of one channel between the two pictures' top rows.
int TopRowDifference(const PictureFigures &a, const PictureFigures &b)
{
	int most = 0;
	for (int i = 0; i < 8; ++i)
		for (int c = 0; c < 3; ++c)
			most = std::max(most, std::abs(a.colours[i][c] - b.colours[i][c]));
	return most;
}

PictureFigures CaptureMain(MainWindow &window)
{
	std::vector<uint8_t> bgra;
	uint32_t width = 0, height = 0;
	return window.captureFrameForCheck(&bgra, &width, &height, 1000) ? Measure(bgra, width, height) : PictureFigures{};
}

PictureFigures CapturePreview(PreviewWindow &preview, uint32_t *width = nullptr, uint32_t *height = nullptr)
{
	std::vector<uint8_t> bgra;
	uint32_t w = 0, h = 0;
	const bool taken = preview.captureFrameForCheck(&bgra, &w, &h, 1000);
	if (width)
		*width = w;
	if (height)
		*height = h;
	return taken ? Measure(bgra, w, h) : PictureFigures{};
}

QString Figures(const PictureFigures &f)
{
	return f.ok ? QStringLiteral("%1x%2").arg(f.right - f.left + 1).arg(f.bottom - f.top + 1) : QStringLiteral("not taken");
}

bool AspectNear(const PictureFigures &f, double aspect)
{
	return f.ok && std::abs(f.aspect() - aspect) <= aspect * 0.03;
}

} // namespace

void CheckPreviewWindow(MainWindow &window)
{
	PreviewOffGuard leave_closed{window};

	// 1. The entry: after Advanced Status Bar, with an access key no other View entry has.
	QAction *entry = Entry(window, "previewWindow");
	QMenu *view = nullptr;
	for (QAction *a : window.menuBar()->actions())
		if (a->text().remove(QLatin1Char('&')) == QStringLiteral("View"))
			view = a->menu();
	const QStringList view_texts = view ? EntryTexts(*view) : QStringList();
	const int advanced_at = view_texts.indexOf(QStringLiteral("&Advanced Status Bar"));
	const int entry_at = view_texts.indexOf(QStringLiteral("Pre&view Window"));
	QStringList same_key;
	for (const QString &text : view_texts)
		if (AccessKey(text) == QStringLiteral("v"))
			same_key << QString(text).remove(QLatin1Char('&'));
	Check(entry && entry->text() == QStringLiteral("Pre&view Window") && advanced_at >= 0 && entry_at == advanced_at + 1 &&
		      same_key.size() == 1 && entry->isCheckable() && !entry->isChecked() && !window.previewWindow(),
	      QStringLiteral("View > Preview Window (previewWindow) follows Advanced Status Bar, a tick entry with the access key V that "
			     "no other View entry has (entries with V: %1), unticked, and no preview exists")
		      .arg(same_key.join(QStringLiteral(", "))));
	if (!entry)
		return;

	// 2. Opening. Before it, the main window gets values that are not the defaults (Scaling Nearest, VSync off), so 3 can see
	// that the first open copied them; they are put back after 3.
	QAction *main_vsync = Entry(window, "vsync");
	QAction *main_nearest = nullptr, *main_bilinear = nullptr;
	for (int i = 0; i < yavcu::kScalingFilterCount; ++i) {
		if (yavcu::FilterAt(i) == yavcu::ScalingFilter::Nearest)
			main_nearest = window.findChild<QAction *>(QStringLiteral("scaling%1").arg(i));
		if (yavcu::FilterAt(i) == yavcu::ScalingFilter::Bilinear)
			main_bilinear = window.findChild<QAction *>(QStringLiteral("scaling%1").arg(i));
	}
	const bool main_changed = main_vsync && main_vsync->isChecked() && main_nearest && main_bilinear &&
				  window.settings().scaling == yavcu::ScalingFilter::Bilinear;
	if (main_changed) {
		main_nearest->trigger();
		main_vsync->trigger();
		RunFor(200);
	}
	int from = window.messagesForCheck().size();
	entry->trigger();
	RunFor(500);
	PreviewWindow *preview = window.previewWindow();
	QStringList titles;
	if (preview)
		for (QAction *a : preview->menuBar()->actions())
			titles << a->text();
	Check(preview && preview->isVisible() &&
		      preview->windowTitle() == QStringLiteral("Preview - Yet Another Video Capture Utility") &&
		      titles == QStringList({QStringLiteral("Vi&deo"), QStringLiteral("&View")}) &&
		      window.messagesForCheck().mid(from).contains(QStringLiteral("Preview window open")) && entry->isChecked(),
	      QStringLiteral("triggering it opens the preview: visible, titled \"Preview - Yet Another Video Capture Utility\", menus "
			     "%1 (access keys D and V), the message \"Preview window open\", the entry ticked")
		      .arg(titles.join(QStringLiteral(" | "))));
	if (!preview) {
		// The main window's own values back (bug sweep 5's D13), as 3 puts them back: the sections after this one expect
		// Bilinear and VSync on.
		if (main_changed) {
			main_bilinear->trigger();
			main_vsync->trigger();
			RunFor(200);
		}
		return;
	}

	// 3. The first open copied the main window's video settings, the values set before it included.
	{
		const yavcu::Settings &s = window.settings();
		const bool copied = main_changed && s.scaling == yavcu::ScalingFilter::Nearest && !s.vsync &&
				    s.preview.scaling == yavcu::ScalingFilter::Nearest && !s.preview.vsync && s.preview.initialized &&
				    yavcu::PreviewView(s) == s;
		if (main_changed) {
			main_bilinear->trigger();
			main_vsync->trigger();
			RunFor(200);
		}
		const bool restored = window.settings().scaling == yavcu::ScalingFilter::Bilinear && window.settings().vsync &&
				      window.settings().preview.scaling == yavcu::ScalingFilter::Nearest;
		Check(copied && restored,
		      "the first open copied the main window's video settings: with the main window at Scaling Nearest and VSync off, the "
		      "preview has them too (initialized, every video field equal); the main window's put back to Bilinear and VSync on "
		      "leave the preview's as they are");
	}

	// 4. Its menus.
	QMenu *video_menu = preview->findChild<QMenu *>(QStringLiteral("videoMenu"));
	QMenu *view_menu = preview->findChild<QMenu *>(QStringLiteral("viewMenu"));
	const QStringList video_texts = video_menu ? EntryTexts(*video_menu) : QStringList();
	const QStringList preview_view_texts = view_menu ? EntryTexts(*view_menu) : QStringList();
	QStringList keys;
	const bool video_keys = UniqueKeys(video_texts, &keys);
	const bool view_keys = UniqueKeys(preview_view_texts, &keys);
	Check(video_texts == QStringList({QStringLiteral("Frame &Generation"), QStringLiteral("Frame Rate &Limit"), QStringLiteral("&VSync"),
					  QStringLiteral("&Scaling"), QStringLiteral("Copy Settings from &Main Window")}) &&
		      video_keys && preview_view_texts == QStringList({QStringLiteral("&Fullscreen"), QStringLiteral("&Close Preview")}) &&
		      view_keys,
	      QStringLiteral("the preview's Video menu holds Frame Generation, Frame Rate Limit, VSync, Scaling, Copy Settings from Main "
			     "Window and its View menu Fullscreen, Close Preview, each with its own access key (%1)")
		      .arg(keys.join(QStringLiteral(", "))));

	// 5. Frames in both windows.
	{
		const yavcu::StatsSnapshot p0 = preview->stats(), m0 = window.stats();
		RunFor(2000);
		const yavcu::StatsSnapshot p1 = preview->stats(), m1 = window.stats();
		const uint64_t preview_presented = p1.presented - p0.presented;
		const uint64_t main_presented = m1.presented - m0.presented;
		const uint64_t main_dropped = m1.dropped - m0.dropped;
		Check(preview_presented >= 50 && main_presented >= 50 && main_dropped <= 1,
		      QStringLiteral("frames flow in both windows for 2 s: the preview presented %1 (at least 50), the main window %2 (at "
				     "least 50) with %3 dropped (at most 1)")
			      .arg(preview_presented)
			      .arg(main_presented)
			      .arg(main_dropped));
	}

	// 6. Independence of the limit.
	QAction *p_limit10 = Entry(*preview, "frameLimit10");
	QAction *p_limit20 = Entry(*preview, "frameLimit20");
	QAction *p_limit24 = Entry(*preview, "frameLimit24");
	QAction *p_limit0 = Entry(*preview, "frameLimit0");
	QAction *p_gen2 = Entry(*preview, "frameGen2");
	QAction *p_gen0 = Entry(*preview, "frameGen0");
	QAction *m_limit15 = Entry(window, "frameLimit15");
	QAction *m_limit0 = Entry(window, "frameLimit0");
	QAction *m_gen0 = Entry(window, "frameGen0");
	if (!p_limit10 || !p_limit20 || !p_limit24 || !p_limit0 || !p_gen2 || !p_gen0 || !m_limit15 || !m_limit0 || !m_gen0) {
		Check(false, "the preview's and the main window's Frame Rate Limit and Frame Generation entries exist");
		return;
	}
	{
		from = window.messagesForCheck().size();
		p_limit10->trigger();
		RunFor(500);
		const yavcu::StatsSnapshot p0 = preview->stats(), m0 = window.stats();
		RunFor(3000);
		const yavcu::StatsSnapshot p1 = preview->stats(), m1 = window.stats();
		const uint64_t preview_presented = p1.presented - p0.presented;
		const uint64_t main_presented = m1.presented - m0.presented;
		const int main_limit = window.settings().frame_rate_limit;
		const bool message = window.messagesForCheck().mid(from).contains(QStringLiteral("Preview: Frame rate limit 10 fps"));
		m_limit15->trigger();
		RunFor(200);
		const int preview_limit = window.settings().preview.frame_rate_limit;
		Check(preview_presented >= 27 && preview_presented <= 33 && main_presented >= 80 && main_limit == 0 && message &&
			      preview_limit == 10,
		      QStringLiteral("the preview's 10 fps limit is its own: in 3 s the preview presented %1 (27 to 33) and the main window "
				     "%2 (at least 80), the main window's limit stayed %3, the message \"Preview: Frame rate limit 10 fps\" "
				     "%4; then the main window's 15 fps left the preview's at %5")
			      .arg(preview_presented)
			      .arg(main_presented)
			      .arg(main_limit)
			      .arg(message ? QStringLiteral("appeared") : QStringLiteral("did not appear"))
			      .arg(preview_limit));
		m_limit0->trigger();
		p_limit0->trigger();
		RunFor(300);
	}

	// 7. The exclusion in the preview.
	{
		from = window.messagesForCheck().size();
		p_gen2->trigger();
		RunFor(300);
		p_limit20->trigger();
		RunFor(1000);
		const QStringList messages = window.messagesForCheck().mid(from);
		Check(window.settings().preview.framegen_mode == yavcu::FrameGenMode::Off && p_gen0->isChecked() &&
			      !preview->frameGenerationActive() &&
			      messages.contains(QStringLiteral("Preview: Frame rate limit 20 fps; frame generation off")) &&
			      window.settings().framegen_mode == yavcu::FrameGenMode::Off && m_gen0->isChecked(),
		      QStringLiteral("in the preview Always x2 then 20 fps turns its frame generation off with the message \"Preview: Frame "
				     "rate limit 20 fps; frame generation off\"; the main window's mode stays Off (messages: %1)")
			      .arg(messages.join(QStringLiteral(" | "))));
		p_limit0->trigger();
		RunFor(300);
	}

	// 8. Crop and Keep Aspect Ratio follow the main window.
	{
		yavcu::Crop top90;
		top90.top = 90;
		window.applyCropForCheck(top90);
		RunFor(300);
		const PictureFigures main_cropped = CaptureMain(window);
		const PictureFigures preview_cropped = CapturePreview(*preview);
		window.applyCropForCheck(yavcu::Crop());
		RunFor(300);
		const PictureFigures main_whole = CaptureMain(window);
		const PictureFigures preview_whole = CapturePreview(*preview);
		QAction *aspect = Entry(window, "keepAspect");
		PictureFigures preview_stretched;
		uint32_t stretched_w = 0, stretched_h = 0;
		if (aspect && aspect->isChecked()) {
			aspect->trigger();
			RunFor(300);
			preview_stretched = CapturePreview(*preview, &stretched_w, &stretched_h);
			aspect->trigger();
			RunFor(200);
		}
		const int cropped_difference = TopRowDifference(main_cropped, preview_cropped);
		const int whole_difference = TopRowDifference(main_whole, preview_whole);
		const bool stretched = preview_stretched.ok && preview_stretched.top == 0 && preview_stretched.left == 0 &&
				       preview_stretched.bottom == (int)stretched_h - 1 && preview_stretched.right == (int)stretched_w - 1;
		Check(main_cropped.ok && preview_cropped.ok && main_whole.ok && preview_whole.ok && cropped_difference <= 3 &&
			      whole_difference <= 3 && AspectNear(main_cropped, 640.0 / 270.0) && AspectNear(preview_cropped, 640.0 / 270.0) &&
			      AspectNear(main_whole, 640.0 / 360.0) && AspectNear(preview_whole, 640.0 / 360.0) && stretched,
		      QStringLiteral("crop and Keep Aspect Ratio follow the main window: with the crop top 90 the pictures are %1 (main) and %2 "
				     "(preview), shaped 640x270, their top rows within %3 levels; without crop %4 and %5, shaped 640x360, "
				     "within %6 levels (at most 3 each); with Keep Aspect Ratio off the preview's picture fills its area: %7")
			      .arg(Figures(main_cropped), Figures(preview_cropped))
			      .arg(cropped_difference)
			      .arg(Figures(main_whole), Figures(preview_whole))
			      .arg(whole_difference)
			      .arg(check::YesNo(stretched)));
	}

	// 8b. A scaling filter that fails in the preview: Bilinear is drawn there, the main window's notice is recorded once (its
	// once-per-run flags are shared), the setting is kept. Lanczos, which the scaling section does not make fail.
	{
		QAction *lanczos = nullptr, *bilinear = nullptr;
		for (int i = 0; i < yavcu::kScalingFilterCount; ++i) {
			if (yavcu::FilterAt(i) == yavcu::ScalingFilter::Lanczos)
				lanczos = preview->findChild<QAction *>(QStringLiteral("scaling%1").arg(i));
			if (yavcu::FilterAt(i) == yavcu::ScalingFilter::Bilinear)
				bilinear = preview->findChild<QAction *>(QStringLiteral("scaling%1").arg(i));
		}
		int notices = -1, notices_again = -1;
		yavcu::StatsSnapshot failed;
		bool kept = false;
		if (lanczos && bilinear) {
			const int before = (int)window.noticesForCheck().size();
			preview->failScalingFilterForCheck((int)yavcu::ScalingFilter::Lanczos);
			lanczos->trigger();
			RunFor(800);
			failed = preview->stats();
			notices = NoticesWith(window, before, QStringLiteral("Lanczos could not be started"));
			kept = window.settings().preview.scaling == yavcu::ScalingFilter::Lanczos &&
			       window.settings().scaling == yavcu::ScalingFilter::Bilinear;
			bilinear->trigger();
			RunFor(300);
			lanczos->trigger();
			RunFor(600);
			notices_again = NoticesWith(window, before, QStringLiteral("Lanczos could not be started"));
			preview->failScalingFilterForCheck(-1);
			bilinear->trigger();
			RunFor(200);
		}
		Check(notices == 1 && notices_again == 1 && failed.scaling_filter == yavcu::ScalingFilter::Bilinear &&
			      (failed.scaling_failed & yavcu::ScalingBit(yavcu::ScalingFilter::Lanczos)) && kept,
		      QStringLiteral("Lanczos made to fail in the preview: it draws with %1, the main window's notice is recorded %2 time(s) "
				     "and %3 after the filter is chosen again (once each), the preview's setting stays Lanczos and the main "
				     "window's Bilinear")
			      .arg(QString::fromLatin1(yavcu::FilterInfo(failed.scaling_filter).name))
			      .arg(notices)
			      .arg(notices_again));
	}

	// 9. Copy Settings from Main Window.
	{
		QAction *nearest = nullptr;
		int main_index = -1;
		for (int i = 0; i < yavcu::kScalingFilterCount; ++i) {
			if (yavcu::FilterAt(i) == yavcu::ScalingFilter::Nearest)
				nearest = preview->findChild<QAction *>(QStringLiteral("scaling%1").arg(i));
			if (yavcu::FilterAt(i) == window.settings().scaling)
				main_index = i;
		}
		QAction *copy = Entry(*preview, "copyFromMain");
		QAction *main_filter = main_index >= 0 ? preview->findChild<QAction *>(QStringLiteral("scaling%1").arg(main_index)) : nullptr;
		bool was_nearest = false;
		if (nearest && copy && main_filter) {
			nearest->trigger();
			RunFor(200);
			was_nearest = window.settings().preview.scaling == yavcu::ScalingFilter::Nearest &&
				      window.settings().scaling != yavcu::ScalingFilter::Nearest;
			from = window.messagesForCheck().size();
			copy->trigger();
			RunFor(200);
		}
		Check(nearest && copy && main_filter && was_nearest && window.settings().preview.scaling == window.settings().scaling &&
			      main_filter->isChecked() && yavcu::PreviewView(window.settings()) == window.settings() &&
			      window.messagesForCheck().mid(from).contains(QStringLiteral("Preview: settings copied from the main window")),
		      "Copy Settings from Main Window after the preview's Scaling was set to Nearest: the preview's settings equal the main "
		      "window's again, its tick follows, and the message \"Preview: settings copied from the main window\" appeared");
	}

	// 10. Closing by the preview's View > Close Preview (its limit set to 24 first, for 11).
	{
		p_limit24->trigger();
		RunFor(200);
		QAction *close = Entry(*preview, "closePreview");
		QPointer<PreviewWindow> closed = preview;
		from = window.messagesForCheck().size();
		if (close)
			close->trigger();
		RunFor(300);
		const bool gone = closed.isNull() && !window.previewWindow();
		preview = nullptr;
		const yavcu::StatsSnapshot m0 = window.stats();
		RunFor(1000);
		const uint64_t main_presented = window.stats().presented - m0.presented;
		Check(close && gone && !entry->isChecked() && !window.settings().preview.open &&
			      window.messagesForCheck().mid(from).contains(QStringLiteral("Preview window closed")) && main_presented >= 25,
		      QStringLiteral("View > Close Preview closes the preview: deleted, the entry unticked, preview.open false, the message "
				     "\"Preview window closed\", and the main window presented %1 frames in the next second (at least 25)")
			      .arg(main_presented));
		if (!gone)
			return;
	}

	// 11. Reopening keeps the preview's own settings; closed again through the main window's entry.
	{
		entry->trigger();
		RunFor(500);
		preview = window.previewWindow();
		QAction *limit24 = preview ? Entry(*preview, "frameLimit24") : nullptr;
		const bool kept = preview && window.settings().preview.initialized && window.settings().preview.frame_rate_limit == 24 &&
				  window.settings().frame_rate_limit == 0 && limit24 && limit24->isChecked();
		if (preview)
			if (QAction *off = Entry(*preview, "frameLimit0"))
				off->trigger();
		entry->trigger();
		RunFor(300);
		Check(kept && !window.previewWindow() && !entry->isChecked() && !window.settings().preview.open,
		      "reopening keeps the preview's own settings (its limit of 24 ticked, nothing copied again), and unticking the entry "
		      "closes it again");
		preview = nullptr;
	}

	// 12. The [preview] settings' round trip.
	{
		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("yavcu.ini"));
		yavcu::Settings loaded;
		const bool saved = dir.isValid() && yavcu::SaveSettings(path, window.settings());
		const bool read = saved && yavcu::LoadSettings(path, &loaded) == yavcu::LoadResult::Loaded;
		Check(read && loaded.preview == window.settings().preview && !window.settings().preview.window_geometry.isEmpty(),
		      "the [preview] settings are kept across a restart (the round trip gives the same values, the geometry included)");
	}
}

} // namespace uicheck
