// SPDX-License-Identifier: GPL-2.0-or-later
// The recording's sound (plan 27, decision 6): a private audio-only source in output channel 2 (mixer 1, the recording's track)
// that repeats the sound of the engine's sound source at full level, timed as libobs times that source's own sound, moved by
// the owner's Audio Sync Offset only (not frame generation's automatic part).
#pragma once
#include <atomic>
#include <cstdint>
#include "engine/engine.h" // RecordSoundCounts

struct obs_source;
struct audio_data;

namespace yavcu {

class FrameTap;

// Registers the source type yavcu_record_audio (OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED, so the filter windows and OBS's
// lists leave it out). Call after obs_startup.
void RegisterRecordAudio();

class RecordAudio {
public:
	// `tap` gives the video timing of the capture's source (FrameTap::sourceTimingAdjust); it outlives this object.
	explicit RecordAudio(const FrameTap &tap);
	~RecordAudio();
	RecordAudio(const RecordAudio &) = delete;
	RecordAudio &operator=(const RecordAudio &) = delete;

	// Makes the private source, puts it in output channel 2, and repeats `from`'s sound into it when `from` has sound. Owner
	// thread. False when the source could not be made (the recording then has no sound track content, only silence).
	bool start(obs_source *from, int offset_ms);
	// The sound now comes from `from` (null: from nothing). Holds a reference on the source it listens to, so a caller may release
	// the old source before it calls this. Owner thread; nothing while not started.
	void moveTo(obs_source *from);
	void setOffsetMs(int ms); // any thread
	// Takes the callback off, empties output channel 2 and releases the private source; logs the drops. Owner thread.
	void stop();
	bool running() const { return own_ != nullptr; }
	RecordSoundCounts counts() const; // any thread; kept after stop until the next start

private:
	static void OnAudio(void *param, obs_source *source, const audio_data *data, bool muted);
	void listen(obs_source *from);
	void unlisten();

	const FrameTap &tap_;
	obs_source *own_ = nullptr;  // the private source
	obs_source *from_ = nullptr; // the source listened to (a reference held), or null
	std::atomic<int64_t> offset_ns_{0};
	std::atomic<uint64_t> direct_{0};
	std::atomic<uint64_t> adjusted_{0};
	std::atomic<uint64_t> dropped_{0};
	std::atomic<uint64_t> dropped_frames_{0};
	std::atomic<bool> waited_{false}; // the "waits for the first video frame" line was logged
	std::atomic<bool> adjust_known_{false};
	std::atomic<int64_t> adjust_ns_{0};
	// RecordSoundCounts's lead; written only by OnAudio (one sound thread at a time).
	std::atomic<bool> lead_known_{false};
	std::atomic<int64_t> lead_min_ns_{0};
	std::atomic<int64_t> lead_max_ns_{0};
};

} // namespace yavcu
