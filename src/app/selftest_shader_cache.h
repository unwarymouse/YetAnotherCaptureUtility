// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// The shader cache's basics (plan 11) on a folder of its own: the first compile of a shader misses and saves one entry, the
// second is a hit with the same bytecode, and a damaged entry is not used (it is compiled again and replaced). Restores the
// self-test's own cache folder.
void CheckShaderCache();

} // namespace yavcu
