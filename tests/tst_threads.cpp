// Sup's tst_threads (sup/tests/tst_threads.cpp) on googletest: the queue and
// the job lanes. Its reader* tests are the app's Reader (phase 3), not the
// core's: not ported here.

#include <atomic>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "ops/lane.h"
#include "threading/blockingqueue.h"

using namespace sup;

TEST(Threads, queueHandsOutQueuedItemsAfterClose)
{
    BlockingQueue<int> q;
    ASSERT_TRUE(q.push(1));
    ASSERT_TRUE(q.push(2));
    q.close();
    ASSERT_TRUE(!q.push(3));
    ASSERT_EQ(*q.pop(std::chrono::milliseconds(0)), 1);
    ASSERT_EQ(*q.tryPop(), 2);
    ASSERT_TRUE(!q.pop(std::chrono::milliseconds(10)).has_value());
}

TEST(Threads, queuePopTimesOut)
{
    BlockingQueue<int> q;
    ASSERT_TRUE(!q.pop(std::chrono::milliseconds(5)).has_value());
    ASSERT_TRUE(!q.closed());
}

// Jobs run in order, off the caller's thread; a throwing job does not stop the lane.
TEST(Threads, laneRunsJobsInOrder)
{
    std::mutex m;
    std::vector<int> ran;
    std::thread::id laneThread;
    {
        ops::Lane lane("test-lane");
        lane.post([&] {
            std::lock_guard<std::mutex> lk(m);
            ran.push_back(1);
            laneThread = std::this_thread::get_id();
        });
        lane.post([] { throw std::runtime_error("boom"); });
        lane.post([&] {
            std::lock_guard<std::mutex> lk(m);
            ran.push_back(2);
        });
    }  // stop(): runs what is queued, joins
    ASSERT_TRUE(ran == std::vector<int>({1, 2}));
    ASSERT_TRUE(laneThread != std::this_thread::get_id());
}

// Previews and avatars: what was asked last (on screen now) runs first.
TEST(Threads, lifoRunsNewestFirst)
{
    std::mutex m;
    std::vector<int> ran;
    std::atomic<bool> running(false), go(false);
    {
        ops::Lane lane("test-lifo", ops::Lane::Order::Lifo);
        lane.post([&] {
            running = true;
            while (!go) std::this_thread::yield();
        });
        while (!running) std::this_thread::yield();
        for (int i = 1; i <= 3; ++i)
            lane.post([&, i] {
                std::lock_guard<std::mutex> lk(m);
                ran.push_back(i);
            });
        go = true;
    }
    ASSERT_TRUE(ran == std::vector<int>({3, 2, 1}));
}

// A lane with two workers runs two jobs at once (downloads are network-bound).
TEST(Threads, laneWorkersRunInParallel)
{
    std::atomic<int> started(0), finished(0), overlapped(0);
    {
        ops::Lane lane("test-two", ops::Lane::Order::Fifo, 2);
        for (int i = 0; i < 2; ++i)
            lane.post([&] {
                ++started;
                const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                while (started < 2 && std::chrono::steady_clock::now() < until) std::this_thread::yield();
                if (started == 2 && finished == 0) ++overlapped;  // the other one runs now too
                ++finished;
            });
    }
    ASSERT_TRUE(overlapped.load() >= 1);
}


