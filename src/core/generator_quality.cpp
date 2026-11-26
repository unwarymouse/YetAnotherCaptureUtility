// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/generator_quality.h"

namespace yavcu {

bool ValidFlowScale(int percent)
{
	return percent == 100 || percent == 50 || percent == 25;
}

bool ParseFlowScale(const std::string &text, int *percent)
{
	int value = 0;
	if (text == "100")
		value = 100;
	else if (text == "50")
		value = 50;
	else if (text == "25")
		value = 25;
	else
		return false;
	*percent = value;
	return true;
}

int FlowScaleStopLevel(int percent)
{
	return percent == 50 ? 1 : percent == 25 ? 2 : 0;
}

std::string FlowScaleMenuText(int percent)
{
	switch (percent) {
	case 100:
		return "1&00 %";
	case 50:
		return "&50 %";
	case 25:
		return "&25 %";
	default:
		return std::string();
	}
}

std::string FlowScaleObjectName(int percent)
{
	return ValidFlowScale(percent) ? "flowScale" + std::to_string(percent) : std::string();
}

std::string FlowScaleMessage(int percent)
{
	return "Flow scale " + std::to_string(percent) + " %";
}

std::string PerformanceModeMessage(bool on)
{
	return on ? "Performance mode on" : "Performance mode off";
}

} // namespace yavcu
