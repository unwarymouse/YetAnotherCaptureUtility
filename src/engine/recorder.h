// SPDX-License-Identifier: GPL-2.0-or-later
// File > Start Recording (plan 27): OBS's video encoder, audio encoder and file output, set up as OBS Studio 33.0.1's Simple
// output mode does (frontend/utility/SimpleOutput.cpp).
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include "engine/engine.h"

struct obs_output;
struct obs_encoder;
struct calldata;

namespace yavcu {

class Recorder {
public:
	Recorder() = default;
	~Recorder();
	Recorder(const Recorder &) = delete;
	Recorder &operator=(const Recorder &) = delete;

	// Starts the encoders and the output on libobs's canvas, which must already be the recording canvas (width x height, the
	// encoder taking every divisor-th frame). Empty when it runs; else the reason, and nothing is kept. Owner thread.
	std::string start(const RecordJob &job, uint32_t divisor, uint32_t width, uint32_t height);
	// Stops the output and waits for libobs to finish the file, then releases everything, within 10 s unless libobs's own release
	// waits longer. True when the file was finished; false when libobs reported a failure (also a late one, during the release) or
	// the stop never came, which failed() then gives (reason "the recording did not finish within 10 s"). Owner thread.
	bool stop();
	// libobs stopped the output with an error that has not been taken yet: true once, with the reason. Any thread.
	bool failed(std::string *reason);
	// Releases the output and the encoders (an output that has not stopped is forced to stop first, waiting at most 10 s). Owner
	// thread.
	void release();
	bool active() const { return output_ != nullptr; } // a recording is held (until stop or release)
	uint64_t startNs() const { return start_ns_; }      // os_gettime_ns() when the output started

private:
	static void OnStop(void *param, calldata *cd);
	bool releaseBy(std::chrono::steady_clock::time_point deadline); // false: a forced stop did not finish by then
	bool isStopped();
	bool failedNow(); // OnStop reported a failure (taken or not)
	bool waitStopped(std::chrono::steady_clock::time_point deadline); // the stop signal has arrived by then

	obs_output *output_ = nullptr;
	obs_encoder *video_ = nullptr;
	obs_encoder *audio_ = nullptr;
	bool connected_ = false; // OnStop is connected to output_'s stop signal
	uint64_t start_ns_ = 0;
	// Set by OnStop on libobs's thread.
	std::mutex mutex_;
	std::condition_variable stopped_cv_;
	bool stopped_ = false;
	bool failed_ = false;
	bool taken_ = false;
	std::string reason_;
};

} // namespace yavcu
