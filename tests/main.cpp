// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <cstring>

int main(int argc, char **argv)
{
	const char *filter = argc > 1 ? argv[1] : nullptr;
	int run = 0;
	for (const check::Case &c : check::cases()) {
		if (filter && !std::strstr(c.name, filter))
			continue;
		const int before = check::failures();
		c.fn();
		std::printf("[%s] %s\n", check::failures() == before ? "PASS" : "FAIL", c.name);
		++run;
	}
	std::printf("%d tests, %d failures\n", run, check::failures());
	return check::failures() ? 1 : 0;
}
