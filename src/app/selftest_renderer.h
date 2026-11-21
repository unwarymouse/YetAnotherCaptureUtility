// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>

namespace yavcu {
class IFrameSource;

// The fallback from Direct3D 12 to Direct3D 11 (plan 16), on an output stage and a window of its own, on the 30 fps pattern:
// Direct3D 12 made to fail at its device, then chosen again without the failure, then made to fail at the capture's frames,
// then a rebuild that stays on Direct3D 11; the renderer in use, the fallbacks taken with their reasons, the frames presented
// and the log. Only in the Direct3D 12 run (selftest-d3d12).
void CheckRendererFallback(IFrameSource &frames, HINSTANCE instance);

} // namespace yavcu
