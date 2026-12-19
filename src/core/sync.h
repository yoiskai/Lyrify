#pragma once
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace ly {

class Event {
public:
    void set() {
        {
            std::lock_guard lk(m_);
            on_ = true;
        }
        cv_.notify_all();
    }
    void clear() {
        std::lock_guard lk(m_);
        on_ = false;
    }
    bool is_set() const {
        std::lock_guard lk(m_);
        return on_;
    }
    bool wait(double secs) {
        std::unique_lock lk(m_);
        return cv_.wait_for(lk, std::chrono::duration<double>(secs), [&] { return on_; });
    }

private:
    mutable std::mutex m_;
    std::condition_variable cv_;
    bool on_ = false;
};

template <class T>
class Box {
public:
    void put(T v) {
        {
            std::lock_guard lk(m_);
            value_ = std::move(v);
            done_ = true;
        }
        cv_.notify_all();
    }
    void finish() {
        {
            std::lock_guard lk(m_);
            done_ = true;
        }
        cv_.notify_all();
    }
    bool wait(double secs) {
        std::unique_lock lk(m_);
        return cv_.wait_for(lk, std::chrono::duration<double>(secs), [&] { return done_; });
    }
    bool done() const {
        std::lock_guard lk(m_);
        return done_;
    }
    std::optional<T> value() const {
        std::lock_guard lk(m_);
        return value_;
    }

private:
    mutable std::mutex m_;
    std::condition_variable cv_;
    bool done_ = false;
    std::optional<T> value_;
};

void name_thread(const char* name);

inline void run_detached(std::function<void()> fn) {
    std::thread([fn = std::move(fn)] {
        name_thread("job");
        try {
            fn();
        } catch (...) {
        }
    }).detach();
}

template <class T>
class Queue {
public:
    void put(T v) {
        {
            std::lock_guard lk(m_);
            q_.push_back(std::move(v));
        }
        cv_.notify_one();
    }
    T get() {
        std::unique_lock lk(m_);
        cv_.wait(lk, [&] { return !q_.empty(); });
        T v = std::move(q_.front());
        q_.pop_front();
        return v;
    }
    std::optional<T> try_get() {
        std::lock_guard lk(m_);
        if (q_.empty()) return std::nullopt;
        T v = std::move(q_.front());
        q_.pop_front();
        return v;
    }

private:
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<T> q_;
};

inline void sleep_s(double secs) { std::this_thread::sleep_for(std::chrono::duration<double>(secs)); }

void name_thread(const char* name);

}
