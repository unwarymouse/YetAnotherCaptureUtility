// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/pace_trace.h"
#include <algorithm>
#include "core/pace_catch_up.h"

namespace yavcu {

namespace {

constexpr int64_t kBlockedNs = 1'000'000; // a wait of 1 ms or more counts as blocked

int64_t Diff(uint64_t later, uint64_t earlier)
{
	return (int64_t)later - (int64_t)earlier;
}

// The lower middle value of an even count; 0 for none. Sorts its argument.
int64_t Median(std::vector<int64_t> &values)
{
	if (values.empty())
		return 0;
	std::sort(values.begin(), values.end());
	return values[(values.size() - 1) / 2];
}

PaceGroupSummary SummarizeGroup(const std::vector<const PaceRecord *> &records)
{
	PaceGroupSummary out;
	out.count = records.size();
	std::vector<int64_t> waits, lags, to_popped, to_acquired, to_present, present_to_display, to_display;
	for (const PaceRecord *record : records) {
		const PacePresent &first = record->presents[0];
		const PacePresent &real = record->presents[record->frames - 1];
		const int64_t wait = Diff(first.wait_end_ns, first.wait_start_ns);
		waits.push_back(wait);
		if (wait >= kBlockedNs)
			++out.blocked;
		lags.push_back((int64_t)PaceLagNs(record->pickup_ns, first.wait_end_ns, record->popped_ns, record->acquired_ns));
		to_popped.push_back(Diff(record->popped_ns, record->pickup_ns));
		to_acquired.push_back(Diff(record->acquired_ns, record->popped_ns));
		to_present.push_back(Diff(real.present_end_ns, record->pickup_ns));
		if (real.display_ns) {
			++out.with_display;
			present_to_display.push_back(Diff(real.display_ns, real.present_end_ns));
			to_display.push_back(Diff(real.display_ns, record->pickup_ns));
		} else {
			++out.without_display;
		}
	}
	if (!waits.empty())
		out.wait_max_ns = *std::max_element(waits.begin(), waits.end());
	out.wait_median_ns = Median(waits);
	out.lag_median_ns = Median(lags);
	out.pickup_to_popped_median_ns = Median(to_popped);
	out.popped_to_acquired_median_ns = Median(to_acquired);
	out.pickup_to_present_median_ns = Median(to_present);
	out.present_to_display_median_ns = Median(present_to_display);
	out.pickup_to_display_median_ns = Median(to_display);
	return out;
}

std::string GroupLine(const char *what, const PaceGroupSummary &g)
{
	std::string line = std::string("pace: ") + what + ": " + std::to_string(g.count) +
			   (g.count == 1 ? " record" : " records");
	if (g.count == 0)
		return line;
	line += ", the wait before the first present blocked 1 ms or more " + std::to_string(g.blocked) +
		" times (median " + PaceMsText(g.wait_median_ns) + " ms, max " + PaceMsText(g.wait_max_ns) + " ms)";
	line += ", lag median " + PaceMsText(g.lag_median_ns) + " ms";
	line += ", pickup to popped median " + PaceMsText(g.pickup_to_popped_median_ns) + " ms";
	line += ", popped to acquired median " + PaceMsText(g.popped_to_acquired_median_ns) + " ms";
	line += ", pickup to the real present's end median " + PaceMsText(g.pickup_to_present_median_ns) + " ms";
	line += ", that end to the screen median " + PaceMsText(g.present_to_display_median_ns) + " ms";
	line += ", pickup to the screen median " + PaceMsText(g.pickup_to_display_median_ns) + " ms (" +
		std::to_string(g.with_display) + " with a screen time, " + std::to_string(g.without_display) +
		" without, left out of the last two)";
	return line;
}

// Microseconds relative to base_ns, rounded to the nearest; 0 for an unseen time (0 ns).
std::string RelativeUs(uint64_t ns, uint64_t base_ns)
{
	if (ns == 0)
		return "0";
	const int64_t diff = Diff(ns, base_ns);
	const int64_t us = diff >= 0 ? (diff + 500) / 1000 : -((-diff + 500) / 1000);
	return std::to_string(us);
}

} // namespace

PaceSummary SummarizePace(const std::vector<PaceRecord> &records)
{
	std::vector<const PaceRecord *> two, skipped, one;
	for (const PaceRecord &record : records) {
		if (record.frames == 2)
			two.push_back(&record);
		else if (record.frames == 1)
			(record.left_out ? skipped : one).push_back(&record);
	}
	PaceSummary summary;
	summary.two = SummarizeGroup(two);
	summary.skipped = SummarizeGroup(skipped);
	summary.one = SummarizeGroup(one);
	return summary;
}

std::string PaceMsText(int64_t ns)
{
	const bool negative = ns < 0;
	const uint64_t magnitude = negative ? (uint64_t)0 - (uint64_t)ns : (uint64_t)ns;
	const uint64_t hundredths = (magnitude + 5'000) / 10'000; // 1 ms = 100 hundredths = 1'000'000 ns
	const uint64_t fraction = hundredths % 100;
	return std::string(negative && hundredths ? "-" : "") + std::to_string(hundredths / 100) + "." +
	       (fraction < 10 ? "0" : "") + std::to_string(fraction);
}

std::vector<std::string> PaceSummaryLines(const PaceSummary &summary)
{
	return {GroupLine("2 frames per source frame", summary.two),
		GroupLine("1 frame per source frame, in-between frame left out", summary.skipped),
		GroupLine("1 frame per source frame, no in-between frame", summary.one)};
}

std::string PaceCsv(const std::vector<PaceRecord> &records)
{
	std::string csv = "seq,frames,dropped_before,pickup_us,capture_us,popped_us,acquired_us";
	for (const char *p : {"p0", "p1"}) {
		const std::string prefix = std::string(",") + p + "_";
		csv += prefix + "wait_start_us" + prefix + "wait_end_us" + prefix + "wait_timed_out" + prefix +
		       "present_end_us" + prefix + "present_count" + prefix + "generated" + prefix + "display_us";
	}
	csv += ",left_out\n";
	if (records.empty())
		return csv;
	const uint64_t base = records.front().pickup_ns;
	const uint64_t capture_base = records.front().capture_ts_ns;
	uint64_t seq = 0;
	for (const PaceRecord &r : records) {
		csv += std::to_string(seq++) + "," + std::to_string(r.frames) + "," + std::to_string(r.dropped_before) + "," +
		       RelativeUs(r.pickup_ns, base) + "," + RelativeUs(r.capture_ts_ns, capture_base) + "," +
		       RelativeUs(r.popped_ns, base) + "," + RelativeUs(r.acquired_ns, base);
		for (const PacePresent &p : r.presents) {
			csv += "," + RelativeUs(p.wait_start_ns, base) + "," + RelativeUs(p.wait_end_ns, base) + "," +
			       (p.wait_timed_out ? "1" : "0") + "," + RelativeUs(p.present_end_ns, base) + "," +
			       std::to_string(p.present_count) + "," + (p.generated ? "1" : "0") + "," +
			       RelativeUs(p.display_ns, base);
		}
		csv += r.left_out ? ",1\n" : ",0\n";
	}
	return csv;
}

} // namespace yavcu
