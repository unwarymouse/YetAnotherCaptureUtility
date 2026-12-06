// SPDX-License-Identifier: GPL-2.0-or-later
// Plan 27 (recording): starts the engine from dist\bin\64bit and checks OBS's encoder plugins and libobs's recording canvas (the
// recording's rate, NV12, Rec. 709, partial range) without a capture card. The later tasks add the recordings themselves.
// Usage: yavcu_record_check [report path]. The report holds the lines printed; the exit code is 1 when a line failed.
#include <windows.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#include "core/foreground_guard.h"
#include "core/plugin_list.h"
#include "core/record_presets.h"
#include "engine/check_silence.h"
#include "engine/engine.h"
#include "engine/frame_tap.h"

namespace {

// libobs's video_format values (media-io/video-io.h), as ints: the checks do not see libobs's headers.
constexpr int kVideoFormatNv12 = 2;
constexpr int kVideoFormatBgra = 7;

int g_failures = 0;
FILE *g_report = nullptr;

// A line to the console and to the report file.
void Say(const char *format, ...)
{
	char line[1024];
	va_list args;
	va_start(args, format);
	std::vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	std::fputs(line, stdout);
	std::fflush(stdout);
	if (g_report) {
		std::fputs(line, g_report);
		std::fflush(g_report);
	}
}

void Check(bool ok, const char *what)
{
	Say("[%s] %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		++g_failures;
}

void Section(const char *title)
{
	Say("\n== %s ==\n", title);
}

bool WaitFor(const std::function<bool()> &done, DWORD timeout_ms)
{
	const DWORD start = GetTickCount();
	while (GetTickCount() - start < timeout_ms) {
		if (done())
			return true;
		Sleep(20);
	}
	return done();
}

// Takes every published frame for ms milliseconds: the tap publishes only while its queue has room.
void Drain(yavcu::FrameTap &tap, DWORD ms)
{
	yavcu::FrameMessage message;
	const DWORD start = GetTickCount();
	while (GetTickCount() - start < ms) {
		while (tap.pop(&message)) {
		}
		Sleep(5);
	}
}

uint64_t Median(std::vector<uint64_t> values)
{
	std::sort(values.begin(), values.end());
	return values.empty() ? 0 : values[values.size() / 2];
}

constexpr int kPoints = 10;
constexpr uint32_t kRows[2] = {90, 270};

// kPoints pixels along the row y of the newest frame (x from 32 in steps of 64); false when one cannot be read.
bool ReadRow(yavcu::Engine &engine, uint32_t y, uint8_t out[kPoints][4])
{
	for (int i = 0; i < kPoints; ++i)
		if (!engine.canvasPixelForCheck(32 + 64 * (uint32_t)i, y, out[i]))
			return false;
	return true;
}

void PrintRow(const char *label, uint32_t y, uint8_t row[kPoints][4])
{
	Say("%s, y = %u (B G R):", label, y);
	for (int i = 0; i < kPoints; ++i)
		Say(" %u,%u,%u", row[i][0], row[i][1], row[i][2]);
	Say("\n");
}

int MostDifferent(uint8_t a[kPoints][4], uint8_t b[kPoints][4])
{
	int most = 0;
	for (int i = 0; i < kPoints; ++i)
		for (int c = 0; c < 3; ++c)
			most = std::max(most, std::abs((int)a[i][c] - (int)b[i][c]));
	return most;
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());
	// The check stays in the background, and silent unless YAVCU_CHECK_SOUND=1 (engine/check_silence.h).
	yavcu::ForegroundGuard foreground_guard;
	if (argc > 1)
		g_report = _wfsopen(argv[1], L"w", _SH_DENYWR);
	std::string sound_detail;
	const bool sound_ok = yavcu::SilenceChecks(&sound_detail);
	Say("%s\n", sound_detail.c_str());
	Check(sound_ok || yavcu::CheckSoundWanted(), "the check's sound is silent, or real sound was asked for");

	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	const std::string folder = std::string(temp) + "yavcu-record-check";
	CreateDirectoryA(folder.c_str(), nullptr);
	const std::string log_path = folder + "\\yavcu-record-check.log";
	const std::string plugin_config = folder + "\\plugin_config";

	yavcu::Engine engine;
	std::string error;

	Section("encoders (plan 27)");
	const bool started = engine.start(log_path, plugin_config, &error);
	if (!started)
		Say("start error: %s\n", error.c_str());
	Check(started, "engine starts");
	if (!started) {
		if (g_report)
			std::fclose(g_report);
		return 1;
	}
	Say("graphics adapter: %s\n", engine.adapterName().c_str());
	for (yavcu::RecordEncoder encoder : yavcu::AllRecordEncoders())
		Say("encoder %s: %s\n", yavcu::RecordEncoderIniValue(encoder),
		    engine.recordEncoderAvailable(encoder) ? "available" : "not available");
	Check(engine.recordEncoderAvailable(yavcu::RecordEncoder::X264), "x264 is available");
	if (engine.adapterName().find("AMD Radeon RX") != std::string::npos)
		Check(engine.recordEncoderAvailable(yavcu::RecordEncoder::Amd), "the AMD H.264 encoder is available on an AMD card");
	else
		Say("the AMD H.264 encoder is available on an AMD card: not judged (the adapter is not an AMD Radeon RX)\n");
	engine.stop();

	// Decision 8: what the five plugins add to Engine::start. Five starts each way, alternating; the encoders section's start was
	// the first, so the files are in the disk cache. Not judged: the controller reads the line.
	Section("start-up time (decision 8)");
	std::vector<uint64_t> without, with;
	for (int i = 0; i < 5; ++i) {
		for (bool encoders : {false, true}) {
			yavcu::SetUsedObsPluginsForCheck(encoders);
			const bool ok = engine.start(log_path, plugin_config, &error);
			if (!ok)
				Say("start error: %s\n", error.c_str());
			Check(ok, encoders ? "engine starts with the encoder plugins" : "engine starts without the encoder plugins");
			(encoders ? with : without).push_back(engine.lastStartMsForCheck());
			engine.stop();
		}
	}
	yavcu::SetUsedObsPluginsForCheck(true);
	const auto list = [](const std::vector<uint64_t> &v) {
		std::string text;
		for (uint64_t ms : v)
			text += (text.empty() ? "" : " ") + std::to_string(ms);
		return text;
	};
	Say("start-ups without (ms): %s\nstart-ups with (ms): %s\n", list(without).c_str(), list(with).c_str());
	const uint64_t median_without = Median(without), median_with = Median(with);
	Say("start-up: median %llu ms without the encoder plugins, %llu ms with them (%+lld ms)\n", (unsigned long long)median_without,
	    (unsigned long long)median_with, (long long)median_with - (long long)median_without);

	Section("recording canvas (spike)");
	const bool restarted = engine.start(log_path, plugin_config, &error);
	if (!restarted)
		Say("start error: %s\n", error.c_str());
	Check(restarted, "engine starts again");
	if (!restarted) {
		if (g_report)
			std::fclose(g_report);
		return 1;
	}
	engine.setCanvasSize(640, 360);
	engine.setTestPattern(640, 360, 60);
	yavcu::FrameTap &tap = engine.tap();
	uint32_t w = 0, h = 0;
	const bool sized = WaitFor([&] { return engine.sourceSize(&w, &h); }, 3000);
	Check(sized && w == 640 && h == 360, "the test pattern reports 640x360 within 3 seconds");
	const bool first = WaitFor([&] { return tap.handoffs() > 0; }, 3000);
	Drain(tap, 500);
	uint8_t live[2][kPoints][4] = {}, recorded[2][kPoints][4] = {}, back[2][kPoints][4] = {};
	const bool read_live = first && ReadRow(engine, kRows[0], live[0]) && ReadRow(engine, kRows[1], live[1]);
	Check(read_live, "pixels of the live canvas can be read");
	PrintRow("live canvas", kRows[0], live[0]);
	PrintRow("live canvas", kRows[1], live[1]);

	const yavcu::RecordCanvas canvas = yavcu::RecordCanvasFor({60000, 1001}, false);
	Say("recording canvas for 60000/1001: %u/%u fps, divisor %u\n", canvas.rate.num, canvas.rate.den, canvas.divisor);
	const bool switched = engine.setRecordCanvasForCheck(&canvas);
	Check(switched, "libobs takes the recording canvas");
	uint32_t num = 0, den = 0;
	int format = -1;
	const bool info = engine.canvasInfoForCheck(&num, &den, &format);
	Say("canvas: %u/%u fps, output format %d (NV12 is %d, BGRA is %d)\n", num, den, format, kVideoFormatNv12,
	    kVideoFormatBgra);
	Check(info && num == 120000 && den == 1001 && format == kVideoFormatNv12, "the recording canvas is 120000/1001 fps NV12");
	Drain(tap, 500);
	const uint64_t before = tap.handoffs();
	Drain(tap, 1000);
	const uint64_t published = tap.handoffs() - before;
	Say("frames published in 1 second on the recording canvas: %llu\n", (unsigned long long)published);
	Check(published >= 50, "the frame tap still publishes frames on the recording canvas");
	const bool read_recorded = ReadRow(engine, kRows[0], recorded[0]) && ReadRow(engine, kRows[1], recorded[1]);
	Check(read_recorded, "pixels of the recording canvas can be read");
	PrintRow("recording canvas", kRows[0], recorded[0]);
	PrintRow("recording canvas", kRows[1], recorded[1]);
	const int most = MostDifferent(live[0], recorded[0]);
	Say("the largest difference at y = %u: %d\n", kRows[0], most);
	Check(read_live && read_recorded && most <= 2, "the picture on the recording canvas matches the live canvas");

	const bool switched_back = engine.setRecordCanvasForCheck(nullptr);
	Check(switched_back, "libobs takes the live canvas back");
	const bool info_back = engine.canvasInfoForCheck(&num, &den, &format);
	Say("canvas: %u/%u fps, output format %d\n", num, den, format);
	Check(info_back && num == 120 && den == 1 && format == kVideoFormatBgra, "the live canvas is back: 120/1 fps BGRA");
	Drain(tap, 500);
	const bool read_back = ReadRow(engine, kRows[0], back[0]);
	PrintRow("live canvas again", kRows[0], back[0]);
	Check(read_back && MostDifferent(live[0], back[0]) <= 2, "the picture on the live canvas is the same again");

	engine.stop();
	Say("\n%d failure(s)\n", g_failures);
	if (g_report)
		std::fclose(g_report);
	return g_failures ? 1 : 0;
}
