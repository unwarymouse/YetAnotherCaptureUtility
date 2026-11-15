// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/foreground_watch.h"
#include <windows.h>
#include <mutex>

namespace {

std::mutex g_mutex; // setContext may be called from any thread that writes report lines
std::string g_context;
std::vector<std::string> g_activations;

std::string Utf8(const wchar_t *text)
{
	const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
	if (size <= 1)
		return std::string();
	std::string out((size_t)size - 1, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
	return out;
}

std::string g_previous = "unknown"; // the last foreground window that is not ours (title, process id)

// Who was in the foreground, and how long ago the user last touched the keyboard or mouse.
std::string Describe(HWND hwnd)
{
	wchar_t title[128] = {};
	GetWindowTextW(hwnd, title, 128);
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	return "\"" + Utf8(title) + "\" (process " + std::to_string(pid) + ")";
}

void CALLBACK OnForeground(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object_id, LONG, DWORD, DWORD)
{
	if (!hwnd || object_id != OBJID_WINDOW)
		return;
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	std::lock_guard<std::mutex> lock(g_mutex);
	if (pid != GetCurrentProcessId()) {
		g_previous = Describe(hwnd);
		return;
	}
	wchar_t title[256] = {};
	GetWindowTextW(hwnd, title, 256);
	LASTINPUTINFO input = {sizeof(input), 0};
	const bool have_input = GetLastInputInfo(&input) != FALSE;
	const DWORD idle_ms = have_input ? GetTickCount() - input.dwTime : 0;
	const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
	g_activations.push_back("\"" + Utf8(title) + "\" after the line \"" + g_context + "\" (took the focus from " +
				g_previous + "; last keyboard or mouse input " + std::to_string(idle_ms) + " ms before; " +
				((ex & WS_EX_NOACTIVATE) ? "no-activate style" : "ordinary style") + ")");
}

} // namespace

ForegroundWatch::ForegroundWatch()
{
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_activations.clear();
		g_context.clear();
		if (HWND fg = GetForegroundWindow()) {
			DWORD pid = 0;
			GetWindowThreadProcessId(fg, &pid);
			g_previous = pid == GetCurrentProcessId() ? "this program" : Describe(fg);
		}
	}
	hook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &OnForeground,
				0, 0, WINEVENT_OUTOFCONTEXT);
}

ForegroundWatch::~ForegroundWatch()
{
	if (hook_)
		UnhookWinEvent(static_cast<HWINEVENTHOOK>(hook_));
}

void ForegroundWatch::setContext(const std::string &text)
{
	std::lock_guard<std::mutex> lock(g_mutex);
	g_context = text;
}

std::vector<std::string> ForegroundWatch::activations() const
{
	std::lock_guard<std::mutex> lock(g_mutex);
	return g_activations;
}
