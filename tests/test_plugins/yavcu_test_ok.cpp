// SPDX-License-Identifier: GPL-2.0-or-later
// A test plugin of the checks: it loads and registers two video filters that pass the picture through. yavcu_test_filter is
// plan 14's. yavcu_test_crash_filter (plan 15) ends the process in its create and in its update while its setting "crash" is
// true, as a filter that crashes while it is set up or changed would: TerminateProcess instead of a real crash or abort(), the
// same sudden end without Windows Error Reporting's window, which would block an unattended check.
#include <windows.h>
#include <obs-module.h>

OBS_DECLARE_MODULE()

namespace {

struct TestFilter {
	obs_source_t *source;
};

const char *TestFilterName(void *)
{
	return "YAVCU test filter";
}

const char *CrashFilterName(void *)
{
	return "YAVCU test crash filter";
}

void EndIfAsked(obs_data_t *settings)
{
	if (obs_data_get_bool(settings, "crash"))
		TerminateProcess(GetCurrentProcess(), 3);
}

void *TestFilterCreate(obs_data_t *, obs_source_t *source)
{
	return new TestFilter{source};
}

void *CrashFilterCreate(obs_data_t *settings, obs_source_t *source)
{
	EndIfAsked(settings);
	return new TestFilter{source};
}

// A video filter's update runs on libobs's graphics thread at its next tick.
void CrashFilterUpdate(void *, obs_data_t *settings)
{
	EndIfAsked(settings);
}

void CrashFilterDefaults(obs_data_t *settings)
{
	obs_data_set_default_bool(settings, "crash", false);
}

obs_properties_t *CrashFilterProperties(void *)
{
	obs_properties_t *props = obs_properties_create();
	obs_properties_add_bool(props, "crash", "End the program when set up or changed");
	return props;
}

void TestFilterDestroy(void *data)
{
	delete static_cast<TestFilter *>(data);
}

void TestFilterRender(void *data, gs_effect_t *)
{
	obs_source_skip_video_filter(static_cast<TestFilter *>(data)->source);
}

} // namespace

bool obs_module_load(void)
{
	obs_source_info info = {};
	info.id = "yavcu_test_filter";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_VIDEO;
	info.get_name = TestFilterName;
	info.create = TestFilterCreate;
	info.destroy = TestFilterDestroy;
	info.video_render = TestFilterRender;
	obs_register_source(&info);

	obs_source_info crash = {};
	crash.id = "yavcu_test_crash_filter";
	crash.type = OBS_SOURCE_TYPE_FILTER;
	crash.output_flags = OBS_SOURCE_VIDEO;
	crash.get_name = CrashFilterName;
	crash.create = CrashFilterCreate;
	crash.destroy = TestFilterDestroy;
	crash.update = CrashFilterUpdate;
	crash.get_defaults = CrashFilterDefaults;
	crash.get_properties = CrashFilterProperties;
	crash.video_render = TestFilterRender;
	obs_register_source(&crash);
	return true;
}
