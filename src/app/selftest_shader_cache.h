// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace yavcu {

// The shader cache's basics (plan 11) on a folder of its own: the first compile of a shader misses and saves one entry, the
// second is a hit with the same bytecode, and a damaged entry is not used (it is compiled again and replaced). Then the frame
// generator with the cache (plan 11), on a device and folders of its own: built cold and saved, built again from the cache
// with the same frame, released during a running compile without waiting, and warmed. Restores the self-test's own cache
// folder.
void CheckShaderCache();

} // namespace yavcu
