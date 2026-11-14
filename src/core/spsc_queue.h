// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace yavcu {

// Lock-free queue for exactly one producer thread and one consumer thread.
// Holds at most N - 1 items.
template <class T, std::size_t N> class SpscQueue {
	static_assert(N >= 2, "SpscQueue needs N >= 2 to hold any item");

public:
	static constexpr std::size_t kCapacity = N - 1; // the most items the queue holds

	// Producer thread only: the number of queued items. The consumer may pop at the same time, so
	// the true number can only be smaller than the one returned, never larger.
	std::size_t size() const
	{
		const std::size_t head = head_.load(std::memory_order_relaxed);
		const std::size_t tail = tail_.load(std::memory_order_acquire);
		return (head + N - tail) % N;
	}

	// Producer thread only: true when a push would fail. With one producer, room seen here
	// stays until that producer pushes, because the consumer can only make more room.
	bool full() const
	{
		const std::size_t next = (head_.load(std::memory_order_relaxed) + 1) % N;
		return next == tail_.load(std::memory_order_acquire);
	}

	bool push(const T &value)
	{
		const std::size_t head = head_.load(std::memory_order_relaxed);
		const std::size_t next = (head + 1) % N;
		if (next == tail_.load(std::memory_order_acquire))
			return false;
		items_[head] = value;
		head_.store(next, std::memory_order_release);
		return true;
	}

	bool pop(T &out)
	{
		const std::size_t tail = tail_.load(std::memory_order_relaxed);
		if (tail == head_.load(std::memory_order_acquire))
			return false;
		out = items_[tail];
		tail_.store((tail + 1) % N, std::memory_order_release);
		return true;
	}

private:
	std::array<T, N> items_{};
	std::atomic<std::size_t> head_{0};
	std::atomic<std::size_t> tail_{0};
};

} // namespace yavcu
