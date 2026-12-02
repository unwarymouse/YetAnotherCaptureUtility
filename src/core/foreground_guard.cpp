// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/foreground_guard.h"
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>

namespace yavcu {
namespace {

// The guard thread's state. Only the guard thread touches it while the watch runs; finish() reads it after the thread has ended.
struct GuardState {
	DWORD self = 0;
	ULONGLONG start_ms = 0;
	HWND last = nullptr;          // the last foreground window seen, so the hook and the poll report a change once
	bool hooked = false;
	std::string at_start;
	std::string previous = "unknown"; // the last foreground window that is not the check's
	std::vector<std::string> taken;
};
GuardState *g_state = nullptr; // one guard at a time

std::string Utf8(const wchar_t *text)
{
	const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
	if (size <= 1)
		return std::string();
	std::string out((size_t)size - 1, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
	return out;
}

// The file name of a process's program, or "?" when it cannot be read.
std::string ProgramOf(DWORD pid)
{
	std::string name = "?";
	if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
		wchar_t path[MAX_PATH] = {};
		DWORD size = MAX_PATH;
		if (QueryFullProcessImageNameW(process, 0, path, &size)) {
			const wchar_t *slash = wcsrchr(path, L'\\');
			name = Utf8(slash ? slash + 1 : path);
		}
		CloseHandle(process);
	}
	return name;
}

// The process that started pid, or 0.
DWORD ParentOf(DWORD pid)
{
	DWORD parent = 0;
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE)
		return 0;
	PROCESSENTRY32W entry = {};
	entry.dwSize = sizeof(entry);
	for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
		if (entry.th32ProcessID == pid) {
			parent = entry.th32ParentProcessID;
			break;
		}
	}
	CloseHandle(snapshot);
	return parent;
}

std::string Describe(HWND hwnd, DWORD pid)
{
	wchar_t title[256] = {};
	// InternalGetWindowText sends no message: GetWindowTextW on this program's own window would wait for the main thread,
	// which may be waiting for the guard thread in finish().
	InternalGetWindowText(hwnd, title, 256);
	return "\"" + Utf8(title) + "\" (" + ProgramOf(pid) + ", process " + std::to_string(pid) + ")";
}

// Whether a key or button is held now (GetAsyncKeyState: read only, nothing is changed).
const char *Held(int key)
{
	return (GetAsyncKeyState(key) & 0x8000) ? "held" : "up";
}

void Seen(HWND hwnd)
{
	GuardState *s = g_state;
	if (!s || !hwnd || hwnd == s->last)
		return;
	s->last = hwnd;
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	if (pid != s->self && ParentOf(pid) != s->self) {
		s->previous = Describe(hwnd, pid);
		return;
	}
	// What the owner was doing at that moment, so the cause can be told apart: Alt held (Alt+Tab), a mouse button held over
	// the window (a click), or neither (the program, or Windows on its behalf).
	LASTINPUTINFO input = {sizeof(input), 0};
	const DWORD idle_ms = GetLastInputInfo(&input) ? GetTickCount() - input.dwTime : 0;
	POINT cursor = {};
	GetCursorPos(&cursor);
	const HWND under = GetAncestor(WindowFromPoint(cursor), GA_ROOT);
	char when[400];
	std::snprintf(when, sizeof(when),
		      " %.1f s after the start, taking it from %s (last keyboard or mouse input %lu ms before; Alt %s, Tab %s, left "
		      "button %s, the mouse pointer over %s)",
		      (double)(GetTickCount64() - s->start_ms) / 1000.0, s->previous.c_str(), (unsigned long)idle_ms, Held(VK_MENU),
		      Held(VK_TAB), Held(VK_LBUTTON), under == hwnd ? "this window" : "another window");
	s->taken.push_back(Describe(hwnd, pid) + when);
}

void CALLBACK OnForeground(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object_id, LONG, DWORD, DWORD)
{
	if (object_id == OBJID_WINDOW)
		Seen(hwnd);
}

DWORD WINAPI GuardThread(void *stop)
{
	HWINEVENTHOOK hook =
		SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &OnForeground, 0, 0, WINEVENT_OUTOFCONTEXT);
	g_state->hooked = hook != nullptr;
	for (;;) {
		const DWORD wait = MsgWaitForMultipleObjects(1, reinterpret_cast<HANDLE *>(&stop), FALSE, 20, QS_ALLINPUT);
		MSG msg;
		while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
			DispatchMessageW(&msg);
		Seen(GetForegroundWindow()); // the poll: a change the hook has not delivered yet
		if (wait == WAIT_OBJECT_0)
			break;
	}
	if (hook)
		UnhookWinEvent(hook);
	return 0;
}

} // namespace

ForegroundGuard::ForegroundGuard()
{
	g_state = new GuardState;
	g_state->self = GetCurrentProcessId();
	g_state->start_ms = GetTickCount64();
	if (HWND fg = GetForegroundWindow()) {
		DWORD pid = 0;
		GetWindowThreadProcessId(fg, &pid);
		g_state->at_start = Describe(fg, pid);
		g_state->previous = g_state->at_start;
		g_state->last = fg; // a change from here on is what counts
	} else {
		g_state->at_start = "no window";
	}
	stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (stop_)
		thread_ = CreateThread(nullptr, 0, &GuardThread, stop_, 0, nullptr);
}

ForegroundGuard::~ForegroundGuard()
{
	finish();
}

ForegroundGuard::Result ForegroundGuard::finish()
{
	if (finished_)
		return result_;
	finished_ = true;
	if (thread_) {
		SetEvent(static_cast<HANDLE>(stop_));
		WaitForSingleObject(static_cast<HANDLE>(thread_), INFINITE);
		CloseHandle(static_cast<HANDLE>(thread_));
	}
	if (stop_)
		CloseHandle(static_cast<HANDLE>(stop_));
	std::string taken;
	for (const std::string &t : g_state->taken)
		taken += (taken.empty() ? "" : "; ") + t;
	result_.line = "foreground guard: the foreground window at the start " + g_state->at_start + "; watched " +
		       (thread_ ? (g_state->hooked ? "with the foreground event and a 20 ms poll" : "with a 20 ms poll only (no event hook)")
				: "not at all (the guard thread did not start)") +
		       "; windows of the check that became the foreground window: " + (taken.empty() ? "none" : taken);
	result_.passed = thread_ != nullptr && g_state->taken.empty();
	thread_ = nullptr;
	stop_ = nullptr;
	delete g_state;
	g_state = nullptr;
	return result_;
}

} // namespace yavcu
