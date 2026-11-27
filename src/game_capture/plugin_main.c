/* SPDX-License-Identifier: GPL-2.0-or-later */
/* yavcu-game-capture (plan 22): registers only OBS's game capture (game-capture.c, compiled in place, unchanged), after starting to
 * load the graphics offsets the hook needs, as OBS's plugin-main.c does. No window or display capture (plan 21 has its own), no
 * compatibility-list download, no hook copying or Vulkan layer registration (OBS's init_hook_files). */
#include <windows.h>
#include <obs-module.h>
#include <util/platform.h>

#include "compat-helpers.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("win-capture", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "YAVCU game capture (OBS's game capture)";
}

extern struct obs_source_info game_capture_info;
extern bool load_graphics_offsets(bool is32bit, bool use_hook_address_cache, const char *config_path);

static HANDLE init_hooks_thread = NULL;

/* OBS's init_hooks without its hook address cache (off in OBS too): the 64-bit offsets, then the 32-bit ones when those loaded.
 * Each runs get-graphics-offsets64.exe or get-graphics-offsets32.exe from the data folder and reads its output; nothing is
 * written. */
static DWORD WINAPI init_hooks(LPVOID param)
{
	char *config_path = param;
	if (load_graphics_offsets(false, false, config_path))
		load_graphics_offsets(true, false, config_path);
	bfree(config_path);
	return 0;
}

/* Called by game-capture.c's game_capture_create, so a source never starts before the offsets are known. */
void wait_for_hook_initialization(void)
{
	/* Whenever a thread is pending: a second start of the engine in one process loads the module again and waits for its own. */
	if (init_hooks_thread) {
		WaitForSingleObject(init_hooks_thread, INFINITE);
		CloseHandle(init_hooks_thread);
		init_hooks_thread = NULL;
	}
}

bool obs_module_load(void)
{
	/* The engine's module config folder (its plugin_config\yavcu-game-capture), not ProgramData; compat-helpers.c looks for a
	 * downloaded compatibility.json there first, which this module never downloads. */
	char *config_path = obs_module_config_path(NULL);
	if (config_path)
		os_mkdirs(config_path);
	init_hooks_thread = CreateThread(NULL, 0, init_hooks, config_path, 0, NULL);
	if (!init_hooks_thread)
		bfree(config_path);
	obs_register_source(&game_capture_info);
	return true;
}

void obs_module_unload(void)
{
	wait_for_hook_initialization();
	/* compat_json_free() is not called. libobs never unloads a module's library (obs-module.c's free_module keeps it), and
	 * compat-helpers.c's static compat_entries is only json_decref'd there, not cleared, so a later libobs start in the same
	 * process would read freed memory. Keeping the list costs at most one small allocation until the process exits. */
}
