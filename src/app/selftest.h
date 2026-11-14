// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

// Runs the engine, the frame tap and the Direct3D 11 output with a synthetic
// source for 3 seconds. Writes one line per check to report_path and stdout.
// Returns 0 when every check passed.
int RunSelfTest(const std::string &report_path);

} // namespace yavcu
