// SPDX-License-Identifier: GPL-2.0-or-later
// Starts the engine from dist\bin\64bit and checks it without a capture card.
#include <windows.h>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "engine/engine.h"
#include "engine/frame_tap.h"

static int g_failures = 0;

static void Check(bool ok, const char *what)
{
	std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		++g_failures;
}

static bool WaitFor(const std::function<bool()> &done, DWORD timeout_ms)
{
	const DWORD start = GetTickCount();
	while (GetTickCount() - start < timeout_ms) {
		if (done())
			return true;
		Sleep(20);
	}
	return done();
}

// The number of sub-directories of the working directory.
static int CountSubdirectories()
{
	WIN32_FIND_DATAW entry;
	HANDLE find = FindFirstFileW(L"*", &entry);
	if (find == INVALID_HANDLE_VALUE)
		return -1;
	int count = 0;
	do {
		const std::wstring name(entry.cFileName);
		if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && name != L"." && name != L"..")
			++count;
	} while (FindNextFileW(find, &entry));
	FindClose(find);
	return count;
}

int main()
{
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());

	char temp[MAX_PATH];
	GetTempPathA(MAX_PATH, temp);
	const std::string log_path = std::string(temp) + "yavcu-engine-check.log";

	const int folders_before = CountSubdirectories();

	yavcu::Engine engine;
	std::string error;
	const bool started = engine.start(log_path, std::string(temp) + "yavcu-engine-check\\plugin_config", &error);
	if (!started)
		std::printf("start error: %s\n", error.c_str());
	Check(started, "engine starts");
	if (!started)
		return 1;
	Check(engine.running(), "engine reports running");

	const yavcu::CaptureOptions options = engine.captureOptions({});
	std::printf("capture devices: %zu\n", options.devices.size());
	for (const yavcu::ListItem &d : options.devices)
		std::printf("  %s\n", d.label.c_str());
	if (!options.devices.empty()) {
		yavcu::CaptureConfig partial;
		partial.device_id = options.devices[0].value;
		const yavcu::CaptureOptions detail = engine.captureOptions(partial);
		std::printf("first device: %zu resolutions, %zu rates, %zu formats\n", detail.resolutions.size(),
			    detail.frame_intervals.size(), detail.video_formats.size());
		if (!detail.resolutions.empty()) {
			partial.resolution = detail.resolutions[0].value;
			const yavcu::CaptureOptions rates = engine.captureOptions(partial);
			std::printf("first device at %s: %zu rates, %zu formats\n", partial.resolution.c_str(),
				    rates.frame_intervals.size(), rates.video_formats.size());
			bool positive = true;
			for (const yavcu::ListItem &r : rates.frame_intervals)
				positive = positive && r.int_value > 0;
			Check(!rates.frame_intervals.empty() && positive,
			      "the first resolution lists frame intervals, each greater than zero");
		} else {
			std::printf("rate check skipped: the first device lists no resolution\n");
		}
	} else {
		std::printf("rate check skipped: no capture device is listed\n");
	}

	const std::vector<yavcu::AudioDevice> monitors = engine.monitorDevices();
	std::printf("sound output devices: %zu\n", monitors.size());
	Check(!monitors.empty(), "at least one sound output device is listed");

	Check(!engine.hasSource(), "no source before one is set");
	engine.setTestPattern(640, 360, 30);
	Check(engine.hasSource(), "the test pattern becomes the source");
	uint32_t w = 0, h = 0;
	const bool sized = WaitFor([&] { return engine.sourceSize(&w, &h); }, 3000);
	Check(sized && w == 640 && h == 360, "the test pattern reports 640x360 within 3 seconds");
	yavcu::FrameTap &tap = engine.tap();
	// The ring in use before the canvas change, read once a frame has been published.
	const bool first_published = WaitFor([&] { return tap.handoffs() > 0; }, 3000);
	uint32_t generation_before = 0;
	tap.withRing([&](const yavcu::RingInfo &ring) { generation_before = ring.generation; });
	engine.setCanvasSize(640, 360);
	// Frame handoff: about 30 frames a second must arrive, in order, with a usable ring.
	// The check consumes the queue the whole time, as the output stage will; a frame is
	// only published while the queue has room.
	yavcu::FrameMessage message;
	Sleep(500); // let the canvas change settle
	uint32_t generation_after = 0;
	tap.withRing([&](const yavcu::RingInfo &ring) { generation_after = ring.generation; });
	std::printf("ring generation: %u before the canvas change, %u after\n", generation_before, generation_after);
	Check(first_published && generation_before != 0 && generation_after > generation_before,
	      "the ring generation rises when the canvas size changes");
	while (tap.pop(&message)) {
	}
	const uint64_t before = tap.handoffs();
	uint64_t last_serial = 0;
	bool ordered = true, sized_ok = true, slots_ok = true;
	int popped = 0;
	const DWORD loop_start = GetTickCount();
	while (GetTickCount() - loop_start < 2000) {
		while (tap.pop(&message)) {
			ordered = ordered && message.serial > last_serial;
			last_serial = message.serial;
			sized_ok = sized_ok && message.width == 640 && message.height == 360;
			slots_ok = slots_ok && message.slot < yavcu::kRingSlots && message.pickup_ns != 0;
			++popped;
		}
		Sleep(5);
	}
	const uint64_t published = tap.handoffs() - before;
	std::printf("frames published in 2 seconds: %llu, received: %d\n", (unsigned long long)published, popped);
	Check(published >= 50 && published <= 70, "about 60 frames are published in 2 seconds at 30 fps");
	Check(popped >= 50 && ordered, "the messages arrive with rising serial numbers");
	Check(sized_ok, "messages carry the canvas size 640x360");
	Check(slots_ok, "messages carry a valid slot and pickup time");
	Check(WaitForSingleObject(tap.frameEvent(), 1000) == WAIT_OBJECT_0, "the frame event is signalled");
	bool ring_ok = false;
	tap.withRing([&](const yavcu::RingInfo &ring) {
		ring_ok = ring.generation != 0 && ring.width == 640 && ring.height == 360;
		for (void *handle : ring.handles)
			ring_ok = ring_ok && handle != nullptr;
	});
	Check(ring_ok, "the ring has four shared handles at 640x360");

	// Queue-full path: stop consuming for 1 second, about 30 frames, twice the queue's capacity.
	while (tap.pop(&message)) {
	}
	const uint64_t stall_handoffs_before = tap.handoffs();
	const uint64_t stall_skipped_before = tap.skipped();
	Sleep(1000);
	const uint64_t stall_handoffs = tap.handoffs() - stall_handoffs_before;
	const uint64_t stall_skipped = tap.skipped() - stall_skipped_before;
	uint64_t stall_serial = 0;
	bool stall_ordered = true;
	int stall_popped = 0;
	while (tap.pop(&message)) {
		stall_ordered = stall_ordered && message.serial > stall_serial;
		stall_serial = message.serial;
		++stall_popped;
	}
	std::printf("while not consuming for 1 second: %llu published, %llu skipped, %d queued\n",
		    (unsigned long long)stall_handoffs, (unsigned long long)stall_skipped, stall_popped);
	Check(stall_handoffs <= 15, "at most 15 frames (the queue's capacity) are published while not consuming");
	Check(stall_skipped >= 5, "at least 5 frames are counted as skipped while the queue is full");
	Check(stall_popped > 0 && stall_ordered, "the queued messages have strictly rising serial numbers");
	const uint64_t resume_before = tap.handoffs();
	int resume_popped = 0;
	const DWORD resume_start = GetTickCount();
	while (GetTickCount() - resume_start < 500) {
		while (tap.pop(&message))
			++resume_popped;
		Sleep(5);
	}
	const uint64_t resumed = tap.handoffs() - resume_before;
	std::printf("after resuming for 500 ms: %llu published, %d received\n", (unsigned long long)resumed,
		    resume_popped);
	Check(resumed > 0 && resume_popped > 0, "frames are published again once consuming resumes");
	engine.setVolume(50);
	engine.setMuted(true);
	engine.setMuted(false);

	engine.clearCapture();
	Check(!engine.hasSource(), "no source after clearCapture");
	engine.stop();
	Check(!engine.running(), "engine stops");

	const int folders_after = CountSubdirectories();
	std::printf("folders in the program folder: %d before, %d after\n", folders_before, folders_after);
	Check(folders_before >= 0 && folders_before == folders_after, "the engine creates no folders in the program folder");

	std::printf(g_failures ? "RESULT: FAIL\n" : "RESULT: PASS\n");
	return g_failures ? 1 : 0;
}
