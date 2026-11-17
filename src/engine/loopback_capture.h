// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include "core/sync_tone.h"

namespace yavcu {

// Records what is played on one sound output device (WASAPI loopback, shared mode) on a thread of its own, for the sync
// test (plan 10): the mean of the channels, and the NowNs() time of each packet's first sample.
class LoopbackRecorder {
public:
	LoopbackRecorder();
	~LoopbackRecorder(); // stops
	LoopbackRecorder(const LoopbackRecorder &) = delete;
	LoopbackRecorder &operator=(const LoopbackRecorder &) = delete;

	// device_id: the endpoint id, as libobs's monitoring device ids are (UTF-8); "default" or empty: the default output
	// device. Records for at most max_ms (it stops by itself), from now. Waits until the device is open (at most 2 s); false
	// and *error when it could not be opened for recording or its format is neither 32-bit float nor 16-bit PCM.
	bool start(const std::string &device_id, uint32_t max_ms, std::string *error);
	void stop();          // waits for the thread; the recording stays
	bool running() const; // the thread records
	TimedSamples take();  // the recording so far (call after stop()); empties it

private:
	void run(std::string device_id, uint32_t max_ms);

	std::thread thread_;
	std::atomic<bool> stop_requested_{false};
	std::atomic<bool> running_{false};
	std::mutex mutex_;
	TimedSamples samples_; // under mutex_
	// The open result, from the thread to start(): 0 waiting, 1 opened, 2 failed (open_error_).
	std::atomic<int> open_state_{0};
	std::string open_error_; // written before open_state_ is set to 2
};

} // namespace yavcu
