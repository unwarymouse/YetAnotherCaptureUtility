// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <cstring>
#include "core/foreground_guard.h"

int main(int argc, char **argv)
{
	const char *filter = argc > 1 ? argv[1] : nullptr;
	// The tests stay in the background: the guard watches the whole run and is judged as one more test.
	yavcu::ForegroundGuard foreground_guard;
	int run = 0;
	for (const check::Case &c : check::cases()) {
		if (filter && !std::strstr(c.name, filter))
			continue;
		const int before = check::failures();
		c.fn();
		std::printf("[%s] %s\n", check::failures() == before ? "PASS" : "FAIL", c.name);
		++run;
	}
	const yavcu::ForegroundGuard::Result guard = foreground_guard.finish();
	std::printf("%s\n", guard.line.c_str());
	std::printf("[%s] %s\n", guard.passed ? "PASS" : "FAIL", yavcu::ForegroundGuard::kCheckText);
	++run;
	const int failures = check::failures() + (guard.passed ? 0 : 1);
	std::printf("%d tests, %d failures\n", run, failures);
	return failures ? 1 : 0;
}
