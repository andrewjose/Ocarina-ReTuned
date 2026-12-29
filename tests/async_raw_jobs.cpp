// Background jobs of the plain Vulkan path, with real threads: a queue of
// the same contract as the renderer's preparation queue (Submit, Done,
// Complete running a task no worker started on the calling thread).
#include "../tools/native/async_raw_jobs.h"
#include "../tools/native/async_shaders.h"
#include <cassert>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

using namespace Retuned::AsyncShaders;

namespace {

class Task {
  public:
    explicit Task(std::function<void()> work) : mWork(std::move(work)) {}
    [[nodiscard]] bool Done() const noexcept { return mDone.load(std::memory_order_acquire); }

  private:
    friend class Queue;
    std::function<void()> mWork;
    std::atomic<bool> mDone{false};
};

class Queue {
  public:
    explicit Queue(unsigned threads) {
        for (unsigned index = 0; index < threads; ++index) mThreads.emplace_back([this] { Worker(); });
    }
    ~Queue() {
        {
            std::lock_guard lock(mMutex);
            mStopping = true;
        }
        mWake.notify_all();
        for (auto& thread : mThreads) thread.join();
    }
    std::shared_ptr<Task> Submit(std::function<void()> work) {
        auto task = std::make_shared<Task>(std::move(work));
        {
            std::lock_guard lock(mMutex);
            mQueue.push_back(task);
        }
        mWake.notify_one();
        return task;
    }
    void Complete(Task& task) {
        if (task.Done()) return;
        std::unique_lock lock(mMutex);
        for (auto queued = mQueue.begin(); queued != mQueue.end(); ++queued) {
            if (queued->get() != &task) continue;
            const auto owned = *queued;
            mQueue.erase(queued);
            lock.unlock();
            owned->mWork();
            owned->mWork = nullptr;
            lock.lock();
            owned->mDone.store(true, std::memory_order_release);
            mFinished.notify_all();
            return;
        }
        mFinished.wait(lock, [&task] { return task.Done(); });
    }

  private:
    void Worker() {
        for (;;) {
            std::shared_ptr<Task> task;
            {
                std::unique_lock lock(mMutex);
                mWake.wait(lock, [this] { return mStopping || !mQueue.empty(); });
                if (mQueue.empty()) return;
                task = mQueue.front();
                mQueue.pop_front();
            }
            task->mWork();
            task->mWork = nullptr;
            {
                std::lock_guard lock(mMutex);
                task->mDone.store(true, std::memory_order_release);
            }
            mFinished.notify_all();
        }
    }

    std::mutex mMutex;
    std::condition_variable mWake, mFinished;
    std::deque<std::shared_ptr<Task>> mQueue;
    bool mStopping = false;
    std::vector<std::thread> mThreads;
};

// A door the test opens to let work that is under way go on.
class Gate {
  public:
    void Open() {
        {
            std::lock_guard lock(mMutex);
            mOpen = true;
        }
        mChanged.notify_all();
    }
    void Pass() {
        std::unique_lock lock(mMutex);
        ++mWaiting;
        mChanged.notify_all();
        mChanged.wait(lock, [this] { return mOpen; });
    }
    // Until count threads stand at the door (or passed it).
    void AwaitArrivals(int count) {
        std::unique_lock lock(mMutex);
        mChanged.wait(lock, [&] { return mWaiting >= count; });
    }

  private:
    std::mutex mMutex;
    std::condition_variable mChanged;
    bool mOpen = false;
    int mWaiting = 0;
};

// What stands in for a pipeline: made objects are counted, so a leak or a
// second object for one key shows.
struct Object {
    int Value = 0;
};
std::atomic<int> gCreated{0}, gDestroyed{0};

using Jobs = RawJobs<Object, Queue>;

auto Make(int value) {
    return [value](Object& object) {
        object.Value = value;
        gCreated.fetch_add(1);
        return true;
    };
}

RawJobState PollUntilSettled(Jobs& jobs, uint64_t key, Object& object) {
    for (;;) {
        const auto state = jobs.Poll(key, object);
        if (state != RawJobState::Pending) return state;
        std::this_thread::yield();
    }
}

} // namespace

int main() {
    {
        // The short wait after a request: a quick job is there in the same
        // frame; slow ones cost a frame its budget once, not once each.
        using Clock = std::chrono::steady_clock;
        GraceBudget grace;
        assert(grace.Wait(1, [] { return true; }) && grace.SameFrame == 1 && grace.Milliseconds == 0.0);
        const auto soon = Clock::now() + std::chrono::microseconds(300);
        assert(grace.Wait(1, [&] { return Clock::now() >= soon; }) && grace.SameFrame == 2);
        int polls = 0;
        for (int job = 0; job < 200; ++job) assert(!grace.Wait(2, [&] { ++polls; return false; }));
        // Every job is looked at once; only the first few are waited for.
        assert(polls >= 200 && grace.SameFrame == 2);
        const double spent = grace.Milliseconds;
        assert(!grace.Wait(2, [] { return false; }) && grace.Milliseconds == spent);
        assert(!grace.Wait(3, [] { return false; }) && grace.Milliseconds > spent); // a new frame, a new budget
    }
    {
        // A finished job is seen without handing it over; a failed one hands
        // over what its work left behind.
        Queue queue(1);
        RawJobs<int, Queue> jobs;
        assert(!jobs.Done(1));
        assert(jobs.Request(queue, 1, [](int& value) { value = 7; return false; }));
        while (!jobs.Done(1)) std::this_thread::yield();
        int value = 0;
        assert(jobs.Poll(1, value) == RawJobState::Failed && value == 7 && jobs.Failed(1) && !jobs.Done(1));
    }
    const auto dispose = [](Object&) { gDestroyed.fetch_add(1); };
    {
        // Requested once, made on a worker, adopted once.
        Queue queue(2);
        Jobs jobs;
        Object object;
        assert(jobs.Poll(7, object) == RawJobState::None && !jobs.Has(7));
        assert(jobs.Request(queue, 7, Make(70)));
        assert(jobs.Request(queue, 7, Make(71))); // the same job, no second one
        assert(jobs.Has(7) && jobs.Size() == 1U && jobs.Stats.Requested == 1U);
        assert(PollUntilSettled(jobs, 7, object) == RawJobState::Ready && object.Value == 70);
        assert(!jobs.Has(7) && jobs.Size() == 0U && jobs.Poll(7, object) == RawJobState::None);
        assert(jobs.Stats.Ready == 1U && jobs.Stats.Failed == 0U && gCreated.load() == 1);
        assert(jobs.Stats.Milliseconds >= 0.0 && jobs.Stats.MaximumMilliseconds <= jobs.Stats.Milliseconds);
        jobs.Reset(queue, dispose);
        assert(gDestroyed.load() == 0); // adopted: its owner destroys it
    }
    gCreated = 0;
    {
        // A draw that may be left out asks first; a draw that may not then
        // needs the same pipeline while the worker is still making it: it
        // waits for that one, and no second object is made.
        Queue queue(1);
        Jobs jobs;
        Gate gate;
        assert(jobs.Request(queue, 1, [&gate](Object& object) {
            gate.Pass();
            object.Value = 10;
            gCreated.fetch_add(1);
            return true;
        }));
        gate.AwaitArrivals(1); // running on the worker
        Object object;
        assert(jobs.Poll(1, object) == RawJobState::Pending);
        std::thread opener([&gate] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            gate.Open();
        });
        assert(jobs.Complete(queue, 1, object) == RawJobState::Ready && object.Value == 10);
        opener.join();
        assert(gCreated.load() == 1 && jobs.Size() == 0U);
    }
    gCreated = 0;
    {
        // The same, with the job still queued behind another: the draw that
        // cannot wait runs it on its own thread.
        Queue queue(1);
        Jobs jobs;
        Gate gate;
        std::thread::id ranOn;
        assert(jobs.Request(queue, 1, [&gate](Object&) {
            gate.Pass();
            return true;
        }));
        gate.AwaitArrivals(1);
        assert(jobs.Request(queue, 2, [&ranOn](Object& object) {
            ranOn = std::this_thread::get_id();
            object.Value = 20;
            return true;
        }));
        Object object;
        assert(jobs.Poll(2, object) == RawJobState::Pending);
        assert(jobs.Complete(queue, 2, object) == RawJobState::Ready && object.Value == 20);
        assert(ranOn == std::this_thread::get_id());
        gate.Open();
        assert(PollUntilSettled(jobs, 1, object) == RawJobState::Ready);
    }
    {
        // A failure is reported once and never requested again; a thrown
        // error is a failure too.
        Queue queue(2);
        Jobs jobs;
        int runs = 0;
        Object object;
        assert(jobs.Request(queue, 5, [&runs](Object&) {
            ++runs;
            return false;
        }));
        assert(PollUntilSettled(jobs, 5, object) == RawJobState::Failed);
        assert(jobs.Failed(5) && !jobs.Has(5) && jobs.Poll(5, object) == RawJobState::None);
        for (int frame = 0; frame < 100; ++frame) assert(!jobs.Request(queue, 5, [&runs](Object&) {
            ++runs;
            return true;
        }));
        assert(runs == 1 && jobs.Stats.Requested == 1U && jobs.Stats.Failed == 1U && jobs.Stats.Ready == 0U);
        assert(jobs.Request(queue, 6, [](Object&) -> bool { throw std::string("no"); }));
        assert(jobs.Complete(queue, 6, object) == RawJobState::Failed && jobs.Failed(6));
        // What the caller learned elsewhere.
        jobs.MarkFailed(9);
        assert(!jobs.Request(queue, 9, Make(1)) && !jobs.Has(9));
        // A reset forgets failures with everything else (the keys end there).
        jobs.Reset(queue, dispose);
        assert(!jobs.Failed(5) && !jobs.Failed(6) && !jobs.Failed(9));
    }
    gCreated = 0;
    gDestroyed = 0;
    {
        // Reset with one job running, several queued and one finished but
        // not adopted: the queued never run, the running one is waited for,
        // and every object made is handed to dispose.
        Queue queue(1);
        Jobs jobs;
        assert(jobs.Request(queue, 100, Make(1)));
        Object object;
        while (gCreated.load() == 0) std::this_thread::yield(); // finished, never polled
        Gate gate;
        std::atomic<bool> finished{false};
        assert(jobs.Request(queue, 1, [&](Object& made) {
            gate.Pass();
            made.Value = 1;
            gCreated.fetch_add(1);
            finished.store(true);
            return true;
        }));
        gate.AwaitArrivals(1);
        std::atomic<int> queuedRan{0};
        for (uint64_t key = 2; key <= 9; ++key)
            assert(jobs.Request(queue, key, [&queuedRan](Object&) {
                queuedRan.fetch_add(1);
                gCreated.fetch_add(1);
                return true;
            }));
        std::thread opener([&gate] {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            gate.Open();
        });
        jobs.Reset(queue, dispose);
        // Nothing of a job is in use after Reset returned.
        assert(finished.load());
        opener.join();
        assert(queuedRan.load() == 0);
        assert(gCreated.load() == 2 && gDestroyed.load() == 2);
        assert(jobs.Size() == 0U && jobs.Poll(1, object) == RawJobState::None);
        // The keys are free again.
        assert(jobs.Request(queue, 1, Make(5)));
        assert(PollUntilSettled(jobs, 1, object) == RawJobState::Ready && object.Value == 5);
    }
    {
        // Cancelled while queued, with the worker busy until after the
        // reset: the work never runs, on any thread, and nothing is disposed.
        Queue queue(1);
        Jobs blocker, jobs;
        Gate gate;
        assert(blocker.Request(queue, 1, [&gate](Object&) {
            gate.Pass();
            return false;
        }));
        gate.AwaitArrivals(1);
        std::atomic<int> ran{0};
        int disposed = 0;
        assert(jobs.Request(queue, 1, [&ran](Object&) {
            ran.fetch_add(1);
            return true;
        }));
        jobs.Reset(queue, [&disposed](Object&) { ++disposed; });
        gate.Open();
        Object object;
        assert(blocker.Complete(queue, 1, object) == RawJobState::Failed);
        assert(ran.load() == 0 && disposed == 0);
    }
    {
        // The deadline: a pipeline whose job does not come to an end is
        // skipped for eight seconds of wall time, then its draw blocks once
        // and completes the job itself.
        Queue queue(1);
        Jobs jobs, blocker;
        Gate gate;
        assert(blocker.Request(queue, 1, [&gate](Object&) {
            gate.Pass();
            return true;
        }));
        gate.AwaitArrivals(1);
        assert(jobs.Request(queue, 42, Make(420)));
        PendingTracker tracker;
        const auto t0 = PendingTracker::Clock::time_point{} + std::chrono::hours(1);
        Object object;
        uint64_t frame = 0;
        long long ms = 0;
        for (; ms < kDeadline.count(); ms += 16) {
            assert(jobs.Poll(42, object) == RawJobState::Pending);
            assert(tracker.Observe(42, 0, t0 + std::chrono::milliseconds(ms), ++frame) == Decision::Skip);
        }
        assert(jobs.Poll(42, object) == RawJobState::Pending);
        assert(tracker.Observe(42, 0, t0 + std::chrono::milliseconds(ms), ++frame) == Decision::Block);
        assert(jobs.Complete(queue, 42, object) == RawJobState::Ready && object.Value == 420);
        gate.Open();
        assert(PollUntilSettled(blocker, 1, object) == RawJobState::Ready);
    }
    {
        // Many jobs over two workers while the "render thread" polls: each
        // is adopted exactly once.
        Queue queue(2);
        Jobs jobs;
        gCreated = 0;
        constexpr int count = 400;
        std::vector<int> adopted(count, 0);
        int requested = 0, settled = 0;
        while (settled < count) {
            if (requested < count) {
                assert(jobs.Request(queue, static_cast<uint64_t>(requested) + 1U, Make(requested)));
                ++requested;
            }
            for (int key = 0; key < requested; ++key) {
                Object object;
                if (jobs.Poll(static_cast<uint64_t>(key) + 1U, object) == RawJobState::Ready) {
                    assert(object.Value == key);
                    ++adopted[static_cast<size_t>(key)];
                    ++settled;
                }
            }
        }
        for (const int times : adopted) assert(times == 1);
        assert(gCreated.load() == count && jobs.Stats.Ready == static_cast<uint64_t>(count) && jobs.Size() == 0U);
    }

    // The line that says why a device draws the way it does.
    {
        RenderPathInfo info;
        info.ApiVersion = (1U << 22U) | (3U << 12U) | 274U;
        info.DriverId = 23;
        info.DriverName = "turnip Mesa driver";
        info.DriverInfo = "Mesa 25.1.0 \"TurnipZ\"\nv0.5.0\\x";
        info.Sync2Extension = info.Sync2Feature = info.Sync2Enabled = true;
        info.DynamicRenderingExtension = true;
        info.LibrariesSupported = true;
        const auto line = FormatRenderPath(info, true, false, "NRI device \"wrap\" failed\r\n", false, "same");
        assert(line == "RETUNED_RENDER_PATH path=raw_vulkan api=1.3.274 driver_id=23 driver=\"turnip Mesa driver\" "
                       "info=\"Mesa 25.1.0 'TurnipZ' v0.5.0/x\" sync2=1/1/1 dynamic_rendering=1/0/0 gpl=1/0/0 "
                       "nri=unavailable bridge=unavailable nri_reason=\"NRI device 'wrap' failed  \" "
                       "bridge_reason=\"same\"");
        assert(FormatRenderPath({}, false, true, {}, true, {}).find("path=nri_owned api=0.0.0 ") != std::string::npos);
        // The longest line: nothing is cut inside quotes, and it ends.
        info.ApiVersion = 0xFFFFFFFFU;
        info.DriverId = 0xFFFFFFFFU;
        info.DriverName = std::string(300, 'n');
        info.DriverInfo = std::string(300, '"');
        const auto longest = FormatRenderPath(info, true, false, std::string(5000, 'r'), false, std::string(5000, 'b'));
        assert(longest.size() < 700U && longest.back() == '"');
        assert(longest.find(" bridge=unavailable nri_reason=\"" + std::string(160, 'r') + "\" bridge_reason=\"" +
                            std::string(160, 'b') + "\"") != std::string::npos);
        assert(longest.find("driver=\"" + std::string(48, 'n') + "\" info=\"" + std::string(64, '\'') + "\" sync2=") !=
               std::string::npos);
        // A driver's text field need not end in a zero.
        const char field[4] = {'a', 'b', 'c', 'd'};
        assert(BoundedText(field, sizeof(field)) == "abcd" && BoundedText("ab\0cd", 5) == "ab");
        assert(BoundedText(nullptr, 8).empty() && BoundedText("", 1).empty());
    }
    return 0;
}
