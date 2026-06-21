#pragma once
#include <queue>
#include <mutex>
#include <condition_variable>
#include <optional>

// A minimal blocking, thread-safe FIFO queue.
//
// pop() blocks until either an item is available, or stop() has been
// called and the queue is empty (in which case it returns nullopt so
// worker threads know to exit).
template <typename T>
class ThreadSafeQueue {
public:
    void push(T item) {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            queue_.push(std::move(item));
        }
        cv_.notify_one();
    }

    std::optional<T> pop() {
        std::unique_lock<std::mutex> lock(mtx_);
        cv_.wait(lock, [this] { return !queue_.empty() || stopped_; });
        if (queue_.empty()) {
            return std::nullopt;
        }
        T item = std::move(queue_.front());
        queue_.pop();
        return item;
    }

    // Wakes every blocked thread; once the queue is empty, pop() starts
    // returning nullopt for everyone.
    void stop() {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            stopped_ = true;
        }
        cv_.notify_all();
    }

private:
    std::queue<T> queue_;
    std::mutex mtx_;
    std::condition_variable cv_;
    bool stopped_ = false;
};
