// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include <string>
#include <vector>
#include "core/sync_test.h"

using namespace yavcu;

TEST(sync_test_evaluate_order)
{
	CHECK(EvaluateSync({0, 0, 0, 0}).result == SyncResult::NoSound);
	CHECK(EvaluateSync({100, 0, 0, 0}).result == SyncResult::NotShown);
	CHECK(EvaluateSync({100, 120, 0, 900}).result == SyncResult::NotShown);
	CHECK(EvaluateSync({100, 120, 500, 0}).result == SyncResult::NoBeepHeard);
	CHECK(EvaluateSync({100, 120, 500, 900}).result == SyncResult::Measured);
}

TEST(sync_test_gap)
{
	// Heard 12 ms before the frame was seen, the frame 10 ms after the beep in the source:
	// (heard - seen) + (frame - beep) = -12 + 10 = -2 ms.
	const uint64_t ms = 1'000'000;
	SyncOutcome o = EvaluateSync({1000 * ms, 1010 * ms, 5000 * ms, 4988 * ms});
	CHECK(o.result == SyncResult::Measured);
	CHECK_NEAR(o.gap_ms, -2.0, 1e-9);
	// Perfect pipelines: both 80 ms after their source time.
	o = EvaluateSync({1000 * ms, 1016 * ms, 1096 * ms, 1080 * ms});
	CHECK_NEAR(o.gap_ms, 0.0, 1e-9);
	// The sound 40 ms later than the picture.
	o = EvaluateSync({1000 * ms, 1000 * ms, 1080 * ms, 1120 * ms});
	CHECK_NEAR(o.gap_ms, 40.0, 1e-9);
}

TEST(sync_test_messages)
{
	CHECK_EQ(SyncMessage({SyncResult::Measured, -12.4}), std::string("Sound 12 ms early"));
	CHECK_EQ(SyncMessage({SyncResult::Measured, 7.6}), std::string("Sound 8 ms late"));
	CHECK_EQ(SyncMessage({SyncResult::Measured, 2.4}), std::string("Sound and picture in step"));
	CHECK_EQ(SyncMessage({SyncResult::Measured, -2.4}), std::string("Sound and picture in step"));
	CHECK_EQ(SyncMessage({SyncResult::Measured, 2.6}), std::string("Sound 3 ms late"));
	CHECK_EQ(SyncMessage({SyncResult::NoSound, 0.0}), std::string("Sync test: the source has no sound"));
	CHECK_EQ(SyncMessage({SyncResult::NotShown, 0.0}), std::string("Sync test: the frame was not shown"));
	CHECK_EQ(SyncMessage({SyncResult::NoBeepHeard, 0.0}),
		 std::string("Sync test: no beep heard (muted, volume 0, or another sound device)"));
	CHECK_EQ(SyncRefusalMessage(SyncRefusal::NoPicture), std::string("Sync test: no picture"));
	CHECK_EQ(SyncRefusalMessage(SyncRefusal::Muted), std::string("Sync test: unmute the sound first"));
	CHECK_EQ(SyncRefusalMessage(SyncRefusal::NoRecorder), std::string("Sync test: the sound device could not be recorded"));
}

TEST(sync_test_figure)
{
	CHECK_EQ(SyncFigureText(nullptr), std::string("Sync --"));
	const SyncOutcome early{SyncResult::Measured, -12.4};
	const SyncOutcome late{SyncResult::Measured, 7.6};
	const SyncOutcome zero{SyncResult::Measured, 0.3};
	const SyncOutcome failed{SyncResult::NoBeepHeard, 0.0};
	CHECK_EQ(SyncFigureText(&early), std::string("Sync -12 ms"));
	CHECK_EQ(SyncFigureText(&late), std::string("Sync +8 ms"));
	CHECK_EQ(SyncFigureText(&zero), std::string("Sync 0 ms"));
	CHECK_EQ(SyncFigureText(&failed), std::string("Sync --"));
}

TEST(sync_test_median)
{
	CHECK_EQ(MedianMs({}), 0.0);
	CHECK_EQ(MedianMs({5.0}), 5.0);
	CHECK_EQ(MedianMs({9.0, 1.0, 5.0}), 5.0);
	CHECK_EQ(MedianMs({1.0, 2.0, 3.0, 10.0}), 2.5);
}
