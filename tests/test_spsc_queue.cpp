// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "core/spsc_queue.h"
#include <thread>

TEST(queue_is_empty_at_start)
{
	yavcu::SpscQueue<int, 4> q;
	int v = 0;
	CHECK(!q.pop(v));
}

TEST(queue_keeps_order_and_reports_full)
{
	yavcu::SpscQueue<int, 4> q;
	CHECK(q.push(1));
	CHECK(q.push(2));
	CHECK(q.push(3));
	CHECK(!q.push(4)); // capacity is N - 1
	int v = 0;
	CHECK(q.pop(v));
	CHECK_EQ(v, 1);
	CHECK(q.push(4));
	CHECK(q.pop(v));
	CHECK_EQ(v, 2);
	CHECK(q.pop(v));
	CHECK_EQ(v, 3);
	CHECK(q.pop(v));
	CHECK_EQ(v, 4);
	CHECK(!q.pop(v));
}

TEST(queue_full_is_true_only_when_a_push_would_fail)
{
	yavcu::SpscQueue<int, 4> q;
	CHECK(!q.full());
	CHECK(q.push(1));
	CHECK(!q.full());
	CHECK(q.push(2));
	CHECK(!q.full());
	CHECK(q.push(3));
	CHECK(q.full()); // N - 1 items
	int v = 0;
	CHECK(q.pop(v));
	CHECK(!q.full());
}

TEST(queue_size_counts_the_items_also_after_wrapping)
{
	yavcu::SpscQueue<int, 4> q;
	CHECK_EQ(q.size(), 0u);
	int v = 0;
	// Several rounds, so head and tail wrap past the end of the storage.
	for (int round = 0; round < 5; ++round) {
		CHECK(q.push(1));
		CHECK_EQ(q.size(), 1u);
		CHECK(q.push(2));
		CHECK_EQ(q.size(), 2u);
		CHECK(q.push(3));
		CHECK_EQ(q.size(), 3u); // N - 1 items: full
		CHECK(q.full());
		CHECK(q.pop(v));
		CHECK_EQ(q.size(), 2u);
		CHECK(q.pop(v));
		CHECK(q.pop(v));
		CHECK_EQ(q.size(), 0u);
		CHECK(q.push(4)); // leave one item, so the next round starts one place further on
		CHECK_EQ(q.size(), 1u);
		CHECK(q.pop(v));
		CHECK_EQ(q.size(), 0u);
	}
	CHECK_EQ((yavcu::SpscQueue<int, 16>::kCapacity), 15u);
}

TEST(queue_passes_every_item_between_two_threads)
{
	yavcu::SpscQueue<int, 64> q;
	const int total = 100000;
	std::thread producer([&] {
		for (int i = 0; i < total;) {
			if (q.push(i))
				++i;
		}
	});
	int expected = 0;
	while (expected < total) {
		int v = 0;
		if (q.pop(v)) {
			CHECK_EQ(v, expected);
			++expected;
		}
	}
	producer.join();
}
