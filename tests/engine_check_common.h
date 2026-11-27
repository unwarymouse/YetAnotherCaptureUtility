// SPDX-License-Identifier: GPL-2.0-or-later
// What the engine check's files share (plan 24 put its ReShade sections in engine_check_reshade.cpp).
#pragma once
#include <functional>

void Check(bool ok, const char *what);
// Runs done until it is true or timeout_ms passed; true when it became true.
bool WaitFor(const std::function<bool()> &done, unsigned long timeout_ms);
