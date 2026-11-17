// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

// The sync test (plan 10): what one test found.
enum class SyncResult {
	Measured,    // gap_ms is the sound's time minus the picture's
	NoSound,     // no sound came from the source: no beep could be added
	NotShown,    // the gray frame did not reach the screen, or its screen time was not measured
	NoBeepHeard, // the beep was not found in the recording of the sound device
};

// The four times of one test: B and T on the source's clock, the screen time and the heard time on the NowNs() clock.
// 0: not known.
struct SyncInputs {
	uint64_t beep_ns = 0;  // B, where the beep starts in the source's sound
	uint64_t frame_ns = 0; // T, the gray frame's capture time (at least B)
	uint64_t seen_ns = 0;  // when the gray frame reached the screen
	uint64_t heard_ns = 0; // when the beep's start left the sound device
};

struct SyncOutcome {
	SyncResult result = SyncResult::NoBeepHeard;
	double gap_ms = 0.0; // Measured only: (heard - seen) + (T - B); positive: the sound is late
};

// NoSound when B is 0; NotShown when T or the screen time is 0; NoBeepHeard when the heard time is 0; else Measured.
SyncOutcome EvaluateSync(const SyncInputs &in);

// The status bar message. Measured: rounded to whole ms, "Sound and picture in step" within 2 ms, else "Sound N ms early" or
// "Sound N ms late".
std::string SyncMessage(const SyncOutcome &outcome);

// The advanced status bar's figure: "Sync -12 ms", "Sync +8 ms", "Sync 0 ms"; "Sync --" before the first test and after a
// test that measured nothing.
std::string SyncFigureText(const SyncOutcome *outcome);

// Why a test was not started.
enum class SyncRefusal {
	NoPicture,  // no capture runs
	Muted,      // the sound is muted
	NoRecorder, // the sound device could not be opened for recording
};
std::string SyncRefusalMessage(SyncRefusal refusal);

// The median of the values; 0 for none.
double MedianMs(std::vector<double> values);

} // namespace yavcu
