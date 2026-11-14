// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/capture_text.h"

using yavcu::CaptureLabel;
using yavcu::CaptureState;
using yavcu::FpsText;

TEST(fps_text_rounds_whole_rates)
{
	CHECK_EQ(FpsText(333333), std::string("30"));
	CHECK_EQ(FpsText(166666), std::string("60"));
	CHECK_EQ(FpsText(400000), std::string("25"));
}

TEST(fps_text_keeps_ntsc_rates)
{
	CHECK_EQ(FpsText(333667), std::string("29.97"));
	CHECK_EQ(FpsText(166833), std::string("59.94"));
}

TEST(fps_text_is_empty_for_no_interval)
{
	CHECK_EQ(FpsText(0), std::string(""));
	CHECK_EQ(FpsText(-1), std::string(""));
}

TEST(capture_label_names_device_height_and_rate)
{
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", CaptureState::Flowing, 1920, 1080, 333333),
		 std::string("AVerMedia HD Capture GC573 1, 1080p 30"));
}

TEST(capture_label_leaves_out_the_rate_for_no_interval)
{
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", CaptureState::Flowing, 1920, 1080, 0),
		 std::string("AVerMedia HD Capture GC573 1, 1080p"));
}

TEST(capture_label_says_starting_while_the_capture_starts)
{
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", CaptureState::Starting, 0, 0, 333333),
		 std::string("AVerMedia HD Capture GC573 1, starting"));
	// A size known from the source does not matter until frames flow.
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", CaptureState::Starting, 1920, 1080, 333333),
		 std::string("AVerMedia HD Capture GC573 1, starting"));
}

TEST(capture_label_says_when_there_is_no_signal)
{
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", CaptureState::NoSignal, 0, 0, 333333),
		 std::string("AVerMedia HD Capture GC573 1, no signal"));
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", CaptureState::NoSignal, 1920, 1080, 333333),
		 std::string("AVerMedia HD Capture GC573 1, no signal"));
}

TEST(capture_label_reads_no_signal_when_flowing_without_a_size)
{
	CHECK_EQ(CaptureLabel("AVerMedia HD Capture GC573 1", CaptureState::Flowing, 0, 0, 333333),
		 std::string("AVerMedia HD Capture GC573 1, no signal"));
}

TEST(capture_label_says_when_there_is_no_device)
{
	CHECK_EQ(CaptureLabel("", CaptureState::Starting, 0, 0, 333333), std::string("No capture device"));
	CHECK_EQ(CaptureLabel("", CaptureState::Flowing, 1920, 1080, 333333), std::string("No capture device"));
}
