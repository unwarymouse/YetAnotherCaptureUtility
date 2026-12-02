// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

// Opens (and truncates) the log file at a UTF-8 path and routes libobs's log
// lines of level info and above into it. Safe to call before obs_startup.
// With append, the file is kept and added to (and not moved to the .previous.log).
bool OpenLog(const std::string &path, bool append = false);
void CloseLog();

} // namespace yavcu
