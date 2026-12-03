// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/test_pattern.h"
#include <atomic>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#include <obs.h>
#include <util/platform.h>

namespace yavcu {
namespace {

constexpr uint32_t kAudioRate = 48000;

struct TestPattern {
	obs_source_t *source = nullptr;
	std::thread thread;
	std::atomic<bool> stop{false};
	uint32_t width = 640;
	uint32_t height = 360;
	uint32_t fps = 30;
	bool audio = false; // only on the audio type: also output silent audio
	uint32_t step = 8;                // pixels the bar moves per game frame
	std::vector<uint32_t> repeats{1}; // pictures per game frame, in turn
	uint32_t hitch_after = 0;         // pictures before the one hitch; 0: none
	uint32_t hitch_ms = 0;
	bool clock_from_start = false; // capture times from the pattern's start (as DirectShow's stream time), not os_gettime_ns()
	bool interlaced = false;       // plan 26: the odd lines show the bar half a step further on
	uint32_t clock_percent = 100;  // plan 26's final review: the pictures' capture times advance at this percentage of the real time
};

void Run(TestPattern *tp)
{
	std::vector<uint8_t> pixels((size_t)tp->width * tp->height * 4);
	// Silence: interleaved stereo float, enough for the longest audio chunk of one video frame.
	std::vector<float> silence(((size_t)kAudioRate / tp->fps + 1) * 2, 0.0f);
	const uint64_t interval = 1'000'000'000ull / tp->fps;
	const uint64_t start = os_gettime_ns();
	// What the capture times count from: the pattern's start less 1 ms (its first picture at 1 ms), or the system clock's 0.
	const uint64_t clock_base = tp->clock_from_start ? start - 1'000'000ull : 0;
	uint64_t next = start;
	uint64_t samples_sent = 0;
	uint32_t n = 0;     // pictures output
	uint32_t game = 0;  // the game frame being output
	uint32_t shown = 0; // pictures of it output so far
	bool hitched = false;
	while (!tp->stop) {
		const uint32_t bar = (uint32_t)(((uint64_t)game * tp->step) % tp->width);
		// Plan 26: an interlaced picture shows its second field (the odd lines) half a step later in the bar's motion.
		const uint32_t odd_bar = tp->interlaced ? (uint32_t)((bar + tp->step / 2) % tp->width) : bar;
		for (uint32_t y = 0; y < tp->height; ++y) {
			uint8_t *row = pixels.data() + (size_t)y * tp->width * 4;
			const uint32_t line_bar = (y & 1u) ? odd_bar : bar;
			for (uint32_t x = 0; x < tp->width; ++x) {
				const bool white = y >= tp->height / 2 && x >= line_bar && x < line_bar + 40;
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
		// The capture time; with clock_percent below 100 it falls behind the real time from the start on (a slow device clock).
		const uint64_t now = os_gettime_ns();
		frame.timestamp = tp->clock_percent == 100 ? now - clock_base
							   : start - clock_base + (now - start) * tp->clock_percent / 100;
		obs_source_output_video(tp->source, &frame);
		if (tp->audio) {
			// The samples that belong to this video frame, so audio keeps step with video at any rate.
			const uint64_t samples_due = (uint64_t)(n + 1) * kAudioRate / tp->fps;
			obs_source_audio audio = {};
			audio.data[0] = reinterpret_cast<const uint8_t *>(silence.data());
			audio.frames = (uint32_t)(samples_due - samples_sent);
			audio.speakers = SPEAKERS_STEREO;
			audio.format = AUDIO_FORMAT_FLOAT; // interleaved
			audio.samples_per_sec = kAudioRate;
			audio.timestamp = start - clock_base + samples_sent * 1'000'000'000ull / kAudioRate;
			obs_source_output_audio(tp->source, &audio);
			samples_sent = samples_due;
		}
		++n;
		if (++shown >= tp->repeats[game % tp->repeats.size()]) {
			++game;
			shown = 0;
		}
		next += interval;
		if (!hitched && tp->hitch_after && n == tp->hitch_after) {
			// The one hitch: nothing for hitch_ms, then the next game frame.
			hitched = true;
			next += (uint64_t)tp->hitch_ms * 1'000'000ull;
			if (shown) {
				++game;
				shown = 0;
			}
		}
		os_sleepto_ns(next);
	}
}

const char *GetName(void *)
{
	return "YAVCU test pattern";
}

const char *GetAudioName(void *)
{
	return "YAVCU test pattern with silent audio";
}

void GetDefaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "width", 640);
	obs_data_set_default_int(settings, "height", 360);
	obs_data_set_default_int(settings, "fps", 30);
	obs_data_set_default_bool(settings, "audio", false);
	obs_data_set_default_int(settings, "step", 8);
	obs_data_set_default_bool(settings, "interlaced", false);
	obs_data_set_default_string(settings, "repeats", "1");
	obs_data_set_default_int(settings, "hitch_after", 0);
	obs_data_set_default_int(settings, "hitch_ms", 0);
	obs_data_set_default_bool(settings, "clock_from_start", false);
	obs_data_set_default_int(settings, "clock_percent", 100);
}

TestPattern *CreatePattern(obs_data_t *settings, obs_source_t *source, bool audio_type)
{
	TestPattern *tp = new TestPattern;
	tp->source = source;
	tp->width = (uint32_t)obs_data_get_int(settings, "width");
	tp->height = (uint32_t)obs_data_get_int(settings, "height");
	tp->fps = (uint32_t)obs_data_get_int(settings, "fps");
	// Only the audio type declares OBS_SOURCE_AUDIO; libobs ignores audio from a type without it.
	tp->audio = audio_type && obs_data_get_bool(settings, "audio");
	if (!tp->width || !tp->height || !tp->fps) {
		tp->width = 640;
		tp->height = 360;
		tp->fps = 30;
	}
	tp->step = (uint32_t)obs_data_get_int(settings, "step");
	if (!tp->step)
		tp->step = 8;
	tp->repeats.clear();
	const char *repeats = obs_data_get_string(settings, "repeats");
	const std::string text = repeats ? repeats : "";
	std::size_t start = 0;
	for (;;) {
		const std::size_t comma = text.find(',', start);
		const std::string part = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
		const unsigned long value = std::strtoul(part.c_str(), nullptr, 10);
		if (value >= 1 && value <= 1000)
			tp->repeats.push_back((uint32_t)value);
		if (comma == std::string::npos)
			break;
		start = comma + 1;
	}
	if (tp->repeats.empty())
		tp->repeats.push_back(1);
	tp->hitch_after = (uint32_t)obs_data_get_int(settings, "hitch_after");
	tp->hitch_ms = (uint32_t)obs_data_get_int(settings, "hitch_ms");
	tp->clock_from_start = obs_data_get_bool(settings, "clock_from_start");
	tp->interlaced = obs_data_get_bool(settings, "interlaced");
	const long long clock_percent = obs_data_get_int(settings, "clock_percent");
	tp->clock_percent = clock_percent >= 1 && clock_percent <= 100 ? (uint32_t)clock_percent : 100;
	tp->thread = std::thread(Run, tp);
	return tp;
}

void *Create(obs_data_t *settings, obs_source_t *source)
{
	return CreatePattern(settings, source, false);
}

void *CreateWithAudio(obs_data_t *settings, obs_source_t *source)
{
	return CreatePattern(settings, source, true);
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
	info.id = kTestPatternId;
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_CAP_DISABLED;
	info.get_name = GetName;
	info.get_defaults = GetDefaults;
	info.create = Create;
	info.destroy = Destroy;
	obs_register_source(&info);

	// libobs reads output_flags from the registered type (obs_source_get_output_flags returns
	// source->info.output_flags), so audio cannot depend on a setting: a second type carries it.
	obs_source_info audio_info = info;
	audio_info.id = kTestPatternAudioId;
	audio_info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_AUDIO | OBS_SOURCE_DO_NOT_DUPLICATE |
				  OBS_SOURCE_CAP_DISABLED;
	audio_info.get_name = GetAudioName;
	audio_info.create = CreateWithAudio;
	obs_register_source(&audio_info);
}

} // namespace yavcu
