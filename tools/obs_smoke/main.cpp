// SPDX-License-Identifier: GPL-2.0-or-later
// obs_smoke: starts libobs from dist\bin\64bit, loads the core plugins and lists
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

int main()
{
	// libobs resolves ../../core and ../../data/libobs from the working directory.
	wchar_t exe[MAX_PATH];
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	dir.resize(dir.find_last_of(L'\\'));
	SetCurrentDirectoryW(dir.c_str());

	const bool started = obs_startup("en-US", nullptr, nullptr);
	Check(started, "obs_startup");
	if (!started)
		return 1;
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

	// Core plugins that import obs-frontend-api.dll (frontend-tools, aja-output-ui,
	// asio-output-ui, decklink-output-ui, decklink-captions, obs-vst3, win-asio) expect the
	// OBS Studio main window; frontend-tools crashes the process without it. The loader stops
	// at the first core plugin missing from disk, so they cannot simply be left out of dist.
	// win-capture is left out too: on load it copies its game-capture hook into the
	// machine-wide C:\ProgramData\obs-studio-hook that the owner's installed OBS shares.
	// A non-empty safe list makes libobs skip every core plugin that is not on it.
	static const char *const kModules[] = {
		"aja",           "coreaudio-encoder", "decklink",    "image-source", "nv-filters",
		"obs-ffmpeg",    "obs-filters",       "obs-nvenc",   "obs-outputs",  "obs-qsv11",
		"obs-text",      "obs-transitions",   "obs-vst",     "obs-webrtc",   "obs-x264",
		"rtmp-services", "text-freetype2",    "vlc-video",   "win-dshow",    "win-wasapi"};
	for (const char *name : kModules)
		obs_add_safe_module(name);

	Check(obs_load_core_modules(), "obs_load_core_modules");
	obs_post_load_modules();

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
	printf("memory leaks: %ld\n", bnum_allocs());
	printf(g_failures ? "RESULT: FAIL\n" : "RESULT: PASS\n");
	return g_failures ? 1 : 0;
}
