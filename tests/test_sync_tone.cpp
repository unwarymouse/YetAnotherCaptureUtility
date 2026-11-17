// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "core/sync_tone.h"

using namespace yavcu;

namespace {

// A repeatable noise in -amplitude..amplitude (a linear congruential generator).
struct Noise {
	uint32_t state = 12345;
	float next(float amplitude)
	{
		state = state * 1664525u + 1013904223u;
		return amplitude * (2.0f * (float)(state >> 8) / (float)(1u << 24) - 1.0f);
	}
};

std::vector<float> WithBeep(std::vector<float> mono, uint32_t rate, size_t beep_index)
{
	float *planes[1] = {mono.data()};
	const uint64_t first_ns = 1'000'000'000ull;
	const uint64_t beep_ns = first_ns + (uint64_t)beep_index * 1'000'000'000ull / rate;
	MixBeep(planes, 1, (uint32_t)mono.size(), first_ns, rate, beep_ns);
	return mono;
}

bool Near(size_t found, size_t expected, size_t tolerance)
{
	return found + tolerance >= expected && found <= expected + tolerance;
}

} // namespace

TEST(sync_tone_beep_shape)
{
	CHECK_EQ(BeepSample(0), 0.0f);
	CHECK_EQ(BeepSample(kBeepNs), 0.0f);
	CHECK_EQ(BeepSample(kBeepNs + 1), 0.0f);
	float peak = 0.0f;
	for (uint64_t ns = 0; ns < kBeepNs; ns += 10'000)
		peak = std::max(peak, std::fabs(BeepSample(ns)));
	CHECK(peak > 0.49f && peak <= 0.5f);
	// The fade: at 1 ms in, at most a fifth of the amplitude.
	float early = 0.0f;
	for (uint64_t ns = 0; ns <= 1'000'000; ns += 10'000)
		early = std::max(early, std::fabs(BeepSample(ns)));
	CHECK(early <= 0.101f);
}

TEST(sync_tone_mix_places_beep)
{
	const uint32_t rate = 48000;
	std::vector<float> left(4800, 0.0f), right(4800, 0.0f);
	float *planes[2] = {left.data(), right.data()};
	const uint64_t first_ns = 1'000'000'000ull;
	const uint64_t beep_ns = first_ns + 10'000'000; // sample 480
	CHECK(MixBeep(planes, 2, 4800, first_ns, rate, beep_ns)); // 100 ms: the block reaches the beep's end
	for (size_t i = 0; i < 480; ++i)
		CHECK_EQ(left[i], 0.0f);
	CHECK_NEAR(left[480 + 12], BeepSample(250'000), 1e-6f);
	CHECK_NEAR(left[480 + 1200], BeepSample(25'000'000), 1e-6f);
	CHECK_EQ(left[480 + 2400], 0.0f); // 50 ms after the start: over
	bool same = true;
	for (size_t i = 0; i < left.size(); ++i)
		same = same && left[i] == right[i];
	CHECK(same);
	std::vector<float> early(480, 0.0f);
	float *early_planes[1] = {early.data()};
	CHECK(!MixBeep(early_planes, 1, 480, first_ns, rate, beep_ns)); // ends before the beep: not done
}

TEST(sync_tone_mix_across_blocks)
{
	const uint32_t rate = 48000;
	const uint64_t first_ns = 2'000'000'000ull;
	const uint64_t beep_ns = first_ns + 20'000'000;
	std::vector<float> whole(2400, 0.0f), split(2400, 0.0f);
	float *w[1] = {whole.data()};
	MixBeep(w, 1, 2400, first_ns, rate, beep_ns);
	float *a[1] = {split.data()};
	float *b[1] = {split.data() + 1200};
	MixBeep(a, 1, 1200, first_ns, rate, beep_ns);
	MixBeep(b, 1, 1200, first_ns + 25'000'000, rate, beep_ns);
	bool same = true;
	for (size_t i = 0; i < whole.size(); ++i)
		same = same && std::fabs(whole[i] - split[i]) < 1e-6f;
	CHECK(same);
}

TEST(sync_tone_find_clean)
{
	const std::vector<float> mono = WithBeep(std::vector<float>(48000, 0.0f), 48000, 19200);
	size_t start = 0;
	CHECK(FindBeepStart(mono, 48000, &start));
	CHECK(Near(start, 19200, 48));
}

TEST(sync_tone_find_in_noise)
{
	Noise noise;
	std::vector<float> mono(48000);
	for (float &v : mono)
		v = noise.next(0.3f);
	mono = WithBeep(mono, 48000, 24000);
	size_t start = 0;
	CHECK(FindBeepStart(mono, 48000, &start));
	CHECK(Near(start, 24000, 48));
}

TEST(sync_tone_find_with_music)
{
	// A note at 440 Hz and a quieter one right at 2 kHz all the time: the baseline is the 2 kHz one.
	std::vector<float> mono(48000);
	for (size_t i = 0; i < mono.size(); ++i) {
		const double t = (double)i / 48000.0;
		mono[i] = (float)(0.3 * std::sin(2.0 * 3.141592653589793 * 440.0 * t) +
				  0.05 * std::sin(2.0 * 3.141592653589793 * 2000.0 * t + 1.0));
	}
	mono = WithBeep(mono, 48000, 28800);
	size_t start = 0;
	CHECK(FindBeepStart(mono, 48000, &start));
	CHECK(Near(start, 28800, 48));
}

TEST(sync_tone_find_none)
{
	Noise noise;
	std::vector<float> mono(48000);
	for (float &v : mono)
		v = noise.next(0.3f);
	size_t start = 0;
	CHECK(!FindBeepStart(mono, 48000, &start));
	CHECK(!FindBeepStart(std::vector<float>(48000, 0.0f), 48000, &start));
	CHECK(!FindBeepStart(std::vector<float>(10, 0.0f), 48000, &start));
	CHECK(!FindBeepStart(mono, 0, &start));
}

TEST(sync_tone_find_at_44100)
{
	const std::vector<float> mono = WithBeep(std::vector<float>(44100, 0.0f), 44100, 13230);
	size_t start = 0;
	CHECK(FindBeepStart(mono, 44100, &start));
	CHECK(Near(start, 13230, 44));
}

TEST(sync_tone_sample_time)
{
	TimedSamples s;
	s.rate = 48000;
	CHECK_EQ(SampleTimeNs(s, 0), 0ull);
	s.anchors = {{0, 1000}, {480, 20'000'000}};
	CHECK_EQ(SampleTimeNs(s, 0), 1000ull);
	CHECK_EQ(SampleTimeNs(s, 48), 1000ull + 48ull * 1'000'000'000ull / 48000);
	CHECK_EQ(SampleTimeNs(s, 480), 20'000'000ull);
	CHECK_EQ(SampleTimeNs(s, 960), 30'000'000ull);
}
