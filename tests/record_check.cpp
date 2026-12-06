// SPDX-License-Identifier: GPL-2.0-or-later
// Plan 27 (recording): starts the engine from dist\bin\64bit and checks OBS's encoder plugins, libobs's recording canvas (the
// recording's rate, NV12, Rec. 709, partial range) and the recordings of the test pattern without a capture card. ffprobe (from
// the OBS dependency pack, YAVCU_FFPROBE) reads the files, which are written to a folder of the check's own in %TEMP% and removed
// at the end.
// Usage: yavcu_record_check [report path]. The report holds the lines printed; the exit code is 1 when a line failed.
#include <windows.h>
#include <algorithm>
#include <cmath>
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

// A section's time, printed at its end.
struct SectionTime {
	ULONGLONG start = GetTickCount64();
	void print() const { Say("section time: %.1f s\n", (double)(GetTickCount64() - start) / 1000.0); }
};

std::wstring Wide(const std::string &utf8)
{
	const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
	std::wstring out(size > 0 ? (size_t)size : 1, L'\0');
	if (size > 0)
		MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), size);
	out.resize(out.size() - 1);
	return out;
}

// One stream of a file as ffprobe reads it. width, height and frames are 0 for an audio stream; duration is -1 when ffprobe gives
// none (MKV keeps it in the stream's DURATION tag, MP4 and AVI in the stream).
struct ProbeStream {
	std::string type;
	std::string codec;
	int width = 0;
	int height = 0;
	long frames = 0;
	double duration = -1.0;
	double start = -1e9; // start_time in seconds; -1e9 when ffprobe gives none
};

double ParseDuration(const std::string &text)
{
	// "5.033333" or the tag's "00:00:05.033000000"; "N/A" gives -1.
	int h = 0, m = 0;
	double sec = 0;
	if (sscanf_s(text.c_str(), "%d:%d:%lf", &h, &m, &sec) == 3)
		return h * 3600.0 + m * 60.0 + sec;
	char *end = nullptr;
	const double value = std::strtod(text.c_str(), &end);
	return end != text.c_str() ? value : -1.0;
}

// Runs ffprobe on the file without a window, its output through a pipe, for at most 30 s. ffprobe's default output (one
// key=value line each, between [STREAM] and [/STREAM]) is read by key: its csv output has ffprobe's own field order.
std::vector<ProbeStream> Probe(const std::string &path)
{
	std::vector<ProbeStream> rows;
	SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
	HANDLE read_end = nullptr, write_end = nullptr;
	if (!CreatePipe(&read_end, &write_end, &sa, 0))
		return rows;
	SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
	std::wstring command = L"\"" + Wide(YAVCU_FFPROBE) +
			       L"\" -v error -count_frames -show_entries "
			       L"stream=codec_type,codec_name,width,height,nb_read_frames,duration,start_time:stream_tags=DURATION -of default \"" +
			       Wide(path) + L"\"";
	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdOutput = write_end;
	startup.hStdError = write_end;
	startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	PROCESS_INFORMATION process = {};
	const BOOL created = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
					    &startup, &process);
	CloseHandle(write_end);
	if (!created) {
		CloseHandle(read_end);
		Say("ffprobe could not be started (error %lu)\n", GetLastError());
		return rows;
	}
	std::string output;
	const ULONGLONG start = GetTickCount64();
	for (;;) {
		DWORD available = 0;
		if (!PeekNamedPipe(read_end, nullptr, 0, nullptr, &available, nullptr))
			break; // the pipe is closed: ffprobe has ended
		if (available) {
			char buffer[4096];
			DWORD got = 0;
			if (!ReadFile(read_end, buffer, std::min<DWORD>(available, sizeof(buffer)), &got, nullptr) || !got)
				break;
			output.append(buffer, got);
			continue;
		}
		if (GetTickCount64() - start > 30000) {
			Say("ffprobe did not end within 30 s\n");
			TerminateProcess(process.hProcess, 1);
			break;
		}
		Sleep(10);
	}
	WaitForSingleObject(process.hProcess, 5000);
	CloseHandle(process.hProcess);
	CloseHandle(process.hThread);
	CloseHandle(read_end);
	ProbeStream row;
	size_t pos = 0;
	while (pos < output.size()) {
		size_t end = output.find('\n', pos);
		if (end == std::string::npos)
			end = output.size();
		std::string line = output.substr(pos, end - pos);
		pos = end + 1;
		while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
			line.pop_back();
		if (line == "[STREAM]") {
			row = ProbeStream();
			continue;
		}
		if (line == "[/STREAM]") {
			rows.push_back(row);
			continue;
		}
		const size_t eq = line.find('=');
		if (eq == std::string::npos) {
			if (!line.empty())
				Say("ffprobe: %s\n", line.c_str());
			continue;
		}
		const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
		if (key == "codec_type")
			row.type = value;
		else if (key == "codec_name")
			row.codec = value;
		else if (key == "width")
			row.width = std::atoi(value.c_str());
		else if (key == "height")
			row.height = std::atoi(value.c_str());
		else if (key == "nb_read_frames")
			row.frames = std::atol(value.c_str());
		else if (key == "start_time" && value != "N/A")
			row.start = std::atof(value.c_str());
		else if ((key == "duration" || key == "TAG:DURATION") && row.duration < 0)
			row.duration = ParseDuration(value);
	}
	for (ProbeStream &r : rows)
		if (r.type == "audio")
			r.width = r.height = 0, r.frames = 0;
	return rows;
}

void PrintProbe(const std::string &path, const std::vector<ProbeStream> &rows)
{
	const size_t slash = path.find_last_of('\\');
	Say("probe %s:", (slash == std::string::npos ? path : path.substr(slash + 1)).c_str());
	if (rows.empty())
		Say(" no streams");
	for (const ProbeStream &r : rows) {
		if (r.type == "video")
			Say(" [video %s %dx%d, %ld frames, %.3f s from %.3f s]", r.codec.c_str(), r.width, r.height, r.frames, r.duration,
			    r.start);
		else
			Say(" [%s %s, %.3f s from %.3f s]", r.type.c_str(), r.codec.c_str(), r.duration, r.start);
	}
	Say("\n");
}

int CountType(const std::vector<ProbeStream> &rows, const char *type)
{
	return (int)std::count_if(rows.begin(), rows.end(), [&](const ProbeStream &r) { return r.type == type; });
}

const ProbeStream *FirstOf(const std::vector<ProbeStream> &rows, const char *type)
{
	for (const ProbeStream &r : rows)
		if (r.type == type)
			return &r;
	return nullptr;
}

bool FileExists(const std::string &path)
{
	const DWORD attributes = GetFileAttributesW(Wide(path).c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

void PrintSound(const yavcu::RecordSoundCounts &c)
{
	Say("sound packets: %llu direct, %llu lined up with the video, %llu dropped (%llu frames); video timing %s %lld ns\n",
	    (unsigned long long)c.direct, (unsigned long long)c.adjusted, (unsigned long long)c.dropped,
	    (unsigned long long)c.dropped_frames, c.adjust_known ? "known," : "not known,", (long long)c.adjust_ns);
	if (c.lead_known)
		Say("sound times less forwarding times: %.1f to %.1f ms\n", (double)c.lead_min_ns / 1e6, (double)c.lead_max_ns / 1e6);
}

int MostDifferent(uint8_t a[kPoints][4], uint8_t b[kPoints][4])
{
	int most = 0;
	for (int i = 0; i < kPoints; ++i)
		for (int c = 0; c < 3; ++c)
			most = std::max(most, std::abs((int)a[i][c] - (int)b[i][c]));
	return most;
}

// Removes the check's files folder and what is in it (only files: the recordings).
void RemoveFolder(const std::string &folder)
{
	WIN32_FIND_DATAW found;
	const std::wstring dir = Wide(folder);
	HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &found);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
				DeleteFileW((dir + L"\\" + found.cFileName).c_str());
		} while (FindNextFileW(find, &found));
		FindClose(find);
	}
	RemoveDirectoryW(dir.c_str());
}

bool CanvasIs(yavcu::Engine &engine, uint32_t fps_num, uint32_t fps_den, int format, const char *label)
{
	uint32_t num = 0, den = 0;
	int f = -1;
	const bool info = engine.canvasInfoForCheck(&num, &den, &f);
	Say("canvas %s: %u/%u fps, output format %d\n", label, num, den, f);
	return info && num == fps_num && den == fps_den && f == format;
}

// A recording of `seconds` of the current source; the file is probed afterwards. The reason startRecording gave (empty: it ran).
std::string Record(yavcu::Engine &engine, const yavcu::RecordJob &job, DWORD ms, std::vector<ProbeStream> *rows,
		   const std::function<void()> &during = nullptr)
{
	const std::string reason = engine.startRecording(job);
	if (!reason.empty()) {
		Say("startRecording refused %s: %s\n", job.path.c_str(), reason.c_str());
		return reason;
	}
	Drain(engine.tap(), ms / 2);
	if (during)
		during();
	Drain(engine.tap(), ms - ms / 2);
	engine.stopRecording();
	*rows = Probe(job.path);
	PrintProbe(job.path, *rows);
	return reason;
}

bool FramesNear(const ProbeStream *video, long expected, long tolerance)
{
	return video && std::labs(video->frames - expected) <= tolerance;
}

// One video stream of the codec at the size with expected +- 6 frames, and one audio stream of the codec.
bool Standard(const std::vector<ProbeStream> &rows, const char *video_codec, int width, int height, long expected,
	      const char *audio_codec)
{
	const ProbeStream *video = FirstOf(rows, "video");
	const ProbeStream *audio = FirstOf(rows, "audio");
	return CountType(rows, "video") == 1 && CountType(rows, "audio") == 1 && video->codec == video_codec &&
	       video->width == width && video->height == height && FramesNear(video, expected, 6) && audio->codec == audio_codec;
}

bool WaitForPattern(yavcu::Engine &engine, uint32_t width, uint32_t height)
{
	uint32_t w = 0, h = 0;
	const bool sized = WaitFor([&] { return engine.sourceSize(&w, &h) && w == width && h == height; }, 3000);
	// The tap publishes only while its queue has room, so the frames are taken while it waits.
	const uint64_t before = engine.tap().handoffs();
	yavcu::FrameMessage message;
	return sized && WaitFor(
				[&] {
					while (engine.tap().pop(&message)) {
					}
					return engine.tap().handoffs() > before;
				},
				3000);
}

void RunRecordings(yavcu::Engine &engine, const std::string &folder)
{
	const std::string files = folder + "\\files";
	RemoveFolder(files); // a run that ended early may have left some
	CreateDirectoryW(Wide(files).c_str(), nullptr);
	auto job = [&](const char *name, yavcu::RecordFormat format, yavcu::RecordQuality quality,
		       yavcu::RecordEncoder encoder = yavcu::RecordEncoder::X264) {
		yavcu::RecordJob j;
		j.format = format;
		j.quality = quality;
		j.encoder = encoder;
		j.source_rate = {30, 1};
		j.path = files + "\\" + name + "." + yavcu::RecordExtension(format, quality);
		return j;
	};
	using yavcu::RecordFormat;
	using yavcu::RecordQuality;
	std::vector<ProbeStream> rows;

	// -- The recordings, with the canvas read during the first one (printed in its own section below).
	Section("recording (plan 27)");
	SectionTime recording_time;
	engine.setCanvasSize(640, 360);
	engine.setTestPattern(640, 360, 30, true); // silent sound: a real carrier of sound
	Check(WaitForPattern(engine, 640, 360), "the test pattern with sound shows 640x360 frames within 3 seconds");
	bool canvas_recording = false;
	yavcu::RecordJob mkv = job("x264", RecordFormat::Mkv, RecordQuality::High);
	std::string reason = Record(engine, mkv, 5000, &rows, [&] {
		canvas_recording = CanvasIs(engine, 120, 1, kVideoFormatNv12, "during the first recording");
	});
	const bool canvas_after = CanvasIs(engine, 120, 1, kVideoFormatBgra, "after stopRecording");
	const yavcu::RecordSoundCounts first_sound = engine.recordSoundForCheck();
	PrintSound(first_sound);
	Check(reason.empty() && Standard(rows, "h264", 640, 360, 150, "aac"),
	      "x264 to MKV: one H.264 video stream of 640x360 with 150 +- 6 frames and one AAC audio stream");
	Check(first_sound.direct > 0 && first_sound.adjusted == 0 && first_sound.dropped == 0,
	      "the test pattern's sound (libobs's clock) is sent on with its own times, none dropped");

	reason = Record(engine, job("x264-hybrid", RecordFormat::HybridMp4, RecordQuality::High), 5000, &rows);
	Check(reason.empty() && Standard(rows, "h264", 640, 360, 150, "aac"),
	      "x264 to Hybrid MP4: one H.264 video stream of 640x360 with 150 +- 6 frames and one AAC audio stream");

	reason = Record(engine, job("x264-mp4", RecordFormat::Mp4, RecordQuality::High), 5000, &rows);
	Check(reason.empty() && Standard(rows, "h264", 640, 360, 150, "aac"),
	      "x264 to MP4: one H.264 video stream of 640x360 with 150 +- 6 frames and one AAC audio stream");

	const yavcu::RecordJob indistinguishable = job("x264-indistinguishable", RecordFormat::Mkv, RecordQuality::Indistinguishable);
	reason = Record(engine, indistinguishable, 2000, &rows);
	Check(reason.empty() && FileExists(indistinguishable.path) && FramesNear(FirstOf(rows, "video"), 60, 6),
	      "x264 Indistinguishable to MKV: the file exists with 60 +- 6 frames");

	reason = Record(engine, job("lossless", RecordFormat::Mkv, RecordQuality::Lossless), 2000, &rows);
	Check(reason.empty() && Standard(rows, "utvideo", 640, 360, 60, "pcm_s16le"),
	      "Lossless: an AVI file with UT Video (640x360, 60 +- 6 frames) and PCM sound");

	yavcu::RecordJob advanced = job("x264-advanced", RecordFormat::Mkv, RecordQuality::Advanced);
	advanced.advanced_json = "{\"rate_control\": \"CBR\", \"bitrate\": 2500}";
	reason = Record(engine, advanced, 2000, &rows);
	const ProbeStream *advanced_video = FirstOf(rows, "video");
	Check(reason.empty() && FileExists(advanced.path) && advanced_video && advanced_video->codec == "h264",
	      "x264 Advanced (CBR 2500) to MKV: the file exists with H.264");

	if (engine.recordEncoderAvailable(yavcu::RecordEncoder::Amd)) {
		reason = Record(engine, job("amd", RecordFormat::Mkv, RecordQuality::High, yavcu::RecordEncoder::Amd), 3000, &rows);
		const ProbeStream *amd_video = FirstOf(rows, "video");
		Check(reason.empty() && amd_video && amd_video->codec == "h264" && FramesNear(amd_video, 90, 6),
		      "AMD to MKV: H.264 with 90 +- 6 frames");
		// RecordNeedsNoBFrames: B-frames asked for in Advanced are turned off too while the encoder takes every k-th frame.
		yavcu::RecordJob amd_bf = job("amd-advanced-bf3", RecordFormat::Mkv, RecordQuality::Advanced, yavcu::RecordEncoder::Amd);
		amd_bf.advanced_json = "{\"bf\": 3}";
		reason = Record(engine, amd_bf, 3000, &rows);
		const ProbeStream *amd_bf_video = FirstOf(rows, "video");
		Check(reason.empty() && amd_bf_video && amd_bf_video->codec == "h264" && FramesNear(amd_bf_video, 90, 6),
		      "AMD Advanced with 3 B-frames to MKV: H.264 with 90 +- 6 frames (the B-frames are turned off)");
	} else {
		Say("AMD to MKV: not judged (the AMD H.264 encoder is not available)\n");
	}
	if (engine.recordEncoderAvailable(yavcu::RecordEncoder::AmdAv1)) {
		// Not judged: AMD's AV1 encoder pads the picture (640x362 for 640x360 on an RX 7900 XTX); a known limit.
		Record(engine, job("amd-av1", RecordFormat::Mkv, RecordQuality::High, yavcu::RecordEncoder::AmdAv1), 1000, &rows);
		const ProbeStream *av1 = FirstOf(rows, "video");
		Say("AMD AV1 of a 640x360 canvas (not judged): %s %dx%d\n", av1 ? av1->codec.c_str() : "no video", av1 ? av1->width : 0,
		    av1 ? av1->height : 0);
	}
	recording_time.print();

	Section("the canvas while recording");
	SectionTime canvas_time;
	Check(canvas_recording, "during a recording of 30 fps the canvas is 120/1 fps NV12 (30 x 4)");
	Check(canvas_after, "after stopRecording the canvas is 120/1 fps BGRA again");
	canvas_time.print();

	// -- A card's sound times: a source clock that starts near 0, lined up with the video as libobs does.
	Section("the sound of a source clock (a card's)");
	SectionTime clock_time;
	yavcu::TestPatternMotion card_clock;
	card_clock.clock_from_start = true; // the pattern's picture and sound times start at 1 ms, as DirectShow's stream time does
	engine.setTestPattern(640, 360, 30, true, card_clock);
	// At once, so the recording may start before the first frame is picked up (its sound then waits for it).
	const yavcu::RecordJob clock_job = job("x264-source-clock", RecordFormat::Mkv, RecordQuality::High);
	reason = Record(engine, clock_job, 3000, &rows);
	const yavcu::RecordSoundCounts clock_sound = engine.recordSoundForCheck();
	PrintSound(clock_sound);
	const ProbeStream *clock_video = FirstOf(rows, "video");
	const ProbeStream *clock_audio = FirstOf(rows, "audio");
	const double gap = clock_video && clock_audio && clock_video->duration >= 0 && clock_audio->duration >= 0
				   ? std::abs(clock_video->duration - clock_audio->duration)
				   : 99.0;
	Say("the sound's and the picture's durations differ by %.3f s\n", gap);
	Check(reason.empty() && clock_audio && clock_audio->codec == "aac" && gap <= 0.2,
	      "a source clock's recording has an AAC stream within 0.2 s of the video stream's duration");
	// The line-up cannot be read from the file: the muxer starts both streams at 0, and a rule that lost the line-up (the source's
	// own times sent on, which the private source then re-bases on the first packet's arrival) gave the same 0.000 s and 0.000 s
	// (plan 27, task 3's fix 1). Printed only.
	if (clock_video && clock_audio)
		Say("the file's first packets: picture %.3f s, sound %.3f s (not judged: the muxer starts both at 0)\n", clock_video->start,
		    clock_audio->start);
	// So the line-up is judged where it is made: each packet forwarded on libobs's clock is within one video frame interval
	// (the video timing comes from the frame before) plus 25 ms of the time it was forwarded, as the pattern's sound and
	// picture are made together. Sent on with its own times, a packet would be about the system's uptime early.
	const double bound_ms = 1000.0 / 30 + 25.0;
	Say("forwarded sound times less the times they were forwarded: %.1f to %.1f ms (bound +-%.1f ms)\n",
	    (double)clock_sound.lead_min_ns / 1e6, (double)clock_sound.lead_max_ns / 1e6, bound_ms);
	Check(clock_sound.adjusted > 0 && clock_sound.direct == 0 && clock_sound.adjust_known && clock_sound.lead_known &&
		      (double)clock_sound.lead_min_ns / 1e6 >= -bound_ms && (double)clock_sound.lead_max_ns / 1e6 <= bound_ms,
	      "a source clock's sound packets are lined up with the video's timing: each is on libobs's clock within one frame "
	      "interval plus 25 ms of the time it was forwarded");
	Check(clock_sound.dropped_frames <= 48000 / 30,
	      "at most one video frame interval of sound (1600 frames at 30 fps) is dropped while it waits for the first frame");
	clock_time.print();

	// -- Decision 4: the engine's own stops.
	Section("engine calls that stop a recording");
	SectionTime stops_time;
	engine.setTestPattern(640, 360, 30, true);
	Check(WaitForPattern(engine, 640, 360), "the test pattern shows frames again");
	const yavcu::RecordJob size_job = job("stop-size", RecordFormat::Mkv, RecordQuality::High);
	reason = engine.startRecording(size_job);
	Drain(engine.tap(), 1000);
	const yavcu::CanvasChange change = engine.setCanvasSize(1280, 720);
	yavcu::RecordEnd end;
	bool took = engine.takeRecordingEnd(&end);
	Say("the end: %s, \"%s\", failed %s\n", took ? end.path.c_str() : "(none)", took ? end.reason.c_str() : "",
	    took && end.failed ? "yes" : "no");
	rows = Probe(size_job.path);
	PrintProbe(size_job.path, rows);
	const ProbeStream *size_video = FirstOf(rows, "video");
	const bool size_canvas = CanvasIs(engine, 120, 1, kVideoFormatBgra, "after the size change");
	const bool sized = engine.setCanvasSize(1280, 720) == yavcu::CanvasChange::Unchanged; // the canvas is 1280x720
	Check(reason.empty() && change == yavcu::CanvasChange::Changed && took && end.reason == yavcu::kRecordReasonSize &&
		      end.path == size_job.path && !end.failed && !engine.recording() && size_video && size_video->frames >= 20 &&
		      size_canvas && sized,
	      "a new canvas size stops the recording with \"the picture size changed\"");

	const yavcu::RecordJob source_job = job("stop-source", RecordFormat::Mkv, RecordQuality::High);
	reason = engine.startRecording(source_job);
	Drain(engine.tap(), 1000);
	engine.setTestPattern(640, 360, 30, true);
	took = engine.takeRecordingEnd(&end);
	Say("the end: %s, \"%s\", failed %s\n", took ? end.path.c_str() : "(none)", took ? end.reason.c_str() : "",
	    took && end.failed ? "yes" : "no");
	rows = Probe(source_job.path);
	PrintProbe(source_job.path, rows);
	const ProbeStream *source_video = FirstOf(rows, "video");
	const bool source_canvas = CanvasIs(engine, 120, 1, kVideoFormatBgra, "after the source change");
	Check(reason.empty() && took && end.reason == yavcu::kRecordReasonSource && end.path == source_job.path && !end.failed &&
		      !engine.recording() && source_video && source_video->frames >= 20 && source_canvas,
	      "a new capture source stops the recording with \"the capture source changed\"");
	Check(!engine.takeRecordingEnd(&end), "a second takeRecordingEnd gives nothing");
	engine.setCanvasSize(640, 360);
	stops_time.print();

	Section("refusals");
	SectionTime refusals_time;
	Check(WaitForPattern(engine, 640, 360), "the test pattern shows frames again");
	yavcu::RecordJob missing = job("x", RecordFormat::Mkv, RecordQuality::High);
	missing.path = folder + "\\missing\\x.mkv";
	reason = engine.startRecording(missing);
	Say("a folder that does not exist: \"%s\"\n", reason.c_str());
	const bool refused_canvas = CanvasIs(engine, 120, 1, kVideoFormatBgra, "after the refusal");
	Check(!reason.empty() && !engine.recording() && refused_canvas,
	      "a path in a folder that does not exist is refused with a reason, and the live canvas stays");
	const yavcu::RecordJob twice = job("twice", RecordFormat::Mkv, RecordQuality::High);
	reason = engine.startRecording(twice);
	const std::string second = engine.startRecording(twice);
	Say("a second start: \"%s\"\n", second.c_str());
	Check(reason.empty() && second == "a recording is already running" && engine.recording(),
	      "startRecording while recording gives \"a recording is already running\"");
	engine.stopRecording();
	Check(!engine.recording() && !engine.takeRecordingEnd(&end), "stopRecording queues no end");
	refusals_time.print();

	Section("the recording's sound is not the live sound's level");
	SectionTime level_time;
	reason = Record(engine, job("x264-volume", RecordFormat::Mkv, RecordQuality::High), 2000, &rows, [&] {
		engine.setVolume(0);
		engine.setMuted(true);
	});
	PrintSound(engine.recordSoundForCheck());
	Check(reason.empty() && CountType(rows, "audio") == 1 && FirstOf(rows, "audio")->codec == "aac",
	      "with the volume at 0 and muted, the recording still has its AAC stream (its level is not judged: the pattern is silent)");
	engine.setVolume(100);
	engine.setMuted(false);
	level_time.print();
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
	SectionTime encoders_time;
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
	encoders_time.print();

	// Decision 8: what the five plugins add to Engine::start. Five starts each way, alternating; the encoders section's start was
	// the first, so the files are in the disk cache. Not judged: the controller reads the line.
	Section("start-up time (decision 8)");
	SectionTime startup_time;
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

	startup_time.print();

	Section("recording canvas (spike)");
	SectionTime spike_time;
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
	spike_time.print();

	RunRecordings(engine, folder);

	engine.stop();
	RemoveFolder(folder + "\\files");
	Say("\n%d failure(s)\n", g_failures);
	if (g_report)
		std::fclose(g_report);
	return g_failures ? 1 : 0;
}
