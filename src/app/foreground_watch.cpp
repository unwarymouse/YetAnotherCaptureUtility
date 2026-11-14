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

void CALLBACK OnForeground(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object_id, LONG, DWORD, DWORD)
{
	if (!hwnd || object_id != OBJID_WINDOW)
		return;
	wchar_t title[256] = {};
	GetWindowTextW(hwnd, title, 256);
	std::lock_guard<std::mutex> lock(g_mutex);
	g_activations.push_back("\"" + Utf8(title) + "\" after the line \"" + g_context + "\"");
}

} // namespace

ForegroundWatch::ForegroundWatch()
{
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_activations.clear();
		g_context.clear();
	}
	hook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &OnForeground,
				GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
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
