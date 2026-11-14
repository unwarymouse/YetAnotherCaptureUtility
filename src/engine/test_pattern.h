// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// Registers the source type "yavcu_test_pattern" with libobs. Call after
// obs_startup. Settings: width, height, fps.
void RegisterTestPattern();

} // namespace yavcu
