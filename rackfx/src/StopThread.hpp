// StopThread: a background thread you can ask to stop, then join.
// Same use as std::jthread + std::stop_token, which Apple's libc++ does not ship
// for macOS 11 targets. The destructor asks it to stop and joins, like std::jthread.
#pragma once

#include <atomic>
#include <memory>
#include <thread>
#include <utility>

namespace hem::rack {

class StopToken {
public:
    StopToken() = default;
    explicit StopToken(std::shared_ptr<std::atomic<bool>> f) noexcept : flag_(std::move(f)) {}
    bool stop_requested() const noexcept { return flag_ && flag_->load(std::memory_order_acquire); }

private:
    std::shared_ptr<std::atomic<bool>> flag_;
};

class StopThread {
public:
    StopThread() = default;
    template <class F>
    explicit StopThread(F&& f) : flag_(std::make_shared<std::atomic<bool>>(false)) {
        thread_ = std::thread([fn = std::forward<F>(f), tok = StopToken(flag_)]() mutable { fn(tok); });
    }
    StopThread(const StopThread&) = delete;
    StopThread& operator=(const StopThread&) = delete;
    StopThread(StopThread&& o) noexcept : thread_(std::move(o.thread_)), flag_(std::move(o.flag_)) {}
    StopThread& operator=(StopThread&& o) noexcept {
        if (this != &o) {
            finish();
            thread_ = std::move(o.thread_);
            flag_ = std::move(o.flag_);
        }
        return *this;
    }
    ~StopThread() { finish(); }

    bool joinable() const noexcept { return thread_.joinable(); }
    void request_stop() noexcept {
        if (flag_) flag_->store(true, std::memory_order_release);
    }
    void join() { thread_.join(); }

private:
    void finish() {
        if (thread_.joinable()) {
            request_stop();
            thread_.join();
        }
    }
    std::thread thread_;
    std::shared_ptr<std::atomic<bool>> flag_;
};

} // namespace hem::rack
