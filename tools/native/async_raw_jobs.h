// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ReTuned: background jobs of the renderer path that has no owned pipelines
// (every draw through plain Vulkan): creating a pipeline, or compiling the
// fragment program it needs, on a preparation thread while the draws that
// need it are left out of the frame (retuned_async_shaders.h).
//
// One job per key, requested, polled and adopted on the render thread only.
// The work runs once on a preparation thread, or on the render thread when
// a draw that may not be left out completes it. A job that failed is never
// requested again: its caller creates the object itself, as it did before
// there were jobs, and reports the error the way it always did.
//
// No renderer types: Queue is the preparation queue (Submit returning a
// shared task with Done(), and Complete(task) that runs a task no worker has
// started on the calling thread, otherwise waits for it).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Retuned::AsyncShaders {

enum class RawJobState : uint8_t {
    None,    // no job for this key
    Pending, // queued or running
    Ready,   // finished; the result was handed over and the job is gone
    Failed,  // finished without a result; remembered, the job is gone
};

// Totals since the tracker was created. Render thread only.
struct RawJobCounters {
    uint64_t Requested = 0;
    uint64_t Ready = 0;
    uint64_t Failed = 0;
    // Time the work of adopted and failed jobs took where it ran.
    double Milliseconds = 0.0;
    double MaximumMilliseconds = 0.0;
};

// A job that finds its work in a cache on disk (every start after the first)
// is over within a millisecond or two. The render thread waits that long, so
// such a draw is not left out at all; a real compile costs it no more than
// kPerFrame in a frame. Only right after a request: a draw that is already
// being left out is not waited for again.
class GraceBudget {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::microseconds kPerFrame{4000};
    static constexpr std::chrono::microseconds kPerJob{2000};

    // True: done() became true in time. frame: a counter that changes every frame.
    template <typename Done>
    bool Wait(uint64_t frame, Done done) {
        if (!mStarted || frame != mFrame) {
            mStarted = true;
            mFrame = frame;
            mLeft = kPerFrame;
        }
        bool finished = done();
        if (!finished && mLeft > Clock::duration::zero()) {
            const auto start = Clock::now();
            const auto limit = std::min<Clock::duration>(mLeft, kPerJob);
            auto spent = Clock::duration::zero();
            do {
                std::this_thread::sleep_for(std::chrono::microseconds(50));
                finished = done();
                spent = Clock::now() - start;
            } while (!finished && spent < limit);
            mLeft -= spent;
            Milliseconds += std::chrono::duration<double, std::milli>(spent).count();
        }
        if (finished) ++SameFrame;
        return finished;
    }

    // Totals: jobs that were over in time, and what waiting cost. Render thread only.
    uint64_t SameFrame = 0;
    double Milliseconds = 0.0;

  private:
    uint64_t mFrame = 0;
    Clock::duration mLeft{};
    bool mStarted = false;
};

template <typename Result, typename Queue>
class RawJobs {
  public:
    // True: a job for key exists now (it may already have existed). False:
    // it failed before, and the caller does the work itself. work is
    // bool(Result&), owns everything it reads, and may run on another thread.
    template <typename Work>
    bool Request(Queue& queue, uint64_t key, Work work) {
        if (mFailed.count(key) != 0U) return false;
        if (mJobs.count(key) != 0U) return true;
        auto job = std::make_shared<Job>();
        // The queue's Done() orders these writes before the render thread's reads.
        auto task = queue.Submit([job, work = std::move(work)]() mutable {
            if (job->Cancelled.load(std::memory_order_acquire)) return;
            const auto start = std::chrono::steady_clock::now();
            bool succeeded = false;
            try {
                succeeded = work(job->Value);
            } catch (...) {
                succeeded = false;
            }
            job->Milliseconds =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            job->Succeeded = succeeded;
            job->Ran = true;
        });
        mJobs.emplace(key, Entry{std::move(job), std::move(task)});
        ++Stats.Requested;
        return true;
    }

    [[nodiscard]] bool Has(uint64_t key) const { return mJobs.count(key) != 0U; }
    [[nodiscard]] bool Failed(uint64_t key) const { return mFailed.count(key) != 0U; }
    [[nodiscard]] size_t Size() const noexcept { return mJobs.size(); }
    // The caller's own attempt failed, or it learned of a failure elsewhere.
    void MarkFailed(uint64_t key) { mFailed.insert(key); }

    // A job for key exists and is over (Poll would hand it over).
    [[nodiscard]] bool Done(uint64_t key) const {
        const auto found = mJobs.find(key);
        return found != mJobs.end() && found->second.Handle->Done();
    }

    // Never waits. Ready moves the result into result; so does Failed, for
    // what the work left there to say why.
    RawJobState Poll(uint64_t key, Result& result) {
        const auto found = mJobs.find(key);
        if (found == mJobs.end()) return RawJobState::None;
        if (!found->second.Handle->Done()) return RawJobState::Pending;
        return Take(found, result);
    }

    // For a draw that cannot be left out: runs the work here if no thread has
    // started it, otherwise waits for that thread. Never returns Pending.
    RawJobState Complete(Queue& queue, uint64_t key, Result& result) {
        const auto found = mJobs.find(key);
        if (found == mJobs.end()) return RawJobState::None;
        queue.Complete(*found->second.Handle);
        return Take(found, result);
    }

    // Before anything the jobs read or produce is destroyed, or their keys
    // can be reused: work not yet started is dropped without running, work
    // under way is waited for, and dispose(Result&) receives every finished
    // result nobody adopted. Afterwards no thread holds anything of a job.
    template <typename Dispose>
    void Reset(Queue& queue, Dispose dispose) {
        for (auto& [key, entry] : mJobs) entry.State->Cancelled.store(true, std::memory_order_release);
        for (auto& [key, entry] : mJobs) {
            // A cancelled task still queued returns at once when run here.
            queue.Complete(*entry.Handle);
            if (entry.State->Ran && entry.State->Succeeded) dispose(entry.State->Value);
        }
        mJobs.clear();
        mFailed.clear();
    }

    RawJobCounters Stats;

  private:
    struct Job {
        std::atomic<bool> Cancelled{false};
        bool Ran = false;
        bool Succeeded = false;
        double Milliseconds = 0.0;
        Result Value{};
    };
    using Task = decltype(std::declval<Queue&>().Submit(std::function<void()>{}));
    struct Entry {
        std::shared_ptr<Job> State;
        Task Handle;
    };
    using Map = std::unordered_map<uint64_t, Entry>;

    RawJobState Take(typename Map::iterator found, Result& result) {
        const auto job = std::move(found->second.State);
        const uint64_t key = found->first;
        mJobs.erase(found);
        Stats.Milliseconds += job->Milliseconds;
        Stats.MaximumMilliseconds = std::max(Stats.MaximumMilliseconds, job->Milliseconds);
        if (job->Ran) result = std::move(job->Value);
        if (job->Ran && job->Succeeded) {
            ++Stats.Ready;
            return RawJobState::Ready;
        }
        mFailed.insert(key);
        ++Stats.Failed;
        return RawJobState::Failed;
    }

    Map mJobs;
    std::unordered_set<uint64_t> mFailed;
};

} // namespace Retuned::AsyncShaders
