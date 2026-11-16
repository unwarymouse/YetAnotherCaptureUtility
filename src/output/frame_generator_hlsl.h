// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

// The frame generator's shader text (frame_generator_hlsl.cpp): the shared prelude and every kernel, handed to the compiler
// as one source; each kernel is an entry point of it (FrameGenerator::buildShaders).
std::string GeneratorSource();

} // namespace yavcu
