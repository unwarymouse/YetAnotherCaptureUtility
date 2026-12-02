// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/window_list.h"
#include <dwmapi.h>
#include <algorithm>

namespace yavcu {
namespace {

std::string Utf8(const wchar_t *text, int length)
{
	if (length <= 0)
		return std::string();
	const int size = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
	std::string out(size > 0 ? (size_t)size : 0, '\0');
	if (size > 0)
		WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), size, nullptr, nullptr);
	return out;
}

// The file name of the program of process `pid`; empty when the process cannot be opened (an elevated program, for one).
std::string ExeName(DWORD pid)
{
	HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (!process)
		return std::string();
	wchar_t path[MAX_PATH * 2] = {};
	DWORD size = (DWORD)(sizeof(path) / sizeof(path[0]));
	const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
	CloseHandle(process);
	if (!ok)
		return std::string();
	const wchar_t *name = path;
	for (const wchar_t *p = path; *p; ++p)
		if (*p == L'\\' || *p == L'/')
			name = p + 1;
	return Utf8(name, (int)wcslen(name));
}

struct WindowSearch {
	bool include_own = false;
	std::string own_class; // with include_own: only own windows of this class when set
	DWORD self = 0;
	std::vector<WindowInfo> found;
};

BOOL CALLBACK AddWindow(HWND hwnd, LPARAM param)
{
	WindowSearch *search = reinterpret_cast<WindowSearch *>(param);
	if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER))
		return TRUE;
	if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
		return TRUE;
	DWORD cloaked = 0;
	if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
		return TRUE;
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	if (!search->include_own && pid == search->self)
		return TRUE;
	const int title_length = GetWindowTextLengthW(hwnd);
	if (title_length <= 0)
		return TRUE;
	std::wstring title((size_t)title_length + 1, L'\0');
	const int got = GetWindowTextW(hwnd, title.data(), title_length + 1);
	if (got <= 0)
		return TRUE;
	wchar_t window_class[256] = {};
	const int class_length = GetClassNameW(hwnd, window_class, (int)(sizeof(window_class) / sizeof(window_class[0])));
	if (pid == search->self && !search->own_class.empty() && Utf8(window_class, class_length) != search->own_class)
		return TRUE;
	WindowInfo info;
	info.target.title = Utf8(title.c_str(), got);
	info.target.window_class = Utf8(window_class, class_length);
	info.target.exe = ExeName(pid);
	info.handle = (uint64_t)(uintptr_t)hwnd;
	search->found.push_back(std::move(info));
	return TRUE;
}

struct Monitor {
	HMONITOR handle = nullptr;
	RECT rect = {};
	bool primary = false;
};

BOOL CALLBACK AddMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM param)
{
	MONITORINFO info = {};
	info.cbSize = sizeof(info);
	if (GetMonitorInfoW(monitor, &info))
		reinterpret_cast<std::vector<Monitor> *>(param)->push_back(
			{monitor, info.rcMonitor, (info.dwFlags & MONITORINFOF_PRIMARY) != 0});
	return TRUE;
}

// The displays in the program's order (decision 5): the primary one first, the others as Windows enumerates them.
std::vector<Monitor> Monitors()
{
	std::vector<Monitor> monitors;
	EnumDisplayMonitors(nullptr, nullptr, AddMonitor, reinterpret_cast<LPARAM>(&monitors));
	std::stable_partition(monitors.begin(), monitors.end(), [](const Monitor &m) { return m.primary; });
	return monitors;
}

} // namespace

std::string WindowTitle(HWND window)
{
	// InternalGetWindowText sends no message (GetWindowTextW and GetWindowTextLengthW send one to a window of this program and
	// wait for its thread): the graphics thread calls this, and the window's thread may be waiting for the graphics thread.
	std::wstring title(256, L'\0');
	for (;;) {
		const int got = InternalGetWindowText(window, title.data(), (int)title.size());
		if (got <= 0)
			return std::string();
		if ((size_t)got + 1 < title.size() || title.size() >= 32768)
			return Utf8(title.c_str(), got);
		title.assign(title.size() * 2, L'\0'); // filled to the end: perhaps cut, so again with more room
	}
}

std::vector<WindowInfo> ListWindows(bool include_own, const std::string &own_class)
{
	WindowSearch search;
	search.include_own = include_own;
	search.own_class = own_class;
	search.self = GetCurrentProcessId();
	EnumWindows(AddWindow, reinterpret_cast<LPARAM>(&search));
	return search.found;
}

std::vector<std::string> ListDisplays()
{
	std::vector<std::string> rows;
	const std::vector<Monitor> monitors = Monitors();
	for (size_t i = 0; i < monitors.size(); ++i) {
		const RECT &r = monitors[i].rect;
		rows.push_back("Display " + std::to_string(i + 1) + " (" + std::to_string(r.right - r.left) + "x" +
			       std::to_string(r.bottom - r.top) + ")");
	}
	return rows;
}

HMONITOR DisplayMonitor(int index)
{
	const std::vector<Monitor> monitors = Monitors();
	if (index < 1 || (size_t)index > monitors.size())
		return nullptr;
	return monitors[(size_t)index - 1].handle;
}

} // namespace yavcu
