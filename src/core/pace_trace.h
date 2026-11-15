// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yavcu {

// One present of a source frame, as the output thread saw it. Every time is NowNs(); 0 is "not seen".
struct PacePresent {
	uint64_t wait_start_ns = 0;  // before waitForPace
	uint64_t wait_end_ns = 0;    // after waitForPace returned
	bool wait_timed_out = false; // the wait ran into its time limit
	uint64_t present_end_ns = 0; // after the present call returned
	uint32_t present_count = 0;  // the swap chain's running count of this present (0: unknown)
	bool generated = false;      // the in-between frame
	uint64_t display_ns = 0;     // the screen time of this present (0 until it is seen)
};

// What happened to one presented source frame (diagnostic trace of the output thread's present loop).
struct PaceRecord {
	uint64_t pickup_ns = 0;      // the engine picked the frame up
	uint64_t capture_ts_ns = 0;  // the source's own timestamp (not the NowNs() clock)
	uint64_t popped_ns = 0;      // the output thread popped the frame (before acquire)
	uint64_t acquired_ns = 0;    // after acquire returned (the generator's work included)
	uint32_t frames = 1;         // presents of this source frame: 1, or 2 with frame generation
	uint32_t dropped_before = 0; // older frames dropped at this pop
	bool left_out = false;       // the in-between frame was left out (catch-up): frames is 1 though a pair was planned
	PacePresent presents[2];     // index 0 first; the real frame is presents[frames - 1]
};

// The figures of one group of records, in nanoseconds (signed: a difference may come out negative).
struct PaceGroupSummary {
	uint64_t count = 0;
	uint64_t blocked = 0; // waits before the first present that took 1 ms or more
	int64_t wait_median_ns = 0;
	int64_t wait_max_ns = 0;
	int64_t lag_median_ns = 0; // the catch-up's lag of the frame (PaceLagNs): the backlog figure
	int64_t pickup_to_popped_median_ns = 0;
	int64_t popped_to_acquired_median_ns = 0;
	int64_t pickup_to_present_median_ns = 0;  // pickup to the end of the real present
	uint64_t with_display = 0;                // records whose real present has a screen time
	uint64_t without_display = 0;             // records without one: left out of the next two
	int64_t present_to_display_median_ns = 0; // end of the real present to its screen time
	int64_t pickup_to_display_median_ns = 0;  // pickup to the real present's screen time
};

struct PaceSummary {
	PaceGroupSummary two;     // records with 2 frames
	PaceGroupSummary skipped; // records with 1 frame whose in-between frame was left out (PaceRecord::left_out)
	PaceGroupSummary one;     // records with 1 frame and no in-between frame planned
};

PaceSummary SummarizePace(const std::vector<PaceRecord> &records);

// "12.35" or "-0.40": whole nanoseconds rounded to hundredths of a millisecond, built from integers.
std::string PaceMsText(int64_t ns);

// The "pace:" report lines of a summary (information lines, one per group).
std::vector<std::string> PaceSummaryLines(const PaceSummary &summary);

// The trace as a CSV text: a header line, then one line per record, LF line ends, plain ASCII. Times are
// in microseconds relative to the first record's pickup_ns (the capture timestamp relative to the first
// record's own capture_ts_ns, as it is another clock); 0 is "not seen" in every time column except two:
// row 0's pickup_us and capture_us are 0 by construction (each is relative to itself), so an analysis that
// takes 0 as missing must not drop row 0 for them. The last column, left_out, is 1 when the record's
// in-between frame was left out (frames is 1 then, and p0 is the real frame), else 0.
std::string PaceCsv(const std::vector<PaceRecord> &records);

} // namespace yavcu
