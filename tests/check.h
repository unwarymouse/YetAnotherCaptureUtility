// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdio>
#include <functional>
#include <vector>

namespace check {
struct Case {
	const char *name;
	std::function<void()> fn;
};
inline std::vector<Case> &cases()
{
	static std::vector<Case> c;
	return c;
}
inline int &failures()
{
	static int f = 0;
	return f;
}
struct Reg {
	Reg(const char *name, std::function<void()> fn) { cases().push_back({name, std::move(fn)}); }
};
} // namespace check

#define TEST(name)                                         \
	static void name();                                \
	static const check::Reg reg_##name(#name, name);   \
	static void name()

#define CHECK(cond)                                                                  \
	do {                                                                         \
		if (!(cond)) {                                                       \
			std::printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			++check::failures();                                         \
		}                                                                    \
	} while (0)

#define CHECK_EQ(a, b) CHECK((a) == (b))
#define CHECK_NEAR(a, b, eps) CHECK(((a) - (b)) < (eps) && ((b) - (a)) < (eps))
