// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>

namespace yavcu {

// Plan 23: the self-test's run on the other adapter, after the main engine has stopped (one libobs per process): the first
// listed adapter whose DXGI index is not 0 gets an engine of its own, an output stage on its own window with the presenter on
// that adapter (the 30 fps pattern for 3 seconds, judged as the main run's first 3 seconds, and the presented picture), and the
// frame generator's bench on it. A PC with one adapter prints that the run is skipped.
void CheckOtherAdapter(HINSTANCE instance);

} // namespace yavcu
