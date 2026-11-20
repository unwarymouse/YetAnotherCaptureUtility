// SPDX-License-Identifier: GPL-2.0-or-later
// A test plugin of plan 14's checks: its start-up fails, as a plugin's does that finds something it needs missing.
#include <obs-module.h>

OBS_DECLARE_MODULE()

bool obs_module_load(void)
{
	return false;
}
