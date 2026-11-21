// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include "core/renderer.h"

namespace yavcu {

// Runs the engine, the frame tap and the output with a synthetic source. Writes one line per check to report_path and stdout.
// Returns 0 when every check passed. renderer (plan 16): the renderer of every output stage the self-test makes. The ctest entry
// selftest-d3d12 runs it with Direct3D 12; then the benches on devices of their own are left out and the renderer fallback
// section runs.
int RunSelfTest(const std::string &report_path, Renderer renderer = Renderer::D3D11);

} // namespace yavcu
