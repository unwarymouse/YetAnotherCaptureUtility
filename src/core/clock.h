// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <cstdint>

namespace yavcu {

// A performance-counter tick count in nanoseconds (the NowNs() clock).
inline uint64_t QpcToNs(int64_t ticks)
{
	static const uint64_t freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return (uint64_t)f.QuadPart;
	}();
	const uint64_t t = (uint64_t)ticks;
	return (t / freq) * 1'000'000'000ull + (t % freq) * 1'000'000'000ull / freq;
}

// Monotonic time in nanoseconds from the performance counter.
inline uint64_t NowNs()
{
	LARGE_INTEGER c;
	QueryPerformanceCounter(&c);
	return QpcToNs(c.QuadPart);
}

} // namespace yavcu
