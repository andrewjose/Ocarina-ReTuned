// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ReTuned: what a stutter looks like in numbers, for a test log.
// Frame pacing as the render thread sees it (wall time from one frame start
// to the next) and how often the audio output ran dry. Pure bookkeeping: the
// renderer and the host print the lines.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace Retuned {

// One reporting interval of frame times.
class FrameWindow {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds kInterval{30};

    // At every frame start. counted: the frame that just ended drew the game
    // (not the start menu, a preparation screen or an empty frame).
    void Frame(Clock::time_point now, bool counted) noexcept {
        if (!mStarted) {
            mStarted = true;
            mWindowStart = now;
        }
        if (mHasLast && counted) {
            const double milliseconds = std::chrono::duration<double, std::milli>(now - mLast).count();
            ++Frames;
            TotalMilliseconds += milliseconds;
            WorstMilliseconds = std::max(WorstMilliseconds, milliseconds);
            Over50 += milliseconds > 50.0 ? 1U : 0U;
            Over100 += milliseconds > 100.0 ? 1U : 0U;
            Over250 += milliseconds > 250.0 ? 1U : 0U;
        }
        mLast = now;
        mHasLast = true;
    }
    // The app went to the background: the time until its next frame is not a frame.
    void Suspend() noexcept { mHasLast = false; }

    [[nodiscard]] bool Due(Clock::time_point now) const noexcept { return mStarted && now - mWindowStart >= kInterval; }
    [[nodiscard]] double Seconds(Clock::time_point now) const noexcept {
        return mStarted ? std::chrono::duration<double>(now - mWindowStart).count() : 0.0;
    }
    [[nodiscard]] double AverageMilliseconds() const noexcept {
        return Frames != 0U ? TotalMilliseconds / static_cast<double>(Frames) : 0.0;
    }
    // Starts the next interval; the last frame time is kept.
    void Reset(Clock::time_point now) noexcept {
        Frames = Over50 = Over100 = Over250 = 0;
        TotalMilliseconds = WorstMilliseconds = 0.0;
        mWindowStart = now;
    }

    uint64_t Frames = 0, Over50 = 0, Over100 = 0, Over250 = 0;
    double TotalMilliseconds = 0.0, WorstMilliseconds = 0.0;

  private:
    Clock::time_point mWindowStart{}, mLast{};
    bool mStarted = false, mHasLast = false;
};

// Render-thread time spent waiting for shader work, since the last line.
struct ShaderWaits {
    uint64_t BlockedDraws = 0, CoverageBlocks = 0, RawVulkanBlocks = 0;
    double BlockedMilliseconds = 0.0, MaximumBlockedMilliseconds = 0.0;
    // Linking an always-available program's pipeline from prepared parts: no
    // compile, but it is render-thread time (its sum is the renderer's counter).
    double MaximumUberLinkMilliseconds = 0.0;

    void Blocked(double milliseconds) noexcept {
        ++BlockedDraws;
        BlockedMilliseconds += milliseconds;
        MaximumBlockedMilliseconds = std::max(MaximumBlockedMilliseconds, milliseconds);
    }
    void UberLink(double milliseconds) noexcept {
        MaximumUberLinkMilliseconds = std::max(MaximumUberLinkMilliseconds, milliseconds);
    }
    // A draw whose plain Vulkan pipeline (or its program) the render thread
    // made itself, or waited for, instead of finding it ready or leaving the
    // draw out. A pipeline adopted from a preparation thread is not one.
    void RawVulkan(double milliseconds) noexcept {
        ++RawVulkanBlocks;
        Blocked(milliseconds);
    }
    // The outline coverage pipeline is acquired with the draw already under
    // way: only a wait long enough to be a compile is one.
    void Coverage(double milliseconds) noexcept {
        if (milliseconds < 1.0) return;
        ++CoverageBlocks;
        Blocked(milliseconds);
    }
};

// The fixed settings of this test build, for the one RETUNED_BUILD line.
inline constexpr char kBuildLabel[] = "st5";

// Reports the audio output's underrun counter at most every ten seconds, and
// only when it moved.
class AudioUnderrunLog {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds kInterval{10};

    // True when a line is due; fresh is the count since the last line.
    bool Take(Clock::time_point now, uint64_t underruns, uint64_t& fresh) noexcept {
        if (!mStarted) {
            mStarted = true;
            mNext = now + kInterval;
            return false;
        }
        if (now < mNext) return false;
        mNext = now + kInterval;
        if (underruns == mReported) return false;
        // A counter that restarted (a new audio device) reports its own count.
        fresh = underruns > mReported ? underruns - mReported : underruns;
        mReported = underruns;
        return true;
    }

  private:
    Clock::time_point mNext{};
    uint64_t mReported = 0;
    bool mStarted = false;
};

// What the audio output did since it opened. The ring's counters are in
// frames; a callback is one request from the device for audio.
struct AudioTotals {
    uint64_t Underruns = 0;
    uint64_t Overflows = 0;      // pushes that found the ring full
    uint64_t DroppedFrames = 0;  // audio skipped by those pushes
    uint64_t PushedFrames = 0;   // produced by the game
    uint64_t RenderedFrames = 0; // asked for by the device
    uint64_t ClippedSamples = 0; // produced at either rail
    uint64_t Callbacks = 0;
    uint64_t LateCallbacks = 0;  // came more than two periods after the last
};

// Written on the device's callback thread, read on the game thread. Counters
// only: a reader may see one callback's values mixed with the next one's.
class AudioSharedStats {
  public:
    // Every callback, with the time and the callback's nominal period. A late
    // callback means the device got no audio for that long: with a small
    // device buffer that is a dropout no counter of the ring can see.
    void Callback(int64_t nowNanoseconds, int64_t periodNanoseconds) noexcept {
        const int64_t last = mLastNanoseconds.exchange(nowNanoseconds, std::memory_order_relaxed);
        mCallbacks.fetch_add(1, std::memory_order_relaxed);
        if (last == 0 || nowNanoseconds <= last) return;
        const int64_t gap = nowNanoseconds - last;
        if (gap > 2 * periodNanoseconds) mLateCallbacks.fetch_add(1, std::memory_order_relaxed);
        const uint32_t microseconds = static_cast<uint32_t>(std::min<int64_t>(gap / 1000, UINT32_MAX));
        if (microseconds > mMaximumGapMicroseconds.load(std::memory_order_relaxed))
            mMaximumGapMicroseconds.store(microseconds, std::memory_order_relaxed);
    }
    // The device was closed or paused on purpose: the next gap is not late.
    void Restart() noexcept { mLastNanoseconds.store(0, std::memory_order_relaxed); }
    void Ring(uint64_t overflows, uint64_t dropped, uint64_t pushed, uint64_t rendered, uint64_t clipped) noexcept {
        mOverflows.store(overflows, std::memory_order_relaxed);
        mDroppedFrames.store(dropped, std::memory_order_relaxed);
        mPushedFrames.store(pushed, std::memory_order_relaxed);
        mRenderedFrames.store(rendered, std::memory_order_relaxed);
        mClippedSamples.store(clipped, std::memory_order_relaxed);
    }
    AudioTotals Read() const noexcept {
        AudioTotals totals;
        totals.Overflows = mOverflows.load(std::memory_order_relaxed);
        totals.DroppedFrames = mDroppedFrames.load(std::memory_order_relaxed);
        totals.PushedFrames = mPushedFrames.load(std::memory_order_relaxed);
        totals.RenderedFrames = mRenderedFrames.load(std::memory_order_relaxed);
        totals.ClippedSamples = mClippedSamples.load(std::memory_order_relaxed);
        totals.Callbacks = mCallbacks.load(std::memory_order_relaxed);
        totals.LateCallbacks = mLateCallbacks.load(std::memory_order_relaxed);
        return totals;
    }
    // The longest gap between two callbacks since the last call.
    uint32_t TakeMaximumGapMicroseconds() noexcept { return mMaximumGapMicroseconds.exchange(0, std::memory_order_relaxed); }

  private:
    std::atomic<int64_t> mLastNanoseconds{0};
    std::atomic<uint64_t> mOverflows{0}, mDroppedFrames{0}, mPushedFrames{0}, mRenderedFrames{0}, mClippedSamples{0};
    std::atomic<uint64_t> mCallbacks{0}, mLateCallbacks{0};
    std::atomic<uint32_t> mMaximumGapMicroseconds{0};
};
inline AudioSharedStats AudioOutputStats;

// One RETUNED_AUDIO line: the totals, what is new since the last line and the
// measured rates over that time.
struct AudioLine {
    AudioTotals Totals;
    AudioTotals Fresh;
    double Seconds = 0.0;
    double ProducedHz = 0.0; // 32728.5 when the game runs at full speed
    double ConsumedHz = 0.0; // 32728 by the device's own clock
};

// A line every ten seconds while something went wrong (an underrun, an
// overflow, a late callback, a clipped sample), otherwise one a minute for
// the rates.
class AudioStatsLog {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds kInterval{10};
    static constexpr std::chrono::seconds kQuietInterval{60};

    bool Take(Clock::time_point now, const AudioTotals& totals, AudioLine& line) noexcept {
        if (!mStarted) {
            mStarted = true;
            mNext = now + kInterval;
            mLastLine = now;
            mReported = totals;
            return false;
        }
        if (now < mNext) return false;
        mNext = now + kInterval;
        const bool moved = totals.Underruns != mReported.Underruns || totals.Overflows != mReported.Overflows ||
                           totals.LateCallbacks != mReported.LateCallbacks ||
                           totals.ClippedSamples != mReported.ClippedSamples;
        if (!moved && now - mLastLine < kQuietInterval) return false;
        // A counter that restarted (a new audio device) reports its own count.
        const auto fresh = [](uint64_t current, uint64_t reported) {
            return current >= reported ? current - reported : current;
        };
        line.Totals = totals;
        line.Fresh.Underruns = fresh(totals.Underruns, mReported.Underruns);
        line.Fresh.Overflows = fresh(totals.Overflows, mReported.Overflows);
        line.Fresh.DroppedFrames = fresh(totals.DroppedFrames, mReported.DroppedFrames);
        line.Fresh.PushedFrames = fresh(totals.PushedFrames, mReported.PushedFrames);
        line.Fresh.RenderedFrames = fresh(totals.RenderedFrames, mReported.RenderedFrames);
        line.Fresh.ClippedSamples = fresh(totals.ClippedSamples, mReported.ClippedSamples);
        line.Fresh.Callbacks = fresh(totals.Callbacks, mReported.Callbacks);
        line.Fresh.LateCallbacks = fresh(totals.LateCallbacks, mReported.LateCallbacks);
        line.Seconds = std::chrono::duration<double>(now - mLastLine).count();
        line.ProducedHz = line.Seconds > 0.0 ? static_cast<double>(line.Fresh.PushedFrames) / line.Seconds : 0.0;
        line.ConsumedHz = line.Seconds > 0.0 ? static_cast<double>(line.Fresh.RenderedFrames) / line.Seconds : 0.0;
        mReported = totals;
        mLastLine = now;
        return true;
    }

  private:
    Clock::time_point mNext{}, mLastLine{};
    AudioTotals mReported;
    bool mStarted = false;
};

} // namespace Retuned
