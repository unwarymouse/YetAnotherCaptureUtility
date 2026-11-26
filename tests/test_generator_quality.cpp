// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include "core/generator_quality.h"

using yavcu::FlowScaleMenuText;
using yavcu::FlowScaleMessage;
using yavcu::FlowScaleObjectName;
using yavcu::FlowScaleStopLevel;
using yavcu::GeneratorQuality;
using yavcu::ParseFlowScale;
using yavcu::PerformanceModeMessage;
using yavcu::ValidFlowScale;

TEST(generator_quality_defaults_are_full_quality)
{
	const GeneratorQuality q;
	CHECK_EQ(q.flow_scale, 100);
	CHECK(!q.performance);
	CHECK(q == GeneratorQuality{});
	CHECK(!(q == GeneratorQuality{50, false}));
	CHECK(!(q == GeneratorQuality{100, true}));
	CHECK(yavcu::kFlowScales.size() == 3 && yavcu::kFlowScales[0] == 100 && yavcu::kFlowScales[1] == 50 &&
	      yavcu::kFlowScales[2] == 25);
}

TEST(flow_scale_parse_takes_exactly_100_50_and_25)
{
	int p = 0;
	CHECK(ParseFlowScale("100", &p) && p == 100);
	CHECK(ParseFlowScale("50", &p) && p == 50);
	CHECK(ParseFlowScale("25", &p) && p == 25);
	for (const char *bad : {"", "75", "0", "-50", "+50", " 50", "50 ", "050", "50%", "fifty", "1000"}) {
		p = 7;
		CHECK(!ParseFlowScale(bad, &p));
		CHECK_EQ(p, 7); // unchanged
	}
	CHECK(ValidFlowScale(100) && ValidFlowScale(50) && ValidFlowScale(25));
	CHECK(!ValidFlowScale(75) && !ValidFlowScale(0) && !ValidFlowScale(200));
}

TEST(flow_scale_stop_levels)
{
	CHECK_EQ(FlowScaleStopLevel(100), 0);
	CHECK_EQ(FlowScaleStopLevel(50), 1);
	CHECK_EQ(FlowScaleStopLevel(25), 2);
	CHECK_EQ(FlowScaleStopLevel(75), 0); // anything else is full quality
}

TEST(flow_scale_menu_names_and_object_names)
{
	CHECK(FlowScaleMenuText(100) == "1&00 %");
	CHECK(FlowScaleMenuText(50) == "&50 %");
	CHECK(FlowScaleMenuText(25) == "&25 %");
	CHECK(FlowScaleMenuText(75).empty());
	CHECK(FlowScaleObjectName(100) == "flowScale100");
	CHECK(FlowScaleObjectName(50) == "flowScale50");
	CHECK(FlowScaleObjectName(25) == "flowScale25");
	CHECK(FlowScaleObjectName(75).empty());
}

TEST(generator_quality_messages)
{
	CHECK(FlowScaleMessage(100) == "Flow scale 100 %");
	CHECK(FlowScaleMessage(50) == "Flow scale 50 %");
	CHECK(FlowScaleMessage(25) == "Flow scale 25 %");
	CHECK(PerformanceModeMessage(true) == "Performance mode on");
	CHECK(PerformanceModeMessage(false) == "Performance mode off");
}
