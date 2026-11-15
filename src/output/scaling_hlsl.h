// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// HLSL text every pass shader except the bilinear one starts with (defined in scaling_chain.cpp): the constant
// buffer PassData (b0: in_part, readable, out_size, out_origin, params), the input texture src (t0), the samplers
// linear_clamp (s0) and point_clamp (s1), the vertex shader vs_pass, and the helpers InputPos, ClampTexel and
// OutputPixel. A filter's own constants are in b1.
extern const char kPassPrelude[];

} // namespace yavcu
