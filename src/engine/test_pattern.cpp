// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/test_pattern.h"
#include <atomic>
#include <thread>
#include <vector>
#include <obs.h>
#include <util/platform.h>

namespace yavcu {
namespace {

struct TestPattern {
	obs_source_t *source = nullptr;
	std::thread thread;
	std::atomic<bool> stop{false};
	uint32_t width = 640;
	uint32_t height = 360;
	uint32_t fps = 30;
};

void Run(TestPattern *tp)
{
	std::vector<uint8_t> pixels((size_t)tp->width * tp->height * 4);
	const uint64_t interval = 1'000'000'000ull / tp->fps;
	uint64_t next = os_gettime_ns();
	uint32_t n = 0;
	while (!tp->stop) {
		const uint32_t bar = (n * 8) % tp->width;
		for (uint32_t y = 0; y < tp->height; ++y) {
			uint8_t *row = pixels.data() + (size_t)y * tp->width * 4;
			for (uint32_t x = 0; x < tp->width; ++x) {
				const bool white = y >= tp->height / 2 && x >= bar && x < bar + 40;
				row[x * 4 + 0] = white ? 255 : 64;  // blue
				row[x * 4 + 1] = white ? 255 : 128; // green
				row[x * 4 + 2] = white ? 255 : 192; // red
				row[x * 4 + 3] = 255;
			}
		}
		obs_source_frame frame = {};
		frame.data[0] = pixels.data();
		frame.linesize[0] = tp->width * 4;
		frame.width = tp->width;
		frame.height = tp->height;
		frame.format = VIDEO_FORMAT_BGRA;
		frame.full_range = true;
		frame.timestamp = os_gettime_ns();
		obs_source_output_video(tp->source, &frame);
		++n;
		next += interval;
		os_sleepto_ns(next);
	}
}

const char *GetName(void *)
{
	return "YAVCU test pattern";
}

void GetDefaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "width", 640);
	obs_data_set_default_int(settings, "height", 360);
	obs_data_set_default_int(settings, "fps", 30);
}

void *Create(obs_data_t *settings, obs_source_t *source)
{
	TestPattern *tp = new TestPattern;
	tp->source = source;
	tp->width = (uint32_t)obs_data_get_int(settings, "width");
	tp->height = (uint32_t)obs_data_get_int(settings, "height");
	tp->fps = (uint32_t)obs_data_get_int(settings, "fps");
	if (!tp->width || !tp->height || !tp->fps) {
		tp->width = 640;
		tp->height = 360;
		tp->fps = 30;
	}
	tp->thread = std::thread(Run, tp);
	return tp;
}

void Destroy(void *data)
{
	TestPattern *tp = static_cast<TestPattern *>(data);
	tp->stop = true;
	if (tp->thread.joinable())
		tp->thread.join();
	delete tp;
}

} // namespace

void RegisterTestPattern()
{
	obs_source_info info = {};
	info.id = "yavcu_test_pattern";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_CAP_DISABLED;
	info.get_name = GetName;
	info.get_defaults = GetDefaults;
	info.create = Create;
	info.destroy = Destroy;
	obs_register_source(&info);
}

} // namespace yavcu
