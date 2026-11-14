// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// The program's look: Qt's Fusion style with the dark or the light colour scheme, so both themes
// differ only in colour. Every open window follows at once, and so does every window shown later.
// Changes no window flag and recreates no native window. Call once the QApplication exists.
void ApplyTheme(bool dark);

} // namespace yavcu
