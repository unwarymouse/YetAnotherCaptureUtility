// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/ui_check_sections.h"
#include <windows.h>
#include <dwmapi.h>
#include <QAccessible>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QProxyStyle>
#include <QPushButton>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QStyleOption>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>
#include "app/check_harness.h"
#include "core/gpu_choice.h"
#include "engine/engine.h"
#include "ui/capture_source_dialog.h"
#include "ui/main_window.h"
#include "ui/theme.h"

using namespace yavcu;
using check::Check;
using check::Line;
using check::RunFor;

namespace uicheck {
namespace {

QString SchemeName(Qt::ColorScheme scheme)
{
	switch (scheme) {
	case Qt::ColorScheme::Dark:
		return QStringLiteral("dark");
	case Qt::ColorScheme::Light:
		return QStringLiteral("light");
	case Qt::ColorScheme::Unknown:
		break;
	}
	return QStringLiteral("unknown");
}

Qt::ColorScheme Scheme()
{
	return QGuiApplication::styleHints()->colorScheme();
}

// WCAG 2 relative luminance and contrast ratio.
double Channel(int value)
{
	const double c = value / 255.0;
	return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double Luminance(const QColor &c)
{
	return 0.2126 * Channel(c.red()) + 0.7152 * Channel(c.green()) + 0.0722 * Channel(c.blue());
}

// A colour with transparency is first laid over its background, as it is drawn.
double Contrast(const QColor &foreground, const QColor &background)
{
	const double a = foreground.alphaF();
	const QColor drawn = QColor::fromRgbF((float)(foreground.redF() * a + background.redF() * (1.0 - a)),
					      (float)(foreground.greenF() * a + background.greenF() * (1.0 - a)),
					      (float)(foreground.blueF() * a + background.blueF() * (1.0 - a)));
	const double l1 = Luminance(drawn);
	const double l2 = Luminance(background);
	return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
}

QString Ratio(double value)
{
	return QString::number(value, 'f', 2);
}

// The palette is the dark one: its window colour is darker than its text colour.
bool IsDarkPalette(const QPalette &p)
{
	return p.color(QPalette::Window).lightness() < p.color(QPalette::WindowText).lightness();
}

QString PaletteText(const QPalette &p)
{
	return QStringLiteral("window %1, window text %2, base %3, text %4, highlight %5")
		.arg(p.color(QPalette::Window).name(), p.color(QPalette::WindowText).name(), p.color(QPalette::Base).name(),
		     p.color(QPalette::Text).name(), p.color(QPalette::Highlight).name());
}

QMenu *ViewMenu(MainWindow &window)
{
	QAction *view = window.menuBar()->actions().value(1);
	return view ? view->menu() : nullptr;
}

// The contrast of the palette's main pairs; the first five (and the menu's highlighted item) must
// reach 4.5 to 1. The rest are printed for information.
void CheckContrast(MainWindow &window, const QString &theme)
{
	const QPalette p = window.palette();
	const QPalette tip = QToolTip::palette();
	QMenu *view = ViewMenu(window);
	const QPalette menu = view ? view->palette() : p;
	const double window_text = Contrast(p.color(QPalette::WindowText), p.color(QPalette::Window));
	const double text = Contrast(p.color(QPalette::Text), p.color(QPalette::Base));
	const double button = Contrast(p.color(QPalette::ButtonText), p.color(QPalette::Button));
	const double highlighted = Contrast(p.color(QPalette::HighlightedText), p.color(QPalette::Highlight));
	const double tooltip = Contrast(tip.color(QPalette::ToolTipText), tip.color(QPalette::ToolTipBase));
	const double menu_highlighted = Contrast(menu.color(QPalette::HighlightedText), menu.color(QPalette::Highlight));
	Line(QStringLiteral("%1 theme palette: %2").arg(theme, PaletteText(p)));
	Line(QStringLiteral("%1 theme contrast: window text on window %2, text on base %3, button text on button %4, "
			    "highlighted text on highlight %5, tooltip text on tooltip base %6, menu highlighted item %7")
		     .arg(theme, Ratio(window_text), Ratio(text), Ratio(button), Ratio(highlighted), Ratio(tooltip),
			  Ratio(menu_highlighted)));
	Line(QStringLiteral("%1 theme, for information: placeholder text on base %2, disabled text on base %3, disabled "
			    "window text on window %4, selection colour (Highlight) on window %5, on base %6")
		     .arg(theme, Ratio(Contrast(p.color(QPalette::PlaceholderText), p.color(QPalette::Base))),
			  Ratio(Contrast(p.color(QPalette::Disabled, QPalette::Text), p.color(QPalette::Disabled, QPalette::Base))),
			  Ratio(Contrast(p.color(QPalette::Disabled, QPalette::WindowText),
					 p.color(QPalette::Disabled, QPalette::Window))),
			  Ratio(Contrast(p.color(QPalette::Highlight), p.color(QPalette::Window))),
			  Ratio(Contrast(p.color(QPalette::Highlight), p.color(QPalette::Base)))));
	Check(window_text >= 4.5 && text >= 4.5 && button >= 4.5 && highlighted >= 4.5 && tooltip >= 4.5 &&
		      menu_highlighted >= 4.5,
	      QStringLiteral("in the %1 theme window text, text, button text, highlighted text (also in the menu) and "
			     "tooltip text reach a contrast of at least 4.5 to 1")
		      .arg(theme));
}

// Puts the window above the others (without activating it) for a reading, and back where it was in
// the Z order afterwards: after the window that was above it, and topmost only if it was topmost
// before (so the program's own always-on-top state is never cleared).
class RaisedForReading {
public:
	explicit RaisedForReading(HWND hwnd) : hwnd_(hwnd)
	{
		above_ = GetWindow(hwnd_, GW_HWNDPREV);
		was_topmost_ = (GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
		if (!was_topmost_)
			SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}
	~RaisedForReading()
	{
		if (was_topmost_)
			return;
		const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
		SetWindowPos(hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0, flags);
		// Directly below the window that was above it; at the top of the normal windows when that one is
		// topmost (placing a window after a topmost one could make it topmost) or gone.
		const bool above_usable = above_ && IsWindow(above_) && !(GetWindowLongPtrW(above_, GWL_EXSTYLE) & WS_EX_TOPMOST);
		SetWindowPos(hwnd_, above_usable ? above_ : HWND_TOP, 0, 0, 0, 0, flags);
	}
	RaisedForReading(const RaisedForReading &) = delete;
	RaisedForReading &operator=(const RaisedForReading &) = delete;

private:
	HWND hwnd_;
	HWND above_ = nullptr;
	bool was_topmost_ = false;
};

// The median brightness (0..255) of a strip across the middle of the window's title bar as the
// screen shows it, or -1 when it could not be read (another always-on-top window covers it, or the
// desktop cannot be read, as when it is locked). For the moment of the reading the window is put
// above the others (without being activated), then back where it was.
double TitleBarBrightness(QWidget &top)
{
	const HWND hwnd = reinterpret_cast<HWND>(top.winId());
	RECT frame = {};
	if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
		return -1.0;
	POINT client = {0, 0};
	if (!ClientToScreen(hwnd, &client))
		return -1.0;
	const int caption_h = client.y - frame.top;
	const int width = frame.right - frame.left;
	if (caption_h < 8 || width < 100)
		return -1.0;
	const int strip_w = width / 5;
	const int x = frame.left + width * 2 / 5;
	const int y = frame.top + caption_h / 2 - 1;
	const int rows = 3;

	const RaisedForReading raised(hwnd);
	RunFor(300); // the compositor draws the window on top
	// Another always-on-top window over the strip: not readable.
	const POINT centre = {x + strip_w / 2, y + 1};
	const HWND at = WindowFromPoint(centre);
	if (!at || GetAncestor(at, GA_ROOT) != hwnd)
		return -1.0;
	double result = -1.0;
	HDC screen = GetDC(nullptr);
	HDC memory = CreateCompatibleDC(screen);
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = strip_w;
	info.bmiHeader.biHeight = -rows; // top-down
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (screen && memory && bitmap && bits) {
		HGDIOBJ old = SelectObject(memory, bitmap);
		if (BitBlt(memory, 0, 0, strip_w, rows, screen, x, y, SRCCOPY)) {
			GdiFlush();
			const uint8_t *p = static_cast<const uint8_t *>(bits);
			std::vector<double> values;
			for (int i = 0; i < strip_w * rows; ++i, p += 4)
				values.push_back(0.0722 * p[0] + 0.7152 * p[1] + 0.2126 * p[2]);
			std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
			result = values[values.size() / 2];
		}
		SelectObject(memory, old);
	}
	if (bitmap)
		DeleteObject(bitmap);
	if (memory)
		DeleteDC(memory);
	if (screen)
		ReleaseDC(nullptr, screen);
	return result;
}

// Whether the window's immersive dark mode attribute is set, as DWM reports it (Windows 10 may not
// report it: "not readable").
QString DarkFrameAttribute(QWidget &top)
{
	BOOL value = FALSE;
	const HRESULT hr = DwmGetWindowAttribute(reinterpret_cast<HWND>(top.winId()), DWMWA_USE_IMMERSIVE_DARK_MODE,
						 &value, sizeof(value));
	if (FAILED(hr))
		return QStringLiteral("not readable (0x%1)").arg((quint32)hr, 8, 16, QLatin1Char('0'));
	return value ? QStringLiteral("set") : QStringLiteral("not set");
}

// The title bar follows the theme: dark below 100 of 255, light above 155.
void CheckTitleBar(QWidget &top, const QString &what, bool dark)
{
	const double brightness = TitleBarBrightness(top);
	if (brightness < 0.0) {
		Line(QStringLiteral("%1 title bar in the %2 theme: title bar not readable (covered by another always-on-top "
				    "window, or the desktop could not be read)")
			     .arg(what, dark ? QStringLiteral("dark") : QStringLiteral("light")));
		Check(false, QStringLiteral("the %1 title bar is readable on screen (title bar not readable)").arg(what));
		return;
	}
	Line(QStringLiteral("%1 title bar in the %2 theme: brightness %3 of 255, immersive dark mode attribute %4")
		     .arg(what, dark ? QStringLiteral("dark") : QStringLiteral("light"), QString::number(brightness, 'f', 1),
			  DarkFrameAttribute(top)));
	Check(brightness >= 0.0 && (dark ? brightness < 100.0 : brightness > 155.0),
	      QStringLiteral("the %1 title bar is %2 in the %2 theme").arg(what, dark ? QStringLiteral("dark") : QStringLiteral("light")));
}

void SaveGrab(MainWindow &window, const QString &path)
{
	QFile::remove(path);
	const bool saved = window.grab().save(path, "PNG");
	Line(QStringLiteral("window grab saved as %1: %2").arg(QDir::toNativeSeparators(path), check::YesNo(saved)));
	Check(saved, QStringLiteral("the window grab was saved as %1").arg(QDir::toNativeSeparators(path)));
}

// Frames still reach the screen: the presented count rises over 500 ms.
bool FramesFlow(MainWindow &window, quint64 *count)
{
	const quint64 before = window.stats().presented;
	RunFor(500);
	*count = window.stats().presented - before;
	return *count > 0;
}

// The palette is the program's own dark or light one in its main roles.
bool IsProgramPalette(const QPalette &p, bool dark)
{
	const QPalette program = ProgramPalette(dark);
	const QPalette::ColorRole roles[] = {QPalette::Window, QPalette::WindowText, QPalette::Base,
					     QPalette::Text,   QPalette::Button,     QPalette::ButtonText,
					     QPalette::Highlight, QPalette::HighlightedText};
	for (QPalette::ColorRole role : roles)
		if (p.color(QPalette::Active, role) != program.color(QPalette::Active, role))
			return false;
	return true;
}

bool IsEitherProgramPalette(const QPalette &p)
{
	return IsProgramPalette(p, true) || IsProgramPalette(p, false);
}

// The accessible description and help text of the View menu's Dark Mode entry, as a screen reader
// gets them.
QString DarkModeAccessibleText(MainWindow &window)
{
	QMenu *view = ViewMenu(window);
	QAccessibleInterface *menu = view ? QAccessible::queryAccessibleInterface(view) : nullptr;
	for (int i = 0; menu && i < menu->childCount(); ++i) {
		QAccessibleInterface *item = menu->child(i);
		if (item && item->text(QAccessible::Name) == QStringLiteral("Dark Mode"))
			return QStringLiteral("description \"%1\", help \"%2\"")
				.arg(item->text(QAccessible::Description), item->text(QAccessible::Help));
	}
	return QStringLiteral("(entry not found)");
}

// The keyboard focus outline as the application's style draws it. The control is drawn into an
// image filled with the window colour, once with State_HasFocus | State_KeyboardFocusChange and
// once without (no real focus is needed); the pixels that differ are the outline, and its colour is
// the most frequent one among them. Its contrast is taken against the window colour and, for a
// control with a filled body, against that body's colour (read from the drawing without focus).
struct Outline {
	QString text;
	double ratio = 0.0; // the lower of the two
};

Outline MeasureOutline(const QString &what, const QWidget &widget, const QSize &size, bool filled,
		       const std::function<void(QPainter *, QStyle::State)> &draw)
{
	const QColor window_colour = widget.palette().color(QPalette::Window);
	const int margin = 4;
	auto render = [&](QStyle::State focus) {
		QImage image(size + QSize(2 * margin, 2 * margin), QImage::Format_ARGB32);
		image.fill(window_colour);
		QPainter painter(&image);
		painter.setFont(widget.font());
		painter.translate(margin, margin);
		draw(&painter, focus);
		painter.end();
		return image;
	};
	const QImage with = render(QStyle::State_HasFocus | QStyle::State_KeyboardFocusChange);
	const QImage without = render(QStyle::State_None);
	QHash<QRgb, int> counts;
	for (int y = 0; y < with.height(); ++y)
		for (int x = 0; x < with.width(); ++x)
			if (with.pixel(x, y) != without.pixel(x, y))
				++counts[with.pixel(x, y)];
	if (counts.isEmpty())
		return {QStringLiteral("%1: no outline drawn").arg(what), 0.0};
	QRgb outline = counts.constBegin().key();
	int pixels = 0;
	for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
		pixels += it.value();
		if (it.value() > counts.value(outline))
			outline = it.key();
	}
	const QColor outline_colour = QColor::fromRgb(outline);
	const double on_window = Contrast(outline_colour, window_colour);
	Outline result;
	result.ratio = on_window;
	result.text = QStringLiteral("%1: outline %2 (%3 changed pixels), on window %4 %5")
			      .arg(what, outline_colour.name())
			      .arg(pixels)
			      .arg(window_colour.name(), Ratio(on_window));
	if (filled) {
		const QColor body = QColor::fromRgb(without.pixel(margin + 5, margin + size.height() / 2));
		const double on_body = Contrast(outline_colour, body);
		result.ratio = std::min(result.ratio, on_body);
		result.text += QStringLiteral(", on its body %1 %2").arg(body.name(), Ratio(on_body));
	}
	return result;
}

// A push button, a check box and a combo box, as the Capture Source dialog has them: their focus
// outline must reach 3 to 1 against the window and the control.
void CheckFocusOutline(const QString &theme)
{
	QStyle *style = QApplication::style();
	QPushButton button(QStringLiteral("OK"));
	QCheckBox box(QStringLiteral("Use a different &audio device"));
	QComboBox combo;
	combo.addItem(QStringLiteral("1920x1080"));
	const QSize button_size(90, 28), box_size(230, 24), combo_size(160, 28);

	const Outline on_button = MeasureOutline(QStringLiteral("push button"), button, button_size, true,
						 [&](QPainter *p, QStyle::State focus) {
							 QStyleOptionButton opt;
							 opt.initFrom(&button);
							 opt.rect = QRect(QPoint(0, 0), button_size);
							 opt.state = QStyle::State_Enabled | QStyle::State_Raised | focus;
							 opt.text = button.text();
							 style->drawControl(QStyle::CE_PushButton, &opt, p, &button);
						 });
	const Outline on_box = MeasureOutline(QStringLiteral("check box"), box, box_size, false,
					      [&](QPainter *p, QStyle::State focus) {
						      QStyleOptionButton opt;
						      opt.initFrom(&box);
						      opt.rect = QRect(QPoint(0, 0), box_size);
						      opt.state = QStyle::State_Enabled | QStyle::State_Off | focus;
						      opt.text = box.text();
						      style->drawControl(QStyle::CE_CheckBox, &opt, p, &box);
					      });
	const Outline on_combo = MeasureOutline(QStringLiteral("combo box"), combo, combo_size, true,
						[&](QPainter *p, QStyle::State focus) {
							QStyleOptionComboBox opt;
							opt.initFrom(&combo);
							opt.rect = QRect(QPoint(0, 0), combo_size);
							opt.state = QStyle::State_Enabled | focus;
							opt.currentText = combo.currentText();
							opt.editable = false;
							opt.frame = true;
							opt.subControls = QStyle::SC_All;
							style->drawComplexControl(QStyle::CC_ComboBox, &opt, p, &combo);
							style->drawControl(QStyle::CE_ComboBoxLabel, &opt, p, &combo);
						});
	Line(QStringLiteral("%1 theme keyboard focus outline as drawn: %2; %3; %4")
		     .arg(theme, on_button.text, on_box.text, on_combo.text));
	Check(on_button.ratio >= 3.0 && on_box.ratio >= 3.0 && on_combo.ratio >= 3.0,
	      QStringLiteral("in the %1 theme the keyboard focus outline of a push button, a check box and a combo box "
			     "reaches 3 to 1 against the window and the control")
		      .arg(theme));
}

// The contrast pairs of the dialog's buttons, check boxes and lists (the combo boxes and their
// popup lists), each in its own palette, in the colours they are drawn with now: those of enabled
// controls must reach 4.5 to 1; disabled ones (exempt, as in WCAG) are printed for information.
void CheckDialogContrast(QWidget &dialog, const QString &what)
{
	double lowest = 1000.0, lowest_disabled = 1000.0;
	QString lowest_pair, lowest_disabled_pair;
	auto take = [&](const QWidget *w, double ratio, const QString &pair) {
		double &low = w->isEnabled() ? lowest : lowest_disabled;
		QString &low_pair = w->isEnabled() ? lowest_pair : lowest_disabled_pair;
		if (ratio < low) {
			low = ratio;
			low_pair = pair;
		}
	};
	int buttons = 0, boxes = 0, lists = 0, disabled = 0;
	for (QPushButton *b : dialog.findChildren<QPushButton *>()) {
		++buttons;
		disabled += b->isEnabled() ? 0 : 1;
		const QPalette p = b->palette();
		take(b, Contrast(p.color(QPalette::ButtonText), p.color(QPalette::Button)),
		     QStringLiteral("button \"%1\" text on button").arg(b->text().remove(QLatin1Char('&'))));
	}
	for (QCheckBox *c : dialog.findChildren<QCheckBox *>()) {
		++boxes;
		disabled += c->isEnabled() ? 0 : 1;
		const QPalette p = c->palette();
		take(c, Contrast(p.color(QPalette::WindowText), p.color(QPalette::Window)), QStringLiteral("check box text on window"));
		take(c, Contrast(p.color(QPalette::Text), p.color(QPalette::Base)), QStringLiteral("check box mark on base"));
	}
	for (QComboBox *c : dialog.findChildren<QComboBox *>()) {
		++lists;
		disabled += c->isEnabled() ? 0 : 1;
		const QPalette p = c->palette();
		take(c, Contrast(p.color(QPalette::ButtonText), p.color(QPalette::Button)),
		     QStringLiteral("list %1 text on button").arg(c->objectName()));
		take(c, Contrast(p.color(QPalette::Text), p.color(QPalette::Base)),
		     QStringLiteral("list %1 text on base").arg(c->objectName()));
		if (QAbstractItemView *view = c->view()) {
			// The popup opens only from an enabled list: its active colours.
			const QPalette v = view->palette();
			take(view, Contrast(v.color(QPalette::Active, QPalette::Text), v.color(QPalette::Active, QPalette::Base)),
			     QStringLiteral("list %1 popup text on base").arg(c->objectName()));
			take(view,
			     Contrast(v.color(QPalette::Active, QPalette::HighlightedText), v.color(QPalette::Active, QPalette::Highlight)),
			     QStringLiteral("list %1 popup selected text on highlight").arg(c->objectName()));
		}
	}
	Line(QStringLiteral("%1: %2 buttons, %3 check boxes, %4 lists (%5 of them disabled now); lowest contrast of the "
			    "enabled ones %6 (%7); for information, of the disabled ones %8 (%9)")
		     .arg(what)
		     .arg(buttons)
		     .arg(boxes)
		     .arg(lists)
		     .arg(disabled)
		     .arg(Ratio(lowest), lowest_pair,
			  disabled ? Ratio(lowest_disabled) : QStringLiteral("-"),
			  disabled ? lowest_disabled_pair : QStringLiteral("none")));
	Check(buttons > 0 && lists > 0 && lowest >= 4.5,
	      QStringLiteral("%1: the text of every button, check box and list (also its popup) reaches 4.5 to 1").arg(what));
}

// The message page in the current theme: a restart that delivers no frame shows "No picture from
// ...", whose text must reach 4.5 to 1 on the window colour; then the picture comes back.
void CheckMessagePage(Engine &engine, MainWindow &window, const QString &theme)
{
	auto *message = window.findChild<QLabel *>(QStringLiteral("captureMessage"));
	auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
	if (!message || !stack) {
		Check(false, "the capture message and the picture stack exist");
		return;
	}
	window.restartCaptureForCheck();
	RunFor(100);
	engine.clearCapture(); // the new capture is gone: no frame can come
	RunFor(3500);
	const bool shown = stack->currentWidget() == message;
	const QColor text = message->palette().color(message->foregroundRole());
	const QColor background = window.palette().color(QPalette::Window);
	const double ratio = Contrast(text, background);
	window.restartCaptureForCheck();
	RunFor(1500);
	const bool back = stack->currentWidget() == window.findChild<QWidget *>(QStringLiteral("capturePicture"));
	Line(QStringLiteral("message page in the %1 theme: shown %2, text %3 on %4, contrast %5; picture back afterwards %6")
		     .arg(theme, check::YesNo(shown), text.name(), background.name(), Ratio(ratio), check::YesNo(back)));
	Check(shown && ratio >= 4.5,
	      QStringLiteral("in the %1 theme the message page's text reaches 4.5 to 1 on its background").arg(theme));
	Check(back, QStringLiteral("after the message page in the %1 theme the picture comes back").arg(theme));
}

} // namespace

// The six status bar fields, left to right, found by their accessible descriptions (missing ones are
// null).
QList<QLabel *> StatusFields(MainWindow &window, const std::string &adapter_name)
{
	const QString renderer_description = QString::fromStdString(GpuFieldDescription(adapter_name));
	const QStringList descriptions = {QStringLiteral("Capture source and format"), QStringLiteral("Output rate"),
					  QStringLiteral("Frame generation"),          QStringLiteral("Renderer"),
					  QStringLiteral("Delay from capture pickup to screen"), QStringLiteral("Dropped frames")};
	const QList<QLabel *> labels = window.statusBar()->findChildren<QLabel *>();
	QList<QLabel *> fields;
	for (const QString &description : descriptions) {
		QLabel *found = nullptr;
		for (QLabel *label : labels)
			// The Renderer field's description names the GPU in use (plan 23: "Renderer, on the GPU <name>").
			if (label->accessibleDescription() == description ||
			    (description == QStringLiteral("Renderer") && label->accessibleDescription() == renderer_description))
				found = label;
		fields << found;
	}
	return fields;
}

void CheckTheme(MainWindow &window, Engine &engine, const QString &report_path)
{
	// The program sets its palettes through a proxy of Fusion (ui/theme.cpp).
	QStyle *style = QApplication::style();
	const auto *proxy = qobject_cast<QProxyStyle *>(style);
	const QString style_name = proxy && proxy->baseStyle() ? proxy->baseStyle()->name() : style->name();
	Line(QStringLiteral("styles offered: %1; application style: %2%3")
		     .arg(QStyleFactory::keys().join(QStringLiteral(", ")), style_name,
			  proxy ? QStringLiteral(" (through a proxy style)") : QString()));
	Check(style_name.compare(QStringLiteral("fusion"), Qt::CaseInsensitive) == 0, "the application style is Fusion");
	// Fusion skips disabled menu entries on the arrow keys; the program's style lets them be reached, so
	// a screen reader reads them ("No sound output device", View > Dark Mode under high contrast).
	const int disabled_reachable = style->styleHint(QStyle::SH_Menu_AllowActiveAndDisabled);
	Line(QStringLiteral("style hint SH_Menu_AllowActiveAndDisabled: %1").arg(disabled_reachable));
	Check(disabled_reachable == 1, "disabled menu entries can be reached with the arrow keys");

	QAction *dark = window.findChild<QAction *>(QStringLiteral("darkMode"));
	QMenu *view = ViewMenu(window);
	// Under real Windows high contrast the system decides the colours: the absolute assertions below
	// cannot hold, and CheckHighContrast proves both behaviours through the override.
	if (HighContrastOn()) {
		Line(QStringLiteral("Windows high contrast is on: the theme section's absolute assertions (the dark palette at "
				    "the start, the 4.5 to 1 pairs, the focus outline, the title bar brightness) are skipped, "
				    "because the system decides the colours"));
		return;
	}

	// At the start, with the default settings: dark.
	Line(QStringLiteral("at the start: colour scheme %1, window palette dark %2")
		     .arg(SchemeName(Scheme()), check::YesNo(IsDarkPalette(window.palette()))));
	Check(Scheme() == Qt::ColorScheme::Dark && IsDarkPalette(window.palette()),
	      "at the start the colour scheme is dark and the window's background is darker than its text");
	const QKeySequence shortcut(Qt::CTRL | Qt::SHIFT | Qt::Key_D);
	Check(dark && view && view->actions().contains(dark) && dark->isCheckable() && dark->isChecked() &&
		      dark->shortcut() == shortcut && window.actions().contains(dark),
	      "View > Dark Mode exists, is ticked, has the shortcut Ctrl+Shift+D and works also in fullscreen");
	if (!dark || !view)
		return;
	// Its mnemonic is not used by another View entry, and its shortcut by no other entry of the window.
	auto mnemonic = [](const QAction *a) {
		const QString text = a->text();
		const qsizetype at = text.indexOf(QLatin1Char('&'));
		return at >= 0 && at + 1 < text.size() ? text.at(at + 1).toUpper() : QChar();
	};
	const QChar letter = mnemonic(dark);
	bool letter_free = !letter.isNull();
	for (const QAction *a : view->actions())
		if (a != dark && !a->isSeparator() && mnemonic(a) == letter)
			letter_free = false;
	bool shortcut_free = true;
	for (const QAction *a : window.actions())
		if (a != dark && a->shortcuts().contains(shortcut))
			shortcut_free = false;
	Line(QStringLiteral("View > Dark Mode: text \"%1\", mnemonic %2, shortcut %3")
		     .arg(dark->text(), QString(letter), dark->shortcut().toString()));
	Check(letter_free && shortcut_free,
	      "View > Dark Mode's mnemonic letter is its own in the View menu, and no other entry has Ctrl+Shift+D");

	CheckContrast(window, QStringLiteral("dark"));
	CheckFocusOutline(QStringLiteral("dark"));
	CheckMessagePage(engine, window, QStringLiteral("dark"));
	CheckTitleBar(window, QStringLiteral("main window"), true);
	SaveGrab(window, report_path + QStringLiteral(".dark.png"));

	QWidget *picture = window.findChild<QWidget *>(QStringLiteral("capturePicture"));
	auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("pictureStack"));
	if (!picture || !stack) {
		Check(false, "the picture widget exists");
		return;
	}
	const WId picture_id = picture->winId();
	Line(QStringLiteral("current page before the switch: %1").arg(stack->currentWidget()->objectName()));

	// Every switch below goes through here: the keyboard focus must stay on the same widget.
	QStringList focus_steps;
	bool focus_kept = true;
	auto toggle = [&] {
		QWidget *before = window.focusWidget();
		dark->trigger();
		RunFor(300);
		const bool same = window.focusWidget() == before;
		focus_kept = focus_kept && same;
		focus_steps << QStringLiteral("%1%2").arg(FocusName(window), same ? QString() : QStringLiteral(" (moved)"));
	};

	// To light.
	window.clearMessagesForCheck();
	toggle();
	quint64 flowed = 0;
	bool flowing = FramesFlow(window, &flowed);
	Line(QStringLiteral("after View > Dark Mode: colour scheme %1, entry ticked %2, setting dark_mode %3, status bar "
			    "\"%4\", messages: %5; picture window handle unchanged %6, %7 frames presented in 500 ms")
		     .arg(SchemeName(Scheme()), check::YesNo(dark->isChecked()), check::YesNo(window.settings().dark_mode),
			  window.statusBar()->currentMessage(), window.messagesForCheck().join(QStringLiteral(" | ")),
			  check::YesNo(picture->winId() == picture_id))
		     .arg(flowed));
	Check(Scheme() == Qt::ColorScheme::Light && !IsDarkPalette(window.palette()) && !dark->isChecked() &&
		      !window.settings().dark_mode,
	      "View > Dark Mode switches to the light theme: the scheme is light, the entry unticked, the setting off");
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Dark mode off")}) &&
		      window.statusBar()->currentMessage() == QStringLiteral("Dark mode off"),
	      "switching to light shows the message \"Dark mode off\" on the status bar");
	Check(picture->winId() == picture_id && flowing,
	      "after switching to light the picture keeps its window handle and frames still flow");
	check::CheckPictureSize(window, QStringLiteral("after switching to light: "));
	CheckContrast(window, QStringLiteral("light"));
	CheckFocusOutline(QStringLiteral("light"));
	CheckMessagePage(engine, window, QStringLiteral("light"));
	CheckTitleBar(window, QStringLiteral("main window"), false);
	SaveGrab(window, report_path + QStringLiteral(".light.png"));

	// Back to dark.
	window.clearMessagesForCheck();
	toggle();
	flowing = FramesFlow(window, &flowed);
	Line(QStringLiteral("after View > Dark Mode again: colour scheme %1, entry ticked %2, setting dark_mode %3, "
			    "messages: %4; picture window handle unchanged %5, %6 frames presented in 500 ms")
		     .arg(SchemeName(Scheme()), check::YesNo(dark->isChecked()), check::YesNo(window.settings().dark_mode),
			  window.messagesForCheck().join(QStringLiteral(" | ")), check::YesNo(picture->winId() == picture_id))
		     .arg(flowed));
	Check(Scheme() == Qt::ColorScheme::Dark && IsDarkPalette(window.palette()) && dark->isChecked() &&
		      window.settings().dark_mode && window.messagesForCheck() == QStringList({QStringLiteral("Dark mode on")}),
	      "View > Dark Mode again switches back to dark and shows the message \"Dark mode on\"");
	Check(picture->winId() == picture_id && flowing,
	      "after switching back to dark the picture keeps its window handle and frames still flow");
	CheckTitleBar(window, QStringLiteral("main window"), true);

	// The Capture Source dialog follows the theme, also while it is open.
	{
		CaptureSourceDialog dialog(engine, Settings{}, &window);
		dialog.setAttribute(Qt::WA_ShowWithoutActivating);
		dialog.show();
		RunFor(300);
		const bool dialog_dark = IsDarkPalette(dialog.palette()) &&
					 dialog.palette().color(QPalette::Window) == window.palette().color(QPalette::Window);
		Line(QStringLiteral("Capture Source dialog in the dark theme: %1").arg(PaletteText(dialog.palette())));
		Check(dialog_dark, "the Capture Source dialog opens with the dark palette of the window");
		CheckDialogContrast(dialog, QStringLiteral("Capture Source dialog in the dark theme"));
		CheckTitleBar(dialog, QStringLiteral("Capture Source dialog"), true);
		toggle();
		const bool dialog_light = !IsDarkPalette(dialog.palette()) &&
					  dialog.palette().color(QPalette::Window) == window.palette().color(QPalette::Window);
		Line(QStringLiteral("Capture Source dialog after switching to light while it is open: %1")
			     .arg(PaletteText(dialog.palette())));
		Check(dialog_light, "the open Capture Source dialog follows a switch to the light theme");
		CheckTitleBar(dialog, QStringLiteral("Capture Source dialog"), false);
		toggle();
		Check(IsDarkPalette(dialog.palette()), "the open Capture Source dialog follows the switch back to dark");
		dialog.close();
	}

	// The Capture Source dialog created while the theme is light.
	toggle();
	{
		CaptureSourceDialog dialog(engine, Settings{}, &window);
		dialog.setAttribute(Qt::WA_ShowWithoutActivating);
		dialog.show();
		RunFor(300);
		const bool dialog_light = !IsDarkPalette(dialog.palette()) &&
					  IsProgramPalette(dialog.palette(), false) &&
					  dialog.palette().color(QPalette::Window) == window.palette().color(QPalette::Window);
		Line(QStringLiteral("Capture Source dialog created in the light theme: %1").arg(PaletteText(dialog.palette())));
		Check(dialog_light, "the Capture Source dialog created in the light theme opens with the light palette");
		CheckDialogContrast(dialog, QStringLiteral("Capture Source dialog in the light theme"));
		CheckTitleBar(dialog, QStringLiteral("Capture Source dialog created in the light theme"), false);
		dialog.close();
	}
	toggle();

	// A switch in fullscreen: the picture keeps its window handle, and the back buffer its size.
	QAction *fullscreen = window.findChild<QAction *>(QStringLiteral("fullscreen"));
	if (!fullscreen) {
		Check(false, "View > Fullscreen exists");
		return;
	}
	fullscreen->trigger();
	RunFor(500);
	const bool was_fullscreen = window.isFullScreen();
	toggle();
	const bool light_in_fullscreen = Scheme() == Qt::ColorScheme::Light;
	flowing = FramesFlow(window, &flowed);
	Line(QStringLiteral("switch in fullscreen: fullscreen %1, colour scheme %2, picture window handle unchanged %3, "
			    "%4 frames presented in 500 ms")
		     .arg(check::YesNo(was_fullscreen), SchemeName(Scheme()), check::YesNo(picture->winId() == picture_id))
		     .arg(flowed));
	check::CheckPictureSize(window, QStringLiteral("after a theme switch in fullscreen: "));
	toggle();
	fullscreen->trigger();
	RunFor(500);
	check::CheckPictureSize(window, QStringLiteral("after switching back and leaving fullscreen: "));
	Check(was_fullscreen && light_in_fullscreen && picture->winId() == picture_id && flowing &&
		      !window.isFullScreen() && Scheme() == Qt::ColorScheme::Dark,
	      "a theme switch in fullscreen keeps the picture's window handle and frames flowing");
	Line(QStringLiteral("picture window handle the same through every theme switch: %1")
		     .arg(check::YesNo(picture->winId() == picture_id)));
	Line(QStringLiteral("keyboard focus after each theme switch: %1").arg(focus_steps.join(QStringLiteral(", "))));
	Check(focus_kept, "the keyboard focus stays on the same widget through every theme switch");
}

void CheckStatusMessage(MainWindow &window, const Engine &engine, const QString &report_path)
{
	QStatusBar *bar = window.statusBar();
	QAction *down = window.findChild<QAction *>(QStringLiteral("volumeDown"));
	QAction *up = window.findChild<QAction *>(QStringLiteral("volumeUp"));
	const QList<QLabel *> fields = StatusFields(window, engine.adapterName());
	if (!down || !up || fields.contains(nullptr)) {
		Check(false, "Volume Down, Volume Up and the six status bar fields exist");
		return;
	}
	QLabel *capture = fields[0];
	Line(QStringLiteral("before the message: status bar visible %1, fullscreen %2, muted %3, capture field visible %4, "
			    "current message \"%5\"")
		     .arg(check::YesNo(bar->isVisible()), check::YesNo(window.isFullScreen()),
			  check::YesNo(window.settings().muted), check::YesNo(capture->isVisible()), bar->currentMessage()));

	// A 3 second message: Volume Down while muted.
	window.clearMessagesForCheck();
	down->trigger();
	RunFor(200); // the status bar lays itself out again
	const QString expected = QStringLiteral("Volume %1 %, muted").arg(window.settings().volume_percent);
	const QString shown = bar->currentMessage();
	const int text_w = QFontMetrics(bar->font()).horizontalAdvance(shown);
	// The room the brief names: the bar's width minus the five permanent fields.
	int permanent_w = 0;
	for (int i = 1; i < fields.size(); ++i)
		permanent_w += fields[i]->isVisible() ? fields[i]->width() : 0;
	const int room = bar->width() - permanent_w;
	// The room the message is drawn in: from 6 pixels in to 2 pixels before the first field still
	// shown (QStatusBar draws it there).
	int first_field_x = bar->width() - 12;
	for (QLabel *field : fields)
		if (field->isVisible())
			first_field_x = std::min(first_field_x, field->x());
	const int drawn_room = first_field_x - 2 - 6;
	Line(QStringLiteral("message shown: \"%1\" (expected \"%2\"); its width in the status bar's font %3 px; status bar "
			    "%4 px minus the five permanent fields %5 px = %6 px; room left of the first field shown %7 px; "
			    "capture field visible %8")
		     .arg(shown, expected)
		     .arg(text_w)
		     .arg(bar->width())
		     .arg(permanent_w)
		     .arg(room)
		     .arg(drawn_room)
		     .arg(check::YesNo(capture->isVisible())));
	Check(shown == expected, "the status bar's current message is the full text of the volume message");
	Check(text_w <= room && text_w <= drawn_room && !capture->isVisible(),
	      "the message fits the room the five permanent fields leave, and the capture field gives way to it");

	// statusTexts() still returns all six fields, the hidden capture field too.
	const QStringList texts = window.statusTexts();
	Line(QStringLiteral("while the message shows: status fields \"%1\"").arg(texts.join(QStringLiteral(" | "))));
	Check(texts.size() == 6 && !texts.contains(QString()) && texts[0] == capture->text(),
	      "while the message shows, statusTexts() returns six non-empty texts, the capture field first");
	SaveGrab(window, report_path + QStringLiteral(".message.png"));

	// After the 3 seconds the capture field is back.
	RunFor(3300);
	Line(QStringLiteral("after the message timed out: current message \"%1\", capture field visible %2")
		     .arg(bar->currentMessage(), check::YesNo(capture->isVisible())));
	Check(bar->currentMessage().isEmpty() && capture->isVisible(), "after the message has timed out the capture field is visible again");
	up->trigger(); // the volume as before
}

void CheckHighContrast(MainWindow &window)
{
	QAction *dark = window.findChild<QAction *>(QStringLiteral("darkMode"));
	QWidget *picture = window.findChild<QWidget *>(QStringLiteral("capturePicture"));
	QMenu *view = ViewMenu(window);
	if (!dark || !picture || !view) {
		Check(false, "View > Dark Mode, the View menu and the picture widget exist");
		return;
	}
	const QString why = QStringLiteral("Windows high contrast is on; it decides the colours.");
	const WId picture_id = picture->winId();
	const HWND hwnd = reinterpret_cast<HWND>(window.winId());
	// Windows sends this to every top-level window when high contrast changes; here only to the
	// check's window, after the override changed what HighContrastOn() reports.
	auto settings_changed = [hwnd] {
		SendMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, 0);
		RunFor(500);
	};
	const bool setting_before = window.settings().dark_mode;
	const bool ticked_before = dark->isChecked();
	Line(QStringLiteral("before: Windows reports high contrast %1; View > Dark Mode enabled %2, ticked %3; setting "
			    "dark_mode %4; window palette the program's dark one %5")
		     .arg(check::YesNo(HighContrastOn()), check::YesNo(dark->isEnabled()), check::YesNo(ticked_before),
			  check::YesNo(setting_before), check::YesNo(IsProgramPalette(window.palette(), true))));

	QWidget *focus_before = window.focusWidget();

	// High contrast on.
	window.clearMessagesForCheck();
	SetHighContrastForCheck(true);
	settings_changed();
	const bool focus_kept_on = window.focusWidget() == focus_before;
	// The disabled entry can be reached with the arrow keys, so a screen reader reads it.
	const int reachable = QApplication::style()->styleHint(QStyle::SH_Menu_AllowActiveAndDisabled, nullptr, view);
	Line(QStringLiteral("with high contrast reported on: keyboard focus %1 (unchanged %2); disabled View menu entries "
			    "reachable with the arrow keys: %3")
		     .arg(FocusName(window), check::YesNo(focus_kept_on), check::YesNo(reachable == 1)));
	Check(focus_kept_on && reachable == 1,
	      "with Windows high contrast on, the keyboard focus stays where it was and the disabled View > Dark Mode can "
	      "be reached with the arrow keys");
	const QPalette on_palette = window.palette();
	const QPalette on_menu = view->palette();
	quint64 flowed = 0;
	bool flowing = FramesFlow(window, &flowed);
	Line(QStringLiteral("with high contrast reported on: View > Dark Mode enabled %1, ticked %2, tooltip \"%3\", "
			    "accessible %4; setting dark_mode %5; colour scheme %6; window palette %7; menu highlight %8 on "
			    "%9; the program's dark or light palette: window %10, menu %11; messages: %12")
		     .arg(check::YesNo(dark->isEnabled()), check::YesNo(dark->isChecked()), dark->toolTip(),
			  DarkModeAccessibleText(window), check::YesNo(window.settings().dark_mode), SchemeName(Scheme()),
			  PaletteText(on_palette), on_menu.color(QPalette::Highlight).name(), on_menu.color(QPalette::Window).name())
		     .arg(check::YesNo(IsEitherProgramPalette(on_palette)), check::YesNo(IsEitherProgramPalette(on_menu)),
			  window.messagesForCheck().join(QStringLiteral(" | "))));
	Check(!dark->isEnabled() && dark->toolTip() == why && view->actions().contains(dark),
	      "with Windows high contrast on, View > Dark Mode stays in the menu, disabled, and its tooltip says why");
	Check(!IsEitherProgramPalette(on_palette) && !IsEitherProgramPalette(on_menu),
	      "with Windows high contrast on, neither the window nor the menu has the program's dark or light palette");
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Windows high contrast is on")}),
	      "turning Windows high contrast on shows the message \"Windows high contrast is on\"");
	Check(window.settings().dark_mode == setting_before && dark->isChecked() == ticked_before,
	      "with Windows high contrast on, the saved dark_mode setting and the entry's tick are left as they were");
	Check(picture->winId() == picture_id && flowing,
	      "with Windows high contrast on, the picture keeps its window handle and frames still flow");
	check::CheckPictureSize(window, QStringLiteral("with high contrast on: "));

	// Ctrl+Shift+D as the shortcut map delivers it to the action, and a direct trigger: nothing changes.
	window.clearMessagesForCheck();
	const int shortcut_id = 0;
	QShortcutEvent shortcut(dark->shortcut(), shortcut_id);
	QCoreApplication::sendEvent(dark, &shortcut);
	dark->trigger();
	RunFor(300);
	const bool unchanged = window.settings().dark_mode == setting_before && dark->isChecked() == ticked_before &&
			       window.palette() == on_palette && window.messagesForCheck().isEmpty();
	Line(QStringLiteral("Ctrl+Shift+D with high contrast on: setting dark_mode %1, ticked %2, palette unchanged %3, "
			    "messages: %4")
		     .arg(check::YesNo(window.settings().dark_mode), check::YesNo(dark->isChecked()),
			  check::YesNo(window.palette() == on_palette),
			  window.messagesForCheck().isEmpty() ? QStringLiteral("(nothing)") : window.messagesForCheck().join(QStringLiteral(" | "))));
	Check(unchanged, "with Windows high contrast on, Ctrl+Shift+D changes nothing");

	// High contrast off: the program's theme returns as the setting says (dark).
	window.clearMessagesForCheck();
	SetHighContrastForCheck(false);
	settings_changed();
	Line(QStringLiteral("with high contrast reported off: keyboard focus %1 (unchanged %2)")
		     .arg(FocusName(window), check::YesNo(window.focusWidget() == focus_before)));
	Check(window.focusWidget() == focus_before, "with Windows high contrast off again, the keyboard focus stays where it was");
	flowing = FramesFlow(window, &flowed);
	Line(QStringLiteral("with high contrast reported off: View > Dark Mode enabled %1, ticked %2, tooltip \"%3\"; colour "
			    "scheme %4; window palette the program's dark one %5, menu %6; messages: %7")
		     .arg(check::YesNo(dark->isEnabled()), check::YesNo(dark->isChecked()), dark->toolTip(),
			  SchemeName(Scheme()), check::YesNo(IsProgramPalette(window.palette(), setting_before)),
			  check::YesNo(IsProgramPalette(view->palette(), setting_before)),
			  window.messagesForCheck().join(QStringLiteral(" | "))));
	Check(dark->isEnabled() && dark->toolTip() != why, "with Windows high contrast off again, View > Dark Mode is enabled");
	Check(IsProgramPalette(window.palette(), setting_before) && IsProgramPalette(view->palette(), setting_before) &&
		      Scheme() == (setting_before ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light),
	      "with Windows high contrast off again, the program's theme returns as the setting says");
	Check(window.messagesForCheck() == QStringList({QStringLiteral("Windows high contrast is off")}),
	      "turning Windows high contrast off shows the message \"Windows high contrast is off\"");
	CheckTitleBar(window, QStringLiteral("main window"), setting_before);
	Check(picture->winId() == picture_id && flowing,
	      "with Windows high contrast off again, the picture keeps its window handle and frames still flow");
	check::CheckPictureSize(window, QStringLiteral("with high contrast off again: "));
	Line(QStringLiteral("picture window handle the same through both high-contrast switches: %1")
		     .arg(check::YesNo(picture->winId() == picture_id)));
}

} // namespace uicheck
