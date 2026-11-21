// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

// Small helpers for the engine's Windows file code (UTF-8 text in, wide text for the Windows calls).
std::wstring Wide(const std::string &utf8);
std::string Utf8(const std::wstring &wide);

// Writes the crash guards' marker file with WriteFile: once it returns the text is Windows', so a crash of the program cannot
// lose it. flush also asks Windows to put it on the disk (FlushFileBuffers), which only matters for a crash of Windows itself.
// False when the file cannot be written.
bool WriteMarker(const std::string &path, const std::string &text, bool flush);

} // namespace yavcu
