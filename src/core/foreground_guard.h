// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>

namespace yavcu {

// The foreground guard of the checks that build.bat runs: from its construction to finish() it records every window of this
// process, or of a process this process started (the plugin and filter checks' children, the game capture target), that becomes
// the foreground window, that is, takes the keyboard focus from the owner's program. It runs on a thread of its own, with an
// out-of-context WinEventHook (EVENT_SYSTEM_FOREGROUND) and a poll of GetForegroundWindow every 20 ms, so it needs nothing from
// the thread that made it (no message loop) and no window of its own. One guard at a time in a process.
class ForegroundGuard {
public:
	ForegroundGuard();
	~ForegroundGuard();
	ForegroundGuard(const ForegroundGuard &) = delete;
	ForegroundGuard &operator=(const ForegroundGuard &) = delete;

	// Stops the watch (later calls return the same) and gives its report: the guard's information line and whether the check
	// passed (the watch ran and no window of the check became the foreground window).
	struct Result {
		std::string line;
		bool passed = false;
	};
	Result finish();

	// The judged line's text, the same in every check.
	static constexpr const char *kCheckText = "no window of the check became the foreground window";

private:
	void *thread_ = nullptr;
	void *stop_ = nullptr;
	bool finished_ = false;
	Result result_;
};

} // namespace yavcu
