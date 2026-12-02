// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/obs_log.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <util/base.h>

namespace yavcu {

static std::mutex g_log_mutex;
static FILE *g_log = nullptr;

static void LogHandler(int level, const char *format, va_list args, void *)
{
	if (level > LOG_INFO)
		return;
	char line[4096];
	vsnprintf(line, sizeof(line), format, args);
	// OBS's properties panel (plan 15) asks the shipped obs-frontend-api.dll whether OBS's theme is dark for each help icon. There is
	// no OBS frontend behind it, so the DLL answers false, but logs "Tried to call obs_frontend_is_theme_dark with no callbacks!" as
	// an error on every call (once per property with a long description on every panel build). It is expected here and not an error,
	// so it stays out of the log. Only that line: the same line for another obs_frontend_ call comes from a third-party plugin that
	// needs OBS's main window (plan 14), and stays.
	if (strcmp(line, "Tried to call obs_frontend_is_theme_dark with no callbacks!") == 0)
		return;
	const char *tag = level <= LOG_ERROR ? "error" : level <= LOG_WARNING ? "warning" : "info";
	SYSTEMTIME t;
	GetLocalTime(&t);
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (!g_log)
		return;
	fprintf(g_log, "%02d:%02d:%02d.%03d %s: %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, tag, line);
	fflush(g_log);
}

// "<folder>\yavcu.log" -> "<folder>\yavcu.previous.log"
static std::wstring PreviousLogPath(const std::wstring &path)
{
	const size_t dot = path.find_last_of(L'.');
	const size_t slash = path.find_last_of(L"\\/");
	const bool has_extension = dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash);
	return (has_extension ? path.substr(0, dot) : path) + L".previous.log";
}

bool OpenLog(const std::string &path, bool append)
{
	wchar_t wide[1024];
	if (!MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide, 1024))
		return false;
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (g_log)
		fclose(g_log);
	g_log = nullptr;
	// Keep the last run's log (for example the evidence of a failed start), replacing an older one.
	// A missing log is the normal first start; any other failure only means the old log is overwritten.
	if (!append)
		MoveFileExW(wide, PreviousLogPath(wide).c_str(), MOVEFILE_REPLACE_EXISTING);
	g_log = _wfsopen(wide, append ? L"a" : L"w", _SH_DENYWR);
	base_set_log_handler(LogHandler, nullptr);
	return g_log != nullptr;
}

void CloseLog()
{
	base_set_log_handler(nullptr, nullptr);
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (g_log) {
		fclose(g_log);
		g_log = nullptr;
	}
}

} // namespace yavcu
