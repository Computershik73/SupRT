// Sup's tst_threads (sup/tests/tst_threads.cpp): the queue and the job lanes.
// Its Reader tests are the app's (phase 3), not the core's.

#include <chrono>

#include <gtest/gtest.h>

#include "threading/blockingqueue.h"

using namespace sup;

TEST(Threads, queueHandsOutQueuedItemsAfterClose)
{
    BlockingQueue<int> q;
    ASSERT_TRUE(q.push(1));
    ASSERT_TRUE(q.push(2));
    q.close();
    ASSERT_TRUE(!q.push(3));
    EXPECT_EQ(*q.pop(std::chrono::milliseconds(0)), 1);
    EXPECT_EQ(*q.tryPop(), 2);
    ASSERT_TRUE(!q.pop(std::chrono::milliseconds(10)).has_value());
}

TEST(Threads, queuePopTimesOut)
{
    BlockingQueue<int> q;
    ASSERT_TRUE(!q.pop(std::chrono::milliseconds(5)).has_value());
    ASSERT_TRUE(!q.closed());
}
