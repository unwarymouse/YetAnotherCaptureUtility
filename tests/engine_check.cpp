// SPDX-License-Identifier: GPL-2.0-or-later
// Starts the engine from dist\bin\64bit and checks it without a capture card.
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <QByteArray>
#include <algorithm>
#include <share.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>
#include "engine/adapters.h"
#include "engine/check_silence.h"
#include "engine/engine.h"
#include "engine/filter_file.h"
#include "engine/frame_tap.h"
#include "engine/loopback_capture.h"
#include "engine/win_file.h"
#include "core/clock.h"
#include "core/foreground_guard.h"
#include "core/filter_rules.h"
#include "core/gpu_choice.h"
#include "core/plugin_list.h"
#include "core/profiles.h"
#include "core/window_match.h"
#include "engine_check_common.h"
#include "engine_check_reshade.h"
#include "engine_check_deinterlace.h"

static int g_failures = 0;

void Check(bool ok, const char *what)
{
	std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		++g_failures;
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

static const char *CanvasChangeText(yavcu::CanvasChange change)
{
	switch (change) {
	case yavcu::CanvasChange::Unchanged:
		return "unchanged";
	case yavcu::CanvasChange::Changed:
		return "made";
	case yavcu::CanvasChange::Failed:
		return "failed";
	}
	return "?";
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

// Plan 21: the check's own window to capture, filled with g_check_colour (RGB(0, 160, 255) unless a check repaints it).
constexpr wchar_t kCheckWindowClass[] = L"YavcuCheckCapture";
constexpr wchar_t kCheckWindowTitle[] = L"YAVCU capture check";
constexpr COLORREF kCheckWindowColour = RGB(0, 160, 255);
static COLORREF g_check_colour = kCheckWindowColour;

static LRESULT CALLBACK CheckWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (message == WM_ERASEBKGND)
		return 1;
	if (message == WM_PAINT) {
		PAINTSTRUCT paint;
		HDC dc = BeginPaint(hwnd, &paint);
		HBRUSH brush = CreateSolidBrush(g_check_colour);
		FillRect(dc, &paint.rcPaint, brush);
		DeleteObject(brush);
		EndPaint(hwnd, &paint);
		return 0;
	}
	return DefWindowProcW(hwnd, message, wparam, lparam);
}

// A top-level window with a 320x200 client area, shown without activation. The size is set again from the client area the
// window got, as the frame's size depends on the display's scale. It is disabled (WS_DISABLED), so a click does not activate it and
// Windows does not pick it when the foreground window closes; WS_EX_NOACTIVATE would do the same, but Windows Graphics Capture
// delivers no frame of a window with that style (measured 2026-11-22, ui_check_window_capture.cpp).
static HWND MakeCheckWindow()
{
	static bool registered = false;
	if (!registered) {
		WNDCLASSEXW wc = {};
		wc.cbSize = sizeof(wc);
		wc.lpfnWndProc = CheckWindowProc;
		wc.hInstance = GetModuleHandleW(nullptr);
		wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
		wc.lpszClassName = kCheckWindowClass;
		registered = RegisterClassExW(&wc) != 0;
	}
	HWND hwnd = CreateWindowExW(0, kCheckWindowClass, kCheckWindowTitle, WS_OVERLAPPEDWINDOW | WS_DISABLED, 100, 100, 400, 300, nullptr,
				    nullptr, GetModuleHandleW(nullptr), nullptr);
	if (!hwnd)
		return nullptr;
	RECT window_rect = {}, client_rect = {};
	GetWindowRect(hwnd, &window_rect);
	GetClientRect(hwnd, &client_rect);
	const int frame_w = (window_rect.right - window_rect.left) - client_rect.right;
	const int frame_h = (window_rect.bottom - window_rect.top) - client_rect.bottom;
	SetWindowPos(hwnd, nullptr, 0, 0, 320 + frame_w, 200 + frame_h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	UpdateWindow(hwnd);
	return hwnd;
}

// Runs the check thread's messages (the check window paints itself) while waiting.
static void PumpMessages()
{
	MSG msg;
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
}

// Plan 22: what the game capture section must leave as it found it (the Global Constraints: nothing is written under
// C:\ProgramData or the Vulkan layer keys). Read only.
// The files under folder (names, sizes, write times), each as a line; sub-folders too.
static void SnapshotFolder(const std::wstring &folder, const std::wstring &relative, std::string *out)
{
	WIN32_FIND_DATAW entry;
	HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &entry);
	if (find == INVALID_HANDLE_VALUE)
		return;
	do {
		const std::wstring name(entry.cFileName);
		if (name == L"." || name == L"..")
			continue;
		const std::wstring path = relative.empty() ? name : relative + L"\\" + name;
		char line[256];
		std::snprintf(line, sizeof(line), " %s size %llu written %08lx%08lx\n",
			      (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? "folder" : "file",
			      ((unsigned long long)entry.nFileSizeHigh << 32) | entry.nFileSizeLow,
			      (unsigned long)entry.ftLastWriteTime.dwHighDateTime, (unsigned long)entry.ftLastWriteTime.dwLowDateTime);
		*out += yavcu::Utf8(path) + line;
		if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			SnapshotFolder(folder + L"\\" + name, path, out);
	} while (FindNextFileW(find, &entry));
	FindClose(find);
}

// The values under root\SOFTWARE\Khronos\Vulkan\ImplicitLayers in the given registry view (names, types, data), opened to read.
static std::string SnapshotLayers(HKEY root, REGSAM view, const char *label)
{
	std::string out = std::string(label) + ":\n";
	HKEY key = nullptr;
	if (RegOpenKeyExW(root, L"SOFTWARE\\Khronos\\Vulkan\\ImplicitLayers", 0, KEY_READ | view, &key) != ERROR_SUCCESS)
		return out + " (no key)\n";
	for (DWORD i = 0;; ++i) {
		wchar_t name[1024];
		DWORD name_length = 1024;
		BYTE data[4096];
		DWORD data_size = sizeof(data);
		DWORD type = 0;
		const LONG result = RegEnumValueW(key, i, name, &name_length, nullptr, &type, data, &data_size);
		if (result == ERROR_NO_MORE_ITEMS)
			break;
		if (result != ERROR_SUCCESS && result != ERROR_MORE_DATA) {
			out += " (read error)\n";
			break;
		}
		char line[64];
		std::snprintf(line, sizeof(line), " type %lu data", (unsigned long)type);
		out += " " + yavcu::Utf8(std::wstring(name, name_length)) + line;
		for (DWORD b = 0; result == ERROR_SUCCESS && b < data_size; ++b) {
			char hex[4];
			std::snprintf(hex, sizeof(hex), "%02x", data[b]);
			out += hex;
		}
		out += result == ERROR_MORE_DATA ? " (long)\n" : "\n";
	}
	RegCloseKey(key);
	return out;
}

static std::string GameCaptureSnapshot()
{
	std::string out = "obs-studio-hook:\n";
	wchar_t program_data[MAX_PATH] = {};
	const DWORD length = GetEnvironmentVariableW(L"ProgramData", program_data, MAX_PATH);
	if (length > 0 && length < MAX_PATH)
		SnapshotFolder(std::wstring(program_data) + L"\\obs-studio-hook", std::wstring(), &out);
	out += SnapshotLayers(HKEY_CURRENT_USER, 0, "HKCU");
	out += SnapshotLayers(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, "HKLM");
	out += SnapshotLayers(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, "HKLM (32-bit view)");
	return out;
}

// The log's text from byte `from` on, read while the engine writes it (the engine's log denies writing only).
static std::string ReadLogFrom(const std::string &path, long long from)
{
	std::string text;
	FILE *file = _fsopen(path.c_str(), "rb", _SH_DENYNO);
	if (!file)
		return text;
	if (_fseeki64(file, from, SEEK_SET) == 0) {
		char buffer[4096];
		size_t n;
		while ((n = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
			text.append(buffer, n);
	}
	std::fclose(file);
	return text;
}

static long long LogSize(const std::string &path)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data))
		return 0;
	return ((long long)data.nFileSizeHigh << 32) | data.nFileSizeLow;
}

// The "[yavcu-game-capture] hook: <path>" lines of a log text.
static std::vector<std::string> HookLines(const std::string &text)
{
	std::vector<std::string> lines;
	const std::string mark = "[yavcu-game-capture] hook: ";
	for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + 1)) {
		const size_t end = text.find_first_of("\r\n", at);
		lines.push_back(text.substr(at + mark.size(), end == std::string::npos ? std::string::npos : end - at - mark.size()));
	}
	return lines;
}

// Plan 22: the check's game (tests/game_capture_target.cpp), shown without activation; --seconds bounds its life should the check
// stop before it ends it.
static bool StartGameTarget(const std::wstring &path, PROCESS_INFORMATION *process)
{
	*process = {};
	std::wstring command = L"\"" + path + L"\" --seconds 90";
	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESHOWWINDOW;
	startup.wShowWindow = SW_SHOWNOACTIVATE;
	return CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, process) != 0;
}

// Closes the target's window (WM_CLOSE), and ends the process if it has not ended within 3 s.
static void EndGameTarget(PROCESS_INFORMATION *process)
{
	if (!process->hProcess)
		return;
	EnumWindows(
		[](HWND hwnd, LPARAM param) -> BOOL {
			DWORD pid = 0;
			GetWindowThreadProcessId(hwnd, &pid);
			if (pid == (DWORD)param)
				PostMessageW(hwnd, WM_CLOSE, 0, 0);
			return TRUE;
		},
		(LPARAM)process->dwProcessId);
	if (WaitForSingleObject(process->hProcess, 3000) != WAIT_OBJECT_0) {
		std::printf("game target: no end within 3 s of WM_CLOSE; terminated\n");
		TerminateProcess(process->hProcess, 1);
		WaitForSingleObject(process->hProcess, 3000);
	}
	CloseHandle(process->hThread);
	CloseHandle(process->hProcess);
	*process = {};
}

// Plan 23: the log's "Number of memory leaks:" line, its line end taken off, and whether a line holds `needle` (empty: none
// asked).
static std::string LeakLine(const std::string &path, const std::string &needle, bool *found)
{
	std::string leak_line;
	if (found)
		*found = false;
	FILE *log = nullptr;
	if (fopen_s(&log, path.c_str(), "r") == 0 && log) {
		char text[4096];
		while (std::fgets(text, sizeof(text), log)) {
			if (std::strstr(text, "Number of memory leaks:"))
				leak_line = text;
			if (found && !needle.empty() && std::strstr(text, needle.c_str()))
				*found = true;
		}
		std::fclose(log);
	}
	while (!leak_line.empty() && (leak_line.back() == '\n' || leak_line.back() == '\r'))
		leak_line.pop_back();
	return leak_line;
}

static bool NoLeak(const std::string &leak_line)
{
	return leak_line.size() > 3 && leak_line.compare(leak_line.size() - 3, 3, ": 0") == 0;
}

// Plan 23: the engine on each graphics adapter DXGI lists (software ones left out), the fallback to the first adapter when the
// chosen one cannot start its graphics, and the start decision from a saved [video] gpu. Its own log and plugin settings folder,
// so the lines before it read the main log as before.
static void CheckEngineOnEachAdapter(const std::string &temp)
{
	const ULONGLONG section_start = GetTickCount64();
	const std::string log_path = temp + "yavcu-engine-check-gpu.log";
	const std::string config_dir = temp + "yavcu-engine-check\\plugin_config";

	const std::vector<yavcu::DxgiAdapter> list = yavcu::ListAdapters();
	std::printf("adapters: %zu\n", list.size());
	for (size_t i = 0; i < list.size(); ++i)
		std::printf("  %zu %s (DXGI %u)\n", i + 1, list[i].written_name.c_str(), list[i].dxgi_index);
	Check(!list.empty() && list[0].dxgi_index == 0, "DXGI lists the first adapter as a hardware adapter");
	if (list.size() == 1)
		std::printf("one adapter: the other adapter's lines below run on it alone\n");

	for (size_t i = 0; i < list.size(); ++i) {
		const yavcu::DxgiAdapter &row = list[i];
		const std::string n = std::to_string(i + 1);
		yavcu::Engine e;
		e.setAdapter(row.dxgi_index);
		std::string error;
		const bool started = e.start(log_path, config_dir, &error);
		if (!started)
			std::printf("adapter %s: start error: %s\n", n.c_str(), error.c_str());
		Check(started, ("the engine starts on adapter " + n + " (" + row.written_name + ")").c_str());
		if (!started)
			continue;
		std::printf("adapter %s: the engine reports %s (DXGI %u)\n", n.c_str(), e.adapterName().c_str(), e.adapterIndex());
		Check(e.adapterName() == row.written_name && e.adapterIndex() == row.dxgi_index,
		      ("the engine reports adapter " + n + " as the one libobs runs on (" + e.adapterName() + ")").c_str());

		e.setTestPattern(640, 360, 30);
		e.setCanvasSize(640, 360);
		yavcu::FrameTap &tap = e.tap();
		yavcu::FrameMessage message;
		uint64_t last_serial = 0;
		bool ordered = true;
		int popped = 0;
		const uint64_t handoffs_before = tap.handoffs();
		WaitFor([&] {
			while (tap.pop(&message)) {
				ordered = ordered && message.serial > last_serial;
				last_serial = message.serial;
				++popped;
			}
			return tap.handoffs() - handoffs_before >= 30;
		}, 3000);
		const uint64_t arrived = tap.handoffs() - handoffs_before;
		std::printf("adapter %s: %llu frames handed off in 3 s, %d popped\n", n.c_str(), (unsigned long long)arrived, popped);
		Check(arrived >= 30 && popped > 0 && ordered,
		      ("on adapter " + n + " the test pattern's frames arrive through the frame tap (" + std::to_string(arrived) +
		       " in 3 s, in order)")
			      .c_str());

		// A device of the same adapter opens the ring's first texture, as the output stage's device does.
		void *handle = nullptr;
		tap.withRing([&](const yavcu::RingInfo &ring) { handle = ring.handles[0]; });
		HRESULT open_hr = E_FAIL;
		Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
		if (handle && yavcu::OpenAdapter(row.dxgi_index, adapter.GetAddressOf())) {
			Microsoft::WRL::ComPtr<ID3D11Device> device;
			const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
			open_hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
						    levels, 2, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, nullptr);
			Microsoft::WRL::ComPtr<ID3D11Device1> device1;
			if (SUCCEEDED(open_hr))
				open_hr = device.As(&device1);
			Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
			if (SUCCEEDED(open_hr))
				open_hr = device1->OpenSharedResource1(handle, IID_PPV_ARGS(texture.GetAddressOf()));
		}
		std::printf("adapter %s: shared texture handle %p, opened 0x%08lX\n", n.c_str(), handle, (unsigned long)open_hr);
		Check(handle && SUCCEEDED(open_hr),
		      ("on adapter " + n + " a device of the same adapter opens the frame tap's shared texture").c_str());

		e.clearCapture();
		e.stop();
		const std::string leak_line = LeakLine(log_path, std::string(), nullptr);
		std::printf("adapter %s: log: %s\n", n.c_str(), leak_line.empty() ? "(no leak count found)" : leak_line.c_str());
		Check(NoLeak(leak_line), ("the engine on adapter " + n + " stops with no memory leak").c_str());
	}

	if (list.size() >= 2) {
		yavcu::Engine e;
		e.failAdapterForCheck(list[1].dxgi_index);
		const yavcu::GpuDecision decision = yavcu::ChooseGpu(list, list[1].written_name);
		std::string error, notice;
		const bool started = yavcu::StartEngineOnGpu(e, decision, log_path, config_dir, &error, nullptr, &notice);
		std::printf("failed start on adapter 2: started %s (error \"%s\"), on %s (DXGI %u), notice \"%s\"\n",
			    started ? "yes" : "no", error.c_str(), e.adapterName().c_str(), e.adapterIndex(), notice.c_str());
		Check(started &&
			      notice == yavcu::GpuStartFailedNotice(list[1].written_name, "the graphics card does not support Direct3D 11") &&
			      e.adapterIndex() == 0 && e.adapterName() == list[0].written_name,
		      "a chosen adapter whose graphics cannot start: the engine starts again on the first adapter with its notice");
		e.stop();
		bool named = false;
		const std::string needle = "preferred GPU " + list[1].written_name + ": libobs could not start its graphics on it";
		const std::string leak_line = LeakLine(log_path, needle, &named);
		Check(named, ("the log has the line \"" + needle + "\"").c_str());
	} else {
		std::printf("failed start skipped: one adapter\n");
	}

	{
		bool ok = true;
		const yavcu::GpuDecision automatic = yavcu::ChooseGpu(list, "");
		ok = ok && automatic.dxgi_index == 0 && !list.empty() && automatic.name == list[0].written_name &&
		     automatic.notice.empty();
		const std::string missing_name = "YAVCU check: a GPU that is not there";
		const yavcu::GpuDecision missing = yavcu::ChooseGpu(list, missing_name);
		ok = ok && missing.dxgi_index == 0 && missing.notice == yavcu::GpuMissingNotice(missing_name);
		for (const yavcu::DxgiAdapter &row : list) {
			const yavcu::GpuDecision listed = yavcu::ChooseGpu(list, row.written_name);
			std::printf("decision for \"%s\": DXGI %u, notice \"%s\"\n", row.written_name.c_str(), listed.dxgi_index,
				    listed.notice.c_str());
			ok = ok && listed.dxgi_index == row.dxgi_index && listed.name == row.written_name && listed.notice.empty();
		}
		Check(ok, "the start decision: Automatic and a missing name give the first adapter (the missing one with its notice), a "
			  "listed name gives that adapter");
	}
	std::printf("the engine on each adapter: %.1f s\n", (double)(GetTickCount64() - section_start) / 1000.0);
}

int wmain(int argc, wchar_t **argv)
{
	// Plan 21: sizes in pixels, as Windows Graphics Capture gives them (the check window's client area, the display's size).
	const BOOL dpi_aware = SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const DWORD dpi_error = dpi_aware ? 0 : GetLastError(); // before the guard, whose own calls could overwrite the error
	// The check stays in the background: its guard watches the whole run (its window and the game target's included).
	yavcu::ForegroundGuard foreground_guard;
	std::printf("SetProcessDpiAwarenessContext(per monitor v2): %s (error %lu)\n", dpi_aware ? "set" : "not set",
		    (unsigned long)dpi_error);
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());
	// Plan 22: the check is silent unless YAVCU_CHECK_SOUND=1: its sound (the monitor of the test pattern's audio, the sync beep)
	// goes into render buffers that Windows mixes as silence (engine/check_silence.h).
	std::string sound_detail;
	const bool sound_ok = yavcu::SilenceChecks(&sound_detail);
	std::printf("%s\n", sound_detail.c_str());
	Check(sound_ok || yavcu::CheckSoundWanted(), "the check's sound is silent, or real sound was asked for");
	// Plan 22: the check's game, from the build tree (--game-target, as ctest passes it), else beside the check.
	std::wstring game_target_path = dir + L"\\yavcu_game_target.exe";
	for (int i = 1; i + 1 < argc; ++i)
		if (std::wcscmp(argv[i], L"--game-target") == 0)
			game_target_path = argv[i + 1];
	std::replace(game_target_path.begin(), game_target_path.end(), L'/', L'\\');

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

	// Plan 14: OBS's VST 3 plugin is loaded beside the five of before; OBS's own rows come from dist\core and every one of
	// its folders is one of OBS's names; without plugin options nothing third-party is listed.
	Check(engine.hasSourceType("vst_filter"), "OBS's VST 2 filter is registered (vst_filter)");
	Check(engine.hasSourceType("vst3_filter"), "OBS's VST 3 filter is registered (vst3_filter)");
	Check(!engine.hasSourceType("yavcu_no_such_type"), "an unknown type is not registered");
	{
		const std::vector<yavcu::PluginRow> &rows = engine.plugins();
		std::printf("plugins: %zu rows\n", rows.size());
		bool all_obs = !rows.empty();
		bool all_named = true;
		const yavcu::PluginRow *dshow = nullptr;
		const yavcu::PluginRow *frontend = nullptr;
		for (const yavcu::PluginRow &row : rows) {
			std::printf("  %s: %s\n", row.plugin.name.c_str(), yavcu::PluginStateText(row).c_str());
			all_obs = all_obs && !row.third_party();
			all_named = all_named && yavcu::IsObsPluginName(row.plugin.name);
			if (row.plugin.name == "win-dshow")
				dshow = &row;
			if (row.plugin.name == "frontend-tools")
				frontend = &row;
		}
		Check(all_obs, "without plugin options only OBS's own plugins are listed");
		Check(all_named, "every folder under dist\\core is one of OBS's plugin names");
		Check(dshow && dshow->state == yavcu::PluginState::Loaded, "win-dshow is listed as loaded");
		// Every OBS plugin the program uses is listed as loaded (win-dshow is also checked above).
		// Plan 27: obs-nvenc does not initialize on a PC without an NVIDIA graphics card (libobs logs "NVENC not supported"), so
		// its row reads failed to load there and the line is not judged. With an NVIDIA adapter (DXGI vendor 0x10DE) present it is
		// judged as for every other plugin.
		bool nvidia_present = false;
		{
			Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
			if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
				Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
				for (UINT i = 0; factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++i) {
					DXGI_ADAPTER_DESC1 desc = {};
					if (SUCCEEDED(adapter->GetDesc1(&desc)) && desc.VendorId == 0x10DE)
						nvidia_present = true;
				}
			}
		}
		for (const std::string &name : yavcu::UsedObsPlugins()) {
			const std::string what = "the used OBS plugin " + name + " is listed as loaded";
			bool loaded = false, failed = false;
			std::string state;
			for (const yavcu::PluginRow &row : rows) {
				if (row.plugin.name != name)
					continue;
				loaded = loaded || row.state == yavcu::PluginState::Loaded;
				failed = failed || row.state == yavcu::PluginState::FailedToLoad;
				state = yavcu::PluginStateText(row);
			}
			if (name == "obs-nvenc" && !loaded && !nvidia_present)
				std::printf("obs-nvenc: not judged, no NVIDIA graphics card (%s)\n", state.c_str());
			else
				Check(loaded, what.c_str());
			if (name == "obs-nvenc")
				std::printf("obs-nvenc: %s; an NVIDIA adapter is %s\n", failed ? "failed to load" : (loaded ? "loaded" : "not listed"),
					    nvidia_present ? "present, so the line is judged" : "not present");
		}
		Check(frontend && frontend->state == yavcu::PluginState::ObsNotUsed,
		      "frontend-tools is listed as OBS's own, not used by this program");
	}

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
	// Upstream gaps are checked only over the steady phases, which change neither the canvas nor
	// the source: a canvas reset can stall the engine long enough to lose a real frame. The first
	// steady phase runs from here to the first canvas change below.
	const uint64_t steady_one_start = tap.loss().upstream_gaps;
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
	Check(ring_ok, "the ring has six shared handles at 640x360");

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
	// Everything received from here until 500 ms after resuming, to find the first frame published
	// after the stall.
	std::vector<yavcu::FrameMessage> around_stall;
	while (tap.pop(&message)) {
		stall_ordered = stall_ordered && message.serial > stall_serial;
		stall_serial = message.serial;
		++stall_popped;
		around_stall.push_back(message);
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
		while (tap.pop(&message)) {
			++resume_popped;
			around_stall.push_back(message);
		}
		Sleep(5);
	}
	const uint64_t resumed = tap.handoffs() - resume_before;
	std::printf("after resuming for 500 ms: %llu published, %d received\n", (unsigned long long)resumed,
		    resume_popped);
	Check(resumed > 0 && resume_popped > 0, "frames are published again once consuming resumes");
	// The skipped frames leave the only serial gap: the message after it is the first one published
	// after the stall. No slot was written for a skipped frame, so it takes the slot after the last
	// queued one, in the same ring.
	size_t first_after = 0;
	for (size_t i = 1; i < around_stall.size() && !first_after; ++i) {
		if (around_stall[i].serial != around_stall[i - 1].serial + 1)
			first_after = i;
	}
	if (first_after) {
		const yavcu::FrameMessage &last_queued = around_stall[first_after - 1];
		const yavcu::FrameMessage &first_resumed = around_stall[first_after];
		std::printf("last queued: serial %llu slot %u generation %u; first after the stall: serial %llu slot %u "
			    "generation %u\n",
			    (unsigned long long)last_queued.serial, last_queued.slot, last_queued.ring_generation,
			    (unsigned long long)first_resumed.serial, first_resumed.slot, first_resumed.ring_generation);
		Check(first_resumed.slot == (last_queued.slot + 1) % yavcu::kRingSlots &&
			      first_resumed.ring_generation == last_queued.ring_generation,
		      "the first frame after the stall takes the slot after the last queued one, in the same ring");
	} else {
		Check(false, "the first frame after the stall is found after the serial gap of the skipped frames");
	}

	// The preview source (plan 13): a second consumer gets every published frame while on, and the main consumer loses
	// nothing to it, also while the preview does not consume.
	{
		yavcu::IFrameSource &preview = engine.previewFrames();
		engine.setPreviewFrames(true);
		while (tap.pop(&message)) {
		}
		yavcu::FrameMessage pm;
		while (preview.pop(&pm)) {
		}
		const uint64_t before_handoffs = tap.handoffs();
		int main_popped = 0, preview_popped = 0;
		uint64_t last_preview = 0;
		bool same_order = true;
		const DWORD start = GetTickCount();
		while (GetTickCount() - start < 2000) {
			while (tap.pop(&message)) {
				++main_popped;
			}
			while (preview.pop(&pm)) {
				++preview_popped;
				same_order = same_order && pm.serial > last_preview;
				last_preview = pm.serial;
			}
			Sleep(5);
		}
		const uint64_t preview_published = tap.handoffs() - before_handoffs;
		std::printf("preview source, 2 s: %llu published, main received %d, preview received %d\n",
			    (unsigned long long)preview_published, main_popped, preview_popped);
		Check(main_popped >= 50 && std::abs(main_popped - preview_popped) <= 2 && main_popped + 2 >= (int)preview_published &&
		      preview_popped + 2 >= (int)preview_published && same_order,
		      "with the preview on, the main and the preview consumer each receive every published frame");
		Check(WaitForSingleObject(preview.frameEvent(), 1000) == WAIT_OBJECT_0, "the preview's frame event is signalled");

		// The preview stalls for 1 second: the main consumer keeps receiving every frame, the tap skips nothing for it.
		const uint64_t main_skipped_before = tap.skipped();
		const uint64_t preview_skipped_before = preview.loss().skipped;
		int stalled_main = 0;
		uint64_t stall_newest_main = 0;
		const DWORD stall_start = GetTickCount();
		while (GetTickCount() - stall_start < 1000) {
			while (tap.pop(&message)) {
				++stalled_main;
				stall_newest_main = message.serial;
			}
			Sleep(5);
		}
		const uint64_t preview_skipped = preview.loss().skipped - preview_skipped_before;
		std::printf("preview stalled 1 s: main received %d, main skipped %llu, preview skipped %llu\n", stalled_main,
			    (unsigned long long)(tap.skipped() - main_skipped_before), (unsigned long long)preview_skipped);
		Check(stalled_main >= 25 && tap.skipped() == main_skipped_before,
		      "a stalled preview costs the main consumer nothing (every frame received, none skipped)");
		Check(preview_skipped >= 5, "the stalled preview's own queue overflows and counts its skips");
		// After an overflow the first pop discards the stale queue; fresh frames follow.
		int after_overflow = 0;
		uint64_t first_after_overflow = 0;
		const DWORD overflow_start = GetTickCount();
		while (GetTickCount() - overflow_start < 500) {
			while (tap.pop(&message)) {
			}
			while (preview.pop(&pm)) {
				if (!first_after_overflow)
					first_after_overflow = pm.serial;
				++after_overflow;
			}
			Sleep(5);
		}
		std::printf("after the overflow: %d frames received, the first has serial %llu, the main consumer's newest during the stall was %llu\n",
			    after_overflow, (unsigned long long)first_after_overflow, (unsigned long long)stall_newest_main);
		Check(after_overflow >= 10, "after the overflow the preview receives fresh frames again");
		Check(first_after_overflow > stall_newest_main,
		      "the stale queue of the overflow is discarded: the first preview message after it is newer than the main consumer's newest during the stall");

		// The race: a consumer that pops late, right after a publish, must not be handed a message whose slot the tap may rewrite.
		// Each round stalls the preview past its overflow (a full queue holds the oldest frames), then pops it once right after
		// a frame was published. What comes back must be at least as new as the newest frame published before the pop began,
		// or the pop returns false. 30 rounds of 600 ms: 200 rounds would not fit the 120 s of this check.
		{
			int violations = 0, accepted = 0, refused = 0;
			for (int round = 0; round < 30; ++round) {
				while (preview.pop(&pm)) {
				}
				const DWORD round_start = GetTickCount();
				while (GetTickCount() - round_start < 600) {
					while (tap.pop(&message)) {
					}
					Sleep(5);
				}
				WaitForSingleObject(tap.frameEvent(), 1000); // the event may still be set from before: wait for a publish
				WaitForSingleObject(tap.frameEvent(), 1000);
				uint64_t newest_published = 0;
				while (tap.pop(&message))
					newest_published = message.serial;
				if (preview.pop(&pm)) {
					++accepted;
					if (pm.serial < newest_published)
						++violations;
				} else {
					++refused;
				}
			}
			std::printf("preview pops right after a publish, 30 rounds after a 600 ms stall: %d returned, %d refused, %d stale\n",
				    accepted, refused, violations);
			Check(violations == 0, "a late preview pop never returns a message older than the newest published frame");
		}

		// Off: nothing more reaches the preview; the main consumer keeps receiving.
		engine.setPreviewFrames(false);
		Sleep(100);
		while (preview.pop(&pm)) {
		}
		int off_preview = 0, off_main = 0;
		const DWORD off_start = GetTickCount();
		while (GetTickCount() - off_start < 500) {
			while (tap.pop(&message))
				++off_main;
			while (preview.pop(&pm))
				++off_preview;
			Sleep(5);
		}
		Check(off_preview == 0 && off_main >= 10, "with the preview off nothing reaches it and the main consumer keeps receiving");
	}

	// Late GPU copies: the next 15 frames take the pending path. Each must be published on a later
	// engine tick, in order, and none may be lost.
	while (tap.pop(&message)) {
	}
	const yavcu::IFrameSource::SourceLoss late_loss_before = tap.loss();
	const uint64_t late_handoffs_before = tap.handoffs();
	tap.forceLateCopiesForCheck(15);
	uint64_t late_serial = 0;
	bool late_ordered = true, late_contiguous = true;
	int late_popped = 0;
	const DWORD late_start = GetTickCount();
	while (GetTickCount() - late_start < 1000) {
		while (tap.pop(&message)) {
			late_ordered = late_ordered && message.serial > late_serial;
			late_contiguous = late_contiguous && (late_serial == 0 || message.serial == late_serial + 1);
			late_serial = message.serial;
			++late_popped;
		}
		Sleep(5);
	}
	const yavcu::IFrameSource::SourceLoss late_loss = tap.loss();
	const uint64_t late_count = late_loss.late - late_loss_before.late;
	const uint64_t late_skipped = late_loss.skipped - late_loss_before.skipped;
	const uint64_t late_cancelled = late_loss.cancelled - late_loss_before.cancelled;
	const uint64_t late_handoffs = tap.handoffs() - late_handoffs_before;
	std::printf("with 15 copies forced late, in 1 second: %llu published, %llu late, %llu skipped, %llu cancelled, "
		    "%d received\n",
		    (unsigned long long)late_handoffs, (unsigned long long)late_count, (unsigned long long)late_skipped,
		    (unsigned long long)late_cancelled, late_popped);
	// A copy may also be late on its own, which only adds to the count; a seam that does nothing
	// cannot reach 12.
	Check(late_count >= 12, "at least 12 of the 15 forced frames are counted late");
	Check(late_skipped == 0 && late_cancelled == 0 && late_contiguous,
	      "no frame is skipped, cancelled or lost while copies are late (no serial gap)");
	Check(late_popped >= 25 && late_ordered, "with late copies the serials still rise strictly");

	// A ring change while copies are pending: five more late copies, then the canvas goes to another
	// size and back. No message of an old ring may follow a message of a newer one.
	tap.forceLateCopiesForCheck(5);
	uint32_t newest_generation = 0;
	uint32_t generations_seen = 0;
	uint64_t change_serial = 0;
	bool generations_ordered = true, change_ordered = true, change_sized = true;
	auto consume_now = [&] {
		while (tap.pop(&message)) {
			generations_ordered = generations_ordered && message.ring_generation >= newest_generation;
			if (message.ring_generation > newest_generation) {
				newest_generation = message.ring_generation;
				++generations_seen;
			}
			change_ordered = change_ordered && message.serial > change_serial;
			change_serial = message.serial;
			change_sized = change_sized && ((message.width == 640 && message.height == 360) ||
							(message.width == 480 && message.height == 270));
		}
	};
	auto consume_for = [&](DWORD ms) {
		const DWORD start = GetTickCount();
		while (GetTickCount() - start < ms) {
			consume_now();
			Sleep(5);
		}
	};
	// The starting ring counts as seen only once one of its messages has been consumed here, so the
	// count below does not depend on when the first change happens.
	uint32_t starting_generation = 0;
	tap.withRing([&](const yavcu::RingInfo &ring) { starting_generation = ring.generation; });
	const bool starting_seen = WaitFor([&] {
		consume_now();
		return newest_generation == starting_generation;
	}, 2000);
	Check(starting_seen, "a message of the current ring is consumed before the canvas changes (within 2 seconds)");
	const uint64_t steady_one_gaps = tap.loss().upstream_gaps - steady_one_start;
	const yavcu::CanvasChange changed_away = engine.setCanvasSize(480, 270);
	consume_for(500);
	const yavcu::CanvasChange changed_back = engine.setCanvasSize(640, 360);
	consume_for(500);
	std::printf("canvas 480x270 and back: changes %s/%s, %u ring generations seen in the messages, newest %u\n",
		    CanvasChangeText(changed_away), CanvasChangeText(changed_back), generations_seen, newest_generation);
	Check(changed_away == yavcu::CanvasChange::Changed && changed_back == yavcu::CanvasChange::Changed &&
		      !engine.videoFailed(),
	      "the canvas changes to 480x270 and back");
	Check(engine.setCanvasSize(640, 360) == yavcu::CanvasChange::Unchanged,
	      "setting the canvas to its current size reports Unchanged");
	Check(generations_seen >= 3 && generations_ordered,
	      "no message of an old ring follows a message of a newer one across two canvas changes");
	Check(change_ordered && change_sized, "across the canvas changes serials rise and sizes match a canvas");

	// Cancellation: a forced-late frame stays pending until the next frame is picked up, so while
	// frames are forced one is always pending between engine ticks. A canvas change, and then a
	// detach, must cancel it and count it.
	auto wait_for_pending = [&] {
		return WaitFor([&] {
			while (tap.pop(&message)) {
			}
			return tap.pendingForCheck() > 0;
		}, 2000);
	};
	tap.forceLateCopiesForCheck(15);
	const bool pending_at_change = wait_for_pending();
	const uint64_t cancelled_before_change = tap.loss().cancelled;
	const yavcu::CanvasChange cancel_change = engine.setCanvasSize(480, 270);
	const bool cancelled_by_change = WaitFor([&] {
		while (tap.pop(&message)) {
		}
		return tap.loss().cancelled > cancelled_before_change;
	}, 1000);
	tap.forceLateCopiesForCheck(0);
	std::printf("canvas change with a frame pending: pending seen %s, change %s, cancelled %llu -> %llu\n",
		    pending_at_change ? "yes" : "no", CanvasChangeText(cancel_change),
		    (unsigned long long)cancelled_before_change, (unsigned long long)tap.loss().cancelled);
	Check(pending_at_change && cancel_change == yavcu::CanvasChange::Changed && cancelled_by_change,
	      "a frame pending when the canvas changes size is cancelled and counted");
	Check(engine.setCanvasSize(640, 360) == yavcu::CanvasChange::Changed, "the canvas changes back to 640x360");
	consume_for(300);

	// Two outcomes are correct. Usually the forced frame is still pending when the detach lands and
	// is cancelled. If the detach lands while the graphics thread renders a tick that holds a newer
	// pickup, the forced frame is complete and published in that tick and the newer pickup is
	// discarded, which also counts as cancelled; if that newer pickup was copied before the detach,
	// it is published too. Either way nothing may be pending when clearCapture returns, and nothing
	// may be published after it: no source is set until the sound block.
	tap.forceLateCopiesForCheck(15);
	const bool pending_at_detach = wait_for_pending();
	const uint64_t cancelled_before_detach = tap.loss().cancelled;
	const uint64_t handoffs_before_detach = tap.handoffs();
	engine.clearCapture(); // the detach path
	const uint64_t cancelled_after_detach = tap.loss().cancelled;
	const uint64_t handoffs_after_detach = tap.handoffs();
	const uint32_t pending_after_detach = tap.pendingForCheck();
	tap.forceLateCopiesForCheck(0);
	uint64_t newest_before_return = 0;
	while (tap.pop(&message))
		newest_before_return = message.serial;
	const DWORD quiet_start = GetTickCount();
	int popped_after_return = 0;
	while (GetTickCount() - quiet_start < 300) {
		while (tap.pop(&message))
			++popped_after_return;
		Sleep(5);
	}
	const uint64_t handoffs_after_quiet = tap.handoffs();
	const bool detach_cancelled = cancelled_after_detach > cancelled_before_detach;
	const bool detach_published = !detach_cancelled && handoffs_after_detach > handoffs_before_detach;
	const bool nothing_after = pending_after_detach == 0 && handoffs_after_quiet == handoffs_after_detach &&
				   popped_after_return == 0;
	std::printf("clearCapture with a frame pending: pending seen %s, cancelled %llu -> %llu, published %llu -> %llu "
		    "(newest serial %llu), pending after %u, published in the next 300 ms %llu; outcome: %s\n",
		    pending_at_detach ? "yes" : "no", (unsigned long long)cancelled_before_detach,
		    (unsigned long long)cancelled_after_detach, (unsigned long long)handoffs_before_detach,
		    (unsigned long long)handoffs_after_detach, (unsigned long long)newest_before_return,
		    pending_after_detach, (unsigned long long)(handoffs_after_quiet - handoffs_after_detach),
		    detach_cancelled ? "cancelled" : (detach_published ? "published" : "neither"));
	Check(pending_at_detach && (detach_cancelled || detach_published) && nothing_after,
	      "a frame pending when the source is cleared is cancelled or published before clearCapture returns, and "
	      "nothing of the source follows");

	// Plan 10: a source without sound still has the video tap (the frames above), and a sync mark armed on it never gets a
	// beep time, because there is no sound packet to take it from.
	engine.setTestPattern(640, 360, 30);
	{
		const uint64_t silent_handoffs_before = tap.handoffs();
		const bool silent_frames = WaitFor([&] {
			yavcu::FrameMessage drain;
			while (tap.pop(&drain)) {
			}
			return tap.handoffs() - silent_handoffs_before >= 10;
		}, 3000);
		const bool silent_armed = tap.armSyncMark();
		WaitFor([&] {
			yavcu::FrameMessage drain;
			while (tap.pop(&drain)) {
			}
			return false;
		}, 500);
		const yavcu::FrameTap::SyncMark silent_mark = tap.syncMark();
		std::printf("sync mark on a source without sound: armed %s, beep %llu ns, frame %llu ns\n", silent_armed ? "yes" : "no",
			    (unsigned long long)silent_mark.beep_ns, (unsigned long long)silent_mark.frame_ns);
		tap.cancelSyncMark();
		Check(silent_frames && silent_armed && silent_mark.beep_ns == 0 && silent_mark.frame_ns == 0,
		      "a source without sound still publishes frames, and a sync mark armed on it gets no beep time in 500 ms");
	}

	// The sound path: a source with (silent) audio, so monitors are created, moved between devices,
	// switched off by mute and on again. clearCapture switches monitoring off and releases the source
	// before the engine stops, so no monitor is live at stop. Nothing is heard: every sample is zero.
	engine.setTestPattern(640, 360, 30, true);
	// The second steady phase: the whole sound block, with one source and no canvas change.
	const uint64_t steady_two_start = tap.loss().upstream_gaps;
	std::printf("sound: the test pattern with silent audio is the source\n");
	const uint64_t audio_handoffs_before = tap.handoffs();
	const bool audio_frames =
		WaitFor([&] {
			while (tap.pop(&message)) {
			}
			return tap.handoffs() - audio_handoffs_before >= 10;
		}, 3000);
	Check(audio_frames, "the test pattern with audio publishes frames");
	bool frames_throughout = true;
	bool monitoring_as_expected = true;
	auto sound_step = [&](const std::string &name, bool monitored, const std::function<void()> &step) {
		step();
		const bool monitoring = engine.monitoring();
		const uint64_t before_step = tap.handoffs();
		const DWORD start = GetTickCount();
		while (GetTickCount() - start < 300) {
			while (tap.pop(&message)) {
			}
			Sleep(5);
		}
		const uint64_t published_after = tap.handoffs() - before_step;
		std::printf("sound: %s: monitoring %s, %llu frames published in the next 300 ms\n", name.c_str(),
			    monitoring ? "on" : "off", (unsigned long long)published_after);
		frames_throughout = frames_throughout && published_after >= 5;
		monitoring_as_expected = monitoring_as_expected && monitoring == monitored;
	};
	sound_step("setMuted(false)", true, [&] { engine.setMuted(false); });
	sound_step("setVolume(40)", true, [&] { engine.setVolume(40); });
	for (size_t i = 0; i < monitors.size() && i < 3; ++i) {
		const yavcu::AudioDevice device = monitors[i];
		sound_step("setMonitorDevice(\"" + device.name + "\")", true,
			   [&] { engine.setMonitorDevice(device.name, device.id); });
	}
	sound_step("setMonitorDevice(\"Default\")", true, [&] { engine.setMonitorDevice("Default", "default"); });
	sound_step("setMuted(true)", false, [&] { engine.setMuted(true); });
	sound_step("setMuted(false)", true, [&] { engine.setMuted(false); });
	Check(frames_throughout, "frames keep being published through every sound step (at least 5 in 300 ms each)");
	Check(monitoring_as_expected, "the source is monitored at every unmuted step and not while muted");
	// The audio delay: libobs's sync offset of the source, in milliseconds.
	engine.setAudioDelayMs(40);
	Check(engine.audioDelayMs() == 40, "a source with audio holds the audio delay of 40 ms");
	engine.setAudioDelayMs(-20);
	Check(engine.audioDelayMs() == -20, "a negative audio delay (earlier sound) is held too");
	engine.setAudioDelayMs(5000);
	Check(engine.audioDelayMs() == 1000, "an audio delay above 1000 ms is clamped to 1000 ms");
	engine.setAudioDelayMs(0);

	const uint64_t upstream_gaps = tap.loss().upstream_gaps;
	const uint64_t steady_two_gaps = upstream_gaps - steady_two_start;
	const uint64_t reset_gaps = upstream_gaps - steady_one_gaps - steady_two_gaps;
	std::printf("upstream gaps: %llu in the first steady phase, %llu in the sound block, %llu across the canvas "
		    "and source changes (not checked)\n",
		    (unsigned long long)steady_one_gaps, (unsigned long long)steady_two_gaps,
		    (unsigned long long)reset_gaps);
	Check(steady_one_gaps == 0 && steady_two_gaps == 0,
	      "no upstream gap is estimated for the 30 fps test pattern in the phases without a canvas or source change");

	// Plan 10: the sync mark on the test pattern with sound (silent samples, so the beep is the only sound).
	engine.setTestPattern(640, 360, 30, true);
	WaitFor([&] {
		uint32_t w = 0, h = 0;
		return engine.sourceSize(&w, &h) && w == 640 && h == 360;
	}, 3000);
	{
		yavcu::FrameMessage drain;
		while (tap.pop(&drain)) {
		}
	}
	const bool armed = tap.armSyncMark();
	const bool armed_again = tap.armSyncMark();
	Check(armed && !armed_again, "the sync mark is armed once; a second arm while it is under way is ignored");
	int marked_messages = 0;
	auto drain_marks = [&] {
		yavcu::FrameMessage m;
		while (tap.pop(&m))
			if (m.sync_mark)
				++marked_messages;
	};
	const bool done = WaitFor([&] {
		drain_marks();
		const yavcu::FrameTap::SyncMark mark = tap.syncMark();
		return mark.frame_ns && mark.beep_done && marked_messages > 0;
	}, 3000);
	WaitFor([&] { drain_marks(); return false; }, 500); // half a second more: no second marked frame
	const yavcu::FrameTap::SyncMark mark = tap.syncMark();
	std::printf("sync mark: beep %llu ns, frame %llu ns, frame - beep %.1f ms, beep done %s, marked messages %d\n",
		    (unsigned long long)mark.beep_ns, (unsigned long long)mark.frame_ns,
		    mark.frame_ns >= mark.beep_ns ? (double)(mark.frame_ns - mark.beep_ns) / 1e6 : -1.0,
		    mark.beep_done ? "yes" : "no", marked_messages);
	Check(done && mark.beep_ns != 0 && mark.frame_ns >= mark.beep_ns && mark.frame_ns - mark.beep_ns <= 34'000'000,
	      "the marked frame is the first at or after the beep's time (within one frame interval at 30 fps)");
	Check(marked_messages == 1, "exactly one published message carries the sync mark");
	Check(tap.armSyncMark(), "a new mark can be armed once the last one is done");
	tap.cancelSyncMark();
	Check(tap.armSyncMark(), "a cancelled mark can be armed again at once");
	tap.cancelSyncMark();
	// Plan 22: with the checks silent, the monitor's sound and the beep above reached the silencer, so nothing was heard.
	if (yavcu::ChecksSilent()) {
		std::printf("%s\n", yavcu::CheckSoundLine().c_str());
		Check(yavcu::SilencedBuffers() > 0, "the monitor's sound and the beep were played into silent render buffers");
	}

	// Plan 10: the loopback recorder on the default output device. On a PC whose device cannot be recorded it must say why.
	{
		yavcu::LoopbackRecorder recorder;
		std::string loopback_error;
		const uint64_t before_ns = yavcu::NowNs();
		const bool opened = recorder.start("default", 600, &loopback_error);
		if (opened) {
			Sleep(700);
			recorder.stop();
			const uint64_t after_ns = yavcu::NowNs();
			const yavcu::TimedSamples s = recorder.take();
			bool rising = true;
			for (size_t i = 1; i < s.anchors.size(); ++i)
				rising = rising && s.anchors[i].first > s.anchors[i - 1].first && s.anchors[i].second > s.anchors[i - 1].second;
			// Every packet time must fall between the start and the stop, with 50 ms of slack on each side.
			bool on_clock = true;
			for (const auto &anchor : s.anchors)
				on_clock = on_clock && anchor.second + 50'000'000ull >= before_ns && anchor.second <= after_ns + 50'000'000ull;
			if (s.anchors.empty()) {
				std::printf("loopback: rate %u, %zu samples, %zu packets, no packets\n", s.rate, s.mono.size(), s.anchors.size());
			} else {
				const double first_ms = (double)(int64_t)(s.anchors.front().second - before_ns) / 1e6;
				const double last_ms = (double)(int64_t)(s.anchors.back().second - before_ns) / 1e6;
				std::printf("loopback: rate %u, %zu samples, %zu packets, first packet %.1f ms, last packet %.1f ms from the start\n",
				            s.rate, s.mono.size(), s.anchors.size(), first_ms, last_ms);
			}
			// At least one packet (bug sweep 5's D5: with none, the two loops above hold for nothing): the silent pattern's sound is
			// monitored here, and its stream keeps the device's mix running, so the loopback delivers packets.
			Check(s.rate > 0 && !s.anchors.empty() && rising && on_clock && !recorder.running(),
			      "the loopback recorder records the default output device with rising packet times on the program's clock, and stops");
		} else {
			std::printf("loopback: not opened: %s\n", loopback_error.c_str());
			Check(!loopback_error.empty(), "the loopback recorder says why it could not open the default output device");
		}
	}

	// Plan 15: the user's filters on the test pattern with sound.
	{
		using yavcu::FilterKind;
		using yavcu::FilterState;
		auto drain = [&] {
			yavcu::FrameMessage m;
			while (tap.pop(&m)) {
			}
		};
		// The pixel (8, 8) of the newest frame, 300 ms after a change (frames are consumed meanwhile, so they are published).
		auto pixel = [&](uint8_t out[4]) {
			WaitFor([&] { drain(); return false; }, 300);
			return engine.canvasPixelForCheck(8, 8, out);
		};
		auto differs = [](const uint8_t *a, const uint8_t *b, int by) {
			for (int i = 0; i < 3; ++i)
				if (std::abs((int)a[i] - (int)b[i]) > by)
					return true;
			return false;
		};
		auto names_text = [](const std::vector<std::string> &names) {
			std::string text;
			for (const std::string &n : names)
				text += (text.empty() ? "" : " | ") + n;
			return text;
		};
		uint8_t plain[4] = {}, graded[4] = {}, restored[4] = {}, after_change[4] = {};
		const bool read_plain = pixel(plain);
		const uint64_t color = engine.addFilter(FilterKind::Video, "color_filter_v2");
		engine.changeFilterSettings(color, "{\"gamma\":1.0}");
		const bool read_graded = pixel(graded);
		engine.setFilterEnabled(color, false);
		const bool read_restored = pixel(restored);
		engine.setFilterEnabled(color, true);
		std::printf("Color Correction, gamma 1.0, at (8,8): B=%d G=%d R=%d without, B=%d G=%d R=%d with, B=%d G=%d R=%d turned off\n",
			    plain[0], plain[1], plain[2], graded[0], graded[1], graded[2], restored[0], restored[1], restored[2]);
		Check(color != 0 && read_plain && read_graded && differs(plain, graded, 8),
		      "a Color Correction filter with gamma 1.0 changes the test pattern's pixels");
		Check(read_restored && !differs(plain, restored, 3), "turning it off restores them");
		std::vector<std::string> names = engine.sourceFilterNamesForCheck();
		std::printf("filters on the source, in the order applied: %s\n", names_text(names).c_str());
		Check(names == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep", "Color Correction"}),
		      "the frame tap and the sync beep stay first, the user's filter follows");
		const std::vector<yavcu::FilterRow> video_rows = engine.filters(FilterKind::Video);
		Check(video_rows.size() == 1 && video_rows[0].name == "Color Correction" && video_rows[0].state == FilterState::Ready &&
			      engine.filters(FilterKind::Audio).empty(),
		      "the lists hold only the user's filter: the program's own stay hidden");

		const uint64_t sharpen = engine.addFilter(FilterKind::Video, "sharpness_filter_v2");
		const uint64_t noise = engine.addFilter(FilterKind::Audio, "noise_suppress_filter_v2");
		names = engine.sourceFilterNamesForCheck();
		Check(sharpen && noise &&
			      names == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep", "Color Correction", "Sharpen",
								 "Noise Suppression"}),
		      "Sharpen and Noise Suppression follow in the order of their lists (video, then audio)");
		const bool moved = engine.moveFilter(sharpen, -1);
		names = engine.sourceFilterNamesForCheck();
		Check(moved && names == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep", "Sharpen", "Color Correction",
								   "Noise Suppression"}),
		      "Move Up puts Sharpen before Color Correction, still after the program's own filters");
		Check(!engine.moveFilter(sharpen, -1) && engine.sourceFilterNamesForCheck() == names,
		      "the first filter of a list does not move up past the program's filters");
		engine.moveFilter(sharpen, 1);

		// A source change keeps them, in order, with their state.
		engine.setTestPattern(640, 360, 30, true);
		WaitFor([&] {
			uint32_t fw = 0, fh = 0;
			return engine.sourceSize(&fw, &fh);
		}, 3000);
		names = engine.sourceFilterNamesForCheck();
		std::printf("after a source change: %s\n", names_text(names).c_str());
		Check(names == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep", "Color Correction", "Sharpen",
							 "Noise Suppression"}),
		      "the filters survive a source change, in order, after the program's own");
		Check(pixel(after_change) && differs(plain, after_change, 8), "and Color Correction still changes the picture");

		// Save and load: the same lists and settings, attached again.
		const std::string path = std::string(temp) + "yavcu-engine-check-filters.json";
		const std::string color_settings = engine.filterSettingsJsonForCheck(color);
		Check(engine.saveFilters(path), "the filters are saved to a file");
		std::string saved_text;
		{
			std::ifstream saved_in(path, std::ios::binary);
			saved_text.assign(std::istreambuf_iterator<char>(saved_in), std::istreambuf_iterator<char>());
		}
		Check(yavcu::SameFilters(QByteArray::fromStdString(engine.filtersText()), QByteArray::fromStdString(saved_text)),
		      "plan 25: the filters as text are the saved file's filters");
		yavcu::FilterSetup setup;
		setup.file_path = path;
		bool kept = false;
		Check(engine.loadFilters(setup, &kept) == yavcu::FilterFileStatus::Loaded, "the file is loaded again");
		const std::vector<yavcu::FilterRow> loaded_video = engine.filters(FilterKind::Video);
		const std::vector<yavcu::FilterRow> loaded_audio = engine.filters(FilterKind::Audio);
		Check(loaded_video.size() == 2 && loaded_video[0].name == "Color Correction" && loaded_video[1].name == "Sharpen" &&
			      loaded_audio.size() == 1 && loaded_audio[0].name == "Noise Suppression" &&
			      engine.filterSettingsJsonForCheck(loaded_video[0].id) == color_settings,
		      "a save and load round trip gives the same lists and settings");
		Check(engine.sourceFilterNamesForCheck() == names, "and attaches them again in the same order");
		Check(yavcu::SameFilters(QByteArray::fromStdString(engine.filtersText()), QByteArray::fromStdString(saved_text)),
		      "plan 25: after a load the filters as text are the loaded file's, so a loaded profile has no unsaved change");

		// An entry of a type that is not registered: kept as not available and written back unchanged.
		std::vector<yavcu::SavedFilter> saved;
		yavcu::ReadFilterFile(path, &saved);
		std::vector<std::string> entries;
		for (const yavcu::SavedFilter &s : saved)
			entries.push_back(s.json);
		entries.push_back(R"({"id":"yavcu_no_such_filter","versioned_id":"yavcu_no_such_filter","name":"Missing One",)"
				  R"("enabled":true,"settings":{"strength":7},"private_settings":{"yavcu_kind":"video"}})");
		// And one of the program's own types (the frame tap): registered, but never created from a file.
		entries.push_back(R"({"id":"yavcu_frame_tap","versioned_id":"yavcu_frame_tap","name":"Own Tap",)"
				  R"("enabled":true,"settings":{},"private_settings":{"yavcu_kind":"video"}})");
		yavcu::WriteFilterFile(path, entries);
		std::vector<yavcu::SavedFilter> with_unknown;
		yavcu::ReadFilterFile(path, &with_unknown);
		const std::string unknown_before = with_unknown.size() == 5 ? with_unknown[3].json : std::string();
		const std::string own_before = with_unknown.size() == 5 ? with_unknown[4].json : std::string();
		engine.loadFilters(setup, &kept);
		const std::vector<yavcu::FilterRow> rows_unknown = engine.filters(FilterKind::Video);
		Check(rows_unknown.size() == 4 && rows_unknown[2].name == "Missing One" &&
			      rows_unknown[2].state == FilterState::NotAvailable &&
			      yavcu::FilterRowText(rows_unknown[2]) == "Missing One (not available)",
		      "an entry of a type that is not registered stays in the list as not available");
		Check(rows_unknown.size() == 4 && rows_unknown[3].name == "Own Tap" &&
			      rows_unknown[3].state == FilterState::NotAvailable,
		      "an entry of one of the program's own types is not available either");
		Check(engine.sourceFilterNamesForCheck() == names, "and neither is attached to the source");
		engine.saveFilters(path);
		std::vector<yavcu::SavedFilter> written;
		yavcu::ReadFilterFile(path, &written);
		// They are in the video list, so they are written before the audio list's Noise Suppression.
		Check(!unknown_before.empty() && !own_before.empty() && written.size() == 5 && written[2].name == "Missing One" &&
			      written[2].json == unknown_before && written[3].name == "Own Tap" && written[3].json == own_before,
		      "and both are written back unchanged");

		// The same entry of the program's own type held back ([filters] crashed): Try Again does not create it either.
		setup.crashed = {"video:Own Tap"};
		engine.loadFilters(setup, &kept);
		setup.crashed.clear();
		uint64_t own_id = 0;
		bool own_held = false;
		for (const yavcu::FilterRow &row : engine.filters(FilterKind::Video)) {
			if (row.name == "Own Tap") {
				own_id = row.id;
				own_held = row.state == FilterState::HeldBack;
			}
		}
		const bool own_retried = own_id && engine.retryFilter(own_id);
		bool own_not_available = false;
		for (const yavcu::FilterRow &row : engine.filters(FilterKind::Video))
			if (row.id == own_id)
				own_not_available = row.state == FilterState::NotAvailable;
		Check(own_held && !own_retried && own_not_available && engine.sourceFilterNamesForCheck() == names,
		      "Try Again on a held-back entry of the program's own type does not create it: it becomes not available");

		// An entry with filters of its own: obs_load_source would create each, of any type, as a filter of the filter. The
		// filter is set up without them.
		yavcu::WriteFilterFile(path, {R"({"id":"sharpness_filter","versioned_id":"sharpness_filter_v2","name":"Nested Host",)"
					      R"("enabled":true,"settings":{},"private_settings":{"yavcu_kind":"video"},)"
					      R"("filters":[{"id":"color_filter","versioned_id":"color_filter_v2","name":"Nested Color",)"
					      R"("enabled":true,"settings":{"gamma":1.0}}]})"});
		const bool nested_loaded = engine.loadFilters(setup, &kept) == yavcu::FilterFileStatus::Loaded;
		const std::vector<yavcu::FilterRow> nested_rows = engine.filters(FilterKind::Video);
		engine.saveFilters(path);
		std::vector<yavcu::SavedFilter> nested_written;
		yavcu::ReadFilterFile(path, &nested_written);
		Check(nested_loaded && nested_rows.size() == 1 && nested_rows[0].name == "Nested Host" &&
			      nested_rows[0].state == FilterState::Ready && nested_written.size() == 1 &&
			      nested_written[0].json.find("Nested Color") == std::string::npos &&
			      nested_written[0].json.find("\"filters\"") == std::string::npos,
		      "an entry's own \"filters\" are dropped: the filter is set up and saved without them");

		for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
			for (const yavcu::FilterRow &row : engine.filters(kind))
				engine.removeFilter(row.id);

		// F7 and F8 (2026-11-20): all filters of a kind off and on at once, each filter's own tick, order and settings kept.
		{
			const std::vector<std::string> own = {"YAVCU frame tap", "YAVCU sync beep"};
			auto with_own = [&own](std::initializer_list<const char *> users) {
				std::vector<std::string> out = own;
				out.insert(out.end(), users.begin(), users.end());
				return out;
			};
			// A row's name, its tick and its state, for comparing lists.
			auto rows_text = [&](FilterKind kind) {
				std::string text;
				for (const yavcu::FilterRow &row : engine.filters(kind))
					text += (text.empty() ? "" : " | ") + row.name + (row.enabled ? " (on)" : " (off)");
				return text;
			};
			auto compact = [](const std::string &json) {
				std::string out;
				for (const char c : json)
					if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
						out += c;
				return out;
			};
			const uint64_t graded_id = engine.addFilter(FilterKind::Video, "color_filter_v2");
			engine.changeFilterSettings(graded_id, "{\"gamma\":1.0}");
			const uint64_t unticked_id = engine.addFilter(FilterKind::Video, "sharpness_filter_v2");
			engine.setFilterEnabled(unticked_id, false);
			const uint64_t audio_id = engine.addFilter(FilterKind::Audio, "noise_suppress_filter_v2");
			const std::vector<std::string> all_on = with_own({"Color Correction", "Sharpen", "Noise Suppression"});
			const std::string video_rows_before = rows_text(FilterKind::Video);
			const std::string graded_settings = engine.filterSettingsJsonForCheck(graded_id);
			uint8_t toggled_on[4] = {}, toggled_off[4] = {}, toggled_back[4] = {};
			const bool read_on = pixel(toggled_on);
			Check(graded_id && unticked_id && audio_id && engine.sourceFilterNamesForCheck() == all_on &&
				      engine.filtersOn(FilterKind::Video) && engine.filtersOn(FilterKind::Audio) && read_on &&
				      differs(plain, toggled_on, 8),
			      "filter toggles: both kinds start on; Color Correction (ticked, gamma 1.0), Sharpen (unticked) and Noise "
			      "Suppression are attached and the picture is graded");

			engine.setFiltersOn(FilterKind::Video, false);
			names = engine.sourceFilterNamesForCheck();
			const bool read_off = pixel(toggled_off);
			std::printf("video filters off: on the source %s; rows %s; (8,8) B=%d G=%d R=%d (B=%d G=%d R=%d without filters)\n",
				    names_text(names).c_str(), rows_text(FilterKind::Video).c_str(), toggled_off[0], toggled_off[1],
				    toggled_off[2], plain[0], plain[1], plain[2]);
			Check(!engine.filtersOn(FilterKind::Video) && engine.filtersOn(FilterKind::Audio) &&
				      names == with_own({"Noise Suppression"}),
			      "video filters off: the video filters leave the source, the program's own and the audio filter stay");
			Check(read_off && !differs(plain, toggled_off, 3), "video filters off: the picture is the unfiltered one");
			Check(rows_text(FilterKind::Video) == video_rows_before && engine.filterSettingsJsonForCheck(graded_id) == graded_settings,
			      "video filters off: the list, its order, each filter's own tick and settings are unchanged");

			// A save while off writes each filter's own enabled flag.
			const std::string toggle_path = std::string(temp) + "yavcu-engine-check-toggle.json";
			const bool toggle_saved = engine.saveFilters(toggle_path);
			std::vector<yavcu::SavedFilter> toggle_written;
			yavcu::ReadFilterFile(toggle_path, &toggle_written);
			Check(toggle_saved && toggle_written.size() == 3 && toggle_written[0].name == "Color Correction" &&
				      compact(toggle_written[0].json).find("\"enabled\":true") != std::string::npos &&
				      toggle_written[1].name == "Sharpen" &&
				      compact(toggle_written[1].json).find("\"enabled\":false") != std::string::npos &&
				      toggle_written[2].name == "Noise Suppression" &&
				      compact(toggle_written[2].json).find("\"enabled\":true") != std::string::npos,
			      "a save while video filters are off writes each filter's own enabled flag (on, off, on), not \"off\"");
			DeleteFileA(toggle_path.c_str());

			engine.setFiltersOn(FilterKind::Video, true);
			names = engine.sourceFilterNamesForCheck();
			const bool read_back = pixel(toggled_back);
			Check(engine.filtersOn(FilterKind::Video) && names == all_on && rows_text(FilterKind::Video) == video_rows_before &&
				      read_back && differs(plain, toggled_back, 8),
			      "video filters on again: the same filters in the same order on the source, the same ticks, the graded picture");

			engine.setFiltersOn(FilterKind::Audio, false);
			const bool audio_off = engine.sourceFilterNamesForCheck() == with_own({"Color Correction", "Sharpen"});
			engine.setFiltersOn(FilterKind::Video, false);
			const bool both_off = engine.sourceFilterNamesForCheck() == own;
			Check(audio_off && both_off && !engine.filtersOn(FilterKind::Audio),
			      "audio filters off takes Noise Suppression off alone; with both kinds off only the program's own filters are attached");

			// Changes while off: kept, shown when the kind is on again. A source change keeps the kinds off.
			const uint64_t added_off = engine.addFilter(FilterKind::Video, "color_filter_v2");
			const bool moved_off = engine.moveFilter(unticked_id, -1);
			engine.setFilterEnabled(unticked_id, true);
			const bool added_off_detached = engine.sourceFilterNamesForCheck() == own;
			engine.setTestPattern(640, 360, 30, true);
			WaitFor([&] {
				uint32_t fw = 0, fh = 0;
				return engine.sourceSize(&fw, &fh);
			}, 3000);
			names = engine.sourceFilterNamesForCheck();
			std::printf("both kinds off, after an Add, a move, a tick and a source change: on the source %s; rows %s\n",
				    names_text(names).c_str(), rows_text(FilterKind::Video).c_str());
			Check(added_off && moved_off && added_off_detached && names == own &&
				      rows_text(FilterKind::Video) == "Sharpen (on) | Color Correction (on) | Color Correction 2 (on)",
			      "while off, an Add, a move and a tick change the list but attach nothing, also after a source change");
			engine.setFiltersOn(FilterKind::Video, true);
			const bool video_back = engine.sourceFilterNamesForCheck() ==
						with_own({"Sharpen", "Color Correction", "Color Correction 2"});
			engine.setFiltersOn(FilterKind::Audio, true);
			names = engine.sourceFilterNamesForCheck();
			std::printf("both kinds on again: %s\n", names_text(names).c_str());
			Check(video_back && names == with_own({"Sharpen", "Color Correction", "Color Correction 2", "Noise Suppression"}),
			      "turned on again, the filters are attached in the list's new order, the new one included, then the audio filter");
			engine.setFiltersOn(FilterKind::Video, true); // on while on: nothing changes
			Check(engine.sourceFilterNamesForCheck() == names, "turning a kind on that is on changes nothing");
			for (const FilterKind kind : {FilterKind::Video, FilterKind::Audio})
				for (const yavcu::FilterRow &row : engine.filters(kind))
					engine.removeFilter(row.id);
		}

		DeleteFileA(path.c_str());
		Check(engine.sourceFilterNamesForCheck() == std::vector<std::string>({"YAVCU frame tap", "YAVCU sync beep"}) &&
			      engine.filters(FilterKind::Video).empty(),
		      "removing every filter leaves the program's own filters only");
	}

	// Plan 24: the ReShade effect filter on the test pattern (engine_check_reshade.cpp).
	CheckReshadeFilter(engine, tap, temp);
	// Plan 26: deinterlacing on the interlaced test pattern (engine_check_deinterlace.cpp).
	CheckDeinterlaceOneField(engine, tap);
	CheckDeinterlaceTwoFields(engine, tap, temp);

	// Plan 21: window and display capture (Windows Graphics Capture through libobs-winrt), with the check's own window. The
	// window list leaves this process's windows out, so the check lists them for itself (Engine::setOwnWindowsForCheck).
	{
		std::printf("window capture (plan 21)\n");
		Check(engine.windowCaptureAvailable(), "window capture is available on this PC (Windows Graphics Capture)");
		engine.setOwnWindowsForCheck(true);
		// Waits up to timeout_ms for done, running the window's messages and taking the published frames meanwhile.
		auto wait_pumping = [&](const std::function<bool()> &done, DWORD timeout_ms) {
			return WaitFor([&] {
				PumpMessages();
				yavcu::FrameMessage m;
				while (tap.pop(&m)) {
				}
				return done();
			}, timeout_ms);
		};
		// The newest frame's pixel at the window's centre (the source is drawn at the canvas's top left), within 8 of the
		// window's colour (B 255, G 160, R 0).
		uint8_t centre[4] = {};
		auto window_colour = [&] {
			if (!engine.canvasPixelForCheck(160, 100, centre))
				return false;
			return std::abs((int)centre[0] - 255) <= 8 && std::abs((int)centre[1] - 160) <= 8 && std::abs((int)centre[2] - 0) <= 8;
		};
		auto find_target = [&](yavcu::WindowTarget *target) {
			for (const yavcu::WindowInfo &info : engine.windows()) {
				if (info.target.title == "YAVCU capture check" && info.target.window_class == "YavcuCheckCapture") {
					*target = info.target;
					return true;
				}
			}
			return false;
		};

		HWND window = MakeCheckWindow();
		PumpMessages();
		yavcu::WindowTarget target;
		const bool listed = window && find_target(&target);
		std::printf("check window: %s, listed as \"%s\" (%s, %s)\n", window ? "made" : "not made", target.title.c_str(),
			    target.window_class.c_str(), target.exe.c_str());
		yavcu::CaptureConfig config;
		config.kind = yavcu::CaptureKind::Window;
		config.window = target;
		config.window_sound = false;
		config.cursor = false; // the pointer passing over the window would change its pictures
		engine.setCapture(config);
		const uint64_t handoffs_at_start = tap.handoffs();
		uint32_t ww = 0, wh = 0;
		const bool window_sized = wait_pumping([&] { return engine.sourceSize(&ww, &wh) && ww == 320 && wh == 200; }, 3000);
		const bool coloured = wait_pumping([&] { return tap.handoffs() > handoffs_at_start && window_colour(); }, 3000);
		std::printf("window capture: size %ux%u, %llu frames, centre B=%d G=%d R=%d, name \"%s\"\n", ww, wh,
			    (unsigned long long)(tap.handoffs() - handoffs_at_start), centre[0], centre[1], centre[2],
			    engine.captureName().c_str());
		Check(listed && window_sized && coloured && !engine.windowWaiting(),
		      "a window capture of the check's window is 320x200 within 3 s and its frames show the window's colour");
		// Task 2b: the tap hands on a frame of a source that draws itself only when the canvas changed, and a keep-alive when
		// none has gone out for 400 ms. A still window: keep-alives only (about five in 2 s), the rest counted as unchanged.
		wait_pumping([] { return false; }, 500); // the first pictures of the capture have settled
		const uint64_t still_handoffs = tap.handoffs();
		const uint64_t still_unchanged = tap.unchangedForCheck();
		wait_pumping([] { return false; }, 2000);
		const uint64_t still_published = tap.handoffs() - still_handoffs;
		const uint64_t still_unchanged_now = tap.unchangedForCheck() - still_unchanged;
		std::printf("still window: %llu frames published in 2 s, %llu unchanged\n", (unsigned long long)still_published,
			    (unsigned long long)still_unchanged_now);
		Check(still_published >= 3 && still_published <= 8 && still_unchanged_now > 0,
		      "a still window publishes 3 to 8 frames in 2 s (keep-alives only) and counts the others as unchanged");
		// A window that changes every 100 ms: each change is handed on, and the newest frame shows the last colour painted.
		const uint64_t changing_handoffs = tap.handoffs();
		COLORREF last_colour = kCheckWindowColour;
		for (int i = 0; i < 20; ++i) {
			last_colour = RGB(40 + 10 * i, 80, 200 - 5 * i);
			g_check_colour = last_colour;
			InvalidateRect(window, nullptr, FALSE);
			UpdateWindow(window);
			wait_pumping([] { return false; }, 100);
		}
		const uint64_t changing_published = tap.handoffs() - changing_handoffs;
		auto last_painted = [&] {
			return engine.canvasPixelForCheck(160, 100, centre) && std::abs((int)centre[0] - (int)GetBValue(last_colour)) <= 8 &&
			       std::abs((int)centre[1] - (int)GetGValue(last_colour)) <= 8 &&
			       std::abs((int)centre[2] - (int)GetRValue(last_colour)) <= 8;
		};
		const bool shows_last = wait_pumping(last_painted, 1000);
		std::printf("changing window: %llu frames published in 2 s; newest B=%d G=%d R=%d, last painted B=%d G=%d R=%d\n",
			    (unsigned long long)changing_published, centre[0], centre[1], centre[2], (int)GetBValue(last_colour),
			    (int)GetGValue(last_colour), (int)GetRValue(last_colour));
		Check(changing_published >= 15 && shows_last,
		      "a window repainted with a new colour every 100 ms for 2 s publishes at least 15 frames and the newest shows the "
		      "last colour painted");
		g_check_colour = kCheckWindowColour;
		InvalidateRect(window, nullptr, FALSE);
		UpdateWindow(window);
		// The window watch takes the window's new title for the capture's name (Task 2b).
		SetWindowTextW(window, L"YAVCU capture check (renamed)");
		const bool renamed = wait_pumping([&] {
			engine.updateWindowCapture();
			return engine.captureName() == "YAVCU capture check (renamed)";
		}, 3000);
		std::printf("renamed window: name \"%s\"\n", engine.captureName().c_str());
		Check(renamed, "a window capture's name follows the window's new title within 3 s");
		SetWindowTextW(window, kCheckWindowTitle);

		DestroyWindow(window);
		PumpMessages();
		const bool waiting = wait_pumping([&] {
			engine.updateWindowCapture();
			return engine.windowWaiting();
		}, 3000);
		Check(waiting, "with the window destroyed, the engine reports waiting for it within 3 s");
		window = MakeCheckWindow();
		const bool found_again = wait_pumping([&] {
			engine.updateWindowCapture();
			return !engine.windowWaiting();
		}, 3000);
		const uint64_t handoffs_again = tap.handoffs();
		const bool coloured_again = found_again && wait_pumping([&] { return tap.handoffs() > handoffs_again && window_colour(); }, 3000);
		std::printf("window reopened: %s, centre B=%d G=%d R=%d\n", found_again ? "found" : "not found", centre[0], centre[1],
			    centre[2]);
		Check(found_again && coloured_again,
		      "a new window of the same class and title is found within 3 s and the frames show its colour again");

		HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
		MONITORINFO monitor_info = {};
		monitor_info.cbSize = sizeof(monitor_info);
		GetMonitorInfoW(primary, &monitor_info);
		const uint32_t primary_w = (uint32_t)(monitor_info.rcMonitor.right - monitor_info.rcMonitor.left);
		const uint32_t primary_h = (uint32_t)(monitor_info.rcMonitor.bottom - monitor_info.rcMonitor.top);
		yavcu::CaptureConfig display_config;
		display_config.kind = yavcu::CaptureKind::Display;
		display_config.display = 1;
		engine.setCapture(display_config);
		uint32_t dw = 0, dh = 0;
		const bool display_sized =
			wait_pumping([&] { return engine.sourceSize(&dw, &dh) && dw == primary_w && dh == primary_h; }, 3000);
		const std::vector<std::string> displays = engine.displays();
		std::printf("display capture: size %ux%u, primary display %ux%u, first row \"%s\", name \"%s\"\n", dw, dh, primary_w,
			    primary_h, displays.empty() ? "" : displays[0].c_str(), engine.captureName().c_str());
		Check(display_sized, "a display capture of display 1 has the primary display's size within 3 s");

		config.window_sound = true;
		engine.setCapture(config);
		const std::string sound_id = engine.soundSourceIdForCheck();
		const std::string sound_window = engine.soundSourceWindowForCheck();
		const std::vector<std::string> sound_names = engine.sourceFilterNamesForCheck();
		config.window_sound = false;
		engine.setCapture(config);
		const std::string no_sound_id = engine.soundSourceIdForCheck();
		std::printf("window sound: \"%s\" with window \"%s\"; without: \"%s\"\n", sound_id.c_str(), sound_window.c_str(),
			    no_sound_id.c_str());
		Check(sound_id == "wasapi_process_output_capture" && sound_window == yavcu::ObsWindowText(target) && no_sound_id.empty(),
		      "with the window's sound an application audio source has the window's text; without it there is none");
		// Decision 3: the sync beep on the application audio source. The frame tap puts no filter on a source that draws itself
		// (Task 2b): it takes the canvas in its rendered callback.
		std::string sound_names_text;
		for (const std::string &n : sound_names)
			sound_names_text += (sound_names_text.empty() ? "" : " | ") + n;
		std::printf("filters with the window's sound: %s\n", sound_names_text.c_str());
		Check(sound_names == std::vector<std::string>({"YAVCU sync beep"}),
		      "with the window's sound the sync beep is on the application audio source and no frame tap filter is on the window "
		      "capture");

		engine.setTestPattern(640, 360, 30, true);
		engine.setOwnWindowsForCheck(false);
		if (window)
			DestroyWindow(window);
		PumpMessages();
	}

	// Plan 22: the program's game capture plugin (yavcu-game-capture.dll, OBS's game capture compiled in place) is opened beside
	// yavcu.exe and registers game_capture. The installed hook is OBS Studio's pair in %ProgramData%\obs-studio-hook (decision 4),
	// which the check looks for itself.
	{
		std::printf("game capture plugin (plan 22)\n");
		const std::string game_error = engine.gameCaptureError();
		std::printf("game capture: available %s, error \"%s\"\n", engine.gameCaptureAvailable() ? "yes" : "no",
			    game_error.c_str());
		Check(engine.gameCaptureAvailable() && game_error.empty(), "game capture is available (yavcu-game-capture.dll loaded)");
		Check(engine.hasSourceType("game_capture"), "OBS's game capture is registered (game_capture)");
		wchar_t program_data[MAX_PATH] = {};
		const DWORD length = GetEnvironmentVariableW(L"ProgramData", program_data, MAX_PATH);
		bool both = false;
		if (length > 0 && length < MAX_PATH) {
			const std::wstring folder = std::wstring(program_data) + L"\\obs-studio-hook\\";
			both = GetFileAttributesW((folder + L"graphics-hook32.dll").c_str()) != INVALID_FILE_ATTRIBUTES &&
			       GetFileAttributesW((folder + L"graphics-hook64.dll").c_str()) != INVALID_FILE_ATTRIBUTES;
		}
		std::printf("installed hook: both files %s; the engine says %s\n", both ? "present" : "not both present",
			    engine.installedHookPresent() ? "present" : "not present");
		Check(engine.installedHookPresent() == both,
		      "the installed hook is present exactly when both of OBS Studio's hook files exist");
	}

	// Plan 22: game capture of the check's own game (yavcu_game_target, a Direct3D 11 window cleared to RGB(255, 128, 0)), in
	// window mode: hooked, its frames and its sound, with OBS Studio's installed hook (when present) and then with the plugin's own
	// hook (the check-only switch), and the waiting text once it ends. The hook folder and the Vulkan layer keys are compared before
	// and after: neither the engine nor the plugin may write there.
	{
		std::printf("game capture (plan 22)\n");
		const std::string snapshot_before = GameCaptureSnapshot();
		std::printf("snapshot before:\n%s", snapshot_before.c_str());
		const bool target_exists = GetFileAttributesW(game_target_path.c_str()) != INVALID_FILE_ATTRIBUTES;
		std::printf("game target: %s (%s)\n", yavcu::Utf8(game_target_path).c_str(), target_exists ? "found" : "not found");
		Check(target_exists, "the check's game (yavcu_game_target.exe) is found");
		const bool installed = engine.installedHookPresent();
		auto wait_taking = [&](const std::function<bool()> &done, DWORD timeout_ms) {
			return WaitFor([&] {
				engine.updateWindowCapture();
				yavcu::FrameMessage m;
				while (tap.pop(&m)) {
				}
				return done();
			}, timeout_ms);
		};
		uint8_t centre[4] = {};
		auto game_colour = [&] {
			if (!engine.canvasPixelForCheck(160, 100, centre))
				return false;
			return std::abs((int)centre[0] - 0) <= 8 && std::abs((int)centre[1] - 128) <= 8 && std::abs((int)centre[2] - 255) <= 8;
		};
		const yavcu::WindowTarget game_window{"YAVCU game target", "YavcuGameTarget", "yavcu_game_target.exe"};
		yavcu::CaptureConfig game_config;
		game_config.kind = yavcu::CaptureKind::Game;
		game_config.game_mode = yavcu::GameMode::Window;
		game_config.window = game_window;
		game_config.cursor = false; // the pointer passing over the window would change its pictures
		game_config.window_sound = true;
		engine.setCapture(game_config);
		const std::string first_waiting = engine.gameWaitingText();
		std::printf("game capture set: hooked %s, waiting \"%s\", name \"%s\", sound \"%s\"\n", engine.gameHooked() ? "yes" : "no",
			    first_waiting.c_str(), engine.captureName().c_str(), engine.soundSourceIdForCheck().c_str());
		Check(engine.hasSource() && !engine.gameHooked() && first_waiting == "Waiting for YAVCU game target." &&
			      engine.soundSourceIdForCheck().empty(),
		      "a game capture before its game runs: not hooked, \"Waiting for YAVCU game target.\", no sound source yet");

		// One run of the game: started with no game capture set and its window shown within 5 s; then the game capture set on
		// it and hooked within 10 s of that with its colour in the newest frame, the hook named in the log; then ended, and
		// unhooked and waiting again within 5 s.
		auto run_game = [&](const char *which, bool expect_installed) {
			// No game capture while the game starts, so the 10 s are timed from setCapture with the game's window there.
			engine.setTestPattern(640, 360, 30, true);
			const long long log_from = LogSize(log_path);
			PROCESS_INFORMATION process = {};
			const bool started_game = target_exists && StartGameTarget(game_target_path, &process);
			const DWORD launched_at = GetTickCount();
			const bool window_shown = started_game && WaitFor([&] {
				HWND hwnd = FindWindowW(L"YavcuGameTarget", L"YAVCU game target");
				DWORD pid = 0;
				if (hwnd)
					GetWindowThreadProcessId(hwnd, &pid);
				return hwnd && pid == process.dwProcessId && IsWindowVisible(hwnd);
			}, 5000);
			std::printf("%s: started %s, window %s after %lu ms\n", which, started_game ? "yes" : "no",
				    window_shown ? "shown" : "not shown", (unsigned long)(GetTickCount() - launched_at));
			Check(window_shown, "the check's game is started and its window is shown within 5 s");
			engine.setCapture(game_config);
			const uint64_t handoffs_at_start = tap.handoffs();
			// OBS's game capture looks for the window every 2 s, waits 3 s for a new process to start up, and with the
			// anti-cheat hook retries 3 to 4 s later when the hook has not loaded at its first look.
			const DWORD started_at = GetTickCount();
			const bool hooked = window_shown && wait_taking([&] {
				return engine.gameHooked() && tap.handoffs() > handoffs_at_start && game_colour();
			}, 10000);
			std::printf("%s: %s after %lu ms from setCapture\n", which, hooked ? "hooked with the game's colour" : "not hooked",
				    (unsigned long)(GetTickCount() - started_at));
			uint32_t gw = 0, gh = 0;
			engine.sourceSize(&gw, &gh);
			const std::string name = engine.captureName();
			const std::string hooked_waiting = engine.gameWaitingText();
			std::printf("%s: started %s, hooked %s, size %ux%u, centre B=%d G=%d R=%d, name \"%s\", waiting \"%s\"\n", which,
				    started_game ? "yes" : "no", engine.gameHooked() ? "yes" : "no", gw, gh, centre[0], centre[1], centre[2],
				    name.c_str(), hooked_waiting.c_str());
			Check(hooked && name == "YAVCU game target" && hooked_waiting.empty(),
			      expect_installed ? "game capture with the installed hook: hooked within 10 s, the frames show the game's colour, "
						 "the capture is named after the game's window"
					       : "game capture with the plugin's own hook: hooked within 10 s, the frames show the game's colour, "
						 "the capture is named after the game's window");
			// Decision 5: the sound source is made at the poll after hooked, for the hooked window's program.
			const bool sound_made = wait_taking([&] { return !engine.soundSourceIdForCheck().empty(); }, 2000);
			const std::string sound_window = engine.soundSourceWindowForCheck();
			std::printf("%s: sound \"%s\" with window \"%s\"\n", which, engine.soundSourceIdForCheck().c_str(), sound_window.c_str());
			Check(sound_made && engine.soundSourceIdForCheck() == "wasapi_process_output_capture" &&
				      sound_window == yavcu::ObsWindowText(game_window),
			      "once hooked, the game's sound is an application audio source for the hooked window");
			const std::vector<std::string> hook_lines = HookLines(ReadLogFrom(log_path, log_from));
			std::string last_hook = hook_lines.empty() ? std::string() : hook_lines.back();
			std::string lowered = last_hook;
			std::replace(lowered.begin(), lowered.end(), '\\', '/');
			std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](char c) { return (char)std::tolower((unsigned char)c); });
			std::printf("%s: %zu hook lines in the log, the last \"%s\"\n", which, hook_lines.size(), last_hook.c_str());
			if (expect_installed) {
				Check(lowered.find("/obs-studio-hook/graphics-hook64.dll") != std::string::npos,
				      "the log names OBS Studio's installed hook (obs-studio-hook\\graphics-hook64.dll)");
			} else {
				Check(lowered.find("/core/win-capture/data/graphics-hook64.dll") != std::string::npos &&
					      lowered.find("obs-studio-hook") == std::string::npos,
				      "the log names the plugin's own hook (dist\\core\\win-capture\\data\\graphics-hook64.dll)");
			}
			EndGameTarget(&process);
			const bool waiting = wait_taking([&] {
				return !engine.gameHooked() && engine.gameWaitingText() == "Waiting for YAVCU game target.";
			}, 5000);
			std::printf("%s ended: hooked %s, waiting \"%s\", sound \"%s\"\n", which, engine.gameHooked() ? "yes" : "no",
				    engine.gameWaitingText().c_str(), engine.soundSourceIdForCheck().c_str());
			Check(waiting, "with the game ended, the capture is not hooked and says \"Waiting for YAVCU game target.\" within 5 s");
			Check(engine.soundSourceIdForCheck() == "wasapi_process_output_capture",
			      "the game's sound source is kept across unhooked (decision 5)");
		};
		// The first run takes OBS Studio's installed hook when it is present, else the plugin's own.
		if (!installed)
			std::printf("OBS Studio's hook is not installed on this PC: the first run takes the plugin's own hook too\n");
		run_game("first run", installed);
		engine.forceOwnHookForCheck(true);
		run_game("second run (own hook)", false);
		engine.forceOwnHookForCheck(false);
		engine.setTestPattern(640, 360, 30, true);
		const std::string snapshot_after = GameCaptureSnapshot();
		if (snapshot_after != snapshot_before)
			std::printf("snapshot after:\n%s", snapshot_after.c_str());
		Check(snapshot_after == snapshot_before,
		      "the hook folder (C:\\ProgramData\\obs-studio-hook) and the Vulkan layer keys are unchanged by game capture");
		Check(engine.gameWaitingText().empty() && !engine.gameHooked() && engine.captureName() == "YAVCU test pattern",
		      "back to the test pattern: no game state");
	}

	engine.clearCapture();
	Check(!engine.hasSource(), "no source after clearCapture");
	uint32_t generation_before_stop = 0;
	tap.withRing([&](const yavcu::RingInfo &ring) { generation_before_stop = ring.generation; });
	engine.stop();
	Check(!engine.running(), "engine stops");
	uint32_t generation_after_stop = 0;
	bool handles_null = true;
	tap.withRing([&](const yavcu::RingInfo &ring) {
		generation_after_stop = ring.generation;
		for (void *handle : ring.handles)
			handles_null = handles_null && handle == nullptr;
	});
	std::printf("ring generation: %u before stop, %u after\n", generation_before_stop, generation_after_stop);
	Check(generation_after_stop > generation_before_stop && handles_null,
	      "after stop the ring generation has risen again and every handle is null");

	// The engine writes the leak count to its log on stop. The sound steps must have left no failed
	// device change and no libobs monitor warning or error ("[audio monitoring: '<source>'] ...").
	std::string leak_line;
	std::vector<std::string> sound_errors;
	std::vector<std::string> device_busy;
	FILE *log = nullptr;
	if (fopen_s(&log, log_path.c_str(), "r") == 0 && log) {
		char text[4096];
		while (std::fgets(text, sizeof(text), log)) {
			if (std::strstr(text, "Number of memory leaks:"))
				leak_line = text;
			const bool monitor_problem = std::strstr(text, "[audio monitoring:") &&
						     (std::strstr(text, " warning: ") || std::strstr(text, " error: "));
			if (!monitor_problem && !std::strstr(text, "Could not set the sound output device"))
				continue;
			// 8889000A is AUDCLNT_E_DEVICE_IN_USE: another program holds the sound device in exclusive
			// mode. That is this PC's state, not a fault of the engine, so it is reported but not failed.
			if (std::strstr(text, "8889000A") || std::strstr(text, "8889000a"))
				device_busy.push_back(text);
			else
				sound_errors.push_back(text);
		}
		std::fclose(log);
	}
	for (const std::string &text : device_busy)
		std::printf("note (sound device in use by another program, not counted): %s", text.c_str());
	for (const std::string &text : sound_errors)
		std::printf("log: %s", text.c_str());
	Check(log != nullptr && sound_errors.empty(),
	      "the log has no failed sound device change and no audio monitor warning or error");
	while (!leak_line.empty() && (leak_line.back() == '\n' || leak_line.back() == '\r'))
		leak_line.pop_back();
	std::printf("log: %s\n", leak_line.empty() ? "(no leak count found)" : leak_line.c_str());
	Check(leak_line.size() > 3 && leak_line.compare(leak_line.size() - 3, 3, ": 0") == 0,
	      "the engine stops with no memory leak");

	CheckReshadeRuntime(temp);
	CheckEngineOnEachAdapter(temp);

	const int folders_after = CountSubdirectories();
	std::printf("folders in the program folder: %d before, %d after\n", folders_before, folders_after);
	Check(folders_before >= 0 && folders_before == folders_after, "the engine creates no folders in the program folder");
	if (!yavcu::CheckSoundLine().empty())
		std::printf("%s\n", yavcu::CheckSoundLine().c_str());
	const yavcu::ForegroundGuard::Result guard = foreground_guard.finish();
	std::printf("%s\n", guard.line.c_str());
	Check(guard.passed, yavcu::ForegroundGuard::kCheckText);

	std::printf(g_failures ? "RESULT: FAIL\n" : "RESULT: PASS\n");
	return g_failures ? 1 : 0;
}
