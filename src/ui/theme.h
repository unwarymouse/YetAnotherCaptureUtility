// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPalette>
#include <optional>

namespace yavcu {

// The program's look: Qt's Fusion style with the dark or the light colour scheme, so both themes
// differ only in colour. Every open window follows at once, and so does every window shown later.
// Changes no window flag and recreates no native window. Call once the QApplication exists.
// When Windows high contrast is on (HighContrastOn), the program's palettes are not installed: Qt
// takes the system's colours, and the title bars are left to Windows. Returns whether high contrast
// decided the colours.
bool ApplyTheme(bool dark);

// Whether Windows high contrast is on (SystemParametersInfo SPI_GETHIGHCONTRAST, flag
// HCF_HIGHCONTRASTON), or what a check set with SetHighContrastForCheck. The one place this is
// decided.
bool HighContrastOn();
// Checks only: HighContrastOn() reports `on` until called again; std::nullopt asks Windows again.
// Never changes the system's high-contrast setting.
void SetHighContrastForCheck(std::optional<bool> on);
// Whether the last ApplyTheme left the colours to Windows high contrast.
bool HighContrastInEffect();

// The program's own dark or light palette, as ApplyTheme installs it (checks compare with it).
QPalette ProgramPalette(bool dark);

} // namespace yavcu
