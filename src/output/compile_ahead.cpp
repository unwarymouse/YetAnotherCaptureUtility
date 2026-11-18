// SPDX-License-Identifier: GPL-2.0-or-later
#include "output/compile_ahead.h"
#include <chrono>
#include "output/shader_cache.h"

namespace yavcu {

CompileAhead::~CompileAhead()
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		queue_.clear();
		stop_ = true;
	}
	work_.notify_all();
	if (thread_.joinable())
		thread_.join();
}

void CompileAhead::submit(int key, std::function<void()> job)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (stop_ || (running_job_ && running_key_ == key))
		return;
	for (const auto &waiting : queue_)
		if (waiting.first == key)
			return;
	queue_.emplace_back(key, std::move(job));
	if (!thread_.joinable())
		thread_ = std::thread(&CompileAhead::run, this);
	work_.notify_one();
}

bool CompileAhead::busy(int key) const
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (running_job_ && running_key_ == key)
		return true;
	for (const auto &waiting : queue_)
		if (waiting.first == key)
			return true;
	return false;
}

void CompileAhead::cancelAndWait()
{
	std::unique_lock<std::mutex> lock(mutex_);
	queue_.clear();
	idle_.wait(lock, [this] { return !running_job_; });
}

bool CompileAhead::waitIdle(uint32_t timeout_ms)
{
	std::unique_lock<std::mutex> lock(mutex_);
	return idle_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [this] { return queue_.empty() && !running_job_; });
}

CompileAhead &SharedCompileWorker()
{
	// The shader cache's own function-local static (the compiler's version, which every compile reads) is made before the
	// worker, so that it is destroyed after it: at the program's end the worker waits for its running job, which may still
	// compile.
	static const std::string compiler_version = ShaderCompilerVersion();
	(void)compiler_version;
	static CompileAhead worker;
	return worker;
}

void CompileAhead::run()
{
	std::unique_lock<std::mutex> lock(mutex_);
	for (;;) {
		work_.wait(lock, [this] { return stop_ || !queue_.empty(); });
		if (stop_)
			return;
		std::pair<int, std::function<void()>> job = std::move(queue_.front());
		queue_.pop_front();
		running_job_ = true;
		running_key_ = job.first;
		lock.unlock();
		job.second();
		lock.lock();
		running_job_ = false;
		idle_.notify_all();
	}
}

} // namespace yavcu
