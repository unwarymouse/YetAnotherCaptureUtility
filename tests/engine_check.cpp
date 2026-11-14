// SPDX-License-Identifier: GPL-2.0-or-later
// Starts the engine from dist\bin\64bit and checks it without a capture card.
#include <windows.h>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "engine/engine.h"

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
		bool positive = true;
		for (const yavcu::ListItem &r : detail.frame_intervals)
			positive = positive && r.int_value > 0;
		Check(positive, "every listed frame interval is greater than zero");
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
	engine.setCanvasSize(640, 360);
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
