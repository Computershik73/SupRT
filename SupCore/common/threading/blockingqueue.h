// Multi-producer queue for the daemon's plain-C++ threads (writer, lanes).
#pragma once
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>

namespace sup {

template <class T>
class BlockingQueue {
public:
    // lifo: pops hand out the newest item first.
    explicit BlockingQueue(bool lifo = false) : lifo_(lifo) {}

    // false once closed (the item is dropped).
    bool push(T v)
    {
        {
            std::lock_guard<std::mutex> lk(m_);
            if (closed_) return false;
            q_.push_back(std::move(v));
        }
        cv_.notify_one();
        return true;
    }

    // Waits up to `timeout` for an item: nullopt on timeout, or when closed and drained.
    std::optional<T> pop(std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lk(m_);
        cv_.wait_for(lk, timeout, [this] { return !q_.empty() || closed_; });
        return takeLocked();
    }

    std::optional<T> tryPop()
    {
        std::lock_guard<std::mutex> lk(m_);
        return takeLocked();
    }

    // Wakes the consumer; items already queued are still handed out.
    void close()
    {
        {
            std::lock_guard<std::mutex> lk(m_);
            closed_ = true;
        }
        cv_.notify_all();
    }

    // Drops everything queued (shutdown of a lane whose jobs may be lost).
    void clear()
    {
        std::lock_guard<std::mutex> lk(m_);
        q_.clear();
    }

    // Waits up to `timeout` for close(); true when closed.
    bool waitClosed(std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lk(m_);
        return cv_.wait_for(lk, timeout, [this] { return closed_; });
    }

    bool closed() const
    {
        std::lock_guard<std::mutex> lk(m_);
        return closed_;
    }

private:
    std::optional<T> takeLocked()
    {
        if (q_.empty()) return std::nullopt;
        std::optional<T> v(std::move(lifo_ ? q_.back() : q_.front()));
        if (lifo_) q_.pop_back();
        else q_.pop_front();
        return v;
    }

    mutable std::mutex m_;
    std::condition_variable cv_;
    std::deque<T> q_;
    bool closed_ = false;
    const bool lifo_;
};

} // namespace sup
