// A job lane (spec §2): one thread running blocking baileys calls in order.
// The daemon has two — interactive (send, receipts, queries) and bulk (media,
// avatars, metadata) — so a long download never delays a send.
#pragma once
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "threading/blockingqueue.h"

namespace sup::ops {

class Lane {
public:
    // `workers` threads take jobs from the one queue (more than one: jobs may
    // run at once, e.g. network-bound downloads).
    // Fifo: jobs in the order posted. Lifo: the newest first (requests for
    // what is on screen now beat those for what scrolled past).
    enum class Order { Fifo, Lifo };

    explicit Lane(std::string name, Order order = Order::Fifo, int workers = 1);
    ~Lane();  // stop()

    // Queues a job. A job that throws is logged; the lane keeps running.
    void post(std::function<void()> job);
    // Runs what is already queued, then joins. Idempotent.
    void stop();
    // Drops the queued jobs (the running one finishes): for a quick exit.
    void drop() { queue_.clear(); }

private:
    void run();

    std::string name_;
    BlockingQueue<std::function<void()>> queue_;
    std::vector<std::thread> threads_;
};

} // namespace sup::ops
