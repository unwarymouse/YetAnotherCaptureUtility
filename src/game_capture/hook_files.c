/* SPDX-License-Identifier: GPL-2.0-or-later */
/* yavcu-game-capture (plan 22): the hook path for OBS's game-capture.c without OBS's game-capture-file-init.c, which copies hooks
 * into C:\ProgramData\obs-studio-hook, changes its permissions and registers a Vulkan layer. Here the installed OBS Studio's hook is
 * used when it exists there (read-only), else the module's own copy; nothing is written. get_hook_path is the only function of
 * game-capture-file-init.c that the compiled OBS files call (its init_hook_files was called by plugin-main.c alone). */
#include <windows.h>
#include <shlobj.h>
#include <obs-module.h>
#include <util/platform.h>

static volatile LONG force_own_hook = 0;

/* Checks only (plan 22 decision 3): ignore the installed hook. */
__declspec(dllexport) void yavcu_game_capture_force_own_hook(bool on)
{
	InterlockedExchange(&force_own_hook, on ? 1 : 0);
}

/* The installed hook of this bitness, C:\ProgramData\obs-studio-hook\graphics-hook32.dll or graphics-hook64.dll, into path; true
 * when that file exists. OBS's get_hook_path takes the same file once its start-up has copied it there. */
static bool installed_hook(bool b64, wchar_t *path, size_t count)
{
	PWSTR program_data = NULL;
	if (FAILED(SHGetKnownFolderPath(&FOLDERID_ProgramData, 0, NULL, &program_data))) {
		CoTaskMemFree(program_data); /* the caller frees it even on failure */
		return false;
	}
	_snwprintf_s(path, count, _TRUNCATE, L"%s\\obs-studio-hook\\graphics-hook%s.dll", program_data, b64 ? L"64" : L"32");
	CoTaskMemFree(program_data);
	return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

/* Called by game-capture.c's inject_hook for each hook attempt; the path is logged, as the log is where the checks and the owner see
 * which hook was used. */
char *get_hook_path(bool b64)
{
	wchar_t path[MAX_PATH];
	char *utf8 = NULL;
	if (!InterlockedCompareExchange(&force_own_hook, 0, 0) && installed_hook(b64, path, MAX_PATH))
		os_wcs_to_utf8_ptr(path, 0, &utf8);
	else
		utf8 = obs_module_file(b64 ? "graphics-hook64.dll" : "graphics-hook32.dll");
	blog(LOG_INFO, "[yavcu-game-capture] hook: %s", utf8 ? utf8 : "(none)");
	return utf8;
}
