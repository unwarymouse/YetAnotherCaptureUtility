// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/obs_log.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>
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
	const char *tag = level <= LOG_ERROR ? "error" : level <= LOG_WARNING ? "warning" : "info";
	SYSTEMTIME t;
	GetLocalTime(&t);
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (!g_log)
		return;
	fprintf(g_log, "%02d:%02d:%02d.%03d %s: %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, tag, line);
	fflush(g_log);
}

bool OpenLog(const std::string &path)
{
	wchar_t wide[1024];
	if (!MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide, 1024))
		return false;
	std::lock_guard<std::mutex> lock(g_log_mutex);
	if (g_log)
		fclose(g_log);
	g_log = _wfsopen(wide, L"w", _SH_DENYWR);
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
