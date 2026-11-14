// SPDX-License-Identifier: GPL-2.0-or-later
// obs_smoke: starts libobs from dist\bin\64bit, loads the plugins on its allow-list and lists
// the capture devices. Proves the development package and the runtime tree.
#include <windows.h>
#include <cstdio>
#include <string>

#include <obs.h>
#include <util/bmem.h>

static int g_failures = 0;

static void Check(bool ok, const char *what)
{
	printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		++g_failures;
}

static int Fail(const char *what)
{
	Check(false, what);
	printf("RESULT: FAIL\n");
	return 1;
}

static std::string ToUtf8(const std::wstring &text)
{
	const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0,
					     nullptr, nullptr);
	if (size <= 0)
		return std::string();
	std::string out(static_cast<size_t>(size), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size, nullptr,
			    nullptr);
	return out;
}

static bool MakeDirectory(const std::wstring &path)
{
	return CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

// %TEMP%\yavcu-obs-smoke\plugin_config, returned as UTF-8 with forward slashes and no trailing
// separator (libobs appends "/<module>/<file>"). Empty on failure.
static std::string PluginConfigFolder()
{
	wchar_t temp[MAX_PATH + 1];
	const DWORD length = GetTempPathW(MAX_PATH + 1, temp);
	if (length == 0 || length > MAX_PATH)
		return std::string();
	std::wstring path(temp, length);
	if (!path.empty() && (path.back() == L'\\' || path.back() == L'/'))
		path.pop_back();
	path += L"\\yavcu-obs-smoke";
	if (!MakeDirectory(path))
		return std::string();
	path += L"\\plugin_config";
	if (!MakeDirectory(path))
		return std::string();
	std::string utf8 = ToUtf8(path);
	for (char &c : utf8) {
		if (c == '\\')
			c = '/';
	}
	return utf8;
}

int main()
{
	// libobs resolves ../../core and ../../data/libobs from the working directory.
	wchar_t exe[MAX_PATH];
	const DWORD exeLength = GetModuleFileNameW(nullptr, exe, MAX_PATH);
	if (exeLength == 0 || exeLength >= MAX_PATH)
		return Fail("GetModuleFileNameW (cannot find the program's folder)");
	std::wstring dir(exe, exeLength);
	dir.resize(dir.find_last_of(L'\\'));
	if (!SetCurrentDirectoryW(dir.c_str())) {
		printf("SetCurrentDirectoryW failed with error %lu\n", GetLastError());
		return Fail("set the working directory to the program's folder");
	}

	// Plugins write their config folders under the module config path; with null it resolves
	// against the working directory (dist\bin\64bit). Keep them out of dist.
	const std::string configFolder = PluginConfigFolder();
	if (configFolder.empty())
		return Fail("create %TEMP%\\yavcu-obs-smoke\\plugin_config");
	printf("module config path: %s\n", configFolder.c_str());

	const bool started = obs_startup("en-US", configFolder.c_str(), nullptr);
	if (!started)
		return Fail("obs_startup");
	Check(true, "obs_startup");
	printf("libobs %s\n", obs_get_version_string());

	obs_audio_info2 ai = {};
	ai.samples_per_sec = 48000;
	ai.speakers = SPEAKERS_STEREO;
	Check(obs_reset_audio2(&ai), "obs_reset_audio2");

	obs_video_info ovi = {};
	ovi.graphics_module = "libobs-d3d11";
	ovi.fps_num = 120;
	ovi.fps_den = 1;
	ovi.base_width = 1920;
	ovi.base_height = 1080;
	ovi.output_width = 1920;
	ovi.output_height = 1080;
	ovi.output_format = VIDEO_FORMAT_BGRA;
	ovi.adapter = 0;
	ovi.gpu_conversion = true;
	ovi.colorspace = VIDEO_CS_SRGB;
	ovi.range = VIDEO_RANGE_FULL;
	ovi.scale_type = OBS_SCALE_BILINEAR;
	const int video = obs_reset_video(&ovi);
	printf("obs_reset_video returned %d\n", video);
	Check(video == OBS_VIDEO_SUCCESS, "obs_reset_video with libobs-d3d11 at 120 fps");

	// A non-empty safe list makes libobs skip every core plugin that is not on it. Only the
	// plugins this check needs: several core plugins expect the OBS Studio main window
	// (frontend-tools crashes without it), win-capture rewrites the machine-wide
	// C:\ProgramData\obs-studio-hook, and rtmp-services contacts obsproject.com at load.
	static const char *const kModules[] = {"win-dshow", "win-wasapi", "obs-filters"};
	for (const char *name : kModules)
		obs_add_safe_module(name);

	Check(obs_load_core_modules(), "obs_load_core_modules");
	obs_post_load_modules();

	// One registered id per allow-listed plugin, so a misspelt name cannot pass silently.
	// wasapi_input_capture: plugins/win-wasapi/win-wasapi.cpp (RegisterWASAPIInput).
	// gain_filter: plugins/obs-filters/gain-filter.c, registered in obs-filters.c.
	Check(obs_source_get_display_name("wasapi_input_capture") != nullptr,
	      "wasapi_input_capture is registered (win-wasapi loaded)");
	Check(obs_source_get_display_name("gain_filter") != nullptr, "gain_filter is registered (obs-filters loaded)");

	obs_properties_t *props = obs_get_source_properties("dshow_input");
	Check(props != nullptr, "dshow_input is registered (win-dshow loaded)");
	if (props) {
		obs_property_t *devices = obs_properties_get(props, "video_device_id");
		const size_t count = devices ? obs_property_list_item_count(devices) : 0;
		printf("capture devices: %zu\n", count);
		for (size_t i = 0; i < count; ++i)
			printf("  %s\n", obs_property_list_item_name(devices, i));
		obs_properties_destroy(props);
	}

	obs_shutdown();
	const long leaks = bnum_allocs();
	printf("memory leaks: %ld\n", leaks);
	Check(leaks == 0, "no memory leaks after obs_shutdown");
	printf(g_failures ? "RESULT: FAIL\n" : "RESULT: PASS\n");
	return g_failures ? 1 : 0;
}
