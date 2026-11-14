// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/theme.h"
#include <windows.h>
#include <dwmapi.h>
#include <QApplication>
#include <QGuiApplication>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QStyleOption>
#include <QWidget>

namespace yavcu {
namespace {

bool g_dark = true; // the theme last asked for
bool g_high_contrast = false; // the last ApplyTheme left the colours to Windows high contrast
std::optional<bool> g_high_contrast_override; // set by a check only

// The program's own palettes. The palette the Windows theme hands Qt follows the system's colours,
// and on this machine it made the highlight the window colour, so focus frames and selections were
// invisible. Text pairs reach at least 4.5 to 1; the highlight stands out from the window and the
// base by at least 4.5 to 1 too. Inactive windows keep the active colours, so a selection stays
// visible in a window without the focus.
QPalette ThemePalette(bool dark)
{
	struct Entry {
		QPalette::ColorRole role;
		QRgb dark_normal, dark_disabled, light_normal, light_disabled;
	};
	const Entry entries[] = {
		{QPalette::Window, 0x1e1e1eu, 0x1e1e1eu, 0xf0f0f0u, 0xf0f0f0u},
		{QPalette::WindowText, 0xffffffu, 0x9a9a9au, 0x000000u, 0x6e6e6eu},
		{QPalette::Base, 0x2d2d2du, 0x262626u, 0xffffffu, 0xf5f5f5u},
		{QPalette::AlternateBase, 0x353535u, 0x2d2d2du, 0xf5f5f5u, 0xf0f0f0u},
		{QPalette::Text, 0xffffffu, 0x9a9a9au, 0x000000u, 0x6e6e6eu},
		{QPalette::PlaceholderText, 0xb0b0b0u, 0x8a8a8au, 0x5f5f5fu, 0x7a7a7au},
		{QPalette::Button, 0x333333u, 0x2a2a2au, 0xe6e6e6u, 0xecececu},
		{QPalette::ButtonText, 0xffffffu, 0x9a9a9au, 0x000000u, 0x6e6e6eu},
		{QPalette::BrightText, 0xff8080u, 0xff8080u, 0xb00000u, 0xb00000u},
		{QPalette::ToolTipBase, 0x3c3c3cu, 0x3c3c3cu, 0xffffe1u, 0xffffe1u},
		{QPalette::ToolTipText, 0xffffffu, 0xffffffu, 0x000000u, 0x000000u},
		// Fusion draws a focused control's outline in Highlight.darker(125), and lightens it to an HSL
		// lightness of 160 when that colour's HSV value is above 160: the light highlight keeps the HSV
		// value at most about 198, so its outline stays dark (#0b57d0 gave a light #468efa, 2.8 to 1).
		{QPalette::Highlight, 0x8ab4f8u, 0x4a4a4au, 0x0a52c6u, 0xc8c8c8u},
		{QPalette::HighlightedText, 0x000000u, 0xd0d0d0u, 0xffffffu, 0x404040u},
		{QPalette::Accent, 0x8ab4f8u, 0x4a4a4au, 0x0a52c6u, 0xc8c8c8u},
		{QPalette::Link, 0x8ab4f8u, 0x8a8a8au, 0x0b57d0u, 0x6e6e6eu},
		{QPalette::LinkVisited, 0xc58af9u, 0x8a8a8au, 0x6b2fb3u, 0x6e6e6eu},
		// Bevels and frame lines (Fusion draws its outlines from these and from the window colour).
		{QPalette::Light, 0x5a5a5au, 0x404040u, 0xffffffu, 0xffffffu},
		{QPalette::Midlight, 0x464646u, 0x363636u, 0xe3e3e3u, 0xe3e3e3u},
		{QPalette::Mid, 0x2a2a2au, 0x262626u, 0xa0a0a0u, 0xb4b4b4u},
		{QPalette::Dark, 0x141414u, 0x141414u, 0x8c8c8cu, 0xa0a0a0u},
		{QPalette::Shadow, 0x000000u, 0x000000u, 0x5a5a5au, 0x7a7a7au},
	};
	QPalette p;
	for (const Entry &e : entries) {
		const QColor normal = QColor::fromRgb(dark ? e.dark_normal : e.light_normal);
		p.setColor(QPalette::Active, e.role, normal);
		p.setColor(QPalette::Inactive, e.role, normal);
		p.setColor(QPalette::Disabled, e.role, QColor::fromRgb(dark ? e.dark_disabled : e.light_disabled));
	}
	return p;
}

// Fusion with the program's palettes. Qt builds the application palette and the per-class palettes
// (menus, menu bar, buttons and the rest, which the Windows theme also supplies) through the style's
// polish(QPalette &), also when the colour scheme changes, so those palettes get these colours. Not
// covered: Qt sets the palette of real tooltips from the Windows theme (QToolTip::setPalette), which
// does not pass through the style; the UI check measures that palette's contrast instead.
// Under Windows high contrast the palettes pass through untouched: they are the system's colours.
// Also, in both themes: the generic focus rectangle is a solid line, and disabled menu entries can be
// reached with the arrow keys.
class ThemeStyle : public QProxyStyle {
public:
	ThemeStyle() : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {}
	// Fusion draws the generic focus rectangle (around a check box's label, for example) as a faint,
	// mostly transparent frame. Here a solid 2 pixel line in the highlight colour, which reaches more
	// than 3 to 1 on the window in both themes. Only after a keyboard focus change, as Fusion does.
	// Under high contrast Fusion's own, which follows the system's colours.
	void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter,
			   const QWidget *widget = nullptr) const override
	{
		if (element != PE_FrameFocusRect || g_high_contrast) {
			QProxyStyle::drawPrimitive(element, option, painter, widget);
			return;
		}
		if (!(option->state & State_KeyboardFocusChange))
			return;
		painter->save();
		painter->setRenderHint(QPainter::Antialiasing, false);
		painter->setPen(Qt::NoPen);
		painter->setBrush(option->palette.color(QPalette::Highlight));
		const QRect r = option->rect;
		const int w = 2;
		painter->drawRect(QRect(r.left(), r.top(), r.width(), w));
		painter->drawRect(QRect(r.left(), r.bottom() - w + 1, r.width(), w));
		painter->drawRect(QRect(r.left(), r.top() + w, w, r.height() - 2 * w));
		painter->drawRect(QRect(r.right() - w + 1, r.top() + w, w, r.height() - 2 * w));
		painter->restore();
	}
	// Fusion's 0 makes the arrow keys skip disabled menu entries, so the keyboard and a screen reader
	// never reach them ("No sound output device", View > Dark Mode under high contrast).
	int styleHint(StyleHint hint, const QStyleOption *option = nullptr, const QWidget *widget = nullptr,
		      QStyleHintReturn *data = nullptr) const override
	{
		if (hint == SH_Menu_AllowActiveAndDisabled)
			return 1;
		return QProxyStyle::styleHint(hint, option, widget, data);
	}
	QPalette standardPalette() const override
	{
		return g_high_contrast ? QProxyStyle::standardPalette() : ThemePalette(g_dark);
	}
	void polish(QPalette &palette) override
	{
		if (g_high_contrast) {
			QProxyStyle::polish(palette);
			return;
		}
		const auto mask = palette.resolveMask(); // Qt keeps track of which roles were set explicitly
		palette = ThemePalette(g_dark);
		palette.setResolveMask(mask);
	}
	using QProxyStyle::polish;
};

// Qt sets the immersive dark mode attribute of a window's frame when it creates the window and when
// the colour scheme changes, but Windows 10 draws a changed attribute only when the caption is drawn
// again: the attribute is set here too (so it is in place before the redraw, whenever Qt sets it),
// then the caption is redrawn. Neither recreates the window nor changes its flags, place or size.
void UpdateTitleBars(bool dark)
{
	const BOOL value = dark ? TRUE : FALSE;
	for (QWidget *top : QApplication::topLevelWidgets()) {
		if (top->windowType() != Qt::Window && top->windowType() != Qt::Dialog)
			continue; // no title bar (a popup menu, a tooltip)
		if (!top->testAttribute(Qt::WA_WState_Created))
			continue; // no native window yet: Qt gives it the scheme's frame when it creates it
		const HWND hwnd = reinterpret_cast<HWND>(top->internalWinId());
		if (!hwnd)
			continue;
		DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &value, sizeof(value));
		// The caption is drawn again when its look changes between active and inactive (sending only the
		// window's own look, or SWP_FRAMECHANGED, was tried: the caption stayed as it was). So the other
		// look, then the window's own, within this call: no other window becomes active, and the
		// compositor shows only the result.
		const BOOL active = GetForegroundWindow() == hwnd ? TRUE : FALSE;
		SendMessageW(hwnd, WM_NCACTIVATE, !active, 0);
		SendMessageW(hwnd, WM_NCACTIVATE, active, 0);
	}
}

} // namespace

bool ApplyTheme(bool dark)
{
	g_dark = dark;
	const bool high_contrast = HighContrastOn();
	const bool switched = high_contrast != g_high_contrast;
	g_high_contrast = high_contrast;
	// A new style makes Qt build the application palette and the per-class palettes again through
	// polish(QPalette &), now with or without the program's colours. It repolishes the widgets; no
	// native window is recreated.
	if (!dynamic_cast<ThemeStyle *>(QApplication::style()) || switched)
		QApplication::setStyle(new ThemeStyle); // the application takes ownership
	if (high_contrast) {
		// The system decides: no scheme of ours, and no dark frame asked for by the program.
		QGuiApplication::styleHints()->unsetColorScheme();
		UpdateTitleBars(false);
		return true;
	}
	QGuiApplication::styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
	UpdateTitleBars(dark);
	return false;
}

bool HighContrastOn()
{
	if (g_high_contrast_override)
		return *g_high_contrast_override;
	HIGHCONTRASTW info = {};
	info.cbSize = sizeof(info);
	return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(info), &info, 0) && (info.dwFlags & HCF_HIGHCONTRASTON);
}

void SetHighContrastForCheck(std::optional<bool> on)
{
	g_high_contrast_override = on;
}

bool HighContrastInEffect()
{
	return g_high_contrast;
}

QPalette ProgramPalette(bool dark)
{
	return ThemePalette(dark);
}

} // namespace yavcu
