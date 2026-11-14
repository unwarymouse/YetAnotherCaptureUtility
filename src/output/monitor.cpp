// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/monitor.h"
#include <windows.h>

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

} // namespace yavcu
