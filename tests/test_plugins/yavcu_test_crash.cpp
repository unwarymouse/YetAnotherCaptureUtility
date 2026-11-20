// SPDX-License-Identifier: GPL-2.0-or-later
// A test plugin of plan 14's checks: it ends the process while it loads, as a crashing plugin would. TerminateProcess
// instead of a real crash or abort(): the same sudden end, without Windows Error Reporting's window, which would block an
// unattended check.
#include <windows.h>
#include <obs-module.h>

OBS_DECLARE_MODULE()

bool obs_module_load(void)
{
	TerminateProcess(GetCurrentProcess(), 3);
	return false;
}
