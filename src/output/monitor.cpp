// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/monitor.h"
#include <windows.h>
#include <dwmapi.h>

#pragma comment(lib, "dwmapi.lib")

namespace yavcu {

double MonitorRefreshHz(void *hwnd)
{
	HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(hwnd), MONITOR_DEFAULTTONEAREST);
	MONITORINFOEXW info = {};
	info.cbSize = sizeof(info);
	if (!monitor || !GetMonitorInfoW(monitor, &info))
		return 0.0;
	DEVMODEW mode = {};
	mode.dmSize = sizeof(mode);
	if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode))
		return 0.0;
	return mode.dmDisplayFrequency > 1 ? (double)mode.dmDisplayFrequency : 0.0;
}

double CompositionRefreshHz()
{
	DWM_TIMING_INFO info = {};
	info.cbSize = sizeof(info);
	LARGE_INTEGER frequency;
	if (FAILED(DwmGetCompositionTimingInfo(nullptr, &info)) || !info.qpcRefreshPeriod || !QueryPerformanceFrequency(&frequency))
		return 0.0;
	const double hz = (double)frequency.QuadPart / (double)info.qpcRefreshPeriod;
	return hz > 1.0 ? hz : 0.0;
}

} // namespace yavcu
