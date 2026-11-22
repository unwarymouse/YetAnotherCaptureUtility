// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include "core/renderer.h"

namespace yavcu {
class IFrameSource;

// The fallback from Direct3D 12 or 10 to Direct3D 11 (plans 16 and 19), on an output stage and a window of its own, on the 30 fps
// pattern: the renderer made to fail at its device, then chosen again without the failure; with Direct3D 12 also made to fail at
// the capture's frames, then a rebuild that stays on Direct3D 11 (Direct3D 10 opens the frames on its Direct3D 11 device); the
// renderer in use, the fallbacks taken with their reasons, the frames presented and the log. Only in the Direct3D 12 and 10 runs
// (selftest-d3d12, selftest-d3d10).
void CheckRendererFallback(IFrameSource &frames, HINSTANCE instance, Renderer renderer);

} // namespace yavcu
