// SPDX-License-Identifier: GPL-2.0-or-later
// The set-up of the encoders and the output follows OBS Studio 33.0.1's frontend/utility/SimpleOutput.cpp (GPL-2.0-or-later):
// LoadRecordingPreset_Lossless, SetupOutputs and ConfigureRecording.
#include "engine/recorder.h"
#include <chrono>
#include <thread>
#include <obs.h>
#include <util/dstr.h>
#include <util/platform.h>

namespace yavcu {
namespace {

constexpr auto kStopWait = std::chrono::seconds(10);

void LogNotFinished()
{
	blog(LOG_WARNING, "the recording did not finish within 10 s");
}

// OBS's icq_available: QSV's H.264 encoder lists ICQ among its rate controls.
bool QsvIcqAvailable()
{
	obs_properties_t *props = obs_get_encoder_properties("obs_qsv11_v2");
	if (!props)
		return false;
	bool found = false;
	obs_property_t *p = obs_properties_get(props, "rate_control");
	const size_t count = p ? obs_property_list_item_count(p) : 0;
	for (size_t i = 0; i < count && !found; ++i) {
		const char *value = obs_property_list_item_string(p, i);
		found = value && astrcmpi(value, "ICQ") == 0;
	}
	obs_properties_destroy(props);
	return found;
}

obs_data_t *SimpleSettings(const RecordJob &job, uint32_t width, uint32_t height)
{
	obs_data_t *settings = obs_data_create();
	const bool qsv_icq = job.encoder == RecordEncoder::Qsv && QsvIcqAvailable();
	for (const EncoderValue &v : SimpleEncoderValues(job.encoder, RecordCrf(job.encoder, job.quality, width, height), qsv_icq)) {
		switch (v.kind) {
		case EncoderValue::Kind::Text:
			obs_data_set_string(settings, v.key.c_str(), v.text.c_str());
			break;
		case EncoderValue::Kind::Number:
			obs_data_set_int(settings, v.key.c_str(), v.number);
			break;
		case EncoderValue::Kind::Flag:
			obs_data_set_bool(settings, v.key.c_str(), v.flag);
			break;
		}
	}
	return settings;
}

obs_data_t *AdvancedSettings(const RecordJob &job)
{
	obs_data_t *settings = job.advanced_json.empty() ? nullptr : obs_data_create_from_json(job.advanced_json.c_str());
	if (!settings) {
		blog(LOG_WARNING, "the Advanced settings of %s do not parse; the encoder's defaults are used",
		     RecordEncoderIniValue(job.encoder));
		settings = obs_data_create();
	}
	return settings;
}

std::string EncoderError(const char *text)
{
	return std::string("the encoder ") + text + " could not be made";
}

} // namespace

Recorder::~Recorder()
{
	release();
}

std::string Recorder::start(const RecordJob &job, uint32_t divisor, uint32_t width, uint32_t height)
{
	release();
	{
		std::lock_guard<std::mutex> lock(mutex_);
		// The engine takes a failure before a recording ends (stopRecordingFor, takeRecordingEnd), so none is left here.
		if (failed_ && !taken_)
			blog(LOG_WARNING, "recording: a failure that was not taken is dropped: %s", reason_.c_str());
		stopped_ = false;
		failed_ = false;
		taken_ = false;
		reason_.clear();
	}
	const bool lossless = job.quality == RecordQuality::Lossless;
	const char *output_id = RecordOutputId(job.format, job.quality);
	auto fail = [&](const std::string &reason) {
		release();
		blog(LOG_WARNING, "recording: %s could not start: %s", job.path.c_str(), reason.c_str());
		return reason;
	};
	// libobs makes a placeholder for a type that is not registered instead of returning null, so the types are asked for first.
	if (!obs_get_output_flags(output_id))
		return fail("the recording output could not be made");

	if (lossless) {
		// LoadRecordingPreset_Lossless: an FFmpeg output of the canvas's raw frames and the mix, AVI with UT Video and PCM.
		obs_data_t *settings = obs_data_create();
		obs_data_set_string(settings, "url", job.path.c_str());
		obs_data_set_string(settings, "format_name", "avi");
		obs_data_set_string(settings, "video_encoder", "utvideo");
		obs_data_set_string(settings, "audio_encoder", "pcm_s16le");
		output_ = obs_output_create(output_id, "yavcu recording", settings, nullptr);
		obs_data_release(settings);
		if (!output_)
			return fail("the recording output could not be made");
		obs_output_set_media(output_, obs_get_video(), obs_get_audio());
		obs_output_set_mixers(output_, 1); // track 1
	} else {
		const char *video_id = RecordEncoderId(job.encoder);
		if (!obs_get_encoder_codec(video_id))
			return fail(EncoderError(RecordEncoderText(job.encoder)));
		obs_data_t *settings = job.quality == RecordQuality::Advanced ? AdvancedSettings(job) : SimpleSettings(job, width, height);
		if (RecordNeedsNoBFrames(job.encoder, divisor)) {
			obs_data_set_int(settings, "bf", 0); // texture-amf.cpp's B-frames setting; over Simple's and Advanced's value
			blog(LOG_INFO, "recording: AMD H.264 B-frames off (frame rate divisor %u; OBS 33's AMD encoder misplaces their decode "
				       "times)",
			     divisor);
		}
		video_ = obs_video_encoder_create(video_id, "yavcu recording video", settings, nullptr);
		obs_data_release(settings);
		if (!video_)
			return fail(EncoderError(RecordEncoderText(job.encoder)));
		// Before the encoder is initialized: libobs refuses the divisor afterwards.
		obs_encoder_set_frame_rate_divisor(video_, divisor);
		obs_encoder_set_video(video_, obs_get_video());

		if (!obs_get_encoder_codec(kRecordAudioEncoderId))
			return fail(EncoderError(kRecordAudioEncoderId));
		obs_data_t *audio_settings = obs_data_create();
		obs_data_set_int(audio_settings, "bitrate", kRecordAudioBitrate);
		audio_ = obs_audio_encoder_create(kRecordAudioEncoderId, "yavcu recording audio", audio_settings, 0, nullptr);
		obs_data_release(audio_settings);
		if (!audio_)
			return fail(EncoderError(kRecordAudioEncoderId));
		obs_encoder_set_audio(audio_, obs_get_audio());

		obs_data_t *output_settings = obs_data_create();
		obs_data_set_string(output_settings, "path", job.path.c_str());
		if (std::string(output_id) == "ffmpeg_muxer")
			obs_data_set_string(output_settings, "muxer_settings", "");
		output_ = obs_output_create(output_id, "yavcu recording", output_settings, nullptr);
		obs_data_release(output_settings);
		if (!output_)
			return fail("the recording output could not be made");
		obs_output_set_video_encoder(output_, video_);
		obs_output_set_audio_encoder(output_, audio_, 0);
	}

	signal_handler_connect(obs_output_get_signal_handler(output_), "stop", OnStop, this);
	connected_ = true;
	if (!obs_output_start(output_)) {
		const char *error = obs_output_get_last_error(output_);
		return fail(error && *error ? error : "the recording could not start");
	}
	start_ns_ = os_gettime_ns();
	return std::string();
}

bool Recorder::stop()
{
	if (!output_)
		return true;
	const auto deadline = std::chrono::steady_clock::now() + kStopWait; // the whole stop, release included
	bool stopped = isStopped();
	if (!stopped) {
		// FFmpeg's output (Lossless) opens its file on a thread of its own: it is active only once that is done, and libobs's
		// obs_output_stop does nothing before. So wait for it to be active, or stopped by an error.
		while (!stopped && !obs_output_active(output_) && std::chrono::steady_clock::now() < deadline) {
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			stopped = isStopped();
		}
		if (!stopped && obs_output_active(output_))
			obs_output_stop(output_);
		stopped = waitStopped(deadline);
	}
	const bool released = releaseBy(deadline); // a force-stop's wait, when it was needed, ends at the same deadline
	if (stopped && released)
		return !failedNow();
	LogNotFinished();
	// libobs's release has waited for the stop itself (obs_output_destroy has no deadline), and OnStop stayed connected for it: a
	// failure it sent late (the disk is full, the encoder failed) is kept. A stop that never came leaves an unfinished file, a
	// failure too; a late stop without an error finished the file.
	std::lock_guard<std::mutex> lock(mutex_);
	if (!stopped_ && !failed_) {
		failed_ = true;
		reason_ = "the recording did not finish within 10 s";
	}
	return !failed_;
}

bool Recorder::failedNow()
{
	std::lock_guard<std::mutex> lock(mutex_);
	return failed_;
}

bool Recorder::failed(std::string *reason)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (!failed_ || taken_)
		return false;
	taken_ = true;
	if (reason)
		*reason = reason_;
	return true;
}

void Recorder::release()
{
	if (!releaseBy(std::chrono::steady_clock::now() + kStopWait))
		LogNotFinished();
}

bool Recorder::releaseBy(std::chrono::steady_clock::time_point deadline)
{
	// Only an output that has not stopped is forced to stop. obs_output_active cannot tell: libobs sends the stop signal right
	// after it starts its end_data_capture_thread (obs_output_end_data_capture_internal in obs-output.c), and that thread clears
	// `active` and signals stopping_event only later. A force-stop that lands after the thread has signalled stopping_event
	// resets that event and nothing signals it again, so obs_output_destroy would wait for it for ever. An output that has truly
	// not stopped is also stopped by obs_output_destroy itself.
	bool in_time = true;
	if (output_ && !isStopped() && obs_output_active(output_)) {
		obs_output_force_stop(output_);
		in_time = waitStopped(deadline);
	}
	if (connected_) {
		// Waits for a handler that is running, so OnStop never sees this object's output afterwards. An output whose stop has not
		// arrived keeps OnStop: obs_output_destroy (in the release below) forces the stop and waits for it without a deadline, and
		// the stop signal it sends on the way still reaches OnStop with its code. The handler goes with the output, so no signal
		// reaches OnStop after the release.
		if (isStopped())
			signal_handler_disconnect(obs_output_get_signal_handler(output_), "stop", OnStop, this);
		connected_ = false;
	}
	if (output_) {
		obs_output_release(output_);
		output_ = nullptr;
	}
	if (video_) {
		obs_encoder_release(video_);
		video_ = nullptr;
	}
	if (audio_) {
		obs_encoder_release(audio_);
		audio_ = nullptr;
	}
	return in_time;
}

bool Recorder::isStopped()
{
	std::lock_guard<std::mutex> lock(mutex_);
	return stopped_;
}

bool Recorder::waitStopped(std::chrono::steady_clock::time_point deadline)
{
	std::unique_lock<std::mutex> lock(mutex_);
	return stopped_cv_.wait_until(lock, deadline, [this] { return stopped_; });
}

// Runs on a thread of libobs's (the output's stop, or its end of data capture) when the output has stopped.
void Recorder::OnStop(void *param, calldata *cd)
{
	Recorder *self = static_cast<Recorder *>(param);
	const long long code = calldata_int(cd, "code");
	const char *error = calldata_string(cd, "last_error");
	std::string reason;
	if (code == OBS_OUTPUT_NO_SPACE)
		reason = "the disk is full";
	else if (code == OBS_OUTPUT_ENCODE_ERROR)
		reason = "the encoder failed";
	else if (error && *error)
		reason = error;
	else
		reason = "the recording failed (code " + std::to_string(code) + ")";
	if (code == OBS_OUTPUT_SUCCESS)
		blog(LOG_INFO, "recording: the output stopped");
	else
		blog(LOG_WARNING, "recording: the output stopped with code %lld: %s", code, reason.c_str());
	{
		std::lock_guard<std::mutex> lock(self->mutex_);
		self->stopped_ = true;
		if (code != OBS_OUTPUT_SUCCESS) {
			self->failed_ = true;
			self->reason_ = reason;
		}
	}
	self->stopped_cv_.notify_all();
}

} // namespace yavcu
