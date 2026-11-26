// SPDX-License-Identifier: GPL-2.0-or-later
// The quality settings of the program's own frame generator (plan 20): Flow Scale and Performance Mode, Lossless Scaling's
// names, so its advice carries over. Used by Adaptive, x3 and x4 (output/frame_generator.h); kept and unused with Off, Auto,
// Always x2 and Driver.
#pragma once
#include <array>
#include <string>

namespace yavcu {

struct GeneratorQuality {
	// The resolution the motion search stops at, in % of the frame's: 100 (the frame's size, the default), 50 or 25. The
	// pyramid halves, so only these fit without a resample.
	int flow_scale = 100;
	// One smoothing pass at the smaller levels instead of two, and no half-pixel offsets in the pixels' layer choice.
	bool performance = false;
	bool operator==(const GeneratorQuality &) const = default;
};

// The flow scales in menu order.
constexpr std::array<int, 3> kFlowScales = {100, 50, 25};
bool ValidFlowScale(int percent);
// Exactly "100", "50" or "25" (no sign, spaces or leading zero); false, with *percent unchanged, for any other text.
bool ParseFlowScale(const std::string &text, int *percent);
// The pyramid level the motion search stops at: 0 for 100 %, 1 for 50 %, 2 for 25 %; 0 for any other value.
int FlowScaleStopLevel(int percent);
// The Flow Scale entries: "1&00 %", "&50 %", "&25 %", and their object names "flowScale100", "flowScale50", "flowScale25";
// empty for any other value.
std::string FlowScaleMenuText(int percent);
std::string FlowScaleObjectName(int percent);
// The status bar messages: "Flow scale 100 %" (50 %, 25 %); "Performance mode on", "Performance mode off".
std::string FlowScaleMessage(int percent);
std::string PerformanceModeMessage(bool on);

} // namespace yavcu
