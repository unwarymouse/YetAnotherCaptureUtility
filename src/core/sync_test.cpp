// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/sync_test.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace yavcu {

SyncOutcome EvaluateSync(const SyncInputs &in)
{
	if (!in.beep_ns)
		return {SyncResult::NoSound, 0.0};
	if (!in.frame_ns || !in.seen_ns)
		return {SyncResult::NotShown, 0.0};
	if (!in.heard_ns)
		return {SyncResult::NoBeepHeard, 0.0};
	const double gap_ns = ((double)in.heard_ns - (double)in.seen_ns) + ((double)in.frame_ns - (double)in.beep_ns);
	return {SyncResult::Measured, gap_ns / 1e6};
}

std::string SyncMessage(const SyncOutcome &outcome)
{
	switch (outcome.result) {
	case SyncResult::NoSound:
		return "Sync test: the source has no sound";
	case SyncResult::NotShown:
		return "Sync test: the frame was not shown";
	case SyncResult::NoBeepHeard:
		return "Sync test: no beep heard (muted, volume 0, or another sound device)";
	case SyncResult::Measured:
		break;
	}
	const long rounded = std::lround(outcome.gap_ms);
	if (std::labs(rounded) <= 2)
		return "Sound and picture in step";
	char text[64];
	std::snprintf(text, sizeof(text), "Sound %ld ms %s", std::labs(rounded), rounded < 0 ? "early" : "late");
	return text;
}

std::string SyncFigureText(const SyncOutcome *outcome)
{
	if (!outcome || outcome->result != SyncResult::Measured)
		return "Sync --";
	const long rounded = std::lround(outcome->gap_ms);
	if (rounded == 0)
		return "Sync 0 ms";
	char text[32];
	std::snprintf(text, sizeof(text), "Sync %+ld ms", rounded);
	return text;
}

std::string SyncRefusalMessage(SyncRefusal refusal)
{
	switch (refusal) {
	case SyncRefusal::NoPicture:
		return "Sync test: no picture";
	case SyncRefusal::Muted:
		return "Sync test: unmute the sound first";
	case SyncRefusal::NoRecorder:
		return "Sync test: the sound device could not be recorded";
	}
	return {};
}

double MedianMs(std::vector<double> values)
{
	if (values.empty())
		return 0.0;
	std::sort(values.begin(), values.end());
	const size_t n = values.size();
	return n % 2 ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2.0;
}

} // namespace yavcu
