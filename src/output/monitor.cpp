// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/monitor.h"
#include <windows.h>
#include <dwmapi.h>
#include <vector>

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

double MonitorExactRefreshHz(void *hwnd)
{
	HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(hwnd), MONITOR_DEFAULTTONEAREST);
	MONITORINFOEXW info = {};
	info.cbSize = sizeof(info);
	if (!monitor || !GetMonitorInfoW(monitor, &info))
		return 0.0;
	std::vector<DISPLAYCONFIG_PATH_INFO> paths;
	std::vector<DISPLAYCONFIG_MODE_INFO> modes;
	LONG result = ERROR_INSUFFICIENT_BUFFER;
	for (int tries = 0; tries < 3 && result == ERROR_INSUFFICIENT_BUFFER; ++tries) {
		UINT32 path_count = 0, mode_count = 0;
		if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS)
			return 0.0;
		paths.resize(path_count);
		modes.resize(mode_count);
		result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr);
		paths.resize(path_count);
	}
	if (result != ERROR_SUCCESS)
		return 0.0;
	for (const DISPLAYCONFIG_PATH_INFO &path : paths) {
		DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
		source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
		source.header.size = sizeof(source);
		source.header.adapterId = path.sourceInfo.adapterId;
		source.header.id = path.sourceInfo.id;
		if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || wcscmp(source.viewGdiDeviceName, info.szDevice) != 0)
			continue;
		const DISPLAYCONFIG_RATIONAL rate = path.targetInfo.refreshRate;
		if (rate.Numerator && rate.Denominator) {
			const double hz = (double)rate.Numerator / (double)rate.Denominator;
			return hz > 1.0 ? hz : 0.0;
		}
	}
	return 0.0;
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
