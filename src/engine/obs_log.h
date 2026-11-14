// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace yavcu {

// Opens (and truncates) the log file at a UTF-8 path and routes libobs's log
// lines of level info and above into it. Safe to call before obs_startup.
bool OpenLog(const std::string &path);
void CloseLog();

} // namespace yavcu
