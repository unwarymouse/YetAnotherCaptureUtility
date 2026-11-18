// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace yavcu {

// Compiles shaders ahead of their first use, on a worker thread of its own (plan 8), so that no present waits for a
// compiler. A job is work that compiles shader text (D3DCompile) and makes objects with a Direct3D 11 device's creation
// calls, which may be made from any thread; a job never touches a device context. Jobs run one after the other, in the
// order they were queued, so two jobs never write the same object at once. The thread starts with the first job. A job
// made of several compiles may ask stopping() between them and return early, so that the worker's end waits only for the
// compile that runs (plan 11).
class CompileAhead {
public:
	CompileAhead() = default;
	// Says stopping(), drops the waiting jobs (none starts after that), waits for the running one, ends the thread.
	~CompileAhead();
	CompileAhead(const CompileAhead &) = delete;
	CompileAhead &operator=(const CompileAhead &) = delete;

	// Queues `job` under `key`, unless a job with that key is waiting or running. Returns at once.
	void submit(int key, std::function<void()> job);
	// A job with this key is waiting or running.
	bool busy(int key) const;
	// Drops the waiting jobs and waits for the running one: an owner calls it before it releases what its jobs write.
	void cancelAndWait();
	// Waits until no job is waiting or running, at most timeout_ms; true when that is so.
	bool waitIdle(uint32_t timeout_ms);
	// The worker is ending (its destructor runs): a running job returns at its next step; what it made is not used.
	bool stopping() const { return stopping_.load(); }

private:
	void run();

	mutable std::mutex mutex_;
	std::condition_variable work_; // a job was queued, or the thread must end
	std::condition_variable idle_; // a job ended
	std::deque<std::pair<int, std::function<void()>>> queue_;
	bool running_job_ = false;
	int running_key_ = 0;
	bool stop_ = false;
	std::atomic<bool> stopping_{false}; // set in the destructor with stop_ (under the mutex), read by a running job without it
	std::thread thread_;
};

// One worker shared by the program (plan 11): the frame generator's builds and its warming run here, so a generator that is
// released never waits for a compile. It lives until the program ends (a function-local static). At the program's end it
// waits only for the kernel being compiled: the generator's build and its warming ask stopping() between kernels and
// return early (a build that returned early is never adopted: nothing reads it then).
CompileAhead &SharedCompileWorker();

} // namespace yavcu
