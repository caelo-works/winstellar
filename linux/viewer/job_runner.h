#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace nux {

// One background thread that always works on what matters now.
//
// Jobs go into numbered slots. Posting to a slot replaces the job waiting there,
// so holding down "next image" or dragging a slider never builds a backlog.
// Lower slots run first. A job that has started always runs to its end.
class LatestJobRunner {
public:
    explicit LatestJobRunner(int slots);
    ~LatestJobRunner();
    LatestJobRunner(const LatestJobRunner&) = delete;
    LatestJobRunner& operator=(const LatestJobRunner&) = delete;

    void post(int slot, std::function<void()> job);
    void discard(int slot);   // drops the waiting job, not a running one

private:
    void run();

    std::mutex m_;
    std::condition_variable wake_;
    std::vector<std::function<void()>> slots_;
    bool stop_ = false;
    std::thread thread_;
};

// One background thread that runs every job, in order. For exports: moving to
// another image must never drop one.
class QueuedJobRunner {
public:
    QueuedJobRunner();
    ~QueuedJobRunner();       // finishes what was queued
    QueuedJobRunner(const QueuedJobRunner&) = delete;
    QueuedJobRunner& operator=(const QueuedJobRunner&) = delete;

    void post(std::function<void()> job);

private:
    void run();

    std::mutex m_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> jobs_;
    bool stop_ = false;
    std::thread thread_;
};

}  // namespace nux
