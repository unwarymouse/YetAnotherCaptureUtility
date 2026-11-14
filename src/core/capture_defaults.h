// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

// Parses "1920x1080". Both numbers must be greater than zero.
bool ParseResolution(const std::string &text, int *w, int *h);

// First-start choice: "1920x1080" when offered, otherwise the entry with the
// most pixels; empty when no entry parses.
std::string PickDefaultResolution(const std::vector<std::string> &resolutions);

// First-start choice: the interval closest to 30 fps (333333, in 100 ns units);
// 333333 for an empty list.
int64_t PickDefaultInterval(const std::vector<int64_t> &intervals);

} // namespace yavcu
