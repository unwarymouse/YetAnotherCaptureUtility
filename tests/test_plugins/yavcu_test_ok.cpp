// SPDX-License-Identifier: GPL-2.0-or-later
// A test plugin of plan 14's checks: it loads and registers one video filter that passes the picture through.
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

void *TestFilterCreate(obs_data_t *, obs_source_t *source)
{
	return new TestFilter{source};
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
	return true;
}
