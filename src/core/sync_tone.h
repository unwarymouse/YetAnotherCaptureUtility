// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace yavcu {

// The sync test's beep (plan 10): a 2 kHz sine of 50 ms with a 5 ms linear fade in and out, amplitude 0.5 (-6 dBFS). It is
// mixed into the capture source's sound from the time B = the first sound packet's time after the test is armed plus
// kBeepLeadNs (the source's own clock, before libobs's sync offset).
inline constexpr double kBeepHz = 2000.0;
inline constexpr uint64_t kBeepNs = 50'000'000;
inline constexpr uint64_t kBeepFadeNs = 5'000'000;
inline constexpr float kBeepAmplitude = 0.5f;
inline constexpr uint64_t kBeepLeadNs = 150'000'000;

// The beep's value `ns_since_start` after its start; 0 at and after kBeepNs.
float BeepSample(uint64_t ns_since_start);

// Adds the beep, which starts at beep_ns, to `frames` samples of each of `channels` planes (a null plane is skipped) whose
// first sample is at first_ns, `rate` samples a second. Samples before beep_ns or at or after its end are unchanged. True
// when the block reaches the beep's end (nothing of it is left for a later block).
bool MixBeep(float *const *planes, uint32_t channels, uint32_t frames, uint64_t first_ns, uint32_t rate, uint64_t beep_ns);

// A recording: mono samples and the times of some of them (the first sample of each packet: its index and its time on the
// NowNs() clock), indexes rising.
struct TimedSamples {
	uint32_t rate = 0;
	std::vector<float> mono;
	std::vector<std::pair<size_t, uint64_t>> anchors;
};

// The time of sample `index`, counted from the last anchor at or before it; 0 when there is none (or no rate).
uint64_t SampleTimeNs(const TimedSamples &samples, size_t index);

// The amplitude of kBeepHz in `count` samples (Goertzel): a sine of amplitude A at that frequency gives about A.
double ToneAmplitude(const float *samples, size_t count, uint32_t rate);

// Where the beep starts in `mono`. Windows of 2 ms every 1 ms; the baseline is the largest kBeepHz amplitude among the
// windows of the first 100 ms; the beep is there when 30 windows in a row are above max(3 x baseline, 0.005); its start
// is the centre of the first window (going back from that run) whose amplitude is at least half the run's peak, minus
// half the fade. False when it is not found.
bool FindBeepStart(const std::vector<float> &mono, uint32_t rate, size_t *start_index);

} // namespace yavcu
