// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/sync_tone.h"
#include <algorithm>
#include <cmath>

namespace yavcu {

namespace {
constexpr double kPi = 3.141592653589793;
}

float BeepSample(uint64_t ns)
{
	if (ns >= kBeepNs)
		return 0.0f;
	double envelope = 1.0;
	if (ns < kBeepFadeNs)
		envelope = (double)ns / (double)kBeepFadeNs;
	else if (ns > kBeepNs - kBeepFadeNs)
		envelope = (double)(kBeepNs - ns) / (double)kBeepFadeNs;
	return (float)(kBeepAmplitude * envelope * std::sin(2.0 * kPi * kBeepHz * (double)ns / 1e9));
}

bool MixBeep(float *const *planes, uint32_t channels, uint32_t frames, uint64_t first_ns, uint32_t rate, uint64_t beep_ns)
{
	if (rate == 0)
		return false;
	const uint64_t end_ns = beep_ns + kBeepNs;
	for (uint32_t i = 0; i < frames; ++i) {
		const uint64_t t = first_ns + (uint64_t)i * 1'000'000'000ull / rate;
		if (t < beep_ns || t >= end_ns)
			continue;
		const float value = BeepSample(t - beep_ns);
		for (uint32_t c = 0; c < channels; ++c)
			if (planes[c])
				planes[c][i] += value;
	}
	return first_ns + (uint64_t)frames * 1'000'000'000ull / rate >= end_ns;
}

uint64_t SampleTimeNs(const TimedSamples &samples, size_t index)
{
	const std::pair<size_t, uint64_t> *anchor = nullptr;
	for (const auto &a : samples.anchors) {
		if (a.first > index)
			break;
		anchor = &a;
	}
	if (!anchor || samples.rate == 0)
		return 0;
	return anchor->second + (uint64_t)(index - anchor->first) * 1'000'000'000ull / samples.rate;
}

double ToneAmplitude(const float *samples, size_t count, uint32_t rate)
{
	if (count == 0 || rate == 0)
		return 0.0;
	const double w = 2.0 * kPi * kBeepHz / (double)rate;
	const double coeff = 2.0 * std::cos(w);
	double s1 = 0.0, s2 = 0.0;
	for (size_t i = 0; i < count; ++i) {
		const double s0 = (double)samples[i] + coeff * s1 - s2;
		s2 = s1;
		s1 = s0;
	}
	const double re = s1 - s2 * std::cos(w);
	const double im = s2 * std::sin(w);
	return 2.0 * std::sqrt(re * re + im * im) / (double)count;
}

bool FindBeepStart(const std::vector<float> &mono, uint32_t rate, size_t *start_index)
{
	if (rate == 0)
		return false;
	const size_t window = std::max<size_t>(8, (size_t)std::lround(rate * 0.002));
	const size_t hop = std::max<size_t>(1, (size_t)std::lround(rate * 0.001));
	if (mono.size() < window)
		return false;
	const size_t windows = (mono.size() - window) / hop + 1;
	std::vector<double> amplitude(windows);
	for (size_t w = 0; w < windows; ++w)
		amplitude[w] = ToneAmplitude(mono.data() + w * hop, window, rate);
	const size_t baseline_windows = std::min(windows, (size_t)std::lround(rate * 0.1) / hop);
	double baseline = 0.0;
	for (size_t w = 0; w < baseline_windows; ++w)
		baseline = std::max(baseline, amplitude[w]);
	const double threshold = std::max(3.0 * baseline, 0.005);
	constexpr size_t kNeeded = 30;
	size_t run = 0;
	for (size_t w = baseline_windows; w < windows; ++w) {
		run = amplitude[w] > threshold ? run + 1 : 0;
		if (run < kNeeded)
			continue;
		const size_t first = w + 1 - kNeeded;
		double peak = 0.0;
		for (size_t k = first; k <= w; ++k)
			peak = std::max(peak, amplitude[k]);
		size_t s = first;
		while (s > baseline_windows && amplitude[s - 1] >= 0.5 * peak)
			--s;
		while (s < w && amplitude[s] < 0.5 * peak)
			++s;
		const double centre = (double)(s * hop) + (double)window / 2.0;
		const double start = centre - (double)rate * ((double)kBeepFadeNs / 2.0) / 1e9;
		*start_index = start <= 0.0 ? 0 : (size_t)std::lround(start);
		return true;
	}
	return false;
}

} // namespace yavcu
