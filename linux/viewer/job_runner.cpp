#include "job_runner.h"

#include <cstdio>
#include <exception>
#include <utility>

namespace nux {
namespace {

// Jobs report their own failures to the window. This is the last line: an
// exception leaving a std::thread would take the whole application down.
void run_guarded(const std::function<void()>& job) noexcept {
    try {
        job();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "nuxstellar: background job failed: %s\n", e.what());
    } catch (...) {
        std::fprintf(stderr, "nuxstellar: background job failed\n");
    }
}

}  // namespace

LatestJobRunner::LatestJobRunner(int slots)
    : slots_(static_cast<size_t>(slots)), thread_([this] { run(); }) {}

LatestJobRunner::~LatestJobRunner() {
    {
        std::lock_guard lk(m_);
        stop_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

void LatestJobRunner::post(int slot, std::function<void()> job) {
    {
        std::lock_guard lk(m_);
        slots_[static_cast<size_t>(slot)] = std::move(job);
    }
    wake_.notify_one();
}

void LatestJobRunner::discard(int slot) {
    std::lock_guard lk(m_);
    slots_[static_cast<size_t>(slot)] = nullptr;
}

void LatestJobRunner::run() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock lk(m_);
            wake_.wait(lk, [&] {
                if (stop_) return true;
                for (auto& s : slots_) {
                    if (s) {
                        job = std::exchange(s, nullptr);
                        return true;
                    }
                }
                return false;
            });
            if (stop_) return;
        }
        run_guarded(job);
    }
}

QueuedJobRunner::QueuedJobRunner() : thread_([this] { run(); }) {}

QueuedJobRunner::~QueuedJobRunner() {
    {
        std::lock_guard lk(m_);
        stop_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

void QueuedJobRunner::post(std::function<void()> job) {
    {
        std::lock_guard lk(m_);
        jobs_.push_back(std::move(job));
    }
    wake_.notify_one();
}

void QueuedJobRunner::run() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock lk(m_);
            wake_.wait(lk, [&] { return stop_ || !jobs_.empty(); });
            if (jobs_.empty()) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        run_guarded(job);
    }
}

}  // namespace nux
