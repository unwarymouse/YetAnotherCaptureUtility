// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/selftest_record.h"
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include "app/selftest_common.h"
#include "core/clock.h"
#include "core/frame_stats.h"
#include "core/record_presets.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"
#include "output/output_stage.h"

namespace yavcu::selftest {
namespace {

// What the stage did in one measuring period of 3 seconds.
struct Period {
	uint64_t handed_off = 0;
	uint64_t presented = 0;
	uint64_t dropped = 0;
	Picture picture;
	bool captured = false;
	uint32_t white = 0; // white pixels in the picture's row at 75 % of its height
};

// The pattern's white bar (40 pixels of 640) is whole in the row: it is not cut by the right edge.
bool BarWhole(const Picture &picture, uint32_t y)
{
	return picture.width >= 40 && (!IsWhite(picture.at(picture.width - 1, y)) || IsWhite(picture.at(picture.width - 40, y)));
}

// 3 seconds of the stage's frames, then its picture (a frame with the moving bar cut by the right edge is replaced, at most six
// captures, as CheckPresentedPicture does).
Period Measure(OutputStage &stage, Engine &engine)
{
	Period period;
	const uint64_t handoffs_before = engine.tap().handoffs();
	const StatsSnapshot before = stage.stats();
	PumpFor(3000);
	const StatsSnapshot after = stage.stats();
	period.handed_off = engine.tap().handoffs() - handoffs_before;
	period.presented = after.presented - before.presented;
	period.dropped = after.dropped - before.dropped;
	for (int attempt = 0; attempt < 6; ++attempt) {
		period.captured = CapturePicture(stage, &period.picture);
		if (!period.captured)
			break;
		const uint32_t row = period.picture.height * 3 / 4;
		period.white = 0;
		for (uint32_t x = 0; x < period.picture.width; ++x)
			period.white += IsWhite(period.picture.at(x, row)) ? 1 : 0;
		if (BarWhole(period.picture, row))
			break;
	}
	return period;
}

// The picture is the pattern's: its background at 10 % of its width and height and a white bar of 5 to 15 % of the row at 75 % of the
// height, at the size of the back buffer.
bool PatternPicture(const Period &period, uint32_t width, uint32_t height)
{
	return period.captured && period.picture.width == width && period.picture.height == height &&
	       IsBackground(period.picture.at(width / 10, height / 10)) && period.white * 20 >= width &&
	       period.white * 100 <= width * 15;
}

std::string PeriodText(const char *what, const Period &p)
{
	char text[256];
	std::snprintf(text, sizeof(text), "%s: %llu frames handed off, %llu presented, %llu dropped, picture %ux%u with %u white pixels in its "
					  "row at 75 %%",
		      what, (unsigned long long)p.handed_off, (unsigned long long)p.presented, (unsigned long long)p.dropped,
		      p.picture.width, p.picture.height, p.white);
	return text;
}

} // namespace

void CheckRecordingStage(OutputStage &stage, Engine &engine)
{
	const ULONGLONG section_start_ms = GetTickCount64();
	Line("The recording and the output stage: 3 seconds of the 640x360 pattern at 30 fps without, then with a recording (x264, High, MKV)");
	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	const std::filesystem::path folder = std::filesystem::path(temp) / "yavcu-selftest-record";
	std::error_code ec;
	std::filesystem::remove_all(folder, ec);
	std::filesystem::create_directories(folder, ec);

	const Period without = Measure(stage, engine);
	Line(PeriodText("without a recording", without));

	RecordJob job;
	job.path = (folder / "selftest.mkv").string();
	job.format = RecordFormat::Mkv;
	job.encoder = RecordEncoder::X264;
	job.quality = RecordQuality::High;
	job.source_rate = FrameRate{30, 1};
	const uint64_t start_ns = NowNs();
	const std::string reason = engine.startRecording(job);
	const double start_ms = (double)(NowNs() - start_ns) / 1e6;
	if (!reason.empty())
		Line("the recording was refused: " + reason);
	Check(reason.empty(), "the recording starts");
	Period with;
	bool running = false;
	if (reason.empty()) {
		running = engine.recording();
		with = Measure(stage, engine);
		Line(PeriodText("with a recording", with));
		running = running && engine.recording();
		const uint64_t stop_ns = NowNs();
		engine.stopRecording();
		char line[256];
		std::snprintf(line, sizeof(line), "the recording started in %.0f ms and stopped in %.0f ms", start_ms,
			      (double)(NowNs() - stop_ns) / 1e6);
		Line(line);
	}
	Check(running && !engine.recording(), "the recording ran through the period and has stopped");

	// The stage's size is the back buffer's (400x300 here); both pictures are judged by the pattern's colours at that size.
	const uint32_t w = without.picture.width, h = without.picture.height;
	const uint64_t base = without.presented;
	const uint64_t diff = with.presented > base ? with.presented - base : base - with.presented;
	Check(base >= 75 && diff * 20 <= base && PatternPicture(without, w, h) && PatternPicture(with, w, h),
	      "while recording, the output stage presents as many frames (within 5 %) and the same picture as without");
	std::filesystem::remove_all(folder, ec);

	const double took_s = (double)(GetTickCount64() - section_start_ms) / 1000.0;
	char line[160];
	std::snprintf(line, sizeof(line), "the recording section took %.1f s", took_s);
	Line(line);
	Check(took_s <= 15.0, "the recording section takes at most 15 seconds");
}

} // namespace yavcu::selftest
