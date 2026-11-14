// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>

// Records every window of this process that becomes the foreground window, that is, takes the
// keyboard focus from the owner. (Qt's own active window is not that: Windows may activate a window
// of a background thread without giving it the keyboard.) The events arrive through the message
// loop of the thread that created the watch, so that thread must pump messages. One watch at a time.
class ForegroundWatch {
public:
	ForegroundWatch();
	~ForegroundWatch();
	ForegroundWatch(const ForegroundWatch &) = delete;
	ForegroundWatch &operator=(const ForegroundWatch &) = delete;

	// Where the check is (normally its last report line, UTF-8), recorded with each activation.
	static void setContext(const std::string &text);
	// One entry per activation: "\"<window title>\" after the line \"<context>\"" (UTF-8).
	std::vector<std::string> activations() const;
	bool installed() const { return hook_ != nullptr; }

private:
	void *hook_ = nullptr;
};
