// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <cstdint>

namespace yavcu {

// Monotonic time in nanoseconds from the performance counter.
inline uint64_t NowNs()
{
	static const uint64_t freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return (uint64_t)f.QuadPart;
	}();
	LARGE_INTEGER c;
	QueryPerformanceCounter(&c);
	const uint64_t ticks = (uint64_t)c.QuadPart;
	return (ticks / freq) * 1'000'000'000ull + (ticks % freq) * 1'000'000'000ull / freq;
}

// A performance-counter tick count as NowNs() nanoseconds.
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

} // namespace yavcu
