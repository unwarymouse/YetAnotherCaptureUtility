// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/record_audio.h"
#include "engine/frame_tap.h"
#include <algorithm>
#include <obs.h>
#include <util/platform.h>

namespace yavcu {
namespace {

constexpr const char *kRecordAudioId = "yavcu_record_audio";
// libobs's MAX_TS_VAR (obs-internal.h): a packet time within 2 s of os_gettime_ns() is taken as libobs's own clock.
constexpr uint64_t kDirectWindowNs = 2'000'000'000ull;
constexpr uint32_t kSampleRate = 48000;

const char *GetName(void *)
{
	return "YAVCU recording sound";
}

// The source keeps no state of its own; libobs wants a non-null pointer from create (null logs "Failed to create source").
int g_tag = 0;

void *Create(obs_data_t *, obs_source_t *)
{
	return &g_tag;
}

void Destroy(void *) {}

uint64_t Distance(uint64_t a, uint64_t b)
{
	return a > b ? a - b : b - a;
}

} // namespace

void RegisterRecordAudio()
{
	obs_source_info info = {};
	info.id = kRecordAudioId;
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED;
	info.get_name = GetName;
	info.create = Create;
	info.destroy = Destroy;
	obs_register_source(&info);
}

RecordAudio::RecordAudio(const FrameTap &tap) : tap_(tap) {}

RecordAudio::~RecordAudio()
{
	stop();
}

bool RecordAudio::start(obs_source *from, int offset_ms)
{
	stop();
	setOffsetMs(offset_ms);
	direct_ = 0;
	adjusted_ = 0;
	dropped_ = 0;
	dropped_frames_ = 0;
	waited_ = false;
	adjust_known_ = false;
	adjust_ns_ = 0;
	lead_known_ = false;
	lead_min_ns_ = 0;
	lead_max_ns_ = 0;
	own_ = obs_source_create_private(kRecordAudioId, "yavcu recording sound", nullptr);
	if (!own_) {
		blog(LOG_WARNING, "recording: the sound source could not be made; the recording's sound is silent");
		return false;
	}
	obs_source_set_audio_mixers(own_, 1); // the recording's track 1 (the audio encoder's mixer 0)
	obs_source_set_volume(own_, 1.0f);
	obs_source_set_monitoring_enabled(own_, false); // no monitoring (OBS_MONITORING_TYPE_NONE)
	obs_set_output_source(2, own_); // active, so libobs mixes it
	listen(from);
	return true;
}

void RecordAudio::moveTo(obs_source *from)
{
	if (!own_ || from == from_)
		return;
	unlisten();
	listen(from);
}

void RecordAudio::setOffsetMs(int ms)
{
	offset_ns_.store((int64_t)ms * 1'000'000, std::memory_order_relaxed);
}

void RecordAudio::stop()
{
	if (!own_)
		return;
	unlisten();
	obs_set_output_source(2, nullptr);
	obs_source_release(own_);
	own_ = nullptr;
	const uint64_t dropped = dropped_.load();
	if (dropped)
		blog(LOG_INFO, "recording: %llu sound packets (%llu frames) were dropped", (unsigned long long)dropped,
		     (unsigned long long)dropped_frames_.load());
}

RecordSoundCounts RecordAudio::counts() const
{
	RecordSoundCounts c;
	c.direct = direct_.load();
	c.adjusted = adjusted_.load();
	c.dropped = dropped_.load();
	c.dropped_frames = dropped_frames_.load();
	c.adjust_known = adjust_known_.load();
	c.adjust_ns = adjust_ns_.load();
	c.lead_known = lead_known_.load();
	c.lead_min_ns = lead_min_ns_.load();
	c.lead_max_ns = lead_max_ns_.load();
	return c;
}

void RecordAudio::listen(obs_source *from)
{
	if (!from || !(obs_source_get_output_flags(from) & OBS_SOURCE_AUDIO))
		return;
	from_ = obs_source_get_ref(from); // null when the source is going away
	if (from_)
		obs_source_add_audio_capture_callback(from_, OnAudio, this);
}

void RecordAudio::unlisten()
{
	if (!from_)
		return;
	// Takes libobs's audio_cb_mutex, so a callback that is running has returned when this does.
	obs_source_remove_audio_capture_callback(from_, OnAudio, this);
	obs_source_release(from_);
	from_ = nullptr;
}

// Runs on the sound source's thread under libobs's audio_cb_mutex (source_signal_audio_data in obs-source.c), so it must not add
// or remove audio capture callbacks. libobs passes the packet after the source's filters and before its volume and mute (`muted`
// is ignored: the volume slider and mute change only what is heard), with the source's own time, before libobs's timing_adjust
// and sync offset.
//
// The time is made as libobs makes it for the source's own sound (source_output_audio_data and obs_source_update_async_video in
// obs-source.c), so the recording's sound is where libobs would put the source's own sound beside its picture:
// - A time within 2 s of os_gettime_ns() is libobs's own clock (the test pattern, WASAPI's sound of window, display and game
//   capture): libobs takes it as it is (timing_adjust 0).
// - Any other time is a source clock (a card's DirectShow stream time, which starts near 0). libobs moves it by the source's
//   timing_adjust, which for a source of asynchronous video is the canvas time at which its newest frame was shown less that
//   frame's time; the frame tap reads the same difference (FrameTap::sourceTimingAdjust). Until the first frame there is none,
//   so such packets are dropped.
// Sent on with libobs's clock, the packet is taken as it is by the private source, whose own smoothing then joins the packets.
void RecordAudio::OnAudio(void *param, obs_source *, const audio_data *data, bool)
{
	RecordAudio *self = static_cast<RecordAudio *>(param);
	if (!self->own_ || !data || !data->frames)
		return;
	const int64_t offset = self->offset_ns_.load(std::memory_order_relaxed);
	int64_t time = (int64_t)data->timestamp;
	if (Distance(data->timestamp, os_gettime_ns()) < kDirectWindowNs) {
		self->direct_.fetch_add(1, std::memory_order_relaxed);
	} else {
		int64_t adjust = 0;
		if (!self->tap_.sourceTimingAdjust(&adjust)) {
			if (!self->waited_.exchange(true))
				blog(LOG_INFO, "recording: sound waits for the first video frame");
			self->dropped_.fetch_add(1, std::memory_order_relaxed);
			self->dropped_frames_.fetch_add(data->frames, std::memory_order_relaxed);
			return;
		}
		self->adjust_ns_.store(adjust, std::memory_order_relaxed);
		self->adjust_known_.store(true, std::memory_order_relaxed);
		self->adjusted_.fetch_add(1, std::memory_order_relaxed);
		time += adjust;
	}
	const int64_t lead = time - (int64_t)os_gettime_ns();
	if (!self->lead_known_.load(std::memory_order_relaxed)) {
		self->lead_min_ns_.store(lead, std::memory_order_relaxed);
		self->lead_max_ns_.store(lead, std::memory_order_relaxed);
		self->lead_known_.store(true, std::memory_order_relaxed);
	} else {
		self->lead_min_ns_.store(std::min(lead, self->lead_min_ns_.load(std::memory_order_relaxed)), std::memory_order_relaxed);
		self->lead_max_ns_.store(std::max(lead, self->lead_max_ns_.load(std::memory_order_relaxed)), std::memory_order_relaxed);
	}
	time += offset;
	if (time < 0) { // a negative offset before the clock's start
		self->dropped_.fetch_add(1, std::memory_order_relaxed);
		self->dropped_frames_.fetch_add(data->frames, std::memory_order_relaxed);
		return;
	}
	obs_source_audio out = {};
	out.data[0] = data->data[0];
	out.data[1] = data->data[1];
	out.frames = data->frames;
	out.speakers = SPEAKERS_STEREO; // the engine's mix (obs_reset_audio2 in Engine::start)
	out.format = AUDIO_FORMAT_FLOAT_PLANAR;
	out.samples_per_sec = kSampleRate;
	out.timestamp = (uint64_t)time;
	obs_source_output_audio(self->own_, &out);
}

} // namespace yavcu
