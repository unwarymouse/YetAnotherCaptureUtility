// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

namespace yavcu {
class Engine;
struct Settings;
} // namespace yavcu

// Chooses the capture for a first start: the first enabled device whose name contains
// device_text (any device when it is empty), 1920x1080 if offered (else its largest enabled
// size), the enabled rate closest to 30 fps; the device default when no enabled rate exists.
// Fills the capture fields of *settings. Returns false when no enabled device matches.
bool ChooseFirstCapture(yavcu::Engine &engine, const QString &device_text, yavcu::Settings *settings);
